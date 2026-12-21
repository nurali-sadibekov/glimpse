#pragma once
#include <vector>

#include "audio.hpp"

std::vector<long> planShotBounds(const Rhythm& rhythm, double minShot, int fps, size_t mediaCount);
