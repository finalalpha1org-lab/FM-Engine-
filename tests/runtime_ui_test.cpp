// ============================================================================
// FM Engine — Runtime UI System Test (Step 27e)
// ----------------------------------------------------------------------------
// Tests the runtime UI framework: UIElement, UIBuilder, UIRoot — element
// creation, hierarchy, hit-testing, hover/press state, rendering, and
// frame state management.
// ============================================================================

#include "rendering/RuntimeUI.h"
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

// ---- UIElement ----

static void test_element_defaults() {
    SECTION("UIElement: Defaults");
    fm::UIElement el;
    CHECK(el.type == fm::UIElementType::Text, "Default type is Text");
    CHECK(el.visible, "Default visible = true");
    CHECK(el.enabled, "Default enabled = true");
    CHECK(!el.hovered, "Default hovered = false");
    CHECK(!el.focused, "Default focused = false");
    CHECK(!el.pressed, "Default pressed = false");
    CHECK(el.colorR == 255 && el.colorG == 255 && el.colorB == 255,
          "Default color is white");
    CHECK(el.size.x == 100.0f && el.size.y == 30.0f, "Default size 100x30");
}

static void test_element_helpers() {
    SECTION("UIElement: Helpers");
    fm::UIElement el;
    el.setText("Hello");
    CHECK(el.text == "Hello", "setText works");

    el.setSize(200, 40);
    CHECK(el.size.x == 200.0f && el.size.y == 40.0f, "setSize works");

    el.setPosition(10, 20);
    CHECK(el.position.x == 10.0f && el.position.y == 20.0f, "setPosition works");

    el.setColor(255, 0, 0);
    CHECK(el.colorR == 255 && el.colorG == 0 && el.colorB == 0, "setColor works");

    el.setBg(50, 60, 70);
    CHECK(el.bgR == 50 && el.bgG == 60 && el.bgB == 70, "setBg works");
}

static void test_element_hit_test() {
    SECTION("UIElement: Hit Test");
    fm::UIElement el;
    el.setPosition(100, 200);
    el.setSize(100, 50);

    CHECK(el.hitTest(150, 220), "Point inside bounds hits");
    CHECK(el.hitTest(100, 200), "Top-left corner hits");
    CHECK(!el.hitTest(99, 220), "Point left of bounds misses");
    CHECK(!el.hitTest(200, 220), "Point at right edge misses");
    CHECK(!el.hitTest(150, 199), "Point above bounds misses");
    CHECK(!el.hitTest(150, 250), "Point below bounds misses");
}

static void test_element_children() {
    SECTION("UIElement: Children");
    fm::UIElement parent;
    auto child1 = std::make_unique<fm::UIElement>();
    child1->id = "child1";
    auto child2 = std::make_unique<fm::UIElement>();
    child2->id = "child2";

    parent.addChild(std::move(child1));
    parent.addChild(std::move(child2));

    CHECK(parent.children.size() == 2, "Parent has 2 children");
    CHECK(parent.countDescendants() == 2, "2 descendants");

    // findById.
    fm::UIElement* found = parent.findById("child1");
    CHECK(found != nullptr, "findById finds child1");
    found = parent.findById("child2");
    CHECK(found != nullptr, "findById finds child2");
    found = parent.findById("nonexistent");
    CHECK(found == nullptr, "findById nonexistent returns nullptr");
}

static void test_element_hidden() {
    SECTION("UIElement: Hidden");
    fm::UIElement el;
    el.visible = false;
    CHECK(!el.isEffectivelyVisible(), "Hidden element not effectively visible");

    el.visible = true;
    CHECK(el.isEffectivelyVisible(), "Visible element is effectively visible");
}

// ---- UIBuilder ----

static void test_builder_text() {
    SECTION("UIBuilder: Text");
    auto el = fm::UIBuilder::makeText("Hello World", 10, 20);
    CHECK(el->type == fm::UIElementType::Text, "Text element type");
    CHECK(el->text == "Hello World", "Text content");
    CHECK(el->position.x == 10.0f, "Text position X");
    CHECK(el->size.x == 200.0f, "Text default size");
}

static void test_builder_button() {
    SECTION("UIBuilder: Button");
    auto el = fm::UIBuilder::makeButton("Click Me", 0, 0, 150, 40);
    CHECK(el->type == fm::UIElementType::Button, "Button element type");
    CHECK(el->text == "Click Me", "Button label");
    CHECK(el->size.x == 150.0f, "Button width");
    CHECK(el->size.y == 40.0f, "Button height");
}

static void test_builder_panel() {
    SECTION("UIBuilder: Panel");
    auto el = fm::UIBuilder::makePanel(0, 0, 500, 400);
    CHECK(el->type == fm::UIElementType::Panel, "Panel element type");
    CHECK(el->size.x == 500.0f, "Panel width");
    CHECK(el->size.y == 400.0f, "Panel height");
    CHECK(el->bgA > 0, "Panel has opaque background");
}

static void test_builder_slider() {
    SECTION("UIBuilder: Slider");
    auto el = fm::UIBuilder::makeSlider("Volume", 0, 0, 200, 24, 0, 100, 50);
    CHECK(el->type == fm::UIElementType::Slider, "Slider element type");
    CHECK(el->sliderMin == 0.0f, "Slider min = 0");
    CHECK(el->sliderMax == 100.0f, "Slider max = 100");
    CHECK(el->sliderValue == 50.0f, "Slider value = 50");
}

static void test_builder_checkbox() {
    SECTION("UIBuilder: Checkbox");
    auto el = fm::UIBuilder::makeCheckbox("Enabled");
    CHECK(el->type == fm::UIElementType::Checkbox, "Checkbox element type");
    CHECK(el->text == "Enabled", "Checkbox label");
}

static void test_builder_image() {
    SECTION("UIBuilder: Image");
    auto el = fm::UIBuilder::makeImage("texture01", 0, 0, 128, 128);
    CHECK(el->type == fm::UIElementType::Image, "Image element type");
    CHECK(el->imageTexture == "texture01", "Image texture name");
    CHECK(el->size.x == 128.0f, "Image width");
}

// ---- UIRoot ----

static void test_root_add() {
    SECTION("UIRoot: Add Element");
    fm::UIRoot root;
    auto el = fm::UIBuilder::makeText("Test");
    el->id = "test1";
    fm::UIElement* ptr = root.add(std::move(el));

    CHECK(ptr != nullptr, "add returns non-null");
    CHECK(root.count() == 1, "Count = 1 after add");
    CHECK(root.totalElementCount() == 1, "Total elements = 1");
}

static void test_root_find() {
    SECTION("UIRoot: Find");
    fm::UIRoot root;
    auto panel = fm::UIBuilder::makePanel(0, 0, 400, 300);
    panel->id = "mainPanel";
    auto button = fm::UIBuilder::makeButton("OK");
    button->id = "okButton";
    panel->addChild(std::move(button));
    root.add(std::move(panel));

    fm::UIElement* found = root.find("okButton");
    CHECK(found != nullptr, "find finds nested element");
    found = root.find("mainPanel");
    CHECK(found != nullptr, "find finds top-level element");
    found = root.find("nonexistent");
    CHECK(found == nullptr, "find nonexistent returns nullptr");
}

static void test_root_hit_click() {
    SECTION("UIRoot: Hit Click");
    fm::UIRoot root;
    auto button = fm::UIBuilder::makeButton("Click", 100, 100, 100, 50);
    button->id = "btn1";
    root.add(std::move(button));

    // Click inside the button.
    fm::UIElement* hit = root.handleClick(150, 120);
    CHECK(hit != nullptr, "Click inside button hits");
    CHECK(hit == root.find("btn1"), "Hit element is the button");
    CHECK(hit->pressed, "Button pressed state set");

    // Click outside.
    hit = root.handleClick(50, 50);
    CHECK(hit == nullptr, "Click outside returns nullptr");

    root.clearFrameState();
    CHECK(!root.find("btn1")->pressed, "Pressed cleared after clearFrameState");
}

static void test_root_hit_hover() {
    SECTION("UIRoot: Hit Hover");
    fm::UIRoot root;
    auto button = fm::UIBuilder::makeButton("Hover", 100, 100, 100, 50);
    button->id = "btn1";
    root.add(std::move(button));

    // Move over the button.
    root.handleMove(150, 120);
    CHECK(root.hovered() != nullptr, "Hover element set");
    CHECK(root.hovered() == root.find("btn1"), "Hover is the button");
    CHECK(root.find("btn1")->hovered, "Button hovered state set");

    // Move away.
    root.handleMove(50, 50);
    CHECK(root.hovered() == nullptr, "Hover cleared when moving away");
    CHECK(!root.find("btn1")->hovered, "Button hovered state cleared");
}

static void test_root_nested_hit() {
    SECTION("UIRoot: Nested Hit");
    fm::UIRoot root;
    auto panel = fm::UIBuilder::makePanel(0, 0, 500, 400);
    panel->id = "panel";
    auto button = fm::UIBuilder::makeButton("Nested", 50, 50, 100, 30);
    button->id = "nestedBtn";
    panel->addChild(std::move(button));
    root.add(std::move(panel));

    // Click the nested button (coordinates are in root space).
    fm::UIElement* hit = root.handleClick(70, 70);
    CHECK(hit != nullptr, "Click on nested button hits");
    CHECK(hit->id == "nestedBtn", "Hit is the nested button");
}

static void test_root_render_text() {
    SECTION("UIRoot: Render Text");
    fm::UIRoot root;
    auto text = fm::UIBuilder::makeText("Hello", 10, 10);
    root.add(std::move(text));

    fm::ImGuiContext ctx;
    ctx.beginFrame(0.016f);
    std::size_t count = root.render(ctx);
    CHECK(count > 0, "Render produces draw commands");

    bool hasText = false;
    for (const auto& cmd : ctx.drawCommands) {
        if (cmd.type == fm::DrawType::Text && cmd.text == "Hello") {
            hasText = true;
            break;
        }
    }
    CHECK(hasText, "Render draws text content");
    ctx.endFrame();
}

static void test_root_render_button() {
    SECTION("UIRoot: Render Button");
    fm::UIRoot root;
    auto button = fm::UIBuilder::makeButton("Press", 10, 10, 120, 30);
    root.add(std::move(button));

    fm::ImGuiContext ctx;
    ctx.beginFrame(0.016f);
    std::size_t count = root.render(ctx);
    CHECK(count >= 2, "Button render produces >= 2 commands (bg + text)");

    bool hasText = false;
    for (const auto& cmd : ctx.drawCommands) {
        if (cmd.type == fm::DrawType::Text && cmd.text == "Press") {
            hasText = true;
            break;
        }
    }
    CHECK(hasText, "Button render draws label");
    ctx.endFrame();
}

static void test_root_render_panel_children() {
    SECTION("UIRoot: Render Panel with Children");
    fm::UIRoot root;
    auto panel = fm::UIBuilder::makePanel(0, 0, 400, 300);
    auto text = fm::UIBuilder::makeText("Panel Content", 10, 10);
    panel->addChild(std::move(text));
    auto button = fm::UIBuilder::makeButton("OK", 10, 50, 80, 25);
    panel->addChild(std::move(button));
    root.add(std::move(panel));

    fm::ImGuiContext ctx;
    ctx.beginFrame(0.016f);
    std::size_t count = root.render(ctx);
    CHECK(count > 0, "Panel render produces commands");

    bool hasPanelText = false, hasButtonText = false;
    for (const auto& cmd : ctx.drawCommands) {
        if (cmd.type == fm::DrawType::Text) {
            if (cmd.text == "Panel Content") hasPanelText = true;
            if (cmd.text == "OK") hasButtonText = true;
        }
    }
    CHECK(hasPanelText, "Panel renders child text");
    CHECK(hasButtonText, "Panel renders child button label");
    ctx.endFrame();
}

static void test_root_render_hidden() {
    SECTION("UIRoot: Render Hidden");
    fm::UIRoot root;
    auto text = fm::UIBuilder::makeText("Visible");
    root.add(std::move(text));
    auto hidden = fm::UIBuilder::makeText("Hidden");
    hidden->visible = false;
    root.add(std::move(hidden));

    fm::ImGuiContext ctx;
    ctx.beginFrame(0.016f);
    root.render(ctx);

    bool hasVisible = false, hasHidden = false;
    for (const auto& cmd : ctx.drawCommands) {
        if (cmd.type == fm::DrawType::Text) {
            if (cmd.text == "Visible") hasVisible = true;
            if (cmd.text == "Hidden") hasHidden = true;
        }
    }
    CHECK(hasVisible, "Visible element rendered");
    CHECK(!hasHidden, "Hidden element not rendered");
    ctx.endFrame();
}

static void test_root_clear() {
    SECTION("UIRoot: Clear");
    fm::UIRoot root;
    root.add(fm::UIBuilder::makeText("A"));
    root.add(fm::UIBuilder::makeText("B"));
    CHECK(root.count() == 2, "Count = 2 before clear");

    root.clear();
    CHECK(root.count() == 0, "Count = 0 after clear");
    CHECK(root.totalElementCount() == 0, "Total elements = 0 after clear");
}

static void test_root_slider_render() {
    SECTION("UIRoot: Slider Render");
    fm::UIRoot root;
    auto slider = fm::UIBuilder::makeSlider("Volume", 0, 0, 200, 24, 0, 100, 50);
    root.add(std::move(slider));

    fm::ImGuiContext ctx;
    ctx.beginFrame(0.016f);
    std::size_t count = root.render(ctx);
    CHECK(count >= 3, "Slider render produces >= 3 commands");

    bool hasLabel = false;
    for (const auto& cmd : ctx.drawCommands) {
        if (cmd.type == fm::DrawType::Text && cmd.text == "Volume") {
            hasLabel = true;
            break;
        }
    }
    CHECK(hasLabel, "Slider renders label");
    ctx.endFrame();
}

static void test_root_checkbox_render() {
    SECTION("UIRoot: Checkbox Render");
    fm::UIRoot root;
    auto cb = fm::UIBuilder::makeCheckbox("Toggle");
    cb->pressed = true;
    root.add(std::move(cb));

    fm::ImGuiContext ctx;
    ctx.beginFrame(0.016f);
    std::size_t count = root.render(ctx);
    CHECK(count > 0, "Checkbox render produces commands");

    bool hasLabel = false;
    for (const auto& cmd : ctx.drawCommands) {
        if (cmd.type == fm::DrawType::Text && cmd.text == "Toggle") {
            hasLabel = true;
            break;
        }
    }
    CHECK(hasLabel, "Checkbox renders label");
    ctx.endFrame();
}

static void test_root_multiple_elements() {
    SECTION("UIRoot: Multiple Elements");
    fm::UIRoot root;
    for (int i = 0; i < 10; ++i) {
        root.add(fm::UIBuilder::makeButton("B" + std::to_string(i),
            0, i * 40.0f, 100, 30));
    }
    CHECK(root.count() == 10, "10 elements added");
    CHECK(root.totalElementCount() == 10, "Total = 10");

    fm::ImGuiContext ctx;
    ctx.beginFrame(0.016f);
    std::size_t count = root.render(ctx);
    CHECK(count > 10, "Multiple elements produce > 10 commands");
    ctx.endFrame();
}

int main() {
    std::printf("=== Runtime UI System Step 27e ===\n");

    test_element_defaults();
    test_element_helpers();
    test_element_hit_test();
    test_element_children();
    test_element_hidden();
    test_builder_text();
    test_builder_button();
    test_builder_panel();
    test_builder_slider();
    test_builder_checkbox();
    test_builder_image();
    test_root_add();
    test_root_find();
    test_root_hit_click();
    test_root_hit_hover();
    test_root_nested_hit();
    test_root_render_text();
    test_root_render_button();
    test_root_render_panel_children();
    test_root_render_hidden();
    test_root_clear();
    test_root_slider_render();
    test_root_checkbox_render();
    test_root_multiple_elements();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
