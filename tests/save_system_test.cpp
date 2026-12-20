// ============================================================================
// FM Engine — Save System Test (Step 27g)
// ----------------------------------------------------------------------------
// Tests the SaveSystem: save/load slots, auto-save, list, delete,
// timestamps, latest slot, and JSON bulk save/load.
// ============================================================================

#include "core/SaveSystem.h"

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

static void test_save_load() {
    SECTION("SaveSystem: Save & Load");
    fm::SaveSystem save;
    CHECK(!save.hasSlot(0), "Slot 0 empty initially");

    bool ok = save.save(0, "Level 1", "{\"level\":1}");
    CHECK(ok, "Save succeeds");
    CHECK(save.hasSlot(0), "Slot 0 filled after save");

    std::string payload;
    ok = save.load(0, payload);
    CHECK(ok, "Load succeeds");
    CHECK(payload == "{\"level\":1}", "Loaded payload matches");
}

static void test_load_missing() {
    SECTION("SaveSystem: Load Missing");
    fm::SaveSystem save;
    std::string payload;
    CHECK(!save.load(5, payload), "Load on empty slot returns false");
    fm::GameStateEntry entry;
    CHECK(!save.loadEntry(5, entry), "loadEntry on empty slot returns false");
}

static void test_multiple_slots() {
    SECTION("SaveSystem: Multiple Slots");
    fm::SaveSystem save;
    save.save(0, "Save A", "data_a");
    save.save(1, "Save B", "data_b");
    save.save(2, "Save C", "data_c");

    CHECK(save.count() == 3, "3 slots saved");
    CHECK(save.hasSlot(0), "Slot 0 present");
    CHECK(save.hasSlot(1), "Slot 1 present");
    CHECK(save.hasSlot(2), "Slot 2 present");

    std::string payload;
    save.load(1, payload);
    CHECK(payload == "data_b", "Slot 1 loads correct data");
    save.load(2, payload);
    CHECK(payload == "data_c", "Slot 2 loads correct data");
}

static void test_overwrite() {
    SECTION("SaveSystem: Overwrite Slot");
    fm::SaveSystem save;
    save.save(0, "Original", "data1");
    save.save(0, "Updated", "data2");

    CHECK(save.count() == 1, "Still 1 slot after overwrite");
    std::string payload;
    save.load(0, payload);
    CHECK(payload == "data2", "Overwrite updates payload");

    auto* entry = save.getEntry(0);
    CHECK(entry != nullptr && entry->name == "Updated", "Overwrite updates name");
}

static void test_delete() {
    SECTION("SaveSystem: Delete Slot");
    fm::SaveSystem save;
    save.save(0, "A", "a");
    save.save(1, "B", "b");

    CHECK(save.deleteSlot(0), "Delete returns true");
    CHECK(!save.hasSlot(0), "Slot 0 deleted");
    CHECK(save.hasSlot(1), "Slot 1 still present");
    CHECK(!save.deleteSlot(0), "Delete empty slot returns false");
}

static void test_clear() {
    SECTION("SaveSystem: Clear");
    fm::SaveSystem save;
    save.save(0, "A", "a");
    save.save(1, "B", "b");
    CHECK(save.count() == 2, "2 slots before clear");
    save.clear();
    CHECK(save.count() == 0, "0 slots after clear");
}

static void test_auto_save() {
    SECTION("SaveSystem: Auto Save");
    fm::SaveSystem save;
    bool ok = save.autoSave("{\"auto\":true}");
    CHECK(ok, "Auto-save succeeds");
    CHECK(save.hasSlot(0), "Auto-save fills slot 0");

    auto* entry = save.getEntry(0);
    CHECK(entry != nullptr && entry->isAutoSave, "Auto-save flagged as isAutoSave");
    CHECK(entry->name == "Auto Save", "Auto-save has default name");
}

static void test_save_to_new_slot() {
    SECTION("SaveSystem: Save To New Slot");
    fm::SaveSystem save;
    save.save(0, "Existing", "data0");

    bool ok = save.saveToNewSlot("New Save", "data_new");
    CHECK(ok, "saveToNewSlot succeeds");
    CHECK(save.count() == 2, "2 slots after saveToNewSlot");

    // Should skip slot 0 and use slot 1.
    CHECK(save.hasSlot(1), "New slot filled slot 1 (skipped 0)");
    std::string payload;
    save.load(1, payload);
    CHECK(payload == "data_new", "New slot has correct payload");
}

static void test_save_to_new_slot_full() {
    SECTION("SaveSystem: Save To New Slot (Full)");
    fm::SaveSystem save;
    for (std::size_t i = 0; i < fm::SaveSystem::MaxSlots; ++i) {
        save.save(static_cast<std::uint32_t>(i), "S" + std::to_string(i), "data");
    }
    CHECK(save.count() == fm::SaveSystem::MaxSlots, "All slots full");

    bool ok = save.saveToNewSlot("Overflow", "data");
    CHECK(!ok, "saveToNewSlot fails when all slots full");
}

static void test_list_all() {
    SECTION("SaveSystem: List All");
    fm::SaveSystem save;
    save.save(2, "C", "c");
    save.save(0, "A", "a");
    save.save(1, "B", "b");

    auto entries = save.listAll();
    CHECK(entries.size() == 3, "listAll returns 3 entries");
    CHECK(entries[0].slotIndex == 0, "First entry is slot 0");
    CHECK(entries[1].slotIndex == 1, "Second entry is slot 1");
    CHECK(entries[2].slotIndex == 2, "Third entry is slot 2");
}

static void test_slot_names() {
    SECTION("SaveSystem: Slot Names");
    fm::SaveSystem save;
    save.save(0, "First", "a");
    save.save(1, "Second", "b");

    auto names = save.slotNames();
    CHECK(names.size() == 2, "slotNames returns 2");
    bool hasFirst = false, hasSecond = false;
    for (const auto& n : names) {
        if (n == "First") hasFirst = true;
        if (n == "Second") hasSecond = true;
    }
    CHECK(hasFirst && hasSecond, "slotNames contains both names");
}

static void test_latest_slot() {
    SECTION("SaveSystem: Latest Slot");
    fm::SaveSystem save;
    CHECK(save.latestSlot() == -1, "latestSlot is -1 when empty");

    save.save(0, "Old", "a");
    save.save(1, "New", "b");
    save.save(2, "Newest", "c");

    long latest = save.latestSlot();
    CHECK(latest >= 0, "latestSlot returns valid index");
    // All saves happen in quick succession, but slot 2 was saved last.
    CHECK(latest == 2, "latestSlot returns most recently saved slot");
}

static void test_entry_json() {
    SECTION("SaveSystem: Entry JSON");
    fm::GameStateEntry entry;
    entry.name = "Test";
    entry.payload = "{\"k\":1}";
    entry.timestamp = 1234567890;
    entry.slotIndex = 3;
    entry.isAutoSave = true;

    fm::JsonValue j = entry.toJson();
    CHECK(j.type() == fm::JsonValue::Type::Object, "toJson produces object");

    fm::GameStateEntry decoded = fm::GameStateEntry::fromJson(j);
    CHECK(decoded.name == "Test", "fromJson name");
    CHECK(decoded.payload == "{\"k\":1}", "fromJson payload");
    CHECK(decoded.timestamp == 1234567890, "fromJson timestamp");
    CHECK(decoded.slotIndex == 3, "fromJson slotIndex");
    CHECK(decoded.isAutoSave, "fromJson isAutoSave");
}

static void test_bulk_json() {
    SECTION("SaveSystem: Bulk JSON");
    fm::SaveSystem save;
    save.save(0, "A", "data_a");
    save.save(1, "B", "data_b");
    save.save(2, "C", "data_c");

    std::string json = save.saveAllToJson();
    CHECK(!json.empty(), "saveAllToJson produces non-empty string");

    fm::SaveSystem loaded;
    bool ok = loaded.loadAllFromJson(json);
    CHECK(ok, "loadAllFromJson succeeds");
    CHECK(loaded.count() == 3, "3 slots loaded from JSON");

    std::string payload;
    loaded.load(1, payload);
    CHECK(payload == "data_b", "Slot 1 payload loaded correctly");
}

static void test_bulk_invalid() {
    SECTION("SaveSystem: Bulk Invalid JSON");
    fm::SaveSystem save;
    CHECK(!save.loadAllFromJson("invalid"), "loadAllFromJson fails on invalid JSON");
    CHECK(save.loadAllFromJson("[1,2,3]"), "loadAllFromJson on non-object array entries is lenient");
}

static void test_max_slots() {
    SECTION("SaveSystem: Max Slots Boundary");
    fm::SaveSystem save;
    // Slot index equal to MaxSlots should fail.
    bool ok = save.save(static_cast<std::uint32_t>(fm::SaveSystem::MaxSlots), "Over", "x");
    CHECK(!ok, "Save to index == MaxSlots fails");

    // Valid slot at MaxSlots - 1.
    ok = save.save(static_cast<std::uint32_t>(fm::SaveSystem::MaxSlots - 1), "Last", "x");
    CHECK(ok, "Save to index == MaxSlots-1 succeeds");
}

int main() {
    std::printf("=== Save System Step 27g ===\n");

    test_save_load();
    test_load_missing();
    test_multiple_slots();
    test_overwrite();
    test_delete();
    test_clear();
    test_auto_save();
    test_save_to_new_slot();
    test_save_to_new_slot_full();
    test_list_all();
    test_slot_names();
    test_latest_slot();
    test_entry_json();
    test_bulk_json();
    test_bulk_invalid();
    test_max_slots();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
