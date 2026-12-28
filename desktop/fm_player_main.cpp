// FM Engine game player (fm_player / fm_player.exe) — C++20. The export template for desktop games.
//
// An exported desktop game is this executable (renamed to the game) plus a `data/` folder beside
// it (macOS: <Game>.app/Contents/Resources/data):
//
//   data/index.html, js/*.js     the player page (web-preview/player.html + js/player.js)
//   data/wasm/fm_engine.js       the C++ engine compiled to WebAssembly (same module as the editor)
//   data/game/fmgame.json        {"format":"fm-game-1", name, project, window{width,height}, ...}
//   data/game/project.fm         the exported project (scenes, scripts, assets)
//
// fm_player serves data/ on 127.0.0.1 (DesktopServer: loopback only, Host + token checks) and shows
// it in a native window through webview/webview 0.12.0 (MIT: WebView2 / WKWebView / WebKitGTK).
// The page reports "ready" (the engine runs the main scene) or the exact error to
// POST /__fm/player/report.
//
//   fm_player [--data <dir>] [--debug] [--serve-only] [--smoke <seconds>] [--probe <node name>]
//
//   --smoke N     run the game, wait up to N s for its report, print it as JSON and exit
//                 0 (ready) / 1 (error, timeout); used by the export tests on every OS
//   --serve-only  no window: print the URL and serve (any browser can play the game)

#include "DesktopPlatform.h"
#include "DesktopServer.h"

#include <shared/Json.h>

#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <mutex>

#ifndef FM_EDITOR_NO_WEBVIEW
#include <webview/webview.h>
#endif
// X11 (pulled in by GTK/WebKitGTK) defines Bool/True/False/None/Status as macros.
#ifdef Bool
#undef Bool
#endif
#ifdef True
#undef True
#endif
#ifdef False
#undef False
#endif
#ifdef None
#undef None
#endif
#ifdef Status
#undef Status
#endif

namespace {

using namespace fm::desktop;
using fm::JsonValue;
using fm::parseJson;

std::atomic<bool> g_stop{false};

fs::path findDataDir(const fs::path& exeDir, const std::string& override_) {
    std::vector<fs::path> c;
    if (!override_.empty()) c.push_back(pathFromUtf8(override_));
    if (const char* env = std::getenv("FM_PLAYER_DATA"); env && *env) c.push_back(pathFromUtf8(env));
    c.push_back(exeDir / "data");
    c.push_back(exeDir.parent_path() / "Resources" / "data");  // macOS .app bundle
    for (const auto& p : c) {
        std::error_code ec;
        if (fs::is_regular_file(p / "index.html", ec) && fs::is_regular_file(p / "game" / "fmgame.json", ec)) return p;
    }
    return {};
}

struct GameConfig {
    std::string name = "FM Game";
    int width = 1280, height = 720;
    bool resizable = true;
};

bool readConfig(const fs::path& data, GameConfig& cfg, std::string& error) {
    std::string text;
    if (!readWholeFile(data / "game" / "fmgame.json", text)) { error = "cannot read " + toUtf8(data / "game" / "fmgame.json"); return false; }
    JsonValue v;
    if (!parseJson(text, v) || v.type() != JsonValue::Type::Object) { error = "game/fmgame.json is not a JSON object"; return false; }
    const JsonValue* fmt = v.find("format");
    if (!fmt || fmt->type() != JsonValue::Type::String || fmt->asString() != "fm-game-1") { error = "game/fmgame.json: format must be \"fm-game-1\""; return false; }
    if (const JsonValue* n = v.find("name"); n && n->type() == JsonValue::Type::String && !n->asString().empty()) cfg.name = n->asString();
    if (const JsonValue* w = v.find("window"); w && w->type() == JsonValue::Type::Object) {
        if (const JsonValue* x = w->find("width"); x && x->type() == JsonValue::Type::Number && x->asNumber() >= 160) cfg.width = static_cast<int>(x->asNumber());
        if (const JsonValue* y = w->find("height"); y && y->type() == JsonValue::Type::Number && y->asNumber() >= 120) cfg.height = static_cast<int>(y->asNumber());
        if (const JsonValue* r = w->find("resizable"); r && r->type() == JsonValue::Type::Bool) cfg.resizable = r->asBool();
    }
    return true;
}

// The first report the page sends (ready or error).
struct Report {
    std::mutex m;
    std::condition_variable cv;
    bool have = false;
    std::string json;
    bool ready = false;

    void set(const std::string& body, bool isReady) {
        {
            std::lock_guard lock(m);
            if (have) return;
            have = true;
            json = body;
            ready = isReady;
        }
        cv.notify_all();
    }
    bool wait(int seconds) {
        std::unique_lock lock(m);
        return cv.wait_for(lock, std::chrono::seconds(seconds), [this] { return have || g_stop.load(); }) && have;
    }
};

int finishSmoke(Report& report, bool got, int seconds) {
    if (!got) {
        std::cout << R"({"event":"error","message":"no report from the game within )" << seconds << R"( s"})" << std::endl;
        std::cerr << "fm_player: the game did not report within " << seconds << " s\n";
        return 1;
    }
    std::cout << report.json << std::endl;
    return report.ready ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    attachParentConsole();
    std::ios::sync_with_stdio(true);
#endif
    std::string dataOverride, probe;
    bool debug = false, serveOnly = false;
    int smoke = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--data" && i + 1 < argc) dataOverride = argv[++i];
        else if (a == "--debug") debug = true;
        else if (a == "--serve-only") serveOnly = true;
        else if (a == "--smoke" && i + 1 < argc) smoke = std::max(1, std::atoi(argv[++i]));
        else if (a == "--probe" && i + 1 < argc) probe = argv[++i];
        else if (a == "--help" || a == "-h") {
            std::cout << "fm_player [--data <dir>] [--debug] [--serve-only] [--smoke <seconds>] [--probe <node name>]\n";
            return 0;
        } else if (a.rfind("-psn_", 0) == 0) {
            // macOS Finder process serial number: ignore.
        } else {
            std::cerr << "fm_player: unknown argument `" << a << "` (try --help)\n";
            return 2;
        }
    }

    const fs::path exeDir = executableDir();
    const fs::path data = findDataDir(exeDir, dataOverride);
    std::string error;
    if (data.empty()) {
        error = "The game data was not found (expected " + toUtf8(exeDir / "data" / "game" / "fmgame.json") + ").";
        std::cerr << "fm_player: " << error << "\n";
#if defined(_WIN32) && !defined(FM_EDITOR_NO_WEBVIEW)
        if (!smoke && !serveOnly) MessageBoxW(nullptr, widen(error).c_str(), L"FM Engine", MB_ICONERROR);
#endif
        return 1;
    }
    GameConfig cfg;
    if (!readConfig(data, cfg, error)) {
        std::cerr << "fm_player: " << error << "\n";
        return 1;
    }

    Report report;
    DesktopServer server;
    server.setApi([&report](const HttpRequest& r) {
        if (r.path == "/__fm/player/report" && r.method == "POST") {
            JsonValue v;
            if (!parseJson(r.body, v) || v.type() != JsonValue::Type::Object) return HttpResponse::json(400, R"({"ok":false,"error":"report must be a JSON object"})");
            const JsonValue* ev = v.find("event");
            const std::string e = ev && ev->type() == JsonValue::Type::String ? ev->asString() : "";
            if (e != "ready" && e != "error") return HttpResponse::json(400, R"({"ok":false,"error":"event must be ready or error"})");
            if (e == "error") std::cerr << "fm_player: game error: " << r.body << "\n";
            report.set(r.body, e == "ready");
            return HttpResponse::json(200, R"({"ok":true})");
        }
        if (r.path == "/__fm/player/info") return HttpResponse::json(200, R"({"ok":true,"player":true})");
        return HttpResponse::json(404, R"({"ok":false,"error":"unknown player endpoint"})");
    });
    if (!server.start(data, 0, error)) {
        std::cerr << "fm_player: " << error << "\n";
        return 1;
    }
    std::string url = "http://127.0.0.1:" + std::to_string(server.port()) + "/?fmplayer=" + server.token();
    if (!probe.empty()) url += "&fmprobe=" + probe;

    std::signal(SIGINT, [](int) { g_stop = true; });
    std::signal(SIGTERM, [](int) { g_stop = true; });

    if (serveOnly) {
        std::cout << url << std::endl;
        if (smoke) return finishSmoke(report, report.wait(smoke), smoke);
        while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        return 0;
    }

#ifdef FM_EDITOR_NO_WEBVIEW
    (void)debug;
    if (!openInSystemBrowser(url, error)) { std::cerr << "fm_player: " << error << "\n"; return 1; }
    std::cout << cfg.name << ": " << url << " (Ctrl+C to quit)" << std::endl;
    if (smoke) return finishSmoke(report, report.wait(smoke), smoke);
    while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    return 0;
#else
    int rc = 0;
    try {
        webview::webview w(debug, nullptr);
        w.set_title(cfg.name);
        w.set_size(cfg.width, cfg.height, cfg.resizable ? WEBVIEW_HINT_NONE : WEBVIEW_HINT_FIXED);
        std::thread watcher;
        bool got = false;
        std::atomic<bool> running{true};
        if (smoke) {
            watcher = std::thread([&] {
                got = report.wait(smoke);
                if (running) w.dispatch([&w] { w.terminate(); });
            });
        }
        w.navigate(url);
        w.run();
        running = false;
        if (watcher.joinable()) {
            g_stop = true;
            report.cv.notify_all();
            watcher.join();
            rc = finishSmoke(report, got, smoke);
        }
    } catch (const std::exception& e) {
        std::cerr << "fm_player: could not open the game window: " << e.what() << "\n";
#ifdef _WIN32
        if (!smoke)
            MessageBoxW(nullptr, widen(std::string("Could not open the game window:\n") + e.what() +
                                       "\n\nInstall the Microsoft Edge WebView2 Runtime and start the game again.").c_str(),
                        widen(cfg.name).c_str(), MB_ICONERROR);
#endif
        return 1;
    }
    return rc;
#endif
}

#if defined(_WIN32) && !defined(FM_EDITOR_CONSOLE)
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return main(__argc, __argv); }
#endif
