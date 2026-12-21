#pragma once
#include <functional>
#include <string>
#include <vector>

#include "util.hpp"

struct ProcResult {
    bool started = false;
    int code = -1;
    std::string err;
};

using OutCb = std::function<void(const char*, size_t)>;

ProcResult runProcess(const std::vector<Native>& args, const OutCb& onOut, int timeoutSec = 0);
ProcResult ffmpeg(std::vector<Native> args, const OutCb& onOut = nullptr, int timeoutSec = 0);
