#pragma once
#include <vector>

#include "util.hpp"

struct Config {
    std::vector<std::string> lines;
    fs::path mediaPath, audioPath, moviePath = "movie.mp4";
    int width = 1920, height = 1080, fps = 30;
    double minShot = 0.6;
    bool shuffle = false;
    int crf = 20;
};

Config loadConfig(const fs::path& path);
