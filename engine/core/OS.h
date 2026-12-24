// ============================================================================
// FM Engine — Core: OS (ported from Godot core/os/os.h, MIT)
// ----------------------------------------------------------------------------
// Platform OS abstraction: ticks, time, datetime, locale, processor info,
// and environment, ported from Godot's OS singleton, adapted to FM Engine.
//
//   OS    — a platform abstraction providing:
//           - Tick counters (usec, msec, perf)
//           - Date/time conversion (unix time, datetime strings, dicts)
//           - Locale and preferred locales
//           - Processor count/name, thread pool size
//           - User name, environment variables
//           - Singleton access
//
// Design notes (from Godot):
//   - get_singleton() returns the global OS instance.
//   - Ticks are monotonic (get_ticks_usec / get_ticks_msec).
//   - DateTime dict: year, month, day, hour, minute, second, weekday.
//
// FM Engine adaptation:
//   - Uses std::chrono for tick/time measurement.
//   - Uses std::localtime / std::gmtime for datetime conversion.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

namespace fm {

struct DateTimeInfo {
    int year = 1970;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int weekday = 0;
};

class OS {
public:
    static OS* getSingleton() {
        static OS instance;
        return &instance;
    }

    std::uint64_t getTicksUsec() const {
        return std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    std::uint64_t getTicksMsec() const {
        return getTicksUsec() / 1000;
    }
    std::uint64_t getUnixTimeUsec() const {
        return std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }
    std::int64_t getUnixTime() const {
        return std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    DateTimeInfo getDateTime(bool pUtc = false) const {
        std::time_t now = std::time(nullptr);
        std::tm tm_info;
        if (pUtc) gmtime_r(&now, &tm_info);
        else localtime_r(&now, &tm_info);
        return DateTimeInfo{tm_info.tm_year + 1900, tm_info.tm_mon + 1,
                            tm_info.tm_mday, tm_info.tm_hour,
                            tm_info.tm_min, tm_info.tm_sec, tm_info.tm_wday};
    }

    std::string getDateTimeString(bool pUtc = false, bool pUseSpace = false) const {
        auto dt = getDateTime(pUtc);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                      dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
        return buf;
    }

    std::string getDateTimeStringFromUnixTime(std::int64_t pUnixTime,
                                              bool pUtc = false) const {
        std::time_t t = static_cast<std::time_t>(pUnixTime);
        std::tm tm_info;
        if (pUtc) gmtime_r(&t, &tm_info);
        else localtime_r(&t, &tm_info);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                      tm_info.tm_year + 1900, tm_info.tm_mon + 1,
                      tm_info.tm_mday, tm_info.tm_hour,
                      tm_info.tm_min, tm_info.tm_sec);
        return buf;
    }

    std::int64_t getUnixTimeFromDateTimeString(const std::string& pDateTime) const {
        std::tm tm_info = {};
        std::sscanf(pDateTime.c_str(), "%d-%d-%d %d:%d:%d",
                    &tm_info.tm_year, &tm_info.tm_mon, &tm_info.tm_mday,
                    &tm_info.tm_hour, &tm_info.tm_min, &tm_info.tm_sec);
        tm_info.tm_year -= 1900;
        tm_info.tm_mon -= 1;
        return std::mktime(&tm_info);
    }

    std::string getLocale() const {
        const char* locale = std::getenv("LANG");
        if (locale) {
            std::string lang(locale);
            auto pos = lang.find('.');
            if (pos != std::string::npos) lang = lang.substr(0, pos);
            auto us = lang.find('_');
            if (us != std::string::npos) lang = lang.substr(0, us);
            return lang;
        }
        return "en";
    }

    std::string getLocaleLanguage() const {
        std::string locale = getLocale();
        auto pos = locale.find('-');
        return pos != std::string::npos ? locale.substr(0, pos) : locale;
    }

    std::vector<std::string> getPreferredLocales() const {
        return {getLocale()};
    }

    int getProcessorCount() const {
        unsigned int n = std::thread::hardware_concurrency();
        return n > 0 ? static_cast<int>(n) : 1;
    }

    std::string getProcessorName() const { return "FM Engine"; }
    int getDefaultThreadPoolSize() const { return getProcessorCount(); }

    std::string getUserName() const {
        const char* user = std::getenv("USER");
        if (!user) user = std::getenv("USERNAME");
        return user ? std::string(user) : "unknown";
    }

    std::string getEnv(const std::string& pKey,
                       const std::string& pDefault = "") const {
        const char* val = std::getenv(pKey.c_str());
        return val ? std::string(val) : pDefault;
    }

    std::string getArchitectureName() const {
#if defined(__x86_64) || defined(_M_X64)
        return "x86_64";
#elif defined(__i386) || defined(_M_IX86)
        return "x86_32";
#elif defined(__aarch64) || defined(_M_ARM64)
        return "arm64";
#elif defined(__arm__) || defined(_M_ARM)
        return "arm32";
#elif defined(__wasm__)
        return "wasm32";
#else
        return "unknown";
#endif
    }

private:
    OS() = default;
};

}  // namespace fm
