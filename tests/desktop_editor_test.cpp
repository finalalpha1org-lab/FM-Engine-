// Tests for the FM Engine desktop editor core (desktop/*.h): HTTP parsing, static serving and
// path confinement, Host/token/Origin checks, the native API, base64, and the craft app launcher
// end to end against tests/desktop/fake_craft_app (path in argv[1]).

#include "../desktop/DesktopApi.h"

#include <cstdio>
#include <fstream>
#include <iostream>

using namespace fm;
using namespace fm::desktop;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, what)                                                         \
    do {                                                                          \
        if (cond) { ++g_pass; }                                                   \
        else { ++g_fail; std::cerr << "FAIL: " << what << " (" #cond ")\n"; }     \
    } while (0)

static HttpRequest req(const std::string& method, const std::string& target, uint16_t port, const std::string& token = {}, std::string body = {}) {
    HttpRequest r;
    std::string head = method + " " + target + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\n";
    if (!token.empty()) head += "X-FM-Token: " + token + "\r\n";
    head += "\r\n";
    DesktopServer::parseHead(head, r);
    r.body = std::move(body);
    return r;
}

static JsonValue parse(const std::string& s) {
    JsonValue v;
    parseJson(s, v);
    return v;
}

static bool okOf(const HttpResponse& r) {
    const JsonValue v = parse(r.body);
    const JsonValue* ok = v.find("ok");
    return ok && ok->type() == JsonValue::Type::Bool && ok->asBool();
}

static std::string errOf(const HttpResponse& r) {
    const JsonValue v = parse(r.body);
    const JsonValue* e = v.find("error");
    return e && e->type() == JsonValue::Type::String ? e->asString() : std::string();
}

int main(int argc, char** argv) {
    const fs::path tmp = fs::temp_directory_path() / ("fm_desktop_test_" + randomHex(4));
    const fs::path web = tmp / "web", exeDir = tmp / "suite", work = tmp / "work";
    fs::create_directories(web / "js");
    fs::create_directories(exeDir);
    std::ofstream(web / "index.html") << "<!doctype html><html><body>FM</body></html>";
    std::ofstream(web / "js" / "a.js") << "console.log(1)";
    std::ofstream(tmp / "secret.txt") << "outside the web root";

    // --- base64
    {
        const std::string s = "FM Engine \xff\x00\x01";
        const std::string e = base64Encode(reinterpret_cast<const uint8_t*>(s.data()), s.size());
        std::vector<uint8_t> d;
        CHECK(base64Decode(e, d) && std::string(d.begin(), d.end()) == s, "base64 round trip");
        CHECK(base64Encode(reinterpret_cast<const uint8_t*>("ab"), 2) == "YWI=", "base64 padding");
        CHECK(!base64Decode("YW*=", d), "base64 rejects bad characters");
        CHECK(!base64Decode("YQ==YQ", d), "base64 rejects data after padding");
    }

    // --- HTTP head parsing
    {
        HttpRequest r;
        CHECK(DesktopServer::parseHead("GET /js/a%20b.js?x=1&name=a+b%2Fc HTTP/1.1\r\nHost: h\r\nX-FM-Token:  t \r\n", r), "parse head");
        CHECK(r.method == "GET" && r.path == "/js/a b.js", "decoded path");
        CHECK(r.param("name") == "a b/c" && r.param("x") == "1" && r.param("none").empty(), "query params");
        CHECK(r.header("host") == "h" && r.header("x-fm-token") == "t ", "lower-case header keys, leading space trimmed");
        HttpRequest bad;
        CHECK(!DesktopServer::parseHead("NOT A REQUEST\r\n", bad), "malformed request line refused");
    }

    CraftLauncher launcher(exeDir);
    DesktopApi api(launcher, work);
    DesktopServer server;
    server.setApi([&api](const HttpRequest& r) { return api(r); });
    std::string error;
    CHECK(server.start(web, 0, error), "server starts: " + error);
    const uint16_t port = server.port();
    const std::string token = server.token();
    CHECK(port != 0 && token.size() == 64, "port + 256-bit token");
    CHECK(server.url().find("127.0.0.1:" + std::to_string(port)) != std::string::npos, "url is loopback");

    // --- static files + confinement
    {
        auto r = server.handle(req("GET", "/", port));
        CHECK(r.status == 200 && r.body.find("FM") != std::string::npos && r.type.find("text/html") == 0, "index.html served");
        r = server.handle(req("GET", "/js/a.js", port));
        CHECK(r.status == 200 && r.type.find("text/javascript") == 0, "js mime");
        CHECK(server.handle(req("GET", "/../secret.txt", port)).status == 400, "dot-dot refused");
        CHECK(server.handle(req("GET", "/js/%2e%2e/%2e%2e/secret.txt", port)).status == 400, "encoded dot-dot refused");
        CHECK(server.handle(req("GET", "/js\\..\\..\\secret.txt", port)).status == 400, "backslash refused");
        CHECK(server.handle(req("GET", "/missing.js", port)).status == 404, "404");
        CHECK(server.handle(req("POST", "/index.html", port)).status == 405, "POST to static refused");
        HttpRequest evil = req("GET", "/", port);
        evil.headers["host"] = "attacker.example:" + std::to_string(port);
        CHECK(server.handle(evil).status == 403, "DNS-rebinding Host refused");
        CHECK(mimeType("x.WASM") == std::string("application/wasm"), "wasm mime, case-insensitive");
    }

    // --- native API auth
    {
        CHECK(server.handle(req("GET", "/__fm/info", port)).status == 403, "no token -> 403");
        CHECK(server.handle(req("GET", "/__fm/info", port, "nope")).status == 403, "wrong token -> 403");
        HttpRequest x = req("GET", "/__fm/info", port, token);
        x.headers["origin"] = "https://evil.example";
        CHECK(server.handle(x).status == 403, "foreign Origin -> 403");
        auto r = server.handle(req("GET", "/__fm/info", port, token));
        CHECK(r.status == 200 && okOf(r), "info ok");
        const JsonValue info = parse(r.body);
        const JsonValue* apps = info.find("apps");
        CHECK(apps && apps->type() == JsonValue::Type::Array && apps->asArray().size() == 2, "two craft apps described");
        CHECK(apps && !apps->asArray()[0].find("found")->asBool(), "apps not installed yet");
    }

    // --- open: not installed -> exact error
    {
        auto r = server.handle(req("POST", "/__fm/craft/open", port, token, R"({"app":"materialcraft"})"));
        CHECK(!okOf(r) && errOf(r).find("MaterialCraft is not installed beside FM Engine") == 0, "missing app error: " + errOf(r));
        r = server.handle(req("POST", "/__fm/craft/open", port, token, R"({"app":"blender"})"));
        CHECK(r.status == 400 && errOf(r).find("unknown craft app") == 0, "unknown app");
        r = server.handle(req("POST", "/__fm/craft/open", port, token, "[1]"));
        CHECK(r.status == 400, "non-object body refused");
        r = server.handle(req("GET", "/__fm/craft/open", port, token));
        CHECK(r.status == 405, "GET on POST endpoint refused");
        r = server.handle(req("POST", "/__fm/craft/open", port, token, R"({"app":"texturecraft","name":"../x.tcraft","base64":"AA=="})"));
        CHECK(r.status == 400 && errOf(r).find("invalid file name") == 0, "hand-off name traversal refused");
        r = server.handle(req("POST", "/__fm/open-url", port, token, R"({"url":"file:///etc/passwd"})"));
        CHECK(r.status == 400, "non-http url refused");
    }

    // --- launcher end to end with the fake app installed in the ArtCraft layout
    if (argc > 1) {
        const fs::path fake = argv[1];
        fs::create_directories(exeDir / "MaterialCraft");
        const fs::path dst = exeDir / "MaterialCraft" / exeName("materialcraft");
        fs::copy_file(fake, dst, fs::copy_options::overwrite_existing);
        fs::permissions(dst, fs::perms::owner_all, fs::perm_options::add);

        auto r = server.handle(req("GET", "/__fm/info", port, token));
        const JsonValue info = parse(r.body);
        CHECK(info.find("apps")->asArray()[0].find("found")->asBool(), "materialcraft found in MaterialCraft/");

        const std::string body = R"({"app":"materialcraft","name":"Bricks.mcraft","base64":")" +
                                 base64Encode(reinterpret_cast<const uint8_t*>("MCRAFT"), 6) + "\"}";
        r = server.handle(req("POST", "/__fm/craft/open", port, token, body));
        CHECK(okOf(r), "open with hand-off file: " + r.body);
        const fs::path handed = work / "MaterialCraft" / "Bricks.mcraft";
        std::string content;
        CHECK(readWholeFile(handed, content) && content == "MCRAFT", "hand-off file written");
        CHECK(!std::getenv("MATERIALCRAFT_CONTROL_TOKEN"), "token env not leaked into the editor");

        r = server.handle(req("POST", "/__fm/craft/rpc", port, token, R"({"app":"materialcraft","method":"session.inspect","params":{}})"));
        CHECK(okOf(r), "rpc ok: " + r.body);
        const JsonValue reply = parse(r.body);
        const JsonValue* res = reply.find("reply") ? reply.find("reply")->find("result") : nullptr;
        CHECK(res && res->find("path") && res->find("path")->asString() == toUtf8(handed), "app opened the hand-off file (authenticated rpc)");

        r = server.handle(req("GET", "/__fm/craft/files?app=materialcraft", port, token));
        const JsonValue files = parse(r.body);
        CHECK(okOf(r) && files.find("files")->asArray().size() == 1 && files.find("files")->asArray()[0].find("name")->asString() == "Bricks.mcraft", "files lists hand-off");
        r = server.handle(req("GET", "/__fm/craft/read?app=materialcraft&name=Bricks.mcraft", port, token));
        std::vector<uint8_t> back;
        CHECK(okOf(r) && base64Decode(parse(r.body).find("base64")->asString(), back) && std::string(back.begin(), back.end()) == "MCRAFT", "read returns bytes");
        r = server.handle(req("GET", "/__fm/craft/read?app=materialcraft&name=..%2F..%2Fsecret.txt", port, token));
        CHECK(r.status == 400, "read traversal refused");

        r = server.handle(req("POST", "/__fm/craft/rpc", port, token, R"({"app":"texturecraft","method":"ping"})"));
        CHECK(!okOf(r) && errOf(r).find("was not started by FM Engine") != std::string::npos, "rpc to an app that is not open: " + errOf(r));
    } else {
        std::cerr << "note: fake app path not given; launcher end-to-end checks skipped\n";
    }

    // --- real sockets: one request through the server thread
    {
        std::string e;
        const net::Socket s = net::connectLoopback(port, 5, e);
        CHECK(s != net::kInvalid, "connect: " + e);
        net::sendAll(s, "GET /__fm/info HTTP/1.1\r\nHost: localhost:" + std::to_string(port) + "\r\nX-FM-Token: " + token + "\r\n\r\n");
        std::string all;
        while (net::recvSome(s, all) > 0) {}
        net::closeSocket(s);
        CHECK(all.rfind("HTTP/1.1 200", 0) == 0 && all.find("\"desktop\":true") != std::string::npos, "socket round trip");
    }
    server.stop();

    // --- game exporter (GameExporter.h): names, ids, bundle, desktop + mobile templates, API
    {
        CHECK(gameSlug("My Super Game!") == "My-Super-Game" && gameSlug("  ") == "Game" && gameSlug("a.b c") == "a-b-c", "game slug");
        CHECK(validAppId("com.studio.game") && validAppId("org.a_b.C1") && !validAppId("game") && !validAppId("com..x") && !validAppId("1com.x") &&
                  !validAppId("com.x.") && !validAppId("com.my-game"), "application id rules");
        CHECK(propertiesEscape("a=b:c\\d") == "a\\=b\\:c\\\\d" && propertiesEscape("\xc3\xa9") == "\\u00E9", "properties escaping");
        CHECK(xmlEscape("A&B<\"") == "A&amp;B&lt;&quot;", "xml escaping");
        CHECK(cmakeQuote("a\"b$c") == "\"a\\\"b\\$c\"", "cmake quoting");

        const fs::path player = tmp / "player", templates = tmp / "templates", out = tmp / "exports";
        fs::create_directories(player / "js");
        fs::create_directories(player / "wasm");
        std::ofstream(player / "player.html") << "<!doctype html><html><body>player</body></html>";
        std::ofstream(player / "js" / "player.js") << "// player";
        std::ofstream(player / "wasm" / "fm_engine.js") << "// engine";
        std::ofstream(player / "player-files.json") << R"({"format":"fm-player-files-1","entry":"player.html","files":["js/player.js","wasm/fm_engine.js"]})";
        fs::create_directories(templates / hostDesktopPlatform());
        const std::string runtimeName = hostDesktopPlatform() == "windows" ? "fm_player.exe" : "fm_player";
        std::ofstream(templates / hostDesktopPlatform() / runtimeName) << "RUNTIME";
        fs::create_directories(templates / "android" / "app" / "build");
        std::ofstream(templates / "android" / "settings.gradle") << "rootProject.name = 'FMGame'";
        std::ofstream(templates / "android" / "app" / "build" / "junk.txt") << "must not be copied";
        fs::create_directories(templates / "ios");
        std::ofstream(templates / "ios" / "CMakeLists.txt") << "project(FMGame)";

        GameExporter ex(player, templates);
        GameExportOptions o;
        o.name = "Smoke Game";
        o.project = std::string("FMPROJ") + std::string("\0\1\2", 3);
        o.outDir = out;
        o.build = false;

        o.platform = "web";
        GameExportResult r = ex.run(o);
        CHECK(r.ok && fs::is_regular_file(out / "Smoke-Game-web" / "index.html") && fs::is_regular_file(out / "Smoke-Game-web" / "js" / "player.js") &&
                  fs::is_regular_file(out / "Smoke-Game-web" / "wasm" / "fm_engine.js"), "web export bundle: " + r.error);
        std::string text;
        readWholeFile(out / "Smoke-Game-web" / "game" / "project.fm", text);
        CHECK(text == o.project, "project bytes exported verbatim");
        readWholeFile(out / "Smoke-Game-web" / "game" / "fmgame.json", text);
        const JsonValue cfg = parse(text);
        CHECK(cfg.find("format") && cfg.find("format")->asString() == "fm-game-1" && cfg.find("name")->asString() == "Smoke Game" &&
                  cfg.find("appId")->asString() == "com.fmengine.smokegame" && cfg.find("project")->asString() == "project.fm", "fmgame.json: " + text);
        readWholeFile(out / "Smoke-Game-web" / "index.html", text);
        CHECK(text.find("player") != std::string::npos, "player.html becomes index.html");

        o.platform = hostDesktopPlatform();
        r = ex.run(o);
        if (o.platform == "macos") {
            CHECK(r.ok && fs::is_regular_file(out / "Smoke-Game-macos" / "Smoke-Game.app" / "Contents" / "MacOS" / "Smoke-Game") &&
                      fs::is_regular_file(out / "Smoke-Game-macos" / "Smoke-Game.app" / "Contents" / "Resources" / "data" / "game" / "fmgame.json") &&
                      fs::is_regular_file(out / "Smoke-Game-macos" / "Smoke-Game.app" / "Contents" / "Info.plist"), "macOS .app export: " + r.error);
        } else {
            const fs::path exe = out / ("Smoke-Game-" + o.platform) / (o.platform == "windows" ? "Smoke-Game.exe" : "Smoke-Game");
            readWholeFile(exe, text);
            CHECK(r.ok && text == "RUNTIME" && r.artifact == exe && fs::is_regular_file(out / ("Smoke-Game-" + o.platform) / "data" / "game" / "project.fm"),
                  "desktop export = player template + data/: " + r.error);
        }

        o.platform = hostDesktopPlatform() == "windows" ? "linux" : "windows";
        r = ex.run(o);
        CHECK(!r.ok && r.error.find("player template is missing") != std::string::npos && !fs::exists(out / ("Smoke-Game-" + o.platform)),
              "missing template: exact error, no half-written export: " + r.error);

        o.platform = "android";
        o.appId = "com.studio.smoke";
        o.versionCode = 7;
        r = ex.run(o);
        const fs::path ap = out / "Smoke-Game-android" / "project";
        readWholeFile(ap / "fm-export.properties", text);
        CHECK(r.ok && text.find("applicationId=com.studio.smoke\n") != std::string::npos && text.find("versionCode=7\n") != std::string::npos &&
                  text.find("appName=Smoke Game\n") != std::string::npos, "android fm-export.properties: " + text);
        CHECK(fs::is_regular_file(ap / "settings.gradle") && fs::is_regular_file(ap / "app" / "src" / "main" / "assets" / "data" / "game" / "fmgame.json") &&
                  !fs::exists(ap / "app" / "build"), "android project + assets/data, build outputs skipped");

        o.platform = "ios";
        r = ex.run(o);
        readWholeFile(out / "Smoke-Game-ios" / "project" / "fm-export.cmake", text);
        CHECK(r.ok && text.find("set(FM_BUNDLE_ID \"com.studio.smoke\")") != std::string::npos && text.find("set(FM_APP_SLUG \"Smoke-Game\")") != std::string::npos &&
                  fs::is_regular_file(out / "Smoke-Game-ios" / "project" / "data" / "index.html"), "ios fm-export.cmake + data/: " + text);

        o.platform = "switch";
        CHECK(!ex.run(o).ok, "unknown platform refused");
        o.platform = "web";
        o.appId = "bad id";
        CHECK(ex.run(o).error.find("invalid application id") != std::string::npos, "bad app id refused");
        o.appId.clear();
        o.project = "NOTFM";
        CHECK(ex.run(o).error.find("FMPROJ") != std::string::npos, "non-project bytes refused");

        // The API: /__fm/export runs in the background; /__fm/export/status reports steps + result.
        CraftLauncher launcher2(exeDir);
        DesktopApi api2(launcher2, work);
        api2.setExporter(player, templates, {}, out);
        DesktopServer s2;
        std::string e2;
        CHECK(s2.start(web, 0, e2), "second server: " + e2);
        s2.setApi([&api2](const HttpRequest& rq) { return api2(rq); });
        const uint16_t p2 = s2.port();
        HttpResponse hr = s2.handle(req("GET", "/__fm/export/info", p2, s2.token()));
        CHECK(okOf(hr) && hr.body.find("\"id\":\"web\",\"available\":true") != std::string::npos, "export info: " + hr.body);
        const std::string fm = std::string("FMPROJ") + "xyz";
        const std::string b64 = base64Encode(reinterpret_cast<const uint8_t*>(fm.data()), fm.size());
        hr = s2.handle(req("POST", "/__fm/export", p2, s2.token(), R"({"platform":"web","name":"Api Game","base64":")" + b64 + R"("})"));
        CHECK(okOf(hr), "export start: " + hr.body);
        const int job = static_cast<int>(parse(hr.body).find("job")->asNumber());
        JsonValue st;
        for (int i = 0; i < 200; ++i) {
            hr = s2.handle(req("GET", "/__fm/export/status?job=" + std::to_string(job), p2, s2.token()));
            st = parse(hr.body);
            if (st.find("done") && st.find("done")->asBool()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        const JsonValue* res = st.find("result");
        CHECK(res && res->find("ok")->asBool() && fs::is_regular_file(out / "Api-Game-web" / "game" / "project.fm"), "export job result: " + hr.body);
        hr = s2.handle(req("POST", "/__fm/export", p2, s2.token(), R"({"platform":"web","base64":"***"})"));
        CHECK(hr.status == 400, "export with bad base64 refused");
        s2.stop();
    }

    std::error_code ec;
    fs::remove_all(tmp, ec);
    std::cout << "desktop_editor_test: " << g_pass << " passed, " << g_fail << " failed\n";
    return g_fail ? 1 : 0;
}
