// ============================================================================
// FM Engine — Morph Target System Tests (Step 29a)
// ----------------------------------------------------------------------------
// Tests for the morph target system: config, targets, blender,
// weights, blending, normal blending, normal recomputation,
// vertex access, and full pipeline.
// ============================================================================

#include "animation/MorphTargets.h"

#include <cstdio>
#include <cmath>
#include <vector>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_passed++; } \
    else { g_failed++; std::printf("FAIL: %s\n", msg); } \
} while(0)

#define CHECK_NEAR(a, b, eps, msg) do { \
    float _d = std::fabs((float)(a) - (float)(b)); \
    if (_d < (eps)) { g_passed++; } \
    else { g_failed++; std::printf("FAIL: %s (got %f, expected %f, diff %f)\n", \
        msg, (float)(a), (float)(b), _d); } \
} while(0)

// ============================================================================
// Config tests
// ============================================================================

static void test_config_defaults() {
    fm::MorphTargetConfig cfg;
    CHECK(cfg.maxTargets == 64, "config default max targets");
    CHECK(cfg.enableNormals, "config default normals");
    CHECK(cfg.enableClipping, "config default clipping");
    CHECK(!cfg.enableSorting, "config default sorting");
    CHECK_NEAR(cfg.epsilon, 0.0001f, 0.001f, "config default epsilon");
}

static void test_config_set() {
    fm::MorphTargetConfig cfg;
    cfg.maxTargets = 128;
    cfg.enableNormals = false;
    cfg.enableClipping = false;
    cfg.enableSorting = true;

    CHECK(cfg.maxTargets == 128, "config set max targets");
    CHECK(!cfg.enableNormals, "config set normals");
    CHECK(!cfg.enableClipping, "config set clipping");
    CHECK(cfg.enableSorting, "config set sorting");
}

// ============================================================================
// MorphTarget tests
// ============================================================================

static void test_target_defaults() {
    fm::MorphTarget target;
    CHECK(target.name.empty(), "target default empty name");
    CHECK_NEAR(target.weight, 0.0f, 0.001f, "target default weight");
    CHECK(target.enabled, "target default enabled");
    CHECK(!target.hasNormals, "target default no normals");
    CHECK(!target.valid(), "target default invalid");
}

static void test_target_resize() {
    fm::MorphTarget target;
    target.resize(5);
    CHECK(target.valid(), "target resize valid");
    CHECK(target.vertexDeltas.size() == 5, "target resize count");
}

static void test_target_set_vertex_delta() {
    fm::MorphTarget target;
    target.resize(3);
    target.setVertexDelta(1, fm::Vec3(0.1f, 0.2f, 0.3f));
    CHECK_NEAR(target.getVertexDelta(1).x, 0.1f, 0.001f, "target set vertex delta x");
    CHECK_NEAR(target.getVertexDelta(1).y, 0.2f, 0.001f, "target set vertex delta y");
}

static void test_target_set_normal_delta() {
    fm::MorphTarget target;
    target.resize(3);
    target.setNormalDelta(0, fm::Vec3(0.0f, 1.0f, 0.0f));
    CHECK(target.hasNormals, "target set normal delta has normals");
    CHECK_NEAR(target.getNormalDelta(0).y, 1.0f, 0.001f, "target set normal delta y");
}

static void test_target_has_vertex_delta() {
    fm::MorphTarget target;
    target.resize(3);
    CHECK(target.hasVertexDelta(0), "target has vertex delta 0");
    CHECK(target.hasVertexDelta(2), "target has vertex delta 2");
    CHECK(!target.hasVertexDelta(3), "target has vertex delta 3");
    CHECK(!target.hasVertexDelta(-1), "target has vertex delta -1");
}

static void test_target_get_out_of_bounds() {
    fm::MorphTarget target;
    target.resize(3);
    fm::Vec3 delta = target.getVertexDelta(10);
    CHECK_NEAR(delta.x, 0.0f, 0.001f, "target oob vertex delta x");
}

// ============================================================================
// Blender tests
// ============================================================================

static void test_blender_default() {
    fm::MorphTargetBlender blender;
    CHECK(!blender.valid(), "blender default invalid");
    CHECK(blender.targetCount() == 0, "blender default count");
}

static void test_blender_add_target() {
    fm::MorphTargetBlender blender;
    int idx = blender.addTarget("smile", 4);
    CHECK(idx == 0, "blender add target index");
    CHECK(blender.targetCount() == 1, "blender add target count");
    CHECK(blender.target(0).name == "smile", "blender add target name");
}

static void test_blender_add_target_object() {
    fm::MorphTargetBlender blender;
    fm::MorphTarget target;
    target.name = "blink";
    target.resize(3);
    int idx = blender.addTarget(target);
    CHECK(idx == 0, "blender add target obj index");
    CHECK(blender.target(0).name == "blink", "blender add target obj name");
}

static void test_blender_remove_target() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.addTarget("t2", 3);
    blender.addTarget("t3", 3);
    CHECK(blender.targetCount() == 3, "blender remove before count");
    blender.removeTarget(1);
    CHECK(blender.targetCount() == 2, "blender remove after count");
    CHECK(blender.target(1).name == "t3", "blender remove correct");
}

static void test_blender_remove_by_name() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 3);
    blender.addTarget("blink", 3);
    blender.addTarget("frown", 3);
    blender.removeTargetByName("blink");
    CHECK(blender.targetCount() == 2, "blender remove by name count");
    CHECK(blender.findTargetByName("blink") == -1, "blender remove by name gone");
}

static void test_blender_clear() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.addTarget("t2", 3);
    blender.clearTargets();
    CHECK(blender.targetCount() == 0, "blender clear count");
}

static void test_blender_set_weight() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.setWeight(0, 0.7f);
    CHECK_NEAR(blender.target(0).weight, 0.7f, 0.001f, "blender set weight");
}

static void test_blender_weight_clipping() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.setWeight(0, 2.0f);  // should clip to 1.0
    CHECK_NEAR(blender.target(0).weight, 1.0f, 0.001f, "blender weight clip high");
    blender.setWeight(0, -1.0f);  // should clip to 0.0
    CHECK_NEAR(blender.target(0).weight, 0.0f, 0.001f, "blender weight clip low");
}

static void test_blender_weight_no_clipping() {
    fm::MorphTargetConfig cfg;
    cfg.enableClipping = false;
    fm::MorphTargetBlender blender(cfg);
    blender.addTarget("t1", 3);
    blender.setWeight(0, 2.0f);
    CHECK_NEAR(blender.target(0).weight, 2.0f, 0.001f, "blender weight no clip");
}

static void test_blender_set_enabled() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.setEnabled(0, false);
    CHECK(!blender.target(0).enabled, "blender set enabled false");
    blender.setEnabled(0, true);
    CHECK(blender.target(0).enabled, "blender set enabled true");
}

static void test_blender_total_weight() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.addTarget("t2", 3);
    blender.addTarget("t3", 3);
    blender.setWeight(0, 0.3f);
    blender.setWeight(1, 0.5f);
    blender.setWeight(2, 0.0f);
    CHECK_NEAR(blender.totalWeight(), 0.8f, 0.001f, "blender total weight");
}

static void test_blender_active_count() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.addTarget("t2", 3);
    blender.addTarget("t3", 3);
    blender.setWeight(0, 0.5f);
    blender.setWeight(1, 0.0f);
    blender.setWeight(2, 0.3f);
    CHECK(blender.activeTargetCount() == 2, "blender active count");

    // Disable one.
    blender.setEnabled(0, false);
    CHECK(blender.activeTargetCount() == 1, "blender active count disabled");
}

static void test_blender_reset_weights() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.addTarget("t2", 3);
    blender.setWeight(0, 0.5f);
    blender.setWeight(1, 0.7f);
    blender.resetWeights();
    CHECK_NEAR(blender.target(0).weight, 0.0f, 0.001f, "blender reset weight 0");
    CHECK_NEAR(blender.target(1).weight, 0.0f, 0.001f, "blender reset weight 1");
}

static void test_blender_set_all_weights() {
    fm::MorphTargetBlender blender;
    blender.addTarget("t1", 3);
    blender.addTarget("t2", 3);
    blender.setAllWeights(0.5f);
    CHECK_NEAR(blender.target(0).weight, 0.5f, 0.001f, "blender set all weights 0");
    CHECK_NEAR(blender.target(1).weight, 0.5f, 0.001f, "blender set all weights 1");
}

static void test_blender_find_by_name() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 3);
    blender.addTarget("blink", 3);
    CHECK(blender.findTargetByName("smile") == 0, "blender find smile");
    CHECK(blender.findTargetByName("blink") == 1, "blender find blink");
    CHECK(blender.findTargetByName("unknown") == -1, "blender find unknown");
}

static void test_blender_max_vertex_count() {
    fm::MorphTargetBlender blender;
    fm::MorphTarget t1;
    t1.resize(3);
    blender.addTarget(t1);
    fm::MorphTarget t2;
    t2.resize(7);
    blender.addTarget(t2);
    CHECK(blender.maxVertexCount() == 7, "blender max vertex count");
}

static void test_blender_set_config() {
    fm::MorphTargetBlender blender;
    fm::MorphTargetConfig cfg;
    cfg.maxTargets = 100;
    cfg.enableNormals = false;
    blender.setConfig(cfg);
    CHECK(blender.config().maxTargets == 100, "blender set config max");
    CHECK(!blender.config().enableNormals, "blender set config normals");
}

// ============================================================================
// Blending tests
// ============================================================================

static void test_blend_no_targets() {
    fm::MorphTargetBlender blender;
    std::vector<fm::Vec3> base = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0)
    };

    fm::MorphTargetResult result = blender.blend(base);
    CHECK(result.valid, "blend no targets valid");
    CHECK(result.vertexCount == 3, "blend no targets count");
    CHECK_NEAR(result.blendedVertices[0].x, 0.0f, 0.001f, "blend no targets v0 x");
}

static void test_blend_single_target() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 2);
    blender.setWeight(0, 1.0f);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.1f, 0.0f, 0.0f));
    blender.target(0).setVertexDelta(1, fm::Vec3(0.0f, 0.2f, 0.0f));

    std::vector<fm::Vec3> base = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0)
    };

    fm::MorphTargetResult result = blender.blend(base);
    CHECK(result.valid, "blend single valid");
    CHECK_NEAR(result.blendedVertices[0].x, 0.1f, 0.001f, "blend single v0 x");
    CHECK_NEAR(result.blendedVertices[1].y, 0.2f, 0.001f, "blend single v1 y");
    CHECK(result.activeTargetCount == 1, "blend single active count");
}

static void test_blend_weight_scale() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 1);
    blender.setWeight(0, 0.5f);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.2f, 0.0f, 0.0f));

    std::vector<fm::Vec3> base = {fm::Vec3(0, 0, 0)};

    fm::MorphTargetResult result = blender.blend(base);
    CHECK_NEAR(result.blendedVertices[0].x, 0.1f, 0.001f, "blend weight scale x");
}

static void test_blend_multiple_targets() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 2);
    blender.addTarget("blink", 2);
    blender.setWeight(0, 1.0f);
    blender.setWeight(1, 1.0f);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.1f, 0.0f, 0.0f));
    blender.target(0).setVertexDelta(1, fm::Vec3(0.0f, 0.0f, 0.0f));
    blender.target(1).setVertexDelta(0, fm::Vec3(0.0f, 0.1f, 0.0f));
    blender.target(1).setVertexDelta(1, fm::Vec3(0.0f, 0.2f, 0.0f));

    std::vector<fm::Vec3> base = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0)
    };

    fm::MorphTargetResult result = blender.blend(base);
    // Vertex 0: (0.1, 0.1, 0)
    CHECK_NEAR(result.blendedVertices[0].x, 0.1f, 0.001f, "blend multi v0 x");
    CHECK_NEAR(result.blendedVertices[0].y, 0.1f, 0.001f, "blend multi v0 y");
    // Vertex 1: (1, 0.2, 0)
    CHECK_NEAR(result.blendedVertices[1].y, 0.2f, 0.001f, "blend multi v1 y");
    CHECK(result.activeTargetCount == 2, "blend multi active count");
}

static void test_blend_disabled_target() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 1);
    blender.addTarget("blink", 1);
    blender.setWeight(0, 1.0f);
    blender.setWeight(1, 1.0f);
    blender.setEnabled(1, false);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.1f, 0.0f, 0.0f));
    blender.target(1).setVertexDelta(0, fm::Vec3(0.0f, 0.1f, 0.0f));

    std::vector<fm::Vec3> base = {fm::Vec3(0, 0, 0)};
    fm::MorphTargetResult result = blender.blend(base);
    // Only target 0 should contribute.
    CHECK_NEAR(result.blendedVertices[0].x, 0.1f, 0.001f, "blend disabled x");
    CHECK_NEAR(result.blendedVertices[0].y, 0.0f, 0.001f, "blend disabled y");
    CHECK(result.activeTargetCount == 1, "blend disabled active count");
}

static void test_blend_zero_weight() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 1);
    blender.setWeight(0, 0.0f);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.1f, 0.0f, 0.0f));

    std::vector<fm::Vec3> base = {fm::Vec3(0, 0, 0)};
    fm::MorphTargetResult result = blender.blend(base);
    // Zero weight means no contribution.
    CHECK_NEAR(result.blendedVertices[0].x, 0.0f, 0.001f, "blend zero weight x");
    CHECK(result.activeTargetCount == 0, "blend zero weight active count");
}

static void test_blend_normal_deltas() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 2);
    blender.setWeight(0, 1.0f);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.1f, 0.0f, 0.0f));
    blender.target(0).setNormalDelta(0, fm::Vec3(0.0f, 1.0f, 0.0f));

    std::vector<fm::Vec3> baseV = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0)
    };
    std::vector<fm::Vec3> baseN = {
        fm::Vec3(0, 1, 0),
        fm::Vec3(0, 1, 0)
    };

    fm::MorphTargetResult result = blender.blend(baseV, baseN);
    CHECK_NEAR(result.blendedNormals[0].y, 2.0f, 0.001f, "blend normal deltas y");
}

static void test_blend_empty_base() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 3);
    std::vector<fm::Vec3> base;  // empty

    fm::MorphTargetResult result = blender.blend(base);
    CHECK(!result.valid, "blend empty base invalid");
}

static void test_blend_result_fields() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 2);
    blender.setWeight(0, 0.7f);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.1f, 0.0f, 0.0f));

    std::vector<fm::Vec3> base = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0)
    };

    fm::MorphTargetResult result = blender.blend(base);
    CHECK(result.valid, "blend result fields valid");
    CHECK(result.vertexCount == 2, "blend result fields count");
    CHECK(result.activeTargetCount == 1, "blend result fields active");
    CHECK_NEAR(result.totalWeight, 0.7f, 0.001f, "blend result fields total");
    CHECK(result.activeWeights.size() == 1, "blend result fields weights");
}

static void test_blend_recompute_normals() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 3);
    blender.setWeight(0, 1.0f);
    blender.target(0).setVertexDelta(1, fm::Vec3(0.0f, 0.5f, 0.0f));

    // Simple triangle.
    std::vector<fm::Vec3> base = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 0, 1)
    };
    std::vector<int> indices = {0, 1, 2};

    fm::MorphTargetResult result = blender.blendAndRecomputeNormals(base, indices);
    CHECK(result.valid, "blend recompute normals valid");
    CHECK(result.blendedNormals.size() == 3, "blend recompute normals count");

    // All normals should be normalized (length ~1).
    for (const auto& n : result.blendedNormals) {
        CHECK_NEAR(std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z), 1.0f, 0.01f,
                   "blend recompute normals normalized");
    }
}

static void test_blend_recompute_normals_no_indices() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 3);

    std::vector<fm::Vec3> base = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 1, 0)
    };
    std::vector<int> emptyIndices;

    fm::MorphTargetResult result = blender.blendAndRecomputeNormals(base, emptyIndices);
    CHECK(result.valid, "blend recompute no indices valid");
}

// ============================================================================
// Vertex access tests
// ============================================================================

static void test_get_blended_vertex() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 2);
    blender.setWeight(0, 1.0f);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.1f, 0.2f, 0.3f));

    std::vector<fm::Vec3> base = {
        fm::Vec3(1, 2, 3),
        fm::Vec3(4, 5, 6)
    };

    fm::Vec3 v = blender.getBlendedVertex(0, base);
    CHECK_NEAR(v.x, 1.1f, 0.001f, "get blended vertex x");
    CHECK_NEAR(v.y, 2.2f, 0.001f, "get blended vertex y");
    CHECK_NEAR(v.z, 3.3f, 0.001f, "get blended vertex z");
}

static void test_get_blended_vertex_out_of_bounds() {
    fm::MorphTargetBlender blender;
    std::vector<fm::Vec3> base = {fm::Vec3(0, 0, 0)};
    fm::Vec3 v = blender.getBlendedVertex(5, base);
    CHECK_NEAR(v.x, 0.0f, 0.001f, "get blended vertex oob x");
}

// ============================================================================
// Max targets test
// ============================================================================

static void test_max_targets() {
    fm::MorphTargetConfig cfg;
    cfg.maxTargets = 3;
    fm::MorphTargetBlender blender(cfg);

    blender.addTarget("t1", 3);
    blender.addTarget("t2", 3);
    blender.addTarget("t3", 3);
    CHECK(blender.targetCount() == 3, "max targets count");

    // Should fail to add more.
    int idx = blender.addTarget("t4", 3);
    CHECK(idx == -1, "max targets overflow");
    CHECK(blender.targetCount() == 3, "max targets overflow count");
}

// ============================================================================
// Full pipeline tests
// ============================================================================

static void test_full_pipeline() {
    fm::MorphTargetBlender blender;

    // Add two morph targets for a simple face.
    blender.addTarget("smile", 4);
    blender.addTarget("blink", 4);
    blender.setWeight(0, 0.8f);
    blender.setWeight(1, 0.5f);

    // Smile: move corners up.
    blender.target(0).setVertexDelta(0, fm::Vec3(0.0f, 0.1f, 0.0f));
    blender.target(0).setVertexDelta(1, fm::Vec3(0.0f, 0.15f, 0.0f));
    blender.target(0).setVertexDelta(2, fm::Vec3(0.0f, 0.1f, 0.0f));
    blender.target(0).setVertexDelta(3, fm::Vec3(0.0f, 0.05f, 0.0f));

    // Blink: move eye vertices down.
    blender.target(1).setVertexDelta(0, fm::Vec3(0.0f, 0.02f, 0.0f));
    blender.target(1).setVertexDelta(1, fm::Vec3(0.0f, 0.0f, 0.0f));
    blender.target(1).setVertexDelta(2, fm::Vec3(0.0f, 0.02f, 0.0f));
    blender.target(1).setVertexDelta(3, fm::Vec3(0.0f, 0.0f, 0.0f));

    // Base face.
    std::vector<fm::Vec3> base = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0),
        fm::Vec3(0, 0, 1),
        fm::Vec3(1, 0, 1)
    };

    fm::MorphTargetResult result = blender.blend(base);
    CHECK(result.valid, "full pipeline valid");
    CHECK(result.activeTargetCount == 2, "full pipeline active count");

    // Vertex 0: base (0,0,0) + smile (0, 0.08, 0) + blink (0, 0.01, 0) = (0, 0.09, 0)
    CHECK_NEAR(result.blendedVertices[0].y, 0.09f, 0.001f, "full pipeline v0 y");
    // Vertex 1: base (1,0,0) + smile (0, 0.12, 0) + blink (0, 0, 0) = (1, 0.12, 0)
    CHECK_NEAR(result.blendedVertices[1].y, 0.12f, 0.001f, "full pipeline v1 y");
}

static void test_full_pipeline_with_normals() {
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 2);
    blender.setWeight(0, 1.0f);
    blender.target(0).setVertexDelta(0, fm::Vec3(0.1f, 0.0f, 0.0f));
    blender.target(0).setNormalDelta(0, fm::Vec3(0.0f, 0.1f, 0.0f));
    blender.target(0).setNormalDelta(1, fm::Vec3(0.0f, 0.2f, 0.0f));

    std::vector<fm::Vec3> baseV = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0)
    };
    std::vector<fm::Vec3> baseN = {
        fm::Vec3(0, 1, 0),
        fm::Vec3(0, 1, 0)
    };

    fm::MorphTargetResult result = blender.blend(baseV, baseN);
    CHECK(result.valid, "full pipeline normals valid");
    CHECK_NEAR(result.blendedNormals[0].y, 1.1f, 0.001f, "full pipeline normals v0 y");
    CHECK_NEAR(result.blendedNormals[1].y, 1.2f, 0.001f, "full pipeline normals v1 y");
}

static void test_full_pipeline_recompute() {
    fm::MorphTargetBlender blender;
    blender.addTarget("bulge", 3);
    blender.setWeight(0, 1.0f);
    blender.target(0).setVertexDelta(1, fm::Vec3(0.0f, 0.5f, 0.0f));

    std::vector<fm::Vec3> base = {
        fm::Vec3(0, 0, 0),
        fm::Vec3(1, 0, 0),
        fm::Vec3(0.5f, 0, 1)
    };
    std::vector<int> indices = {0, 1, 2};

    fm::MorphTargetResult result = blender.blendAndRecomputeNormals(base, indices);
    CHECK(result.valid, "full pipeline recompute valid");
    CHECK(result.blendedVertices[1].y > 0.0f, "full pipeline recompute vertex moved");
    CHECK(result.blendedNormals.size() == 3, "full pipeline recompute normals");
}

static void test_weight_animation_ramp() {
    // Simulate animating a weight from 0 to 1.
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 1);
    blender.target(0).setVertexDelta(0, fm::Vec3(1.0f, 0.0f, 0.0f));

    std::vector<fm::Vec3> base = {fm::Vec3(0, 0, 0)};

    for (int i = 0; i <= 10; ++i) {
        float w = static_cast<float>(i) / 10.0f;
        blender.setWeight(0, w);
        auto result = blender.blend(base);
        CHECK_NEAR(result.blendedVertices[0].x, w, 0.001f, "weight animation ramp");
    }
}

static void test_multiple_blend_passes() {
    // Blend, modify weights, blend again.
    fm::MorphTargetBlender blender;
    blender.addTarget("smile", 1);
    blender.target(0).setVertexDelta(0, fm::Vec3(1.0f, 0.0f, 0.0f));

    std::vector<fm::Vec3> base = {fm::Vec3(0, 0, 0)};

    blender.setWeight(0, 0.5f);
    auto r1 = blender.blend(base);
    CHECK_NEAR(r1.blendedVertices[0].x, 0.5f, 0.001f, "multiple blend 1");

    blender.setWeight(0, 1.0f);
    auto r2 = blender.blend(base);
    CHECK_NEAR(r2.blendedVertices[0].x, 1.0f, 0.001f, "multiple blend 2");
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Morph Target System Tests ===\n\n");

    // Config
    std::printf("-- Config --\n");
    test_config_defaults();
    test_config_set();

    // MorphTarget
    std::printf("-- MorphTarget --\n");
    test_target_defaults();
    test_target_resize();
    test_target_set_vertex_delta();
    test_target_set_normal_delta();
    test_target_has_vertex_delta();
    test_target_get_out_of_bounds();

    // Blender
    std::printf("-- Blender --\n");
    test_blender_default();
    test_blender_add_target();
    test_blender_add_target_object();
    test_blender_remove_target();
    test_blender_remove_by_name();
    test_blender_clear();
    test_blender_set_weight();
    test_blender_weight_clipping();
    test_blender_weight_no_clipping();
    test_blender_set_enabled();
    test_blender_total_weight();
    test_blender_active_count();
    test_blender_reset_weights();
    test_blender_set_all_weights();
    test_blender_find_by_name();
    test_blender_max_vertex_count();
    test_blender_set_config();
    test_max_targets();

    // Blending
    std::printf("-- Blending --\n");
    test_blend_no_targets();
    test_blend_single_target();
    test_blend_weight_scale();
    test_blend_multiple_targets();
    test_blend_disabled_target();
    test_blend_zero_weight();
    test_blend_normal_deltas();
    test_blend_empty_base();
    test_blend_result_fields();
    test_blend_recompute_normals();
    test_blend_recompute_normals_no_indices();

    // Vertex access
    std::printf("-- Vertex Access --\n");
    test_get_blended_vertex();
    test_get_blended_vertex_out_of_bounds();

    // Full pipeline
    std::printf("-- Full Pipeline --\n");
    test_full_pipeline();
    test_full_pipeline_with_normals();
    test_full_pipeline_recompute();
    test_weight_animation_ramp();
    test_multiple_blend_passes();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
