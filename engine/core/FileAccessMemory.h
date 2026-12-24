// ============================================================================
// FM Engine — Core: FileAccessMemory (ported from Godot
// core/io/file_access_memory.h, MIT)
// ----------------------------------------------------------------------------
// An in-memory file access implementation, ported from Godot's
// FileAccessMemory, adapted to FM Engine.
//
//   FileAccessMemory  — provides a FileAccess that operates on an
//                       in-memory buffer instead of a disk file.
//                       Useful for testing, temporary files, and
//                       resource caching.
//
// Design notes (from Godot):
//   - Opens a custom buffer with open_custom().
//   - All read/write operations work on the in-memory data.
//   - Supports a static registry of named memory files.
//
// FM Engine adaptation:
//   - Extends FM Engine's FileAccess base class.
//   - Uses std::vector<uint8_t> for the buffer.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/FileAccess.h>

#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

class FileAccessMemory : public FileAccess {
public:
    static void registerFile(const std::string& pName,
                             const std::vector<std::uint8_t>& pData) {
        std::lock_guard<std::mutex> lock(getRegistryMutex());
        getRegistry()[pName] = pData;
    }

    static void cleanup() {
        std::lock_guard<std::mutex> lock(getRegistryMutex());
        getRegistry().clear();
    }

    bool openCustom(const std::uint8_t* pData, std::uint64_t pLen) {
        buffer_.assign(pData, pData + pLen);
        position_ = 0;
        error_ = FileError::OK;
        status_ = FileError::OK;
        return true;
    }

    bool openInternal(const std::string& pPath, int pModeFlags) {
        (void)pModeFlags;
        std::lock_guard<std::mutex> lock(getRegistryMutex());
        auto it = getRegistry().find(pPath);
        if (it == getRegistry().end()) {
            error_ = FileError::FAIL_OPEN;
            status_ = FileError::FAIL_OPEN;
            return false;
        }
        buffer_ = it->second;
        position_ = 0;
        error_ = FileError::OK;
        status_ = FileError::OK;
        return true;
    }

    bool seek(std::int64_t pPosition) override {
        if (pPosition < 0 || pPosition > static_cast<std::int64_t>(buffer_.size())) {
            error_ = FileError::FAIL_READ;
            return false;
        }
        position_ = static_cast<std::uint64_t>(pPosition);
        return true;
    }

    bool seekEnd(std::int64_t pOffset = 0) override {
        std::int64_t target = static_cast<std::int64_t>(buffer_.size()) + pOffset;
        return seek(target);
    }

    std::int64_t getPosition() const override {
        return static_cast<std::int64_t>(position_);
    }

    std::int64_t getLength() const override {
        return static_cast<std::int64_t>(buffer_.size());
    }

    bool eofReached() const override {
        return position_ >= buffer_.size();
    }

    bool getBuffer(std::uint8_t* pDest, std::int64_t pLength) override {
        if (position_ + pLength > buffer_.size()) {
            error_ = FileError::FAIL_READ;
            return false;
        }
        std::memcpy(pDest, buffer_.data() + position_,
                    static_cast<std::size_t>(pLength));
        position_ += static_cast<std::uint64_t>(pLength);
        return true;
    }

    FileError getError() const override {
        return error_;
    }

    // Godot FileAccess::resize semantics: grows (zero-filled) or truncates.
    FileError resize(std::int64_t pLength) override {
        if (pLength < 0) return FileError::INVALID_PARAMETER;
        buffer_.resize(static_cast<std::size_t>(pLength), 0);
        if (position_ > buffer_.size()) position_ = buffer_.size();
        return FileError::OK;
    }

    void flush() override {
        // In-memory — nothing to flush.
    }

    bool storeBuffer(const std::uint8_t* pSource, std::int64_t pLength) override {
        if (position_ + pLength > buffer_.size()) {
            buffer_.resize(static_cast<std::size_t>(position_ + pLength), 0);
        }
        std::memcpy(buffer_.data() + position_, pSource,
                    static_cast<std::size_t>(pLength));
        position_ += static_cast<std::uint64_t>(pLength);
        return true;
    }

    bool fileExists(const std::string& pName) {
        std::lock_guard<std::mutex> lock(getRegistryMutex());
        return getRegistry().find(pName) != getRegistry().end();
    }

    void close() override {
        buffer_.clear();
        position_ = 0;
        status_ = FileError::OK;
        error_ = FileError::OK;
    }

private:
    static std::mutex& getRegistryMutex() {
        static std::mutex m;
        return m;
    }
    static std::unordered_map<std::string, std::vector<std::uint8_t>>& getRegistry() {
        static std::unordered_map<std::string, std::vector<std::uint8_t>> r;
        return r;
    }

    std::vector<std::uint8_t> buffer_;
    std::uint64_t position_ = 0;
};

}  // namespace fm
