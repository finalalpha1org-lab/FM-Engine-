// ============================================================================
// FM Engine — Core: FileAccess (ported from Godot core/io/file_access.h, MIT)
// ----------------------------------------------------------------------------
// A file I/O abstraction with read/write modes, ported from Godot's
// FileAccess, adapted to FM Engine.
//
//   FileAccess       — abstract base for file access. Provides static
//                      open() factory, read/store primitives, position
//                      management, and binary buffer I/O.
//   FileAccessPack   — a FileAccess implementation backed by a memory
//                      buffer (for in-memory file systems).
//   FileAccessDisk   — a FileAccess implementation backed by the real
//                      filesystem (via FileSystem).
//
// Design notes (from Godot):
//   - Modes: READ, WRITE, READ_WRITE, WRITE_READ.
//   - open() returns a Ref<FileAccess> or null on failure.
//   - get_status() / get_error() report open/read/write state.
//   - read() / store() for primitive types.
//   - get_len() / get_position() / seek() for position management.
//   - store_buffer() / get_buffer() for binary I/O.
//
// FM Engine adaptation:
//   - Uses Ref<FileAccess> (from RefCounted.h) for lifetime management.
//   - FileAccessDisk wraps std::fstream (via FileSystem).
//   - FileAccessPack wraps std::vector<uint8_t>.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/RefCounted.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace fm {

// Error codes (simplified from Godot's Error enum).
enum class FileError {
    OK = 0,
    FAIL_OPEN,
    FAIL_READ,
    FAIL_WRITE,
    FAIL_SEEK,
    FAIL_EOF,
    ERR_UNSUPPORTED,
};

class FileAccess : public RefCounted {
public:
    enum Mode {
        READ = 1,
        WRITE = 2,
        READ_WRITE = READ | WRITE,
        WRITE_READ = WRITE | READ,
    };

    FileAccess() = default;
    virtual ~FileAccess() override = default;

    // ---- Status / Error ----
    virtual FileError getStatus() const { return status_; }
    virtual FileError getError() const { return error_; }

    // ---- Length / Position ----
    virtual std::int64_t getLength() const = 0;
    virtual std::int64_t getPosition() const = 0;
    virtual bool seek(std::int64_t pPosition) = 0;
    virtual bool seekEnd(std::int64_t pOffset = 0) = 0;
    virtual bool rewind() { return seek(0); }

    // ---- Primitive read ----
    virtual std::uint8_t get8Bit() {
        std::uint8_t v = 0;
        if (!getBuffer(reinterpret_cast<std::uint8_t*>(&v), 1)) {
            error_ = FileError::FAIL_READ;
        }
        return v;
    }
    virtual std::uint16_t get16Bit() {
        std::uint16_t v = 0;
        if (!getBuffer(reinterpret_cast<std::uint8_t*>(&v), 2)) {
            error_ = FileError::FAIL_READ;
        }
        return v;
    }
    virtual std::uint32_t get32Bit() {
        std::uint32_t v = 0;
        if (!getBuffer(reinterpret_cast<std::uint8_t*>(&v), 4)) {
            error_ = FileError::FAIL_READ;
        }
        return v;
    }
    virtual std::uint64_t get64Bit() {
        std::uint64_t v = 0;
        if (!getBuffer(reinterpret_cast<std::uint8_t*>(&v), 8)) {
            error_ = FileError::FAIL_READ;
        }
        return v;
    }
    virtual float getFloat() {
        float v = 0.0f;
        if (!getBuffer(reinterpret_cast<std::uint8_t*>(&v), sizeof(float))) {
            error_ = FileError::FAIL_READ;
        }
        return v;
    }
    virtual double getDouble() {
        double v = 0.0;
        if (!getBuffer(reinterpret_cast<std::uint8_t*>(&v), sizeof(double))) {
            error_ = FileError::FAIL_READ;
        }
        return v;
    }
    virtual std::string getLine() {
        std::string line;
        char c;
        while (getBuffer(reinterpret_cast<std::uint8_t*>(&c), 1)) {
            if (c == '\n') break;
            if (c != '\r') line.push_back(c);
        }
        return line;
    }

    // ---- Primitive write ----
    virtual bool store8(std::uint8_t pValue) {
        return storeBuffer(reinterpret_cast<const std::uint8_t*>(&pValue), 1);
    }
    virtual bool store16(std::uint16_t pValue) {
        return storeBuffer(reinterpret_cast<const std::uint8_t*>(&pValue), 2);
    }
    virtual bool store32(std::uint32_t pValue) {
        return storeBuffer(reinterpret_cast<const std::uint8_t*>(&pValue), 4);
    }
    virtual bool store64(std::uint64_t pValue) {
        return storeBuffer(reinterpret_cast<const std::uint8_t*>(&pValue), 8);
    }
    virtual bool storeFloat(float pValue) {
        return storeBuffer(reinterpret_cast<const std::uint8_t*>(&pValue),
                           sizeof(float));
    }
    virtual bool storeDouble(double pValue) {
        return storeBuffer(reinterpret_cast<const std::uint8_t*>(&pValue),
                           sizeof(double));
    }
    virtual bool storeLine(const std::string& pLine) {
        if (!storeBuffer(reinterpret_cast<const std::uint8_t*>(pLine.data()),
                         pLine.size())) {
            return false;
        }
        std::uint8_t nl = '\n';
        return storeBuffer(&nl, 1);
    }

    // ---- Buffer I/O ----
    virtual bool getBuffer(std::uint8_t* pDest, std::int64_t pLength) = 0;
    virtual bool storeBuffer(const std::uint8_t* pSource,
                             std::int64_t pLength) = 0;

    // ---- Static factory ----
    // Opens a file with the given mode. Returns null on failure.
    static Ref<FileAccess> open(const std::string& pPath, int pMode);

protected:
    FileError status_ = FileError::OK;
    FileError error_ = FileError::OK;
};

// ============================================================================
// FileAccessDisk — disk-backed file access
// ============================================================================
class FileAccessDisk : public FileAccess {
public:
    FileAccessDisk() = default;
    ~FileAccessDisk() override {
        if (file_.is_open()) file_.close();
    }

    bool openInternal(const std::string& pPath, int pMode) {
        std::ios::openmode mode = std::ios::binary;
        if (pMode & FileAccess::READ) mode |= std::ios::in;
        if (pMode & FileAccess::WRITE) mode |= std::ios::out;
        file_.open(pPath, mode);
        if (!file_.is_open()) {
            status_ = FileError::FAIL_OPEN;
            return false;
        }
        status_ = FileError::OK;
        return true;
    }

    std::int64_t getLength() const override {
        if (!file_.is_open()) return 0;
        auto cur = file_.tellg();
        file_.seekg(0, std::ios::end);
        auto len = file_.tellg();
        file_.seekg(cur);
        return len;
    }

    std::int64_t getPosition() const override {
        if (!file_.is_open()) return 0;
        return file_.tellg();
    }

    bool seek(std::int64_t pPosition) override {
        if (!file_.is_open()) { error_ = FileError::FAIL_SEEK; return false; }
        file_.seekp(pPosition);
        file_.seekg(pPosition);
        if (file_.fail()) { error_ = FileError::FAIL_SEEK; return false; }
        return true;
    }

    bool seekEnd(std::int64_t pOffset = 0) override {
        if (!file_.is_open()) { error_ = FileError::FAIL_SEEK; return false; }
        file_.seekp(pOffset, std::ios::end);
        file_.seekg(pOffset, std::ios::end);
        if (file_.fail()) { error_ = FileError::FAIL_SEEK; return false; }
        return true;
    }

    bool getBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        if (!file_.is_open()) { error_ = FileError::FAIL_READ; return false; }
        file_.read(reinterpret_cast<char*>(pDest), pLength);
        if (file_.gcount() < pLength) {
            error_ = FileError::FAIL_EOF;
            return false;
        }
        return true;
    }

    bool storeBuffer(const std::uint8_t* pSource,
                     std::int64_t pLength) override {
        if (!file_.is_open()) { error_ = FileError::FAIL_WRITE; return false; }
        file_.write(reinterpret_cast<const char*>(pSource), pLength);
        if (!file_.good()) {
            error_ = FileError::FAIL_WRITE;
            return false;
        }
        return true;
    }

private:
    mutable std::fstream file_;
};

// ============================================================================
// FileAccessPack — memory-buffer file access
// ============================================================================
class FileAccessPack : public FileAccess {
public:
    FileAccessPack() = default;

    // Constructs from a buffer (copies the data).
    explicit FileAccessPack(std::vector<std::uint8_t> pBuffer)
        : buffer_(std::move(pBuffer)) {}

    // Constructs from a string (treated as bytes).
    explicit FileAccessPack(const std::string& pData) {
        buffer_.assign(pData.begin(), pData.end());
    }

    std::int64_t getLength() const override {
        return static_cast<std::int64_t>(buffer_.size());
    }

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
        std::int64_t end = buffer_.size() + pOffset;
        return seek(end);
    }

    bool getBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        if (position_ + pLength > static_cast<std::int64_t>(buffer_.size())) {
            error_ = FileError::FAIL_EOF;
            return false;
        }
        std::copy(buffer_.begin() + position_,
                  buffer_.begin() + position_ + pLength, pDest);
        position_ += pLength;
        return true;
    }

    bool storeBuffer(const std::uint8_t* pSource,
                     std::int64_t pLength) override {
        // Append-only for pack files.
        buffer_.insert(buffer_.end(), pSource, pSource + pLength);
        position_ += pLength;
        return true;
    }

    const std::vector<std::uint8_t>& getBufferData() const { return buffer_; }

private:
    std::vector<std::uint8_t> buffer_;
    std::int64_t position_ = 0;
};

// ============================================================================
// Static factory implementation
// ============================================================================
inline Ref<FileAccess> FileAccess::open(const std::string& pPath, int pMode) {
    // Create with new — the Ref takes ownership via initRef() and will
    // delete the object when the refcount reaches zero. Do NOT use
    // make_shared here, as it would double-delete with Ref's ownership.
    auto* disk = new FileAccessDisk();
    if (!disk->openInternal(pPath, pMode)) {
        delete disk;
        return Ref<FileAccess>();
    }
    // ref() calls initRef() internally (refPointer<true>).
    Ref<FileAccess> result;
    result.ref(disk);
    return result;
}

}  // namespace fm
