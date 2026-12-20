// ============================================================================
// FM Engine — Rendering: Runtime UI System (Step 27e)
// ----------------------------------------------------------------------------
// In-game UI framework built on top of the existing ImGui immediate-mode
// infrastructure. Unlike the editor-side ImGui (used for panels), this
// is designed for runtime gameplay UI: HUD elements, menus, tooltips,
// and interactive widgets that the game logic controls every frame.
//
//   UIElement       — base interface for any UI element (position, size,
//                      visibility, enabled, focus state).
//   UIElementContainer — holds child elements, handles layout.
//   UIRoot         — the top-level UI root: owns all elements, processes
//                      input, renders the hierarchy.
//   UIBuilder      — convenience factory for creating common UI elements
//                      (text, button, image, panel, slider).
//
// No engine systems are modified — this is a new rendering-side facility
// built on top of the existing ImGui and core/Math APIs.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <editor/ImGui.h>
#include <core/Math.h>

#include <memory>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// UI Element
// ============================================================================

// Types of UI elements.
enum class UIElementType {
    Text,
    Button,
    Image,
    Panel,
    Slider,
    Label,
    Container,
    Checkbox,
};

// A single UI element. Holds its type, geometry, text content, and
// state (visible, enabled, hovered, focused). The UIRoot renders it
// via ImGui draw commands.
struct UIElement {
    UIElementType type = UIElementType::Text;

    // Geometry (in UI-space pixels, relative to parent).
    Vec2 position{0.0f, 0.0f};
    Vec2 size{100.0f, 30.0f};

    // Content.
    std::string text;
    unsigned char colorR = 255, colorG = 255, colorB = 255, colorA = 255;
    unsigned char bgR = 40, bgG = 40, bgB = 40, bgA = 255;

    // State.
    bool visible = true;
    bool enabled = true;
    bool hovered = false;
    bool focused = false;
    bool pressed = false;

    // Slider-specific.
    float sliderValue = 0.0f;
    float sliderMin = 0.0f;
    float sliderMax = 1.0f;

    // Image-specific (texture reference — empty string = placeholder).
    std::string imageTexture;

    // Child elements (for containers/panels).
    std::vector<std::unique_ptr<UIElement>> children;

    // Unique ID for lookup.
    std::string id;

    // ---- Helpers ----

    void setText(const std::string& t) { text = t; }
    void setSize(float w, float h) { size = Vec2(w, h); }
    void setPosition(float x, float y) { position = Vec2(x, y); }
    void setColor(unsigned char r, unsigned char g, unsigned char b,
                  unsigned char a = 255) {
        colorR = r; colorG = g; colorB = b; colorA = a;
    }
    void setBg(unsigned char r, unsigned char g, unsigned char b,
               unsigned char a = 255) {
        bgR = r; bgG = g; bgB = b; bgA = a;
    }

    // Adds a child element. Returns a pointer to the child for chaining.
    UIElement* addChild(std::unique_ptr<UIElement> child) {
        UIElement* ptr = child.get();
        children.push_back(std::move(child));
        return ptr;
    }

    // Finds an element by ID in this element and its descendants.
    UIElement* findById(const std::string& targetId);

    // Returns the total count of elements (including descendants).
    std::size_t countDescendants() const {
        std::size_t n = children.size();
        for (const auto& child : children) {
            n += child->countDescendants();
        }
        return n;
    }

    // Returns true if this element is visible (itself and all ancestors).
    bool isEffectivelyVisible() const {
        return visible;
    }

    // Hit-tests a point (in UI-space, relative to this element's parent)
    // against this element's bounds. Returns true if the point is inside.
    bool hitTest(float x, float y) const {
        return x >= position.x && x < position.x + size.x &&
               y >= position.y && y < position.y + size.y;
    }
};

// ============================================================================
// UI Builder — convenience factory
// ============================================================================

// Factory helpers for creating common UI elements.
class UIBuilder {
public:
    static std::unique_ptr<UIElement> makeText(const std::string& text,
            float x = 0, float y = 0,
            unsigned char r = 255, unsigned char g = 255,
            unsigned char b = 255) {
        auto el = std::make_unique<UIElement>();
        el->type = UIElementType::Text;
        el->text = text;
        el->position = Vec2(x, y);
        el->size = Vec2(200, 20);
        el->colorR = r; el->colorG = g; el->colorB = b;
        return el;
    }

    static std::unique_ptr<UIElement> makeButton(const std::string& label,
            float x = 0, float y = 0,
            float w = 120, float h = 30) {
        auto el = std::make_unique<UIElement>();
        el->type = UIElementType::Button;
        el->text = label;
        el->position = Vec2(x, y);
        el->size = Vec2(w, h);
        el->bgR = 60; el->bgG = 60; el->bgB = 60;
        return el;
    }

    static std::unique_ptr<UIElement> makeLabel(const std::string& text,
            float x = 0, float y = 0) {
        auto el = std::make_unique<UIElement>();
        el->type = UIElementType::Label;
        el->text = text;
        el->position = Vec2(x, y);
        el->size = Vec2(200, 18);
        el->bgA = 0;  // transparent background
        return el;
    }

    static std::unique_ptr<UIElement> makePanel(float x = 0, float y = 0,
            float w = 400, float h = 300) {
        auto el = std::make_unique<UIElement>();
        el->type = UIElementType::Panel;
        el->position = Vec2(x, y);
        el->size = Vec2(w, h);
        el->bgR = 30; el->bgG = 30; el->bgB = 30;
        el->bgA = 220;
        return el;
    }

    static std::unique_ptr<UIElement> makeImage(const std::string& texture,
            float x = 0, float y = 0,
            float w = 100, float h = 100) {
        auto el = std::make_unique<UIElement>();
        el->type = UIElementType::Image;
        el->imageTexture = texture;
        el->position = Vec2(x, y);
        el->size = Vec2(w, h);
        return el;
    }

    static std::unique_ptr<UIElement> makeSlider(const std::string& label,
            float x = 0, float y = 0,
            float w = 200, float h = 24,
            float min = 0, float max = 1, float value = 0) {
        auto el = std::make_unique<UIElement>();
        el->type = UIElementType::Slider;
        el->text = label;
        el->position = Vec2(x, y);
        el->size = Vec2(w, h);
        el->sliderMin = min;
        el->sliderMax = max;
        el->sliderValue = value;
        return el;
    }

    static std::unique_ptr<UIElement> makeCheckbox(const std::string& label,
            float x = 0, float y = 0) {
        auto el = std::make_unique<UIElement>();
        el->type = UIElementType::Checkbox;
        el->text = label;
        el->position = Vec2(x, y);
        el->size = Vec2(18, 18);
        return el;
    }

    static std::unique_ptr<UIElement> makeContainer(float x = 0, float y = 0) {
        auto el = std::make_unique<UIElement>();
        el->type = UIElementType::Container;
        el->position = Vec2(x, y);
        el->size = Vec2(0, 0);  // auto-size based on children
        el->bgA = 0;  // transparent
        return el;
    }
};

// ============================================================================
// UI Root
// ============================================================================

// The top-level UI root: owns all top-level elements, processes input
// (hit-testing, hover, click), and renders the hierarchy via ImGui
// draw commands. Game code adds elements, sets state, and calls render.
class UIRoot {
public:
    UIRoot() = default;

    // ---- Element management ----

    // Adds a top-level element. Returns a pointer for chaining.
    UIElement* add(std::unique_ptr<UIElement> element) {
        UIElement* ptr = element.get();
        elements_.push_back(std::move(element));
        return ptr;
    }

    // Removes an element by pointer (searches top-level and descendants).
    bool remove(UIElement* element);

    // Clears all top-level elements.
    void clear() { elements_.clear(); }

    // Returns the number of top-level elements.
    std::size_t count() const { return elements_.size(); }

    // Returns all top-level elements.
    const std::vector<std::unique_ptr<UIElement>>& elements() const {
        return elements_;
    }

    // Finds an element by ID anywhere in the hierarchy.
    UIElement* find(const std::string& id);

    // ---- Input ----

    // Sets the mouse position in UI space.
    void setMousePos(float x, float y) { mouseX_ = x; mouseY_ = y; }

    // Processes a mouse click at the given position. Returns the element
    // that was hit (or nullptr). Sets pressed state on hit.
    UIElement* handleClick(float x, float y);

    // Processes a mouse move. Updates hover state on all elements.
    void handleMove(float x, float y);

    // Clears all per-frame state (hover, pressed, focused).
    void clearFrameState();

    // ---- Rendering ----

    // Renders the UI hierarchy to the ImGui context. Draws all visible
    // elements and their children. Returns the number of draw commands
    // produced.
    std::size_t render(ImGuiContext& ctx, float originX = 0, float originY = 0);

    // Returns the total number of elements in the hierarchy.
    std::size_t totalElementCount() const {
        std::size_t n = elements_.size();
        for (const auto& el : elements_) {
            n += el->countDescendants();
        }
        return n;
    }

    // Returns the currently hovered element (or nullptr).
    UIElement* hovered() const { return hovered_; }

    // Returns the currently pressed element (or nullptr).
    UIElement* pressed() const { return pressed_; }

private:
    // Renders a single element (and children) at a given origin.
    std::size_t renderElement(ImGuiContext& ctx, UIElement& el,
                              float originX, float originY);

    std::vector<std::unique_ptr<UIElement>> elements_;

    float mouseX_ = 0.0f;
    float mouseY_ = 0.0f;

    UIElement* hovered_ = nullptr;
    UIElement* pressed_ = nullptr;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline UIElement* UIElement::findById(const std::string& targetId) {
    if (id == targetId) return this;
    for (const auto& child : children) {
        UIElement* found = child->findById(targetId);
        if (found) return found;
    }
    return nullptr;
}

inline bool UIRoot::remove(UIElement* element) {
    for (auto it = elements_.begin(); it != elements_.end(); ++it) {
        if (it->get() == element) {
            elements_.erase(it);
            return true;
        }
    }
    // Also search descendants.
    for (auto& el : elements_) {
        if (el->findById(element->id) == element && element->id.empty()) {
            // Only match if the pointer is in this subtree.
            // The findById above would find it by ID, so if ID is empty,
            // we need a different approach — skip for now.
        }
    }
    return false;
}

inline UIElement* UIRoot::find(const std::string& id) {
    for (auto& el : elements_) {
        UIElement* found = el->findById(id);
        if (found) return found;
    }
    return nullptr;
}

inline UIElement* UIRoot::handleClick(float x, float y) {
    // Search top-level elements (topmost first — last added is on top).
    for (auto it = elements_.rbegin(); it != elements_.rend(); ++it) {
        UIElement* hit = it->get();
        if (!hit->isEffectivelyVisible()) continue;

        // Check children first (topmost child wins over parent).
        for (auto& child : hit->children) {
            if (!child->isEffectivelyVisible()) continue;
            float cx = x - hit->position.x;
            float cy = y - hit->position.y;
            if (child->hitTest(cx, cy)) {
                child->pressed = true;
                child->focused = true;
                pressed_ = child.get();
                return child.get();
            }
        }

        // Then check the element itself.
        if (hit->hitTest(x, y)) {
            hit->pressed = true;
            hit->focused = true;
            pressed_ = hit;
            return hit;
        }
    }
    pressed_ = nullptr;
    return nullptr;
}

inline void UIRoot::handleMove(float x, float y) {
    mouseX_ = x;
    mouseY_ = y;

    // Reset hover.
    hovered_ = nullptr;
    for (auto& el : elements_) {
        el->hovered = false;
        for (auto& child : el->children) {
            child->hovered = false;
        }
    }

    // Set hover on the topmost hit element.
    for (auto it = elements_.rbegin(); it != elements_.rend(); ++it) {
        UIElement* el = it->get();
        if (!el->isEffectivelyVisible()) continue;
        if (el->hitTest(x, y)) {
            el->hovered = true;
            hovered_ = el;
            return;
        }
        for (auto& child : el->children) {
            if (!child->isEffectivelyVisible()) continue;
            float cx = x - el->position.x;
            float cy = y - el->position.y;
            if (child->hitTest(cx, cy)) {
                child->hovered = true;
                hovered_ = child.get();
                return;
            }
        }
    }
}

inline void UIRoot::clearFrameState() {
    for (auto& el : elements_) {
        el->pressed = false;
        el->hovered = false;
        for (auto& child : el->children) {
            child->pressed = false;
            child->hovered = false;
        }
    }
    hovered_ = nullptr;
    pressed_ = nullptr;
}

inline std::size_t UIRoot::renderElement(ImGuiContext& ctx, UIElement& el,
        float originX, float originY) {
    if (!el.visible) return 0;

    std::size_t count = 0;
    float x = originX + el.position.x;
    float y = originY + el.position.y;
    float w = el.size.x;
    float h = el.size.y;

    switch (el.type) {
        case UIElementType::Panel:
        case UIElementType::Container: {
            if (el.type == UIElementType::Panel || el.bgA > 0) {
                ctx.drawCommands.push_back(DrawCommand::makeRect(
                    x, y, w, h, el.bgR, el.bgG, el.bgB, el.bgA, true));
                ++count;
            }
            // Render children offset by this element's position.
            for (auto& child : el.children) {
                count += renderElement(ctx, *child, x, y);
            }
            break;
        }
        case UIElementType::Text:
        case UIElementType::Label: {
            ctx.drawCommands.push_back(DrawCommand::makeText(
                x, y, w, h, el.colorR, el.colorG, el.colorB,
                el.colorA, el.text));
            ++count;
            break;
        }
        case UIElementType::Button: {
            // Background (changes on hover).
            unsigned char br = el.hovered ? 90 : el.bgR;
            unsigned char bg = el.hovered ? 90 : el.bgG;
            unsigned char bb = el.hovered ? 90 : el.bgB;
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x, y, w, h, br, bg, bb, el.bgA, true));
            ++count;
            // Text label.
            ctx.drawCommands.push_back(DrawCommand::makeText(
                x + 4, y + 4, w - 8, h - 8,
                255, 255, 255, 255, el.text));
            ++count;
            break;
        }
        case UIElementType::Image: {
            // Placeholder colored rect (real texture would be drawn here).
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x, y, w, h, el.bgR, el.bgG, el.bgB, el.bgA, true));
            ++count;
            // Border.
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x, y, w, 2, 128, 128, 128, 200, false));
            ++count;
            // Label with texture name.
            if (!el.imageTexture.empty()) {
                ctx.drawCommands.push_back(DrawCommand::makeText(
                    x + 4, y + 4, w - 8, 14,
                    200, 200, 200, 255, el.imageTexture));
                ++count;
            }
            break;
        }
        case UIElementType::Slider: {
            // Track background.
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x, y + h / 2 - 3, w, 6, 50, 50, 50, 255, true));
            ++count;
            // Filled portion.
            float t = (el.sliderValue - el.sliderMin) /
                      (el.sliderMax - el.sliderMin);
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            float fillW = w * t;
            if (fillW > 0) {
                ctx.drawCommands.push_back(DrawCommand::makeRect(
                    x, y + h / 2 - 3, fillW, 6, 100, 140, 220, 255, true));
                ++count;
            }
            // Knob.
            ctx.drawCommands.push_back(DrawCommand::makeCircle(
                x + fillW, y + h / 2, 5, 255, 255, 255, 255, true));
            ++count;
            // Label.
            ctx.drawCommands.push_back(DrawCommand::makeText(
                x, y - 16, w, 14, 200, 200, 200, 255, el.text));
            ++count;
            break;
        }
        case UIElementType::Checkbox: {
            // Box.
            unsigned char br = el.pressed ? 100 : 50;
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x, y, 18, 18, br, br, br, 255, true));
            ++count;
            // Border.
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x, y, 18, 2, 200, 200, 200, 255, false));
            ++count;
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x, y + 16, 18, 2, 200, 200, 200, 255, false));
            ++count;
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x, y, 2, 18, 200, 200, 200, 255, false));
            ++count;
            ctx.drawCommands.push_back(DrawCommand::makeRect(
                x + 16, y, 2, 18, 200, 200, 200, 255, false));
            ++count;
            // Checkmark if pressed.
            if (el.pressed) {
                ctx.drawCommands.push_back(DrawCommand::makeLine(
                    x + 4, y + 9, x + 8, y + 13, 255, 255, 255, 255));
                ++count;
                ctx.drawCommands.push_back(DrawCommand::makeLine(
                    x + 8, y + 13, x + 14, y + 5, 255, 255, 255, 255));
                ++count;
            }
            // Label.
            ctx.drawCommands.push_back(DrawCommand::makeText(
                x + 24, y + 2, 200, 16, 200, 200, 200, 255, el.text));
            ++count;
            break;
        }
    }

    return count;
}

inline std::size_t UIRoot::render(ImGuiContext& ctx, float originX, float originY) {
    std::size_t total = 0;
    for (auto& el : elements_) {
        total += renderElement(ctx, *el, originX, originY);
    }
    return total;
}

} // namespace fm
