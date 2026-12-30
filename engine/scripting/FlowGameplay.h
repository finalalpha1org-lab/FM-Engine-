#pragma once
// ============================================================================
// FM Engine — FM Flow gameplay layer: engine-bound nodes, node catalog and
// node groups (collapse to group / expand group).
// ----------------------------------------------------------------------------
// Design reference: Godot Orchestrator (CraterCrash/godot-orchestrator,
// Apache-2.0) — an orchestration attached to a scene node, event nodes
// (_ready / _process / input / body signals) that start exec chains, and a
// categorised "All Actions" node palette. Only the design is followed; the
// code below is written for FM Flow (scripting/Flow.h).
//
// Execution model (Flow.h, VisualScript/Blueprint style):
//   * Exec (white) wires: an event node starts a chain; each exec node runs
//     in order (step()), branch / loop / sequence nodes choose which exec
//     output to follow.
//   * Data (coloured) wires: pure nodes (no exec pins) are evaluated lazily,
//     pulled backwards on demand when an exec node needs its inputs.
//
// Engine access goes through FlowHost (implemented by the web/desktop editor
// and the game runtime). A node pin naming a scene node accepts "" or "self"
// for the node the graph is attached to (FlowContext::self).
//
// Node groups: flowCollapseToGroup() moves a selection into a FlowMacro (a
// sub-graph with Inputs/Outputs tunnels) and replaces it with one
// MacroInstance node, rewiring every boundary wire through new group pins
// (Unreal "Collapse to Macro", Orchestrator "Collapse to Function").
// flowExpandGroup() is the inverse. Groups are inlined by
// FlowGraph::compile(), so they may hold latent / stateful nodes.
// ============================================================================

#include "Flow.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace fm {

// ----------------------------------------------------------------------------
// Engine services
// ----------------------------------------------------------------------------
struct FlowHost {
    virtual ~FlowHost() = default;
    virtual bool exists(const std::string& node) = 0;
    virtual Vec3 position(const std::string& node) = 0;
    virtual void setPosition(const std::string& node, const Vec3& v) = 0;
    virtual Vec3 rotation(const std::string& node) = 0;  // Euler degrees (YXZ)
    virtual void setRotation(const std::string& node, const Vec3& deg) = 0;
    virtual Vec3 scale(const std::string& node) = 0;
    virtual void setScale(const std::string& node, const Vec3& v) = 0;
    virtual void setVisible(const std::string& node, bool v) = 0;
    virtual void setColor(const std::string& node, const Vec3& rgb) = 0;
    virtual void setVelocity(const std::string& node, const Vec3& v) = 0;
    virtual void applyImpulse(const std::string& node, const Vec3& v) = 0;
    // Returns the created node's name ("" on failure).
    virtual std::string spawn(const std::string& type, const std::string& name) = 0;
    virtual bool destroy(const std::string& node) = 0;
    virtual bool keyDown(const std::string& key) = 0;
    virtual float time() = 0;
    virtual void log(const std::string& level, const std::string& msg) = 0;
    virtual void playSound(const std::string& clip) { log("info", "play sound '" + clip + "'"); }
    virtual void emitSignal(const std::string& node, const std::string& signal) { (void)node; (void)signal; }
};

// ----------------------------------------------------------------------------
// Catalog metadata (palette category / description / search keywords)
// ----------------------------------------------------------------------------
struct FlowNodeMeta {
    std::string category;
    std::string description;
    std::string keywords;
    bool hidden = false;  // loadable, but not offered in the palette (legacy / internal)
};

inline std::map<std::string, FlowNodeMeta>& flowNodeMetaRegistry() {
    static std::map<std::string, FlowNodeMeta> m;
    return m;
}

// ----------------------------------------------------------------------------
// Spec-driven nodes: one class, many node types.
// ----------------------------------------------------------------------------
class FlowSpecNode;
struct FlowNodeSpec {
    std::string type, label;
    FlowNodeMeta meta;
    bool exec = false;                   // adds an "exec" input and a "then" output
    std::vector<FlowPin> ins, outs;      // data pins (and extra exec pins)
    std::vector<FlowPin> execOuts;       // extra exec outputs after "then" (or instead, see noThen)
    bool noThen = false;
    bool noExecIn = false;               // events: no exec input
    std::function<void(FlowSpecNode&, FlowContext&)> fn;
    std::function<int(FlowSpecNode&, FlowContext&, FlowNode::StartMode)> step;
    std::function<bool(const FlowSpecNode&, const std::string&)> event;
};

class FlowSpecNode : public FlowNode {
public:
    explicit FlowSpecNode(std::shared_ptr<const FlowNodeSpec> spec) : spec_(std::move(spec)) {
        type = spec_->type;
        label = spec_->label;
        if (spec_->exec && !spec_->noExecIn) inputs.push_back({"exec", PinType::Exec});
        for (const auto& p : spec_->ins) inputs.push_back(p);
        if ((spec_->exec || spec_->event) && !spec_->noThen) outputs.push_back({"then", PinType::Exec});
        for (const auto& p : spec_->execOuts) outputs.push_back(p);
        for (const auto& p : spec_->outs) outputs.push_back(p);
    }
    void execute(FlowContext& ctx) override { if (spec_->fn) spec_->fn(*this, ctx); }
    int step(FlowContext& ctx, StartMode mode) override {
        if (spec_->step) return spec_->step(*this, ctx, mode);
        execute(ctx);
        return 0;
    }
    bool handlesEvent(const std::string& name) const override { return spec_->event && spec_->event(*this, name); }
    void resetState() override { f0 = f1 = 0.0f; i0 = i1 = 0; b0 = false; }

    // Pin helpers by name (missing pins read as zero).
    FlowPin* in(const char* n) { return getInput(n); }
    FlowPin* out(const char* n) { return getOutput(n); }
    float inF(const char* n) { auto* p = in(n); return p ? (p->effectiveType() == PinType::Int ? float(p->intValue) : p->floatValue) : 0.0f; }
    int inI(const char* n) { auto* p = in(n); return p ? (p->effectiveType() == PinType::Float ? int(p->floatValue) : p->intValue) : 0; }
    bool inB(const char* n) { auto* p = in(n); return p && p->boolValue; }
    const std::string& inS(const char* n) { static const std::string e; auto* p = in(n); return p ? p->stringValue : e; }
    Vec3 inV(const char* n) { auto* p = in(n); return p ? p->vec3Value : Vec3(0, 0, 0); }
    void setF(const char* n, float v) { if (auto* p = out(n)) p->floatValue = v; }
    void setI(const char* n, int v) { if (auto* p = out(n)) { p->intValue = v; p->floatValue = float(v); } }
    void setB(const char* n, bool v) { if (auto* p = out(n)) p->boolValue = v; }
    void setS(const char* n, const std::string& v) { if (auto* p = out(n)) p->stringValue = v; }
    void setV(const char* n, const Vec3& v) { if (auto* p = out(n)) p->vec3Value = v; }
    void setV2(const char* n, const Vec2& v) { if (auto* p = out(n)) p->vec2Value = v; }

    // Per-instance working memory (timers, gates, counters).
    float f0 = 0.0f, f1 = 0.0f;
    int i0 = 0, i1 = 0;
    bool b0 = false;

private:
    std::shared_ptr<const FlowNodeSpec> spec_;
};

namespace flow_gp {

inline FlowPin pin(const char* n, PinType t) { FlowPin p; p.name = n; p.type = t; return p; }
inline FlowPin pf(const char* n, float v = 0.0f) { FlowPin p = pin(n, PinType::Float); p.floatValue = v; return p; }
inline FlowPin pi(const char* n, int v = 0) { FlowPin p = pin(n, PinType::Int); p.intValue = v; p.floatValue = float(v); return p; }
inline FlowPin pb(const char* n, bool v = false) { FlowPin p = pin(n, PinType::Bool); p.boolValue = v; return p; }
inline FlowPin ps(const char* n, const std::string& v = "") { FlowPin p = pin(n, PinType::String); p.stringValue = v; return p; }
inline FlowPin pv(const char* n, Vec3 v = Vec3(0, 0, 0)) { FlowPin p = pin(n, PinType::Vec3); p.vec3Value = v; return p; }
inline FlowPin pv2(const char* n) { return pin(n, PinType::Vec2); }
inline FlowPin pa(const char* n) { return pin(n, PinType::Any); }
inline FlowPin px(const char* n) { return pin(n, PinType::Exec); }

inline std::string nodeName(FlowContext& ctx, const std::string& v) {
    return (v.empty() || v == "self") ? ctx.self : v;
}
inline std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline FlowHost* host(FlowContext& ctx) { return ctx.host; }
inline bool needHost(FlowContext& ctx, const char* what) {
    if (ctx.host) return true;
    if (ctx.error.empty()) ctx.error = std::string(what) + " needs a scene (no FlowHost attached)";
    return false;
}
inline float deg(float r) { return r * 57.2957795f; }
inline float rad(float d) { return d * 0.0174532925f; }

inline void reg(FlowNodeSpec spec) {
    auto sp = std::make_shared<const FlowNodeSpec>(std::move(spec));
    flowNodeMetaRegistry()[sp->type] = sp->meta;
    registerFlowNodeType(sp->type, [sp] { return std::make_unique<FlowSpecNode>(sp); });
}
inline FlowNodeMeta meta(const char* cat, const char* desc, const char* kw = "") { return FlowNodeMeta{cat, desc, kw, false}; }

// Pure node builder.
inline void pure(const char* type, const char* label, const char* cat, const char* desc, std::vector<FlowPin> ins,
                 std::vector<FlowPin> outs, std::function<void(FlowSpecNode&, FlowContext&)> fn, const char* kw = "") {
    FlowNodeSpec s;
    s.type = type; s.label = label; s.meta = meta(cat, desc, kw);
    s.ins = std::move(ins); s.outs = std::move(outs); s.fn = std::move(fn);
    reg(std::move(s));
}
// Exec action builder ("exec" in, "then" out).
inline void action(const char* type, const char* label, const char* cat, const char* desc, std::vector<FlowPin> ins,
                   std::vector<FlowPin> outs, std::function<void(FlowSpecNode&, FlowContext&)> fn, const char* kw = "") {
    FlowNodeSpec s;
    s.type = type; s.label = label; s.meta = meta(cat, desc, kw); s.exec = true;
    s.ins = std::move(ins); s.outs = std::move(outs); s.fn = std::move(fn);
    reg(std::move(s));
}
// Event builder (no exec in, "then" out). `match` decides which fired names start it.
inline void event(const char* type, const char* label, const char* desc, std::vector<FlowPin> ins, std::vector<FlowPin> outs,
                  std::function<bool(const FlowSpecNode&, const std::string&)> match,
                  std::function<void(FlowSpecNode&, FlowContext&)> fn = {},
                  std::function<int(FlowSpecNode&, FlowContext&, FlowNode::StartMode)> step = {}) {
    FlowNodeSpec s;
    s.type = type; s.label = label; s.meta = meta("Events", desc, "event signal callback");
    s.ins = std::move(ins); s.outs = std::move(outs); s.event = std::move(match); s.fn = std::move(fn); s.step = std::move(step);
    reg(std::move(s));
}
inline const std::string& pinStr(const FlowSpecNode& n, const char* name) {
    static const std::string e;
    const FlowPin* p = n.getInput(name);
    return p ? p->stringValue : e;
}

inline void registerEvents() {
    event("OnReady", "On Ready", "Runs once when the scene starts (Godot _ready).", {}, {},
          [](const FlowSpecNode&, const std::string& n) { return n == "Ready"; });
    event("OnProcess", "On Process", "Runs every frame with the frame delta (Godot _process).", {}, {pf("delta")},
          [](const FlowSpecNode&, const std::string& n) { return n == "Process"; },
          [](FlowSpecNode& n, FlowContext& c) { n.setF("delta", c.delta); });
    event("OnPhysicsProcess", "On Physics Process", "Runs every fixed physics step (Godot _physics_process).", {}, {pf("delta")},
          [](const FlowSpecNode&, const std::string& n) { return n == "PhysicsProcess"; },
          [](FlowSpecNode& n, FlowContext& c) { n.setF("delta", c.delta); });
    event("OnKeyPressed", "On Key Pressed", "Runs when the key goes down (space, left, a...).", {ps("key", "space")}, {},
          [](const FlowSpecNode& n, const std::string& e) { return e == "KeyPressed:" + lower(pinStr(n, "key")); });
    event("OnKeyReleased", "On Key Released", "Runs when the key goes up.", {ps("key", "space")}, {},
          [](const FlowSpecNode& n, const std::string& e) { return e == "KeyReleased:" + lower(pinStr(n, "key")); });
    event("WhileKeyDown", "While Key Down", "Runs every frame while the key is held.", {ps("key", "right")}, {pf("delta")},
          [](const FlowSpecNode&, const std::string& e) { return e == "Process"; }, {},
          [](FlowSpecNode& n, FlowContext& c, FlowNode::StartMode) {
              n.setF("delta", c.delta);
              return (c.host && c.host->keyDown(lower(n.inS("key")))) ? 0 : FlowNode::kNoOutput;
          });
    event("OnBodyEntered", "On Body Entered", "Runs when another body starts touching this node.", {}, {ps("other")},
          [](const FlowSpecNode&, const std::string& e) { return e == "BodyEntered"; },
          [](FlowSpecNode& n, FlowContext& c) { n.setS("other", c.eventText); });
    event("OnBodyExited", "On Body Exited", "Runs when another body stops touching this node.", {}, {ps("other")},
          [](const FlowSpecNode&, const std::string& e) { return e == "BodyExited"; },
          [](FlowSpecNode& n, FlowContext& c) { n.setS("other", c.eventText); });
    event("OnTimer", "On Timer", "Runs every `interval` seconds (or once if repeat is off).", {pf("interval", 1.0f), pb("repeat", true)}, {pi("count")},
          [](const FlowSpecNode&, const std::string& e) { return e == "Process"; }, {},
          [](FlowSpecNode& n, FlowContext& c, FlowNode::StartMode) {
              if (n.b0) return FlowNode::kNoOutput;  // one-shot done
              n.f0 += c.delta;
              const float iv = std::max(0.001f, n.inF("interval"));
              if (n.f0 < iv) return FlowNode::kNoOutput;
              n.f0 -= iv;
              n.setI("count", ++n.i0);
              if (!n.inB("repeat")) n.b0 = true;
              return 0;
          });
}

inline void registerScene() {
    const char* S = "Scene";
    pure("GetSelf", "Get Self", S, "Name of the node this graph is attached to.", {}, {ps("node")},
         [](FlowSpecNode& n, FlowContext& c) { n.setS("node", c.self); }, "this owner");
    pure("NodeExists", "Node Exists", S, "True if a node with that name is in the scene.", {ps("node")}, {pb("exists")},
         [](FlowSpecNode& n, FlowContext& c) { n.setB("exists", c.host && c.host->exists(nodeName(c, n.inS("node")))); }, "find has valid");
    pure("GetNodePosition", "Get Position", S, "Local position of a node.", {ps("node")}, {pv("position")},
         [](FlowSpecNode& n, FlowContext& c) { if (c.host) n.setV("position", c.host->position(nodeName(c, n.inS("node")))); }, "location transform");
    action("SetNodePosition", "Set Position", S, "Moves a node to a position.", {ps("node"), pv("position")}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Set Position")) c.host->setPosition(nodeName(c, n.inS("node")), n.inV("position")); }, "move teleport location");
    action("Translate", "Translate", S, "Moves a node by an offset (optionally per second).", {ps("node"), pv("offset", Vec3(0, 0, 1)), pb("perSecond", false)}, {},
           [](FlowSpecNode& n, FlowContext& c) {
               if (!needHost(c, "Translate")) return;
               std::string nm = nodeName(c, n.inS("node"));
               Vec3 o = n.inV("offset");
               if (n.inB("perSecond")) o = o * c.delta;
               c.host->setPosition(nm, c.host->position(nm) + o);
           }, "move by offset");
    pure("GetNodeRotation", "Get Rotation", S, "Rotation of a node in degrees.", {ps("node")}, {pv("degrees")},
         [](FlowSpecNode& n, FlowContext& c) { if (c.host) n.setV("degrees", c.host->rotation(nodeName(c, n.inS("node")))); }, "angle euler");
    action("SetNodeRotation", "Set Rotation", S, "Sets a node's rotation in degrees.", {ps("node"), pv("degrees")}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Set Rotation")) c.host->setRotation(nodeName(c, n.inS("node")), n.inV("degrees")); }, "angle euler");
    action("Rotate", "Rotate", S, "Adds degrees to a node's rotation (optionally per second).", {ps("node"), pv("degrees", Vec3(0, 90, 0)), pb("perSecond", true)}, {},
           [](FlowSpecNode& n, FlowContext& c) {
               if (!needHost(c, "Rotate")) return;
               std::string nm = nodeName(c, n.inS("node"));
               Vec3 d = n.inV("degrees");
               if (n.inB("perSecond")) d = d * c.delta;
               c.host->setRotation(nm, c.host->rotation(nm) + d);
           }, "spin turn");
    pure("GetNodeScale", "Get Scale", S, "Scale of a node.", {ps("node")}, {pv("scale")},
         [](FlowSpecNode& n, FlowContext& c) { if (c.host) n.setV("scale", c.host->scale(nodeName(c, n.inS("node")))); }, "size");
    action("SetNodeScale", "Set Scale", S, "Sets a node's scale.", {ps("node"), pv("scale", Vec3(1, 1, 1))}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Set Scale")) c.host->setScale(nodeName(c, n.inS("node")), n.inV("scale")); }, "size grow shrink");
    action("LookAt", "Look At", S, "Turns a node (its -Z axis) towards a point.", {ps("node"), pv("target")}, {},
           [](FlowSpecNode& n, FlowContext& c) {
               if (!needHost(c, "Look At")) return;
               std::string nm = nodeName(c, n.inS("node"));
               Vec3 d = n.inV("target") - c.host->position(nm);
               float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
               if (len < 1e-5f) return;
               float yaw = deg(std::atan2(-d.x, -d.z));
               float pitch = deg(std::asin(std::max(-1.0f, std::min(1.0f, d.y / len))));
               c.host->setRotation(nm, Vec3(pitch, yaw, 0.0f));
           }, "face aim towards");
    action("SetNodeVisible", "Set Visible", S, "Shows or hides a node.", {ps("node"), pb("visible", true)}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Set Visible")) c.host->setVisible(nodeName(c, n.inS("node")), n.inB("visible")); }, "hide show");
    action("SetNodeColor", "Set Color", S, "Sets a node's albedo color (0..1 RGB).", {ps("node"), pv("color", Vec3(1, 0.8f, 0.2f))}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Set Color")) c.host->setColor(nodeName(c, n.inS("node")), n.inV("color")); }, "tint albedo material");
    action("SpawnNode", "Spawn Node", S, "Creates a node (MeshInstance3D, RigidBody3D...).", {ps("type", "MeshInstance3D"), ps("name", "Spawned")}, {ps("node")},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Spawn Node")) n.setS("node", c.host->spawn(n.inS("type"), n.inS("name"))); }, "create instantiate add");
    action("DestroyNode", "Destroy Node", S, "Removes a node from the scene (queue_free).", {ps("node")}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Destroy Node")) c.host->destroy(nodeName(c, n.inS("node"))); }, "delete free remove");
    action("EmitSignal", "Emit Signal", S, "Emits a node signal (connections from the Node panel run).", {ps("node"), ps("signal", "custom")}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Emit Signal")) c.host->emitSignal(nodeName(c, n.inS("node")), n.inS("signal")); }, "signal notify");
}

inline void registerPhysicsInput() {
    action("SetLinearVelocity", "Set Linear Velocity", "Physics", "Sets a body's velocity (kinematic nodes move by it).", {ps("node"), pv("velocity")}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Set Linear Velocity")) c.host->setVelocity(nodeName(c, n.inS("node")), n.inV("velocity")); }, "speed move");
    action("ApplyImpulse", "Apply Impulse", "Physics", "Pushes a rigid body.", {ps("node"), pv("impulse", Vec3(0, 5, 0))}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Apply Impulse")) c.host->applyImpulse(nodeName(c, n.inS("node")), n.inV("impulse")); }, "jump push force");
    const char* I = "Input";
    pure("IsKeyPressed", "Is Key Pressed", I, "True while the key is held.", {ps("key", "space")}, {pb("pressed")},
         [](FlowSpecNode& n, FlowContext& c) { n.setB("pressed", c.host && c.host->keyDown(lower(n.inS("key")))); }, "keyboard down held");
    pure("GetAxis", "Get Axis", I, "-1 / 0 / +1 from a negative and a positive key.", {ps("negative", "left"), ps("positive", "right")}, {pf("value")},
         [](FlowSpecNode& n, FlowContext& c) {
             float v = 0.0f;
             if (c.host) { if (c.host->keyDown(lower(n.inS("positive")))) v += 1.0f; if (c.host->keyDown(lower(n.inS("negative")))) v -= 1.0f; }
             n.setF("value", v);
         }, "input strength");
    pure("GetMoveVector", "Get Move Vector", I, "XZ movement vector from four keys (normalized).", {ps("left", "left"), ps("right", "right"), ps("forward", "up"), ps("back", "down")}, {pv("vector")},
         [](FlowSpecNode& n, FlowContext& c) {
             Vec3 v(0, 0, 0);
             if (c.host) {
                 if (c.host->keyDown(lower(n.inS("right")))) v.x += 1; if (c.host->keyDown(lower(n.inS("left")))) v.x -= 1;
                 if (c.host->keyDown(lower(n.inS("back")))) v.z += 1; if (c.host->keyDown(lower(n.inS("forward")))) v.z -= 1;
             }
             float l = std::sqrt(v.x * v.x + v.z * v.z);
             n.setV("vector", l > 0 ? v * (1.0f / l) : v);
         }, "wasd arrows direction get_vector");
    pure("GetTime", "Get Time", "Time", "Seconds since the scene started.", {}, {pf("seconds")},
         [](FlowSpecNode& n, FlowContext& c) { n.setF("seconds", c.host ? c.host->time() : 0.0f); }, "clock elapsed");
    pure("GetDelta", "Get Delta", "Time", "Duration of the current frame in seconds.", {}, {pf("delta")},
         [](FlowSpecNode& n, FlowContext& c) { n.setF("delta", c.delta); }, "frame dt");
}

inline void registerMath() {
    const char* M = "Math";
    using N = FlowSpecNode;
    auto bin = [&](const char* type, const char* label, const char* desc, float (*op)(float, float), const char* kw = "") {
        pure(type, label, M, desc, {pf("a"), pf("b", 1.0f)}, {pf("result")}, [op](N& n, FlowContext&) { n.setF("result", op(n.inF("a"), n.inF("b"))); }, kw);
    };
    auto un = [&](const char* type, const char* label, const char* desc, float (*op)(float), const char* kw = "") {
        pure(type, label, M, desc, {pf("value")}, {pf("result")}, [op](N& n, FlowContext&) { n.setF("result", op(n.inF("value"))); }, kw);
    };
    bin("Subtract", "Subtract", "a - b", [](float a, float b) { return a - b; }, "minus -");
    bin("Divide", "Divide", "a / b (0 when b is 0)", [](float a, float b) { return b == 0.0f ? 0.0f : a / b; }, "/");
    bin("Modulo", "Modulo", "Remainder of a / b (fmod).", [](float a, float b) { return b == 0.0f ? 0.0f : std::fmod(a, b); }, "% mod remainder");
    bin("Power", "Power", "a to the power b.", [](float a, float b) { return std::pow(a, b); }, "pow exponent ^");
    bin("Min", "Min", "Smaller of a and b.", [](float a, float b) { return std::min(a, b); }, "minimum");
    bin("Max", "Max", "Larger of a and b.", [](float a, float b) { return std::max(a, b); }, "maximum");
    bin("Atan2", "Atan2", "Angle (radians) of the vector (b=x, a=y).", [](float a, float b) { return std::atan2(a, b); }, "angle");
    bin("Snap", "Snap", "Rounds a to the nearest multiple of b.", [](float a, float b) { return b == 0.0f ? a : std::round(a / b) * b; }, "snapped grid step");
    un("Sqrt", "Square Root", "sqrt(value)", [](float v) { return v <= 0.0f ? 0.0f : std::sqrt(v); }, "root");
    un("Abs", "Absolute", "|value|", [](float v) { return std::fabs(v); }, "abs");
    un("Negate", "Negate", "-value", [](float v) { return -v; }, "minus invert");
    un("Sin", "Sin", "Sine (radians).", [](float v) { return std::sin(v); }, "wave trig");
    un("Cos", "Cos", "Cosine (radians).", [](float v) { return std::cos(v); }, "wave trig");
    un("Tan", "Tan", "Tangent (radians).", [](float v) { return std::tan(v); }, "trig");
    un("Floor", "Floor", "Largest integer <= value.", [](float v) { return std::floor(v); }, "round down");
    un("Ceil", "Ceil", "Smallest integer >= value.", [](float v) { return std::ceil(v); }, "round up");
    un("Round", "Round", "Nearest integer.", [](float v) { return std::round(v); }, "");
    un("Sign", "Sign", "-1, 0 or +1.", [](float v) { return v > 0.0f ? 1.0f : (v < 0.0f ? -1.0f : 0.0f); }, "");
    un("DegToRad", "Degrees to Radians", "value * pi / 180", [](float v) { return rad(v); }, "deg2rad angle");
    un("RadToDeg", "Radians to Degrees", "value * 180 / pi", [](float v) { return deg(v); }, "rad2deg angle");
    pure("Clamp", "Clamp", M, "Limits value to [min, max].", {pf("value"), pf("min", 0.0f), pf("max", 1.0f)}, {pf("result")},
         [](N& n, FlowContext&) { n.setF("result", std::max(n.inF("min"), std::min(n.inF("max"), n.inF("value")))); }, "limit range");
    pure("Lerp", "Lerp", M, "a + (b - a) * t", {pf("a"), pf("b", 1.0f), pf("t", 0.5f)}, {pf("result")},
         [](N& n, FlowContext&) { float a = n.inF("a"); n.setF("result", a + (n.inF("b") - a) * n.inF("t")); }, "mix interpolate blend");
    pure("InverseLerp", "Inverse Lerp", M, "Where value lies between a and b (0..1).", {pf("a"), pf("b", 1.0f), pf("value", 0.5f)}, {pf("t")},
         [](N& n, FlowContext&) { float a = n.inF("a"), b = n.inF("b"); n.setF("t", b == a ? 0.0f : (n.inF("value") - a) / (b - a)); }, "unlerp");
    pure("MapRange", "Map Range", M, "Remaps value from [inMin, inMax] to [outMin, outMax].", {pf("value"), pf("inMin", 0.0f), pf("inMax", 1.0f), pf("outMin", 0.0f), pf("outMax", 10.0f)}, {pf("result")},
         [](N& n, FlowContext&) {
             float i0 = n.inF("inMin"), i1 = n.inF("inMax");
             float t = i1 == i0 ? 0.0f : (n.inF("value") - i0) / (i1 - i0);
             n.setF("result", n.inF("outMin") + (n.inF("outMax") - n.inF("outMin")) * t);
         }, "remap scale");
    pure("RandomFloat", "Random Float", M, "Random number in [min, max).", {pf("min", 0.0f), pf("max", 1.0f)}, {pf("value")},
         [](N& n, FlowContext& c) { n.setF("value", n.inF("min") + (n.inF("max") - n.inF("min")) * c.random01()); }, "rand randf");
    pure("RandomInt", "Random Int", M, "Random integer in [min, max].", {pi("min", 0), pi("max", 10)}, {pi("value")},
         [](N& n, FlowContext& c) {
             int a = n.inI("min"), b = n.inI("max");
             if (b < a) std::swap(a, b);
             int v = a + int(c.random01() * float(b - a + 1));
             n.setI("value", std::min(b, v));
         }, "rand randi");
    pure("Pi", "Pi", M, "The constant pi (3.14159...).", {}, {pf("value")}, [](N& n, FlowContext&) { n.setF("value", 3.14159265f); }, "constant tau");
    pure("Xor", "Xor", "Logic", "a != b", {pb("a"), pb("b")}, {pb("result")}, [](N& n, FlowContext&) { n.setB("result", n.inB("a") != n.inB("b")); }, "exclusive or");
    pure("NearlyEqual", "Nearly Equal", "Logic", "|a - b| <= tolerance", {pf("a"), pf("b"), pf("tolerance", 0.001f)}, {pb("result")},
         [](N& n, FlowContext&) { n.setB("result", std::fabs(n.inF("a") - n.inF("b")) <= n.inF("tolerance")); }, "approx is_equal_approx");
}

inline void registerVectorString() {
    const char* V = "Vector";
    using N = FlowSpecNode;
    pure("Dot", "Dot Product", V, "a . b", {pv("a"), pv("b")}, {pf("result")}, [](N& n, FlowContext&) { n.setF("result", n.inV("a").dot(n.inV("b"))); }, "dot");
    pure("Cross", "Cross Product", V, "a x b", {pv("a"), pv("b")}, {pv("result")}, [](N& n, FlowContext&) { n.setV("result", n.inV("a").cross(n.inV("b"))); }, "cross");
    pure("Normalize", "Normalize", V, "Vector of length 1 (zero stays zero).", {pv("value")}, {pv("result")},
         [](N& n, FlowContext&) { Vec3 v = n.inV("value"); float l = std::sqrt(v.dot(v)); n.setV("result", l > 1e-8f ? v * (1.0f / l) : v); }, "unit direction");
    pure("Distance", "Distance", V, "Distance between two points.", {pv("a"), pv("b")}, {pf("distance")},
         [](N& n, FlowContext&) { Vec3 d = n.inV("a") - n.inV("b"); n.setF("distance", std::sqrt(d.dot(d))); }, "length between");
    pure("LerpVec3", "Lerp Vector", V, "a + (b - a) * t", {pv("a"), pv("b", Vec3(1, 1, 1)), pf("t", 0.5f)}, {pv("result")},
         [](N& n, FlowContext&) { Vec3 a = n.inV("a"); n.setV("result", a + (n.inV("b") - a) * n.inF("t")); }, "mix interpolate");
    pure("MoveTowards", "Move Towards", V, "Steps `from` towards `to` by at most maxDelta.", {pv("from"), pv("to"), pf("maxDelta", 0.1f)}, {pv("result")},
         [](N& n, FlowContext&) {
             Vec3 a = n.inV("from"), d = n.inV("to") - a;
             float l = std::sqrt(d.dot(d)), m = n.inF("maxDelta");
             n.setV("result", (l <= m || l < 1e-8f) ? n.inV("to") : a + d * (m / l));
         }, "move_toward approach");
    pure("NegateVec3", "Negate Vector", V, "-value", {pv("value")}, {pv("result")}, [](N& n, FlowContext&) { n.setV("result", n.inV("value") * -1.0f); }, "invert");

    const char* T = "String";
    pure("Concat", "Concat", T, "a + b", {ps("a", "Hello "), ps("b", "world")}, {ps("result")},
         [](N& n, FlowContext&) { n.setS("result", n.inS("a") + n.inS("b")); }, "append join +");
    pure("StringLength", "Length", T, "Number of characters.", {ps("text")}, {pi("length")},
         [](N& n, FlowContext&) { n.setI("length", int(n.inS("text").size())); }, "size count");
    pure("StringContains", "Contains", T, "True if text contains part.", {ps("text"), ps("part")}, {pb("result")},
         [](N& n, FlowContext&) { n.setB("result", n.inS("text").find(n.inS("part")) != std::string::npos); }, "find has");
    pure("ToUpper", "To Upper", T, "UPPER CASE copy.", {ps("text")}, {ps("result")},
         [](N& n, FlowContext&) { std::string s = n.inS("text"); for (auto& ch : s) ch = char(std::toupper(static_cast<unsigned char>(ch))); n.setS("result", s); }, "uppercase");
    pure("ToLower", "To Lower", T, "lower case copy.", {ps("text")}, {ps("result")},
         [](N& n, FlowContext&) { n.setS("result", lower(n.inS("text"))); }, "lowercase");
    pure("StringReplace", "Replace", T, "Replaces every `what` with `with`.", {ps("text"), ps("what"), ps("with")}, {ps("result")},
         [](N& n, FlowContext&) {
             std::string s = n.inS("text"); const std::string w = n.inS("what"), r = n.inS("with");
             if (!w.empty()) for (std::size_t p = s.find(w); p != std::string::npos; p = s.find(w, p + r.size())) s.replace(p, w.size(), r);
             n.setS("result", s);
         }, "substitute");
    pure("Format", "Format Text", T, "Replaces {0} in the template with the value.", {ps("template", "Score: {0}"), pa("value")}, {ps("text")},
         [](N& n, FlowContext&) {
             std::string s = n.inS("template");
             const FlowPin* v = n.getInput("value");
             std::string val = v ? flowPinToString(*v) : "";
             for (std::size_t p = s.find("{0}"); p != std::string::npos; p = s.find("{0}", p + val.size())) s.replace(p, 3, val);
             n.setS("text", s);
         }, "string interpolate printf str");
    pure("AnyToString", "To Text", T, "Any value as text.", {pa("value")}, {ps("text")},
         [](N& n, FlowContext&) { const FlowPin* v = n.getInput("value"); n.setS("text", v ? flowPinToString(*v) : ""); }, "str convert");

    const char* C = "Constants";
    pure("ConstFloat", "Float", C, "A number.", {pf("value", 1.0f)}, {pf("out")}, [](N& n, FlowContext&) { n.setF("out", n.inF("value")); }, "literal number");
    pure("ConstInt", "Int", C, "A whole number.", {pi("value", 1)}, {pi("out")}, [](N& n, FlowContext&) { n.setI("out", n.inI("value")); }, "literal integer");
    pure("ConstBool", "Bool", C, "true / false.", {pb("value", true)}, {pb("out")}, [](N& n, FlowContext&) { n.setB("out", n.inB("value")); }, "literal boolean");
    pure("ConstString", "Text", C, "A string.", {ps("value", "text")}, {ps("out")}, [](N& n, FlowContext&) { n.setS("out", n.inS("value")); }, "literal string");
    pure("ConstVec3", "Vector3", C, "An (x, y, z) vector.", {pv("value", Vec3(0, 1, 0))}, {pv("out")}, [](N& n, FlowContext&) { n.setV("out", n.inV("value")); }, "literal vec3");
}

inline void registerFlowControl() {
    // Gate (Blueprint Gate): enter passes through while open; open/close/toggle exec inputs.
    {
        FlowNodeSpec s;
        s.type = "ExecGate"; s.label = "Gate";
        s.meta = meta("Flow Control", "Lets execution through only while open (open / close / toggle inputs).", "gate open close");
        s.exec = true; s.noThen = true;
        s.ins = {px("open"), px("close"), px("toggle"), pb("startClosed", false)};
        s.execOuts = {px("exit")};
        s.step = [](FlowSpecNode& n, FlowContext& c, FlowNode::StartMode) {
            if (!n.b0) { n.b0 = true; n.i0 = n.inB("startClosed") ? 0 : 1; }  // lazy init: i0 = open
            switch (c.execInput) {
                case 1: n.i0 = 1; return FlowNode::kNoOutput;
                case 2: n.i0 = 0; return FlowNode::kNoOutput;
                case 3: n.i0 = n.i0 ? 0 : 1; return FlowNode::kNoOutput;
                default: return n.i0 ? 0 : FlowNode::kNoOutput;
            }
        };
        reg(std::move(s));
    }
    // DoN: fires the first N times, until reset.
    {
        FlowNodeSpec s;
        s.type = "DoN"; s.label = "Do N";
        s.meta = meta("Flow Control", "Fires the first N times it runs (reset input starts over).", "do n times limit");
        s.exec = true; s.noThen = true;
        s.ins = {px("reset"), pi("n", 3)};
        s.execOuts = {px("exit")};
        s.outs = {pi("counter")};
        s.step = [](FlowSpecNode& n, FlowContext& c, FlowNode::StartMode) {
            if (c.execInput == 1) { n.i0 = 0; return FlowNode::kNoOutput; }
            if (n.i0 >= n.inI("n")) return FlowNode::kNoOutput;
            n.setI("counter", ++n.i0);
            return 0;
        };
        reg(std::move(s));
    }
    // MultiGate: each run fires the next output (optionally looping / random).
    {
        FlowNodeSpec s;
        s.type = "MultiGate"; s.label = "Multi Gate";
        s.meta = meta("Flow Control", "Each run fires the next output in turn (loop / random options).", "round robin cycle");
        s.exec = true; s.noThen = true;
        s.ins = {pb("loop", true), pb("random", false)};
        s.execOuts = {px("out 0"), px("out 1"), px("out 2"), px("out 3")};
        s.outs = {pi("index")};
        s.step = [](FlowSpecNode& n, FlowContext& c, FlowNode::StartMode) {
            const int k = n.execOutputCount();
            if (k == 0) return FlowNode::kNoOutput;
            int idx;
            if (n.inB("random")) idx = std::min(k - 1, int(c.random01() * float(k)));
            else {
                if (n.i0 >= k) { if (!n.inB("loop")) return FlowNode::kNoOutput; n.i0 = 0; }
                idx = n.i0++;
            }
            n.setI("index", idx);
            return idx;
        };
        reg(std::move(s));
    }
    // IncrementVar: var += amount (float), in exec order.
    action("IncrementVar", "Increment Variable", "Variables", "Adds amount to a graph variable and outputs the new value.", {ps("name", "score"), pf("amount", 1.0f)}, {pf("value")},
           [](FlowSpecNode& n, FlowContext& c) {
               const std::string& k = n.inS("name");
               float v;
               if (c.blackboard.ints.count(k)) { int iv = c.blackboard.getInt(k) + int(n.inF("amount")); c.blackboard.setInt(k, iv); v = float(iv); }
               else { v = c.blackboard.getFloat(k) + n.inF("amount"); c.blackboard.setFloat(k, v); }
               n.setF("value", v);
           }, "add counter score +=");
    action("PlaySound", "Play Sound", "Audio", "Plays an audio clip.", {ps("clip", "jump.wav")}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (needHost(c, "Play Sound")) c.host->playSound(n.inS("clip")); }, "audio sfx");
    action("LogWarning", "Log Warning", "Debug", "Writes a warning to the Output panel.", {ps("message", "Careful!")}, {},
           [](FlowSpecNode& n, FlowContext& c) { if (c.host) c.host->log("warning", n.inS("message")); else c.log.push_back("warning: " + n.inS("message")); }, "push_warning");
    action("Assert", "Assert", "Debug", "Reports an error when the condition is false.", {pb("condition", true), ps("message", "Assertion failed")}, {},
           [](FlowSpecNode& n, FlowContext& c) {
               if (n.inB("condition")) return;
               if (c.host) c.host->log("error", n.inS("message")); else c.log.push_back("error: " + n.inS("message"));
           }, "check verify");
}

// Palette metadata for the core node types implemented in Flow.h /
// FlowFunctions.h / FlowMacros.h. Data-flow-only legacy nodes stay loadable
// but are hidden (the exec versions replace them).
inline void registerCoreMeta() {
    auto& m = flowNodeMetaRegistry();
    auto set = [&](const char* t, const char* cat, const char* desc, const char* kw = "", bool hidden = false) {
        if (!m.count(t)) m[t] = FlowNodeMeta{cat, desc, kw, hidden};
    };
    set("Event", "Events", "Custom event: runs when Emit Event fires its name.", "custom event signal");
    set("ExecBranch", "Flow Control", "If / else: follows true or false, then done.", "if else condition branch");
    set("ExecSequence", "Flow Control", "Runs then 0, then 1, then 2 in order.", "sequence order");
    set("ForLoop", "Flow Control", "Runs body for index = first..last (break input stops it).", "for loop repeat range");
    set("WhileLoop", "Flow Control", "Runs body while condition is true.", "while loop");
    set("ForEach", "Flow Control", "Runs body for each element of an array.", "for each array loop");
    set("ExecDoOnce", "Flow Control", "Lets execution through once (until reset).", "once");
    set("ExecFlipFlop", "Flow Control", "Alternates between A and B.", "toggle alternate");
    set("SwitchInt", "Flow Control", "Follows the output matching an integer.", "switch match case");
    set("SwitchString", "Flow Control", "Follows the output matching a string.", "switch match case");
    set("Chance", "Flow Control", "Follows hit with a probability.", "random probability");
    set("RandomExec", "Flow Control", "Follows a random output.", "random");
    set("ExecDelay", "Flow Control", "Waits duration seconds, then continues (latent).", "wait delay timer await");
    set("EmitEvent", "Events", "Runs every Custom Event with that name.", "emit call event");
    set("ExecPrint", "Debug", "Prints a message to the Output panel.", "print log");
    set("Select", "Logic", "Picks a or b by a condition (pure).", "ternary select");
    set("Compare", "Logic", "Compares a and b (==, !=, <, <=, >, >=).", "compare equal greater less");
    set("And", "Logic", "a and b", "and &&");
    set("Or", "Logic", "a or b", "or ||");
    set("Not", "Logic", "not a", "not !");
    set("Add", "Math", "a + b", "add plus +");
    set("Multiply", "Math", "a * b", "multiply times *");
    set("AddVector", "Vector", "a + b", "add vector");
    set("SubtractVector", "Vector", "a - b", "subtract vector");
    set("MultiplyVector", "Vector", "vector * scalar", "scale multiply vector");
    set("LengthVector", "Vector", "Length of a vector.", "length magnitude");
    set("MakeVec3", "Vector", "Builds a vector from x, y, z.", "compose make vector3");
    set("BreakVec3", "Vector", "Splits a vector into x, y, z.", "decompose break vector3");
    set("MakeVec2", "Vector", "Builds a vector from x, y.", "compose make vector2");
    set("BreakVec2", "Vector", "Splits a vector into x, y.", "decompose break vector2");
    set("ToInt", "Conversion", "Float to int.", "convert int");
    set("ToFloat", "Conversion", "Int to float.", "convert float");
    set("ToBool", "Conversion", "Float to bool (!= 0).", "convert bool");
    set("ToString", "Conversion", "Float to text.", "convert string");
    set("FormatNumber", "String", "prefix + number as text.", "format number text");
    set("GetVar", "Variables", "Reads a graph variable.", "get variable");
    set("SetVar", "Variables", "Writes a graph variable.", "set variable assign");
    set("Reroute", "Utility", "Wire knot for data.", "reroute knot");
    set("ExecReroute", "Utility", "Wire knot for execution.", "reroute knot");
    set("Comment", "Utility", "A note on the canvas.", "comment note");
    set("CreateArray", "Variables", "Creates a named float array.", "array list");
    set("ArrayLength", "Variables", "Length of a named array.", "array size count");
    set("GetArray", "Variables", "Element of a named array.", "array get index");
    set("CallFunction", "Groups & Functions", "Calls a graph function.", "call function", true);
    set("MacroInstance", "Groups & Functions", "A node group (collapsed sub-graph).", "group macro", true);
    for (const char* t : {"SetPosition", "SetVelocity", "CreateObject", "If", "Branch", "Gate", "SetVariable", "GetVariable",
                          "SetBool", "GetBool", "SetString", "GetString", "SetVec3", "GetVec3", "Sequence", "DoOnce", "FlipFlop",
                          "Loop", "Delay", "Print", "ExecSetVariable", "PushArray", "SetArray", "ToBoolInt", "ToIntBool",
                          "ToFloatBool", "FunctionEntry", "FunctionResult", "MacroInputs", "MacroOutputs", "MacroExecTunnel",
                          "MacroDataTunnel"})
        set(t, "Legacy", "Kept for loading older graphs.", "", true);
}

} // namespace flow_gp

// Registers every gameplay node type (idempotent). Call before loading graphs.
inline void registerFlowGameplayNodes() {
    static bool done = false;
    if (done) return;
    done = true;
    flow_gp::registerEvents();
    flow_gp::registerScene();
    flow_gp::registerPhysicsInput();
    flow_gp::registerMath();
    flow_gp::registerVectorString();
    flow_gp::registerFlowControl();
    flow_gp::registerCoreMeta();
}

// ----------------------------------------------------------------------------
// Catalog: every palette node with its pins (the editor's "All Actions").
// ----------------------------------------------------------------------------
inline const FlowNodeMeta* flowNodeMeta(const std::string& type) {
    auto it = flowNodeMetaRegistry().find(type);
    return it == flowNodeMetaRegistry().end() ? nullptr : &it->second;
}

inline JsonValue flowCatalogJson(bool includeHidden = false) {
    registerFlowGameplayNodes();
    using flow_json_detail::pinToJson;
    std::vector<JsonValue> nodes;
    std::set<std::string> cats;
    for (const std::string& t : flowNodeTypeNames()) {
        const FlowNodeMeta* m = flowNodeMeta(t);
        if (!m || (m->hidden && !includeHidden)) continue;  // material nodes etc. belong to other graphs
        std::unique_ptr<FlowNode> n = createFlowNode(t);
        if (!n) continue;
        std::vector<JsonValue> ins, outs;
        for (const auto& p : n->inputs) ins.push_back(pinToJson(p, true));
        for (const auto& p : n->outputs) outs.push_back(pinToJson(p, true));
        const bool isEvent = n->handlesEvent("Ready") || m->category == "Events";
        cats.insert(m->category);
        nodes.push_back(JsonValue::makeObject({
            {"type", JsonValue::makeString(t)},
            {"label", JsonValue::makeString(n->label)},
            {"category", JsonValue::makeString(m->category)},
            {"description", JsonValue::makeString(m->description)},
            {"keywords", JsonValue::makeString(m->keywords)},
            {"exec", JsonValue::makeBool(n->isExecNode())},
            {"event", JsonValue::makeBool(isEvent)},
            {"hidden", JsonValue::makeBool(m->hidden)},
            {"inputs", JsonValue::makeArray(std::move(ins))},
            {"outputs", JsonValue::makeArray(std::move(outs))},
        }));
    }
    std::vector<JsonValue> catArr;
    for (const auto& c : cats) catArr.push_back(JsonValue::makeString(c));
    return JsonValue::makeObject({{"nodes", JsonValue::makeArray(std::move(nodes))}, {"categories", JsonValue::makeArray(std::move(catArr))}});
}

// ----------------------------------------------------------------------------
// Node groups
// ----------------------------------------------------------------------------
namespace flow_group_detail {
inline std::string uniquePin(std::set<std::string>& used, std::string base) {
    for (auto& c : base) if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == ' ')) c = '_';
    if (base.empty()) base = "pin";
    std::string n = base;
    for (int k = 2; !used.insert(n).second; ++k) n = base + " " + std::to_string(k);
    return n;
}
inline bool isEventLike(const FlowNode& n) {
    if (n.type == "Event") return true;
    const FlowNodeMeta* m = flowNodeMeta(n.type);
    return m && m->category == "Events" && n.type != "EmitEvent";
}
} // namespace flow_group_detail

// Moves the nodes `ids` (stable ids) of `scope` into a new macro `name` of
// `owner` and replaces them with one MacroInstance node. Every wire crossing
// the selection becomes a group pin. Returns the instance node's id, -1 on
// error (err says why; the graph is unchanged).
inline int flowCollapseToGroup(FlowGraph& owner, FlowGraph& scope, const std::vector<int>& ids, std::string name,
                               std::string& err) {
    using namespace flow_group_detail;
    std::set<int> sel;
    for (int id : ids) {
        int idx = scope.indexOfId(id);
        if (idx < 0) { err = "no node with id " + std::to_string(id); return -1; }
        const FlowNode* n = scope.node(idx);
        if (isEventLike(*n)) { err = "event nodes cannot go into a group ('" + n->label + "')"; return -1; }
        if (n->type == "MacroInputs" || n->type == "MacroOutputs" || n->type == "FunctionEntry" || n->type == "FunctionResult") {
            err = "group tunnels / function entry nodes cannot be grouped"; return -1;
        }
        sel.insert(idx);
    }
    if (sel.empty()) { err = "select the nodes to group"; return -1; }
    if (name.empty()) name = "Group";
    {
        std::string base = name;
        for (int k = 2; owner.findMacro(name); ++k) name = base + std::to_string(k);
    }
    // Boundary wires.
    struct InPin { int node, pin; PinType type; std::string name; std::vector<std::pair<int, int>> sources; };
    struct OutPin { int node, pin; PinType type; std::string name; std::vector<std::pair<int, int>> targets; };
    std::vector<InPin> ins;
    std::vector<OutPin> outs;
    std::vector<FlowWire> internal;
    std::set<std::string> usedIn, usedOut;
    for (const FlowWire& w : scope.wires()) {
        const bool s = sel.count(w.sourceNode) != 0, t = sel.count(w.targetNode) != 0;
        if (s && t) { internal.push_back(w); continue; }
        if (!s && !t) continue;
        if (w.sourceComp >= 0 || w.targetComp >= 0) { err = "split-pin wires cannot cross a group boundary (recombine the pin first)"; return -1; }
        if (t) {
            auto it = std::find_if(ins.begin(), ins.end(), [&](const InPin& p) { return p.node == w.targetNode && p.pin == w.targetPin; });
            if (it == ins.end()) {
                const FlowNode* tn = scope.node(w.targetNode);
                const FlowPin& tp = tn->inputs[w.targetPin];
                ins.push_back({w.targetNode, w.targetPin, tp.type, uniquePin(usedIn, tp.name), {}});
                it = ins.end() - 1;
            }
            it->sources.push_back({w.sourceNode, w.sourcePin});
        } else {
            auto it = std::find_if(outs.begin(), outs.end(), [&](const OutPin& p) { return p.node == w.sourceNode && p.pin == w.sourcePin; });
            if (it == outs.end()) {
                const FlowNode* sn = scope.node(w.sourceNode);
                const FlowPin& sp = sn->outputs[w.sourcePin];
                outs.push_back({w.sourceNode, w.sourcePin, sp.type, uniquePin(usedOut, sp.name), {}});
                it = outs.end() - 1;
            }
            it->targets.push_back({w.targetNode, w.targetPin});
        }
    }
    // Exec pins first (Blueprint layout), keep data after.
    std::stable_sort(ins.begin(), ins.end(), [](const InPin& a, const InPin& b) { return (a.type == PinType::Exec) > (b.type == PinType::Exec); });
    std::stable_sort(outs.begin(), outs.end(), [](const OutPin& a, const OutPin& b) { return (a.type == PinType::Exec) > (b.type == PinType::Exec); });
    std::vector<FlowPin> sigIn, sigOut;
    for (const auto& p : ins) { FlowPin q; q.name = p.name; q.type = p.type; sigIn.push_back(q); }
    for (const auto& p : outs) { FlowPin q; q.name = p.name; q.type = p.type; sigOut.push_back(q); }
    FlowMacro* m = owner.addMacro(name, sigIn, sigOut);
    if (!m) { err = "could not create group '" + name + "' (invalid name or pins)"; return -1; }
    m->category = "Groups";
    // Body: drop the pre-wired pass-through, copy the selection.
    while (!m->graph.wires().empty()) {
        const FlowWire w = m->graph.wires().front();
        m->graph.removeWire(w.sourceNode, w.sourcePin, w.targetNode, w.targetPin);
    }
    Vec2 mn{1e9f, 1e9f}, mx{-1e9f, -1e9f};
    std::vector<int> selIdx(sel.begin(), sel.end());
    for (int i : selIdx) {
        const Vec2 p = scope.node(i)->position;
        mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y);
        mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y);
    }
    const std::vector<int> added = m->graph.importNodes(scope.exportNodes(selIdx), Vec2{260.0f - mn.x, 40.0f - mn.y});
    if (added.size() != selIdx.size()) { owner.removeMacro(name); err = "could not copy the selection into the group"; return -1; }
    std::map<int, int> bodyIdx;  // scope index -> body index
    for (std::size_t k = 0; k < selIdx.size(); ++k) bodyIdx[selIdx[k]] = added[k];
    const int inNode = m->inputsNode(), outNode = m->outputsNode();
    if (FlowNode* t = m->graph.node(inNode)) t->position = Vec2{0.0f, 40.0f};
    if (FlowNode* t = m->graph.node(outNode)) t->position = Vec2{260.0f + (mx.x - mn.x) + 300.0f, 40.0f};
    for (std::size_t k = 0; k < ins.size(); ++k) m->graph.addWire(inNode, int(k), bodyIdx[ins[k].node], ins[k].pin);
    for (std::size_t k = 0; k < outs.size(); ++k) m->graph.addWire(bodyIdx[outs[k].node], outs[k].pin, outNode, int(k));
    // Parent: instance node, rewire, then remove the selection.
    std::vector<int> selIds;
    for (int i : selIdx) selIds.push_back(scope.node(i)->id);
    const int inst = owner.addMacroInstanceIn(scope, name, Vec2{(mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f});
    if (inst < 0) { owner.removeMacro(name); err = "could not place the group node"; return -1; }
    const int instId = scope.node(inst)->id;
    std::vector<std::tuple<int, int, int, int>> rewires;  // ids: src, srcPin, dst, dstPin
    for (std::size_t k = 0; k < ins.size(); ++k)
        for (const auto& s : ins[k].sources) rewires.emplace_back(scope.node(s.first)->id, s.second, instId, int(k));
    for (std::size_t k = 0; k < outs.size(); ++k)
        for (const auto& t : outs[k].targets) rewires.emplace_back(instId, int(k), scope.node(t.first)->id, t.second);
    std::sort(selIdx.rbegin(), selIdx.rend());
    for (int i : selIdx) scope.removeNode(i);
    for (const auto& [s, sp, t, tp] : rewires) scope.addWire(scope.indexOfId(s), sp, scope.indexOfId(t), tp);
    return instId;
}

// Replaces the group node `instanceId` of `scope` with the group's body
// (tunnels removed, boundary wires reconnected). The macro definition is
// removed when no other instance uses it. Returns the ids of the inserted
// nodes; empty + err on failure.
inline std::vector<int> flowExpandGroup(FlowGraph& owner, FlowGraph& scope, int instanceId, std::string& err) {
    std::vector<int> result;
    const int inst = scope.indexOfId(instanceId);
    const FlowNode* in = scope.node(inst);
    if (!in || in->type != "MacroInstance") { err = "node " + std::to_string(instanceId) + " is not a group"; return result; }
    const std::string name = flow_macro_detail::macroOf(*in);
    const FlowMacro* m = owner.findMacro(name);
    if (!m) { err = "group '" + name + "' is not defined in this graph"; return result; }
    const int tin = m->inputsNode(), tout = m->outputsNode();
    if (tin < 0 || tout < 0) { err = "group '" + name + "' has no Inputs/Outputs tunnels"; return result; }
    const Vec2 at = in->position;
    // Outer wires of the instance.
    std::vector<std::tuple<int, int, int>> outerInAll;
    std::vector<std::tuple<int, int, int>> outerOutAll;  // (k, dstId, dstPin)
    for (const FlowWire& w : scope.wires()) {
        if (w.targetNode == inst) outerInAll.emplace_back(w.targetPin, scope.node(w.sourceNode)->id, w.sourcePin);
        if (w.sourceNode == inst) outerOutAll.emplace_back(w.sourcePin, scope.node(w.targetNode)->id, w.targetPin);
    }
    // Copy the body (without tunnels).
    std::vector<int> bodyIdx;
    for (int i = 0; i < m->graph.nodeCount(); ++i) if (i != tin && i != tout) bodyIdx.push_back(i);
    std::set<int> inBody(bodyIdx.begin(), bodyIdx.end());
    Vec2 mn{1e9f, 1e9f};
    for (int i : bodyIdx) { mn.x = std::min(mn.x, m->graph.node(i)->position.x); mn.y = std::min(mn.y, m->graph.node(i)->position.y); }
    if (bodyIdx.empty()) mn = Vec2{0, 0};
    std::vector<std::tuple<int, int, int, int>> tunnelIn, tunnelOut;  // body wires touching tunnels
    for (const FlowWire& w : m->graph.wires()) {
        if (w.sourceNode == tin && inBody.count(w.targetNode)) tunnelIn.emplace_back(w.sourcePin, w.targetNode, w.targetPin, 0);
        if (w.targetNode == tout && inBody.count(w.sourceNode)) tunnelOut.emplace_back(w.targetPin, w.sourceNode, w.sourcePin, 0);
    }
    const std::vector<int> added = bodyIdx.empty() ? std::vector<int>{} : scope.importNodes(m->graph.exportNodes(bodyIdx), Vec2{at.x - mn.x, at.y - mn.y});
    if (added.size() != bodyIdx.size()) { err = "could not copy the group body"; return result; }
    std::map<int, int> newId;  // body index -> new node id
    for (std::size_t k = 0; k < bodyIdx.size(); ++k) newId[bodyIdx[k]] = scope.node(added[k])->id;
    std::vector<std::tuple<int, int, int, int>> rewires;
    for (const auto& [k, bodyNode, bodyPin, unused] : tunnelIn) {
        (void)unused;
        for (const auto& [pk, srcId, srcPin] : outerInAll) if (pk == k) rewires.emplace_back(srcId, srcPin, newId[bodyNode], bodyPin);
    }
    for (const auto& [k, bodyNode, bodyPin, unused] : tunnelOut) {
        (void)unused;
        for (const auto& [pk, dstId, dstPin] : outerOutAll) if (pk == k) rewires.emplace_back(newId[bodyNode], bodyPin, dstId, dstPin);
    }
    scope.removeNode(inst);
    for (const auto& [s, sp, t, tp] : rewires) scope.addWire(scope.indexOfId(s), sp, scope.indexOfId(t), tp);
    if (owner.macroInstanceCount(name) == 0) owner.removeMacro(name, false);
    for (std::size_t k = 0; k < bodyIdx.size(); ++k) result.push_back(newId[bodyIdx[k]]);
    return result;
}

} // namespace fm
