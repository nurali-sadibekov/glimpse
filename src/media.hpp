#pragma once
#include <vector>

#include "util.hpp"

struct Media {
    fs::path path;
    bool video = false;
    double duration = 0;
    double cursor = 0;
};

struct Shot {
    size_t media;
    double offset;
    bool loop;
    long frames;
};

struct MediaProblem {
    fs::path path;
    std::string reason;
};

struct MediaReport {
    size_t found = 0;
    size_t usedImages = 0;
    size_t usedVideos = 0;
    std::vector<MediaProblem> problems;
};

void printMediaReport(const MediaReport& report);
std::vector<Media> collectMedia(const fs::path& folder, const fs::path& moviePath, bool shuffle);
void dropUnreadableMedia(std::vector<Media>& media, size_t used, int jobs, MediaReport& report);
std::vector<Shot> assignShots(std::vector<Media>& media, const std::vector<long>& bounds, int fps);
