// ============================================================================
// FM Engine — Core: FileAccess (ported from Godot core/io/file_access.h and
// drivers/unix/file_access_unix.cpp + drivers/windows/file_access_windows.cpp)
// ----------------------------------------------------------------------------
//   FileAccess       — abstract base: modes, primitive/endian-aware I/O,
//                      lines/tokens/CSV/pascal strings, half floats, static
//                      file queries (exists/times/size/permissions/attributes/
//                      extended attributes), md5/sha256, whole-file helpers.
//   FileAccessDisk   — the native driver (FILE* on every platform):
//                      Godot's FileAccessUnix / FileAccessWindows merged.
//   FileAccessPack   — memory-buffer FileAccess (in-memory file systems).
//
// Godot semantics ported line by line:
//   - Modes READ("rb") / WRITE("wb", truncates+creates) / READ_WRITE("rb+",
//     file must exist) / WRITE_READ("wb+") — WRITE_READ is 7, *not* 3.
//   - Directories (and on Windows "X:" / "X:\") are refused at open.
//   - Backup ("safe") save: WRITE goes to a temporary sibling (mkstemp on
//     unix, "<path><id>.tmp" + CREATE_NEW on Windows) and is renamed over the
//     target on close; on unix symlinks are resolved so the *target* is
//     replaced and its permission bits are copied (fchmod).
//     Windows retries ReplaceFileW/MoveFileW up to 1000× for antivirus locks.
//   - FD_CLOEXEC on every opened descriptor (no leaks into child processes).
//   - get_line(): '\n', '\r', "\r\n" and '\0' terminate a line.
//   - get_csv_line(): quoted fields, "" escapes, multi-line quoted fields.
//   - Windows reserved device names (con, nul, com1, lpt¹, …) are rejected.
//   - Unix permissions / hidden + read-only flags (chflags on BSD/macOS,
//     FILE_ATTRIBUTE_* on Windows) / extended attributes ("user." xattrs on
//     Linux, NTFS alternate data streams on Windows).
//
// Improvements over Godot:
//   - The C-standard read↔write switch rule (fflush/fseek between them on an
//     update stream) is applied on *every* platform. Godot only does it in
//     FileAccessWindows; glibc tolerates it, but it is UB per ISO C 7.21.5.3.
//   - get_pascal_string() refuses lengths larger than the remaining file
//     (Godot allocates whatever 32-bit length it reads — a corrupt file can
//     request a 4 GiB buffer).
//   - Half floats round-to-nearest-even (and keep NaN/Inf/denormals).
//   - The listxattr parser handles empty names without desynchronising.
//   - Every static query also reports through getOpenError()-style status.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/Hashing.h>
#include <core/PlatformPath.h>
#include <core/RefCounted.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// <minwindef.h> defines `near` and `far` as empty macros (16-bit leftovers). They
// would erase fm::Camera::near/far and Mat4::perspective's parameters in any header
// included after this one (godot_core_test on MSVC). FAR/NEAR expand to them, so
// keep those valid (empty) for SDK headers that follow.
#undef near
#undef far
#undef NEAR
#undef FAR
#define NEAR
#define FAR
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#include <sys/types.h>
#else
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/xattr.h>
#endif
#if defined(__APPLE__)
#include <sys/xattr.h>
#endif
#endif

namespace fm {

// Error codes (simplified from Godot's Error enum). New values are appended
// so existing numeric values stay stable.
enum class FileError {
    OK = 0,
    FAIL_OPEN,
    FAIL_READ,
    FAIL_WRITE,
    FAIL_SEEK,
    FAIL_EOF,
    ERR_UNSUPPORTED,
    FILE_NOT_FOUND,      // ERR_FILE_NOT_FOUND
    INVALID_PARAMETER,   // ERR_INVALID_PARAMETER
    ALREADY_IN_USE,      // ERR_ALREADY_IN_USE
    UNAVAILABLE,         // ERR_UNAVAILABLE
    OUT_OF_MEMORY,       // ERR_OUT_OF_MEMORY
    FAILED,              // FAILED
};

inline const char* fileErrorName(FileError e) {
    switch (e) {
        case FileError::OK: return "OK";
        case FileError::FAIL_OPEN: return "FAIL_OPEN";
        case FileError::FAIL_READ: return "FAIL_READ";
        case FileError::FAIL_WRITE: return "FAIL_WRITE";
        case FileError::FAIL_SEEK: return "FAIL_SEEK";
        case FileError::FAIL_EOF: return "FAIL_EOF";
        case FileError::ERR_UNSUPPORTED: return "ERR_UNSUPPORTED";
        case FileError::FILE_NOT_FOUND: return "FILE_NOT_FOUND";
        case FileError::INVALID_PARAMETER: return "INVALID_PARAMETER";
        case FileError::ALREADY_IN_USE: return "ALREADY_IN_USE";
        case FileError::UNAVAILABLE: return "UNAVAILABLE";
        case FileError::OUT_OF_MEMORY: return "OUT_OF_MEMORY";
        case FileError::FAILED: return "FAILED";
    }
    return "UNKNOWN";
}

// ----------------------------------------------------------------------------
// IEEE-754 half <-> float (Godot Math::half_to_float / make_half_float).
// ----------------------------------------------------------------------------
namespace halfconv {
inline float halfToFloat(std::uint16_t h) {
    std::uint32_t sign = (h & 0x8000u) << 16;
    std::uint32_t exp = (h >> 10) & 0x1F;
    std::uint32_t mant = h & 0x3FF;
    std::uint32_t bits;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {  // denormal → normalise
            int e = -1;
            do { ++e; mant <<= 1; } while ((mant & 0x400) == 0);
            bits = sign | (std::uint32_t(127 - 15 - e) << 23) | ((mant & 0x3FF) << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);  // Inf / NaN (payload kept)
    } else {
        bits = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
    }
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}
inline std::uint16_t floatToHalf(float f) {
    std::uint32_t x;
    std::memcpy(&x, &f, 4);
    std::uint32_t sign = (x >> 16) & 0x8000u;
    std::uint32_t absx = x & 0x7FFFFFFFu;
    if (absx >= 0x7F800000u) {  // Inf/NaN
        return static_cast<std::uint16_t>(sign | 0x7C00u | (absx > 0x7F800000u ? 0x200u : 0u));
    }
    if (absx >= 0x477FF000u) return static_cast<std::uint16_t>(sign | 0x7C00u);  // overflow → Inf
    if (absx < 0x38800000u) {  // → denormal / zero, round to nearest even
        if (absx < 0x33000000u) return static_cast<std::uint16_t>(sign);
        // value = m * 2^(e-150); half denormal = r * 2^-24  →  r = m >> (126 - e)
        std::uint32_t e = absx >> 23;
        std::uint32_t m = (absx & 0x7FFFFFu) | 0x800000u;
        int s = static_cast<int>(126 - e);
        std::uint32_t r = m >> s;
        std::uint32_t rem = m & ((1u << s) - 1);
        std::uint32_t mid = 1u << (s - 1);
        if (rem > mid || (rem == mid && (r & 1))) ++r;
        return static_cast<std::uint16_t>(sign | r);
    }
    std::uint32_t r = ((absx - 0x38000000u) >> 13);
    std::uint32_t rem = absx & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (r & 1))) ++r;
    return static_cast<std::uint16_t>(sign | r);
}
}  // namespace halfconv

class FileAccess : public RefCounted {
public:
    enum Mode {
        READ = 1,
        WRITE = 2,
        READ_WRITE = 3,
        WRITE_READ = 7,
        SKIP_PACK = 16,
    };

    enum AccessType { ACCESS_RESOURCES, ACCESS_USERDATA, ACCESS_FILESYSTEM, ACCESS_PIPE, ACCESS_MAX };

    enum UnixPermissionFlags : std::uint32_t {
        UNIX_EXECUTE_OTHER = 0x001,
        UNIX_WRITE_OTHER = 0x002,
        UNIX_READ_OTHER = 0x004,
        UNIX_EXECUTE_GROUP = 0x008,
        UNIX_WRITE_GROUP = 0x010,
        UNIX_READ_GROUP = 0x020,
        UNIX_EXECUTE_OWNER = 0x040,
        UNIX_WRITE_OWNER = 0x080,
        UNIX_READ_OWNER = 0x100,
        UNIX_RESTRICTED_DELETE = 0x200,
        UNIX_SET_GROUP_ID = 0x400,
        UNIX_SET_USER_ID = 0x800,
    };

    using CloseFailNotify = std::function<void(const std::string&)>;

    FileAccess() = default;
    virtual ~FileAccess() override = default;

    // ---- Status / Error ----
    virtual FileError getStatus() const { return status_; }
    virtual FileError getError() const { return error_; }

    // ---- Lifetime (Godot is_open / close / flush / resize) ----
    virtual bool isOpen() const { return true; }
    virtual void close() {}
    virtual void flush() {}
    virtual FileError resize(std::int64_t /*pLength*/) { return FileError::ERR_UNSUPPORTED; }
    virtual std::string getPath() const { return ""; }
    virtual std::string getPathAbsolute() const { return ""; }
    virtual bool eofReached() const { return getPosition() >= getLength(); }

    // ---- Length / Position ----
    virtual std::int64_t getLength() const = 0;
    virtual std::int64_t getPosition() const = 0;
    virtual bool seek(std::int64_t pPosition) = 0;
    virtual bool seekEnd(std::int64_t pOffset = 0) = 0;
    virtual bool rewind() { return seek(0); }

    // ---- Endianness (Godot big_endian property) ----
    void setBigEndian(bool pBig) { bigEndian_ = pBig; }
    bool isBigEndian() const { return bigEndian_; }

    // ---- Primitive read ----
    virtual std::uint8_t get8Bit() {
        std::uint8_t v = 0;
        if (!getBuffer(&v, 1)) setReadError();
        return v;
    }
    virtual std::uint16_t get16Bit() { return swapIfNeeded(readPod<std::uint16_t>()); }
    virtual std::uint32_t get32Bit() { return swapIfNeeded(readPod<std::uint32_t>()); }
    virtual std::uint64_t get64Bit() { return swapIfNeeded(readPod<std::uint64_t>()); }
    virtual float getHalf() { return halfconv::halfToFloat(get16Bit()); }
    virtual float getFloat() {
        std::uint32_t u = get32Bit();
        float f;
        std::memcpy(&f, &u, 4);
        return f;
    }
    virtual double getDouble() {
        std::uint64_t u = get64Bit();
        double d;
        std::memcpy(&d, &u, 8);
        return d;
    }
    float getReal() { return getFloat(); }

    // Godot get_line(): '\n', '\r', "\r\n" and '\0' terminate the line.
    virtual std::string getLine() {
        std::string line;
        std::uint8_t c = 0;
        while (getBuffer(&c, 1)) {
            if (c == '\n' || c == '\0') return line;
            if (c == '\r') {
                std::int64_t pos = getPosition();
                std::uint8_t next = 0;
                if (getBuffer(&next, 1)) {
                    if (next != '\n') seek(pos);
                } else {
                    seek(pos);
                    error_ = FileError::OK;
                }
                return line;
            }
            line.push_back(static_cast<char>(c));
        }
        return line;
    }

    // Godot get_token(): whitespace-separated (bytes <= ' ') token.
    virtual std::string getToken() {
        std::string token;
        std::uint8_t c = 0;
        while (getBuffer(&c, 1)) {
            if (c <= ' ') {
                if (!token.empty()) break;
            } else {
                token.push_back(static_cast<char>(c));
            }
        }
        return token;
    }

    // Godot get_csv_line(): quoted fields may contain delimiters, doubled
    // quotes and line breaks. Returns {} for an invalid delimiter.
    std::vector<std::string> getCsvLine(char pDelim = ',') {
        if (pDelim == '"') return {};
        std::string line;
        int qc = 0;
        bool any = false;
        do {
            if (eofReached()) break;
            line += getLine() + "\n";
            any = true;
            qc = 0;
            for (char ch : line)
                if (ch == '"') ++qc;
        } while (qc % 2);
        if (any) line.pop_back();
        std::vector<std::string> out;
        bool inQuote = false;
        std::string cur;
        for (std::size_t i = 0; i < line.size(); ++i) {
            char ch = line[i];
            if (!inQuote && ch == pDelim) {
                out.push_back(cur);
                cur.clear();
            } else if (ch == '"') {
                if (inQuote && i + 1 < line.size() && line[i + 1] == '"') {
                    cur.push_back('"');
                    ++i;
                } else {
                    inQuote = !inQuote;
                }
            } else {
                cur.push_back(ch);
            }
        }
        out.push_back(cur);
        return out;
    }

    // Rest of the file as UTF-8 (Godot get_as_utf8_string(skip_cr)).
    std::string getAsUtf8String(bool pSkipCr = false) {
        std::string out;
        std::int64_t remaining = getLength() - getPosition();
        if (remaining <= 0) return out;
        out.resize(static_cast<std::size_t>(remaining));
        std::int64_t got = readBuffer(reinterpret_cast<std::uint8_t*>(&out[0]), remaining);
        out.resize(static_cast<std::size_t>(std::max<std::int64_t>(0, got)));
        if (pSkipCr) out.erase(std::remove(out.begin(), out.end(), '\r'), out.end());
        return out;
    }
    // Whole file regardless of the current position (Godot get_as_text()).
    std::string getAsText(bool pSkipCr = false) {
        std::int64_t pos = getPosition();
        seek(0);
        std::string t = getAsUtf8String(pSkipCr);
        seek(pos);
        return t;
    }

    std::string getPascalString() {
        std::uint32_t len = get32Bit();
        std::int64_t remaining = getLength() - getPosition();
        if (static_cast<std::int64_t>(len) > remaining) {  // FM: corrupt-length guard
            error_ = FileError::FAIL_EOF;
            return "";
        }
        std::string s(len, '\0');
        if (len > 0 && !getBuffer(reinterpret_cast<std::uint8_t*>(&s[0]), len)) return "";
        return s;
    }

    // ---- Primitive write ----
    virtual bool store8(std::uint8_t pValue) { return storeBuffer(&pValue, 1); }
    virtual bool store16(std::uint16_t pValue) { return writePod(swapIfNeeded(pValue)); }
    virtual bool store32(std::uint32_t pValue) { return writePod(swapIfNeeded(pValue)); }
    virtual bool store64(std::uint64_t pValue) { return writePod(swapIfNeeded(pValue)); }
    virtual bool storeHalf(float pValue) { return store16(halfconv::floatToHalf(pValue)); }
    virtual bool storeFloat(float pValue) {
        std::uint32_t u;
        std::memcpy(&u, &pValue, 4);
        return store32(u);
    }
    virtual bool storeDouble(double pValue) {
        std::uint64_t u;
        std::memcpy(&u, &pValue, 8);
        return store64(u);
    }
    bool storeReal(float pValue) { return storeFloat(pValue); }
    virtual bool storeString(const std::string& pString) {
        if (pString.empty()) return true;
        return storeBuffer(reinterpret_cast<const std::uint8_t*>(pString.data()),
                           static_cast<std::int64_t>(pString.size()));
    }
    virtual bool storeLine(const std::string& pLine) {
        return storeString(pLine) && store8(static_cast<std::uint8_t>('\n'));
    }
    bool storeCsvLine(const std::vector<std::string>& pValues, char pDelim = ',') {
        std::string line;
        for (std::size_t i = 0; i < pValues.size(); ++i) {
            std::string v = pValues[i];
            if (v.find('"') != std::string::npos || v.find(pDelim) != std::string::npos ||
                v.find('\n') != std::string::npos || v.find('\r') != std::string::npos) {
                std::string q = "\"";
                for (char ch : v) {
                    if (ch == '"') q += "\"\"";
                    else q.push_back(ch);
                }
                v = q + "\"";
            }
            if (i + 1 < pValues.size()) v.push_back(pDelim);
            line += v;
        }
        return storeLine(line);
    }
    bool storePascalString(const std::string& pString) {
        return store32(static_cast<std::uint32_t>(pString.size())) && storeString(pString);
    }

    // ---- Buffer I/O ----
    virtual bool getBuffer(std::uint8_t* pDest, std::int64_t pLength) = 0;
    virtual bool storeBuffer(const std::uint8_t* pSource, std::int64_t pLength) = 0;
    // Godot-style partial read: returns the number of bytes actually read.
    virtual std::int64_t readBuffer(std::uint8_t* pDest, std::int64_t pLength) {
        return getBuffer(pDest, pLength) ? pLength : 0;
    }
    std::vector<std::uint8_t> getBufferVector(std::int64_t pLength) {
        std::vector<std::uint8_t> v;
        if (pLength <= 0) return v;
        v.resize(static_cast<std::size_t>(pLength));
        std::int64_t got = readBuffer(v.data(), pLength);
        v.resize(static_cast<std::size_t>(std::max<std::int64_t>(0, got)));
        return v;
    }

    // ---- Static factory ----
    static Ref<FileAccess> open(const std::string& pPath, int pMode);
    static Ref<FileAccess> open(const std::string& pPath, int pMode, FileError* rError);
    // Godot create_temp(): a unique file in the OS temp dir; deleted on close
    // unless pKeep is set.
    static Ref<FileAccess> createTemp(int pMode, const std::string& pPrefix = "",
                                      const std::string& pExtension = "", bool pKeep = false,
                                      FileError* rError = nullptr);
    static FileError getOpenError() { return lastOpenError(); }

    // ---- Static queries (Godot FileAccess::exists / get_*_time / …) ----
    static bool exists(const std::string& pPath);
    static std::uint64_t getModifiedTime(const std::string& pPath);
    static std::uint64_t getAccessTime(const std::string& pPath);
    static std::int64_t getSize(const std::string& pPath);
    static std::uint32_t getUnixPermissions(const std::string& pPath);
    static FileError setUnixPermissions(const std::string& pPath, std::uint32_t pPermissions);
    static bool getHiddenAttribute(const std::string& pPath);
    static FileError setHiddenAttribute(const std::string& pPath, bool pHidden);
    static bool getReadOnlyAttribute(const std::string& pPath);
    static FileError setReadOnlyAttribute(const std::string& pPath, bool pReadOnly);
    static std::vector<std::uint8_t> getExtendedAttribute(const std::string& pPath, const std::string& pName);
    static std::string getExtendedAttributeString(const std::string& pPath, const std::string& pName) {
        auto d = getExtendedAttribute(pPath, pName);
        return std::string(d.begin(), d.end());
    }
    static FileError setExtendedAttribute(const std::string& pPath, const std::string& pName,
                                          const std::vector<std::uint8_t>& pData);
    static FileError setExtendedAttributeString(const std::string& pPath, const std::string& pName,
                                                const std::string& pData) {
        return setExtendedAttribute(pPath, pName, std::vector<std::uint8_t>(pData.begin(), pData.end()));
    }
    static FileError removeExtendedAttribute(const std::string& pPath, const std::string& pName);
    static std::vector<std::string> getExtendedAttributesList(const std::string& pPath);

    // ---- Whole-file helpers ----
    static std::vector<std::uint8_t> getFileAsBytes(const std::string& pPath, FileError* rError = nullptr);
    static std::string getFileAsString(const std::string& pPath, FileError* rError = nullptr);
    static std::string getMd5(const std::string& pPath);
    static std::string getSha256(const std::string& pPath);
    static std::string getMultipleMd5(const std::vector<std::string>& pPaths);

    // ---- Safe save ----
    static void setBackupSave(bool pEnable) { backupSave() = pEnable; }
    static bool isBackupSaveEnabled() { return backupSave(); }
    static void setFileCloseFailNotifyCallback(CloseFailNotify pCb) { closeFailNotify() = std::move(pCb); }

protected:
    static bool& backupSave() {
        static bool v = false;
        return v;
    }
    static CloseFailNotify& closeFailNotify() {
        static CloseFailNotify cb;
        return cb;
    }
    static FileError& lastOpenError() {
        static thread_local FileError e = FileError::OK;
        return e;
    }

    void setReadError() {
        if (error_ == FileError::OK) error_ = FileError::FAIL_READ;
    }

    template <class T>
    T readPod() {
        T v{};
        if (!getBuffer(reinterpret_cast<std::uint8_t*>(&v), sizeof(T))) setReadError();
        return v;
    }
    template <class T>
    bool writePod(T v) {
        return storeBuffer(reinterpret_cast<const std::uint8_t*>(&v), sizeof(T));
    }
    static bool hostIsBigEndian() {
        const std::uint16_t one = 1;
        std::uint8_t b;
        std::memcpy(&b, &one, 1);
        return b == 0;
    }
    template <class T>
    T swapIfNeeded(T v) const {
        if (bigEndian_ == hostIsBigEndian()) return v;
        T out = 0;
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            out = static_cast<T>((out << 8) | (v & 0xFF));
            v = static_cast<T>(v >> 8);
        }
        return out;
    }

    FileError status_ = FileError::OK;
    mutable FileError error_ = FileError::OK;
    bool bigEndian_ = false;
};

// ============================================================================
// FileAccessDisk — native file driver (FileAccessUnix + FileAccessWindows)
// ============================================================================
class FileAccessDisk : public FileAccess {
public:
    FileAccessDisk() = default;
    ~FileAccessDisk() override { closeInternal(); }

    // Opens pPath with Godot mode semantics. Returns false on failure; the
    // reason is in getStatus()/getError() and FileAccess::getOpenError().
    bool openInternal(const std::string& pPath, int pMode) {
        FileError e = openNative(pPath, pMode);
        status_ = e;
        error_ = e;
        lastOpenError() = e;
        return e == FileError::OK;
    }

    bool isOpen() const override { return f_ != nullptr; }
    void close() override { closeInternal(); }
    std::string getPath() const override { return pathSrc_; }
    std::string getPathAbsolute() const override {
#if defined(_WIN32)
        return path::stripWindowsLongPrefix(path_);
#else
        return path_;
#endif
    }
    int getModeFlags() const { return flags_; }

    void flush() override {
        if (!f_) return;
        std::fflush(f_);
        if (prevOp_ == WRITE) prevOp_ = 0;
    }

    FileError resize(std::int64_t pLength) override {
        if (!f_) return FileError::FAIL_OPEN;
        std::fflush(f_);
#if defined(_WIN32)
        errno_t r = _chsize_s(_fileno(f_), pLength);
        switch (r) {
            case 0: return FileError::OK;
            case EACCES:
            case EBADF: return FileError::FAIL_OPEN;
            case ENOSPC: return FileError::OUT_OF_MEMORY;
            case EINVAL: return FileError::INVALID_PARAMETER;
            default: return FileError::FAILED;
        }
#else
        // Godot switches on the *return value* of ftruncate (0/-1), so its
        // EBADF/EFBIG/EINVAL cases can never match; FM inspects errno.
        if (::ftruncate(fileno(f_), static_cast<off_t>(pLength)) == 0) return FileError::OK;
        switch (errno) {
            case EBADF: return FileError::FAIL_OPEN;
            case EFBIG: return FileError::OUT_OF_MEMORY;
            case EINVAL: return FileError::INVALID_PARAMETER;
            default: return FileError::FAILED;
        }
#endif
    }

    std::int64_t getLength() const override {
        if (!f_) return 0;
        std::int64_t pos = tell();
        if (pos < 0) return 0;
        if (seekRaw(0, SEEK_END) != 0) return 0;
        std::int64_t size = tell();
        seekRaw(pos, SEEK_SET);
        return size < 0 ? 0 : size;
    }

    std::int64_t getPosition() const override {
        if (!f_) return 0;
        std::int64_t p = tell();
        if (p < 0) {
            checkErrors(false);
            return 0;
        }
        return p;
    }

    bool seek(std::int64_t pPosition) override {
        if (!f_) { error_ = FileError::FAIL_SEEK; return false; }
        prevOp_ = 0;
        if (seekRaw(pPosition, SEEK_SET) != 0) {
            error_ = FileError::FAIL_SEEK;
            return false;
        }
        error_ = FileError::OK;
        return true;
    }

    bool seekEnd(std::int64_t pOffset = 0) override {
        if (!f_) { error_ = FileError::FAIL_SEEK; return false; }
        prevOp_ = 0;
        if (seekRaw(pOffset, SEEK_END) != 0) {
            error_ = FileError::FAIL_SEEK;
            return false;
        }
        error_ = FileError::OK;
        return true;
    }

    bool eofReached() const override { return f_ ? std::feof(f_) != 0 : true; }

    std::int64_t readBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        if (!f_ || (!pDest && pLength > 0)) {
            error_ = FileError::FAIL_READ;
            return 0;
        }
        beforeRead();
        std::size_t got = std::fread(pDest, 1, static_cast<std::size_t>(pLength), f_);
        checkErrors(false);
        return static_cast<std::int64_t>(got);
    }

    bool getBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        if (!f_) { error_ = FileError::FAIL_READ; return false; }
        std::int64_t got = readBuffer(pDest, pLength);
        if (got < pLength) {
            if (error_ == FileError::OK) error_ = FileError::FAIL_EOF;
            return false;
        }
        return true;
    }

    bool storeBuffer(const std::uint8_t* pSource, std::int64_t pLength) override {
        if (!f_ || (!pSource && pLength > 0)) { error_ = FileError::FAIL_WRITE; return false; }
        beforeWrite();
        bool ok = std::fwrite(pSource, 1, static_cast<std::size_t>(pLength), f_) ==
                  static_cast<std::size_t>(pLength);
        checkErrors(true);
        return ok;
    }

    // Marks a temp file to be deleted when closed (create_temp(keep=false)).
    void setDeleteOnClose(bool p) { deleteOnClose_ = p; }

    // ---- Native helpers shared with the static queries ----
#if defined(_WIN32)
    static std::wstring wide(const std::string& pUtf8) {
        std::u16string u = path::utf8ToUtf16(pUtf8);
        return std::wstring(u.begin(), u.end());
    }
    static std::string fromWide(const wchar_t* pW) {
        return path::utf16ToUtf8(pW, std::wcslen(pW));
    }
    // Godot FileAccessWindows::fix_path.
    static std::string fixPath(const std::string& pPath) {
        std::string r = pPath;
        if (path::isRelativePath(r)) {
            DWORD len = GetCurrentDirectoryW(0, nullptr);
            std::wstring cwd(len + 1, L'\0');
            GetCurrentDirectoryW(static_cast<DWORD>(cwd.size()), &cwd[0]);
            std::string c = path::stripWindowsLongPrefix(fromWide(cwd.c_str()));
            r = path::pathJoin(c, r);
        }
        return path::windowsLongPath(r);
    }
#else
    static std::string fixPath(const std::string& pPath) { return pPath; }
#endif

private:
    FileError openNative(const std::string& pPath, int pMode) {
        closeInternal();
        pathSrc_ = pPath;
        path_ = fixPath(pPath);
        const char* mode = nullptr;
        if (pMode == READ) mode = "rb";
        else if (pMode == WRITE) mode = "wb";
        else if (pMode == READ_WRITE) mode = "rb+";
        else if (pMode == WRITE_READ) mode = "wb+";
        else return FileError::INVALID_PARAMETER;

#if defined(_WIN32)
        if (path::isWindowsReservedPath(pPath)) return FileError::INVALID_PARAMETER;
        if (path::endsWith(path_, ":\\") || path::endsWith(path_, ":")) return FileError::FAIL_OPEN;
        DWORD attr = GetFileAttributesW(wide(path_).c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return FileError::FAIL_OPEN;
        if (isBackupSaveEnabled() && pMode == WRITE) {
            savePath_ = path_;
            std::uint64_t id = static_cast<std::uint64_t>(
                std::chrono::steady_clock::now().time_since_epoch().count());
            std::string tmp;
            for (;;) {
                tmp = path_ + std::to_string(id++) + ".tmp";
                HANDLE h = CreateFileW(wide(tmp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                       FILE_ATTRIBUTE_NORMAL, nullptr);
                if (h != INVALID_HANDLE_VALUE) {
                    CloseHandle(h);
                    break;
                }
                DWORD le = GetLastError();
                if (le != ERROR_FILE_EXISTS && le != ERROR_SHARING_VIOLATION) {
                    savePath_.clear();
                    return FileError::FAIL_WRITE;
                }
            }
            path_ = tmp;
        }
        std::wstring wmode = wide(mode);
        int share = isBackupSaveEnabled() ? (pMode == READ ? _SH_DENYWR : _SH_DENYRW) : _SH_DENYNO;
        f_ = _wfsopen(wide(path_).c_str(), wmode.c_str(), share);
        if (!f_) {
            FileError e = errno == ENOENT ? FileError::FILE_NOT_FOUND : FileError::FAIL_OPEN;
            if (!savePath_.empty()) {
                DeleteFileW(wide(path_).c_str());
                savePath_.clear();
            }
            return e;
        }
#else
        struct stat st = {};
        if (::stat(path_.c_str(), &st) == 0) {
            switch (st.st_mode & S_IFMT) {
                case S_IFLNK:
                case S_IFREG: break;
                default: return FileError::FAIL_OPEN;
            }
        }
        if (isBackupSaveEnabled() && pMode == WRITE) {
            // Save to the symlink target, not the link itself.
            std::string link;
            bool isLink = false;
            struct stat lst = {};
            if (::lstat(path_.c_str(), &lst) == 0) isLink = S_ISLNK(lst.st_mode);
            if (isLink) {
                char buf[PATH_MAX];
                ssize_t len = ::readlink(path_.c_str(), buf, sizeof(buf));
                if (len > 0) link.assign(buf, static_cast<std::size_t>(len));
                if (!path::isAbsolutePath(link)) link = path::pathJoin(path::getBaseDir(path_), link);
            }
            savePath_ = isLink ? link : path_;
            std::string tmpl = path_ + "-XXXXXX";
            std::vector<char> cs(tmpl.begin(), tmpl.end());
            cs.push_back('\0');
            int fd = ::mkstemp(cs.data());
            if (fd == -1) {
                savePath_.clear();
                return FileError::FAIL_OPEN;
            }
            struct stat fst = {};
            if (::stat(savePath_.c_str(), &fst) == 0) ::fchmod(fd, fst.st_mode & 0xFFF);
            else ::fchmod(fd, 0644);
            path_ = cs.data();
            f_ = ::fdopen(fd, mode);
            if (!f_) {
                ::unlink(cs.data());
                ::close(fd);
                savePath_.clear();
                return FileError::FAIL_OPEN;
            }
        } else {
            f_ = std::fopen(path_.c_str(), mode);
        }
        if (!f_) return errno == ENOENT ? FileError::FILE_NOT_FOUND : FileError::FAIL_OPEN;
        int fd = fileno(f_);
        if (fd != -1) {
            int opts = ::fcntl(fd, F_GETFD);
            ::fcntl(fd, F_SETFD, opts | FD_CLOEXEC);
        }
#endif
        flags_ = pMode;
        prevOp_ = 0;
        return FileError::OK;
    }

    void closeInternal() {
        if (!f_) return;
        std::fclose(f_);
        f_ = nullptr;
        if (!savePath_.empty()) {
            bool renameError = true;
#if defined(_WIN32)
            std::wstring from = wide(path_);
            std::wstring to = wide(savePath_);
            for (int i = 0; i < 1000; ++i) {
                if (ReplaceFileW(to.c_str(), from.c_str(), nullptr,
                                 REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, nullptr,
                                 nullptr)) {
                    renameError = false;
                } else {
                    renameError = MoveFileW(from.c_str(), to.c_str()) == 0;
                }
                if (!renameError) break;
                Sleep(1);
            }
#else
            renameError = std::rename(path_.c_str(), savePath_.c_str()) != 0;
#endif
            if (renameError && closeFailNotify()) closeFailNotify()(savePath_);
            savePath_.clear();
        }
        if (deleteOnClose_) {
#if defined(_WIN32)
            DeleteFileW(wide(path_).c_str());
#else
            ::unlink(path_.c_str());
#endif
            deleteOnClose_ = false;
        }
    }

    // ISO C: on an update stream, output may not be directly followed by
    // input without fflush/fseek, and vice versa.
    void beforeRead() {
        if (flags_ == READ_WRITE || flags_ == WRITE_READ) {
            if (prevOp_ == WRITE) std::fflush(f_);
            prevOp_ = READ;
        }
    }
    void beforeWrite() {
        if (flags_ == READ_WRITE || flags_ == WRITE_READ) {
            // Godot skips the reposition at EOF (allowed by ISO C); doing it
            // unconditionally is always legal and also clears the EOF flag.
            if (prevOp_ == READ) std::fseek(f_, 0, SEEK_CUR);
            prevOp_ = WRITE;
        }
    }

    void checkErrors(bool pWrite) const {
        error_ = FileError::OK;
        if (std::ferror(f_)) error_ = pWrite ? FileError::FAIL_WRITE : FileError::FAIL_READ;
        if (!pWrite && std::feof(f_)) error_ = FileError::FAIL_EOF;
    }

    std::int64_t tell() const {
#if defined(_WIN32)
        return _ftelli64(f_);
#else
        return static_cast<std::int64_t>(::ftello(f_));
#endif
    }
    int seekRaw(std::int64_t pOffset, int pWhence) const {
#if defined(_WIN32)
        return _fseeki64(f_, pOffset, pWhence);
#else
        return ::fseeko(f_, static_cast<off_t>(pOffset), pWhence);
#endif
    }

    std::FILE* f_ = nullptr;
    int flags_ = 0;
    int prevOp_ = 0;
    std::string pathSrc_;
    std::string path_;
    std::string savePath_;
    bool deleteOnClose_ = false;
};

// ============================================================================
// FileAccessPack — memory-buffer file access
// ============================================================================
class FileAccessPack : public FileAccess {
public:
    FileAccessPack() = default;

    explicit FileAccessPack(std::vector<std::uint8_t> pBuffer) : buffer_(std::move(pBuffer)) {}

    explicit FileAccessPack(const std::string& pData) { buffer_.assign(pData.begin(), pData.end()); }

    std::int64_t getLength() const override { return static_cast<std::int64_t>(buffer_.size()); }

    std::int64_t getPosition() const override { return position_; }

    bool seek(std::int64_t pPosition) override {
        if (pPosition < 0 || pPosition > static_cast<std::int64_t>(buffer_.size())) {
            error_ = FileError::FAIL_SEEK;
            return false;
        }
        position_ = pPosition;
        return true;
    }

    bool seekEnd(std::int64_t pOffset = 0) override {
        std::int64_t end = static_cast<std::int64_t>(buffer_.size()) + pOffset;
        return seek(end);
    }

    std::int64_t readBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        if (pLength <= 0) return 0;
        std::int64_t avail = static_cast<std::int64_t>(buffer_.size()) - position_;
        std::int64_t n = std::min(avail, pLength);
        if (n <= 0) {
            error_ = FileError::FAIL_EOF;
            return 0;
        }
        std::copy(buffer_.begin() + position_, buffer_.begin() + position_ + n, pDest);
        position_ += n;
        if (n < pLength) error_ = FileError::FAIL_EOF;
        return n;
    }

    bool getBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        if (position_ + pLength > static_cast<std::int64_t>(buffer_.size())) {
            error_ = FileError::FAIL_EOF;
            return false;
        }
        std::copy(buffer_.begin() + position_, buffer_.begin() + position_ + pLength, pDest);
        position_ += pLength;
        return true;
    }

    // Writes at the current position, overwriting and extending as needed
    // (previously append-only, which ignored seek()).
    bool storeBuffer(const std::uint8_t* pSource, std::int64_t pLength) override {
        if (pLength <= 0) return true;
        std::int64_t end = position_ + pLength;
        if (end > static_cast<std::int64_t>(buffer_.size())) buffer_.resize(static_cast<std::size_t>(end));
        std::copy(pSource, pSource + pLength, buffer_.begin() + position_);
        position_ = end;
        return true;
    }

    FileError resize(std::int64_t pLength) override {
        if (pLength < 0) return FileError::INVALID_PARAMETER;
        buffer_.resize(static_cast<std::size_t>(pLength));
        if (position_ > pLength) position_ = pLength;
        return FileError::OK;
    }

    const std::vector<std::uint8_t>& getBufferData() const { return buffer_; }

private:
    std::vector<std::uint8_t> buffer_;
    std::int64_t position_ = 0;
};

// ============================================================================
// Static implementations
// ============================================================================
inline Ref<FileAccess> FileAccess::open(const std::string& pPath, int pMode, FileError* rError) {
    // Create with new — the Ref takes ownership via initRef() and deletes the
    // object when the refcount reaches zero (no make_shared double-delete).
    auto* disk = new FileAccessDisk();
    if (!disk->openInternal(pPath, pMode & ~SKIP_PACK)) {
        if (rError) *rError = disk->getStatus();
        delete disk;
        return Ref<FileAccess>();
    }
    if (rError) *rError = FileError::OK;
    Ref<FileAccess> result;
    result.ref(disk);
    return result;
}

inline Ref<FileAccess> FileAccess::open(const std::string& pPath, int pMode) {
    return open(pPath, pMode, nullptr);
}

namespace fileaccess_detail {
inline std::string tempDir() {
#if defined(_WIN32)
    wchar_t buf[MAX_PATH + 2];
    DWORD n = GetTempPathW(MAX_PATH + 1, buf);
    if (n > 0) {
        std::string s = path::utf16ToUtf8(buf, n);
        for (char& c : s)
            if (c == '\\') c = '/';
        while (s.size() > 3 && s.back() == '/') s.pop_back();
        return s;
    }
    return ".";
#else
    for (const char* k : {"TMPDIR", "TMP", "TEMP"}) {
        const char* v = std::getenv(k);
        if (v && *v) return v;
    }
    return "/tmp";
#endif
}

#if !defined(_WIN32)
inline bool statPath(const std::string& p, struct stat& st) { return ::stat(p.c_str(), &st) == 0; }
#endif
}  // namespace fileaccess_detail

inline Ref<FileAccess> FileAccess::createTemp(int pMode, const std::string& pPrefix,
                                              const std::string& pExtension, bool pKeep,
                                              FileError* rError) {
    static thread_local std::mt19937_64 rng{std::random_device{}() ^
                                            static_cast<std::uint64_t>(std::chrono::steady_clock::now()
                                                                           .time_since_epoch()
                                                                           .count())};
    std::string ext = pExtension;
    if (!ext.empty() && ext[0] != '.') ext = "." + ext;
    const std::string dir = fileaccess_detail::tempDir();
    for (int attempt = 0; attempt < 64; ++attempt) {
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(rng()));
        std::string p = path::pathJoin(dir, (pPrefix.empty() ? std::string("fm") : pPrefix) + "_" + hex + ext);
        if (exists(p)) continue;
        // WRITE would truncate; any create-capable mode is fine for a new file.
        int mode = (pMode & WRITE) ? pMode : WRITE_READ;
        auto* disk = new FileAccessDisk();
        if (!disk->openInternal(p, mode == WRITE ? WRITE_READ : mode)) {
            FileError e = disk->getStatus();
            delete disk;
            if (rError) *rError = e;
            return Ref<FileAccess>();
        }
        disk->setDeleteOnClose(!pKeep);
        if (rError) *rError = FileError::OK;
        Ref<FileAccess> r;
        r.ref(disk);
        return r;
    }
    if (rError) *rError = FileError::ALREADY_IN_USE;
    return Ref<FileAccess>();
}

inline bool FileAccess::exists(const std::string& pPath) {
#if defined(_WIN32)
    if (path::isWindowsReservedPath(pPath)) return false;
    DWORD attr = GetFileAttributesW(FileAccessDisk::wide(FileAccessDisk::fixPath(pPath)).c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st = {};
    if (::stat(pPath.c_str(), &st) != 0) return false;
    if (::access(pPath.c_str(), F_OK) != 0) return false;
    switch (st.st_mode & S_IFMT) {
        case S_IFLNK:
        case S_IFREG: return true;
        default: return false;
    }
#endif
}

#if defined(_WIN32)
namespace fileaccess_detail {
inline bool winAttrData(const std::string& p, WIN32_FILE_ATTRIBUTE_DATA& d) {
    return GetFileAttributesExW(FileAccessDisk::wide(FileAccessDisk::fixPath(p)).c_str(),
                                GetFileExInfoStandard, &d) != 0;
}
inline std::uint64_t fileTimeToUnix(const FILETIME& ft) {
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    // 100-ns intervals since 1601-01-01 → seconds since 1970-01-01.
    return (u.QuadPart / 10000000ULL) - 11644473600ULL;
}
}  // namespace fileaccess_detail
#endif

inline std::uint64_t FileAccess::getModifiedTime(const std::string& pPath) {
#if defined(_WIN32)
    if (path::isWindowsReservedPath(pPath)) return 0;
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!fileaccess_detail::winAttrData(pPath, d)) return 0;
    return fileaccess_detail::fileTimeToUnix(d.ftLastWriteTime);
#else
    struct stat st = {};
    if (!fileaccess_detail::statPath(pPath, st)) return 0;
    return static_cast<std::uint64_t>(st.st_mtime);
#endif
}

inline std::uint64_t FileAccess::getAccessTime(const std::string& pPath) {
#if defined(_WIN32)
    if (path::isWindowsReservedPath(pPath)) return 0;
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!fileaccess_detail::winAttrData(pPath, d)) return 0;
    return fileaccess_detail::fileTimeToUnix(d.ftLastAccessTime);
#else
    struct stat st = {};
    if (!fileaccess_detail::statPath(pPath, st)) return 0;
    return static_cast<std::uint64_t>(st.st_atime);
#endif
}

inline std::int64_t FileAccess::getSize(const std::string& pPath) {
#if defined(_WIN32)
    if (path::isWindowsReservedPath(pPath)) return -1;
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!fileaccess_detail::winAttrData(pPath, d) || (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return -1;
    return (static_cast<std::int64_t>(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
#else
    struct stat st = {};
    if (!fileaccess_detail::statPath(pPath, st)) return -1;
    if (!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode)) return -1;
    return static_cast<std::int64_t>(st.st_size);
#endif
}

inline std::uint32_t FileAccess::getUnixPermissions(const std::string& pPath) {
#if defined(_WIN32)
    (void)pPath;
    return 0;  // Godot: not available on Windows.
#else
    struct stat st = {};
    if (!fileaccess_detail::statPath(pPath, st)) return 0;
    return static_cast<std::uint32_t>(st.st_mode & 0xFFF);
#endif
}

inline FileError FileAccess::setUnixPermissions(const std::string& pPath, std::uint32_t pPermissions) {
#if defined(_WIN32)
    (void)pPath;
    (void)pPermissions;
    return FileError::UNAVAILABLE;
#else
    return ::chmod(pPath.c_str(), static_cast<mode_t>(pPermissions & 0xFFF)) == 0 ? FileError::OK
                                                                                   : FileError::FAILED;
#endif
}

inline bool FileAccess::getHiddenAttribute(const std::string& pPath) {
#if defined(_WIN32)
    DWORD a = GetFileAttributesW(FileAccessDisk::wide(FileAccessDisk::fixPath(pPath)).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_HIDDEN);
#elif defined(__FreeBSD__) || defined(__NetBSD__) || defined(__APPLE__)
    struct stat st = {};
    if (!fileaccess_detail::statPath(pPath, st)) return false;
    return (st.st_flags & UF_HIDDEN) != 0;
#else
    (void)pPath;
    return false;
#endif
}

inline FileError FileAccess::setHiddenAttribute(const std::string& pPath, bool pHidden) {
#if defined(_WIN32)
    std::wstring w = FileAccessDisk::wide(FileAccessDisk::fixPath(pPath));
    DWORD a = GetFileAttributesW(w.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return FileError::FAILED;
    a = pHidden ? (a | FILE_ATTRIBUTE_HIDDEN) : (a & ~DWORD(FILE_ATTRIBUTE_HIDDEN));
    return SetFileAttributesW(w.c_str(), a) ? FileError::OK : FileError::FAILED;
#elif defined(__FreeBSD__) || defined(__NetBSD__) || defined(__APPLE__)
    struct stat st = {};
    if (!fileaccess_detail::statPath(pPath, st)) return FileError::FAILED;
    int err = ::chflags(pPath.c_str(), pHidden ? (st.st_flags | UF_HIDDEN) : (st.st_flags & ~UF_HIDDEN));
    return err == 0 ? FileError::OK : FileError::FAILED;
#else
    (void)pPath;
    (void)pHidden;
    return FileError::UNAVAILABLE;
#endif
}

inline bool FileAccess::getReadOnlyAttribute(const std::string& pPath) {
#if defined(_WIN32)
    DWORD a = GetFileAttributesW(FileAccessDisk::wide(FileAccessDisk::fixPath(pPath)).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY);
#elif defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__APPLE__)
    struct stat st = {};
    if (!fileaccess_detail::statPath(pPath, st)) return false;
    return (st.st_flags & UF_IMMUTABLE) != 0;
#else
    (void)pPath;
    return false;
#endif
}

inline FileError FileAccess::setReadOnlyAttribute(const std::string& pPath, bool pReadOnly) {
#if defined(_WIN32)
    std::wstring w = FileAccessDisk::wide(FileAccessDisk::fixPath(pPath));
    DWORD a = GetFileAttributesW(w.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) return FileError::FAILED;
    a = pReadOnly ? (a | FILE_ATTRIBUTE_READONLY) : (a & ~DWORD(FILE_ATTRIBUTE_READONLY));
    return SetFileAttributesW(w.c_str(), a) ? FileError::OK : FileError::FAILED;
#elif defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__APPLE__)
    struct stat st = {};
    if (!fileaccess_detail::statPath(pPath, st)) return FileError::FAILED;
    int err = ::chflags(pPath.c_str(), pReadOnly ? (st.st_flags | UF_IMMUTABLE) : (st.st_flags & ~UF_IMMUTABLE));
    return err == 0 ? FileError::OK : FileError::FAILED;
#else
    (void)pPath;
    (void)pReadOnly;
    return FileError::UNAVAILABLE;
#endif
}

// ---- Extended attributes: Linux "user." xattrs / macOS xattrs / NTFS ADS ----
inline std::vector<std::uint8_t> FileAccess::getExtendedAttribute(const std::string& pPath,
                                                                   const std::string& pName) {
    std::vector<std::uint8_t> data;
    if (pName.empty()) return data;
#if defined(_WIN32)
    std::wstring w = FileAccessDisk::wide(FileAccessDisk::fixPath(pPath) + ":" + pName);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return data;
    LARGE_INTEGER sz;
    if (GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart < (1LL << 31)) {
        data.resize(static_cast<std::size_t>(sz.QuadPart));
        DWORD got = 0;
        if (!ReadFile(h, data.data(), static_cast<DWORD>(data.size()), &got, nullptr)) got = 0;
        data.resize(got);
    }
    CloseHandle(h);
#elif defined(__APPLE__)
    ssize_t n = ::getxattr(pPath.c_str(), pName.c_str(), nullptr, 0, 0, 0);
    if (n <= 0) return data;
    data.resize(static_cast<std::size_t>(n));
    n = ::getxattr(pPath.c_str(), pName.c_str(), data.data(), data.size(), 0, 0);
    if (n != static_cast<ssize_t>(data.size())) data.clear();
#elif defined(__linux__)
    std::string n0 = "user." + pName;
    ssize_t n = ::getxattr(pPath.c_str(), n0.c_str(), nullptr, 0);
    if (n <= 0) return data;
    data.resize(static_cast<std::size_t>(n));
    n = ::getxattr(pPath.c_str(), n0.c_str(), data.data(), data.size());
    if (n != static_cast<ssize_t>(data.size())) data.clear();
#else
    (void)pPath;
#endif
    return data;
}

inline FileError FileAccess::setExtendedAttribute(const std::string& pPath, const std::string& pName,
                                                  const std::vector<std::uint8_t>& pData) {
    if (pName.empty()) return FileError::FAILED;
#if defined(_WIN32)
    std::wstring w = FileAccessDisk::wide(FileAccessDisk::fixPath(pPath) + ":" + pName);
    HANDLE h = CreateFileW(w.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return FileError::FAILED;
    DWORD wrote = 0;
    BOOL ok = pData.empty() ? TRUE
                            : WriteFile(h, pData.data(), static_cast<DWORD>(pData.size()), &wrote, nullptr);
    CloseHandle(h);
    return ok ? FileError::OK : FileError::FAILED;
#elif defined(__APPLE__)
    return ::setxattr(pPath.c_str(), pName.c_str(), pData.data(), pData.size(), 0, 0) == 0 ? FileError::OK
                                                                                        : FileError::FAILED;
#elif defined(__linux__)
    std::string n0 = "user." + pName;
    return ::setxattr(pPath.c_str(), n0.c_str(), pData.data(), pData.size(), 0) == 0 ? FileError::OK
                                                                                  : FileError::FAILED;
#else
    (void)pPath;
    (void)pData;
    return FileError::UNAVAILABLE;
#endif
}

inline FileError FileAccess::removeExtendedAttribute(const std::string& pPath, const std::string& pName) {
    if (pName.empty()) return FileError::FAILED;
#if defined(_WIN32)
    return DeleteFileW(FileAccessDisk::wide(FileAccessDisk::fixPath(pPath) + ":" + pName).c_str())
               ? FileError::OK
               : FileError::FAILED;
#elif defined(__APPLE__)
    return ::removexattr(pPath.c_str(), pName.c_str(), 0) == 0 ? FileError::OK : FileError::FAILED;
#elif defined(__linux__)
    return ::removexattr(pPath.c_str(), ("user." + pName).c_str()) == 0 ? FileError::OK : FileError::FAILED;
#else
    (void)pPath;
    return FileError::UNAVAILABLE;
#endif
}

namespace fileaccess_detail {
// Splits a NUL-separated name list; empty entries are skipped without
// desynchronising (Godot's loop keeps `start` on an empty name).
inline std::vector<std::string> splitNulList(const char* pData, std::size_t pLen, const std::string& pPrefix) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t x = 0; x <= pLen; ++x) {
        if (x == pLen || pData[x] == '\0') {
            if (x > start) {
                std::string name(pData + start, x - start);
                if (pPrefix.empty()) out.push_back(name);
                else if (path::beginsWith(name, pPrefix)) out.push_back(name.substr(pPrefix.size()));
            }
            start = x + 1;
        }
    }
    return out;
}
}  // namespace fileaccess_detail

inline std::vector<std::string> FileAccess::getExtendedAttributesList(const std::string& pPath) {
    std::vector<std::string> ret;
#if defined(_WIN32)
    std::wstring w = FileAccessDisk::wide(FileAccessDisk::fixPath(pPath));
    HANDLE h = CreateFileW(w.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return ret;
    std::vector<std::uint8_t> block(65536);
    BOOL ok = GetFileInformationByHandleEx(h, FileStreamInfo, block.data(), static_cast<DWORD>(block.size()));
    CloseHandle(h);
    if (!ok) return ret;
    auto* info = reinterpret_cast<FILE_STREAM_INFO*>(block.data());
    for (;;) {
        if (info->StreamNameLength != 0) {
            std::string name = path::utf16ToUtf8(info->StreamName, info->StreamNameLength / sizeof(WCHAR));
            if (path::endsWith(name, ":$DATA")) {
                name = name.substr(0, name.size() - 6);
                if (!name.empty() && name[0] == ':') name = name.substr(1);
                if (!name.empty()) ret.push_back(name);
            }
        }
        if (info->NextEntryOffset == 0) break;
        info = reinterpret_cast<FILE_STREAM_INFO*>(reinterpret_cast<std::uint8_t*>(info) + info->NextEntryOffset);
    }
#elif defined(__APPLE__)
    ssize_t size = ::listxattr(pPath.c_str(), nullptr, 0, 0);
    if (size > 0) {
        std::vector<char> d(static_cast<std::size_t>(size));
        size = ::listxattr(pPath.c_str(), d.data(), d.size(), 0);
        if (size > 0) ret = fileaccess_detail::splitNulList(d.data(), static_cast<std::size_t>(size), "");
    }
#elif defined(__linux__)
    ssize_t size = ::listxattr(pPath.c_str(), nullptr, 0);
    if (size > 0) {
        std::vector<char> d(static_cast<std::size_t>(size));
        size = ::listxattr(pPath.c_str(), d.data(), d.size());
        if (size > 0) ret = fileaccess_detail::splitNulList(d.data(), static_cast<std::size_t>(size), "user.");
    }
#else
    (void)pPath;
#endif
    return ret;
}

inline std::vector<std::uint8_t> FileAccess::getFileAsBytes(const std::string& pPath, FileError* rError) {
    FileError e = FileError::OK;
    Ref<FileAccess> f = open(pPath, READ, &e);
    if (rError) *rError = e;
    if (f.isNull()) return {};
    std::vector<std::uint8_t> out = f->getBufferVector(f->getLength());
    // FM: pseudo-files (/proc, /sys, pipes) report length 0 or a stale size;
    // keep reading until EOF so they are not silently truncated/empty.
    std::vector<std::uint8_t> chunk(4096);
    for (;;) {
        std::int64_t got = f->readBuffer(chunk.data(), static_cast<std::int64_t>(chunk.size()));
        if (got <= 0) break;
        out.insert(out.end(), chunk.begin(), chunk.begin() + got);
    }
    return out;
}

inline std::string FileAccess::getFileAsString(const std::string& pPath, FileError* rError) {
    auto bytes = getFileAsBytes(pPath, rError);
    return std::string(bytes.begin(), bytes.end());
}

namespace fileaccess_detail {
template <class Hasher>
inline std::string hashFile(const std::string& pPath) {
    Ref<FileAccess> f = FileAccess::open(pPath, FileAccess::READ);
    if (f.isNull()) return "";
    Hasher h;
    std::vector<std::uint8_t> buf(64 * 1024);
    for (;;) {
        std::int64_t got = f->readBuffer(buf.data(), static_cast<std::int64_t>(buf.size()));
        if (got > 0) h.update(buf.data(), static_cast<std::size_t>(got));
        if (got < static_cast<std::int64_t>(buf.size())) break;
    }
    return hashing::toHex(h.finish());
}
}  // namespace fileaccess_detail

inline std::string FileAccess::getMd5(const std::string& pPath) {
    return fileaccess_detail::hashFile<hashing::MD5>(pPath);
}
inline std::string FileAccess::getSha256(const std::string& pPath) {
    return fileaccess_detail::hashFile<hashing::SHA256>(pPath);
}
inline std::string FileAccess::getMultipleMd5(const std::vector<std::string>& pPaths) {
    hashing::MD5 h;
    std::vector<std::uint8_t> buf(64 * 1024);
    for (const auto& p : pPaths) {
        Ref<FileAccess> f = open(p, READ);
        if (f.isNull()) continue;  // Godot: ERR_CONTINUE on unopenable files
        for (;;) {
            std::int64_t got = f->readBuffer(buf.data(), static_cast<std::int64_t>(buf.size()));
            if (got > 0) h.update(buf.data(), static_cast<std::size_t>(got));
            if (got < static_cast<std::int64_t>(buf.size())) break;
        }
    }
    return hashing::toHex(h.finish());
}

}  // namespace fm
