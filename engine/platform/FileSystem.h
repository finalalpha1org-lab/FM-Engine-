#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

// FM Engine platform file system utilities.
//
// Simple static helpers around the standard C++17 filesystem library.
// No backend-specific dependencies are introduced.

namespace fm {

class FileSystem {
public:
    // Whether a file or directory exists at the given path.
    static bool exists(const std::string& path) {
        return std::filesystem::exists(path);
    }

    // Reads the whole file at `path` and returns its contents as a
    // string. Returns an empty string if the file cannot be opened.
    static std::string readFile(const std::string& path) {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            return {};
        }
        std::ostringstream contents;
        contents << file.rdbuf();
        return contents.str();
    }

    // Writes `content` to the file at `path` (overwriting any existing
    // content). Returns true on success, false if the file cannot be
    // opened for writing.
    static bool writeFile(const std::string& path, const std::string& content) {
        std::ofstream file(path, std::ios::binary);
        if (!file) {
            return false;
        }
        file << content;
        return file.good();
    }

    static bool createDirectory(const std::string& path) {
        return std::filesystem::create_directories(path);
    }

    static bool isFile(const std::string& path) {
        return std::filesystem::is_regular_file(path);
    }

    static bool isDirectory(const std::string& path) {
        return std::filesystem::is_directory(path);
    }

    // Removes a file at `path`. Returns true on success, false if the
    // file does not exist or cannot be removed.
    static bool removeFile(const std::string& path) {
        return std::filesystem::remove(path);
    }

    // Removes a directory (and all its contents) at `path`.
    // Returns true on success, false if the directory does not exist
    // or cannot be removed.
    static bool removeDirectory(const std::string& path) {
        return std::filesystem::remove_all(path) > 0;
    }

    // Copies a file from `src` to `dst`. Returns true on success.
    static bool copyFile(const std::string& src, const std::string& dst) {
        std::error_code ec;
        std::filesystem::copy(src, dst, ec);
        return !ec;
    }

    // Renames (moves) a file or directory from `src` to `dst`.
    // Returns true on success.
    static bool renameFile(const std::string& src, const std::string& dst) {
        std::error_code ec;
        std::filesystem::rename(src, dst, ec);
        return !ec;
    }

    // Returns the size of a file in bytes. Returns 0 if the file does
    // not exist or is not a regular file.
    static std::uint64_t getFileSize(const std::string& path) {
        std::error_code ec;
        std::uint64_t size = std::filesystem::file_size(path, ec);
        if (ec) return 0;
        return size;
    }

    // Returns the canonical (absolute, resolved) path. Returns an empty
    // string if the path does not exist.
    static std::string getAbsolutePath(const std::string& path) {
        std::error_code ec;
        auto abs = std::filesystem::absolute(path, ec);
        if (ec) return std::string();
        return abs.string();
    }

    // Lists all file and directory names in `path`, recursively.
    // Names are relative to `path` and use the platform separator.
    static std::vector<std::string> listDirectoryRecursive(const std::string& path) {
        std::vector<std::string> entries;
        if (!std::filesystem::is_directory(path)) return entries;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(path)) {
            entries.push_back(entry.path().string());
        }
        return entries;
    }

    // Counts the number of entries (files + directories) in `path`
    // (non-recursive). Returns 0 if the path is not a directory.
    static std::size_t countFiles(const std::string& path) {
        if (!std::filesystem::is_directory(path)) return 0;
        return static_cast<std::size_t>(
            std::distance(std::filesystem::directory_iterator(path),
                          std::filesystem::directory_iterator()));
    }

    // Appends `content` to the file at `path`. Returns true on success,
    // false if the file cannot be opened for appending.
    static bool appendToFile(const std::string& path, const std::string& content) {
        std::ofstream file(path, std::ios::app | std::ios::binary);
        if (!file) return false;
        file << content;
        return file.good();
    }

    // Creates `path` as a directory if it does not already exist.
    // Returns true if the directory exists after the call.
    static bool ensureDirectory(const std::string& path) {
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
        return !ec && std::filesystem::is_directory(path);
    }

    // Returns the filename including extension (e.g. "scene.json").
    static std::string getFileNameWithExtension(const std::string& path) {
        return std::filesystem::path(path).filename().string();
    }

    // Replaces the extension of `path` with `newExt` (e.g. ".txt").
    // If `newExt` does not start with ".", it is added automatically.
    static std::string replaceExtension(const std::string& path,
                                        const std::string& newExt) {
        auto p = std::filesystem::path(path);
        std::string ext = newExt;
        if (ext.empty() || ext[0] != '.') {
            ext = "." + ext;
        }
        p.replace_extension(ext);
        return p.string();
    }

    static std::vector<std::string> listDirectory(const std::string& path) {
        std::vector<std::string> entries;
        if (!std::filesystem::is_directory(path)) return entries;
        for (const auto& entry : std::filesystem::directory_iterator(path)) {
            entries.push_back(entry.path().filename().string());
        }
        return entries;
    }

    static std::string getFileExtension(const std::string& path) {
        return std::filesystem::path(path).extension().string();
    }

    static std::string getFileName(const std::string& path) {
        return std::filesystem::path(path).stem().string();
    }

    static std::string getParentPath(const std::string& path) {
        auto parent = std::filesystem::path(path).parent_path();
        return parent.empty() ? std::string() : parent.string();
    }

    static std::string joinPath(const std::string& a, const std::string& b) {
        return (std::filesystem::path(a) / b).string();
    }
};

} // namespace fm
