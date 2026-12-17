#pragma once
#include <filesystem>
#include <fstream>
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

    static bool isDirectory(const std::string& path) {
        return std::filesystem::is_directory(path);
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
