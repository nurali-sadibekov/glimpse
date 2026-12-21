#include "planner.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>

namespace {

struct Level {
    int high, mid, low;
    bool halfBeats;
    bool relaxMinShot;
};

std::vector<double> chooseCuts(const std::vector<double>& beats, const std::vector<double>& intensity, double lowT,
                               double highT, const Level& lv, double duration, double minShot) {
    std::vector<double> cuts;
    size_t nb = beats.size();
    double last = 0;
    int bi = -1;
    while (true) {
        size_t idx = (size_t)std::max(bi, 0);
        if (idx >= nb) break;
        int k = intensity[idx] >= highT ? lv.high : intensity[idx] > lowT ? lv.mid : lv.low;
        int j = bi + k;
        while ((size_t)j < nb && beats[j] - last < minShot) j++;
        if ((size_t)j >= nb || duration - beats[j] < minShot) break;
        cuts.push_back(beats[j]);
        last = beats[j];
        bi = j;
    }
    return cuts;
}

std::vector<long> toFrameBounds(const std::vector<double>& cuts, double duration, int fps) {
    long totalFrames = std::lround(duration * fps);
    std::vector<long> bounds = {0};
    for (double c : cuts) {
        long f = std::lround(c * fps);
        if (f > bounds.back() && f < totalFrames) bounds.push_back(f);
    }
    bounds.push_back(totalFrames);
    return bounds;
}

}

std::vector<long> planShotBounds(const Rhythm& rhythm, double minShot, int fps, size_t mediaCount) {
    const std::vector<double>& beats = rhythm.beats;
    const std::vector<double>& env = rhythm.env;
    size_t nb = beats.size();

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

    std::vector<double> halfBeats, halfIntensity;
    for (size_t i = 0; i < nb; i++) {
        halfBeats.push_back(beats[i]);
        halfIntensity.push_back(sm[i]);
        double next = i + 1 < nb ? beats[i + 1] : beats[i] + (nb > 1 ? beats[i] - beats[i - 1] : 0.5);
        if (next < rhythm.duration) {
            halfBeats.push_back((beats[i] + next) / 2);
            halfIntensity.push_back(sm[i]);
        }
    }

    const Level levels[] = {{1, 2, 4, false, false}, {1, 2, 2, false, false}, {1, 1, 2, false, false},
                            {1, 1, 1, false, true},  {1, 1, 1, true, true}};
    std::vector<long> bounds;
    size_t levelUsed = 0;
    for (size_t li = 0; li < sizeof levels / sizeof levels[0]; li++) {
        const Level& lv = levels[li];
        double ms = lv.relaxMinShot ? std::min(minShot, 0.3) : minShot;
        std::vector<double> cuts = lv.halfBeats
                                       ? chooseCuts(halfBeats, halfIntensity, lowT, highT, lv, rhythm.duration, ms)
                                       : chooseCuts(beats, sm, lowT, highT, lv, rhythm.duration, ms);
        bounds = toFrameBounds(cuts, rhythm.duration, fps);
        levelUsed = li;
        if (bounds.size() - 1 >= mediaCount) break;
    }

    size_t shots = bounds.size() - 1;
    if (levelUsed > 0) std::cout << "Shortened shots so that all " << mediaCount << " media files fit.\n";
    if (shots < mediaCount)
        std::cout << "Warning: the music is too short for all files; only " << shots << " of " << mediaCount
                  << " fit.\n";
    std::cout << "Planned " << shots << " shots.\n";
    return bounds;
}
