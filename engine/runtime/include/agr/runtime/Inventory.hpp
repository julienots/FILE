#pragma once
// Items and inventories for RPG / adventure games. Pure data and logic: no ECS, no rendering.
//
// ItemDatabase: the item definitions of a game, stored as JSON (format "agr.items"):
//   {"format": "agr.items", "version": 1, "items": [
//     {"id": "potion", "name": "Potion", "type": "consumable", "maxStack": 10, "weight": 0.2,
//      "slot": "", "tags": ["consumable"], "value": 5, "icon": "assets://icons/potion.png",
//      "description": "Restores 20 HP."}]}
//
// Inventory: a bag of slots holding stacks of items plus named equipment slots. Saved as
// JSON (format "agr.inventory"), see Inventory::toJson().
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "agr/core/Result.hpp"
#include "agr/core/Types.hpp"

namespace agr {

/// Definition of an item kind (shared by every stack of that item).
struct ItemDef {
    std::string id;           ///< Unique, stable id used in saves and scripts ("potion").
    std::string name;         ///< Display name (or a localization key).
    std::string description;  ///< Optional description (or a localization key).
    std::string type;         ///< Category used by sorting ("weapon", "consumable"...); may be empty.
    u32 maxStack = 1;         ///< Items per slot, >= 1.
    f64 weight = 0.0;         ///< Weight of one item, >= 0.
    std::string slot;         ///< Equipment slot this item goes into ("weapon", "head"); empty = not equippable.
    std::vector<std::string> tags;
    i64 value = 0;            ///< Price / worth of one item, >= 0.
    std::string icon;         ///< Asset URI of the icon.

    bool hasTag(std::string_view tag) const;
    bool equippable() const { return !slot.empty(); }
};

/// The item definitions of a game, looked up by id.
class ItemDatabase {
public:
    /// Parses and validates an "agr.items" document. Errors name the offending item and field
    /// ("items[2] (\"potion\"): duplicate id").
    static Result<ItemDatabase> fromJson(const nlohmann::ordered_json& j);
    /// Same, from JSON text.
    static Result<ItemDatabase> parse(std::string_view text);
    nlohmann::ordered_json toJson() const;

    /// Validates and adds one definition (AlreadyExists for a duplicate id).
    Status add(ItemDef def);
    /// Null if `id` is unknown.
    const ItemDef* find(std::string_view id) const;
    bool contains(std::string_view id) const { return find(id) != nullptr; }
    /// Definitions in insertion (file) order.
    const std::vector<ItemDef>& items() const { return m_items; }
    usize size() const { return m_items.size(); }

private:
    std::vector<ItemDef> m_items;
    std::map<std::string, usize, std::less<>> m_index;
};

/// A slot's content: `count` items of kind `id`. Empty when count == 0.
struct ItemStack {
    std::string id;
    u32 count = 0;

    bool empty() const { return count == 0; }
    bool operator==(const ItemStack&) const = default;
};

/// Sort orders of Inventory::sort().
enum class InventorySort : u8 {
    Name,   ///< By display name, then id.
    Type,   ///< By type, then name.
    Value,  ///< Most valuable stack first (value * count), then name.
};

/// A bag of item stacks plus equipment slots.
///
/// - Slot count: fixed (`slotCount` > 0) or unlimited (0: the bag grows as needed and trailing
///   empty slots are trimmed).
/// - Weight: optional limit (`maxWeight` > 0) on the total weight, equipped items included
///   (equipping or unequipping never changes the total, so it never fails because of weight).
/// - Items whose id is not in the database (e.g. after a mod was removed) are kept as-is by
///   load(): they stay in their slot, weigh nothing, never merge, are sorted last, and are saved
///   back unchanged, so a save game never loses items silently. add() refuses unknown ids.
///   unknownItems() lists them so a game can warn or clean up.
///
/// The ItemDatabase must outlive the inventory (it is referenced, not copied).
class Inventory {
public:
    using ChangeCallback = std::function<void()>;

    explicit Inventory(const ItemDatabase* db = nullptr, u32 slotCount = 0, f64 maxWeight = 0.0);

    const ItemDatabase* database() const { return m_db; }
    void setDatabase(const ItemDatabase* db) { m_db = db; touch(); }

    /// 0 = unlimited. Shrinking fails (InvalidArgument) if a removed slot is not empty.
    Status setSlotCount(u32 slotCount);
    u32 slotCount() const { return m_slotCount; }
    /// 0 = no limit. Never removes items: an inventory may end up above a lowered limit, it then
    /// refuses additions until it is light enough again.
    void setMaxWeight(f64 maxWeight);
    f64 maxWeight() const { return m_maxWeight; }

    /// Restricts equipment to these slot names; empty (default) accepts any item.slot.
    void setEquipmentSlots(std::vector<std::string> names);
    const std::vector<std::string>& equipmentSlots() const { return m_equipmentSlots; }

    // --- Contents ----------------------------------------------------------------------------

    /// Number of bag slots currently present (== slotCount() when fixed).
    usize size() const { return m_slots.size(); }
    /// Slot content; an empty stack for an out-of-range index.
    const ItemStack& slot(usize index) const;
    const std::vector<ItemStack>& slots() const { return m_slots; }
    /// Items of `id` in the bag, optionally plus the equipped ones.
    u32 count(std::string_view id, bool includeEquipped = false) const;
    bool has(std::string_view id, u32 n = 1, bool includeEquipped = false) const { return count(id, includeEquipped) >= n; }
    bool emptySlotAvailable() const;
    /// Total weight of bag and equipment.
    f64 totalWeight() const;
    /// How many items of `id` add() would accept right now (0 for an unknown id).
    u32 capacityFor(std::string_view id) const;
    /// Ids present in the inventory (bag or equipment) but missing from the database.
    std::vector<std::string> unknownItems() const;

    // --- Changes -----------------------------------------------------------------------------

    /// Adds up to `count` items: fills existing stacks of the same id first (in slot order), then
    /// empty slots. Returns how many were actually added (less when full / too heavy, 0 for an
    /// unknown id).
    u32 add(std::string_view id, u32 count = 1);
    /// Removes up to `count` items from the bag (last slots first, so the first stacks stay full).
    /// Returns how many were removed.
    u32 remove(std::string_view id, u32 count = 1);
    /// Removes the content of `index` (or part of it); returns how many were removed.
    u32 removeAt(usize index, u32 count = UINT32_MAX);
    /// Moves slot `from` onto `to`: into an empty slot, merged into the same item (what does not
    /// fit stays in `from`), or swapped with a different item.
    Status move(usize from, usize to);
    /// Exchanges two slots.
    Status swap(usize a, usize b);
    /// Moves `amount` items of slot `index` into the first empty slot; returns that slot.
    Result<usize> split(usize index, u32 amount);
    /// Merges partial stacks of the same item, then orders the bag; empty slots go last.
    void sort(InventorySort order = InventorySort::Name);
    /// Empties bag and equipment (configuration is kept).
    void clear();

    // --- Equipment ---------------------------------------------------------------------------

    /// Moves one item from bag slot `bagIndex` to the equipment slot named by its ItemDef::slot.
    /// An item already there goes back to the bag (fails, changing nothing, if there is no room).
    Status equip(usize bagIndex);
    /// Returns the item of `slotName` to the bag; fails (nothing changes) if the bag is full.
    Status unequip(std::string_view slotName);
    /// Item id in `slotName`, or empty.
    const std::string& equipped(std::string_view slotName) const;
    /// Occupied equipment slots: slot name -> item id.
    const std::map<std::string, std::string, std::less<>>& equipment() const { return m_equipment; }

    // --- Change tracking / persistence -------------------------------------------------------

    /// Incremented on every change; UIs redraw when it differs from the value they drew.
    u64 version() const { return m_version; }
    /// Called after every change.
    void setOnChanged(ChangeCallback cb) { m_onChanged = std::move(cb); }

    /// {"format": "agr.inventory", "version": 1, "slotCount": 8, "maxWeight": 20,
    ///  "equipmentSlots": ["weapon", "head"],
    ///  "slots": [{"slot": 0, "id": "potion", "count": 3}, ...],     // non-empty slots only
    ///  "equipment": {"weapon": "sword"}}
    nlohmann::ordered_json toJson() const;
    /// Restores exactly the state saved by toJson() (configuration included). Atomic: on error
    /// the inventory is unchanged. Unknown item ids are kept (see the class comment).
    Status fromJson(const nlohmann::ordered_json& j);
    Status parse(std::string_view text);

private:
    const ItemDatabase* m_db = nullptr;
    u32 m_slotCount = 0;
    f64 m_maxWeight = 0.0;
    std::vector<std::string> m_equipmentSlots;
    std::vector<ItemStack> m_slots;
    std::map<std::string, std::string, std::less<>> m_equipment;
    u64 m_version = 0;
    ChangeCallback m_onChanged;

    void touch();
    void trim();
    u32 stackLimit(const ItemStack& s) const;
    f64 itemWeight(std::string_view id) const;
    bool validIndex(usize i) const { return i < m_slots.size(); }
    /// Adds without touch(); returns the number added. `fromEquipment` ignores the weight limit
    /// (the item is already carried) and accepts unknown ids (into an empty slot only).
    u32 addRaw(std::string_view id, u32 count, bool fromEquipment = false);
    /// Index of the first empty slot (appending one in unlimited mode), or -1 if the bag is full.
    i64 takeEmptySlot();
};

} // namespace agr
