#pragma once
// FM Engine desktop editor — platform helpers (C++20, header-only).
//
//   executableDir()          folder of the running program
//   documentsDir()           the user's Documents folder (fallback: home)
//   pathFromUtf8 / toUtf8    UTF-8 <-> std::filesystem::path on every platform
//   spawnDetached(exe, args) start a GUI program without waiting for it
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
#include <csignal>
#include <spawn.h>
#include <sys/types.h>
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

// Starts `exe args...` and returns immediately (the child outlives the editor).
inline bool spawnDetached(const fs::path& exe, const std::vector<std::string>& args, std::string& error, long long* pid = nullptr) {
#ifdef _WIN32
    std::wstring cmd = quoteArg(exe.wstring());
    for (const auto& a : args) cmd += L" " + quoteArg(widen(a));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const std::wstring cwd = exe.parent_path().wstring();
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NEW_PROCESS_GROUP, nullptr,
                        cwd.empty() ? nullptr : cwd.c_str(), &si, &pi)) {
        error = "CreateProcess " + toUtf8(exe) + ": " + lastErrorText();
        return false;
    }
    if (pid) *pid = static_cast<long long>(pi.dwProcessId);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    // Children are reaped automatically: the editor never waits for a launched app.
    static const bool reaper = [] { std::signal(SIGCHLD, SIG_IGN); return true; }();
    (void)reaper;
    const std::string path = toUtf8(exe);
    std::vector<std::string> owned;
    owned.reserve(args.size() + 1);
    owned.push_back(path);
    owned.insert(owned.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& s : owned) argv.push_back(s.data());
    argv.push_back(nullptr);
    pid_t child = 0;
    const int rc = posix_spawn(&child, path.c_str(), nullptr, nullptr, argv.data(), environ);
    if (rc != 0) {
        error = "posix_spawn " + path + ": " + std::string(std::strerror(rc));
        return false;
    }
    if (pid) *pid = static_cast<long long>(child);
    return true;
#endif
}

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
