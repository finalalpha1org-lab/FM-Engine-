// FM Engine — Step 18g: Node Groups tests.
//
// Covers:
//   registerFlowNodeGroup — material + generic group registration,
//                          exposed input/output interface computation
//   GroupNode (material)  — execute in a parent graph, outputs flow
//                          through to a parent PBRMaterialOutput
//   GroupNode (generic)   — execute, terminal outputs exposed
//   WGSL emission         — material group inlines a scoped function,
//                          5 PBR channels extracted
//   Serialize/deserialize — group nodes reconstruct by name
//   Cycle detection       — groups do not break cycle detection

#include "rendering/MaterialNodes.h"
#include "scripting/FlowGroups.h"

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

// Builds a material sub-graph: uv -> NoiseFbm -> roughness channel.
// Exposed input: uv (the free input of NoiseFbm).
static fm::FlowGraph makeRoughnessGroup() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int noise = g.addNode(fm::createFlowNode("NoiseFbm"));
    auto* n = g.node(noise);
    n->params = fm::JsonValue::makeObject({
        {"seed", fm::JsonValue::makeNumber(9)},
        {"octaves", fm::JsonValue::makeNumber(4)},
        {"frequency", fm::JsonValue::makeNumber(1.0)},
        {"amplitude", fm::JsonValue::makeNumber(1.0)}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(uv, 0, noise, 0);
    g.addWire(noise, 0, out, 2);  // roughness channel
    return g;
}

// Builds a generic (scripting) sub-graph: two Add nodes, output = sum.
static fm::FlowGraph makeAdderGroup() {
    fm::FlowGraph g;
    int a = g.addNode(fm::createFlowNode("Add"));
    int b = g.addNode(fm::createFlowNode("Add"));
    // a: 2 + 3 (constants on unwired inputs)
    g.node(a)->inputs[0].floatValue = 2.0f;
    g.node(a)->inputs[1].floatValue = 3.0f;
    // b: a_out + 4
    g.node(b)->inputs[0].floatValue = 4.0f;
    g.addWire(a, 0, b, 1);
    return g;
}

static void test_material_group_registration() {
    fm::registerMaterialNodes();
    fm::FlowGraph sub = makeRoughnessGroup();
    fm::registerFlowNodeGroup("roughness_group", std::move(sub));

    const fm::FlowNodeGroup* g = fm::lookupFlowNodeGroup("roughness_group");
    CHECK(g != nullptr);
    CHECK(g->isMaterial);
    // Exposed inputs: the free uv input of NoiseFbm (1 input).
    CHECK(g->inputs.size() == 1);
    CHECK(g->inputs[0].pin.type == fm::PinType::Vec2);
    // Material groups expose 5 PBR channels.
    CHECK(g->outputs.size() == 5);
    CHECK(g->outputs[0].pin.type == fm::PinType::Vec4);   // albedo
    CHECK(g->outputs[1].pin.type == fm::PinType::Float);  // metallic
    CHECK(g->outputs[2].pin.type == fm::PinType::Float);  // roughness
    CHECK(g->outputs[3].pin.type == fm::PinType::Vec3);   // normal
    CHECK(g->outputs[4].pin.type == fm::PinType::Float);  // ao
}

static void test_material_group_execute() {
    fm::registerMaterialNodes();
    fm::FlowGraph sub = makeRoughnessGroup();
    fm::registerFlowNodeGroup("roughness_group", std::move(sub));

    // Parent graph: a group node feeds a parent PBRMaterialOutput roughness.
    fm::FlowGraph parent;
    int uv = parent.addNode(fm::createFlowNode("MaterialUVInput"));
    int grp = parent.addNode(fm::createFlowNode("roughness_group"));
    int out = parent.addNode(fm::createFlowNode("PBRMaterialOutput"));
    parent.addWire(uv, 0, grp, 0);   // uv -> group input
    parent.addWire(grp, 2, out, 2);  // group roughness -> parent roughness

    fm::FlowExecutor exec;
    CHECK(!exec.hasCycle(parent));

    fm::PBRMaterial m = fm::bakeMaterial(parent);
    // The group computes roughness from fbm (in [0,1]); parent passes it
    // through to the output roughness channel.
    CHECK(m.roughness >= 0.0f && m.roughness <= 1.0f);
    // Albedo defaults to white (group albedo channel unwired -> default).
    CHECK(std::fabs(m.albedo.x - 1.0f) < 1e-5f);
}

static void test_material_group_wgsl() {
    fm::registerMaterialNodes();
    fm::FlowGraph sub = makeRoughnessGroup();
    fm::registerFlowNodeGroup("roughness_group", std::move(sub));

    fm::FlowGraph parent;
    int uv = parent.addNode(fm::createFlowNode("MaterialUVInput"));
    int grp = parent.addNode(fm::createFlowNode("roughness_group"));
    int out = parent.addNode(fm::createFlowNode("PBRMaterialOutput"));
    parent.addWire(uv, 0, grp, 0);
    parent.addWire(grp, 2, out, 2);

    std::string wgsl = fm::emitMaterialShader(parent);
    CHECK(wgsl.find("fn group_roughness_group") != std::string::npos);
    CHECK(wgsl.find("fn materialEval") != std::string::npos);
    // The group function is called and channels extracted.
    CHECK(wgsl.find(".albedo") != std::string::npos);
    CHECK(wgsl.find(".roughness") != std::string::npos);
    CHECK(wgsl.find("fbm2D") != std::string::npos);
}

static void test_generic_group_execute() {
    fm::FlowGraph sub = makeAdderGroup();
    fm::registerFlowNodeGroup("adder_group", std::move(sub));

    const fm::FlowNodeGroup* g = fm::lookupFlowNodeGroup("adder_group");
    CHECK(g != nullptr);
    CHECK(!g->isMaterial);
    // Generic group exposes terminal outputs. The Adder sub-graph's
    // final Add output (b.result) is terminal -> 1 output.
    CHECK(g->outputs.size() == 1);
    CHECK(g->outputs[0].pin.type == fm::PinType::Float);

    // Parent graph: use the adder group, read its output.
    fm::FlowGraph parent;
    int grp = parent.addNode(fm::createFlowNode("adder_group"));
    int sink = parent.addNode(fm::createFlowNode("Print"));
    // Print has no float input; just execute and check the group output.
    fm::FlowContext ctx;
    fm::FlowExecutor exec;
    CHECK(exec.execute(parent, ctx));

    // The adder computes (2+3) + 4 = 9; the group's terminal output is
    // the final Add's result = 9.
    auto* grpNode = parent.node(grp);
    CHECK(grpNode != nullptr);
    CHECK(grpNode->outputs.size() >= 1);
    CHECK(std::fabs(grpNode->outputs[0].floatValue - 9.0f) < 1e-5f);
}

static void test_serialize_with_group() {
    fm::registerMaterialNodes();
    fm::FlowGraph sub = makeRoughnessGroup();
    fm::registerFlowNodeGroup("roughness_group", std::move(sub));

    fm::FlowGraph parent;
    int uv = parent.addNode(fm::createFlowNode("MaterialUVInput"));
    int grp = parent.addNode(fm::createFlowNode("roughness_group"));
    int out = parent.addNode(fm::createFlowNode("PBRMaterialOutput"));
    parent.addWire(uv, 0, grp, 0);
    parent.addWire(grp, 2, out, 2);

    std::string json = parent.serialize();
    fm::FlowGraph restored;
    CHECK(restored.deserialize(json));
    CHECK(restored.nodeCount() == parent.nodeCount());

    // The restored group node has the same type and pin counts.
    bool foundGroup = false;
    for (int i = 0; i < restored.nodeCount(); ++i) {
        fm::FlowNode* n = restored.node(i);
        if (n && n->type == "roughness_group") {
            foundGroup = true;
            CHECK(n->inputs.size() == 1);
            CHECK(n->outputs.size() == 5);
        }
    }
    CHECK(foundGroup);

    // Re-bake the restored graph matches the original.
    fm::PBRMaterial a = fm::bakeMaterial(parent);
    fm::PBRMaterial b = fm::bakeMaterial(restored);
    CHECK(a.roughness == b.roughness);
}

static void test_group_cycle_detection() {
    fm::registerMaterialNodes();
    fm::FlowGraph sub = makeRoughnessGroup();
    fm::registerFlowNodeGroup("roughness_group", std::move(sub));

    // A group feeding itself through a cycle is not possible directly
    // (a group's output feeds a parent node). Verify a normal parent
    // with a group has no cycle.
    fm::FlowGraph parent;
    int uv = parent.addNode(fm::createFlowNode("MaterialUVInput"));
    int grp = parent.addNode(fm::createFlowNode("roughness_group"));
    int out = parent.addNode(fm::createFlowNode("PBRMaterialOutput"));
    parent.addWire(uv, 0, grp, 0);
    parent.addWire(grp, 2, out, 2);
    fm::FlowExecutor exec;
    CHECK(!exec.hasCycle(parent));
}

int main() {
    test_material_group_registration();
    test_material_group_execute();
    test_material_group_wgsl();
    test_generic_group_execute();
    test_serialize_with_group();
    test_group_cycle_detection();

    if (g_failures == 0) {
        std::printf("flow_groups_test: all %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("flow_groups_test: %d/%d checks FAILED\n", g_failures,
                g_checks);
    return 1;
}
