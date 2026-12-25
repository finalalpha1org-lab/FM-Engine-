// ============================================================================
// FM Engine — Core: ConfigFile (ported from Godot core/io/config_file.h, MIT)
// ----------------------------------------------------------------------------
// An INI-style configuration file reader/writer, ported from Godot's
// ConfigFile, adapted to FM Engine.
//
//   ConfigFile   — stores sections of key/value pairs. Supports load/
//                  save, get/set value, section/key queries, and
//                  encrypted variants (stubbed — uses plain I/O in
//                  FM Engine's header-only build).
//
// Design notes (from Godot):
//   - File format: sections in [brackets], key=value pairs.
//   - get_value / set_value with typed defaults.
//   - has_section / has_section_key for existence checks.
//   - get_sections / get_section_keys for enumeration.
//   - Comments start with ";" or "#".
//
// FM Engine adaptation:
//   - Uses FileSystem (platform/FileSystem.h) for I/O.
//   - Values stored as strings; typed getters parse on demand.
//   - Encryption is stubbed (FM Engine doesn't have TLS in header-only
//     builds; use the plain variants).
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <platform/FileSystem.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fm {

class ConfigFile {
public:
    ConfigFile() = default;

    // ---- Value access ----
    void setValue(const std::string& pSection, const std::string& pKey,
                  const std::string& pValue) {
        sections_[pSection][pKey] = pValue;
    }

    std::string getValue(const std::string& pSection,
                         const std::string& pKey,
                         const std::string& pDefault = "") const {
        auto sect = sections_.find(pSection);
        if (sect == sections_.end()) return pDefault;
        auto val = sect->second.find(pKey);
        if (val == sect->second.end()) return pDefault;
        return val->second;
    }

    // Typed getters (parse the stored string).
    int getInt(const std::string& pSection, const std::string& pKey,
               int pDefault = 0) const {
        std::string v = getValue(pSection, pKey);
        if (v.empty()) return pDefault;
        try { return std::stoi(v); } catch (...) { return pDefault; }
    }

    double getDouble(const std::string& pSection, const std::string& pKey,
                     double pDefault = 0.0) const {
        std::string v = getValue(pSection, pKey);
        if (v.empty()) return pDefault;
        try { return std::stod(v); } catch (...) { return pDefault; }
    }

    bool getBool(const std::string& pSection, const std::string& pKey,
                 bool pDefault = false) const {
        std::string v = getValue(pSection, pKey);
        if (v.empty()) return pDefault;
        return v == "true" || v == "1" || v == "yes" || v == "on";
    }

    // ---- Existence ----
    bool hasSection(const std::string& pSection) const {
        return sections_.find(pSection) != sections_.end();
    }
    bool hasSectionKey(const std::string& pSection,
                       const std::string& pKey) const {
        auto sect = sections_.find(pSection);
        if (sect == sections_.end()) return false;
        return sect->second.find(pKey) != sect->second.end();
    }

    // ---- Enumeration ----
    std::vector<std::string> getSections() const {
        std::vector<std::string> result;
        for (const auto& [name, _] : sections_) {
            result.push_back(name);
        }
        return result;
    }

    std::vector<std::string> getSectionKeys(const std::string& pSection) const {
        std::vector<std::string> result;
        auto sect = sections_.find(pSection);
        if (sect == sections_.end()) return result;
        for (const auto& [key, _] : sect->second) {
            result.push_back(key);
        }
        return result;
    }

    // ---- Remove ----
    void removeSection(const std::string& pSection) {
        sections_.erase(pSection);
    }
    void removeSectionKey(const std::string& pSection,
                          const std::string& pKey) {
        auto sect = sections_.find(pSection);
        if (sect != sections_.end()) {
            sect->second.erase(pKey);
        }
    }

    // ---- Load / Save ----
    // Loads from an INI-formatted file. Returns true on success.
    bool load(const std::string& pPath) {
        std::string content = FileSystem::readFile(pPath);
        if (content.empty()) return false;
        return parse(content);
    }

    // Parses INI content from a string. Returns true on success.
    bool parse(const std::string& pContent) {
        sections_.clear();
        std::string currentSection;
        std::size_t pos = 0;
        while (pos < pContent.size()) {
            // Skip whitespace and newlines.
            while (pos < pContent.size() &&
                   (pContent[pos] == ' ' || pContent[pos] == '\t' ||
                    pContent[pos] == '\r')) {
                ++pos;
            }
            if (pos >= pContent.size()) break;

            // Comments.
            if (pContent[pos] == ';' || pContent[pos] == '#') {
                while (pos < pContent.size() && pContent[pos] != '\n') ++pos;
                continue;
            }

            // Newline.
            if (pContent[pos] == '\n') { ++pos; continue; }

            // Section header [name].
            if (pContent[pos] == '[') {
                ++pos;
                std::string name;
                while (pos < pContent.size() && pContent[pos] != ']' &&
                       pContent[pos] != '\n') {
                    name.push_back(pContent[pos]);
                    ++pos;
                }
                // Trim.
                name = trim(name);
                currentSection = name;
                if (pos < pContent.size() && pContent[pos] == ']') ++pos;
                continue;
            }

            // key=value.
            std::string key;
            while (pos < pContent.size() && pContent[pos] != '=' &&
                   pContent[pos] != '\n') {
                key.push_back(pContent[pos]);
                ++pos;
            }
            if (pos < pContent.size() && pContent[pos] == '=') {
                ++pos;
                std::string value;
                while (pos < pContent.size() && pContent[pos] != '\n') {
                    value.push_back(pContent[pos]);
                    ++pos;
                }
                key = trim(key);
                value = trim(value);
                if (!key.empty()) {
                    sections_[currentSection][key] = value;
                }
            }
        }
        return true;
    }

    // Saves to an INI-formatted file. Returns true on success.
    bool save(const std::string& pPath) {
        std::string out;
        for (const auto& [section, keys] : sections_) {
            out += "[" + section + "]\n";
            for (const auto& [key, value] : keys) {
                out += key + "=" + value + "\n";
            }
            out += "\n";
        }
        return FileSystem::writeFile(pPath, out);
    }

private:
    static std::string trim(const std::string& pStr) {
        std::size_t begin = 0;
        while (begin < pStr.size() &&
               (pStr[begin] == ' ' || pStr[begin] == '\t' ||
                pStr[begin] == '\r')) {
            ++begin;
        }
        std::size_t end = pStr.size();
        while (end > begin &&
               (pStr[end - 1] == ' ' || pStr[end - 1] == '\t' ||
                pStr[end - 1] == '\r')) {
            --end;
        }
        return pStr.substr(begin, end - begin);
    }

    // section -> (key -> value)
    std::map<std::string, std::map<std::string, std::string>> sections_;
};

}  // namespace fm
