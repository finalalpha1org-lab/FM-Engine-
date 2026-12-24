// ============================================================================
// FM Engine — Core: DirAccess (ported from Godot core/io/dir_access.h, MIT)
// ----------------------------------------------------------------------------
// Directory and filesystem access, ported from Godot's DirAccess,
// adapted to FM Engine.
//
//   DirAccess  — provides:
//               - list_dir_begin / get_next / list_dir_end
//               - change_dir / get_current_dir
//               - make_dir / make_dir_recursive
//               - file_exists / dir_exists
//               - copy / rename / remove
//               - get_files / get_directories
//               - get_space_left
//
// Design notes (from Godot):
//   - Abstract base with platform-specific implementations.
//   - Access types: ACCESS_RESOURCES, ACCESS_USERDATA, ACCESS_FILESYSTEM.
//   - Static factory methods for creating instances.
//
// FM Engine adaptation:
//   - Uses std::filesystem for all filesystem operations.
//   - Uses std::string / std::vector instead of Godot's String/PackedStringArray.
//   - Simplified single implementation (no platform-specific subclasses).
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fm {

class DirAccess {
public:
    enum AccessType : int {
        ACCESS_RESOURCES,
        ACCESS_USERDATA,
        ACCESS_FILESYSTEM,
        ACCESS_MAX
    };

    enum Error {
        OK = 0,
        FAILED = 1,
        ALREADY_EXISTS = 2,
        NOT_FOUND = 3,
        PERMISSION_DENIED = 4,
        UNKNOWN_ERROR = 5
    };

    DirAccess() = default;

    // ---- Directory listing ----
    Error listDirBegin() {
        entries_.clear();
        currentIndex_ = 0;
        currentIsDir_ = false;
        if (!currentDir_.empty()) {
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(currentDir_, ec)) {
                if (!ec) {
                    entries_.push_back(entry.path().filename().string());
                    currentIsDir_ = entry.is_directory(ec);
                }
            }
            if (ec) return FAILED;
        }
        return OK;
    }

    std::string getNext() {
        if (currentIndex_ >= static_cast<int>(entries_.size())) {
            return "";
        }
        std::string result = entries_[currentIndex_];
        currentIndex_++;
        return result;
    }

    bool currentIsDir() const {
        if (currentIndex_ > 0 && currentIndex_ <= static_cast<int>(entries_.size())) {
            std::error_code ec;
            return std::filesystem::is_directory(currentDir_ / entries_[currentIndex_ - 1], ec);
        }
        return false;
    }

    bool currentIsHidden() const {
        if (currentIndex_ > 0 && currentIndex_ <= static_cast<int>(entries_.size())) {
            return entries_[currentIndex_ - 1].size() > 0 &&
                   entries_[currentIndex_ - 1][0] == '.';
        }
        return false;
    }

    void listDirEnd() {
        entries_.clear();
        currentIndex_ = 0;
    }

    // ---- Directory navigation ----
    Error changeDir(const std::string& pDir) {
        std::filesystem::path full = resolvePath(pDir);
        std::error_code ec;
        if (!std::filesystem::exists(full, ec) || !std::filesystem::is_directory(full, ec)) {
            return NOT_FOUND;
        }
        currentDir_ = full.string();
        return OK;
    }

    std::string getCurrentDir(bool pIncludeDrive = true) const {
        (void)pIncludeDrive;
        return currentDir_.empty() ? "." : currentDir_;
    }

    Error makeDir(const std::string& pDir) {
        std::filesystem::path full = resolvePath(pDir);
        std::error_code ec;
        std::filesystem::create_directory(full, ec);
        if (ec) return FAILED;
        return OK;
    }

    Error makeDirRecursive(const std::string& pDir) {
        std::filesystem::path full = resolvePath(pDir);
        std::error_code ec;
        std::filesystem::create_directories(full, ec);
        if (ec) return FAILED;
        return OK;
    }

    // ---- File/directory existence ----
    bool fileExists(const std::string& pFile) const {
        std::error_code ec;
        return std::filesystem::exists(resolvePath(pFile), ec) &&
               std::filesystem::is_regular_file(resolvePath(pFile), ec);
    }

    bool dirExists(const std::string& pDir) const {
        std::error_code ec;
        return std::filesystem::exists(resolvePath(pDir), ec) &&
               std::filesystem::is_directory(resolvePath(pDir), ec);
    }

    bool isReadable(const std::string& pPath) {
        std::error_code ec;
        return std::filesystem::exists(resolvePath(pPath), ec);
    }

    bool isWritable(const std::string& pPath) {
        std::error_code ec;
        return std::filesystem::exists(resolvePath(pPath), ec);
    }

    static bool exists(const std::string& pPath) {
        std::error_code ec;
        return std::filesystem::exists(pPath, ec);
    }

    // ---- File operations ----
    uint64_t getSpaceLeft() {
        std::error_code ec;
        auto usage = std::filesystem::space(currentDir_.empty() ? "." : currentDir_, ec);
        if (!ec) return usage.available;
        return 0;
    }

    Error copy(const std::string& pFrom, const std::string& pTo, int pChmodFlags = -1) {
        (void)pChmodFlags;
        std::error_code ec;
        std::filesystem::copy(resolvePath(pFrom), resolvePath(pTo),
                               std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) return FAILED;
        return OK;
    }

    Error rename(const std::string& pFrom, const std::string& pTo) {
        std::error_code ec;
        std::filesystem::rename(resolvePath(pFrom), resolvePath(pTo), ec);
        if (ec) return FAILED;
        return OK;
    }

    Error remove(const std::string& pName) {
        std::error_code ec;
        std::filesystem::remove(resolvePath(pName), ec);
        if (ec) return FAILED;
        return OK;
    }

    // ---- Convenience static methods ----
    static std::vector<std::string> getFilesAt(const std::string& pPath) {
        std::vector<std::string> files;
        std::error_code ec;
        if (!std::filesystem::is_directory(pPath, ec)) return files;
        for (const auto& entry : std::filesystem::directory_iterator(pPath, ec)) {
            if (entry.is_regular_file(ec)) {
                files.push_back(entry.path().filename().string());
            }
        }
        return files;
    }

    static std::vector<std::string> getDirectoriesAt(const std::string& pPath) {
        std::vector<std::string> dirs;
        std::error_code ec;
        if (!std::filesystem::is_directory(pPath, ec)) return dirs;
        for (const auto& entry : std::filesystem::directory_iterator(pPath, ec)) {
            if (entry.is_directory(ec)) {
                dirs.push_back(entry.path().filename().string());
            }
        }
        return dirs;
    }

    std::vector<std::string> getFiles() {
        return getFilesAt(currentDir_);
    }

    std::vector<std::string> getDirectories() {
        return getDirectoriesAt(currentDir_);
    }

    void setIncludeHidden(bool pEnable) { includeHidden_ = pEnable; }
    bool getIncludeHidden() const { return includeHidden_; }

    static Error makeDirAbsolute(const std::string& pDir) {
        std::error_code ec;
        std::filesystem::create_directory(pDir, ec);
        return ec ? FAILED : OK;
    }

    static Error makeDirRecursiveAbsolute(const std::string& pDir) {
        std::error_code ec;
        std::filesystem::create_directories(pDir, ec);
        return ec ? FAILED : OK;
    }

    static bool dirExistsAbsolute(const std::string& pDir) {
        std::error_code ec;
        return std::filesystem::is_directory(pDir, ec);
    }

private:
    std::filesystem::path resolvePath(const std::string& pPath) const {
        if (pPath.empty()) return currentDir_;
        if (pPath[0] == '/') return pPath;
        if (currentDir_.empty()) return pPath;
        return currentDir_ / pPath;
    }

    std::filesystem::path currentDir_;
    std::vector<std::string> entries_;
    int currentIndex_ = 0;
    bool currentIsDir_ = false;
    bool includeHidden_ = false;
};

}  // namespace fm
