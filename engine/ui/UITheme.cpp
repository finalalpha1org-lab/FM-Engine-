// ============================================================================
// FM Engine — UI: Theme & Style Implementation (Step 27o)
// ============================================================================

#include "ui/UITheme.h"

#include <algorithm>

namespace fm {

// ============================================================================
// UITheme::buildDefault
// ============================================================================

void UITheme::buildDefault() {
    name_ = name_.empty() ? "default" : name_;

    // ---- Default palette ----
    palette_.clear();
    palette_["background"] = Vec4(0.10f, 0.10f, 0.12f, 1.0f);
    palette_["panel"] = Vec4(0.15f, 0.15f, 0.18f, 0.95f);
    palette_["button"] = Vec4(0.25f, 0.25f, 0.30f, 1.0f);
    palette_["text"] = Vec4(0.95f, 0.95f, 0.95f, 1.0f);
    palette_["text_dim"] = Vec4(0.60f, 0.60f, 0.65f, 1.0f);
    palette_["accent"] = Vec4(0.30f, 0.60f, 1.0f, 1.0f);
    palette_["danger"] = Vec4(0.90f, 0.30f, 0.30f, 1.0f);
    palette_["success"] = Vec4(0.30f, 0.75f, 0.40f, 1.0f);
    palette_["border"] = Vec4(0.35f, 0.35f, 0.40f, 1.0f);
    palette_["hover"] = Vec4(0.30f, 0.30f, 0.35f, 0.9f);
    palette_["pressed"] = Vec4(0.15f, 0.15f, 0.20f, 0.95f);
    palette_["disabled"] = Vec4(0.50f, 0.50f, 0.55f, 0.4f);
    palette_["focus"] = Vec4(0.20f, 0.50f, 0.90f, 0.8f);
    palette_["shadow"] = Vec4(0.0f, 0.0f, 0.0f, 0.5f);

    // ---- Default typography ----
    defaultTypography_ = UITypography();

    // ---- Default styles ----
    styles_.clear();

    // Button
    UIStyle buttonStyle;
    buttonStyle.padding = 12.0f;
    buttonStyle.margin = 4.0f;
    buttonStyle.preferredSize = Vec2(120.0f, 36.0f);
    buttonStyle.backgroundColor = UIColorToken::fromPalette("button");
    buttonStyle.borderColor = UIColorToken::fromPalette("border");
    buttonStyle.borderRadius = 4.0f;
    buttonStyle.borderWidth = 1.0f;
    buttonStyle.typography.fontSize = 14;
    buttonStyle.typography.textColor = UIColorToken::fromPalette("text");
    buttonStyle.hoverColor = UIColorToken::fromPalette("hover");
    buttonStyle.pressedColor = UIColorToken::fromPalette("pressed");
    buttonStyle.disabledColor = UIColorToken::fromPalette("disabled");
    buttonStyle.focusColor = UIColorToken::fromPalette("focus");
    buttonStyle.shadowEnabled = true;
    buttonStyle.shadowColor = UIColorToken::fromPalette("shadow");
    styles_[static_cast<int>(UIComponent::Button)] = buttonStyle;

    // Panel
    UIStyle panelStyle;
    panelStyle.padding = 16.0f;
    panelStyle.margin = 8.0f;
    panelStyle.preferredSize = Vec2(300.0f, 200.0f);
    panelStyle.backgroundColor = UIColorToken::fromPalette("panel");
    panelStyle.borderColor = UIColorToken::fromPalette("border");
    panelStyle.borderRadius = 6.0f;
    panelStyle.borderWidth = 1.0f;
    panelStyle.typography.fontSize = 14;
    panelStyle.typography.textColor = UIColorToken::fromPalette("text");
    styles_[static_cast<int>(UIComponent::Panel)] = panelStyle;

    // Text
    UIStyle textStyle;
    textStyle.margin = 2.0f;
    textStyle.backgroundColor = UIColorToken::fromDirect(Vec4(0.0f, 0.0f, 0.0f, 0.0f));
    textStyle.typography.fontSize = 14;
    textStyle.typography.textColor = UIColorToken::fromPalette("text");
    styles_[static_cast<int>(UIComponent::Text)] = textStyle;

    // Input
    UIStyle inputStyle;
    inputStyle.padding = 8.0f;
    inputStyle.margin = 4.0f;
    inputStyle.preferredSize = Vec2(200.0f, 32.0f);
    inputStyle.backgroundColor = UIColorToken::fromPalette("panel");
    inputStyle.borderColor = UIColorToken::fromPalette("border");
    inputStyle.borderRadius = 4.0f;
    inputStyle.borderWidth = 1.0f;
    inputStyle.typography.fontSize = 14;
    inputStyle.typography.textColor = UIColorToken::fromPalette("text");
    inputStyle.hoverColor = UIColorToken::fromPalette("hover");
    inputStyle.focusColor = UIColorToken::fromPalette("focus");
    inputStyle.disabledColor = UIColorToken::fromPalette("disabled");
    styles_[static_cast<int>(UIComponent::Input)] = inputStyle;

    // Checkbox
    UIStyle checkboxStyle;
    checkboxStyle.padding = 4.0f;
    checkboxStyle.margin = 4.0f;
    checkboxStyle.preferredSize = Vec2(20.0f, 20.0f);
    checkboxStyle.backgroundColor = UIColorToken::fromPalette("button");
    checkboxStyle.borderColor = UIColorToken::fromPalette("border");
    checkboxStyle.borderRadius = 3.0f;
    checkboxStyle.borderWidth = 1.0f;
    checkboxStyle.typography.fontSize = 14;
    checkboxStyle.typography.textColor = UIColorToken::fromPalette("text");
    styles_[static_cast<int>(UIComponent::Checkbox)] = checkboxStyle;

    // Slider
    UIStyle sliderStyle;
    sliderStyle.padding = 4.0f;
    sliderStyle.margin = 4.0f;
    sliderStyle.preferredSize = Vec2(200.0f, 24.0f);
    sliderStyle.backgroundColor = UIColorToken::fromPalette("panel");
    sliderStyle.borderColor = UIColorToken::fromPalette("border");
    sliderStyle.typography.fontSize = 13;
    sliderStyle.typography.textColor = UIColorToken::fromPalette("text");
    sliderStyle.hoverColor = UIColorToken::fromPalette("hover");
    sliderStyle.focusColor = UIColorToken::fromPalette("focus");
    styles_[static_cast<int>(UIComponent::Slider)] = sliderStyle;

    // Scrollbar
    UIStyle scrollbarStyle;
    scrollbarStyle.padding = 2.0f;
    scrollbarStyle.margin = 2.0f;
    scrollbarStyle.preferredSize = Vec2(8.0f, 200.0f);
    scrollbarStyle.backgroundColor = UIColorToken::fromPalette("panel");
    scrollbarStyle.borderColor = UIColorToken::fromPalette("border");
    scrollbarStyle.borderRadius = 4.0f;
    scrollbarStyle.hoverColor = UIColorToken::fromPalette("hover");
    scrollbarStyle.focusColor = UIColorToken::fromPalette("focus");
    styles_[static_cast<int>(UIComponent::Scrollbar)] = scrollbarStyle;

    // Dropdown
    UIStyle dropdownStyle;
    dropdownStyle.padding = 8.0f;
    dropdownStyle.margin = 4.0f;
    dropdownStyle.preferredSize = Vec2(150.0f, 32.0f);
    dropdownStyle.backgroundColor = UIColorToken::fromPalette("panel");
    dropdownStyle.borderColor = UIColorToken::fromPalette("border");
    dropdownStyle.borderRadius = 4.0f;
    dropdownStyle.borderWidth = 1.0f;
    dropdownStyle.typography.fontSize = 14;
    dropdownStyle.typography.textColor = UIColorToken::fromPalette("text");
    dropdownStyle.hoverColor = UIColorToken::fromPalette("hover");
    dropdownStyle.focusColor = UIColorToken::fromPalette("focus");
    styles_[static_cast<int>(UIComponent::Dropdown)] = dropdownStyle;
}

// ============================================================================
// UITheme::merge
// ============================================================================

void UITheme::merge(const UITheme& other) {
    for (const auto& [key, color] : other.palette_) {
        palette_[key] = color;
    }
    for (auto& [component, style] : other.styles_) {
        styles_[component] = style;
    }
    defaultTypography_ = other.defaultTypography_;
}

// ============================================================================
// UITheme::resolve
// ============================================================================

UITheme::ResolvedStyle UITheme::resolve(UIComponent component) const {
    ResolvedStyle resolved;
    const UIStyle& style = getStyle(component);

    resolved.backgroundColor = style.backgroundColor.resolve(palette_);
    resolved.borderColor = style.borderColor.resolve(palette_);
    resolved.hoverColor = style.hoverColor.resolve(palette_);
    resolved.pressedColor = style.pressedColor.resolve(palette_);
    resolved.disabledColor = style.disabledColor.resolve(palette_);
    resolved.focusColor = style.focusColor.resolve(palette_);
    resolved.shadowColor = style.shadowColor.resolve(palette_);

    resolved.typography = style.typography;
    return resolved;
}

// ============================================================================
// UITheme::toJson / fromJson
// ============================================================================

JsonValue UITheme::toJson() const {
    std::vector<std::pair<std::string, JsonValue>> obj;
    obj.emplace_back("name", JsonValue::makeString(name_));

    // Palette
    std::vector<std::pair<std::string, JsonValue>> paletteObj;
    for (const auto& [key, color] : palette_) {
        std::vector<std::pair<std::string, JsonValue>> colorObj;
        colorObj.emplace_back("r", JsonValue::makeNumber(color.x));
        colorObj.emplace_back("g", JsonValue::makeNumber(color.y));
        colorObj.emplace_back("b", JsonValue::makeNumber(color.z));
        colorObj.emplace_back("a", JsonValue::makeNumber(color.w));
        paletteObj.emplace_back(key, JsonValue::makeObject(colorObj));
    }
    obj.emplace_back("palette", JsonValue::makeObject(paletteObj));

    // Styles
    std::vector<JsonValue> styleArray;
    for (const auto& [component, style] : styles_) {
        std::vector<std::pair<std::string, JsonValue>> sObj;
        sObj.emplace_back("component", JsonValue::makeNumber(static_cast<double>(component)));
        sObj.emplace_back("padding", JsonValue::makeNumber(style.padding));
        sObj.emplace_back("margin", JsonValue::makeNumber(style.margin));
        sObj.emplace_back("minSizeX", JsonValue::makeNumber(style.minSize.x));
        sObj.emplace_back("minSizeY", JsonValue::makeNumber(style.minSize.y));
        sObj.emplace_back("preferredSizeX", JsonValue::makeNumber(style.preferredSize.x));
        sObj.emplace_back("preferredSizeY", JsonValue::makeNumber(style.preferredSize.y));
        sObj.emplace_back("borderRadius", JsonValue::makeNumber(style.borderRadius));
        sObj.emplace_back("borderWidth", JsonValue::makeNumber(style.borderWidth));
        sObj.emplace_back("shadowEnabled", JsonValue::makeBool(style.shadowEnabled));
        sObj.emplace_back("fontSize", JsonValue::makeNumber(style.typography.fontSize));
        sObj.emplace_back("fontFamily", JsonValue::makeString(style.typography.fontFamily));
        styleArray.push_back(JsonValue::makeObject(sObj));
    }
    obj.emplace_back("styles", JsonValue::makeArray(styleArray));

    return JsonValue::makeObject(obj);
}

void UITheme::fromJson(const JsonValue& json) {
    if (!json.find("name")) return;
    auto* nameVal = json.find("name");
    if (nameVal) name_ = nameVal->asString();

    // Palette
    if (auto* palette = json.find("palette")) {
        for (const auto& [key, colorVal] : palette->asObject()) {
            auto* r = colorVal.find("r");
            auto* g = colorVal.find("g");
            auto* b = colorVal.find("b");
            auto* a = colorVal.find("a");
            if (r && g && b && a) {
                palette_[key] = Vec4(r->asNumber(), g->asNumber(),
                                     b->asNumber(), a->asNumber());
            }
        }
    }

    // Styles
    if (auto* styles = json.find("styles")) {
        for (const auto& styleVal : styles->asArray()) {
            if (auto* comp = styleVal.find("component")) {
                int cid = static_cast<int>(comp->asNumber());
                UIStyle style;
                if (auto* p = styleVal.find("padding")) style.padding = static_cast<float>(p->asNumber());
                if (auto* m = styleVal.find("margin")) style.margin = static_cast<float>(m->asNumber());
                if (auto* mx = styleVal.find("minSizeX")) style.minSize.x = static_cast<float>(mx->asNumber());
                if (auto* my = styleVal.find("minSizeY")) style.minSize.y = static_cast<float>(my->asNumber());
                if (auto* px = styleVal.find("preferredSizeX")) style.preferredSize.x = static_cast<float>(px->asNumber());
                if (auto* py = styleVal.find("preferredSizeY")) style.preferredSize.y = static_cast<float>(py->asNumber());
                if (auto* br = styleVal.find("borderRadius")) style.borderRadius = static_cast<float>(br->asNumber());
                if (auto* bw = styleVal.find("borderWidth")) style.borderWidth = static_cast<float>(bw->asNumber());
                if (auto* se = styleVal.find("shadowEnabled")) style.shadowEnabled = se->asBool();
                if (auto* fs = styleVal.find("fontSize")) style.typography.fontSize = static_cast<int>(fs->asNumber());
                if (auto* ff = styleVal.find("fontFamily")) style.typography.fontFamily = ff->asString();
                styles_[cid] = style;
            }
        }
    }
}

// ============================================================================
// UIThemeManager::toJson / fromJson
// ============================================================================

JsonValue UIThemeManager::toJson() const {
    std::vector<JsonValue> themeArray;
    for (const auto& [name, theme] : themes_) {
        themeArray.push_back(theme.toJson());
    }
    std::vector<std::pair<std::string, JsonValue>> obj;
    obj.emplace_back("activeTheme", JsonValue::makeString(activeThemeName_));
    obj.emplace_back("themes", JsonValue::makeArray(themeArray));
    return JsonValue::makeObject(obj);
}

void UIThemeManager::fromJson(const JsonValue& json) {
    themes_.clear();
    activeThemeName_ = "default";

    if (auto* themes = json.find("themes")) {
        for (const auto& themeVal : themes->asArray()) {
            UITheme theme;
            theme.fromJson(themeVal);
            themes_[theme.name()] = theme;
        }
    }

    if (auto* active = json.find("activeTheme")) {
        setActiveTheme(active->asString());
    }
}

std::vector<std::string> UIThemeManager::themeNames() const {
    std::vector<std::string> names;
    names.reserve(themes_.size());
    for (const auto& [name, _] : themes_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

} // namespace fm
