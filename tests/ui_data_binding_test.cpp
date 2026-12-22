// ============================================================================
// Option F: UI Data Binding & Localization — Tests
// ============================================================================

#include "ui/UIDataBinding.h"
#include "core/Assert.h"

#include <cstdio>
#include <cmath>

using namespace fm;

static int passed = 0;
static int failed = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++passed; } \
        else { ++failed; std::printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while(0)

int main() {
    // ---- UIDataContext ----
    UIDataContext ctx("TestContext");
    CHECK(ctx.name() == "TestContext");
    CHECK(ctx.entryCount() == 0);

    // Set/get values.
    ctx.set("health", 100.0f);
    ctx.set("name", std::string("Player"));
    ctx.set("visible", true);
    CHECK(ctx.entryCount() == 3);
    CHECK(ctx.has("health"));
    CHECK(ctx.has("name"));
    CHECK(ctx.has("visible"));
    CHECK(!ctx.has("missing"));

    CHECK(ctx.get<float>("health") == 100.0f);
    CHECK(ctx.get<std::string>("name") == "Player");
    CHECK(ctx.get<bool>("visible") == true);

    // Default values.
    CHECK(ctx.get<float>("missing", 42.0f) == 42.0f);
    CHECK(ctx.get<std::string>("missing", "default") == "default");
    CHECK(ctx.get<int>("missing", -1) == -1);

    // Update values.
    ctx.set("health", 50.0f);
    CHECK(ctx.get<float>("health") == 50.0f);

    // Remove.
    ctx.remove("health");
    CHECK(!ctx.has("health"));

    // ---- Change notification ----
    int changeCount = 0;
    std::string lastChangedKey;
    std::uint32_t subId = ctx.subscribe(
        [&](const std::string& key, const std::any&) {
            ++changeCount;
            lastChangedKey = key;
        });

    ctx.set("score", 1000.0f);
    CHECK(changeCount == 1);
    CHECK(lastChangedKey == "score");

    ctx.set("score", 2000.0f);
    CHECK(changeCount == 2);

    ctx.remove("score");
    CHECK(changeCount == 3);

    // Unsubscribe.
    ctx.unsubscribe(subId);
    ctx.set("score", 3000.0f);
    CHECK(changeCount == 3);  // No more notifications.

    // ---- Parent/child context chaining ----
    UIDataContext parent("Parent");
    UIDataContext child("Child");
    child.setParent(&parent);

    parent.set("shared", 42.0f);
    CHECK(child.getInherited<float>("shared") == 42.0f);

    child.set("local", 10.0f);
    CHECK(child.getInherited<float>("local") == 10.0f);
    CHECK(parent.getInherited<float>("local", 0.0f) == 0.0f);  // Not in parent.

    // Child override.
    child.set("shared", 99.0f);
    CHECK(child.getInherited<float>("shared") == 99.0f);
    CHECK(parent.getInherited<float>("shared") == 42.0f);  // Parent unchanged.

    // ---- UIDataBinding ----
    // Create a mock widget.
    UIWidget widget;
    widget.name = "TestWidget";
    widget.visible = true;
    widget.enabled = true;
    widget.transform.position = Vec2(0.0f, 0.0f);
    widget.transform.size = Vec2(100.0f, 30.0f);

    // Text binding.
    UIDataContext textCtx("TextCtx");
    textCtx.set("labelText", std::string("Hello World"));

    auto textBinding = std::make_unique<UIDataBinding>(&textCtx, &widget,
                                                        "labelText",
                                                        UIBindingMode::Text);
    textBinding->applyCurrent();
    CHECK(widget.name == "Hello World");

    // Update the context — binding should auto-update.
    textCtx.set("labelText", std::string("Updated Text"));
    CHECK(widget.name == "Updated Text");

    // Visible binding.
    textCtx.set("showWidget", true);
    auto visBinding = std::make_unique<UIDataBinding>(&textCtx, &widget,
                                                      "showWidget",
                                                      UIBindingMode::Visible);
    visBinding->applyCurrent();
    CHECK(widget.visible == true);

    textCtx.set("showWidget", false);
    CHECK(widget.visible == false);

    // Enabled binding.
    textCtx.set("enableWidget", true);
    auto enBinding = std::make_unique<UIDataBinding>(&textCtx, &widget,
                                                     "enableWidget",
                                                     UIBindingMode::Enabled);
    enBinding->applyCurrent();
    CHECK(widget.enabled == true);

    textCtx.set("enableWidget", false);
    CHECK(widget.enabled == false);

    // Position binding.
    textCtx.set("posX", 50.0f);
    auto posBinding = std::make_unique<UIDataBinding>(&textCtx, &widget,
                                                      "posX",
                                                      UIBindingMode::Position);
    posBinding->applyCurrent();
    CHECK(std::abs(widget.transform.position.x - 50.0f) < 1e-5f);

    textCtx.set("posX", 75.0f);
    CHECK(std::abs(widget.transform.position.x - 75.0f) < 1e-5f);

    // Size binding.
    textCtx.set("widgetSize", Vec2(200.0f, 50.0f));
    auto sizeBinding = std::make_unique<UIDataBinding>(&textCtx, &widget,
                                                       "widgetSize",
                                                       UIBindingMode::Size);
    sizeBinding->applyCurrent();
    CHECK(std::abs(widget.transform.size.x - 200.0f) < 1e-5f);
    CHECK(std::abs(widget.transform.size.y - 50.0f) < 1e-5f);

    // Custom binding with callback.
    textCtx.set("customData", std::string("custom"));
    int customCallCount = 0;
    std::string customValue;
    auto customBinding = std::make_unique<UIDataBinding>(&textCtx, &widget,
                                                         "customData",
                                                         UIBindingMode::Custom);
    customBinding->setCustomCallback([&](const std::any& v) {
        ++customCallCount;
        try {
            customValue = std::any_cast<std::string>(v);
        } catch (...) {}
    });
    customBinding->applyCurrent();
    CHECK(customCallCount == 1);
    CHECK(customValue == "custom");

    // ---- UILocalization ----
    // Set up localization manager with test catalogs.
    LocalizationManager& locMgr = LocalizationManager::instance();

    TranslationCatalog enCatalog;
    enCatalog.locale().languageCode = "en";
    enCatalog.locale().displayName = "English";
    enCatalog.add("UI.Start", "Start");
    enCatalog.add("UI.Pause", "Pause");
    enCatalog.add("UI.Score", "Score");
    locMgr.registerCatalog(std::move(enCatalog));

    TranslationCatalog siCatalog;
    siCatalog.locale().languageCode = "si";
    siCatalog.locale().displayName = "Sinhala";
    siCatalog.add("UI.Start", "ආරම්භය");
    siCatalog.add("UI.Pause", "නිරාවරණය");
    siCatalog.add("UI.Score", "අංකනය");
    locMgr.registerCatalog(std::move(siCatalog));

    // Set active locale to English.
    locMgr.setActiveLocale("en");
    CHECK(locMgr.activeLocale() == "en");

    UIWidget locWidget;
    locWidget.name = "";
    UILocalization loc;

    // Set the widget.
    locWidget.name = "untranslated";
    loc.setWidget(&locWidget);
    loc.bindKey("UI.Start");
    CHECK(locWidget.name == "Start");

    // Switch locale to Sinhala.
    locMgr.setActiveLocale("si");
    loc.applyTranslation();
    CHECK(locWidget.name == "ආරම්භය");

    // Switch back to English.
    locMgr.setActiveLocale("en");
    loc.applyTranslation();
    CHECK(locWidget.name == "Start");

    // Localization with custom text callback.
    UIWidget locWidget2;
    std::string locText;
    UILocalization loc2;
    loc2.setWidget(&locWidget2);
    loc2.setTextCallback([&](const std::string& text) {
        locText = text;
    });
    loc2.bindKey("UI.Pause");
    CHECK(locText == "Pause");

    locMgr.setActiveLocale("si");
    loc2.applyTranslation();
    CHECK(locText == "නිරාවරණය");

    // Localization with locale override.
    UIWidget locWidget3;
    UILocalization loc3;
    loc3.setWidget(&locWidget3);
    loc3.bindKey("UI.Score", "en");  // Override to English.
    // Active locale is Sinhala, but override should give English.
    CHECK(locWidget3.name == "Score");

    // ---- UIBindingManager ----
    UIBindingManager manager;
    CHECK(manager.contextCount() == 0);
    CHECK(manager.bindingCount() == 0);
    CHECK(manager.localizationCount() == 0);

    // Create contexts and bindings.
    UIDataContext* mgrCtx = manager.createContext("ManagerCtx");
    CHECK(mgrCtx != nullptr);
    CHECK(manager.contextCount() == 1);

    mgrCtx->set("title", std::string("Manager Title"));

    UIWidget mgrWidget;
    manager.createBinding(mgrCtx, &mgrWidget, "title", UIBindingMode::Text);
    manager.applyAllBindings();
    CHECK(mgrWidget.name == "Manager Title");

    // Update context — binding should update.
    mgrCtx->set("title", std::string("Updated Title"));
    CHECK(mgrWidget.name == "Updated Title");

    // Create localization via manager.
    UIWidget locWidget4;
    manager.createLocalization(&locWidget4, "UI.Start");
    locMgr.setActiveLocale("en");
    manager.refreshLocalizations();
    CHECK(locWidget4.name == "Start");

    locMgr.setActiveLocale("si");
    manager.refreshLocalizations();
    CHECK(locWidget4.name == "ආරම්භය");

    // ---- Batch operations ----
    UIDataContext batchCtx("BatchCtx");
    batchCtx.set("a", std::string("A"));
    batchCtx.set("b", std::string("B"));

    UIWidget batchWidget1, batchWidget2;
    manager.createBinding(&batchCtx, &batchWidget1, "a", UIBindingMode::Text);
    manager.createBinding(&batchCtx, &batchWidget2, "b", UIBindingMode::Text);

    manager.beginBatch();
    CHECK(manager.isBatchActive());

    batchCtx.set("a", std::string("A2"));
    batchCtx.set("b", std::string("B2"));
    // In batch mode, bindings still apply immediately because the
    // context's notifyChange is called. Batch mode is for manual
    // flush control.
    manager.flushBatch();
    CHECK(!manager.isBatchActive());

    CHECK(batchWidget1.name == "A2");
    CHECK(batchWidget2.name == "B2");

    // ---- Clear ----
    manager.clearAll();
    CHECK(manager.contextCount() == 0);
    CHECK(manager.bindingCount() == 0);
    CHECK(manager.localizationCount() == 0);

    // ---- Multiple contexts ----
    UIDataContext ctxA("A");
    UIDataContext ctxB("B");
    ctxA.set("value", 1.0f);
    ctxB.set("value", 2.0f);
    CHECK(ctxA.get<float>("value") == 1.0f);
    CHECK(ctxB.get<float>("value") == 2.0f);

    // ---- Clear context ----
    ctxA.clear();
    CHECK(ctxA.entryCount() == 0);

    // ---- Type-safe binding ----
    UIDataContext typedCtx("Typed");
    typedCtx.set("count", 5);
    typedCtx.set("rate", 0.75f);
    typedCtx.set("label", std::string("test"));

    CHECK(typedCtx.get<int>("count") == 5);
    CHECK(typedCtx.get<float>("rate") == 0.75f);
    CHECK(typedCtx.get<std::string>("label") == "test");

    // Wrong type returns default.
    CHECK(typedCtx.get<float>("count", 0.0f) == 0.0f);
    CHECK(typedCtx.get<int>("label", -1) == -1);

    std::printf("\n=== Option F: UI Data Binding & Localization ===\n");
    std::printf("Passed: %d, Failed: %d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
