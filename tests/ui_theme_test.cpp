// ============================================================================
// FM Engine — UI Theme Test (Step 27o)
// ----------------------------------------------------------------------------
// Tests UIColorToken, UITypography, UIStyle, UITheme, and UIThemeManager:
// default theme building, palette management, style access, merging,
// resolution, serialization, and theme switching.
// ============================================================================

#include "ui/UITheme.h"
#include "shared/Json.h"

#include <cmath>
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

static const float EPS = 0.001f;

static bool vec4Eq(const fm::Vec4& a, const fm::Vec4& b, float eps = EPS) {
    return std::fabs(a.x - b.x) < eps &&
           std::fabs(a.y - b.y) < eps &&
           std::fabs(a.z - b.z) < eps &&
           std::fabs(a.w - b.w) < eps;
}

// ---- UIColorToken ----

static void test_color_token_direct() {
    SECTION("UIColorToken: Direct");
    fm::UIColorToken token = fm::UIColorToken::fromDirect(fm::Vec4(1.0f, 0.5f, 0.25f, 1.0f));
    CHECK(!token.usePalette, "Direct token not using palette");
    fm::Vec4 color = token.resolve({});
    CHECK(vec4Eq(color, fm::Vec4(1.0f, 0.5f, 0.25f, 1.0f)), "Direct color resolved correctly");
}

static void test_color_token_palette() {
    SECTION("UIColorToken: Palette");
    fm::UIColorToken token = fm::UIColorToken::fromPalette("accent");
    CHECK(token.usePalette, "Palette token uses palette");
    CHECK(token.paletteEntry == "accent", "Palette entry is accent");

    std::unordered_map<std::string, fm::Vec4> palette;
    palette["accent"] = fm::Vec4(0.1f, 0.2f, 0.3f, 1.0f);
    fm::Vec4 color = token.resolve(palette);
    CHECK(vec4Eq(color, fm::Vec4(0.1f, 0.2f, 0.3f, 1.0f)), "Palette color resolved correctly");
}

static void test_color_token_missing() {
    SECTION("UIColorToken: Missing Entry");
    fm::UIColorToken token = fm::UIColorToken::fromPalette("missing");
    fm::Vec4 color = token.resolve({});
    CHECK(vec4Eq(color, fm::Vec4(0.0f, 0.0f, 0.0f, 1.0f)), "Missing entry → black fallback");
}

// ---- UITheme: Defaults ----

static void test_theme_default_name() {
    SECTION("UITheme: Default Name");
    fm::UITheme theme;
    CHECK(theme.name() == "default", "Default theme name is 'default'");
}

static void test_theme_default_palette() {
    SECTION("UITheme: Default Palette");
    fm::UITheme theme;
    CHECK(theme.palette().size() >= 10, "Default palette has >= 10 entries");
    CHECK(vec4Eq(theme.getPaletteColor("background"), fm::Vec4(0.10f, 0.10f, 0.12f, 1.0f)), "Background color set");
    CHECK(vec4Eq(theme.getPaletteColor("accent"), fm::Vec4(0.30f, 0.60f, 1.0f, 1.0f)), "Accent color set");
    CHECK(vec4Eq(theme.getPaletteColor("danger"), fm::Vec4(0.90f, 0.30f, 0.30f, 1.0f)), "Danger color set");
}

static void test_theme_default_styles() {
    SECTION("UITheme: Default Styles");
    fm::UITheme theme;
    CHECK(theme.hasStyle(fm::UIComponent::Button), "Button style exists");
    CHECK(theme.hasStyle(fm::UIComponent::Panel), "Panel style exists");
    CHECK(theme.hasStyle(fm::UIComponent::Text), "Text style exists");
    CHECK(theme.hasStyle(fm::UIComponent::Input), "Input style exists");
    CHECK(theme.hasStyle(fm::UIComponent::Checkbox), "Checkbox style exists");
    CHECK(theme.hasStyle(fm::UIComponent::Slider), "Slider style exists");
    CHECK(theme.hasStyle(fm::UIComponent::Scrollbar), "Scrollbar style exists");
    CHECK(theme.hasStyle(fm::UIComponent::Dropdown), "Dropdown style exists");
}

static void test_theme_default_button() {
    SECTION("UITheme: Default Button Style");
    fm::UITheme theme;
    const fm::UIStyle& btn = theme.getStyle(fm::UIComponent::Button);
    CHECK(btn.padding == 12.0f, "Button padding = 12");
    CHECK(btn.preferredSize == fm::Vec2(120.0f, 36.0f), "Button preferred size");
    CHECK(btn.borderRadius == 4.0f, "Button border radius = 4");
    CHECK(btn.shadowEnabled, "Button has shadow");
    CHECK(btn.typography.fontSize == 14, "Button font size = 14");
}

static void test_theme_set_palette() {
    SECTION("UITheme: Set Palette Color");
    fm::UITheme theme;
    theme.setPaletteColor("custom", fm::Vec4(1.0f, 0.0f, 0.0f, 1.0f));
    CHECK(vec4Eq(theme.getPaletteColor("custom"), fm::Vec4(1.0f, 0.0f, 0.0f, 1.0f)), "Custom color set");
    CHECK(theme.palette().count("custom") == 1, "Custom in palette map");
}

static void test_theme_set_style() {
    SECTION("UITheme: Set Style");
    fm::UITheme theme;
    fm::UIStyle custom;
    custom.padding = 20.0f;
    custom.preferredSize = fm::Vec2(200.0f, 50.0f);
    custom.typography.fontSize = 18;
    theme.setStyle(fm::UIComponent::Button, custom);

    const fm::UIStyle& btn = theme.getStyle(fm::UIComponent::Button);
    CHECK(btn.padding == 20.0f, "Button padding updated");
    CHECK(btn.preferredSize == fm::Vec2(200.0f, 50.0f), "Button size updated");
    CHECK(btn.typography.fontSize == 18, "Button font size updated");
}

static void test_theme_get_unknown_style() {
    SECTION("UITheme: Unknown Style");
    fm::UITheme theme;
    const fm::UIStyle& style = theme.getStyle(fm::UIComponent::Unknown);
    CHECK(style.padding == 8.0f, "Unknown component → default style");
}

// ---- UITheme: Merge ----

static void test_theme_merge() {
    SECTION("UITheme: Merge");
    fm::UITheme themeA("themeA");
    fm::UITheme themeB("themeB");
    themeB.setPaletteColor("extra", fm::Vec4(0.0f, 1.0f, 0.0f, 1.0f));
    themeB.setStyle(fm::UIComponent::Button, fm::UIStyle{});

    themeA.merge(themeB);
    CHECK(vec4Eq(themeA.getPaletteColor("extra"), fm::Vec4(0.0f, 1.0f, 0.0f, 1.0f)), "Merged palette color");
    CHECK(themeA.hasStyle(fm::UIComponent::Button), "Merged button style");
}

// ---- UITheme: Resolve ----

static void test_theme_resolve() {
    SECTION("UITheme: Resolve");
    fm::UITheme theme;
    auto resolved = theme.resolve(fm::UIComponent::Button);

    CHECK(vec4Eq(resolved.backgroundColor, theme.getPaletteColor("button")), "Resolved button bg from palette");
    CHECK(vec4Eq(resolved.borderColor, theme.getPaletteColor("border")), "Resolved button border from palette");
    CHECK(vec4Eq(resolved.hoverColor, theme.getPaletteColor("hover")), "Resolved hover from palette");
    CHECK(resolved.typography.fontSize == 14, "Resolved font size");
}

static void test_theme_resolve_custom() {
    SECTION("UITheme: Resolve Custom");
    fm::UITheme theme;
    theme.setPaletteColor("button", fm::Vec4(0.5f, 0.5f, 0.5f, 1.0f));
    auto resolved = theme.resolve(fm::UIComponent::Button);
    CHECK(vec4Eq(resolved.backgroundColor, fm::Vec4(0.5f, 0.5f, 0.5f, 1.0f)), "Resolved custom button bg");
}

// ---- UITheme: Serialization ----

static void test_theme_serialize() {
    SECTION("UITheme: Serialize");
    fm::UITheme theme("test");
    theme.setPaletteColor("test_color", fm::Vec4(0.1f, 0.2f, 0.3f, 0.4f));

    fm::JsonValue json = theme.toJson();
    CHECK(json.find("name") != nullptr, "JSON has name");
    CHECK(json.find("palette") != nullptr, "JSON has palette");
    CHECK(json.find("styles") != nullptr, "JSON has styles");
}

static void test_theme_roundtrip() {
    SECTION("UITheme: Roundtrip");
    fm::UITheme original("roundtrip");
    original.setPaletteColor("custom", fm::Vec4(0.9f, 0.8f, 0.7f, 0.6f));
    fm::UIStyle customBtn;
    customBtn.padding = 25.0f;
    customBtn.typography.fontSize = 20;
    original.setStyle(fm::UIComponent::Button, customBtn);

    fm::JsonValue json = original.toJson();

    // Serialize to string and parse back.
    // We can't easily serialize to string with this Json API, so test
    // by using the JsonValue directly.
    fm::UITheme restored;
    restored.fromJson(json);

    CHECK(restored.name() == "roundtrip", "Restored name");
    CHECK(vec4Eq(restored.getPaletteColor("custom"), fm::Vec4(0.9f, 0.8f, 0.7f, 0.6f)), "Restored custom color");
    const fm::UIStyle& btn = restored.getStyle(fm::UIComponent::Button);
    CHECK(btn.padding == 25.0f, "Restored button padding");
    CHECK(btn.typography.fontSize == 20, "Restored button font size");
}

// ---- UIThemeManager ----

static void test_manager_default() {
    SECTION("UIThemeManager: Default");
    fm::UIThemeManager mgr;
    CHECK(mgr.themeNames().size() >= 1, "At least 1 theme");
    CHECK(mgr.activeThemeName() == "default", "Active theme is default");
    CHECK(mgr.getTheme("default") != nullptr, "Default theme accessible");
}

static void test_manager_add_theme() {
    SECTION("UIThemeManager: Add Theme");
    fm::UIThemeManager mgr;
    fm::UITheme dark("dark");
    dark.setPaletteColor("background", fm::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
    mgr.addTheme(dark);

    CHECK(mgr.getTheme("dark") != nullptr, "Dark theme added");
    CHECK(mgr.themeNames().size() >= 2, "2 themes now");
}

static void test_manager_set_active() {
    SECTION("UIThemeManager: Set Active");
    fm::UIThemeManager mgr;
    fm::UITheme dark("dark");
    dark.setPaletteColor("background", fm::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
    mgr.addTheme(dark);
    mgr.setActiveTheme("dark");

    CHECK(mgr.activeThemeName() == "dark", "Active theme is dark");
    CHECK(vec4Eq(mgr.activeTheme().getPaletteColor("background"),
                 fm::Vec4(0.0f, 0.0f, 0.0f, 1.0f)), "Active theme background is black");
}

static void test_manager_set_active_unknown() {
    SECTION("UIThemeManager: Set Unknown Active");
    fm::UIThemeManager mgr;
    mgr.setActiveTheme("nonexistent");
    CHECK(mgr.activeThemeName() == "default", "Unknown theme → stays on default");
}

static void test_manager_remove_theme() {
    SECTION("UIThemeManager: Remove Theme");
    fm::UIThemeManager mgr;
    fm::UITheme dark("dark");
    mgr.addTheme(dark);
    mgr.removeTheme("dark");
    CHECK(mgr.getTheme("dark") == nullptr, "Dark theme removed");
}

static void test_manager_resolve_style() {
    SECTION("UIThemeManager: Resolve Style");
    fm::UIThemeManager mgr;
    auto resolved = mgr.resolveStyle(fm::UIComponent::Button);
    CHECK(vec4Eq(resolved.backgroundColor,
                 mgr.activeTheme().getPaletteColor("button")), "Resolved button from active theme");
}

static void test_manager_mutable_theme() {
    SECTION("UIThemeManager: Mutable Theme");
    fm::UIThemeManager mgr;
    fm::UITheme* theme = mgr.getThemeMutable("default");
    CHECK(theme != nullptr, "Can get mutable default theme");
    theme->setPaletteColor("accent", fm::Vec4(1.0f, 0.0f, 0.0f, 1.0f));
    CHECK(vec4Eq(mgr.activeTheme().getPaletteColor("accent"),
                 fm::Vec4(1.0f, 0.0f, 0.0f, 1.0f)), "Mutable change reflected in active");
}

static void test_manager_serialize() {
    SECTION("UIThemeManager: Serialize");
    fm::UIThemeManager mgr;
    fm::UITheme dark("dark");
    mgr.addTheme(dark);
    mgr.setActiveTheme("dark");

    fm::JsonValue json = mgr.toJson();
    CHECK(json.find("activeTheme") != nullptr, "JSON has activeTheme");
    CHECK(json.find("themes") != nullptr, "JSON has themes");
}

static void test_manager_roundtrip() {
    SECTION("UIThemeManager: Roundtrip");
    fm::UIThemeManager mgr;
    fm::UITheme dark("dark");
    dark.setPaletteColor("accent", fm::Vec4(1.0f, 0.0f, 0.0f, 1.0f));
    mgr.addTheme(dark);
    mgr.setActiveTheme("dark");

    fm::JsonValue json = mgr.toJson();

    fm::UIThemeManager restored;
    restored.fromJson(json);

    CHECK(restored.activeThemeName() == "dark", "Restored active theme");
    CHECK(restored.getTheme("dark") != nullptr, "Restored dark theme");
    CHECK(vec4Eq(restored.activeTheme().getPaletteColor("accent"),
                 fm::Vec4(1.0f, 0.0f, 0.0f, 1.0f)), "Restored accent color");
}

static void test_manager_theme_names_sorted() {
    SECTION("UIThemeManager: Theme Names Sorted");
    fm::UIThemeManager mgr;
    fm::UITheme c("ccc");
    fm::UITheme a("aaa");
    fm::UITheme b("bbb");
    mgr.addTheme(c);
    mgr.addTheme(a);
    mgr.addTheme(b);

    auto names = mgr.themeNames();
    CHECK(names.size() >= 4, "4 themes");
    // Should be sorted.
    bool sorted = true;
    for (std::size_t i = 1; i < names.size(); ++i) {
        if (names[i - 1] > names[i]) sorted = false;
    }
    CHECK(sorted, "Theme names are sorted");
}

static void test_theme_named_ctor() {
    SECTION("UITheme: Named Constructor");
    fm::UITheme dark("dark_theme");
    CHECK(dark.name() == "dark_theme", "Named constructor sets name");
}

static void test_theme_typography_default() {
    SECTION("UITheme: Typography Default");
    fm::UITheme theme;
    auto typo = theme.defaultTypography();
    CHECK(typo.fontSize == 16, "Default font size = 16");
    CHECK(typo.lineSpacing == 1.2f, "Default line spacing = 1.2");
    CHECK(typo.fontFamily == "sans-serif", "Default font family");
}

int main() {
    std::printf("=== UI Theme Step 27o ===\n");

    test_color_token_direct();
    test_color_token_palette();
    test_color_token_missing();
    test_theme_default_name();
    test_theme_default_palette();
    test_theme_default_styles();
    test_theme_default_button();
    test_theme_set_palette();
    test_theme_set_style();
    test_theme_get_unknown_style();
    test_theme_merge();
    test_theme_resolve();
    test_theme_resolve_custom();
    test_theme_serialize();
    test_theme_roundtrip();
    test_manager_default();
    test_manager_add_theme();
    test_manager_set_active();
    test_manager_set_active_unknown();
    test_manager_remove_theme();
    test_manager_resolve_style();
    test_manager_mutable_theme();
    test_manager_serialize();
    test_manager_roundtrip();
    test_manager_theme_names_sorted();
    test_theme_named_ctor();
    test_theme_typography_default();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
