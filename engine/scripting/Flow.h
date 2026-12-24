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

#include <core/Math.h>
#include <rhi/Material.h>
#include <shared/Json.h>
#include <scripting/Native.h>

#include <algorithm>   // std::remove_if (was relied on transitively)
#include <cstdio>      // std::printf
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace fm {

// ============================================================================
// Pin types
// ============================================================================
// Exec = execution (sequence) pin, the white wire in Blueprints / the
// "sequence port" in Godot VisualScript. Exec wires decide WHICH nodes run
// and in what order; data wires carry values. Appended last so existing
// enum values are unchanged.
enum class PinType { Float, Int, Vec2, Vec3, Vec4, Bool, String, None, Exec };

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

    bool hasValue() const { return type != PinType::None; }
};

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

    // Execute: read input values, compute, write output values.
    // The context provides access to the GameScene (for engine operations).
    virtual void execute(class FlowContext& ctx) = 0;
    virtual ~FlowNode() = default;

    // ---- Execution-flow protocol (ported from Godot VisualScript's
    // VisualScriptNodeInstance::step / StartMode / STEP_* flags) ----------
    enum StartMode { kBeginSequence, kContinueSequence };
    static constexpr int kStepShift = 1 << 24;
    static constexpr int kStepMask = kStepShift - 1;
    // Come back to this node (kContinueSequence) once the branch taken
    // from the returned output finishes. Used by loops / sequence / branch.
    static constexpr int kStepPushStack = kStepShift;
    // Return to the previous node on the flow stack.
    static constexpr int kStepGoBack = kStepShift << 1;
    // Stop the whole event (like VisualScript's STEP_EXIT_FUNCTION_BIT).
    static constexpr int kStepExit = kStepShift << 3;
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

    // A node with any exec pin takes part in execution flow.
    bool isExecNode() const {
        for (const auto& p : inputs) if (p.type == PinType::Exec) return true;
        for (const auto& p : outputs) if (p.type == PinType::Exec) return true;
        return false;
    }
    int execOutputCount() const {
        int n = 0;
        for (const auto& p : outputs) if (p.type == PinType::Exec) ++n;
        return n;
    }
    // Raw output-pin index of the k-th exec output, or -1.
    int execOutputPin(int k) const {
        for (int i = 0; i < static_cast<int>(outputs.size()); ++i)
            if (outputs[i].type == PinType::Exec && k-- == 0) return i;
        return -1;
    }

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
};

// ============================================================================
// Graph — collection of nodes + wires
// ============================================================================
class FlowGraph {
public:
    // Add a node, returns its index.
    int addNode(std::unique_ptr<FlowNode> node) {
        int idx = static_cast<int>(nodes_.size());
        nodes_.push_back(std::move(node));
        return idx;
    }

    // Add a wire between two pins.
    void addWire(int sourceNode, int sourcePin, int targetNode, int targetPin) {
        if (sourceNode < 0 || sourceNode >= static_cast<int>(nodes_.size())) return;
        if (targetNode < 0 || targetNode >= static_cast<int>(nodes_.size())) return;
        FlowNode& src = *nodes_[sourceNode];
        FlowNode& tgt = *nodes_[targetNode];
        if (sourcePin < 0 || sourcePin >= static_cast<int>(src.outputs.size())) return;
        if (targetPin < 0 || targetPin >= static_cast<int>(tgt.inputs.size())) return;
        // A node cannot feed itself.
        if (sourceNode == targetNode) return;
        // Type check: types must match, except int <-> float, which is
        // converted on the wire (Blueprints auto-inserts this conversion;
        // VisualScript converts through Variant).
        PinType st = src.outputs[sourcePin].type, tt = tgt.inputs[targetPin].type;
        if (!pinTypesCompatible(st, tt)) return;
        if (st == PinType::Exec) {
            // An exec OUTPUT drives exactly one node (exec inputs may have
            // many incoming wires). Rewiring replaces the old wire.
            removeWiresIf([&](const FlowWire& w) {
                return w.sourceNode == sourceNode && w.sourcePin == sourcePin;
            });
        } else {
            // A data INPUT has exactly one source. Rewiring replaces it
            // (previously a second wire was silently added and the value
            // depended on wire order).
            removeWiresIf([&](const FlowWire& w) {
                return w.targetNode == targetNode && w.targetPin == targetPin;
            });
        }
        wires_.push_back({sourceNode, sourcePin, targetNode, targetPin});
    }

    static bool pinTypesCompatible(PinType a, PinType b) {
        if (a == b) return true;
        return (a == PinType::Int && b == PinType::Float) ||
               (a == PinType::Float && b == PinType::Int);
    }

    // Removes one specific wire. Returns true if it existed.
    bool removeWire(int sourceNode, int sourcePin, int targetNode, int targetPin) {
        std::size_t before = wires_.size();
        removeWiresIf([&](const FlowWire& w) {
            return w.sourceNode == sourceNode && w.sourcePin == sourcePin &&
                   w.targetNode == targetNode && w.targetPin == targetPin;
        });
        return wires_.size() != before;
    }

    // Remove a node and all wires touching it.
    void removeNode(int index) {
        if (index < 0 || index >= static_cast<int>(nodes_.size())) return;
        nodes_.erase(nodes_.begin() + index);
        // Remove wires touching the removed node.
        wires_.erase(
            std::remove_if(wires_.begin(), wires_.end(),
                           [index](const FlowWire& w) {
                               return w.sourceNode == index || w.targetNode == index;
                           }),
            wires_.end());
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

    // Serialize to JSON.
    std::string serialize() const;

    // Deserialize from JSON. Returns false on error.
    bool deserialize(const std::string& jsonText);

private:
    std::vector<std::unique_ptr<FlowNode>> nodes_;
    std::vector<FlowWire> wires_;

    template <typename Pred>
    void removeWiresIf(Pred pred) {
        wires_.erase(std::remove_if(wires_.begin(), wires_.end(), pred), wires_.end());
    }
};

// Copies a value across a wire, converting int <-> float when needed.
inline void copyPinValue(const FlowPin& out, FlowPin& in) {
    in.floatValue = out.floatValue;
    in.intValue = out.intValue;
    in.vec2Value = out.vec2Value;
    in.vec3Value = out.vec3Value;
    in.vec4Value = out.vec4Value;
    in.boolValue = out.boolValue;
    in.stringValue = out.stringValue;
    if (out.type == PinType::Int && in.type == PinType::Float)
        in.floatValue = static_cast<float>(out.intValue);
    else if (out.type == PinType::Float && in.type == PinType::Int)
        in.intValue = static_cast<int>(out.floatValue);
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
};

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

    // Limits (VisualScript: flow stack size; plus a runaway-loop budget).
    void setMaxFlowStack(int n) { maxFlowStack_ = n; }
    void setMaxSteps(long n) { maxSteps_ = n; }

    const std::string& lastError() const { return lastError_; }
    int lastErrorNode() const { return lastErrorNode_; }
    long lastStepCount() const { return lastSteps_; }

private:
    int maxFlowStack_ = 1024;
    long maxSteps_ = 1000000;
    std::string lastError_;
    int lastErrorNode_ = -1;
    long lastSteps_ = 0;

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
    }
    void execute(FlowContext&) override {
        // The output value is just a marker — the executor checks the
        // gate's enable input to decide whether to skip downstream nodes.
        outputs[0].boolValue = inputs[0].boolValue;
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
    }
    const std::string& eventName() const { return inputs[0].stringValue; }
    void execute(FlowContext& ctx) override { outputs[1].floatValue = ctx.delta; }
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
        outputs.push_back({"body", PinType::Exec});
        outputs.push_back({"completed", PinType::Exec});
        outputs.push_back({"index", PinType::Int});
    }
    void execute(FlowContext&) override {}
    int step(FlowContext&, StartMode mode) override {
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

    auto it = flowNodeRegistry().find(type);
    if (it != flowNodeRegistry().end())
        return it->second();

    return nullptr;
}

// ============================================================================
// Implementation
// ============================================================================

inline std::vector<int> FlowExecutor::topologicalSort(const FlowGraph& graph) {
    // Build adjacency: node -> set of nodes that depend on it (its wires' targets).
    std::vector<std::unordered_set<int>> adj(graph.nodeCount());
    std::vector<int> inDegree(graph.nodeCount(), 0);
    for (const auto& w : graph.wires()) {
        if (w.sourceNode >= 0 && w.targetNode >= 0 &&
            w.sourceNode != w.targetNode) {
            adj[w.sourceNode].insert(w.targetNode);
            ++inDegree[w.targetNode];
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
}

inline bool FlowExecutor::execute(FlowGraph& graph, FlowContext& ctx) {
    auto order = topologicalSort(graph);
    if (order.size() != static_cast<std::size_t>(graph.nodeCount()))
        return false; // cycle

    // Track which nodes are "gated" (skipped) by a closed Gate node.
    // A node is skipped if any of its input wires come from a Gate output
    // whose enable input is false.
    std::vector<bool> skipped(graph.nodeCount(), false);

    // Execute nodes in topological order.
    for (int idx : order) {
        FlowNode* n = graph.node(idx);
        if (!n) continue;

        // Check if this node is gated by a closed gate.
        bool isGated = false;
        for (const auto& w : graph.wires()) {
            if (w.targetNode == idx) {
                FlowNode* src = graph.node(w.sourceNode);
                if (!src) continue;
                // If the source is a Gate node, check its enable input.
                if (src->type == "Gate") {
                    if (!src->inputs[0].boolValue) {
                        isGated = true;
                        break;
                    }
                }
            }
        }
        if (isGated) {
            skipped[idx] = true;
            continue; // skip this node
        }

        // Propagate wire values: copy source output values to target input
        // values before executing the target node.
        for (const auto& w : graph.wires()) {
            if (w.targetNode == idx) {
                FlowNode* src = graph.node(w.sourceNode);
                if (!src) continue;
                // Skip propagation from gated source nodes.
                if (skipped[w.sourceNode]) continue;
                FlowPin* out = (w.sourcePin < static_cast<int>(src->outputs.size()))
                                   ? &src->outputs[w.sourcePin] : nullptr;
                FlowPin* in = (w.targetPin < static_cast<int>(n->inputs.size()))
                                  ? &n->inputs[w.targetPin] : nullptr;
                if (out && in && FlowGraph::pinTypesCompatible(out->type, in->type)) {
                    copyPinValue(*out, *in);
                }
            }
        }
        n->execute(ctx);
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
// FlowGraph serialization (JSON)
// ============================================================================
inline std::string FlowGraph::serialize() const {
    // Build nodes array
    std::vector<JsonValue> nodeArr;
    for (const auto& node : nodes_) {
        std::vector<JsonValue> inArr;
        for (const auto& pin : node->inputs) {
            std::vector<std::pair<std::string, JsonValue>> valuePairs;
            valuePairs.emplace_back("name", JsonValue::makeString(pin.name));
            valuePairs.emplace_back("type", JsonValue::makeString(pinTypeName(pin.type)));
            if (pin.type == PinType::Float)
                valuePairs.emplace_back("value", JsonValue::makeNumber(pin.floatValue));
            else if (pin.type == PinType::Int)
                valuePairs.emplace_back("value", JsonValue::makeNumber(pin.intValue));
            else if (pin.type == PinType::Vec2)
                valuePairs.emplace_back("value", JsonValue::makeArray({
                    JsonValue::makeNumber(pin.vec2Value.x),
                    JsonValue::makeNumber(pin.vec2Value.y)}));
            else if (pin.type == PinType::Vec3)
                valuePairs.emplace_back("value", JsonValue::makeArray({
                    JsonValue::makeNumber(pin.vec3Value.x),
                    JsonValue::makeNumber(pin.vec3Value.y),
                    JsonValue::makeNumber(pin.vec3Value.z)}));
            else if (pin.type == PinType::Vec4)
                valuePairs.emplace_back("value", JsonValue::makeArray({
                    JsonValue::makeNumber(pin.vec4Value.x),
                    JsonValue::makeNumber(pin.vec4Value.y),
                    JsonValue::makeNumber(pin.vec4Value.z),
                    JsonValue::makeNumber(pin.vec4Value.w)}));
            else if (pin.type == PinType::Bool)
                valuePairs.emplace_back("value", JsonValue::makeBool(pin.boolValue));
            else if (pin.type == PinType::String)
                valuePairs.emplace_back("value", JsonValue::makeString(pin.stringValue));
            inArr.push_back(JsonValue::makeObject(std::move(valuePairs)));
        }
        std::vector<JsonValue> outArr;
        for (const auto& pin : node->outputs) {
            outArr.push_back(JsonValue::makeObject({
                {"name", JsonValue::makeString(pin.name)},
                {"type", JsonValue::makeString(pinTypeName(pin.type))},
            }));
        }
        std::vector<std::pair<std::string, JsonValue>> nodePairs = {
            {"type", JsonValue::makeString(node->type)},
            {"label", JsonValue::makeString(node->label)},
            {"inputs", JsonValue::makeArray(std::move(inArr))},
            {"outputs", JsonValue::makeArray(std::move(outArr))},
        };
        if (node->params.type() != JsonValue::Type::Null)
            nodePairs.emplace_back("params", node->params);
        nodeArr.push_back(JsonValue::makeObject(std::move(nodePairs)));
    }

    // Build wires array
    std::vector<JsonValue> wireArr;
    for (const auto& w : wires_) {
        wireArr.push_back(JsonValue::makeObject({
            {"sourceNode", JsonValue::makeNumber(w.sourceNode)},
            {"sourcePin", JsonValue::makeNumber(w.sourcePin)},
            {"targetNode", JsonValue::makeNumber(w.targetNode)},
            {"targetPin", JsonValue::makeNumber(w.targetPin)},
        }));
    }

    JsonValue root = JsonValue::makeObject({
        {"version", JsonValue::makeNumber(1)},
        {"nodes", JsonValue::makeArray(std::move(nodeArr))},
        {"wires", JsonValue::makeArray(std::move(wireArr))},
    });
    return serializeJson(root);
}

inline bool FlowGraph::deserialize(const std::string& jsonText) {
    JsonValue root;
    if (!parseJson(jsonText, root)) return false;

    const JsonValue* nodes = root.find("nodes");
    const JsonValue* wires = root.find("wires");
    if (!nodes || !wires || nodes->type() != JsonValue::Type::Array) return false;

    nodes_.clear();
    wires_.clear();

    for (const auto& nj : nodes->asArray()) {
        if (nj.type() != JsonValue::Type::Object) continue;
        const JsonValue* type = nj.find("type");
        if (!type) continue;

        std::unique_ptr<FlowNode> node;
        std::string t = type->asString();
        node = createFlowNode(t);
        if (!node) {
            auto fallback = std::make_unique<NullNode>();
            fallback->type = t;
            fallback->label = t;
            node = std::move(fallback);
        }

        auto restorePins = [](const JsonValue* arr, std::vector<FlowPin>& pins) {
            if (!arr || arr->type() != JsonValue::Type::Array) return;
            pins.clear();
            for (const auto& pj : arr->asArray()) {
                FlowPin p;
                if (auto* n = pj.find("name")) p.name = n->asString();
                p.type = PinType::None;
                if (auto* pt = pj.find("type")) {
                    std::string ts = pt->asString();
                    if (ts == "float") p.type = PinType::Float;
                    else if (ts == "int") p.type = PinType::Int;
                    else if (ts == "vec3") p.type = PinType::Vec3;
                    else if (ts == "bool") p.type = PinType::Bool;
                    else if (ts == "string") p.type = PinType::String;
                    else if (ts == "vec2") p.type = PinType::Vec2;
                    else if (ts == "vec4") p.type = PinType::Vec4;
                    else if (ts == "exec") p.type = PinType::Exec;
                }
                // Restore the default value (if serialized).
                if (auto* v = pj.find("value")) {
                    if (p.type == PinType::Float)
                        p.floatValue = static_cast<float>(v->asNumber());
                    else if (p.type == PinType::Int)
                        p.intValue = static_cast<int>(v->asNumber());
                    else if (p.type == PinType::Vec2 &&
                             v->asArray().size() == 2) {
                        p.vec2Value.x = static_cast<float>(v->asArray()[0].asNumber());
                        p.vec2Value.y = static_cast<float>(v->asArray()[1].asNumber());
                    } else if (p.type == PinType::Vec3 &&
                               v->asArray().size() == 3) {
                        p.vec3Value.x = static_cast<float>(v->asArray()[0].asNumber());
                        p.vec3Value.y = static_cast<float>(v->asArray()[1].asNumber());
                        p.vec3Value.z = static_cast<float>(v->asArray()[2].asNumber());
                    } else if (p.type == PinType::Vec4 &&
                               v->asArray().size() == 4) {
                        p.vec4Value.x = static_cast<float>(v->asArray()[0].asNumber());
                        p.vec4Value.y = static_cast<float>(v->asArray()[1].asNumber());
                        p.vec4Value.z = static_cast<float>(v->asArray()[2].asNumber());
                        p.vec4Value.w = static_cast<float>(v->asArray()[3].asNumber());
                    } else if (p.type == PinType::Bool)
                        p.boolValue = v->asBool();
                    else if (p.type == PinType::String)
                        p.stringValue = v->asString();
                }
                pins.push_back(p);
            }
        };
        restorePins(nj.find("inputs"), node->inputs);
        restorePins(nj.find("outputs"), node->outputs);
        if (auto* p = nj.find("params")) node->params = *p;
        addNode(std::move(node));
    }

    if (wires->type() == JsonValue::Type::Array) {
        for (const auto& wj : wires->asArray()) {
            // Previously: wj.find(...)->asNumber() with no null check (crash
            // on a missing field) and no index/type validation (out-of-range
            // indices later crashed topologicalSort). Now every wire goes
            // through addWire()'s checks; invalid wires are dropped.
            if (wj.type() != JsonValue::Type::Object) continue;
            const JsonValue* sn = wj.find("sourceNode");
            const JsonValue* sp = wj.find("sourcePin");
            const JsonValue* tn = wj.find("targetNode");
            const JsonValue* tp = wj.find("targetPin");
            if (!sn || !sp || !tn || !tp) continue;
            addWire(static_cast<int>(sn->asNumber()), static_cast<int>(sp->asNumber()),
                    static_cast<int>(tn->asNumber()), static_cast<int>(tp->asNumber()));
        }
    }
    return true;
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
        if (!src->isExecNode() && passStamp[w.sourceNode] != pass) {
            // Pure node: evaluate (once per pass), after its own inputs.
            if (inProgress[w.sourceNode])
                return fail(w.sourceNode, "data cycle through node " + std::to_string(w.sourceNode) +
                                              " (" + src->label + ")");
            inProgress[w.sourceNode] = 1;
            if (!pullInputs(graph, ctx, w.sourceNode, pass, incoming, passStamp, inProgress))
                return false;
            src->execute(ctx);
            inProgress[w.sourceNode] = 0;
            passStamp[w.sourceNode] = pass;
            if (!ctx.error.empty()) return fail(w.sourceNode, ctx.error);
        }
        copyPinValue(src->outputs[w.sourcePin], n->inputs[w.targetPin]);
    }
    return true;
}

inline bool FlowExecutor::runFrom(FlowGraph& graph, FlowContext& ctx, int entryNode) {
    lastError_.clear();
    lastErrorNode_ = -1;
    lastSteps_ = 0;
    ctx.error.clear();
    const int count = graph.nodeCount();
    if (!graph.node(entryNode)) return fail(entryNode, "invalid entry node");

    // Incoming wires per node, and exec successor per (node, exec output).
    std::vector<std::vector<int>> incoming(count);
    std::vector<std::vector<int>> execNext(count);
    for (int i = 0; i < count; ++i)
        execNext[i].assign(static_cast<std::size_t>(graph.node(i)->execOutputCount()), -1);
    const auto& wires = graph.wires();
    for (int wi = 0; wi < static_cast<int>(wires.size()); ++wi) {
        const FlowWire& w = wires[wi];
        if (w.sourceNode < 0 || w.sourceNode >= count || w.targetNode < 0 || w.targetNode >= count)
            continue;
        incoming[w.targetNode].push_back(wi);
        FlowNode* src = graph.node(w.sourceNode);
        if (w.sourcePin >= 0 && w.sourcePin < static_cast<int>(src->outputs.size()) &&
            src->outputs[w.sourcePin].type == PinType::Exec) {
            int k = 0;  // exec-output ordinal of this pin
            for (int p = 0; p < w.sourcePin; ++p)
                if (src->outputs[p].type == PinType::Exec) ++k;
            if (execNext[w.sourceNode][k] < 0) execNext[w.sourceNode][k] = w.targetNode;
        }
    }

    std::vector<int> passStamp(count, -1);
    std::vector<char> inProgress(count, 0);
    std::vector<char> sequenceBit(count, 0);  // node is mid-sequence (pushed)
    std::vector<int> flowStack{entryNode};
    std::vector<char> pushed{0};
    int pos = 0;
    int node = entryNode;
    int pass = 0;

    while (true) {
        if (++lastSteps_ > maxSteps_)
            return fail(node, "step limit (" + std::to_string(maxSteps_) +
                                  ") exceeded - possible infinite loop");
        ++pass;
        FlowNode* n = graph.node(node);
        if (!pullInputs(graph, ctx, node, pass, incoming, passStamp, inProgress)) return false;

        const auto mode = pushed[pos] ? FlowNode::kContinueSequence : FlowNode::kBeginSequence;
        const int ret = n->step(ctx, mode);
        passStamp[node] = pass;
        if (!ctx.error.empty()) return fail(node, ctx.error);
        if (ret & FlowNode::kStepExit) break;

        const int output = ret & FlowNode::kStepMask;
        const bool push = (ret & FlowNode::kStepPushStack) != 0;
        int next = -1;
        if (output != FlowNode::kNoOutput && n->execOutputCount() > 0) {
            if (output >= n->execOutputCount())
                return fail(node, "node returned invalid exec output " + std::to_string(output));
            next = execNext[node][output];
        }

        pushed[pos] = push ? 1 : 0;
        sequenceBit[node] = push ? 1 : 0;

        if (ret & FlowNode::kStepGoBack) {
            if (pos > 0) { --pos; node = flowStack[pos]; continue; }
            break;
        }
        if (next >= 0) {
            if (sequenceBit[next]) {
                // Re-entering a node that is mid-sequence (e.g. a loop body
                // wired back to the loop): roll the stack back to it and
                // restart its sequence (VisualScript does the same, since a
                // node has a single working memory).
                bool found = false;
                for (int i = pos; i >= 0; --i) {
                    if (flowStack[i] == next) { pos = i; found = true; break; }
                }
                if (!found) return fail(next, "sequence bit set but node not on flow stack");
                pushed[pos] = 0;
                sequenceBit[next] = 0;
                flowStack.resize(static_cast<std::size_t>(pos) + 1);
                pushed.resize(static_cast<std::size_t>(pos) + 1);
                node = next;
            } else {
                if (pos + 1 >= maxFlowStack_)
                    return fail(node, "flow stack overflow (size " + std::to_string(maxFlowStack_) +
                                          ") - check for an exec cycle");
                ++pos;
                flowStack.resize(static_cast<std::size_t>(pos) + 1);
                pushed.resize(static_cast<std::size_t>(pos) + 1);
                flowStack[pos] = next;
                pushed[pos] = 0;
                node = next;
            }
        } else {
            // Branch finished: resume the nearest pushed node (loop/sequence).
            bool found = false;
            for (int i = pos; i >= 0; --i) {
                if (pushed[i]) { pos = i; node = flowStack[i]; found = true; break; }
            }
            if (!found) break;  // event complete
            flowStack.resize(static_cast<std::size_t>(pos) + 1);
            pushed.resize(static_cast<std::size_t>(pos) + 1);
        }
    }
    return true;
}

inline bool FlowExecutor::fireEvent(FlowGraph& graph, FlowContext& ctx, const std::string& name,
                                    int* fired) {
    int runs = 0;
    bool ok = true;
    for (int i = 0; i < graph.nodeCount(); ++i) {
        FlowNode* n = graph.node(i);
        if (!n || n->type != "Event") continue;
        const FlowPin* nm = n->getInput("name");
        if (!nm || nm->stringValue != name) continue;
        ++runs;
        if (!runFrom(graph, ctx, i)) { ok = false; break; }
    }
    if (fired) *fired = runs;
    return ok;
}

} // namespace fm
