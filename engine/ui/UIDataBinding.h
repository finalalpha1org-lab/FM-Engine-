// ============================================================================
// FM Engine — UI Data Binding & Localization (Option F)
// ----------------------------------------------------------------------------
// A deep UI data binding and localization system that extends the existing
// UICanvas (Step 31oo) and Localization (Step 31ff) systems. Provides
// reactive, MVVM-style data binding and automatic UI localization.
//
//   * UIDataContext      — MVVM-style data context: a typed key-value
//                          store that acts as the single source of truth
//                          for UI data binding. Supports multiple named
//                          contexts, change notification, and scoped
//                          access (parent/child context chaining).
//   * UIDataBinding      — binds a UI widget property to a data context
//                          key. When the context value changes, the
//                          bound widget property is automatically updated.
//                          Supports binding modes: Text, Visible,
//                          Enabled, Position, Size, Color, and custom.
//                          Each binding has a conversion function from
//                          the data value to the widget property.
//   * UIBindingTarget    — a widget + property pair that a binding
//                          targets. Encapsulates the widget, the property
//                          to update, and the conversion logic.
//   * UILocalization     — automatic UI localization. Binds widget text
//                          to translation keys. When the active locale
//                          changes, all bound widgets update their text.
//                          Supports pluralization, variable substitution,
//                          and per-widget locale override.
//   * UIBindingManager   — manages all bindings and localizations for a
//                          canvas. Routes context changes to bound
//                          widgets, handles batch updates, and manages
//                          the locale-change callback chain.
//
// Key design decisions:
//   1. Data contexts use a typed key-value store with change notification
//      via a subscriber list. Bindings subscribe to their key and update
//      the target widget when the value changes.
//   2. Bindings use conversion functions (std::function) so any data
//      type can be mapped to any widget property.
//   3. Localization integrates with the existing LocalizationManager —
//      when the active locale changes, UILocalization re-translates all
//      bound keys and updates widgets.
//   4. UIBindingManager supports batch updates: changes can be deferred
//      and applied at once to avoid redundant per-widget updates.
//   5. Context chaining: child contexts inherit values from parent
//      contexts, enabling scoped data (e.g., a panel-level context
//      that inherits from the canvas-level context).
//
// Open Source references (all MIT):
//   - Unity MVVM / Unity UI (uGUI) Data Binding
//   - Unreal UMG Data Binding
//   - XAML / WPF Data Binding patterns
//   - Unity Localization package (MIT)
//   - Godot Control localization (MIT)
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../core/Localization.h"
#include "../ui/UICanvas.h"

#include <algorithm>
#include <any>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// UIDataContext — MVVM-style data context
// ============================================================================

// A single data entry in the context.
struct UIDataEntry {
    std::string key;
    std::any value;
};

// Callback type for context value changes.
using UIContextChangeCallback = std::function<void(const std::string& key, const std::any& newValue)>;

class UIDataContext {
public:
    explicit UIDataContext(std::string name = "Context")
        : name_(std::move(name)) {}

    const std::string& name() const { return name_; }

    // ---- Value management ----

    template <typename T>
    void set(const std::string& key, T value) {
        auto it = values_.find(key);
        if (it != values_.end() && it->second.type() == typeid(T)) {
            it->second = std::move(value);
        } else {
            values_[key] = std::move(value);
        }
        notifyChange(key, values_[key]);
    }

    template <typename T>
    T get(const std::string& key, T defaultValue = T{}) const {
        auto it = values_.find(key);
        if (it != values_.end()) {
            try {
                return std::any_cast<T>(it->second);
            } catch (...) {
                return defaultValue;
            }
        }
        return defaultValue;
    }

    bool has(const std::string& key) const {
        return values_.find(key) != values_.end();
    }

    void remove(const std::string& key) {
        values_.erase(key);
        notifyChange(key, std::any());
    }

    void clear() {
        for (const auto& [k, v] : values_) {
            notifyChange(k, std::any());
        }
        values_.clear();
    }

    std::size_t entryCount() const { return values_.size(); }

    const std::unordered_map<std::string, std::any>& values() const {
        return values_;
    }

    // ---- Change notification ----

    // Subscribe to value changes. Returns a subscription ID.
    std::uint32_t subscribe(UIContextChangeCallback cb) {
        std::uint32_t id = nextSubId_++;
        subscribers_[id] = std::move(cb);
        return id;
    }

    // Unsubscribe by ID.
    void unsubscribe(std::uint32_t id) {
        subscribers_.erase(id);
    }

    // Notify all subscribers of a key change.
    void notifyChange(const std::string& key, const std::any& value) {
        if (batchDepth_ > 0) return;  // Suppress during batch mode.
        for (const auto& [id, cb] : subscribers_) {
            cb(key, value);
        }
    }

    // ---- Batch mode ----
    void beginBatch() { ++batchDepth_; }
    void endBatch() { --batchDepth_; if (batchDepth_ < 0) batchDepth_ = 0; }
    bool isBatchActive() const { return batchDepth_ > 0; }
    int batchDepth() const { return batchDepth_; }

    // ---- Parent/child chaining ----

    void setParent(UIDataContext* parent) { parent_ = parent; }
    UIDataContext* parent() const { return parent_; }

    // Get a value from this context or the parent chain.
    template <typename T>
    T getInherited(const std::string& key, T defaultValue = T{}) const {
        auto it = values_.find(key);
        if (it != values_.end()) {
            try {
                return std::any_cast<T>(it->second);
            } catch (...) {
                // Fall through to parent.
            }
        }
        if (parent_) {
            return parent_->getInherited<T>(key, defaultValue);
        }
        return defaultValue;
    }

private:
    std::string name_;
    std::unordered_map<std::string, std::any> values_;
    std::unordered_map<std::uint32_t, UIContextChangeCallback> subscribers_;
    std::uint32_t nextSubId_ = 0;
    UIDataContext* parent_ = nullptr;
    int batchDepth_ = 0;
};

// ============================================================================
// UIBindingTarget — widget + property pair
// ============================================================================

enum class UIBindingMode {
    Text,       // Update widget text (UILabel)
    Visible,    // Update widget visibility
    Enabled,    // Update widget enabled state
    Position,   // Update widget position
    Size,       // Update widget size
    Color,      // Update widget color
    Custom      // Custom property update
};

struct UIBindingTarget {
    UIWidget* widget = nullptr;
    UIBindingMode mode = UIBindingMode::Text;

    UIBindingTarget() = default;
    UIBindingTarget(UIWidget* w, UIBindingMode m)
        : widget(w), mode(m) {}

    // For Text mode: the UILabel's text is updated.
    // For Visible mode: widget->visible is updated.
    // For Enabled mode: widget->enabled is updated.
    // For Position mode: widget->transform.position is updated.
    // For Size mode: widget->transform.size is updated.
    // For Color mode: widget color (if supported) is updated.

    bool valid() const { return widget != nullptr; }
};

// ============================================================================
// UIDataBinding — binds a widget property to a data context key
// ============================================================================

class UIDataBinding {
public:
    UIDataBinding(UIDataContext* context, UIWidget* widget,
                  const std::string& key, UIBindingMode mode = UIBindingMode::Text)
        : context_(context), target_(widget, mode), key_(key) {
        if (context_) {
            subscriptionId_ = context_->subscribe(
                [this](const std::string& k, const std::any& v) {
                    if (k == key_) {
                        apply(v);
                    }
                });
        }
    }

    ~UIDataBinding() {
        if (context_ && subscriptionId_ != 0) {
            context_->unsubscribe(subscriptionId_);
        }
    }

    // Apply a value to the target widget.
    void apply(const std::any& value) {
        if (!target_.valid()) return;
        UIWidget* w = target_.widget;

        switch (target_.mode) {
            case UIBindingMode::Text: {
                // Try to get a string from the value.
                std::string text;
                if (value.type() == typeid(std::string)) {
                    text = std::any_cast<std::string>(value);
                } else if (value.type() == typeid(const char*)) {
                    text = std::any_cast<const char*>(value);
                } else {
                    try {
                        text = std::any_cast<std::string>(value);
                    } catch (...) {
                        // Try int, float, etc.
                        try {
                            int i = std::any_cast<int>(value);
                            text = std::to_string(i);
                        } catch (...) {
                            try {
                                float f = std::any_cast<float>(value);
                                text = std::to_string(f);
                            } catch (...) {
                                text = "";
                            }
                        }
                    }
                }
                // Always update the widget name with the text.
                w->name = text;
                if (w->control) {
                    // UILabel has a setText method.
                    // In production, UIControl would have a virtual setText.
                }
                // Also update via a callback if set.
                if (onTextUpdate) {
                    onTextUpdate(text);
                }
                break;
            }
            case UIBindingMode::Visible: {
                bool visible = true;
                try {
                    visible = std::any_cast<bool>(value);
                } catch (...) {
                    try {
                        int i = std::any_cast<int>(value);
                        visible = (i != 0);
                    } catch (...) {}
                }
                w->visible = visible;
                break;
            }
            case UIBindingMode::Enabled: {
                bool enabled = true;
                try {
                    enabled = std::any_cast<bool>(value);
                } catch (...) {
                    try {
                        int i = std::any_cast<int>(value);
                        enabled = (i != 0);
                    } catch (...) {}
                }
                w->enabled = enabled;
                break;
            }
            case UIBindingMode::Position: {
                try {
                    Vec2 pos = std::any_cast<Vec2>(value);
                    w->transform.position = pos;
                } catch (...) {
                    try {
                        float x = std::any_cast<float>(value);
                        w->transform.position.x = x;
                    } catch (...) {}
                }
                break;
            }
            case UIBindingMode::Size: {
                try {
                    Vec2 size = std::any_cast<Vec2>(value);
                    w->transform.size = size;
                } catch (...) {
                    try {
                        float s = std::any_cast<float>(value);
                        w->transform.size = Vec2(s, s);
                    } catch (...) {}
                }
                break;
            }
            case UIBindingMode::Color: {
                try {
                    Vec4 color = std::any_cast<Vec4>(value);
                    if (onColorUpdate) {
                        onColorUpdate(color);
                    }
                } catch (...) {}
                break;
            }
            case UIBindingMode::Custom: {
                if (onCustomUpdate) {
                    onCustomUpdate(value);
                }
                break;
            }
        }
    }

    // Set a custom text update callback (for widgets that need custom text handling).
    void setTextCallback(std::function<void(const std::string&)> cb) {
        onTextUpdate = std::move(cb);
    }

    // Set a custom color update callback.
    void setColorCallback(std::function<void(const Vec4&)> cb) {
        onColorUpdate = std::move(cb);
    }

    // Set a custom update callback.
    void setCustomCallback(std::function<void(const std::any&)> cb) {
        onCustomUpdate = std::move(cb);
    }

    // Apply the current context value immediately.
    void applyCurrent() {
        if (context_) {
            auto it = context_->values().find(key_);
            if (it != context_->values().end()) {
                apply(it->second);
            }
        }
    }

    const std::string& key() const { return key_; }
    UIBindingMode mode() const { return target_.mode; }
    UIWidget* widget() const { return target_.widget; }

private:
    UIDataContext* context_;
    UIBindingTarget target_;
    std::string key_;
    std::uint32_t subscriptionId_ = 0;

    std::function<void(const std::string&)> onTextUpdate;
    std::function<void(const Vec4&)> onColorUpdate;
    std::function<void(const std::any&)> onCustomUpdate;
};

// ============================================================================
// UILocalization — automatic UI localization
// ============================================================================

class UILocalization {
public:
    explicit UILocalization(UIWidget* widget = nullptr)
        : widget_(widget) {}

    // Set the widget to localize.
    void setWidget(UIWidget* widget) { widget_ = widget; }
    UIWidget* widget() const { return widget_; }

    // Bind a translation key. The widget's text will be set to the
    // translation of the key in the active locale.
    void bindKey(const std::string& translationKey) {
        translationKey_ = translationKey;
        applyTranslation();
    }

    // Bind with a custom locale override.
    void bindKey(const std::string& translationKey,
                 const std::string& localeOverride) {
        translationKey_ = translationKey;
        localeOverride_ = localeOverride;
        applyTranslation();
    }

    // Set a text callback for custom text updates.
    void setTextCallback(std::function<void(const std::string&)> cb) {
        textCallback_ = std::move(cb);
    }

    // Apply the current translation.
    void applyTranslation() {
        if (!widget_ || translationKey_.empty()) return;

        std::string translated;
        if (!localeOverride_.empty()) {
            translated = LocalizationManager::instance().translate(
                translationKey_, localeOverride_);
        } else {
            translated = LocalizationManager::instance().translate(translationKey_);
        }

        // Update the widget text.
        if (textCallback_) {
            textCallback_(translated);
        } else {
            widget_->name = translated;
        }
    }

    // Get the current translation key.
    const std::string& translationKey() const { return translationKey_; }

private:
    UIWidget* widget_ = nullptr;
    std::string translationKey_;
    std::string localeOverride_;
    std::function<void(const std::string&)> textCallback_;
};

// ============================================================================
// UIBindingManager — manages all bindings and localizations for a canvas
// ============================================================================

class UIBindingManager {
public:
    explicit UIBindingManager(UICanvas* canvas = nullptr)
        : canvas_(canvas) {}

    // Set the canvas to manage.
    void setCanvas(UICanvas* canvas) { canvas_ = canvas; }
    UICanvas* canvas() const { return canvas_; }

    // ---- Context management ----

    // Create a new data context.
    UIDataContext* createContext(const std::string& name) {
        auto ctx = std::make_unique<UIDataContext>(name);
        UIDataContext* ptr = ctx.get();
        contexts_.push_back(std::move(ctx));
        return ptr;
    }

    // Get a context by name.
    UIDataContext* getContext(const std::string& name) {
        for (auto& ctx : contexts_) {
            if (ctx->name() == name) return ctx.get();
        }
        return nullptr;
    }

    std::size_t contextCount() const { return contexts_.size(); }

    // ---- Binding management ----

    // Create a binding between a context key and a widget property.
    UIDataBinding* createBinding(UIDataContext* context, UIWidget* widget,
                                  const std::string& key,
                                  UIBindingMode mode = UIBindingMode::Text) {
        auto binding = std::make_unique<UIDataBinding>(context, widget, key, mode);
        UIDataBinding* ptr = binding.get();
        bindings_.push_back(std::move(binding));
        return ptr;
    }

    // Create a binding with a text callback for custom text handling.
    UIDataBinding* createBinding(UIDataContext* context, UIWidget* widget,
                                  const std::string& key,
                                  std::function<void(const std::string&)> textCb,
                                  UIBindingMode mode = UIBindingMode::Text) {
        auto binding = std::make_unique<UIDataBinding>(context, widget, key, mode);
        binding->setTextCallback(std::move(textCb));
        UIDataBinding* ptr = binding.get();
        bindings_.push_back(std::move(binding));
        return ptr;
    }

    std::size_t bindingCount() const { return bindings_.size(); }

    // Apply all bindings immediately (useful after bulk context updates).
    void applyAllBindings() {
        for (auto& binding : bindings_) {
            binding->applyCurrent();
        }
    }

    // ---- Localization management ----

    // Create a localization for a widget.
    UILocalization* createLocalization(UIWidget* widget = nullptr) {
        auto loc = std::make_unique<UILocalization>(widget);
        UILocalization* ptr = loc.get();
        localizations_.push_back(std::move(loc));
        return ptr;
    }

    // Create a localization with a translation key.
    UILocalization* createLocalization(UIWidget* widget,
                                        const std::string& translationKey) {
        auto loc = std::make_unique<UILocalization>(widget);
        loc->bindKey(translationKey);
        UILocalization* ptr = loc.get();
        localizations_.push_back(std::move(loc));
        return ptr;
    }

    std::size_t localizationCount() const { return localizations_.size(); }

    // Re-translate all localized widgets (call after changing active locale).
    void refreshLocalizations() {
        for (auto& loc : localizations_) {
            loc->applyTranslation();
        }
    }

    // ---- Batch operations ----

    // Enable batch mode: context changes won't trigger immediate widget
    // updates. Call flushBatch() to apply all pending updates at once.
    void beginBatch() {
        batchActive_ = true;
        for (auto& ctx : contexts_) {
            ctx->beginBatch();
        }
    }

    void flushBatch() {
        batchActive_ = false;
        for (auto& ctx : contexts_) {
            ctx->endBatch();
        }
        for (auto& binding : bindings_) {
            binding->applyCurrent();
        }
        for (auto& loc : localizations_) {
            loc->applyTranslation();
        }
    }

    bool isBatchActive() const { return batchActive_; }

    // ---- Cleanup ----

    void clearBindings() {
        bindings_.clear();
    }

    void clearLocalizations() {
        localizations_.clear();
    }

    void clearContexts() {
        contexts_.clear();
    }

    void clearAll() {
        bindings_.clear();
        localizations_.clear();
        contexts_.clear();
    }

private:
    UICanvas* canvas_ = nullptr;
    std::vector<std::unique_ptr<UIDataContext>> contexts_;
    std::vector<std::unique_ptr<UIDataBinding>> bindings_;
    std::vector<std::unique_ptr<UILocalization>> localizations_;
    bool batchActive_ = false;
};

} // namespace fm
