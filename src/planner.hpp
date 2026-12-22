#pragma once
#include <vector>

#include "audio.hpp"

std::vector<long> planBounds(const Rhythm& rhythm, int fps, size_t count);
