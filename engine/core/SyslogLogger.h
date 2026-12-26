// ============================================================================
// FM Engine — Core: SyslogLogger (ported from Godot drivers/unix/
// syslog_logger.{h,cpp}, commit 1d0a6fe, MIT)
// ----------------------------------------------------------------------------
// A LogSink that writes to the system log.
//
// Kept from Godot:
//   * Plain log lines go out at LOG_INFO, error lines (logv pErr) at LOG_ERR.
//   * logError: LOG_WARNING for warnings, LOG_ERR otherwise, formatted as
//     "**TYPE**: details\n   At: file:line:function() - code", where details
//     is the rationale or, when that is empty, the code.
//   * should_log: lines and errors can be switched off separately (Godot's
//     CoreGlobals::print_line_enabled / print_error_enabled).
//
// Fixed / added over Godot:
//   * Null file / function / code pointers are printed as "" instead of
//     being passed to "%s" (undefined behaviour in Godot's print_error).
//   * The message is formatted by FM and handed to syslog as "%s", so a
//     message can never be re-interpreted as a format string.
//   * Optional ident + LOG_PID through openlog (Godot never calls openlog);
//     the ident string is owned by the logger for as long as syslog needs it.
//   * A Writer hook replaces the syslog call, which lets tests (and
//     platforms without syslog: Windows, WASI) capture the exact output.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include "LoggerSinks.h"

#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#if !defined(_WIN32) && !defined(__wasi__)
#include <syslog.h>
#define FM_HAVE_SYSLOG 1
#endif

namespace fm {

class SyslogLogger : public LogSink {
public:
    // syslog(3) priorities (identical numeric values on every platform).
    enum Priority { PRIORITY_ERR = 3, PRIORITY_WARNING = 4, PRIORITY_INFO = 6 };
    using Writer = std::function<void(int priority, const std::string& message)>;

    // ident empty: keep the default identity (program name), like Godot.
    explicit SyslogLogger(const std::string& ident = "", bool logPid = false, Writer writer = nullptr)
        : ident_(ident), writer_(std::move(writer)) {
#if defined(FM_HAVE_SYSLOG)
        static_assert(PRIORITY_ERR == LOG_ERR && PRIORITY_WARNING == LOG_WARNING && PRIORITY_INFO == LOG_INFO,
                      "syslog priority values");
        if (!writer_ && (!ident_.empty() || logPid)) {
            openlog(ident_.empty() ? nullptr : ident_.c_str(), logPid ? LOG_PID : 0, LOG_USER);
            opened_ = true;
        }
#else
        (void)logPid;
#endif
    }
    ~SyslogLogger() override {
#if defined(FM_HAVE_SYSLOG)
        if (opened_) closelog();
#endif
    }

    void setPrintLineEnabled(bool v) { printLines_ = v; }
    void setPrintErrorEnabled(bool v) { printErrors_ = v; }
    bool shouldLog(bool err) const { return err ? printErrors_ : printLines_; }
    // True when this logger called openlog() (and will call closelog()).
    bool isOpened() const { return opened_; }

    void logv(const char* format, va_list args, bool err) override {
        if (!shouldLog(err) || !format) return;
        write(err ? PRIORITY_ERR : PRIORITY_INFO, vformat(format, args));
    }

    void logError(const char* function, const char* file, int line, const char* code, const char* rationale,
                  bool /*editorNotify*/ = false, ErrorType type = ERR_ERROR) override {
        if (!shouldLog(true)) return;
        const char* details = (rationale && *rationale) ? rationale : nz(code);
        std::string msg = std::string("**") + errorTypeString(type) + "**: " + details + "\n   At: " + nz(file) + ":" +
                          std::to_string(line) + ":" + nz(function) + "() - " + nz(code);
        write(type == ERR_WARNING ? PRIORITY_WARNING : PRIORITY_ERR, msg);
    }

private:
    static const char* nz(const char* s) { return s ? s : ""; }

    static std::string vformat(const char* format, va_list args) {
        va_list copy;
        va_copy(copy, args);
        char small[512];
        int n = std::vsnprintf(small, sizeof small, format, copy);
        va_end(copy);
        if (n < 0) return std::string();
        if (static_cast<std::size_t>(n) < sizeof small) return std::string(small, static_cast<std::size_t>(n));
        std::vector<char> big(static_cast<std::size_t>(n) + 1);
        va_copy(copy, args);
        std::vsnprintf(big.data(), big.size(), format, copy);
        va_end(copy);
        return std::string(big.data(), static_cast<std::size_t>(n));
    }

    void write(int priority, const std::string& msg) {
        if (writer_) { writer_(priority, msg); return; }
#if defined(FM_HAVE_SYSLOG)
        syslog(priority, "%s", msg.c_str());
#else
        (void)priority; (void)msg;
#endif
    }

    std::string ident_;
    Writer writer_;
    bool opened_ = false;
    bool printLines_ = true;
    bool printErrors_ = true;
};

}  // namespace fm
