// FM Engine — Step 18h: Custom / Script Nodes tests.
//
// Covers (matching the 18h planning notes):
//   Pin Marshaling      — input pins (Float/Vec2/Vec3/Vec4/Bool) mapped
//                         to script variables; result cast to FlowPin
//   Dual Evaluation     — CPU execute() via the expression evaluator;
//                         emitMaterialWGSL translates the same AST
//                       (parity); unsupported -> fallback guard
//   Registry & Serial.  — ScriptNode registered via registerFlowNodeType;
//                         expression in params round-trips through
//                         serialize/deserialize

#include "rendering/MaterialNodes.h"
#include "scripting/ScriptNode.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(cond)) {                                                    \
            ++g_failures;                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                 \
    } while (0)

static fm::FlowNode* makeScriptNode(fm::FlowGraph& g, const std::string& expr,
                                     const std::string& outType = "float") {
    int idx = g.addNode(fm::createFlowNode("ScriptNode"));
    auto* node = g.node(idx);
    node->params = fm::JsonValue::makeObject({
        {"expr", fm::JsonValue::makeString(expr)},
        {"outputType", fm::JsonValue::makeString(outType)}});
    return node;
}

// ---- Registry ----

static void test_registry() {
    fm::registerScriptNodes();
    auto n = fm::createFlowNode("ScriptNode");
    CHECK(n != nullptr);
    if (n) {
        CHECK(n->type == "ScriptNode");
        CHECK(n->inputs.empty());
        CHECK(n->outputs.size() == 1);
        CHECK(n->outputs[0].type == fm::PinType::Float);
    }
}

// ---- Pin marshaling + CPU evaluation ----

static void test_float_arithmetic() {
    fm::registerScriptNodes();
    fm::FlowGraph g;
    auto* sn = makeScriptNode(g, "a + b * 2.0");
    sn->inputs.push_back({"a", fm::PinType::Float});
    sn->inputs.push_back({"b", fm::PinType::Float});
    sn->inputs[0].floatValue = 3.0f;
    sn->inputs[1].floatValue = 4.0f;
    fm::FlowContext ctx; sn->execute(ctx);
    // 3 + 4*2 = 11
    CHECK(std::fabs(sn->outputs[0].floatValue - 11.0f) < 1e-5f);
}

static void test_vec_component_access() {
    fm::registerScriptNodes();
    fm::FlowGraph g;
    auto* sn = makeScriptNode(g, "v.x + v.y * 2.0");
    sn->inputs.push_back({"v", fm::PinType::Vec3});
    sn->inputs[0].vec3Value = {5.0f, 1.5f, 0.0f};
    fm::FlowContext ctx; sn->execute(ctx);
    // 5 + 1.5*2 = 8
    CHECK(std::fabs(sn->outputs[0].floatValue - 8.0f) < 1e-5f);
}

static void test_bool_input() {
    fm::registerScriptNodes();
    fm::FlowGraph g;
    auto* sn = makeScriptNode(g, "flag");
    sn->inputs.push_back({"flag", fm::PinType::Bool});
    sn->inputs[0].boolValue = true;
    fm::FlowContext ctx; sn->execute(ctx);
    // bool -> 1.0; expr "flag" evaluates to 1.0
    CHECK(std::fabs(sn->outputs[0].floatValue - 1.0f) < 1e-5f);
}

static void test_functions() {
    fm::registerScriptNodes();
    fm::FlowGraph g;
    // lerp(0, 10, 0.25) = 2.5
    auto* sn = makeScriptNode(g, "lerp(a, b, t)");
    sn->inputs.push_back({"a", fm::PinType::Float});
    sn->inputs.push_back({"b", fm::PinType::Float});
    sn->inputs.push_back({"t", fm::PinType::Float});
    sn->inputs[0].floatValue = 0.0f;
    sn->inputs[1].floatValue = 10.0f;
    sn->inputs[2].floatValue = 0.25f;
    fm::FlowContext ctx; sn->execute(ctx);
    CHECK(std::fabs(sn->outputs[0].floatValue - 2.5f) < 1e-5f);

    // clamp(5, 0, 1) = 1
    auto* sn2 = makeScriptNode(g, "clamp(x, 0.0, 1.0)");
    sn2->inputs.push_back({"x", fm::PinType::Float});
    sn2->inputs[0].floatValue = 5.0f;
    fm::FlowContext ctx2; sn2->execute(ctx2);
    CHECK(std::fabs(sn2->outputs[0].floatValue - 1.0f) < 1e-5f);
}

static void test_parse_error_defaults() {
    fm::registerScriptNodes();
    fm::FlowGraph g;
    auto* sn = makeScriptNode(g, "a + + + broken");
    sn->inputs.push_back({"a", fm::PinType::Float});
    fm::FlowContext ctx; sn->execute(ctx);
    CHECK(sn->outputs[0].floatValue == 0.0f);
}

// ---- Dual evaluation: WGSL emission ----

static void test_wgsl_emission_parity() {
    fm::registerScriptNodes();
    fm::FlowGraph g;
    fm::registerMaterialNodes();
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    auto* sn = makeScriptNode(g, "a + b * 2.0");
    sn->inputs.push_back({"a", fm::PinType::Float});
    sn->inputs.push_back({"b", fm::PinType::Float});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(uv, 0, out, 0);
    // Find the ScriptNode index and wire its output to roughness.
    int snIdx = -1;
    for (int i = 0; i < g.nodeCount(); ++i)
        if (g.node(i) && g.node(i)->type == "ScriptNode") snIdx = i;
    CHECK(snIdx >= 0);
    g.addWire(snIdx, 0, out, 2);

    std::string wgsl = fm::emitMaterialShader(g);
    CHECK(wgsl.find("fn materialEval") != std::string::npos);
    CHECK(wgsl.find(" + ") != std::string::npos);
    CHECK(wgsl.find(" * ") != std::string::npos);
}

static void test_wgsl_fallback_guard() {
    fm::registerScriptNodes();
    fm::FlowGraph g;
    fm::registerMaterialNodes();
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    // Unknown function -> WGSL translation unsupported -> fallback guard.
    auto* sn = makeScriptNode(g, "mysteryFunc(a)");
    sn->inputs.push_back({"a", fm::PinType::Float});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(uv, 0, out, 0);
    int snIdx = -1;
    for (int i = 0; i < g.nodeCount(); ++i)
        if (g.node(i) && g.node(i)->type == "ScriptNode") snIdx = i;
    g.addWire(snIdx, 0, out, 2);

    std::string wgsl = fm::emitMaterialShader(g);
    CHECK(wgsl.find("WGSL translation unsupported") != std::string::npos);
    CHECK(wgsl.find("fn materialEval") != std::string::npos);  // still valid
}

// ---- Registry & serialization ----

static void test_serialize_roundtrip() {
    fm::registerScriptNodes();
    fm::FlowGraph g;
    auto* sn = makeScriptNode(g, "a * b + 1.0");
    sn->inputs.push_back({"a", fm::PinType::Float});
    sn->inputs.push_back({"b", fm::PinType::Float});

    std::string json = g.serialize();
    fm::FlowGraph g2;
    CHECK(g2.deserialize(json));
    CHECK(g2.nodeCount() == 1);

    // The expression survives the round-trip.
    auto* restored = g2.node(0);
    CHECK(restored != nullptr);
    CHECK(restored->type == "ScriptNode");
    auto* expr = restored->params.find("expr");
    CHECK(expr != nullptr);
    if (expr) CHECK(expr->asString() == "a * b + 1.0");

    // Re-execution matches.
    restored->inputs[0].floatValue = 3.0f;
    restored->inputs[1].floatValue = 4.0f;
    fm::FlowContext ctxR; restored->execute(ctxR);
    CHECK(std::fabs(restored->outputs[0].floatValue - 13.0f) < 1e-5f);
}

// ---- Integration: script node in a material graph ----

static void test_material_graph_with_script_node() {
    fm::registerScriptNodes();
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int noise = g.addNode(fm::createFlowNode("NoiseFbm"));
    g.node(noise)->params = fm::JsonValue::makeObject({
        {"seed", fm::JsonValue::makeNumber(1)},
        {"octaves", fm::JsonValue::makeNumber(3)},
        {"frequency", fm::JsonValue::makeNumber(1.0)},
        {"amplitude", fm::JsonValue::makeNumber(1.0)}});
    // Script node: roughness = noise * 0.5
    int snIdx = g.addNode(fm::createFlowNode("ScriptNode"));
    auto* sn = g.node(snIdx);
    sn->params = fm::JsonValue::makeObject({
        {"expr", fm::JsonValue::makeString("n * 0.5")},
        {"outputType", fm::JsonValue::makeString("float")}});
    sn->inputs.push_back({"n", fm::PinType::Float});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));

    g.addWire(uv, 0, noise, 0);
    g.addWire(noise, 0, snIdx, 0);
    g.addWire(snIdx, 0, out, 2);

    fm::PBRMaterial m = fm::bakeMaterial(g);
    CHECK(m.roughness >= 0.0f && m.roughness <= 1.0f);

    std::string wgsl = fm::emitMaterialShader(g);
    CHECK(wgsl.find("fn materialEval") != std::string::npos);
    CHECK(wgsl.find("* 0.5f") != std::string::npos);
}

int main() {
    test_registry();
    test_float_arithmetic();
    test_vec_component_access();
    test_bool_input();
    test_functions();
    test_parse_error_defaults();
    test_wgsl_emission_parity();
    test_wgsl_fallback_guard();
    test_serialize_roundtrip();
    test_material_graph_with_script_node();

    if (g_failures == 0) {
        std::printf("script_node_test: all %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("script_node_test: %d/%d checks FAILED\n", g_failures,
                g_checks);
    return 1;
}
