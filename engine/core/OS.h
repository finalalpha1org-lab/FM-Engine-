// ============================================================================
// FM Engine — Core: OS
// Ported line-by-line from Godot core/os/os.h, drivers/unix/os_unix.cpp,
// platform/linuxbsd/os_linuxbsd.cpp and platform/windows/os_windows.cpp (MIT).
// ----------------------------------------------------------------------------
// One header, native back-ends for unix (Linux/BSD/macOS) and Windows.
//
// Godot behaviour kept:
//   - Monotonic ticks (CLOCK_MONOTONIC_RAW on Linux, mach time on macOS,
//     QueryPerformanceCounter with the overflow-safe split divide on Windows).
//   - get_datetime with dst, get_time_zone_info (bias in minutes, Windows
//     bias inverted + Daylight/StandardBias), delay_usec (EINTR-safe nanosleep).
//   - get_memory_info {physical, free, available, stack} (-1 = unknown),
//     /proc/meminfo + RLIMIT_STACK, GetCurrentThreadStackLimits on Windows.
//   - Processor name (/proc/cpuinfo "model name", sysctl hw.model, Windows
//     registry ProcessorNameString), model name (Windows BIOS registry),
//     distribution/version (/etc/os-release, uname fallback).
//   - Environment has/get/set/unset (names must be non-empty without '='),
//     cwd, executable path (/proc/self/exe, sysctl, _NSGetExecutablePath,
//     GetModuleFileNameW), temp path, expand_path (~, $VAR / %VAR%).
//   - Processes: execute (blocking, optional output capture, stderr merge or
//     /dev/null), execute_with_pipe (stdio + stderr FileAccessPipes),
//     create_process (setsid), kill, is_process_running, get_process_exit_code
//     with cached exit codes; Windows: STARTF_USESTDHANDLES + HANDLE_LIST,
//     CREATE_NO_WINDOW / CREATE_NEW_CONSOLE, short-path cwd >= MAX_PATH,
//     output read in 4 KiB chunks flushed at the last newline.
//   - Locale "ll_CC" (get_locale), language (get_locale_language).
//
// Improvements over Godot:
//   - fork() children only run async-signal-safe code: argv is built before
//     fork, the child resets SIGPIPE/signal mask and _exit(127)s on failure.
//   - exec failures are reported (CLOEXEC status pipe → FILE_NOT_FOUND /
//     CANT_FORK) instead of a child that silently dies with SIGKILL.
//   - All pipes are created close-on-exec, so concurrently spawned children
//     never inherit each other's pipe ends (Godot can hang waiting for EOF);
//     on Windows every parent-side pipe end is made non-inheritable (Godot only
//     does it for stderr).
//   - Windows arguments use the CommandLineToArgvW quoting rules (embedded
//     quotes, trailing backslashes, tabs, empty args) in addition to Godot's
//     cmd.exe special characters.
//   - Windows exit status via WaitForSingleObject (a real exit code of 259
//     = STILL_ACTIVE no longer looks "running").
//   - Locale honours LC_ALL → LC_MESSAGES → LANG (POSIX precedence), strips
//     @modifier, maps C/POSIX to "en"; preferred locales read $LANGUAGE.
//     Windows uses GetUserDefaultLocaleName / GetUserPreferredUILanguages.
//   - /etc/os-release keys match exactly (Godot's contains() makes "NAME"
//     match PRETTY_NAME and "VERSION" match VERSION_ID).
//   - /proc/cpuinfo falls back to "Hardware"/"Processor"/"cpu model" (ARM,
//     MIPS) instead of returning "".
//   - meminfo "available" uses MemAvailable when the kernel provides it.
//   - Time-zone bias for negative offsets with minutes ("-0330") is correct
//     (Godot yields -150 instead of -210).
//   - Datetime strings parse 'T' or ' ', fractional seconds, 'Z' and ±HH:MM
//     offsets; local parse uses tm_isdst = -1 (FM used 0 → 1 h DST error).
//   - Windows delay_usec uses a high-resolution waitable timer when available
//     (Sleep(1) granularity is ~15.6 ms).
//
// Pure helpers (quoting, locale/os-release/cpuinfo/meminfo parsing, datetime
// parsing) are static so they are unit-tested on every OS.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/FileAccess.h>
#include <core/FileAccessPipe.h>
#include <core/PlatformPath.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <initializer_list>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
// <windows.h> comes from FileAccess.h
#include <process.h>
#else
#include <csignal>
#include <fcntl.h>
#include <pwd.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <sys/sysctl.h>
#endif
#if defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
#include <sys/sysctl.h>
#endif
extern char** environ;
#endif

namespace fm {

struct DateTimeInfo {
    int year = 1970;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int weekday = 0;
    bool dst = false;  // Godot OS::DateTime::dst
};

struct TimeZoneInfo {
    std::string name;
    int bias = 0;  // minutes east of UTC (Godot sign convention)
};

struct MemoryInfo {
    std::int64_t physical = -1;
    std::int64_t free = -1;
    std::int64_t available = -1;
    std::int64_t stack = -1;
};

class OS {
public:
    using ProcessID = std::int64_t;

    enum Error { OK = 0, FAILED, CANT_FORK, CANT_OPEN, CANT_CREATE, INVALID_PARAMETER, FILE_NOT_FOUND };
    enum StdHandleType { STD_HANDLE_INVALID, STD_HANDLE_CONSOLE, STD_HANDLE_FILE, STD_HANDLE_PIPE, STD_HANDLE_UNKNOWN };

    struct PipeProcess {
        Ref<FileAccessPipe> stdio;   // read child's stdout / write child's stdin
        Ref<FileAccessPipe> stderrPipe;
        ProcessID pid = -1;
        bool isValid() const { return pid > 0 && stdio && stderrPipe; }
    };

    static OS* getSingleton() {
        static OS instance;
        return &instance;
    }

    // ---- Identity -------------------------------------------------------------
    std::string getName() const {
#if defined(_WIN32)
        return "Windows";
#elif defined(__APPLE__)
        return "macOS";
#elif defined(__linux__)
        return "Linux";
#elif defined(__FreeBSD__)
        return "FreeBSD";
#elif defined(__NetBSD__)
        return "NetBSD";
#elif defined(__OpenBSD__)
        return "OpenBSD";
#else
        return "Unix";
#endif
    }

    std::string getArchitectureName() const {
#if defined(__x86_64) || defined(__x86_64__) || defined(_M_X64)
        return "x86_64";
#elif defined(__i386) || defined(__i386__) || defined(_M_IX86)
        return "x86_32";
#elif defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)  // FM fix: was __aarch64
        return "arm64";
#elif defined(__arm__) || defined(_M_ARM)
        return "arm32";
#elif defined(__riscv) && __riscv_xlen == 64
        return "rv64";
#elif defined(__powerpc64__)
        return "ppc64";
#elif defined(__loongarch64)
        return "loongarch64";
#elif defined(__wasm32__) || defined(__wasm__)
        return "wasm32";
#else
        return "unknown";
#endif
    }

    std::string getDistributionName() const {
#if defined(_WIN32)
        return "Windows";
#else
        std::string n = parseOsRelease(FileAccess::getFileAsString("/etc/os-release"), "NAME");
        if (!n.empty()) return n;
        struct utsname uts;
        return ::uname(&uts) == 0 ? std::string(uts.sysname) : std::string();
#endif
    }

    std::string getVersion() const {
#if defined(_WIN32)
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        auto fn = reinterpret_cast<RtlGetVersionFn>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")));
        OSVERSIONINFOW v = {};
        v.dwOSVersionInfoSize = sizeof(v);
        if (fn && fn(&v) == 0)
            return std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + "." +
                   std::to_string(v.dwBuildNumber);
        return "";
#else
        std::string v = parseOsRelease(FileAccess::getFileAsString("/etc/os-release"), "VERSION");
        if (!v.empty()) return v;
        struct utsname uts;
        return ::uname(&uts) == 0 ? std::string(uts.release) : std::string();
#endif
    }

    // ---- Ticks / time -----------------------------------------------------------
    // Monotonic microseconds (arbitrary epoch). Use getTicksUsecSinceStart()
    // for Godot's "since engine start" semantics.
    std::uint64_t getTicksUsec() const { return rawTicksUsec(); }
    std::uint64_t getTicksMsec() const { return getTicksUsec() / 1000; }
    std::uint64_t getTicksUsecSinceStart() const { return rawTicksUsec() - startTicks_; }

    std::uint64_t getUnixTimeUsec() const {
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                              std::chrono::system_clock::now().time_since_epoch())
                                              .count());
    }
    std::int64_t getUnixTime() const {
        return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    }
    // Godot OS::get_unix_time() (double seconds).
    double getUnixTimePrecise() const { return static_cast<double>(getUnixTimeUsec()) / 1000000.0; }

    DateTimeInfo getDateTime(bool pUtc = false) const {
#if defined(_WIN32)
        SYSTEMTIME st;
        if (pUtc) GetSystemTime(&st);
        else GetLocalTime(&st);
        TIME_ZONE_INFORMATION info;
        bool daylight = !pUtc && GetTimeZoneInformation(&info) == TIME_ZONE_ID_DAYLIGHT;
        return DateTimeInfo{st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wDayOfWeek, daylight};
#else
        std::time_t now = std::time(nullptr);
        std::tm t;
        if (pUtc) gmtime_r(&now, &t);
        else localtime_r(&now, &t);
        return fromTm(t);
#endif
    }

    TimeZoneInfo getTimeZoneInfo() const {
        TimeZoneInfo ret;
#if defined(_WIN32)
        TIME_ZONE_INFORMATION info;
        bool daylight = GetTimeZoneInformation(&info) == TIME_ZONE_ID_DAYLIGHT;
        ret.name = FileAccessDisk::fromWide(daylight ? info.DaylightName : info.StandardName);
        ret.bias = -static_cast<int>(info.Bias + (daylight ? info.DaylightBias : info.StandardBias));
#else
        std::time_t t = std::time(nullptr);
        std::tm lt;
        localtime_r(&t, &lt);
        char name[64];
        std::strftime(name, sizeof(name), "%Z", &lt);
        ret.name = name;
        char biasBuf[16];
        std::strftime(biasBuf, sizeof(biasBuf), "%z", &lt);
        ret.bias = parseIsoBias(biasBuf);
#endif
        return ret;
    }

    // Godot Time::get_datetime_string_from_system: "YYYY-MM-DDTHH:MM:SS".
    std::string getDateTimeString(bool pUtc = false, bool pUseSpace = false) const {
        return formatDateTime(getDateTime(pUtc), pUseSpace);
    }

    std::string getDateTimeStringFromUnixTime(std::int64_t pUnixTime, bool pUtc = false, bool pUseSpace = false) const {
        std::time_t t = static_cast<std::time_t>(pUnixTime);
        std::tm tmv{};
#if defined(_WIN32)
        if (pUtc) gmtime_s(&tmv, &t);
        else localtime_s(&tmv, &t);
#else
        if (pUtc) gmtime_r(&t, &tmv);
        else localtime_r(&t, &tmv);
#endif
        return formatDateTime(fromTm(tmv), pUseSpace);
    }

    // Accepts "YYYY-MM-DD", "YYYY-MM-DD[T ]HH:MM[:SS[.frac]]" with optional
    // "Z" / "±HH:MM" / "±HHMM". Strings with an explicit zone are absolute;
    // otherwise pUtc selects UTC vs local interpretation. Returns -1 on error.
    std::int64_t getUnixTimeFromDateTimeString(const std::string& pDateTime, bool pUtc = false) const {
        ParsedDateTime p;
        if (!parseDateTimeString(pDateTime, p)) return -1;
        if (p.hasZone || pUtc) {
            return unixFromCivil(p.year, p.month, p.day, p.hour, p.minute, p.second) - p.zoneOffsetMinutes * 60LL;
        }
        std::tm tmv{};
        tmv.tm_year = p.year - 1900;
        tmv.tm_mon = p.month - 1;
        tmv.tm_mday = p.day;
        tmv.tm_hour = p.hour;
        tmv.tm_min = p.minute;
        tmv.tm_sec = p.second;
        tmv.tm_isdst = -1;  // FM fix: let the C library decide DST
        return static_cast<std::int64_t>(std::mktime(&tmv));
    }

    void delayUsec(std::uint32_t pUsec) const {
#if defined(_WIN32)
        using CreateTimerExFn = HANDLE(WINAPI*)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
        static CreateTimerExFn createEx = reinterpret_cast<CreateTimerExFn>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateWaitableTimerExW")));
        if (createEx) {
            HANDLE t = createEx(nullptr, nullptr, 0x2 /*CREATE_WAITABLE_TIMER_HIGH_RESOLUTION*/, TIMER_ALL_ACCESS);
            if (t) {
                LARGE_INTEGER due;
                due.QuadPart = -static_cast<LONGLONG>(pUsec) * 10;  // relative, 100 ns units
                if (SetWaitableTimer(t, &due, 0, nullptr, nullptr, FALSE)) {
                    WaitForSingleObject(t, INFINITE);
                    CloseHandle(t);
                    return;
                }
                CloseHandle(t);
            }
        }
        Sleep(pUsec < 1000 ? 1 : pUsec / 1000);  // Godot fallback
#else
        struct timespec req = {static_cast<time_t>(pUsec / 1000000), static_cast<long>(pUsec % 1000000) * 1000};
        struct timespec rem;
        while (::nanosleep(&req, &rem) == -1 && errno == EINTR) req = rem;
#endif
    }

    // ---- Locale -----------------------------------------------------------------
    // Godot get_locale(): "ll" or "ll_CC" (no encoding/modifier).
    std::string getLocale() const {
#if defined(_WIN32)
        wchar_t buf[LOCALE_NAME_MAX_LENGTH] = {0};
        if (GetUserDefaultLocaleName(buf, LOCALE_NAME_MAX_LENGTH) > 0) {
            std::string l = FileAccessDisk::fromWide(buf);
            for (char& c : l)
                if (c == '-') c = '_';
            return normalizePosixLocale(l);
        }
        return "en";
#else
        for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
            const char* v = std::getenv(var);
            if (v && *v) return normalizePosixLocale(v);
        }
        return "en";
#endif
    }

    std::string getLocaleLanguage() const {
        std::string l = getLocale();
        std::size_t p = l.find_first_of("_-");
        return p == std::string::npos ? l : l.substr(0, p);
    }

    std::vector<std::string> getPreferredLocales() const {
        std::vector<std::string> out;
#if defined(_WIN32)
        ULONG num = 0, size = 0;
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num, nullptr, &size) && size > 0) {
            std::wstring buf(size, L'\0');
            if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &num, &buf[0], &size)) {
                for (const wchar_t* p = buf.c_str(); *p; p += std::wcslen(p) + 1) {
                    std::string l = FileAccessDisk::fromWide(p);
                    for (char& c : l)
                        if (c == '-') c = '_';
                    out.push_back(l);
                }
            }
        }
#else
        const char* lang = std::getenv("LANGUAGE");
        if (lang) out = parseLanguageList(lang);
#endif
        std::string cur = getLocale();
        if (std::find(out.begin(), out.end(), cur) == out.end()) out.insert(out.begin(), cur);
        return out;
    }

    // ---- Hardware -----------------------------------------------------------------
    int getProcessorCount() const {
        unsigned int n = std::thread::hardware_concurrency();
        return n > 0 ? static_cast<int>(n) : 1;
    }
    int getDefaultThreadPoolSize() const { return getProcessorCount(); }

    std::string getProcessorName() const {
        std::string name;
#if defined(_WIN32)
        name = readRegistryString(HKEY_LOCAL_MACHINE, L"Hardware\\Description\\System\\CentralProcessor\\0",
                                  L"ProcessorNameString");
#elif defined(__APPLE__)
        char buf[256] = {0};
        std::size_t len = sizeof(buf) - 1;
        if (::sysctlbyname("machdep.cpu.brand_string", buf, &len, nullptr, 0) == 0) name = buf;
        if (name.empty()) {
            len = sizeof(buf) - 1;
            if (::sysctlbyname("hw.model", buf, &len, nullptr, 0) == 0) name = buf;
        }
#elif defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
        int mib[2] = {CTL_HW, HW_MODEL};
        char buf[4096] = {0};
        std::size_t len = sizeof(buf) - 1;
        if (::sysctl(mib, 2, buf, &len, nullptr, 0) != -1) name = buf;
#else
        name = parseCpuInfoModelName(FileAccess::getFileAsString("/proc/cpuinfo"));
#endif
        if (name.empty()) name = getArchitectureName() + " processor";  // never empty
        return name;
    }

    std::string getModelName() const {
#if defined(_WIN32)
        std::string sys = trim(readRegistryString(HKEY_LOCAL_MACHINE, L"Hardware\\Description\\System\\BIOS",
                                                  L"SystemProductName"));
        if (!sys.empty() && path::toLowerAscii(sys) != "system product name") return sys;
        std::string board = trim(readRegistryString(HKEY_LOCAL_MACHINE, L"Hardware\\Description\\System\\BIOS",
                                                    L"BaseBoardProduct"));
        if (!board.empty() && path::toLowerAscii(board) != "base board product") return board;
        return "GenericDevice";
#elif defined(__APPLE__)
        char buf[256] = {0};
        std::size_t len = sizeof(buf) - 1;
        if (::sysctlbyname("hw.model", buf, &len, nullptr, 0) == 0) return buf;
        return "GenericDevice";
#else
        std::string m = trim(FileAccess::getFileAsString("/sys/devices/virtual/dmi/id/product_name"));
        return m.empty() ? "GenericDevice" : m;
#endif
    }

    MemoryInfo getMemoryInfo() const {
        MemoryInfo mi;
#if defined(_WIN32)
        MEMORYSTATUSEX ms = {};
        ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms)) {
            if (ms.ullTotalPhys) mi.physical = static_cast<std::int64_t>(ms.ullTotalPhys);
            if (ms.ullAvailPhys) mi.free = static_cast<std::int64_t>(ms.ullAvailPhys);
            if (ms.ullTotalPageFile) mi.available = static_cast<std::int64_t>(ms.ullTotalPageFile);  // commit limit
        }
        using StackLimitsFn = void(WINAPI*)(PULONG_PTR, PULONG_PTR);
        auto fn = reinterpret_cast<StackLimitsFn>(reinterpret_cast<void*>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetCurrentThreadStackLimits")));
        ULONG_PTR lo = 0, hi = 0;
        if (fn) fn(&lo, &hi);
        if (hi - lo) mi.stack = static_cast<std::int64_t>(hi - lo);
#else
#if defined(__APPLE__)
        std::int64_t phys = 0;
        std::size_t len = sizeof(phys);
        if (::sysctlbyname("hw.memsize", &phys, &len, nullptr, 0) == 0 && phys) mi.physical = phys;
#elif defined(__linux__)
        MemoryInfo parsed = parseMemInfo(FileAccess::getFileAsString("/proc/meminfo"));
        mi.physical = parsed.physical;
        mi.free = parsed.free;
        mi.available = parsed.available;
#else
        long pages = ::sysconf(_SC_PHYS_PAGES), psize = ::sysconf(_SC_PAGESIZE);
        if (pages > 0 && psize > 0) mi.physical = static_cast<std::int64_t>(pages) * psize;
#endif
        struct rlimit rl = {};
        if (::getrlimit(RLIMIT_STACK, &rl) == 0 && rl.rlim_cur != 0 && rl.rlim_cur != RLIM_INFINITY)
            mi.stack = static_cast<std::int64_t>(rl.rlim_cur);
#endif
        return mi;
    }

    // ---- User / environment ----------------------------------------------------
    std::string getUserName() const {
#if defined(_WIN32)
        wchar_t buf[257];
        DWORD n = 257;
        if (GetUserNameW(buf, &n)) return FileAccessDisk::fromWide(buf);
        const char* user = std::getenv("USERNAME");
        return user ? std::string(user) : "unknown";
#else
        const char* user = std::getenv("USER");
        if (user && *user) return user;
        struct passwd pw;
        struct passwd* res = nullptr;
        char buf[4096];
        if (::getpwuid_r(::getuid(), &pw, buf, sizeof(buf), &res) == 0 && res && res->pw_name) return res->pw_name;
        return "unknown";
#endif
    }

    bool hasEnvironment(const std::string& pVar) const {
#if defined(_WIN32)
        return GetEnvironmentVariableW(FileAccessDisk::wide(pVar).c_str(), nullptr, 0) > 0 ||
               GetLastError() != ERROR_ENVVAR_NOT_FOUND;
#else
        return std::getenv(pVar.c_str()) != nullptr;
#endif
    }

    std::string getEnvironment(const std::string& pVar) const {
#if defined(_WIN32)
        std::wstring w = FileAccessDisk::wide(pVar);
        DWORD n = GetEnvironmentVariableW(w.c_str(), nullptr, 0);
        if (n == 0) return "";
        std::wstring buf(n, L'\0');
        DWORD got = GetEnvironmentVariableW(w.c_str(), &buf[0], n);
        buf.resize(got);
        return FileAccessDisk::fromWide(buf.c_str());
#else
        const char* v = std::getenv(pVar.c_str());
        if (!v) return "";
        std::string s = v;
        return path::isValidUtf8(s) ? s : latin1ToUtf8(s);  // Godot: non-UTF-8 kept as Latin-1
#endif
    }

    std::string getEnv(const std::string& pKey, const std::string& pDefault = "") const {
        return hasEnvironment(pKey) ? getEnvironment(pKey) : pDefault;
    }

    static bool isValidEnvironmentName(const std::string& pVar) {
        return !pVar.empty() && pVar.find('=') == std::string::npos && pVar.find('\0') == std::string::npos;
    }

    bool setEnvironment(const std::string& pVar, const std::string& pValue) const {
        if (!isValidEnvironmentName(pVar)) return false;
#if defined(_WIN32)
        std::u16string var = path::utf8ToUtf16(pVar), val = path::utf8ToUtf16(pValue);
        if (var.size() + val.size() + 2 > 32767) return false;
        return SetEnvironmentVariableW(FileAccessDisk::wide(pVar).c_str(), FileAccessDisk::wide(pValue).c_str()) != 0;
#else
        return ::setenv(pVar.c_str(), pValue.c_str(), 1) == 0;
#endif
    }

    bool unsetEnvironment(const std::string& pVar) const {
        if (!isValidEnvironmentName(pVar)) return false;
#if defined(_WIN32)
        return SetEnvironmentVariableW(FileAccessDisk::wide(pVar).c_str(), nullptr) != 0;
#else
        return ::unsetenv(pVar.c_str()) == 0;
#endif
    }

    // Godot OS::expand_path (unix: ~ and $VAR; Windows: ~ / ~\ and %VAR%).
    std::string expandPath(const std::string& pPath) const {
#if defined(_WIN32)
        return expandWindowsPath(pPath, [this](const std::string& k) {
            return k == "HOME" ? getEnvironment("USERPROFILE") : getEnvironment(k);
        });
#else
        return path::expandPath(pPath, [this](const std::string& k) { return getEnvironment(k); });
#endif
    }

    std::string getCwd() const {
#if defined(_WIN32)
        DWORD n = GetCurrentDirectoryW(0, nullptr);
        std::wstring buf(n + 1, L'\0');
        GetCurrentDirectoryW(static_cast<DWORD>(buf.size()), &buf[0]);
        return path::stripWindowsLongPrefix(FileAccessDisk::fromWide(buf.c_str()));
#else
        std::vector<char> buf(1024);
        while (::getcwd(buf.data(), buf.size()) == nullptr) {
            if (errno != ERANGE || buf.size() > (1u << 20)) return ".";
            buf.resize(buf.size() * 2);
        }
        return buf.data();
#endif
    }

    Error setCwd(const std::string& pCwd) const {
#if defined(_WIN32)
        return SetCurrentDirectoryW(FileAccessDisk::wide(pCwd).c_str()) ? OK : CANT_OPEN;
#else
        return ::chdir(pCwd.c_str()) == 0 ? OK : CANT_OPEN;
#endif
    }

    std::string getExecutablePath() const {
#if defined(_WIN32)
        std::wstring buf(MAX_PATH, L'\0');
        for (;;) {  // FM: grow instead of Godot's fixed 4096
            DWORD n = GetModuleFileNameW(nullptr, &buf[0], static_cast<DWORD>(buf.size()));
            if (n == 0) return "";
            if (n < buf.size()) {
                buf.resize(n);
                break;
            }
            buf.resize(buf.size() * 2);
        }
        return path::stripWindowsLongPrefix(FileAccessDisk::fromWide(buf.c_str()));
#elif defined(__linux__)
        std::vector<char> buf(256);
        for (;;) {
            ssize_t len = ::readlink("/proc/self/exe", buf.data(), buf.size());
            if (len <= 0) return "";
            if (static_cast<std::size_t>(len) < buf.size()) return std::string(buf.data(), static_cast<std::size_t>(len));
            buf.resize(buf.size() * 2);
        }
#elif defined(__APPLE__)
        std::uint32_t size = 0;
        ::_NSGetExecutablePath(nullptr, &size);
        std::vector<char> buf(size + 1, 0);
        if (::_NSGetExecutablePath(buf.data(), &size) != 0) return "";
        char* real = ::realpath(buf.data(), nullptr);
        std::string out = real ? real : buf.data();
        std::free(real);
        return out;
#elif defined(__FreeBSD__)
        int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
        char buf[4096];
        std::size_t len = sizeof(buf);
        if (::sysctl(mib, 4, buf, &len, nullptr, 0) != 0) return "";
        return buf;
#elif defined(__NetBSD__)
        int mib[4] = {CTL_KERN, KERN_PROC_ARGS, -1, KERN_PROC_PATHNAME};
        char buf[4096];
        std::size_t len = sizeof(buf);
        if (::sysctl(mib, 4, buf, &len, nullptr, 0) != 0) return "";
        char* real = ::realpath(buf, nullptr);
        std::string out = real ? real : buf;
        std::free(real);
        return out;
#else
        return "";
#endif
    }

    std::string getTempPath() const {
#if defined(_WIN32)
        wchar_t buf[MAX_PATH + 2];
        DWORD n = GetTempPathW(MAX_PATH + 2, buf);
        if (n == 0 || n >= MAX_PATH + 2) return getEnvironment("APPDATA");
        wchar_t longBuf[32768];
        DWORD ln = GetLongPathNameW(buf, longBuf, 32768);  // Godot: avoid 8.3 "~" names
        std::string p = path::stripWindowsLongPrefix(FileAccessDisk::fromWide(ln > 0 && ln < 32768 ? longBuf : buf));
        while (p.size() > 3 && p.back() == '/') p.pop_back();
        return p;
#else
        const char* t = std::getenv("TMPDIR");  // FM: Godot hard-codes /tmp
        std::string p = (t && *t) ? t : "/tmp";
        while (p.size() > 1 && p.back() == '/') p.pop_back();
        return p;
#endif
    }

    int getProcessId() const {
#if defined(_WIN32)
        return _getpid();
#else
        return static_cast<int>(::getpid());
#endif
    }

    StdHandleType getStdHandleType(int pFd) const {
#if defined(_WIN32)
        HANDLE h = GetStdHandle(pFd == 0 ? STD_INPUT_HANDLE : (pFd == 1 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE));
        if (h == nullptr || h == INVALID_HANDLE_VALUE) return STD_HANDLE_INVALID;
        switch (GetFileType(h)) {
            case FILE_TYPE_CHAR: return STD_HANDLE_CONSOLE;
            case FILE_TYPE_DISK: return STD_HANDLE_FILE;
            case FILE_TYPE_PIPE: return STD_HANDLE_PIPE;
            default: return STD_HANDLE_UNKNOWN;
        }
#else
        struct stat st;
        if (::fstat(pFd, &st) < 0) return errno == EBADF ? STD_HANDLE_INVALID : STD_HANDLE_UNKNOWN;
        if (::isatty(pFd)) return STD_HANDLE_CONSOLE;
        if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) return STD_HANDLE_PIPE;
        if (S_ISREG(st.st_mode)) return STD_HANDLE_FILE;
        return STD_HANDLE_UNKNOWN;
#endif
    }

    // ---- Processes -------------------------------------------------------------
    Error execute(const std::string& pPath, const std::vector<std::string>& pArgs, std::string* rOutput = nullptr,
                  int* rExitCode = nullptr, bool pReadStderr = false, std::mutex* pOutputMutex = nullptr,
                  bool pOpenConsole = false) {
#if defined(_WIN32)
        std::wstring cmd = FileAccessDisk::wide(buildWindowsCommandLine(windowsExecPath(pPath), pArgs));
        STARTUPINFOEXW si = {};
        si.StartupInfo.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};
        HANDLE pipeH[2] = {nullptr, nullptr};
        HANDLE nul = INVALID_HANDLE_VALUE;
        std::vector<char> attrBuf;
        BOOL inherit = FALSE;
        DWORD flags = NORMAL_PRIORITY_CLASS | (pOpenConsole ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW);
        if (rOutput) {
            SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
            if (!CreatePipe(&pipeH[0], &pipeH[1], &sa, 0)) return CANT_FORK;
            SetHandleInformation(pipeH[0], HANDLE_FLAG_INHERIT, 0);
            si.StartupInfo.dwFlags |= STARTF_USESTDHANDLES;
            si.StartupInfo.hStdOutput = pipeH[1];
            if (pReadStderr) {
                si.StartupInfo.hStdError = pipeH[1];
            } else {
                nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
                si.StartupInfo.hStdError = nul;
            }
            si.StartupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            HANDLE list[2] = {pipeH[1], nul};
            DWORD count = (nul != INVALID_HANDLE_VALUE) ? 2 : 1;
            if (!setupHandleList(si, attrBuf, list, count)) {
                CloseHandle(pipeH[0]);
                CloseHandle(pipeH[1]);
                if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
                return CANT_FORK;
            }
            inherit = TRUE;
            flags |= EXTENDED_STARTUPINFO_PRESENT;
        }
        std::wstring cwd = windowsChildCwd();
        BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, inherit, flags, nullptr, cwd.c_str(),
                                 reinterpret_cast<LPSTARTUPINFOW>(&si), &pi);
        if (si.lpAttributeList) DeleteProcThreadAttributeList(si.lpAttributeList);
        if (rOutput) {
            CloseHandle(pipeH[1]);
            if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
        }
        if (!ok) {
            DWORD le = GetLastError();
            if (rOutput) CloseHandle(pipeH[0]);
            return (le == ERROR_FILE_NOT_FOUND || le == ERROR_PATH_NOT_FOUND) ? FILE_NOT_FOUND : CANT_FORK;
        }
        if (rOutput) {
            readChunkedOutput([&](char* buf, DWORD cap, DWORD* got) { return ReadFile(pipeH[0], buf, cap, got, nullptr) != 0; },
                              rOutput, pOutputMutex);
            CloseHandle(pipeH[0]);
        }
        WaitForSingleObject(pi.hProcess, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(pi.hProcess, &code);
        if (rExitCode) *rExitCode = static_cast<int>(code);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return OK;
#else
        Argv argv(pPath, pArgs);
        int out[2] = {-1, -1};
        if (rOutput && !makePipe(out)) return CANT_CREATE;
        int devNull = -1;
        if (rOutput && !pReadStderr) devNull = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        int status[2] = {-1, -1};
        if (!makePipe(status)) {
            closeAll({out[0], out[1], devNull});
            return CANT_CREATE;
        }
        pid_t pid = ::fork();
        if (pid < 0) {
            closeAll({out[0], out[1], devNull, status[0], status[1]});
            return CANT_FORK;
        }
        if (pid == 0) {
            if (rOutput) {
                ::dup2(out[1], STDOUT_FILENO);
                ::dup2(pReadStderr ? out[1] : devNull, STDERR_FILENO);
            }
            childExec(argv, status[1], false);
        }
        closeAll({out[1], devNull, status[1]});
        Error spawnErr = readExecStatus(status[0]);
        if (spawnErr != OK) {
            if (rOutput) ::close(out[0]);
            int st;
            waitPid(pid, &st, 0);
            return spawnErr;
        }
        if (rOutput) {
            readChunkedOutput(
                [&](char* buf, std::size_t cap, std::size_t* got) {
                    for (;;) {
                        ssize_t r = ::read(out[0], buf, cap);
                        if (r < 0 && errno == EINTR) continue;
                        *got = r > 0 ? static_cast<std::size_t>(r) : 0;
                        return r > 0;
                    }
                },
                rOutput, pOutputMutex);
            ::close(out[0]);
        }
        int st = 0;
        int res = waitPid(pid, &st, 0);
        if (rExitCode) *rExitCode = decodeStatus(st);
        return res ? FAILED : OK;
#endif
    }

    PipeProcess executeWithPipe(const std::string& pPath, const std::vector<std::string>& pArgs, bool pBlocking = true) {
        PipeProcess ret;
#if defined(_WIN32)
        std::wstring cmd = FileAccessDisk::wide(buildWindowsCommandLine(windowsExecPath(pPath), pArgs));
        HANDLE in[2] = {nullptr, nullptr}, out[2] = {nullptr, nullptr}, err[2] = {nullptr, nullptr};
        SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
        auto cleanup = [&]() {
            for (HANDLE h : {in[0], in[1], out[0], out[1], err[0], err[1]})
                if (h) CloseHandle(h);
        };
        if (!CreatePipe(&in[0], &in[1], &sa, 0) || !CreatePipe(&out[0], &out[1], &sa, 0) ||
            !CreatePipe(&err[0], &err[1], &sa, 0)) {
            cleanup();
            return ret;
        }
        // FM: every parent-side end is non-inheritable (Godot: stderr only).
        SetHandleInformation(in[1], HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out[0], HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(err[0], HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOEXW si = {};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags |= STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = in[0];
        si.StartupInfo.hStdOutput = out[1];
        si.StartupInfo.hStdError = err[1];
        std::vector<char> attrBuf;
        HANDLE list[3] = {in[0], out[1], err[1]};
        if (!setupHandleList(si, attrBuf, list, 3)) {
            cleanup();
            return ret;
        }
        PROCESS_INFORMATION pi = {};
        std::wstring cwd = windowsChildCwd();
        BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE,
                                 NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                                 cwd.c_str(), reinterpret_cast<LPSTARTUPINFOW>(&si), &pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
        CloseHandle(in[0]);
        CloseHandle(out[1]);
        CloseHandle(err[1]);
        in[0] = out[1] = err[1] = nullptr;
        if (!ok) {
            cleanup();
            return ret;
        }
        CloseHandle(pi.hThread);
        registerProcess(pi.dwProcessId, pi.hProcess);
        ret.stdio = makeRef(new FileAccessPipe());
        ret.stdio->openExisting(out[0], in[1], pBlocking);
        ret.stderrPipe = makeRef(new FileAccessPipe());
        ret.stderrPipe->openExisting(err[0], nullptr, pBlocking);
        ret.pid = pi.dwProcessId;
        return ret;
#else
        Argv argv(pPath, pArgs);
        int in[2] = {-1, -1}, out[2] = {-1, -1}, err[2] = {-1, -1}, status[2] = {-1, -1};
        if (!makePipe(in) || !makePipe(out) || !makePipe(err) || !makePipe(status)) {
            closeAll({in[0], in[1], out[0], out[1], err[0], err[1], status[0], status[1]});
            return ret;
        }
        pid_t pid = ::fork();
        if (pid < 0) {
            closeAll({in[0], in[1], out[0], out[1], err[0], err[1], status[0], status[1]});
            return ret;
        }
        if (pid == 0) {
            ::dup2(in[0], STDIN_FILENO);
            ::dup2(out[1], STDOUT_FILENO);
            ::dup2(err[1], STDERR_FILENO);
            childExec(argv, status[1], true);
        }
        closeAll({in[0], out[1], err[1], status[1]});
        if (readExecStatus(status[0]) != OK) {
            closeAll({in[1], out[0], err[0]});
            int st;
            waitPid(pid, &st, 0);
            return ret;
        }
        registerProcess(pid);
        ret.stdio = makeRef(new FileAccessPipe());
        ret.stdio->openExisting(out[0], in[1], pBlocking);
        ret.stderrPipe = makeRef(new FileAccessPipe());
        ret.stderrPipe->openExisting(err[0], -1, pBlocking);
        ret.pid = pid;
        return ret;
#endif
    }

    Error createProcess(const std::string& pPath, const std::vector<std::string>& pArgs, ProcessID* rChildId = nullptr,
                        bool pOpenConsole = false) {
#if defined(_WIN32)
        std::wstring cmd = FileAccessDisk::wide(buildWindowsCommandLine(windowsExecPath(pPath), pArgs));
        STARTUPINFOW si = {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};
        std::wstring cwd = windowsChildCwd();
        DWORD flags = NORMAL_PRIORITY_CLASS | (pOpenConsole ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW);
        if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, flags, nullptr, cwd.c_str(), &si, &pi)) {
            DWORD le = GetLastError();
            return (le == ERROR_FILE_NOT_FOUND || le == ERROR_PATH_NOT_FOUND) ? FILE_NOT_FOUND : CANT_FORK;
        }
        CloseHandle(pi.hThread);
        registerProcess(pi.dwProcessId, pi.hProcess);
        if (rChildId) *rChildId = pi.dwProcessId;
        return OK;
#else
        Argv argv(pPath, pArgs);
        int status[2] = {-1, -1};
        if (!makePipe(status)) return CANT_CREATE;
        pid_t pid = ::fork();
        if (pid < 0) {
            closeAll({status[0], status[1]});
            return CANT_FORK;
        }
        if (pid == 0) childExec(argv, status[1], true);
        ::close(status[1]);
        Error e = readExecStatus(status[0]);
        if (e != OK) {
            int st;
            waitPid(pid, &st, 0);
            return e;
        }
        registerProcess(pid);
        if (rChildId) *rChildId = pid;
        return OK;
#endif
    }

    Error kill(ProcessID pPid) {
#if defined(_WIN32)
        std::lock_guard<std::mutex> lock(processMutex_);
        auto it = processes_.find(pPid);
        BOOL ok = FALSE;
        if (it != processes_.end()) {
            ok = TerminateProcess(it->second.handle, 1);  // FM: non-zero (Godot reports 0 = success)
            if (ok) {
                WaitForSingleObject(it->second.handle, 5000);
                it->second.running = false;
                it->second.exitCode = 1;
            }
        } else {
            HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pPid));
            if (h) {
                ok = TerminateProcess(h, 1);
                CloseHandle(h);
            }
        }
        return ok ? OK : FAILED;
#else
        if (::kill(static_cast<pid_t>(pPid), SIGKILL) != 0) return INVALID_PARAMETER;
        int st = 0;
        std::lock_guard<std::mutex> lock(processMutex_);
        auto it = processes_.find(pPid);
        if (it != processes_.end() && it->second.running) {
            if (waitPid(static_cast<pid_t>(pPid), &st, 0) == 0) {  // avoid zombie
                it->second.running = false;
                it->second.exitCode = decodeStatus(st);
            }
        } else if (it == processes_.end()) {
            waitPid(static_cast<pid_t>(pPid), &st, WNOHANG);
        }
        return OK;
#endif
    }

    bool isProcessRunning(ProcessID pPid) const {
        std::lock_guard<std::mutex> lock(processMutex_);
        int code = 0;
        return checkRunning(pPid, &code);
    }

    // -1 while running or for unknown processes.
    int getProcessExitCode(ProcessID pPid) const {
        std::lock_guard<std::mutex> lock(processMutex_);
        auto it = processes_.find(pPid);
        if (it == processes_.end()) return -1;
        int code = 0;
        if (checkRunning(pPid, &code)) return -1;
        return code;
    }

    // ======================================================================
    // Pure helpers (tested on every OS)
    // ======================================================================

    // CommandLineToArgvW-compatible quoting + Godot's cmd.exe specials.
    static std::string quoteWindowsArgument(const std::string& pArg) {
        static const char* kSpecial = " \t\n\v\"&()[]{}^=;!'+,`~";
        if (!pArg.empty() && pArg.find_first_of(kSpecial) == std::string::npos) return pArg;
        std::string out = "\"";
        for (std::size_t i = 0;; ++i) {
            std::size_t backslashes = 0;
            while (i < pArg.size() && pArg[i] == '\\') {
                ++i;
                ++backslashes;
            }
            if (i == pArg.size()) {
                out.append(backslashes * 2, '\\');
                break;
            }
            if (pArg[i] == '"') {
                out.append(backslashes * 2 + 1, '\\');
                out.push_back('"');
            } else {
                out.append(backslashes, '\\');
                out.push_back(pArg[i]);
            }
        }
        out.push_back('"');
        return out;
    }

    static std::string buildWindowsCommandLine(const std::string& pPath, const std::vector<std::string>& pArgs) {
        std::string cmd = quoteWindowsArgument(pPath);
        for (const std::string& a : pArgs) cmd += " " + quoteWindowsArgument(a);
        return cmd;
    }

    // "en_US.UTF-8@euro" → "en_US"; "C"/"POSIX"/"" → "en".
    static std::string normalizePosixLocale(const std::string& pRaw) {
        std::string l = pRaw;
        std::size_t cut = l.find_first_of(".@");
        if (cut != std::string::npos) l = l.substr(0, cut);
        if (l.empty() || l == "C" || l == "POSIX") return "en";
        return l;
    }

    // $LANGUAGE "si_LK:en_GB:en" → normalised, de-duplicated list.
    static std::vector<std::string> parseLanguageList(const std::string& pList) {
        std::vector<std::string> out;
        std::size_t start = 0;
        while (start <= pList.size()) {
            std::size_t c = pList.find(':', start);
            std::string item = pList.substr(start, c == std::string::npos ? std::string::npos : c - start);
            start = (c == std::string::npos) ? pList.size() + 1 : c + 1;
            if (item.empty()) continue;
            item = normalizePosixLocale(item);
            if (std::find(out.begin(), out.end(), item) == out.end()) out.push_back(item);
        }
        return out;
    }

    // Exact-key /etc/os-release lookup, quotes removed.
    static std::string parseOsRelease(const std::string& pContent, const std::string& pKey) {
        std::size_t pos = 0;
        while (pos < pContent.size()) {
            std::size_t eol = pContent.find('\n', pos);
            std::string line = pContent.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
            pos = (eol == std::string::npos) ? pContent.size() : eol + 1;
            line = trim(line);
            if (line.empty() || line[0] == '#') continue;
            std::size_t eq = line.find('=');
            if (eq == std::string::npos || line.substr(0, eq) != pKey) continue;
            std::string v = trim(line.substr(eq + 1));
            if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
                v = v.substr(1, v.size() - 2);
            return v;
        }
        return "";
    }

    static std::string parseCpuInfoModelName(const std::string& pContent) {
        std::string fallback;
        std::size_t pos = 0;
        while (pos < pContent.size()) {
            std::size_t eol = pContent.find('\n', pos);
            std::string line = pContent.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
            pos = (eol == std::string::npos) ? pContent.size() : eol + 1;
            std::size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string key = path::toLowerAscii(trim(line.substr(0, colon)));
            std::string val = trim(line.substr(colon + 1));
            if (val.empty()) continue;
            if (key == "model name") return val;
            if (fallback.empty() && (key == "hardware" || key == "cpu model" || key == "processor") &&
                !(val.find_first_not_of("0123456789") == std::string::npos))  // "processor : 0" is an index
                fallback = val;
        }
        return fallback;
    }

    static MemoryInfo parseMemInfo(const std::string& pContent) {
        MemoryInfo mi;
        std::int64_t total = 0, mfree = 0, avail = -1, sfree = 0;
        std::size_t pos = 0;
        while (pos < pContent.size()) {
            std::size_t eol = pContent.find('\n', pos);
            std::string line = pContent.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
            pos = (eol == std::string::npos) ? pContent.size() : eol + 1;
            std::size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string key = line.substr(0, colon);
            long long kb = std::atoll(line.c_str() + colon + 1);
            if (key == "MemTotal") total = kb * 1024;
            else if (key == "MemFree") mfree = kb * 1024;
            else if (key == "MemAvailable") avail = kb * 1024;
            else if (key == "SwapFree") sfree = kb * 1024;
        }
        if (total) mi.physical = total;
        if (mfree) mi.free = mfree;
        std::int64_t a = (avail >= 0 ? avail : mfree) + sfree;
        if (a) mi.available = a;
        return mi;
    }

    // Godot OS_Windows::expand_path: "~" → USERPROFILE (via "HOME" lookup),
    // %VAR% expanded when set, kept verbatim otherwise.
    static std::string expandWindowsPath(const std::string& pPath,
                                         const std::function<std::string(const std::string&)>& pGetEnv) {
        std::string p = pPath;
        if (path::beginsWith(p, "~/") || path::beginsWith(p, "~\\") || p == "~") {
            std::string home = pGetEnv("HOME");
            if (!home.empty()) p = home + p.substr(1);
        }
        std::size_t pos = 0;
        for (;;) {
            std::size_t left = p.find('%', pos);
            if (left == std::string::npos) break;
            std::size_t right = p.find('%', left + 1);
            if (right == std::string::npos) break;
            std::string var = p.substr(left + 1, right - left - 1);
            if (var.empty()) {
                pos = right + 1;
                continue;
            }
            std::string val = pGetEnv(var);
            if (!val.empty()) {
                p = p.substr(0, left) + val + p.substr(right + 1);
                pos = left + val.size();
            } else {
                pos = right + 1;
            }
        }
        return p;
    }

    struct ParsedDateTime {
        int year = 1970, month = 1, day = 1, hour = 0, minute = 0, second = 0;
        bool hasZone = false;
        int zoneOffsetMinutes = 0;
    };

    static bool parseDateTimeString(const std::string& s, ParsedDateTime& r) {
        r = ParsedDateTime{};
        std::size_t i = 0;
        auto num = [&](int digits, int& out) {
            int v = 0;
            for (int d = 0; d < digits; ++d) {
                if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
                v = v * 10 + (s[i++] - '0');
            }
            out = v;
            return true;
        };
        auto expect = [&](char c) {
            if (i < s.size() && s[i] == c) {
                ++i;
                return true;
            }
            return false;
        };
        while (i < s.size() && s[i] == ' ') ++i;
        bool neg = expect('-');
        if (!num(4, r.year) || !expect('-') || !num(2, r.month) || !expect('-') || !num(2, r.day)) return false;
        if (neg) r.year = -r.year;
        if (r.month < 1 || r.month > 12 || r.day < 1 || r.day > daysInMonth(r.year, r.month)) return false;
        if (i < s.size() && (s[i] == 'T' || s[i] == 't' || s[i] == ' ')) {
            ++i;
            if (!num(2, r.hour) || !expect(':') || !num(2, r.minute)) return false;
            if (expect(':')) {
                if (!num(2, r.second)) return false;
                if (expect('.') || expect(',')) {
                    while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
                }
            }
            if (r.hour > 23 || r.minute > 59 || r.second > 60) return false;
            if (expect('Z') || expect('z')) {
                r.hasZone = true;
            } else if (i < s.size() && (s[i] == '+' || s[i] == '-')) {
                int sign = s[i++] == '-' ? -1 : 1;
                int zh = 0, zm = 0;
                if (!num(2, zh)) return false;
                expect(':');
                if (i < s.size()) {
                    if (!num(2, zm)) return false;
                }
                r.hasZone = true;
                r.zoneOffsetMinutes = sign * (zh * 60 + zm);
            }
        }
        while (i < s.size() && s[i] == ' ') ++i;
        return i == s.size();
    }

    static bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
    static int daysInMonth(int y, int m) {
        static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        return (m == 2 && isLeap(y)) ? 29 : d[m - 1];
    }
    // Howard Hinnant's days_from_civil (proleptic Gregorian, any year).
    static std::int64_t unixFromCivil(int y, int m, int d, int hh, int mm, int ss) {
        y -= m <= 2;
        const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
        const unsigned yoe = static_cast<unsigned>(y - era * 400);
        const unsigned doy = (153u * static_cast<unsigned>(m + (m > 2 ? -3 : 9)) + 2u) / 5u + static_cast<unsigned>(d) - 1u;
        const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        const std::int64_t days = era * 146097 + static_cast<std::int64_t>(doe) - 719468;
        return days * 86400 + hh * 3600 + mm * 60 + ss;
    }

    // "+0530" / "-0330" → minutes. FM fix: Godot computes hour*60 - minutes
    // for negative biases, but C++ '%' already keeps the sign, so "-0330"
    // became -150 instead of -210.
    static int parseIsoBias(const std::string& pBias) {
        int bias = std::atoi(pBias.c_str());
        return (bias / 100) * 60 + (bias % 100);
    }

    static std::string formatDateTime(const DateTimeInfo& dt, bool pUseSpace) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d%c%02d:%02d:%02d", dt.year, dt.month, dt.day,
                      pUseSpace ? ' ' : 'T', dt.hour, dt.minute, dt.second);
        return buf;
    }

    static std::string latin1ToUtf8(const std::string& s) {
        std::string out;
        out.reserve(s.size() * 2);
        for (unsigned char c : s) {
            if (c < 0x80) {
                out.push_back(static_cast<char>(c));
            } else {
                out.push_back(static_cast<char>(0xC0 | (c >> 6)));
                out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
        }
        return out;
    }

    static std::string trim(const std::string& s) {
        std::size_t b = s.find_first_not_of(" \t\r\n");
        if (b == std::string::npos) return "";
        std::size_t e = s.find_last_not_of(" \t\r\n");
        return s.substr(b, e - b + 1);
    }

    // Godot's Windows chunk reader: append whole lines as they arrive; bytes
    // after the last '\n' wait for the next chunk. Templated on the read call.
    template <typename ReadFn>
    static void readChunkedOutput(ReadFn&& pRead, std::string* rOut, std::mutex* pMutex) {
        const std::size_t CHUNK = 4096;
        std::vector<char> bytes;
        std::size_t inBuffer = 0;
        for (;;) {
            bytes.resize(inBuffer + CHUNK);
#if defined(_WIN32)
            DWORD got = 0;
            if (!pRead(bytes.data() + inBuffer, static_cast<DWORD>(CHUNK), &got) || got == 0) break;
#else
            std::size_t got = 0;
            if (!pRead(bytes.data() + inBuffer, CHUNK, &got) || got == 0) break;
#endif
            std::size_t total = inBuffer + got;
            std::size_t nl = std::string::npos;
            for (std::size_t k = total; k > inBuffer; --k)
                if (bytes[k - 1] == '\n') {
                    nl = k - 1;
                    break;
                }
            if (nl == std::string::npos) {
                inBuffer = total;
                continue;
            }
            appendDecoded(bytes.data(), nl + 1, rOut, pMutex);
            inBuffer = total - (nl + 1);
            std::memmove(bytes.data(), bytes.data() + nl + 1, inBuffer);
        }
        if (inBuffer > 0) appendDecoded(bytes.data(), inBuffer, rOut, pMutex);
    }

    static void appendDecoded(const char* p, std::size_t n, std::string* rOut, std::mutex* pMutex) {
        std::string chunk(p, n);
        if (!path::isValidUtf8(chunk)) {
#if defined(_WIN32)
            int wn = MultiByteToWideChar(CP_ACP, 0, p, static_cast<int>(n), nullptr, 0);
            if (wn > 0) {
                std::wstring w(static_cast<std::size_t>(wn), L'\0');
                MultiByteToWideChar(CP_ACP, 0, p, static_cast<int>(n), &w[0], wn);
                chunk = path::utf16ToUtf8(w.data(), w.size());
            }
#else
            chunk = latin1ToUtf8(chunk);
#endif
        }
        if (pMutex) pMutex->lock();
        *rOut += chunk;
        if (pMutex) pMutex->unlock();
    }

private:
    OS() : startTicks_(rawTicksUsec()) {}

    static std::uint64_t rawTicksUsec() {
#if defined(_WIN32)
        static const LONGLONG freq = [] {
            LARGE_INTEGER f;
            QueryPerformanceFrequency(&f);
            return f.QuadPart;
        }();
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        // Godot: split divide avoids overflow of ticks * 1e6.
        std::uint64_t ticks = static_cast<std::uint64_t>(now.QuadPart);
        std::uint64_t f = static_cast<std::uint64_t>(freq);
        return (ticks / f) * 1000000ULL + ((ticks % f) * 1000000ULL) / f;
#elif defined(__APPLE__)
        static const double scale = [] {
            mach_timebase_info_data_t info;
            mach_timebase_info(&info);
            return (static_cast<double>(info.numer) / static_cast<double>(info.denom)) / 1000.0;
        }();
        return static_cast<std::uint64_t>(mach_absolute_time() * scale);
#else
#if defined(CLOCK_MONOTONIC_RAW)
        const clockid_t clk = CLOCK_MONOTONIC_RAW;
#else
        const clockid_t clk = CLOCK_MONOTONIC;
#endif
        struct timespec ts = {0, 0};
        ::clock_gettime(clk, &ts);
        return static_cast<std::uint64_t>(ts.tv_sec) * 1000000ULL + static_cast<std::uint64_t>(ts.tv_nsec) / 1000ULL;
#endif
    }

    static DateTimeInfo fromTm(const std::tm& t) {
        return DateTimeInfo{t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, t.tm_wday,
                            t.tm_isdst > 0};
    }

    struct ProcessInfo {
        bool running = true;
        int exitCode = -1;
#if defined(_WIN32)
        HANDLE handle = nullptr;
#endif
    };

#if defined(_WIN32)
    void registerProcess(ProcessID pid, HANDLE h) {
        std::lock_guard<std::mutex> lock(processMutex_);
        auto it = processes_.find(pid);
        if (it != processes_.end() && it->second.handle) CloseHandle(it->second.handle);  // PID reuse
        ProcessInfo pi;
        pi.handle = h;
        processes_[pid] = pi;
    }

    bool checkRunning(ProcessID pid, int* rCode) const {
        auto it = processes_.find(pid);
        if (it == processes_.end()) return false;
        ProcessInfo& info = it->second;
        if (!info.running) {
            *rCode = info.exitCode;
            return false;
        }
        if (WaitForSingleObject(info.handle, 0) == WAIT_TIMEOUT) return true;
        DWORD code = 0;
        GetExitCodeProcess(info.handle, &code);
        info.running = false;
        info.exitCode = static_cast<int>(code);
        *rCode = info.exitCode;
        return false;
    }

    static std::string windowsExecPath(const std::string& p) {
        if (!path::isAbsolutePath(p)) return p;
        std::string s = path::simplifyPath(p);
        for (char& c : s)
            if (c == '/') c = '\\';
        return s;  // CreateProcess does not accept "\\?\" in the command line
    }

    // Godot: GetShortPathNameW when the cwd is >= MAX_PATH (CreateProcess limit).
    static std::wstring windowsChildCwd() {
        DWORD n = GetCurrentDirectoryW(0, nullptr);
        std::wstring cwd(n + 1, L'\0');
        DWORD got = GetCurrentDirectoryW(static_cast<DWORD>(cwd.size()), &cwd[0]);
        cwd.resize(got);
        if (cwd.size() >= MAX_PATH) {
            DWORD sn = GetShortPathNameW(cwd.c_str(), nullptr, 0);
            if (sn > 0) {
                std::wstring s(sn, L'\0');
                DWORD sg = GetShortPathNameW(cwd.c_str(), &s[0], sn);
                s.resize(sg);
                if (!s.empty()) return s;
            }
        }
        return cwd;
    }

    static bool setupHandleList(STARTUPINFOEXW& si, std::vector<char>& rBuf, HANDLE* pHandles, DWORD pCount) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        rBuf.resize(size);
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(rBuf.data());
        if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) {
            si.lpAttributeList = nullptr;
            return false;
        }
        if (!UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, pHandles,
                                       sizeof(HANDLE) * pCount, nullptr, nullptr)) {
            DeleteProcThreadAttributeList(si.lpAttributeList);
            si.lpAttributeList = nullptr;
            return false;
        }
        return true;
    }

    static std::string readRegistryString(HKEY root, const wchar_t* key, const wchar_t* value) {
        HKEY h;
        if (RegOpenKeyExW(root, key, 0, KEY_QUERY_VALUE, &h) != ERROR_SUCCESS) return "";
        wchar_t buf[512] = {0};
        DWORD len = sizeof(buf) - sizeof(wchar_t);
        DWORD type = REG_SZ;
        std::string out;
        if (RegQueryValueExW(h, value, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &len) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ)) {
            buf[len / sizeof(wchar_t)] = 0;
            out = trim(FileAccessDisk::fromWide(buf));
        }
        RegCloseKey(h);
        return out;
    }
#else
    // argv prepared before fork(): the child must not allocate.
    struct Argv {
        std::vector<std::string> storage;
        std::vector<char*> ptrs;
        Argv(const std::string& pPath, const std::vector<std::string>& pArgs) {
            storage.reserve(pArgs.size() + 1);
            storage.push_back(pPath);
            for (const auto& a : pArgs) storage.push_back(a);
            for (auto& s : storage) ptrs.push_back(&s[0]);
            ptrs.push_back(nullptr);
        }
    };

    static bool makePipe(int fds[2]) {
#if defined(__linux__) || defined(__FreeBSD__) || defined(__NetBSD__) || defined(__OpenBSD__)
        return ::pipe2(fds, O_CLOEXEC) == 0;
#else
        if (::pipe(fds) != 0) return false;
        ::fcntl(fds[0], F_SETFD, FD_CLOEXEC);
        ::fcntl(fds[1], F_SETFD, FD_CLOEXEC);
        return true;
#endif
    }

    static void closeAll(std::initializer_list<int> fds) {
        for (int fd : fds)
            if (fd >= 0) ::close(fd);
    }

    // Runs in the forked child: async-signal-safe calls only.
    [[noreturn]] static void childExec(const Argv& argv, int statusFd, bool newSession) {
        if (newSession) ::setsid();  // Godot: detach from our session
        struct sigaction sa;
        std::memset(&sa, 0, sizeof(sa));
        sa.sa_handler = SIG_DFL;
        ::sigaction(SIGPIPE, &sa, nullptr);  // SIG_IGN would survive exec
        sigset_t empty;
        sigemptyset(&empty);
        ::sigprocmask(SIG_SETMASK, &empty, nullptr);
        ::execvp(argv.ptrs[0], argv.ptrs.data());
        int e = errno;
        ssize_t w;
        do {
            w = ::write(statusFd, &e, sizeof(e));
        } while (w < 0 && errno == EINTR);
        ::_exit(127);
    }

    // EOF (exec succeeded, CLOEXEC closed the pipe) → OK; an int → errno.
    static Error readExecStatus(int fd) {
        int e = 0;
        ssize_t r;
        do {
            r = ::read(fd, &e, sizeof(e));
        } while (r < 0 && errno == EINTR);
        ::close(fd);
        if (r == static_cast<ssize_t>(sizeof(e))) return (e == ENOENT || e == ENOTDIR) ? FILE_NOT_FOUND : CANT_FORK;
        return OK;
    }

    static int waitPid(pid_t pid, int* status, int options, pid_t* rPid = nullptr) {
        for (;;) {
            pid_t r = ::waitpid(pid, status, options);
            if (r != -1) {
                if (rPid) *rPid = r;
                return 0;
            }
            if (errno == EINTR) continue;
            return errno;
        }
    }

    static int decodeStatus(int st) {
        if (WIFEXITED(st)) return WEXITSTATUS(st);
        if (WIFSIGNALED(st)) return 128 + WTERMSIG(st);  // FM: shell convention (Godot: raw status)
        return st;
    }

    void registerProcess(ProcessID pid) {
        std::lock_guard<std::mutex> lock(processMutex_);
        processes_[pid] = ProcessInfo{};
    }

    bool checkRunning(ProcessID pid, int* rCode) const {
        auto it = processes_.find(pid);
        if (it != processes_.end() && !it->second.running) {
            *rCode = it->second.exitCode;
            return false;
        }
        pid_t got = -1;
        int st = 0;
        int res = waitPid(static_cast<pid_t>(pid), &st, WNOHANG, &got);
        if (res == 0 && got == 0) return true;  // still running
        if (res != 0) return false;             // not our child / already reaped
        *rCode = decodeStatus(st);
        if (it != processes_.end()) {
            it->second.running = false;
            it->second.exitCode = *rCode;
        }
        return false;
    }
#endif

    std::uint64_t startTicks_ = 0;
    mutable std::mutex processMutex_;
    mutable std::map<ProcessID, ProcessInfo> processes_;
};

}  // namespace fm
