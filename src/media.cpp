#include "media.hpp"

#include <algorithm>
#include <iostream>
#include <random>

#include "process.hpp"

namespace {

bool hasExt(const fs::path& p, const std::vector<std::string>& exts) {
    std::string e = lower(u8(p.extension()));
    return std::find(exts.begin(), exts.end(), e) != exts.end();
}

}

std::vector<Media> collectMedia(const fs::path& folder, const fs::path& moviePath, bool shuffle) {
    const std::vector<std::string> imgExt = {".jpg", ".jpeg", ".png", ".bmp", ".webp", ".tif", ".tiff"};
    const std::vector<std::string> vidExt = {".mp4", ".mov", ".mkv", ".avi", ".webm", ".m4v", ".wmv", ".flv", ".mts", ".gif"};
    std::vector<Media> media;
    std::error_code ec;
    fs::path movieCanon = fs::weakly_canonical(fs::absolute(moviePath), ec);
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const fs::path& p = it->path();
        std::string name = u8(p.filename());
        if (it->is_directory(ec) && name.rfind("_glimpse_tmp", 0) == 0) {
            it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || name.rfind("._", 0) == 0) continue;
        if (fs::weakly_canonical(p, ec) == movieCanon) continue;
        if (hasExt(p, imgExt)) media.push_back({p, false});
        else if (hasExt(p, vidExt)) media.push_back({p, true});
    }
    if (media.empty()) throw Fatal("No images or videos found in " + u8(folder));

    std::sort(media.begin(), media.end(), [](const Media& a, const Media& b) {
        std::string na = lower(u8(a.path.filename())), nb = lower(u8(b.path.filename()));
        if (na != nb) return na < nb;
        return a.path < b.path;
    });
    if (shuffle) {
        std::mt19937 rng(std::random_device{}());
        std::shuffle(media.begin(), media.end(), rng);
    }
    std::cout << "Found " << media.size() << " media files.\n";
    return media;
}

void printMediaReport(const MediaReport& report) {
    size_t used = report.usedImages + report.usedVideos;
    size_t spare = report.found - std::min(report.found, used + report.problems.size());
    std::cout << "\nMedia used: " << used << " of " << report.found << " files (" << report.usedImages << " images, "
              << report.usedVideos << " videos)\n";
    if (spare) std::cout << "Not needed (the music has fewer shots than files): " << spare << "\n";
    if (!report.problems.empty()) {
        std::cout << "Skipped because of problems: " << report.problems.size() << "\n";
        for (const MediaProblem& p : report.problems)
            std::cout << "  " << u8(p.path) << " - " << (p.reason.empty() ? "unreadable" : p.reason) << "\n";
    }
}

void dropUnreadableMedia(std::vector<Media>& media, size_t used, int jobs, MediaReport& report) {
    used = std::min(used, media.size());
    std::vector<char> ok(media.size(), 1);
    std::vector<std::string> reason(media.size());
    parallelFor(used, jobs, [&](size_t i) {
        if (!media[i].video) {
            ProcResult r = ffmpeg({nat("-v"), nat("error"), nat("-i"), media[i].path.native(), nat("-frames:v"), nat("1"),
                                   nat("-f"), nat("null"), nat("-")},
                                  nullptr, 60);
            if (!r.started || r.code != 0) {
                ok[i] = 0;
                reason[i] = errorReason(r.err);
            }
            return;
        }
        std::string out;
        ProcResult r = runProcess({nat("ffprobe"), nat("-v"), nat("error"), nat("-show_entries"), nat("format=duration"),
                                   nat("-of"), nat("csv=p=0"), media[i].path.native()},
                                  [&](const char* d, size_t n) { out.append(d, n); }, 60);
        if (!r.started || r.code != 0) {
            ok[i] = 0;
            reason[i] = errorReason(r.err);
            return;
        }
        try {
            media[i].duration = std::max(0.0, std::stod(trim(out)));
        } catch (...) {
            media[i].duration = 0;
        }
    });
    if (g_cancel) throw Fatal("Cancelled.");

    std::vector<Media> good;
    for (size_t i = 0; i < media.size(); i++) {
        if (ok[i]) good.push_back(media[i]);
        else {
            std::cerr << "Skipping unreadable file: " << u8(media[i].path) << "\n";
            report.problems.push_back({media[i].path, reason[i]});
        }
    }
    media.swap(good);
    if (media.empty()) throw Fatal("No usable media files.");
}

std::vector<Shot> assignShots(std::vector<Media>& media, const std::vector<long>& bounds, int fps) {
    size_t n = bounds.size() - 1;
    std::vector<Shot> shots(n);
    for (size_t s = 0; s < n; s++) {
        Media& m = media[s % media.size()];
        long frames = bounds[s + 1] - bounds[s];
        double len = (double)frames / fps, off = 0;
        bool loop = false;
        if (m.video) {
            if (m.duration > len + 0.1) {
                off = m.cursor;
                if (off + len > m.duration) off = 0;
                m.cursor = off + len;
            } else {
                loop = true;
            }
        }
        shots[s] = {s % media.size(), off, loop, frames};
    }
    return shots;
}
