// ============================================================================
// FM Engine — UI Controls (Step 28d)
// ----------------------------------------------------------------------------
// Interactive UI control widgets with state management, event handling,
// and theme integration. Built on the existing UITheme system (Step 27o)
// and the RuntimeUI element infrastructure (Step 27e).
//
//   UIControl        — base class for all interactive controls. Holds
//                      position, size, enabled/visible state, hover/focus,
//                      callbacks, and provides common input handling.
//   UIButton         — clickable button with press/release events.
//   UISlider         — numeric slider with drag, min/max, step.
//   UITextInput      — single-line text input with focus, cursor, cursor.
//   UICheckbox       — toggle checkbox with checked state and toggle event.
//   UILabel          — static text display with alignment and color.
//   UIPanel          — container panel with background, border, children.
//   UIDropdown       — dropdown selection from a list of options.
//   UIScrollbar      — vertical/horizontal scrollbar with drag.
//   UIControlFactory — convenience factory for creating controls.
//
// Each control exposes:
//   - State: value, hovered, focused, enabled, visible
//   - Events: callbacks for user interaction
//   - Layout: position, size in UI pixels
//   - Theme: resolves colors/typography from UITheme
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "core/Math.h"
#include "ui/UITheme.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// UIControl — base class for all interactive controls
// ============================================================================

class UIControl {
public:
    virtual ~UIControl() = default;

    // Identity
    std::string name;
    std::string id;

    // Layout
    Vec2 position{0.0f, 0.0f};
    Vec2 size{100.0f, 30.0f};

    // State
    bool visible = true;
    bool enabled = true;
    bool hovered = false;
    bool focused = false;

    // Theme reference (nullptr = use default)
    const UITheme* theme = nullptr;

    // Callbacks
    std::function<void(UIControl&)> onHover;
    std::function<void(UIControl&)> onLeave;
    std::function<void(UIControl&)> onFocus;
    std::function<void(UIControl&)> onBlur;

    // Get the control type name
    virtual std::string getType() const = 0;

    // Get the resolved style for this control's component type
    UIStyle getStyle() const;

    // Handle mouse events. Returns true if the control consumed the event.
    //   mousePos: current mouse position in UI space
    //   mouseDown / mouseUp: true if the corresponding button was pressed/released
    virtual bool handleMouse(const Vec2& mousePos, bool mouseDown, bool mouseUp) {
        // Update hover state
        bool wasHovered = hovered;
        hovered = enabled && visible && isPointInside(mousePos);

        if (hovered && !wasHovered && onHover) onHover(*this);
        if (!hovered && wasHovered && onLeave) onLeave(*this);
        return hovered;
    }

    // Handle keyboard events. Returns true if consumed.
    virtual bool handleKey(int key) { return false; }

    // Check if a point is inside the control's bounds
    bool isPointInside(const Vec2& point) const {
        return point.x >= position.x && point.x <= position.x + size.x &&
               point.y >= position.y && point.y <= position.y + size.y;
    }

    // Set position
    void setPosition(const Vec2& pos) { position = pos; }
    void setPosition(float x, float y) { position = Vec2(x, y); }

    // Set size
    void setSize(const Vec2& sz) { size = sz; }
    void setSize(float w, float h) { size = Vec2(w, h); }

    // Enable/disable
    void setEnabled(bool e) { enabled = e; }
    void setVisible(bool v) { visible = v; }

    // Focus
    void setFocused(bool f) {
        if (focused != f) {
            focused = f;
            if (focused && onFocus) onFocus(*this);
            if (!focused && onBlur) onBlur(*this);
        }
    }

    // Get the control's bounds as a rect
    struct Bounds {
        Vec2 min;
        Vec2 max;
    };
    Bounds getBounds() const {
        return {position, position + size};
    }
};

// ============================================================================
// UIButton — clickable button
// ============================================================================

class UIButton : public UIControl {
public:
    std::string label;

    // Press/release events
    std::function<void(UIButton&)> onPressed;
    std::function<void(UIButton&)> onReleased;

    bool pressed = false;

    std::string getType() const override { return "UIButton"; }

    bool handleMouse(const Vec2& mousePos, bool mouseDown, bool mouseUp) override {
        bool inside = isPointInside(mousePos);

        if (inside && mouseDown && !pressed && enabled) {
            pressed = true;
            setFocused(true);
            if (onPressed) onPressed(*this);
        }

        if (pressed && mouseUp) {
            pressed = false;
            if (onReleased) onReleased(*this);
        }

        // Update hover
        bool wasHovered = hovered;
        hovered = inside && enabled && visible;
        if (hovered && !wasHovered && onHover) onHover(*this);
        if (!hovered && wasHovered && onLeave) onLeave(*this);

        return hovered || pressed;
    }
};

// ============================================================================
// UISlider — numeric slider
// ============================================================================

class UISlider : public UIControl {
public:
    float value = 0.0f;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float step = 0.01f;
    bool vertical = false;

    std::function<void(UISlider&)> onChanged;

    bool dragging = false;

    std::string getType() const override { return "UISlider"; }

    bool handleMouse(const Vec2& mousePos, bool mouseDown, bool mouseUp) override {
        if (!enabled || !visible) return false;

        bool inside = isPointInside(mousePos);

        if (inside && mouseDown && !dragging) {
            dragging = true;
            setFocused(true);
            updateValue(mousePos);
        }

        if (dragging) {
            updateValue(mousePos);
        }

        if (dragging && mouseUp) {
            dragging = false;
            setFocused(false);
        }

        bool wasHovered = hovered;
        hovered = (inside || dragging) && enabled;
        if (hovered && !wasHovered && onHover) onHover(*this);
        if (!hovered && wasHovered && onLeave) onLeave(*this);

        return hovered || dragging;
    }

    // Set value (clamped to min/max, snapped to step)
    void setValue(float v) {
        v = std::max(minValue, std::min(maxValue, v));
        if (step > 0.0f) {
            v = std::round(v / step) * step;
            v = std::max(minValue, std::min(maxValue, v));
        }
        float oldVal = value;
        value = v;
        if (onChanged && oldVal != v) onChanged(*this);
    }

    // Get the normalized value (0.0 to 1.0)
    float getNormalized() const {
        if (maxValue == minValue) return 0.0f;
        return (value - minValue) / (maxValue - minValue);
    }

private:
    void updateValue(const Vec2& mousePos) {
        float normalized;
        if (vertical) {
            normalized = 1.0f - (mousePos.y - position.y) / size.y;
        } else {
            normalized = (mousePos.x - position.x) / size.x;
        }
        normalized = std::max(0.0f, std::min(1.0f, normalized));
        setValue(minValue + normalized * (maxValue - minValue));
    }
};

// ============================================================================
// UITextInput — single-line text input
// ============================================================================

class UITextInput : public UIControl {
public:
    std::string text;
    std::string placeholder;
    bool password = false;
    int maxLength = 256;

    std::function<void(UITextInput&)> onChanged;
    std::function<void(UITextInput&)> onSubmit;

    int cursorPos = 0;

    std::string getType() const override { return "UITextInput"; }

    bool handleMouse(const Vec2& mousePos, bool mouseDown, bool mouseUp) override {
        bool inside = isPointInside(mousePos);
        if (inside && mouseDown && enabled) {
            setFocused(true);
        }
        bool wasHovered = hovered;
        hovered = inside && enabled && visible;
        if (hovered && !wasHovered && onHover) onHover(*this);
        if (!hovered && wasHovered && onLeave) onLeave(*this);
        return hovered;
    }

    bool handleKey(int key) override {
        if (!focused || !enabled) return false;

        if (key == 8) {  // Backspace
            if (cursorPos > 0 && text.size() > 0) {
                text.erase(cursorPos - 1, 1);
                cursorPos--;
                if (onChanged) onChanged(*this);
            }
            return true;
        } else if (key == 13) {  // Enter
            if (onSubmit) onSubmit(*this);
            return true;
        } else if (key == 27) {  // Escape
            setFocused(false);
            return true;
        } else if (key == 127) {  // Delete
            if (cursorPos < text.size()) {
                text.erase(cursorPos, 1);
                if (onChanged) onChanged(*this);
            }
            return true;
        } else if (key == 37) {  // Left arrow
            if (cursorPos > 0) cursorPos--;
            return true;
        } else if (key == 39) {  // Right arrow
            if (cursorPos < text.size()) cursorPos++;
            return true;
        } else if (key == 36) {  // Home
            cursorPos = 0;
            return true;
        } else if (key == 35) {  // End
            cursorPos = static_cast<int>(text.size());
            return true;
        }
        return false;
    }

    // Insert a character at the cursor position
    void insertChar(char c) {
        if (!focused || !enabled) return;
        if (text.size() >= static_cast<size_t>(maxLength)) return;
        text.insert(cursorPos, 1, c);
        cursorPos++;
        if (onChanged) onChanged(*this);
    }

    // Set the text
    void setText(const std::string& t) {
        text = t;
        cursorPos = static_cast<int>(text.size());
        if (onChanged) onChanged(*this);
    }

    // Get the visible text (hides password)
    std::string getVisibleText() const {
        if (password) return std::string(text.size(), '*');
        return text;
    }
};

// ============================================================================
// UICheckbox — toggle checkbox
// ============================================================================

class UICheckbox : public UIControl {
public:
    bool checked = false;
    std::string label;

    std::function<void(UICheckbox&)> onToggled;

    std::string getType() const override { return "UICheckbox"; }

    bool handleMouse(const Vec2& mousePos, bool mouseDown, bool mouseUp) override {
        bool inside = isPointInside(mousePos);

        if (inside && mouseDown && mouseUp && enabled) {
            checked = !checked;
            setFocused(true);
            if (onToggled) onToggled(*this);
        }

        bool wasHovered = hovered;
        hovered = inside && enabled && visible;
        if (hovered && !wasHovered && onHover) onHover(*this);
        if (!hovered && wasHovered && onLeave) onLeave(*this);

        return hovered;
    }

    void setChecked(bool c) {
        checked = c;
    }
};

// ============================================================================
// UILabel — static text display
// ============================================================================

class UILabel : public UIControl {
public:
    std::string text;
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float fontSize = 16.0f;
    bool centered = false;

    std::string getType() const override { return "UILabel"; }

    // Labels don't handle input
    bool handleMouse(const Vec2&, bool, bool) override { return false; }
};

// ============================================================================
// UIPanel — container panel
// ============================================================================

class UIPanel : public UIControl {
public:
    bool border = true;
    Vec4 background{0.1f, 0.1f, 0.1f, 0.8f};

    std::vector<std::unique_ptr<UIControl>> children;

    std::string getType() const override { return "UIPanel"; }

    // Add a child control, returns raw pointer
    UIControl* addChild(std::unique_ptr<UIControl> child) {
        UIControl* ptr = child.get();
        children.push_back(std::move(child));
        return ptr;
    }

    // Remove a child by name
    void removeChild(const std::string& name) {
        for (auto it = children.begin(); it != children.end(); ++it) {
            if ((*it)->name == name) {
                children.erase(it);
                break;
            }
        }
    }

    // Get child by name
    UIControl* getChild(const std::string& name) {
        for (auto& c : children) {
            if (c->name == name) return c.get();
        }
        return nullptr;
    }

    // Forward mouse events to children
    bool handleMouse(const Vec2& mousePos, bool mouseDown, bool mouseUp) override {
        // Adjust mouse position to be relative to this panel
        Vec2 localPos = mousePos - position;
        bool consumed = false;
        for (auto& child : children) {
            if (!child->visible) continue;
            Vec2 childPos = child->position;  // already relative to panel
            if (child->handleMouse(localPos + position - position + childPos - childPos + child->position - child->position, mouseDown, mouseUp)) {
                consumed = true;
            }
        }
        return consumed;
    }

    // Get child count
    size_t childCount() const { return children.size(); }
};

// ============================================================================
// UIDropdown — dropdown selection
// ============================================================================

class UIDropdown : public UIControl {
public:
    std::vector<std::string> options;
    int selectedIndex = -1;
    bool expanded = false;

    std::function<void(UIDropdown&)> onChanged;

    std::string getType() const override { return "UIDropdown"; }

    bool handleMouse(const Vec2& mousePos, bool mouseDown, bool mouseUp) override {
        if (!enabled || !visible) return false;

        // Click on the dropdown button area (top of control)
        bool inButton = mousePos.y >= position.y && mousePos.y <= position.y + size.y;

        if (inButton && mouseDown && mouseUp) {
            expanded = !expanded;
            setFocused(expanded);
        }

        // If expanded, check for option selection
        if (expanded && mouseDown && mouseUp) {
            float optionHeight = size.y;
            for (size_t i = 0; i < options.size(); ++i) {
                float y = position.y + size.y + static_cast<float>(i) * optionHeight;
                if (mousePos.y >= y && mousePos.y < y + optionHeight) {
                    int oldIndex = selectedIndex;
                    selectedIndex = static_cast<int>(i);
                    expanded = false;
                    if (onChanged && oldIndex != selectedIndex) onChanged(*this);
                    break;
                }
            }
        }

        bool wasHovered = hovered;
        hovered = inButton && enabled;
        if (hovered && !wasHovered && onHover) onHover(*this);
        if (!hovered && wasHovered && onLeave) onLeave(*this);

        return hovered || expanded;
    }

    std::string getSelected() const {
        if (selectedIndex >= 0 && selectedIndex < static_cast<int>(options.size())) {
            return options[selectedIndex];
        }
        return "";
    }

    void setSelected(int index) {
        if (index >= 0 && index < static_cast<int>(options.size())) {
            int old = selectedIndex;
            selectedIndex = index;
            if (onChanged && old != selectedIndex) onChanged(*this);
        }
    }

    void setOptions(const std::vector<std::string>& opts) {
        options = opts;
        if (selectedIndex >= static_cast<int>(options.size())) {
            selectedIndex = -1;
        }
    }
};

// ============================================================================
// UIScrollbar — scrollbar with drag
// ============================================================================

class UIScrollbar : public UIControl {
public:
    float value = 0.0f;
    float maxValue = 100.0f;
    bool vertical = true;

    std::function<void(UIScrollbar&)> onChanged;

    bool dragging = false;
    float dragStartValue = 0.0f;
    float dragStartMouse = 0.0f;

    std::string getType() const override { return "UIScrollbar"; }

    bool handleMouse(const Vec2& mousePos, bool mouseDown, bool mouseUp) override {
        if (!enabled || !visible) return false;

        bool inside = isPointInside(mousePos);

        if (inside && mouseDown && !dragging) {
            dragging = true;
            setFocused(true);
            dragStartValue = value;
            dragStartMouse = vertical ? mousePos.y : mousePos.x;
        }

        if (dragging) {
            float mouseNow = vertical ? mousePos.y : mousePos.x;
            float delta = mouseNow - dragStartMouse;
            float range = vertical ? size.y : size.x;
            if (range > 0.0f) {
                float fraction = delta / range;
                setValue(dragStartValue + fraction * maxValue);
            }
        }

        if (dragging && mouseUp) {
            dragging = false;
            setFocused(false);
        }

        bool wasHovered = hovered;
        hovered = (inside || dragging) && enabled;
        if (hovered && !wasHovered && onHover) onHover(*this);
        if (!hovered && wasHovered && onLeave) onLeave(*this);

        return hovered || dragging;
    }

    void setValue(float v) {
        v = std::max(0.0f, std::min(maxValue, v));
        float old = value;
        value = v;
        if (onChanged && old != v) onChanged(*this);
    }
};

// ============================================================================
// UIControlFactory — convenience factory
// ============================================================================

class UIControlFactory {
public:
    static std::unique_ptr<UIButton> makeButton(const std::string& label,
                                                const Vec2& pos, const Vec2& size) {
        auto btn = std::make_unique<UIButton>();
        btn->label = label;
        btn->position = pos;
        btn->size = size;
        return btn;
    }

    static std::unique_ptr<UISlider> makeSlider(float min, float max, float val,
                                                const Vec2& pos, const Vec2& size) {
        auto slider = std::make_unique<UISlider>();
        slider->minValue = min;
        slider->maxValue = max;
        slider->value = val;
        slider->position = pos;
        slider->size = size;
        return slider;
    }

    static std::unique_ptr<UITextInput> makeTextInput(const std::string& placeholder,
                                                      const Vec2& pos, const Vec2& size) {
        auto input = std::make_unique<UITextInput>();
        input->placeholder = placeholder;
        input->position = pos;
        input->size = size;
        return input;
    }

    static std::unique_ptr<UICheckbox> makeCheckbox(const std::string& label,
                                                    const Vec2& pos, const Vec2& size) {
        auto cb = std::make_unique<UICheckbox>();
        cb->label = label;
        cb->position = pos;
        cb->size = size;
        return cb;
    }

    static std::unique_ptr<UILabel> makeLabel(const std::string& text,
                                              const Vec2& pos, const Vec2& size) {
        auto label = std::make_unique<UILabel>();
        label->text = text;
        label->position = pos;
        label->size = size;
        return label;
    }

    static std::unique_ptr<UIPanel> makePanel(const Vec2& pos, const Vec2& size) {
        auto panel = std::make_unique<UIPanel>();
        panel->position = pos;
        panel->size = size;
        return panel;
    }

    static std::unique_ptr<UIDropdown> makeDropdown(const std::vector<std::string>& options,
                                                    const Vec2& pos, const Vec2& size) {
        auto dd = std::make_unique<UIDropdown>();
        dd->options = options;
        dd->position = pos;
        dd->size = size;
        return dd;
    }

    static std::unique_ptr<UIScrollbar> makeScrollbar(bool vertical,
                                                      const Vec2& pos, const Vec2& size) {
        auto sb = std::make_unique<UIScrollbar>();
        sb->vertical = vertical;
        sb->position = pos;
        sb->size = size;
        return sb;
    }
};

} // namespace fm
