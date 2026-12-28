// FM Engine desktop editor (fm_editor / fm_editor.exe) — C++20.
//
// A native window (webview/webview 0.12.0, MIT: WebView2 on Windows, WKWebView on macOS,
// WebKitGTK on Linux) showing the FM editor UI, whose engine core is the C++ engine compiled to
// WebAssembly (wasm/fm_engine.js). The editor files are served from <exe dir>/editor on 127.0.0.1
// by DesktopServer; /__fm/* reaches native code: the bundled MaterialCraft / TextureCraft PC apps
// open in one click from the editor and their output comes back into the project.
//
//   fm_editor [--web <dir>] [--port N] [--debug] [--serve-only] [--print-url] [--self-test]
//   fm_editor --export <web|windows|linux|macos|android|ios> --project <game.fm> [--out <dir>]
//             [--name <title>] [--app-id <id>] [--version <v>] [--version-code <n>] [--no-build]
//             [--orientation landscape|portrait|sensor] [--ios-sdk iphonesimulator|iphoneos] [--ios-team <id>]
//             [--keystore <file> --keystore-pass <p> --key-alias <a> --key-pass <p>]
//
//   --serve-only   no window: serve the editor (CI smoke tests, or use any browser)
//   --self-test    start the server, fetch index.html + /__fm/info over loopback, print the
//                  craft app status as JSON and exit 0/1 (used by the packaging workflow)
//   --export       export a game (GameExporter.h) without opening a window; prints the result as
//                  JSON and exits 0/1 (the editor's Export dialog uses the same code via /__fm/export)

#include "DesktopApi.h"
#include "DesktopPlatform.h"
#include "DesktopServer.h"
#include "GameExporter.h"

#include <csignal>
#include <cstdio>
#include <iostream>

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

std::atomic<bool> g_stop{false};

fs::path findWebRoot(const fs::path& exeDir, const std::string& override_) {
    std::vector<fs::path> c;
    if (!override_.empty()) c.push_back(pathFromUtf8(override_));
    if (const char* env = std::getenv("FM_EDITOR_WEB"); env && *env) c.push_back(pathFromUtf8(env));
    c.push_back(exeDir / "editor");
    c.push_back(exeDir.parent_path() / "Resources" / "editor");             // macOS .app bundle
    c.push_back(exeDir.parent_path() / "share" / "fm-engine" / "editor");   // Linux prefix install
#ifdef FM_SOURCE_DIR
    c.push_back(fs::path(FM_SOURCE_DIR) / "web-preview");                    // running from a build tree
#endif
    for (const auto& p : c) {
        std::error_code ec;
        if (fs::is_regular_file(p / "index.html", ec)) return p;
    }
    return {};
}

fs::path findTemplates(const fs::path& exeDir) {
    std::vector<fs::path> c;
    if (const char* env = std::getenv("FM_EXPORT_TEMPLATES"); env && *env) c.push_back(pathFromUtf8(env));
    c.push_back(exeDir / "templates");
    c.push_back(exeDir.parent_path() / "Resources" / "templates");
#ifdef FM_SOURCE_DIR
    c.push_back(fs::path(FM_SOURCE_DIR) / "export");  // source tree: export/android, export/ios
#endif
    for (const auto& p : c) {
        std::error_code ec;
        if (fs::is_directory(p, ec)) return p;
    }
    return exeDir / "templates";
}

fs::path hostPlayer(const fs::path& exeDir) {
#ifdef _WIN32
    return exeDir / "fm_player.exe";
#else
    return exeDir / "fm_player";
#endif
}

int exportCli(const fs::path& web, const fs::path& exeDir, const std::map<std::string, std::string>& a, bool build) {
    const auto get = [&a](const char* k, const std::string& def = {}) { const auto it = a.find(k); return it == a.end() ? def : it->second; };
    GameExportOptions o;
    o.platform = get("export");
    o.build = build;
    if (const auto v = get("name"); !v.empty()) o.name = v;
    o.appId = get("app-id");
    if (const auto v = get("version"); !v.empty()) o.version = v;
    if (const auto v = get("version-code"); !v.empty()) o.versionCode = std::atoi(v.c_str());
    if (const auto v = get("orientation"); !v.empty()) o.orientation = v;
    if (const auto v = get("ios-sdk"); !v.empty()) o.iosSdk = v;
    o.iosTeam = get("ios-team");
    o.keystore = get("keystore");
    o.keystorePassword = get("keystore-pass");
    o.keyAlias = get("key-alias");
    o.keyPassword = get("key-pass");
    const std::string project = get("project");
    if (project.empty() || !readWholeFile(pathFromUtf8(project), o.project)) {
        std::cerr << "fm_editor --export: cannot read the project `" << project << "` (--project <game.fm>)\n";
        return 2;
    }
    o.outDir = get("out").empty() ? documentsDir() / "FM Engine" / "Exports" : pathFromUtf8(get("out"));
    GameExporter ex(web, findTemplates(exeDir), hostPlayer(exeDir));
    ex.onProgress([](const std::string& s) { std::cerr << "export: " << s << std::endl; });
    const GameExportResult r = ex.run(std::move(o));
    std::cout << serializeJson(DesktopApi::exportResultJson(r)) << std::endl;
    if (!r.ok) std::cerr << "fm_editor --export: " << r.error << "\n";
    return r.ok ? 0 : 1;
}

// Loopback GET used by --self-test (exercises the real socket path, Host check and token).
bool httpGet(uint16_t port, const std::string& path, const std::string& token, int& status, std::string& body, std::string& error) {
    const net::Socket s = net::connectLoopback(port, 10, error);
    if (s == net::kInvalid) return false;
    const std::string req = "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\nX-FM-Token: " + token + "\r\nConnection: close\r\n\r\n";
    net::sendAll(s, req);
    std::string all;
    while (net::recvSome(s, all) > 0) {}
    net::closeSocket(s);
    const size_t sp = all.find(' '), end = all.find("\r\n\r\n");
    if (sp == std::string::npos || end == std::string::npos) { error = "malformed HTTP reply"; return false; }
    status = std::atoi(all.c_str() + sp + 1);
    body = all.substr(end + 4);
    return true;
}

int selfTest(DesktopServer& server) {
    int status = 0;
    std::string body, error;
    if (!httpGet(server.port(), "/", server.token(), status, body, error) || status != 200 || body.find("<html") == std::string::npos) {
        std::cerr << "self-test: GET / failed: " << (error.empty() ? "HTTP " + std::to_string(status) : error) << "\n";
        return 1;
    }
    if (!httpGet(server.port(), "/wasm/fm_engine.js", server.token(), status, body, error) || status != 200) {
        std::cerr << "self-test: GET /wasm/fm_engine.js failed (HTTP " << status << ") " << error << "\n";
        return 1;
    }
    if (!httpGet(server.port(), "/__fm/info", server.token(), status, body, error) || status != 200) {
        std::cerr << "self-test: GET /__fm/info failed (HTTP " << status << ") " << error << "\n";
        return 1;
    }
    std::cout << body << "\n";
    int denied = 0;
    httpGet(server.port(), "/__fm/info", "wrong-token", denied, body, error);
    if (denied != 403) { std::cerr << "self-test: /__fm/info accepted a wrong token (HTTP " << denied << ")\n"; return 1; }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    attachParentConsole();
    std::ios::sync_with_stdio(true);
#endif
    std::string webOverride;
    uint16_t port = 0;
    bool debug = false, serveOnly = false, printUrl = false, test = false, build = true;
    std::map<std::string, std::string> exportArgs;
    static const char* kExportKeys[] = {"export", "project", "out", "name", "app-id", "version", "version-code", "orientation",
                                        "ios-sdk", "ios-team", "keystore", "keystore-pass", "key-alias", "key-pass"};
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        bool isExportKey = false;
        for (const char* k : kExportKeys)
            if (a == std::string("--") + k && i + 1 < argc) { exportArgs[k] = argv[++i]; isExportKey = true; break; }
        if (isExportKey) continue;
        if (a == "--no-build") build = false;
        else if (a == "--web" && i + 1 < argc) webOverride = argv[++i];
        else if (a == "--port" && i + 1 < argc) port = static_cast<uint16_t>(std::atoi(argv[++i]));
        else if (a == "--debug") debug = true;
        else if (a == "--serve-only") serveOnly = true;
        else if (a == "--print-url") printUrl = true;
        else if (a == "--self-test") test = true;
        else if (a == "--help" || a == "-h") {
            std::cout << "fm_editor [--web <dir>] [--port N] [--debug] [--serve-only] [--print-url] [--self-test]\n"
                         "fm_editor --export <web|windows|linux|macos|android|ios> --project <game.fm> [--out <dir>] [--name <title>]\n"
                         "          [--app-id <id>] [--version <v>] [--version-code <n>] [--no-build] [--orientation <o>]\n"
                         "          [--ios-sdk iphonesimulator|iphoneos] [--ios-team <id>]\n"
                         "          [--keystore <file> --keystore-pass <p> --key-alias <a> --key-pass <p>]\n";
            return 0;
        } else {
            std::cerr << "fm_editor: unknown argument `" << a << "` (try --help)\n";
            return 2;
        }
    }

    const fs::path exeDir = executableDir();
    const fs::path web = findWebRoot(exeDir, webOverride);
    if (web.empty()) {
        std::cerr << "fm_editor: the editor files were not found (expected " << toUtf8(exeDir / "editor" / "index.html")
                  << "); pass --web <dir> or set FM_EDITOR_WEB\n";
        return 1;
    }
    if (exportArgs.count("export")) return exportCli(web, exeDir, exportArgs, build);
    const fs::path workDir = documentsDir() / "FM Engine" / "Craft";

    CraftLauncher launcher(exeDir);
    DesktopApi api(launcher, workDir);
    DesktopServer server;
    api.setExporter(web, findTemplates(exeDir), hostPlayer(exeDir), documentsDir() / "FM Engine" / "Exports");
    server.setApi([&api](const HttpRequest& r) { return api(r); });
    std::string error;
    if (!server.start(web, port, error)) {
        std::cerr << "fm_editor: " << error << "\n";
        return 1;
    }
    if (printUrl || serveOnly) std::cout << server.url() << std::endl;
    if (test) return selfTest(server);

    if (serveOnly) {
        std::signal(SIGINT, [](int) { g_stop = true; });
        std::signal(SIGTERM, [](int) { g_stop = true; });
        while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        return 0;
    }

#ifdef FM_EDITOR_NO_WEBVIEW
    (void)debug;
    // Built without a webview (no WebKitGTK/WebView2 headers): open the editor in the system browser.
    if (!openInSystemBrowser(server.url(), error)) { std::cerr << "fm_editor: " << error << "\n"; return 1; }
    std::cout << "FM Engine editor: " << server.url() << " (Ctrl+C to quit)" << std::endl;
    std::signal(SIGINT, [](int) { g_stop = true; });
    while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    return 0;
#else
    try {
        webview::webview w(debug, nullptr);
        w.set_title("FM Engine");
        w.set_size(1440, 900, WEBVIEW_HINT_NONE);
        w.navigate(server.url());
        w.run();
    } catch (const std::exception& e) {
        std::cerr << "fm_editor: could not open the editor window: " << e.what() << "\n";
#ifdef _WIN32
        MessageBoxW(nullptr, widen(std::string("Could not open the editor window:\n") + e.what() +
                                   "\n\nInstall the Microsoft Edge WebView2 Runtime and start FM Engine again.").c_str(),
                    L"FM Engine", MB_ICONERROR);
#endif
        return 1;
    }
    return 0;
#endif
}

#if defined(_WIN32) && !defined(FM_EDITOR_CONSOLE)
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return main(__argc, __argv); }
#endif
