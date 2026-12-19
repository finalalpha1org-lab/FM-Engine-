// ============================================================================
// FM Engine — Editor Session Viewport Integration Test (Step 22)
// ----------------------------------------------------------------------------
// Tests the EditorSession viewport integration: viewport initialization,
// accessors, command palette commands, and renderViewport via ImGui.
// ============================================================================

#include "editor/Studio.h"
#include "editor/Viewport.h"
#include "editor/ImGui.h"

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

static void test_session_viewport_init() {
    SECTION("EditorSession: Viewport Init");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    CHECK(session.isInitialized(), "Session initialized");
    CHECK(session.viewport().isInitialized(), "Viewport initialized via session");
    CHECK(session.viewport().width() == 1280, "Default viewport width = 1280");
    CHECK(session.viewport().height() == 720, "Default viewport height = 720");
    CHECK(session.viewport().scene() == &scene, "Viewport scene pointer correct");
}

static void test_viewport_access() {
    SECTION("EditorSession: Viewport Access");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    // Accessors return the same object.
    fm::Viewport& vp = session.viewport();
    CHECK(&vp == &session.viewport(), "Non-const accessor returns same object");

    const fm::Viewport& cvp = session.viewport();
    CHECK(cvp.isInitialized(), "Const accessor works");
}

static void test_viewport_commands() {
    SECTION("EditorSession: Viewport Commands");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    // Frame viewport command.
    auto& palette = session.palette();
    int frameCount = 0;
    // Find and execute the viewport.frame command.
    auto results = palette.search("viewport");
    CHECK(results.size() >= 3, "At least 3 viewport commands registered");

    // Toggle grid.
    bool gridBefore = session.viewport().display().showGrid;
    // Execute the toggle command by name.
    palette.execute("viewport.toggle_grid");
    bool gridAfter = session.viewport().display().showGrid;
    CHECK(gridAfter != gridBefore, "Toggle grid command flips showGrid");

    // Toggle gizmos.
    bool gizmoBefore = session.viewport().display().showGizmos;
    palette.execute("viewport.toggle_gizmos");
    bool gizmoAfter = session.viewport().display().showGizmos;
    CHECK(gizmoAfter != gizmoBefore, "Toggle gizmos command flips showGizmos");

    // Frame viewport.
    palette.execute("viewport.frame");
    CHECK(session.viewport().camera().distance() > 0.0f,
          "Frame viewport command sets camera distance");
}

static void test_render_viewport() {
    SECTION("EditorSession: renderViewport");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    // Create an ImGui context.
    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);

    // Set up a window.
    imgui.windows["Viewport"].open = true;
    imgui.windows["Viewport"].posX = 10.0f;
    imgui.windows["Viewport"].posY = 10.0f;
    imgui.windows["Viewport"].sizeX = 640.0f;
    imgui.windows["Viewport"].sizeY = 480.0f;

    bool drawn = session.renderViewport(imgui);
    CHECK(drawn, "renderViewport returns true when window is open");
    CHECK(imgui.drawCommands.size() > 0, "renderViewport produces draw commands");

    // HUD text should be present.
    bool hasHud = false;
    for (const auto& cmd : imgui.drawCommands) {
        if (cmd.type == fm::DrawType::Text &&
            cmd.text.find("Cam dist") != std::string::npos) {
            hasHud = true;
            break;
        }
    }
    CHECK(hasHud, "renderViewport draws HUD text");

    imgui.endFrame();
}

static void test_render_viewport_closed() {
    SECTION("EditorSession: renderViewport Closed Window");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);

    // Window exists but is closed.
    imgui.windows["ClosedPanel"].open = false;
    bool drawn = session.renderViewport(imgui, "ClosedPanel");
    CHECK(!drawn, "renderViewport returns false when window is closed");

    imgui.endFrame();
}

static void test_viewport_scene_sync() {
    SECTION("EditorSession: Viewport Scene Sync");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    // Add entities and verify viewport sees them.
    fm::Entity e1 = scene.createEntity();
    fm::Entity e2 = scene.createEntity();
    fm::Entity e3 = scene.createEntity();
    scene.getTransform(e1).position = fm::Vec3(1, 0, 1);
    scene.getTransform(e2).position = fm::Vec3(-1, 0, -1);
    scene.getTransform(e3).position = fm::Vec3(0, 2, 0);

    CHECK(session.viewport().visibleEntityCount() == 3,
          "Viewport sees 3 entities after scene sync");

    // frameScene should center on the scene bounds center.
    // Bounds: min=(-1,0,-1), max=(1,2,1), center=(0,1,0).
    session.frameViewport();
    CHECK(session.viewport().camera().target() == fm::Vec3(0, 1, 0),
          "frameViewport centers on scene bounds center");
}

int main() {
    std::printf("=== EditorSession Viewport Integration Step 22 ===\n");

    test_session_viewport_init();
    test_viewport_access();
    test_viewport_commands();
    test_render_viewport();
    test_render_viewport_closed();
    test_viewport_scene_sync();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
