#pragma once
// FM Engine desktop editor — local HTTP server for the editor UI (C++20, header-only).
//
// Serves the web editor (index.html, js/, wasm/fm_engine.js: the C++ engine compiled to Wasm) from
// a folder on disk to the desktop window, on 127.0.0.1 only, and routes /__fm/* to the native side
// (craft app launcher, hand-off files, game export).
//
// Security: loopback only; every request must carry Host 127.0.0.1:<port> or localhost:<port>
// (DNS-rebinding guard); /__fm/* additionally needs the per-launch random token in X-FM-Token, which
// the window receives in its start URL. Static paths cannot leave the web root.

#include "DesktopPlatform.h"
#include "Net.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fm::desktop {

struct HttpRequest {
    std::string method;
    std::string path;   // decoded, without the query
    std::string query;  // raw, after '?'
    std::map<std::string, std::string> headers;  // lower-case keys
    std::string body;

    std::string header(const std::string& key) const {
        const auto it = headers.find(key);
        return it == headers.end() ? std::string() : it->second;
    }
    std::string param(const std::string& key) const;
};

struct HttpResponse {
    int status = 200;
    std::string type = "text/plain; charset=utf-8";
    std::string body;

    static HttpResponse json(int status, std::string body) { return {status, "application/json; charset=utf-8", std::move(body)}; }
    static HttpResponse text(int status, std::string body) { return {status, "text/plain; charset=utf-8", std::move(body)}; }
};

inline std::string urlDecode(std::string_view s, bool plusIsSpace) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) && std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out.push_back(static_cast<char>(std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16)));
            i += 2;
        } else if (c == '+' && plusIsSpace) {
            out.push_back(' ');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

inline std::string HttpRequest::param(const std::string& key) const {
    size_t pos = 0;
    while (pos <= query.size()) {
        const size_t amp = query.find('&', pos);
        const std::string_view part(query.data() + pos, (amp == std::string::npos ? query.size() : amp) - pos);
        const size_t eq = part.find('=');
        if (urlDecode(part.substr(0, eq), true) == key) return eq == std::string_view::npos ? std::string() : urlDecode(part.substr(eq + 1), true);
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return {};
}

inline const char* mimeType(const fs::path& p) {
    std::string ext = toUtf8(p.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const std::map<std::string, const char*> types = {
        {".html", "text/html; charset=utf-8"}, {".js", "text/javascript; charset=utf-8"}, {".mjs", "text/javascript; charset=utf-8"},
        {".css", "text/css; charset=utf-8"},   {".json", "application/json; charset=utf-8"}, {".wasm", "application/wasm"},
        {".png", "image/png"},                 {".jpg", "image/jpeg"},                       {".jpeg", "image/jpeg"},
        {".svg", "image/svg+xml"},             {".ico", "image/x-icon"},                     {".txt", "text/plain; charset=utf-8"},
        {".md", "text/plain; charset=utf-8"},  {".woff2", "font/woff2"},                     {".ttf", "font/ttf"},
        {".exr", "application/octet-stream"},  {".hdr", "application/octet-stream"},         {".webp", "image/webp"},
        {".bmp", "image/bmp"},                 {".gif", "image/gif"},
    };
    const auto it = types.find(ext);
    return it == types.end() ? "application/octet-stream" : it->second;
}

inline const char* statusText(int s) {
    switch (s) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        default: return "Error";
    }
}

inline bool readWholeFile(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = std::move(ss).str();
    return true;
}

class DesktopServer {
public:
    using ApiHandler = std::function<HttpResponse(const HttpRequest&)>;
    static constexpr size_t kMaxBody = 512u << 20;  // craft packages and exports can be large

    DesktopServer() = default;
    DesktopServer(const DesktopServer&) = delete;
    DesktopServer& operator=(const DesktopServer&) = delete;
    ~DesktopServer() { stop(); }

    // Binds 127.0.0.1:port (0 = any free port) and serves `webRoot` on a background thread.
    bool start(const fs::path& webRoot, uint16_t port, std::string& error, std::string token = {}) {
        std::error_code ec;
        root_ = fs::weakly_canonical(webRoot, ec);
        if (ec || !fs::is_regular_file(root_ / "index.html", ec)) {
            error = "web editor not found: " + toUtf8(webRoot / "index.html");
            return false;
        }
        token_ = token.empty() ? randomToken() : std::move(token);
        listener_ = net::listenLoopback(port, port_, error);
        if (listener_ == net::kInvalid) return false;
        running_ = true;
        thread_ = std::thread([this] { loop(); });
        return true;
    }

    void stop() {
        if (!running_.exchange(false)) return;
        // Wake accept(): connect once, then close the listener.
        std::string e;
        const net::Socket poke = net::connectLoopback(port_, 1, e);
        if (poke != net::kInvalid) net::closeSocket(poke);
        if (thread_.joinable()) thread_.join();
        net::closeSocket(listener_);
        listener_ = net::kInvalid;
    }

    void setApi(ApiHandler h) { api_ = std::move(h); }
    uint16_t port() const { return port_; }
    const std::string& token() const { return token_; }
    const fs::path& root() const { return root_; }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port_) + "/?fmdesktop=" + token_; }

    // Routing + security checks (public for tests).
    HttpResponse handle(const HttpRequest& req) const {
        const std::string host = req.header("host");
        const std::string p = std::to_string(port_);
        if (host != "127.0.0.1:" + p && host != "localhost:" + p) return HttpResponse::text(403, "forbidden host `" + host + "`");
        if (req.path.rfind("/__fm/", 0) == 0) {
            if (req.header("x-fm-token") != token_) return HttpResponse::json(403, R"({"ok":false,"error":"missing or wrong X-FM-Token"})");
            const std::string origin = req.header("origin");
            if (!origin.empty() && origin != "http://127.0.0.1:" + p && origin != "http://localhost:" + p)
                return HttpResponse::json(403, R"({"ok":false,"error":"cross-origin request refused"})");
            if (!api_) return HttpResponse::json(404, R"({"ok":false,"error":"no native API"})");
            return api_(req);
        }
        if (req.method != "GET" && req.method != "HEAD") return HttpResponse::text(405, "method not allowed");
        return serveStatic(req.path);
    }

    HttpResponse serveStatic(const std::string& urlPath) const {
        std::string rel = urlPath.empty() || urlPath == "/" ? "index.html" : urlPath.substr(1);
        if (rel.find('\\') != std::string::npos || rel.find('\0') != std::string::npos) return HttpResponse::text(400, "bad path");
        fs::path target = root_;
        for (const auto& part : pathFromUtf8(rel)) {
            const std::string s = toUtf8(part);
            if (s == ".." || s == "." || s.empty() || part.has_root_name() || part.has_root_directory()) return HttpResponse::text(400, "bad path");
            target /= part;
        }
        std::error_code ec;
        if (fs::is_directory(target, ec)) target /= "index.html";
        HttpResponse r;
        if (!readWholeFile(target, r.body)) return HttpResponse::text(404, "not found: " + urlPath);
        r.type = mimeType(target);
        return r;
    }

    // Parses one HTTP/1.1 request from a socket (public for tests through parseRequest()).
    static bool parseHead(const std::string& head, HttpRequest& req) {
        std::istringstream ss(head);
        std::string line;
        if (!std::getline(ss, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream rl(line);
        std::string target, version;
        if (!(rl >> req.method >> target >> version) || version.rfind("HTTP/1.", 0) != 0) return false;
        const size_t q = target.find('?');
        req.path = urlDecode(target.substr(0, q), false);
        req.query = q == std::string::npos ? std::string() : target.substr(q + 1);
        while (std::getline(ss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) break;
            const size_t c = line.find(':');
            if (c == std::string::npos) return false;
            std::string k = line.substr(0, c), v = line.substr(c + 1);
            std::transform(k.begin(), k.end(), k.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            v.erase(0, v.find_first_not_of(" \t"));
            req.headers[k] = v;
        }
        return true;
    }

private:
    static std::string randomToken() {
        std::random_device rd;
        static constexpr char hex[] = "0123456789abcdef";
        std::string s;
        for (int i = 0; i < 32; ++i) { const unsigned v = rd() & 0xffu; s += hex[v >> 4]; s += hex[v & 15]; }
        return s;
    }

    void loop() {
        while (running_) {
            const net::Socket c = ::accept(listener_, nullptr, nullptr);
            if (c == net::kInvalid) continue;
            if (!running_) { net::closeSocket(c); break; }
            serve(c);
            net::closeSocket(c);
        }
    }

    void serve(net::Socket c) const {
        net::setTimeouts(c, 30);
        std::string buf;
        size_t headEnd = std::string::npos;
        while ((headEnd = buf.find("\r\n\r\n")) == std::string::npos) {
            if (buf.size() > (64u << 10) || net::recvSome(c, buf) <= 0) return;
        }
        HttpRequest req;
        HttpResponse res;
        if (!parseHead(buf.substr(0, headEnd + 2), req)) {
            res = HttpResponse::text(400, "malformed request");
        } else {
            size_t length = 0;
            const std::string cl = req.header("content-length");
            if (!cl.empty()) length = static_cast<size_t>(std::strtoull(cl.c_str(), nullptr, 10));
            if (length > kMaxBody) {
                res = HttpResponse::text(413, "request body too large");
            } else {
                req.body = buf.substr(headEnd + 4);
                while (req.body.size() < length)
                    if (net::recvSome(c, req.body, length - req.body.size()) <= 0) return;
                req.body.resize(length);
                try {
                    res = handle(req);
                } catch (const std::exception& e) {
                    res = HttpResponse::json(500, std::string(R"({"ok":false,"error":"internal error: )") + e.what() + "\"}");
                }
            }
        }
        std::string head = "HTTP/1.1 " + std::to_string(res.status) + " " + statusText(res.status) + "\r\nContent-Type: " + res.type +
                           "\r\nContent-Length: " + std::to_string(res.body.size()) +
                           "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
        net::sendAll(c, head);
        if (req.method != "HEAD") net::sendAll(c, res.body);
    }

    fs::path root_;
    std::string token_;
    uint16_t port_ = 0;
    net::Socket listener_ = net::kInvalid;
    std::atomic<bool> running_{false};
    std::thread thread_;
    ApiHandler api_;
};

}  // namespace fm::desktop
