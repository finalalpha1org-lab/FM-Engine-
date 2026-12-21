// ============================================================================
// FM Engine — Save System Tests (Step 30b)
// ----------------------------------------------------------------------------
// Unit tests for SaveSystem: save/load slots, metadata, checksums,
// quick save/load, auto-save, delete, and serializer registration.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/SaveSystem.h"

#include <cstdio>
#include <cstdlib>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

// Helper: uppercase a string (simple serializer example).
static std::string toUpper(const std::string& s) {
    std::string result = s;
    for (char& c : result) {
        if (c >= 'a' && c <= 'z') c -= 32;
    }
    return result;
}

static std::string toLower(const std::string& s) {
    std::string result = s;
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') c += 32;
    }
    return result;
}

// ============================================================================
// Initialization
// ============================================================================
static void test_init() {
    std::printf("-- Initialize --\n");

    fm::SaveSystem saves;
    const char* dir = "/tmp/fm_save_test_init";
    std::filesystem::remove_all(dir);

    CHECK(saves.initialize(dir));
    CHECK(std::filesystem::exists(dir));
}

// ============================================================================
// Save & load
// ============================================================================
static void test_save_load() {
    std::printf("-- Save & Load --\n");

    const char* dir = "/tmp/fm_save_test_sl";
    std::filesystem::remove_all(dir);

    fm::SaveSystem saves;
    CHECK(saves.initialize(dir));

    // Register a simple uppercase/lowercase serializer.
    saves.registerSerializer("upper", toUpper, toLower);

    // Save to slot 0.
    CHECK(saves.saveToSlot(0, "My Save", "upper", "hello world"));

    // Has save check.
    CHECK(saves.hasSave(0));

    // Slot info.
    auto info = saves.getSlotInfo(0);
    CHECK(info.valid);
    CHECK(info.slotIndex == 0);
    CHECK(info.displayName == "My Save");
    CHECK(info.checksum != 0);
    CHECK(info.dataSize > 0);

    // Load.
    std::string loaded;
    CHECK(saves.loadFromSlot(0, "upper", loaded));
    CHECK(loaded == "hello world");

    // Invalid slot.
    CHECK(!saves.hasSave(5));
    loaded = "unchanged";
    CHECK(!saves.loadFromSlot(5, "upper", loaded));
    CHECK(loaded == "unchanged");
}

// ============================================================================
// Multiple slots
// ============================================================================
static void test_multiple_slots() {
    std::printf("-- Multiple Slots --\n");

    const char* dir = "/tmp/fm_save_test_multi";
    std::filesystem::remove_all(dir);

    fm::SaveSystem saves;
    CHECK(saves.initialize(dir));
    saves.registerSerializer("upper", toUpper, toLower);

    CHECK(saves.saveToSlot(0, "Save 1", "upper", "alpha"));
    CHECK(saves.saveToSlot(1, "Save 2", "upper", "bravo"));
    CHECK(saves.saveToSlot(2, "Save 3", "upper", "charlie"));

    CHECK(saves.hasSave(0));
    CHECK(saves.hasSave(1));
    CHECK(saves.hasSave(2));
    CHECK(!saves.hasSave(3));

    CHECK(saves.countValidSaves() == 3);

    // Load each and verify.
    std::string loaded;
    CHECK(saves.loadFromSlot(0, "upper", loaded));
    CHECK(loaded == "alpha");
    CHECK(saves.loadFromSlot(1, "upper", loaded));
    CHECK(loaded == "bravo");
    CHECK(saves.loadFromSlot(2, "upper", loaded));
    CHECK(loaded == "charlie");

    // Overwrite slot 1.
    CHECK(saves.saveToSlot(1, "Save 2 Updated", "upper", "delta"));
    CHECK(saves.loadFromSlot(1, "upper", loaded));
    CHECK(loaded == "delta");
    auto info = saves.getSlotInfo(1);
    CHECK(info.displayName == "Save 2 Updated");
}

// ============================================================================
// Delete slot
// ============================================================================
static void test_delete_slot() {
    std::printf("-- Delete Slot --\n");

    const char* dir = "/tmp/fm_save_test_del";
    std::filesystem::remove_all(dir);

    fm::SaveSystem saves;
    CHECK(saves.initialize(dir));
    saves.registerSerializer("upper", toUpper, toLower);

    CHECK(saves.saveToSlot(0, "Save A", "upper", "test"));
    CHECK(saves.saveToSlot(1, "Save B", "upper", "test2"));

    CHECK(saves.deleteSlot(0));
    CHECK(!saves.hasSave(0));
    CHECK(saves.hasSave(1));

    // Delete non-existent slot.
    CHECK(!saves.deleteSlot(5));

    // Count after delete.
    CHECK(saves.countValidSaves() == 1);
}

// ============================================================================
// Quick save / load
// ============================================================================
static void test_quick_save() {
    std::printf("-- Quick Save/Load --\n");

    const char* dir = "/tmp/fm_save_test_quick";
    std::filesystem::remove_all(dir);

    fm::SaveSystem saves;
    CHECK(saves.initialize(dir));
    saves.registerSerializer("upper", toUpper, toLower);

    CHECK(!saves.hasQuickSave());

    CHECK(saves.quickSave("upper", "quick data"));
    CHECK(saves.hasQuickSave());

    std::string loaded;
    CHECK(saves.quickLoad("upper", loaded));
    CHECK(loaded == "quick data");

    // Quick save should use the dedicated slot.
    auto info = saves.getSlotInfo(fm::SaveSystem::quickSaveSlot);
    CHECK(info.valid);
    CHECK(info.displayName == "Quick Save");
}

// ============================================================================
// Auto-save
// ============================================================================
static void test_auto_save() {
    std::printf("-- Auto Save --\n");

    const char* dir = "/tmp/fm_save_test_auto";
    std::filesystem::remove_all(dir);

    fm::SaveSystem saves;
    CHECK(saves.initialize(dir));
    saves.registerSerializer("upper", toUpper, toLower);

    CHECK(!saves.hasAutoSave());

    CHECK(saves.autoSave("upper", "auto data"));
    CHECK(saves.hasAutoSave());

    std::string loaded;
    CHECK(saves.loadAutoSave("upper", loaded));
    CHECK(loaded == "auto data");

    auto info = saves.getSlotInfo(fm::SaveSystem::autoSaveSlot);
    CHECK(info.valid);
    CHECK(info.displayName == "Auto Save");
}

// ============================================================================
// Serializer registry
// ============================================================================
static void test_serializer_registry() {
    std::printf("-- Serializer Registry --\n");

    fm::SaveSystem saves;

    CHECK(!saves.hasSerializer("nonexistent"));

    // Register a serializer.
    saves.registerSerializer("reverse",
        [](const std::string& s) {
            return std::string(s.rbegin(), s.rend());
        },
        [](const std::string& s) {
            return std::string(s.rbegin(), s.rend());
        });

    CHECK(saves.hasSerializer("reverse"));

    const char* dir = "/tmp/fm_save_test_ser";
    std::filesystem::remove_all(dir);
    CHECK(saves.initialize(dir));

    CHECK(saves.saveToSlot(0, "Reverse Save", "reverse", "hello"));
    std::string loaded;
    CHECK(saves.loadFromSlot(0, "reverse", loaded));
    CHECK(loaded == "hello");

    // Saving with unregistered type should fail.
    CHECK(!saves.saveToSlot(1, "Bad Save", "unregistered", "data"));
}

// ============================================================================
// Playtime tracking
// ============================================================================
static void test_playtime() {
    std::printf("-- Playtime --\n");

    fm::SaveSystem saves;
    CHECK_NEAR(saves.getPlaytime(), 0.0f, 0.001f);

    saves.addPlaytime(10.0f);
    saves.addPlaytime(5.5f);
    CHECK_NEAR(saves.getPlaytime(), 15.5f, 0.001f);

    saves.resetPlaytime();
    CHECK_NEAR(saves.getPlaytime(), 0.0f, 0.001f);
}

// ============================================================================
// Checksum integrity
// ============================================================================
static void test_checksum() {
    std::printf("-- Checksum Integrity --\n");

    const char* dir = "/tmp/fm_save_test_checksum";
    std::filesystem::remove_all(dir);

    fm::SaveSystem saves;
    CHECK(saves.initialize(dir));
    saves.registerSerializer("upper", toUpper, toLower);

    CHECK(saves.saveToSlot(0, "Integrity", "upper", "test data"));

    // Corrupt the save file.
    {
        std::ofstream f(saves.slotPath(0), std::ios::binary | std::ios::out);
        // Write garbage at the end.
        f << "CORRUPTED";
    }

    // Loading should fail due to checksum mismatch.
    std::string loaded;
    CHECK(!saves.loadFromSlot(0, "upper", loaded));

    // hasSave should still detect the file (header is intact).
    // But loadRawData should return empty due to checksum failure.
    CHECK(saves.loadRawData(0).empty());
}

// ============================================================================
// All slots enumeration
// ============================================================================
static void test_all_slots() {
    std::printf("-- All Slots Enumeration --\n");

    const char* dir = "/tmp/fm_save_test_all";
    std::filesystem::remove_all(dir);

    fm::SaveSystem saves;
    CHECK(saves.initialize(dir));
    saves.registerSerializer("upper", toUpper, toLower);

    CHECK(saves.saveToSlot(0, "A", "upper", "1"));
    CHECK(saves.saveToSlot(3, "B", "upper", "2"));
    CHECK(saves.saveToSlot(7, "C", "upper", "3"));

    auto slots = saves.getSlots();
    CHECK(static_cast<int>(slots.size()) == fm::SaveSystem::maxSlots);

    int validCount = 0;
    for (const auto& s : slots) {
        if (s.valid) {
            ++validCount;
        }
    }
    CHECK(validCount == 3);
}

int main() {
    std::printf("=== Save System Tests (Step 30b) ===\n\n");

    test_init();
    test_save_load();
    test_multiple_slots();
    test_delete_slot();
    test_quick_save();
    test_auto_save();
    test_serializer_registry();
    test_playtime();
    test_checksum();
    test_all_slots();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
