#include "util.hpp"

#include <algorithm>
#include <cstdio>
#include <thread>
#include <vector>

std::atomic<bool> g_cancel{false};

Native nat(const std::string& ascii) { return fs::path(ascii).native(); }
std::string u8(const fs::path& p) { return p.u8string(); }
fs::path fromU8(const std::string& s) { return fs::u8path(s); }

std::string trim(std::string s) {
    auto ws = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!s.empty() && ws(s.front())) s.erase(s.begin());
    while (!s.empty() && ws(s.back())) s.pop_back();
    return s;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return s;
}

std::string fmt(const char* f, double v) {
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

std::string lastLine(const std::string& s) {
    std::string t = trim(s);
    auto p = t.find_last_of('\n');
    return p == std::string::npos ? t : trim(t.substr(p + 1));
}

std::string errorReason(const std::string& err) {
    std::string line;
    size_t start = 0;
    while (start < err.size()) {
        size_t end = err.find('\n', start);
        if (end == std::string::npos) end = err.size();
        std::string cur = trim(err.substr(start, end - start));
        start = end + 1;
        if (cur.empty() || cur.find("Nothing was written") != std::string::npos) continue;
        line = cur;
        break;
    }
    if (line.empty()) return "";
    if (line.front() == '[') {
        size_t close = line.find("] ");
        if (close != std::string::npos) line = line.substr(close + 2);
    }
    size_t colon = line.rfind(": ");
    if (colon != std::string::npos) line = line.substr(colon + 2);
    return line;
}

std::string hms(double seconds) {
    long t = (long)seconds;
    char b[32];
    std::snprintf(b, sizeof b, "%ld:%02ld", t / 60, t % 60);
    return b;
}

void parallelFor(size_t n, int jobs, const std::function<void(size_t)>& fn) {
    std::atomic<size_t> next{0};
    std::vector<std::thread> th;
    for (int j = 0; j < std::max(1, std::min<int>(jobs, (int)n)); j++)
        th.emplace_back([&] {
            for (size_t i; (i = next++) < n && !g_cancel;) fn(i);
        });
    for (auto& t : th) t.join();
}
