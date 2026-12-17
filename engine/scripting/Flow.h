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
#include <shared/Json.h>
#include <scripting/Native.h>

#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace fm {

// ============================================================================
// Pin types
// ============================================================================
enum class PinType { Float, Vec3, Bool, String, None };

inline const char* pinTypeName(PinType t) {
    switch (t) {
    case PinType::Float:  return "float";
    case PinType::Vec3:   return "vec3";
    case PinType::Bool:   return "bool";
    case PinType::String: return "string";
    case PinType::None:   return "none";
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
    Vec3 vec3Value{0, 0, 0};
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

    std::vector<FlowPin> inputs;
    std::vector<FlowPin> outputs;

    // Execute: read input values, compute, write output values.
    // The context provides access to the GameScene (for engine operations).
    virtual void execute(class FlowContext& ctx) = 0;
    virtual ~FlowNode() = default;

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
        // Type check: source output type must match target input type.
        if (src.outputs[sourcePin].type != tgt.inputs[targetPin].type) return;
        wires_.push_back({sourceNode, sourcePin, targetNode, targetPin});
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
};

// ============================================================================
// FlowContext — execution context (provides access to the GameScene)
// ============================================================================
class FlowContext {
public:
    // The GameScene the graph operates on. May be null (dry-run).
    class GameScene* scene = nullptr;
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

private:
    // Kahn's algorithm for topological sort. Returns ordered node indices,
    // or empty if a cycle exists.
    std::vector<int> topologicalSort(const FlowGraph& graph);
};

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
                if (out && in && out->type == in->type) {
                    in->floatValue = out->floatValue;
                    in->vec3Value = out->vec3Value;
                    in->boolValue = out->boolValue;
                    in->stringValue = out->stringValue;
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
            inArr.push_back(JsonValue::makeObject({
                {"name", JsonValue::makeString(pin.name)},
                {"type", JsonValue::makeString(pinTypeName(pin.type))},
            }));
        }
        std::vector<JsonValue> outArr;
        for (const auto& pin : node->outputs) {
            outArr.push_back(JsonValue::makeObject({
                {"name", JsonValue::makeString(pin.name)},
                {"type", JsonValue::makeString(pinTypeName(pin.type))},
            }));
        }
        nodeArr.push_back(JsonValue::makeObject({
            {"type", JsonValue::makeString(node->type)},
            {"label", JsonValue::makeString(node->label)},
            {"inputs", JsonValue::makeArray(std::move(inArr))},
            {"outputs", JsonValue::makeArray(std::move(outArr))},
        }));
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
        if (t == "SetPosition")       node = std::make_unique<SetPositionNode>();
        else if (t == "SetVelocity")  node = std::make_unique<SetVelocityNode>();
        else if (t == "CreateObject") node = std::make_unique<CreateObjectNode>();
        else if (t == "Add")          node = std::make_unique<AddNode>();
        else if (t == "Multiply")     node = std::make_unique<MultiplyNode>();
        else if (t == "If")          node = std::make_unique<IfNode>();
        else if (t == "AddVector")       node = std::make_unique<AddVectorNode>();
        else if (t == "SubtractVector")  node = std::make_unique<SubtractVectorNode>();
        else if (t == "MultiplyVector")  node = std::make_unique<MultiplyVectorNode>();
        else if (t == "LengthVector")    node = std::make_unique<LengthVectorNode>();
        else if (t == "Branch")          node = std::make_unique<BranchNode>();
        else if (t == "Gate")           node = std::make_unique<GateNode>();
        else {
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
                    else if (ts == "vec3") p.type = PinType::Vec3;
                    else if (ts == "bool") p.type = PinType::Bool;
                    else if (ts == "string") p.type = PinType::String;
                }
                pins.push_back(p);
            }
        };
        restorePins(nj.find("inputs"), node->inputs);
        restorePins(nj.find("outputs"), node->outputs);
        addNode(std::move(node));
    }

    if (wires->type() == JsonValue::Type::Array) {
        for (const auto& wj : wires->asArray()) {
            FlowWire w;
            w.sourceNode = static_cast<int>(wj.find("sourceNode")->asNumber());
            w.sourcePin  = static_cast<int>(wj.find("sourcePin")->asNumber());
            w.targetNode = static_cast<int>(wj.find("targetNode")->asNumber());
            w.targetPin  = static_cast<int>(wj.find("targetPin")->asNumber());
            wires_.push_back(w);
        }
    }
    return true;
}

} // namespace fm
