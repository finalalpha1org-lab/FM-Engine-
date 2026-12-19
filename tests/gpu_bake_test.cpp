// ============================================================================
// FM Engine — GPU Bake Path Test (Step 18f-ext2)
// ----------------------------------------------------------------------------
// Tests the GPU material bake path (mirrors the CPU bake via WGSL compute
// shaders). Covers:
//   - GPUBakeKernel: WGSL emission, work-group size, dispatch grid
//   - emitGPUBakeWGSL: compute shader structure, binding, entry point
//   - bakeGPUThumbnail: CPU simulation produces correct pixel values
//   - GPUBakePipeline: output buffer size, kernel integration
//   - Consistency: CPU bake and GPU thumbnail agree on albedo values
// ============================================================================

#include "rendering/GPUBake.h"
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

// Builds a simple material graph: uv -> TextureSample -> albedo,
// constant metallic, constant roughness, PBRMaterialOutput.
static void buildSimpleGraph(fm::FlowGraph& g) {
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    g.node(tex)->params = fm::JsonValue::makeObject({
        {"fallbackColor",
         fm::JsonValue::makeArray({
             fm::JsonValue::makeNumber(0.8f),
             fm::JsonValue::makeNumber(0.6f),
             fm::JsonValue::makeNumber(0.4f),
             fm::JsonValue::makeNumber(1.0f)})}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));

    g.addWire(uv, 0, tex, 0);
    g.addWire(tex, 0, out, 0);
    // Metallic and roughness use defaults (0.0, 0.5).
}

// Builds a noise-based graph: uv -> Noise2D -> metallic (Float->Float).
// Albedo uses a constant fallback from a TextureSample.
static void buildNoiseGraph(fm::FlowGraph& g) {
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    g.node(tex)->params = fm::JsonValue::makeObject({
        {"fallbackColor",
         fm::JsonValue::makeArray({
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(0.5f),
             fm::JsonValue::makeNumber(1.0f)})}});
    int noise = g.addNode(fm::createFlowNode("Noise2D"));
    g.node(noise)->params = fm::JsonValue::makeObject({
        {"noiseType", fm::JsonValue::makeString("value")},
        {"seed", fm::JsonValue::makeNumber(42)},
        {"frequency", fm::JsonValue::makeNumber(4.0)},
        {"amplitude", fm::JsonValue::makeNumber(1.0)}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));

    g.addWire(uv, 0, tex, 0);
    g.addWire(tex, 0, out, 0);       // albedo from TextureSample
    g.addWire(uv, 0, noise, 0);
    g.addWire(noise, 0, out, 1);     // metallic from Noise2D (Float->Float)
}

// ---- GPUBakeKernel ----

static void test_kernel_wgsl_emission() {
    SECTION("GPUBakeKernel: WGSL Emission");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 64;
    cfg.height = 64;
    cfg.label = "test_material";

    fm::GPUBakeKernel kernel;
    kernel.build(g, cfg);

    const std::string& wgsl = kernel.wgslSource();
    CHECK(!wgsl.empty(), "Kernel WGSL source is not empty");
    CHECK(wgsl.find("@compute") != std::string::npos, "WGSL has @compute");
    CHECK(wgsl.find("@workgroup_size") != std::string::npos, "WGSL has workgroup_size");
    CHECK(wgsl.find("bakeMaterial") != std::string::npos, "WGSL has bakeMaterial fn");
}

static void test_kernel_dispatch_grid() {
    SECTION("GPUBakeKernel: Dispatch Grid");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 64;
    cfg.height = 64;

    fm::GPUBakeKernel kernel;
    kernel.build(g, cfg);

    // 64x64 with work-group 8x8: dispatch = 8x8 = 64 groups.
    CHECK(kernel.dispatchX() == 8, "Dispatch X = 8");
    CHECK(kernel.dispatchY() == 8, "Dispatch Y = 8");
    CHECK(kernel.dispatchGroupCount() == 64, "Dispatch group count = 64");
    CHECK(kernel.pixelCount() == 4096, "Pixel count = 4096");
}

static void test_kernel_workgroup_size() {
    SECTION("GPUBakeKernel: Work Group Size");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 16;
    cfg.height = 16;

    fm::GPUBakeKernel kernel;
    kernel.build(g, cfg);

    const int* wg = kernel.workGroupSize();
    CHECK(wg[0] == 8, "Work group X = 8");
    CHECK(wg[1] == 8, "Work group Y = 8");
    CHECK(wg[2] == 1, "Work group Z = 1");
}

// ---- emitGPUBakeWGSL ----

static void test_wgsl_compute_structure() {
    SECTION("emitGPUBakeWGSL: Compute Structure");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 32;
    cfg.height = 32;

    std::string wgsl = fm::emitGPUBakeWGSL(g, cfg);
    CHECK(wgsl.find("struct BakeOutput") != std::string::npos, "WGSL has BakeOutput struct");
    CHECK(wgsl.find("array<vec4<f32>") != std::string::npos, "WGSL has pixel array");
    CHECK(wgsl.find("@group(0) @binding(0)") != std::string::npos, "WGSL has bind group");
    CHECK(wgsl.find("var<storage, read_write>") != std::string::npos, "WGSL has storage buffer");
    CHECK(wgsl.find("@builtin(global_invocation_id)") != std::string::npos, "WGSL has global_invocation_id");
    CHECK(wgsl.find("fn materialEval") != std::string::npos, "WGSL has materialEval");
    CHECK(wgsl.find("outBuffer.pixels") != std::string::npos, "WGSL writes to outBuffer.pixels");
}

static void test_wgsl_uv_computation() {
    SECTION("emitGPUBakeWGSL: UV Computation");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 64;
    cfg.height = 32;

    std::string wgsl = fm::emitGPUBakeWGSL(g, cfg);
    // Check UV computation references the correct dimensions.
    CHECK(wgsl.find("64") != std::string::npos, "WGSL references width 64");
    CHECK(wgsl.find("32") != std::string::npos, "WGSL references height 32");
    CHECK(wgsl.find("f32(idx % u32(64))") != std::string::npos ||
          wgsl.find("idx % u32(64)") != std::string::npos,
          "WGSL computes u from x % width");
}

static void test_wgsl_noise_included() {
    SECTION("emitGPUBakeWGSL: Noise Library Included");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildNoiseGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 32;
    cfg.height = 32;

    std::string wgsl = fm::emitGPUBakeWGSL(g, cfg);
    CHECK(wgsl.find("fn valueNoise2D") != std::string::npos, "WGSL has valueNoise2D");
    CHECK(wgsl.find("fn materialEval") != std::string::npos, "WGSL has materialEval");
    CHECK(wgsl.find("valueNoise2D") != std::string::npos, "WGSL uses valueNoise2D");
}

// ---- bakeGPUThumbnail ----

static void test_thumbnail_simple() {
    SECTION("bakeGPUThumbnail: Simple Graph");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 8;
    cfg.height = 8;

    fm::Image img = fm::bakeGPUThumbnail(g, cfg);
    CHECK(img.width() == 8, "Thumbnail width is 8");
    CHECK(img.height() == 8, "Thumbnail height is 8");
    CHECK(img.format() == fm::ImageFormat::RGBA8, "Thumbnail is RGBA8");

    // The TextureSample fallback is (0.8, 0.6, 0.4, 1.0).
    // sRGB-encode 0.8: ~232, 0.6: ~186, 0.4: ~137.
    float px[4];
    img.get_pixel(0, 0, px);
    CHECK(std::fabs(px[0] - 0.8f) < 0.05f, "Thumbnail pixel R ~ 0.8");
    CHECK(std::fabs(px[1] - 0.6f) < 0.05f, "Thumbnail pixel G ~ 0.6");
    CHECK(std::fabs(px[2] - 0.4f) < 0.05f, "Thumbnail pixel B ~ 0.4");
    CHECK(std::fabs(px[3] - 1.0f) < 0.01f, "Thumbnail pixel A ~ 1.0");
}

static void test_thumbnail_noise() {
    SECTION("bakeGPUThumbnail: Noise Graph");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildNoiseGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 16;
    cfg.height = 16;

    fm::Image img = fm::bakeGPUThumbnail(g, cfg);
    CHECK(img.width() == 16, "Noise thumbnail width is 16");
    CHECK(img.height() == 16, "Noise thumbnail height is 16");

    // Verify the noise graph produces varying metallic at different UVs
    // (the thumbnail stores albedo which is constant, but the graph's
    // metallic output should vary with UV).
    bool metallicVaries = false;
    for (auto uv : {fm::Vec2(0.0f, 0.0f), fm::Vec2(0.5f, 0.5f),
                    fm::Vec2(0.25f, 0.75f)}) {
        for (std::size_t i = 0; i < g.nodeCount(); ++i) {
            auto* n = g.node(static_cast<int>(i));
            if (n && n->type == "MaterialUVInput") {
                if (auto* uvNode = dynamic_cast<fm::UVInputNode*>(n))
                    uvNode->suppressExecute = true;
                n->outputs[0].vec2Value = uv;
            }
        }
        fm::FlowContext ctx;
        ctx.material = fm::PBRMaterial();
        fm::FlowExecutor executor;
        executor.execute(g, ctx);
        if (ctx.material.metallic != 0.0f) {
            metallicVaries = true;
        }
    }
    CHECK(metallicVaries, "Noise graph produces non-zero metallic at some UVs");

    // Verify the thumbnail pixels are valid (all in [0,1]).
    bool validPixels = true;
    for (int y = 0; y < 16 && validPixels; ++y) {
        for (int x = 0; x < 16 && validPixels; ++x) {
            float px[4];
            img.get_pixel(x, y, px);
            for (int c = 0; c < 4; ++c) {
                if (px[c] < -0.01f || px[c] > 1.01f) validPixels = false;
            }
        }
    }
    CHECK(validPixels, "Noise thumbnail pixels are valid");
}

static void test_thumbnail_uv_mapping() {
    SECTION("bakeGPUThumbnail: UV Mapping");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 4;
    cfg.height = 4;

    fm::Image img = fm::bakeGPUThumbnail(g, cfg);

    // Since the TextureSample uses a constant fallback (no texture bound),
    // all pixels should be the same color regardless of UV.
    float p00[4], p33[4];
    img.get_pixel(0, 0, p00);
    img.get_pixel(3, 3, p33);
    CHECK(std::fabs(p00[0] - p33[0]) < 0.01f, "Constant fallback: corner pixels match");
}

// ---- GPUBakePipeline ----

static void test_pipeline_output_size() {
    SECTION("GPUBakePipeline: Output Buffer Size");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 64;
    cfg.height = 64;

    fm::GPUBakePipeline pipeline;
    pipeline.build(g, cfg);

    // 64*64 pixels * 4 floats * 4 bytes = 4096 * 16 = 65536.
    CHECK(pipeline.outputBufferSize() == 65536, "Output buffer size = 65536");
}

static void test_pipeline_wgsl_source() {
    SECTION("GPUBakePipeline: WGSL Source");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildNoiseGraph(g);

    fm::GPUBakeConfig cfg;
    cfg.width = 32;
    cfg.height = 32;

    fm::GPUBakePipeline pipeline;
    pipeline.build(g, cfg);

    const std::string& wgsl = pipeline.wgslSource();
    CHECK(!wgsl.empty(), "Pipeline WGSL source not empty");
    CHECK(wgsl.find("@compute") != std::string::npos, "Pipeline WGSL has @compute");
    CHECK(wgsl.find("fn bakeMaterial") != std::string::npos, "Pipeline WGSL has bakeMaterial");
}

// ---- Consistency: CPU bake vs GPU thumbnail ----

static void test_consistency_cpu_vs_gpu() {
    SECTION("Consistency: CPU bake vs GPU thumbnail");
    fm::registerMaterialNodes();

    fm::FlowGraph g;
    buildSimpleGraph(g);

    // CPU bake at UV (0.5, 0.5) — the center pixel.
    // Set the UV input to (0.5, 0.5) and run the executor.
    for (std::size_t i = 0; i < g.nodeCount(); ++i) {
        auto* n = g.node(static_cast<int>(i));
        if (n && n->type == "MaterialUVInput") {
            n->outputs[0].vec2Value = {0.5f, 0.5f};
        }
    }
    fm::FlowContext ctx;
    ctx.material = fm::PBRMaterial();
    fm::FlowExecutor executor;
    executor.execute(g, ctx);

    // GPU thumbnail center pixel.
    fm::GPUBakeConfig cfg;
    cfg.width = 8;
    cfg.height = 8;
    fm::Image img = fm::bakeGPUThumbnail(g, cfg);

    // Center pixel of 8x8 is at (4, 4) → UV (0.5, 0.5).
    float px[4];
    img.get_pixel(4, 4, px);

    // The albedo should match (with sRGB encoding tolerance).
    CHECK(std::fabs(px[0] - ctx.material.albedo.x) < 0.05f,
          "GPU thumbnail center R matches CPU bake");
    CHECK(std::fabs(px[1] - ctx.material.albedo.y) < 0.05f,
          "GPU thumbnail center G matches CPU bake");
    CHECK(std::fabs(px[2] - ctx.material.albedo.z) < 0.05f,
          "GPU thumbnail center B matches CPU bake");
}

int main() {
    std::printf("=== GPU Bake Path 18f-ext2 ===\n");

    test_kernel_wgsl_emission();
    test_kernel_dispatch_grid();
    test_kernel_workgroup_size();
    test_wgsl_compute_structure();
    test_wgsl_uv_computation();
    test_wgsl_noise_included();
    test_thumbnail_simple();
    test_thumbnail_noise();
    test_thumbnail_uv_mapping();
    test_pipeline_output_size();
    test_pipeline_wgsl_source();
    test_consistency_cpu_vs_gpu();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
