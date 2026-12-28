#pragma once
// FM Engine — game exporter (C++20, header-only). Used by `fm_editor --export` and POST /__fm/export.
//
// Every exported game is the same runtime: the FM game player (player.html + js/player.js) running
// the C++ engine compiled to WebAssembly (wasm/fm_engine.js) on the exported project
// (game/project.fm). The "game bundle" is identical on every platform; only the host differs:
//
//   web      <out>/<Name>-web/                      the bundle (any static web server, itch.io, ...)
//   windows  <out>/<Name>-windows/<Name>.exe + data/  fm_player.exe template (WebView2)
//   linux    <out>/<Name>-linux/<Name> + data/        fm_player template (WebKitGTK 4.1)
//   macos    <out>/<Name>-macos/<Name>.app            fm_player template (WKWebView), ad-hoc signed on macOS
//   android  <out>/<Name>-android/project (+ <Name>.apk with build)   Gradle project, Android WebView
//   ios      <out>/<Name>-ios/project (+ <Name>.app / .ipa with build)  CMake -> Xcode project, WKWebView
//
// Templates: <templates>/{windows,linux,macos}/fm_player[.exe], <templates>/android, <templates>/ios
// (the suite ships them in <suite>/templates; in a source tree they are export/ + the build dir).
// Mobile builds use the platform toolchains when present: Gradle + Android SDK (ANDROID_HOME) and
// JDK 17 for Android; CMake + Xcode for iOS (macOS only). Without them the exporter writes the
// ready-to-build project and says exactly what is missing.

#include "DesktopPlatform.h"

#include <shared/Json.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace fm::desktop {

struct GameExportOptions {
    std::string platform;         // web | windows | linux | macos | android | ios
    std::string name = "FM Game"; // display name
    std::string appId;            // reverse-DNS id; default com.fmengine.<slug>
    std::string version = "1.0.0";
    int versionCode = 1;
    std::string project;          // the .fm project bytes (FMPROJ...)
    fs::path outDir;              // parent folder of the export
    bool build = true;            // mobile: run Gradle / Xcode when available
    int width = 1280, height = 720;
    bool resizable = true;
    std::string orientation = "landscape";  // mobile: landscape | portrait | sensor
    // Android release signing (assembleRelease); empty = debug-signed APK.
    std::string keystore, keystorePassword, keyAlias, keyPassword;
    // iOS: iphonesimulator (no signing) or iphoneos (needs an Apple development team).
    std::string iosSdk = "iphonesimulator";
    std::string iosTeam;
};

struct GameExportResult {
    bool ok = false;
    std::string error;
    fs::path output;    // the export folder
    fs::path artifact;  // the runnable/installable thing (exe, .app, .apk, .ipa, index.html)
    fs::path log;       // toolchain output
    std::vector<std::string> steps;
    std::vector<std::string> notes;
};

inline const std::vector<std::string>& gameExportPlatforms() {
    static const std::vector<std::string> p{"web", "windows", "linux", "macos", "android", "ios"};
    return p;
}

inline std::string hostDesktopPlatform() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#else
    return "linux";
#endif
}

// File-name-safe game name: letters, digits, '-', '_' (spaces become '-').
inline std::string gameSlug(const std::string& name) {
    std::string s;
    for (unsigned char c : name) {
        if (std::isalnum(c) || c == '-' || c == '_') s += static_cast<char>(c);
        else if ((c == ' ' || c == '.') && !s.empty() && s.back() != '-') s += '-';
    }
    while (!s.empty() && s.back() == '-') s.pop_back();
    if (s.size() > 48) s.resize(48);
    return s.empty() ? std::string("Game") : s;
}

inline bool validAppId(const std::string& id) {
    if (id.size() < 3 || id.size() > 150) return false;
    bool segStart = true;
    int dots = 0;
    for (char c : id) {
        if (c == '.') { if (segStart) return false; segStart = true; ++dots; continue; }
        if (segStart && !std::isalpha(static_cast<unsigned char>(c))) return false;
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
        segStart = false;
    }
    return dots >= 1 && !segStart;
}

inline std::string xmlEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            case '\'': o += "&apos;"; break;
            default: o += c;
        }
    }
    return o;
}

// Value for a Java .properties file (escape backslashes, ':' '=' and non-ASCII as \uXXXX).
inline std::string propertiesEscape(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == '\\' || c == ':' || c == '=' || c == '#' || c == '!') { o += '\\'; o += static_cast<char>(c); }
        else if (c == '\n') o += "\\n";
        else if (c < 0x80) o += static_cast<char>(c);
        else {
            // UTF-8 -> code point -> \uXXXX (surrogate pairs above the BMP).
            uint32_t cp = 0;
            int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            cp = c & (0x3F >> extra);
            for (int k = 0; k < extra && i + 1 < s.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[++i]) & 0x3F);
            auto u = [&o](uint32_t v) { char b[8]; std::snprintf(b, sizeof b, "\\u%04X", v & 0xFFFF); o += b; };
            if (cp >= 0x10000) { cp -= 0x10000; u(0xD800 + (cp >> 10)); u(0xDC00 + (cp & 0x3FF)); }
            else u(cp);
        }
    }
    return o;
}

// CMake string literal.
inline std::string cmakeQuote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\' || c == '$' || c == ';') o += '\\';
        o += c;
    }
    return o + "\"";
}

class GameExporter {
public:
    using Progress = std::function<void(const std::string&)>;

    // playerRoot: folder with player.html + player-files.json (the editor's web root).
    // templates: folder with {windows,linux,macos}/fm_player[.exe], android/, ios/.
    GameExporter(fs::path playerRoot, fs::path templates, fs::path hostPlayer = {})
        : playerRoot_(std::move(playerRoot)), templates_(std::move(templates)), hostPlayer_(std::move(hostPlayer)) {}

    void onProgress(Progress p) { progress_ = std::move(p); }

    GameExportResult run(GameExportOptions o) {
        GameExportResult r;
        steps_.clear();
        const auto fail = [&r, this](std::string e) {
            r.ok = false;
            r.error = std::move(e);
            r.steps = steps_;
            // Keep a written project (e.g. Android without an SDK); drop an export that produced nothing.
            std::error_code ec;
            if (!r.output.empty() && r.artifact.empty()) {
                bool empty = true;
                for (fs::directory_iterator it(r.output, ec), end; !ec && it != end; it.increment(ec))
                    if (it->path().filename() != "export.log") { empty = false; break; }
                if (empty) { fs::remove_all(r.output, ec); r.output.clear(); r.log.clear(); }
            }
            return r;
        };
        if (std::find(gameExportPlatforms().begin(), gameExportPlatforms().end(), o.platform) == gameExportPlatforms().end())
            return fail("unknown export platform `" + o.platform + "` (web, windows, linux, macos, android, ios)");
        std::string clean;
        for (unsigned char c : o.name) if (c >= 32 && c != 127) clean += static_cast<char>(c);
        o.name = clean.empty() ? std::string("FM Game") : clean.substr(0, 80);
        const std::string slug = gameSlug(o.name);
        if (o.appId.empty()) {
            std::string lower;
            for (char c : slug) if (std::isalnum(static_cast<unsigned char>(c))) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (lower.empty() || !std::isalpha(static_cast<unsigned char>(lower[0]))) lower = "game" + lower;
            o.appId = "com.fmengine." + lower;
        }
        if (!validAppId(o.appId)) return fail("invalid application id `" + o.appId + "` (reverse-DNS, e.g. com.studio.game)");
        if (o.version.empty() || o.version.size() > 32) return fail("invalid version `" + o.version + "`");
        if (o.versionCode < 1) return fail("versionCode must be >= 1");
        if (o.project.size() < 6 || o.project.compare(0, 6, "FMPROJ") != 0) return fail("the project is not an FM project archive (missing FMPROJ header)");
        if (o.outDir.empty()) return fail("no output folder");

        std::error_code ec;
        std::error_code aec;
        const fs::path outAbs = fs::absolute(o.outDir, aec);  // tools run with their own cwd
        r.output = (aec ? o.outDir : outAbs) / pathFromUtf8(slug + "-" + o.platform);
        fs::remove_all(r.output, ec);
        fs::create_directories(r.output, ec);
        if (ec) return fail("cannot create " + toUtf8(r.output) + ": " + ec.message());
        r.log = r.output / "export.log";

        std::string error;
        if (o.platform == "web") {
            if (!writeBundle(o, r.output, error)) return fail(error);
            r.artifact = r.output / "index.html";
            r.notes.push_back("Upload the folder to any static web host (or itch.io as an HTML5 game); open index.html through http(s), not file://.");
        } else if (o.platform == "windows" || o.platform == "linux") {
            if (!exportDesktop(o, slug, r, error)) return fail(error);
        } else if (o.platform == "macos") {
            if (!exportMac(o, slug, r, error)) return fail(error);
        } else if (o.platform == "android") {
            if (!exportAndroid(o, slug, r, error)) return fail(error);
        } else if (o.platform == "ios") {
            if (!exportIos(o, slug, r, error)) return fail(error);
        }
        r.ok = true;
        r.steps = steps_;
        return r;
    }

    // The desktop runtime template for `platform` (empty when missing).
    fs::path desktopRuntime(const std::string& platform) const {
        const std::string exe = platform == "windows" ? "fm_player.exe" : "fm_player";
        std::error_code ec;
        const fs::path t = templates_ / platform / exe;
        if (fs::is_regular_file(t, ec)) return t;
        if (platform == hostDesktopPlatform() && !hostPlayer_.empty() && fs::is_regular_file(hostPlayer_, ec)) return hostPlayer_;
        return {};
    }

    static std::string fmgameJson(const GameExportOptions& o) {
        const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        char stamp[32] = {};
        std::tm tm{};
#ifdef _WIN32
        gmtime_s(&tm, &now);
#else
        gmtime_r(&now, &tm);
#endif
        std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", &tm);
        return serializeJson(JsonValue::makeObject({
            {"format", JsonValue::makeString("fm-game-1")},
            {"name", JsonValue::makeString(o.name)},
            {"appId", JsonValue::makeString(o.appId)},
            {"version", JsonValue::makeString(o.version)},
            {"versionCode", JsonValue::makeNumber(o.versionCode)},
            {"platform", JsonValue::makeString(o.platform)},
            {"project", JsonValue::makeString("project.fm")},
            {"engine", JsonValue::makeString("FM Engine")},
            {"exportedAt", JsonValue::makeString(stamp)},
            {"window", JsonValue::makeObject({{"width", JsonValue::makeNumber(o.width)},
                                              {"height", JsonValue::makeNumber(o.height)},
                                              {"resizable", JsonValue::makeBool(o.resizable)}})},
            {"orientation", JsonValue::makeString(o.orientation)},
        }));
    }

    // Writes the game bundle (player + engine + project) into `dir`.
    bool writeBundle(const GameExportOptions& o, const fs::path& dir, std::string& error) {
        step("game bundle -> " + toUtf8(dir));
        std::string listText;
        if (!readWholeFile(playerRoot_ / "player-files.json", listText)) {
            error = "player-files.json not found in " + toUtf8(playerRoot_) + " (the editor files are incomplete)";
            return false;
        }
        JsonValue list;
        if (!parseJson(listText, list) || list.type() != JsonValue::Type::Object) { error = "player-files.json is not a JSON object"; return false; }
        const JsonValue* entry = list.find("entry");
        const JsonValue* files = list.find("files");
        if (!entry || entry->type() != JsonValue::Type::String || !files || files->type() != JsonValue::Type::Array) {
            error = "player-files.json needs \"entry\" and \"files\"";
            return false;
        }
        std::error_code ec;
        fs::create_directories(dir / "game", ec);
        if (!copyOne(playerRoot_ / pathFromUtf8(entry->asString()), dir / "index.html", error)) return false;
        for (const auto& f : files->asArray()) {
            if (f.type() != JsonValue::Type::String) continue;
            const std::string rel = f.asString();
            if (rel.find("..") != std::string::npos || rel.empty() || rel[0] == '/') { error = "bad player file `" + rel + "`"; return false; }
            const fs::path src = playerRoot_ / pathFromUtf8(rel);
            if (!fs::is_regular_file(src, ec)) {
                error = "player file missing: " + toUtf8(src) +
                        (rel == "wasm/fm_engine.js" ? " (build the engine: web-preview/build-wasm.sh)" : std::string());
                return false;
            }
            fs::create_directories((dir / pathFromUtf8(rel)).parent_path(), ec);
            if (!copyOne(src, dir / pathFromUtf8(rel), error)) return false;
        }
        if (!writeFile(dir / "game" / "project.fm", o.project, error)) return false;
        return writeFile(dir / "game" / "fmgame.json", fmgameJson(o) + "\n", error);
    }

private:
    void step(const std::string& s) {
        steps_.push_back(s);
        if (progress_) progress_(s);
    }

    static bool writeFile(const fs::path& p, const std::string& bytes, std::string& error) {
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!f) { error = "cannot write " + toUtf8(p); return false; }
        return true;
    }

    static bool copyOne(const fs::path& from, const fs::path& to, std::string& error) {
        std::error_code ec;
        fs::create_directories(to.parent_path(), ec);
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        if (ec) { error = "cannot copy " + toUtf8(from) + " -> " + toUtf8(to) + ": " + ec.message(); return false; }
        return true;
    }

    // Recursive copy of a template project, skipping build outputs and local machine files.
    static bool copyTree(const fs::path& from, const fs::path& to, std::string& error) {
        std::error_code ec;
        if (!fs::is_directory(from, ec)) { error = "template folder missing: " + toUtf8(from); return false; }
        fs::create_directories(to, ec);
        for (auto it = fs::recursive_directory_iterator(from, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            const std::string name = toUtf8(it->path().filename());
            if (name == "build" || name == ".gradle" || name == ".idea" || name == ".cxx" || name == "local.properties" || name == ".DS_Store") {
                if (it->is_directory()) it.disable_recursion_pending();
                continue;
            }
            const fs::path rel = fs::relative(it->path(), from, ec);
            const fs::path dst = to / rel;
            if (it->is_directory()) fs::create_directories(dst, ec);
            else if (it->is_regular_file()) {
                if (!copyOne(it->path(), dst, error)) return false;
                fs::permissions(dst, fs::status(it->path()).permissions(), fs::perm_options::replace, ec);
            }
        }
        if (ec) { error = "cannot copy " + toUtf8(from) + ": " + ec.message(); return false; }
        return true;
    }

    static std::string tail(const fs::path& log, size_t lines = 40) {
        std::string all;
        if (!readWholeFile(log, all)) return {};
        std::vector<std::string> v;
        std::istringstream ss(all);
        std::string l;
        while (std::getline(ss, l)) if (!l.empty()) v.push_back(l);
        std::string out;
        for (size_t i = v.size() > lines ? v.size() - lines : 0; i < v.size(); ++i) out += v[i] + "\n";
        return out;
    }

    int tool(const fs::path& exe, const std::vector<std::string>& args, const fs::path& cwd, GameExportResult& r, std::string& error) {
        std::string cmd = toUtf8(exe);
        for (const auto& a : args) cmd += " " + a;
        step("$ " + cmd);
        {
            std::ofstream f(r.log, std::ios::app);
            f << "\n$ " << cmd << "\n";
        }
        std::string e;
        const int rc = runProcess(exe, args, cwd, r.log, e);
        if (rc != 0) error = cmd + " failed (exit " + std::to_string(rc) + (e.empty() ? "" : ", " + e) + "):\n" + tail(r.log);
        return rc;
    }

    bool exportDesktop(const GameExportOptions& o, const std::string& slug, GameExportResult& r, std::string& error) {
        const fs::path runtime = desktopRuntime(o.platform);
        if (runtime.empty()) {
            error = "the " + o.platform + " player template is missing (" + toUtf8(templates_ / o.platform / (o.platform == "windows" ? "fm_player.exe" : "fm_player")) +
                    "); the FM Engine suite ships it in templates/" + o.platform + "/";
            return false;
        }
        if (!writeBundle(o, r.output / "data", error)) return false;
        const fs::path exe = r.output / pathFromUtf8(o.platform == "windows" ? slug + ".exe" : slug);
        step("player " + toUtf8(runtime) + " -> " + toUtf8(exe));
        if (!copyOne(runtime, exe, error)) return false;
        std::error_code ec;
        fs::permissions(exe, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec,
                        fs::perm_options::replace, ec);
        copyLicenses(r.output);
        r.artifact = exe;
        if (o.platform == "windows") r.notes.push_back("Needs the Microsoft Edge WebView2 Runtime (preinstalled on Windows 10/11).");
        else r.notes.push_back("Needs libwebkit2gtk-4.1 (Ubuntu 22.04+: sudo apt install libwebkit2gtk-4.1-0).");
        return true;
    }

    void copyLicenses(const fs::path& out) {
        std::error_code ec;
        const fs::path lic = templates_ / "licenses";
        if (fs::is_directory(lic, ec)) { std::string e; copyTree(lic, out / "licenses", e); }
    }

    bool exportMac(const GameExportOptions& o, const std::string& slug, GameExportResult& r, std::string& error) {
        const fs::path runtime = desktopRuntime("macos");
        if (runtime.empty()) {
            error = "the macos player template is missing (" + toUtf8(templates_ / "macos" / "fm_player") + "); the FM Engine suite ships it in templates/macos/";
            return false;
        }
        const fs::path app = r.output / pathFromUtf8(slug + ".app");
        const fs::path contents = app / "Contents";
        if (!writeBundle(o, contents / "Resources" / "data", error)) return false;
        if (!copyOne(runtime, contents / "MacOS" / pathFromUtf8(slug), error)) return false;
        std::error_code ec;
        fs::permissions(contents / "MacOS" / pathFromUtf8(slug), fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                                                     fs::perms::others_read | fs::perms::others_exec,
                        fs::perm_options::replace, ec);
        const std::string plist = R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>)" + xmlEscape(o.name) + R"(</string>
  <key>CFBundleDisplayName</key><string>)" + xmlEscape(o.name) + R"(</string>
  <key>CFBundleIdentifier</key><string>)" + xmlEscape(o.appId) + R"(</string>
  <key>CFBundleExecutable</key><string>)" + xmlEscape(slug) + R"(</string>
  <key>CFBundleShortVersionString</key><string>)" + xmlEscape(o.version) + R"(</string>
  <key>CFBundleVersion</key><string>)" + std::to_string(o.versionCode) + R"(</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSAppTransportSecurity</key><dict><key>NSAllowsLocalNetworking</key><true/></dict>
</dict>
</plist>
)";
        if (!writeFile(contents / "Info.plist", plist, error)) return false;
        if (!writeFile(contents / "PkgInfo", "APPL????", error)) return false;
        copyLicenses(contents / "Resources");
#ifdef __APPLE__
        // Changing the bundle invalidates any signature: ad-hoc sign it so it starts on Apple silicon.
        if (fs::is_regular_file("/usr/bin/codesign", ec)) {
            if (tool("/usr/bin/codesign", {"--force", "--deep", "--sign", "-", toUtf8(app)}, r.output, r, error) != 0) return false;
        }
        r.notes.push_back("Ad-hoc signed. For distribution sign with your Developer ID and notarize (codesign + notarytool).");
#else
        r.notes.push_back("Exported on " + hostDesktopPlatform() + ": not signed. Apple silicon needs a signature: run `codesign --force --deep --sign - " + slug +
                          ".app` on a Mac (or sign with your Developer ID).");
#endif
        r.artifact = app;
        return true;
    }

    static fs::path firstExisting(const std::vector<fs::path>& c) {
        std::error_code ec;
        for (const auto& p : c) if (!p.empty() && fs::is_regular_file(p, ec)) return p;
        return {};
    }

    bool exportAndroid(const GameExportOptions& o, const std::string& slug, GameExportResult& r, std::string& error) {
        const fs::path project = r.output / "project";
        step("android project -> " + toUtf8(project));
        if (!copyTree(templates_ / "android", project, error)) return false;
        if (!writeBundle(o, project / "app" / "src" / "main" / "assets" / "data", error)) return false;
        const std::string orient = o.orientation == "portrait" ? "sensorPortrait" : o.orientation == "sensor" ? "fullSensor" : "sensorLandscape";
        std::string props = "# Written by the FM Engine exporter.\n";
        props += "applicationId=" + propertiesEscape(o.appId) + "\n";
        props += "appName=" + propertiesEscape(o.name) + "\n";
        props += "versionName=" + propertiesEscape(o.version) + "\n";
        props += "versionCode=" + std::to_string(o.versionCode) + "\n";
        props += "screenOrientation=" + orient + "\n";
        const bool release = !o.keystore.empty();
        if (release) {
            props += "keystore=" + propertiesEscape(o.keystore) + "\n";
            props += "keystorePassword=" + propertiesEscape(o.keystorePassword) + "\n";
            props += "keyAlias=" + propertiesEscape(o.keyAlias) + "\n";
            props += "keyPassword=" + propertiesEscape(o.keyPassword) + "\n";
        }
        if (!writeFile(project / "fm-export.properties", props, error)) return false;
        r.artifact = project;
        if (!o.build) {
            r.notes.push_back("Build with Android Studio or `gradle assembleDebug` in " + toUtf8(project) + ".");
            return true;
        }
        const char* sdk = std::getenv("ANDROID_HOME");
        if (!sdk || !*sdk) sdk = std::getenv("ANDROID_SDK_ROOT");
        if (!sdk || !*sdk) {
            error = "the Android project was written to " + toUtf8(project) +
                    ", but no Android SDK was found to build the APK: install Android Studio (or the command-line tools) and set ANDROID_HOME";
            return false;
        }
        fs::path gradle;
        if (const char* g = std::getenv("FM_GRADLE"); g && *g) gradle = pathFromUtf8(g);
#ifdef _WIN32
        if (gradle.empty()) gradle = firstExisting({project / "gradlew.bat"});
#else
        if (gradle.empty()) gradle = firstExisting({project / "gradlew"});
#endif
        if (gradle.empty()) gradle = findOnPath("gradle");
        if (gradle.empty()) {
            error = "the Android project was written to " + toUtf8(project) + ", but Gradle was not found: install Gradle 8.7+ (or set FM_GRADLE) to build the APK";
            return false;
        }
        const std::string task = release ? "assembleRelease" : "assembleDebug";
        if (tool(gradle, {"--no-daemon", "--console=plain", "--stacktrace", task}, project, r, error) != 0) return false;
        const fs::path apk = release ? project / "app" / "build" / "outputs" / "apk" / "release" / "app-release.apk"
                                     : project / "app" / "build" / "outputs" / "apk" / "debug" / "app-debug.apk";
        std::error_code ec;
        if (!fs::is_regular_file(apk, ec)) { error = "Gradle finished but " + toUtf8(apk) + " is missing:\n" + tail(r.log); return false; }
        const fs::path out = r.output / pathFromUtf8(slug + ".apk");
        if (!copyOne(apk, out, error)) return false;
        r.artifact = out;
        r.notes.push_back(release ? "Release APK signed with your keystore." : "Debug-signed APK: installs with `adb install`. Pass a keystore for a Play Store release build.");
        return true;
    }

    bool exportIos(const GameExportOptions& o, const std::string& slug, GameExportResult& r, std::string& error) {
        const fs::path project = r.output / "project";
        step("ios project -> " + toUtf8(project));
        if (!copyTree(templates_ / "ios", project, error)) return false;
        if (!writeBundle(o, project / "data", error)) return false;
        std::string cfg = "# Written by the FM Engine exporter.\n";
        cfg += "set(FM_APP_NAME " + cmakeQuote(o.name) + ")\n";
        cfg += "set(FM_APP_SLUG " + cmakeQuote(slug) + ")\n";
        cfg += "set(FM_BUNDLE_ID " + cmakeQuote(o.appId) + ")\n";
        cfg += "set(FM_VERSION " + cmakeQuote(o.version) + ")\n";
        cfg += "set(FM_VERSION_CODE " + cmakeQuote(std::to_string(o.versionCode)) + ")\n";
        cfg += "set(FM_ORIENTATION " + cmakeQuote(o.orientation) + ")\n";
        if (!writeFile(project / "fm-export.cmake", cfg, error)) return false;
        r.artifact = project;
        const std::string sdk = o.iosSdk == "iphoneos" ? "iphoneos" : "iphonesimulator";
        const std::string configure = "cmake -S . -B build -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=" + sdk;
        if (!o.build) {
            r.notes.push_back("On a Mac: cd " + toUtf8(project) + " && " + configure + " && open build/FMGame.xcodeproj");
            return true;
        }
#ifndef __APPLE__
        r.notes.push_back("iOS apps are built with Xcode on macOS. Copy the project folder to a Mac and run: " + configure +
                          " && cmake --build build --config Release");
        return true;
#else
        fs::path cmake;
        if (const char* c = std::getenv("FM_CMAKE"); c && *c) cmake = pathFromUtf8(c);
        if (cmake.empty()) cmake = findOnPath("cmake");
        if (cmake.empty()) cmake = firstExisting({"/opt/homebrew/bin/cmake", "/usr/local/bin/cmake", "/Applications/CMake.app/Contents/bin/cmake"});
        if (cmake.empty()) {
            error = "the iOS project was written to " + toUtf8(project) + ", but CMake was not found (brew install cmake, or set FM_CMAKE)";
            return false;
        }
        std::error_code ec;
        if (!fs::is_regular_file("/usr/bin/xcodebuild", ec)) {
            error = "the iOS project was written to " + toUtf8(project) + ", but Xcode was not found (install Xcode from the App Store)";
            return false;
        }
        std::vector<std::string> cfgArgs{"-S", ".", "-B", "build", "-G", "Xcode", "-DCMAKE_SYSTEM_NAME=iOS", "-DCMAKE_OSX_SYSROOT=" + sdk};
        const bool signedBuild = sdk == "iphoneos";
        if (signedBuild) {
            if (o.iosTeam.empty()) {
                error = "an iPhone (device) build must be signed: pass your Apple development team id (iosTeam), or export for the simulator";
                return false;
            }
            cfgArgs.push_back("-DCMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM=" + o.iosTeam);
        }
        if (tool(cmake, cfgArgs, project, r, error) != 0) return false;
        std::vector<std::string> buildArgs{"--build", "build", "--config", "Release", "--"};
        if (signedBuild) buildArgs.push_back("-allowProvisioningUpdates");
        else buildArgs.push_back("CODE_SIGNING_ALLOWED=NO");
        if (tool(cmake, buildArgs, project, r, error) != 0) return false;
        const fs::path built = project / "build" / ("Release-" + sdk) / pathFromUtf8(slug + ".app");
        if (!fs::is_directory(built, ec)) { error = "Xcode finished but " + toUtf8(built) + " is missing:\n" + tail(r.log); return false; }
        if (!fs::is_regular_file(built / "data" / "index.html", ec)) {
            error = "Xcode built " + toUtf8(built) + " without the game bundle (data/index.html):\n" + tail(r.log);
            return false;
        }
        const fs::path app = r.output / pathFromUtf8(slug + ".app");
        fs::remove_all(app, ec);
        fs::copy(built, app, fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
        if (ec) { error = "cannot copy " + toUtf8(built) + ": " + ec.message(); return false; }
        r.artifact = app;
        if (signedBuild) {
            const fs::path payload = r.output / "Payload";
            fs::remove_all(payload, ec);
            fs::create_directories(payload, ec);
            fs::copy(built, payload / pathFromUtf8(slug + ".app"), fs::copy_options::recursive | fs::copy_options::copy_symlinks, ec);
            const fs::path ipa = r.output / pathFromUtf8(slug + ".ipa");
            if (tool("/usr/bin/ditto", {"-c", "-k", "--sequesterRsrc", "--keepParent", "Payload", toUtf8(ipa.filename())}, r.output, r, error) != 0) return false;
            fs::remove_all(payload, ec);
            r.artifact = ipa;
            r.notes.push_back("Signed with team " + o.iosTeam + ". Install with Xcode (Devices) or Apple Configurator; upload to TestFlight from Xcode.");
        } else {
            r.notes.push_back("Simulator build: xcrun simctl install booted " + toUtf8(app) + " && xcrun simctl launch booted " + o.appId);
        }
        return true;
#endif
    }

public:
    const std::vector<std::string>& steps() const { return steps_; }

private:
    fs::path playerRoot_, templates_, hostPlayer_;
    Progress progress_;
    std::vector<std::string> steps_;
};

}  // namespace fm::desktop
