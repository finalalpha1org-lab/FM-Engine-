// Material Maker slice 1 tests (Step 18f): material nodes, CPU bake,
// WGSL emission, serialization.

#include <cmath>
#include <cstdio>
#include <string>

#include "rendering/MaterialNodes.h"
#include "scripting/Flow.h"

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

// Builds a reference graph:
//   uv -> TextureSample -> albedo
//   uv -> NoiseFbm -> Clamp -> roughness
//   Math(0.2, 0.5, mul) -> metallic
//   PBRMaterialOutput(albedo, metallic, roughness, normal, ao)
static void buildReferenceGraph2(fm::FlowGraph& g) {
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    int noise = g.addNode(fm::createFlowNode("NoiseFbm"));
    auto* noiseNode = g.node(noise);
    noiseNode->params = fm::JsonValue::makeObject({
        {"seed", fm::JsonValue::makeNumber(7)},
        {"octaves", fm::JsonValue::makeNumber(4)},
        {"frequency", fm::JsonValue::makeNumber(2.0)},
        {"amplitude", fm::JsonValue::makeNumber(1.0)}});
    int clamp = g.addNode(fm::createFlowNode("MaterialClamp"));
    // Math node for metallic: 0.2 * 0.5 = 0.1.
    int math2 = g.addNode(fm::createFlowNode("MaterialMath"));
    auto* math2Node = g.node(math2);
    math2Node->params = fm::JsonValue::makeObject({
        {"op", fm::JsonValue::makeString("mul")}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));

    // math inputs default 0 — set constants directly on the unwired pins.
    g.node(math2)->inputs[0].floatValue = 0.2f;
    g.node(math2)->inputs[1].floatValue = 0.5f;

    g.addWire(uv, 0, tex, 0);       // uv -> texture uv
    g.addWire(uv, 0, noise, 0);     // uv -> noise position
    g.addWire(noise, 0, clamp, 0);  // fbm -> clamp value
    g.addWire(tex, 0, out, 0);      // albedo -> output
    g.addWire(math2, 0, out, 1);    // metallic -> output
    g.addWire(clamp, 0, out, 2);    // roughness -> output
}

static void test_registry() {
    fm::registerMaterialNodes();
    const char* types[] = {
        "MaterialUVInput", "TextureSample", "Noise2D", "NoiseFbm",
        "Voronoi", "MaterialMath", "MaterialMix", "MaterialBlend",
        "Swizzle", "MaterialClamp", "PBRMaterialOutput"};
    for (const char* t : types) {
        auto n = fm::createFlowNode(t);
        CHECK(n != nullptr);
        if (n) CHECK(n->type == t);
    }
}

static void test_cpu_bake() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    buildReferenceGraph2(g);

    fm::FlowExecutor executor;
    CHECK(!executor.hasCycle(g));

    fm::PBRMaterial m = fm::bakeMaterial(g);

    // TextureSample with no texture path -> fallback color (0.8,0.8,0.8,1).
    CHECK(std::fabs(m.albedo.x - 0.8f) < 1e-5f);
    CHECK(std::fabs(m.albedo.y - 0.8f) < 1e-5f);
    CHECK(std::fabs(m.albedo.w - 1.0f) < 1e-5f);

    // Metallic = 0.2 * 0.5 = 0.1.
    CHECK(std::fabs(m.metallic - 0.1f) < 1e-5f);

    // Roughness = clamp(fbm, 0, 1); fbm is in [0,1] -> in [0,1].
    CHECK(m.roughness >= 0.0f && m.roughness <= 1.0f);

    // AO default 1.
    CHECK(std::fabs(m.ao - 1.0f) < 1e-5f);
}

static void test_bake_determinism() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    buildReferenceGraph2(g);

    fm::PBRMaterial a = fm::bakeMaterial(g);
    fm::PBRMaterial b = fm::bakeMaterial(g);
    CHECK(a.albedo.x == b.albedo.x);
    CHECK(a.albedo.y == b.albedo.y);
    CHECK(a.metallic == b.metallic);
    CHECK(a.roughness == b.roughness);
    CHECK(a.ao == b.ao);
}

static void test_wgsl_emission() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    buildReferenceGraph2(g);

    std::string shader = fm::emitMaterialShader(g);

    CHECK(shader.find("struct MaterialOutput") != std::string::npos);
    CHECK(shader.find("fn materialEval") != std::string::npos);
    CHECK(shader.find("fbm2D") != std::string::npos);
    CHECK(shader.find("clamp(") != std::string::npos);
    CHECK(shader.find("return ") != std::string::npos);
    // Noise WGSL library is included.
    CHECK(shader.find("fn valueNoise2D") != std::string::npos);
    CHECK(shader.find("fn perlinNoise2D") != std::string::npos);
    CHECK(shader.find("fn voronoiF1") != std::string::npos);
}

static void test_wgsl_texture_binding() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    auto* tn = g.node(tex);
    tn->params = fm::JsonValue::makeObject({
        {"texture", fm::JsonValue::makeString("rock")},
        {"fallbackColor",
         fm::JsonValue::makeArray({fm::JsonValue::makeNumber(0.1),
                                   fm::JsonValue::makeNumber(0.2),
                                   fm::JsonValue::makeNumber(0.3),
                                   fm::JsonValue::makeNumber(1.0)})}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(uv, 0, tex, 0);
    g.addWire(tex, 0, out, 0);

    std::string shader = fm::emitMaterialWGSL(g);
    CHECK(shader.find("textureSample(texture_") != std::string::npos);
    CHECK(shader.find("sampler_") != std::string::npos);
    CHECK(shader.find("@binding(0)") != std::string::npos);
    CHECK(shader.find("@binding(1)") != std::string::npos);
    CHECK(shader.find("rock") != std::string::npos);
}

static void test_serialize_roundtrip() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    buildReferenceGraph2(g);

    std::string json = g.serialize();
    fm::FlowGraph g2;
    CHECK(g2.deserialize(json));
    CHECK(g2.nodeCount() == g.nodeCount());

    // Params survive the round-trip.
    bool foundNoise = false;
    for (int i = 0; i < g2.nodeCount(); ++i) {
        fm::FlowNode* n = g2.node(i);
        if (n && n->type == "NoiseFbm") {
            foundNoise = true;
            auto* seed = n->params.find("seed");
            CHECK(seed != nullptr);
            if (seed) CHECK(seed->asNumber() == 7.0);
        }
    }
    CHECK(foundNoise);

    // Re-baked material matches the original bake.
    fm::PBRMaterial a = fm::bakeMaterial(g);
    fm::PBRMaterial b = fm::bakeMaterial(g2);
    CHECK(a.metallic == b.metallic);
    CHECK(a.roughness == b.roughness);
}

static void test_node_behaviors() {
    fm::registerMaterialNodes();
    fm::FlowContext ctx;

    // Swizzle: xyzw -> rgba mapping, "rrrr" replicates x.
    auto sw = fm::createFlowNode("Swizzle");
    sw->inputs[0].vec4Value = {0.1f, 0.2f, 0.3f, 0.4f};
    sw->params = fm::JsonValue::makeObject({
        {"swizzle", fm::JsonValue::makeString("rrrr")}});
    sw->execute(ctx);
    CHECK(std::fabs(sw->outputs[0].vec4Value.x - 0.1f) < 1e-6f);
    CHECK(std::fabs(sw->outputs[0].vec4Value.w - 0.1f) < 1e-6f);

    sw->params = fm::JsonValue::makeObject({
        {"swizzle", fm::JsonValue::makeString("yxzw")}});
    sw->execute(ctx);
    CHECK(std::fabs(sw->outputs[0].vec4Value.x - 0.2f) < 1e-6f);
    CHECK(std::fabs(sw->outputs[0].vec4Value.y - 0.1f) < 1e-6f);

    // Clamp.
    auto cl = fm::createFlowNode("MaterialClamp");
    cl->inputs[0].floatValue = 5.0f;
    cl->inputs[1].floatValue = 0.0f;
    cl->inputs[2].floatValue = 1.0f;
    cl->execute(ctx);
    CHECK(std::fabs(cl->outputs[0].floatValue - 1.0f) < 1e-6f);

    // Mix = lerp.
    auto mx = fm::createFlowNode("MaterialMix");
    mx->inputs[0].floatValue = 0.0f;
    mx->inputs[1].floatValue = 10.0f;
    mx->inputs[2].floatValue = 0.25f;
    mx->execute(ctx);
    CHECK(std::fabs(mx->outputs[0].floatValue - 2.5f) < 1e-6f);

    // Blend multiply / screen.
    auto bl = fm::createFlowNode("MaterialBlend");
    bl->inputs[0].floatValue = 0.5f;
    bl->inputs[1].floatValue = 0.4f;
    bl->params = fm::JsonValue::makeObject({
        {"mode", fm::JsonValue::makeString("multiply")}});
    bl->execute(ctx);
    CHECK(std::fabs(bl->outputs[0].floatValue - 0.2f) < 1e-6f);
    bl->params = fm::JsonValue::makeObject({
        {"mode", fm::JsonValue::makeString("screen")}});
    bl->execute(ctx);
    CHECK(std::fabs(bl->outputs[0].floatValue - 0.7f) < 1e-6f);

    // Math ops.
    auto mt = fm::createFlowNode("MaterialMath");
    mt->inputs[0].floatValue = 8.0f;
    mt->inputs[1].floatValue = 2.0f;
    for (const char* op : {"add", "sub", "mul", "div"}) {
        mt->params = fm::JsonValue::makeObject({
            {"op", fm::JsonValue::makeString(op)}});
        mt->execute(ctx);
        float expected = 0.0f;
        if (std::string(op) == "add") expected = 10.0f;
        else if (std::string(op) == "sub") expected = 6.0f;
        else if (std::string(op) == "mul") expected = 16.0f;
        else expected = 4.0f;
        CHECK(std::fabs(mt->outputs[0].floatValue - expected) < 1e-6f);
    }
}

static void test_voronoi_and_noise_nodes() {
    fm::registerMaterialNodes();
    fm::FlowContext ctx;

    // Voronoi: F1 <= F2 and F1 in [0, sqrt(2)].
    auto vor = fm::createFlowNode("Voronoi");
    vor->inputs[0].vec2Value = {0.27f, 0.41f};
    vor->params = fm::JsonValue::makeObject({
        {"seed", fm::JsonValue::makeNumber(3)},
        {"frequency", fm::JsonValue::makeNumber(1.0)}});
    vor->execute(ctx);
    CHECK(vor->outputs[0].floatValue >= 0.0f);
    CHECK(vor->outputs[0].floatValue < 1.5f);
    CHECK(vor->outputs[1].floatValue >= vor->outputs[0].floatValue);

    // Noise2D value vs perlin, same seed different results likely.
    auto nv = fm::createFlowNode("Noise2D");
    nv->inputs[0].vec2Value = {0.31f, 0.67f};
    nv->params = fm::JsonValue::makeObject({
        {"noiseType", fm::JsonValue::makeString("value")},
        {"seed", fm::JsonValue::makeNumber(11)},
        {"frequency", fm::JsonValue::makeNumber(1.0)},
        {"amplitude", fm::JsonValue::makeNumber(1.0)}});
    nv->execute(ctx);
    CHECK(nv->outputs[0].floatValue >= 0.0f);
    CHECK(nv->outputs[0].floatValue <= 1.0f);

    auto np = fm::createFlowNode("Noise2D");
    np->inputs[0].vec2Value = {0.31f, 0.67f};
    np->params = fm::JsonValue::makeObject({
        {"noiseType", fm::JsonValue::makeString("perlin")},
        {"seed", fm::JsonValue::makeNumber(11)},
        {"frequency", fm::JsonValue::makeNumber(1.0)},
        {"amplitude", fm::JsonValue::makeNumber(1.0)}});
    np->execute(ctx);
    CHECK(np->outputs[0].floatValue >= -1.0f);
    CHECK(np->outputs[0].floatValue <= 1.0f);
}

static void test_cycle_detection() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    int a = g.addNode(fm::createFlowNode("MaterialMath"));
    int b = g.addNode(fm::createFlowNode("MaterialMath"));
    g.addWire(a, 0, b, 0);
    g.addWire(b, 0, a, 1);  // cycle

    fm::FlowExecutor executor;
    CHECK(executor.hasCycle(g));
    fm::FlowContext ctx;
    CHECK(!executor.execute(g, ctx)); // execute fails on cycle
}

static void test_wgsl_cycle_guard() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    int a = g.addNode(fm::createFlowNode("MaterialMath"));
    int b = g.addNode(fm::createFlowNode("MaterialMath"));
    g.addWire(a, 0, b, 0);
    g.addWire(b, 0, a, 1);

    std::string shader = fm::emitMaterialWGSL(g);
    CHECK(shader.find("cycle") != std::string::npos);
}

int main() {
    test_registry();
    test_cpu_bake();
    test_bake_determinism();
    test_wgsl_emission();
    test_wgsl_texture_binding();
    test_serialize_roundtrip();
    test_node_behaviors();
    test_voronoi_and_noise_nodes();
    test_cycle_detection();
    test_wgsl_cycle_guard();

    if (g_failures == 0) {
        std::printf("material_graph_test: all %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("material_graph_test: %d/%d checks FAILED\n", g_failures,
                g_checks);
    return 1;
}
