#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using Native = fs::path::string_type;

extern std::atomic<bool> g_cancel;

struct Fatal : std::runtime_error {
    using std::runtime_error::runtime_error;
};

Native nat(const std::string& ascii);
std::string u8(const fs::path& p);
fs::path fromU8(const std::string& s);
std::string trim(std::string s);
std::string lower(std::string s);
std::string fmt(const char* f, double v);
std::string lastLine(const std::string& s);
std::string errorReason(const std::string& err);
std::string hms(double seconds);
void parallelFor(size_t n, int jobs, const std::function<void(size_t)>& fn);
