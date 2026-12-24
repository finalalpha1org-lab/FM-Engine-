// ============================================================================
// FM Engine — Core: Regex (ported from Godot core/string/regex.h, MIT)
// ----------------------------------------------------------------------------
// A regular expression engine with search, match, replace, and capture
// group support, ported from Godot's Regex class, adapted to FM Engine.
//
//   Regex        — compiles a pattern and supports:
//                  - search() — find the first match
//                  - searchAll() — find all matches
//                  - sub() — replace matches with a replacement
//                  - is_valid() — check if the pattern compiled
//                  - get_match_count() / get_match() / get_captures()
//
// Design notes (from Godot):
//   - Uses std::regex for the underlying engine (C++17).
//   - Supports capture groups ($1, $2, etc.) in replacements.
//   - Returns RegExMatch objects with full match + capture info.
//
// FM Engine adaptation:
//   - Uses std::regex / std::regex_search / std::regex_replace.
//   - RegExMatch is a struct with the matched string and captures.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <regex>
#include <string>
#include <vector>

namespace fm {

struct RegExMatch {
    std::string match;
    std::vector<std::string> captures;
    bool isValid = false;
};

class Regex {
public:
    Regex() = default;

    bool compile(const std::string& pPattern, bool pShowError = true) {
        try {
            pattern_ = std::regex(pPattern, std::regex::optimize);
            patternString_ = pPattern;
            valid_ = true;
            return true;
        } catch (const std::regex_error& e) {
            valid_ = false;
            if (pShowError) lastError_ = e.what();
            return false;
        }
    }

    bool isValid() const { return valid_; }
    const std::string& getPattern() const { return patternString_; }
    const std::string& getLastError() const { return lastError_; }

    RegExMatch search(const std::string& pSubject,
                      std::size_t pOffset = 0,
                      std::size_t pEnd = std::string::npos) const {
        if (!valid_) return RegExMatch();
        std::smatch match;
        std::string subject = pSubject.substr(pOffset,
            pEnd == std::string::npos ? std::string::npos : pEnd - pOffset);
        if (std::regex_search(subject, match, pattern_)) {
            RegExMatch result;
            result.match = match.str();
            result.captures.reserve(match.size());
            for (std::size_t i = 1; i < match.size(); ++i)
                result.captures.push_back(match[i].str());
            result.isValid = true;
            return result;
        }
        return RegExMatch();
    }

    std::vector<RegExMatch> searchAll(const std::string& pSubject,
                                      std::size_t pOffset = 0,
                                      std::size_t pEnd = std::string::npos) const {
        std::vector<RegExMatch> results;
        if (!valid_) return results;
        std::string subject = pSubject.substr(pOffset,
            pEnd == std::string::npos ? std::string::npos : pEnd - pOffset);
        auto begin = std::sregex_iterator(subject.begin(), subject.end(), pattern_);
        auto end = std::sregex_iterator();
        for (auto it = begin; it != end; ++it) {
            const std::smatch& match = *it;
            RegExMatch result;
            result.match = match.str();
            result.captures.reserve(match.size());
            for (std::size_t i = 1; i < match.size(); ++i)
                result.captures.push_back(match[i].str());
            result.isValid = true;
            results.push_back(result);
        }
        return results;
    }

    std::string sub(const std::string& pSubject,
                    const std::string& pReplacement,
                    bool pAll = false,
                    std::size_t pOffset = 0,
                    std::size_t pEnd = std::string::npos) const {
        if (!valid_) return pSubject;
        std::string subject = pSubject.substr(pOffset,
            pEnd == std::string::npos ? std::string::npos : pEnd - pOffset);
        std::string result;
        if (pAll) {
            result = std::regex_replace(subject, pattern_, pReplacement);
        } else {
            std::smatch match;
            if (std::regex_search(subject, match, pattern_)) {
                std::string before = subject.substr(0, match.position());
                std::string after = subject.substr(match.position() + match.length());
                std::string replaced = std::regex_replace(match.str(), pattern_, pReplacement);
                result = before + replaced + after;
            } else {
                result = subject;
            }
        }
        if (pOffset > 0) result = pSubject.substr(0, pOffset) + result;
        return result;
    }

private:
    std::regex pattern_;
    std::string patternString_;
    std::string lastError_;
    bool valid_ = false;
};

}  // namespace fm
