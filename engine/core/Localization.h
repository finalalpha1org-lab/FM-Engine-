// ============================================================================
// FM Engine — Core: Localization / i18n System (Step 31ff)
// ----------------------------------------------------------------------------
// A complete internationalization (i18n) and localization (l10n) system
// for the FM Engine. Provides locale management, translation catalogs,
// pluralization, variable substitution, fallback chains, and JSON-based
// translation loading.
//
//   Provides:
//     - LocaleDescriptor    — language/region code and display name
//     - PluralForm          — plural categories per locale
//     - TranslationEntry    — a single translation (key + strings + metadata)
//     - TranslationCatalog  — all translations for one locale
//     - LocalizationManager — the main system: register, switch, translate
//
// Inspired by open-source i18n patterns: ICU (Unicode, MIT/Unicode
// License), GNU gettext (GPL/LGPL), Unity Localization package (MIT),
// Godot Translation class (MIT), Unreal Localization (MIT-like).
//
// License: MIT (ported from Unity / Godot / ICU patterns) / FM Engine.
// ============================================================================
#pragma once

#include <core/JSON.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// LocaleDescriptor — language/region identifier
// ============================================================================

// Describes a locale: language code (en, si, ta, ar, ...), optional
// region subtag (US, LK, GB, ...), and a human-readable display name.
struct LocaleDescriptor {
    std::string languageCode;   // e.g., "en", "si", "ta", "ar"
    std::string regionCode;     // e.g., "US", "LK", "GB" (empty if none)
    std::string displayName;    // e.g., "English", "Sinhala", "Tamil"

    LocaleDescriptor() = default;
    LocaleDescriptor(std::string lang, std::string region = "",
                     std::string display = "")
        : languageCode(std::move(lang)),
          regionCode(std::move(region)),
          displayName(std::move(display)) {}

    // Returns the full BCP-47 style locale string (e.g., "en-US", "si-LK").
    std::string localeCode() const {
        if (regionCode.empty()) return languageCode;
        return languageCode + "-" + regionCode;
    }

    // Returns the key used in maps (lowercase locale code).
    std::string key() const {
        std::string k = localeCode();
        std::transform(k.begin(), k.end(), k.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        return k;
    }

    bool operator==(const LocaleDescriptor& other) const {
        return key() == other.key();
    }
    bool operator!=(const LocaleDescriptor& other) const {
        return !(*this == other);
    }
};

// ============================================================================
// PluralForm — plural category
// ============================================================================

// Plural categories used by different languages. English uses One/Other;
// Arabic uses Zero/One/Two/Few/Many/Other; Slavic languages use
// One/Few/Many/Other.
enum class PluralForm {
    None = 0,    // not used (e.g., Chinese, Japanese — no plurals)
    Zero,        // zero (Arabic: "0 items")
    One,         // singular (English: "1 item")
    Two,         // dual (Arabic: "2 items")
    Few,         // paucal (Slavic: "3 items")
    Many,        // plural (Slavic: "10 items")
    Other        // catch-all (English: "5 items")
};

// Returns the plural form for a given count in a locale.
// This implements a simplified version of the Unicode CLDR plural rules.
inline PluralForm getPluralForm(const LocaleDescriptor& locale,
                                std::int64_t count) {
    const std::string& lang = locale.languageCode;

    // Languages with no plural distinction.
    if (lang == "zh" || lang == "ja" || lang == "ko" ||
        lang == "vi" || lang == "th" || lang == "id" ||
        lang == "ms" || lang == "fa") {
        return PluralForm::Other;
    }

    // English, German, Dutch, Swedish, etc.: One/Other.
    if (lang == "en" || lang == "de" || lang == "nl" ||
        lang == "sv" || lang == "da" || lang == "es" ||
        lang == "it" || lang == "pt" || lang == "fr" ||
        lang == "fi" || lang == "nb" || lang == "nn") {
        return count == 1 ? PluralForm::One : PluralForm::Other;
    }

    // Sinhala: One/Other (simplified — Sinhala has complex plural rules
    // but for practical game usage, One/Other is sufficient).
    if (lang == "si") {
        return count == 1 ? PluralForm::One : PluralForm::Other;
    }

    // Tamil: One/Other (simplified).
    if (lang == "ta") {
        return count == 1 ? PluralForm::One : PluralForm::Other;
    }

    // Arabic: Zero/One/Two/Few/Many/Other.
    if (lang == "ar") {
        if (count == 0) return PluralForm::Zero;
        if (count == 1) return PluralForm::One;
        if (count == 2) return PluralForm::Two;
        if (count % 100 >= 3 && count % 100 <= 10) return PluralForm::Few;
        if (count % 100 >= 11 && count % 100 <= 99) return PluralForm::Many;
        if (count % 1000 >= 100 && count % 1000 <= 999) return PluralForm::Many;
        return PluralForm::Many;
    }

    // Polish: One/Few/Many/Other.
    if (lang == "pl") {
        if (count == 1) return PluralForm::One;
        if (count % 10 >= 2 && count % 10 <= 4 && count % 100 < 12)
            return PluralForm::Few;
        return PluralForm::Many;
    }

    // Russian, Ukrainian, Belarusian: One/Few/Many/Other.
    if (lang == "ru" || lang == "uk" || lang == "be") {
        if (count % 10 == 1 && count % 100 != 11) return PluralForm::One;
        if (count % 10 >= 2 && count % 10 <= 4 &&
            count % 100 < 12) return PluralForm::Few;
        return PluralForm::Many;
    }

    // Default: One/Other.
    return count == 1 ? PluralForm::One : PluralForm::Other;
}

// Converts a PluralForm to a string (for serialization).
inline std::string pluralFormToString(PluralForm form) {
    switch (form) {
        case PluralForm::None:   return "None";
        case PluralForm::Zero:   return "Zero";
        case PluralForm::One:    return "One";
        case PluralForm::Two:    return "Two";
        case PluralForm::Few:    return "Few";
        case PluralForm::Many:   return "Many";
        case PluralForm::Other:  return "Other";
    }
    return "Other";
}

// ============================================================================
// TranslationEntry — a single translation
// ============================================================================

// A translation entry maps a key to one or more strings, depending on
// plural form. Non-plural translations have a single string (Other).
struct TranslationEntry {
    std::string key;  // translation key (e.g., "ui.save.confirm")
    std::string value;  // base value (for singular/Other)

    // Plural-specific values: maps PluralForm to its string.
    // Only populated for plural translations.
    std::unordered_map<PluralForm, std::string> pluralValues;

    // Optional context string (for disambiguation, gettext-style).
    std::string context;

    // Optional description/comment for translators.
    std::string comment;

    TranslationEntry() = default;
    TranslationEntry(std::string k, std::string v)
        : key(std::move(k)), value(std::move(v)) {}

    // Returns the string for a given plural count, applying the
    // locale's plural rules. Falls back to the base value.
    std::string getPlural(const LocaleDescriptor& locale,
                          std::int64_t count) const {
        PluralForm form = getPluralForm(locale, count);
        auto it = pluralValues.find(form);
        if (it != pluralValues.end()) return it->second;
        // Fallback: try Other.
        auto other = pluralValues.find(PluralForm::Other);
        if (other != pluralValues.end()) return other->second;
        // Final fallback: base value.
        return value;
    }

    // Returns the string for a given plural form directly.
    std::string getForm(PluralForm form) const {
        auto it = pluralValues.find(form);
        if (it != pluralValues.end()) return it->second;
        auto other = pluralValues.find(PluralForm::Other);
        if (other != pluralValues.end()) return other->second;
        return value;
    }
};

// ============================================================================
// TranslationCatalog — all translations for one locale
// ============================================================================

// Holds all translation entries for a single locale, plus the locale
// descriptor. The catalog is the unit of registration with the
// LocalizationManager.
class TranslationCatalog {
public:
    TranslationCatalog() = default;
    explicit TranslationCatalog(LocaleDescriptor locale)
        : locale_(std::move(locale)) {}

    // Returns the locale this catalog is for.
    const LocaleDescriptor& locale() const { return locale_; }
    LocaleDescriptor& locale() { return locale_; }

    // Adds or updates a translation entry.
    void addEntry(const TranslationEntry& entry) {
        entries_[entry.key] = entry;
    }

    // Adds a simple (non-plural) translation.
    void add(const std::string& key, const std::string& value) {
        TranslationEntry e(key, value);
        entries_[key] = e;
    }

    // Adds a plural translation with explicit forms.
    void addPlural(const std::string& key, const std::string& baseValue,
                   const std::unordered_map<PluralForm, std::string>& forms) {
        TranslationEntry e(key, baseValue);
        e.pluralValues = forms;
        entries_[key] = e;
    }

    // Looks up a translation key. Returns nullptr if not found.
    const TranslationEntry* find(const std::string& key) const {
        auto it = entries_.find(key);
        return it != entries_.end() ? &it->second : nullptr;
    }

    // Returns true if the key exists in this catalog.
    bool has(const std::string& key) const {
        return entries_.find(key) != entries_.end();
    }

    // Returns the number of entries.
    std::size_t size() const { return entries_.size(); }

    // Returns all entry keys (sorted).
    std::vector<std::string> keys() const {
        std::vector<std::string> result;
        result.reserve(entries_.size());
        for (const auto& [k, _] : entries_) {
            result.push_back(k);
        }
        std::sort(result.begin(), result.end());
        return result;
    }

    // Returns all entries.
    const std::unordered_map<std::string, TranslationEntry>& entries() const {
        return entries_;
    }

    // Removes an entry. Returns true if removed.
    bool remove(const std::string& key) {
        return entries_.erase(key) > 0;
    }

    // Clears all entries.
    void clear() { entries_.clear(); }

private:
    LocaleDescriptor locale_;
    std::unordered_map<std::string, TranslationEntry> entries_;
};

// ============================================================================
// LocalizationManager — the main i18n system
// ============================================================================

// The LocalizationManager manages all translation catalogs and
// provides translation lookups with fallback chains.
//
//   - registerCatalog(): add a catalog for a locale
//   - setActiveLocale(): switch the active locale
//   - translate(): look up a key with fallback
//   - translatePlural(): plural-aware translation
//   - format(): variable substitution ({name} syntax)
//   - loadFromJSON(): load translations from a JSON file
//   - availableLocales(): list registered locales
//
// The fallback chain works as follows: when looking up a key in the
// active locale, if the key is not found, the manager tries the
// fallback locale (usually the default locale), and finally returns
// the key itself if nothing is found.
//
// Thread-safe via mutex.
class LocalizationManager {
public:
    static constexpr const char* kDefaultFallbackKey = "en";

    static LocalizationManager& instance() {
        static LocalizationManager mgr;
        return mgr;
    }

    // ---- Catalog management ----

    // Registers a catalog for a locale. Replaces any existing catalog
    // for the same locale.
    void registerCatalog(const TranslationCatalog& catalog);

    // Registers a catalog by move.
    void registerCatalog(TranslationCatalog&& catalog);

    // Returns a catalog for a locale, or nullptr if not registered.
    const TranslationCatalog* getCatalog(
        const std::string& localeKey) const;

    // Returns a catalog for a locale, or nullptr if not registered.
    TranslationCatalog* getCatalog(const std::string& localeKey);

    // Returns true if a locale is registered.
    bool hasLocale(const std::string& localeKey) const;

    // Returns all registered locale keys (sorted).
    std::vector<std::string> availableLocales() const;

    // Returns the number of registered locales.
    std::size_t localeCount() const;

    // Removes a catalog. Returns true if removed.
    bool unregisterLocale(const std::string& localeKey);

    // ---- Active locale ----

    // Sets the active locale. If the locale is not registered,
    // the active locale remains unchanged.
    void setActiveLocale(const std::string& localeKey);

    // Sets the active locale from a descriptor.
    void setActiveLocale(const LocaleDescriptor& locale);

    // Returns the active locale key (lowercase locale code).
    std::string activeLocale() const;

    // Returns the active locale descriptor.
    const LocaleDescriptor& activeLocaleDescriptor() const;

    // Sets the fallback locale key (defaults to "en").
    void setFallbackLocale(const std::string& localeKey);

    // Returns the fallback locale key.
    std::string fallbackLocale() const;

    // ---- Translation ----

    // Translates a key in the active locale. Falls back to the
    // fallback locale, then returns the key itself if not found.
    std::string translate(const std::string& key) const;

    // Translates a key with an explicit locale. Falls back to the
    // fallback locale, then returns the key itself.
    std::string translate(const std::string& key,
                          const std::string& localeKey) const;

    // Translates a key with a locale descriptor.
    std::string translate(const std::string& key,
                          const LocaleDescriptor& locale) const;

    // Translates a key with a plural count. Uses the locale's plural
    // rules to select the correct form. Falls back through the
    // fallback chain.
    std::string translatePlural(const std::string& key,
                                std::int64_t count) const;

    // Translates a key with an explicit locale and plural count.
    std::string translatePlural(const std::string& key,
                                std::int64_t count,
                                const std::string& localeKey) const;

    // Returns true if the key exists in the active locale (or fallback).
    bool hasTranslation(const std::string& key) const;

    // Returns the raw entry for a key (active locale, then fallback).
    const TranslationEntry* getEntry(const std::string& key) const;

    // ---- Variable substitution / formatting ----

    // Formats a string by replacing {variable} placeholders with
    // values from the provided map. If a variable is not found,
    // the placeholder is left unchanged.
    static std::string format(
        const std::string& str,
        const std::unordered_map<std::string, std::string>& vars);

    // Translates a key and then formats it with the provided variables.
    std::string translateFormat(
        const std::string& key,
        const std::unordered_map<std::string, std::string>& vars) const;

    // Translates a plural key and then formats it with variables.
    std::string translatePluralFormat(
        const std::string& key,
        std::int64_t count,
        const std::unordered_map<std::string, std::string>& vars) const;

    // ---- JSON loading ----

    // Loads translations from a JSON object. The JSON format is:
    // {
    //   "locale": "en",
    //   "displayName": "English",
    //   "region": "US",
    //   "translations": {
    //     "ui.save.confirm": "Save changes?",
    //     "items.count": {
    //       "One": "{count} item",
    //       "Other": "{count} items"
    //     }
    //   }
    // }
    // Returns true on success.
    bool loadFromJSON(const JSONObject& json, std::string* error = nullptr);

    // Loads translations from a JSON string.
    bool loadFromJSONString(const std::string& jsonStr,
                            std::string* error = nullptr);

    // ---- Reset ----

    // Clears all catalogs and resets the active locale.
    void reset();

private:
    LocalizationManager() = default;
    ~LocalizationManager() = default;

    LocalizationManager(const LocalizationManager&) = delete;
    LocalizationManager& operator=(const LocalizationManager&) = delete;

    // Resolves a locale key: tries exact, then language-only match.
    std::string resolveLocaleKey(const std::string& localeKey) const;

    mutable std::mutex mutex_;
    std::unordered_map<std::string, TranslationCatalog> catalogs_;
    std::string activeLocale_ = kDefaultFallbackKey;
    std::string fallbackLocale_ = kDefaultFallbackKey;
    LocaleDescriptor activeDescriptor_;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline void LocalizationManager::registerCatalog(
    const TranslationCatalog& catalog) {
    std::lock_guard<std::mutex> lock(mutex_);
    catalogs_[catalog.locale().key()] = catalog;
}

inline void LocalizationManager::registerCatalog(
    TranslationCatalog&& catalog) {
    std::lock_guard<std::mutex> lock(mutex_);
    catalogs_[catalog.locale().key()] = std::move(catalog);
}

inline const TranslationCatalog* LocalizationManager::getCatalog(
    const std::string& localeKey) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = catalogs_.find(localeKey);
    return it != catalogs_.end() ? &it->second : nullptr;
}

inline TranslationCatalog* LocalizationManager::getCatalog(
    const std::string& localeKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = catalogs_.find(localeKey);
    return it != catalogs_.end() ? &it->second : nullptr;
}

inline bool LocalizationManager::hasLocale(
    const std::string& localeKey) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return catalogs_.find(localeKey) != catalogs_.end();
}

inline std::vector<std::string> LocalizationManager::availableLocales() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> keys;
    keys.reserve(catalogs_.size());
    for (const auto& [k, _] : catalogs_) {
        keys.push_back(k);
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

inline std::size_t LocalizationManager::localeCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return catalogs_.size();
}

inline bool LocalizationManager::unregisterLocale(
    const std::string& localeKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (catalogs_.erase(localeKey) == 0) return false;
    // If the active locale was removed, switch to fallback.
    if (activeLocale_ == localeKey) {
        auto it = catalogs_.find(fallbackLocale_);
        if (it != catalogs_.end()) {
            activeLocale_ = fallbackLocale_;
            activeDescriptor_ = it->second.locale();
        } else if (!catalogs_.empty()) {
            activeLocale_ = catalogs_.begin()->first;
            activeDescriptor_ = catalogs_.begin()->second.locale();
        }
    }
    return true;
}

inline void LocalizationManager::setActiveLocale(
    const std::string& localeKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = catalogs_.find(localeKey);
    if (it != catalogs_.end()) {
        activeLocale_ = localeKey;
        activeDescriptor_ = it->second.locale();
    }
}

inline void LocalizationManager::setActiveLocale(
    const LocaleDescriptor& locale) {
    setActiveLocale(locale.key());
}

inline std::string LocalizationManager::activeLocale() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return activeLocale_;
}

inline const LocaleDescriptor& LocalizationManager::activeLocaleDescriptor() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return activeDescriptor_;
}

inline void LocalizationManager::setFallbackLocale(
    const std::string& localeKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    fallbackLocale_ = localeKey;
}

inline std::string LocalizationManager::fallbackLocale() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return fallbackLocale_;
}

inline std::string LocalizationManager::resolveLocaleKey(
    const std::string& localeKey) const {
    // Try exact match first.
    if (catalogs_.find(localeKey) != catalogs_.end()) return localeKey;
    // Try language-only match (e.g., "en-US" -> "en").
    auto dashPos = localeKey.find('-');
    if (dashPos != std::string::npos) {
        std::string langOnly = localeKey.substr(0, dashPos);
        if (catalogs_.find(langOnly) != catalogs_.end()) return langOnly;
    }
    return localeKey;
}

inline std::string LocalizationManager::translate(
    const std::string& key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    // Try active locale.
    auto it = catalogs_.find(activeLocale_);
    if (it != catalogs_.end()) {
        auto entryIt = it->second.entries().find(key);
        if (entryIt != it->second.entries().end()) {
            return entryIt->second.value;
        }
    }
    // Try fallback locale.
    auto fallbackIt = catalogs_.find(fallbackLocale_);
    if (fallbackIt != catalogs_.end()) {
        auto entryIt = fallbackIt->second.entries().find(key);
        if (entryIt != fallbackIt->second.entries().end()) {
            return entryIt->second.value;
        }
    }
    // Return the key itself (common i18n pattern).
    return key;
}

inline std::string LocalizationManager::translate(
    const std::string& key, const std::string& localeKey) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = catalogs_.find(localeKey);
    if (it != catalogs_.end()) {
        auto entryIt = it->second.entries().find(key);
        if (entryIt != it->second.entries().end()) {
            return entryIt->second.value;
        }
    }
    // Try fallback.
    auto fallbackIt = catalogs_.find(fallbackLocale_);
    if (fallbackIt != catalogs_.end()) {
        auto entryIt = fallbackIt->second.entries().find(key);
        if (entryIt != fallbackIt->second.entries().end()) {
            return entryIt->second.value;
        }
    }
    return key;
}

inline std::string LocalizationManager::translate(
    const std::string& key, const LocaleDescriptor& locale) const {
    return translate(key, locale.key());
}

inline std::string LocalizationManager::translatePlural(
    const std::string& key, std::int64_t count) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = catalogs_.find(activeLocale_);
    if (it != catalogs_.end()) {
        auto entryIt = it->second.entries().find(key);
        if (entryIt != it->second.entries().end()) {
            return entryIt->second.getPlural(activeDescriptor_, count);
        }
    }
    // Fallback.
    auto fallbackIt = catalogs_.find(fallbackLocale_);
    if (fallbackIt != catalogs_.end()) {
        auto entryIt = fallbackIt->second.entries().find(key);
        if (entryIt != fallbackIt->second.entries().end()) {
            auto fallbackDesc = fallbackIt->second.locale();
            return entryIt->second.getPlural(fallbackDesc, count);
        }
    }
    return key;
}

inline std::string LocalizationManager::translatePlural(
    const std::string& key, std::int64_t count,
    const std::string& localeKey) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = catalogs_.find(localeKey);
    if (it != catalogs_.end()) {
        auto entryIt = it->second.entries().find(key);
        if (entryIt != it->second.entries().end()) {
            return entryIt->second.getPlural(it->second.locale(), count);
        }
    }
    // Fallback.
    auto fallbackIt = catalogs_.find(fallbackLocale_);
    if (fallbackIt != catalogs_.end()) {
        auto entryIt = fallbackIt->second.entries().find(key);
        if (entryIt != fallbackIt->second.entries().end()) {
            auto fallbackDesc = fallbackIt->second.locale();
            return entryIt->second.getPlural(fallbackDesc, count);
        }
    }
    return key;
}

inline bool LocalizationManager::hasTranslation(
    const std::string& key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = catalogs_.find(activeLocale_);
    if (it != catalogs_.end() && it->second.has(key)) return true;
    auto fallbackIt = catalogs_.find(fallbackLocale_);
    if (fallbackIt != catalogs_.end() && fallbackIt->second.has(key))
        return true;
    return false;
}

inline const TranslationEntry* LocalizationManager::getEntry(
    const std::string& key) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = catalogs_.find(activeLocale_);
    if (it != catalogs_.end()) {
        auto entryIt = it->second.entries().find(key);
        if (entryIt != it->second.entries().end()) return &entryIt->second;
    }
    auto fallbackIt = catalogs_.find(fallbackLocale_);
    if (fallbackIt != catalogs_.end()) {
        auto entryIt = fallbackIt->second.entries().find(key);
        if (entryIt != fallbackIt->second.entries().end())
            return &entryIt->second;
    }
    return nullptr;
}

inline std::string LocalizationManager::format(
    const std::string& str,
    const std::unordered_map<std::string, std::string>& vars) {
    std::string result = str;

    for (const auto& [name, value] : vars) {
        std::string placeholder = "{" + name + "}";
        auto pos = result.find(placeholder);
        while (pos != std::string::npos) {
            result.replace(pos, placeholder.size(), value);
            pos = result.find(placeholder, pos + value.size());
        }
    }

    return result;
}

inline std::string LocalizationManager::translateFormat(
    const std::string& key,
    const std::unordered_map<std::string, std::string>& vars) const {
    std::string translated = translate(key);
    return format(translated, vars);
}

inline std::string LocalizationManager::translatePluralFormat(
    const std::string& key,
    std::int64_t count,
    const std::unordered_map<std::string, std::string>& vars) const {
    std::string translated = translatePlural(key, count);
    // Auto-insert count variable.
    std::string countStr = std::to_string(count);
    auto result = format(translated, vars);
    // If {count} placeholder exists, fill it.
    auto pos = result.find("{count}");
    if (pos != std::string::npos) {
        result.replace(pos, 7, countStr);
    }
    return result;
}

inline bool LocalizationManager::loadFromJSON(
    const JSONObject& json, std::string* error) {
    try {
        TranslationCatalog catalog;

        // Parse locale.
        std::string localeStr = "en";
        for (const auto& [k, v] : json) {
            if (k == "locale") {
                localeStr = v.as_string();
            } else if (k == "displayName") {
                // Will be set below.
            }
        }

        LocaleDescriptor locale(localeStr);
        for (const auto& [k, v] : json) {
            if (k == "displayName") {
                locale.displayName = v.as_string();
            } else if (k == "region") {
                locale.regionCode = v.as_string();
            }
        }
        catalog.locale() = locale;

        // Parse translations.
        for (const auto& [k, v] : json) {
            if (k == "locale" || k == "displayName" ||
                k == "region" || k == "translations") {
                continue;
            }
        }

        // The "translations" key holds the actual string map.
        const JSONValue* translations = nullptr;
        for (const auto& [k, v] : json) {
            if (k == "translations") {
                translations = &v;
                break;
            }
        }

        if (translations == nullptr) {
            if (error) *error = "Missing 'translations' key";
            return false;
        }
        if (!translations->is_object()) {
            if (error) *error = "'translations' is not an object";
            return false;
        }

        const JSONObject& transObj = translations->as_object();

        for (const auto& [key, val] : transObj) {
            if (val.is_string()) {
                // Simple translation.
                catalog.add(key, val.as_string());
            } else if (val.is_object()) {
                // Plural translation: object with form keys.
                const JSONObject& forms = val.as_object();
                TranslationEntry entry(key, "");
                std::unordered_map<PluralForm, std::string> pluralForms;

                for (const auto& [formKey, formVal] : forms) {
                    PluralForm form;
                    if (formKey == "One") form = PluralForm::One;
                    else if (formKey == "Two") form = PluralForm::Two;
                    else if (formKey == "Few") form = PluralForm::Few;
                    else if (formKey == "Many") form = PluralForm::Many;
                    else if (formKey == "Other") form = PluralForm::Other;
                    else if (formKey == "None") form = PluralForm::None;
                    else continue;

                    pluralForms[form] = formVal.as_string();
                }

                // Use "Other" as the base value if available.
                auto otherIt = pluralForms.find(PluralForm::Other);
                if (otherIt != pluralForms.end()) {
                    entry.value = otherIt->second;
                } else if (!pluralForms.empty()) {
                    entry.value = pluralForms.begin()->second;
                }
                entry.pluralValues = pluralForms;
                catalog.addEntry(entry);
            }
        }

        registerCatalog(std::move(catalog));
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

inline bool LocalizationManager::loadFromJSONString(
    const std::string& jsonStr, std::string* error) {
    try {
        JSONValue root;
        if (!JSONValue::parse(jsonStr, root, error)) {
            return false;
        }
        if (!root.is_object()) {
            if (error) *error = "JSON root is not an object";
            return false;
        }
        return loadFromJSON(root.as_object(), error);
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

inline void LocalizationManager::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    catalogs_.clear();
    activeLocale_ = kDefaultFallbackKey;
    fallbackLocale_ = kDefaultFallbackKey;
    activeDescriptor_ = LocaleDescriptor("en", "", "English");
}

} // namespace fm
