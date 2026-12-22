#pragma once
#include <vector>

#include "config.hpp"
#include "media.hpp"

void renderSlots(const Config& cfg, const std::vector<Media>& media, const std::vector<Slot>& slots, const fs::path& tmp,
                 int jobs, MediaReport& report);
void muxMovie(const fs::path& tmp, size_t count, const fs::path& audioPath, double duration, const fs::path& moviePath);
