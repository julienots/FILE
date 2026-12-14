#include <doctest/doctest.h>

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "agr/runtime/Dialogue.hpp"
#include "agr/runtime/GameVariables.hpp"
#include "agr/runtime/Inventory.hpp"
#include "agr/runtime/Quest.hpp"

using namespace agr;

namespace {

bool evalBool(GameVariables& vars, std::string_view expr) {
    auto r = vars.check(expr);
    REQUIRE_MESSAGE(r.ok(), (r.ok() ? std::string() : r.error().message));
    return r.value();
}

const char* kItems = R"({"format": "agr.items", "version": 1, "items": [
    {"id": "potion", "name": "Potion", "type": "consumable", "maxStack": 10, "weight": 0.5, "tags": ["consumable"], "value": 5},
    {"id": "arrow", "name": "Arrow", "type": "ammo", "maxStack": 99, "weight": 0.1, "value": 1},
    {"id": "sword", "name": "Sword", "type": "weapon", "maxStack": 1, "weight": 3, "slot": "weapon", "value": 50},
    {"id": "axe", "name": "Axe", "type": "weapon", "maxStack": 1, "weight": 4, "slot": "weapon", "value": 40},
    {"id": "helmet", "name": "Helmet", "type": "armor", "maxStack": 1, "weight": 2, "slot": "head", "value": 30},
    {"id": "key_red", "name": "Red key", "type": "key", "icon": "assets://icons/key.png"}]})";

ItemDatabase makeItems() {
    auto db = ItemDatabase::parse(kItems);
    REQUIRE_MESSAGE(db.ok(), (db.ok() ? std::string() : db.error().message));
    return std::move(db).value();
}

} // namespace

TEST_SUITE("gameplay data") {

// =============================================================================================
// GameVariables & expressions
// =============================================================================================

TEST_CASE("variables: typed store, unknown reads, version and listeners") {
    GameVariables v;
    CHECK(v.get("missing").isNull());
    CHECK(v.getNumber("missing") == 0.0);
    CHECK(v.getString("missing").empty());
    CHECK_FALSE(v.getBool("missing"));

    int calls = 0;
    std::string lastName;
    const u32 id = v.addListener([&](const std::string& name, const GameValue&) {
        ++calls;
        lastName = name;
    });
    v.setNumber("gold", 10);
    v.setBool("met_king", true);
    v.setString("quest.dragon", "active");
    CHECK(calls == 3);
    CHECK(v.version() == 3);
    v.setNumber("gold", 10);  // unchanged: no notification
    CHECK(calls == 3);
    CHECK(v.version() == 3);
    CHECK(v.erase("gold"));
    CHECK(lastName == "gold");
    CHECK_FALSE(v.erase("gold"));
    v.removeListener(id);
    v.setNumber("x", 1);
    CHECK(calls == 4);
    CHECK(GameValue(3.0).asString() == "3");
    CHECK(GameValue(2.5).asString() == "2.5");
    CHECK(GameValue("12").asNumber() == 12.0);
    CHECK(GameValue("abc").asNumber() == 0.0);
}

TEST_CASE("expressions: comparisons, logic, strings, dotted names") {
    GameVariables v;
    v.setNumber("gold", 12);
    v.setBool("met_king", false);
    v.setString("quest.dragon", "active");
    CHECK(evalBool(v, "gold >= 10 and not met_king"));
    CHECK_FALSE(evalBool(v, "gold < 10 or met_king"));
    CHECK(evalBool(v, "quest.dragon == \"active\""));
    CHECK(evalBool(v, "quest.dragon != 'done'"));
    CHECK(evalBool(v, "gold == 12 && !met_king"));
    CHECK(evalBool(v, "gold + 3 * 2 == 18"));
    CHECK(evalBool(v, "(gold + 3) * 2 == 30"));
    CHECK(evalBool(v, "-gold < 0"));
    CHECK(evalBool(v, "gold / 0 == 0"));  // safe division
    CHECK(evalBool(v, "\"b\" > \"a\""));
    CHECK(evalBool(v, "\"Hi \" + gold == \"Hi 12\""));
    CHECK(evalBool(v, ""));                // empty condition = true
    CHECK(evalBool(v, "true"));
    CHECK_FALSE(evalBool(v, "false"));
    CHECK_FALSE(evalBool(v, "gold == \"12\""));  // number vs string: never equal
    CHECK_FALSE(evalBool(v, "gold < \"z\""));
}

TEST_CASE("expressions: unknown variables read as false / 0 / empty string") {
    GameVariables v;
    CHECK_FALSE(evalBool(v, "unknown"));
    CHECK(evalBool(v, "not unknown"));
    CHECK(evalBool(v, "unknown == 0"));
    CHECK(evalBool(v, "unknown == \"\""));
    CHECK(evalBool(v, "unknown == false"));
    CHECK(evalBool(v, "unknown < 1"));
    CHECK(evalBool(v, "quest.none != \"active\""));
}

TEST_CASE("expressions: precedence of or / and / not") {
    GameVariables v;
    // a or (b and (not c))
    v.setBool("a", true);
    v.setBool("b", false);
    v.setBool("c", true);
    CHECK(evalBool(v, "a or b and not c"));
    v.setBool("a", false);
    CHECK_FALSE(evalBool(v, "a or b and not c"));
    v.setBool("b", true);
    v.setBool("c", false);
    CHECK(evalBool(v, "a or b and not c"));
    // not binds looser than comparisons: not (x == 1)
    v.setNumber("x", 2);
    CHECK(evalBool(v, "not x == 1"));
    // and binds tighter than or on both sides
    CHECK(evalBool(v, "false and false or true"));
    CHECK_FALSE(evalBool(v, "false and (false or true)"));
}

TEST_CASE("expressions: parse errors report the column") {
    auto r = Expression::parse("gold >= ");
    REQUIRE_FALSE(r.ok());
    CHECK(r.error().code == Error::Code::ParseError);
    CHECK(r.error().message.find("column 9") != std::string::npos);

    auto paren = Expression::parse("(a and b");
    REQUIRE_FALSE(paren.ok());
    CHECK(paren.error().message.find("column 9") != std::string::npos);
    CHECK(paren.error().message.find("')'") != std::string::npos);

    auto bad = Expression::parse("gold $ 3");
    REQUIRE_FALSE(bad.ok());
    CHECK(bad.error().message.find("column 6") != std::string::npos);

    auto assign = Expression::parse("gold = 3");
    REQUIRE_FALSE(assign.ok());
    CHECK(assign.error().message.find("column 6") != std::string::npos);
    CHECK(assign.error().message.find("==") != std::string::npos);

    auto trailing = Expression::parse("a b");
    REQUIRE_FALSE(trailing.ok());
    CHECK(trailing.error().message.find("column 3") != std::string::npos);

    CHECK_FALSE(Expression::parse("\"open").ok());
    CHECK_FALSE(Expression::parse("a and").ok());
    // Deep nesting is rejected instead of overflowing the stack.
    CHECK_FALSE(Expression::parse(std::string(5000, '(') + "1" + std::string(5000, ')')).ok());
    CHECK_FALSE(Expression::parse(std::string(5000, '!') + "a").ok());
}

TEST_CASE("effects: assignments, compound operators, host functions") {
    GameVariables v;
    v.setNumber("gold", 25);
    REQUIRE(v.apply("gold -= 10; met_king = true; reputation += 2; title = \"Sir \" + name;").ok());
    CHECK(v.getNumber("gold") == 15);
    CHECK(v.getBool("met_king"));
    CHECK(v.getNumber("reputation") == 2);  // unknown starts at 0
    CHECK(v.getString("title") == "Sir ");
    REQUIRE(v.apply("gold *= 2; gold /= 3").ok());
    CHECK(v.getNumber("gold") == 10);

    std::vector<std::string> given;
    v.setFunction("give", [&](std::span<const GameValue> args) {
        given.push_back(args.empty() ? std::string() : args[0].asString());
        return GameValue(true);
    });
    v.setFunction("has", [](std::span<const GameValue> args) { return GameValue(!args.empty() && args[0].asString() == "key_red"); });
    REQUIRE(v.apply("give(\"potion\", 2); gold += 1").ok());
    CHECK(given == std::vector<std::string>{"potion"});
    CHECK(v.getNumber("gold") == 11);
    CHECK(evalBool(v, "has(\"key_red\") and not has(\"key_blue\")"));
    CHECK_FALSE(evalBool(v, "unknown_fn(1)"));

    auto err = Effects::parse("gold -= ; x = 1");
    REQUIRE_FALSE(err.ok());
    CHECK(err.error().message.find("column 9") != std::string::npos);
    auto noOp = Effects::parse("gold 5");
    REQUIRE_FALSE(noOp.ok());
    CHECK(noOp.error().message.find("column 6") != std::string::npos);
    CHECK_FALSE(Effects::parse("x = 1 y = 2").ok());
    CHECK_FALSE(Effects::parse("5 = x").ok());
    CHECK(Effects::parse("  ").value().empty());
}

TEST_CASE("variables: JSON round-trip") {
    GameVariables a;
    a.setNumber("gold", 42);
    a.setNumber("ratio", 0.25);
    a.setBool("met_king", true);
    a.setString("quest.dragon", "active");
    const std::string text = a.toJson().dump();
    GameVariables b;
    b.setNumber("stale", 1);
    REQUIRE(b.parse(text).ok());
    CHECK(b.values() == a.values());
    CHECK_FALSE(b.has("stale"));
    CHECK(b.toJson() == a.toJson());
    CHECK_FALSE(b.parse("{\"format\": \"agr.vars\", \"values\": {\"x\": [1]}}").ok());
    CHECK_FALSE(b.parse("not json").ok());
    CHECK(b.values() == a.values());  // failed loads change nothing
}

// =============================================================================================
// Inventory
// =============================================================================================

TEST_CASE("item database: load and validation errors") {
    const ItemDatabase db = makeItems();
    CHECK(db.size() == 6);
    REQUIRE(db.find("potion"));
    CHECK(db.find("potion")->maxStack == 10);
    CHECK(db.find("potion")->hasTag("consumable"));
    CHECK(db.find("key_red")->maxStack == 1);
    CHECK(db.find("key_red")->icon == "assets://icons/key.png");
    CHECK(db.find("nope") == nullptr);

    auto round = ItemDatabase::fromJson(db.toJson());
    REQUIRE(round.ok());
    CHECK(round.value().toJson() == db.toJson());

    auto dup = ItemDatabase::parse(R"({"format":"agr.items","items":[{"id":"a"},{"id":"a"}]})");
    REQUIRE_FALSE(dup.ok());
    CHECK(dup.error().message.find("items[1]") != std::string::npos);
    CHECK(dup.error().message.find("duplicate") != std::string::npos);
    auto stack = ItemDatabase::parse(R"({"format":"agr.items","items":[{"id":"a","maxStack":0}]})");
    REQUIRE_FALSE(stack.ok());
    CHECK(stack.error().message.find("maxStack") != std::string::npos);
    CHECK_FALSE(ItemDatabase::parse(R"({"format":"agr.items","items":[{"id":"a","maxStack":2.5}]})").ok());
    CHECK_FALSE(ItemDatabase::parse(R"({"format":"agr.items","items":[{"id":"a","weight":-1}]})").ok());
    CHECK_FALSE(ItemDatabase::parse(R"({"format":"agr.items","items":[{"id":"a","weight":"heavy"}]})").ok());
    CHECK_FALSE(ItemDatabase::parse(R"({"format":"agr.items","items":[{"id":"a","tags":[1]}]})").ok());
    CHECK_FALSE(ItemDatabase::parse(R"({"format":"agr.items","items":[{"name":"no id"}]})").ok());
    CHECK_FALSE(ItemDatabase::parse(R"({"format":"other","items":[]})").ok());
    CHECK_FALSE(ItemDatabase::parse("{").ok());
}

TEST_CASE("inventory: stacking fills existing stacks, then new slots, partial when full") {
    const ItemDatabase db = makeItems();
    Inventory inv(&db, 3);
    CHECK(inv.add("potion", 7) == 7);
    CHECK(inv.add("potion", 5) == 5);  // 3 top up slot 0, 2 open slot 1
    CHECK(inv.slot(0) == ItemStack{"potion", 10});
    CHECK(inv.slot(1) == ItemStack{"potion", 2});
    CHECK(inv.add("sword") == 1);
    CHECK(inv.slot(2).id == "sword");
    CHECK(inv.capacityFor("potion") == 8);
    CHECK(inv.add("potion", 20) == 8);  // full: partial count
    CHECK(inv.count("potion") == 20);
    CHECK(inv.add("arrow", 1) == 0);
    CHECK(inv.add("unknown_item", 1) == 0);
    CHECK(inv.has("potion", 20));
    CHECK_FALSE(inv.has("potion", 21));

    // Remove takes from the last stacks first.
    CHECK(inv.remove("potion", 12) == 12);
    CHECK(inv.slot(0).count == 8);
    CHECK(inv.slot(1).empty());
    CHECK(inv.remove("potion", 100) == 8);
    CHECK(inv.count("potion") == 0);
}

TEST_CASE("inventory: weight limit") {
    const ItemDatabase db = makeItems();
    Inventory inv(&db, 0, 10.0);  // unlimited slots, 10 kg
    CHECK(inv.add("sword") == 1);   // 3
    CHECK(inv.add("axe") == 1);     // 7
    CHECK(inv.add("potion", 10) == 6);  // 6 * 0.5 = 3 -> exactly 10
    CHECK(inv.totalWeight() == doctest::Approx(10.0));
    CHECK(inv.add("arrow") == 0);
    CHECK(inv.add("key_red") == 1);  // weightless items always fit
    inv.setMaxWeight(0.0);
    CHECK(inv.add("arrow", 150) == 150);
    CHECK(inv.size() == 6);  // sword, axe, potion, key, arrow 99 + 51
}

TEST_CASE("inventory: move, swap, split, sort") {
    const ItemDatabase db = makeItems();
    Inventory inv(&db, 6);
    inv.add("potion", 4);
    inv.add("sword");
    inv.add("arrow", 30);
    // [potion 4, sword, arrow 30, -, -, -]
    auto split = inv.split(0, 3);
    REQUIRE(split.ok());
    CHECK(split.value() == 3);
    CHECK(inv.slot(0).count == 1);
    CHECK(inv.slot(3) == ItemStack{"potion", 3});
    CHECK_FALSE(inv.split(0, 1).ok());   // cannot split the whole stack
    CHECK_FALSE(inv.split(5, 1).ok());   // empty slot

    REQUIRE(inv.move(3, 0).ok());  // merge
    CHECK(inv.slot(0).count == 4);
    CHECK(inv.slot(3).empty());
    REQUIRE(inv.move(1, 5).ok());  // into empty slot
    CHECK(inv.slot(5).id == "sword");
    REQUIRE(inv.move(5, 0).ok());  // different item: swap
    CHECK(inv.slot(0).id == "sword");
    CHECK(inv.slot(5).id == "potion");
    REQUIRE(inv.swap(0, 2).ok());
    CHECK(inv.slot(0).id == "arrow");
    CHECK_FALSE(inv.swap(0, 99).ok());
    CHECK_FALSE(inv.move(99, 0).ok());

    inv.add("helmet");
    inv.sort(InventorySort::Name);
    CHECK(inv.slot(0).id == "arrow");
    CHECK(inv.slot(1).id == "helmet");
    CHECK(inv.slot(2).id == "potion");
    CHECK(inv.slot(3).id == "sword");
    CHECK(inv.slot(4).empty());
    inv.sort(InventorySort::Value);  // sword 50, arrow 30x1, helmet 30, potion 4x5
    CHECK(inv.slot(0).id == "sword");
    CHECK(inv.slot(1).id == "arrow");
    CHECK(inv.slot(2).id == "helmet");
    CHECK(inv.slot(3).id == "potion");
    inv.sort(InventorySort::Type);  // ammo, armor, consumable, weapon
    CHECK(inv.slot(0).id == "arrow");
    CHECK(inv.slot(3).id == "sword");
    CHECK(inv.size() == 6);

    // Sorting merges partial stacks.
    Inventory bag(&db, 4);
    bag.add("potion", 6);
    REQUIRE(bag.split(0, 3).ok());
    REQUIRE(bag.split(0, 1).ok());
    CHECK(bag.slot(2).count == 1);
    bag.sort();
    CHECK(bag.slot(0) == ItemStack{"potion", 6});
    CHECK(bag.slot(1).empty());
}

TEST_CASE("inventory: equip and unequip") {
    const ItemDatabase db = makeItems();
    Inventory inv(&db, 2);
    inv.add("sword");
    inv.add("potion");
    CHECK_FALSE(inv.equip(1).ok());  // potion is not equippable
    REQUIRE(inv.equip(0).ok());
    CHECK(inv.equipped("weapon") == "sword");
    CHECK(inv.slot(0).empty());
    CHECK(inv.count("sword") == 0);
    CHECK(inv.count("sword", true) == 1);
    const f64 weight = inv.totalWeight();
    CHECK(weight == doctest::Approx(3.5));  // equipped items still weigh

    // Swap: the axe replaces the sword, which goes back to the freed slot.
    inv.add("axe");
    REQUIRE(inv.slot(0).id == "axe");
    REQUIRE(inv.equip(0).ok());
    CHECK(inv.equipped("weapon") == "axe");
    CHECK(inv.slot(0).id == "sword");

    // Bag full: unequip fails and changes nothing.
    CHECK(inv.slot(1).id == "potion");
    const u64 v = inv.version();
    CHECK_FALSE(inv.unequip("weapon").ok());
    CHECK(inv.equipped("weapon") == "axe");
    CHECK(inv.version() == v);
    CHECK_FALSE(inv.unequip("head").ok());

    inv.remove("potion");
    REQUIRE(inv.unequip("weapon").ok());
    CHECK(inv.equipped("weapon").empty());
    CHECK(inv.count("axe") == 1);

    // Restricted equipment slots.
    Inventory restricted(&db, 4);
    restricted.setEquipmentSlots({"weapon"});
    restricted.add("helmet");
    CHECK_FALSE(restricted.equip(0).ok());
}

TEST_CASE("inventory: equip swap needs room for the old item") {
    ItemDatabase db;
    REQUIRE(db.add(ItemDef{"ring", "Ring", "", "jewel", 5, 0.0, "finger", {}, 10, ""}).ok());
    REQUIRE(db.add(ItemDef{"band", "Band", "", "jewel", 5, 0.0, "finger", {}, 10, ""}).ok());
    REQUIRE(db.add(ItemDef{"rock", "Rock", "", "junk", 1, 0.0, "", {}, 0, ""}).ok());
    Inventory inv(&db, 2);
    inv.add("ring");
    REQUIRE(inv.equip(0).ok());
    inv.add("band", 2);  // slot 0: band x2
    inv.add("rock");     // slot 1: rock -> bag full
    CHECK_FALSE(inv.equip(0).ok());  // the ring has nowhere to go
    CHECK(inv.equipped("finger") == "ring");
    CHECK(inv.slot(0) == ItemStack{"band", 2});
}

TEST_CASE("inventory: version counter and change callback") {
    const ItemDatabase db = makeItems();
    Inventory inv(&db, 4);
    int changes = 0;
    inv.setOnChanged([&] { ++changes; });
    const u64 v0 = inv.version();
    inv.add("potion", 2);
    CHECK(inv.version() == v0 + 1);
    inv.add("unknown", 1);  // nothing happened
    CHECK(inv.version() == v0 + 1);
    inv.remove("potion");
    REQUIRE(inv.split(0, 0).ok() == false);
    CHECK(changes == 2);
}

TEST_CASE("inventory: save / load restores the exact state, unknown items kept") {
    const ItemDatabase db = makeItems();
    Inventory a(&db, 5, 50.0);
    a.setEquipmentSlots({"weapon", "head"});
    a.add("potion", 13);
    a.add("arrow", 7);
    a.add("sword");
    a.add("helmet");
    REQUIRE(a.equip(3).ok());
    REQUIRE(a.equip(4).ok());
    REQUIRE(a.move(1, 4).ok());
    const auto saved = a.toJson();

    Inventory b(&db);
    REQUIRE(b.fromJson(saved).ok());
    CHECK(b.slotCount() == 5);
    CHECK(b.maxWeight() == 50.0);
    CHECK(b.slots() == a.slots());
    CHECK(b.equipment() == a.equipment());
    CHECK(b.equipmentSlots() == a.equipmentSlots());
    CHECK(b.toJson() == saved);

    // Items missing from the database survive a load / save cycle.
    auto withGhost = saved;
    withGhost["slots"].push_back({{"slot", 1}, {"id", "dlc_gem"}, {"count", 3}});
    withGhost["equipment"]["neck"] = "dlc_amulet";
    Inventory c(&db);
    REQUIRE(c.fromJson(withGhost).ok());
    CHECK(c.slot(1) == ItemStack{"dlc_gem", 3});
    CHECK(c.unknownItems() == std::vector<std::string>{"dlc_amulet", "dlc_gem"});
    CHECK(c.add("dlc_gem") == 0);
    c.sort();
    CHECK(c.count("dlc_gem") == 3);
    Inventory d(&db);
    REQUIRE(d.fromJson(c.toJson()).ok());
    CHECK(d.count("dlc_gem") == 3);
    CHECK(d.equipped("neck") == "dlc_amulet");

    // Invalid saves are rejected and leave the inventory untouched.
    auto bad = saved;
    bad["slots"].push_back({{"slot", 9}, {"id", "potion"}, {"count", 1}});
    const u64 v = b.version();
    CHECK_FALSE(b.fromJson(bad).ok());
    auto dupSlot = saved;
    dupSlot["slots"].push_back(saved["slots"][0]);
    CHECK_FALSE(b.fromJson(dupSlot).ok());
    CHECK_FALSE(b.parse("[]").ok());
    CHECK(b.version() == v);
    CHECK(b.toJson() == saved);
}

TEST_CASE("inventory: unlimited bag trims empty slots and refuses shrinking over items") {
    const ItemDatabase db = makeItems();
    Inventory inv(&db);
    CHECK(inv.add("arrow", 250) == 250);
    CHECK(inv.size() == 3);
    inv.remove("arrow", 250);
    CHECK(inv.size() == 0);
    inv.add("sword");
    inv.add("axe");
    CHECK_FALSE(inv.setSlotCount(1).ok());
    REQUIRE(inv.setSlotCount(4).ok());
    CHECK(inv.size() == 4);
}

// =============================================================================================
// Dialogue
// =============================================================================================

namespace {

const char* kDialogue = R"({"format": "agr.dialogue", "version": 1, "start": "greet", "nodes": [
    {"id": "greet", "type": "line", "speaker": "King", "text": "Welcome!", "next": "check"},
    {"id": "check", "type": "branch", "condition": "met_king", "next": "again", "else": "first"},
    {"id": "first", "type": "line", "speaker": "King", "textKey": "dlg.king.first", "next": "ask",
     "effects": "met_king = true"},
    {"id": "again", "type": "line", "speaker": "King", "text": "Back already?", "next": "ask",
     "effects": "visits += 1"},
    {"id": "ask", "type": "choice", "choices": [
        {"text": "Buy a sword", "condition": "gold >= 10", "effects": "gold -= 10", "next": "shop"},
        {"text": "Secret", "condition": "has_map", "next": "bye"},
        {"text": "Bye", "next": "bye"}]},
    {"id": "shop", "type": "event", "event": "open_shop", "argument": "blacksmith", "next": "bye"},
    {"id": "bye", "type": "end"}]})";

DialogueGraph makeDialogue() {
    auto g = DialogueGraph::parse(kDialogue);
    REQUIRE_MESSAGE(g.ok(), (g.ok() ? std::string() : g.error().message));
    return std::move(g).value();
}

} // namespace

TEST_CASE("dialogue: lines, branch by variable, effects, choices and events") {
    const DialogueGraph g = makeDialogue();
    CHECK(g.validate().ok());
    CHECK(g.validate().warnings.empty());

    GameVariables vars;
    vars.setNumber("gold", 15);
    DialogueRunner r(g, vars);
    std::vector<std::string> events;
    r.setEventHandler([&](const std::string& e, const std::string& arg) { events.push_back(e + ":" + arg); });

    REQUIRE(r.start().ok());
    CHECK(r.state() == DialogueRunner::State::Line);
    CHECK(r.speaker() == "King");
    CHECK(r.text() == "Welcome!");
    REQUIRE(r.advance().ok());
    CHECK(r.current()->id == "first");  // met_king unset -> else branch
    CHECK(r.textKey() == "dlg.king.first");
    CHECK(vars.getBool("met_king"));    // node effects applied on entry
    CHECK_FALSE(r.choose(0).ok());      // not at a choice yet
    REQUIRE(r.advance().ok());
    REQUIRE(r.state() == DialogueRunner::State::Choice);
    REQUIRE(r.options().size() == 2);   // "Secret" hidden
    CHECK(r.options()[0].text == "Buy a sword");
    CHECK(r.options()[1].text == "Bye");
    CHECK(r.options()[1].choiceIndex == 2);
    REQUIRE(r.choose(0).ok());
    CHECK(vars.getNumber("gold") == 5);
    CHECK(events == std::vector<std::string>{"open_shop:blacksmith"});
    CHECK(r.state() == DialogueRunner::State::Finished);
    CHECK_FALSE(r.advance().ok());

    // Second conversation takes the other branch; the sword is no longer affordable.
    REQUIRE(r.start().ok());
    REQUIRE(r.advance().ok());
    CHECK(r.current()->id == "again");
    CHECK(vars.getNumber("visits") == 1);
    REQUIRE(r.advance().ok());
    REQUIRE(r.options().size() == 1);
    CHECK(r.options()[0].text == "Bye");
    CHECK_FALSE(r.choose(1).ok());
}

TEST_CASE("dialogue: hidden choices can be listed as disabled") {
    const DialogueGraph g = makeDialogue();
    GameVariables vars;
    DialogueRunner r(g, vars);
    r.setShowDisabledChoices(true);
    REQUIRE(r.start("ask").ok());
    REQUIRE(r.options().size() == 3);
    CHECK_FALSE(r.options()[0].enabled);
    CHECK_FALSE(r.options()[1].enabled);
    CHECK(r.options()[2].enabled);
    CHECK_FALSE(r.choose(0).ok());
    CHECK(r.state() == DialogueRunner::State::Choice);  // a refused choice changes nothing
    REQUIRE(r.choose(2).ok());
    CHECK(r.state() == DialogueRunner::State::Finished);
}

TEST_CASE("dialogue: loop guard and runtime errors") {
    auto g = DialogueGraph::parse(R"({"format": "agr.dialogue", "start": "a", "nodes": [
        {"id": "a", "type": "event", "event": "tick", "next": "b", "effects": "n += 1"},
        {"id": "b", "type": "branch", "branches": [{"condition": "n > 5000", "next": "end"}], "else": "a"},
        {"id": "end", "type": "end"}]})");
    REQUIRE(g.ok());
    GameVariables vars;
    DialogueRunner r(g.value(), vars);
    int ticks = 0;
    r.setEventHandler([&](const std::string&, const std::string&) { ++ticks; });
    auto st = r.start();
    REQUIRE_FALSE(st.ok());
    CHECK(r.state() == DialogueRunner::State::Error);
    CHECK(r.lastError().find("loop") != std::string::npos);
    CHECK(ticks == 500);  // 1000 automatic steps = 500 event + 500 branch nodes

    auto missing = DialogueGraph::parse(R"({"format":"agr.dialogue","start":"a","nodes":[
        {"id":"a","type":"line","text":"hi","next":"ghost"}]})");
    REQUIRE(missing.ok());
    DialogueRunner m(missing.value(), vars);
    REQUIRE(m.start().ok());
    CHECK_FALSE(m.advance().ok());
    CHECK(m.state() == DialogueRunner::State::Error);
    CHECK(m.lastError().find("ghost") != std::string::npos);
    CHECK_FALSE(m.start("nowhere").ok());

    // No selectable choice is a designer error, not a silent stall.
    auto stuck = DialogueGraph::parse(R"({"format":"agr.dialogue","nodes":[
        {"id":"c","type":"choice","choices":[{"text":"x","condition":"false","next":"c"}]}]})");
    REQUIRE(stuck.ok());
    DialogueRunner s(stuck.value(), vars);
    CHECK_FALSE(s.start().ok());
}

TEST_CASE("dialogue: validation of the graph") {
    auto g = DialogueGraph::parse(R"({"format": "agr.dialogue", "start": "a", "nodes": [
        {"id": "a", "type": "line", "text": "hi", "next": "missing"},
        {"id": "b", "type": "line", "text": "orphan"},
        {"id": "c", "type": "choice", "choices": []},
        {"id": "d", "type": "branch", "condition": "x", "next": "a"}]})");
    REQUIRE(g.ok());
    const DialogueValidation v = g.value().validate();
    CHECK_FALSE(v.ok());
    auto contains = [](const std::vector<std::string>& list, std::string_view a, std::string_view b) {
        for (const std::string& s : list) {
            if (s.find(a) != std::string::npos && s.find(b) != std::string::npos) return true;
        }
        return false;
    };
    CHECK(contains(v.errors, "\"a\"", "missing"));
    CHECK(contains(v.errors, "\"b\"", "no exit"));
    CHECK(contains(v.errors, "\"c\"", "no exit"));
    CHECK(contains(v.warnings, "\"b\"", "unreachable"));
    CHECK(contains(v.warnings, "\"d\"", "unreachable"));
    CHECK(contains(v.warnings, "\"d\"", "else"));

    auto noStart = DialogueGraph::parse(R"({"format":"agr.dialogue","start":"zz","nodes":[{"id":"e","type":"end"}]})");
    REQUIRE(noStart.ok());
    CHECK(contains(noStart.value().validate().errors, "zz", "does not exist"));
}

TEST_CASE("dialogue: load errors and JSON round-trip") {
    auto dup = DialogueGraph::parse(R"({"format":"agr.dialogue","nodes":[{"id":"a","type":"end"},{"id":"a","type":"end"}]})");
    REQUIRE_FALSE(dup.ok());
    CHECK(dup.error().message.find("duplicate") != std::string::npos);
    auto type = DialogueGraph::parse(R"({"format":"agr.dialogue","nodes":[{"id":"a","type":"dance"}]})");
    REQUIRE_FALSE(type.ok());
    CHECK(type.error().message.find("dance") != std::string::npos);
    auto expr = DialogueGraph::parse(R"({"format":"agr.dialogue","nodes":[
        {"id":"q","type":"choice","choices":[{"text":"x","condition":"gold >=","next":"q"}]}]})");
    REQUIRE_FALSE(expr.ok());
    CHECK(expr.error().message.find("\"q\"") != std::string::npos);
    CHECK(expr.error().message.find("column 8") != std::string::npos);

    const DialogueGraph g = makeDialogue();
    auto again = DialogueGraph::fromJson(g.toJson());
    REQUIRE(again.ok());
    CHECK(again.value().toJson() == g.toJson());
    CHECK(again.value().nodes().size() == g.nodes().size());
    CHECK(again.value().find("check")->branches.size() == 1);
    CHECK(again.value().find("check")->elseNext == "first");
}

// =============================================================================================
// Quests
// =============================================================================================

namespace {

const char* kQuests = R"({"format": "agr.quests", "version": 1, "quests": [
    {"id": "intro", "title": "Hello", "objectives": [{"id": "talk", "text": "Talk to the king"}],
     "rewards": "gold += 5"},
    {"id": "wolves", "title": "Wolf trouble", "prerequisites": "level >= 2 and quest.intro == \"completed\"",
     "rewards": "gold += 50; reputation += 1",
     "objectives": [
        {"id": "kill", "text": "Kill 3 wolves", "kind": "counter", "target": 3},
        {"id": "pelt", "text": "Keep a pelt", "kind": "flag", "optional": true}]},
    {"id": "manual", "title": "Hand-in", "autoComplete": false, "rewards": "gold += 1",
     "objectives": [{"id": "kill", "kind": "counter", "target": 1}]}]})";

QuestDatabase makeQuests() {
    auto db = QuestDatabase::parse(kQuests);
    REQUIRE_MESSAGE(db.ok(), (db.ok() ? std::string() : db.error().message));
    return std::move(db).value();
}

} // namespace

TEST_CASE("quests: prerequisites, auto-complete, rewards applied once, events, mirroring") {
    const QuestDatabase db = makeQuests();
    GameVariables vars;
    QuestLog log(db, vars);
    std::vector<std::string> events;
    log.setEventHandler([&](const QuestEvent& e) {
        static const char* names[] = {"available", "started", "progressed", "objective_done", "completed", "failed"};
        events.push_back(std::string(names[static_cast<int>(e.type)]) + ":" + e.questId +
                         (e.objectiveId.empty() ? "" : "." + e.objectiveId));
    });

    CHECK(log.state("intro") == QuestState::Available);
    CHECK(log.state("wolves") == QuestState::Locked);
    CHECK(vars.getString("quest.intro") == "available");
    CHECK(vars.getString("quest.wolves") == "locked");
    CHECK_FALSE(log.start("wolves").ok());  // prerequisites not met
    CHECK(log.start("nope").error().code == Error::Code::NotFound);

    REQUIRE(log.start("intro").ok());
    CHECK(vars.getString("quest.intro") == "active");
    CHECK_FALSE(log.start("intro").ok());
    REQUIRE(log.progress("intro", "talk").ok());
    CHECK(log.state("intro") == QuestState::Completed);
    CHECK(vars.getNumber("gold") == 5);
    CHECK(log.state("wolves") == QuestState::Locked);  // still needs level 2

    vars.setNumber("level", 2);  // the log follows variable changes by itself
    CHECK(log.state("wolves") == QuestState::Available);
    REQUIRE(log.start("wolves").ok());
    REQUIRE(log.progress("wolves", "kill", 2).ok());
    CHECK(log.objectiveProgress("wolves", "kill") == 2);
    CHECK(vars.getNumber("quest.wolves.kill") == 2);
    CHECK(evalBool(vars, "quest.wolves == \"active\" and quest.wolves.kill >= 2"));
    CHECK(log.state("wolves") == QuestState::Active);
    REQUIRE(log.progress("wolves", "kill", 10).ok());  // clamped, completes (pelt is optional)
    CHECK(log.objectiveProgress("wolves", "kill") == 3);
    CHECK(log.state("wolves") == QuestState::Completed);
    CHECK(vars.getNumber("gold") == 55);
    CHECK(vars.getNumber("reputation") == 1);

    // Rewards are applied exactly once.
    CHECK_FALSE(log.complete("wolves").ok());
    CHECK_FALSE(log.progress("wolves", "kill").ok());
    CHECK(vars.getNumber("gold") == 55);

    CHECK(events == std::vector<std::string>{"started:intro", "progressed:intro.talk", "objective_done:intro.talk",
                                             "completed:intro", "available:wolves", "started:wolves",
                                             "progressed:wolves.kill", "progressed:wolves.kill",
                                             "objective_done:wolves.kill", "completed:wolves"});
    CHECK(log.quests(QuestState::Completed) == std::vector<std::string>{"intro", "wolves"});
}

TEST_CASE("quests: manual completion, failure, progressAll, optional objectives") {
    const QuestDatabase db = makeQuests();
    GameVariables vars;
    vars.setNumber("level", 5);
    QuestLog log(db, vars);
    REQUIRE(log.start("intro").ok());
    REQUIRE(log.start("manual").ok());
    CHECK(log.progressAll("kill") == 1);  // wolves locked: only "manual" counts
    CHECK(log.state("manual") == QuestState::Active);  // autoComplete off
    CHECK(log.objectiveDone("manual", "kill"));
    REQUIRE(log.complete("manual").ok());
    CHECK(vars.getNumber("gold") == 1);
    REQUIRE(log.fail("intro").ok());
    CHECK(vars.getString("quest.intro") == "failed");
    CHECK(log.state("wolves") == QuestState::Locked);  // intro failed, not completed
    CHECK_FALSE(log.fail("intro").ok());
    CHECK(log.progress("manual", "nope").error().code == Error::Code::NotFound);
}

TEST_CASE("quests: the log owns the quest.* mirror") {
    const QuestDatabase db = makeQuests();
    GameVariables vars;
    vars.setNumber("level", 2);
    vars.setString("quest.intro", "completed");  // overwritten by the log's mirror
    QuestLog log(db, vars);
    CHECK(vars.getString("quest.intro") == "available");
    CHECK(log.state("wolves") == QuestState::Locked);
}

TEST_CASE("quests: save / load restores progress without re-applying rewards") {
    const QuestDatabase db = makeQuests();
    GameVariables vars;
    vars.setNumber("level", 3);
    QuestLog log(db, vars);
    REQUIRE(log.start("intro").ok());
    REQUIRE(log.progress("intro", "talk").ok());
    REQUIRE(log.start("wolves").ok());
    REQUIRE(log.progress("wolves", "kill", 2).ok());
    REQUIRE(log.progress("wolves", "pelt").ok());
    const auto saved = log.toJson();
    CHECK(saved["quests"]["wolves"]["state"] == "active");
    CHECK(saved["quests"]["wolves"]["progress"]["kill"] == 2);
    CHECK_FALSE(saved["quests"].contains("manual"));

    GameVariables vars2;
    vars2.setNumber("level", 3);
    QuestLog other(db, vars2);
    int events = 0;
    other.setEventHandler([&](const QuestEvent&) { ++events; });
    auto withOrphan = saved;
    withOrphan["quests"]["removed_quest"] = {{"state", "completed"}, {"progress", nlohmann::ordered_json::object()}};
    REQUIRE(other.fromJson(withOrphan).ok());
    CHECK(events == 0);
    CHECK(other.state("intro") == QuestState::Completed);
    CHECK(other.state("wolves") == QuestState::Active);
    CHECK(other.objectiveProgress("wolves", "kill") == 2);
    CHECK(other.objectiveDone("wolves", "pelt"));
    CHECK(vars2.getNumber("gold") == 0);  // rewards not applied by a load
    CHECK(vars2.getString("quest.wolves") == "active");
    CHECK(vars2.getNumber("quest.wolves.kill") == 2);
    CHECK(other.toJson()["quests"].contains("removed_quest"));
    auto expected = withOrphan;
    CHECK(other.toJson() == expected);

    REQUIRE(other.progress("wolves", "kill").ok());
    CHECK(other.state("wolves") == QuestState::Completed);
    CHECK(vars2.getNumber("gold") == 50);

    CHECK_FALSE(other.parse(R"({"format":"agr.questlog","quests":{"intro":{"state":"bogus"}}})").ok());
    CHECK_FALSE(other.parse(R"({"format":"agr.questlog","quests":{"intro":{"state":"active","progress":{"talk":-1}}}})").ok());
    CHECK(other.state("wolves") == QuestState::Completed);  // failed loads change nothing
}

TEST_CASE("quests: database validation and round-trip") {
    const QuestDatabase db = makeQuests();
    auto again = QuestDatabase::fromJson(db.toJson());
    REQUIRE(again.ok());
    CHECK(again.value().toJson() == db.toJson());
    CHECK(db.find("wolves")->objectives[1].optional);
    CHECK(db.find("intro")->objectives[0].kind == QuestObjective::Kind::Flag);

    auto dup = QuestDatabase::parse(R"({"format":"agr.quests","quests":[{"id":"a"},{"id":"a"}]})");
    REQUIRE_FALSE(dup.ok());
    CHECK(dup.error().message.find("duplicate") != std::string::npos);
    CHECK_FALSE(QuestDatabase::parse(R"({"format":"agr.quests","quests":[{"id":"a","objectives":[{"id":"o"},{"id":"o"}]}]})").ok());
    CHECK_FALSE(QuestDatabase::parse(R"({"format":"agr.quests","quests":[{"id":"a","objectives":[{"id":"o","kind":"counter","target":0}]}]})").ok());
    CHECK_FALSE(QuestDatabase::parse(R"({"format":"agr.quests","quests":[{"id":"a","objectives":[{"id":"o","kind":"timer"}]}]})").ok());
    auto badExpr = QuestDatabase::parse(R"({"format":"agr.quests","quests":[{"id":"a","prerequisites":"level >"}]})");
    REQUIRE_FALSE(badExpr.ok());
    CHECK(badExpr.error().message.find("prerequisites") != std::string::npos);
    CHECK(badExpr.error().message.find("column") != std::string::npos);
    CHECK_FALSE(QuestDatabase::parse(R"({"format":"agr.quests","quests":[{"id":"a","rewards":"gold + 1"}]})").ok());
}

TEST_CASE("integration: dialogue gives a quest, inventory backs has()") {
    const ItemDatabase items = makeItems();
    const QuestDatabase quests = makeQuests();
    GameVariables vars;
    Inventory bag(&items, 8);
    QuestLog log(quests, vars);
    vars.setFunction("has", [&](std::span<const GameValue> a) {
        return GameValue(a.size() >= 1 && bag.has(a[0].asString(), a.size() >= 2 ? static_cast<u32>(a[1].asNumber()) : 1u));
    });
    vars.setFunction("start_quest", [&](std::span<const GameValue> a) { return GameValue(!a.empty() && log.start(a[0].asString()).ok()); });

    auto g = DialogueGraph::parse(R"j({"format":"agr.dialogue","start":"gate","nodes":[
        {"id":"gate","type":"branch","condition":"has(\"key_red\")","next":"open","else":"closed"},
        {"id":"open","type":"line","text":"The gate opens.","next":"end","effects":"start_quest(\"intro\")"},
        {"id":"closed","type":"line","text":"Locked.","next":"end"},
        {"id":"end","type":"end"}]})j");
    REQUIRE(g.ok());
    DialogueRunner r(g.value(), vars);
    REQUIRE(r.start().ok());
    CHECK(r.current()->id == "closed");
    bag.add("key_red");
    REQUIRE(r.start().ok());
    CHECK(r.current()->id == "open");
    CHECK(log.state("intro") == QuestState::Active);
    CHECK(vars.getString("quest.intro") == "active");
}

} // TEST_SUITE
