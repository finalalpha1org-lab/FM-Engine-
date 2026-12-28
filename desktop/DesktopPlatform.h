#pragma once
// FM Engine desktop editor — platform helpers (C++20, header-only).
//
//   executableDir()          folder of the running program
//   documentsDir()           the user's Documents folder (fallback: home)
//   pathFromUtf8 / toUtf8    UTF-8 <-> std::filesystem::path on every platform
//   spawnDetached(exe, args) start a GUI program without waiting for it (optional log file)
//   processAlive(pid)        whether a spawned program is still running
//   runProcess(exe, args)    run a tool to completion (exit code, output appended to a log)
//   findOnPath(name)         locate a program on PATH
//   openInSystemBrowser(url)
//   base64Encode / base64Decode

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
extern char** environ;
#endif

namespace fm::desktop {

namespace fs = std::filesystem;

inline fs::path pathFromUtf8(std::string_view s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}

inline std::string toUtf8(const fs::path& p) {
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

#ifdef _WIN32
inline std::wstring widen(std::string_view s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

inline std::string lastErrorText(DWORD code = GetLastError()) {
    wchar_t* buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
                   reinterpret_cast<wchar_t*>(&buf), 0, nullptr);
    std::wstring w = buf ? buf : L"";
    if (buf) LocalFree(buf);
    while (!w.empty() && (w.back() == L'\n' || w.back() == L'\r' || w.back() == L' ')) w.pop_back();
    return toUtf8(fs::path(w)) + " (error " + std::to_string(code) + ")";
}
#endif

inline fs::path executableDir() {
#ifdef _WIN32
    std::wstring buf(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    buf.resize(n);
    return fs::path(buf).parent_path();
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) return fs::current_path();
    std::error_code ec;
    const fs::path p = fs::weakly_canonical(fs::path(buf.c_str()), ec);
    return (ec ? fs::path(buf.c_str()) : p).parent_path();
#else
    std::error_code ec;
    const fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::current_path() : p.parent_path();
#endif
}

inline fs::path documentsDir() {
#ifdef _WIN32
    PWSTR raw = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &raw)) && raw) out = fs::path(raw);
    if (raw) CoTaskMemFree(raw);
    if (!out.empty()) return out;
    if (const wchar_t* home = _wgetenv(L"USERPROFILE")) return fs::path(home);
    return fs::current_path();
#else
    const char* home = std::getenv("HOME");
    if (!home || !*home) return fs::current_path();
    const fs::path docs = fs::path(home) / "Documents";
    std::error_code ec;
    return fs::is_directory(docs, ec) ? docs : fs::path(home);
#endif
}

#ifdef _WIN32
// One argument quoted for CommandLineToArgvW / the MSVC runtime.
inline std::wstring quoteArg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out.push_back(c);
    }
    out.append(slashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}
#endif

#ifdef _WIN32
inline std::wstring commandLine(const fs::path& exe, const std::vector<std::string>& args) {
    std::wstring cmd = quoteArg(exe.wstring());
    for (const auto& a : args) cmd += L" " + quoteArg(widen(a));
    return cmd;
}

// An inheritable handle on `log` (created/truncated) for a child's stdout/stderr.
inline HANDLE openInheritableLog(const fs::path& log) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    return CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}
#endif

// Starts `exe args...` and returns immediately (the child outlives the editor).
// With `log` set, the child's stdout + stderr go to that file (diagnostics for apps that fail to start).
inline bool spawnDetached(const fs::path& exe, const std::vector<std::string>& args, std::string& error, long long* pid = nullptr,
                          const fs::path& log = {}) {
#ifdef _WIN32
    std::wstring cmd = commandLine(exe, args);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    HANDLE logHandle = INVALID_HANDLE_VALUE;
    if (!log.empty()) {
        logHandle = openInheritableLog(log);
        if (logHandle != INVALID_HANDLE_VALUE) {
            si.dwFlags |= STARTF_USESTDHANDLES;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            si.hStdOutput = logHandle;
            si.hStdError = logHandle;
        }
    }
    PROCESS_INFORMATION pi{};
    const std::wstring cwd = exe.parent_path().wstring();
    const BOOL created = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, logHandle != INVALID_HANDLE_VALUE, CREATE_NEW_PROCESS_GROUP,
                                        nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    const DWORD createError = GetLastError();
    if (logHandle != INVALID_HANDLE_VALUE) CloseHandle(logHandle);
    if (!created) {
        error = "CreateProcess " + toUtf8(exe) + ": " + lastErrorText(createError);
        return false;
    }
    if (pid) *pid = static_cast<long long>(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    const std::string path = toUtf8(exe);
    std::vector<std::string> owned;
    owned.reserve(args.size() + 1);
    owned.push_back(path);
    owned.insert(owned.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& s : owned) argv.push_back(s.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    const std::string logPath = log.empty() ? std::string() : toUtf8(log);
    if (!logPath.empty()) {
        posix_spawn_file_actions_addopen(&fa, 1, logPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        posix_spawn_file_actions_adddup2(&fa, 1, 2);
    }
    pid_t child = 0;
    const int rc = posix_spawn(&child, path.c_str(), &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) {
        error = "posix_spawn " + path + ": " + std::string(std::strerror(rc));
        return false;
    }
    // The editor never waits for a launched app; a detached thread reaps it when it exits
    // (no zombie, and processAlive() sees the exit). SIGCHLD keeps its default so runProcess()
    // can still collect exit codes.
    std::thread([child] { int st = 0; while (waitpid(child, &st, 0) < 0 && errno == EINTR) {} }).detach();
    if (pid) *pid = static_cast<long long>(child);
    return true;
#endif
}

// True while the process `pid` (started by spawnDetached) has not exited.
inline bool processAlive(long long pid) {
    if (pid <= 0) return false;
#ifdef _WIN32
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!h) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
#else
    return ::kill(static_cast<pid_t>(pid), 0) == 0;
#endif
}

// Runs `exe args...` in `cwd`, waits for it and returns its exit code (-1 when it could not be
// started; `error` says why). stdout + stderr go to `log` (appended) when set. Used by the game
// exporter for the platform toolchains (Gradle, xcodebuild, codesign, ...).
inline int runProcess(const fs::path& exe, const std::vector<std::string>& args, const fs::path& cwd, const fs::path& log, std::string& error) {
#ifdef _WIN32
    std::wstring cmd = commandLine(exe, args);
    std::wstring ext = exe.extension().wstring();
    for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
    fs::path app = exe;
    if (ext == L".bat" || ext == L".cmd") {
        // Batch files run through cmd.exe; /s /c strips exactly the outer quotes.
        wchar_t sys[MAX_PATH] = {};
        GetSystemDirectoryW(sys, MAX_PATH);
        app = fs::path(sys) / L"cmd.exe";
        cmd = L"cmd.exe /d /s /c \"" + cmd + L"\"";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    HANDLE logHandle = INVALID_HANDLE_VALUE;
    if (!log.empty()) {
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        logHandle = CreateFileW(log.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (logHandle != INVALID_HANDLE_VALUE) {
            si.dwFlags |= STARTF_USESTDHANDLES;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            si.hStdOutput = logHandle;
            si.hStdError = logHandle;
        }
    }
    PROCESS_INFORMATION pi{};
    const std::wstring wcwd = cwd.wstring();
    const BOOL created = CreateProcessW(app.c_str(), cmd.data(), nullptr, nullptr, logHandle != INVALID_HANDLE_VALUE, CREATE_NO_WINDOW, nullptr,
                                        wcwd.empty() ? nullptr : wcwd.c_str(), &si, &pi);
    const DWORD createError = GetLastError();
    if (logHandle != INVALID_HANDLE_VALUE) CloseHandle(logHandle);
    if (!created) {
        error = "CreateProcess " + toUtf8(exe) + ": " + lastErrorText(createError);
        return -1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
#else
    const std::string path = toUtf8(exe);
    std::vector<std::string> owned{path};
    owned.insert(owned.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& s : owned) argv.push_back(s.data());
    argv.push_back(nullptr);
    const std::string logPath = log.empty() ? std::string() : toUtf8(log);
    const std::string dir = cwd.empty() ? std::string() : toUtf8(cwd);
    const pid_t child = fork();
    if (child < 0) { error = std::string("fork: ") + std::strerror(errno); return -1; }
    if (child == 0) {
        if (!dir.empty() && chdir(dir.c_str()) != 0) _exit(126);
        if (!logPath.empty()) {
            const int fd = ::open(logPath.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
            if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); if (fd > 2) ::close(fd); }
        }
        if (path.find('/') == std::string::npos) execvp(path.c_str(), argv.data());
        else execv(path.c_str(), argv.data());
        // Only async-signal-safe calls after fork(): a fixed message, then exit.
        static const char msg[] = "runProcess: exec failed (program not found or not executable)\n";
        (void)!::write(2, msg, sizeof(msg) - 1);
        _exit(127);
    }
    int st = 0;
    while (waitpid(child, &st, 0) < 0) {
        if (errno != EINTR) { error = std::string("waitpid: ") + std::strerror(errno); return -1; }
    }
    if (WIFEXITED(st)) {
        const int code = WEXITSTATUS(st);
        if (code == 127) error = "could not start " + path + " (see the log)";
        return code;
    }
    error = path + " was killed by signal " + std::to_string(WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    return 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
#endif
}

// Finds a program on PATH (Windows: also tries .exe/.bat/.cmd). Empty when not found.
inline fs::path findOnPath(const std::string& name) {
    const char* raw = std::getenv("PATH");
    if (!raw) return {};
#ifdef _WIN32
    const char sep = ';';
    const std::vector<std::string> exts{"", ".exe", ".bat", ".cmd"};
#else
    const char sep = ':';
    const std::vector<std::string> exts{""};
#endif
    std::string all = raw;
    size_t pos = 0;
    while (pos <= all.size()) {
        const size_t next = all.find(sep, pos);
        const std::string dir = all.substr(pos, next == std::string::npos ? std::string::npos : next - pos);
        if (!dir.empty()) {
            for (const auto& e : exts) {
                std::error_code ec;
                const fs::path c = pathFromUtf8(dir) / pathFromUtf8(name + e);
                if (fs::is_regular_file(c, ec)) return c;
            }
        }
        if (next == std::string::npos) break;
        pos = next + 1;
    }
    return {};
}

#ifdef _WIN32
// GUI-subsystem exe: print --help / --self-test / errors into the console that started us.
// Streams the parent redirected (a pipe or file: `fm_editor --self-test > out.json`) are
// inherited by a GUI exe too and must stay where they are; only unattached ones go to the console.
inline void attachParentConsole() {
    const auto redirected = [](DWORD which) {
        const HANDLE h = GetStdHandle(which);
        if (h == nullptr || h == INVALID_HANDLE_VALUE) return false;
        const DWORD type = GetFileType(h);
        return type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE;
    };
    const bool outRedirected = redirected(STD_OUTPUT_HANDLE), errRedirected = redirected(STD_ERROR_HANDLE);
    if ((!outRedirected || !errRedirected) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* f = nullptr;
        if (!outRedirected) freopen_s(&f, "CONOUT$", "w", stdout);
        if (!errRedirected) freopen_s(&f, "CONOUT$", "w", stderr);
    }
}
#endif

inline bool openInSystemBrowser(const std::string& url, std::string& error) {
#ifdef _WIN32
    const auto r = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (r <= 32) { error = "ShellExecute failed (" + std::to_string(r) + ")"; return false; }
    return true;
#elif defined(__APPLE__)
    return spawnDetached("/usr/bin/open", {url}, error);
#else
    return spawnDetached("/usr/bin/xdg-open", {url}, error);
#endif
}

inline std::string base64Encode(const uint8_t* data, size_t size) {
    static constexpr char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3) {
        const uint32_t n = (uint32_t(data[i]) << 16) | (i + 1 < size ? uint32_t(data[i + 1]) << 8 : 0) | (i + 2 < size ? data[i + 2] : 0);
        out.push_back(tbl[(n >> 18) & 63]);
        out.push_back(tbl[(n >> 12) & 63]);
        out.push_back(i + 1 < size ? tbl[(n >> 6) & 63] : '=');
        out.push_back(i + 2 < size ? tbl[n & 63] : '=');
    }
    return out;
}

// Strict decoder: returns false on any character outside the alphabet (whitespace is skipped).
inline bool base64Decode(std::string_view in, std::vector<uint8_t>& out) {
    out.clear();
    out.reserve(in.size() / 4 * 3);
    uint32_t acc = 0;
    int bits = 0, pad = 0;
    for (char c : in) {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else if (c == '=') { ++pad; continue; }
        else if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        else return false;
        if (pad) return false;  // data after padding
        acc = (acc << 6) | uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((acc >> bits) & 0xff));
        }
    }
    return pad <= 2;
}

}  // namespace fm::desktop
