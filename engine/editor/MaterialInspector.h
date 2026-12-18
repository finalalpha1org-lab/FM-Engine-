#pragma once
// FM Engine — Material Inspector (Step 18f, slice 2).
//
// Editor-side inspector over a material FlowGraph. Built on the
// Material Maker slice 1 facilities (engine/rendering/MaterialNodes.h)
// and the Flow system (engine/scripting/Flow.h). This is a NEW
// editor-side facility — it does not modify any existing engine system.
//
// Provides:
//   - Node view (type, label, pin counts, material-node flag)
//   - Parameter view/edit (seed, octaves, texture, fallbackColor, op,
//     mode, swizzle, ...) — the controls the editor UI wires to
//   - Preview bake (bakeMaterial) with a formatted PBR summary
//   - WGSL emission view (emitMaterialShader)
//   - Text panel formatting (formatPanel)
//
// Unlike FlowInspector (read-only), the MaterialInspector is editable:
// it holds a non-const FlowGraph* so the inspector can change node
// parameters and re-bake.

#include "rendering/MaterialNodes.h"
#include "scripting/Flow.h"

#include <map>
#include <string>
#include <vector>

namespace fm {

class MaterialInspector {
public:
    // `graph` must remain alive for the inspector's lifetime.
    explicit MaterialInspector(FlowGraph* graph) : graph_(graph) {}

    // ---- Node view ----
    struct NodeInfo {
        int index = -1;
        std::string type;
        std::string label;
        int inputCount = 0;
        int outputCount = 0;
        bool isMaterialNode = false;
    };

    std::vector<NodeInfo> listNodes() const {
        std::vector<NodeInfo> result;
        if (!graph_) return result;
        for (int i = 0; i < graph_->nodeCount(); ++i) {
            const FlowNode* node = graph_->node(i);
            if (!node) continue;
            NodeInfo info;
            info.index = i;
            info.type = node->type;
            info.label = node->label;
            info.inputCount = static_cast<int>(node->inputs.size());
            info.outputCount = static_cast<int>(node->outputs.size());
            info.isMaterialNode = isMaterialNodeType(node->type);
            result.push_back(std::move(info));
        }
        return result;
    }

    NodeInfo getNode(int index) const {
        NodeInfo info;
        if (!graph_) return info;
        const FlowNode* node = graph_->node(index);
        if (!node) return info;
        info.index = index;
        info.type = node->type;
        info.label = node->label;
        info.inputCount = static_cast<int>(node->inputs.size());
        info.outputCount = static_cast<int>(node->outputs.size());
        info.isMaterialNode = isMaterialNodeType(node->type);
        return info;
    }

    // ---- Parameter view/edit ----
    struct ParamInfo {
        std::string key;
        std::string valueStr;   // formatted for display
        JsonValue value;        // raw value
    };

    // Lists all params of a node (empty for nodes without params).
    std::vector<ParamInfo> listParams(int nodeIndex) const {
        std::vector<ParamInfo> result;
        if (!graph_) return result;
        const FlowNode* node = graph_->node(nodeIndex);
        if (!node) return result;
        for (const auto& pair : node->params.asObject()) {
            ParamInfo info;
            info.key = pair.first;
            info.value = pair.second;
            info.valueStr = formatJsonValue(pair.second);
            result.push_back(std::move(info));
        }
        return result;
    }

    // Sets a param to an arbitrary JSON value. Returns false if the
    // node or key is missing.
    bool setParam(int nodeIndex, const std::string& key,
                  const JsonValue& value) {
        if (!graph_) return false;
        FlowNode* node = graph_->node(nodeIndex);
        if (!node) return false;
        // Rebuild the params object with the updated key.
        std::vector<std::pair<std::string, JsonValue>> pairs;
        for (const auto& pair : node->params.asObject()) {
            if (pair.first == key)
                pairs.emplace_back(key, value);
            else
                pairs.push_back(pair);
        }
        if (!node->params.find(key))
            pairs.emplace_back(key, value);
        node->params = JsonValue::makeObject(std::move(pairs));
        return true;
    }

    bool setParamNumber(int nodeIndex, const std::string& key, double v) {
        return setParam(nodeIndex, key, JsonValue::makeNumber(v));
    }
    bool setParamInt(int nodeIndex, const std::string& key, int v) {
        return setParam(nodeIndex, key, JsonValue::makeNumber(v));
    }
    bool setParamString(int nodeIndex, const std::string& key,
                        const std::string& v) {
        return setParam(nodeIndex, key, JsonValue::makeString(v));
    }
    bool setParamVec4(int nodeIndex, const std::string& key, const Vec4& v) {
        return setParam(nodeIndex, key,
                        JsonValue::makeArray({JsonValue::makeNumber(v.x),
                                              JsonValue::makeNumber(v.y),
                                              JsonValue::makeNumber(v.z),
                                              JsonValue::makeNumber(v.w)}));
    }

    // ---- Preview bake ----
    struct Preview {
        bool success = false;
        PBRMaterial material;
        std::string summary;
    };

    // Bakes the graph on the CPU and returns the PBRMaterial plus a
    // formatted summary. Re-bakes every call so param edits reflect.
    Preview bakePreview() const {
        Preview p;
        if (!graph_) return p;
        p.material = bakeMaterial(*graph_);
        p.success = true;

        const Vec4& a = p.material.albedo;
        std::string s;
        s += "Albedo:    (" + trimFloat(a.x) + ", " + trimFloat(a.y) +
             ", " + trimFloat(a.z) + ", " + trimFloat(a.w) + ")\n";
        s += "Metallic:  " + trimFloat(p.material.metallic) + "\n";
        s += "Roughness: " + trimFloat(p.material.roughness) + "\n";
        s += "NormalScale: " + trimFloat(p.material.normalScale) + "\n";
        s += "AO:        " + trimFloat(p.material.ao) + "\n";
        p.summary = s;
        return p;
    }

    // ---- WGSL emission ----
    // Returns the generated WGSL shader for the graph.
    std::string wgslSource() const {
        if (!graph_) return "";
        return emitMaterialShader(*graph_);
    }

    // ---- Graph JSON ----
    std::string getSerialized() const {
        if (!graph_) return "";
        return graph_->serialize();
    }

    // ---- Text panel ----
    std::string formatPanel() const {
        if (!graph_) return "=== MaterialInspector: null graph ===\n";

        std::string out;
        out += "=== Material Graph ===\n";
        int matNodes = 0;
        auto nodes = listNodes();
        for (const auto& n : nodes)
            if (n.isMaterialNode) ++matNodes;
        out += "Nodes: " + std::to_string(nodes.size()) +
               " (material: " + std::to_string(matNodes) + ")\n";
        out += "Wires: " + std::to_string(graph_->wireCount()) + "\n";

        out += "--- Nodes ---\n";
        for (const auto& n : nodes) {
            out += "  [" + std::to_string(n.index) + "] " + n.type +
                   " (" + n.label + ")" +
                   " [" + std::to_string(n.inputCount) + " in, " +
                   std::to_string(n.outputCount) + " out]" +
                   (n.isMaterialNode ? " [material]" : "") + "\n";
        }

        out += "--- Node Parameters ---\n";
        for (const auto& n : nodes) {
            auto params = listParams(n.index);
            if (params.empty()) continue;
            out += "  [" + std::to_string(n.index) + "] " + n.type + ":\n";
            for (const auto& p : params) {
                out += "      " + p.key + " = " + p.valueStr + "\n";
            }
        }

        Preview pv = bakePreview();
        out += "--- Preview Bake ---\n";
        out += "  Success: " + std::string(pv.success ? "yes" : "no") + "\n";
        if (pv.success) out += "  " + pv.summary;

        out += "--- WGSL ---\n";
        std::string wgsl = wgslSource();
        out += "  Length: " + std::to_string(wgsl.size()) + " bytes\n";
        out += "  Has materialEval: " +
               std::string(wgsl.find("fn materialEval") != std::string::npos
                               ? "yes" : "no") + "\n";
        return out;
    }

private:
    static bool isMaterialNodeType(const std::string& type) {
        // Material node types registered by registerMaterialNodes().
        return type == "MaterialUVInput" || type == "TextureSample" ||
               type == "Noise2D" || type == "NoiseFbm" || type == "Voronoi" ||
               type == "MaterialMath" || type == "MaterialMix" ||
               type == "MaterialBlend" || type == "Swizzle" ||
               type == "MaterialClamp" || type == "PBRMaterialOutput";
    }

    static std::string formatJsonValue(const JsonValue& v) {
        switch (v.type()) {
            case JsonValue::Type::Number:
                return trimFloat(v.asNumber());
            case JsonValue::Type::String:
                return v.asString();
            case JsonValue::Type::Bool:
                return v.asBool() ? "true" : "false";
            case JsonValue::Type::Array: {
                std::string s = "[";
                for (std::size_t i = 0; i < v.asArray().size(); ++i) {
                    if (i) s += ", ";
                    s += formatJsonValue(v.asArray()[i]);
                }
                return s + "]";
            }
            case JsonValue::Type::Object:
                return "{...}";
            default:
                return "null";
        }
    }

    static std::string trimFloat(double v) {
        std::ostringstream os;
        os.setf(std::ios::fixed);
        os.precision(4);
        os << v;
        return os.str();
    }

    FlowGraph* graph_;
};

} // namespace fm
