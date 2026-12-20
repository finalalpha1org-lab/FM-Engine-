// ============================================================================
// FM Engine — Editor Panel Rendering Test (Step 22)
// ----------------------------------------------------------------------------
// Tests the ImGui rendering helpers for the Hierarchy, Scene Inspector,
// and Asset Inspector panels, plus the EditorSession render methods.
// ============================================================================

#include "editor/Studio.h"
#include "editor/PanelRender.h"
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

static void setupWindow(fm::ImGuiContext& imgui, const std::string& name,
                        float w = 320, float h = 400) {
    imgui.windows[name].open = true;
    imgui.windows[name].posX = 10.0f;
    imgui.windows[name].posY = 10.0f;
    imgui.windows[name].sizeX = w;
    imgui.windows[name].sizeY = h;
}

static void test_hierarchy_panel() {
    SECTION("PanelRender: Hierarchy");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    // Add some entities.
    session.hierarchyEditor().createNode("Root1");
    session.hierarchyEditor().createNode("Root2");
    session.hierarchyEditor().createNode("Child1",
        session.hierarchyEditor().createNode("Parent"));

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    setupWindow(imgui, "Hierarchy");

    bool drawn = session.renderHierarchyPanel(imgui);
    CHECK(drawn, "renderHierarchyPanel returns true");
    CHECK(imgui.drawCommands.size() > 0, "Hierarchy produces draw commands");

    // Should have text with entity count.
    bool hasSummary = false;
    for (const auto& cmd : imgui.drawCommands) {
        if (cmd.type == fm::DrawType::Text &&
            cmd.text.find("Entities:") != std::string::npos) {
            hasSummary = true;
            break;
        }
    }
    CHECK(hasSummary, "Hierarchy draws entity count summary");

    imgui.endFrame();
}

static void test_hierarchy_panel_empty() {
    SECTION("PanelRender: Hierarchy Empty");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    setupWindow(imgui, "Hierarchy");

    bool drawn = session.renderHierarchyPanel(imgui);
    CHECK(drawn, "Empty hierarchy still draws");

    imgui.endFrame();
}

static void test_scene_panel() {
    SECTION("PanelRender: Scene Inspector");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    // Add entities.
    fm::Entity e1 = scene.createEntity();
    scene.getTransform(e1).position = fm::Vec3(1, 2, 3);
    scene.setName(e1, "TestEntity");

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    setupWindow(imgui, "Scene Inspector");

    bool drawn = session.renderScenePanel(imgui);
    CHECK(drawn, "renderScenePanel returns true");
    CHECK(imgui.drawCommands.size() > 0, "Scene panel produces draw commands");

    // Should have entity name in text.
    bool hasPosition = false;
    for (const auto& cmd : imgui.drawCommands) {
        if (cmd.type == fm::DrawType::Text &&
            cmd.text.find("(1") != std::string::npos) {
            hasPosition = true;
            break;
        }
    }
    CHECK(hasPosition, "Scene panel draws entity position");

    imgui.endFrame();
}

static void test_asset_panel() {
    SECTION("PanelRender: Asset Inspector");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    // Register some assets.
    session.assetRegistry().registerAsset("texture1",
        fm::AssetType::Texture, 1024, "textures/tex1.png", "");
    session.assetRegistry().registerAsset("material1",
        fm::AssetType::Material, 256, "materials/mat1.mat", "");

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    setupWindow(imgui, "Assets");

    bool drawn = session.renderAssetPanel(imgui);
    CHECK(drawn, "renderAssetPanel returns true");
    CHECK(imgui.drawCommands.size() > 0, "Asset panel produces draw commands");

    // Should have asset names in text.
    bool hasTexture = false, hasMaterial = false;
    for (const auto& cmd : imgui.drawCommands) {
        if (cmd.type == fm::DrawType::Text) {
            if (cmd.text.find("texture1") != std::string::npos) hasTexture = true;
            if (cmd.text.find("material1") != std::string::npos) hasMaterial = true;
        }
    }
    CHECK(hasTexture, "Asset panel draws texture name");
    CHECK(hasMaterial, "Asset panel draws material name");

    imgui.endFrame();
}

static void test_asset_panel_empty() {
    SECTION("PanelRender: Asset Inspector Empty");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    setupWindow(imgui, "Assets");

    bool drawn = session.renderAssetPanel(imgui);
    CHECK(drawn, "Empty asset panel still draws");

    imgui.endFrame();
}

static void test_panel_closed() {
    SECTION("PanelRender: Closed Window");
    fm::Scene scene;
    fm::PhysicsWorld world;
    fm::EditorSession session;
    session.init(scene, world);

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    imgui.windows["ClosedHier"].open = false;

    bool drawn = session.renderHierarchyPanel(imgui, "ClosedHier");
    CHECK(!drawn, "renderHierarchyPanel returns false when window closed");

    imgui.windows["ClosedScene"].open = false;
    drawn = session.renderScenePanel(imgui, "ClosedScene");
    CHECK(!drawn, "renderScenePanel returns false when window closed");

    imgui.windows["ClosedAsset"].open = false;
    drawn = session.renderAssetPanel(imgui, "ClosedAsset");
    CHECK(!drawn, "renderAssetPanel returns false when window closed");

    imgui.endFrame();
}

static void test_panel_no_scene() {
    SECTION("PanelRender: No Scene");
    fm::EditorSession session;
    // Not initialized — no scene.

    fm::ImGuiContext imgui;
    imgui.beginFrame(0.016f);
    setupWindow(imgui, "Hierarchy");

    bool drawn = session.renderHierarchyPanel(imgui);
    CHECK(!drawn, "renderHierarchyPanel returns false without scene");

    drawn = session.renderScenePanel(imgui);
    CHECK(!drawn, "renderScenePanel returns false without scene");

    drawn = session.renderAssetPanel(imgui);
    CHECK(!drawn, "renderAssetPanel returns false without registry");

    imgui.endFrame();
}

int main() {
    std::printf("=== Editor Panel Rendering Step 22 ===\n");

    test_hierarchy_panel();
    test_hierarchy_panel_empty();
    test_scene_panel();
    test_asset_panel();
    test_asset_panel_empty();
    test_panel_closed();
    test_panel_no_scene();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
