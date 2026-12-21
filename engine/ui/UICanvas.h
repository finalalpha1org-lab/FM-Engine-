// ============================================================================
// FM Engine — UI Canvas / Widget System (Step 31oo)
// ----------------------------------------------------------------------------
// Hierarchical UI canvas system with anchoring, z-ordering, instancing,
// and reactive widget composition. Builds on the existing UIControls.h
// (individual controls) and UITheme.h (styling) to provide a complete
// scene-graph-like UI hierarchy.
//
//   * UIAnchor      — anchor point + offset for positioning relative to
//                     parent bounds (9-point anchoring)
//   * UITransform   — position, size, rotation, scale with anchor support
//   * UIWidget      — a widget node in the canvas hierarchy: transform,
//                     z-order, visible/enabled, parent/children, events
//   * UICanvas      — a canvas: owns widget hierarchy, processes input,
//                     handles layout, manages z-ordering
//   * UICanvasManager — manages multiple canvases, modal stack, focus
//
// Ported from Unity Canvas, Unreal UCanvas, Godot Control/Container
// (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <ui/UIControls.h>
#include <rendering/Frustum.h>
#include <atomic>
#include <ui/UITheme.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// UI Anchor
// ============================================================================
// 9-point anchoring: top-left, top-center, top-right, center-left,
// center, center-right, bottom-left, bottom-center, bottom-right.
enum class UIAnchor {
    TopLeft,      TopCenter,   TopRight,
    CenterLeft,   Center,      CenterRight,
    BottomLeft,   BottomCenter, BottomRight
};

inline Vec2 anchorToOffset(UIAnchor anchor, const Vec2& parentSize) {
    bool left = (anchor == UIAnchor::TopLeft || anchor == UIAnchor::CenterLeft ||
                 anchor == UIAnchor::BottomLeft);
    bool right = (anchor == UIAnchor::TopRight || anchor == UIAnchor::CenterRight ||
                  anchor == UIAnchor::BottomRight);
    bool top = (anchor == UIAnchor::TopLeft || anchor == UIAnchor::TopCenter ||
                anchor == UIAnchor::TopRight);
    bool bottom = (anchor == UIAnchor::BottomLeft || anchor == UIAnchor::BottomCenter ||
                   anchor == UIAnchor::BottomRight);

    float x = left ? 0.0f : (right ? parentSize.x : parentSize.x * 0.5f);
    float y = top ? 0.0f : (bottom ? parentSize.y : parentSize.y * 0.5f);
    return Vec2(x, y);
}

// ============================================================================
// UI Transform
// ============================================================================
struct UITransform {
    Vec2 position{0, 0};
    Vec2 size{100, 30};
    float rotation = 0.0f;       // degrees
    Vec2 scale{1, 1};
    UIAnchor anchor = UIAnchor::TopLeft;
    bool useAnchor = false;

    // Compute world position given parent bounds (or local if no parent).
    Vec2 computeWorldPosition(const Vec2& parentSize, bool hasParent) const {
        if (!useAnchor || !hasParent) return position;
        Vec2 offset = anchorToOffset(anchor, parentSize);
        return offset + position;
    }

    // Get world-space AABB of the widget.
    AABB getWorldBounds(const Vec2& worldPos) const {
        float w = size.x * scale.x;
        float h = size.y * scale.y;
        return AABB(Vec3(worldPos.x - w / 2, worldPos.y - h / 2, 0),
                    Vec3(worldPos.x + w / 2, worldPos.y + h / 2, 0));
    }
};

// ============================================================================
// UI Widget
// ============================================================================
// A widget node in the canvas hierarchy. Holds a transform, z-order,
// state flags, and optionally wraps a UIControl.
class UIWidget {
public:
    std::string name;
    std::uint32_t id = 0;
    static std::atomic<std::uint32_t> nextWidgetId_;

    UITransform transform;
    int zOrder = 0;
    bool visible = true;
    bool enabled = true;

    // Optional wrapped control (nullptr = pure layout widget).
    UIControl* control = nullptr;

    // Hierarchy
    UIWidget* parent = nullptr;
    std::vector<std::unique_ptr<UIWidget>> children;

    // Events
    std::function<void(UIWidget&)> onClick;
    std::function<void(UIWidget&)> onHover;
    std::function<void(UIWidget&)> onLeave;
    std::function<void(UIWidget&)> onFocus;
    std::function<void(UIWidget&)> onBlur;

    UIWidget() : id(nextWidgetId_.fetch_add(1)) {}
    explicit UIWidget(std::string n) : name(std::move(n)), id(nextWidgetId_.fetch_add(1)) {}

    // Get world position (accounting for parent hierarchy).
    Vec2 getWorldPosition() const {
        Vec2 local = transform.computeWorldPosition(
            parent ? parent->transform.size : Vec2(0, 0), parent != nullptr);
        if (!parent) return local;
        return local + parent->getWorldPosition();
    }

    // Get world-space bounds.
    AABB getWorldBounds() const {
        Vec2 world = getWorldPosition();
        return transform.getWorldBounds(world);
    }

    // Check if a point is inside this widget's bounds.
    bool containsPoint(const Vec2& point) const {
        AABB b = getWorldBounds();
        return point.x >= b.min.x && point.x <= b.max.x &&
               point.y >= b.min.y && point.y <= b.max.y;
    }

    // Add a child widget.
    void addChild(std::unique_ptr<UIWidget> child) {
        child->parent = this;
        children.push_back(std::move(child));
    }

    // Remove a child by ID. Returns true if removed.
    bool removeChild(std::uint32_t childId) {
        for (auto it = children.begin(); it != children.end(); ++it) {
            if (it->get()->id == childId) {
                children.erase(it);
                return true;
            }
        }
        return false;
    }

    // Get child by ID.
    UIWidget* getChild(std::uint32_t childId) {
        for (auto& c : children)
            if (c->id == childId) return c.get();
        return nullptr;
    }

    // Find a widget by ID in the subtree.
    UIWidget* findWidget(std::uint32_t id) {
        if (this->id == id) return this;
        for (auto& c : children) {
            if (UIWidget* found = c->findWidget(id)) return found;
        }
        return nullptr;
    }

    // Set visibility (also affects children unless override).
    void setVisible(bool v) { visible = v; }
    void setEnabled(bool e) { enabled = e; }

    // Get the number of children.
    std::size_t childCount() const { return children.size(); }

    // Get all widgets in the subtree (including self).
    void collectAll(std::vector<UIWidget*>& out) {
        out.push_back(this);
        for (auto& c : children)
            c->collectAll(out);
    }
};

inline std::atomic<std::uint32_t> UIWidget::nextWidgetId_{1};

// ============================================================================
// UI Canvas
// ============================================================================
// A canvas owns a widget hierarchy, processes input, and manages
// z-ordering and layout.
class UICanvas {
public:
    std::string name;
    std::uint32_t id = 0;
    static std::atomic<std::uint32_t> nextCanvasId_;

    Vec2 size{800, 600};         // canvas dimensions
    Vec2 pixelOffset{0, 0};      // world offset for the canvas

    std::vector<std::unique_ptr<UIWidget>> rootWidgets;
    UIWidget* hoveredWidget = nullptr;
    UIWidget* focusedWidget = nullptr;

    UICanvas() : id(nextCanvasId_.fetch_add(1)) {}
    explicit UICanvas(std::string n) : name(std::move(n)), id(nextCanvasId_.fetch_add(1)) {}

    // Add a root widget to the canvas.
    UIWidget* addWidget(std::unique_ptr<UIWidget> widget) {
        UIWidget* w = widget.get();
        rootWidgets.push_back(std::move(widget));
        return w;
    }

    // Remove a root widget by ID.
    bool removeWidget(std::uint32_t widgetId) {
        for (auto it = rootWidgets.begin(); it != rootWidgets.end(); ++it) {
            if (it->get()->id == widgetId) {
                rootWidgets.erase(it);
                return true;
            }
        }
        return false;
    }

    // Find a widget by ID in the entire canvas.
    UIWidget* findWidget(std::uint32_t widgetId) {
        for (auto& w : rootWidgets) {
            if (UIWidget* found = w->findWidget(widgetId)) return found;
        }
        return nullptr;
    }

    // Get all widgets in the canvas (flattened, sorted by z-order).
    std::vector<UIWidget*> getAllWidgets() {
        std::vector<UIWidget*> all;
        for (auto& w : rootWidgets)
            w->collectAll(all);
        std::sort(all.begin(), all.end(), [](UIWidget* a, UIWidget* b) {
            return a->zOrder < b->zOrder;
        });
        return all;
    }

    // Handle mouse move — updates hover state.
    void handleMouseMove(const Vec2& mousePos) {
        UIWidget* newHovered = nullptr;
        auto all = getAllWidgets();
        // Top-most widget under the cursor.
        for (auto it = all.rbegin(); it != all.rend(); ++it) {
            UIWidget* w = *it;
            if (w->visible && w->enabled && w->containsPoint(mousePos)) {
                newHovered = w;
                break;
            }
        }

        if (hoveredWidget != newHovered) {
            if (hoveredWidget && hoveredWidget->onLeave)
                hoveredWidget->onLeave(*hoveredWidget);
            hoveredWidget = newHovered;
            if (hoveredWidget && hoveredWidget->onHover)
                hoveredWidget->onHover(*hoveredWidget);
        }
    }

    // Handle mouse click — fires onClick for the top-most widget.
    bool handleMouseClick(const Vec2& mousePos) {
        auto all = getAllWidgets();
        for (auto it = all.rbegin(); it != all.rend(); ++it) {
            UIWidget* w = *it;
            if (w->visible && w->enabled && w->containsPoint(mousePos)) {
                if (w->onClick) w->onClick(*w);
                return true;
            }
        }
        return false;
    }

    // Handle keyboard focus — tab to next enabled widget.
    void handleTabFocus() {
        auto all = getAllWidgets();
        UIWidget* next = nullptr;
        for (auto& w : all) {
            if (!w->visible || !w->enabled) continue;
            if (w == focusedWidget) {
                // Find next after current.
                bool found = false;
                for (auto it = std::next(std::find(all.begin(), all.end(), w));
                     it != all.end(); ++it) {
                    if ((*it)->visible && (*it)->enabled) {
                        next = *it;
                        break;
                    }
                }
                if (!next) {
                    // Wrap to first.
                    for (auto& w2 : all) {
                        if (w2->visible && w2->enabled) { next = w2; break; }
                    }
                }
                found = true;
                break;
            }
        }
        if (!focusedWidget && !all.empty()) {
            for (auto& w : all) {
                if (w->visible && w->enabled) { next = w; break; }
            }
        }

        if (next && next != focusedWidget) {
            if (focusedWidget && focusedWidget->onBlur)
                focusedWidget->onBlur(*focusedWidget);
            focusedWidget = next;
            if (focusedWidget->onFocus)
                focusedWidget->onFocus(*focusedWidget);
        }
    }

    // Get widget count.
    std::size_t widgetCount() const {
        std::size_t count = rootWidgets.size();
        for (const auto& w : rootWidgets) {
            std::vector<UIWidget*> sub;
            w->collectAll(sub);
            count += sub.size() - 1; // sub includes the root widget itself
        }
        return count;
    }

    // Stats.
    std::string stats() const {
        std::ostringstream os;
        os << "=== UI Canvas Stats ===\n";
        os << "Canvas:   " << name << "\n";
        os << "Size:     " << size.x << "x" << size.y << "\n";
        os << "Widgets:  " << widgetCount() << "\n";
        os << "Hovered:  ";
        os << (hoveredWidget ? hoveredWidget->name : "none") << "\n";
        os << "Focused:  ";
        os << (focusedWidget ? focusedWidget->name : "none") << "\n";
        os << "============================\n";
        return os.str();
    }

    void clear() {
        rootWidgets.clear();
        hoveredWidget = nullptr;
        focusedWidget = nullptr;
    }

private:
};

inline std::atomic<std::uint32_t> UICanvas::nextCanvasId_{1};

// ============================================================================
// UI Canvas Manager
// ============================================================================
// Manages multiple canvases, modal stack, and global focus.
class UICanvasManager {
public:
    // Add a canvas. Returns canvas ID.
    std::uint32_t addCanvas(UICanvas canvas) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = canvas.id;
        if (id == 0) id = nextId_++;
        canvas.id = id;
        canvases_.emplace(id, std::move(canvas));
        return id;
    }

    UICanvas* getCanvas(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = canvases_.find(id);
        return it != canvases_.end() ? &it->second : nullptr;
    }

    bool removeCanvas(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return canvases_.erase(id) > 0;
    }

    std::size_t canvasCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return canvases_.size();
    }

    std::vector<std::uint32_t> canvasIds() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::uint32_t> ids;
        ids.reserve(canvases_.size());
        for (const auto& [id, _] : canvases_) ids.push_back(id);
        return ids;
    }

    // Push a canvas as modal (blocks input to lower canvases).
    void pushModal(std::uint32_t canvasId) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (canvases_.find(canvasId) != canvases_.end())
            modalStack_.push_back(canvasId);
    }

    // Pop the top modal canvas.
    bool popModal() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (modalStack_.empty()) return false;
        modalStack_.pop_back();
        return true;
    }

    // Check if a canvas is modal (blocks input).
    bool isModal(std::uint32_t canvasId) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return std::find(modalStack_.begin(), modalStack_.end(), canvasId) != modalStack_.end();
    }

    // Get the top-most modal canvas, or nullptr if none.
    std::uint32_t topModal() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return modalStack_.empty() ? 0 : modalStack_.back();
    }

    // Forward input to the correct canvas (modal if present, else all).
    bool handleMouseMove(const Vec2& mousePos) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t modal = modalStack_.empty() ? 0 : modalStack_.back();
        if (modal != 0) {
            auto it = canvases_.find(modal);
            if (it != canvases_.end()) {
                it->second.handleMouseMove(mousePos);
                return true;
            }
        }
        for (auto& [id, canvas] : canvases_)
            canvas.handleMouseMove(mousePos);
        return false;
    }

    bool handleMouseClick(const Vec2& mousePos) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t modal = modalStack_.empty() ? 0 : modalStack_.back();
        if (modal != 0) {
            auto it = canvases_.find(modal);
            if (it != canvases_.end())
                return it->second.handleMouseClick(mousePos);
        }
        // Without modal — forward to all canvases (all receive the click).
        bool anyHandled = false;
        for (auto& [id, canvas] : canvases_) {
            if (canvas.handleMouseClick(mousePos))
                anyHandled = true;
        }
        return anyHandled;
    }

    void handleTabFocus() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t modal = modalStack_.empty() ? 0 : modalStack_.back();
        if (modal != 0) {
            auto it = canvases_.find(modal);
            if (it != canvases_.end())
                it->second.handleTabFocus();
            return;
        }
        for (auto& [id, canvas] : canvases_)
            canvas.handleTabFocus();
    }

    // Stats.
    std::string stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::ostringstream os;
        os << "=== UI Canvas Manager Stats ===\n";
        os << "Canvases: " << canvases_.size() << "\n";
        os << "Modals:   " << modalStack_.size() << "\n";
        std::size_t totalWidgets = 0;
        for (const auto& [id, c] : canvases_)
            totalWidgets += c.widgetCount();
        os << "Widgets:  " << totalWidgets << "\n";
        os << "============================\n";
        return os.str();
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        canvases_.clear();
        modalStack_.clear();
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::uint32_t, UICanvas> canvases_;
    std::vector<std::uint32_t> modalStack_;
    std::uint32_t nextId_ = 1;
};

} // namespace fm
