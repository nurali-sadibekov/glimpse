#include "audio.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <iostream>
#include <numeric>

#include "process.hpp"

namespace {

using cd = std::complex<double>;
const double kPi = 3.14159265358979323846;
const double kSampleRate = 22050.0;

class OnsetAnalyzer {
public:
    static constexpr int N = 1024, HOP = 256;

    OnsetAnalyzer() : win(N), tw(N / 2), rev(N), prev(N / 2 + 1, 0.0), a(N) {
        for (int i = 0; i < N; i++) win[i] = 0.5 - 0.5 * std::cos(2 * kPi * i / (N - 1));
        for (int i = 0; i < N / 2; i++) tw[i] = std::polar(1.0, -2 * kPi * i / N);
        for (int i = 0, bits = 10; i < N; i++) {
            int r = 0;
            for (int b = 0; b < bits; b++)
                if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[i] = r;
        }
    }

    void push(const float* d, size_t n) {
        total += n;
        buf.insert(buf.end(), d, d + n);
        while (buf.size() - start >= (size_t)N) {
            frame(start);
            start += HOP;
        }
        if (start > (1u << 20)) {
            buf.erase(buf.begin(), buf.begin() + start);
            start = 0;
        }
    }

    size_t totalSamples() const { return total; }

    std::vector<double> finish(double frameRate) const {
        size_t n = env.size();
        std::vector<double> out(n), pre(n + 1, 0.0);
        for (size_t i = 0; i < n; i++) pre[i + 1] = pre[i] + env[i];
        size_t w = (size_t)(0.5 * frameRate);
        for (size_t i = 0; i < n; i++) {
            size_t lo = i > w ? i - w : 0, hi = std::min(n, i + w + 1);
            out[i] = std::max(0.0, env[i] - (pre[hi] - pre[lo]) / (hi - lo));
        }
        double mean = n ? std::accumulate(out.begin(), out.end(), 0.0) / n : 0, var = 0;
        for (double v : out) var += (v - mean) * (v - mean);
        double sd = n ? std::sqrt(var / n) : 0;
        if (sd > 1e-9)
            for (double& v : out) v /= sd;
        return out;
    }

private:
    void frame(size_t pos) {
        for (int i = 0; i < N; i++) a[rev[i]] = buf[pos + i] * win[i];
        for (int len = 2; len <= N; len <<= 1) {
            int step = N / len;
            for (int i = 0; i < N; i += len)
                for (int k = 0; k < len / 2; k++) {
                    cd u = a[i + k], v = a[i + k + len / 2] * tw[k * step];
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                }
        }
        double flux = 0;
        for (int k = 1; k <= N / 2; k++) {
            double m = std::log1p(100.0 * std::abs(a[k]));
            double d = m - prev[k];
            if (d > 0) flux += d;
            prev[k] = m;
        }
        env.push_back(flux);
    }

    std::vector<double> win;
    std::vector<cd> tw;
    std::vector<int> rev;
    std::vector<double> prev, env;
    std::vector<cd> a;
    std::vector<float> buf;
    size_t start = 0, total = 0;
};

double estimatePeriod(const std::vector<double>& o, double fr) {
    int minLag = std::max(3, (int)(fr * 60.0 / 200.0));
    int maxLag = (int)(fr * 60.0 / 55.0);
    if ((size_t)maxLag + 2 >= o.size()) return fr * 0.5;
    std::vector<double> sc(maxLag + 2, 0.0);
    for (int lag = minLag - 1; lag <= maxLag + 1; lag++) {
        double s = 0;
        for (size_t i = lag; i < o.size(); i++) s += o[i] * o[i - lag];
        s /= (double)(o.size() - lag);
        double l = std::log2(60.0 * fr / lag / 120.0);
        sc[lag] = s * std::exp(-0.5 * l * l);
    }
    int best = minLag;
    for (int lag = minLag; lag <= maxLag; lag++)
        if (sc[lag] > sc[best]) best = lag;
    double d = sc[best - 1] - 2 * sc[best] + sc[best + 1];
    double shift = d < -1e-12 ? 0.5 * (sc[best - 1] - sc[best + 1]) / d : 0.0;
    return best + std::clamp(shift, -1.0, 1.0);
}

std::vector<int> trackBeats(const std::vector<double>& o, double period) {
    int n = (int)o.size();
    std::vector<double> score(n);
    std::vector<int> back(n, -1);
    const double alpha = 100.0;
    for (int t = 0; t < n; t++) {
        double bestV = 0;
        int bestP = -1;
        int lo = (int)std::round(t - 2 * period), hi = (int)std::round(t - period / 2);
        for (int p = std::max(0, lo); p <= hi && p < t; p++) {
            double l = std::log((double)(t - p) / period);
            double v = score[p] - alpha * l * l;
            if (bestP < 0 || v > bestV) {
                bestV = v;
                bestP = p;
            }
        }
        score[t] = o[t] + (bestP >= 0 ? bestV : 0);
        back[t] = bestP;
    }
    int t = std::max(0, n - (int)period - 1);
    for (int i = t; i < n; i++)
        if (score[i] > score[t]) t = i;
    std::vector<int> beats;
    while (t >= 0) {
        beats.push_back(t);
        t = back[t];
    }
    std::reverse(beats.begin(), beats.end());
    return beats;
}

}

Rhythm analyzeRhythm(const fs::path& audioPath) {
    OnsetAnalyzer an;
    {
        std::vector<char> carry;
        std::vector<float> samples;
        auto onData = [&](const char* d, size_t n) {
            carry.insert(carry.end(), d, d + n);
            size_t whole = carry.size() / sizeof(float);
            samples.resize(whole);
            std::memcpy(samples.data(), carry.data(), whole * sizeof(float));
            carry.erase(carry.begin(), carry.begin() + whole * sizeof(float));
            an.push(samples.data(), whole);
        };
        ProcResult r = ffmpeg({nat("-v"), nat("error"), nat("-i"), audioPath.native(), nat("-vn"), nat("-ac"), nat("1"),
                               nat("-ar"), nat(std::to_string((int)kSampleRate)), nat("-f"), nat("f32le"), nat("-")},
                              onData);
        if (g_cancel) throw Fatal("Cancelled.");
        if (!r.started || r.code != 0) throw Fatal("Cannot decode audio: " + lastLine(r.err));
    }

    Rhythm out;
    out.frameRate = kSampleRate / OnsetAnalyzer::HOP;
    out.duration = (double)an.totalSamples() / kSampleRate;
    if (out.duration < 1.0) throw Fatal("Audio is shorter than 1 second or contains no audio stream.");
    std::cout << "Audio length: " << hms(out.duration) << " (" << fmt("%.2f", out.duration) << " s)\n";

    out.env = an.finish(out.frameRate);
    double beatSec = 0.5;
    if (out.env.size() > 400) {
        double period = estimatePeriod(out.env, out.frameRate);
        beatSec = period / out.frameRate;
        for (int b : trackBeats(out.env, period)) out.beats.push_back(b / out.frameRate);
        std::cout << "Estimated tempo: " << fmt("%.1f", 60.0 / beatSec) << " BPM, " << out.beats.size() << " beats\n";
    }
    if (out.beats.size() < 4) {
        out.beats.clear();
        for (double t = beatSec; t < out.duration; t += beatSec) out.beats.push_back(t);
        if (out.beats.empty()) out.beats.push_back(out.duration / 2);
        std::cout << "Rhythm unclear; using a regular grid.\n";
    }
    return out;
}
