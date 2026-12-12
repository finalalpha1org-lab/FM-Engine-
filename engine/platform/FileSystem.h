#pragma once
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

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
};

} // namespace fm
