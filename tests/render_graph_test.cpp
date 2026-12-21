// ============================================================================
// FM Engine — Render Graph Tests (Step 31i)
// ----------------------------------------------------------------------------
// Unit tests for RenderGraph, GraphResource, RenderPass, and
// RenderGraphBuilder.
//
// License: MIT / FM Engine.
// ============================================================================
#include "rendering/RenderGraph.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

// ============================================================================
// GraphResource
// ============================================================================
static void test_resource() {
    std::printf("-- GraphResource --\n");

    fm::GraphResource res;
    CHECK(res.name.empty());
    CHECK(res.type == fm::GraphResourceType::RenderTarget);
    CHECK(res.transient);
    CHECK(res.lifetime == fm::GraphResource::Lifetime::Alive);
    CHECK(res.lastWriter == -1);
    CHECK(res.readers.empty());
}

// ============================================================================
// RenderPass
// ============================================================================
static void test_render_pass() {
    std::printf("-- RenderPass --\n");

    fm::RenderPass pass;
    pass.name = "GBuffer";
    pass.addInput("camera");
    pass.addOutput("gbuffer");

    CHECK(pass.name == "GBuffer");
    CHECK(pass.hasInputs());
    CHECK(pass.hasOutputs());
    CHECK(pass.inputs.size() == 1);
    CHECK(pass.outputs.size() == 1);
    CHECK(pass.enabled);
    CHECK(pass.state == fm::RenderPass::State::Pending);
}

// ============================================================================
// RenderGraph: resource creation
// ============================================================================
static void test_graph_create_resource() {
    std::printf("-- RenderGraph: Create Resource --\n");

    fm::RenderGraph graph;
    auto name = graph.createResource("GBuffer", fm::GraphResourceType::RenderTarget,
                                     1920, 1080, 1, "rgba8unorm", true);

    CHECK(name == "GBuffer");
    CHECK(graph.resourceCount() == 1);

    auto* res = graph.getResource("GBuffer");
    CHECK(res != nullptr);
    CHECK(res->type == fm::GraphResourceType::RenderTarget);
    CHECK(res->width == 1920);
    CHECK(res->height == 1080);
    CHECK(res->transient);
}

// ============================================================================
// RenderGraph: name collision
// ============================================================================
static void test_graph_name_collision() {
    std::printf("-- RenderGraph: Name Collision --\n");

    fm::RenderGraph graph;
    graph.createResource("GBuffer", fm::GraphResourceType::RenderTarget);
    auto name2 = graph.createResource("GBuffer", fm::GraphResourceType::RenderTarget);

    CHECK(name2 != "GBuffer");
    CHECK(graph.resourceCount() == 2);
}

// ============================================================================
// RenderGraph: external resource
// ============================================================================
static void test_graph_external_resource() {
    std::printf("-- RenderGraph: External Resource --\n");

    fm::RenderGraph graph;
    auto name = graph.registerExternalResource("Swapchain",
        fm::GraphResourceType::RenderTarget, 1920, 1080);

    CHECK(name == "Swapchain");
    CHECK(graph.isTransient("Swapchain") == false);

    auto* res = graph.getResource("Swapchain");
    CHECK(res != nullptr);
    CHECK(!res->transient);
}

// ============================================================================
// RenderGraph: pass addition
// ============================================================================
static void test_graph_add_pass() {
    std::printf("-- RenderGraph: Add Pass --\n");

    fm::RenderGraph graph;
    auto idx = graph.addPass("GBuffer", {"camera"}, {"gbuffer"});
    CHECK(idx == 0);
    CHECK(graph.passCount() == 1);

    auto* pass = graph.getPass(0);
    CHECK(pass != nullptr);
    CHECK(pass->name == "GBuffer");
    CHECK(pass->inputs.size() == 1);
    CHECK(pass->outputs.size() == 1);
}

// ============================================================================
// RenderGraph: build with simple chain
// ============================================================================
static void test_graph_build_simple() {
    std::printf("-- RenderGraph: Build (Simple Chain) --\n");

    fm::RenderGraph graph;
    graph.createResource("camera", fm::GraphResourceType::RenderTarget);
    graph.createResource("gbuffer", fm::GraphResourceType::RenderTarget);
    graph.createResource("lighting", fm::GraphResourceType::RenderTarget);
    graph.createResource("swapchain", fm::GraphResourceType::RenderTarget);

    graph.addPass("GBuffer", {"camera"}, {"gbuffer"});
    graph.addPass("Lighting", {"gbuffer"}, {"lighting"});
    graph.addPass("Present", {"lighting"}, {"swapchain"});

    CHECK(graph.build());
    CHECK(!graph.hasCycle());

    auto& order = graph.executionOrder();
    CHECK(order.size() == 3);

    // Verify topological order: GBuffer → Lighting → Present.
    CHECK(order[0] == 0);  // GBuffer
    CHECK(order[1] == 1);  // Lighting
    CHECK(order[2] == 2);  // Present
}

// ============================================================================
// RenderGraph: dependency resolution
// ============================================================================
static void test_graph_dependencies() {
    std::printf("-- RenderGraph: Dependency Resolution --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.createResource("b", fm::GraphResourceType::RenderTarget);
    graph.createResource("c", fm::GraphResourceType::RenderTarget);

    // a → b → c chain.
    graph.addPass("PassA", {}, {"a"});
    graph.addPass("PassB", {"a"}, {"b"});
    graph.addPass("PassC", {"b"}, {"c"});

    CHECK(graph.build());
    CHECK(!graph.hasCycle());

    auto& deps = graph.dependencies();
    CHECK(deps.size() == 2);  // A→B and B→C

    // Check dependency types.
    CHECK(deps[0].fromPass == 0 && deps[0].toPass == 1);
    CHECK(deps[0].type == fm::PassDependency::Type::ReadAfterWrite);
    CHECK(deps[1].fromPass == 1 && deps[1].toPass == 2);
    CHECK(deps[1].type == fm::PassDependency::Type::ReadAfterWrite);
}

// ============================================================================
// RenderGraph: diamond dependency
// ============================================================================
static void test_graph_diamond() {
    std::printf("-- RenderGraph: Diamond Dependency --\n");

    fm::RenderGraph graph;
    graph.createResource("src", fm::GraphResourceType::RenderTarget);
    graph.createResource("left", fm::GraphResourceType::RenderTarget);
    graph.createResource("right", fm::GraphResourceType::RenderTarget);
    graph.createResource("dst", fm::GraphResourceType::RenderTarget);

    // Diamond: src → left, src → right, left → dst, right → dst.
    graph.addPass("Source", {}, {"src"});
    graph.addPass("Left", {"src"}, {"left"});
    graph.addPass("Right", {"src"}, {"right"});
    graph.addPass("Merge", {"left", "right"}, {"dst"});

    CHECK(graph.build());
    CHECK(!graph.hasCycle());

    auto& order = graph.executionOrder();
    CHECK(order.size() == 4);

    // Source must be first.
    CHECK(order[0] == 0);
    // Merge must be last.
    CHECK(order[3] == 3);
    // Left and Right must come after Source and before Merge.
    bool leftBeforeMerge = false, rightBeforeMerge = false;
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (order[i] == 1) leftBeforeMerge = (i < 3);
        if (order[i] == 2) rightBeforeMerge = (i < 3);
    }
    CHECK(leftBeforeMerge);
    CHECK(rightBeforeMerge);
}

// ============================================================================
// RenderGraph: disabled pass
// ============================================================================
static void test_graph_disabled_pass() {
    std::printf("-- RenderGraph: Disabled Pass --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.createResource("b", fm::GraphResourceType::RenderTarget);

    graph.addPass("PassA", {}, {"a"});
    graph.addPass("PassB", {"a"}, {"b"});

    // Disable PassB.
    graph.getPass(1)->enabled = false;

    CHECK(graph.build());
    CHECK(!graph.hasCycle());

    auto& order = graph.executionOrder();
    CHECK(order.size() == 1);  // Only PassA executes.
    CHECK(order[0] == 0);
}

// ============================================================================
// RenderGraph: cycle detection
// ============================================================================
static void test_graph_cycle() {
    std::printf("-- RenderGraph: Cycle Detection --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.createResource("b", fm::GraphResourceType::RenderTarget);

    // a → b → a (cycle).
    graph.addPass("PassA", {"b"}, {"a"});
    graph.addPass("PassB", {"a"}, {"b"});

    CHECK(!graph.build());  // Should fail due to cycle.
    CHECK(graph.hasCycle());
}

// ============================================================================
// RenderGraph: resource lifetime
// ============================================================================
static void test_graph_resource_lifetime() {
    std::printf("-- RenderGraph: Resource Lifetime --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.createResource("b", fm::GraphResourceType::RenderTarget);
    graph.createResource("c", fm::GraphResourceType::RenderTarget);

    // a → b → c. Resource "a" is only read by PassB, so after
    // PassB it should be dead (if transient).
    graph.addPass("PassA", {}, {"a"});
    graph.addPass("PassB", {"a"}, {"b"});
    graph.addPass("PassC", {"b"}, {"c"});

    CHECK(graph.build());

    // Resource "a" should be dead after build (no future reader after PassB).
    CHECK(!graph.isResourceAlive("a"));
    // Resource "b" should be dead after build (no future reader after PassC).
    CHECK(!graph.isResourceAlive("b"));
    // Resource "c" is the final output — still alive.
    CHECK(graph.isResourceAlive("c"));
}

// ============================================================================
// RenderGraph: last writer
// ============================================================================
static void test_graph_last_writer() {
    std::printf("-- RenderGraph: Last Writer --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.createResource("b", fm::GraphResourceType::RenderTarget);

    graph.addPass("PassA", {}, {"a"});
    graph.addPass("PassB", {"a"}, {"b"});

    CHECK(graph.build());
    CHECK(graph.lastWriterOf("a") == 0);
    CHECK(graph.lastWriterOf("b") == 1);
}

// ============================================================================
// RenderGraph: readers
// ============================================================================
static void test_graph_readers() {
    std::printf("-- RenderGraph: Readers --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.createResource("b", fm::GraphResourceType::RenderTarget);
    graph.createResource("c", fm::GraphResourceType::RenderTarget);

    graph.addPass("PassA", {}, {"a"});
    graph.addPass("PassB", {"a"}, {"b"});
    graph.addPass("PassC", {"a"}, {"c"});

    CHECK(graph.build());

    auto& readers = graph.readersOf("a");
    CHECK(readers.size() == 2);
    bool has1 = false, has2 = false;
    for (auto r : readers) {
        if (r == 1) has1 = true;
        if (r == 2) has2 = true;
    }
    CHECK(has1);
    CHECK(has2);
}

// ============================================================================
// RenderGraph: execute callback
// ============================================================================
static void test_graph_execute() {
    std::printf("-- RenderGraph: Execute --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.createResource("b", fm::GraphResourceType::RenderTarget);

    graph.addPass("PassA", {}, {"a"});
    graph.addPass("PassB", {"a"}, {"b"});

    CHECK(graph.build());

    int executionCount = 0;
    graph.execute([&](std::int32_t passIdx, fm::RenderPass& pass, fm::RenderGraph&) {
        ++executionCount;
        CHECK(pass.state == fm::RenderPass::State::Executing);
    });

    CHECK(executionCount == 2);

    // All passes should be Executed after execution.
    CHECK(graph.getPass(0)->state == fm::RenderPass::State::Executed);
    CHECK(graph.getPass(1)->state == fm::RenderPass::State::Executed);
}

// ============================================================================
// RenderGraph: begin/end frame
// ============================================================================
static void test_graph_begin_end_frame() {
    std::printf("-- RenderGraph: Begin/End Frame --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.addPass("PassA", {}, {"a"});

    CHECK(graph.build());
    CHECK(graph.passCount() == 1);

    graph.endFrame();

    // Dead transient resources destroyed; final output stays alive.
    CHECK(graph.resourceCount() == 1);

    // Passes should be reset.
    auto* pass = graph.getPass(0);
    CHECK(pass->state == fm::RenderPass::State::Pending);
}

// ============================================================================
// RenderGraph: clear
// ============================================================================
static void test_graph_clear() {
    std::printf("-- RenderGraph: Clear --\n");

    fm::RenderGraph graph;
    graph.createResource("a", fm::GraphResourceType::RenderTarget);
    graph.addPass("PassA", {}, {"a"});

    CHECK(graph.resourceCount() == 1);
    CHECK(graph.passCount() == 1);

    graph.clear();
    CHECK(graph.resourceCount() == 0);
    CHECK(graph.passCount() == 0);
}

// ============================================================================
// RenderGraph: auto-create missing resources
// ============================================================================
static void test_graph_auto_create() {
    std::printf("-- RenderGraph: Auto-Create Missing Resources --\n");

    fm::RenderGraph graph;
    // Don't create resources — passes reference them directly.
    graph.addPass("PassA", {}, {"gbuffer"});
    graph.addPass("PassB", {"gbuffer"}, {"lighting"});

    CHECK(graph.build());
    CHECK(graph.resourceCount() == 2);  // gbuffer and lighting auto-created.
    CHECK(graph.getResource("gbuffer") != nullptr);
    CHECK(graph.getResource("lighting") != nullptr);
}

// ============================================================================
// RenderGraph: write-after-write
// ============================================================================
static void test_graph_write_after_write() {
    std::printf("-- RenderGraph: Write-After-Write --\n");

    fm::RenderGraph graph;
    graph.createResource("temp", fm::GraphResourceType::RenderTarget);

    // Two passes both write to the same resource.
    graph.addPass("PassA", {}, {"temp"});
    graph.addPass("PassB", {}, {"temp"});

    CHECK(graph.build());
    CHECK(!graph.hasCycle());

    auto& deps = graph.dependencies();
    CHECK(deps.size() == 1);
    CHECK(deps[0].type == fm::PassDependency::Type::WriteAfterWrite);

    auto& order = graph.executionOrder();
    CHECK(order.size() == 2);
}

// ============================================================================
// RenderGraph: multiple inputs to one pass
// ============================================================================
static void test_graph_multiple_inputs() {
    std::printf("-- RenderGraph: Multiple Inputs --\n");

    fm::RenderGraph graph;
    graph.createResource("depth", fm::GraphResourceType::RenderTarget);
    graph.createResource("normal", fm::GraphResourceType::RenderTarget);
    graph.createResource("color", fm::GraphResourceType::RenderTarget);

    graph.addPass("GenerateDepth", {}, {"depth"});
    graph.addPass("GenerateNormal", {}, {"normal"});
    graph.addPass("Composite", {"depth", "normal"}, {"color"});

    CHECK(graph.build());
    CHECK(!graph.hasCycle());

    auto& order = graph.executionOrder();
    CHECK(order.size() == 3);

    // Composite (pass 2) must be last.
    CHECK(order[2] == 2);
}

// ============================================================================
// RenderGraphBuilder
// ============================================================================
static void test_builder() {
    std::printf("-- RenderGraphBuilder --\n");

    fm::RenderGraph graph;
    fm::RenderGraphBuilder builder(graph);

    builder.createRenderTarget("gbuffer", 1920, 1080);
    builder.createRenderTarget("lighting", 1920, 1080);
    builder.createRenderTarget("swapchain", 1920, 1080);

    builder.addPass("GBuffer", {}, {"gbuffer"});
    builder.addPass("Lighting", {"gbuffer"}, {"lighting"});
    builder.addPass("Present", {"lighting"}, {"swapchain"});

    CHECK(builder.build());
    CHECK(!graph.hasCycle());
    CHECK(graph.executionOrder().size() == 3);
}

// ============================================================================
// Integration: full rendering pipeline graph
// ============================================================================
static void test_integration_full_pipeline() {
    std::printf("-- Integration: Full Rendering Pipeline --\n");

    fm::RenderGraph graph;

    // Create all resources.
    graph.createResource("gbuffer", fm::GraphResourceType::RenderTarget, 1920, 1080);
    graph.createResource("lighting", fm::GraphResourceType::RenderTarget, 1920, 1080);
    graph.createResource("bloom", fm::GraphResourceType::RenderTarget, 960, 540);
    graph.createResource("tonemap", fm::GraphResourceType::RenderTarget, 1920, 1080);
    graph.createResource("swapchain", fm::GraphResourceType::RenderTarget, 1920, 1080);

    // Build a full rendering pipeline:
    // GBuffer → Lighting → Bloom → Tonemap → Present
    graph.addPass("GBufferPass", {}, {"gbuffer"});
    graph.addPass("LightingPass", {"gbuffer"}, {"lighting"});
    graph.addPass("BloomPass", {"lighting"}, {"bloom"});
    graph.addPass("TonemapPass", {"bloom"}, {"tonemap"});
    graph.addPass("PresentPass", {"tonemap"}, {"swapchain"});

    CHECK(graph.build());
    CHECK(!graph.hasCycle());

    auto& order = graph.executionOrder();
    CHECK(order.size() == 5);

    // Verify order: GBuffer → Lighting → Bloom → Tonemap → Present.
    CHECK(order[0] == 0);
    CHECK(order[1] == 1);
    CHECK(order[2] == 2);
    CHECK(order[3] == 3);
    CHECK(order[4] == 4);

    // Verify dependencies.
    auto& deps = graph.dependencies();
    CHECK(deps.size() == 4);

    // Execute the pipeline.
    std::vector<std::string> executedPasses;
    graph.execute([&](std::int32_t, fm::RenderPass& pass, fm::RenderGraph&) {
        executedPasses.push_back(pass.name);
    });

    CHECK(executedPasses.size() == 5);
    CHECK(executedPasses[0] == "GBufferPass");
    CHECK(executedPasses[1] == "LightingPass");
    CHECK(executedPasses[2] == "BloomPass");
    CHECK(executedPasses[3] == "TonemapPass");
    CHECK(executedPasses[4] == "PresentPass");

    // After endFrame, dead transients should be cleaned up.
    graph.endFrame();
    // swapchain is external? No, it's transient in this test.
    // All should be cleaned up except any still alive.
    CHECK(graph.resourceCount() <= 1);  // swapchain might survive
}

// ============================================================================
// Determinism
// ============================================================================
static void test_determinism() {
    std::printf("-- Determinism --\n");

    fm::RenderGraph g1, g2;

    for (auto& g : {&g1, &g2}) {
        g->createResource("a", fm::GraphResourceType::RenderTarget);
        g->createResource("b", fm::GraphResourceType::RenderTarget);
        g->createResource("c", fm::GraphResourceType::RenderTarget);
        g->addPass("PassA", {}, {"a"});
        g->addPass("PassB", {"a"}, {"b"});
        g->addPass("PassC", {"b"}, {"c"});
    }

    CHECK(g1.build());
    CHECK(g2.build());

    auto& o1 = g1.executionOrder();
    auto& o2 = g2.executionOrder();
    CHECK(o1.size() == o2.size());
    for (std::size_t i = 0; i < o1.size() && i < o2.size(); ++i) {
        CHECK(o1[i] == o2[i]);
    }

    auto& d1 = g1.dependencies();
    auto& d2 = g2.dependencies();
    CHECK(d1.size() == d2.size());
}

int main() {
    std::printf("=== Render Graph Tests (Step 31i) ===\n\n");

    test_resource();
    test_render_pass();
    test_graph_create_resource();
    test_graph_name_collision();
    test_graph_external_resource();
    test_graph_add_pass();
    test_graph_build_simple();
    test_graph_dependencies();
    test_graph_diamond();
    test_graph_disabled_pass();
    test_graph_cycle();
    test_graph_resource_lifetime();
    test_graph_last_writer();
    test_graph_readers();
    test_graph_execute();
    test_graph_begin_end_frame();
    test_graph_clear();
    test_graph_auto_create();
    test_graph_write_after_write();
    test_graph_multiple_inputs();
    test_builder();
    test_integration_full_pipeline();
    test_determinism();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
