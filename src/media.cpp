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
    std::cout << "\nMedia used: " << used << " of " << report.found << " files (" << report.usedImages << " images, "
              << report.usedVideos << " videos)\n";
    if (!report.problems.empty()) {
        std::cout << "Skipped because of problems: " << report.problems.size() << "\n";
        for (const MediaProblem& p : report.problems)
            std::cout << "  " << u8(p.path) << " - " << (p.reason.empty() ? "unreadable" : p.reason) << "\n";
    }
}

void dropUnreadableMedia(std::vector<Media>& media, int jobs, MediaReport& report) {
    std::vector<char> ok(media.size(), 1);
    std::vector<std::string> reason(media.size());
    parallelFor(media.size(), jobs, [&](size_t i) {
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

std::vector<Slot> assignSlots(const std::vector<Media>& media, const std::vector<long>& bounds, int fps) {
    std::vector<Slot> slots(media.size());
    for (size_t i = 0; i < media.size(); i++) {
        long frames = bounds[i + 1] - bounds[i];
        bool loop = media[i].video && media[i].duration < (double)frames / fps + 0.1;
        slots[i] = {i, loop, frames};
    }
    return slots;
}
