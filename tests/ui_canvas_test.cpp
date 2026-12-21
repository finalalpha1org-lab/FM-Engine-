// ============================================================================
// FM Engine — UI Canvas / Widget System Tests (Step 31oo)
// ----------------------------------------------------------------------------
// Tests for UIAnchor, UITransform, UIWidget, UICanvas, and UICanvasManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "ui/UICanvas.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

using namespace fm;

// ============================================================================
// Test: Anchor offsets
// ============================================================================
static void test_anchor_offsets() {
    Vec2 size(100, 50);

    CHECK_NEAR(anchorToOffset(UIAnchor::TopLeft, size).x, 0.0f, 0.001f);
    CHECK_NEAR(anchorToOffset(UIAnchor::TopLeft, size).y, 0.0f, 0.001f);

    CHECK_NEAR(anchorToOffset(UIAnchor::TopRight, size).x, 100.0f, 0.001f);
    CHECK_NEAR(anchorToOffset(UIAnchor::TopRight, size).y, 0.0f, 0.001f);

    CHECK_NEAR(anchorToOffset(UIAnchor::BottomRight, size).x, 100.0f, 0.001f);
    CHECK_NEAR(anchorToOffset(UIAnchor::BottomRight, size).y, 50.0f, 0.001f);

    CHECK_NEAR(anchorToOffset(UIAnchor::Center, size).x, 50.0f, 0.001f);
    CHECK_NEAR(anchorToOffset(UIAnchor::Center, size).y, 25.0f, 0.001f);

    CHECK_NEAR(anchorToOffset(UIAnchor::CenterLeft, size).x, 0.0f, 0.001f);
    CHECK_NEAR(anchorToOffset(UIAnchor::CenterLeft, size).y, 25.0f, 0.001f);

    CHECK_NEAR(anchorToOffset(UIAnchor::CenterRight, size).x, 100.0f, 0.001f);
    CHECK_NEAR(anchorToOffset(UIAnchor::CenterRight, size).y, 25.0f, 0.001f);
}

// ============================================================================
// Test: UITransform computeWorldPosition
// ============================================================================
static void test_transform_world_pos() {
    UITransform t;
    t.position = Vec2(10, 20);
    t.useAnchor = false;

    // No parent — position is local.
    Vec2 w = t.computeWorldPosition(Vec2(0, 0), false);
    CHECK_NEAR(w.x, 10.0f, 0.001f);
    CHECK_NEAR(w.y, 20.0f, 0.001f);

    // With anchor (center) — offset by half parent size.
    t.useAnchor = true;
    t.anchor = UIAnchor::Center;
    Vec2 w2 = t.computeWorldPosition(Vec2(100, 50), true);
    CHECK_NEAR(w2.x, 60.0f, 0.001f);
    CHECK_NEAR(w2.y, 45.0f, 0.001f);
}

// ============================================================================
// Test: UITransform world bounds
// ============================================================================
static void test_transform_bounds() {
    UITransform t;
    t.size = Vec2(100, 50);
    t.scale = Vec2(1, 1);

    Vec2 center = Vec2(50, 25);
    AABB b = t.getWorldBounds(center);
    CHECK_NEAR(b.min.x, 0.0f, 0.001f);
    CHECK_NEAR(b.max.x, 100.0f, 0.001f);
    CHECK_NEAR(b.min.y, 0.0f, 0.001f);
    CHECK_NEAR(b.max.y, 50.0f, 0.001f);
}

// ============================================================================
// Test: UIWidget basic
// ============================================================================
static void test_widget_basic() {
    UIWidget w("button1");
    CHECK(w.id > 0);
    CHECK(w.name == "button1");
    CHECK(w.visible);
    CHECK(w.enabled);
    CHECK_NEAR(w.transform.position.x, 0.0f, 0.001f);
    CHECK(w.zOrder == 0);
    CHECK(w.childCount() == 0);
}

// ============================================================================
// Test: Widget containsPoint
// ============================================================================
static void test_widget_contains() {
    UIWidget w("btn");
    w.transform.position = Vec2(100, 100);
    w.transform.size = Vec2(50, 30);

    CHECK(w.containsPoint(Vec2(110, 110)));
    CHECK(w.containsPoint(Vec2(110, 110)));
    CHECK(!w.containsPoint(Vec2(50, 110)));
    CHECK(!w.containsPoint(Vec2(110, 50)));
}

// ============================================================================
// Test: Widget hierarchy
// ============================================================================
static void test_widget_hierarchy() {
    UIWidget parent("parent");
    parent.transform.position = Vec2(100, 100);

    auto child1 = std::make_unique<UIWidget>("child1");
    std::uint32_t c1id = child1->id;
    child1->transform.position = Vec2(10, 10);
    parent.addChild(std::move(child1));

    auto child2 = std::make_unique<UIWidget>("child2");
    std::uint32_t c2id = child2->id;
    child2->transform.position = Vec2(20, 20);
    parent.addChild(std::move(child2));

    CHECK(parent.childCount() == 2);
    CHECK(parent.getChild(c1id) != nullptr);
    CHECK(parent.getChild(c2id) != nullptr);

    // Find in subtree.
    CHECK(parent.findWidget(parent.id) == &parent);
    CHECK(parent.findWidget(c1id) != nullptr);
    CHECK(parent.findWidget(99999) == nullptr);

    // Remove child.
    CHECK(parent.removeChild(c1id));
    CHECK(parent.childCount() == 1);
}

// ============================================================================
// Test: Widget world position with parent
// ============================================================================
static void test_widget_world_pos() {
    UIWidget parent("parent");
    parent.transform.position = Vec2(100, 200);
    parent.transform.size = Vec2(200, 200);

    UIWidget child("child");
    child.transform.position = Vec2(50, 50);
    child.transform.size = Vec2(10, 10);
    parent.addChild(std::make_unique<UIWidget>("placeholder"));
    // Re-add child properly.
    parent.children.clear();
    parent.addChild(std::make_unique<UIWidget>("child2"));
    // Actually let's just test the child's world position.
    // The child's world position is parent's position + child's local position.
    Vec2 wp = child.getWorldPosition();
    // Without anchor, child world pos = parent world pos + child local pos
    // But child has no parent set here. Let's set it.
    child.parent = &parent;
    wp = child.getWorldPosition();
    CHECK_NEAR(wp.x, 150.0f, 0.001f);
    CHECK_NEAR(wp.y, 250.0f, 0.001f);
}

// ============================================================================
// Test: Widget collectAll
// ============================================================================
static void test_widget_collect_all() {
    UIWidget root("root");
    auto c1 = std::make_unique<UIWidget>("c1");
    auto c2 = std::make_unique<UIWidget>("c2");
    root.addChild(std::move(c1));
    root.addChild(std::move(c2));

    std::vector<UIWidget*> all;
    root.collectAll(all);
    CHECK(all.size() == 3);
    CHECK(all[0] == &root);
}

// ============================================================================
// Test: Canvas add/remove widget
// ============================================================================
static void test_canvas_widgets() {
    UICanvas canvas("test");
    CHECK(canvas.widgetCount() == 0);

    auto w1 = std::make_unique<UIWidget>("w1");
    UIWidget* p1 = canvas.addWidget(std::move(w1));
    CHECK(canvas.widgetCount() == 1);
    CHECK(p1 != nullptr);

    auto w2 = std::make_unique<UIWidget>("w2");
    UIWidget* p2 = canvas.addWidget(std::move(w2));
    CHECK(canvas.widgetCount() == 2);

    std::uint32_t p1id = p1->id;
    std::uint32_t p2id = p2->id;
    CHECK(canvas.removeWidget(p1id));
    CHECK(canvas.widgetCount() == 1);
    CHECK(canvas.findWidget(p1id) == nullptr);
    CHECK(canvas.findWidget(p2id) != nullptr);
}

// ============================================================================
// Test: Canvas z-order sorting
// ============================================================================
static void test_canvas_zorder() {
    UICanvas canvas("zorder");

    auto w1 = std::make_unique<UIWidget>("low");
    w1->zOrder = 0;
    canvas.addWidget(std::move(w1));

    auto w2 = std::make_unique<UIWidget>("high");
    w2->zOrder = 10;
    canvas.addWidget(std::move(w2));

    auto w3 = std::make_unique<UIWidget>("mid");
    w3->zOrder = 5;
    canvas.addWidget(std::move(w3));

    auto all = canvas.getAllWidgets();
    CHECK(all.size() == 3);
    CHECK(all[0]->name == "low");
    CHECK(all[1]->name == "mid");
    CHECK(all[2]->name == "high");
}

// ============================================================================
// Test: Canvas hover
// ============================================================================
static void test_canvas_hover() {
    UICanvas canvas("hover");

    auto w1 = std::make_unique<UIWidget>("btn1");
    w1->transform.position = Vec2(0, 0);
    w1->transform.size = Vec2(100, 50);
    bool hovered1 = false;
    w1->onHover = [&](UIWidget&) { hovered1 = true; };
    w1->onLeave = [&](UIWidget&) { hovered1 = false; };
    UIWidget* p1 = canvas.addWidget(std::move(w1));

    // Hover over the widget.
    canvas.handleMouseMove(Vec2(50, 25));
    CHECK(canvas.hoveredWidget == p1);
    CHECK(hovered1);

    // Move away.
    canvas.handleMouseMove(Vec2(200, 200));
    CHECK(canvas.hoveredWidget == nullptr);
    CHECK(!hovered1);
}

// ============================================================================
// Test: Canvas click
// ============================================================================
static void test_canvas_click() {
    UICanvas canvas("click");

    auto w1 = std::make_unique<UIWidget>("btn");
    w1->transform.position = Vec2(0, 0);
    w1->transform.size = Vec2(100, 50);
    int clickCount = 0;
    w1->onClick = [&](UIWidget&) { ++clickCount; };
    UIWidget* p1 = canvas.addWidget(std::move(w1));

    // Click on widget.
    CHECK(canvas.handleMouseClick(Vec2(50, 25)));
    CHECK(clickCount == 1);

    // Click outside.
    CHECK(!canvas.handleMouseClick(Vec2(200, 200)));
    CHECK(clickCount == 1);
}

// ============================================================================
// Test: Canvas click z-order (top-most wins)
// ============================================================================
static void test_canvas_click_zorder() {
    UICanvas canvas("clickz");

    auto w1 = std::make_unique<UIWidget>("bottom");
    w1->zOrder = 0;
    w1->transform.position = Vec2(0, 0);
    w1->transform.size = Vec2(100, 50);
    int bottomClicks = 0;
    w1->onClick = [&](UIWidget&) { ++bottomClicks; };
    canvas.addWidget(std::move(w1));

    auto w2 = std::make_unique<UIWidget>("top");
    w2->zOrder = 10;
    w2->transform.position = Vec2(0, 0);
    w2->transform.size = Vec2(100, 50);
    int topClicks = 0;
    w2->onClick = [&](UIWidget&) { ++topClicks; };
    canvas.addWidget(std::move(w2));

    // Click — should hit top-most (zOrder 10).
    canvas.handleMouseClick(Vec2(50, 25));
    CHECK(topClicks == 1);
    CHECK(bottomClicks == 0);
}

// ============================================================================
// Test: Canvas disabled widget not clickable
// ============================================================================
static void test_canvas_disabled() {
    UICanvas canvas("disabled");

    auto w1 = std::make_unique<UIWidget>("btn");
    w1->transform.position = Vec2(0, 0);
    w1->transform.size = Vec2(100, 50);
    int clicks = 0;
    w1->onClick = [&](UIWidget&) { ++clicks; };
    UIWidget* p1 = canvas.addWidget(std::move(w1));

    p1->enabled = false;
    CHECK(!canvas.handleMouseClick(Vec2(50, 25)));
    CHECK(clicks == 0);

    p1->enabled = true;
    CHECK(canvas.handleMouseClick(Vec2(50, 25)));
    CHECK(clicks == 1);
}

// ============================================================================
// Test: Canvas invisible widget not clickable
// ============================================================================
static void test_canvas_invisible() {
    UICanvas canvas("invis");

    auto w1 = std::make_unique<UIWidget>("btn");
    w1->transform.position = Vec2(0, 0);
    w1->transform.size = Vec2(100, 50);
    int clicks = 0;
    w1->onClick = [&](UIWidget&) { ++clicks; };
    UIWidget* p1 = canvas.addWidget(std::move(w1));

    p1->visible = false;
    CHECK(!canvas.handleMouseClick(Vec2(50, 25)));
    CHECK(clicks == 0);
}

// ============================================================================
// Test: Canvas tab focus
// ============================================================================
static void test_canvas_tab_focus() {
    UICanvas canvas("focus");

    auto w1 = std::make_unique<UIWidget>("a");
    w1->transform.position = Vec2(0, 0);
    w1->transform.size = Vec2(100, 50);
    UIWidget* p1 = canvas.addWidget(std::move(w1));

    auto w2 = std::make_unique<UIWidget>("b");
    w2->transform.position = Vec2(0, 100);
    w2->transform.size = Vec2(100, 50);
    UIWidget* p2 = canvas.addWidget(std::move(w2));

    // First tab — should focus first widget.
    canvas.handleTabFocus();
    CHECK(canvas.focusedWidget == p1);

    // Second tab — should focus second widget.
    canvas.handleTabFocus();
    CHECK(canvas.focusedWidget == p2);

    // Third tab — should wrap to first.
    canvas.handleTabFocus();
    CHECK(canvas.focusedWidget == p1);
}

// ============================================================================
// Test: Canvas stats
// ============================================================================
static void test_canvas_stats() {
    UICanvas canvas("stats");
    canvas.addWidget(std::make_unique<UIWidget>("w1"));
    canvas.addWidget(std::make_unique<UIWidget>("w2"));

    std::string s = canvas.stats();
    CHECK(s.find("UI Canvas Stats") != std::string::npos);
    CHECK(s.find("Widgets:  2") != std::string::npos);
}

// ============================================================================
// Test: Canvas clear
// ============================================================================
static void test_canvas_clear() {
    UICanvas canvas("clear");
    canvas.addWidget(std::make_unique<UIWidget>("w1"));
    canvas.addWidget(std::make_unique<UIWidget>("w2"));
    CHECK(canvas.widgetCount() == 2);
    canvas.clear();
    CHECK(canvas.widgetCount() == 0);
    CHECK(canvas.hoveredWidget == nullptr);
    CHECK(canvas.focusedWidget == nullptr);
}

// ============================================================================
// Test: Manager add/remove canvas
// ============================================================================
static void test_manager_canvases() {
    UICanvasManager mgr;
    CHECK(mgr.canvasCount() == 0);

    std::uint32_t id = mgr.addCanvas(UICanvas("hud"));
    CHECK(id > 0);
    CHECK(mgr.canvasCount() == 1);
    CHECK(mgr.getCanvas(id) != nullptr);
    CHECK(mgr.getCanvas(id)->name == "hud");

    CHECK(mgr.removeCanvas(id));
    CHECK(mgr.canvasCount() == 0);
    CHECK(mgr.getCanvas(id) == nullptr);
}

// ============================================================================
// Test: Manager modal stack
// ============================================================================
static void test_manager_modal() {
    UICanvasManager mgr;
    std::uint32_t c1 = mgr.addCanvas(UICanvas("hud"));
    std::uint32_t c2 = mgr.addCanvas(UICanvas("menu"));

    CHECK(!mgr.isModal(c1));
    mgr.pushModal(c1);
    CHECK(mgr.isModal(c1));
    CHECK(mgr.topModal() == c1);

    mgr.pushModal(c2);
    CHECK(mgr.isModal(c2));
    CHECK(mgr.topModal() == c2);

    CHECK(mgr.popModal());
    CHECK(mgr.topModal() == c1);
    CHECK(!mgr.isModal(c2));

    CHECK(mgr.popModal());
    CHECK(mgr.topModal() == 0);
    CHECK(!mgr.isModal(c1));

    CHECK(!mgr.popModal()); // empty stack
}

// ============================================================================
// Test: Manager input forwarding with modal
// ============================================================================
static void test_manager_modal_input() {
    UICanvasManager mgr;
    std::uint32_t c1 = mgr.addCanvas(UICanvas("hud"));
    std::uint32_t c2 = mgr.addCanvas(UICanvas("menu"));

    // Add clickable widgets to both.
    auto w1 = std::make_unique<UIWidget>("hud_btn");
    w1->transform.position = Vec2(0, 0);
    w1->transform.size = Vec2(100, 50);
    int hudClicks = 0;
    w1->onClick = [&](UIWidget&) { ++hudClicks; };
    mgr.getCanvas(c1)->addWidget(std::move(w1));

    auto w2 = std::make_unique<UIWidget>("menu_btn");
    w2->transform.position = Vec2(0, 0);
    w2->transform.size = Vec2(100, 50);
    int menuClicks = 0;
    w2->onClick = [&](UIWidget&) { ++menuClicks; };
    mgr.getCanvas(c2)->addWidget(std::move(w2));

    // Without modal — both canvases receive input.
    mgr.handleMouseClick(Vec2(50, 25));
    CHECK(hudClicks == 1);
    CHECK(menuClicks == 1);

    // With modal — only modal canvas receives input.
    mgr.pushModal(c2);
    hudClicks = 0;
    menuClicks = 0;
    mgr.handleMouseClick(Vec2(50, 25));
    CHECK(hudClicks == 0);
    CHECK(menuClicks == 1);

    mgr.popModal();
}

// ============================================================================
// Test: Manager stats
// ============================================================================
static void test_manager_stats() {
    UICanvasManager mgr;
    std::uint32_t c1 = mgr.addCanvas(UICanvas("hud"));
    std::uint32_t c2 = mgr.addCanvas(UICanvas("menu"));
    mgr.getCanvas(c1)->addWidget(std::make_unique<UIWidget>("w1"));
    mgr.getCanvas(c2)->addWidget(std::make_unique<UIWidget>("w2"));
    mgr.getCanvas(c2)->addWidget(std::make_unique<UIWidget>("w3"));

    std::string s = mgr.stats();
    CHECK(s.find("UI Canvas Manager Stats") != std::string::npos);
    CHECK(s.find("Canvases: 2") != std::string::npos);
    CHECK(s.find("Widgets:  3") != std::string::npos);
}

// ============================================================================
// Test: Manager reset
// ============================================================================
static void test_manager_reset() {
    UICanvasManager mgr;
    mgr.addCanvas(UICanvas("hud"));
    mgr.addCanvas(UICanvas("menu"));
    mgr.pushModal(mgr.canvasIds()[0]);
    CHECK(mgr.canvasCount() == 2);

    mgr.reset();
    CHECK(mgr.canvasCount() == 0);
    CHECK(mgr.topModal() == 0);
}

// ============================================================================
// Test: Full pipeline — HUD with panels and buttons
// ============================================================================
static void test_full_pipeline() {
    UICanvasManager mgr;
    std::uint32_t hudId = mgr.addCanvas(UICanvas("hud"));
    UICanvas* hud = mgr.getCanvas(hudId);

    // Create a panel.
    auto panel = std::make_unique<UIWidget>("health_panel");
    panel->transform.position = Vec2(10, 10);
    panel->transform.size = Vec2(200, 100);
    panel->zOrder = 0;
    UIWidget* panelPtr = hud->addWidget(std::move(panel));

    // Create health bar inside panel.
    auto healthBar = std::make_unique<UIWidget>("health_bar");
    healthBar->transform.position = Vec2(10, 10);
    healthBar->transform.size = Vec2(180, 30);
    healthBar->zOrder = 1;
    panelPtr->addChild(std::move(healthBar));

    // Create a button inside panel.
    auto btn = std::make_unique<UIWidget>("pause_btn");
    btn->transform.position = Vec2(10, 50);
    btn->transform.size = Vec2(80, 30);
    btn->zOrder = 2;
    int btnClicks = 0;
    btn->onClick = [&](UIWidget&) { ++btnClicks; };
    panelPtr->addChild(std::move(btn));

    CHECK(hud->widgetCount() == 3);

    // Hover over button (inside panel).
    hud->handleMouseMove(Vec2(20, 65)); // panel(10,10) + btn(10,50) = (20, 60)
    CHECK(hud->hoveredWidget != nullptr);

    // Click button.
    hud->handleMouseClick(Vec2(20, 65));
    CHECK(btnClicks == 1);

    // Open a modal menu.
    std::uint32_t menuId = mgr.addCanvas(UICanvas("pause_menu"));
    UICanvas* menu = mgr.getCanvas(menuId);

    auto resumeBtn = std::make_unique<UIWidget>("resume");
    resumeBtn->transform.position = Vec2(100, 100);
    resumeBtn->transform.size = Vec2(100, 50);
    int resumeClicks = 0;
    resumeBtn->onClick = [&](UIWidget&) { ++resumeClicks; };
    menu->addWidget(std::move(resumeBtn));

    mgr.pushModal(menuId);

    // Click should go to menu, not HUD.
    btnClicks = 0;
    mgr.handleMouseClick(Vec2(100, 100));
    CHECK(btnClicks == 0);
    CHECK(resumeClicks == 1);

    // Close modal.
    mgr.popModal();

    // Now HUD receives input again.
    mgr.handleMouseClick(Vec2(20, 65));
    CHECK(btnClicks == 1);

    // Stats.
    std::string s = mgr.stats();
    CHECK(s.find("2") != std::string::npos);
}

// ============================================================================
// Test: Thread safety
// ============================================================================
#include <thread>

static void test_thread_safety() {
    UICanvasManager mgr;
    std::uint32_t id = mgr.addCanvas(UICanvas("thread"));
    mgr.getCanvas(id)->addWidget(std::make_unique<UIWidget>("w1"));
    mgr.getCanvas(id)->addWidget(std::make_unique<UIWidget>("w2"));

    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&mgr]() {
            for (int i = 0; i < 50; ++i) {
                mgr.handleMouseMove(Vec2(50, 50));
                mgr.stats();
                mgr.canvasCount();
            }
        });
    }
    for (auto& t : threads) t.join();

    CHECK(mgr.canvasCount() == 1);
}

// ============================================================================
// Main
// ============================================================================
int main() {
    test_anchor_offsets();
    test_transform_world_pos();
    test_transform_bounds();
    test_widget_basic();
    test_widget_contains();
    test_widget_hierarchy();
    test_widget_world_pos();
    test_widget_collect_all();
    test_canvas_widgets();
    test_canvas_zorder();
    test_canvas_hover();
    test_canvas_click();
    test_canvas_click_zorder();
    test_canvas_disabled();
    test_canvas_invisible();
    test_canvas_tab_focus();
    test_canvas_stats();
    test_canvas_clear();
    test_manager_canvases();
    test_manager_modal();
    test_manager_modal_input();
    test_manager_stats();
    test_manager_reset();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
