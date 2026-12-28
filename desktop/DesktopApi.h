#pragma once
// FM Engine desktop editor — native API behind /__fm/* (C++20, header-only).
//
//   GET  /__fm/info                       {ok, desktop, platform, exeDir, workDir, apps[]}
//   POST /__fm/craft/open   {app, file?, name?, base64?}
//        Starts the real MaterialCraft / TextureCraft PC app. With `base64` the bytes are first
//        written to <workDir>/<App>/<name> (the hand-off folder) and that file is opened.
//   POST /__fm/craft/rpc    {app, method, params}   one request on the open app's control channel
//   GET  /__fm/craft/files?app=materialcraft        files in the app's hand-off folder (newest first)
//   GET  /__fm/craft/read?app=..&name=..            {ok, name, size, base64} of one hand-off file
//   POST /__fm/open-url     {url}                   opens an http(s) link in the system browser
//   GET  /__fm/export/info                          {ok, outDir, platforms[{id, available, reason}]}
//   POST /__fm/export       {platform, name, base64 (project .fm), appId?, version?, versionCode?,
//                            build?, width?, height?, orientation?, iosSdk?, iosTeam?, keystore...?}
//        Starts a game export (GameExporter.h) in the background -> {ok, job}
//   GET  /__fm/export/status?job=N                  {ok, done, steps[], result?{ok, error, output, artifact, notes[]}}
//
// Files the user saves/exports from the craft apps into the hand-off folder come back to the
// editor through /craft/files + /craft/read (the editor writes them into the project via C++).

#include "CraftLauncher.h"
#include "DesktopServer.h"
#include "GameExporter.h"

#include <algorithm>
#include <memory>

namespace fm::desktop {

inline std::string jsonError(const std::string& msg) {
    return serializeJson(JsonValue::makeObject({{"ok", JsonValue::makeBool(false)}, {"error", JsonValue::makeString(msg)}}));
}

inline const char* platformName() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#else
    return "linux";
#endif
}

// A single file name: no separators, no "..", no control characters, not empty.
inline bool safeFileName(const std::string& n) {
    if (n.empty() || n.size() > 200 || n == "." || n == "..") return false;
    for (unsigned char c : n)
        if (c < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return false;
    return n.find("..") == std::string::npos;
}

class DesktopApi {
public:
    DesktopApi(CraftLauncher& launcher, fs::path workDir) : launcher_(launcher), workDir_(std::move(workDir)) {}
    ~DesktopApi() {
        std::lock_guard lock(exportMutex_);
        for (auto& [id, job] : jobs_)
            if (job->thread.joinable()) job->thread.join();
    }

    // Game export: the player files (editor web root), the templates folder, this OS's fm_player
    // (fallback template) and the default output folder.
    void setExporter(fs::path playerRoot, fs::path templates, fs::path hostPlayer, fs::path outDir) {
        playerRoot_ = std::move(playerRoot);
        templates_ = std::move(templates);
        hostPlayer_ = std::move(hostPlayer);
        exportDir_ = std::move(outDir);
    }

    fs::path handoffDir(const CraftAppInfo& app) const { return workDir_ / app.title; }

    HttpResponse operator()(const HttpRequest& req) {
        const std::string& p = req.path;
        if (p == "/__fm/info") return info();
        if (p == "/__fm/craft/files") return files(req);
        if (p == "/__fm/craft/read") return read(req);
        if (p == "/__fm/export/info") return exportInfo();
        if (p == "/__fm/export/status") return exportStatus(req);
        if (req.method != "POST") return HttpResponse::json(405, jsonError("POST required for " + p));
        JsonValue body;
        if (!parseJson(req.body.empty() ? "{}" : req.body, body) || body.type() != JsonValue::Type::Object)
            return HttpResponse::json(400, jsonError("request body must be a JSON object"));
        if (p == "/__fm/craft/open") return open(body);
        if (p == "/__fm/craft/rpc") return rpc(body);
        if (p == "/__fm/open-url") return openUrl(body);
        if (p == "/__fm/export") return exportStart(body);
        return HttpResponse::json(404, jsonError("unknown native endpoint " + p));
    }

private:
    static std::string str(const JsonValue& o, const char* key) {
        const JsonValue* v = o.find(key);
        return v && v->type() == JsonValue::Type::String ? v->asString() : std::string();
    }

    HttpResponse info() const {
        return HttpResponse::json(200, serializeJson(JsonValue::makeObject({
                                           {"ok", JsonValue::makeBool(true)},
                                           {"desktop", JsonValue::makeBool(true)},
                                           {"platform", JsonValue::makeString(platformName())},
                                           {"exeDir", JsonValue::makeString(toUtf8(launcher_.exeDir()))},
                                           {"workDir", JsonValue::makeString(toUtf8(workDir_))},
                                           {"apps", launcher_.describe()},
                                       })));
    }

    HttpResponse open(const JsonValue& body) {
        const std::string id = str(body, "app");
        const CraftAppInfo* app = craftApp(id);
        if (!app) return HttpResponse::json(400, jsonError("unknown craft app `" + id + "` (materialcraft, texturecraft)"));
        std::string file = str(body, "file");
        const std::string b64 = str(body, "base64");
        if (!b64.empty()) {
            const std::string name = str(body, "name");
            if (!safeFileName(name)) return HttpResponse::json(400, jsonError("invalid file name `" + name + "`"));
            std::vector<uint8_t> bytes;
            if (!base64Decode(b64, bytes)) return HttpResponse::json(400, jsonError("`base64` is not valid base64"));
            std::error_code ec;
            const fs::path dir = handoffDir(*app);
            fs::create_directories(dir, ec);
            if (ec) return HttpResponse::json(500, jsonError("cannot create " + toUtf8(dir) + ": " + ec.message()));
            const fs::path target = dir / pathFromUtf8(name);
            std::ofstream f(target, std::ios::binary | std::ios::trunc);
            f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!f) return HttpResponse::json(500, jsonError("cannot write " + toUtf8(target)));
            file = toUtf8(target);
        } else if (!file.empty()) {
            std::error_code ec;
            if (!fs::is_regular_file(pathFromUtf8(file), ec)) return HttpResponse::json(400, jsonError("no such file: " + file));
        }
        CraftLauncher::Session s;
        std::string error;
        if (!launcher_.open(id, file, s, error)) return HttpResponse::json(200, jsonError(error));
        return HttpResponse::json(200, serializeJson(JsonValue::makeObject({
                                           {"ok", JsonValue::makeBool(true)},
                                           {"app", JsonValue::makeString(s.app)},
                                           {"exe", JsonValue::makeString(toUtf8(s.exe))},
                                           {"file", JsonValue::makeString(s.file)},
                                           {"pid", JsonValue::makeNumber(static_cast<double>(s.pid))},
                                           {"port", JsonValue::makeNumber(s.port)},
                                           {"handoffDir", JsonValue::makeString(toUtf8(handoffDir(*app)))},
                                       })));
    }

    HttpResponse rpc(const JsonValue& body) {
        const std::string id = str(body, "app"), method = str(body, "method");
        if (!craftApp(id)) return HttpResponse::json(400, jsonError("unknown craft app `" + id + "`"));
        if (method.empty()) return HttpResponse::json(400, jsonError("`method` is required"));
        const JsonValue* params = body.find("params");
        JsonValue reply;
        std::string error;
        if (!launcher_.rpc(id, method, params ? *params : JsonValue::makeObject({}), reply, error)) return HttpResponse::json(200, jsonError(error));
        return HttpResponse::json(200, serializeJson(JsonValue::makeObject({{"ok", JsonValue::makeBool(true)}, {"reply", reply}})));
    }

    HttpResponse files(const HttpRequest& req) const {
        const CraftAppInfo* app = craftApp(req.param("app"));
        if (!app) return HttpResponse::json(400, jsonError("unknown craft app `" + req.param("app") + "`"));
        struct Entry { std::string name; uintmax_t size; fs::file_time_type mtime; };
        std::vector<Entry> list;
        std::error_code ec;
        for (fs::directory_iterator it(handoffDir(*app), ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            list.push_back({toUtf8(it->path().filename()), it->file_size(ec), it->last_write_time(ec)});
        }
        std::sort(list.begin(), list.end(), [](const Entry& a, const Entry& b) { return a.mtime > b.mtime; });
        std::vector<JsonValue> out;
        for (const auto& e : list) {
            const auto age = std::chrono::duration_cast<std::chrono::seconds>(fs::file_time_type::clock::now() - e.mtime).count();
            out.push_back(JsonValue::makeObject({{"name", JsonValue::makeString(e.name)},
                                                 {"size", JsonValue::makeNumber(static_cast<double>(e.size))},
                                                 {"ageSeconds", JsonValue::makeNumber(static_cast<double>(age))}}));
        }
        return HttpResponse::json(200, serializeJson(JsonValue::makeObject({{"ok", JsonValue::makeBool(true)},
                                                                            {"dir", JsonValue::makeString(toUtf8(handoffDir(*app)))},
                                                                            {"files", JsonValue::makeArray(std::move(out))}})));
    }

    HttpResponse read(const HttpRequest& req) const {
        const CraftAppInfo* app = craftApp(req.param("app"));
        if (!app) return HttpResponse::json(400, jsonError("unknown craft app `" + req.param("app") + "`"));
        const std::string name = req.param("name");
        if (!safeFileName(name)) return HttpResponse::json(400, jsonError("invalid file name `" + name + "`"));
        std::string bytes;
        const fs::path p = handoffDir(*app) / pathFromUtf8(name);
        if (!readWholeFile(p, bytes)) return HttpResponse::json(404, jsonError("cannot read " + toUtf8(p)));
        return HttpResponse::json(200, serializeJson(JsonValue::makeObject({
                                           {"ok", JsonValue::makeBool(true)},
                                           {"name", JsonValue::makeString(name)},
                                           {"size", JsonValue::makeNumber(static_cast<double>(bytes.size()))},
                                           {"base64", JsonValue::makeString(base64Encode(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()))},
                                       })));
    }

    HttpResponse openUrl(const JsonValue& body) const {
        const std::string url = str(body, "url");
        if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) return HttpResponse::json(400, jsonError("only http(s) links can be opened"));
        std::string error;
        if (!openInSystemBrowser(url, error)) return HttpResponse::json(200, jsonError(error));
        return HttpResponse::json(200, R"({"ok":true})");
    }

    // ---- game export ----------------------------------------------------------------------
    struct ExportJob {
        std::mutex m;
        bool done = false;
        std::vector<std::string> steps;
        GameExportResult result;
        std::thread thread;
    };

    static double num(const JsonValue& o, const char* key, double def) {
        const JsonValue* v = o.find(key);
        return v && v->type() == JsonValue::Type::Number ? v->asNumber() : def;
    }
    static bool flag(const JsonValue& o, const char* key, bool def) {
        const JsonValue* v = o.find(key);
        return v && v->type() == JsonValue::Type::Bool ? v->asBool() : def;
    }

    HttpResponse exportInfo() const {
        GameExporter ex(playerRoot_, templates_, hostPlayer_);
        std::vector<JsonValue> list;
        std::error_code ec;
        const bool bundle = fs::is_regular_file(playerRoot_ / "player-files.json", ec);
        for (const auto& id : gameExportPlatforms()) {
            bool available = bundle;
            std::string reason = bundle ? "" : "player-files.json missing in the editor files";
            if (available && (id == "windows" || id == "linux" || id == "macos") && ex.desktopRuntime(id).empty()) {
                available = false;
                reason = "player template missing: templates/" + id + "/";
            }
            if (available && (id == "android" || id == "ios") && !fs::is_directory(templates_ / id, ec)) {
                available = false;
                reason = "project template missing: templates/" + id + "/";
            }
            list.push_back(JsonValue::makeObject({{"id", JsonValue::makeString(id)},
                                                  {"available", JsonValue::makeBool(available)},
                                                  {"reason", JsonValue::makeString(reason)}}));
        }
        return HttpResponse::json(200, serializeJson(JsonValue::makeObject({
                                           {"ok", JsonValue::makeBool(true)},
                                           {"host", JsonValue::makeString(hostDesktopPlatform())},
                                           {"outDir", JsonValue::makeString(toUtf8(exportDir_))},
                                           {"templates", JsonValue::makeString(toUtf8(templates_))},
                                           {"platforms", JsonValue::makeArray(std::move(list))},
                                       })));
    }

    static GameExportOptions exportOptions(const JsonValue& body) {
        GameExportOptions o;
        o.platform = str(body, "platform");
        if (const std::string n = str(body, "name"); !n.empty()) o.name = n;
        o.appId = str(body, "appId");
        if (const std::string v = str(body, "version"); !v.empty()) o.version = v;
        o.versionCode = static_cast<int>(num(body, "versionCode", 1));
        o.build = flag(body, "build", true);
        o.width = static_cast<int>(num(body, "width", 1280));
        o.height = static_cast<int>(num(body, "height", 720));
        o.resizable = flag(body, "resizable", true);
        if (const std::string v = str(body, "orientation"); !v.empty()) o.orientation = v;
        if (const std::string v = str(body, "iosSdk"); !v.empty()) o.iosSdk = v;
        o.iosTeam = str(body, "iosTeam");
        o.keystore = str(body, "keystore");
        o.keystorePassword = str(body, "keystorePassword");
        o.keyAlias = str(body, "keyAlias");
        o.keyPassword = str(body, "keyPassword");
        return o;
    }

    HttpResponse exportStart(const JsonValue& body) {
        GameExportOptions o = exportOptions(body);
        std::vector<uint8_t> bytes;
        if (!base64Decode(str(body, "base64"), bytes) || bytes.empty()) return HttpResponse::json(400, jsonError("`base64` (the .fm project) is missing or invalid"));
        o.project.assign(bytes.begin(), bytes.end());
        const std::string out = str(body, "outDir");
        o.outDir = out.empty() ? exportDir_ : pathFromUtf8(out);
        auto job = std::make_shared<ExportJob>();
        int id;
        {
            std::lock_guard lock(exportMutex_);
            id = ++lastJob_;
            jobs_[id] = job;
        }
        job->thread = std::thread([this, job, o = std::move(o)]() mutable {
            GameExporter ex(playerRoot_, templates_, hostPlayer_);
            ex.onProgress([job](const std::string& s) { std::lock_guard l(job->m); job->steps.push_back(s); });
            GameExportResult r = ex.run(std::move(o));
            std::lock_guard l(job->m);
            job->result = std::move(r);
            job->done = true;
        });
        return HttpResponse::json(200, serializeJson(JsonValue::makeObject({{"ok", JsonValue::makeBool(true)}, {"job", JsonValue::makeNumber(id)}})));
    }

    static JsonValue strings(const std::vector<std::string>& v) {
        std::vector<JsonValue> a;
        for (const auto& s : v) a.push_back(JsonValue::makeString(s));
        return JsonValue::makeArray(std::move(a));
    }

  public:
    static JsonValue exportResultJson(const GameExportResult& r) {
        return JsonValue::makeObject({
            {"ok", JsonValue::makeBool(r.ok)},
            {"error", JsonValue::makeString(r.error)},
            {"output", JsonValue::makeString(toUtf8(r.output))},
            {"artifact", JsonValue::makeString(toUtf8(r.artifact))},
            {"log", JsonValue::makeString(toUtf8(r.log))},
            {"notes", strings(r.notes)},
        });
    }

  private:
    HttpResponse exportStatus(const HttpRequest& req) {
        const int id = std::atoi(req.param("job").c_str());
        std::shared_ptr<ExportJob> job;
        {
            std::lock_guard lock(exportMutex_);
            const auto it = jobs_.find(id);
            if (it != jobs_.end()) job = it->second;
        }
        if (!job) return HttpResponse::json(404, jsonError("no export job " + req.param("job")));
        std::lock_guard l(job->m);
        std::vector<std::pair<std::string, JsonValue>> o{{"ok", JsonValue::makeBool(true)},
                                                         {"done", JsonValue::makeBool(job->done)},
                                                         {"steps", strings(job->steps)}};
        if (job->done) o.push_back({"result", exportResultJson(job->result)});
        return HttpResponse::json(200, serializeJson(JsonValue::makeObject(std::move(o))));
    }

    CraftLauncher& launcher_;
    fs::path workDir_;
    fs::path playerRoot_, templates_, hostPlayer_, exportDir_;
    std::mutex exportMutex_;
    int lastJob_ = 0;
    std::map<int, std::shared_ptr<ExportJob>> jobs_;
};

}  // namespace fm::desktop
