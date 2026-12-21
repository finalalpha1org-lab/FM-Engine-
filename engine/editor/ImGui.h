// ============================================================================
// FM Engine — Immediate-Mode GUI (Step 19e)
// ----------------------------------------------------------------------------
// A header-only immediate-mode GUI framework inspired by Dear ImGui (MIT licensed).
//
// Key concepts ported from Dear ImGui:
//   - Immediate mode: UI code is executed every frame; the library maintains
//     internal state and diffs against the previous frame.
//   - Windows: movable panels with title bars.
//   - Widgets: buttons, checkboxes, radio buttons, sliders, text input,
//     labels, separators, progress bars.
//   - Drawing: a simple command list (rectangles, text, lines, circles) that
//     a backend can render.
//   - Input: mouse position, button state, keyboard input.
//   - Context: a UI context holding window state, input, and drawing commands.
//
// Designed for FM Studio editor (Step 22) and runtime debugging tools.
//
// License: MIT (Dear ImGui original) / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Drawing primitives
// ============================================================================

enum class DrawType { Rectangle, Line, Text, Circle };

struct DrawCommand {
    DrawType type = DrawType::Rectangle;
    float x = 0, y = 0;
    float w = 0, h = 0;
    float x2 = 0, y2 = 0;
    float r = 0;
    unsigned char cr = 0, cg = 0, cb = 0, ca = 255;
    std::string text;
    bool filled = false;

    static DrawCommand makeRect(float px, float py, float pw, float ph,
                                unsigned char r, unsigned char g,
                                unsigned char b, unsigned char a,
                                bool f = false) {
        DrawCommand c; c.type = DrawType::Rectangle;
        c.x = px; c.y = py; c.w = pw; c.h = ph;
        c.cr = r; c.cg = g; c.cb = b; c.ca = a; c.filled = f;
        return c;
    }
    static DrawCommand makeText(float px, float py, float pw, float ph,
                                unsigned char r, unsigned char g,
                                unsigned char b, unsigned char a,
                                const std::string& t) {
        DrawCommand c; c.type = DrawType::Text;
        c.x = px; c.y = py; c.w = pw; c.h = ph;
        c.cr = r; c.cg = g; c.cb = b; c.ca = a; c.text = t;
        return c;
    }
    static DrawCommand makeLine(float px, float py, float px2, float py2,
                                unsigned char r, unsigned char g,
                                unsigned char b, unsigned char a) {
        DrawCommand c; c.type = DrawType::Line;
        c.x = px; c.y = py; c.x2 = px2; c.y2 = py2;
        c.cr = r; c.cg = g; c.cb = b; c.ca = a;
        return c;
    }
    static DrawCommand makeCircle(float px, float py, float rad,
                                  unsigned char r, unsigned char g,
                                  unsigned char b, unsigned char a,
                                  bool f = false) {
        DrawCommand c; c.type = DrawType::Circle;
        c.x = px; c.y = py; c.r = rad;
        c.cr = r; c.cg = g; c.cb = b; c.ca = a; c.filled = f;
        return c;
    }
};

// ============================================================================
// ImGuiContext — holds all UI state
// ============================================================================

struct ImGuiContext {
    std::vector<DrawCommand> drawCommands;

    float mouseX = 0, mouseY = 0;
    bool mouseDown[5] = {false, false, false, false, false};
    bool mouseClicked[5] = {false, false, false, false, false};
    std::string keyboardInput;

    struct WindowState {
        bool open = true;
        float posX = 0, posY = 0;
        float sizeX = 300, sizeY = 200;
        float contentY = 0;  // Y offset for content (below title bar)
    };
    std::unordered_map<std::string, WindowState> windows;
    std::string currentWindow;

    float padding = 8.0f;
    float spacing = 4.0f;
    float fontSize = 14.0f;
    float buttonHeight = 28.0f;

    std::vector<std::uint32_t> idStack;
    std::uint32_t nextId = 1;

    bool initialized = false;
    float frameTime = 0.0f;

    void (*onDraw)(const std::vector<DrawCommand>&) = nullptr;

    void beginFrame(float dt) {
        frameTime = dt;
        for (int i = 0; i < 5; ++i) mouseClicked[i] = false;
        drawCommands.clear();
        idStack.clear();
        currentWindow.clear();
        initialized = true;
    }

    void endFrame() {
        if (onDraw) onDraw(drawCommands);
    }

    std::uint32_t getId(const std::string& label) {
        std::uint32_t seed = 2166136261u;
        for (char c : label) {
            seed ^= static_cast<unsigned char>(c);
            seed *= 16777619u;
        }
        seed ^= static_cast<std::uint32_t>(idStack.size());
        seed ^= nextId++;
        return seed;
    }

    void pushId(std::uint32_t id) { idStack.push_back(id); }
    void popId() { if (!idStack.empty()) idStack.pop_back(); }

    bool isMouseHovering(float x, float y, float w, float h) {
        return mouseX >= x && mouseX < x + w &&
               mouseY >= y && mouseY < y + h;
    }
    bool isMouseDown(int b = 0) { return mouseDown[b]; }
    bool isMouseClicked(int b = 0) { return mouseClicked[b]; }
    void setMousePos(float x, float y) { mouseX = x; mouseY = y; }
    void setMouseDown(int b, bool down) {
        mouseDown[b] = down;
        if (down) mouseClicked[b] = true;
    }
};

// ============================================================================
// ImGui — main API
// ============================================================================

class ImGui {
public:
    static bool begin(ImGuiContext& ctx, const std::string& name,
                      bool* pOpen = nullptr) {
        auto& win = ctx.windows[name];
        if (!win.open) {
            if (pOpen) *pOpen = false;
            return false;
        }
        ctx.currentWindow = name;
        win.contentY = 0;

        if (pOpen) *pOpen = true;

        ctx.drawCommands.push_back(DrawCommand::makeRect(
            win.posX, win.posY, win.sizeX, win.sizeY, 40, 40, 40, 255, true));
        float titleH = 28.0f;
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            win.posX, win.posY, win.sizeX, titleH, 60, 60, 60, 255, true));
        ctx.drawCommands.push_back(DrawCommand::makeText(
            win.posX + ctx.padding, win.posY + 6,
            0, titleH, 255, 255, 255, 255, name));

        return true;
    }

    static void end(ImGuiContext& ctx) {
        ctx.currentWindow.clear();
    }

    static void separator(ImGuiContext& ctx) {
        auto& win = ctx.windows[ctx.currentWindow];
        float y = win.posY + win.sizeY;
        ctx.drawCommands.push_back(DrawCommand::makeLine(
            win.posX + ctx.padding, y,
            win.posX + win.sizeX - ctx.padding, y,
            100, 100, 100, 255));
    }

    static void spacing(ImGuiContext& ctx) { (void)ctx; }
    static void indent(ImGuiContext& ctx, float = 16) { (void)ctx; }
    static void unindent(ImGuiContext& ctx, float = 16) { (void)ctx; }

    static bool button(ImGuiContext& ctx, const std::string& label,
                       bool enabled = true) {
        ctx.pushId(ctx.getId(label + ctx.currentWindow));
        auto& win = ctx.windows[ctx.currentWindow];
        float x = win.posX + ctx.padding;
        float y = win.posY + win.sizeY + ctx.padding;
        float w = static_cast<float>(label.size()) * ctx.fontSize * 0.6f + 24.0f;
        float h = ctx.buttonHeight;

        bool hover = enabled && ctx.isMouseHovering(x, y, w, h);
        bool clicked = hover && ctx.isMouseClicked(0);

        unsigned char bg = !enabled ? 30 : (hover ? 80 : 50);
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y, w, h, bg, bg, bg, enabled ? 255 : 128, true));
        ctx.drawCommands.push_back(DrawCommand::makeText(
            x + (w - label.size() * ctx.fontSize * 0.6f) / 2,
            y + (h - ctx.fontSize) / 2,
            0, h, 255, 255, 255, 255, label));

        win.sizeY += h + ctx.spacing;
        ctx.popId();
        return clicked;
    }

    static bool checkbox(ImGuiContext& ctx, const std::string& label,
                         bool* pValue) {
        ctx.pushId(ctx.getId(label + ctx.currentWindow));
        auto& win = ctx.windows[ctx.currentWindow];
        float x = win.posX + ctx.padding;
        float y = win.posY + win.sizeY + ctx.padding;
        float box = 16.0f;

        bool hover = ctx.isMouseHovering(x, y, box, box);
        bool clicked = hover && ctx.isMouseClicked(0);
        if (clicked && pValue) *pValue = !*pValue;

        unsigned char bg = *pValue ? 100 : 40;
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y, box, box, bg, bg, bg, 255, true));
        if (*pValue) {
            ctx.drawCommands.push_back(DrawCommand::makeLine(
                x + 3, y + 8, x + 7, y + 4, 255, 255, 255, 255));
            ctx.drawCommands.push_back(DrawCommand::makeLine(
                x + 7, y + 4, x + 13, y + 12, 255, 255, 255, 255));
        }
        ctx.drawCommands.push_back(DrawCommand::makeText(
            x + box + ctx.spacing, y + 2,
            0, box, 200, 200, 200, 255, label));

        win.sizeY += box + ctx.spacing;
        ctx.popId();
        return clicked;
    }

    static bool radioButton(ImGuiContext& ctx, const std::string& label,
                            int* pValue, int value) {
        ctx.pushId(ctx.getId(label + ctx.currentWindow));
        auto& win = ctx.windows[ctx.currentWindow];
        float x = win.posX + ctx.padding;
        float y = win.posY + win.sizeY + ctx.padding;
        float sz = 12.0f;

        bool hover = ctx.isMouseHovering(x, y, sz, sz);
        bool clicked = hover && ctx.isMouseClicked(0);
        if (clicked && pValue) *pValue = value;

        bool sel = (*pValue == value);
        ctx.drawCommands.push_back(DrawCommand::makeCircle(
            x + sz / 2, y + sz / 2, sz / 2,
            sel ? 100 : 40, sel ? 100 : 40, sel ? 100 : 40, 255, false));
        if (sel) {
            ctx.drawCommands.push_back(DrawCommand::makeCircle(
                x + sz / 2, y + sz / 2, sz / 4,
                255, 255, 255, 255, true));
        }
        ctx.drawCommands.push_back(DrawCommand::makeText(
            x + sz + ctx.spacing, y + 2,
            0, sz, 200, 200, 200, 255, label));

        win.sizeY += sz + ctx.spacing;
        ctx.popId();
        return clicked;
    }

    static bool sliderInt(ImGuiContext& ctx, const std::string& label,
                          int* pValue, int minVal, int maxVal) {
        ctx.pushId(ctx.getId(label + ctx.currentWindow));
        auto& win = ctx.windows[ctx.currentWindow];
        float x = win.posX + ctx.padding;
        float y = win.posY + win.sizeY + ctx.padding;
        float w = win.sizeX - ctx.padding * 2;
        float h = 20.0f;

        float t = (maxVal > minVal)
            ? static_cast<float>(*pValue - minVal) / (maxVal - minVal) : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);

        bool hover = ctx.isMouseHovering(x, y, w, h);
        bool drag = hover && ctx.isMouseDown(0);
        if (drag) {
            float nt = std::clamp((ctx.mouseX - x) / w, 0.0f, 1.0f);
            *pValue = static_cast<int>(nt * (maxVal - minVal) + minVal);
        }

        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y + h / 2 - 2, w, 4, 50, 50, 50, 255, true));
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y + h / 2 - 2, t * w, 4, 100, 100, 100, 255, true));
        ctx.drawCommands.push_back(DrawCommand::makeCircle(
            x + t * w, y + h / 2, 6, 200, 200, 200, 255, true));
        ctx.drawCommands.push_back(DrawCommand::makeText(
            x, y + h + 4, 0, ctx.fontSize, 200, 200, 200, 255, label));

        win.sizeY += h + ctx.spacing + ctx.fontSize + 4;
        ctx.popId();
        return drag;
    }

    static bool sliderFloat(ImGuiContext& ctx, const std::string& label,
                            float* pValue, float minVal, float maxVal,
                            float step = 0.01f) {
        ctx.pushId(ctx.getId(label + ctx.currentWindow));
        auto& win = ctx.windows[ctx.currentWindow];
        float x = win.posX + ctx.padding;
        float y = win.posY + win.sizeY + ctx.padding;
        float w = win.sizeX - ctx.padding * 2;
        float h = 20.0f;

        float range = maxVal - minVal;
        float t = (range > 0) ? (*pValue - minVal) / range : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);

        bool hover = ctx.isMouseHovering(x, y, w, h);
        bool drag = hover && ctx.isMouseDown(0);
        if (drag) {
            float nt = std::clamp((ctx.mouseX - x) / w, 0.0f, 1.0f);
            float val = nt * range + minVal;
            if (step > 0)
                val = minVal + std::round((val - minVal) / step) * step;
            *pValue = std::clamp(val, minVal, maxVal);
        }

        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y + h / 2 - 2, w, 4, 50, 50, 50, 255, true));
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y + h / 2 - 2, t * w, 4, 100, 100, 100, 255, true));
        ctx.drawCommands.push_back(DrawCommand::makeCircle(
            x + t * w, y + h / 2, 6, 200, 200, 200, 255, true));
        ctx.drawCommands.push_back(DrawCommand::makeText(
            x, y + h + 4, 0, ctx.fontSize, 200, 200, 200, 255, label));

        win.sizeY += h + ctx.spacing + ctx.fontSize + 4;
        ctx.popId();
        return drag;
    }

    static bool inputText(ImGuiContext& ctx, const std::string& label,
                          std::string* pValue) {
        ctx.pushId(ctx.getId(label + ctx.currentWindow));
        auto& win = ctx.windows[ctx.currentWindow];
        float x = win.posX + ctx.padding;
        float y = win.posY + win.sizeY + ctx.padding;
        float w = win.sizeX - ctx.padding * 2;
        float h = ctx.buttonHeight;

        bool hover = ctx.isMouseHovering(x, y, w, h);
        bool focused = hover && ctx.isMouseDown(0);

        if (focused && !ctx.mouseDown[0]) ctx.keyboardInput.clear();

        unsigned char bg = focused ? 80 : 40;
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y, w, h, bg, bg, bg, 255, false));
        ctx.drawCommands.push_back(DrawCommand::makeText(
            x + ctx.padding, y + (h - ctx.fontSize) / 2,
            0, h, 255, 255, 255, 255,
            pValue->empty() ? label : *pValue));

        if (focused) {
            for (char c : ctx.keyboardInput) {
                if (c == '\n' || c == '\r') break;
                pValue->push_back(c);
            }
        }

        win.sizeY += h + ctx.spacing;
        ctx.popId();
        return focused;
    }

    static void labelText(ImGuiContext& ctx, const std::string& label,
                          bool colored = false) {
        auto& win = ctx.windows[ctx.currentWindow];
        float x = win.posX + ctx.padding;
        float y = win.posY + win.sizeY + ctx.padding;
        unsigned char r = colored ? 255 : 200;
        unsigned char g = colored ? 100 : 200;
        unsigned char b = colored ? 100 : 200;
        ctx.drawCommands.push_back(DrawCommand::makeText(
            x, y, 0, ctx.fontSize, r, g, b, 255, label));
        win.sizeY += ctx.fontSize + ctx.spacing;
    }

    static void progressBar(ImGuiContext& ctx, float fraction) {
        auto& win = ctx.windows[ctx.currentWindow];
        float x = win.posX + ctx.padding;
        float y = win.posY + win.sizeY + ctx.padding;
        float w = win.sizeX - ctx.padding * 2;
        float h = 16.0f;
        fraction = std::clamp(fraction, 0.0f, 1.0f);
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y, w, h, 40, 40, 40, 255, true));
        ctx.drawCommands.push_back(DrawCommand::makeRect(
            x, y, fraction * w, h, 80, 80, 80, 255, true));
        win.sizeY += h + ctx.spacing;
    }

    static ImGuiContext::WindowState* currentWindow(ImGuiContext& ctx) {
        auto it = ctx.windows.find(ctx.currentWindow);
        return (it != ctx.windows.end()) ? &it->second : nullptr;
    }

    static void setWindowPos(ImGuiContext& ctx, const std::string& name,
                             float x, float y) {
        auto& win = ctx.windows[name];
        win.posX = x; win.posY = y;
    }

    static void setWindowSize(ImGuiContext& ctx, const std::string& name,
                              float w, float h) {
        auto& win = ctx.windows[name];
        win.sizeX = w; win.sizeY = h;
    }
};

} // namespace fm
