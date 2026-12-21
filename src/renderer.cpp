#include "renderer.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <mutex>

#include "process.hpp"

namespace {

fs::path segmentPath(const fs::path& tmp, size_t s) { return tmp / ("seg" + std::to_string(s) + ".mp4"); }

}

void renderShots(const Config& cfg, const std::vector<Media>& media, const std::vector<Shot>& shots, const fs::path& tmp,
                 int jobs, MediaReport& report) {
    const size_t total = shots.size();
    std::vector<char> usedFlags(media.size(), 0);
    std::string W = std::to_string(cfg.width), H = std::to_string(cfg.height), F = std::to_string(cfg.fps);
    std::string vf = "scale=-2:" + H + ":flags=lanczos,crop=min(iw\\," + W + "):ih,pad=" + W + ":" + H +
                     ":(ow-iw)/2:0,setsar=1,fps=" + F + ",tpad=stop_mode=clone:stop=-1,format=yuv420p";
    std::mutex ioMutex, badMutex;
    std::vector<char> bad(media.size(), 0);
    std::atomic<size_t> done{0};
    std::atomic<bool> failed{false};
    std::string failMsg;
    auto t0 = std::chrono::steady_clock::now();

    parallelFor(total, jobs, [&](size_t s) {
        if (failed) return;
        const Shot& sh = shots[s];
        double len = (double)sh.frames / cfg.fps;
        for (size_t attempt = 0; attempt < std::min<size_t>(media.size(), 8); attempt++) {
            size_t mi = sh.media;
            double off = sh.offset;
            bool loop = sh.loop;
            if (attempt > 0) {
                std::lock_guard<std::mutex> lk(badMutex);
                size_t k = 0;
                for (; k < media.size(); k++) {
                    mi = (sh.media + attempt + k) % media.size();
                    if (!bad[mi]) break;
                }
                if (k == media.size()) break;
                off = 0;
                loop = media[mi].video && media[mi].duration < len + 0.1;
            } else {
                std::lock_guard<std::mutex> lk(badMutex);
                if (bad[mi]) continue;
            }
            const Media& m = media[mi];
            fs::path seg = segmentPath(tmp, s);

            std::vector<Native> a = {nat("-v"), nat("error"), nat("-y")};
            auto add = [&](const std::string& x) { a.push_back(nat(x)); };
            if (m.video) {
                if (off > 0) {
                    add("-ss");
                    add(fmt("%.3f", off));
                }
                if (loop) {
                    add("-stream_loop");
                    add("-1");
                }
            } else {
                add("-loop");
                add("1");
                add("-framerate");
                add(F);
            }
            a.push_back(nat("-i"));
            a.push_back(m.path.native());
            for (const char* x : {"-an", "-sn", "-dn", "-vf"}) add(x);
            add(vf);
            add("-frames:v");
            add(std::to_string(sh.frames));
            add("-c:v");
            add("libx264");
            add("-preset");
            add("veryfast");
            add("-crf");
            add(std::to_string(cfg.crf));
            add("-r");
            add(F);
            a.push_back(seg.native());

            ProcResult r = ffmpeg(a, nullptr, 900);
            if (g_cancel) {
                failed = true;
                return;
            }
            std::error_code ec;
            if (r.started && r.code == 0 && fs::file_size(seg, ec) > 0) {
                size_t d = ++done;
                double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                std::lock_guard<std::mutex> lk(ioMutex);
                usedFlags[mi] = 1;
                std::cout << "\rRendering shot " << d << "/" << total << "  elapsed " << hms(el) << "  ETA "
                          << hms(el / d * (total - d)) << "   " << std::flush;
                return;
            }
            bool firstFailure;
            {
                std::lock_guard<std::mutex> lk(badMutex);
                firstFailure = !bad[mi];
                bad[mi] = 1;
            }
            std::lock_guard<std::mutex> lk(ioMutex);
            if (firstFailure) report.problems.push_back({m.path, errorReason(r.err)});
            std::cerr << "\nSkipping unusable file " << u8(m.path) << ": " << lastLine(r.err) << "\n";
        }
        std::lock_guard<std::mutex> lk(ioMutex);
        failed = true;
        if (failMsg.empty()) failMsg = "Could not render shot " + std::to_string(s + 1) + ": no usable media left.";
    });
    std::cout << "\n";
    for (size_t i = 0; i < media.size(); i++) {
        if (!usedFlags[i]) continue;
        if (media[i].video) report.usedVideos++;
        else report.usedImages++;
    }
    if (g_cancel) throw Fatal("Cancelled.");
    if (failed) throw Fatal(failMsg.empty() ? "Rendering failed." : failMsg);
}

void muxMovie(const fs::path& tmp, size_t shotCount, const fs::path& audioPath, double duration, const fs::path& moviePath) {
    {
        std::ofstream list(tmp / "list.txt", std::ios::binary);
        for (size_t s = 0; s < shotCount; s++) {
            std::string sp = fs::absolute(segmentPath(tmp, s)).generic_u8string(), esc;
            for (char c : sp) {
                if (c == '\'') esc += "'\\''";
                else esc += c;
            }
            list << "file '" << esc << "'\n";
        }
        if (!list) throw Fatal("Cannot write to temp folder (disk full?).");
    }

    std::cout << "Muxing with audio...\n";
    fs::path finalTmp = tmp / ("final" + (moviePath.extension().empty() ? std::string(".mp4") : u8(moviePath.extension())));
    {
        std::vector<Native> a = {nat("-v"), nat("error"), nat("-y"), nat("-f"), nat("concat"), nat("-safe"), nat("0"),
                                 nat("-i"), (tmp / "list.txt").native(), nat("-i"), audioPath.native(), nat("-map"),
                                 nat("0:v:0"), nat("-map"), nat("1:a:0"), nat("-c:v"), nat("copy"), nat("-c:a"), nat("aac"),
                                 nat("-b:a"), nat("192k"), nat("-movflags"), nat("+faststart"), nat("-t"),
                                 nat(fmt("%.3f", duration)), finalTmp.native()};
        ProcResult r = ffmpeg(a);
        if (g_cancel) throw Fatal("Cancelled.");
        if (!r.started || r.code != 0) throw Fatal("Final mux failed: " + lastLine(r.err));
    }
    {
        std::string out;
        ProcResult r = runProcess({nat("ffprobe"), nat("-v"), nat("error"), nat("-show_entries"), nat("format=duration"),
                                   nat("-of"), nat("csv=p=0"), finalTmp.native()},
                                  [&](const char* d, size_t n) { out.append(d, n); });
        try {
            double d = std::stod(trim(out));
            if (std::abs(d - duration) > 0.25)
                std::cerr << "Warning: output length " << d << " s differs from audio length " << duration << " s\n";
        } catch (...) {
            if (r.code != 0) throw Fatal("Output file is not readable.");
        }
    }

    std::error_code ec;
    fs::remove(moviePath, ec);
    fs::rename(finalTmp, moviePath, ec);
    if (ec) {
        fs::copy_file(finalTmp, moviePath, fs::copy_options::overwrite_existing, ec);
        if (ec) throw Fatal("Cannot write movie file " + u8(moviePath) + ": " + ec.message());
    }
    std::cout << "Done: " << u8(moviePath) << "\n";
}
