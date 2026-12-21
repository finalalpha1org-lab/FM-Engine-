// ============================================================================
// FM Engine — Tests: Render/Nav/Anim Debug Visualizer (Step 31ee)
// ============================================================================

#include "../engine/debug/DebugVisualizer.h"
#include <iostream>
#include <string>

using fm::Vec3;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { \
        ++g_failed; \
        std::cerr << "  [FAIL] " << __FILE__ << ":" << __LINE__ \
                  << ": " #cond << "\n"; \
    } \
} while(0)

static void resetVis() {
    fm::DebugVisualizer::instance().reset();
}

// ============================================================================
// Test: render stats
// ============================================================================

static void test_render_stats() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setRenderStats(150, 500000, 200000, 25, 80, 40,
                       3.5f, 2.1f, 64.0f);

    auto& rd = vis.renderData();
    CHECK(rd.drawCalls == 150);
    CHECK(rd.triangles == 500000);
    CHECK(rd.vertices == 200000);
    CHECK(rd.shadersActive == 25);
    CHECK(rd.texturesActive == 80);
    CHECK(rd.buffersActive == 40);
    CHECK(rd.frameTimeMs == 3.5f);
    CHECK(rd.gpuTimeMs == 2.1f);
    CHECK(rd.memoryMB == 64.0f);
}

// ============================================================================
// Test: render passes
// ============================================================================

static void test_render_passes() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.addRenderPass("Opaque", 80, 300000, 150000);
    vis.addRenderPass("Transparent", 40, 150000, 75000);
    vis.addRenderPass("Shadow", 20, 50000, 25000);

    auto& rd = vis.renderData();
    CHECK(rd.renderPasses == 3);
    CHECK(rd.passes.size() == 3);
    CHECK(rd.passes[0].name == "Opaque");
    CHECK(rd.passes[0].drawCalls == 80);
    CHECK(rd.passes[1].name == "Transparent");
    CHECK(rd.passes[2].name == "Shadow");

    CHECK(rd.totalDrawCalls() == 140);

    auto* top = rd.topPass();
    CHECK(top != nullptr);
    CHECK(top->name == "Opaque");
    CHECK(top->drawCalls == 80);
}

// ============================================================================
// Test: pipeline state
// ============================================================================

static void test_pipeline_state() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setPipelineState("ForwardRenderer", "PBR_Lit");

    auto& rd = vis.renderData();
    CHECK(rd.currentPipeline == "ForwardRenderer");
    CHECK(rd.currentShader == "PBR_Lit");
}

// ============================================================================
// Test: clear render data
// ============================================================================

static void test_clear_render() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setRenderStats(150, 500000, 200000, 25, 80, 40,
                       3.5f, 2.1f, 64.0f);
    vis.addRenderPass("Opaque", 80, 300000, 150000);
    vis.setPipelineState("ForwardRenderer", "PBR_Lit");

    vis.clearRenderData();

    auto& rd = vis.renderData();
    CHECK(rd.drawCalls == 0);
    CHECK(rd.triangles == 0);
    CHECK(rd.renderPasses == 0);
    CHECK(rd.passes.empty());
    CHECK(rd.currentPipeline.empty());
    CHECK(rd.currentShader.empty());
}

// ============================================================================
// Test: nav cells
// ============================================================================

static void test_nav_cells() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.addNavCell(Vec3(0, 0, 0), Vec3(0, 1, 0), true, 1);
    vis.addNavCell(Vec3(1, 0, 0), Vec3(0, 1, 0), true, 1);
    vis.addNavCell(Vec3(0, 0, 1), Vec3(0, 1, 0), false, 2);

    auto& nd = vis.navData();
    CHECK(nd.cells.size() == 3);
    CHECK(nd.cells[0].walkable);
    CHECK(!nd.cells[2].walkable);
    CHECK(nd.cells[0].polygonId == 1);
    CHECK(nd.cells[2].polygonId == 2);
}

// ============================================================================
// Test: nav path
// ============================================================================

static void test_nav_path() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    std::vector<Vec3> path = {
        Vec3(0, 0, 0),
        Vec3(1, 0, 0),
        Vec3(2, 0, 0),
        Vec3(3, 0, 0)
    };
    vis.setNavPath(path);

    auto& nd = vis.navData();
    CHECK(nd.pathPoints.size() == 4);
    CHECK(nd.pathColors.size() == 3); // N-1 segments

    // First color should be green-ish (start), last red-ish (end).
    CHECK(nd.pathColors[0].x > nd.pathColors[0].y);  // more green at start
    CHECK(nd.pathColors[2].y > nd.pathColors[2].x);  // more red at end
}

// ============================================================================
// Test: nav agents
// ============================================================================

static void test_nav_agents() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.addNavAgent(Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0),
                    1, "Pathing", true, 0.5f);
    vis.addNavAgent(Vec3(10, 0, 10), Vec3(0, 0, 0), Vec3(1, 0, 0),
                    2, "Idle", false, 0.0f);

    auto& nd = vis.navData();
    CHECK(nd.agents.size() == 2);
    CHECK(nd.agents[0].id == 1);
    CHECK(nd.agents[0].state == "Pathing");
    CHECK(nd.agents[0].hasPath);
    CHECK(nd.agents[0].pathProgress == 0.5f);
    CHECK(nd.agents[1].state == "Idle");
    CHECK(!nd.agents[1].hasPath);
}

// ============================================================================
// Test: nav obstacles
// ============================================================================

static void test_nav_obstacles() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.addNavObstacle(Vec3(5, 0, 5), Vec3(1, 1, 1), Vec3(1, 0, 0));
    vis.addNavObstacle(Vec3(10, 0, 10), Vec3(2, 2, 2), Vec3(0, 1, 0));

    auto& nd = vis.navData();
    CHECK(nd.obstaclePositions.size() == 2);
    CHECK(nd.obstacleSizes.size() == 2);
    CHECK(nd.obstacleColors.size() == 2);
    CHECK(nd.obstaclePositions[0].x == 5.0f);
    CHECK(nd.obstacleColors[1].y == 1.0f);
}

// ============================================================================
// Test: clear nav data
// ============================================================================

static void test_clear_nav() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.addNavCell(Vec3(0, 0, 0), Vec3(0, 1, 0), true);
    vis.addNavAgent(Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(1, 0, 0), 1, "Idle", false, 0);
    vis.addNavObstacle(Vec3(0, 0, 0), Vec3(1, 1, 1), Vec3(1, 0, 0));

    vis.clearNavData();

    auto& nd = vis.navData();
    CHECK(nd.cells.empty());
    CHECK(nd.agents.empty());
    CHECK(nd.pathPoints.empty());
    CHECK(nd.obstaclePositions.empty());
}

// ============================================================================
// Test: anim clip info
// ============================================================================

static void test_anim_clip_info() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setAnimClipInfo("Idle", 2.0f, 4.0f, 1.0f, true, false, 0.0f);

    auto& ad = vis.animData();
    CHECK(ad.currentClip == "Idle");
    CHECK(ad.currentTime == 2.0f);
    CHECK(ad.duration == 4.0f);
    CHECK(ad.speed == 1.0f);
    CHECK(ad.isPlaying);
    CHECK(!ad.isBlending);
    CHECK(ad.blendWeight == 0.0f);
}

// ============================================================================
// Test: anim clip transition
// ============================================================================

static void test_anim_clip_transition() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setAnimClipInfo("Idle", 0.0f, 4.0f, 1.0f, true, false, 0.0f);
    CHECK(vis.animData().previousClip.empty());

    // Transition to Walk.
    vis.setAnimClipInfo("Walk", 1.0f, 3.0f, 1.0f, true, true, 0.5f);

    auto& ad = vis.animData();
    CHECK(ad.previousClip == "Idle");
    CHECK(ad.currentClip == "Walk");
    CHECK(ad.isBlending);
    CHECK(ad.blendWeight == 0.5f);
}

// ============================================================================
// Test: anim state machine
// ============================================================================

static void test_anim_state() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setAnimState("Locomotion", "Base");

    auto& ad = vis.animData();
    CHECK(ad.stateMachineState == "Locomotion");
    CHECK(ad.layerName == "Base");
}

// ============================================================================
// Test: bone debug
// ============================================================================

static void test_bone_debug() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.addBoneDebug("Spine", Vec3(0, 1, 0), Vec3(0, 0, 0), Vec3(1, 1, 1),
                     Vec3(0, 1, 0), Vec3(0, 0, 0), Vec3(1, 1, 1));
    vis.addBoneDebug("Head", Vec3(0, 1.5f, 0), Vec3(0, 0, 0), Vec3(1, 1, 1),
                     Vec3(0, 2.5f, 0), Vec3(0, 0, 0), Vec3(1, 1, 1));

    auto& ad = vis.animData();
    CHECK(ad.bones.size() == 2);
    CHECK(ad.bones[0].name == "Spine");
    CHECK(ad.bones[0].localPosition.y == 1.0f);
    CHECK(ad.bones[1].name == "Head");
    CHECK(ad.bones[1].worldPosition.y == 2.5f);
}

// ============================================================================
// Test: anim events
// ============================================================================

static void test_anim_events() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.addAnimEvent(1.0f, "Footstep", "Left foot step", true);
    vis.addAnimEvent(2.0f, "Attack", "Melee attack", false);

    auto& ad = vis.animData();
    CHECK(ad.events.size() == 2);
    CHECK(ad.events[0].time == 1.0f);
    CHECK(ad.events[0].name == "Footstep");
    CHECK(ad.events[0].triggered);
    CHECK(ad.events[1].name == "Attack");
    CHECK(!ad.events[1].triggered);
}

// ============================================================================
// Test: active clips
// ============================================================================

static void test_active_clips() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    std::vector<std::string> clips = {"Idle", "Walk", "Run"};
    vis.setActiveClips(clips);

    auto& ad = vis.animData();
    CHECK(ad.activeClips.size() == 3);
    CHECK(ad.activeClips[0] == "Idle");
    CHECK(ad.activeClips[2] == "Run");
}

// ============================================================================
// Test: clear anim data
// ============================================================================

static void test_clear_anim() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setAnimClipInfo("Idle", 0, 4, 1, true, false, 0);
    vis.setAnimState("Locomotion", "Base");
    vis.addBoneDebug("Spine", Vec3(), Vec3(), Vec3(), Vec3(), Vec3(), Vec3());
    vis.addAnimEvent(1.0f, "Footstep", "", true);

    vis.clearAnimData();

    auto& ad = vis.animData();
    CHECK(ad.currentClip.empty());
    CHECK(ad.stateMachineState.empty());
    CHECK(ad.bones.empty());
    CHECK(ad.events.empty());
    CHECK(ad.activeClips.empty());
}

// ============================================================================
// Test: debug view toggles
// ============================================================================

static void test_debug_view_toggles() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    CHECK(!vis.isViewActive(fm::DebugVisualizer::DebugView::Render));
    CHECK(!vis.isViewActive(fm::DebugVisualizer::DebugView::Nav));
    CHECK(!vis.isViewActive(fm::DebugVisualizer::DebugView::Anim));
    CHECK(!vis.isViewActive(fm::DebugVisualizer::DebugView::All));

    vis.setDebugView(fm::DebugVisualizer::DebugView::Render);
    CHECK(vis.isViewActive(fm::DebugVisualizer::DebugView::Render));
    CHECK(!vis.isViewActive(fm::DebugVisualizer::DebugView::Nav));

    vis.toggleView(fm::DebugVisualizer::DebugView::Nav);
    CHECK(vis.isViewActive(fm::DebugVisualizer::DebugView::Render));
    CHECK(vis.isViewActive(fm::DebugVisualizer::DebugView::Nav));

    vis.toggleView(fm::DebugVisualizer::DebugView::Render);
    CHECK(!vis.isViewActive(fm::DebugVisualizer::DebugView::Render));
    CHECK(vis.isViewActive(fm::DebugVisualizer::DebugView::Nav));

    vis.setDebugView(fm::DebugVisualizer::DebugView::All);
    CHECK(vis.isViewActive(fm::DebugVisualizer::DebugView::Render));
    CHECK(vis.isViewActive(fm::DebugVisualizer::DebugView::Nav));
    CHECK(vis.isViewActive(fm::DebugVisualizer::DebugView::Anim));
}

// ============================================================================
// Test: nav sub-toggles
// ============================================================================

static void test_nav_toggles() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    CHECK(vis.navData().showMesh);
    CHECK(vis.navData().showPaths);
    CHECK(vis.navData().showAgents);
    CHECK(vis.navData().showObstacles);

    vis.setNavMeshToggle(false);
    CHECK(!vis.navData().showMesh);

    vis.setNavPathToggle(false);
    CHECK(!vis.navData().showPaths);

    vis.setNavAgentToggle(false);
    CHECK(!vis.navData().showAgents);

    vis.setNavObstacleToggle(false);
    CHECK(!vis.navData().showObstacles);
}

// ============================================================================
// Test: anim sub-toggles
// ============================================================================

static void test_anim_toggles() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    CHECK(vis.animData().showBones);
    CHECK(vis.animData().showEvents);
    CHECK(vis.animData().showSkeleton);

    vis.setAnimBoneToggle(false);
    CHECK(!vis.animData().showBones);

    vis.setAnimEventToggle(false);
    CHECK(!vis.animData().showEvents);

    vis.setAnimSkeletonToggle(false);
    CHECK(!vis.animData().showSkeleton);
}

// ============================================================================
// Test: render toggle
// ============================================================================

static void test_render_toggle() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    CHECK(vis.renderToggle());
    vis.setRenderToggle(false);
    CHECK(!vis.renderToggle());
    vis.setRenderToggle(true);
    CHECK(vis.renderToggle());
}

// ============================================================================
// Test: text overlay (render)
// ============================================================================

static void test_text_overlay_render() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setDebugView(fm::DebugVisualizer::DebugView::Render);
    vis.setRenderStats(150, 500000, 200000, 25, 80, 40,
                       3.5f, 2.1f, 64.0f);
    vis.addRenderPass("Opaque", 80, 300000, 150000);
    vis.setPipelineState("ForwardRenderer", "PBR_Lit");

    std::string overlay = vis.generateTextOverlay();
    CHECK(overlay.find("Debug Overlay") != std::string::npos);
    CHECK(overlay.find("RENDER") != std::string::npos);
    CHECK(overlay.find("150") != std::string::npos);
    CHECK(overlay.find("500000") != std::string::npos);
    CHECK(overlay.find("ForwardRenderer") != std::string::npos);
    CHECK(overlay.find("PBR_Lit") != std::string::npos);
    CHECK(overlay.find("Opaque") != std::string::npos);
}

// ============================================================================
// Test: text overlay (nav)
// ============================================================================

static void test_text_overlay_nav() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setDebugView(fm::DebugVisualizer::DebugView::Nav);
    vis.addNavCell(Vec3(0, 0, 0), Vec3(0, 1, 0), true);
    vis.addNavAgent(Vec3(1, 0, 1), Vec3(0, 0, 1), Vec3(0, 0, 1),
                    1, "Pathing", true, 0.5f);

    std::string overlay = vis.generateTextOverlay();
    CHECK(overlay.find("NAV") != std::string::npos);
    CHECK(overlay.find("Pathing") != std::string::npos);
}

// ============================================================================
// Test: text overlay (anim)
// ============================================================================

static void test_text_overlay_anim() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setDebugView(fm::DebugVisualizer::DebugView::Anim);
    vis.setAnimClipInfo("Walk", 2.0f, 4.0f, 1.0f, true, false, 0.0f);
    vis.setAnimState("Locomotion", "Base");
    vis.addBoneDebug("Spine", Vec3(), Vec3(), Vec3(), Vec3(), Vec3(), Vec3());

    std::string overlay = vis.generateTextOverlay();
    CHECK(overlay.find("ANIM") != std::string::npos);
    CHECK(overlay.find("Walk") != std::string::npos);
    CHECK(overlay.find("Locomotion") != std::string::npos);
    CHECK(overlay.find("Spine") != std::string::npos ||
          overlay.find("Bones") != std::string::npos);
}

// ============================================================================
// Test: text overlay (all)
// ============================================================================

static void test_text_overlay_all() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setDebugView(fm::DebugVisualizer::DebugView::All);
    vis.setRenderStats(100, 100000, 50000, 10, 50, 20, 2.0f, 1.0f, 32.0f);
    vis.addNavCell(Vec3(), Vec3(), true);
    vis.setAnimClipInfo("Idle", 0, 4, 1, true, false, 0);

    std::string overlay = vis.generateTextOverlay();
    CHECK(overlay.find("RENDER") != std::string::npos);
    CHECK(overlay.find("NAV") != std::string::npos);
    CHECK(overlay.find("ANIM") != std::string::npos);
}

// ============================================================================
// Test: summary
// ============================================================================

static void test_summary() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setRenderStats(150, 500000, 200000, 25, 80, 40,
                       3.5f, 2.1f, 64.0f);

    std::string s = vis.summary();
    CHECK(s.find("Render") != std::string::npos);
    CHECK(s.find("150") != std::string::npos);
    CHECK(s.find("500000") != std::string::npos);
}

// ============================================================================
// Test: summary with nav
// ============================================================================

static void test_summary_nav() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setDebugView(fm::DebugVisualizer::DebugView::Nav);
    vis.setRenderStats(100, 100000, 50000, 10, 50, 20, 2.0f, 1.0f, 32.0f);
    vis.addNavAgent(Vec3(), Vec3(), Vec3(1, 0, 0), 1, "Idle", false, 0);

    std::string s = vis.summary();
    CHECK(s.find("Nav") != std::string::npos);
    CHECK(s.find("1 agents") != std::string::npos);
}

// ============================================================================
// Test: reset
// ============================================================================

static void test_reset() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setDebugView(fm::DebugVisualizer::DebugView::All);
    vis.setRenderStats(150, 500000, 200000, 25, 80, 40, 3.5f, 2.1f, 64.0f);
    vis.addNavCell(Vec3(), Vec3(), true);
    vis.setAnimClipInfo("Idle", 0, 4, 1, true, false, 0);
    vis.setRenderToggle(false);

    vis.reset();

    CHECK(!vis.isViewActive(fm::DebugVisualizer::DebugView::All));
    CHECK(vis.renderData().drawCalls == 0);
    CHECK(vis.navData().cells.empty());
    CHECK(vis.animData().currentClip.empty());
    CHECK(vis.renderToggle());
}

// ============================================================================
// Test: full pipeline
// ============================================================================

static void test_full_pipeline() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    vis.setDebugView(fm::DebugVisualizer::DebugView::All);

    // Render.
    vis.setRenderStats(200, 1000000, 500000, 30, 100, 50,
                       4.0f, 2.5f, 128.0f);
    vis.addRenderPass("Opaque", 120, 700000, 350000);
    vis.addRenderPass("Transparent", 50, 250000, 125000);
    vis.addRenderPass("Shadow", 30, 50000, 25000);
    vis.setPipelineState("DeferredRenderer", "PBR_Lit");

    // Nav.
    vis.addNavCell(Vec3(0, 0, 0), Vec3(0, 1, 0), true, 1);
    vis.addNavCell(Vec3(1, 0, 0), Vec3(0, 1, 0), true, 1);
    vis.addNavAgent(Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0),
                    1, "Pathing", true, 0.5f);
    vis.addNavAgent(Vec3(5, 0, 5), Vec3(-1, 0, 0), Vec3(-1, 0, 0),
                    2, "Idle", false, 0.0f);
    vis.addNavObstacle(Vec3(10, 0, 10), Vec3(1, 1, 1), Vec3(1, 0, 0));

    // Anim.
    vis.setAnimClipInfo("Walk", 2.0f, 4.0f, 1.0f, true, true, 0.3f);
    vis.setAnimState("Locomotion", "Base");
    vis.addBoneDebug("Spine", Vec3(0, 1, 0), Vec3(), Vec3(1, 1, 1),
                     Vec3(0, 1, 0), Vec3(), Vec3(1, 1, 1));
    vis.addBoneDebug("Head", Vec3(0, 1.5f, 0), Vec3(), Vec3(1, 1, 1),
                     Vec3(0, 2.5f, 0), Vec3(), Vec3(1, 1, 1));
    vis.addAnimEvent(1.0f, "Footstep", "Left foot", true);

    // Verify.
    CHECK(vis.renderData().drawCalls == 200);
    CHECK(vis.renderData().renderPasses == 3);
    CHECK(vis.navData().cells.size() == 2);
    CHECK(vis.navData().agents.size() == 2);
    CHECK(vis.animData().bones.size() == 2);
    CHECK(vis.animData().events.size() == 1);

    // Verify overlay contains all sections.
    std::string overlay = vis.generateTextOverlay();
    CHECK(overlay.find("RENDER") != std::string::npos);
    CHECK(overlay.find("NAV") != std::string::npos);
    CHECK(overlay.find("ANIM") != std::string::npos);
    CHECK(overlay.find("DeferredRenderer") != std::string::npos);
    CHECK(overlay.find("Pathing") != std::string::npos);
    CHECK(overlay.find("Walk") != std::string::npos);
}

// ============================================================================
// Test: thread safety
// ============================================================================

#include <thread>

static void test_thread_safety() {
    resetVis();
    auto& vis = fm::DebugVisualizer::instance();

    std::vector<std::thread> threads;
    constexpr int kNumThreads = 8;

    for (int t = 0; t < kNumThreads; ++t) {
        threads.emplace_back([&vis, t]() {
            for (int i = 0; i < 50; ++i) {
                vis.addNavCell(Vec3(static_cast<float>(t), 0,
                                    static_cast<float>(i)),
                               Vec3(0, 1, 0), true,
                               static_cast<std::uint32_t>(t));
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // 8 threads * 50 cells = 400 cells.
    CHECK(vis.navData().cells.size() == 400);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    test_render_stats();
    test_render_passes();
    test_pipeline_state();
    test_clear_render();
    test_nav_cells();
    test_nav_path();
    test_nav_agents();
    test_nav_obstacles();
    test_clear_nav();
    test_anim_clip_info();
    test_anim_clip_transition();
    test_anim_state();
    test_bone_debug();
    test_anim_events();
    test_active_clips();
    test_clear_anim();
    test_debug_view_toggles();
    test_nav_toggles();
    test_anim_toggles();
    test_render_toggle();
    test_text_overlay_render();
    test_text_overlay_nav();
    test_text_overlay_anim();
    test_text_overlay_all();
    test_summary();
    test_summary_nav();
    test_reset();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
