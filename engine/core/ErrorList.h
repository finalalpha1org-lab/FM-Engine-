// ============================================================================
// FM Engine — Core: ErrorList (ported from Godot core/error/error_list.h, MIT)
// ----------------------------------------------------------------------------
// The Godot Error enum and error name table, ported from Godot's
// error_list.h, adapted to FM Engine.
//
//   ErrorList  — provides the standard Godot Error enum with all
//                error codes, plus a name lookup table.
//
// Design notes (from Godot):
//   - OK = 0, then sequential error codes.
//   - error_names[] maps each code to a string.
//   - ERR_MAX is the count (not a real error).
//
// FM Engine adaptation:
//   - Header-only with inline error name table.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <string>

namespace fm {

enum Error {
    OK = 0,
    FAILED,
    ERR_UNAVAILABLE,
    ERR_UNCONFIGURED,
    ERR_UNAUTHORIZED,
    ERR_PARAMETER_RANGE_ERROR,
    ERR_OUT_OF_MEMORY,
    ERR_FILE_NOT_FOUND,
    ERR_FILE_BAD_DRIVE,
    ERR_FILE_BAD_PATH,
    ERR_FILE_NO_PERMISSION,
    ERR_FILE_ALREADY_IN_USE,
    ERR_FILE_CANT_OPEN,
    ERR_FILE_CANT_WRITE,
    ERR_FILE_CANT_READ,
    ERR_FILE_UNRECOGNIZED,
    ERR_FILE_CORRUPT,
    ERR_FILE_MISSING_DEPENDENCIES,
    ERR_FILE_EOF,
    ERR_CANT_OPEN,
    ERR_CANT_CREATE,
    ERR_QUERY_FAILED,
    ERR_ALREADY_IN_USE,
    ERR_LOCKED,
    ERR_TIMEOUT,
    ERR_CANT_CONNECT,
    ERR_CANT_RESOLVE,
    ERR_CONNECTION_ERROR,
    ERR_CANT_ACQUIRE_RESOURCE,
    ERR_CANT_FORK,
    ERR_INVALID_DATA,
    ERR_INVALID_PARAMETER,
    ERR_ALREADY_EXISTS,
    ERR_DOES_NOT_EXIST,
    ERR_DATABASE_CANT_READ,
    ERR_DATABASE_CANT_WRITE,
    ERR_COMPILATION_FAILED,
    ERR_METHOD_NOT_FOUND,
    ERR_LINK_FAILED,
    ERR_SCRIPT_FAILED,
    ERR_CYCLIC_LINK,
    ERR_INVALID_DECLARATION,
    ERR_DUPLICATE_SYMBOL,
    ERR_PARSE_ERROR,
    ERR_BUSY,
    ERR_SKIP,
    ERR_HELP,
    ERR_BUG,
    ERR_PRINTER_ON_FIRE,
    ERR_MAX
};

inline const char* errorName(Error pError) {
    switch (pError) {
        case OK: return "OK";
        case FAILED: return "FAILED";
        case ERR_UNAVAILABLE: return "ERR_UNAVAILABLE";
        case ERR_UNCONFIGURED: return "ERR_UNCONFIGURED";
        case ERR_UNAUTHORIZED: return "ERR_UNAUTHORIZED";
        case ERR_PARAMETER_RANGE_ERROR: return "ERR_PARAMETER_RANGE_ERROR";
        case ERR_OUT_OF_MEMORY: return "ERR_OUT_OF_MEMORY";
        case ERR_FILE_NOT_FOUND: return "ERR_FILE_NOT_FOUND";
        case ERR_FILE_BAD_DRIVE: return "ERR_FILE_BAD_DRIVE";
        case ERR_FILE_BAD_PATH: return "ERR_FILE_BAD_PATH";
        case ERR_FILE_NO_PERMISSION: return "ERR_FILE_NO_PERMISSION";
        case ERR_FILE_ALREADY_IN_USE: return "ERR_FILE_ALREADY_IN_USE";
        case ERR_FILE_CANT_OPEN: return "ERR_FILE_CANT_OPEN";
        case ERR_FILE_CANT_WRITE: return "ERR_FILE_CANT_WRITE";
        case ERR_FILE_CANT_READ: return "ERR_FILE_CANT_READ";
        case ERR_FILE_UNRECOGNIZED: return "ERR_FILE_UNRECOGNIZED";
        case ERR_FILE_CORRUPT: return "ERR_FILE_CORRUPT";
        case ERR_FILE_MISSING_DEPENDENCIES: return "ERR_FILE_MISSING_DEPENDENCIES";
        case ERR_FILE_EOF: return "ERR_FILE_EOF";
        case ERR_CANT_OPEN: return "ERR_CANT_OPEN";
        case ERR_CANT_CREATE: return "ERR_CANT_CREATE";
        case ERR_QUERY_FAILED: return "ERR_QUERY_FAILED";
        case ERR_ALREADY_IN_USE: return "ERR_ALREADY_IN_USE";
        case ERR_LOCKED: return "ERR_LOCKED";
        case ERR_TIMEOUT: return "ERR_TIMEOUT";
        case ERR_CANT_CONNECT: return "ERR_CANT_CONNECT";
        case ERR_CANT_RESOLVE: return "ERR_CANT_RESOLVE";
        case ERR_CONNECTION_ERROR: return "ERR_CONNECTION_ERROR";
        case ERR_CANT_ACQUIRE_RESOURCE: return "ERR_CANT_ACQUIRE_RESOURCE";
        case ERR_CANT_FORK: return "ERR_CANT_FORK";
        case ERR_INVALID_DATA: return "ERR_INVALID_DATA";
        case ERR_INVALID_PARAMETER: return "ERR_INVALID_PARAMETER";
        case ERR_ALREADY_EXISTS: return "ERR_ALREADY_EXISTS";
        case ERR_DOES_NOT_EXIST: return "ERR_DOES_NOT_EXIST";
        case ERR_DATABASE_CANT_READ: return "ERR_DATABASE_CANT_READ";
        case ERR_DATABASE_CANT_WRITE: return "ERR_DATABASE_CANT_WRITE";
        case ERR_COMPILATION_FAILED: return "ERR_COMPILATION_FAILED";
        case ERR_METHOD_NOT_FOUND: return "ERR_METHOD_NOT_FOUND";
        case ERR_LINK_FAILED: return "ERR_LINK_FAILED";
        case ERR_SCRIPT_FAILED: return "ERR_SCRIPT_FAILED";
        case ERR_CYCLIC_LINK: return "ERR_CYCLIC_LINK";
        case ERR_INVALID_DECLARATION: return "ERR_INVALID_DECLARATION";
        case ERR_DUPLICATE_SYMBOL: return "ERR_DUPLICATE_SYMBOL";
        case ERR_PARSE_ERROR: return "ERR_PARSE_ERROR";
        case ERR_BUSY: return "ERR_BUSY";
        case ERR_SKIP: return "ERR_SKIP";
        case ERR_HELP: return "ERR_HELP";
        case ERR_BUG: return "ERR_BUG";
        case ERR_PRINTER_ON_FIRE: return "ERR_PRINTER_ON_FIRE";
        default: return "ERR_UNKNOWN";
    }
}

}  // namespace fm
