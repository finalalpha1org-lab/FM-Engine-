#pragma once
#include "Logger.h"
#include <cstdlib>
#include <iostream>
#include <string>

// FM Engine assertion & error-handling macros.
//
// A failed check means the engine is in an invalid state, so every failure
// is reported through the core Logger (with file and line) and then the
// program is terminated — continuing would cause undefined behavior.
//
//   FM_ASSERT(condition, message)  - debug builds only (skipped with NDEBUG)
//   FM_CHECK(condition, message)   - all builds (debug + release)
//   FM_ABORT(message)              - unconditional fatal stop

namespace fm {

// Logs the failure and terminates the program. Does not return.
[[noreturn]] inline void assertFail(const char* expression, const char* message,
                                    const char* file, int line) {
    Logger logger;
    if (message && *message) {
        logger.logf(LogLevel::Error, "Assertion failed: {} \"{}\" at {}:{}",
                    expression, message, file, line);
    } else {
        logger.logf(LogLevel::Error, "Assertion failed: {} at {}:{}",
                    expression, file, line);
    }
    // abort() does not flush streams, so flush the log output first
    // to make sure the failure message is actually visible.
    std::cout.flush();
    std::abort();
}

} // namespace fm

// FM_ASSERT: active in debug builds only. Compiled out in release builds
// (when NDEBUG is defined), so it costs nothing there.
#ifdef NDEBUG
#    define FM_ASSERT(condition, message) ((void)0)
#else
#    define FM_ASSERT(condition, message)                                     \
        do {                                                                  \
            if (!(condition)) {                                              \
                fm::assertFail(#condition, message, __FILE__, __LINE__);     \
            }                                                                 \
        } while (false)
#endif

// FM_CHECK: always active, in debug and release builds. Use it for
// invariants that must never be violated, even in production.
#define FM_CHECK(condition, message)                                         \
    do {                                                                      \
        if (!(condition)) {                                                  \
            fm::assertFail(#condition, message, __FILE__, __LINE__);         \
        }                                                                     \
    } while (false)

// FM_ABORT: unconditional fatal stop with a logged message.
#define FM_ABORT(message)                                                    \
    do {                                                                      \
        fm::assertFail("false", message, __FILE__, __LINE__);                \
    } while (false)
