#include <algorithm>
#include <csignal>
#include <iostream>
#include <thread>

#include "audio.hpp"
#include "config.hpp"
#include "media.hpp"
#include "planner.hpp"
#include "process.hpp"
#include "renderer.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif

namespace {

bool colorEnabled() {
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h == INVALID_HANDLE_VALUE || !GetConsoleMode(h, &mode)) return false;
    return SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
#else
    return isatty(1) != 0;
#endif
}

bool ownsConsole() {
#ifdef _WIN32
    DWORD pid;
    return GetConsoleProcessList(&pid, 1) == 1;
#else
    return false;
#endif
}

std::string green(const std::string& text, bool on) { return on ? "\033[32m" + text + "\033[0m" : text; }

struct TmpGuard {
    fs::path path;
    ~TmpGuard() {
        std::error_code ec;
        if (!path.empty()) fs::remove_all(path, ec);
    }
};

void requireTools() {
    for (const char* tool : {"ffmpeg", "ffprobe"}) {
        ProcResult r = runProcess({nat(tool), nat("-version")}, nullptr);
        if (!r.started || r.code != 0) throw Fatal(std::string(tool) + " was not found on PATH. Install FFmpeg first.");
    }
}

int run(const fs::path& configPath) {
    Config cfg = loadConfig(configPath);
    bool color = colorEnabled();
    std::cout << green("Config:", color) << "\n";
    for (const std::string& l : cfg.lines) std::cout << green(l, color) << "\n";
    std::cout << "\n";
    requireTools();

    std::error_code ec;
    if (!fs::is_directory(cfg.mediaPath, ec)) throw Fatal("media_path is not a folder: " + u8(cfg.mediaPath));
    if (!fs::is_regular_file(cfg.audioPath, ec)) throw Fatal("audio_path is not a file: " + u8(cfg.audioPath));

    fs::path moviePath = fs::absolute(cfg.moviePath);
    fs::path movieDir = moviePath.parent_path();
    fs::create_directories(movieDir, ec);
    if (!fs::is_directory(movieDir)) throw Fatal("Cannot create movie folder: " + u8(movieDir));

    std::string stem = u8(moviePath.stem());
    fs::path tmp = movieDir / fromU8(stem.empty() ? "_glimpse_tmp" : "_glimpse_tmp_" + stem);
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    if (!fs::is_directory(tmp)) throw Fatal("Cannot create temp folder: " + u8(tmp));
    TmpGuard guard{tmp};

    int jobs = std::clamp((int)std::thread::hardware_concurrency() / 2, 1, 8);

    MediaReport report;
    std::vector<Media> media = collectMedia(cfg.mediaPath, moviePath, cfg.shuffle);
    report.found = media.size();
    dropUnreadableMedia(media, jobs, report);
    Rhythm rhythm = analyzeRhythm(cfg.audioPath);
    std::vector<long> bounds = planBounds(rhythm, cfg.fps, media.size());
    std::vector<Slot> slots = assignSlots(media, bounds, cfg.fps);

    renderSlots(cfg, media, slots, tmp, jobs, report);
    muxMovie(tmp, slots.size(), cfg.audioPath, rhythm.duration, moviePath);
    printMediaReport(report);
    return 0;
}

}

int main(int argc, char** argv) {
    fs::path configPath = "config.ini";
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    int wc = 0;
    LPWSTR* wa = CommandLineToArgvW(GetCommandLineW(), &wc);
    if (wa && wc > 1) configPath = fs::path(std::wstring(wa[1]));
    if (wa) LocalFree(wa);
    (void)argc;
    (void)argv;
#else
    if (argc > 1) configPath = argv[1];
#endif
    std::signal(SIGINT, [](int) { g_cancel = true; });
    std::signal(SIGTERM, [](int) { g_cancel = true; });
    int code = 1;
    try {
        code = run(configPath);
    } catch (const Fatal& e) {
        std::cerr << "Error: " << e.what() << "\n";
    } catch (const std::exception& e) {
        std::cerr << "Unexpected error: " << e.what() << "\n";
    }
    if (ownsConsole()) {
        std::cout << "\nPress Enter to close..." << std::flush;
        std::cin.clear();
        std::cin.get();
    }
    return code;
}
