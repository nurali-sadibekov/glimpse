#include "config.hpp"

#include <fstream>
#include <iostream>
#include <vector>

Config loadConfig(const fs::path& path) {
    Config c;
    std::ifstream f(path, std::ios::binary);
    if (!f) throw Fatal("Cannot read config file: " + u8(path));
    std::string line;
    bool first = true;
    int lineNo = 0;
    while (std::getline(f, line)) {
        lineNo++;
        if (first && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        first = false;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (!line.empty()) c.lines.push_back(line);
        for (size_t i = 0; i < line.size(); i++)
            if (line[i] == '#' && (i == 0 || std::isspace((unsigned char)line[i - 1]))) {
                line.erase(i);
                break;
            }
        auto e = line.find('=');
        if (e == std::string::npos) continue;
        std::string k = lower(trim(line.substr(0, e))), v = trim(line.substr(e + 1));
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        auto num = [](const std::string& s) -> double {
            size_t used = 0;
            double d = std::stod(s, &used);
            if (used != s.size()) throw std::invalid_argument(s);
            return d;
        };
        try {
            if (k == "media_path") c.mediaPath = fromU8(v);
            else if (k == "audio_path") c.audioPath = fromU8(v);
            else if (k == "movie_path") c.moviePath = fromU8(v);
            else if (k == "width") c.width = (int)num(v);
            else if (k == "height") c.height = (int)num(v);
            else if (k == "fps") c.fps = (int)num(v);
            else if (k == "min_shot_seconds") c.minShot = num(v);
            else if (k == "shuffle") c.shuffle = (lower(v) == "1" || lower(v) == "true" || lower(v) == "yes");
            else if (k == "crf") c.crf = (int)num(v);
            else std::cerr << "Warning: unknown config key '" << k << "' (line " << lineNo << ")\n";
        } catch (...) {
            throw Fatal("Config line " + std::to_string(lineNo) + ": invalid value for '" + k + "': " + v);
        }
    }
    std::vector<std::string> bad;
    if (c.mediaPath.empty()) bad.push_back("media_path is required");
    if (c.audioPath.empty()) bad.push_back("audio_path is required");
    if (c.width < 16 || c.width > 7680) bad.push_back("width must be 16..7680");
    if (c.height < 16 || c.height > 7680) bad.push_back("height must be 16..7680");
    if (c.fps < 1 || c.fps > 240) bad.push_back("fps must be 1..240");
    if (c.minShot < 0.1 || c.minShot > 60) bad.push_back("min_shot_seconds must be 0.1..60");
    if (c.crf < 0 || c.crf > 51) bad.push_back("crf must be 0..51");
    if (!bad.empty()) {
        std::string m = "Invalid config:";
        for (auto& b : bad) m += "\n  - " + b;
        throw Fatal(m);
    }
    c.width &= ~1;
    c.height &= ~1;
    return c;
}
