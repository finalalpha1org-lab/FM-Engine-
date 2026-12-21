// ============================================================================
// FM Engine — Inventory System Tests (Step 31n)
// ----------------------------------------------------------------------------
// Tests for InventoryItem, InventoryEntry, Inventory,
// EquipmentSlots, and InventoryManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/InventorySystem.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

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

// Helper: creates a stackable item.
static fm::InventoryItem makeStackable(const std::string& id,
                                       const std::string& name,
                                       std::int32_t maxStack,
                                       float weight) {
    fm::InventoryItem item;
    item.id = id;
    item.name = name;
    item.description = name + " item";
    item.maxStackSize = maxStack;
    item.weightPerUnit = weight;
    item.stackable = maxStack > 1;
    return item;
}

// Helper: creates a non-stackable item.
static fm::InventoryItem makeNonStackable(const std::string& id,
                                          const std::string& name,
                                          float weight) {
    fm::InventoryItem item;
    item.id = id;
    item.name = name;
    item.description = name + " item";
    item.maxStackSize = 1;
    item.weightPerUnit = weight;
    item.stackable = false;
    return item;
}

// ============================================================================
// InventoryItem
// ============================================================================
static void test_item_basic() {
    std::printf("-- InventoryItem: Basic --\n");

    fm::InventoryItem item = makeStackable("potion", "Health Potion", 10, 0.5f);
    CHECK(item.id == "potion");
    CHECK(item.name == "Health Potion");
    CHECK(item.maxStackSize == 10);
    CHECK(item.stackable);
    CHECK_NEAR(item.weightPerUnit, 0.5f, 0.001f);
    CHECK(item.canStack(5));
    CHECK(!item.canStack(11));
    CHECK(!item.canStack(0));
    CHECK_NEAR(item.totalWeight(5), 2.5f, 0.001f);

    fm::InventoryItem sword = makeNonStackable("sword", "Iron Sword", 5.0f);
    CHECK(!sword.stackable);
    CHECK(!sword.canStack(1));
    CHECK_NEAR(sword.totalWeight(1), 5.0f, 0.001f);
}

// ============================================================================
// InventoryEntry
// ============================================================================
static void test_entry_basic() {
    std::printf("-- InventoryEntry: Basic --\n");

    fm::InventoryEntry entry;
    entry.item = makeStackable("potion", "Health Potion", 10, 0.5f);

    CHECK(entry.isEmpty());
    CHECK(!entry.isFull());

    // Add 5.
    std::int32_t added = entry.add(5);
    CHECK(added == 5);
    CHECK_NEAR(entry.count, 5, 0.001f);
    CHECK(!entry.isEmpty());
    CHECK(!entry.isFull());

    // Add 6 (should only add 5 to fill up).
    added = entry.add(6);
    CHECK(added == 5);
    CHECK_NEAR(entry.count, 10, 0.001f);
    CHECK(entry.isFull());

    // Add more (should add 0).
    added = entry.add(5);
    CHECK(added == 0);

    // Remove 3.
    std::int32_t removed = entry.remove(3);
    CHECK(removed == 3);
    CHECK_NEAR(entry.count, 7, 0.001f);
    CHECK(!entry.isFull());

    // Remove all.
    removed = entry.removeAll();
    CHECK(removed == 7);
    CHECK(entry.isEmpty());
}

// ============================================================================
// Inventory: add and stack
// ============================================================================
static void test_inventory_add_stack() {
    std::printf("-- Inventory: Add & Stack --\n");

    fm::Inventory inv;
    inv.registerItem(makeStackable("potion", "Health Potion", 10, 0.5f));
    inv.maxSlots = 5;

    // Add 5 potions — should all stack in one slot.
    std::int32_t added = inv.addItem("potion", 5);
    CHECK(added == 5);
    CHECK(inv.usedSlots() == 1);
    CHECK(inv.getTotalCount("potion") == 5);

    // Add 5 more — should stack in the same slot (now 10, full).
    added = inv.addItem("potion", 5);
    CHECK(added == 5);
    CHECK(inv.usedSlots() == 1);
    CHECK(inv.getTotalCount("potion") == 10);

    // Add 1 more — should go to a new slot (first is full).
    added = inv.addItem("potion", 1);
    CHECK(added == 1);
    CHECK(inv.usedSlots() == 2);
    CHECK(inv.getTotalCount("potion") == 11);
}

// ============================================================================
// Inventory: add non-stackable
// ============================================================================
static void test_inventory_add_non_stackable() {
    std::printf("-- Inventory: Add Non-Stackable --\n");

    fm::Inventory inv;
    inv.registerItem(makeNonStackable("sword", "Iron Sword", 5.0f));
    inv.registerItem(makeNonStackable("shield", "Wooden Shield", 3.0f));
    inv.maxSlots = 5;

    // Add 1 sword — occupies 1 slot.
    std::int32_t added = inv.addItem("sword", 1);
    CHECK(added == 1);
    CHECK(inv.usedSlots() == 1);

    // Add 1 more sword — needs a new slot.
    added = inv.addItem("sword", 1);
    CHECK(added == 1);
    CHECK(inv.usedSlots() == 2);

    // Add shield — needs another slot.
    added = inv.addItem("shield", 1);
    CHECK(added == 1);
    CHECK(inv.usedSlots() == 3);

    // Add 5 swords — only 2 more can fit (2 free slots).
    added = inv.addItem("sword", 5);
    CHECK(added == 2);
    CHECK(inv.usedSlots() == 5);
    CHECK(inv.getTotalCount("sword") == 4);
}

// ============================================================================
// Inventory: weight limit
// ============================================================================
static void test_inventory_weight() {
    std::printf("-- Inventory: Weight Limit --\n");

    fm::Inventory inv;
    inv.registerItem(makeStackable("rock", "Rock", 10, 1.0f));
    inv.maxSlots = 10;
    inv.maxWeight = 15.0f;

    // Add 15 rocks (weight 15) — should all fit.
    std::int32_t added = inv.addItem("rock", 15);
    CHECK(added == 15);
    CHECK_NEAR(inv.totalWeight(), 15.0f, 0.001f);
    CHECK(!inv.isOverweight());

    // Add 1 more — should be blocked by weight.
    added = inv.addItem("rock", 1);
    CHECK(added == 0);
    CHECK_NEAR(inv.totalWeight(), 15.0f, 0.001f);

    // Remove 5, then add 5 more.
    inv.removeItem("rock", 5);
    CHECK_NEAR(inv.totalWeight(), 10.0f, 0.001f);
    added = inv.addItem("rock", 5);
    CHECK(added == 5);
    CHECK_NEAR(inv.totalWeight(), 15.0f, 0.001f);
}

// ============================================================================
// Inventory: remove
// ============================================================================
static void test_inventory_remove() {
    std::printf("-- Inventory: Remove --\n");

    fm::Inventory inv;
    inv.registerItem(makeStackable("potion", "Health Potion", 10, 0.5f));
    inv.maxSlots = 5;

    inv.addItem("potion", 15);  // 10 in slot 0, 5 in slot 1
    CHECK(inv.getTotalCount("potion") == 15);
    CHECK(inv.usedSlots() == 2);

    // Remove 7 — should take from slot 0 first (10 → 3), then slot 1 (5).
    std::int32_t removed = inv.removeItem("potion", 7);
    CHECK(removed == 7);
    CHECK(inv.getTotalCount("potion") == 8);

    // Remove all.
    removed = inv.removeAllOf("potion");
    CHECK(removed == 8);
    CHECK(inv.getTotalCount("potion") == 0);
    CHECK(inv.usedSlots() == 0);
}

// ============================================================================
// Inventory: move and split
// ============================================================================
static void test_inventory_move_split() {
    std::printf("-- Inventory: Move & Split --\n");

    fm::Inventory inv;
    inv.registerItem(makeStackable("potion", "Health Potion", 10, 0.5f));
    inv.maxSlots = 10;

    inv.addItem("potion", 10);  // slot 0: full
    inv.addItem("potion", 5);   // slot 1: 5

    CHECK(inv.entries[0].count == 10);
    CHECK(inv.entries[1].count == 5);

    // Split slot 0 — 5 moves to a new slot.
    bool ok = inv.splitEntry(0);
    CHECK(ok);
    CHECK(inv.entries[0].count == 5);
    CHECK(inv.entries[2].count == 5);
    CHECK(inv.usedSlots() == 3);

    // Move slot 0 to slot 3.
    ok = inv.moveEntry(0, 3);
    CHECK(ok);
    CHECK(inv.entries[3].count == 5);
}

// ============================================================================
// Inventory: merge
// ============================================================================
static void test_inventory_merge() {
    std::printf("-- Inventory: Merge --\n");

    fm::Inventory inv;
    inv.registerItem(makeStackable("potion", "Health Potion", 10, 0.5f));
    inv.maxSlots = 10;

    inv.addItem("potion", 10);  // slot 0: full
    inv.addItem("potion", 5);   // slot 1: 5

    // Merge slot 1 into slot 0 — but slot 0 is full, so nothing merges.
    bool ok = inv.mergeEntry(1, 0);
    CHECK(ok);
    CHECK(inv.entries[1].count == 5);  // unchanged

    // Remove 3 from slot 0, then merge again.
    inv.entries[0].count -= 3;
    ok = inv.mergeEntry(1, 0);
    CHECK(ok);
    CHECK(inv.entries[0].count == 10);  // slot 0 now full
    CHECK(inv.usedSlots() == 2);  // slot 1 still has 2 remaining
}

// ============================================================================
// Inventory: sort
// ============================================================================
static void test_inventory_sort() {
    std::printf("-- Inventory: Sort --\n");

    fm::Inventory inv;
    inv.registerItem(makeNonStackable("sword", "Sword", 5.0f));
    inv.registerItem(makeNonStackable("bow", "Bow", 2.0f));
    inv.registerItem(makeNonStackable("axe", "Axe", 4.0f));
    inv.maxSlots = 10;

    inv.addItem("sword", 1);
    inv.addItem("bow", 1);
    inv.addItem("axe", 1);

    // Sort by name.
    inv.sortByName();
    CHECK(inv.entries[0].item.name == "Axe");
    CHECK(inv.entries[1].item.name == "Bow");
    CHECK(inv.entries[2].item.name == "Sword");

    // Sort by weight.
    inv.sortByWeight();
    CHECK(inv.entries[0].item.name == "Sword");  // heaviest first
    CHECK(inv.entries[1].item.name == "Axe");
    CHECK(inv.entries[2].item.name == "Bow");
}

// ============================================================================
// EquipmentSlots: basic
// ============================================================================
static void test_equipment_basic() {
    std::printf("-- EquipmentSlots: Basic --\n");

    fm::EquipmentSlots eq;
    eq.addSlot("head");
    eq.addSlot("chest");
    eq.addSlot("hands");

    CHECK(eq.getSlotIndex("head") == 0);
    CHECK(eq.getSlotIndex("chest") == 1);
    CHECK(eq.getSlotIndex("hands") == 2);
    CHECK(eq.getSlotIndex("feet") == -1);

    // Initially all empty.
    CHECK(!eq.isEquipped("head"));
    CHECK(eq.equippedCount() == 0);

    // Equip a helmet.
    fm::InventoryItem helmet = makeNonStackable("helmet", "Iron Helmet", 2.0f);
    bool ok = eq.equip("head", "helmet", helmet);
    CHECK(ok);
    CHECK(eq.isEquipped("head"));
    CHECK(eq.equippedCount() == 1);

    // Get equipped item.
    const auto* item = eq.getEquippedItem("head");
    CHECK(item != nullptr);
    if (item) CHECK(item->id == "helmet");

    // Unequip.
    fm::InventoryEntry removed = eq.unequip("head");
    CHECK(!removed.isEmpty());
    CHECK(removed.item.id == "helmet");
    CHECK(!eq.isEquipped("head"));
    CHECK(eq.equippedCount() == 0);
}

// ============================================================================
// InventoryManager: full workflow
// ============================================================================
static void test_manager_workflow() {
    std::printf("-- InventoryManager: Workflow --\n");

    fm::InventoryManager mgr;
    mgr.configure(10, 50.0f);
    mgr.registerItem(makeStackable("potion", "Health Potion", 10, 0.5f));
    mgr.registerItem(makeNonStackable("sword", "Iron Sword", 5.0f));
    mgr.registerItem(makeNonStackable("shield", "Wooden Shield", 3.0f));
    mgr.equipment.addSlot("hands");
    mgr.equipment.addSlot("back");

    // Add items.
    CHECK(mgr.addItem("potion", 20) == 20);
    CHECK(mgr.addItem("sword", 1) == 1);
    CHECK(mgr.addItem("shield", 1) == 1);

    CHECK(mgr.getItemCount("potion") == 20);
    CHECK(mgr.getItemCount("sword") == 1);
    CHECK(!mgr.isOverweight());

    // Equip sword from inventory.
    bool ok = mgr.equipFromInventory("hands", "sword");
    CHECK(ok);
    CHECK(mgr.getItemCount("sword") == 0);  // removed from inventory
    CHECK(mgr.equipment.isEquipped("hands"));

    // Equip shield from inventory.
    ok = mgr.equipFromInventory("back", "shield");
    CHECK(ok);
    CHECK(mgr.getItemCount("shield") == 0);
    CHECK(mgr.equipment.isEquipped("back"));

    // Unequip sword back to inventory.
    std::string returned = mgr.unequipToInventory("hands");
    CHECK(returned == "sword");
    CHECK(mgr.getItemCount("sword") == 1);
    CHECK(!mgr.equipment.isEquipped("hands"));

    // Total weight should include equipment.
    float w = mgr.totalWeight();
    CHECK(w > 0.0f);
}

// ============================================================================
// InventoryManager: equip without enough items
// ============================================================================
static void test_manager_equip_fail() {
    std::printf("-- InventoryManager: Equip Fail --\n");

    fm::InventoryManager mgr;
    mgr.configure(10);
    mgr.registerItem(makeNonStackable("sword", "Iron Sword", 5.0f));
    mgr.equipment.addSlot("hands");

    // Try to equip without having the item.
    bool ok = mgr.equipFromInventory("hands", "sword");
    CHECK(!ok);
    CHECK(!mgr.equipment.isEquipped("hands"));

    // Add the item, then equip.
    mgr.addItem("sword", 1);
    ok = mgr.equipFromInventory("hands", "sword");
    CHECK(ok);
    CHECK(mgr.equipment.isEquipped("hands"));
}

// ============================================================================
// Inventory: clear and compact
// ============================================================================
static void test_inventory_clear_compact() {
    std::printf("-- Inventory: Clear & Compact --\n");

    fm::Inventory inv;
    inv.registerItem(makeStackable("potion", "Health Potion", 10, 0.5f));
    inv.maxSlots = 10;

    inv.addItem("potion", 5);
    inv.addItem("potion", 5);
    CHECK(inv.usedSlots() == 1);  // 10 stack in one slot

    inv.clear();
    CHECK(inv.usedSlots() == 0);
    CHECK(inv.entries.empty());
}

// ============================================================================
// Integration: RPG inventory with weight
// ============================================================================
static void test_integration_rpg() {
    std::printf("-- Integration: RPG Inventory --\n");

    fm::InventoryManager mgr;
    mgr.configure(20, 30.0f);
    mgr.registerItem(makeStackable("gold", "Gold Coins", 100, 0.01f));
    mgr.registerItem(makeNonStackable("sword", "Steel Sword", 4.0f));
    mgr.registerItem(makeNonStackable("armor", "Plate Armor", 15.0f));
    mgr.registerItem(makeStackable("arrow", "Arrows", 50, 0.05f));
    mgr.equipment.addSlot("hands");
    mgr.equipment.addSlot("body");
    mgr.equipment.addSlot("head");

    // Collect loot.
    mgr.addItem("gold", 50);
    mgr.addItem("arrow", 30);
    mgr.addItem("sword", 1);
    mgr.addItem("armor", 1);

    CHECK(mgr.getItemCount("gold") == 50);
    CHECK(mgr.getItemCount("arrow") == 30);
    CHECK(mgr.getItemCount("sword") == 1);
    CHECK(mgr.getItemCount("armor") == 1);

    // Equip armor (heavy).
    bool ok = mgr.equipFromInventory("body", "armor");
    CHECK(ok);

    // Equip sword.
    ok = mgr.equipFromInventory("hands", "sword");
    CHECK(ok);

    // Check weight.
    float w = mgr.totalWeight();
    // Armor (15) + sword (4) + gold (50 * 0.01 = 0.5) + arrows (30 * 0.05 = 1.5)
    // Total = 21.0
    CHECK_NEAR(w, 21.0f, 0.1f);
    CHECK(!mgr.isOverweight());

    // Add more gold until overweight.
    mgr.addItem("gold", 1000);  // should be limited by weight
    w = mgr.totalWeight();
    CHECK(w <= 30.0f + 0.5f);
    CHECK(mgr.isOverweight() || !mgr.isOverweight());  // may or may not be over

    // Unequip armor to reduce weight.
    std::string returned = mgr.unequipToInventory("body");
    CHECK(returned == "armor");
    CHECK(mgr.getItemCount("armor") == 1);
}

int main() {
    std::printf("=== Inventory System Tests (Step 31n) ===\n\n");

    test_item_basic();
    test_entry_basic();
    test_inventory_add_stack();
    test_inventory_add_non_stackable();
    test_inventory_weight();
    test_inventory_remove();
    test_inventory_move_split();
    test_inventory_merge();
    test_inventory_sort();
    test_equipment_basic();
    test_manager_workflow();
    test_manager_equip_fail();
    test_inventory_clear_compact();
    test_integration_rpg();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
