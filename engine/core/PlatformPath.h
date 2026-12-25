// ============================================================================
// FM Engine — Core: PlatformPath (string/path helpers for the OS drivers)
// ----------------------------------------------------------------------------
// Godot reference:
//   core/string/ustring.cpp   String::simplify_path / is_absolute_path /
//                             is_network_share_path / path_join /
//                             get_base_dir / get_file / utf16()
//   drivers/windows/file_access_windows.cpp  is_path_invalid + the reserved
//                             device-name table (con, prn, aux, nul, com0-9,
//                             lpt0-9 and the superscript ¹²³ variants)
//   drivers/windows/*        "\\?\" long-path prefixing in fix_path()
//   drivers/unix/os_unix.cpp  OS_Unix::expand_path ("~" and "$VAR")
//
// Everything here is pure logic with no OS calls, so the Windows-specific
// rules are fully unit-tested on Linux.
//
// Improvements over Godot:
//   - simplifyPath() also recognises back-slash drive paths ("C:\a\..\b");
//     Godot's `p < s.find_char('/')` check fails when the path contains no
//     forward slash at all and leaves the drive unparsed.
//   - utf8ToUtf16 / utf16ToUtf8 are strict: invalid UTF-8 sequences and
//     lone surrogates become U+FFFD instead of producing undefined output.
//   - windowsLongPath() keeps UNC shares working by emitting the documented
//     "\\?\UNC\server\share" form (Godot skips prefixing for shares, which
//     re-introduces the MAX_PATH limit for them).
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace fm {
namespace path {

inline bool isAsciiAlnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

inline std::string toLowerAscii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

inline bool beginsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
inline bool endsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

inline bool isNetworkSharePath(const std::string& s) {
    return beginsWith(s, "//") || beginsWith(s, "\\\\");
}

// Godot String::is_absolute_path().
inline bool isAbsolutePath(const std::string& s) {
    if (s.size() > 1) {
        return s[0] == '/' || s[0] == '\\' || s.find(":/") != std::string::npos ||
               s.find(":\\") != std::string::npos;
    }
    if (s.size() == 1) return s[0] == '/' || s[0] == '\\';
    return false;
}
inline bool isRelativePath(const std::string& s) { return !isAbsolutePath(s); }

// Godot String::simplify_path() with the back-slash drive fix.
inline std::string simplifyPath(const std::string& pPath) {
    std::string s = pPath;
    std::string drive;
    bool found = false;
    std::size_t p = s.find("://");
    if (p != std::string::npos && p > 0) {
        bool onlyChars = true;
        for (std::size_t i = 0; i < p; ++i) {
            if (!isAsciiAlnum(s[i])) { onlyChars = false; break; }
        }
        if (onlyChars) {
            found = true;
            drive = s.substr(0, p + 3);
            s = s.substr(p + 3);
        }
    }
    if (!found) {
        if (isNetworkSharePath(s)) {
            drive = s.substr(0, 2);
            s = s.substr(2);
        } else if (beginsWith(s, "/") || beginsWith(s, "\\")) {
            drive = s.substr(0, 1);
            s = s.substr(1);
        } else {
            std::size_t d = s.find(":/");
            if (d == std::string::npos) d = s.find(":\\");
            if (d != std::string::npos) {
                std::size_t firstSep = s.find_first_of("/\\");
                // FM fix: compare against the first separator of *either* kind.
                if (firstSep == std::string::npos || d < firstSep) {
                    drive = s.substr(0, d + 2);
                    s = s.substr(d + 2);
                }
            }
        }
    }
    for (char& c : s)
        if (c == '\\') c = '/';
    std::vector<std::string> dirs;
    {
        std::string cur;
        for (char c : s) {
            if (c == '/') {
                if (!cur.empty()) dirs.push_back(cur);
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
        if (!cur.empty()) dirs.push_back(cur);
    }
    bool absolute = isAbsolutePath(pPath) && !beginsWith(pPath, "res://");
    for (int i = 0; i < static_cast<int>(dirs.size()); ++i) {
        const std::string d = dirs[i];
        if (d == ".") {
            dirs.erase(dirs.begin() + i);
            --i;
        } else if (d == "..") {
            if (i != 0 && dirs[i - 1] != "..") {
                dirs.erase(dirs.begin() + i);
                dirs.erase(dirs.begin() + (i - 1));
                i -= 2;
            } else if (absolute && i == 0) {
                dirs.erase(dirs.begin() + i);
                --i;
            }
        }
    }
    std::string out;
    for (std::size_t i = 0; i < dirs.size(); ++i) {
        if (i > 0) out += "/";
        out += dirs[i];
    }
    // Normalise the drive separator to '/', as Godot's callers expect.
    for (char& c : drive)
        if (c == '\\' && drive.size() > 2) c = '/';
    return drive + out;
}

// Godot String::path_join().
inline std::string pathJoin(const std::string& pBase, const std::string& pFile) {
    if (pBase.empty()) return pFile;
    if (pBase.back() == '/' || (!pFile.empty() && pFile[0] == '/')) return pBase + pFile;
    return pBase + "/" + pFile;
}

// Godot String::get_base_dir() (simplified for plain filesystem paths).
inline std::string getBaseDir(const std::string& pPath) {
    std::size_t sep = pPath.find_last_of("/\\");
    if (sep == std::string::npos) return "";
    if (sep == 0) return pPath.substr(0, 1);
    if (sep == 2 && pPath[1] == ':') return pPath.substr(0, 3);  // "C:/"
    return pPath.substr(0, sep);
}

inline std::string getFile(const std::string& pPath) {
    std::size_t sep = pPath.find_last_of("/\\");
    return sep == std::string::npos ? pPath : pPath.substr(sep + 1);
}

inline std::string getExtension(const std::string& pPath) {
    std::string f = getFile(pPath);
    std::size_t dot = f.rfind('.');
    return dot == std::string::npos ? "" : f.substr(dot + 1);
}

// Godot String::is_valid_filename(): non-empty, no leading/trailing
// whitespace, none of  : / \\ ? * " | % < >  and not "." / "..".
inline bool isValidFilename(const std::string& s) {
    if (s.empty() || s == "." || s == "..") return false;
    auto ws = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; };
    if (ws(s.front()) || ws(s.back())) return false;
    for (char c : s) {
        if (static_cast<unsigned char>(c) < 32) return false;  // FM: control chars
        switch (c) {
            case ':': case '/': case '\\': case '?': case '*': case '"': case '|': case '%':
            case '<': case '>':
                return false;
            default: break;
        }
    }
    return true;
}

// Godot String::uri_file_decode(): %XX escapes only ('+' stays literal).
inline std::string uriFileDecode(const std::string& s) {
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 &&
            hex(s[i + 2]) >= 0) {
            out.push_back(static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2])));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

// ----------------------------------------------------------------------------
// UTF-8 <-> UTF-16 (for Win32 *W APIs; also used by tests on every OS).
// ----------------------------------------------------------------------------
inline std::u16string utf8ToUtf16(const std::string& pUtf8) {
    std::u16string out;
    out.reserve(pUtf8.size());
    const auto* s = reinterpret_cast<const unsigned char*>(pUtf8.data());
    const std::size_t n = pUtf8.size();
    std::size_t i = 0;
    while (i < n) {
        std::uint32_t cp = 0xFFFD;
        unsigned char c = s[i];
        std::size_t len = 1;
        if (c < 0x80) {
            cp = c;
        } else if ((c & 0xE0) == 0xC0) {
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4;
        } else {
            len = 0;  // invalid lead byte
        }
        if (len > 1) {
            if (i + len > n) {
                cp = 0xFFFD;
                len = 1;
            } else {
                bool ok = true;
                std::uint32_t v = c & (0xFF >> (len + 1));
                for (std::size_t k = 1; k < len; ++k) {
                    if ((s[i + k] & 0xC0) != 0x80) { ok = false; break; }
                    v = (v << 6) | (s[i + k] & 0x3F);
                }
                // Reject overlongs, surrogates and out-of-range values.
                static const std::uint32_t kMin[5] = {0, 0, 0x80, 0x800, 0x10000};
                if (!ok || v < kMin[len] || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) {
                    cp = 0xFFFD;
                    len = 1;
                } else {
                    cp = v;
                }
            }
        } else if (len == 0) {
            cp = 0xFFFD;
            len = 1;
        }
        i += len;
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(static_cast<char16_t>(cp));
        }
    }
    return out;
}

inline void appendUtf8(std::string& rOut, std::uint32_t cp) {
    if (cp < 0x80) {
        rOut.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        rOut.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        rOut.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        rOut.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        rOut.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        rOut.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        rOut.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        rOut.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        rOut.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        rOut.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

template <class CharT>
inline std::string utf16ToUtf8(const CharT* pData, std::size_t pLen) {
    static_assert(sizeof(CharT) == 2, "UTF-16 code units must be 16-bit");
    std::string out;
    out.reserve(pLen);
    for (std::size_t i = 0; i < pLen; ++i) {
        std::uint32_t u = static_cast<std::uint16_t>(pData[i]);
        if (u >= 0xD800 && u <= 0xDBFF) {
            if (i + 1 < pLen) {
                std::uint32_t lo = static_cast<std::uint16_t>(pData[i + 1]);
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    appendUtf8(out, 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00));
                    ++i;
                    continue;
                }
            }
            appendUtf8(out, 0xFFFD);
        } else if (u >= 0xDC00 && u <= 0xDFFF) {
            appendUtf8(out, 0xFFFD);
        } else {
            appendUtf8(out, u);
        }
    }
    return out;
}
inline std::string utf16ToUtf8(const std::u16string& s) { return utf16ToUtf8(s.data(), s.size()); }

// Strict UTF-8 validity check (Godot String::append_utf8 returns ERR_INVALID_DATA).
inline bool isValidUtf8(const std::string& s) {
    // Invalid sequences are replaced by U+FFFD, so a lossless round trip
    // means every byte was valid (a literal U+FFFD also round-trips).
    return utf16ToUtf8(utf8ToUtf16(s)) == s;
}

// ----------------------------------------------------------------------------
// Windows path rules (pure logic; used by FileAccess/DirAccess on Windows).
// ----------------------------------------------------------------------------

// Godot FileAccessWindows::is_path_invalid: reserved DOS device names (with
// any extension) and names ending in '.' or ' ' cannot be created on Windows.
inline bool isWindowsReservedPath(const std::string& pPath) {
    std::string fname = toLowerAscii(getFile(pPath));
    if (fname.empty()) return false;
    if (endsWith(fname, ".") || endsWith(fname, " ")) return true;
    std::size_t dot = fname.find('.');
    if (dot != std::string::npos) fname = fname.substr(0, dot);
    static const char* kReserved[] = {
        "con",  "prn",  "aux",  "nul",  "com0", "com1", "com2", "com3", "com4", "com5",
        "com6", "com7", "com8", "com9", "com\xC2\xB9", "com\xC2\xB2", "com\xC2\xB3",
        "lpt0", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
        "lpt\xC2\xB9", "lpt\xC2\xB2", "lpt\xC2\xB3"};
    for (const char* r : kReserved)
        if (fname == r) return true;
    return false;
}

// Godot FileAccessWindows::fix_path: absolute, simplified, back-slashed and
// "\\?\"-prefixed so that paths longer than MAX_PATH work.
inline std::string windowsLongPath(const std::string& pAbsolutePath) {
    std::string p = pAbsolutePath;
    if (beginsWith(p, "\\\\?\\")) return p;
    p = simplifyPath(p);
    bool unc = isNetworkSharePath(p);
    for (char& c : p)
        if (c == '/') c = '\\';
    if (unc) return "\\\\?\\UNC\\" + p.substr(2);
    return "\\\\?\\" + p;
}

inline std::string stripWindowsLongPrefix(const std::string& pPath) {
    std::string p = pPath;
    if (beginsWith(p, "\\\\?\\UNC\\")) p = "\\\\" + p.substr(8);
    else if (beginsWith(p, "\\\\?\\")) p = p.substr(4);
    for (char& c : p)
        if (c == '\\') c = '/';
    return p;
}

// ----------------------------------------------------------------------------
// OS_Unix::expand_path — "~" / "~/x" → $HOME, "$VAR" / "$VAR_2" → value.
// Unset variables are left verbatim (Godot behaviour). The lookup function is
// injectable so it can be tested without touching the real environment.
// ----------------------------------------------------------------------------
inline std::string expandPath(const std::string& pPath,
                              const std::function<std::string(const std::string&)>& pGetEnv) {
    std::string path = pPath;
    if (beginsWith(path, "~/") || path == "~") {
        std::string home = pGetEnv("HOME");
        if (home.empty()) home = pGetEnv("USERPROFILE");  // FM: Windows fallback
        if (!home.empty()) path = home + path.substr(1);
    }
    auto isAlpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    std::size_t pos = 0;
    while (pos < path.size()) {
        std::size_t dollar = path.find('$', pos);
        if (dollar == std::string::npos) break;
        std::size_t begin = dollar + 1;
        if (begin >= path.size()) break;
        if (!(isAlpha(path[begin]) || path[begin] == '_')) {
            pos = dollar + 1;
            continue;
        }
        std::size_t end = begin + 1;
        while (end < path.size() && (isAsciiAlnum(path[end]) || path[end] == '_')) ++end;
        std::string name = path.substr(begin, end - begin);
        std::string value = pGetEnv(name);
        if (!value.empty()) {
            path = path.substr(0, dollar) + value + path.substr(end);
            pos = dollar + value.size();
        } else {
            pos = end;
        }
    }
    return path;
}

inline std::string expandPath(const std::string& pPath) {
    return expandPath(pPath, [](const std::string& k) {
        const char* v = std::getenv(k.c_str());
        return v ? std::string(v) : std::string();
    });
}

}  // namespace path
}  // namespace fm
