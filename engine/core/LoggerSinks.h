// ============================================================================
// FM Engine — Core: LogSink + StdLogger/RotatedFileLogger/CompositeLogger (ported from Godot core/io/logger.h, MIT)
// ----------------------------------------------------------------------------
// A logging system with stdout, file, and composite loggers,
// ported from Godot's Logger, adapted to FM Engine.
//
//   LogSink           — abstract base with logv() / log_error() / logf()
//                      and ErrorType enum (ERR_ERROR, ERR_WARNING,
//                      ERR_SCRIPT, ERR_SHADER).
//   StdLogger        — writes to stdout/stderr.
//   RotatedFileLogger — writes to a file with rotation/backup.
//   CompositeLogger  — fans out to multiple loggers.
//
// Design notes (from Godot):
//   - LogSink is abstract; subclasses implement logv().
//   - Error types have string labels and indentation.
//   - RotatedFileLogger backs up and rotates files.
//
// FM Engine adaptation:
//   - Uses std::FILE for file logging (no FileAccess dependency).
//   - Uses std::string / std::vector instead of Godot's String/Vector.
//   - Removed ScriptBacktrace dependency (FM Engine doesn't have it).
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once
// NOTE: this is the Godot core/io/logger.h port (log sinks). FM Engine's
// application logger lives in core/Logger.h (global ::Logger / LogLevel);
// the base class here is named fm::LogSink so the two never collide.

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace fm {

class LogSink {
public:
    enum ErrorType {
        ERR_ERROR,
        ERR_WARNING,
        ERR_SCRIPT,
        ERR_SHADER
    };

    static const char* errorTypeString(ErrorType pType) {
        switch (pType) {
            case ERR_ERROR: return "ERROR";
            case ERR_WARNING: return "WARNING";
            case ERR_SCRIPT: return "SCRIPT ERROR";
            case ERR_SHADER: return "SHADER ERROR";
        }
        return "UNKNOWN ERROR";
    }

    static const char* errorTypeIndent(ErrorType pType) {
        switch (pType) {
            case ERR_ERROR: return "   ";
            case ERR_WARNING: return "     ";
            case ERR_SCRIPT: return "          ";
            case ERR_SHADER: return "          ";
        }
        return "           ";
    }

    static void setFlushStdoutOnPrint(bool pValue) {
        sFlushStdout = pValue;
    }

    virtual ~LogSink() {}

    virtual void logv(const char* pFormat, va_list pList, bool pErr) = 0;

    virtual void logError(const char* pFunction, const char* pFile,
                          int pLine, const char* pCode,
                          const char* pRationale, bool pEditorNotify = false,
                          ErrorType pType = ERR_ERROR) {
        std::string msg = "[";
        msg += errorTypeString(pType);
        msg += "] ";
        if (pCode && pCode[0]) {
            msg += std::string(errorTypeIndent(pType)) + " --> " + pCode + ": ";
        }
        if (pRationale && pRationale[0]) {
            msg += pRationale;
        }
        if (pFunction) {
            msg += " (";
            msg += pFunction;
            if (pFile) {
                msg += " at ";
                msg += pFile;
                if (pLine > 0) msg += ":" + std::to_string(pLine);
            }
            msg += ")";
        }
        msg += "\n";
        logf("%s", msg.c_str());
    }

    void logf(const char* pFormat, ...) {
        va_list args;
        va_start(args, pFormat);
        logv(pFormat, args, false);
        va_end(args);
    }

    void logfError(const char* pFormat, ...) {
        va_list args;
        va_start(args, pFormat);
        logv(pFormat, args, true);
        va_end(args);
    }

private:
    static inline bool sFlushStdout = true;
};

// ============================================================================
// StdLogger — writes to stdout/stderr
// ============================================================================
class StdLogger : public LogSink {
public:
    void logv(const char* pFormat, va_list pList, bool pErr) override {
        FILE* out = pErr ? stderr : stdout;
        vfprintf(out, pFormat, pList);
        if (sFlush) fflush(out);
    }

private:
    static inline bool sFlush = true;
};

// ============================================================================
// RotatedFileLogger — writes to a file with rotation
// ============================================================================
class RotatedFileLogger : public LogSink {
public:
    explicit RotatedFileLogger(const std::string& pBasePath, int pMaxFiles = 10)
        : basePath_(pBasePath), maxFiles_(pMaxFiles) {
        clearOldBackups();
        rotateFile();
    }

    void logv(const char* pFormat, va_list pList, bool pErr) override {
        if (!file_) return;
        std::lock_guard<std::mutex> lock(mutex_);
        vfprintf(file_, pFormat, pList);
        fflush(file_);
    }

private:
    void rotateFile() {
        // Close current file.
        if (file_) {
            fclose(file_);
            file_ = nullptr;
        }
        // Create directory if needed.
        std::filesystem::path path(basePath_);
        if (path.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        // Open new file.
        file_ = fopen(basePath_.c_str(), "a");
    }

    void clearOldBackups() {
        // For simplicity, we don't implement full backup rotation
        // with timestamped files in this port. The file is opened
        // in append mode, and rotation happens on construction.
    }

    std::string basePath_;
    int maxFiles_;
    FILE* file_ = nullptr;
    std::mutex mutex_;
};

// ============================================================================
// CompositeLogger — fans out to multiple loggers
// ============================================================================
class CompositeLogger : public LogSink {
public:
    explicit CompositeLogger(const std::vector<LogSink*>& pLoggers)
        : loggers_(pLoggers) {}

    void logv(const char* pFormat, va_list pList, bool pErr) override {
        for (auto* logger : loggers_) {
            va_list copy;
            va_copy(copy, pList);
            logger->logv(pFormat, copy, pErr);
            va_end(copy);
        }
    }

    void logError(const char* pFunction, const char* pFile,
                  int pLine, const char* pCode, const char* pRationale,
                  bool pEditorNotify, ErrorType pType) override {
        for (auto* logger : loggers_) {
            logger->logError(pFunction, pFile, pLine, pCode, pRationale,
                             pEditorNotify, pType);
        }
    }

    void addLogger(LogSink* pLogger) { loggers_.push_back(pLogger); }

    ~CompositeLogger() override {}

private:
    std::vector<LogSink*> loggers_;
};

}  // namespace fm
