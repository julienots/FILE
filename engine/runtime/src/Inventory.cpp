#include "agr/runtime/Inventory.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <nlohmann/json.hpp>
#include <set>

namespace agr {

using json = nlohmann::ordered_json;

namespace {

constexpr f64 kWeightEpsilon = 1e-9;

Error itemError(usize index, const std::string& id, const std::string& message) {
    if (id.empty()) return makeError(Error::Code::InvalidArgument, std::format("items[{}]: {}", index, message));
    return makeError(Error::Code::InvalidArgument, std::format("items[{}] (\"{}\"): {}", index, id, message));
}

/// Reads an optional string field; false if present with another type.
bool readString(const json& j, const char* key, std::string& out) {
    if (!j.contains(key)) return true;
    if (!j[key].is_string()) return false;
    out = j[key].get<std::string>();
    return true;
}

bool isWholeNumber(const json& v) {
    if (v.is_number_integer()) return true;
    if (!v.is_number_float()) return false;
    const f64 d = v.get<f64>();
    return std::isfinite(d) && d == std::floor(d);
}

Status validateDef(const ItemDef& d) {
    if (d.id.empty()) return makeError(Error::Code::InvalidArgument, "id must be a non-empty string");
    if (d.maxStack < 1) return makeError(Error::Code::InvalidArgument, "maxStack must be an integer >= 1");
    if (!std::isfinite(d.weight) || d.weight < 0.0) return makeError(Error::Code::InvalidArgument, "weight must be a number >= 0");
    if (d.value < 0) return makeError(Error::Code::InvalidArgument, "value must be an integer >= 0");
    return {};
}

} // namespace

// ---------------------------------------------------------------------------------------------
// ItemDef / ItemDatabase
// ---------------------------------------------------------------------------------------------

bool ItemDef::hasTag(std::string_view tag) const {
    return std::find(tags.begin(), tags.end(), tag) != tags.end();
}

Status ItemDatabase::add(ItemDef def) {
    if (auto st = validateDef(def); !st) return st;
    if (m_index.contains(def.id)) {
        return makeError(Error::Code::AlreadyExists, std::format("duplicate item id \"{}\"", def.id));
    }
    if (def.name.empty()) def.name = def.id;
    m_index.emplace(def.id, m_items.size());
    m_items.push_back(std::move(def));
    return {};
}

const ItemDef* ItemDatabase::find(std::string_view id) const {
    auto it = m_index.find(id);
    return it == m_index.end() ? nullptr : &m_items[it->second];
}

Result<ItemDatabase> ItemDatabase::fromJson(const json& j) {
    if (!j.is_object()) return makeError(Error::Code::ParseError, "item database: root must be an object");
    if (!j.contains("format") || j["format"] != "agr.items") {
        return makeError(Error::Code::Unsupported, "item database: format must be \"agr.items\"");
    }
    if (!j.contains("items") || !j["items"].is_array()) {
        return makeError(Error::Code::ParseError, "item database: \"items\" must be an array");
    }
    ItemDatabase db;
    usize index = 0;
    for (const json& it : j["items"]) {
        if (!it.is_object()) return itemError(index, {}, "must be an object");
        ItemDef d;
        if (!it.contains("id") || !it["id"].is_string() || it["id"].get<std::string>().empty()) {
            return itemError(index, {}, "\"id\" must be a non-empty string");
        }
        d.id = it["id"].get<std::string>();
        if (!readString(it, "name", d.name)) return itemError(index, d.id, "\"name\" must be a string");
        if (!readString(it, "description", d.description)) return itemError(index, d.id, "\"description\" must be a string");
        if (!readString(it, "type", d.type)) return itemError(index, d.id, "\"type\" must be a string");
        if (!readString(it, "slot", d.slot)) return itemError(index, d.id, "\"slot\" must be a string");
        if (!readString(it, "icon", d.icon)) return itemError(index, d.id, "\"icon\" must be a string");
        if (it.contains("maxStack")) {
            const json& v = it["maxStack"];
            if (!isWholeNumber(v) || v.get<f64>() < 1.0 || v.get<f64>() > 4294967295.0) {
                return itemError(index, d.id, "\"maxStack\" must be an integer >= 1");
            }
            d.maxStack = static_cast<u32>(v.get<f64>());
        }
        if (it.contains("weight")) {
            const json& v = it["weight"];
            if (!v.is_number() || !std::isfinite(v.get<f64>()) || v.get<f64>() < 0.0) {
                return itemError(index, d.id, "\"weight\" must be a number >= 0");
            }
            d.weight = v.get<f64>();
        }
        if (it.contains("value")) {
            const json& v = it["value"];
            if (!isWholeNumber(v) || v.get<f64>() < 0.0 || v.get<f64>() > 9.0e15) {
                return itemError(index, d.id, "\"value\" must be an integer >= 0");
            }
            d.value = static_cast<i64>(v.get<f64>());
        }
        if (it.contains("tags")) {
            if (!it["tags"].is_array()) return itemError(index, d.id, "\"tags\" must be an array of strings");
            for (const json& t : it["tags"]) {
                if (!t.is_string()) return itemError(index, d.id, "\"tags\" must be an array of strings");
                d.tags.push_back(t.get<std::string>());
            }
        }
        if (db.m_index.contains(d.id)) return itemError(index, d.id, "duplicate id");
        if (auto st = db.add(std::move(d)); !st) return itemError(index, it["id"].get<std::string>(), st.error().message);
        ++index;
    }
    return db;
}

Result<ItemDatabase> ItemDatabase::parse(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return makeError(Error::Code::ParseError, "item database: invalid JSON");
    return fromJson(j);
}

json ItemDatabase::toJson() const {
    json items = json::array();
    for (const ItemDef& d : m_items) {
        json o = {{"id", d.id}, {"name", d.name}};
        if (!d.description.empty()) o["description"] = d.description;
        if (!d.type.empty()) o["type"] = d.type;
        o["maxStack"] = d.maxStack;
        o["weight"] = d.weight;
        o["slot"] = d.slot;
        o["tags"] = d.tags;
        o["value"] = d.value;
        if (!d.icon.empty()) o["icon"] = d.icon;
        items.push_back(std::move(o));
    }
    return json{{"format", "agr.items"}, {"version", 1}, {"items", std::move(items)}};
}

// ---------------------------------------------------------------------------------------------
// Inventory
// ---------------------------------------------------------------------------------------------

static const ItemStack kEmptyStack{};
static const std::string kEmptyString{};

Inventory::Inventory(const ItemDatabase* db, u32 slotCount, f64 maxWeight)
    : m_db(db), m_slotCount(slotCount), m_maxWeight(maxWeight > 0.0 && std::isfinite(maxWeight) ? maxWeight : 0.0) {
    m_slots.resize(slotCount);
}

void Inventory::touch() {
    trim();
    ++m_version;
    if (m_onChanged) m_onChanged();
}

void Inventory::trim() {
    if (m_slotCount != 0) return;
    while (!m_slots.empty() && m_slots.back().empty()) m_slots.pop_back();
}

Status Inventory::setSlotCount(u32 slotCount) {
    if (slotCount != 0 && slotCount < m_slots.size()) {
        for (usize i = slotCount; i < m_slots.size(); ++i) {
            if (!m_slots[i].empty()) {
                return makeError(Error::Code::InvalidArgument,
                                 std::format("cannot shrink the inventory to {} slots: slot {} is not empty", slotCount, i));
            }
        }
    }
    m_slotCount = slotCount;
    if (slotCount != 0) m_slots.resize(slotCount);
    touch();
    return {};
}

void Inventory::setMaxWeight(f64 maxWeight) {
    m_maxWeight = maxWeight > 0.0 && std::isfinite(maxWeight) ? maxWeight : 0.0;
    touch();
}

void Inventory::setEquipmentSlots(std::vector<std::string> names) {
    m_equipmentSlots = std::move(names);
    touch();
}

const ItemStack& Inventory::slot(usize index) const { return validIndex(index) ? m_slots[index] : kEmptyStack; }

u32 Inventory::count(std::string_view id, bool includeEquipped) const {
    u64 n = 0;
    for (const ItemStack& s : m_slots) {
        if (!s.empty() && s.id == id) n += s.count;
    }
    if (includeEquipped) {
        for (const auto& [slotName, item] : m_equipment) {
            if (item == id) ++n;
        }
    }
    return static_cast<u32>(std::min<u64>(n, UINT32_MAX));
}

bool Inventory::emptySlotAvailable() const {
    if (m_slotCount == 0) return true;
    return std::any_of(m_slots.begin(), m_slots.end(), [](const ItemStack& s) { return s.empty(); });
}

f64 Inventory::itemWeight(std::string_view id) const {
    const ItemDef* d = m_db ? m_db->find(id) : nullptr;
    return d ? d->weight : 0.0;
}

u32 Inventory::stackLimit(const ItemStack& s) const {
    const ItemDef* d = m_db ? m_db->find(s.id) : nullptr;
    return d ? d->maxStack : s.count;  // unknown items never merge
}

f64 Inventory::totalWeight() const {
    f64 w = 0.0;
    for (const ItemStack& s : m_slots) {
        if (!s.empty()) w += itemWeight(s.id) * static_cast<f64>(s.count);
    }
    for (const auto& [slotName, item] : m_equipment) w += itemWeight(item);
    return w;
}

u32 Inventory::capacityFor(std::string_view id) const {
    const ItemDef* d = m_db ? m_db->find(id) : nullptr;
    if (!d) return 0;
    u64 room = 0;
    if (m_slotCount == 0) {
        room = UINT32_MAX;
    } else {
        for (const ItemStack& s : m_slots) {
            if (s.empty()) room += d->maxStack;
            else if (s.id == id && s.count < d->maxStack) room += d->maxStack - s.count;
        }
    }
    if (m_maxWeight > 0.0 && d->weight > 0.0) {
        const f64 available = m_maxWeight - totalWeight();
        const f64 byWeight = available <= 0.0 ? 0.0 : std::floor((available + kWeightEpsilon) / d->weight);
        room = std::min<u64>(room, byWeight >= 4294967295.0 ? UINT32_MAX : static_cast<u64>(byWeight));
    }
    return static_cast<u32>(std::min<u64>(room, UINT32_MAX));
}

std::vector<std::string> Inventory::unknownItems() const {
    std::set<std::string> ids;
    for (const ItemStack& s : m_slots) {
        if (!s.empty() && (!m_db || !m_db->contains(s.id))) ids.insert(s.id);
    }
    for (const auto& [slotName, item] : m_equipment) {
        if (!m_db || !m_db->contains(item)) ids.insert(item);
    }
    return {ids.begin(), ids.end()};
}

i64 Inventory::takeEmptySlot() {
    for (usize i = 0; i < m_slots.size(); ++i) {
        if (m_slots[i].empty()) return static_cast<i64>(i);
    }
    if (m_slotCount == 0) {
        m_slots.emplace_back();
        return static_cast<i64>(m_slots.size() - 1);
    }
    return -1;
}

u32 Inventory::addRaw(std::string_view id, u32 count, bool fromEquipment) {
    if (count == 0) return 0;
    const ItemDef* d = m_db ? m_db->find(id) : nullptr;
    if (!d) {
        if (!fromEquipment) return 0;
        const i64 slotIndex = takeEmptySlot();
        if (slotIndex < 0) return 0;
        m_slots[static_cast<usize>(slotIndex)] = ItemStack{std::string(id), 1};
        return 1;
    }
    u32 n = count;
    if (!fromEquipment) {
        n = std::min(count, capacityFor(id));
    } else {
        // Room only (no weight check): the item was already carried.
        const f64 savedLimit = m_maxWeight;
        m_maxWeight = 0.0;
        n = std::min(count, capacityFor(id));
        m_maxWeight = savedLimit;
    }
    u32 remaining = n;
    for (ItemStack& s : m_slots) {
        if (remaining == 0) break;
        if (!s.empty() && s.id == id && s.count < d->maxStack) {
            const u32 put = std::min(remaining, d->maxStack - s.count);
            s.count += put;
            remaining -= put;
        }
    }
    while (remaining > 0) {
        const i64 slotIndex = takeEmptySlot();
        if (slotIndex < 0) break;  // cannot happen: capacityFor() counted the room
        const u32 put = std::min(remaining, d->maxStack);
        m_slots[static_cast<usize>(slotIndex)] = ItemStack{std::string(id), put};
        remaining -= put;
    }
    return n - remaining;
}

u32 Inventory::add(std::string_view id, u32 count) {
    const u32 added = addRaw(id, count);
    if (added > 0) touch();
    return added;
}

u32 Inventory::remove(std::string_view id, u32 count) {
    u32 removed = 0;
    for (usize i = m_slots.size(); i-- > 0 && removed < count;) {
        ItemStack& s = m_slots[i];
        if (s.empty() || s.id != id) continue;
        const u32 take = std::min(count - removed, s.count);
        s.count -= take;
        removed += take;
        if (s.count == 0) s.id.clear();
    }
    if (removed > 0) touch();
    return removed;
}

u32 Inventory::removeAt(usize index, u32 count) {
    if (!validIndex(index) || m_slots[index].empty() || count == 0) return 0;
    ItemStack& s = m_slots[index];
    const u32 take = std::min(count, s.count);
    s.count -= take;
    if (s.count == 0) s.id.clear();
    touch();
    return take;
}

Status Inventory::move(usize from, usize to) {
    if (!validIndex(from)) return makeError(Error::Code::InvalidArgument, std::format("move: no slot {}", from));
    if (m_slotCount == 0 && to == m_slots.size()) m_slots.emplace_back();  // unlimited: may append
    if (!validIndex(to)) return makeError(Error::Code::InvalidArgument, std::format("move: no slot {}", to));
    if (from == to || m_slots[from].empty()) return {};
    ItemStack& src = m_slots[from];
    ItemStack& dst = m_slots[to];
    if (dst.empty()) {
        std::swap(src, dst);
    } else if (dst.id == src.id) {
        const u32 limit = stackLimit(dst);
        const u32 put = dst.count < limit ? std::min(src.count, limit - dst.count) : 0;
        if (put == 0) {
            std::swap(src, dst);  // both full (or unknown): swapping is the least surprising
        } else {
            dst.count += put;
            src.count -= put;
            if (src.count == 0) src.id.clear();
        }
    } else {
        std::swap(src, dst);
    }
    touch();
    return {};
}

Status Inventory::swap(usize a, usize b) {
    if (!validIndex(a) || !validIndex(b)) return makeError(Error::Code::InvalidArgument, "swap: slot index out of range");
    if (a == b) return {};
    std::swap(m_slots[a], m_slots[b]);
    touch();
    return {};
}

Result<usize> Inventory::split(usize index, u32 amount) {
    if (!validIndex(index) || m_slots[index].empty()) {
        return makeError(Error::Code::InvalidArgument, std::format("split: slot {} is empty", index));
    }
    if (amount == 0 || amount >= m_slots[index].count) {
        return makeError(Error::Code::InvalidArgument,
                         std::format("split: amount must be between 1 and {}", m_slots[index].count - 1));
    }
    const i64 target = takeEmptySlot();
    if (target < 0) return makeError(Error::Code::InvalidArgument, "split: no empty slot");
    ItemStack& src = m_slots[index];
    src.count -= amount;
    m_slots[static_cast<usize>(target)] = ItemStack{src.id, amount};
    touch();
    return static_cast<usize>(target);
}

void Inventory::sort(InventorySort order) {
    // Merge known items into full stacks; keep unknown stacks as they are.
    std::vector<std::string> idOrder;
    std::map<std::string, u64, std::less<>> totals;
    std::vector<ItemStack> unknown;
    for (const ItemStack& s : m_slots) {
        if (s.empty()) continue;
        if (!m_db || !m_db->contains(s.id)) {
            unknown.push_back(s);
            continue;
        }
        auto [it, inserted] = totals.emplace(s.id, 0);
        if (inserted) idOrder.push_back(s.id);
        it->second += s.count;
    }
    std::vector<ItemStack> stacks;
    for (const std::string& id : idOrder) {
        const u32 maxStack = m_db->find(id)->maxStack;
        u64 left = totals[id];
        while (left > 0) {
            const u32 n = static_cast<u32>(std::min<u64>(left, maxStack));
            stacks.push_back(ItemStack{id, n});
            left -= n;
        }
    }
    auto key = [&](const ItemStack& s) -> const ItemDef& { return *m_db->find(s.id); };
    std::stable_sort(stacks.begin(), stacks.end(), [&](const ItemStack& a, const ItemStack& b) {
        const ItemDef& da = key(a);
        const ItemDef& db = key(b);
        switch (order) {
            case InventorySort::Type:
                if (da.type != db.type) return da.type < db.type;
                break;
            case InventorySort::Value: {
                const i64 va = da.value * static_cast<i64>(a.count), vb = db.value * static_cast<i64>(b.count);
                if (va != vb) return va > vb;
                break;
            }
            case InventorySort::Name: break;
        }
        if (da.name != db.name) return da.name < db.name;
        if (da.id != db.id) return da.id < db.id;
        return a.count > b.count;
    });
    stacks.insert(stacks.end(), unknown.begin(), unknown.end());
    if (m_slotCount != 0) stacks.resize(m_slotCount);  // merging never increases the stack count
    m_slots = std::move(stacks);
    touch();
}

void Inventory::clear() {
    for (ItemStack& s : m_slots) s = ItemStack{};
    m_equipment.clear();
    touch();
}

Status Inventory::equip(usize bagIndex) {
    if (!validIndex(bagIndex) || m_slots[bagIndex].empty()) {
        return makeError(Error::Code::InvalidArgument, std::format("equip: slot {} is empty", bagIndex));
    }
    const std::string id = m_slots[bagIndex].id;
    const ItemDef* d = m_db ? m_db->find(id) : nullptr;
    if (!d) return makeError(Error::Code::NotFound, std::format("equip: unknown item \"{}\"", id));
    if (!d->equippable()) return makeError(Error::Code::InvalidArgument, std::format("equip: \"{}\" is not equippable", id));
    if (!m_equipmentSlots.empty() &&
        std::find(m_equipmentSlots.begin(), m_equipmentSlots.end(), d->slot) == m_equipmentSlots.end()) {
        return makeError(Error::Code::InvalidArgument, std::format("equip: no equipment slot \"{}\"", d->slot));
    }
    const auto savedSlots = m_slots;
    const auto savedEquipment = m_equipment;
    ItemStack& s = m_slots[bagIndex];
    s.count -= 1;
    if (s.count == 0) s.id.clear();
    auto it = m_equipment.find(d->slot);
    if (it != m_equipment.end()) {
        const std::string previous = it->second;
        it->second = id;
        if (addRaw(previous, 1, true) != 1) {
            m_slots = savedSlots;
            m_equipment = savedEquipment;
            return makeError(Error::Code::InvalidArgument,
                             std::format("equip: no room in the bag for the currently equipped \"{}\"", previous));
        }
    } else {
        m_equipment.emplace(d->slot, id);
    }
    touch();
    return {};
}

Status Inventory::unequip(std::string_view slotName) {
    auto it = m_equipment.find(slotName);
    if (it == m_equipment.end()) return makeError(Error::Code::NotFound, std::format("unequip: slot \"{}\" is empty", slotName));
    if (addRaw(it->second, 1, true) != 1) {
        return makeError(Error::Code::InvalidArgument, std::format("unequip: no room in the bag for \"{}\"", it->second));
    }
    m_equipment.erase(it);
    touch();
    return {};
}

const std::string& Inventory::equipped(std::string_view slotName) const {
    auto it = m_equipment.find(slotName);
    return it == m_equipment.end() ? kEmptyString : it->second;
}

json Inventory::toJson() const {
    json slots = json::array();
    for (usize i = 0; i < m_slots.size(); ++i) {
        if (!m_slots[i].empty()) slots.push_back(json{{"slot", i}, {"id", m_slots[i].id}, {"count", m_slots[i].count}});
    }
    json equipment = json::object();
    for (const auto& [slotName, item] : m_equipment) equipment[slotName] = item;
    return json{{"format", "agr.inventory"},
                {"version", 1},
                {"slotCount", m_slotCount},
                {"maxWeight", m_maxWeight},
                {"equipmentSlots", m_equipmentSlots},
                {"slots", std::move(slots)},
                {"equipment", std::move(equipment)}};
}

Status Inventory::fromJson(const json& j) {
    auto fail = [](const std::string& msg) { return makeError(Error::Code::ParseError, "inventory: " + msg); };
    if (!j.is_object()) return fail("root must be an object");
    if (!j.contains("format") || j["format"] != "agr.inventory") {
        return makeError(Error::Code::Unsupported, "inventory: format must be \"agr.inventory\"");
    }
    u32 slotCount = 0;
    f64 maxWeight = 0.0;
    std::vector<std::string> equipmentSlots;
    if (j.contains("slotCount")) {
        if (!isWholeNumber(j["slotCount"]) || j["slotCount"].get<f64>() < 0.0 || j["slotCount"].get<f64>() > 1.0e6) {
            return fail("\"slotCount\" must be an integer between 0 and 1000000");
        }
        slotCount = static_cast<u32>(j["slotCount"].get<f64>());
    }
    if (j.contains("maxWeight")) {
        if (!j["maxWeight"].is_number() || !std::isfinite(j["maxWeight"].get<f64>()) || j["maxWeight"].get<f64>() < 0.0) {
            return fail("\"maxWeight\" must be a number >= 0");
        }
        maxWeight = j["maxWeight"].get<f64>();
    }
    if (j.contains("equipmentSlots")) {
        if (!j["equipmentSlots"].is_array()) return fail("\"equipmentSlots\" must be an array of strings");
        for (const json& n : j["equipmentSlots"]) {
            if (!n.is_string()) return fail("\"equipmentSlots\" must be an array of strings");
            equipmentSlots.push_back(n.get<std::string>());
        }
    }
    std::vector<ItemStack> slots(slotCount);
    if (j.contains("slots")) {
        if (!j["slots"].is_array()) return fail("\"slots\" must be an array");
        usize k = 0;
        for (const json& s : j["slots"]) {
            if (!s.is_object() || !s.contains("slot") || !isWholeNumber(s["slot"]) || s["slot"].get<f64>() < 0.0 ||
                !s.contains("id") || !s["id"].is_string() || s["id"].get<std::string>().empty() || !s.contains("count") ||
                !isWholeNumber(s["count"]) || s["count"].get<f64>() < 1.0 || s["count"].get<f64>() > 4294967295.0) {
                return fail(std::format("slots[{}] must be {{\"slot\": index, \"id\": string, \"count\": integer >= 1}}", k));
            }
            const f64 index = s["slot"].get<f64>();
            if (slotCount != 0 ? index >= static_cast<f64>(slotCount) : index > 1.0e6) {
                return fail(std::format("slots[{}]: slot {} is out of range", k, index));
            }
            const usize i = static_cast<usize>(index);
            if (slotCount == 0 && i >= slots.size()) slots.resize(i + 1);
            if (!slots[i].empty()) return fail(std::format("slots[{}]: slot {} is used twice", k, i));
            slots[i] = ItemStack{s["id"].get<std::string>(), static_cast<u32>(s["count"].get<f64>())};
            ++k;
        }
    }
    std::map<std::string, std::string, std::less<>> equipment;
    if (j.contains("equipment")) {
        if (!j["equipment"].is_object()) return fail("\"equipment\" must be an object");
        for (const auto& [slotName, item] : j["equipment"].items()) {
            if (!item.is_string() || item.get<std::string>().empty()) {
                return fail(std::format("equipment \"{}\" must be a non-empty item id", slotName));
            }
            equipment[slotName] = item.get<std::string>();
        }
    }
    m_slotCount = slotCount;
    m_maxWeight = maxWeight;
    m_equipmentSlots = std::move(equipmentSlots);
    m_slots = std::move(slots);
    m_equipment = std::move(equipment);
    touch();
    return {};
}

Status Inventory::parse(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return makeError(Error::Code::ParseError, "inventory: invalid JSON");
    return fromJson(j);
}

} // namespace agr
