#pragma once
// ============================================================================
// FM Engine — FM Flow editor document (web + desktop editors).
// ----------------------------------------------------------------------------
// The single source of truth for the Flow workspace: the open .flow graph,
// the scope being edited (the main graph, a node group or a function body),
// undo/redo, validation and the editor-facing JSON. The browser UI is a view
// over this state; every edit is a `flow.*` command (WebEditor.h) that lands
// here and returns the new state.
//
// Scopes:  ""             the main graph
//          "group:<name>" the body of node group (FlowMacro) <name>
//          "fn:<name>"    the body of graph function <name>
// ============================================================================

#include "../scripting/FlowGameplay.h"

#include <algorithm>
#include <string>
#include <vector>

namespace fm {

class FlowDocument {
public:
    FlowDocument() { registerFlowGameplayNodes(); newGraph("Default"); }

    std::string path = "res://main.flow";
    FlowGraph graph;
    bool dirty = false;

    // ---- documents --------------------------------------------------------
    void newGraph(const std::string& preset) {
        graph = FlowGraph();
        scope_.clear();
        undo_.clear();
        redo_.clear();
        dirty = false;
        if (preset == "Empty") return;
        auto add = [&](const char* type, float x, float y) {
            auto n = createFlowNode(type);
            n->position = Vec2{x, y};
            return graph.addNode(std::move(n));
        };
        if (preset == "Player Movement") {
            FlowPin speed; speed.type = PinType::Float; speed.floatValue = 4.0f;
            graph.declareVariable("speed", speed, "Movement speed (units / second)");
            int ev = add("OnProcess", 40, 60);
            int mv = add("GetMoveVector", 40, 220);
            int sc = add("MultiplyVector", 320, 220);
            int gv = add("GetVar", 120, 360);
            graph.node(gv)->inputs[0].stringValue = "speed";
            graph.node(gv)->label = "Get speed";
            int tr = add("Translate", 560, 60);
            graph.node(tr)->getInput("perSecond")->boolValue = true;
            graph.addWire(ev, 0, tr, 0);
            graph.addWire(mv, 0, sc, 0);
            graph.addWire(gv, 0, sc, 1);
            graph.addWire(sc, 0, tr, 2);
            int kp = add("OnKeyPressed", 40, 480);
            int im = add("ApplyImpulse", 320, 480);
            graph.addWire(kp, 0, im, 0);
        } else if (preset == "Spinner") {
            int ev = add("OnProcess", 40, 60);
            int ro = add("Rotate", 300, 60);
            graph.addWire(ev, 0, ro, 0);
        } else if (preset == "Timer Spawner") {
            int ev = add("OnTimer", 40, 60);
            int sp = add("SpawnNode", 300, 60);
            graph.node(sp)->getInput("type")->stringValue = "RigidBody3D";
            graph.node(sp)->getInput("name")->stringValue = "Crate";
            int fm_ = add("Format", 300, 240);
            int pr = add("ExecPrint", 560, 60);
            graph.addWire(ev, 0, sp, 0);
            graph.addWire(ev, 1, fm_, 1);
            graph.addWire(sp, 0, pr, 0);
            graph.addWire(fm_, 0, pr, 1);
            graph.node(fm_)->getInput("template")->stringValue = "spawned crate #{0}";
        } else {  // Default
            int ev = add("OnReady", 40, 60);
            int pr = add("ExecPrint", 300, 60);
            graph.node(pr)->inputs[1].stringValue = "FM Flow ready!";
            graph.addWire(ev, 0, pr, 0);
        }
    }
    static std::vector<std::string> presetNames() { return {"Default", "Player Movement", "Spinner", "Timer Spawner", "Empty"}; }

    // Loads .flow text. Accepts FM Flow JSON (version 2..4).
    bool load(const std::string& p, const std::string& text, std::string& err) {
        FlowGraph g;
        JsonValue root;
        if (!parseJson(text, root) || root.type() != JsonValue::Type::Object) { err = p + ": not valid JSON"; return false; }
        if (root.find("edges") && !root.find("wires")) {
            err = p + ": this .flow was saved by the old browser-only Flow editor (nodes/edges format); it cannot run on the engine. Recreate it with the engine nodes.";
            return false;
        }
        if (!g.fromJson(root)) { err = p + ": not an FM Flow graph (expected {\"nodes\":[...],\"wires\":[...]})"; return false; }
        graph = std::move(g);
        path = p;
        scope_.clear();
        undo_.clear();
        redo_.clear();
        dirty = false;
        return true;
    }
    std::string text() const { return serializeJson(graph.toJson()); }

    // ---- scopes -----------------------------------------------------------
    const std::string& scope() const { return scope_; }
    FlowGraph* scopeGraph(const std::string& s, std::string& err) {
        if (s.empty()) return &graph;
        if (s.rfind("group:", 0) == 0) {
            if (FlowMacro* m = graph.findMacro(s.substr(6))) return &m->graph;
            err = "no node group '" + s.substr(6) + "'";
            return nullptr;
        }
        if (s.rfind("fn:", 0) == 0) {
            if (FlowFunction* f = graph.findFunction(s.substr(3))) return &f->graph;
            err = "no function '" + s.substr(3) + "'";
            return nullptr;
        }
        err = "unknown scope '" + s + "'";
        return nullptr;
    }
    bool enter(const std::string& s, std::string& err) {
        if (!scopeGraph(s, err)) return false;
        scope_ = s;
        return true;
    }

    // ---- undo -------------------------------------------------------------
    void checkpoint() {
        undo_.push_back(text());
        if (undo_.size() > 80) undo_.erase(undo_.begin());
        redo_.clear();
        dirty = true;
    }
    bool undo(std::string& err) { return swapHistory(undo_, redo_, "nothing to undo", err); }
    bool redo(std::string& err) { return swapHistory(redo_, undo_, "nothing to redo", err); }
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // ---- edits (all take the scope graph; caller checkpoints first) -------
    int addNode(FlowGraph& g, const std::string& type, Vec2 pos, const JsonValue& a, std::string& err) {
        int idx = -1;
        if (type == "MacroInstance") {
            const JsonValue* gname = a.find("group");
            std::string name = gname ? gname->asString() : "";
            if (!graph.findMacro(name)) { err = "no node group '" + name + "'"; return -1; }
            if (&g == &graph.findMacro(name)->graph) { err = "a group cannot contain itself"; return -1; }
            idx = graph.addMacroInstanceIn(g, name, pos);
        } else if (type == "CallFunction") {
            const JsonValue* fname = a.find("function");
            std::string name = fname ? fname->asString() : "";
            idx = graph.addFunctionCallIn(g, name, pos);
            if (idx < 0) { err = "no function '" + name + "'"; return -1; }
        } else {
            auto n = createFlowNode(type);
            if (!n) { err = "unknown node type '" + type + "'"; return -1; }
            n->position = pos;
            if ((type == "GetVar" || type == "SetVar" || type == "IncrementVar") && a.find("variable")) {
                const std::string var = a.find("variable")->asString();
                const FlowVariable* v = graph.findVariable(var);
                if (!v) { err = "no variable '" + var + "'"; return -1; }
                if (type == "IncrementVar") {
                    n->getInput("name")->stringValue = var;
                } else if (type == "GetVar") {
                    n->inputs[0].stringValue = var;
                    n->outputs[0].type = v->value.type;
                } else {
                    n->inputs[1].stringValue = var;
                    n->inputs[2] = v->value; n->inputs[2].name = "value";
                    n->outputs[1].type = v->value.type;
                }
                n->label = (type == "GetVar" ? "Get " : type == "SetVar" ? "Set " : "Increment ") + var;
            }
            idx = g.addNode(std::move(n));
        }
        return idx < 0 ? -1 : g.node(idx)->id;
    }

    // Connect output `fromPin` of node id `from` to input `toPin` of `to`.
    // Blueprint rules: an exec output drives one target; a data input has one
    // source (existing wires there are replaced).
    bool connect(FlowGraph& g, int from, int fromPin, int to, int toPin, std::string& err) {
        const int s = g.indexOfId(from), t = g.indexOfId(to);
        std::string why = g.canLink(s, fromPin, -1, t, toPin, -1);
        if (!why.empty()) { err = why; return false; }
        const bool execOut = g.node(s)->outputs[fromPin].type == PinType::Exec;
        std::vector<FlowWire> drop;
        for (const FlowWire& w : g.wires()) {
            if (execOut && w.sourceNode == s && w.sourcePin == fromPin) drop.push_back(w);
            else if (!execOut && w.targetNode == t && w.targetPin == toPin) drop.push_back(w);
        }
        for (const FlowWire& w : drop) g.removeComponentWire(w.sourceNode, w.sourcePin, w.sourceComp, w.targetNode, w.targetPin, w.targetComp);
        if (!g.addComponentWire(s, fromPin, -1, t, toPin, -1)) { err = "connection refused"; return false; }
        return true;
    }

    static bool setPinValue(FlowPin& p, const JsonValue& v, std::string& err) {
        if (p.type == PinType::Exec) { err = "exec pins have no value"; return false; }
        if (p.type == PinType::Any) {
            p.valueType = v.type() == JsonValue::Type::Bool ? PinType::Bool
                        : v.type() == JsonValue::Type::String ? PinType::String
                        : v.type() == JsonValue::Type::Array ? (v.asArray().size() == 2 ? PinType::Vec2 : v.asArray().size() == 4 ? PinType::Vec4 : PinType::Vec3)
                        : PinType::Float;
        }
        const PinType t = p.effectiveType();
        const bool okType = (t == PinType::Float || t == PinType::Int) ? v.type() == JsonValue::Type::Number
                          : t == PinType::Bool ? v.type() == JsonValue::Type::Bool
                          : t == PinType::String ? v.type() == JsonValue::Type::String
                          : v.type() == JsonValue::Type::Array;
        if (!okType) { err = std::string("pin '") + p.name + "' expects a " + pinTypeName(t) + " value"; return false; }
        if (t == PinType::Float && !std::isfinite(v.asNumber())) { err = "value must be finite"; return false; }
        flow_json_detail::readPinValue(v, p);
        if (t == PinType::Int) p.floatValue = float(p.intValue);
        return true;
    }

    // ---- state JSON -------------------------------------------------------
    JsonValue stateJson() {
        std::string err;
        FlowGraph* g = scopeGraph(scope_, err);
        if (!g) { scope_.clear(); g = &graph; }
        std::vector<JsonValue> groups, fns, crumbs, problems;
        for (const auto& m : graph.macros()) {
            std::vector<JsonValue> ins, outs;
            for (const auto& p : m->inputs) ins.push_back(flow_json_detail::pinToJson(p, false));
            for (const auto& p : m->outputs) outs.push_back(flow_json_detail::pinToJson(p, false));
            groups.push_back(JsonValue::makeObject({{"name", JsonValue::makeString(m->name)},
                                                    {"nodes", JsonValue::makeNumber(double(m->graph.nodeCount()))},
                                                    {"instances", JsonValue::makeNumber(double(graph.macroInstanceCount(m->name)))},
                                                    {"inputs", JsonValue::makeArray(std::move(ins))},
                                                    {"outputs", JsonValue::makeArray(std::move(outs))}}));
        }
        for (const auto& f : graph.functions())
            fns.push_back(JsonValue::makeObject({{"name", JsonValue::makeString(f->name)}, {"pure", JsonValue::makeBool(f->pure)}}));
        for (const auto& p : graph.validate()) problems.push_back(JsonValue::makeString(p));
        for (const auto& o : g->orphanedPins()) {
            const FlowNode* n = g->node(o.node);
            problems.push_back(JsonValue::makeString("node '" + (n ? n->label : std::string("?")) + "' has an orphaned pin (wire no longer fits)"));
        }
        std::vector<JsonValue> vars;
        for (const auto& v : graph.variables()) {
            JsonValue pj = flow_json_detail::pinToJson(v.value, true);
            std::vector<std::pair<std::string, JsonValue>> kv(pj.asObject().begin(), pj.asObject().end());
            kv.emplace_back("description", JsonValue::makeString(v.description));
            vars.push_back(JsonValue::makeObject(std::move(kv)));
        }
        return JsonValue::makeObject({
            {"path", JsonValue::makeString(path)},
            {"dirty", JsonValue::makeBool(dirty)},
            {"scope", JsonValue::makeString(scope_)},
            {"canUndo", JsonValue::makeBool(canUndo())},
            {"canRedo", JsonValue::makeBool(canRedo())},
            {"graph", g->toJson()},
            {"variables", JsonValue::makeArray(std::move(vars))},
            {"groups", JsonValue::makeArray(std::move(groups))},
            {"functions", JsonValue::makeArray(std::move(fns))},
            {"problems", JsonValue::makeArray(std::move(problems))},
            {"presets", [] { std::vector<JsonValue> a; for (const auto& p : presetNames()) a.push_back(JsonValue::makeString(p)); return JsonValue::makeArray(std::move(a)); }()},
        });
    }

private:
    std::string scope_;
    std::vector<std::string> undo_, redo_;

    bool swapHistory(std::vector<std::string>& from, std::vector<std::string>& to, const char* emptyMsg, std::string& err) {
        if (from.empty()) { err = emptyMsg; return false; }
        to.push_back(text());
        FlowGraph g;
        if (!g.deserialize(from.back())) { err = "history entry is corrupt"; return false; }
        from.pop_back();
        graph = std::move(g);
        std::string e2;
        if (!scopeGraph(scope_, e2)) scope_.clear();
        dirty = true;
        return true;
    }
};

} // namespace fm
