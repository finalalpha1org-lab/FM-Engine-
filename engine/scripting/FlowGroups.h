#pragma once
// FM Engine — Node Groups (Step 18g).
//
// Reusable sub-graphs exposed as single nodes, for BOTH material graphs
// and scripting graphs. A group is a named FlowGraph with a computed
// interface (exposed input/output pins); inserting a group into a parent
// graph drops in a single node that executes (CPU) and, for material
// groups, inlines the sub-graph's WGSL.
//
//   GroupNode (in a parent graph)
//     inputs  -> exposed free inputs of the inner graph
//     outputs -> material groups: 5 PBR channels (albedo, metallic,
//                roughness, normal, ao); generic groups: terminal
//                inner outputs
//
//   execute()  : copies parent input values into the inner graph's free
//                inputs, runs the inner executor, copies outputs back.
//   emitWgsl() : material groups emit a scoped `fn group_<name>(...) ->
//                MaterialOutput` (via emitMaterialGraphBody) so inner
//                variable names never collide with the parent.
//
// Groups are registered at startup via registerFlowNodeGroup(); the
// group name becomes a node type, so FlowGraph::deserialize reconstructs
// group nodes through the standard createFlowNode() factory.

#include "rendering/MaterialNodes.h"
#include "scripting/Flow.h"

#include <map>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

namespace fm {

// Forward declaration — createGroupNode is defined after GroupNode but
// referenced by registerFlowNodeGroup()'s factory lambda. A declaration
// is sufficient here; the definition (which needs the complete
// GroupNode type) appears below.
std::unique_ptr<FlowNode> createGroupNode(const std::string& name);

// ============================================================================
// FlowNodeGroup — a named, reusable sub-graph definition
// ============================================================================

// An exposed pin maps a group-level pin to a specific pin inside the
// inner graph, so execution/emission can address it by index.
struct ExposedPin {
    FlowPin pin;             // group-level pin (name/type/default)
    int innerNodeIdx = -1;   // node index within the inner graph
    int innerPinIdx = -1;    // pin index within that node
    bool isOutput = false;   // true if mapped to an inner OUTPUT pin
                             // (e.g. the uv entry of a material group)
};

struct FlowNodeGroup {
    std::string name;
    FlowGraph graph;                         // the sub-graph (owned)
    std::vector<ExposedPin> inputs;          // free inner inputs
    std::vector<ExposedPin> outputs;         // material: 5 channels; generic: terminals
    bool isMaterial = false;                 // true if inner graph has PBRMaterialOutput
};

// ============================================================================
// Group registry
// ============================================================================

inline std::map<std::string, std::unique_ptr<FlowNodeGroup>>&
flowNodeGroupRegistry() {
    static std::map<std::string, std::unique_ptr<FlowNodeGroup>> registry;
    return registry;
}

inline const FlowNodeGroup* lookupFlowNodeGroup(const std::string& name) {
    auto it = flowNodeGroupRegistry().find(name);
    return it == flowNodeGroupRegistry().end() ? nullptr : it->second.get();
}

// Registers a named sub-graph as a reusable node group. Computes the
// exposed interface and registers a node type so group instances can be
// created/deserialized by name. Idempotent (re-registering replaces).
inline void registerFlowNodeGroup(const std::string& name, FlowGraph&& graph) {
    auto group = std::make_unique<FlowNodeGroup>();
    group->name = name;
    group->graph = std::move(graph);

    // Detect material groups: inner graph contains PBRMaterialOutput.
    for (int i = 0; i < group->graph.nodeCount(); ++i) {
        const FlowNode* n = group->graph.node(i);
        if (n && n->type == "PBRMaterialOutput") {
            group->isMaterial = true;
            break;
        }
    }

    // Compute exposed inputs.
    std::map<std::pair<int, int>, bool> wiredInputs;
    for (const auto& w : group->graph.wires()) {
        if (w.targetNode >= 0 && w.targetPin >= 0)
            wiredInputs[{w.targetNode, w.targetPin}] = true;
    }

    if (group->isMaterial) {
        // Material groups always expose `uv` as the first input, mapped
        // to the inner UVInput node's output (so the parent can drive
        // the shader coordinate). The inner UVInput's execute is
        // suppressed when a group drives it.
        for (int i = 0; i < group->graph.nodeCount(); ++i) {
            const FlowNode* n = group->graph.node(i);
            if (n && n->type == "MaterialUVInput") {
                ExposedPin ep;
                ep.pin.name = "uv";
                ep.pin.type = PinType::Vec2;
                ep.pin.vec2Value = {0.5f, 0.5f};
                ep.innerNodeIdx = i;
                ep.innerPinIdx = 0;       // UVInput's output pin
                ep.isOutput = true;
                group->inputs.push_back(std::move(ep));
                break;
            }
        }
    }

    // Free inner inputs (unwired input pins) follow the uv entry.
    for (int i = 0; i < group->graph.nodeCount(); ++i) {
        const FlowNode* n = group->graph.node(i);
        if (!n) continue;
        // For material groups, PBRMaterialOutput's inputs are material
        // parameters (driven by the group's 5 output channels), not
        // group inputs — skip them.
        if (group->isMaterial && n->type == "PBRMaterialOutput") continue;
        for (std::size_t p = 0; p < n->inputs.size(); ++p) {
            if (wiredInputs.count({i, static_cast<int>(p)})) continue;
            ExposedPin ep;
            ep.pin = n->inputs[p];
            // Disambiguate the exposed name: "<label>.<pin>".
            ep.pin.name = n->label + "." + n->inputs[p].name;
            ep.innerNodeIdx = i;
            ep.innerPinIdx = static_cast<int>(p);
            group->inputs.push_back(std::move(ep));
        }
    }

    // Compute exposed outputs.
    if (group->isMaterial) {
        // 5 PBR channels, mirroring PBRMaterialOutput's inputs.
        const char* names[5] = {"albedo", "metallic", "roughness",
                                "normal", "ao"};
        PinType types[5] = {PinType::Vec4, PinType::Float, PinType::Float,
                            PinType::Vec3, PinType::Float};
        // Defaults mirror PBRMaterialOutputNode.
        Vec4 alb{1, 1, 1, 1};
        float met = 0.0f, rough = 0.5f, ao = 1.0f;
        Vec3 nrm{0, 0, 1};
        float* defs[5] = {nullptr, &met, &rough, nullptr, &ao};
        Vec4* albDef = &alb;
        Vec3* nrmDef = &nrm;
        for (int k = 0; k < 5; ++k) {
            ExposedPin ep;
            ep.pin.name = names[k];
            ep.pin.type = types[k];
            if (k == 0) ep.pin.vec4Value = *albDef;
            else if (k == 1) ep.pin.floatValue = *defs[k];
            else if (k == 2) ep.pin.floatValue = *defs[k];
            else if (k == 3) ep.pin.vec3Value = *nrmDef;
            else if (k == 4) ep.pin.floatValue = *defs[k];
            // Material outputs read from ctx.material after execution,
            // so innerNodeIdx/innerPinIdx are not used.
            group->outputs.push_back(std::move(ep));
        }
    } else {
        // Generic groups: terminal inner outputs (output pins not wired
        // to any inner input).
        std::map<std::pair<int, int>, bool> consumedOutputs;
        for (const auto& w : group->graph.wires()) {
            if (w.sourceNode >= 0 && w.sourcePin >= 0)
                consumedOutputs[{w.sourceNode, w.sourcePin}] = true;
        }
        for (int i = 0; i < group->graph.nodeCount(); ++i) {
            const FlowNode* n = group->graph.node(i);
            if (!n) continue;
            for (std::size_t p = 0; p < n->outputs.size(); ++p) {
                if (consumedOutputs.count({i, static_cast<int>(p)})) continue;
                ExposedPin ep;
                ep.pin = n->outputs[p];
                ep.pin.name = n->label + "." + n->outputs[p].name;
                ep.innerNodeIdx = i;
                ep.innerPinIdx = static_cast<int>(p);
                group->outputs.push_back(std::move(ep));
            }
        }
    }

    flowNodeGroupRegistry()[name] = std::move(group);

    // Register a node type so group instances can be created/serialized.
    registerFlowNodeType(name, [name]() {
        return createGroupNode(name);
    });
}

// ============================================================================
// GroupNode — a FlowNode that executes/inline a registered group
// ============================================================================

class GroupNode : public MaterialNode {
public:
    std::string groupName;   // name of the registered group
    FlowGraph innerGraph;    // per-instance mutable copy of the group graph

    void execute(FlowContext& ctx) override {
        const FlowNodeGroup* g = lookupFlowNodeGroup(groupName);
        if (!g) return;

        // Copy parent input values into the inner graph's exposed pins.
        for (std::size_t i = 0; i < inputs.size() && i < g->inputs.size(); ++i) {
            FlowNode* inner = innerGraph.node(g->inputs[i].innerNodeIdx);
            if (!inner) continue;
            if (g->inputs[i].isOutput) {
                // Mapped to an inner output pin (e.g. uv -> UVInput
                // output). Set it directly and suppress the node's own
                // execute so it does not overwrite the driven value.
                if (auto* uvNode = dynamic_cast<UVInputNode*>(inner))
                    uvNode->suppressExecute = true;
                FlowPin& outPin = inner->outputs[g->inputs[i].innerPinIdx];
                copyPinValue(outPin, inputs[i]);
            } else {
                FlowPin& innerPin = inner->inputs[g->inputs[i].innerPinIdx];
                copyPinValue(innerPin, inputs[i]);
            }
        }

        // Run the inner graph (on the per-instance copy, so the shared
        // group definition is never mutated).
        FlowContext innerCtx;
        innerCtx.material = PBRMaterial();
        FlowExecutor executor;
        if (!executor.execute(innerGraph, innerCtx)) return;

        // Copy outputs back.
        if (g->isMaterial) {
            // 5 PBR channels from ctx.material.
            if (outputs.size() >= 5) {
                outputs[0].vec4Value = innerCtx.material.albedo;
                outputs[1].floatValue = innerCtx.material.metallic;
                outputs[2].floatValue = innerCtx.material.roughness;
                outputs[3].vec3Value = {0, 0, 1};  // normal not stored
                outputs[4].floatValue = innerCtx.material.ao;
            }
        } else {
            for (std::size_t i = 0; i < outputs.size() && i < g->outputs.size(); ++i) {
                const FlowNode* inner = innerGraph.node(g->outputs[i].innerNodeIdx);
                if (!inner) continue;
                copyPinValue(outputs[i], inner->outputs[g->outputs[i].innerPinIdx]);
            }
        }
    }

    // Material groups inline the inner WGSL in a scoped function so
    // inner variable names never collide with the parent graph.
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const FlowNodeGroup* g = lookupFlowNodeGroup(groupName);
        if (!g || !g->isMaterial) {
            out << "    // (group '" << groupName
                << "' is not a material group; no WGSL)\n";
            return;
        }

        const std::string fnName = "group_" + groupName;

        // Function parameters from the exposed inputs. The uv entry
        // (input 0 of a material group) is named `uv` so the inner
        // UVInput's `uv` reference resolves to this parameter.
        std::string params;
        std::string callArgs;
        for (std::size_t i = 0; i < g->inputs.size(); ++i) {
            const std::string pname =
                (i == 0 && g->inputs[i].pin.name == "uv") ? "uv"
                                                          : "gp" + std::to_string(i);
            if (i) { params += ", "; callArgs += ", "; }
            params += pname + ": " + wgslPinType(g->inputs[i].pin.type);
            // Resolve the call argument: the parent's input var, or the
            // pin's default literal if unwired.
            if (auto* v = emit(static_cast<int>(i)))
                callArgs += *v;
            else
                callArgs += wgslDefault(g->inputs[i].pin);
        }

        out << "    fn " << fnName << "(" << params
            << ") -> MaterialOutput {\n";

        // Build the inner input-var map: exposed input i -> its param.
        std::map<std::pair<int, int>, std::string> inVars;
        for (std::size_t i = 0; i < g->inputs.size(); ++i) {
            const std::string pname =
                (i == 0 && g->inputs[i].pin.name == "uv") ? "uv"
                                                          : "gp" + std::to_string(i);
            inVars[{g->inputs[i].innerNodeIdx, g->inputs[i].innerPinIdx}] =
                pname;
        }
        std::string innerOut = emitMaterialGraphBody(g->graph, out, inVars);
        if (innerOut.empty()) {
            out << "        // ERROR: inner group graph has no PBRMaterialOutput\n";
            out << "        return MaterialOutput(vec4<f32>(1.0), vec3<f32>(0.0, 0.0, 1.0), 0.0, 0.5, 1.0);\n";
        } else {
            out << "        return " << innerOut << ";\n";
        }
        out << "    }\n";

        // Call the group function and extract the 5 PBR channels.
        const std::string grpVar = outVar(nodeIdx, 0) + "_grp";
        out << "    var " << grpVar << " : MaterialOutput = " << fnName
            << "(" << callArgs << ");\n";
        const char* fields[5] = {"albedo", "metallic", "roughness",
                                 "normal", "ao"};
        for (int k = 0; k < 5 && k < static_cast<int>(outputs.size()); ++k) {
            out << "    var " << outVar(nodeIdx, k) << " : "
                << wgslPinType(outputs[k].type) << " = " << grpVar << "."
                << fields[k] << ";\n";
        }
    }

private:
    // Copies the value from one pin to another (type must match).
    static void copyPinValue(FlowPin& dst, const FlowPin& src) {
        if (dst.type != src.type) return;
        dst.floatValue = src.floatValue;
        dst.intValue = src.intValue;
        dst.vec2Value = src.vec2Value;
        dst.vec3Value = src.vec3Value;
        dst.vec4Value = src.vec4Value;
        dst.boolValue = src.boolValue;
        dst.stringValue = src.stringValue;
    }
};

// Creates a GroupNode for a registered group, copying its exposed pins
// and a per-instance mutable copy of the inner graph.
inline std::unique_ptr<FlowNode> createGroupNode(const std::string& name) {
    auto node = std::make_unique<GroupNode>();
    node->groupName = name;
    if (const FlowNodeGroup* g = lookupFlowNodeGroup(name)) {
        for (const auto& ep : g->inputs)
            node->inputs.push_back(ep.pin);
        for (const auto& ep : g->outputs)
            node->outputs.push_back(ep.pin);
        // Copy the inner graph (serialize/deserialize) so each group
        // instance has isolated, mutable execution state.
        node->innerGraph.deserialize(g->graph.serialize());
    }
    node->type = name;
    node->label = name;
    return node;
}

} // namespace fm
