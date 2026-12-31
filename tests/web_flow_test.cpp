// ============================================================================
// FM Engine — FM Flow (blueprints) through the web editor command API
// ----------------------------------------------------------------------------
// Exercises exactly what the browser Flow workspace sends (flow.* commands)
// and what the game runtime does with an attached .flow:
//   mode.flow, catalog (categories / hidden legacy nodes), presets,
//   add / connect (exec + typed data rules) / disconnect / set / move / remove,
//   undo / redo, variables, node groups (collapse -> run -> expand round trip),
//   test run (trace + log, scene untouched), save / open, attach to a node,
//   Play: Ready / Process / key events / timers move the scene, Stop restores.
// ============================================================================
#include "editor/WebEditor.h"

#include <cmath>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s (line %d)\n", m, __LINE__); } } while (0)

using fm::JsonValue;
using fm::web::WebEditorHost;

static JsonValue parse(const std::string& s) {
    JsonValue v;
    if (!fm::parseJson(s, v)) std::printf("JSON PARSE FAILED: %.300s\n", s.c_str());
    return v;
}
static bool ok(const std::string& r) {
    JsonValue v = parse(r);
    const JsonValue* o = v.find("ok");
    if (!(o && o->asBool())) std::printf("  (command failed: %.300s)\n", r.c_str());
    return o && o->asBool();
}
static bool fails(const std::string& r) {
    JsonValue v = parse(r);
    const JsonValue* o = v.find("ok");
    return o && !o->asBool();
}
static std::string errOf(const std::string& r) {
    JsonValue v = parse(r);
    const JsonValue* o = v.find("error");
    return o ? o->asString() : "";
}
static int numOf(const std::string& r, const char* k) {
    JsonValue v = parse(r);
    const JsonValue* o = v.find(k);
    return o ? int(o->asNumber()) : -1;
}
static const JsonValue* graphOf(const JsonValue& r) {
    const JsonValue* f = r.find("flow");
    return f ? f->find("graph") : nullptr;
}
static std::string S(int v) { return std::to_string(v); }

int main() {
    WebEditorHost h;
    auto run = [&](const std::string& id, const std::string& args = "{}") { return h.executeCommand(id, args); };

    // ---- workspace -------------------------------------------------------
    CHECK(ok(run("mode.flow")), "mode.flow is a workspace (was 'unknown mode')");
    CHECK(parse(h.snapshot()).find("mode")->asString() == "flow", "snapshot mode is flow");
    CHECK(fails(run("mode.banana")), "unknown mode still refused");

    // ---- catalog ---------------------------------------------------------
    {
        JsonValue c = parse(run("flow.catalog"));
        const JsonValue* cat = c.find("catalog");
        CHECK(cat && cat->find("nodes"), "catalog has nodes");
        const auto& nodes = cat->find("nodes")->asArray();
        CHECK(nodes.size() >= 100, "palette offers 100+ nodes");
        bool hasCats = true, hasProcess = false, hasTranslate = false, hiddenLeak = false;
        for (const auto& n : nodes) {
            if (!n.find("category") || n.find("category")->asString().empty()) hasCats = false;
            if (n.find("type")->asString() == "OnProcess") hasProcess = true;
            if (n.find("type")->asString() == "Translate") hasTranslate = true;
            if (n.find("type")->asString() == "Input") hiddenLeak = true;  // legacy data-only node
        }
        CHECK(hasCats, "every palette node has a category");
        CHECK(hasProcess && hasTranslate, "gameplay nodes in the palette");
        CHECK(!hiddenLeak, "legacy nodes hidden from the palette");
        JsonValue all = parse(run("flow.catalog", "{\"hidden\":true}"));
        CHECK(all.find("catalog")->find("nodes")->asArray().size() > nodes.size(), "hidden:true lists legacy nodes too");
    }

    // ---- default graph + test run ---------------------------------------
    {
        JsonValue st = parse(run("flow.state"));
        const JsonValue* g = graphOf(st);
        CHECK(g && g->find("nodes")->asArray().size() == 2, "default graph: On Ready -> Print");
        JsonValue r = parse(run("flow.run", "{\"event\":\"Ready\"}"));
        CHECK(r.find("ok")->asBool(), "test run ok");
        const auto& log = r.find("log")->asArray();
        CHECK(log.size() == 1 && log[0].asString() == "FM Flow ready!", "Print output captured");
        CHECK(r.find("trace")->asObject().size() == 2, "trace lists both executed nodes");
        CHECK(r.find("handlers")->asNumber() == 1, "one handler");
    }

    // ---- editing -----------------------------------------------------------
    CHECK(ok(run("flow.new", "{\"preset\":\"Empty\",\"path\":\"res://test.flow\"}")), "new empty graph");
    CHECK(fails(run("flow.new", "{\"preset\":\"Nope\"}")), "unknown preset refused");
    const int ev = numOf(run("flow.add", "{\"type\":\"OnReady\",\"x\":0,\"y\":0}"), "id");
    const int loop = numOf(run("flow.add", "{\"type\":\"ForLoop\",\"x\":200,\"y\":0}"), "id");
    const int pr = numOf(run("flow.add", "{\"type\":\"ExecPrint\",\"x\":400,\"y\":0}"), "id");
    const int fmt = numOf(run("flow.add", "{\"type\":\"Format\",\"x\":200,\"y\":200}"), "id");
    CHECK(ev > 0 && loop > 0 && pr > 0 && fmt > 0, "nodes added with ids");
    CHECK(fails(run("flow.add", "{\"type\":\"Bogus\"}")), "unknown node type refused");
    CHECK(errOf(run("flow.add", "{\"type\":\"Bogus\"}")).find("unknown node type") != std::string::npos, "exact error");
    // exec: OnReady.then -> ForLoop.exec ; ForLoop.body -> Print.exec
    CHECK(ok(run("flow.connect", "{\"from\":" + S(ev) + ",\"fromPin\":0,\"to\":" + S(loop) + ",\"toPin\":0}")), "exec wire");
    CHECK(ok(run("flow.connect", "{\"from\":" + S(loop) + ",\"fromPin\":0,\"to\":" + S(pr) + ",\"toPin\":0}")), "loop body wire");
    // data: ForLoop.index -> Format.value ; Format.text -> Print.message
    {
        JsonValue st = parse(run("flow.state"));
        int idxPin = -1, textPin = -1, valuePin = -1, lastPin = -1;
        for (const auto& n : graphOf(st)->find("nodes")->asArray()) {
            const int id = int(n.find("id")->asNumber());
            const auto& outs = n.find("outputs")->asArray();
            const auto& ins = n.find("inputs")->asArray();
            for (int i = 0; i < int(outs.size()); ++i) {
                if (id == loop && outs[i].find("name")->asString() == "index") idxPin = i;
                if (id == fmt && outs[i].find("name")->asString() == "text") textPin = i;
            }
            for (int i = 0; i < int(ins.size()); ++i) {
                if (id == fmt && ins[i].find("name")->asString() == "value") valuePin = i;
                if (id == loop && ins[i].find("name")->asString() == "last") lastPin = i;
            }
        }
        CHECK(idxPin >= 0 && textPin >= 0 && valuePin >= 0 && lastPin >= 0, "pins found by name");
        CHECK(ok(run("flow.connect", "{\"from\":" + S(loop) + ",\"fromPin\":" + S(idxPin) + ",\"to\":" + S(fmt) + ",\"toPin\":" + S(valuePin) + "}")), "data wire index->value");
        CHECK(ok(run("flow.connect", "{\"from\":" + S(fmt) + ",\"fromPin\":" + S(textPin) + ",\"to\":" + S(pr) + ",\"toPin\":1}")), "data wire text->message");
        // exec output into a data input is refused with the exact reason
        std::string bad = run("flow.connect", "{\"from\":" + S(ev) + ",\"fromPin\":0,\"to\":" + S(pr) + ",\"toPin\":1}");
        CHECK(fails(bad) && !errOf(bad).empty(), "exec -> data refused");
        CHECK(ok(run("flow.set", "{\"id\":" + S(loop) + ",\"pin\":\"last\",\"value\":2}")), "set loop last = 2");
        CHECK(fails(run("flow.set", "{\"id\":" + S(loop) + ",\"pin\":\"last\",\"value\":\"x\"}")), "wrong value type refused");
        CHECK(ok(run("flow.set", "{\"id\":" + S(fmt) + ",\"pin\":\"template\",\"value\":\"i={0}\"}")), "set template");
    }
    auto testLog = [&](const char* event) {
        JsonValue r = parse(run("flow.run", std::string("{\"event\":\"") + event + "\"}"));
        std::string all;
        if (const JsonValue* l = r.find("log")) for (const auto& x : l->asArray()) all += x.asString() + "|";
        return all;
    };
    {
        std::string l = testLog("Ready");
        CHECK(l == "i=0|i=1|i=2|", "exec loop pulls lazy data each iteration (Orchestrator semantics)");
        if (l != "i=0|i=1|i=2|") std::printf("  log: %s\n", l.c_str());
    }
    // undo / redo of a value change
    CHECK(ok(run("flow.undo")), "undo");
    CHECK(testLog("Ready").find("Score") != std::string::npos, "undo restored the old template");
    CHECK(ok(run("flow.redo")), "redo");
    CHECK(testLog("Ready") == "i=0|i=1|i=2|", "redo re-applied it");

    // ---- node groups -------------------------------------------------------
    {
        const std::string before = testLog("Ready");
        std::string r = run("flow.group.collapse", "{\"ids\":[" + S(loop) + "," + S(pr) + "," + S(fmt) + "],\"name\":\"Counter\"}");
        CHECK(ok(r), "collapse selection to a node group");
        const int inst = numOf(r, "id");
        JsonValue st = parse(run("flow.state"));
        CHECK(graphOf(st)->find("nodes")->asArray().size() == 2, "main graph: event + group instance");
        CHECK(st.find("flow")->find("groups")->asArray().size() == 1, "group listed");
        { const std::string gl = testLog("Ready"); CHECK(gl == before, "group runs exactly like the original nodes"); }
        CHECK(ok(run("flow.enter", "{\"scope\":\"group:Counter\"}")), "enter group");
        JsonValue gs = parse(run("flow.state"));
        CHECK(gs.find("flow")->find("scope")->asString() == "group:Counter", "scope is the group");
        CHECK(graphOf(gs)->find("nodes")->asArray().size() == 5, "group body: tunnels + 3 nodes");
        CHECK(ok(run("flow.enter", "{\"scope\":\"\"}")), "back to main graph");
        CHECK(fails(run("flow.group.collapse", "{\"ids\":[" + S(ev) + "],\"name\":\"X\"}")), "event nodes cannot be grouped");
        std::string ex = run("flow.group.expand", "{\"id\":" + S(inst) + "}");
        CHECK(ok(ex), "expand group");
        JsonValue es = parse(run("flow.state"));
        CHECK(graphOf(es)->find("nodes")->asArray().size() == 4, "expanded back to 4 nodes");
        CHECK(es.find("flow")->find("groups")->asArray().empty(), "unused group removed");
        CHECK(testLog("Ready") == before, "expanded graph runs the same");
    }

    // ---- variables ---------------------------------------------------------
    CHECK(ok(run("flow.var.add", "{\"name\":\"speed\",\"type\":\"float\",\"value\":3}")), "add variable");
    CHECK(fails(run("flow.var.add", "{\"name\":\"speed\",\"type\":\"float\"}")), "duplicate variable refused");
    CHECK(fails(run("flow.var.add", "{\"name\":\"bad name\",\"type\":\"float\"}")), "invalid name refused");
    CHECK(fails(run("flow.var.add", "{\"name\":\"q\",\"type\":\"matrix\"}")), "unknown type refused");
    CHECK(numOf(run("flow.add", "{\"type\":\"GetVar\",\"variable\":\"speed\",\"x\":0,\"y\":300}"), "id") > 0, "GetVar bound to the variable");
    CHECK(ok(run("flow.var.remove", "{\"name\":\"speed\"}")), "remove variable");

    // ---- save / open -------------------------------------------------------
    CHECK(ok(run("flow.save")), "save");
    CHECK(h.files().count("res://test.flow") == 1, "file written to the project");
    CHECK(ok(run("flow.new", "{\"preset\":\"Default\"}")), "new");
    CHECK(ok(run("flow.open", "{\"path\":\"res://test.flow\"}")), "open");
    CHECK(testLog("Ready") == "i=0|i=1|i=2|", "reopened graph runs");
    CHECK(fails(run("flow.open", "{\"path\":\"res://missing.flow\"}")), "missing file refused");
    run("fs.write", "{\"path\":\"res://old.flow\",\"text\":\"{\\\"nodes\\\":[],\\\"edges\\\":[]}\"}");
    std::string old = run("flow.open", "{\"path\":\"res://old.flow\"}");
    CHECK(fails(old) && errOf(old).find("old browser-only") != std::string::npos, "old JS-only .flow gets an exact error");

    // ---- game runtime ------------------------------------------------------
    {
        const std::uint64_t root = std::uint64_t(numOf(run("scene.create_root", "{\"type\":\"Node3D\",\"name\":\"World\"}"), "id"));
        const std::uint64_t box = std::uint64_t(numOf(run("node.create", "{\"type\":\"MeshInstance3D\",\"name\":\"Box\",\"parent\":" + std::to_string(root) + "}"), "id"));
        CHECK(root && box, "scene with a box");
        // Spinner + mover: On Process -> Translate(+x per second); key Space -> print
        CHECK(ok(run("flow.new", "{\"preset\":\"Empty\",\"path\":\"res://mover.flow\"}")), "new mover");
        const int p = numOf(run("flow.add", "{\"type\":\"OnProcess\"}"), "id");
        const int t = numOf(run("flow.add", "{\"type\":\"Translate\",\"x\":250}"), "id");
        CHECK(ok(run("flow.connect", "{\"from\":" + S(p) + ",\"fromPin\":0,\"to\":" + S(t) + ",\"toPin\":0}")), "process -> translate");
        CHECK(ok(run("flow.set", "{\"id\":" + S(t) + ",\"pin\":\"offset\",\"value\":[1,0,0]}")), "offset");
        CHECK(ok(run("flow.set", "{\"id\":" + S(t) + ",\"pin\":\"perSecond\",\"value\":true}")), "per second");
        const int k = numOf(run("flow.add", "{\"type\":\"OnKeyPressed\",\"y\":200}"), "id");
        const int kp = numOf(run("flow.add", "{\"type\":\"ExecPrint\",\"x\":250,\"y\":200}"), "id");
        CHECK(ok(run("flow.connect", "{\"from\":" + S(k) + ",\"fromPin\":0,\"to\":" + S(kp) + ",\"toPin\":0}")), "key -> print");
        CHECK(ok(run("flow.set", "{\"id\":" + S(kp) + ",\"pin\":\"message\",\"value\":\"jump!\"}")), "message");
        // test run must not touch the scene
        CHECK(ok(run("node.select", "{\"id\":" + std::to_string(box) + "}")), "select box");
        CHECK(ok(run("flow.run", "{\"event\":\"Process\",\"delta\":1}")), "test run Process");
        CHECK(std::fabs(h.scene().getTransform(h.entityOf(box)).position.x) < 1e-6f, "test run leaves the scene alone");
        CHECK(ok(run("flow.attach")), "attach to selected node");
        CHECK(parse(h.snapshot()).find("inspector")->find("flow")->asString() == "res://mover.flow", "inspector shows the flow");
        h.drainLog();
        CHECK(ok(run("game.play_current")), "play");
        for (int i = 0; i < 60; ++i) h.tick(1.0f / 60.0f);
        const float x = h.scene().getTransform(h.entityOf(box)).position.x;
        CHECK(x > 0.9f && x < 1.1f, "flow moved the box ~1 unit in 1 s");
        if (!(x > 0.9f && x < 1.1f)) std::printf("  x=%f\n", x);
        h.key(32, true);
        h.key(32, false);
        std::string logs = h.drainLog();
        CHECK(logs.find("jump!") != std::string::npos, "KeyPressed:space fired the key event");
        CHECK(logs.find("running 1 Flow graph") != std::string::npos, "runtime reports flows");
        CHECK(ok(run("game.stop")), "stop");
        CHECK(std::fabs(h.scene().getTransform(h.entityOf(box)).position.x) < 1e-6f, "stop restores the scene");
        // a broken attached path gives an exact error
        CHECK(fails(run("node.set_property", "{\"id\":" + std::to_string(box) + ",\"key\":\"flow\",\"value\":\"res://nope.flow\"}")), "missing flow file refused");
    }

    // ---- presets all load and run ----------------------------------------
    for (const char* preset : {"Default", "Player Movement", "Spinner", "Timer Spawner"}) {
        CHECK(ok(run("flow.new", std::string("{\"preset\":\"") + preset + "\"}")), preset);
        JsonValue st = parse(run("flow.state"));
        CHECK(st.find("flow")->find("problems")->asArray().empty(), "preset validates clean");
        if (!st.find("flow")->find("problems")->asArray().empty())
            std::printf("  %s: %s\n", preset, fm::serializeJson(*st.find("flow")->find("problems")).c_str());
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail ? 1 : 0;
}
