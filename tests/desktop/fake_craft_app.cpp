// Test double for the MaterialCraft / TextureCraft desktop apps' control channel.
// Behaves like `materialcraft [file] --control <port>` with MATERIALCRAFT_CONTROL_TOKEN (or
// TEXTURECRAFT_CONTROL_TOKEN) set: listens on 127.0.0.1:<port>, requires
// {"method":"auth","params":{"token"}} first, then answers `ping`, `session.inspect` (echoes the
// opened file) and `command.run` (echoes id + params). Exits after one connection.

#include "../../desktop/Net.h"

#include <cstdlib>
#include <iostream>
#include <string>

#include <shared/Json.h>

using namespace fm;
using namespace fm::desktop;

int main(int argc, char** argv) {
    std::string file;
    uint16_t port = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--control" && i + 1 < argc) port = static_cast<uint16_t>(std::atoi(argv[++i]));
        else file = a;
    }
    const char* tok = std::getenv("MATERIALCRAFT_CONTROL_TOKEN");
    if (!tok) tok = std::getenv("TEXTURECRAFT_CONTROL_TOKEN");
    if (!port || !tok) { std::cerr << "fake_craft_app: needs --control and a token\n"; return 2; }
    std::string err;
    uint16_t bound = 0;
    net::Socket l = net::listenLoopback(port, bound, err);
    if (l == net::kInvalid) { std::cerr << err << "\n"; return 3; }
    net::Socket c = ::accept(l, nullptr, nullptr);
    std::string pending, line;
    bool authed = false;
    while (net::recvLine(c, pending, line, 1 << 20)) {
        JsonValue req;
        if (!parseJson(line, req)) break;
        const double id = req.find("id") ? req.find("id")->asNumber() : 0;
        const std::string method = req.find("method") ? req.find("method")->asString() : "";
        const JsonValue* params = req.find("params");
        JsonValue result = JsonValue::makeNull(), error = JsonValue::makeNull();
        if (method == "auth") {
            const JsonValue* t = params ? params->find("token") : nullptr;
            authed = t && t->asString() == tok;
            if (authed) result = JsonValue::makeObject({{"authenticated", JsonValue::makeBool(true)}});
            else error = JsonValue::makeString("bad token");
        } else if (!authed) {
            error = JsonValue::makeString("not authenticated");
        } else if (method == "ping") {
            result = JsonValue::makeString("pong");
        } else if (method == "session.inspect") {
            result = JsonValue::makeObject({{"path", JsonValue::makeString(file)}});
        } else if (method == "command.run") {
            result = JsonValue::makeObject({{"ran", params && params->find("id") ? *params->find("id") : JsonValue::makeNull()},
                                            {"params", params && params->find("params") ? *params->find("params") : JsonValue::makeNull()}});
        } else {
            error = JsonValue::makeString("unknown method " + method);
        }
        const bool good = error.isNull();
        const std::string reply = serializeJson(good ? JsonValue::makeObject({{"id", JsonValue::makeNumber(id)}, {"ok", JsonValue::makeBool(true)}, {"result", result}})
                                                     : JsonValue::makeObject({{"id", JsonValue::makeNumber(id)}, {"ok", JsonValue::makeBool(false)}, {"error", error}})) + "\n";
        net::sendAll(c, "not json: a log line the client must skip\n");
        net::sendAll(c, reply);
        if (method != "auth") break;  // one request per connection in the editor's client
    }
    net::closeSocket(c);
    net::closeSocket(l);
    return 0;
}
