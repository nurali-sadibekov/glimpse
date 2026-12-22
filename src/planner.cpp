#include "planner.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>

#include "util.hpp"

namespace {

struct Candidate {
    long frame;
    double weight;
};

}

std::vector<long> planBounds(const Rhythm& rhythm, int fps, size_t count) {
    const std::vector<double>& beats = rhythm.beats;
    const std::vector<double>& env = rhythm.env;
    const size_t nb = beats.size();
    const long total = std::lround(rhythm.duration * fps);

    if ((long)count > total)
        throw Fatal("Too many files (" + std::to_string(count) + ") for a " + hms(rhythm.duration) + " movie at " +
                    std::to_string(fps) + " fps: every file needs at least one frame.");
    if (count == 1) return {0, total};

    std::vector<double> inten(nb, 0.0), sm(nb);
    for (size_t i = 0; i < nb; i++) {
        size_t a = (size_t)(beats[i] * rhythm.frameRate);
        size_t b = std::min(env.size(), (size_t)((i + 1 < nb ? beats[i + 1] : rhythm.duration) * rhythm.frameRate));
        double s = 0;
        for (size_t j = a; j < b; j++) s += env[j];
        inten[i] = b > a ? s / (b - a) : 0;
    }
    for (size_t i = 0; i < nb; i++) {
        size_t a = i >= 2 ? i - 2 : 0, b = std::min(nb, i + 3);
        sm[i] = std::accumulate(inten.begin() + a, inten.begin() + b, 0.0) / (b - a);
    }
    std::vector<double> sorted = sm;
    std::sort(sorted.begin(), sorted.end());
    double lowT = sorted[nb / 3], highT = sorted[nb * 2 / 3];
    auto weightOf = [&](size_t beat) { return sm[beat] >= highT ? 4.0 : sm[beat] > lowT ? 2.0 : 1.0; };

    auto beatCandidates = [&](int parts) {
        std::vector<Candidate> c;
        long lastFrame = 0;
        for (size_t i = 0; i < nb; i++) {
            double next = i + 1 < nb ? beats[i + 1] : beats[i] + (nb > 1 ? beats[i] - beats[i - 1] : 0.5);
            for (int s = 0; s < parts; s++) {
                long f = std::lround((beats[i] + (next - beats[i]) * s / parts) * fps);
                if (f > lastFrame && f < total) {
                    c.push_back({f, weightOf(i)});
                    lastFrame = f;
                }
            }
        }
        return c;
    };

    auto frameCandidates = [&]() {
        std::vector<Candidate> c;
        for (long f = 1; f < total; f++) {
            size_t beat = (size_t)std::max<long>(0, std::upper_bound(beats.begin(), beats.end(), (double)f / fps) - beats.begin() - 1);
            c.push_back({f, weightOf(beat)});
        }
        return c;
    };

    const size_t need = count - 1;
    std::vector<Candidate> cands;
    int level = 0;
    for (; level <= 3; level++) {
        cands = beatCandidates(1 << level);
        if (cands.size() >= need) break;
    }
    bool frameGrid = false;
    if (cands.size() < need) {
        cands = frameCandidates();
        frameGrid = true;
    }

    std::vector<double> cum(cands.size());
    double running = 0;
    for (size_t i = 0; i < cands.size(); i++) {
        running += cands[i].weight;
        cum[i] = running;
    }

    std::vector<size_t> pick(need);
    for (size_t j = 1; j <= need; j++) {
        double target = (double)j * running / (double)count;
        pick[j - 1] = (size_t)(std::lower_bound(cum.begin(), cum.end(), target - 1e-9) - cum.begin());
        if (pick[j - 1] >= cands.size()) pick[j - 1] = cands.size() - 1;
    }
    for (size_t j = 1; j < need; j++) pick[j] = std::max(pick[j], pick[j - 1] + 1);
    for (size_t j = need; j-- > 0;) pick[j] = std::min(pick[j], j + 1 < need ? pick[j + 1] - 1 : cands.size() - 1);

    std::vector<long> bounds = {0};
    for (size_t p : pick) bounds.push_back(cands[p].frame);
    bounds.push_back(total);

    std::cout << "Fitting " << count << " media files to the music (average " << fmt("%.2f", rhythm.duration / count)
              << " s per file).\n";
    if (frameGrid) std::cout << "Warning: more files than the beats allow; some cuts are not exactly on a beat.\n";
    else if (level > 0) std::cout << "More files than beats: cutting on 1/" << (1 << level) << " of a beat.\n";
    return bounds;
}
