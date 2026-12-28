#pragma once
// FM Engine desktop editor — MaterialCraft / TextureCraft launcher and live control client (C++20).
//
// The suite ships the two ArtCraft PC apps, built from the pinned sources in third_party/ (MIT OR
// Apache-2.0), in the ArtCraft Launcher layout:
//
//   <suite>/fm_editor(.exe)
//   <suite>/MaterialCraft/materialcraft(.exe) + materialcraft-cli(.exe)
//   <suite>/TextureCraft/texturecraft(.exe)  + texturecraft-cli(.exe)
//
// TextureCraft finds materialcraft-cli in the sibling MaterialCraft folder by itself, so procedural
// MaterialCraft materials cook inside TextureCraft exactly as in the official install.
//
// open() starts the real app with `--control <port>` and a fresh 64-hex token in
// <APP>_CONTROL_TOKEN: the app then serves its own JSON-lines control channel on 127.0.0.1 (its
// documented automation interface; `--control` also skips the app's startup update check). rpc()
// authenticates with that token and runs any of the app's control methods in the open window
// (`command.list`, `command.run {id, params}`, `session.inspect`, `package.open`, `ui.menu.invoke`,
// ...). Wire format (MaterialCraft crates/automation/src/bridge.rs): one JSON object per line,
// request {"id","method","params"}, reply {"id","ok":true,"result"} | {"id","ok":false,"error"}.

#include "DesktopPlatform.h"
#include "Net.h"

#include <array>
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <shared/Json.h>

namespace fm::desktop {

struct CraftAppInfo {
    const char* id;        // materialcraft | texturecraft
    const char* title;     // MaterialCraft | TextureCraft
    const char* exe;       // executable base name
    const char* folder;    // suite sub-folder (ArtCraft Launcher layout)
    const char* envPath;   // override: full path of the executable
    const char* envToken;  // the app's control token variable
};

inline constexpr std::array<CraftAppInfo, 2> kCraftApps = {{
    {"materialcraft", "MaterialCraft", "materialcraft", "MaterialCraft", "FM_MATERIALCRAFT", "MATERIALCRAFT_CONTROL_TOKEN"},
    {"texturecraft", "TextureCraft", "texturecraft", "TextureCraft", "FM_TEXTURECRAFT", "TEXTURECRAFT_CONTROL_TOKEN"},
}};

inline const CraftAppInfo* craftApp(std::string_view id) {
    for (const auto& a : kCraftApps)
        if (id == a.id) return &a;
    return nullptr;
}

inline std::string exeName(const char* base) {
#ifdef _WIN32
    return std::string(base) + ".exe";
#else
    return base;
#endif
}

// Where the app's executable is, in search order (first existing wins).
inline std::vector<fs::path> craftCandidates(const CraftAppInfo& app, const fs::path& exeDir) {
    std::vector<fs::path> out;
    if (const char* env = std::getenv(app.envPath); env && *env) out.push_back(pathFromUtf8(env));
    out.push_back(exeDir / app.folder / exeName(app.exe));
    out.push_back(exeDir / exeName(app.exe));
#ifdef __APPLE__
    // <suite>/MaterialCraft.app beside fm_editor, or beside the FM Engine.app bundle.
    out.push_back(exeDir / (std::string(app.title) + ".app") / "Contents" / "MacOS" / app.title);
    out.push_back(exeDir.parent_path().parent_path().parent_path() / (std::string(app.title) + ".app") / "Contents" / "MacOS" / app.title);
#endif
    return out;
}

inline std::optional<fs::path> locateCraftApp(const CraftAppInfo& app, const fs::path& exeDir) {
    for (const auto& p : craftCandidates(app, exeDir)) {
        std::error_code ec;
        if (fs::is_regular_file(p, ec)) return p;
    }
    return std::nullopt;
}

inline std::string randomHex(size_t bytes) {
    std::random_device rd;
    static constexpr char hex[] = "0123456789abcdef";
    std::string s;
    s.reserve(bytes * 2);
    for (size_t i = 0; i < bytes; ++i) {
        const auto v = static_cast<unsigned>(rd()) & 0xffu;
        s.push_back(hex[v >> 4]);
        s.push_back(hex[v & 15]);
    }
    return s;
}

// Restores (or removes) an environment variable when it goes out of scope. The child inherits the
// value set while it is spawned; the editor's own environment is left as it was.
class ScopedEnv {
public:
    ScopedEnv(const char* key, const std::string& value) : key_(key) {
        if (const char* old = std::getenv(key)) { had_ = true; old_ = old; }
        set(value.c_str());
    }
    ~ScopedEnv() { had_ ? set(old_.c_str()) : unset(); }
    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
    void set(const char* v) {
#ifdef _WIN32
        _putenv_s(key_, v);
#else
        setenv(key_, v, 1);
#endif
    }
    void unset() {
#ifdef _WIN32
        _putenv_s(key_, "");
#else
        unsetenv(key_);
#endif
    }
    const char* key_;
    bool had_ = false;
    std::string old_;
};

class CraftLauncher {
public:
    struct Session {
        std::string app;
        fs::path exe;
        uint16_t port = 0;
        std::string token;
        long long pid = 0;
        std::string file;
        fs::path log;  // stdout/stderr capture (FM_CRAFT_LOG_DIR), empty otherwise
    };

    explicit CraftLauncher(fs::path exeDir) : exeDir_(std::move(exeDir)) {}

    // {id, title, found, path, candidates[], running, port} for every app.
    JsonValue describe() const {
        std::vector<JsonValue> apps;
        std::lock_guard lock(mutex_);
        for (const auto& a : kCraftApps) {
            const auto found = locateCraftApp(a, exeDir_);
            std::vector<JsonValue> cands;
            for (const auto& c : craftCandidates(a, exeDir_)) cands.push_back(JsonValue::makeString(toUtf8(c)));
            const auto it = sessions_.find(a.id);
            apps.push_back(JsonValue::makeObject({
                {"id", JsonValue::makeString(a.id)},
                {"title", JsonValue::makeString(a.title)},
                {"found", JsonValue::makeBool(found.has_value())},
                {"path", found ? JsonValue::makeString(toUtf8(*found)) : JsonValue::makeNull()},
                {"candidates", JsonValue::makeArray(std::move(cands))},
                {"running", JsonValue::makeBool(it != sessions_.end())},
                {"port", JsonValue::makeNumber(it != sessions_.end() ? it->second.port : 0)},
            }));
        }
        return JsonValue::makeArray(std::move(apps));
    }

    // Starts the app (optionally opening `file`) with its control channel enabled.
    bool open(std::string_view id, const std::string& file, Session& out, std::string& error) {
        const CraftAppInfo* app = craftApp(id);
        if (!app) { error = "unknown craft app `" + std::string(id) + "` (materialcraft, texturecraft)"; return false; }
        const auto exe = locateCraftApp(*app, exeDir_);
        if (!exe) {
            error = std::string(app->title) + " is not installed beside FM Engine (looked for " + toUtf8(exeDir_ / app->folder / exeName(app->exe)) +
                    "); build the suite (tools/build-craft-apps.sh) or set " + app->envPath;
            return false;
        }
        Session s;
        s.app = app->id;
        s.exe = *exe;
        s.file = file;
        s.port = net::freePort(error);
        if (!s.port) return false;
        s.token = randomHex(32);
        std::vector<std::string> args;
        if (!file.empty()) args.push_back(file);
        args.push_back("--control");
        args.push_back(std::to_string(s.port));
        {
            std::lock_guard lock(mutex_);  // environment changes are process-wide
            ScopedEnv env(app->envToken, s.token);
            // FM_CRAFT_LOG_DIR: the app's stdout/stderr go to <dir>/<app>.log (CI diagnostics).
            if (const char* dir = std::getenv("FM_CRAFT_LOG_DIR"); dir && *dir) {
                std::error_code ec;
                fs::create_directories(pathFromUtf8(dir), ec);
                s.log = pathFromUtf8(dir) / (std::string(app->id) + ".log");
            }
            if (!spawnDetached(*exe, args, error, &s.pid, s.log)) return false;
            sessions_[app->id] = s;
        }
        out = s;
        return true;
    }

    // Opens a file in an app that is already running through its control channel when possible,
    // otherwise starts the app with the file.
    std::optional<Session> session(std::string_view id) const {
        std::lock_guard lock(mutex_);
        const auto it = sessions_.find(std::string(id));
        if (it == sessions_.end()) return std::nullopt;
        return it->second;
    }

    // One request on the running app's control channel: auth, then `method` with `params`.
    // Waits up to `waitSeconds` for the app to start listening (a fresh launch takes a moment).
    bool rpc(std::string_view id, const std::string& method, const JsonValue& params, JsonValue& reply, std::string& error,
             int waitSeconds = 0) const {
        if (waitSeconds <= 0) {
            // FM_CRAFT_WAIT overrides the default (slow software rendering on CI runners).
            const char* w = std::getenv("FM_CRAFT_WAIT");
            waitSeconds = w && std::atoi(w) > 0 ? std::atoi(w) : 20;
        }
        const auto s = session(id);
        if (!s) { error = std::string(id) + " was not started by FM Engine in this session (open it first)"; return false; }
        net::Socket sock = net::kInvalid;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(waitSeconds);
        for (;;) {
            std::string e;
            sock = net::connectLoopback(s->port, 30, e);
            if (sock != net::kInvalid) break;
            if (!processAlive(s->pid)) {
                error = std::string(id) + " exited before opening its control channel on 127.0.0.1:" + std::to_string(s->port) +
                        (s->log.empty() ? std::string() : " (output: " + toUtf8(s->log) + ")");
                return false;
            }
            if (std::chrono::steady_clock::now() > deadline) {
                error = std::string(id) + " control channel on 127.0.0.1:" + std::to_string(s->port) + " is not reachable after " +
                        std::to_string(waitSeconds) + " s: " + e;
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        std::string pending, line;
        auto exchange = [&](int reqId, const std::string& m, const JsonValue& p, JsonValue& out) -> bool {
            const std::string req = serializeJson(JsonValue::makeObject({
                                        {"id", JsonValue::makeNumber(reqId)},
                                        {"method", JsonValue::makeString(m)},
                                        {"params", p},
                                    })) + "\n";
            if (!net::sendAll(sock, req)) { error = "send to " + std::string(id) + " failed"; return false; }
            for (;;) {
                if (!net::recvLine(sock, pending, line, 256u << 20)) { error = std::string(id) + " closed the control channel (" + m + ")"; return false; }
                JsonValue v;
                if (!parseJson(line, v)) continue;  // as the apps' own client: skip what is not a reply
                const JsonValue* rid = v.find("id");
                if (rid && rid->type() == JsonValue::Type::Number && static_cast<int>(rid->asNumber()) == reqId) { out = v; return true; }
            }
        };
        JsonValue authReply;
        bool ok = exchange(1, "auth", JsonValue::makeObject({{"token", JsonValue::makeString(s->token)}}), authReply);
        // Replies are {"id", "ok": true, "result"} or {"id", "ok": false, "error": "..."}.
        if (ok) {
            const JsonValue* okv = authReply.find("ok");
            if (!okv || okv->type() != JsonValue::Type::Bool || !okv->asBool()) {
                const JsonValue* err = authReply.find("error");
                error = std::string(id) + " refused authentication: " + (err && err->type() == JsonValue::Type::String ? err->asString() : serializeJson(authReply));
                ok = false;
            }
        }
        if (ok) ok = exchange(2, method, params, reply);
        net::closeSocket(sock);
        return ok;
    }

    const fs::path& exeDir() const { return exeDir_; }

private:
    fs::path exeDir_;
    mutable std::mutex mutex_;
    std::map<std::string, Session> sessions_;
};

}  // namespace fm::desktop
