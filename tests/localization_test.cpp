// ============================================================================
// FM Engine \u2014 Tests: Localization / i18n System (Step 31ff)
// ============================================================================

#include "../engine/core/Localization.h"
#include <iostream>
#include <string>

using namespace fm;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { \
        ++g_failed; \
        std::cerr << "  [FAIL] " << __FILE__ << ":" << __LINE__ \
                  << ": " #cond << "\n"; \
    } \
} while(0)

static void resetMgr() {
    fm::LocalizationManager::instance().reset();
}

// ============================================================================
// Test: locale descriptor
// ============================================================================

static void test_locale_descriptor() {
    fm::LocaleDescriptor en("en", "US", "English");
    CHECK(en.languageCode == "en");
    CHECK(en.regionCode == "US");
    CHECK(en.displayName == "English");
    CHECK(en.localeCode() == "en-US");
    CHECK(en.key() == "en-us");

    fm::LocaleDescriptor si("si", "", "Sinhala");
    CHECK(si.localeCode() == "si");
    CHECK(si.key() == "si");

    // Comparison.
    fm::LocaleDescriptor en2("en", "US", "English");
    CHECK(en == en2);
    fm::LocaleDescriptor enGB("en", "GB", "English");
    CHECK(en != enGB);
}

// ============================================================================
// Test: catalog registration
// ============================================================================

static void test_catalog_registration() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en", "", "English"));
    en.add("ui.save", "Save");
    en.add("ui.load", "Load");
    mgr.registerCatalog(en);

    TranslationCatalog si(LocaleDescriptor("si", "", "Sinhala"));
    si.add("ui.save", "\u0dc3\u0dd4\u0dbb\u0dd0\u0d9a\u0dd2\u0dba");
    mgr.registerCatalog(si);

    CHECK(mgr.localeCount() == 2);
    CHECK(mgr.hasLocale("en"));
    CHECK(mgr.hasLocale("si"));
    CHECK(!mgr.hasLocale("fr"));

    auto locales = mgr.availableLocales();
    CHECK(locales.size() == 2);
    CHECK(locales[0] == "en");
    CHECK(locales[1] == "si");
}

// ============================================================================
// Test: catalog access
// ============================================================================

static void test_catalog_access() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("key1", "value1");
    mgr.registerCatalog(en);

    auto* cat = mgr.getCatalog("en");
    CHECK(cat != nullptr);
    CHECK(cat->size() == 1);
    CHECK(cat->has("key1"));
    CHECK(!cat->has("key2"));

    auto* missing = mgr.getCatalog("fr");
    CHECK(missing == nullptr);
}

// ============================================================================
// Test: unregister locale
// ============================================================================

static void test_unregister() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("key1", "value1");
    mgr.registerCatalog(en);

    TranslationCatalog si(LocaleDescriptor("si"));
    si.add("key1", "value_si");
    mgr.registerCatalog(si);

    mgr.setActiveLocale("si");
    bool removed = mgr.unregisterLocale("si");
    CHECK(removed);
    CHECK(!mgr.hasLocale("si"));
    // Active locale should fall back.
    CHECK(mgr.activeLocale() == "en");

    bool notFound = mgr.unregisterLocale("fr");
    CHECK(!notFound);
}

// ============================================================================
// Test: active locale switching
// ============================================================================

static void test_active_locale() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("greeting", "Hello");
    mgr.registerCatalog(en);

    TranslationCatalog si(LocaleDescriptor("si"));
    si.add("greeting", "\u0d86\u0dba\u0dd4\u0db6\u0ddd\u0dc0\u0db1\u0dca");
    mgr.registerCatalog(si);

    mgr.setActiveLocale("en");
    CHECK(mgr.activeLocale() == "en");
    CHECK(mgr.translate("greeting") == "Hello");

    mgr.setActiveLocale("si");
    CHECK(mgr.activeLocale() == "si");
    CHECK(mgr.translate("greeting") == "\u0d86\u0dba\u0dd4\u0db6\u0ddd\u0dc0\u0db1\u0dca");

    // Set via descriptor.
    mgr.setActiveLocale(LocaleDescriptor("en"));
    CHECK(mgr.activeLocale() == "en");

    // Set unregistered locale \u2014 should not change.
    mgr.setActiveLocale("fr");
    CHECK(mgr.activeLocale() == "en");
}

// ============================================================================
// Test: translation lookup
// ============================================================================

static void test_translate() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("ui.save", "Save");
    en.add("ui.load", "Load");
    mgr.registerCatalog(en);

    mgr.setActiveLocale("en");

    CHECK(mgr.translate("ui.save") == "Save");
    CHECK(mgr.translate("ui.load") == "Load");

    // Missing key returns the key itself.
    CHECK(mgr.translate("ui.missing") == "ui.missing");

    // Explicit locale.
    CHECK(mgr.translate("ui.save", "en") == "Save");
}

// ============================================================================
// Test: translation with explicit locale
// ============================================================================

static void test_translate_explicit_locale() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("hello", "Hello");
    mgr.registerCatalog(en);

    TranslationCatalog si(LocaleDescriptor("si"));
    si.add("hello", "\u0b85\u0bbf\u0ba4\u0bbf\u0bb2\u0bc1\u0bb5\u0bbf\u0bcd\u0baa\u0bc1\u0bb5\u0bbf");
    mgr.registerCatalog(si);

    mgr.setActiveLocale("en");

    // Can translate in si even though active is en.
    CHECK(mgr.translate("hello", "si") ==
          "\u0b85\u0bbf\u0ba4\u0bbf\u0bb2\u0bc1\u0bb5\u0bbf\u0bcd\u0baa\u0bc1\u0bb5\u0bbf");

    // Unknown locale falls back.
    CHECK(mgr.translate("hello", "fr") == "Hello");
}

// ============================================================================
// Test: fallback chain
// ============================================================================

static void test_fallback() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("common", "common_en");
    en.add("only_en", "only_en_value");
    mgr.registerCatalog(en);

    TranslationCatalog si(LocaleDescriptor("si"));
    si.add("common", "common_si");
    // si does NOT have "only_en".
    mgr.registerCatalog(si);

    mgr.setActiveLocale("si");

    // si has it.
    CHECK(mgr.translate("common") == "common_si");

    // si doesn't have it \u2014 falls back to en.
    CHECK(mgr.translate("only_en") == "only_en_value");

    // Neither has it \u2014 returns key.
    CHECK(mgr.translate("missing") == "missing");
}

// ============================================================================
// Test: fallback locale
// ============================================================================

static void test_fallback_locale() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("key", "en_value");
    mgr.registerCatalog(en);

    TranslationCatalog si(LocaleDescriptor("si"));
    si.add("key", "si_value");
    mgr.registerCatalog(si);

    mgr.setActiveLocale("si");
    mgr.setFallbackLocale("en");

    // si has it.
    CHECK(mgr.translate("key") == "si_value");

    // Remove si's entry, should fall back to en.
    si.remove("key");
    mgr.registerCatalog(si);
    CHECK(mgr.translate("key") == "en_value");
}

// ============================================================================
// Test: hasTranslation
// ============================================================================

static void test_has_translation() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("existing", "value");
    mgr.registerCatalog(en);
    mgr.setActiveLocale("en");

    CHECK(mgr.hasTranslation("existing"));
    CHECK(!mgr.hasTranslation("missing"));
}

// ============================================================================
// Test: getEntry
// ============================================================================

static void test_get_entry() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("key1", "value1");
    mgr.registerCatalog(en);
    mgr.setActiveLocale("en");

    auto* entry = mgr.getEntry("key1");
    CHECK(entry != nullptr);
    CHECK(entry->key == "key1");
    CHECK(entry->value == "value1");

    auto* missing = mgr.getEntry("missing");
    CHECK(missing == nullptr);
}

// ============================================================================
// Test: variable substitution / format
// ============================================================================

static void test_format() {
    std::unordered_map<std::string, std::string> vars = {
        {"name", "Alice"},
        {"age", "25"}
    };

    std::string result = fm::LocalizationManager::format(
        "Hello, {name}! You are {age} years old.", vars);
    CHECK(result == "Hello, Alice! You are 25 years old.");

    // Missing variable is left unchanged.
    std::string result2 = fm::LocalizationManager::format(
        "Hello, {name}! {missing}", vars);
    CHECK(result2 == "Hello, Alice! {missing}");

    // Empty string.
    std::string result3 = fm::LocalizationManager::format("", vars);
    CHECK(result3.empty());

    // No variables.
    std::string result4 = fm::LocalizationManager::format(
        "Just a string", vars);
    CHECK(result4 == "Just a string");
}

// ============================================================================
// Test: translateFormat
// ============================================================================

static void test_translate_format() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("greeting", "Hello, {name}!");
    mgr.registerCatalog(en);
    mgr.setActiveLocale("en");

    std::unordered_map<std::string, std::string> vars = {
        {"name", "Bob"}
    };

    std::string result = mgr.translateFormat("greeting", vars);
    CHECK(result == "Hello, Bob!");
}

// ============================================================================
// Test: pluralization \u2014 English
// ============================================================================

static void test_plural_english() {
    fm::LocaleDescriptor en("en");

    CHECK(fm::getPluralForm(en, 0) == fm::PluralForm::Other);
    CHECK(fm::getPluralForm(en, 1) == fm::PluralForm::One);
    CHECK(fm::getPluralForm(en, 2) == fm::PluralForm::Other);
    CHECK(fm::getPluralForm(en, 5) == fm::PluralForm::Other);
    CHECK(fm::getPluralForm(en, 100) == fm::PluralForm::Other);
}

// ============================================================================
// Test: pluralization \u2014 Arabic
// ============================================================================

static void test_plural_arabic() {
    fm::LocaleDescriptor ar("ar");

    CHECK(fm::getPluralForm(ar, 0) == fm::PluralForm::Zero);
    CHECK(fm::getPluralForm(ar, 1) == fm::PluralForm::One);
    CHECK(fm::getPluralForm(ar, 2) == fm::PluralForm::Two);
    CHECK(fm::getPluralForm(ar, 3) == fm::PluralForm::Few);
    CHECK(fm::getPluralForm(ar, 10) == fm::PluralForm::Few);
    CHECK(fm::getPluralForm(ar, 11) == fm::PluralForm::Many);
    CHECK(fm::getPluralForm(ar, 100) == fm::PluralForm::Many);
}

// ============================================================================
// Test: pluralization \u2014 Russian
// ============================================================================

static void test_plural_russian() {
    fm::LocaleDescriptor ru("ru");

    CHECK(fm::getPluralForm(ru, 1) == fm::PluralForm::One);
    CHECK(fm::getPluralForm(ru, 2) == fm::PluralForm::Few);
    CHECK(fm::getPluralForm(ru, 5) == fm::PluralForm::Many);
    CHECK(fm::getPluralForm(ru, 11) == fm::PluralForm::Many);
    CHECK(fm::getPluralForm(ru, 21) == fm::PluralForm::One);
}

// ============================================================================
// Test: pluralization \u2014 no-plural languages
// ============================================================================

static void test_plural_no_plural() {
    fm::LocaleDescriptor zh("zh");
    fm::LocaleDescriptor ja("ja");

    CHECK(fm::getPluralForm(zh, 0) == fm::PluralForm::Other);
    CHECK(fm::getPluralForm(zh, 1) == fm::PluralForm::Other);
    CHECK(fm::getPluralForm(zh, 5) == fm::PluralForm::Other);

    CHECK(fm::getPluralForm(ja, 1) == fm::PluralForm::Other);
    CHECK(fm::getPluralForm(ja, 99) == fm::PluralForm::Other);
}

// ============================================================================
// Test: pluralFormToString
// ============================================================================

static void test_plural_form_string() {
    CHECK(fm::pluralFormToString(fm::PluralForm::None) == "None");
    CHECK(fm::pluralFormToString(fm::PluralForm::Zero) == "Zero");
    CHECK(fm::pluralFormToString(fm::PluralForm::One) == "One");
    CHECK(fm::pluralFormToString(fm::PluralForm::Two) == "Two");
    CHECK(fm::pluralFormToString(fm::PluralForm::Few) == "Few");
    CHECK(fm::pluralFormToString(fm::PluralForm::Many) == "Many");
    CHECK(fm::pluralFormToString(fm::PluralForm::Other) == "Other");
}

// ============================================================================
// Test: plural translation
// ============================================================================

static void test_translate_plural() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.addPlural("items.count", "{count} items", {
        {fm::PluralForm::One, "{count} item"}
    });
    mgr.registerCatalog(en);
    mgr.setActiveLocale("en");

    CHECK(mgr.translatePlural("items.count", 1) == "{count} item");
    CHECK(mgr.translatePlural("items.count", 0) == "{count} items");
    CHECK(mgr.translatePlural("items.count", 5) == "{count} items");

    // With explicit locale.
    CHECK(mgr.translatePlural("items.count", 1, "en") == "{count} item");
}

// ============================================================================
// Test: plural translation with Arabic
// ============================================================================

static void test_translate_plural_arabic() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog ar(LocaleDescriptor("ar"));
    ar.addPlural("items.count", "\u0627\u0644\u062d\u0645\u0629", {
        {fm::PluralForm::Zero, "\u0646\u0629 \u062d\u0645\u0629"},
        {fm::PluralForm::One, "\u062d\u0645\u0629 \u0648\u0627\u0644\u0646\u0629"},
        {fm::PluralForm::Two, "\u062d\u0645\u0629\u0648\u0646\u0629"},
        {fm::PluralForm::Few, "\u0627\u0644\u062d\u0645\u0629 \u0648\u0627\u0644\u0646\u0629"},
        {fm::PluralForm::Many, "\u062d\u0645\u0629 \u0647\u0630\u0648\u0627\u0644\u0646\u0629"},
    });
    mgr.registerCatalog(ar);

    mgr.setActiveLocale("ar");
    CHECK(mgr.translatePlural("items.count", 0) ==
          "\u0646\u0629 \u062d\u0645\u0629");
    CHECK(mgr.translatePlural("items.count", 1) ==
          "\u062d\u0645\u0629 \u0648\u0627\u0644\u0646\u0629");
    CHECK(mgr.translatePlural("items.count", 2) ==
          "\u062d\u0645\u0629\u0648\u0646\u0629");
}

// ============================================================================
// Test: translatePluralFormat
// ============================================================================

static void test_translate_plural_format() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.addPlural("items.count", "{count} items", {
        {fm::PluralForm::One, "{count} item"}
    });
    mgr.registerCatalog(en);
    mgr.setActiveLocale("en");

    std::unordered_map<std::string, std::string> vars = {
        {"item", "apple"}
    };

    // {count} is auto-filled.
    std::string result1 = mgr.translatePluralFormat(
        "items.count", 1, vars);
    CHECK(result1 == "1 item");

    std::string result2 = mgr.translatePluralFormat(
        "items.count", 5, vars);
    CHECK(result2 == "5 items");
}

// ============================================================================
// Test: catalog add/remove/clear
// ============================================================================

static void test_catalog_operations() {
    TranslationCatalog cat(LocaleDescriptor("en"));

    cat.add("a", "1");
    cat.add("b", "2");
    CHECK(cat.size() == 2);
    CHECK(cat.has("a"));
    CHECK(cat.has("b"));

    cat.remove("a");
    CHECK(cat.size() == 1);
    CHECK(!cat.has("a"));

    cat.clear();
    CHECK(cat.size() == 0);
    CHECK(cat.keys().empty());
}

// ============================================================================
// Test: catalog keys
// ============================================================================

static void test_catalog_keys() {
    TranslationCatalog cat(LocaleDescriptor("en"));
    cat.add("zebra", "z");
    cat.add("apple", "a");
    cat.add("mango", "m");

    auto keys = cat.keys();
    CHECK(keys.size() == 3);
    CHECK(keys[0] == "apple");
    CHECK(keys[1] == "mango");
    CHECK(keys[2] == "zebra");
}

// ============================================================================
// Test: JSON loading
// ============================================================================

static void test_json_load() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    std::string jsonStr = R"json({
        "locale": "en",
        "displayName": "English",
        "translations": {
            "ui.save": "Save",
            "ui.load": "Load",
            "items.count": {
                "One": "{count} item",
                "Other": "{count} items"
            }
        }
    })json";

    std::string error;
    bool ok = mgr.loadFromJSONString(jsonStr, &error);
    CHECK(ok);

    mgr.setActiveLocale("en");
    CHECK(mgr.translate("ui.save") == "Save");
    CHECK(mgr.translate("ui.load") == "Load");
    CHECK(mgr.translatePlural("items.count", 1) == "{count} item");
    CHECK(mgr.translatePlural("items.count", 5) == "{count} items");
}

// ============================================================================
// Test: JSON loading with region
// ============================================================================

static void test_json_load_region() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    std::string jsonStr = R"json({
        "locale": "en",
        "region": "GB",
        "displayName": "English (UK)",
        "translations": {
            "ui.save": "Save"
        }
    })json";

    std::string error;
    bool ok = mgr.loadFromJSONString(jsonStr, &error);
    CHECK(ok);

    auto* cat = mgr.getCatalog("en-gb");
    CHECK(cat != nullptr);
    CHECK(cat->locale().regionCode == "GB");
    CHECK(cat->locale().displayName == "English (UK)");
}

// ============================================================================
// Test: JSON loading multiple locales
// ============================================================================

static void test_json_load_multiple() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    std::string enJson = R"json({
        "locale": "en",
        "translations": {
            "greeting": "Hello"
        }
    })json";

    std::string siJson = R"json({
        "locale": "si",
        "translations": {
            "greeting": "\u0b85\u0bbf\u0ba4\u0bbf\u0bb2\u0bc1\u0bb5\u0bbf\u0bcd\u0baa\u0bc1\u0bb5\u0bbf"
        }
    })json";

    std::string error;
    CHECK(mgr.loadFromJSONString(enJson, &error));
    CHECK(mgr.loadFromJSONString(siJson, &error));

    CHECK(mgr.localeCount() == 2);

    mgr.setActiveLocale("en");
    CHECK(mgr.translate("greeting") == "Hello");

    mgr.setActiveLocale("si");
    CHECK(mgr.translate("greeting") ==
          "\u0b85\u0bbf\u0ba4\u0bbf\u0bb2\u0bc1\u0bb5\u0bbf\u0bcd\u0baa\u0bc1\u0bb5\u0bbf");
}

// ============================================================================
// Test: JSON loading error
// ============================================================================

static void test_json_load_error() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    std::string error;
    bool ok = mgr.loadFromJSONString("not json", &error);
    CHECK(!ok);

    // Missing translations key.
    std::string noTrans = R"json({"locale": "en"})json";
    ok = mgr.loadFromJSONString(noTrans, &error);
    CHECK(!ok);

    // Root not an object.
    std::string notObj = R"json([1,2,3])json";
    ok = mgr.loadFromJSONString(notObj, &error);
    CHECK(!ok);
}

// ============================================================================
// Test: reset
// ============================================================================

static void test_reset() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("key", "value");
    mgr.registerCatalog(en);
    mgr.setActiveLocale("en");

    mgr.reset();

    CHECK(mgr.localeCount() == 0);
    CHECK(mgr.activeLocale() == "en");
    CHECK(mgr.translate("key") == "key");
}

// ============================================================================
// Test: full pipeline
// ============================================================================

static void test_full_pipeline() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    // Load English.
    std::string enJson = R"json({
        "locale": "en",
        "displayName": "English",
        "translations": {
            "ui.save.confirm": "Save changes?",
            "ui.save.success": "Game saved successfully!",
            "items.count": {
                "One": "{count} item",
                "Other": "{count} items"
            },
            "player.health": "Health: {health}/{max}"
        }
    })json";

    // Load Sinhala.
    std::string siJson = R"json({
        "locale": "si",
        "displayName": "Sinhala",
        "translations": {
            "ui.save.confirm": "\u0b9a\u0bbf\u0b9a\u0bcd\u0b95\u0bbf\u0bc8\u0bbf \u0b9a\u0bc8\u0bb5\u0bbf\u0b95\u0bae\u0bc1\u0bb5\u0bcd?",
            "ui.save.success": "\u0b9a\u0b9f\u0bae\u0bcd \u0bb3\u0baa\u0bcd\u0b9a\u0bc1\u0bb5\u0bbf\u0b9f\u0bae\u0bcd \u0bae\u0b95\u0ba4\u0b95\u0bc8\u0bc1 \u0baa\u0bbf\u0bb1\u0bb7\u0bb5\u0bbf\u0bae\u0bbf!",
            "items.count": {
                "One": "{count} \u0b9a\u0bbf\u0b9a\u0bcd\u0b95\u0bbf\u0bc8\u0bbf",
                "Other": "{count} \u0b9a\u0bbf\u0b9a\u0bcd\u0b95\u0bbf\u0bc8\u0bbf"
            }
        }
    })json";

    std::string error;
    CHECK(mgr.loadFromJSONString(enJson, &error));
    CHECK(mgr.loadFromJSONString(siJson, &error));

    // English.
    mgr.setActiveLocale("en");
    CHECK(mgr.translate("ui.save.confirm") == "Save changes?");
    CHECK(mgr.translate("ui.save.success") == "Game saved successfully!");
    CHECK(mgr.translatePlural("items.count", 1) == "{count} item");
    CHECK(mgr.translatePlural("items.count", 5) == "{count} items");

    // Format with variables.
    std::unordered_map<std::string, std::string> vars = {
        {"health", "100"},
        {"max", "100"}
    };
    CHECK(mgr.translateFormat("player.health", vars) == "Health: 100/100");

    // Sinhala.
    mgr.setActiveLocale("si");
    CHECK(mgr.translate("ui.save.confirm") ==
          "\u0b9a\u0bbf\u0b9a\u0bcd\u0b95\u0bbf\u0bc8\u0bbf \u0b9a\u0bc8\u0bb5\u0bbf\u0b95\u0bae\u0bc1\u0bb5\u0bcd?");
    CHECK(mgr.translatePlural("items.count", 3) ==
          "{count} \u0b9a\u0bbf\u0b9a\u0bcd\u0b95\u0bbf\u0bc8\u0bbf");

    // Sinhala doesn't have player.health \u2014 falls back to English.
    CHECK(mgr.translate("player.health") == "Health: {health}/{max}");

    // Switch back to English.
    mgr.setActiveLocale("en");
    CHECK(mgr.translate("ui.save.confirm") == "Save changes?");
}

// ============================================================================
// Test: thread safety
// ============================================================================

#include <thread>

static void test_thread_safety() {
    resetMgr();
    auto& mgr = fm::LocalizationManager::instance();

    TranslationCatalog en(LocaleDescriptor("en"));
    en.add("key1", "value1");
    en.add("key2", "value2");
    mgr.registerCatalog(en);

    TranslationCatalog si(LocaleDescriptor("si"));
    si.add("key1", "value_si1");
    si.add("key2", "value_si2");
    mgr.registerCatalog(si);

    std::vector<std::thread> threads;
    constexpr int kNumThreads = 8;

    for (int t = 0; t < kNumThreads; ++t) {
        threads.emplace_back([&mgr, t]() {
            for (int i = 0; i < 100; ++i) {
                if (t % 2 == 0) {
                    mgr.setActiveLocale("en");
                    mgr.translate("key1");
                } else {
                    mgr.setActiveLocale("si");
                    mgr.translate("key1");
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // Should end in a valid state.
    CHECK(mgr.localeCount() == 2);
    CHECK(mgr.hasLocale("en"));
    CHECK(mgr.hasLocale("si"));
}

// ============================================================================
// Main
// ============================================================================

int main() {
    test_locale_descriptor();
    test_catalog_registration();
    test_catalog_access();
    test_unregister();
    test_active_locale();
    test_translate();
    test_translate_explicit_locale();
    test_fallback();
    test_fallback_locale();
    test_has_translation();
    test_get_entry();
    test_format();
    test_translate_format();
    test_plural_english();
    test_plural_arabic();
    test_plural_russian();
    test_plural_no_plural();
    test_plural_form_string();
    test_translate_plural();
    test_translate_plural_arabic();
    test_translate_plural_format();
    test_catalog_operations();
    test_catalog_keys();
    test_json_load();
    test_json_load_region();
    test_json_load_multiple();
    test_json_load_error();
    test_reset();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
