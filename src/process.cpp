#include "process.hpp"

#include <chrono>
#include <mutex>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

std::mutex g_launchMutex;

void appendTail(std::string& dst, const char* d, size_t n) {
    dst.append(d, n);
    if (dst.size() > 4096) dst.erase(0, dst.size() - 4096);
}

struct Watchdog {
    std::atomic<bool> stop{false};
    std::thread th;

    void start(int timeoutSec, std::function<void()> kill) {
        th = std::thread([this, timeoutSec, kill] {
            auto t0 = std::chrono::steady_clock::now();
            while (!stop) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                bool timedOut = timeoutSec > 0 && std::chrono::steady_clock::now() - t0 > std::chrono::seconds(timeoutSec);
                if (g_cancel || timedOut) {
                    if (!stop) kill();
                    return;
                }
            }
        });
    }

    ~Watchdog() {
        stop = true;
        if (th.joinable()) th.join();
    }
};

#ifdef _WIN32
Native quoteArg(const Native& a) {
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == Native::npos) return a;
    Native r = L"\"";
    for (auto it = a.begin();; ++it) {
        unsigned bs = 0;
        while (it != a.end() && *it == L'\\') { ++it; ++bs; }
        if (it == a.end()) { r.append(bs * 2, L'\\'); break; }
        if (*it == L'"') { r.append(bs * 2 + 1, L'\\'); r.push_back(L'"'); }
        else { r.append(bs, L'\\'); r.push_back(*it); }
    }
    r.push_back(L'"');
    return r;
}
#endif

}

#ifdef _WIN32

ProcResult runProcess(const std::vector<Native>& args, const OutCb& onOut, int timeoutSec) {
    ProcResult res;
    HANDLE outR = nullptr, outW = nullptr, errR = nullptr, errW = nullptr, nul = nullptr;
    PROCESS_INFORMATION pi{};
    BOOL ok;
    {
        std::lock_guard<std::mutex> lk(g_launchMutex);
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        if (!CreatePipe(&outR, &outW, &sa, 0) || !CreatePipe(&errR, &errW, &sa, 0)) return res;
        SetHandleInformation(outR, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(errR, HANDLE_FLAG_INHERIT, 0);
        nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = nul;
        si.hStdOutput = outW;
        si.hStdError = errW;
        Native cmd;
        for (size_t i = 0; i < args.size(); i++) {
            if (i) cmd += L' ';
            cmd += quoteArg(args[i]);
        }
        std::vector<wchar_t> cl(cmd.begin(), cmd.end());
        cl.push_back(0);
        ok = CreateProcessW(nullptr, cl.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        CloseHandle(outW);
        CloseHandle(errW);
        if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    }
    if (!ok) {
        CloseHandle(outR);
        CloseHandle(errR);
        return res;
    }
    res.started = true;
    Watchdog wd;
    wd.start(timeoutSec, [&] { TerminateProcess(pi.hProcess, 1); });
    std::thread errT([&] {
        char buf[4096];
        DWORD n;
        while (ReadFile(errR, buf, sizeof buf, &n, nullptr) && n > 0) appendTail(res.err, buf, n);
    });
    {
        std::vector<char> buf(1 << 16);
        DWORD n;
        while (ReadFile(outR, buf.data(), (DWORD)buf.size(), &n, nullptr) && n > 0)
            if (onOut) onOut(buf.data(), n);
    }
    errT.join();
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    res.code = (int)code;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(outR);
    CloseHandle(errR);
    return res;
}

#else

ProcResult runProcess(const std::vector<Native>& args, const OutCb& onOut, int timeoutSec) {
    ProcResult res;
    int o[2], e[2];
    pid_t pid;
    {
        std::lock_guard<std::mutex> lk(g_launchMutex);
        if (pipe(o) != 0) return res;
        if (pipe(e) != 0) {
            close(o[0]);
            close(o[1]);
            return res;
        }
        for (int fd : {o[0], o[1], e[0], e[1]}) fcntl(fd, F_SETFD, FD_CLOEXEC);
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        pid = fork();
        if (pid == 0) {
            int nul = open("/dev/null", O_RDONLY);
            dup2(nul, 0);
            dup2(o[1], 1);
            dup2(e[1], 2);
            execvp(argv[0], argv.data());
            _exit(127);
        }
        close(o[1]);
        close(e[1]);
        if (pid < 0) {
            close(o[0]);
            close(e[0]);
            return res;
        }
    }
    res.started = true;
    Watchdog wd;
    wd.start(timeoutSec, [&] { kill(pid, SIGKILL); });
    std::thread errT([&] {
        char buf[4096];
        ssize_t n;
        while ((n = read(e[0], buf, sizeof buf)) > 0) appendTail(res.err, buf, (size_t)n);
    });
    {
        std::vector<char> buf(1 << 16);
        ssize_t n;
        while ((n = read(o[0], buf.data(), buf.size())) > 0)
            if (onOut) onOut(buf.data(), (size_t)n);
    }
    errT.join();
    int st = 0;
    waitpid(pid, &st, 0);
    res.code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    close(o[0]);
    close(e[0]);
    return res;
}

#endif

ProcResult ffmpeg(std::vector<Native> args, const OutCb& onOut, int timeoutSec) {
    args.insert(args.begin(), nat("ffmpeg"));
    return runProcess(args, onOut, timeoutSec);
}
