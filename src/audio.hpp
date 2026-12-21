#pragma once
#include <vector>

#include "util.hpp"

struct Rhythm {
    double duration = 0;
    double frameRate = 0;
    std::vector<double> env;
    std::vector<double> beats;
};

Rhythm analyzeRhythm(const fs::path& audioPath);
