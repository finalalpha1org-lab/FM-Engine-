#pragma once
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// FM Engine Logger — severity-based console output.
//
// Severity levels, from most to least detailed:
//   Trace < Info < Warn < Error < Fatal
//
// Only messages at or above the current level are printed.
// The default level is Info, so Trace messages are hidden by default.

enum class LogLevel {
    Trace = 0,
    Info = 1,
    Warn = 2,
    Error = 3,
    Fatal = 4
};

class Logger {
public:
    // Prints a message with its severity tag, e.g. "[INFO] Engine started".
    // Does nothing if the message is below the current level.
    void log(LogLevel level, const std::string& message) const {
        if (level < level_) return;
        std::string line = "[" + std::string(name(level)) + "] " + message + "\n";
        std::cout << line;
        if (logFile_.is_open()) {
            logFile_ << line;
            logFile_.flush();
        }
    }

    // Same as log(), but replaces each "{}" in the format string with the
    // given arguments in order. Example:
    //   logf(LogLevel::Info, "Frame {}: delta {}s", 7, 0.0167);
    template <typename... Args>
    void logf(LogLevel level, const std::string& format, Args&&... args) const {
        if (level < level_) return;
        std::string line = "[" + std::string(name(level)) + "] " +
                           formatString(format, std::forward<Args>(args)...) + "\n";
        std::cout << line;
        if (logFile_.is_open()) {
            logFile_ << line;
            logFile_.flush();
        }
    }

    // Sets the minimum level that will be printed.
    // Messages below this level are ignored.
    void setLevel(LogLevel level) {
        level_ = level;
    }

    LogLevel level() const {
        return level_;
    }

    // Opens a log file for writing. All log output (console + file) is
    // mirrored to this file. Pass an empty string to close the file.
    void setLogFile(const std::string& path) {
        if (logFile_.is_open()) {
            logFile_.close();
        }
        if (!path.empty()) {
            logFile_.open(path, std::ios::out | std::ios::app);
        }
    }

    bool hasLogFile() const { return logFile_.is_open(); }

private:
    static const char* name(LogLevel level) {
        switch (level) {
            case LogLevel::Trace: return "TRACE";
            case LogLevel::Info:  return "INFO";
            case LogLevel::Warn:  return "WARN";
            case LogLevel::Error: return "ERROR";
            case LogLevel::Fatal: return "FATAL";
        }
        return "?";
    }

    template <typename... Args>
    static std::string formatString(const std::string& format, Args&&... args) {
        std::ostringstream oss;
        formatInto(oss, format, std::forward<Args>(args)...);
        return oss.str();
    }

    static void formatInto(std::ostringstream& oss, const std::string& format) {
        oss << format;
    }

    template <typename First, typename... Rest>
    static void formatInto(std::ostringstream& oss, const std::string& format,
                           First&& first, Rest&&... rest) {
        std::size_t pos = format.find("{}");
        if (pos == std::string::npos) {
            oss << format;
            return;
        }
        oss << format.substr(0, pos);
        oss << first;
        formatInto(oss, format.substr(pos + 2), std::forward<Rest>(rest)...);
    }

    LogLevel level_ = LogLevel::Info;
    mutable std::fstream logFile_;
};
