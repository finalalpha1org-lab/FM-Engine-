// ============================================================================
// FM Engine — FM Flow: Visual Node Graph System (Step 22)
// ----------------------------------------------------------------------------
// A Blueprints-like visual node graph for gameplay logic. Nodes represent
// operations; pins (inputs/outputs) carry data; wires connect output pins to
// input pins. The graph is executed by a topological sort: each node runs once
// per execution, and output values are propagated through wires.
//
//   Pin       — a named input or output on a node. Has a type (float, vec3,
//               bool, string) and a value.
//   Node      — a typed operation with input/output pins and an execute()
//               that reads input values, computes, and writes output values.
//   Graph     — a collection of nodes + wires. Serialized to JSON (reuses the
//               SceneFormat/Json pattern). Executed via topological sort.
//   Executor  — runs the graph: topological sort, cycle detection, node
//               execution, wire value propagation.
//
// Ownership rules (no leaks):
//   * Graph owns all nodes via unique_ptr.
//   * Node owns its pins (value members, not pointers).
//   * Wire endpoints store node index + pin index (not raw pointers).
//   * The executor is stateless — it borrows the graph.
//
// The visual editor (Step 23) renders this data model; for now, the runtime
// + data model are complete and testable headless.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/Material.h"
#include "../../shared/Json.h"
#include "Native.h"

#include <algorithm>   // std::remove_if (was relied on transitively)
#include <cstdio>      // std::printf
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <random>
#include <sstream>

namespace fm {

// ============================================================================
// Pin types
// ============================================================================
// Exec = execution (sequence) pin, the white wire in Blueprints / the
// "sequence port" in Godot VisualScript. Exec wires decide WHICH nodes run
// and in what order; data wires carry values. Appended last so existing
// enum values are unchanged.
//
// Any = wildcard data pin (LiteGraph "*", Orchestrator Variant pins,
// node-blueprint NodeParamType.Any): accepts any data type; the type of the
// value it currently carries is tracked in FlowPin::valueType.
enum class PinType { Float, Int, Vec2, Vec3, Vec4, Bool, String, None, Exec, Any };

inline const char* pinTypeName(PinType t) {
    switch (t) {
    case PinType::Float:  return "float";
    case PinType::Int:    return "int";
    case PinType::Vec2:   return "vec2";
    case PinType::Vec3:   return "vec3";
    case PinType::Vec4:   return "vec4";
    case PinType::Bool:   return "bool";
    case PinType::String: return "string";
    case PinType::None:   return "none";
    case PinType::Exec:   return "exec";
    case PinType::Any:    return "any";
    }
    return "none";
}

// ============================================================================
// Pin — a single input or output on a node
// ============================================================================
struct FlowPin {
    std::string name;
    PinType type = PinType::None;

    // Runtime value (only meaningful for outputs after execution, or for
    // inputs that are unconnected — which hold a default).
    float floatValue = 0.0f;
    int intValue = 0;
    Vec2 vec2Value{0, 0};
    Vec3 vec3Value{0, 0, 0};
    Vec4 vec4Value{0, 0, 0, 1};
    bool boolValue = false;
    std::string stringValue;

    // For PinType::Any pins: the concrete type of the value currently held
    // (set when a value is copied in over a wire). None = no value yet.
    PinType valueType = PinType::None;

    // Split struct pin (Unreal "Split Struct Pin", Orchestrator
    // OScriptNodePin::split): a Vec2/Vec3/Vec4 pin shown as one float
    // sub-pin per component. Wires then attach to components
    // (FlowWire::sourceComp / targetComp); the unwired components of a split
    // input keep this pin's own value as their default, so recombining
    // folds the sub-pin defaults straight back into the vector.
    bool split = false;
    // Orphaned pin (Unreal bOrphanedPin, Orchestrator ORPHANED flag): created
    // by FlowGraph::reconstructNode() when a wire could not be moved to the
    // node's new pin layout. Keeps the wire visible for the user to fix
    // instead of silently dropping it; ignored by execution.
    bool orphaned = false;

    bool hasValue() const { return type != PinType::None; }
    // The concrete type of the held value (resolves Any).
    PinType effectiveType() const { return type == PinType::Any ? valueType : type; }
};

inline PinType pinTypeFromName(const std::string& ts) {
    if (ts == "float") return PinType::Float;
    if (ts == "int") return PinType::Int;
    if (ts == "vec2") return PinType::Vec2;
    if (ts == "vec3") return PinType::Vec3;
    if (ts == "vec4") return PinType::Vec4;
    if (ts == "bool") return PinType::Bool;
    if (ts == "string") return PinType::String;
    if (ts == "exec") return PinType::Exec;
    if (ts == "any") return PinType::Any;
    return PinType::None;
}

// Human-readable value of a pin (debugger variable view / inspector).
inline std::string flowPinToString(const FlowPin& pin) {
    auto num = [](float v) {
        std::ostringstream os;
        os << v;
        return os.str();
    };
    switch (pin.effectiveType()) {
    case PinType::Float:  return num(pin.floatValue);
    case PinType::Int:    return std::to_string(pin.intValue);
    case PinType::Bool:   return pin.boolValue ? "true" : "false";
    case PinType::String: return pin.stringValue;
    case PinType::Vec2:   return "(" + num(pin.vec2Value.x) + ", " + num(pin.vec2Value.y) + ")";
    case PinType::Vec3:
        return "(" + num(pin.vec3Value.x) + ", " + num(pin.vec3Value.y) + ", " + num(pin.vec3Value.z) + ")";
    case PinType::Vec4:
        return "(" + num(pin.vec4Value.x) + ", " + num(pin.vec4Value.y) + ", " + num(pin.vec4Value.z) +
               ", " + num(pin.vec4Value.w) + ")";
    case PinType::Exec:   return "(exec)";
    default:              return "(none)";
    }
}

// ---- Struct components (Orchestrator VariantStructSchema) -----------------
// Number of float components of a composite pin type; 0 = not splittable.
inline int pinComponentCount(PinType t) {
    switch (t) {
    case PinType::Vec2: return 2;
    case PinType::Vec3: return 3;
    case PinType::Vec4: return 4;
    default:            return 0;
    }
}
inline bool pinTypeIsComposite(PinType t) { return pinComponentCount(t) > 0; }
// Component names in constructor order (get_component_names).
inline const char* pinComponentName(PinType t, int c) {
    static const char* const kXyzw[] = {"x", "y", "z", "w"};
    return (c >= 0 && c < pinComponentCount(t)) ? kXyzw[c] : "";
}
// Component index by name ("x".."w", also "r".."a"); -1 if not found.
inline int pinComponentIndex(PinType t, const std::string& name) {
    static const char* const kXyzw[] = {"x", "y", "z", "w"};
    static const char* const kRgba[] = {"r", "g", "b", "a"};
    for (int c = 0; c < pinComponentCount(t); ++c)
        if (name == kXyzw[c] || name == kRgba[c]) return c;
    return -1;
}
inline float getPinComponent(const FlowPin& p, int c) {
    switch (p.effectiveType()) {
    case PinType::Vec2: return c == 0 ? p.vec2Value.x : c == 1 ? p.vec2Value.y : 0.0f;
    case PinType::Vec3: return c == 0 ? p.vec3Value.x : c == 1 ? p.vec3Value.y : c == 2 ? p.vec3Value.z : 0.0f;
    case PinType::Vec4:
        return c == 0 ? p.vec4Value.x : c == 1 ? p.vec4Value.y : c == 2 ? p.vec4Value.z : c == 3 ? p.vec4Value.w : 0.0f;
    default: return 0.0f;
    }
}
inline void setPinComponent(FlowPin& p, int c, float v) {
    switch (p.effectiveType()) {
    case PinType::Vec2: if (c == 0) p.vec2Value.x = v; else if (c == 1) p.vec2Value.y = v; break;
    case PinType::Vec3:
        if (c == 0) p.vec3Value.x = v; else if (c == 1) p.vec3Value.y = v; else if (c == 2) p.vec3Value.z = v;
        break;
    case PinType::Vec4:
        if (c == 0) p.vec4Value.x = v; else if (c == 1) p.vec4Value.y = v;
        else if (c == 2) p.vec4Value.z = v; else if (c == 3) p.vec4Value.w = v;
        break;
    default: break;
    }
}
// Copies a pin's value into another pin, converting where it is lossless
// enough to be useful: same type -> verbatim, Int <-> Float, VecN -> VecM
// (overlapping components). Returns false (target untouched) otherwise.
// Used when node reconstruction carries a default across a type change.
inline bool convertPinValue(const FlowPin& from, FlowPin& to) {
    const PinType a = from.effectiveType(), b = to.type == PinType::Any ? a : to.type;
    if (a == PinType::None || b == PinType::None || a == PinType::Exec || b == PinType::Exec) return false;
    if (to.type == PinType::Any) to.valueType = a;
    if (a == b) {
        to.floatValue = from.floatValue; to.intValue = from.intValue;
        to.vec2Value = from.vec2Value;   to.vec3Value = from.vec3Value;
        to.vec4Value = from.vec4Value;   to.boolValue = from.boolValue;
        to.stringValue = from.stringValue;
        return true;
    }
    if (a == PinType::Int && b == PinType::Float) { to.floatValue = static_cast<float>(from.intValue); return true; }
    if (a == PinType::Float && b == PinType::Int) { to.intValue = static_cast<int>(from.floatValue); return true; }
    if (pinTypeIsComposite(a) && pinTypeIsComposite(b)) {
        const int n = std::min(pinComponentCount(a), pinComponentCount(b));
        for (int c = 0; c < n; ++c) setPinComponent(to, c, getPinComponent(from, c));
        return true;
    }
    return false;
}

class FlowGraph;
// Engine services for gameplay nodes (scripting/FlowGameplay.h): the editor /
// game runtime implements it; FlowContext::host may be null (pure graphs).
struct FlowHost;

// ============================================================================
// Node — a typed operation
// ============================================================================
class FlowNode {
public:
    std::string type;        // "Create Object", "Set Position", "Play Sound"...
    std::string label;       // display name

    // Node-specific parameters (serialized with the node). Material nodes
    // store their seed/octaves/texture/etc. here; the visual editor edits
    // these. Built-in Flow nodes leave this empty.
    JsonValue params;

    std::vector<FlowPin> inputs;
    std::vector<FlowPin> outputs;

    // ---- Editor / debugger state (serialized) -------------------------
    // Stable id, assigned by FlowGraph::addNode and kept across save/load
    // and node removal (indices shift, ids do not). LiteGraph node.id,
    // Orchestrator OScriptNode::get_id, node-blueprint Node.uid.
    int id = -1;
    Vec2 position{0, 0};   // graph-space position (LiteGraph pos)
    Vec2 size{0, 0};       // 0 = let the editor compute it
    // LiteGraph node modes: Always runs; Disabled ("Never"/muted) is
    // skipped — an exec chain stops there, data outputs keep their last
    // values; Bypass passes each data output the first compatible input
    // and an exec node simply continues out of its first exec output.
    enum class Mode { Always, Disabled, Bypass };
    Mode mode = Mode::Always;
    // Orchestrator BreakpointFlags / node-blueprint node.breakpoint.
    enum class Breakpoint { None, Enabled, Disabled };
    Breakpoint breakpoint = Breakpoint::None;

    // ---- Connection hooks (LiteGraph onConnectInput / onConnectOutput,
    // Orchestrator on_pin_connected / on_pin_disconnected) -------------
    // Return false to veto a wire into input `pin` from `source`.
    virtual bool canConnectInput(int /*pin*/, const FlowPin& /*source*/) const { return true; }
    // Return false to veto a wire from output `pin` to `target`.
    virtual bool canConnectOutput(int /*pin*/, const FlowPin& /*target*/) const { return true; }
    virtual void onPinConnected(int /*pin*/, bool /*isInput*/) {}
    virtual void onPinDisconnected(int /*pin*/, bool /*isInput*/) {}

    // Execute: read input values, compute, write output values.
    // The context provides access to the GameScene (for engine operations).
    virtual void execute(class FlowContext& ctx) = 0;
    virtual ~FlowNode() = default;

    // ---- Execution-flow protocol (ported from Godot VisualScript's
    // VisualScriptNodeInstance::step / StartMode / STEP_* flags) ----------
    // kResumeYield: re-stepped after a latent wait (VisualScript
    // START_MODE_RESUME_YIELD).
    enum StartMode { kBeginSequence, kContinueSequence, kResumeYield };
    static constexpr int kStepShift = 1 << 24;
    static constexpr int kStepMask = kStepShift - 1;
    // Come back to this node (kContinueSequence) once the branch taken
    // from the returned output finishes. Used by loops / sequence / branch.
    static constexpr int kStepPushStack = kStepShift;
    // Return to the previous node on the flow stack.
    static constexpr int kStepGoBack = kStepShift << 1;
    // Stop the whole event (like VisualScript's STEP_EXIT_FUNCTION_BIT).
    static constexpr int kStepExit = kStepShift << 3;
    // Latent action (VisualScript STEP_YIELD_BIT): the node set
    // ctx.yieldSeconds; this exec branch ends now and the node is stepped
    // again with kResumeYield once FlowExecutor::tick() has advanced that
    // much time. Blueprint semantics: the rest of the event (e.g. the next
    // Sequence output) carries on immediately.
    static constexpr int kStepYield = kStepShift << 4;
    // Output index meaning "fire nothing" (e.g. a closed DoOnce).
    static constexpr int kNoOutput = kStepMask;

    // Runs one step of an exec node and returns the index of the exec
    // OUTPUT to follow (counting only Exec-typed outputs), optionally OR'ed
    // with kStep* flags. Default: execute() and fire the first exec output.
    // Pure (data-only) nodes never get step() called; they are evaluated
    // lazily when an exec node needs their outputs.
    virtual int step(class FlowContext& ctx, StartMode /*mode*/) {
        execute(ctx);
        return 0;
    }
    // Clears per-instance state (loop counters, DoOnce flags...).
    virtual void resetState() {}
    // Event entry points: true if FlowExecutor::fireEvent(name) should start
    // an exec chain at this node (EventNode matches its "name" pin; the
    // gameplay events in FlowGameplay.h match "Ready", "Process",
    // "KeyPressed:<key>"...). Orchestrator OScriptNodeEvent.
    virtual bool handlesEvent(const std::string& /*name*/) const { return false; }

    // A node with any exec pin takes part in execution flow.
    // Orphaned pins (left behind by reconstruction) never count.
    bool isExecNode() const {
        for (const auto& p : inputs) if (p.type == PinType::Exec && !p.orphaned) return true;
        for (const auto& p : outputs) if (p.type == PinType::Exec && !p.orphaned) return true;
        return false;
    }
    int execOutputCount() const {
        int n = 0;
        for (const auto& p : outputs) if (p.type == PinType::Exec && !p.orphaned) ++n;
        return n;
    }
    // Raw output-pin index of the k-th exec output, or -1.
    int execOutputPin(int k) const {
        for (int i = 0; i < static_cast<int>(outputs.size()); ++i)
            if (outputs[i].type == PinType::Exec && !outputs[i].orphaned && k-- == 0) return i;
        return -1;
    }

    // ---- Reconstruction (Orchestrator allocate_default_pins /
    // reallocate_pins_during_reconstruction / post_reconstruct_node,
    // Unreal UEdGraphNode::ReconstructNode) ------------------------------
    // Fills the pin layout this node SHOULD have now (e.g. a function call
    // node after the function's signature changed). `library` is the graph
    // that owns function definitions. Return false when the node has no
    // computed layout; FlowGraph::reconstructNode then falls back to the
    // pins a freshly created node of the same type has.
    virtual bool allocatePins(const FlowGraph& /*library*/, std::vector<FlowPin>& /*ins*/,
                              std::vector<FlowPin>& /*outs*/) const {
        return false;
    }
    // Wire matching by pin position instead of by name
    // (rewire_old_pins_by_position).
    virtual bool rewirePinsByPosition() const { return false; }
    // Called after the node's pins were rebuilt and its wires moved.
    virtual void onReconstructed() {}

    // Convenience: get input pin by name.
    FlowPin* getInput(const std::string& name) {
        for (auto& p : inputs) if (p.name == name) return &p;
        return nullptr;
    }
    FlowPin* getOutput(const std::string& name) {
        for (auto& p : outputs) if (p.name == name) return &p;
        return nullptr;
    }
    const FlowPin* getInput(const std::string& name) const {
        for (const auto& p : inputs) if (p.name == name) return &p;
        return nullptr;
    }
    const FlowPin* getOutput(const std::string& name) const {
        for (const auto& p : outputs) if (p.name == name) return &p;
        return nullptr;
    }
};

// ============================================================================
// Wire — connects an output pin to an input pin
// ============================================================================
struct FlowWire {
    int sourceNode = -1;
    int sourcePin = -1;     // index in source node's outputs
    int targetNode = -1;
    int targetPin = -1;      // index in target node's inputs
    // Component of a split struct pin the wire attaches to (0=x .. 3=w);
    // -1 = the whole pin. A component end carries a Float.
    int sourceComp = -1;
    int targetComp = -1;
};

// ============================================================================
// Graph — collection of nodes + wires
// ============================================================================

// A declared graph variable (Orchestrator OScriptVariable, node-blueprint
// NodeVariable): name + type + default value, serialized with the graph and
// loaded into the blackboard by FlowGraph::applyVariableDefaults().
struct FlowBlackboard;
struct FlowFunction;
struct FlowMacro;
class FlowLibrary;

// Options / result of FlowGraph::reconstructNode (namespace scope so they
// can be default arguments inside FlowGraph).
struct FlowReconstructOptions {
    // Match old pins to new pins by position instead of by name.
    bool byPosition = false;
    // Wires that no longer fit go to orphaned pins (true) or are
    // dropped (false).
    bool keepOrphans = true;
    // Carry input default values across (converted when the type
    // changed, see convertPinValue).
    bool keepDefaults = true;
};
struct FlowReconstructReport {
    bool ok = false;
    int kept = 0;          // wires moved to a matching new pin
    int orphaned = 0;      // wires moved to orphaned pins
    int dropped = 0;       // wires removed
    int healed = 0;        // wires moved off an orphaned pin back to a real one
    int splitRestored = 0; // split pins re-split on the new layout
    std::vector<std::string> messages;
};

struct FlowVariable {
    FlowPin value;            // value.name = variable name, value.type = type
    std::string description;
};

class FlowGraph {
public:
    // Add a node, returns its index.
    int addNode(std::unique_ptr<FlowNode> node) {
        if (!node) return -1;
        int idx = static_cast<int>(nodes_.size());
        if (node->id <= 0 || indexOfId(node->id) >= 0) node->id = nextId_++;
        else if (node->id >= nextId_) nextId_ = node->id + 1;
        nodes_.push_back(std::move(node));
        ++revision_;
        return idx;
    }

    // ---- Stable ids -----------------------------------------------------
    int indexOfId(int id) const {
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i)
            if (nodes_[i]->id == id) return i;
        return -1;
    }
    FlowNode* findNodeById(int id) { return node(indexOfId(id)); }

    // Incremented on every structural change (nodes, wires, pins). Editors
    // use it as a dirty flag; the executor uses it to cancel latent/paused
    // runs whose node indices may no longer be valid.
    unsigned revision() const { return revision_; }

    // Add a wire between two pins.
    void addWire(int sourceNode, int sourcePin, int targetNode, int targetPin) {
        link(sourceNode, sourcePin, -1, targetNode, targetPin, -1);
    }
    // Wire to/from a COMPONENT of a split struct pin (comp -1 = whole pin).
    // E.g. a float output into the "y" sub-pin of a split Vec3 input:
    //   addComponentWire(src, 0, -1, dst, 1, 1).
    // Returns false (graph unchanged) if the wire is not allowed.
    bool addComponentWire(int sourceNode, int sourcePin, int sourceComp,
                          int targetNode, int targetPin, int targetComp) {
        return link(sourceNode, sourcePin, sourceComp, targetNode, targetPin, targetComp);
    }
    // Why a wire would be refused ("" = allowed). Editors show this as the
    // drag tooltip (Orchestrator can_accept / Unreal CanCreateConnection).
    std::string canLink(int sourceNode, int sourcePin, int sourceComp,
                        int targetNode, int targetPin, int targetComp) const {
        if (sourceNode < 0 || sourceNode >= static_cast<int>(nodes_.size())) return "invalid source node";
        if (targetNode < 0 || targetNode >= static_cast<int>(nodes_.size())) return "invalid target node";
        const FlowNode& src = *nodes_[sourceNode];
        const FlowNode& tgt = *nodes_[targetNode];
        if (sourcePin < 0 || sourcePin >= static_cast<int>(src.outputs.size())) return "invalid source pin";
        if (targetPin < 0 || targetPin >= static_cast<int>(tgt.inputs.size())) return "invalid target pin";
        // A node cannot feed itself.
        if (sourceNode == targetNode) return "a node cannot connect to itself";
        const FlowPin& so = src.outputs[sourcePin];
        const FlowPin& ti = tgt.inputs[targetPin];
        if (so.orphaned || ti.orphaned) return "orphaned pins cannot take new wires";
        // Split pins: wires go to the sub-pins, never to the split pin itself
        // (Orchestrator refuses linking a split pin), and only split pins
        // have sub-pins.
        if (sourceComp >= 0 ? (!so.split || sourceComp >= pinComponentCount(so.type)) : so.split)
            return so.split ? "pin is split; connect one of its components" : "pin is not split";
        if (targetComp >= 0 ? (!ti.split || targetComp >= pinComponentCount(ti.type)) : ti.split)
            return ti.split ? "pin is split; connect one of its components" : "pin is not split";
        // Type check: types must match, except int <-> float, which is
        // converted on the wire (Blueprints auto-inserts this conversion;
        // VisualScript converts through Variant). A component is a Float.
        const PinType st = sourceComp >= 0 ? PinType::Float : so.type;
        const PinType tt = targetComp >= 0 ? PinType::Float : ti.type;
        if (!pinTypesCompatible(st, tt))
            return std::string("incompatible pin types ") + pinTypeName(st) + " -> " + pinTypeName(tt);
        if (!tgt.canConnectInput(targetPin, so) || !src.canConnectOutput(sourcePin, ti))
            return "connection vetoed by node";
        return "";
    }

    static bool pinTypesCompatible(PinType a, PinType b) {
        if (a == b) return true;  // (None==None kept for placeholder nodes)
        if (a == PinType::None || b == PinType::None) return false;
        // Wildcard: any DATA type (never exec).
        if (a == PinType::Any || b == PinType::Any)
            return a != PinType::Exec && b != PinType::Exec;
        return (a == PinType::Int && b == PinType::Float) ||
               (a == PinType::Float && b == PinType::Int);
    }

    // Removes one specific (whole-pin) wire. Returns true if it existed.
    bool removeWire(int sourceNode, int sourcePin, int targetNode, int targetPin) {
        return removeComponentWire(sourceNode, sourcePin, -1, targetNode, targetPin, -1);
    }
    bool removeComponentWire(int sourceNode, int sourcePin, int sourceComp,
                             int targetNode, int targetPin, int targetComp) {
        std::size_t before = wires_.size();
        removeWiresIf([&](const FlowWire& w) {
            return w.sourceNode == sourceNode && w.sourcePin == sourcePin &&
                   w.targetNode == targetNode && w.targetPin == targetPin &&
                   w.sourceComp == sourceComp && w.targetComp == targetComp;
        });
        return wires_.size() != before;
    }

    // ---- Split / recombine struct pins (Orchestrator split_pin /
    // recombine_pin, Unreal SplitStructPin / RecombineStructPin) ----------
    // A Vec2/Vec3/Vec4 data pin with no wires can be split into float
    // sub-pins. A split pin can be recombined once no sub-pin is wired.
    bool canSplitPin(int index, int pin, bool input) const {
        const FlowPin* p = pinAt(index, pin, input);
        if (!p || p->split || p->orphaned || !pinTypeIsComposite(p->type)) return false;
        return input ? !isInputConnected(index, pin) : !isOutputConnected(index, pin);
    }
    bool splitPin(int index, int pin, bool input) {
        if (!canSplitPin(index, pin, input)) return false;
        (input ? nodes_[index]->inputs : nodes_[index]->outputs)[pin].split = true;
        ++revision_;
        return true;
    }
    bool canRecombinePin(int index, int pin, bool input) const {
        const FlowPin* p = pinAt(index, pin, input);
        if (!p || !p->split) return false;
        return input ? !isInputConnected(index, pin) : !isOutputConnected(index, pin);
    }
    bool recombinePin(int index, int pin, bool input) {
        if (!canRecombinePin(index, pin, input)) return false;
        (input ? nodes_[index]->inputs : nodes_[index]->outputs)[pin].split = false;
        ++revision_;
        return true;
    }
    // Sub-pin default of a split input (unwired component value).
    bool setComponentDefault(int index, int pin, int comp, float v) {
        FlowNode* n = node(index);
        if (!n || pin < 0 || pin >= static_cast<int>(n->inputs.size())) return false;
        FlowPin& p = n->inputs[pin];
        if (!p.split || comp < 0 || comp >= pinComponentCount(p.type)) return false;
        setPinComponent(p, comp, v);
        ++revision_;
        return true;
    }
    // Default value of an unwired, non-exec input (the inline editor's
    // value). Copies only the value fields from `value` (converted like a
    // wire would: int <-> float, vecN -> vecM); name/type/split flags stay.
    bool setInputDefault(int index, int pin, const FlowPin& value) {
        FlowNode* n = node(index);
        if (!n || pin < 0 || pin >= static_cast<int>(n->inputs.size())) return false;
        FlowPin& p = n->inputs[pin];
        if (p.type == PinType::Exec || p.type == PinType::None || p.orphaned) return false;
        if (!convertPinValue(value, p)) return false;
        ++revision_;
        return true;
    }

    // One visible pin row (Orchestrator get_slot_pins): a whole pin, or one
    // component of a split pin. Editors lay out and hit-test these;
    // `name` is "position.x" for sub-pins (Orchestrator's dotted path).
    struct PinSlot {
        int pin = -1;
        int comp = -1;
        PinType type = PinType::None;
        std::string name;
    };
    std::vector<PinSlot> pinSlots(int index, bool input) const {
        std::vector<PinSlot> r;
        const FlowNode* n = node(index);
        if (!n) return r;
        const auto& pins = input ? n->inputs : n->outputs;
        for (int i = 0; i < static_cast<int>(pins.size()); ++i) {
            const FlowPin& p = pins[i];
            if (!p.split) { r.push_back({i, -1, p.type, p.name}); continue; }
            for (int c = 0; c < pinComponentCount(p.type); ++c)
                r.push_back({i, c, PinType::Float, p.name + "." + pinComponentName(p.type, c)});
        }
        return r;
    }
    // Slot row of (pin, comp), or -1.
    int slotIndex(int index, int pin, int comp, bool input) const {
        const auto slots = pinSlots(index, input);
        for (int i = 0; i < static_cast<int>(slots.size()); ++i)
            if (slots[i].pin == pin && slots[i].comp == comp) return i;
        return -1;
    }

    // ---- Node reconstruction (Orchestrator reconstruct_node, Unreal
    // ReconstructNode): rebuild a node's pins WITHOUT losing its wires. ---
    using ReconstructOptions = FlowReconstructOptions;
    using ReconstructReport = FlowReconstructReport;
    // Replaces node `index`'s pins with `newInputs`/`newOutputs`.
    ReconstructReport reconstructNode(int index, std::vector<FlowPin> newInputs,
                                      std::vector<FlowPin> newOutputs,
                                      const ReconstructOptions& opt = ReconstructOptions{});
    // Rebuilds from the node's own layout: FlowNode::allocatePins (resolved
    // against `library`, default this graph), else its current live pins
    // (revalidates wires, heals orphans that fit again).
    ReconstructReport reconstructNode(int index, const FlowGraph* library = nullptr,
                                      const ReconstructOptions& opt = ReconstructOptions{});
    // Changes one pin's type and reconstructs: wires that are still type
    // compatible stay, the rest become orphans.
    ReconstructReport setPinType(int index, int pin, bool input, PinType type,
                                 const ReconstructOptions& opt = ReconstructOptions{});
    // Unreal "Refresh Node" / placeholder upgrade: replaces the node object
    // with a fresh createFlowNode(type) instance (id, label, position,
    // mode, breakpoint and params kept) and rewires it. Brings a
    // placeholder of an unknown type back to life once its type is
    // registered. Fails (graph unchanged) if the type is unknown.
    ReconstructReport refreshNode(int index, const ReconstructOptions& opt = ReconstructOptions{});
    // Refreshes every placeholder node whose type can be created now.
    int upgradePlaceholderNodes();
    // Removes orphaned pins that no longer have wires (after the user
    // fixed them). Returns the number removed.
    int pruneOrphanedPins(int index);
    // (node index, pin index, isInput) of every orphaned pin — compile
    // errors in the editor.
    struct PinRef { int node = -1; int pin = -1; bool input = true; };
    std::vector<PinRef> orphanedPins() const {
        std::vector<PinRef> r;
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
            for (int p = 0; p < static_cast<int>(nodes_[i]->inputs.size()); ++p)
                if (nodes_[i]->inputs[p].orphaned) r.push_back({i, p, true});
            for (int p = 0; p < static_cast<int>(nodes_[i]->outputs.size()); ++p)
                if (nodes_[i]->outputs[p].orphaned) r.push_back({i, p, false});
        }
        return r;
    }

    // ---- Pin-edit snapshots (editor undo/redo) ---------------------------
    // Split / recombine, break links, reset defaults and orphan removal only
    // change ONE node's pin arrays and the wire list, so an undoable pin
    // edit stores exactly that (Orchestrator records the same data through
    // its UndoRedo do/undo_method pairs). restoreNodeEdit() refuses a
    // snapshot whose node moved or was replaced (id check). Restoring does
    // not fire onPinConnected/onPinDisconnected: it puts back a state that
    // already existed rather than making a new connection.
    struct NodeEditState {
        int index = -1;
        int id = 0;
        std::vector<FlowPin> inputs, outputs;
        std::vector<FlowWire> wires;
    };
    NodeEditState captureNodeEdit(int index) const {
        NodeEditState s;
        const FlowNode* n = node(index);
        if (!n) return s;
        s.index = index; s.id = n->id;
        s.inputs = n->inputs; s.outputs = n->outputs;
        s.wires = wires_;
        return s;
    }
    bool restoreNodeEdit(const NodeEditState& s) {
        FlowNode* n = node(s.index);
        if (!n || n->id != s.id) return false;
        const int count = static_cast<int>(nodes_.size());
        for (const FlowWire& w : s.wires)
            if (w.sourceNode < 0 || w.sourceNode >= count || w.targetNode < 0 || w.targetNode >= count) return false;
        n->inputs = s.inputs; n->outputs = s.outputs;
        wires_ = s.wires;
        ++revision_;
        return true;
    }
    bool isReconstructing() const { return reconstructing_; }

    // ---- Function graphs (Orchestrator OScriptFunction + FunctionEntry /
    // FunctionResult / CallScriptFunction; Unreal Blueprint functions).
    // Implemented in scripting/FlowFunctions.h. ---------------------------
    // Creates a function with its body graph (an Entry node wired to a
    // Result node). Returns nullptr if the name is empty or taken.
    FlowFunction* addFunction(const std::string& name, const std::vector<FlowPin>& params = {},
                              const std::vector<FlowPin>& returns = {}, bool pure = false);
    FlowFunction* findFunction(const std::string& name);
    const FlowFunction* findFunction(const std::string& name) const;
    std::shared_ptr<FlowFunction> functionPtr(const std::string& name) const;
    const std::vector<std::shared_ptr<FlowFunction>>& functions() const { return functions_; }
    std::vector<std::string> functionNames() const;
    // Removes a function. Call nodes referencing it are removed too
    // (Orchestrator graph.cpp _remove_orphan_function_references) unless
    // `removeCallNodes` is false, in which case they stay and report an
    // error when run.
    bool removeFunction(const std::string& name, bool removeCallNodes = true);
    // Renames a function and every Entry/Result/Call node referencing it.
    bool renameFunction(const std::string& from, const std::string& to);
    // Changes a function's signature and reconstructs its Entry/Result
    // nodes and every call node (in this graph and in all function bodies)
    // — wires survive by pin name. Returns the summed report.
    ReconstructReport setFunctionSignature(const std::string& name, const std::vector<FlowPin>& params,
                                           const std::vector<FlowPin>& returns);
    ReconstructReport setFunctionPure(const std::string& name, bool pure);
    // Adds a call node for `name` to this graph. Returns its index or -1.
    // `name` may be a function of this graph or of an attached library;
    // `library` forces the library ("" = this graph first, then libraries
    // in attach order).
    int addFunctionCall(const std::string& name, Vec2 position = Vec2{0, 0}, const std::string& library = "");
    // Same, but adds the node to `body` (a function or macro body of this
    // graph, or of this library) while resolving `name` in THIS graph's
    // scope. Body graphs do not know their owner, so editors add calls
    // through the owner.
    int addFunctionCallIn(FlowGraph& body, const std::string& name, Vec2 position = Vec2{0, 0},
                          const std::string& library = "");
    // Problems that would stop the graph's functions from running: missing
    // or duplicate entries, unknown functions, latent nodes inside a
    // function body, orphaned pins. Empty = OK.
    std::vector<std::string> validateFunctions() const;
    // Number of call nodes referencing `name` (this graph + bodies).
    int functionCallCount(const std::string& name) const;

    // ---- Macros (Unreal Blueprint macros / macro libraries, node-blueprint
    // sub-graphs). Implemented in scripting/FlowMacros.h. -----------------
    // A macro is a graph with an Inputs and an Outputs tunnel node and any
    // number of exec and data pins on each. Unlike a function it is
    // INLINED: compile() / expandMacros() replace every MacroInstance with
    // a private copy of the body, so macros may contain latent nodes
    // (Delay) and per-instance state (DoOnce, Gate, loop counters).
    FlowMacro* addMacro(const std::string& name, const std::vector<FlowPin>& inputs = {},
                        const std::vector<FlowPin>& outputs = {});
    FlowMacro* findMacro(const std::string& name);
    const FlowMacro* findMacro(const std::string& name) const;
    const std::vector<std::shared_ptr<FlowMacro>>& macros() const { return macros_; }
    std::vector<std::string> macroNames() const;
    bool removeMacro(const std::string& name, bool removeInstances = true);
    bool renameMacro(const std::string& from, const std::string& to);
    ReconstructReport setMacroSignature(const std::string& name, const std::vector<FlowPin>& inputs,
                                        const std::vector<FlowPin>& outputs);
    int addMacroInstance(const std::string& name, Vec2 position = Vec2{0, 0}, const std::string& library = "");
    int addMacroInstanceIn(FlowGraph& body, const std::string& name, Vec2 position = Vec2{0, 0},
                           const std::string& library = "");
    int macroInstanceCount(const std::string& name) const;
    bool hasMacroInstances() const;
    // Problems that would stop macros from expanding: missing/duplicate
    // tunnels, recursion, unknown macros, out-of-date instances, latent
    // macros used inside functions, missing libraries. Empty = OK.
    std::vector<std::string> validateMacros() const;
    // validateFunctions() + validateMacros().
    std::vector<std::string> validate() const;

    struct MacroExpansion {
        bool ok = true;
        int instancesExpanded = 0;
        std::vector<std::string> errors;
        std::vector<std::string> messages;
        // Per node index of the expanded graph: the chain of node ids it
        // came from, outermost first ({id} for nodes of the original graph,
        // {instanceId, bodyNodeId} for a macro body copy, deeper for nested
        // macros). Debuggers map breakpoints / traces back with it.
        std::vector<std::vector<int>> origin;
        // Node id in the ORIGINAL graph that a compiled node belongs to
        // (the outermost macro instance for macro body copies); -1 if none.
        int sourceNodeId(int compiledIndex) const {
            if (compiledIndex < 0 || compiledIndex >= static_cast<int>(origin.size()) || origin[compiledIndex].empty())
                return -1;
            return origin[compiledIndex].front();
        }
    };
    // Expands every MacroInstance of THIS graph in place (function bodies
    // are expanded when called). Macros resolve against `scope` (default:
    // this graph and its libraries).
    MacroExpansion expandMacros(int maxInstances = 10000);
    MacroExpansion expandMacrosWith(const FlowGraph& scope, int maxInstances = 10000);
    // Copy of this graph (same node ids, functions, variables, libraries)
    // with all macros expanded: the form a FlowExecutor runs.
    std::unique_ptr<FlowGraph> compile(MacroExpansion* report = nullptr) const;
    // Changes whenever anything compile() depends on changes (graph,
    // function bodies, macro bodies, attached libraries).
    unsigned long long compileKey() const;

    // ---- Function / macro libraries shared across graphs (Unreal Blueprint
    // Function Libraries + Macro Libraries, Orchestrator autoloads). -----
    bool addLibrary(std::shared_ptr<FlowLibrary> library);
    bool removeLibrary(const std::string& name);
    const std::vector<std::shared_ptr<FlowLibrary>>& libraries() const { return libraries_; }
    FlowLibrary* findLibrary(const std::string& name) const;
    // Library names referenced by a loaded document that are not in the
    // FlowLibraryRegistry (kept and saved again, reported by validate()).
    const std::vector<std::string>& missingLibraries() const { return missingLibraries_; }
    // Attaches missing libraries that are registered now. Returns count.
    int relinkLibraries();
    // The library this graph is the body of (nullptr for normal graphs).
    FlowLibrary* ownerLibrary() const { return libraryOwner_; }

    struct ResolvedFunction {
        std::shared_ptr<FlowFunction> fn;
        FlowGraph* owner = nullptr;      // graph that owns the definition
        FlowLibrary* library = nullptr;  // set when it came from a library
        std::string name;                // resolved name (after redirects)
    };
    struct ResolvedMacro {
        std::shared_ptr<FlowMacro> macro;
        FlowGraph* owner = nullptr;
        FlowLibrary* library = nullptr;
        std::string name;
    };
    // Name lookup used by call nodes / macro instances: `library` = "" ->
    // this graph, then attached libraries in order; otherwise that library
    // only. Private library members are visible only inside the library.
    ResolvedFunction resolveFunction(const std::string& name, const std::string& library = "") const;
    ResolvedMacro resolveMacro(const std::string& name, const std::string& library = "") const;
    // After library edits: follows renames (redirects) and reconstructs
    // every call node / macro instance whose library changed since it was
    // last synced, so wires survive by pin name. Returns nodes refreshed.
    int syncLibraries();

    // Remove a node and all wires touching it.
    void removeNode(int index) {
        if (index < 0 || index >= static_cast<int>(nodes_.size())) return;
        // Remove wires touching the node (notifies the other endpoints).
        removeWiresIf([index](const FlowWire& w) {
            return w.sourceNode == index || w.targetNode == index;
        });
        nodes_.erase(nodes_.begin() + index);
        ++revision_;
        // Fix wire indices (nodes after the removed one shift down).
        for (auto& w : wires_) {
            if (w.sourceNode > index) --w.sourceNode;
            if (w.targetNode > index) --w.targetNode;
        }
    }

    FlowNode* node(int index) {
        return index >= 0 && index < static_cast<int>(nodes_.size()) ? nodes_[index].get() : nullptr;
    }
    const FlowNode* node(int index) const {
        return index >= 0 && index < static_cast<int>(nodes_.size()) ? nodes_[index].get() : nullptr;
    }
    int nodeCount() const { return static_cast<int>(nodes_.size()); }
    int wireCount() const { return static_cast<int>(wires_.size()); }
    const std::vector<FlowWire>& wires() const { return wires_; }
    const std::vector<std::unique_ptr<FlowNode>>& nodes() const { return nodes_; }

    // ---- Queries (xyflow getIncomers/getOutgoers/getConnectedEdges,
    // LiteGraph getAncestors/findNodesByType/findNodeByTitle,
    // isInputConnected/isOutputConnected) -------------------------------
    std::vector<int> incomers(int index) const {
        std::vector<int> r;
        for (const auto& w : wires_)
            if (w.targetNode == index && std::find(r.begin(), r.end(), w.sourceNode) == r.end())
                r.push_back(w.sourceNode);
        return r;
    }
    std::vector<int> outgoers(int index) const {
        std::vector<int> r;
        for (const auto& w : wires_)
            if (w.sourceNode == index && std::find(r.begin(), r.end(), w.targetNode) == r.end())
                r.push_back(w.targetNode);
        return r;
    }
    // Every node upstream of `index` (data and exec), sorted by index.
    std::vector<int> ancestors(int index) const {
        std::vector<char> seen(nodes_.size(), 0);
        std::vector<int> pending{index}, r;
        while (!pending.empty()) {
            int cur = pending.back();
            pending.pop_back();
            for (int src : incomers(cur)) {
                if (src < 0 || src >= static_cast<int>(seen.size()) || seen[src] || src == index) continue;
                seen[src] = 1;
                r.push_back(src);
                pending.push_back(src);
            }
        }
        std::sort(r.begin(), r.end());
        return r;
    }
    std::vector<int> connectedWires(int index) const {
        std::vector<int> r;
        for (int i = 0; i < static_cast<int>(wires_.size()); ++i)
            if (wires_[i].sourceNode == index || wires_[i].targetNode == index) r.push_back(i);
        return r;
    }
    bool isInputConnected(int index, int pin) const {
        for (const auto& w : wires_)
            if (w.targetNode == index && w.targetPin == pin) return true;
        return false;
    }
    bool isOutputConnected(int index, int pin) const {
        for (const auto& w : wires_)
            if (w.sourceNode == index && w.sourcePin == pin) return true;
        return false;
    }
    std::vector<int> findNodesByType(const std::string& type) const {
        std::vector<int> r;
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i)
            if (nodes_[i]->type == type) r.push_back(i);
        return r;
    }
    int findNodeByLabel(const std::string& label) const {
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i)
            if (nodes_[i]->label == label) return i;
        return -1;
    }

    // ---- Layout queries (xyflow getNodesBounds / getNodesInside) --------
    // Bounding box of the given nodes (all nodes when empty). False if none.
    bool nodesBounds(const std::vector<int>& indices, Vec2& outMin, Vec2& outMax) const {
        bool any = false;
        auto visit = [&](const FlowNode& n) {
            Vec2 lo = n.position, hi{n.position.x + n.size.x, n.position.y + n.size.y};
            if (!any) { outMin = lo; outMax = hi; any = true; return; }
            outMin.x = std::min(outMin.x, lo.x); outMin.y = std::min(outMin.y, lo.y);
            outMax.x = std::max(outMax.x, hi.x); outMax.y = std::max(outMax.y, hi.y);
        };
        if (indices.empty()) for (const auto& n : nodes_) visit(*n);
        else for (int i : indices) if (const FlowNode* n = node(i)) visit(*n);
        return any;
    }
    // Nodes whose rect lies inside [min,max] (partially, if `partial`).
    std::vector<int> nodesInside(Vec2 rmin, Vec2 rmax, bool partial = false) const {
        std::vector<int> r;
        for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
            const FlowNode& n = *nodes_[i];
            float x0 = n.position.x, y0 = n.position.y;
            float x1 = x0 + n.size.x, y1 = y0 + n.size.y;
            bool inside = partial ? (x1 >= rmin.x && x0 <= rmax.x && y1 >= rmin.y && y0 <= rmax.y)
                                  : (x0 >= rmin.x && x1 <= rmax.x && y0 >= rmin.y && y1 <= rmax.y);
            if (inside) r.push_back(i);
        }
        return r;
    }

    // ---- Dynamic pins with wire fix-ups (Orchestrator editable pin
    // nodes: add/remove sequence/switch outputs; LiteGraph addInput /
    // removeInput). `at` < 0 appends. Returns the new pin index or -1. ----
    int insertInputPin(int index, const FlowPin& pin, int at = -1) {
        return insertPin(index, pin, at, true);
    }
    int insertOutputPin(int index, const FlowPin& pin, int at = -1) {
        return insertPin(index, pin, at, false);
    }
    bool removeInputPin(int index, int pin) { return erasePin(index, pin, true); }
    bool removeOutputPin(int index, int pin) { return erasePin(index, pin, false); }

    // ---- Clipboard (Orchestrator export_nodes / import_nodes with id
    // remapping, duplicate_node) -----------------------------------------
    // Serializes the given nodes and the wires BETWEEN them.
    std::string exportNodes(const std::vector<int>& indices) const;
    // Appends nodes from exportNodes() JSON (new ids, positions + offset,
    // internal wires remapped). Returns the new node indices; empty on error.
    std::vector<int> importNodes(const std::string& jsonText, Vec2 offset = Vec2{0, 0});
    std::vector<int> duplicateNodes(const std::vector<int>& indices, Vec2 offset = Vec2{20, 20}) {
        return importNodes(exportNodes(indices), offset);
    }

    // ---- Graph variables --------------------------------------------------
    // Declares (or redeclares) a typed variable with a default value.
    void declareVariable(const std::string& name, const FlowPin& defaultValue,
                         const std::string& description = "") {
        FlowVariable v{defaultValue, description};
        v.value.name = name;
        for (auto& e : variables_)
            if (e.value.name == name) { e = v; ++revision_; return; }
        variables_.push_back(v);
        ++revision_;
    }
    bool removeVariable(const std::string& name) {
        for (auto it = variables_.begin(); it != variables_.end(); ++it)
            if (it->value.name == name) { variables_.erase(it); ++revision_; return true; }
        return false;
    }
    const FlowVariable* findVariable(const std::string& name) const {
        for (const auto& e : variables_) if (e.value.name == name) return &e;
        return nullptr;
    }
    const std::vector<FlowVariable>& variables() const { return variables_; }
    // Writes every variable's default into the blackboard (call at start).
    void applyVariableDefaults(FlowBlackboard& bb) const;

    // Serialize to JSON. Format 3 adds functions, split pins, component
    // wires and orphaned pins; it is written only when one is used, so
    // other graphs stay version 2. Format 4 adds macros, macro instances
    // and library references (written only when used). Versions 1-4 load.
    std::string serialize() const;
    static constexpr int kSerializeVersion = 4;

    // Deserialize from JSON. Returns false on error or if the file was
    // written by a newer format version.
    bool deserialize(const std::string& jsonText);

    // JSON document form of serialize()/deserialize() (function bodies are
    // nested graphs in the same document).
    JsonValue toJson() const;
    bool fromJson(const JsonValue& root);
    // True if the graph uses format-3 features (functions, split pins,
    // component wires, orphaned pins); serialize() then writes version 3.
    bool usesV3Features() const;

private:
    JsonValue functionsJson() const;            // FlowFunctions.h
    void loadFunctionsJson(const JsonValue& j); // FlowFunctions.h
    JsonValue macrosJson() const;               // FlowMacros.h
    void loadMacrosJson(const JsonValue& j);    // FlowMacros.h
    void writeV4Json(std::vector<std::pair<std::string, JsonValue>>& kv) const;  // FlowMacros.h
    void readV4Json(const JsonValue& root);     // FlowMacros.h
    bool usesV4Features() const;                // FlowMacros.h
    friend class FlowLibrary;
    std::vector<std::unique_ptr<FlowNode>> nodes_;
    std::vector<FlowWire> wires_;
    std::vector<std::shared_ptr<FlowFunction>> functions_;
    std::vector<std::shared_ptr<FlowMacro>> macros_;
    std::vector<std::shared_ptr<FlowLibrary>> libraries_;
    std::vector<std::string> missingLibraries_;
    std::map<std::string, unsigned> librarySeen_;
    std::map<std::string, std::string> functionRedirects_;  // library renames
    std::map<std::string, std::string> macroRedirects_;
    FlowLibrary* libraryOwner_ = nullptr;
    bool reconstructing_ = false;

    const FlowPin* pinAt(int index, int pin, bool input) const {
        const FlowNode* n = node(index);
        if (!n) return nullptr;
        const auto& pins = input ? n->inputs : n->outputs;
        return pin >= 0 && pin < static_cast<int>(pins.size()) ? &pins[pin] : nullptr;
    }
    bool link(int sourceNode, int sourcePin, int sourceComp, int targetNode, int targetPin, int targetComp) {
        if (!canLink(sourceNode, sourcePin, sourceComp, targetNode, targetPin, targetComp).empty()) return false;
        FlowNode& src = *nodes_[sourceNode];
        FlowNode& tgt = *nodes_[targetNode];
        if (src.outputs[sourcePin].type == PinType::Exec) {
            // An exec OUTPUT drives exactly one node (exec inputs may have
            // many incoming wires). Rewiring replaces the old wire.
            removeWiresIf([&](const FlowWire& w) {
                return w.sourceNode == sourceNode && w.sourcePin == sourcePin;
            });
        } else {
            // A data INPUT (or input component) has exactly one source.
            // Rewiring replaces it (previously a second wire was silently
            // added and the value depended on wire order).
            removeWiresIf([&](const FlowWire& w) {
                return w.targetNode == targetNode && w.targetPin == targetPin && w.targetComp == targetComp;
            });
        }
        wires_.push_back({sourceNode, sourcePin, targetNode, targetPin, sourceComp, targetComp});
        ++revision_;
        src.onPinConnected(sourcePin, false);
        tgt.onPinConnected(targetPin, true);
        return true;
    }

    int insertPin(int index, const FlowPin& pin, int at, bool input) {
        FlowNode* n = node(index);
        if (!n) return -1;
        auto& pins = input ? n->inputs : n->outputs;
        int count = static_cast<int>(pins.size());
        if (at < 0 || at > count) at = count;
        pins.insert(pins.begin() + at, pin);
        for (auto& w : wires_) {
            if (input && w.targetNode == index && w.targetPin >= at) ++w.targetPin;
            if (!input && w.sourceNode == index && w.sourcePin >= at) ++w.sourcePin;
        }
        ++revision_;
        return at;
    }
    bool erasePin(int index, int pin, bool input) {
        FlowNode* n = node(index);
        if (!n) return false;
        auto& pins = input ? n->inputs : n->outputs;
        if (pin < 0 || pin >= static_cast<int>(pins.size())) return false;
        removeWiresIf([&](const FlowWire& w) {
            return input ? (w.targetNode == index && w.targetPin == pin)
                         : (w.sourceNode == index && w.sourcePin == pin);
        });
        pins.erase(pins.begin() + pin);
        for (auto& w : wires_) {
            if (input && w.targetNode == index && w.targetPin > pin) --w.targetPin;
            if (!input && w.sourceNode == index && w.sourcePin > pin) --w.sourcePin;
        }
        ++revision_;
        return true;
    }

    int nextId_ = 1;
    unsigned revision_ = 0;
    std::vector<FlowVariable> variables_;

    template <typename Pred>
    void removeWiresIf(Pred pred) {
        std::vector<FlowWire> keep;
        keep.reserve(wires_.size());
        std::vector<FlowWire> removed;
        for (const auto& w : wires_) (pred(w) ? removed : keep).push_back(w);
        if (removed.empty()) return;
        wires_.swap(keep);
        ++revision_;
        for (const auto& w : removed) {
            if (FlowNode* s = node(w.sourceNode)) s->onPinDisconnected(w.sourcePin, false);
            if (FlowNode* t = node(w.targetNode)) t->onPinDisconnected(w.targetPin, true);
        }
    }

    static JsonValue nodeToJson(const FlowNode& node);
    static std::unique_ptr<FlowNode> nodeFromJson(const JsonValue& nj);
    // Appends nodes/wires from a parsed document; returns new node indices.
    std::vector<int> appendFromJson(const JsonValue& root, Vec2 offset, bool keepIds);
};

// Copies a value across a wire, converting int <-> float when needed.
inline void copyPinValue(const FlowPin& out, FlowPin& in) {
    const PinType st = out.effectiveType();
    if (in.type == PinType::Any) in.valueType = st;
    in.floatValue = out.floatValue;
    in.intValue = out.intValue;
    in.vec2Value = out.vec2Value;
    in.vec3Value = out.vec3Value;
    in.vec4Value = out.vec4Value;
    in.boolValue = out.boolValue;
    in.stringValue = out.stringValue;
    if (st == PinType::Int && in.type == PinType::Float)
        in.floatValue = static_cast<float>(out.intValue);
    else if (st == PinType::Float && in.type == PinType::Int)
        in.intValue = static_cast<int>(out.floatValue);
}

// Copies a value across a wire, honouring split-pin components: a source
// component reads one float of the vector; a target component writes one
// float into the (split) input's vector, leaving the unwired components —
// the sub-pin defaults — alone.
inline void copyWireValue(const FlowWire& w, const FlowPin& out, FlowPin& in) {
    if (w.sourceComp < 0 && w.targetComp < 0) { copyPinValue(out, in); return; }
    float v;
    if (w.sourceComp >= 0) v = getPinComponent(out, w.sourceComp);
    else v = out.effectiveType() == PinType::Int ? static_cast<float>(out.intValue) : out.floatValue;
    if (w.targetComp >= 0) { setPinComponent(in, w.targetComp, v); return; }
    if (in.type == PinType::Any) in.valueType = PinType::Float;
    in.floatValue = v;
    in.intValue = static_cast<int>(v);
}
// True if the wire's endpoints are both live (not orphaned) and in range.
inline bool flowWireLive(const FlowWire& w, const FlowNode* src, const FlowNode* tgt) {
    if (!src || !tgt) return false;
    if (w.sourcePin < 0 || w.sourcePin >= static_cast<int>(src->outputs.size())) return false;
    if (w.targetPin < 0 || w.targetPin >= static_cast<int>(tgt->inputs.size())) return false;
    return !src->outputs[w.sourcePin].orphaned && !tgt->inputs[w.targetPin].orphaned;
}

// LiteGraph-style bypass: every data output receives the first data input
// whose type is compatible with it.
inline void applyBypass(FlowNode& n) {
    for (auto& o : n.outputs) {
        if (o.type == PinType::Exec) continue;
        for (const auto& i : n.inputs) {
            if (i.type == PinType::Exec) continue;
            PinType it = i.effectiveType() == PinType::None ? i.type : i.effectiveType();
            if (FlowGraph::pinTypesCompatible(it, o.type)) { copyPinValue(i, o); break; }
        }
    }
}

// ============================================================================
// FlowContext — execution context (provides access to the GameScene)
// ============================================================================
// Blackboard: typed variable storage shared across the graph.
struct FlowBlackboard {
    std::unordered_map<std::string, float> floats;
    std::unordered_map<std::string, int> ints;
    std::unordered_map<std::string, bool> bools;
    std::unordered_map<std::string, std::string> strings;
    std::unordered_map<std::string, Vec3> vec3s;

    void setFloat(const std::string& k, float v) { floats[k] = v; }
    void setInt(const std::string& k, int v) { ints[k] = v; }
    void setBool(const std::string& k, bool v) { bools[k] = v; }
    void setString(const std::string& k, const std::string& v) { strings[k] = v; }
    void setVec3(const std::string& k, Vec3 v) { vec3s[k] = v; }

    float getFloat(const std::string& k) const { auto it = floats.find(k); return it != floats.end() ? it->second : 0.0f; }
    int getInt(const std::string& k) const { auto it = ints.find(k); return it != ints.end() ? it->second : 0; }
    bool getBool(const std::string& k) const { auto it = bools.find(k); return it != bools.end() ? it->second : false; }
    std::string getString(const std::string& k) const { auto it = strings.find(k); return it != strings.end() ? it->second : ""; }
    Vec3 getVec3(const std::string& k) const { auto it = vec3s.find(k); return it != vec3s.end() ? it->second : Vec3(0,0,0); }

    // Vec2 / Vec4 storage (previously missing; graph variables of these
    // types had nowhere to live).
    std::unordered_map<std::string, Vec2> vec2s;
    std::unordered_map<std::string, Vec4> vec4s;
    void setVec2(const std::string& k, Vec2 v) { vec2s[k] = v; }
    void setVec4(const std::string& k, Vec4 v) { vec4s[k] = v; }
    Vec2 getVec2(const std::string& k) const { auto it = vec2s.find(k); return it != vec2s.end() ? it->second : Vec2{0, 0}; }
    Vec4 getVec4(const std::string& k) const { auto it = vec4s.find(k); return it != vec4s.end() ? it->second : Vec4{0, 0, 0, 0}; }

    // Stores a pin's value under `k` according to its (effective) type.
    void setFromPin(const std::string& k, const FlowPin& p) {
        switch (p.effectiveType()) {
        case PinType::Float:  setFloat(k, p.floatValue); break;
        case PinType::Int:    setInt(k, p.intValue); break;
        case PinType::Bool:   setBool(k, p.boolValue); break;
        case PinType::String: setString(k, p.stringValue); break;
        case PinType::Vec2:   setVec2(k, p.vec2Value); break;
        case PinType::Vec3:   setVec3(k, p.vec3Value); break;
        case PinType::Vec4:   setVec4(k, p.vec4Value); break;
        default: break;
        }
    }
    bool has(const std::string& k) const {
        return floats.count(k) || ints.count(k) || bools.count(k) || strings.count(k) ||
               vec3s.count(k) || vec2s.count(k) || vec4s.count(k);
    }
};

inline void FlowGraph::applyVariableDefaults(FlowBlackboard& bb) const {
    for (const auto& v : variables_) bb.setFromPin(v.value.name, v.value);
}

class FlowContext {
public:
    // The GameScene the graph operates on. May be null (dry-run).
    class GameScene* scene = nullptr;

    // Blackboard for graph variables (shared across nodes).
    FlowBlackboard blackboard;

    // Array storage: name -> vector of floats.
    std::unordered_map<std::string, std::vector<float>> arrays;

    // Material graph output: written by PBRMaterialOutputNode during
    // execution. Reset by the caller before each evaluation.
    PBRMaterial material;

    // ---- Execution-flow runtime (FlowExecutor::runFrom / fireEvent) ----
    float delta = 0.0f;                 // frame delta for "Event" nodes
    std::vector<std::string> log;       // ExecPrint output
    bool echoLog = true;                // also write ExecPrint to stdout
    // A node may set this during step()/execute() to abort the event with
    // an error (VisualScript's r_error_str).
    std::string error;

    // Ordinal (among the node's Exec INPUTS) of the exec pin the current
    // node was entered through; -1 when resumed/continued or entered as the
    // event root. Lets one node have several exec inputs, e.g. ForLoop
    // "exec" + "break" (Rete ControlFlow execute(input, forward)).
    int execInput = -1;
    // Set by a latent node before returning kStepYield.
    float yieldSeconds = 0.0f;
    // Payload of the event being run (EmitEvent -> Event "payload").
    float eventPayload = 0.0f;
    // Text payload of the event (e.g. the other body of "BodyEntered").
    std::string eventText;
    // Gameplay services (FlowGameplay.h) and the node the graph runs on
    // ("" / "self" in a node pin means this one). Null host = no engine.
    FlowHost* host = nullptr;
    std::string self;
    // Deterministic RNG for Chance / RandomExec (seed for reproducibility).
    std::mt19937 rng{5489u};
    void seed(unsigned s) { rng.seed(s); }
    float random01() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng); }
    // Installed by FlowExecutor while running: fires custom event `name`
    // synchronously (EmitEvent node). Returns false on error.
    std::function<bool(const std::string& name, float payload)> emitEvent;

    // ---- Function calls (scripting/FlowFunctions.h) --------------------
    // Graph whose function definitions CallFunction nodes resolve against;
    // installed by the executor for a top-level run.
    FlowGraph* functionLibrary = nullptr;
    int callDepth = 0;          // current function-call nesting
    int maxCallDepth = 64;      // recursion guard (Godot's max call stack style)
    // Return channel of the innermost running function: FunctionResult
    // writes here, then ends the body (kStepExit).
    std::vector<FlowPin>* functionReturn = nullptr;
    bool functionReturned = false;
};

// ============================================================================
// Executor — topological sort + node execution
// ============================================================================
class FlowExecutor {
public:
    // Execute the graph. Returns true on success, false if there's a cycle
    // or execution error.
    bool execute(FlowGraph& graph, FlowContext& ctx);

    // Detect cycles in the graph (without executing).
    bool hasCycle(const FlowGraph& graph);

    // Reset stateful nodes (Sequence, DoOnce, FlipFlop, Loop, Delay, and
    // every node's resetState()).
    void reset(FlowGraph& graph);

    // ---- Execution flow (port of VisualScriptInstance::_call_internal) ----
    // Runs the exec chain starting at `entryNode`, following exec wires with
    // a flow stack (loops/sequence/branch come back via kStepPushStack).
    // Data inputs are pulled on demand: pure nodes upstream are re-evaluated
    // once per step (VisualScript's dependency pass), exec nodes upstream
    // provide the outputs of their most recent step.
    // Returns false on error (see lastError()/lastErrorNode()).
    bool runFrom(FlowGraph& graph, FlowContext& ctx, int entryNode);

    // Runs every "Event" node whose name matches (e.g. "Start", "Tick").
    // Returns false if any run failed. `fired` (optional) = events run.
    bool fireEvent(FlowGraph& graph, FlowContext& ctx, const std::string& name,
                   int* fired = nullptr);

    // Limits (VisualScript: flow stack size; plus a runaway-loop budget and
    // a custom-event recursion limit).
    void setMaxFlowStack(int n) { maxFlowStack_ = n; }
    void setMaxSteps(long n) { maxSteps_ = n; }
    void setMaxEventDepth(int n) { maxEventDepth_ = n; }
    // Nested executors run function bodies on the caller's context: they
    // keep the caller's EmitEvent hook and function library.
    void setNested(bool on) { nested_ = on; }

    const std::string& lastError() const { return lastError_; }
    int lastErrorNode() const { return lastErrorNode_; }
    long lastStepCount() const { return lastSteps_; }

    // ---- Latent actions (Orchestrator Delay/Await, VisualScript yield) --
    // Advances pending latent nodes by `dt` seconds and resumes those whose
    // time is up. Call once per frame. Returns false if a resumed chain
    // failed. Pending actions are cancelled (with an error) if the graph's
    // structure changed since they were suspended.
    bool tick(FlowGraph& graph, FlowContext& ctx, float dt);
    int pendingLatentCount() const { return static_cast<int>(latent_.size()); }
    // Rete-style cancellation of everything in flight (latent + paused).
    void cancelPending() { latent_.clear(); paused_ = false; pauseNext_ = false; }

    // ---- Debugger (node-blueprint EditorDebugRunner, Orchestrator
    // breakpoints) --------------------------------------------------------
    // Global switch, like node-blueprint's "disable all breakpoints".
    void setBreakpointsEnabled(bool on) { breakpointsEnabled_ = on; }
    bool breakpointsEnabled() const { return breakpointsEnabled_; }
    // Execution pauses BEFORE a node whose breakpoint is Enabled. Breakpoints
    // are not honoured inside nested custom-event runs.
    bool isPaused() const { return paused_; }
    int pausedNode() const { return paused_ ? pausedState_.node : -1; }
    // Flow stack at the pause (outermost first; last = paused node) —
    // node-blueprint's dbg.nodeStack.
    std::vector<int> pausedFlowStack() const;
    // Input pin values of the paused node, as (pin name, value) — the
    // debugger's "temps" view. Inputs are as of the pause; data wires are
    // pulled when execution continues.
    std::vector<std::pair<std::string, std::string>> pausedPinValues(const FlowGraph& graph) const;
    // Continue until the next breakpoint or the end.
    bool resume(FlowGraph& graph, FlowContext& ctx);
    // Execute the paused node, then pause at the next node to run.
    bool stepNext(FlowGraph& graph, FlowContext& ctx);

    // ---- Profiling / tracing (LiteGraph onNodeTrace, execution_time;
    // used by editors to flash executing nodes) ----------------------------
    void setTraceCallback(std::function<void(int nodeIndex)> cb) { trace_ = std::move(cb); }
    // Times each node index has been stepped/executed by runFrom/fireEvent.
    const std::vector<long>& nodeExecutionCounts() const { return execCounts_; }
    void resetProfile() { execCounts_.clear(); }

private:
    // One suspended/active exec chain (flow stack + where to continue).
    struct RunState {
        std::vector<int> stack;
        std::vector<char> pushed;
        int pos = 0;
        int node = -1;
        FlowNode::StartMode mode = FlowNode::kBeginSequence;
        int execInput = -1;
        float remaining = 0.0f;    // latent wait left
        float payload = 0.0f;      // event payload to restore
        unsigned revision = 0;     // graph revision when suspended
    };

    int maxFlowStack_ = 1024;
    long maxSteps_ = 1000000;
    int maxEventDepth_ = 32;
    bool nested_ = false;
    std::string lastError_;
    int lastErrorNode_ = -1;
    long lastSteps_ = 0;
    int eventDepth_ = 0;
    std::vector<RunState> latent_;
    bool breakpointsEnabled_ = true;
    bool paused_ = false;
    bool pauseNext_ = false;
    RunState pausedState_;
    std::function<void(int)> trace_;
    std::vector<long> execCounts_;

    // Shared run loop for runFrom / tick / resume / stepNext.
    bool runLoop(FlowGraph& graph, FlowContext& ctx, RunState& st, bool skipBreakOnce);
    bool fireEventInternal(FlowGraph& graph, FlowContext& ctx, const std::string& name,
                           float payload, int* fired);
    void beginTopLevel(FlowGraph& graph, FlowContext& ctx);

    bool fail(int node, const std::string& msg) {
        lastError_ = msg;
        lastErrorNode_ = node;
        return false;
    }
    // Evaluates node `idx`'s data inputs (recursively evaluating pure
    // upstream nodes once per pass). Returns false on a data cycle.
    bool pullInputs(FlowGraph& graph, FlowContext& ctx, int idx, int pass,
                    const std::vector<std::vector<int>>& incoming,
                    std::vector<int>& passStamp, std::vector<char>& inProgress);

    // Kahn's algorithm for topological sort. Returns ordered node indices,
    // or empty if a cycle exists.
    std::vector<int> topologicalSort(const FlowGraph& graph);
};

// ============================================================================
// Node type registry
// ============================================================================
// Subsystems (material nodes, node groups, custom nodes) register their
// node types here so FlowGraph::deserialize can reconstruct them. This is
// the extension point for user-defined nodes (Step 18h).
using FlowNodeFactory = std::function<std::unique_ptr<FlowNode>()>;

inline std::map<std::string, FlowNodeFactory>& flowNodeRegistry() {
    static std::map<std::string, FlowNodeFactory> registry;
    return registry;
}

inline void registerFlowNodeType(const std::string& type, FlowNodeFactory factory) {
    flowNodeRegistry()[type] = std::move(factory);
}

// Creates a node of the given type: built-in Flow nodes first, then the
// registry. Returns nullptr for unknown types. Defined after the built-in
// node implementations (see below).
std::unique_ptr<FlowNode> createFlowNode(const std::string& type);
// Function graph node types (FunctionEntry / FunctionResult / CallFunction),
// defined in scripting/FlowFunctions.h.
inline std::unique_ptr<FlowNode> createFlowFunctionNode(const std::string& type);

// ============================================================================
// Built-in node implementations
// ============================================================================

// Set Position: input "object" (string node name) + "position" (vec3).
class SetPositionNode : public FlowNode {
public:
    SetPositionNode() {
        type = "SetPosition";
        label = "Set Position";
        inputs.push_back({"object", PinType::String});
        inputs.push_back({"position", PinType::Vec3});
    }
    void execute(FlowContext& ctx) override {
        if (!ctx.scene) return;
        auto* obj = ctx.scene->getNode(inputs[0].stringValue);
        if (obj) obj->setPosition(inputs[1].vec3Value);
    }
};

// Set Velocity: input "object" (string) + "velocity" (vec3).
class SetVelocityNode : public FlowNode {
public:
    SetVelocityNode() {
        type = "SetVelocity";
        label = "Set Velocity";
        inputs.push_back({"object", PinType::String});
        inputs.push_back({"velocity", PinType::Vec3});
    }
    void execute(FlowContext& ctx) override {
        if (!ctx.scene) return;
        auto* obj = ctx.scene->getNode(inputs[0].stringValue);
        if (obj) obj->setVelocity(inputs[1].vec3Value);
    }
};

// Create Object: input "name" (string). Output "object" (string).
class CreateObjectNode : public FlowNode {
public:
    CreateObjectNode() {
        type = "CreateObject";
        label = "Create Object";
        inputs.push_back({"name", PinType::String});
        outputs.push_back({"object", PinType::String});
    }
    void execute(FlowContext& ctx) override {
        if (!ctx.scene) return;
        // The name comes from the input pin (may be unconnected → default "")
        std::string name = inputs[0].stringValue;
        if (name.empty()) name = "object";
        ctx.scene->createGameObject(name);
        outputs[0].stringValue = name;
    }
};

// Add (float + float = float).
class AddNode : public FlowNode {
public:
    AddNode() {
        type = "Add";
        label = "Add";
        inputs.push_back({"a", PinType::Float});
        inputs.push_back({"b", PinType::Float});
        outputs.push_back({"result", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue = inputs[0].floatValue + inputs[1].floatValue;
    }
};

// Multiply (float * float = float).
class MultiplyNode : public FlowNode {
public:
    MultiplyNode() {
        type = "Multiply";
        label = "Multiply";
        inputs.push_back({"a", PinType::Float});
        inputs.push_back({"b", PinType::Float});
        outputs.push_back({"result", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue = inputs[0].floatValue * inputs[1].floatValue;
    }
};

// If (condition bool → true/false outputs).
class IfNode : public FlowNode {
public:
    IfNode() {
        type = "If";
        label = "If";
        inputs.push_back({"condition", PinType::Bool});
        outputs.push_back({"true", PinType::None});
        outputs.push_back({"false", PinType::None});
    }
    void execute(FlowContext&) override {
        // The "true"/"false" outputs are control-flow markers (None type).
        // In a full visual runtime, these would trigger branch execution.
        // For the headless executor, we just mark which branch was taken.
        outputs[0].boolValue = inputs[0].boolValue;
        outputs[1].boolValue = !inputs[0].boolValue;
    }
};

// ============================================================================
// Vector Math nodes
// ============================================================================

// Add Vector: vec3 + vec3 = vec3
class AddVectorNode : public FlowNode {
public:
    AddVectorNode() {
        type = "AddVector";
        label = "Add Vector";
        inputs.push_back({"a", PinType::Vec3});
        inputs.push_back({"b", PinType::Vec3});
        outputs.push_back({"result", PinType::Vec3});
    }
    void execute(FlowContext&) override {
        outputs[0].vec3Value = inputs[0].vec3Value + inputs[1].vec3Value;
    }
};

// Subtract Vector: vec3 - vec3 = vec3
class SubtractVectorNode : public FlowNode {
public:
    SubtractVectorNode() {
        type = "SubtractVector";
        label = "Subtract Vector";
        inputs.push_back({"a", PinType::Vec3});
        inputs.push_back({"b", PinType::Vec3});
        outputs.push_back({"result", PinType::Vec3});
    }
    void execute(FlowContext&) override {
        outputs[0].vec3Value = inputs[0].vec3Value - inputs[1].vec3Value;
    }
};

// Multiply Vector (scale): vec3 * float = vec3
class MultiplyVectorNode : public FlowNode {
public:
    MultiplyVectorNode() {
        type = "MultiplyVector";
        label = "Multiply Vector";
        inputs.push_back({"vec", PinType::Vec3});
        inputs.push_back({"scale", PinType::Float});
        outputs.push_back({"result", PinType::Vec3});
    }
    void execute(FlowContext&) override {
        outputs[0].vec3Value = inputs[0].vec3Value * inputs[1].floatValue;
    }
};

// Vector Length: length(vec3) = float
class LengthVectorNode : public FlowNode {
public:
    LengthVectorNode() {
        type = "LengthVector";
        label = "Vector Length";
        inputs.push_back({"vec", PinType::Vec3});
        outputs.push_back({"result", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue = inputs[0].vec3Value.length();
    }
};

// ============================================================================
// Branch / Conditional execution nodes
// ============================================================================

// Branch: condition (bool) → true/false control outputs
// Evaluates the condition and sets true/false output flags.
class BranchNode : public FlowNode {
public:
    BranchNode() {
        type = "Branch";
        label = "Branch";
        inputs.push_back({"condition", PinType::Bool});
        outputs.push_back({"true", PinType::Bool});
        outputs.push_back({"false", PinType::Bool});
    }
    void execute(FlowContext&) override {
        bool cond = inputs[0].boolValue;
        outputs[0].boolValue = cond;
        outputs[1].boolValue = !cond;
    }
};

// Gate: enable (bool) — when false, downstream execution is skipped.
// The gate node has a "execute" control output (None type) that is only
// active when the enable input is true. Downstream nodes wired to this
// output are skipped when the gate is closed (enable = false).
class GateNode : public FlowNode {
public:
    GateNode() {
        type = "Gate";
        label = "Gate";
        inputs.push_back({"enable", PinType::Bool});
        outputs.push_back({"execute", PinType::None});
        // Pass-through pins. The "execute" marker output (type None) could
        // never be wired to anything, so the executor's gating never fired;
        // wire data through value -> out and everything downstream of "out"
        // is skipped while the gate is closed.
        inputs.push_back({"value", PinType::Any});
        outputs.push_back({"out", PinType::Any});
    }
    void execute(FlowContext&) override {
        // The marker output mirrors the enable input (kept for old graphs).
        outputs[0].boolValue = inputs[0].boolValue;
        if (inputs.size() > 1 && outputs.size() > 1) copyPinValue(inputs[1], outputs[1]);
    }
};

// ============================================================================
// Blackboard (Graph Variables) nodes
// ============================================================================

// Set Variable: writes a typed value to the blackboard.
// Inputs: "name" (string), "value" (typed).
class SetVariableNode : public FlowNode {
public:
    SetVariableNode() {
        type = "SetVariable";
        label = "Set Variable";
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"value", PinType::Float});
        outputs.push_back({"name", PinType::String});
    }
    void execute(FlowContext& ctx) override {
        outputs[0].stringValue = inputs[0].stringValue;
        ctx.blackboard.setFloat(inputs[0].stringValue, inputs[1].floatValue);
    }
};

// Get Variable: reads a float from the blackboard.
class GetVariableNode : public FlowNode {
public:
    GetVariableNode() {
        type = "GetVariable";
        label = "Get Variable";
        inputs.push_back({"name", PinType::String});
        outputs.push_back({"value", PinType::Float});
    }
    void execute(FlowContext& ctx) override {
        outputs[0].floatValue = ctx.blackboard.getFloat(inputs[0].stringValue);
    }
};

// Set Bool Variable
class SetBoolNode : public FlowNode {
public:
    SetBoolNode() {
        type = "SetBool";
        label = "Set Bool";
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"value", PinType::Bool});
        outputs.push_back({"name", PinType::String});
    }
    void execute(FlowContext& ctx) override {
        outputs[0].stringValue = inputs[0].stringValue;
        ctx.blackboard.setBool(inputs[0].stringValue, inputs[1].boolValue);
    }
};

// Get Bool Variable
class GetBoolNode : public FlowNode {
public:
    GetBoolNode() {
        type = "GetBool";
        label = "Get Bool";
        inputs.push_back({"name", PinType::String});
        outputs.push_back({"value", PinType::Bool});
    }
    void execute(FlowContext& ctx) override {
        outputs[0].boolValue = ctx.blackboard.getBool(inputs[0].stringValue);
    }
};

// Set String Variable
class SetStringNode : public FlowNode {
public:
    SetStringNode() {
        type = "SetString";
        label = "Set String";
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"value", PinType::String});
        outputs.push_back({"name", PinType::String});
    }
    void execute(FlowContext& ctx) override {
        outputs[0].stringValue = inputs[0].stringValue;
        ctx.blackboard.setString(inputs[0].stringValue, inputs[1].stringValue);
    }
};

// Get String Variable
class GetStringNode : public FlowNode {
public:
    GetStringNode() {
        type = "GetString";
        label = "Get String";
        inputs.push_back({"name", PinType::String});
        outputs.push_back({"value", PinType::String});
    }
    void execute(FlowContext& ctx) override {
        outputs[0].stringValue = ctx.blackboard.getString(inputs[0].stringValue);
    }
};

// Set Vec3 Variable
class SetVec3Node : public FlowNode {
public:
    SetVec3Node() {
        type = "SetVec3";
        label = "Set Vec3";
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"value", PinType::Vec3});
        outputs.push_back({"name", PinType::String});
    }
    void execute(FlowContext& ctx) override {
        outputs[0].stringValue = inputs[0].stringValue;
        ctx.blackboard.setVec3(inputs[0].stringValue, inputs[1].vec3Value);
    }
};

// Get Vec3 Variable
class GetVec3Node : public FlowNode {
public:
    GetVec3Node() {
        type = "GetVec3";
        label = "Get Vec3";
        inputs.push_back({"name", PinType::String});
        outputs.push_back({"value", PinType::Vec3});
    }
    void execute(FlowContext& ctx) override {
        outputs[0].vec3Value = ctx.blackboard.getVec3(inputs[0].stringValue);
    }
};

// ============================================================================
// Comparison & Logic nodes
// ============================================================================

// Compare: a <op> b → bool. op: == != < <= > >=
class CompareNode : public FlowNode {
public:
    CompareNode() {
        type = "Compare";
        label = "Compare";
        inputs.push_back({"a", PinType::Float});
        inputs.push_back({"b", PinType::Float});
        inputs.push_back({"op", PinType::String});
        outputs.push_back({"result", PinType::Bool});
    }
    void execute(FlowContext&) override {
        float a = inputs[0].floatValue;
        float b = inputs[1].floatValue;
        std::string op = inputs[2].stringValue;
        bool r;
        if (op == "==")      r = (a == b);
        else if (op == "!=") r = (a != b);
        else if (op == "<")  r = (a < b);
        else if (op == "<=") r = (a <= b);
        else if (op == ">")  r = (a > b);
        else if (op == ">=") r = (a >= b);
        else r = false;
        outputs[0].boolValue = r;
    }
};

// And: a && b → bool
class AndNode : public FlowNode {
public:
    AndNode() {
        type = "And";
        label = "And";
        inputs.push_back({"a", PinType::Bool});
        inputs.push_back({"b", PinType::Bool});
        outputs.push_back({"result", PinType::Bool});
    }
    void execute(FlowContext&) override {
        outputs[0].boolValue = inputs[0].boolValue && inputs[1].boolValue;
    }
};

// Or: a || b → bool
class OrNode : public FlowNode {
public:
    OrNode() {
        type = "Or";
        label = "Or";
        inputs.push_back({"a", PinType::Bool});
        inputs.push_back({"b", PinType::Bool});
        outputs.push_back({"result", PinType::Bool});
    }
    void execute(FlowContext&) override {
        outputs[0].boolValue = inputs[0].boolValue || inputs[1].boolValue;
    }
};

// Not: !a → bool
class NotNode : public FlowNode {
public:
    NotNode() {
        type = "Not";
        label = "Not";
        inputs.push_back({"a", PinType::Bool});
        outputs.push_back({"result", PinType::Bool});
    }
    void execute(FlowContext&) override {
        outputs[0].boolValue = !inputs[0].boolValue;
    }
};

// ============================================================================
// Flow control nodes
// ============================================================================

// Sequence: triggers each output in order (0, 1, 2...) per execution.
// Maintains an internal index that advances on each execute.
class SequenceNode : public FlowNode {
public:
    SequenceNode() {
        type = "Sequence";
        label = "Sequence";
        inputs.push_back({"trigger", PinType::Bool});
        outputs.push_back({"0", PinType::Bool});
        outputs.push_back({"1", PinType::Bool});
        outputs.push_back({"2", PinType::Bool});
        index_ = 0;
    }
    void execute(FlowContext&) override {
        for (auto& out : outputs) out.boolValue = false;
        if (inputs[0].boolValue && index_ < static_cast<int>(outputs.size())) {
            outputs[index_].boolValue = true;
            index_++;
        }
    }
    void reset() { index_ = 0; }
private:
    int index_ = 0;
};

// DoOnce: triggers output only once, then blocks until reset.
class DoOnceNode : public FlowNode {
public:
    DoOnceNode() {
        type = "DoOnce";
        label = "DoOnce";
        inputs.push_back({"trigger", PinType::Bool});
        inputs.push_back({"reset", PinType::Bool});
        outputs.push_back({"execute", PinType::Bool});
        done_ = false;
    }
    void execute(FlowContext&) override {
        if (inputs[1].boolValue) { done_ = false; outputs[0].boolValue = false; return; }
        if (!done_ && inputs[0].boolValue) {
            outputs[0].boolValue = true;
            done_ = true;
        } else {
            outputs[0].boolValue = false;
        }
    }
    void reset() { done_ = false; }
private:
    bool done_ = false;
};

// FlipFlop: toggles output on each trigger.
class FlipFlopNode : public FlowNode {
public:
    FlipFlopNode() {
        type = "FlipFlop";
        label = "FlipFlop";
        inputs.push_back({"trigger", PinType::Bool});
        outputs.push_back({"output", PinType::Bool});
        state_ = false;
    }
    void execute(FlowContext&) override {
        if (inputs[0].boolValue) {
            state_ = !state_;
        }
        outputs[0].boolValue = state_;
    }
    void reset() { state_ = false; }
private:
    bool state_ = false;
};

// Loop: repeats body N times. Has a "count" output for iteration tracking.
class LoopNode : public FlowNode {
public:
    LoopNode() {
        type = "Loop";
        label = "Loop";
        inputs.push_back({"iterations", PinType::Int});
        inputs.push_back({"trigger", PinType::Bool});
        outputs.push_back({"iteration", PinType::Int});
        outputs.push_back({"done", PinType::Bool});
        current_ = 0;
    }
    void execute(FlowContext&) override {
        if (inputs[1].boolValue) {
            current_ = 0;
        }
        int iters = inputs[0].intValue;
        outputs[0].intValue = current_;
        outputs[1].boolValue = (current_ >= iters);
        if (current_ < iters) ++current_;
    }
    void reset() { current_ = 0; }
private:
    int current_ = 0;
};

// Delay: outputs the input after "duration" seconds.
// Uses a simple accumulator — fires when accumulated time >= duration.
class DelayNode : public FlowNode {
public:
    DelayNode() {
        type = "Delay";
        label = "Delay";
        inputs.push_back({"trigger", PinType::Bool});
        inputs.push_back({"duration", PinType::Float});
        inputs.push_back({"time", PinType::Float});
        outputs.push_back({"trigger", PinType::Bool});
        accum_ = 0.0f;
        active_ = false;
    }
    void execute(FlowContext&) override {
        if (inputs[0].boolValue) {
            accum_ = 0.0f;
            active_ = true;
        }
        if (active_) {
            accum_ += inputs[2].floatValue;
            if (accum_ >= inputs[1].floatValue) {
                outputs[0].boolValue = true;
                active_ = false;
                accum_ = 0.0f;
            } else {
                outputs[0].boolValue = false;
            }
        } else {
            outputs[0].boolValue = false;
        }
    }
    void reset() { accum_ = 0.0f; active_ = false; }
private:
    float accum_ = 0.0f;
    bool active_ = false;
};

// ============================================================================
// Debug / Print node
// ============================================================================

// Print: logs a value/message to stdout.
class PrintNode : public FlowNode {
public:
    PrintNode() {
        type = "Print";
        label = "Print";
        inputs.push_back({"message", PinType::String});
        inputs.push_back({"value", PinType::Float});
    }
    void execute(FlowContext&) override {
        std::string msg = inputs[0].stringValue;
        if (!msg.empty()) {
            std::printf("[FM Flow] %s\n", msg.c_str());
        }
        std::printf("[FM Flow] value: %f\n", inputs[1].floatValue);
    }
};

// ============================================================================
// Array / List nodes
// ============================================================================

// Create Array: creates an empty array by name.
class CreateArrayNode : public FlowNode {
public:
    CreateArrayNode() {
        type = "CreateArray";
        label = "Create Array";
        inputs.push_back({"name", PinType::String});
    }
    void execute(FlowContext& ctx) override {
        std::string name = inputs[0].stringValue;
        if (name.empty()) name = "array";
        ctx.arrays[name] = std::vector<float>();
    }
};

// Push to Array: appends a value to an array.
class PushArrayNode : public FlowNode {
public:
    PushArrayNode() {
        type = "PushArray";
        label = "Push Array";
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"value", PinType::Float});
    }
    void execute(FlowContext& ctx) override {
        std::string name = inputs[0].stringValue;
        if (name.empty()) name = "array";
        ctx.arrays[name].push_back(inputs[1].floatValue);
    }
};

// Get Array Element: reads element at index.
class GetArrayNode : public FlowNode {
public:
    GetArrayNode() {
        type = "GetArray";
        label = "Get Array Element";
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"index", PinType::Int});
        outputs.push_back({"value", PinType::Float});
    }
    void execute(FlowContext& ctx) override {
        std::string name = inputs[0].stringValue;
        int idx = inputs[1].intValue;
        auto it = ctx.arrays.find(name);
        if (it != ctx.arrays.end() && idx >= 0 && idx < static_cast<int>(it->second.size())) {
            outputs[0].floatValue = it->second[static_cast<std::size_t>(idx)];
        } else {
            outputs[0].floatValue = 0.0f;
        }
    }
};

// Set Array Element: writes element at index.
class SetArrayNode : public FlowNode {
public:
    SetArrayNode() {
        type = "SetArray";
        label = "Set Array Element";
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"index", PinType::Int});
        inputs.push_back({"value", PinType::Float});
    }
    void execute(FlowContext& ctx) override {
        std::string name = inputs[0].stringValue;
        int idx = inputs[1].intValue;
        auto it = ctx.arrays.find(name);
        if (it != ctx.arrays.end() && idx >= 0 && idx < static_cast<int>(it->second.size())) {
            it->second[static_cast<std::size_t>(idx)] = inputs[2].floatValue;
        }
    }
};

// Array Length: returns the size of an array.
class ArrayLengthNode : public FlowNode {
public:
    ArrayLengthNode() {
        type = "ArrayLength";
        label = "Array Length";
        inputs.push_back({"name", PinType::String});
        outputs.push_back({"length", PinType::Int});
    }
    void execute(FlowContext& ctx) override {
        std::string name = inputs[0].stringValue;
        auto it = ctx.arrays.find(name);
        outputs[0].intValue = (it != ctx.arrays.end()) ? static_cast<int>(it->second.size()) : 0;
    }
};

// ============================================================================
// Type Conversion nodes
// ============================================================================

// ToInt: float -> int
class ToIntNode : public FlowNode {
public:
    ToIntNode() {
        type = "ToInt";
        label = "To Int";
        inputs.push_back({"value", PinType::Float});
        outputs.push_back({"result", PinType::Int});
    }
    void execute(FlowContext&) override {
        outputs[0].intValue = static_cast<int>(inputs[0].floatValue);
    }
};

// ToFloat: int -> float
class ToFloatNode : public FlowNode {
public:
    ToFloatNode() {
        type = "ToFloat";
        label = "To Float";
        inputs.push_back({"value", PinType::Int});
        outputs.push_back({"result", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue = static_cast<float>(inputs[0].intValue);
    }
};

// ToBool: float -> bool (non-zero = true)
class ToBoolNode : public FlowNode {
public:
    ToBoolNode() {
        type = "ToBool";
        label = "To Bool";
        inputs.push_back({"value", PinType::Float});
        outputs.push_back({"result", PinType::Bool});
    }
    void execute(FlowContext&) override {
        outputs[0].boolValue = inputs[0].floatValue != 0.0f;
    }
};

// ToBool from Int: int -> bool
class ToBoolIntNode : public FlowNode {
public:
    ToBoolIntNode() {
        type = "ToBoolInt";
        label = "To Bool (Int)";
        inputs.push_back({"value", PinType::Int});
        outputs.push_back({"result", PinType::Bool});
    }
    void execute(FlowContext&) override {
        outputs[0].boolValue = inputs[0].intValue != 0;
    }
};

// ToString: float -> string
class ToStringNode : public FlowNode {
public:
    ToStringNode() {
        type = "ToString";
        label = "To String";
        inputs.push_back({"value", PinType::Float});
        outputs.push_back({"result", PinType::String});
    }
    void execute(FlowContext&) override {
        outputs[0].stringValue = std::to_string(inputs[0].floatValue);
    }
};

// ToInt from Bool: bool -> int
class ToIntBoolNode : public FlowNode {
public:
    ToIntBoolNode() {
        type = "ToIntBool";
        label = "To Int (Bool)";
        inputs.push_back({"value", PinType::Bool});
        outputs.push_back({"result", PinType::Int});
    }
    void execute(FlowContext&) override {
        outputs[0].intValue = inputs[0].boolValue ? 1 : 0;
    }
};

// ToFloat from Bool: bool -> float
class ToFloatBoolNode : public FlowNode {
public:
    ToFloatBoolNode() {
        type = "ToFloatBool";
        label = "To Float (Bool)";
        inputs.push_back({"value", PinType::Bool});
        outputs.push_back({"result", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue = inputs[0].boolValue ? 1.0f : 0.0f;
    }
};

// ============================================================================
// Execution-flow nodes (exec pins). Ported from Godot VisualScript
// (godot-visual-script, MIT): visual_script_flow_control.cpp —
// VisualScriptCondition, VisualScriptSequence, VisualScriptIterator,
// VisualScriptWhile — plus Blueprint-style Event / DoOnce / FlipFlop /
// Print / SetVariable nodes. Pin layout: exec input first, then data.
// ============================================================================

// Event: entry point of an exec chain. Fired by FlowExecutor::fireEvent
// when its "name" input (unconnected default) matches, e.g. "Start"/"Tick".
class EventNode : public FlowNode {
public:
    explicit EventNode(const std::string& eventName = "Start") {
        type = "Event";
        label = "Event";
        inputs.push_back({"name", PinType::String});
        inputs[0].stringValue = eventName;
        outputs.push_back({"then", PinType::Exec});
        outputs.push_back({"delta", PinType::Float});
        outputs.push_back({"payload", PinType::Float});  // EmitEvent payload
    }
    const std::string& eventName() const { return inputs[0].stringValue; }
    bool handlesEvent(const std::string& name) const override { return !inputs.empty() && inputs[0].stringValue == name; }
    void execute(FlowContext& ctx) override {
        outputs[1].floatValue = ctx.delta;
        if (outputs.size() > 2) outputs[2].floatValue = ctx.eventPayload;
    }
};

// Branch with exec pins — VisualScriptCondition::step: true/false are
// pushed so "done" fires after the taken branch completes.
class ExecBranchNode : public FlowNode {
public:
    ExecBranchNode() {
        type = "ExecBranch";
        label = "Branch";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"condition", PinType::Bool});
        outputs.push_back({"true", PinType::Exec});
        outputs.push_back({"false", PinType::Exec});
        outputs.push_back({"done", PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext&, StartMode mode) override {
        if (mode == kContinueSequence) return 2;
        return (inputs[1].boolValue ? 0 : 1) | kStepPushStack;
    }
};

// Sequence — VisualScriptSequence::step: fires then 0..N-1 in order, each
// after the previous branch has fully finished.
class ExecSequenceNode : public FlowNode {
public:
    explicit ExecSequenceNode(int steps = 3) {
        type = "ExecSequence";
        label = "Sequence";
        inputs.push_back({"exec", PinType::Exec});
        for (int i = 0; i < steps; ++i)
            outputs.push_back({"then " + std::to_string(i), PinType::Exec});
        outputs.push_back({"index", PinType::Int});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext&, StartMode mode) override {
        const int steps = execOutputCount();
        if (steps == 0) return kNoOutput;
        if (mode == kBeginSequence) current_ = 0;
        const int s = current_;
        outputs.back().intValue = s;
        if (s + 1 >= steps) return s;          // last one: no push
        current_ = s + 1;
        return s | kStepPushStack;
    }
    void resetState() override { current_ = 0; }
private:
    int current_ = 0;  // VisualScript working memory [0]
};

// For loop over [first, last] inclusive (Blueprint ForLoop) — iteration
// protocol of VisualScriptIterator: body is pushed, completed is not.
class ForLoopNode : public FlowNode {
public:
    ForLoopNode() {
        type = "ForLoop";
        label = "For Loop";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"first", PinType::Int});
        inputs.push_back({"last", PinType::Int});
        // Orchestrator for_loop: wiring the body back into "break" stops
        // the loop and fires "aborted" instead of "completed".
        inputs.push_back({"break", PinType::Exec});
        outputs.push_back({"body", PinType::Exec});
        outputs.push_back({"completed", PinType::Exec});
        outputs.push_back({"index", PinType::Int});
        outputs.push_back({"aborted", PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext& ctx, StartMode mode) override {
        if (ctx.execInput == 1) return 2;  // break -> aborted (exec output #2)
        if (mode == kBeginSequence) current_ = inputs[1].intValue;
        else ++current_;
        if (current_ > inputs[2].intValue) return 1;  // completed
        outputs[2].intValue = current_;
        return 0 | kStepPushStack;                    // body, come back
    }
    void resetState() override { current_ = 0; }
private:
    int current_ = 0;
};

// While loop — VisualScriptWhile::step. The condition is re-pulled every
// time the node is stepped, so it observes changes made by the body.
class WhileLoopNode : public FlowNode {
public:
    WhileLoopNode() {
        type = "WhileLoop";
        label = "While Loop";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"condition", PinType::Bool});
        outputs.push_back({"body", PinType::Exec});
        outputs.push_back({"completed", PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext&, StartMode) override {
        return inputs[1].boolValue ? (0 | kStepPushStack) : 1;
    }
};

// DoOnce: fires "then" the first time only, until "reset" is true.
class ExecDoOnceNode : public FlowNode {
public:
    ExecDoOnceNode() {
        type = "ExecDoOnce";
        label = "Do Once";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"reset", PinType::Bool});
        outputs.push_back({"then", PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext&, StartMode) override {
        if (inputs[1].boolValue) done_ = false;
        if (done_) return kNoOutput;
        done_ = true;
        return 0;
    }
    void resetState() override { done_ = false; }
private:
    bool done_ = false;
};

// FlipFlop: alternates between A and B on each execution.
class ExecFlipFlopNode : public FlowNode {
public:
    ExecFlipFlopNode() {
        type = "ExecFlipFlop";
        label = "Flip Flop";
        inputs.push_back({"exec", PinType::Exec});
        outputs.push_back({"A", PinType::Exec});
        outputs.push_back({"B", PinType::Exec});
        outputs.push_back({"isA", PinType::Bool});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext&, StartMode) override {
        isA_ = !isA_;
        outputs[2].boolValue = isA_;
        return isA_ ? 0 : 1;
    }
    void resetState() override { isA_ = false; }
private:
    bool isA_ = false;
};

// Print with exec pins: appends to ctx.log (and stdout when ctx.echoLog).
class ExecPrintNode : public FlowNode {
public:
    ExecPrintNode() {
        type = "ExecPrint";
        label = "Print";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"message", PinType::String});
        outputs.push_back({"then", PinType::Exec});
    }
    void execute(FlowContext& ctx) override {
        ctx.log.push_back(inputs[1].stringValue);
        if (ctx.echoLog) std::printf("[FM Flow] %s\n", inputs[1].stringValue.c_str());
    }
};

// Set a float blackboard variable, in exec order.
class ExecSetVariableNode : public FlowNode {
public:
    ExecSetVariableNode() {
        type = "ExecSetVariable";
        label = "Set Variable";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"value", PinType::Float});
        outputs.push_back({"then", PinType::Exec});
        outputs.push_back({"value", PinType::Float});
    }
    void execute(FlowContext& ctx) override {
        ctx.blackboard.setFloat(inputs[1].stringValue, inputs[2].floatValue);
        outputs[1].floatValue = inputs[2].floatValue;
    }
};

// Pure helper: int/float to string (for Print messages).
class FormatNumberNode : public FlowNode {
public:
    FormatNumberNode() {
        type = "FormatNumber";
        label = "Format Number";
        inputs.push_back({"prefix", PinType::String});
        inputs.push_back({"value", PinType::Float});
        outputs.push_back({"text", PinType::String});
    }
    void execute(FlowContext&) override {
        float v = inputs[1].floatValue;
        std::string num = (v == static_cast<float>(static_cast<long long>(v)))
                              ? std::to_string(static_cast<long long>(v))
                              : std::to_string(v);
        outputs[0].stringValue = inputs[0].stringValue + num;
    }
};

// ============================================================================
// Nodes ported from Orchestrator (CraterCrash/godot-orchestrator, Apache-2.0,
// src/orchestration/nodes/*): for_each, switch, select, chance, random,
// delay, emit_signal, reroute, comment, compose/decompose, variables.
// ============================================================================

// For Each over a context array (ctx.arrays[name]); "break" -> "aborted".
class ForEachNode : public FlowNode {
public:
    ForEachNode() {
        type = "ForEach";
        label = "For Each";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"array", PinType::String});
        inputs.push_back({"break", PinType::Exec});
        outputs.push_back({"body", PinType::Exec});
        outputs.push_back({"completed", PinType::Exec});
        outputs.push_back({"element", PinType::Float});
        outputs.push_back({"index", PinType::Int});
        outputs.push_back({"aborted", PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext& ctx, StartMode mode) override {
        if (ctx.execInput == 1) return 2;
        if (mode == kBeginSequence) index_ = 0;
        else ++index_;
        auto it = ctx.arrays.find(inputs[1].stringValue);
        // Size re-read every iteration: the body may push/pop elements.
        if (it == ctx.arrays.end() || index_ >= static_cast<int>(it->second.size())) return 1;
        outputs[2].floatValue = it->second[static_cast<std::size_t>(index_)];
        outputs[3].intValue = index_;
        return 0 | kStepPushStack;
    }
    void resetState() override { index_ = 0; }
private:
    int index_ = 0;
};

// Switch on an int (Orchestrator switch_integer): exec output 0 = default,
// output k = case value params["cases"][k-1]. addCase() appends a case.
class SwitchIntNode : public FlowNode {
public:
    explicit SwitchIntNode(const std::vector<int>& cases = {0, 1, 2}) {
        type = "SwitchInt";
        label = "Switch on Int";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"value", PinType::Int});
        outputs.push_back({"default", PinType::Exec});
        params = JsonValue::makeObject({{"cases", JsonValue::makeArray({})}});
        for (int c : cases) addCase(c);
    }
    void addCase(int v) {
        std::vector<JsonValue> arr = casesArray();
        arr.push_back(JsonValue::makeNumber(v));
        params = JsonValue::makeObject({{"cases", JsonValue::makeArray(std::move(arr))}});
        outputs.push_back({std::to_string(v), PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext&, StartMode) override {
        const auto arr = casesArray();
        for (std::size_t k = 0; k < arr.size(); ++k)
            if (static_cast<int>(arr[k].asNumber()) == inputs[1].intValue &&
                static_cast<int>(k) + 1 < execOutputCount())
                return static_cast<int>(k) + 1;
        return 0;
    }
private:
    std::vector<JsonValue> casesArray() const {
        const JsonValue* c = params.type() == JsonValue::Type::Object ? params.find("cases") : nullptr;
        return c && c->type() == JsonValue::Type::Array ? c->asArray() : std::vector<JsonValue>{};
    }
};

// Switch on a string (Orchestrator switch_string).
class SwitchStringNode : public FlowNode {
public:
    explicit SwitchStringNode(const std::vector<std::string>& cases = {}) {
        type = "SwitchString";
        label = "Switch on String";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"value", PinType::String});
        outputs.push_back({"default", PinType::Exec});
        params = JsonValue::makeObject({{"cases", JsonValue::makeArray({})}});
        for (const auto& c : cases) addCase(c);
    }
    void addCase(const std::string& v) {
        std::vector<JsonValue> arr = casesArray();
        arr.push_back(JsonValue::makeString(v));
        params = JsonValue::makeObject({{"cases", JsonValue::makeArray(std::move(arr))}});
        outputs.push_back({v, PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext&, StartMode) override {
        const auto arr = casesArray();
        for (std::size_t k = 0; k < arr.size(); ++k)
            if (arr[k].asString() == inputs[1].stringValue && static_cast<int>(k) + 1 < execOutputCount())
                return static_cast<int>(k) + 1;
        return 0;
    }
private:
    std::vector<JsonValue> casesArray() const {
        const JsonValue* c = params.type() == JsonValue::Type::Object ? params.find("cases") : nullptr;
        return c && c->type() == JsonValue::Type::Array ? c->asArray() : std::vector<JsonValue>{};
    }
};

// Select (Orchestrator select): pure, wildcard-typed a/b chosen by pick_a.
class SelectNode : public FlowNode {
public:
    SelectNode() {
        type = "Select";
        label = "Select";
        inputs.push_back({"a", PinType::Any});
        inputs.push_back({"b", PinType::Any});
        inputs.push_back({"pick_a", PinType::Bool});
        outputs.push_back({"result", PinType::Any});
    }
    void execute(FlowContext&) override {
        copyPinValue(inputs[2].boolValue ? inputs[0] : inputs[1], outputs[0]);
    }
};

// Chance (Orchestrator chance): "within" with probability percent/100.
class ChanceNode : public FlowNode {
public:
    ChanceNode() {
        type = "Chance";
        label = "Chance";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"percent", PinType::Float});
        inputs[1].floatValue = 50.0f;
        outputs.push_back({"within", PinType::Exec});
        outputs.push_back({"outside", PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext& ctx, StartMode) override {
        return ctx.random01() * 100.0f < inputs[1].floatValue ? 0 : 1;
    }
};

// Random (Orchestrator random): fires one of N exec outputs uniformly.
class RandomExecNode : public FlowNode {
public:
    explicit RandomExecNode(int possibilities = 2) {
        type = "RandomExec";
        label = "Random";
        inputs.push_back({"exec", PinType::Exec});
        for (int i = 0; i < possibilities; ++i)
            outputs.push_back({"out " + std::to_string(i), PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext& ctx, StartMode) override {
        const int n = execOutputCount();
        if (n == 0) return kNoOutput;
        int k = static_cast<int>(ctx.random01() * static_cast<float>(n));
        return k >= n ? n - 1 : k;
    }
};

// Latent Delay (Orchestrator delay / Blueprint Delay): "then" fires after
// `duration` seconds of FlowExecutor::tick(). Retriggering while pending is
// ignored, as in Blueprints.
class ExecDelayNode : public FlowNode {
public:
    ExecDelayNode() {
        type = "ExecDelay";
        label = "Delay";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"duration", PinType::Float});
        inputs[1].floatValue = 1.0f;
        outputs.push_back({"then", PinType::Exec});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext& ctx, StartMode mode) override {
        if (mode == kResumeYield) { pending_ = false; return 0; }
        if (pending_) return kNoOutput;
        pending_ = true;
        ctx.yieldSeconds = inputs[1].floatValue;
        return kStepYield;
    }
    void resetState() override { pending_ = false; }
    bool pending() const { return pending_; }
private:
    bool pending_ = false;
};

// Emit a custom event (Orchestrator emit_signal / Blueprint custom event
// call): synchronously runs every Event node with that name, passing
// `payload`, then continues.
class EmitEventNode : public FlowNode {
public:
    EmitEventNode() {
        type = "EmitEvent";
        label = "Emit Event";
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"name", PinType::String});
        inputs.push_back({"payload", PinType::Float});
        outputs.push_back({"then", PinType::Exec});
    }
    void execute(FlowContext& ctx) override {
        if (!ctx.emitEvent) {
            ctx.error = "EmitEvent needs FlowExecutor::runFrom/fireEvent";
            return;
        }
        ctx.emitEvent(inputs[1].stringValue, inputs[2].floatValue);
    }
};

// Reroute knots (Orchestrator reroute, LiteGraph Reroute).
class RerouteNode : public FlowNode {
public:
    RerouteNode() {
        type = "Reroute";
        label = "Reroute";
        inputs.push_back({"in", PinType::Any});
        outputs.push_back({"out", PinType::Any});
    }
    void execute(FlowContext&) override { copyPinValue(inputs[0], outputs[0]); }
};
class ExecRerouteNode : public FlowNode {
public:
    ExecRerouteNode() {
        type = "ExecReroute";
        label = "Reroute";
        inputs.push_back({"exec", PinType::Exec});
        outputs.push_back({"then", PinType::Exec});
    }
    void execute(FlowContext&) override {}
};

// Comment box (Orchestrator comment, LiteGraph group): no pins, never runs;
// text in params["text"], area = position/size.
class CommentNode : public FlowNode {
public:
    explicit CommentNode(const std::string& text = "") {
        type = "Comment";
        label = "Comment";
        setText(text);
    }
    void setText(const std::string& t) { params = JsonValue::makeObject({{"text", JsonValue::makeString(t)}}); }
    std::string text() const {
        const JsonValue* t = params.type() == JsonValue::Type::Object ? params.find("text") : nullptr;
        return t ? t->asString() : std::string();
    }
    void execute(FlowContext&) override {}
};

// Compose / decompose (Orchestrator compose.cpp / decompose.cpp).
class MakeVec3Node : public FlowNode {
public:
    MakeVec3Node() {
        type = "MakeVec3"; label = "Make Vec3";
        inputs.push_back({"x", PinType::Float});
        inputs.push_back({"y", PinType::Float});
        inputs.push_back({"z", PinType::Float});
        outputs.push_back({"value", PinType::Vec3});
    }
    void execute(FlowContext&) override {
        outputs[0].vec3Value = Vec3(inputs[0].floatValue, inputs[1].floatValue, inputs[2].floatValue);
    }
};
class BreakVec3Node : public FlowNode {
public:
    BreakVec3Node() {
        type = "BreakVec3"; label = "Break Vec3";
        inputs.push_back({"value", PinType::Vec3});
        outputs.push_back({"x", PinType::Float});
        outputs.push_back({"y", PinType::Float});
        outputs.push_back({"z", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue = inputs[0].vec3Value.x;
        outputs[1].floatValue = inputs[0].vec3Value.y;
        outputs[2].floatValue = inputs[0].vec3Value.z;
    }
};
class MakeVec2Node : public FlowNode {
public:
    MakeVec2Node() {
        type = "MakeVec2"; label = "Make Vec2";
        inputs.push_back({"x", PinType::Float});
        inputs.push_back({"y", PinType::Float});
        outputs.push_back({"value", PinType::Vec2});
    }
    void execute(FlowContext&) override { outputs[0].vec2Value = Vec2{inputs[0].floatValue, inputs[1].floatValue}; }
};
class BreakVec2Node : public FlowNode {
public:
    BreakVec2Node() {
        type = "BreakVec2"; label = "Break Vec2";
        inputs.push_back({"value", PinType::Vec2});
        outputs.push_back({"x", PinType::Float});
        outputs.push_back({"y", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue = inputs[0].vec2Value.x;
        outputs[1].floatValue = inputs[0].vec2Value.y;
    }
};

// Typed graph-variable access (Orchestrator variable_get / variable_set):
// the value pin takes the variable's declared type from params["type"].
class GetVarNode : public FlowNode {
public:
    explicit GetVarNode(const std::string& name = "", PinType t = PinType::Float) {
        type = "GetVar"; label = "Get " + name;
        inputs.push_back({"name", PinType::String});
        inputs[0].stringValue = name;
        outputs.push_back({"value", t});
    }
    void execute(FlowContext& ctx) override {
        const std::string& k = inputs[0].stringValue;
        FlowPin& o = outputs[0];
        const auto& bb = ctx.blackboard;
        switch (o.type) {
        case PinType::Float:  o.floatValue = bb.getFloat(k); break;
        case PinType::Int:    o.intValue = bb.getInt(k); break;
        case PinType::Bool:   o.boolValue = bb.getBool(k); break;
        case PinType::String: o.stringValue = bb.getString(k); break;
        case PinType::Vec2:   o.vec2Value = bb.getVec2(k); break;
        case PinType::Vec3:   o.vec3Value = bb.getVec3(k); break;
        case PinType::Vec4:   o.vec4Value = bb.getVec4(k); break;
        default: break;
        }
    }
};
class SetVarNode : public FlowNode {
public:
    explicit SetVarNode(const std::string& name = "", PinType t = PinType::Float) {
        type = "SetVar"; label = "Set " + name;
        inputs.push_back({"exec", PinType::Exec});
        inputs.push_back({"name", PinType::String});
        inputs[1].stringValue = name;
        inputs.push_back({"value", t});
        outputs.push_back({"then", PinType::Exec});
        outputs.push_back({"value", t});
    }
    void execute(FlowContext& ctx) override {
        ctx.blackboard.setFromPin(inputs[1].stringValue, inputs[2]);
        copyPinValue(inputs[2], outputs[1]);
    }
};

// Creates a node of the given type: built-in Flow nodes first, then the
// registry. Returns nullptr for unknown types.
inline std::unique_ptr<FlowNode> createFlowNode(const std::string& type) {
    if (type == "SetPosition")       return std::make_unique<SetPositionNode>();
    if (type == "SetVelocity")      return std::make_unique<SetVelocityNode>();
    if (type == "CreateObject")     return std::make_unique<CreateObjectNode>();
    if (type == "Add")              return std::make_unique<AddNode>();
    if (type == "Multiply")         return std::make_unique<MultiplyNode>();
    if (type == "If")               return std::make_unique<IfNode>();
    if (type == "AddVector")        return std::make_unique<AddVectorNode>();
    if (type == "SubtractVector")   return std::make_unique<SubtractVectorNode>();
    if (type == "MultiplyVector")   return std::make_unique<MultiplyVectorNode>();
    if (type == "LengthVector")     return std::make_unique<LengthVectorNode>();
    if (type == "Branch")           return std::make_unique<BranchNode>();
    if (type == "Gate")             return std::make_unique<GateNode>();
    if (type == "SetVariable")      return std::make_unique<SetVariableNode>();
    if (type == "GetVariable")      return std::make_unique<GetVariableNode>();
    if (type == "SetBool")          return std::make_unique<SetBoolNode>();
    if (type == "GetBool")          return std::make_unique<GetBoolNode>();
    if (type == "SetString")        return std::make_unique<SetStringNode>();
    if (type == "GetString")        return std::make_unique<GetStringNode>();
    if (type == "SetVec3")          return std::make_unique<SetVec3Node>();
    if (type == "GetVec3")          return std::make_unique<GetVec3Node>();
    if (type == "Compare")          return std::make_unique<CompareNode>();
    if (type == "And")              return std::make_unique<AndNode>();
    if (type == "Or")               return std::make_unique<OrNode>();
    if (type == "Not")              return std::make_unique<NotNode>();
    if (type == "Sequence")         return std::make_unique<SequenceNode>();
    if (type == "DoOnce")           return std::make_unique<DoOnceNode>();
    if (type == "FlipFlop")         return std::make_unique<FlipFlopNode>();
    if (type == "Loop")             return std::make_unique<LoopNode>();
    if (type == "Delay")            return std::make_unique<DelayNode>();
    if (type == "Print")            return std::make_unique<PrintNode>();
    if (type == "CreateArray")      return std::make_unique<CreateArrayNode>();
    if (type == "PushArray")        return std::make_unique<PushArrayNode>();
    if (type == "GetArray")         return std::make_unique<GetArrayNode>();
    if (type == "SetArray")         return std::make_unique<SetArrayNode>();
    if (type == "ArrayLength")      return std::make_unique<ArrayLengthNode>();
    if (type == "ToInt")            return std::make_unique<ToIntNode>();
    if (type == "ToFloat")          return std::make_unique<ToFloatNode>();
    if (type == "ToBool")           return std::make_unique<ToBoolNode>();
    if (type == "ToBoolInt")        return std::make_unique<ToBoolIntNode>();
    if (type == "ToString")         return std::make_unique<ToStringNode>();
    if (type == "ToIntBool")       return std::make_unique<ToIntBoolNode>();
    if (type == "ToFloatBool")     return std::make_unique<ToFloatBoolNode>();
    if (type == "Event")            return std::make_unique<EventNode>();
    if (type == "ExecBranch")       return std::make_unique<ExecBranchNode>();
    if (type == "ExecSequence")     return std::make_unique<ExecSequenceNode>();
    if (type == "ForLoop")          return std::make_unique<ForLoopNode>();
    if (type == "WhileLoop")        return std::make_unique<WhileLoopNode>();
    if (type == "ExecDoOnce")       return std::make_unique<ExecDoOnceNode>();
    if (type == "ExecFlipFlop")     return std::make_unique<ExecFlipFlopNode>();
    if (type == "ExecPrint")        return std::make_unique<ExecPrintNode>();
    if (type == "ExecSetVariable")  return std::make_unique<ExecSetVariableNode>();
    if (type == "FormatNumber")     return std::make_unique<FormatNumberNode>();
    if (type == "ForEach")          return std::make_unique<ForEachNode>();
    if (type == "SwitchInt")        return std::make_unique<SwitchIntNode>();
    if (type == "SwitchString")     return std::make_unique<SwitchStringNode>();
    if (type == "Select")           return std::make_unique<SelectNode>();
    if (type == "Chance")           return std::make_unique<ChanceNode>();
    if (type == "RandomExec")       return std::make_unique<RandomExecNode>();
    if (type == "ExecDelay")        return std::make_unique<ExecDelayNode>();
    if (type == "EmitEvent")        return std::make_unique<EmitEventNode>();
    if (type == "Reroute")          return std::make_unique<RerouteNode>();
    if (type == "ExecReroute")      return std::make_unique<ExecRerouteNode>();
    if (type == "Comment")          return std::make_unique<CommentNode>();
    if (type == "MakeVec3")         return std::make_unique<MakeVec3Node>();
    if (type == "BreakVec3")        return std::make_unique<BreakVec3Node>();
    if (type == "MakeVec2")         return std::make_unique<MakeVec2Node>();
    if (type == "BreakVec2")        return std::make_unique<BreakVec2Node>();
    if (type == "GetVar")           return std::make_unique<GetVarNode>();
    if (type == "SetVar")           return std::make_unique<SetVarNode>();
    if (auto fn = createFlowFunctionNode(type)) return fn;

    auto it = flowNodeRegistry().find(type);
    if (it != flowNodeRegistry().end())
        return it->second();

    return nullptr;
}

// Every creatable node type: the built-ins handled by createFlowNode plus
// everything in flowNodeRegistry() (Godot ClassDB::get_class_list — used by
// the doc generator and the editor's node palette). Sorted, unique.
inline std::vector<std::string> flowNodeTypeNames() {
    static const char* const kBuiltin[] = {
        "CallFunction",
        "FunctionEntry",
        "FunctionResult",
        "SetPosition",
        "SetVelocity",
        "CreateObject",
        "Add",
        "Multiply",
        "If",
        "AddVector",
        "SubtractVector",
        "MultiplyVector",
        "LengthVector",
        "Branch",
        "Gate",
        "SetVariable",
        "GetVariable",
        "SetBool",
        "GetBool",
        "SetString",
        "GetString",
        "SetVec3",
        "GetVec3",
        "Compare",
        "And",
        "Or",
        "Not",
        "Sequence",
        "DoOnce",
        "FlipFlop",
        "Loop",
        "Delay",
        "Print",
        "CreateArray",
        "PushArray",
        "GetArray",
        "SetArray",
        "ArrayLength",
        "ToInt",
        "ToFloat",
        "ToBool",
        "ToBoolInt",
        "ToString",
        "ToIntBool",
        "ToFloatBool",
        "Event",
        "ExecBranch",
        "ExecSequence",
        "ForLoop",
        "WhileLoop",
        "ExecDoOnce",
        "ExecFlipFlop",
        "ExecPrint",
        "ExecSetVariable",
        "FormatNumber",
        "ForEach",
        "SwitchInt",
        "SwitchString",
        "Select",
        "Chance",
        "RandomExec",
        "ExecDelay",
        "EmitEvent",
        "Reroute",
        "ExecReroute",
        "Comment",
        "MakeVec3",
        "BreakVec3",
        "MakeVec2",
        "BreakVec2",
        "GetVar",
        "SetVar"};
    std::vector<std::string> out(std::begin(kBuiltin), std::end(kBuiltin));
    for (const auto& [name, f] : flowNodeRegistry()) out.push_back(name);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

// ============================================================================
// Implementation
// ============================================================================

inline std::vector<int> FlowExecutor::topologicalSort(const FlowGraph& graph) {
    // Build adjacency: node -> set of nodes that depend on it (its wires' targets).
    std::vector<std::unordered_set<int>> adj(graph.nodeCount());
    std::vector<int> inDegree(graph.nodeCount(), 0);
    for (const auto& w : graph.wires()) {
        // Orphaned wires carry nothing, so they impose no order (and cannot
        // create a cycle).
        if (w.sourceNode >= 0 && w.targetNode >= 0 && w.sourceNode != w.targetNode &&
            flowWireLive(w, graph.node(w.sourceNode), graph.node(w.targetNode))) {
            if (adj[w.sourceNode].insert(w.targetNode).second) ++inDegree[w.targetNode];
        }
    }

    // Kahn's algorithm
    std::vector<int> order;
    order.reserve(graph.nodeCount());
    std::vector<int> queue;
    for (int i = 0; i < graph.nodeCount(); ++i)
        if (inDegree[i] == 0) queue.push_back(i);

    for (std::size_t qIdx = 0; qIdx < queue.size(); ++qIdx) {
        int n = queue[qIdx];
        order.push_back(n);
        for (int dep : adj[n]) {
            --inDegree[dep];
            if (inDegree[dep] == 0) queue.push_back(dep);
        }
    }

    return order;
}

inline bool FlowExecutor::hasCycle(const FlowGraph& graph) {
    return topologicalSort(graph).size() != static_cast<std::size_t>(graph.nodeCount());
}

inline void FlowExecutor::reset(FlowGraph& graph) {
    for (int i = 0; i < graph.nodeCount(); ++i) {
        FlowNode* n = graph.node(i);
        if (!n) continue;
        if (n->type == "Sequence")   static_cast<SequenceNode*>(n)->reset();
        if (n->type == "DoOnce")     static_cast<DoOnceNode*>(n)->reset();
        if (n->type == "FlipFlop")   static_cast<FlipFlopNode*>(n)->reset();
        if (n->type == "Loop")       static_cast<LoopNode*>(n)->reset();
        if (n->type == "Delay")      static_cast<DelayNode*>(n)->reset();
        n->resetState();
    }
    latent_.clear();
    paused_ = false;
    pauseNext_ = false;
}

inline bool FlowExecutor::execute(FlowGraph& graph, FlowContext& ctx) {
    // Data-flow evaluation can call pure functions: make this graph's
    // function definitions visible unless a caller already installed some.
    struct LibraryScope {
        FlowContext& c; bool set;
        LibraryScope(FlowContext& cc, FlowGraph& g) : c(cc), set(cc.functionLibrary == nullptr) {
            if (set) c.functionLibrary = &g;
        }
        ~LibraryScope() { if (set) c.functionLibrary = nullptr; }
    } libraryScope(ctx, graph);
    auto order = topologicalSort(graph);
    if (order.size() != static_cast<std::size_t>(graph.nodeCount()))
        return false; // cycle

    // Incoming wires per node, built once: the old loop scanned every wire
    // for every node twice (O(N*W)); LiteGraph keeps per-slot link lists.
    const int count = graph.nodeCount();
    std::vector<std::vector<int>> incoming(static_cast<std::size_t>(count));
    const auto& wires = graph.wires();
    for (int wi = 0; wi < static_cast<int>(wires.size()); ++wi) {
        const FlowWire& w = wires[wi];
        if (w.targetNode >= 0 && w.targetNode < count && w.sourceNode >= 0 && w.sourceNode < count)
            incoming[w.targetNode].push_back(wi);
    }

    // A node is skipped when it is fed by a closed Gate, or by any skipped
    // node. Previously only DIRECT children of a closed Gate were skipped;
    // grandchildren still ran on stale inputs.
    std::vector<bool> skipped(static_cast<std::size_t>(count), false);

    for (int idx : order) {
        FlowNode* n = graph.node(idx);
        if (!n) continue;

        bool isGated = false;
        for (int wi : incoming[idx]) {
            const FlowWire& w = wires[wi];
            if (skipped[w.sourceNode]) { isGated = true; break; }
            FlowNode* src = graph.node(w.sourceNode);
            if (src && src->type == "Gate" && !src->inputs.empty() && !src->inputs[0].boolValue) {
                isGated = true;
                break;
            }
        }
        if (isGated) {
            skipped[idx] = true;
            continue;
        }
        // LiteGraph NEVER mode: not executed; downstream nodes still run and
        // read this node's last outputs.
        if (n->mode == FlowNode::Mode::Disabled) continue;

        // Propagate wire values into this node's inputs.
        for (int wi : incoming[idx]) {
            const FlowWire& w = wires[wi];
            FlowNode* src = graph.node(w.sourceNode);
            if (!src) continue;
            FlowPin* out = (w.sourcePin >= 0 && w.sourcePin < static_cast<int>(src->outputs.size()))
                               ? &src->outputs[w.sourcePin] : nullptr;
            FlowPin* in = (w.targetPin >= 0 && w.targetPin < static_cast<int>(n->inputs.size()))
                              ? &n->inputs[w.targetPin] : nullptr;
            const PinType ot = w.sourceComp >= 0 ? PinType::Float : (out ? out->type : PinType::None);
            const PinType it = w.targetComp >= 0 ? PinType::Float : (in ? in->type : PinType::None);
            if (out && in && out->type != PinType::Exec && !out->orphaned && !in->orphaned &&
                FlowGraph::pinTypesCompatible(ot, it)) {
                copyWireValue(w, *out, *in);
            }
        }
        if (n->mode == FlowNode::Mode::Bypass) applyBypass(*n);
        else n->execute(ctx);
    }
    return true;
}

// Fallback node for unknown types: executes as a no-op.
class NullNode : public FlowNode {
public:
    NullNode() { type = "Null"; label = "Null"; }
    void execute(FlowContext&) override {}
};

// ============================================================================
// Node reconstruction — port of Orchestrator OScriptNode::reconstruct_node
// (save old pins -> allocate new pins -> rewire by name/position -> restore
// split pins -> post_reconstruct) with Unreal's orphaned-pin behaviour for
// wires that no longer fit.
// ============================================================================
inline FlowGraph::ReconstructReport FlowGraph::reconstructNode(int index, std::vector<FlowPin> newInputs,
                                                               std::vector<FlowPin> newOutputs,
                                                               const ReconstructOptions& opt) {
    ReconstructReport rep;
    FlowNode* n = node(index);
    if (!n) { rep.messages.push_back("invalid node index " + std::to_string(index)); return rep; }
    // Re-entrancy guard (Orchestrator _reconstructing): a hook that
    // reconstructs again while we are mid-way would see half-moved wires.
    if (reconstructing_) { rep.messages.push_back("reconstruction already in progress"); return rep; }
    reconstructing_ = true;

    for (auto& p : newInputs) { p.orphaned = false; if (!pinTypeIsComposite(p.type)) p.split = false; }
    for (auto& p : newOutputs) { p.orphaned = false; if (!pinTypeIsComposite(p.type)) p.split = false; }
    const std::vector<FlowPin> oldIn = n->inputs, oldOut = n->outputs;
    const bool byPos = opt.byPosition || n->rewirePinsByPosition();

    // Old pin -> new pin. Live pins match by name (or position); orphaned
    // pins match by name only, which "heals" them when the pin comes back.
    auto mapPins = [&](const std::vector<FlowPin>& olds, const std::vector<FlowPin>& news) {
        std::vector<int> map(olds.size(), -1);
        std::vector<char> used(news.size(), 0);
        int pos = 0;
        for (int i = 0; i < static_cast<int>(olds.size()); ++i) {
            if (olds[i].orphaned) continue;
            if (byPos) {
                if (pos < static_cast<int>(news.size())) { map[i] = pos; used[pos] = 1; }
                ++pos;
                continue;
            }
            for (int j = 0; j < static_cast<int>(news.size()); ++j)
                if (!used[j] && news[j].name == olds[i].name) { map[i] = j; used[j] = 1; break; }
        }
        // An orphan may share its pin with a live old pin (both wires can
        // fit: several wires per output, or the live one was unwired); the
        // single-source / single-target rules are enforced when rewiring.
        for (int i = 0; i < static_cast<int>(olds.size()); ++i) {
            if (!olds[i].orphaned) continue;
            for (int j = 0; j < static_cast<int>(news.size()); ++j)
                if (news[j].name == olds[i].name) { map[i] = j; break; }
        }
        return map;
    };
    const std::vector<int> inMap = mapPins(oldIn, newInputs);
    const std::vector<int> outMap = mapPins(oldOut, newOutputs);

    // Defaults (rewire_old_pins_to_new_pins) and split state
    // (_restore_split_pin: re-split when the new type is still composite).
    for (int i = 0; i < static_cast<int>(oldIn.size()); ++i) {
        if (inMap[i] < 0) continue;
        FlowPin& np = newInputs[inMap[i]];
        if (opt.keepDefaults && oldIn[i].type != PinType::Exec) convertPinValue(oldIn[i], np);
        if (oldIn[i].split && pinTypeIsComposite(np.type)) { np.split = true; ++rep.splitRestored; }
    }
    for (int i = 0; i < static_cast<int>(oldOut.size()); ++i) {
        if (outMap[i] < 0) continue;
        FlowPin& np = newOutputs[outMap[i]];
        if (oldOut[i].split && pinTypeIsComposite(np.type)) { np.split = true; ++rep.splitRestored; }
    }

    n->inputs = std::move(newInputs);
    n->outputs = std::move(newOutputs);
    std::map<int, int> orphanIn, orphanOut;  // old pin -> orphan pin index
    std::vector<FlowWire> dropped;
    std::vector<FlowWire> keep;
    keep.reserve(wires_.size());

    auto describe = [&](const FlowWire& w) {
        const FlowNode* s = node(w.sourceNode);
        const FlowNode* t = node(w.targetNode);
        return (s ? s->label : std::string("?")) + " -> " + (t ? t->label : std::string("?"));
    };

    // Each wire is re-validated against the NEW layout (types, split
    // rules, node veto hooks) with canLink(). Wires on live old pins go
    // first; wires on orphaned old pins then heal only into slots that are
    // still free (a data input / input component takes one source, an exec
    // output drives one target).
    enum Fate { kKeep, kMove, kOrphan, kDrop };
    std::vector<Fate> fate(wires_.size(), kKeep);
    std::vector<FlowWire> moved(wires_);
    std::vector<std::string> why(wires_.size());
    auto slotTaken = [&](const FlowWire& c, std::size_t self) {
        const FlowNode* s2 = node(c.sourceNode);
        const bool execOut = s2 && c.sourcePin >= 0 && c.sourcePin < static_cast<int>(s2->outputs.size()) &&
                             s2->outputs[c.sourcePin].type == PinType::Exec;
        for (std::size_t k = 0; k < wires_.size(); ++k) {
            if (k == self || fate[k] == kOrphan || fate[k] == kDrop) continue;
            const FlowWire& o = moved[k];
            if (execOut ? (o.sourceNode == c.sourceNode && o.sourcePin == c.sourcePin)
                        : (o.targetNode == c.targetNode && o.targetPin == c.targetPin && o.targetComp == c.targetComp))
                return true;
        }
        return false;
    };
    for (int phase = 0; phase < 2; ++phase) {
        for (std::size_t k = 0; k < wires_.size(); ++k) {
            const FlowWire& w = wires_[k];
            const bool asTarget = w.targetNode == index, asSource = w.sourceNode == index;
            if (!asTarget && !asSource) continue;
            const int oldPin = asTarget ? w.targetPin : w.sourcePin;
            const auto& olds = asTarget ? oldIn : oldOut;
            if (oldPin < 0 || oldPin >= static_cast<int>(olds.size())) {
                if (phase == 0) fate[k] = kDrop;
                continue;
            }
            const bool wasOrphan = olds[oldPin].orphaned;
            if (wasOrphan != (phase == 1)) continue;
            const int np = (asTarget ? inMap : outMap)[oldPin];
            why[k] = "pin '" + olds[oldPin].name + "' no longer exists";
            fate[k] = kOrphan;
            if (np < 0) continue;
            FlowWire cand = w;
            (asTarget ? cand.targetPin : cand.sourcePin) = np;
            why[k] = canLink(cand.sourceNode, cand.sourcePin, cand.sourceComp, cand.targetNode, cand.targetPin,
                             cand.targetComp);
            if (why[k].empty() && wasOrphan && slotTaken(cand, k)) why[k] = "slot already connected";
            if (why[k].empty()) {
                moved[k] = cand;
                fate[k] = kMove;
                ++(wasOrphan ? rep.healed : rep.kept);
            }
        }
    }
    for (std::size_t k = 0; k < wires_.size(); ++k) {
        FlowWire w = wires_[k];
        if (fate[k] == kKeep || fate[k] == kMove) { keep.push_back(moved[k]); continue; }
        if (fate[k] == kOrphan && !opt.keepOrphans) {
            fate[k] = kDrop;
            rep.messages.push_back("dropped wire " + describe(w) + ": " + why[k]);
        }
        if (fate[k] == kDrop) { dropped.push_back(w); ++rep.dropped; continue; }
        const bool asTarget = w.targetNode == index;
        const int oldPin = asTarget ? w.targetPin : w.sourcePin;
        const auto& olds = asTarget ? oldIn : oldOut;
        auto& orphans = asTarget ? orphanIn : orphanOut;
        auto it = orphans.find(oldPin);
        if (it == orphans.end()) {
            FlowPin op = olds[oldPin];
            op.orphaned = true;
            auto& pins = asTarget ? n->inputs : n->outputs;
            pins.push_back(op);
            it = orphans.emplace(oldPin, static_cast<int>(pins.size()) - 1).first;
        }
        (asTarget ? w.targetPin : w.sourcePin) = it->second;
        keep.push_back(w);
        ++rep.orphaned;
        rep.messages.push_back("orphaned wire " + describe(w) + ": " + why[k]);
    }
    wires_.swap(keep);
    ++revision_;
    for (const auto& w : dropped) {
        // Tell the far end its wire is gone (this node was rebuilt anyway).
        if (w.targetNode == index) { if (FlowNode* s = node(w.sourceNode)) s->onPinDisconnected(w.sourcePin, false); }
        else if (FlowNode* t = node(w.targetNode)) t->onPinDisconnected(w.targetPin, true);
    }
    reconstructing_ = false;
    n->onReconstructed();
    rep.ok = true;
    return rep;
}

inline FlowGraph::ReconstructReport FlowGraph::reconstructNode(int index, const FlowGraph* library,
                                                               const ReconstructOptions& opt) {
    FlowNode* n = node(index);
    if (!n) {
        ReconstructReport r;
        r.messages.push_back("invalid node index " + std::to_string(index));
        return r;
    }
    std::vector<FlowPin> ins, outs;
    if (n->allocatePins(library ? *library : *this, ins, outs)) return reconstructNode(index, ins, outs, opt);
    // No computed layout: keep the node's current live pins. This
    // revalidates every wire and heals orphans whose pin fits again,
    // without resetting construction-time configuration (refreshNode() is
    // the explicit "reset to the type's pins").
    for (const auto& q : n->inputs) if (!q.orphaned) ins.push_back(q);
    for (const auto& q : n->outputs) if (!q.orphaned) outs.push_back(q);
    return reconstructNode(index, ins, outs, opt);
}

inline FlowGraph::ReconstructReport FlowGraph::setPinType(int index, int pin, bool input, PinType type,
                                                          const ReconstructOptions& opt) {
    ReconstructReport r;
    FlowNode* n = node(index);
    const FlowPin* p = pinAt(index, pin, input);
    if (!n || !p) { r.messages.push_back("invalid pin"); return r; }
    if (p->orphaned) { r.messages.push_back("cannot retype an orphaned pin"); return r; }
    std::vector<FlowPin> ins, outs;
    for (const auto& q : n->inputs) if (!q.orphaned) ins.push_back(q);
    for (const auto& q : n->outputs) if (!q.orphaned) outs.push_back(q);
    FlowPin np;
    np.name = p->name;
    np.type = type;
    (input ? ins : outs)[pin] = np;  // orphans sit after live pins, so `pin` indexes live pins
    return reconstructNode(index, ins, outs, opt);
}

inline FlowGraph::ReconstructReport FlowGraph::refreshNode(int index, const ReconstructOptions& opt) {
    ReconstructReport r;
    FlowNode* old = node(index);
    if (!old) { r.messages.push_back("invalid node index " + std::to_string(index)); return r; }
    std::unique_ptr<FlowNode> fresh = createFlowNode(old->type);
    if (!fresh) { r.messages.push_back("node type '" + old->type + "' is unknown"); return r; }
    std::vector<FlowPin> ins = fresh->inputs, outs = fresh->outputs;
    fresh->id = old->id;
    fresh->label = old->label;
    fresh->position = old->position;
    fresh->size = old->size;
    fresh->mode = old->mode;
    fresh->breakpoint = old->breakpoint;
    if (old->params.type() != JsonValue::Type::Null) fresh->params = old->params;
    // The new object starts with the old pins so reconstruction can map
    // them; allocatePins (if any) sees the restored params.
    fresh->inputs = old->inputs;
    fresh->outputs = old->outputs;
    std::vector<FlowPin> ai, ao;
    if (fresh->allocatePins(*this, ai, ao)) { ins = std::move(ai); outs = std::move(ao); }
    nodes_[index] = std::move(fresh);
    ++revision_;
    return reconstructNode(index, std::move(ins), std::move(outs), opt);
}

inline int FlowGraph::upgradePlaceholderNodes() {
    int upgraded = 0;
    for (int i = 0; i < static_cast<int>(nodes_.size()); ++i) {
        FlowNode* n = nodes_[i].get();
        if (!dynamic_cast<NullNode*>(n) || n->type == "Null") continue;
        if (!createFlowNode(n->type)) continue;
        if (refreshNode(i).ok) ++upgraded;
    }
    return upgraded;
}

inline int FlowGraph::pruneOrphanedPins(int index) {
    FlowNode* n = node(index);
    if (!n) return 0;
    int removed = 0;
    for (int input = 0; input < 2; ++input) {
        auto& pins = input ? n->inputs : n->outputs;
        for (int p = static_cast<int>(pins.size()) - 1; p >= 0; --p) {
            if (!pins[p].orphaned) continue;
            const bool wired = input ? isInputConnected(index, p) : isOutputConnected(index, p);
            if (!wired && erasePin(index, p, input != 0)) ++removed;
        }
    }
    return removed;
}

// ============================================================================
// FlowGraph serialization (JSON)
// ============================================================================
namespace flow_json_detail {
inline JsonValue num(double v) { return JsonValue::makeNumber(v); }
inline JsonValue vec2(Vec2 v) { return JsonValue::makeArray({num(v.x), num(v.y)}); }
inline bool readVec2(const JsonValue* j, Vec2& out) {
    if (!j || j->type() != JsonValue::Type::Array || j->asArray().size() != 2) return false;
    out.x = static_cast<float>(j->asArray()[0].asNumber());
    out.y = static_cast<float>(j->asArray()[1].asNumber());
    return true;
}
// Pin value (for the pin's effective type), or Null when it has none.
inline JsonValue pinValue(const FlowPin& pin) {
    switch (pin.effectiveType()) {
    case PinType::Float:  return num(pin.floatValue);
    case PinType::Int:    return num(pin.intValue);
    case PinType::Vec2:   return vec2(pin.vec2Value);
    case PinType::Vec3:   return JsonValue::makeArray({num(pin.vec3Value.x), num(pin.vec3Value.y), num(pin.vec3Value.z)});
    case PinType::Vec4:
        return JsonValue::makeArray({num(pin.vec4Value.x), num(pin.vec4Value.y), num(pin.vec4Value.z), num(pin.vec4Value.w)});
    case PinType::Bool:   return JsonValue::makeBool(pin.boolValue);
    case PinType::String: return JsonValue::makeString(pin.stringValue);
    default:              return JsonValue();
    }
}
inline void readPinValue(const JsonValue& v, FlowPin& p) {
    const auto arr = [&](std::size_t n) {
        return v.type() == JsonValue::Type::Array && v.asArray().size() == n;
    };
    const auto at = [&](std::size_t i) { return static_cast<float>(v.asArray()[i].asNumber()); };
    switch (p.effectiveType()) {
    case PinType::Float:  p.floatValue = static_cast<float>(v.asNumber()); break;
    case PinType::Int:    p.intValue = static_cast<int>(v.asNumber()); break;
    case PinType::Vec2:   if (arr(2)) p.vec2Value = Vec2{at(0), at(1)}; break;
    case PinType::Vec3:   if (arr(3)) p.vec3Value = Vec3(at(0), at(1), at(2)); break;
    case PinType::Vec4:   if (arr(4)) p.vec4Value = Vec4{at(0), at(1), at(2), at(3)}; break;
    case PinType::Bool:   p.boolValue = v.asBool(); break;
    case PinType::String: p.stringValue = v.asString(); break;
    default: break;
    }
}
inline JsonValue pinToJson(const FlowPin& pin, bool withValue) {
    std::vector<std::pair<std::string, JsonValue>> kv;
    kv.emplace_back("name", JsonValue::makeString(pin.name));
    kv.emplace_back("type", JsonValue::makeString(pinTypeName(pin.type)));
    if (withValue) {
        if (pin.type == PinType::Any && pin.valueType != PinType::None)
            kv.emplace_back("valueType", JsonValue::makeString(pinTypeName(pin.valueType)));
        JsonValue v = pinValue(pin);
        if (v.type() != JsonValue::Type::Null) kv.emplace_back("value", std::move(v));
    }
    if (pin.split) kv.emplace_back("split", JsonValue::makeBool(true));
    if (pin.orphaned) kv.emplace_back("orphaned", JsonValue::makeBool(true));
    return JsonValue::makeObject(std::move(kv));
}
inline FlowPin pinFromJson(const JsonValue& pj) {
    FlowPin p;
    if (auto* n = pj.find("name")) p.name = n->asString();
    if (auto* t = pj.find("type")) p.type = pinTypeFromName(t->asString());
    if (auto* vt = pj.find("valueType")) p.valueType = pinTypeFromName(vt->asString());
    if (auto* v = pj.find("value")) readPinValue(*v, p);
    if (auto* sp = pj.find("split")) p.split = sp->asBool() && pinTypeIsComposite(p.type);
    if (auto* o = pj.find("orphaned")) p.orphaned = o->asBool();
    return p;
}
inline JsonValue wireToJson(const FlowWire& w, int s, int t) {
    std::vector<std::pair<std::string, JsonValue>> kv = {
        {"sourceNode", num(s)}, {"sourcePin", num(w.sourcePin)},
        {"targetNode", num(t)}, {"targetPin", num(w.targetPin)},
    };
    if (w.sourceComp >= 0) kv.emplace_back("sourceComp", num(w.sourceComp));
    if (w.targetComp >= 0) kv.emplace_back("targetComp", num(w.targetComp));
    return JsonValue::makeObject(std::move(kv));
}
inline bool nodeUsesV3(const FlowNode& n) {
    for (const auto& p : n.inputs) if (p.split || p.orphaned) return true;
    for (const auto& p : n.outputs) if (p.split || p.orphaned) return true;
    return false;
}
inline const char* modeName(FlowNode::Mode m) {
    return m == FlowNode::Mode::Disabled ? "disabled" : m == FlowNode::Mode::Bypass ? "bypass" : "always";
}
inline const char* breakpointName(FlowNode::Breakpoint b) {
    return b == FlowNode::Breakpoint::Enabled ? "enabled" : b == FlowNode::Breakpoint::Disabled ? "disabled" : "none";
}
} // namespace flow_json_detail

inline JsonValue FlowGraph::nodeToJson(const FlowNode& node) {
    using namespace flow_json_detail;
    std::vector<JsonValue> inArr, outArr;
    for (const auto& pin : node.inputs) inArr.push_back(pinToJson(pin, true));
    for (const auto& pin : node.outputs) outArr.push_back(pinToJson(pin, false));
    std::vector<std::pair<std::string, JsonValue>> kv = {
        {"id", num(node.id)},
        {"type", JsonValue::makeString(node.type)},
        {"label", JsonValue::makeString(node.label)},
        {"inputs", JsonValue::makeArray(std::move(inArr))},
        {"outputs", JsonValue::makeArray(std::move(outArr))},
    };
    if (node.position.x != 0 || node.position.y != 0) kv.emplace_back("pos", vec2(node.position));
    if (node.size.x != 0 || node.size.y != 0) kv.emplace_back("size", vec2(node.size));
    if (node.mode != FlowNode::Mode::Always) kv.emplace_back("mode", JsonValue::makeString(modeName(node.mode)));
    if (node.breakpoint != FlowNode::Breakpoint::None)
        kv.emplace_back("breakpoint", JsonValue::makeString(breakpointName(node.breakpoint)));
    if (node.params.type() != JsonValue::Type::Null) kv.emplace_back("params", node.params);
    return JsonValue::makeObject(std::move(kv));
}

inline std::unique_ptr<FlowNode> FlowGraph::nodeFromJson(const JsonValue& nj) {
    using namespace flow_json_detail;
    if (nj.type() != JsonValue::Type::Object) return nullptr;
    const JsonValue* type = nj.find("type");
    if (!type) return nullptr;
    std::string t = type->asString();
    std::unique_ptr<FlowNode> node = createFlowNode(t);
    if (!node) {
        // Unknown type (missing plugin...): keep it as a no-op placeholder
        // so its pins, wires and params survive a load/save round trip
        // (Orchestrator marks such pins ORPHANED instead of dropping them).
        auto fallback = std::make_unique<NullNode>();
        fallback->type = t;
        fallback->label = t;
        node = std::move(fallback);
    }
    if (auto* l = nj.find("label")) node->label = l->asString();
    auto restorePins = [](const JsonValue* arr, std::vector<FlowPin>& pins) {
        if (!arr || arr->type() != JsonValue::Type::Array) return;
        pins.clear();
        for (const auto& pj : arr->asArray()) pins.push_back(pinFromJson(pj));
    };
    restorePins(nj.find("inputs"), node->inputs);
    restorePins(nj.find("outputs"), node->outputs);
    if (auto* p = nj.find("params")) node->params = *p;
    if (auto* id = nj.find("id")) node->id = static_cast<int>(id->asNumber());
    readVec2(nj.find("pos"), node->position);
    readVec2(nj.find("size"), node->size);
    if (auto* m = nj.find("mode")) {
        std::string ms = m->asString();
        node->mode = ms == "disabled" ? FlowNode::Mode::Disabled
                   : ms == "bypass"   ? FlowNode::Mode::Bypass
                                      : FlowNode::Mode::Always;
    }
    if (auto* b = nj.find("breakpoint")) {
        std::string bs = b->asString();
        node->breakpoint = bs == "enabled"  ? FlowNode::Breakpoint::Enabled
                         : bs == "disabled" ? FlowNode::Breakpoint::Disabled
                                            : FlowNode::Breakpoint::None;
    }
    return node;
}

inline bool FlowGraph::usesV3Features() const {
    if (!functions_.empty()) return true;
    for (const auto& n : nodes_) if (flow_json_detail::nodeUsesV3(*n)) return true;
    for (const auto& w : wires_) if (w.sourceComp >= 0 || w.targetComp >= 0) return true;
    return false;
}

inline JsonValue FlowGraph::toJson() const {
    using namespace flow_json_detail;
    std::vector<JsonValue> nodeArr;
    for (const auto& node : nodes_) nodeArr.push_back(nodeToJson(*node));
    std::vector<JsonValue> wireArr;
    for (const auto& w : wires_) wireArr.push_back(wireToJson(w, w.sourceNode, w.targetNode));
    // Version 3 only when the document needs it, so plain graphs stay
    // readable by version-2 builds.
    std::vector<std::pair<std::string, JsonValue>> rootKv = {
        {"version", num(usesV4Features() ? 4 : usesV3Features() ? 3 : 2)},
        {"nodes", JsonValue::makeArray(std::move(nodeArr))},
        {"wires", JsonValue::makeArray(std::move(wireArr))},
    };
    if (!variables_.empty()) {
        std::vector<JsonValue> varArr;
        for (const auto& v : variables_) {
            JsonValue pj = pinToJson(v.value, true);
            std::vector<std::pair<std::string, JsonValue>> kv;
            for (const auto& e : pj.asObject()) kv.push_back(e);
            if (!v.description.empty()) kv.emplace_back("description", JsonValue::makeString(v.description));
            varArr.push_back(JsonValue::makeObject(std::move(kv)));
        }
        rootKv.emplace_back("variables", JsonValue::makeArray(std::move(varArr)));
    }
    if (!functions_.empty()) rootKv.emplace_back("functions", functionsJson());
    writeV4Json(rootKv);
    return JsonValue::makeObject(std::move(rootKv));
}

inline std::string FlowGraph::serialize() const { return serializeJson(toJson()); }

inline std::vector<int> FlowGraph::appendFromJson(const JsonValue& root, Vec2 offset, bool keepIds) {
    std::vector<int> added;
    const JsonValue* nodes = root.find("nodes");
    if (!nodes || nodes->type() != JsonValue::Type::Array) return added;
    // Document-local node index -> graph index (-1 = skipped).
    std::vector<int> remap;
    for (const auto& nj : nodes->asArray()) {
        auto node = nodeFromJson(nj);
        if (!node) { remap.push_back(-1); continue; }
        if (!keepIds) node->id = -1;  // fresh id (paste / duplicate)
        node->position.x += offset.x;
        node->position.y += offset.y;
        int idx = addNode(std::move(node));
        remap.push_back(idx);
        added.push_back(idx);
    }
    const JsonValue* wires = root.find("wires");
    if (wires && wires->type() == JsonValue::Type::Array) {
        for (const auto& wj : wires->asArray()) {
            // Null-safe and validated: missing fields, out-of-range indices
            // and incompatible pin types are dropped (addWire checks).
            if (wj.type() != JsonValue::Type::Object) continue;
            const JsonValue* sn = wj.find("sourceNode");
            const JsonValue* sp = wj.find("sourcePin");
            const JsonValue* tn = wj.find("targetNode");
            const JsonValue* tp = wj.find("targetPin");
            if (!sn || !sp || !tn || !tp) continue;
            int s = static_cast<int>(sn->asNumber()), t = static_cast<int>(tn->asNumber());
            if (s < 0 || t < 0 || s >= static_cast<int>(remap.size()) || t >= static_cast<int>(remap.size()))
                continue;
            if (remap[s] < 0 || remap[t] < 0) continue;
            const JsonValue* sc = wj.find("sourceComp");
            const JsonValue* tc = wj.find("targetComp");
            const int sComp = sc ? static_cast<int>(sc->asNumber()) : -1;
            const int tComp = tc ? static_cast<int>(tc->asNumber()) : -1;
            const int spi = static_cast<int>(sp->asNumber()), tpi = static_cast<int>(tp->asNumber());
            // Wires on orphaned pins are restored verbatim (they must
            // survive a save/load until the user fixes them); everything
            // else goes through the normal validation.
            const FlowPin* so = pinAt(remap[s], spi, false);
            const FlowPin* ti = pinAt(remap[t], tpi, true);
            if (so && ti && (so->orphaned || ti->orphaned) && remap[s] != remap[t]) {
                wires_.push_back({remap[s], spi, remap[t], tpi, sComp, tComp});
                ++revision_;
                continue;
            }
            link(remap[s], spi, sComp, remap[t], tpi, tComp);
        }
    }
    return added;
}

inline bool FlowGraph::deserialize(const std::string& jsonText) {
    JsonValue root;
    if (!parseJson(jsonText, root)) return false;
    return fromJson(root);
}

inline bool FlowGraph::fromJson(const JsonValue& root) {
    if (root.type() != JsonValue::Type::Object) return false;
    const JsonValue* nodes = root.find("nodes");
    const JsonValue* wires = root.find("wires");
    if (!nodes || !wires || nodes->type() != JsonValue::Type::Array) return false;
    // Refuse files from a newer format instead of silently misreading them.
    if (const JsonValue* ver = root.find("version")) {
        if (ver->type() == JsonValue::Type::Number && ver->asNumber() > kSerializeVersion) return false;
    }
    nodes_.clear();
    wires_.clear();
    variables_.clear();
    functions_.clear();
    macros_.clear();
    libraries_.clear();
    missingLibraries_.clear();
    librarySeen_.clear();
    functionRedirects_.clear();
    macroRedirects_.clear();
    nextId_ = 1;
    ++revision_;
    appendFromJson(root, Vec2{0, 0}, /*keepIds=*/true);
    if (const JsonValue* vars = root.find("variables")) {
        if (vars->type() == JsonValue::Type::Array) {
            for (const auto& vj : vars->asArray()) {
                if (vj.type() != JsonValue::Type::Object) continue;
                FlowPin p = flow_json_detail::pinFromJson(vj);
                if (p.name.empty()) continue;
                std::string desc;
                if (auto* d = vj.find("description")) desc = d->asString();
                declareVariable(p.name, p, desc);
            }
        }
    }
    if (const JsonValue* fns = root.find("functions")) loadFunctionsJson(*fns);
    readV4Json(root);
    return true;
}

inline std::string FlowGraph::exportNodes(const std::vector<int>& indices) const {
    using namespace flow_json_detail;
    std::vector<int> sel;
    for (int i : indices)
        if (node(i) && std::find(sel.begin(), sel.end(), i) == sel.end()) sel.push_back(i);
    auto local = [&](int graphIdx) {
        auto it = std::find(sel.begin(), sel.end(), graphIdx);
        return it == sel.end() ? -1 : static_cast<int>(it - sel.begin());
    };
    std::vector<JsonValue> nodeArr, wireArr;
    bool v3 = false;
    for (int i : sel) {
        nodeArr.push_back(nodeToJson(*nodes_[i]));
        v3 = v3 || nodeUsesV3(*nodes_[i]);
    }
    for (const auto& w : wires_) {
        int s = local(w.sourceNode), t = local(w.targetNode);
        if (s < 0 || t < 0) continue;  // only wires inside the selection
        wireArr.push_back(wireToJson(w, s, t));
        v3 = v3 || w.sourceComp >= 0 || w.targetComp >= 0;
    }
    return serializeJson(JsonValue::makeObject({
        {"version", num(v3 ? 3 : 2)},
        {"nodes", JsonValue::makeArray(std::move(nodeArr))},
        {"wires", JsonValue::makeArray(std::move(wireArr))},
    }));
}

inline std::vector<int> FlowGraph::importNodes(const std::string& jsonText, Vec2 offset) {
    JsonValue root;
    if (!parseJson(jsonText, root)) return {};
    if (const JsonValue* ver = root.find("version"))
        if (ver->type() == JsonValue::Type::Number && ver->asNumber() > kSerializeVersion) return {};
    return appendFromJson(root, offset, /*keepIds=*/false);
}

// ============================================================================
// Execution flow implementation — port of VisualScriptInstance::_call_internal
// (flow stack with push bits, sequence bits, go-back) and _dependency_step
// (lazy, once-per-pass evaluation of pure data nodes).
// ============================================================================
inline bool FlowExecutor::pullInputs(FlowGraph& graph, FlowContext& ctx, int idx, int pass,
                                     const std::vector<std::vector<int>>& incoming,
                                     std::vector<int>& passStamp,
                                     std::vector<char>& inProgress) {
    FlowNode* n = graph.node(idx);
    const auto& wires = graph.wires();
    for (int wi : incoming[idx]) {
        const FlowWire& w = wires[wi];
        FlowNode* src = graph.node(w.sourceNode);
        if (!src || w.sourcePin < 0 || w.sourcePin >= static_cast<int>(src->outputs.size()) ||
            w.targetPin < 0 || w.targetPin >= static_cast<int>(n->inputs.size()))
            continue;
        if (src->outputs[w.sourcePin].type == PinType::Exec) continue;  // control, not data
        if (!flowWireLive(w, src, n)) continue;                         // orphaned pin
        if (!src->isExecNode() && passStamp[w.sourceNode] != pass) {
            // Pure node: evaluate (once per pass), after its own inputs.
            if (inProgress[w.sourceNode])
                return fail(w.sourceNode, "data cycle through node " + std::to_string(w.sourceNode) +
                                              " (" + src->label + ")");
            inProgress[w.sourceNode] = 1;
            if (src->mode != FlowNode::Mode::Disabled) {  // muted: keep last outputs
                if (!pullInputs(graph, ctx, w.sourceNode, pass, incoming, passStamp, inProgress))
                    return false;
                if (src->mode == FlowNode::Mode::Bypass) applyBypass(*src);
                else src->execute(ctx);
                if (static_cast<int>(execCounts_.size()) > w.sourceNode) ++execCounts_[w.sourceNode];
            }
            inProgress[w.sourceNode] = 0;
            passStamp[w.sourceNode] = pass;
            if (!ctx.error.empty()) return fail(w.sourceNode, ctx.error);
        }
        copyWireValue(w, src->outputs[w.sourcePin], n->inputs[w.targetPin]);
    }
    return true;
}

// Installs the EmitEvent hook and clears error state for a top-level call.
inline void FlowExecutor::beginTopLevel(FlowGraph& graph, FlowContext& ctx) {
    if (eventDepth_ > 0) return;
    lastError_.clear();
    lastErrorNode_ = -1;
    lastSteps_ = 0;
    ctx.error.clear();
    if (nested_) return;
    ctx.functionLibrary = &graph;
    ctx.emitEvent = [this, &graph, &ctx](const std::string& name, float payload) {
        if (eventDepth_ >= maxEventDepth_) {
            ctx.error = "custom event recursion deeper than " + std::to_string(maxEventDepth_) +
                        " (event '" + name + "')";
            return false;
        }
        ++eventDepth_;
        const float savedPayload = ctx.eventPayload;
        const int savedInput = ctx.execInput;
        bool ok = fireEventInternal(graph, ctx, name, payload, nullptr);
        ctx.eventPayload = savedPayload;
        ctx.execInput = savedInput;
        --eventDepth_;
        if (!ok && ctx.error.empty()) ctx.error = "event '" + name + "' failed: " + lastError_;
        return ok;
    };
}

inline bool FlowExecutor::runFrom(FlowGraph& graph, FlowContext& ctx, int entryNode) {
    if (eventDepth_ == 0 && paused_) return fail(entryNode, "executor is paused at a breakpoint (resume() or cancelPending())");
    beginTopLevel(graph, ctx);
    if (!graph.node(entryNode)) return fail(entryNode, "invalid entry node");
    RunState st;
    st.stack = {entryNode};
    st.pushed = {0};
    st.node = entryNode;
    st.payload = ctx.eventPayload;
    return runLoop(graph, ctx, st, false);
}

inline bool FlowExecutor::runLoop(FlowGraph& graph, FlowContext& ctx, RunState& st, bool skipBreakOnce) {
    const int count = graph.nodeCount();
    if (static_cast<int>(execCounts_.size()) < count) execCounts_.resize(static_cast<std::size_t>(count), 0);

    // Incoming wires per node; per (node, exec output ordinal) the target
    // node and the target's exec-INPUT ordinal (for ctx.execInput).
    std::vector<std::vector<int>> incoming(static_cast<std::size_t>(count));
    std::vector<std::vector<std::pair<int, int>>> execNext(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
        execNext[i].assign(static_cast<std::size_t>(graph.node(i)->execOutputCount()), {-1, -1});
    const auto& wires = graph.wires();
    for (int wi = 0; wi < static_cast<int>(wires.size()); ++wi) {
        const FlowWire& w = wires[wi];
        if (w.sourceNode < 0 || w.sourceNode >= count || w.targetNode < 0 || w.targetNode >= count) continue;
        incoming[w.targetNode].push_back(wi);
        FlowNode* src = graph.node(w.sourceNode);
        FlowNode* tgt = graph.node(w.targetNode);
        if (w.sourcePin < 0 || w.sourcePin >= static_cast<int>(src->outputs.size()) ||
            src->outputs[w.sourcePin].type != PinType::Exec || !flowWireLive(w, src, tgt))
            continue;
        int k = 0;
        for (int p = 0; p < w.sourcePin; ++p)
            if (src->outputs[p].type == PinType::Exec && !src->outputs[p].orphaned) ++k;
        int in = 0;
        for (int p = 0; p < w.targetPin && p < static_cast<int>(tgt->inputs.size()); ++p)
            if (tgt->inputs[p].type == PinType::Exec && !tgt->inputs[p].orphaned) ++in;
        if (execNext[w.sourceNode][k].first < 0) execNext[w.sourceNode][k] = {w.targetNode, in};
    }

    std::vector<int> passStamp(static_cast<std::size_t>(count), -1);
    std::vector<char> inProgress(static_cast<std::size_t>(count), 0);
    int pass = 0;
    bool skipBreak = skipBreakOnce;
    ctx.eventPayload = st.payload;

    // A node is "mid-sequence" when a stack entry for it has its push bit.
    auto inSequence = [&](int n) {
        for (int i = st.pos; i >= 0; --i)
            if (st.stack[i] == n && st.pushed[i]) return i;
        return -1;
    };

    while (true) {
        FlowNode* n = graph.node(st.node);
        if (!n) return fail(st.node, "flow reached an invalid node index");

        // ---- breakpoint / single-step pause (before executing) ----
        if (!skipBreak && eventDepth_ == 0 &&
            (pauseNext_ || (breakpointsEnabled_ && n->breakpoint == FlowNode::Breakpoint::Enabled))) {
            pauseNext_ = false;
            paused_ = true;
            st.revision = graph.revision();
            pausedState_ = st;
            return true;
        }
        skipBreak = false;

        if (++lastSteps_ > maxSteps_)
            return fail(st.node, "step limit (" + std::to_string(maxSteps_) + ") exceeded - possible infinite loop");
        ++pass;

        int ret;
        if (n->mode == FlowNode::Mode::Disabled) {
            ret = FlowNode::kNoOutput;  // muted: this branch ends here
        } else {
            if (!pullInputs(graph, ctx, st.node, pass, incoming, passStamp, inProgress)) return false;
            if (n->mode == FlowNode::Mode::Bypass) {
                applyBypass(*n);
                ret = 0;
            } else {
                ctx.execInput = st.execInput;
                ctx.yieldSeconds = 0.0f;
                ret = n->step(ctx, st.mode);
            }
        }
        ++execCounts_[st.node];
        if (trace_) trace_(st.node);
        passStamp[st.node] = pass;
        if (!ctx.error.empty()) return fail(st.node, ctx.error);
        if (ret & FlowNode::kStepExit) return true;

        int next = -1, nextInput = -1;
        bool push = false;
        if (ret & FlowNode::kStepYield) {
            // Latent: resume this node later on a fresh stack; this branch
            // ends now (Blueprint semantics).
            RunState c;
            c.stack = {st.node};
            c.pushed = {0};
            c.node = st.node;
            c.mode = FlowNode::kResumeYield;
            c.remaining = ctx.yieldSeconds > 0.0f ? ctx.yieldSeconds : 0.0f;
            c.payload = ctx.eventPayload;
            c.revision = graph.revision();
            latent_.push_back(std::move(c));
            ctx.yieldSeconds = 0.0f;
        } else {
            const int output = ret & FlowNode::kStepMask;
            push = (ret & FlowNode::kStepPushStack) != 0;
            if (output != FlowNode::kNoOutput && n->execOutputCount() > 0) {
                if (output >= n->execOutputCount())
                    return fail(st.node, "node returned invalid exec output " + std::to_string(output));
                next = execNext[st.node][output].first;
                nextInput = execNext[st.node][output].second;
            }
        }
        st.pushed[st.pos] = push ? 1 : 0;

        if (ret & FlowNode::kStepGoBack) {
            if (st.pos == 0) return true;
            --st.pos;
            st.stack.resize(static_cast<std::size_t>(st.pos) + 1);
            st.pushed.resize(static_cast<std::size_t>(st.pos) + 1);
            st.node = st.stack[st.pos];
            st.mode = st.pushed[st.pos] ? FlowNode::kContinueSequence : FlowNode::kBeginSequence;
            st.execInput = -1;
            continue;
        }
        if (next >= 0) {
            int at = inSequence(next);
            if (at >= 0) {
                // Re-entering a node that is mid-sequence (loop body wired
                // back into the loop, e.g. ForLoop "break"): roll the stack
                // back to it and restart it (VisualScript does the same).
                st.pos = at;
                st.pushed[st.pos] = 0;
            } else {
                if (st.pos + 1 >= maxFlowStack_)
                    return fail(st.node, "flow stack overflow (size " + std::to_string(maxFlowStack_) +
                                             ") - check for an exec cycle");
                ++st.pos;
            }
            st.stack.resize(static_cast<std::size_t>(st.pos) + 1);
            st.pushed.resize(static_cast<std::size_t>(st.pos) + 1);
            st.stack[st.pos] = next;
            st.pushed[st.pos] = 0;
            st.node = next;
            st.mode = FlowNode::kBeginSequence;
            st.execInput = nextInput;
        } else {
            // Branch finished: resume the nearest pushed node (loop/sequence).
            int found = -1;
            for (int i = st.pos; i >= 0; --i)
                if (st.pushed[i]) { found = i; break; }
            if (found < 0) return true;  // chain complete
            st.pos = found;
            st.stack.resize(static_cast<std::size_t>(st.pos) + 1);
            st.pushed.resize(static_cast<std::size_t>(st.pos) + 1);
            st.node = st.stack[st.pos];
            st.mode = FlowNode::kContinueSequence;
            st.execInput = -1;
        }
    }
}

inline bool FlowExecutor::fireEventInternal(FlowGraph& graph, FlowContext& ctx, const std::string& name,
                                            float payload, int* fired) {
    int runs = 0;
    bool ok = true;
    // Collect first: a handler may add nodes (indices stay valid, ids too).
    std::vector<int> handlers;
    for (int i = 0; i < graph.nodeCount(); ++i) {
        FlowNode* n = graph.node(i);
        if (!n || n->mode == FlowNode::Mode::Disabled) continue;
        if (n->handlesEvent(name)) handlers.push_back(i);
    }
    for (int i : handlers) {
        ++runs;
        ctx.eventPayload = payload;
        RunState st;
        st.stack = {i};
        st.pushed = {0};
        st.node = i;
        st.payload = payload;
        if (!runLoop(graph, ctx, st, false)) { ok = false; break; }
        if (paused_) break;  // a breakpoint stopped this event
    }
    if (fired) *fired = runs;
    return ok;
}

inline bool FlowExecutor::fireEvent(FlowGraph& graph, FlowContext& ctx, const std::string& name,
                                    int* fired) {
    if (paused_) { if (fired) *fired = 0; return fail(-1, "executor is paused at a breakpoint"); }
    beginTopLevel(graph, ctx);
    return fireEventInternal(graph, ctx, name, ctx.eventPayload, fired);
}

inline bool FlowExecutor::tick(FlowGraph& graph, FlowContext& ctx, float dt) {
    if (latent_.empty()) return true;
    beginTopLevel(graph, ctx);
    std::vector<RunState> pending;
    pending.swap(latent_);
    bool ok = true;
    for (auto& c : pending) {
        if (!ok || paused_) { latent_.push_back(std::move(c)); continue; }
        if (c.revision != graph.revision()) {
            ok = fail(c.node, "graph changed while a latent action was pending; action cancelled");
            continue;
        }
        c.remaining -= dt;
        if (c.remaining > 0.0f) { latent_.push_back(std::move(c)); continue; }
        if (!runLoop(graph, ctx, c, true)) ok = false;
    }
    return ok;
}

inline std::vector<int> FlowExecutor::pausedFlowStack() const {
    if (!paused_) return {};
    return std::vector<int>(pausedState_.stack.begin(),
                            pausedState_.stack.begin() + pausedState_.pos + 1);
}

inline std::vector<std::pair<std::string, std::string>>
FlowExecutor::pausedPinValues(const FlowGraph& graph) const {
    std::vector<std::pair<std::string, std::string>> r;
    const FlowNode* n = paused_ ? graph.node(pausedState_.node) : nullptr;
    if (!n) return r;
    for (const auto& p : n->inputs)
        if (p.type != PinType::Exec) r.emplace_back(p.name, flowPinToString(p));
    return r;
}

inline bool FlowExecutor::resume(FlowGraph& graph, FlowContext& ctx) {
    if (!paused_) return true;
    paused_ = false;
    beginTopLevel(graph, ctx);
    if (pausedState_.revision != graph.revision())
        return fail(pausedState_.node, "graph changed while paused; run cancelled");
    RunState st = pausedState_;
    return runLoop(graph, ctx, st, /*skipBreakOnce=*/true);
}

inline bool FlowExecutor::stepNext(FlowGraph& graph, FlowContext& ctx) {
    if (!paused_) return true;
    pauseNext_ = true;
    bool ok = resume(graph, ctx);
    pauseNext_ = false;
    return ok;
}

} // namespace fm

// Function graphs (entry / result / call nodes, FlowFunction, call runtime).
#include "FlowFunctions.h"
// Macros, tunnels, function/macro libraries shared across graphs.
#include "FlowMacros.h"
