// ============================================================================
// FM Engine — Core: Time (ported from Godot core/os/time.h, MIT)
// ----------------------------------------------------------------------------
// Date/time conversion utilities, ported from Godot's Time class,
// adapted to FM Engine.
//
//   Time    — provides conversions between:
//             - Unix time (int64 seconds)
//             - DateTime dicts (year, month, day, hour, minute, second)
//             - DateTime strings ("YYYY-MM-DD HH:MM:SS")
//             - System time
//
// Design notes (from Godot):
//   - get_datetime_dict_from_unix_time / get_unix_time_from_datetime_dict
//   - get_datetime_string_from_unix_time / get_unix_time_from_datetime_string
//   - get_datetime_dict_from_system / get_unix_time_from_system
//   - Weekday support (0 = Sunday)
//
// FM Engine adaptation:
//   - Uses std::tm / std::mktime / std::localtime / std::gmtime.
//   - Header-only, no singleton required.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

namespace fm {

struct TimeDateTime {
    int year = 1970;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int weekday = 0;
};

class Time {
public:
    Time() = default;

    TimeDateTime getDateTimeDictFromUnixTime(std::int64_t pUnixTime,
                                             bool pUtc = false) const {
        std::time_t t = static_cast<std::time_t>(pUnixTime);
        std::tm tm_info;
        if (pUtc) gmtime_r(&t, &tm_info);
        else localtime_r(&t, &tm_info);
        return TimeDateTime{tm_info.tm_year + 1900, tm_info.tm_mon + 1,
                            tm_info.tm_mday, tm_info.tm_hour,
                            tm_info.tm_min, tm_info.tm_sec, tm_info.tm_wday};
    }

    std::int64_t getUnixTimeFromDateTimeDict(const TimeDateTime& pDateTime,
                                             bool pUtc = false) const {
        std::tm tm_info = {};
        tm_info.tm_year = pDateTime.year - 1900;
        tm_info.tm_mon = pDateTime.month - 1;
        tm_info.tm_mday = pDateTime.day;
        tm_info.tm_hour = pDateTime.hour;
        tm_info.tm_min = pDateTime.minute;
        tm_info.tm_sec = pDateTime.second;
        tm_info.tm_isdst = -1;
        return static_cast<std::int64_t>(std::mktime(&tm_info));
    }

    std::string getDateTimeStringFromUnixTime(std::int64_t pUnixTime,
                                              bool pUtc = false,
                                              bool pUseSpace = false) const {
        auto dt = getDateTimeDictFromUnixTime(pUnixTime, pUtc);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d%c%02d:%02d:%02d",
                      dt.year, dt.month, dt.day,
                      pUseSpace ? ' ' : 'T',
                      dt.hour, dt.minute, dt.second);
        return buf;
    }

    std::int64_t getUnixTimeFromDateTimeString(const std::string& pDateTime) const {
        std::tm tm_info = {};
        int y, mo, d, h, mi, s;
        if (std::sscanf(pDateTime.c_str(), "%d-%d-%d %d:%d:%d",
                        &y, &mo, &d, &h, &mi, &s) >= 6 ||
            std::sscanf(pDateTime.c_str(), "%d-%d-%dT%d:%d:%d",
                        &y, &mo, &d, &h, &mi, &s) >= 6) {
            tm_info.tm_year = y - 1900;
            tm_info.tm_mon = mo - 1;
            tm_info.tm_mday = d;
            tm_info.tm_hour = h;
            tm_info.tm_min = mi;
            tm_info.tm_sec = s;
            tm_info.tm_isdst = -1;
            return static_cast<std::int64_t>(std::mktime(&tm_info));
        }
        return 0;
    }

    TimeDateTime getDateTimeDictFromSystem(bool pUtc = false) const {
        std::time_t now = std::time(nullptr);
        std::tm tm_info;
        if (pUtc) gmtime_r(&now, &tm_info);
        else localtime_r(&now, &tm_info);
        return TimeDateTime{tm_info.tm_year + 1900, tm_info.tm_mon + 1,
                            tm_info.tm_mday, tm_info.tm_hour,
                            tm_info.tm_min, tm_info.tm_sec, tm_info.tm_wday};
    }

    std::string getDateTimeStringFromSystem(bool pUtc = false,
                                            bool pUseSpace = false) const {
        auto dt = getDateTimeDictFromSystem(pUtc);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d%c%02d:%02d:%02d",
                      dt.year, dt.month, dt.day,
                      pUseSpace ? ' ' : 'T',
                      dt.hour, dt.minute, dt.second);
        return buf;
    }

    double getUnixTimeFromSystem() const {
        return static_cast<double>(std::time(nullptr));
    }

    std::string getTimeStringFromUnixTime(std::int64_t pUnixTime,
                                          bool pUtc = false) const {
        auto dt = getDateTimeDictFromUnixTime(pUnixTime, pUtc);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
                      dt.hour, dt.minute, dt.second);
        return buf;
    }

    std::string getTimeStringFromSystem(bool pUtc = false) const {
        return getTimeStringFromUnixTime(
            static_cast<std::int64_t>(std::time(nullptr)), pUtc);
    }
};

}  // namespace fm
