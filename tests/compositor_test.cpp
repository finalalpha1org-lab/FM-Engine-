// FM Engine test: CompositorPipeline (Ogre Compositor Pipeline pattern).
#include <rendering/CompositorPipeline.h>

#include <cstdio>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testCompositor() {
    fm::CompositorPipeline pipeline;

    // Add passes: Blur reads "scene", writes "blurred";
    // Bloom reads "blurred", writes "bloom";
    // Composite reads "scene" + "bloom", writes "final".
    fm::CompositorPass blur;
    blur.name = "blur";
    blur.inputs = {"scene"};
    blur.outputs = {"blurred"};
    blur.execute = [](fm::CompositorContext& ctx) { ctx.scalars["blur"] = 1.0; };

    fm::CompositorPass bloom;
    bloom.name = "bloom";
    bloom.inputs = {"blurred"};
    bloom.outputs = {"bloom"};
    bloom.execute = [](fm::CompositorContext& ctx) { ctx.scalars["bloom"] = 2.0; };

    fm::CompositorPass composite;
    composite.name = "composite";
    composite.inputs = {"scene", "bloom"};
    composite.outputs = {"final"};
    composite.execute = [](fm::CompositorContext& ctx) { ctx.integers["final"] = 1; };

    CHECK(pipeline.addPass(blur), "add blur pass");
    CHECK(pipeline.addPass(bloom), "add bloom pass");
    CHECK(pipeline.addPass(composite), "add composite pass");
    CHECK(!pipeline.addPass(blur), "duplicate pass rejected");

    CHECK(pipeline.build(), "graph resolves");
    CHECK(pipeline.valid(), "graph valid");

    // Expected order: blur -> bloom -> composite.
    const auto& order = pipeline.order();
    CHECK(order.size() == 3, "three passes in order");
    CHECK(order[0] == "blur", "blur first");
    CHECK(order[1] == "bloom", "bloom second");
    CHECK(order[2] == "composite", "composite last");

    // Execute and verify context was written.
    fm::CompositorContext ctx;
    CHECK(pipeline.execute(ctx), "execute succeeds");
    CHECK(ctx.scalars["blur"] == 1.0, "blur wrote scalar");
    CHECK(ctx.scalars["bloom"] == 2.0, "bloom wrote scalar");
    CHECK(ctx.integers["final"] == 1, "composite wrote integer");

    // Cycle detection via a resource cycle:
    //   a reads "res" (written by b), b reads "res2" (written by a).
    fm::CompositorPipeline cyclic;
    fm::CompositorPass a;
    a.name = "a";
    a.inputs = {"res"};
    a.outputs = {"res2"};
    a.execute = [](fm::CompositorContext&) {};
    fm::CompositorPass b;
    b.name = "b";
    b.inputs = {"res2"};
    b.outputs = {"res"};
    b.execute = [](fm::CompositorContext&) {};
    cyclic.addPass(a);
    cyclic.addPass(b);
    CHECK(!cyclic.build(), "cycle rejected");
    CHECK(!cyclic.valid(), "cyclic graph invalid");

    // Unknown dependency is treated as external input (not a failure).
    fm::CompositorPipeline external;
    fm::CompositorPass pass;
    pass.name = "p";
    pass.inputs = {"external_input"};
    pass.execute = [](fm::CompositorContext&) {};
    external.addPass(pass);
    CHECK(external.build(), "external input resolves");
}

int main() {
    testCompositor();
    std::printf("\nCompositor test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
