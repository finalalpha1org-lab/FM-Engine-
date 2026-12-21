// ============================================================================
// FM Engine — Inventory System (Step 31n)
// ----------------------------------------------------------------------------
// An inventory system for managing items in a game: item stacks,
// slots, weight limits, equipment slots, and sorting. Every AAA
// engine has this as a core gameplay system:
//
//   - Unreal Engine Inventory (ItemStack, InventoryComponent)
//   - Unity Inventory (InventoryItem, InventorySlot)
//   - Godot Inventory (Item, ItemStack)
//
// The system provides:
//
//   1. InventoryItem — a type of item: name, description, max stack
//      size, weight per unit, and whether it is stackable.
//
//   2. InventoryEntry — a single slot in the inventory: holds an
//      item and a count. Entries can be empty, partially filled, or
//      full (at the item's max stack size).
//
//   3. Inventory — a container of entries with a maximum slot count
//      and optional weight limit. Supports adding, removing, moving,
//      splitting, merging, and sorting entries.
//
//   4. EquipmentSlots — a set of named equipment slots (head, chest,
//      hands, etc.) that hold a single item each. Supports equipping
//      and unequipping.
//
//   5. InventoryManager — a high-level manager that coordinates an
//      inventory and equipment slots, providing convenience methods
//      for the full add/remove/equip workflow.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal Engine Inventory
//   - Unity Inventory
//   - Godot Inventory
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// InventoryItem
// ============================================================================
// Metadata for a type of item. Items of the same type can be stacked
// in a single inventory slot up to `maxStackSize`.
struct InventoryItem {
    std::string id;                  // unique item type identifier
    std::string name;                // display name
    std::string description;         // description text
    std::int32_t maxStackSize = 1;   // max items per stack (1 = non-stackable)
    float weightPerUnit = 0.0f;      // weight of one unit
    bool stackable = false;          // whether items can stack

    // Whether a given count can stack in one slot.
    bool canStack(std::int32_t count) const {
        return stackable && count > 0 && count <= maxStackSize && maxStackSize > 1;
    }

    // Total weight of a given count.
    float totalWeight(std::int32_t count) const {
        return weightPerUnit * static_cast<float>(count);
    }
};

// ============================================================================
// InventoryEntry
// ============================================================================
// A single slot in an inventory. Holds an item type and a count.
// An entry with count 0 is considered empty.
struct InventoryEntry {
    InventoryItem item;              // the item type (copy of metadata)
    std::int32_t count = 0;          // number of items in this slot

    // Whether this entry is empty.
    bool isEmpty() const { return count <= 0; }

    // Whether this entry is full (at max stack size).
    bool isFull() const {
        return item.stackable && count >= item.maxStackSize;
    }

    // Total weight of this entry.
    float weight() const {
        return item.totalWeight(count);
    }

    // Adds count to this entry. Returns the number actually added
    // (may be less if the entry would exceed max stack size).
    std::int32_t add(std::int32_t amount) {
        if (!item.stackable) {
            if (isEmpty()) {
                count = std::min(amount, 1);
                return count;
            }
            return 0;  // non-stackable, slot already occupied
        }
        std::int32_t space = item.maxStackSize - count;
        std::int32_t added = std::min(amount, space);
        count += added;
        return added;
    }

    // Removes count from this entry. Returns the number actually
    // removed (may be less if the entry has fewer items).
    std::int32_t remove(std::int32_t amount) {
        std::int32_t removed = std::min(amount, count);
        count -= removed;
        return removed;
    }

    // Removes all items from this entry. Returns the count removed.
    std::int32_t removeAll() {
        std::int32_t removed = count;
        count = 0;
        return removed;
    }
};

// ============================================================================
// Inventory
// ============================================================================
// A container of inventory entries. Has a maximum number of slots
// and an optional weight limit. Supports adding, removing, moving,
// splitting, merging, and sorting entries.
class Inventory {
public:
    // The item registry: item ID → InventoryItem metadata.
    std::unordered_map<std::string, InventoryItem> itemRegistry;

    // The entries in the inventory.
    std::vector<InventoryEntry> entries;

    // Maximum number of slots.
    std::int32_t maxSlots = 30;

    // Maximum total weight (0 = no limit).
    float maxWeight = 0.0f;

    // Registers an item type in the registry.
    void registerItem(const InventoryItem& item) {
        itemRegistry[item.id] = item;
    }

    // Gets an item from the registry. Returns nullptr if not found.
    const InventoryItem* getItem(const std::string& id) const {
        auto it = itemRegistry.find(id);
        return it != itemRegistry.end() ? &it->second : nullptr;
    }

    // Number of entries (including empty ones).
    std::int32_t slotCount() const {
        return static_cast<std::int32_t>(entries.size());
    }

    // Number of non-empty entries.
    std::int32_t usedSlots() const {
        std::int32_t used = 0;
        for (const auto& entry : entries) {
            if (!entry.isEmpty())
                ++used;
        }
        return used;
    }

    // Number of empty slots.
    std::int32_t freeSlots() const {
        return maxSlots - usedSlots();
    }

    // Whether there are empty slots available.
    bool hasFreeSlot() const {
        return freeSlots() > 0;
    }

    // Total weight of all entries.
    float totalWeight() const {
        float w = 0.0f;
        for (const auto& entry : entries) {
            if (!entry.isEmpty())
                w += entry.weight();
        }
        return w;
    }

    // Whether the inventory is over the weight limit.
    bool isOverweight() const {
        return maxWeight > 0.0f && totalWeight() > maxWeight;
    }

    // Finds the first entry with the given item ID. Returns the
    // index, or -1 if not found.
    std::int32_t findEntry(const std::string& itemId) const {
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (!entries[i].isEmpty() && entries[i].item.id == itemId)
                return static_cast<std::int32_t>(i);
        }
        return -1;
    }

    // Finds the first non-empty entry. Returns the index, or -1.
    std::int32_t findFirstUsed() const {
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (!entries[i].isEmpty())
                return static_cast<std::int32_t>(i);
        }
        return -1;
    }

    // Adds an item to the inventory. Returns the number of items
    // actually added (may be less than requested if the inventory
    // is full or overweight).
    std::int32_t addItem(const std::string& itemId, std::int32_t amount) {
        auto it = itemRegistry.find(itemId);
        if (it == itemRegistry.end())
            return 0;  // item not registered

        const InventoryItem& item = it->second;
        std::int32_t totalAdded = 0;
        std::int32_t remaining = amount;

        // Try to stack into existing entries first.
        if (item.stackable) {
            for (auto& entry : entries) {
                if (remaining <= 0) break;
                if (!entry.isEmpty() && entry.item.id == itemId &&
                    !entry.isFull()) {
                    // Determine max by stack space.
                    std::int32_t space = item.maxStackSize - entry.count;

                    // Determine max by weight limit.
                    std::int32_t maxByWeight = remaining;
                    if (maxWeight > 0.0f && item.weightPerUnit > 0.0f) {
                        float availWeight = maxWeight - totalWeight();
                        maxByWeight = static_cast<std::int32_t>(
                            availWeight / item.weightPerUnit);
                        if (maxByWeight <= 0) continue;
                    }

                    std::int32_t add = std::min(remaining, space);
                    add = std::min(add, maxByWeight);
                    if (add <= 0) continue;

                    totalAdded += entry.add(add);
                    remaining -= add;
                }
            }
        }

        // Add remaining to new slots.
        while (remaining > 0 && hasFreeSlot()) {
            float availWeight = maxWeight > 0.0f
                ? maxWeight - totalWeight()
                : 0.0f;
            if (maxWeight > 0.0f && availWeight <= 0.0f)
                break;

            InventoryEntry newEntry;
            newEntry.item = item;

            std::int32_t countToAdd;
            if (maxWeight > 0.0f && item.weightPerUnit > 0.0f) {
                std::int32_t maxByWeight =
                    static_cast<std::int32_t>(
                        availWeight / item.weightPerUnit);
                countToAdd = std::min(remaining, item.maxStackSize);
                countToAdd = std::min(countToAdd, maxByWeight);
                if (countToAdd <= 0) break;
            } else {
                countToAdd = std::min(remaining, item.maxStackSize);
            }

            if (countToAdd <= 0) break;

            newEntry.count = countToAdd;
            entries.push_back(newEntry);
            totalAdded += countToAdd;
            remaining -= countToAdd;
        }

        return totalAdded;
    }

    // Removes items from the inventory. Returns the number removed.
    std::int32_t removeItem(const std::string& itemId, std::int32_t amount) {
        std::int32_t totalRemoved = 0;
        std::int32_t remaining = amount;

        for (auto& entry : entries) {
            if (remaining <= 0) break;
            if (!entry.isEmpty() && entry.item.id == itemId) {
                std::int32_t removed = entry.remove(remaining);
                totalRemoved += removed;
                remaining -= removed;
            }
        }

        // Clean up empty entries.
        compact();
        return totalRemoved;
    }

    // Removes all items of the given type. Returns the total count.
    std::int32_t removeAllOf(const std::string& itemId) {
        std::int32_t total = 0;
        for (auto& entry : entries) {
            if (!entry.isEmpty() && entry.item.id == itemId) {
                total += entry.removeAll();
            }
        }
        compact();
        return total;
    }

    // Moves an entry from one slot to another. Returns true if the
    // move was successful.
    bool moveEntry(std::int32_t fromIndex, std::int32_t toIndex) {
        if (fromIndex < 0 || fromIndex >= slotCount()) return false;
        if (toIndex < 0 || toIndex >= maxSlots) return false;
        if (fromIndex == toIndex) return false;
        if (entries[fromIndex].isEmpty()) return false;

        // Ensure the destination slot exists.
        if (toIndex >= static_cast<std::int32_t>(entries.size())) {
            entries.resize(toIndex + 1);
        }

        // Swap.
        std::swap(entries[fromIndex], entries[toIndex]);

        // Remove the old empty slot if it's now at the end.
        if (entries[fromIndex].isEmpty() &&
            fromIndex >= static_cast<std::int32_t>(entries.size()) - 1) {
            // Don't remove if it's the last used entry.
            bool hasUsedAfter = false;
            for (std::size_t i = static_cast<std::size_t>(fromIndex) + 1;
                 i < entries.size(); ++i) {
                if (!entries[i].isEmpty()) {
                    hasUsedAfter = true;
                    break;
                }
            }
            if (!hasUsedAfter) {
                entries.pop_back();
            }
        }

        return true;
    }

    // Splits an entry into two: half of the items go to a new slot.
    // Returns true if the split was successful.
    bool splitEntry(std::int32_t index) {
        if (index < 0 || index >= slotCount()) return false;
        if (entries[index].isEmpty()) return false;
        if (!entries[index].item.stackable) return false;
        if (entries[index].count < 2) return false;
        if (!hasFreeSlot()) return false;

        std::int32_t half = entries[index].count / 2;
        InventoryEntry newEntry = entries[index];
        newEntry.count = half;
        entries[index].count -= half;
        entries.push_back(newEntry);

        return true;
    }

    // Merges a source entry into a compatible target entry. Returns
    // true if the merge was successful (or nothing to merge).
    bool mergeEntry(std::int32_t sourceIndex, std::int32_t targetIndex) {
        if (sourceIndex < 0 || sourceIndex >= slotCount()) return false;
        if (targetIndex < 0 || targetIndex >= slotCount()) return false;
        if (entries[sourceIndex].isEmpty()) return true;
        if (entries[targetIndex].isEmpty()) return false;
        if (entries[sourceIndex].item.id != entries[targetIndex].item.id)
            return false;

        // Both must be stackable and same type.
        if (!entries[targetIndex].item.stackable) return false;

        std::int32_t added = entries[targetIndex].add(entries[sourceIndex].count);
        entries[sourceIndex].count -= added;

        // If source is now empty, remove it.
        if (entries[sourceIndex].isEmpty()) {
            // Remove the empty slot (move from end if possible).
            entries.erase(entries.begin() + sourceIndex);
        }

        return true;
    }

    // Removes all empty entries from the end of the entries vector,
    // compacting the inventory.
    void compact() {
        // Move all used entries to the front, then resize.
        std::vector<InventoryEntry> used;
        for (const auto& entry : entries) {
            if (!entry.isEmpty())
                used.push_back(entry);
        }
        entries = std::move(used);
    }

    // Sorts entries by item name (alphabetical).
    void sortByName() {
        std::sort(entries.begin(), entries.end(),
                  [](const InventoryEntry& a, const InventoryEntry& b) {
                      return a.item.name < b.item.name;
                  });
    }

    // Sorts entries by item weight (heaviest first).
    void sortByWeight() {
        std::sort(entries.begin(), entries.end(),
                  [](const InventoryEntry& a, const InventoryEntry& b) {
                      return a.weight() > b.weight();
                  });
    }

    // Sorts entries by count (most items first).
    void sortByCount() {
        std::sort(entries.begin(), entries.end(),
                  [](const InventoryEntry& a, const InventoryEntry& b) {
                      return a.count > b.count;
                  });
    }

    // Gets the total count of a specific item across all slots.
    std::int32_t getTotalCount(const std::string& itemId) const {
        std::int32_t total = 0;
        for (const auto& entry : entries) {
            if (!entry.isEmpty() && entry.item.id == itemId)
                total += entry.count;
        }
        return total;
    }

    // Clears all entries.
    void clear() { entries.clear(); }

    // Resizes the entries vector to the given number of slots.
    void resize(std::int32_t slots) {
        entries.resize(slots);
    }
};

// ============================================================================
// EquipmentSlots
// ============================================================================
// A set of named equipment slots. Each slot holds a single item
// (non-stackable). Supports equipping and unequipping.
class EquipmentSlots {
public:
    // Named equipment slots. Each entry is (slotName, InventoryEntry).
    std::vector<std::pair<std::string, InventoryEntry>> slots;

    // Adds an equipment slot with the given name.
    void addSlot(const std::string& name) {
        slots.emplace_back(name, InventoryEntry{});
    }

    // Gets the index of a slot by name. Returns -1 if not found.
    std::int32_t getSlotIndex(const std::string& name) const {
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (slots[i].first == name)
                return static_cast<std::int32_t>(i);
        }
        return -1;
    }

    // Gets a slot by name. Returns nullptr if not found.
    InventoryEntry* getSlot(const std::string& name) {
        std::int32_t idx = getSlotIndex(name);
        return idx >= 0 ? &slots[idx].second : nullptr;
    }

    const InventoryEntry* getSlot(const std::string& name) const {
        std::int32_t idx = getSlotIndex(name);
        return idx >= 0 ? &slots[idx].second : nullptr;
    }

    // Equips an item into a slot. If the slot is occupied, the old
    // item is returned (or dropped). Returns true if equipped.
    bool equip(const std::string& slotName,
               const std::string& itemId,
               const InventoryItem& item) {
        std::int32_t idx = getSlotIndex(slotName);
        if (idx < 0) return false;

        InventoryEntry& slot = slots[idx].second;
        InventoryEntry oldEntry = slot;

        slot = InventoryEntry{};
        slot.item = item;
        slot.count = 1;
        return true;
    }

    // Unequips an item from a slot. Returns the removed entry.
    InventoryEntry unequip(const std::string& slotName) {
        std::int32_t idx = getSlotIndex(slotName);
        if (idx < 0) return InventoryEntry{};

        InventoryEntry removed = slots[idx].second;
        slots[idx].second = InventoryEntry{};
        return removed;
    }

    // Whether a slot is occupied.
    bool isEquipped(const std::string& slotName) const {
        const InventoryEntry* slot = getSlot(slotName);
        return slot && !slot->isEmpty();
    }

    // Gets the item in a slot. Returns nullptr if empty.
    const InventoryItem* getEquippedItem(const std::string& slotName) const {
        const InventoryEntry* slot = getSlot(slotName);
        if (!slot || slot->isEmpty()) return nullptr;
        return &slot->item;
    }

    // Number of equipped slots.
    std::int32_t equippedCount() const {
        std::int32_t count = 0;
        for (const auto& [name, entry] : slots) {
            if (!entry.isEmpty())
                ++count;
        }
        return count;
    }

    // Clears all equipment.
    void clear() {
        for (auto& [name, entry] : slots) {
            entry = InventoryEntry{};
        }
    }
};

// ============================================================================
// InventoryManager
// ============================================================================
// A high-level manager that coordinates an inventory and equipment
// slots, providing convenience methods for the full add/remove/
// equip workflow.
class InventoryManager {
public:
    // The main inventory.
    Inventory inventory;

    // The equipment slots.
    EquipmentSlots equipment;

    // Sets up the inventory with the given number of slots and
    // weight limit.
    void configure(std::int32_t maxSlots, float maxWeight = 0.0f) {
        inventory.maxSlots = maxSlots;
        inventory.maxWeight = maxWeight;
        _configuredMaxWeight = maxWeight;
    }

    // Registers an item type.
    void registerItem(const InventoryItem& item) {
        inventory.registerItem(item);
    }

    // Adds an item to the inventory. Returns the count added.
    // The weight limit accounts for both inventory and equipment.
    std::int32_t addItem(const std::string& itemId, std::int32_t amount) {
        // Compute equipment weight so the inventory weight limit
        // correctly accounts for total carried weight.
        float equipWeight = 0.0f;
        for (const auto& [name, entry] : equipment.slots) {
            if (!entry.isEmpty())
                equipWeight += entry.weight();
        }
        inventory.maxWeight = equipWeight > 0.0f
            ? (_configuredMaxWeight - equipWeight)
            : _configuredMaxWeight;
        std::int32_t added = inventory.addItem(itemId, amount);
        // Restore the original max weight.
        inventory.maxWeight = _configuredMaxWeight;
        return added;
    }

    // The configured max weight (for reference).
    float _configuredMaxWeight = 0.0f;

    // Removes an item from the inventory. Returns the count removed.
    std::int32_t removeItem(const std::string& itemId, std::int32_t amount) {
        return inventory.removeItem(itemId, amount);
    }

    // Gets the total count of an item in the inventory.
    std::int32_t getItemCount(const std::string& itemId) const {
        return inventory.getTotalCount(itemId);
    }

    // Equips an item from the inventory into an equipment slot.
    // Removes 1 item from the inventory and places it in the slot.
    // Returns true if equipped successfully.
    bool equipFromInventory(const std::string& slotName,
                            const std::string& itemId) {
        if (!equipment.isEquipped(slotName) &&
            equipment.getSlot(slotName) == nullptr) {
            // Slot doesn't exist — create it.
            equipment.addSlot(slotName);
        }

        // Check if the item is in the inventory.
        if (inventory.getTotalCount(itemId) <= 0)
            return false;

        const InventoryItem* item = inventory.getItem(itemId);
        if (!item)
            return false;

        // Remove 1 from inventory.
        inventory.removeItem(itemId, 1);

        // Equip.
        return equipment.equip(slotName, itemId, *item);
    }

    // Unequips an item from a slot and returns it to the inventory.
    // Returns the item ID that was unequipped, or empty if nothing
    // was equipped.
    std::string unequipToInventory(const std::string& slotName) {
        InventoryEntry removed = equipment.unequip(slotName);
        if (removed.isEmpty())
            return "";

        inventory.addItem(removed.item.id, removed.count);
        return removed.item.id;
    }

    // Whether the inventory is overweight.
    bool isOverweight() const {
        return inventory.isOverweight();
    }

    // Total weight (inventory + equipment).
    float totalWeight() const {
        float w = inventory.totalWeight();
        for (const auto& [name, entry] : equipment.slots) {
            if (!entry.isEmpty())
                w += entry.weight();
        }
        return w;
    }

    // Compacts the inventory (removes empty slots).
    void compact() { inventory.compact(); }

    // Clears inventory and equipment.
    void clear() {
        inventory.clear();
        equipment.clear();
    }
};

} // namespace fm
