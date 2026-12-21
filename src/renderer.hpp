#pragma once
#include <vector>

#include "config.hpp"
#include "media.hpp"

void renderShots(const Config& cfg, const std::vector<Media>& media, const std::vector<Shot>& shots, const fs::path& tmp,
                 int jobs, MediaReport& report);
void muxMovie(const fs::path& tmp, size_t shotCount, const fs::path& audioPath, double duration, const fs::path& moviePath);
