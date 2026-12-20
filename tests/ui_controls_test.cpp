// ============================================================================
// FM Engine — UI Controls Test (Step 28d)
// ============================================================================

#include "ui/UIControls.h"

#include <iostream>
#include <string>
#include <vector>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (cond) { ++g_pass; }                                         \
        else { ++g_fail; std::cerr << "  FAIL: " << #cond               \
                                   << " (line " << __LINE__ << ")\n"; } \
    } while (0)

// ============================================================================
// UIControl base
// ============================================================================

static void testUIControlBase() {
    std::cout << "\n-- UIControl Base --\n";

    // Create a minimal control subclass
    class TestControl : public fm::UIControl {
    public:
        std::string getType() const override { return "TestControl"; }
    };

    fm::UIControl* ctrl = new TestControl();
    CHECK(ctrl->getType() == "TestControl");
    CHECK(ctrl->visible);
    CHECK(ctrl->enabled);
    CHECK(!ctrl->hovered);
    CHECK(!ctrl->focused);

    // Position and size
    ctrl->setPosition(100.0f, 200.0f);
    CHECK(ctrl->position.x == 100.0f);
    CHECK(ctrl->position.y == 200.0f);

    ctrl->setSize(200.0f, 40.0f);
    CHECK(ctrl->size.x == 200.0f);
    CHECK(ctrl->size.y == 40.0f);

    // Point inside check
    CHECK(ctrl->isPointInside(fm::Vec2(150.0f, 220.0f)));
    CHECK(!ctrl->isPointInside(fm::Vec2(50.0f, 50.0f)));
    CHECK(!ctrl->isPointInside(fm::Vec2(400.0f, 500.0f)));

    // Enable/disable
    ctrl->setEnabled(false);
    CHECK(!ctrl->enabled);
    ctrl->setEnabled(true);
    CHECK(ctrl->enabled);

    // Visible/hidden
    ctrl->setVisible(false);
    CHECK(!ctrl->visible);
    ctrl->setVisible(true);
    CHECK(ctrl->visible);

    // Focus
    bool focusCalled = false;
    ctrl->onFocus = [&](fm::UIControl&) { focusCalled = true; };
    bool blurCalled = false;
    ctrl->onBlur = [&](fm::UIControl&) { blurCalled = true; };

    ctrl->setFocused(true);
    CHECK(ctrl->focused);
    CHECK(focusCalled);

    ctrl->setFocused(false);
    CHECK(!ctrl->focused);
    CHECK(blurCalled);

    // Bounds
    auto bounds = ctrl->getBounds();
    CHECK(bounds.min.x == 100.0f);
    CHECK(bounds.min.y == 200.0f);
    CHECK(bounds.max.x == 300.0f);
    CHECK(bounds.max.y == 240.0f);

    // Hover events
    bool hoverCalled = false;
    bool leaveCalled = false;
    ctrl->onHover = [&](fm::UIControl&) { hoverCalled = true; };
    ctrl->onLeave = [&](fm::UIControl&) { leaveCalled = true; };

    ctrl->handleMouse(fm::Vec2(150.0f, 220.0f), false, false);
    CHECK(ctrl->hovered);
    CHECK(hoverCalled);

    ctrl->handleMouse(fm::Vec2(50.0f, 50.0f), false, false);
    CHECK(!ctrl->hovered);
    CHECK(leaveCalled);

    // Disabled control doesn't hover
    ctrl->setEnabled(false);
    ctrl->handleMouse(fm::Vec2(150.0f, 220.0f), false, false);
    CHECK(!ctrl->hovered);

    delete ctrl;
    std::cout << "  ok: UIControl base\n";
}

// ============================================================================
// UIButton
// ============================================================================

static void testUIButton() {
    std::cout << "\n-- UIButton --\n";

    auto btn = std::make_unique<fm::UIButton>();
    btn->label = "Click Me";
    btn->setPosition(0, 0);
    btn->setSize(100, 30);

    CHECK(btn->getType() == "UIButton");
    CHECK(btn->label == "Click Me");

    bool pressed = false;
    bool released = false;
    btn->onPressed = [&](fm::UIButton&) { pressed = true; };
    btn->onReleased = [&](fm::UIButton&) { released = true; };

    // Click inside
    btn->handleMouse(fm::Vec2(50, 15), false, false);
    CHECK(btn->hovered);

    btn->handleMouse(fm::Vec2(50, 15), true, false);
    CHECK(btn->pressed);
    CHECK(pressed);

    btn->handleMouse(fm::Vec2(50, 15), false, true);
    CHECK(!btn->pressed);
    CHECK(released);

    // Click outside
    btn->handleMouse(fm::Vec2(200, 200), true, false);
    CHECK(!btn->hovered);
    CHECK(!btn->pressed);

    // Disabled button doesn't respond
    btn->setEnabled(false);
    bool pressed2 = false;
    btn->onPressed = [&](fm::UIButton&) { pressed2 = true; };
    btn->handleMouse(fm::Vec2(50, 15), true, false);
    CHECK(!btn->pressed);
    CHECK(!pressed2);
}

// ============================================================================
// UISlider
// ============================================================================

static void testUISlider() {
    std::cout << "\n-- UISlider --\n";

    auto slider = std::make_unique<fm::UISlider>();
    slider->setPosition(0, 0);
    slider->setSize(200, 20);
    slider->minValue = 0.0f;
    slider->maxValue = 100.0f;
    slider->step = 1.0f;
    slider->value = 50.0f;

    CHECK(slider->getType() == "UISlider");
    CHECK(slider->value == 50.0f);
    CHECK(slider->getNormalized() == 0.5f);

    bool changed = false;
    slider->onChanged = [&](fm::UISlider&) { changed = true; };

    // Drag to the right (x=200, max)
    slider->handleMouse(fm::Vec2(100, 10), true, false);
    CHECK(slider->dragging);
    slider->handleMouse(fm::Vec2(200, 10), false, false);
    CHECK(slider->value == 100.0f);
    CHECK(changed);

    // Drag to the left (x=0, min)
    slider->handleMouse(fm::Vec2(0, 10), true, false);
    slider->handleMouse(fm::Vec2(0, 10), false, false);
    CHECK(slider->value == 0.0f);

    // Release
    slider->handleMouse(fm::Vec2(0, 10), false, true);
    CHECK(!slider->dragging);

    // setValue with clamping
    slider->setValue(200.0f);
    CHECK(slider->value == 100.0f);
    slider->setValue(-50.0f);
    CHECK(slider->value == 0.0f);

    // Step snapping
    slider->step = 10.0f;
    slider->setValue(37.0f);
    CHECK(slider->value == 40.0f);
    slider->setValue(33.0f);
    CHECK(slider->value == 30.0f);

    // Vertical slider
    auto vSlider = std::make_unique<fm::UISlider>();
    vSlider->vertical = true;
    vSlider->setPosition(0, 0);
    vSlider->setSize(20, 200);
    vSlider->minValue = 0.0f;
    vSlider->maxValue = 10.0f;
    vSlider->step = 1.0f;
    vSlider->handleMouse(fm::Vec2(10, 0), true, false);   // top
    vSlider->handleMouse(fm::Vec2(10, 0), false, false);
    CHECK(vSlider->value == 10.0f);

    vSlider->handleMouse(fm::Vec2(10, 200), true, false); // bottom
    vSlider->handleMouse(fm::Vec2(10, 200), false, false);
    CHECK(vSlider->value == 0.0f);
}

// ============================================================================
// UITextInput
// ============================================================================

static void testUITextInput() {
    std::cout << "\n-- UITextInput --\n";

    auto input = std::make_unique<fm::UITextInput>();
    input->setPosition(0, 0);
    input->setSize(200, 30);
    input->placeholder = "Enter name...";

    CHECK(input->getType() == "UITextInput");
    CHECK(input->text.empty());
    CHECK(input->placeholder == "Enter name...");

    bool changed = false;
    input->onChanged = [&](fm::UITextInput&) { changed = true; };

    // Click to focus
    input->handleMouse(fm::Vec2(100, 15), true, false);
    CHECK(input->focused);

    // Type characters
    input->insertChar('H');
    input->insertChar('i');
    CHECK(input->text == "Hi");
    CHECK(changed);
    CHECK(input->cursorPos == 2);

    // Backspace
    input->handleKey(8);
    CHECK(input->text == "H");
    CHECK(input->cursorPos == 1);

    // Move cursor to start, then Delete
    input->handleKey(36);  // Home
    CHECK(input->cursorPos == 0);
    input->handleKey(127);
    CHECK(input->text == "");

    // Enter (submit)
    bool submitted = false;
    input->onSubmit = [&](fm::UITextInput&) { submitted = true; };
    input->insertChar('A');
    input->handleKey(13);
    CHECK(submitted);

    // Escape (blur)
    input->handleKey(27);
    CHECK(!input->focused);

    // Max length
    input->maxLength = 3;
    input->setText("");
    input->setFocused(true);
    input->insertChar('A');
    input->insertChar('B');
    input->insertChar('C');
    input->insertChar('D');  // should be ignored
    CHECK(input->text.size() == 3);
    CHECK(input->text == "ABC");

    // Password mode
    input->password = true;
    input->setText("secret");
    CHECK(input->getVisibleText() == "******");
}

// ============================================================================
// UICheckbox
// ============================================================================

static void testUICheckbox() {
    std::cout << "\n-- UICheckbox --\n";

    auto cb = std::make_unique<fm::UICheckbox>();
    cb->label = "Enable";
    cb->setPosition(0, 0);
    cb->setSize(20, 20);

    CHECK(cb->getType() == "UICheckbox");
    CHECK(!cb->checked);

    bool toggled = false;
    cb->onToggled = [&](fm::UICheckbox&) { toggled = true; };

    // Click to toggle
    cb->handleMouse(fm::Vec2(10, 10), true, true);
    CHECK(cb->checked);
    CHECK(toggled);

    // Click again
    cb->handleMouse(fm::Vec2(10, 10), true, true);
    CHECK(!cb->checked);

    // setChecked
    cb->setChecked(true);
    CHECK(cb->checked);
}

// ============================================================================
// UILabel
// ============================================================================

static void testUILabel() {
    std::cout << "\n-- UILabel --\n";

    auto label = std::make_unique<fm::UILabel>();
    label->text = "Score: 100";
    label->setPosition(0, 0);
    label->setSize(200, 20);
    label->centered = true;

    CHECK(label->getType() == "UILabel");
    CHECK(label->text == "Score: 100");
    CHECK(label->centered);

    // Labels don't handle input
    CHECK(!label->handleMouse(fm::Vec2(50, 10), true, true));
}

// ============================================================================
// UIPanel
// ============================================================================

static void testUIPanel() {
    std::cout << "\n-- UIPanel --\n";

    auto panel = std::make_unique<fm::UIPanel>();
    panel->setPosition(100, 100);
    panel->setSize(300, 400);
    panel->border = true;

    CHECK(panel->getType() == "UIPanel");
    CHECK(panel->border);
    CHECK(panel->childCount() == 0);

    // Add children
    auto btn1 = std::make_unique<fm::UIButton>();
    btn1->name = "btn1";
    btn1->position = fm::Vec2(10, 10);
    btn1->size = fm::Vec2(80, 30);
    panel->addChild(std::move(btn1));

    auto btn2 = std::make_unique<fm::UIButton>();
    btn2->name = "btn2";
    btn2->position = fm::Vec2(100, 10);
    btn2->size = fm::Vec2(80, 30);
    panel->addChild(std::move(btn2));

    CHECK(panel->childCount() == 2);
    CHECK(panel->getChild("btn1") != nullptr);
    CHECK(panel->getChild("btn2") != nullptr);
    CHECK(panel->getChild("missing") == nullptr);

    // Remove child
    panel->removeChild("btn1");
    CHECK(panel->childCount() == 1);
    CHECK(panel->getChild("btn1") == nullptr);

    // Panel with children handles mouse (forwards to children)
    auto panel2 = std::make_unique<fm::UIPanel>();
    panel2->setPosition(0, 0);
    panel2->setSize(200, 200);

    auto cb = std::make_unique<fm::UICheckbox>();
    cb->position = fm::Vec2(50, 50);
    cb->size = fm::Vec2(20, 20);
    panel2->addChild(std::move(cb));

    // Click on the checkbox
    panel2->handleMouse(fm::Vec2(50 + 10, 50 + 10), true, true);
    CHECK(panel2->getChild("") != nullptr);  // checkbox is child
}

// ============================================================================
// UIDropdown
// ============================================================================

static void testUIDropdown() {
    std::cout << "\n-- UIDropdown --\n";

    auto dd = std::make_unique<fm::UIDropdown>();
    dd->setPosition(0, 0);
    dd->setSize(150, 25);
    dd->setOptions({"Option A", "Option B", "Option C"});

    CHECK(dd->getType() == "UIDropdown");
    CHECK(dd->options.size() == 3);
    CHECK(dd->selectedIndex == -1);
    CHECK(dd->getSelected() == "");

    bool changed = false;
    dd->onChanged = [&](fm::UIDropdown&) { changed = true; };

    // Open dropdown
    dd->handleMouse(fm::Vec2(75, 12), true, true);
    CHECK(dd->expanded);

    // Select first option
    dd->handleMouse(fm::Vec2(75, 25 + 5), true, true);
    CHECK(!dd->expanded);
    CHECK(dd->selectedIndex == 0);
    CHECK(dd->getSelected() == "Option A");
    CHECK(changed);

    // Reopen and select second
    dd->handleMouse(fm::Vec2(75, 12), true, true);
    dd->handleMouse(fm::Vec2(75, 25 + 25 + 5), true, true);
    CHECK(dd->selectedIndex == 1);
    CHECK(dd->getSelected() == "Option B");

    // setSelected
    dd->setSelected(2);
    CHECK(dd->getSelected() == "Option C");

    // Invalid selection
    dd->setSelected(10);
    CHECK(dd->selectedIndex == 2);  // unchanged
}

// ============================================================================
// UIScrollbar
// ============================================================================

static void testUIScrollbar() {
    std::cout << "\n-- UIScrollbar --\n";

    auto sb = std::make_unique<fm::UIScrollbar>();
    sb->setPosition(0, 0);
    sb->setSize(10, 200);
    sb->vertical = true;
    sb->maxValue = 100.0f;

    CHECK(sb->getType() == "UIScrollbar");
    CHECK(sb->vertical);
    CHECK(sb->value == 0.0f);

    bool changed = false;
    sb->onChanged = [&](fm::UIScrollbar&) { changed = true; };

    // Drag down
    sb->handleMouse(fm::Vec2(5, 50), true, false);
    CHECK(sb->dragging);
    sb->handleMouse(fm::Vec2(5, 150), false, false);
    CHECK(sb->value > 0.0f);
    CHECK(changed);

    // Release
    sb->handleMouse(fm::Vec2(5, 150), false, true);
    CHECK(!sb->dragging);

    // setValue clamping
    sb->setValue(200.0f);
    CHECK(sb->value == 100.0f);
    sb->setValue(-50.0f);
    CHECK(sb->value == 0.0f);

    // Horizontal scrollbar
    auto hsb = std::make_unique<fm::UIScrollbar>();
    hsb->setPosition(0, 0);
    hsb->setSize(200, 10);
    hsb->vertical = false;
    hsb->maxValue = 100.0f;

    hsb->handleMouse(fm::Vec2(100, 5), true, false);
    hsb->handleMouse(fm::Vec2(150, 5), false, false);
    CHECK(hsb->value > 0.0f);
}

// ============================================================================
// UIControlFactory
// ============================================================================

static void testUIControlFactory() {
    std::cout << "\n-- UIControlFactory --\n";

    auto btn = fm::UIControlFactory::makeButton("OK", fm::Vec2(0, 0), fm::Vec2(100, 30));
    CHECK(btn != nullptr);
    CHECK(btn->label == "OK");
    CHECK(btn->getType() == "UIButton");

    auto slider = fm::UIControlFactory::makeSlider(0.0f, 1.0f, 0.5f,
                                                    fm::Vec2(0, 0), fm::Vec2(200, 20));
    CHECK(slider != nullptr);
    CHECK(slider->value == 0.5f);
    CHECK(slider->minValue == 0.0f);
    CHECK(slider->maxValue == 1.0f);

    auto input = fm::UIControlFactory::makeTextInput("Enter...",
                                                     fm::Vec2(0, 0), fm::Vec2(200, 30));
    CHECK(input != nullptr);
    CHECK(input->placeholder == "Enter...");

    auto cb = fm::UIControlFactory::makeCheckbox("Toggle",
                                                 fm::Vec2(0, 0), fm::Vec2(20, 20));
    CHECK(cb != nullptr);
    CHECK(cb->label == "Toggle");

    auto label = fm::UIControlFactory::makeLabel("Hello",
                                                 fm::Vec2(0, 0), fm::Vec2(100, 20));
    CHECK(label != nullptr);
    CHECK(label->text == "Hello");

    auto panel = fm::UIControlFactory::makePanel(fm::Vec2(0, 0), fm::Vec2(300, 400));
    CHECK(panel != nullptr);

    auto dd = fm::UIControlFactory::makeDropdown({"A", "B"},
                                                  fm::Vec2(0, 0), fm::Vec2(100, 25));
    CHECK(dd != nullptr);
    CHECK(dd->options.size() == 2);

    auto sb = fm::UIControlFactory::makeScrollbar(true,
                                                  fm::Vec2(0, 0), fm::Vec2(10, 200));
    CHECK(sb != nullptr);
    CHECK(sb->vertical);

    std::cout << "  ok: UIControlFactory\n";
}

// ============================================================================
// Combined UI panel with mixed controls
// ============================================================================

static void testCombinedPanel() {
    std::cout << "\n-- Combined Panel --\n";

    auto panel = fm::UIControlFactory::makePanel(fm::Vec2(0, 0), fm::Vec2(300, 400));

    // Add a label
    auto label = fm::UIControlFactory::makeLabel("Player Settings",
                                                 fm::Vec2(10, 10), fm::Vec2(280, 30));
    panel->addChild(std::move(label));

    // Add a slider
    auto slider = fm::UIControlFactory::makeSlider(0.0f, 100.0f, 50.0f,
                                                   fm::Vec2(10, 50), fm::Vec2(280, 20));
    panel->addChild(std::move(slider));

    // Add a checkbox
    auto cb = fm::UIControlFactory::makeCheckbox("Enabled",
                                                 fm::Vec2(10, 80), fm::Vec2(20, 20));
    panel->addChild(std::move(cb));

    // Add a button
    auto btn = fm::UIControlFactory::makeButton("Apply",
                                                fm::Vec2(10, 110), fm::Vec2(100, 30));
    panel->addChild(std::move(btn));

    CHECK(panel->childCount() == 4);

    // Get references to test
    auto* s = panel->getChild("");  // nameless
    // All children are unnamed, so getChild won't find them
    // Instead, access via childCount and direct handling

    // Slider interaction
    fm::UISlider* sliderPtr = nullptr;
    for (auto& child : panel->children) {
        if (auto* sl = dynamic_cast<fm::UISlider*>(child.get())) {
            sliderPtr = sl;
            break;
        }
    }
    CHECK(sliderPtr != nullptr);
    if (sliderPtr) {
        sliderPtr->handleMouse(fm::Vec2(145, 60), true, false);
        sliderPtr->handleMouse(fm::Vec2(290, 60), false, false);
        CHECK(sliderPtr->value == 100.0f);
    }

    // Checkbox interaction
    fm::UICheckbox* cbPtr = nullptr;
    for (auto& child : panel->children) {
        if (auto* ch = dynamic_cast<fm::UICheckbox*>(child.get())) {
            cbPtr = ch;
            break;
        }
    }
    CHECK(cbPtr != nullptr);
    if (cbPtr) {
        cbPtr->handleMouse(fm::Vec2(20, 90), true, true);
        CHECK(cbPtr->checked);
    }

    std::cout << "  ok: Combined panel (" << panel->childCount() << " controls)\n";
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "=== FM Engine UI Controls Tests ===\n";

    testUIControlBase();
    testUIButton();
    testUISlider();
    testUITextInput();
    testUICheckbox();
    testUILabel();
    testUIPanel();
    testUIDropdown();
    testUIScrollbar();
    testUIControlFactory();
    testCombinedPanel();

    std::cout << "\n=== Results: " << g_pass << " passed, " << g_fail << " failed ===\n";
    return g_fail > 0 ? 1 : 0;
}
