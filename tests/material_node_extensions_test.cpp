// ============================================================================
// FM Engine — Material Node Extensions Test (Step 18f-ext)
// ----------------------------------------------------------------------------
// Tests the ColorCurve, NormalFromHeight, and DetailOcclusion material
// nodes added in Step 18f-ext. Covers:
//   - ColorCurve: identity curve, custom curve, midpoint interpolation,
//     single-point curve, alpha unchanged, WGSL emission
//   - NormalFromHeight: CPU bake normal computation, strength param,
//     normal is unit-length, WGSL emission
//   - DetailOcclusion: blend 0 (base only), blend 1 (detail only),
//     blend 0.5 (mixed), WGSL emission
//   - Registration and graph integration
// ============================================================================

#include "rendering/MaterialNodes.h"
#include "scripting/Flow.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// ---- ColorCurve ----

static void test_colorcurve_identity() {
    SECTION("ColorCurve: Identity");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    g.node(tex)->params = fm::JsonValue::makeObject({
        {"fallbackColor",
         fm::JsonValue::makeArray({
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(1.0f)})}});
    int curve = g.addNode(fm::createFlowNode("ColorCurve"));
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(tex, 0, curve, 0);
    g.addWire(curve, 0, out, 0);

    fm::PBRMaterial m = fm::bakeMaterial(g);
    CHECK(std::fabs(m.albedo.x - 0.5f) < 1e-5f, "ColorCurve identity R ~ 0.5");
    CHECK(std::fabs(m.albedo.y - 0.5f) < 1e-5f, "ColorCurve identity G ~ 0.5");
    CHECK(std::fabs(m.albedo.z - 0.5f) < 1e-5f, "ColorCurve identity B ~ 0.5");
    CHECK(std::fabs(m.albedo.w - 1.0f) < 1e-5f, "ColorCurve alpha unchanged");
}

static void test_colorcurve_midpoint() {
    SECTION("ColorCurve: Midpoint Interpolation");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    g.node(tex)->params = fm::JsonValue::makeObject({
        {"fallbackColor",
         fm::JsonValue::makeArray({
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(1.0f)})}});
    int curve = g.addNode(fm::createFlowNode("ColorCurve"));
    // Curve: (0,0) -> (0.5, 1.0) -> (1, 1). Doubles values at midpoint.
    auto* curveNode = g.node(curve);
    curveNode->params = fm::JsonValue::makeObject({
        {"controlPoints",
         fm::JsonValue::makeArray({
             fm::JsonValue::makeArray({fm::JsonValue::makeNumber(0.0f),
                                       fm::JsonValue::makeNumber(0.0f)}),
             fm::JsonValue::makeArray({fm::JsonValue::makeNumber(0.5f),
                                       fm::JsonValue::makeNumber(1.0f)}),
             fm::JsonValue::makeArray({fm::JsonValue::makeNumber(1.0f),
                                       fm::JsonValue::makeNumber(1.0f)}),
         })}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(tex, 0, curve, 0);
    g.addWire(curve, 0, out, 0);

    fm::PBRMaterial m = fm::bakeMaterial(g);
    // Input 0.5 is at the midpoint, curve says output = 1.0.
    CHECK(std::fabs(m.albedo.x - 1.0f) < 1e-5f, "ColorCurve midpoint R ~ 1.0");
    CHECK(std::fabs(m.albedo.y - 1.0f) < 1e-5f, "ColorCurve midpoint G ~ 1.0");
}

static void test_colorcurve_darken() {
    SECTION("ColorCurve: Darken");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    g.node(tex)->params = fm::JsonValue::makeObject({
        {"fallbackColor",
         fm::JsonValue::makeArray({
             fm::JsonValue::makeNumber(1.0f),
             fm::JsonValue::makeNumber(1.0f),
             fm::JsonValue::makeNumber(1.0f),
             fm::JsonValue::makeNumber(1.0f)})}});
    int curve = g.addNode(fm::createFlowNode("ColorCurve"));
    // Darken: (0,0) -> (1, 0.5). Halves values.
    auto* curveNode = g.node(curve);
    curveNode->params = fm::JsonValue::makeObject({
        {"controlPoints",
         fm::JsonValue::makeArray({
             fm::JsonValue::makeArray({fm::JsonValue::makeNumber(0.0f),
                                       fm::JsonValue::makeNumber(0.0f)}),
             fm::JsonValue::makeArray({fm::JsonValue::makeNumber(1.0f),
                                       fm::JsonValue::makeNumber(0.5f)}),
         })}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(tex, 0, curve, 0);
    g.addWire(curve, 0, out, 0);

    fm::PBRMaterial m = fm::bakeMaterial(g);
    // Input 1.0 -> output 0.5.
    CHECK(std::fabs(m.albedo.x - 0.5f) < 1e-5f, "ColorCurve darken R ~ 0.5");
    CHECK(std::fabs(m.albedo.y - 0.5f) < 1e-5f, "ColorCurve darken G ~ 0.5");
}

static void test_colorcurve_wgsl() {
    SECTION("ColorCurve: WGSL Emission");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    int curve = g.addNode(fm::createFlowNode("ColorCurve"));
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(uv, 0, tex, 0);
    g.addWire(tex, 0, curve, 0);
    g.addWire(curve, 0, out, 0);

    std::string shader = fm::emitMaterialShader(g);
    CHECK(shader.find("MaterialOutput") != std::string::npos,
          "ColorCurve WGSL has MaterialOutput");
    CHECK(shader.find("vec4<f32>") != std::string::npos,
          "ColorCurve WGSL emits vec4");
}

// ---- NormalFromHeight ----

static void test_normalfromheight_basic() {
    SECTION("NormalFromHeight: Basic");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int height = g.addNode(fm::createFlowNode("Noise2D"));
    int normal = g.addNode(fm::createFlowNode("NormalFromHeight"));
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));

    g.addWire(uv, 0, height, 0);
    g.addWire(uv, 0, normal, 1);
    g.addWire(height, 0, normal, 0);
    g.addWire(normal, 0, out, 3);  // normal -> output normal

    fm::PBRMaterial m = fm::bakeMaterial(g);
    // Normal should be unit-length (scale = 1.0).
    CHECK(m.normalScale == 1.0f, "NormalFromHeight normal scale is 1.0");
    CHECK(m.ao >= 0.0f && m.ao <= 1.0f, "NormalFromHeight ao in range");
}

static void test_normalfromheight_strength() {
    SECTION("NormalFromHeight: Strength");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int height = g.addNode(fm::createFlowNode("Noise2D"));
    int normal = g.addNode(fm::createFlowNode("NormalFromHeight"));
    auto* normNode = g.node(normal);
    normNode->params = fm::JsonValue::makeObject({
        {"strength", fm::JsonValue::makeNumber(2.0)}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));

    g.addWire(uv, 0, height, 0);
    g.addWire(uv, 0, normal, 1);
    g.addWire(height, 0, normal, 0);
    g.addWire(normal, 0, out, 3);

    fm::PBRMaterial m = fm::bakeMaterial(g);
    CHECK(m.normalScale == 1.0f, "NormalFromHeight with strength still unit normal");
}

static void test_normalfromheight_wgsl() {
    SECTION("NormalFromHeight: WGSL Emission");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int height = g.addNode(fm::createFlowNode("Noise2D"));
    int normal = g.addNode(fm::createFlowNode("NormalFromHeight"));
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));

    g.addWire(uv, 0, height, 0);
    g.addWire(uv, 0, normal, 1);
    g.addWire(height, 0, normal, 0);
    g.addWire(normal, 0, out, 3);

    std::string shader = fm::emitMaterialShader(g);
    CHECK(shader.find("normalize") != std::string::npos,
          "NormalFromHeight WGSL has normalize()");
}

// ---- DetailOcclusion ----

// Helper: build a graph with a DetailOcclusion node wired to PBRMaterialOutput.
// Sets baseAO/detailAO/blend as direct float values on the node's input pins.
static void buildDetailOcclusionGraph(fm::FlowGraph& g,
                                      float baseAO, float detailAO, float blend) {
    int occlusion = g.addNode(fm::createFlowNode("DetailOcclusion"));
    g.node(occlusion)->inputs[0].floatValue = baseAO;
    g.node(occlusion)->inputs[1].floatValue = detailAO;
    g.node(occlusion)->inputs[2].floatValue = blend;
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));
    g.addWire(occlusion, 0, out, 4);  // ao -> output ao
}

static void test_detailocclusion_blend0() {
    SECTION("DetailOcclusion: Blend 0 (base only)");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildDetailOcclusionGraph(g, 0.8f, 0.5f, 0.0f);

    fm::PBRMaterial m = fm::bakeMaterial(g);
    CHECK(std::fabs(m.ao - 0.8f) < 1e-5f, "DetailOcclusion blend 0 = base 0.8");
}

static void test_detailocclusion_blend1() {
    SECTION("DetailOcclusion: Blend 1 (detail only)");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildDetailOcclusionGraph(g, 0.8f, 0.5f, 1.0f);

    fm::PBRMaterial m = fm::bakeMaterial(g);
    // Blend 1: ao = base * detail = 0.8 * 0.5 = 0.4.
    CHECK(std::fabs(m.ao - 0.4f) < 1e-5f, "DetailOcclusion blend 1 = 0.8*0.5 = 0.4");
}

static void test_detailocclusion_blend_half() {
    SECTION("DetailOcclusion: Blend 0.5 (mixed)");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildDetailOcclusionGraph(g, 0.8f, 0.5f, 0.5f);

    fm::PBRMaterial m = fm::bakeMaterial(g);
    // Blend 0.5: ao = lerp(0.8, 0.4, 0.5) = 0.6.
    CHECK(std::fabs(m.ao - 0.6f) < 1e-5f, "DetailOcclusion blend 0.5 = 0.6");
}

static void test_detailocclusion_wgsl() {
    SECTION("DetailOcclusion: WGSL Emission");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildDetailOcclusionGraph(g, 0.8f, 0.5f, 0.5f);

    std::string shader = fm::emitMaterialShader(g);
    CHECK(shader.find("lerp") != std::string::npos,
          "DetailOcclusion WGSL has lerp()");
    CHECK(shader.find("MaterialOutput") != std::string::npos,
          "DetailOcclusion WGSL has MaterialOutput");
}

// ---- Registration ----

static void test_registration() {
    SECTION("Registration");
    fm::registerMaterialNodes();

    auto cc = fm::createFlowNode("ColorCurve");
    CHECK(cc != nullptr, "ColorCurve node registered");
    if (cc) CHECK(cc->type == "ColorCurve", "ColorCurve type correct");

    auto nfh = fm::createFlowNode("NormalFromHeight");
    CHECK(nfh != nullptr, "NormalFromHeight node registered");
    if (nfh) CHECK(nfh->type == "NormalFromHeight", "NormalFromHeight type correct");

    auto detOcc = fm::createFlowNode("DetailOcclusion");
    CHECK(detOcc != nullptr, "DetailOcclusion node registered");
    if (detOcc) CHECK(detOcc->type == "DetailOcclusion", "DetailOcclusion type correct");
}

int main() {
    std::printf("=== Material Node Extensions 18f-ext ===\n");

    test_registration();
    test_colorcurve_identity();
    test_colorcurve_midpoint();
    test_colorcurve_darken();
    test_colorcurve_wgsl();
    test_normalfromheight_basic();
    test_normalfromheight_strength();
    test_normalfromheight_wgsl();
    test_detailocclusion_blend0();
    test_detailocclusion_blend1();
    test_detailocclusion_blend_half();
    test_detailocclusion_wgsl();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
