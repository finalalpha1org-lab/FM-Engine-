// ============================================================================
// FM Engine — UI: Theme & Style System (Step 27o)
// ----------------------------------------------------------------------------
// Provides a themeable UI style system: color palettes, typography,
// spacing, and component-specific styles for buttons, panels, text, and
// inputs. Themes can be applied, switched, merged, and serialized.
//
//   UIColorToken   — named color from a palette
//   UITypography   — font size, spacing, and color settings
//   UIStyle        — complete style for one UI component type
//   UITheme        — collection of styles + palette + typography
//   UIThemeManager — manages active theme, presets, and switching
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "core/Math.h"
#include "shared/Json.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// UI component types
// ============================================================================

enum class UIComponent {
    Button,
    Panel,
    Text,
    Input,
    Checkbox,
    Slider,
    Scrollbar,
    Dropdown,
    Unknown,
};

// ============================================================================
// UIColorToken — a color reference from the palette
// ============================================================================

// A color that can reference a named palette entry or be a direct value.
struct UIColorToken {
    std::string paletteEntry;  // empty = direct color
    Vec4 directColor{1.0f, 1.0f, 1.0f, 1.0f};
    bool usePalette = false;   // if true, resolve from palette

    static UIColorToken fromDirect(const Vec4& color) {
        UIColorToken t;
        t.directColor = color;
        t.usePalette = false;
        return t;
    }

    static UIColorToken fromPalette(const std::string& entry) {
        UIColorToken t;
        t.paletteEntry = entry;
        t.usePalette = true;
        return t;
    }

    Vec4 resolve(const std::unordered_map<std::string, Vec4>& palette) const {
        if (usePalette) {
            auto it = palette.find(paletteEntry);
            if (it != palette.end()) return it->second;
            return Vec4(0.0f, 0.0f, 0.0f, 1.0f);  // fallback to black
        }
        return directColor;
    }
};

// ============================================================================
// UITypography — font and text settings
// ============================================================================

struct UITypography {
    int fontSize = 16;          // in pixels
    float lineSpacing = 1.2f;   // multiplier
    float letterSpacing = 0.0f; // in pixels
    UIColorToken textColor = UIColorToken::fromDirect(Vec4(1.0f, 1.0f, 1.0f, 1.0f));
    std::string fontFamily = "sans-serif";
    bool bold = false;
    bool italic = false;
};

// ============================================================================
// UIStyle — full style for one component type
// ============================================================================

struct UIStyle {
    // ---- Layout ----
    float padding = 8.0f;
    float margin = 4.0f;
    Vec2 minSize{0.0f, 0.0f};
    Vec2 preferredSize{100.0f, 32.0f};

    // ---- Colors ----
    UIColorToken backgroundColor = UIColorToken::fromDirect(Vec4(0.0f, 0.0f, 0.0f, 0.0f));
    UIColorToken borderColor = UIColorToken::fromDirect(Vec4(0.3f, 0.3f, 0.3f, 1.0f));
    float borderRadius = 0.0f;
    float borderWidth = 1.0f;

    // ---- Typography ----
    UITypography typography;

    // ---- States ----
    UIColorToken hoverColor = UIColorToken::fromDirect(Vec4(0.2f, 0.2f, 0.2f, 0.8f));
    UIColorToken pressedColor = UIColorToken::fromDirect(Vec4(0.1f, 0.1f, 0.1f, 0.9f));
    UIColorToken disabledColor = UIColorToken::fromDirect(Vec4(0.5f, 0.5f, 0.5f, 0.5f));
    UIColorToken focusColor = UIColorToken::fromDirect(Vec4(0.0f, 0.5f, 1.0f, 0.8f));

    // ---- Shadow ----
    bool shadowEnabled = false;
    UIColorToken shadowColor = UIColorToken::fromDirect(Vec4(0.0f, 0.0f, 0.0f, 0.5f));
    float shadowOffsetX = 2.0f;
    float shadowOffsetY = 2.0f;
    float shadowBlur = 4.0f;
};

// ============================================================================
// UITheme — complete theme: palette + styles + typography defaults
// ============================================================================

class UITheme {
public:
    UITheme() { buildDefault(); }

    explicit UITheme(const std::string& name) : name_(name) { buildDefault(); }

    // ---- Identity ----
    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    // ---- Palette ----
    void setPaletteColor(const std::string& key, const Vec4& color) {
        palette_[key] = color;
    }
    Vec4 getPaletteColor(const std::string& key) const {
        auto it = palette_.find(key);
        if (it != palette_.end()) return it->second;
        return Vec4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    const std::unordered_map<std::string, Vec4>& palette() const { return palette_; }

    // ---- Styles ----
    void setStyle(UIComponent component, const UIStyle& style) {
        styles_[static_cast<int>(component)] = style;
    }
    const UIStyle& getStyle(UIComponent component) const {
        auto it = styles_.find(static_cast<int>(component));
        if (it != styles_.end()) return it->second;
        static UIStyle defaultStyle;
        return defaultStyle;
    }
    UIStyle& getStyleMutable(UIComponent component) {
        return styles_[static_cast<int>(component)];
    }
    bool hasStyle(UIComponent component) const {
        return styles_.find(static_cast<int>(component)) != styles_.end();
    }

    // ---- Typography default ----
    void setDefaultTypography(const UITypography& typo) { defaultTypography_ = typo; }
    const UITypography& defaultTypography() const { return defaultTypography_; }

    // ---- Build default theme ----
    void buildDefault();

    // ---- Merge ----
    // Merges another theme's non-default values into this one.
    void merge(const UITheme& other);

    // ---- Serialize / Deserialize ----
    JsonValue toJson() const;
    void fromJson(const JsonValue& json);

    // ---- Resolve a style's colors using the palette ----
    struct ResolvedStyle {
        Vec4 backgroundColor;
        Vec4 borderColor;
        Vec4 hoverColor;
        Vec4 pressedColor;
        Vec4 disabledColor;
        Vec4 focusColor;
        Vec4 shadowColor;
        UITypography typography;
    };
    ResolvedStyle resolve(UIComponent component) const;

private:
    std::string name_;
    std::unordered_map<std::string, Vec4> palette_;
    std::unordered_map<int, UIStyle> styles_;
    UITypography defaultTypography_;
};

// ============================================================================
// UIThemeManager — manages active theme, presets, and switching
// ============================================================================

class UIThemeManager {
public:
    UIThemeManager() {
        // Start with default theme.
        UITheme defaultTheme;
        themes_["default"] = defaultTheme;
        activeThemeName_ = "default";
    }

    // ---- Theme management ----
    void addTheme(const UITheme& theme) {
        themes_[theme.name()] = theme;
    }

    void removeTheme(const std::string& name) {
        if (name != activeThemeName_) {
            themes_.erase(name);
        }
    }

    const UITheme* getTheme(const std::string& name) const {
        auto it = themes_.find(name);
        return it != themes_.end() ? &it->second : nullptr;
    }

    UITheme* getThemeMutable(const std::string& name) {
        auto it = themes_.find(name);
        return it != themes_.end() ? &it->second : nullptr;
    }

    // ---- Active theme ----
    void setActiveTheme(const std::string& name) {
        if (themes_.find(name) != themes_.end()) {
            activeThemeName_ = name;
        }
    }

    const UITheme& activeTheme() const {
        auto it = themes_.find(activeThemeName_);
        if (it != themes_.end()) return it->second;
        return themes_.at("default");
    }

    const std::string& activeThemeName() const { return activeThemeName_; }

    // ---- Query resolved style from active theme ----
    UITheme::ResolvedStyle resolveStyle(UIComponent component) const {
        return activeTheme().resolve(component);
    }

    // ---- Serialize all themes ----
    JsonValue toJson() const;
    void fromJson(const JsonValue& json);

    // ---- Get all theme names ----
    std::vector<std::string> themeNames() const;

private:
    std::unordered_map<std::string, UITheme> themes_;
    std::string activeThemeName_;
};

} // namespace fm
