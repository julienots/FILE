#include <doctest/doctest.h>

#include <filesystem>

#include "agr/core/Uuid.hpp"
#include "agr/physics3d/Combat3D.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/runtime/GameplayState.hpp"
#include "agr/runtime/Input.hpp"
#include "agr/script/ScriptComponent.hpp"
#include "agr/script/ScriptEngine.hpp"

using namespace agr;
namespace fs = std::filesystem;

namespace {

const char* kItems = R"json({"format": "agr.items", "version": 1, "items": [
    {"id": "potion", "name": "Potion", "type": "consumable", "maxStack": 5, "weight": 0.5, "value": 5},
    {"id": "sword", "name": "Sword", "type": "weapon", "slot": "weapon", "weight": 3, "value": 50}]})json";

const char* kQuests = R"json({"format": "agr.quests", "version": 1, "quests": [
    {"id": "wolves", "title": "Wolf trouble", "rewards": "gold += 50",
     "objectives": [{"id": "kill", "text": "Kill 3 wolves", "kind": "counter", "target": 3}]}]})json";

const char* kDialogue = R"json({"format": "agr.dialogue", "version": 1, "start": "hi", "nodes": [
    {"id": "hi", "type": "line", "speaker": "Smith", "text": "Need a blade?", "next": "ask"},
    {"id": "ask", "type": "choice", "choices": [
        {"text": "Buy (10 gold)", "condition": "gold >= 10", "effects": "gold -= 10", "next": "sell"},
        {"text": "No", "next": "bye"}]},
    {"id": "sell", "type": "event", "event": "give", "argument": "sword", "next": "bye"},
    {"id": "bye", "type": "end"}]})json";

struct Fixture {
    fs::path root = fs::temp_directory_path() / ("agr_gp_" + Uuid::generate().toString());
    VirtualFileSystem vfs;
    Scene scene;
    Input input;
    ScriptEngine scripts{vfs};
    FrameTime time;
    Fixture() {
        fs::create_directories(root);
        vfs.mount("assets", std::make_unique<NativeFileProvider>(root.string(), false));
        registerRenderComponents();
        registerPhysics3DComponents();
        registerScriptComponent();
        scripts.setInput(&input);
        time.deltaSeconds = 0.1;
        REQUIRE(vfs.writeText("assets://data/items.json", kItems));
        REQUIRE(vfs.writeText("assets://data/quests.json", kQuests));
        REQUIRE(vfs.writeText("assets://data/smith.json", kDialogue));
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
    ecs::Entity scripted(const char* name, const std::string& code) {
        const std::string uri = std::string("assets://s/") + name + ".lua";
        REQUIRE(vfs.writeText(uri, code));
        const auto e = scene.createEntity(name);
        scene.registry().emplace<ScriptComponent>(e).script = uri;
        return e;
    }
    void update(int n = 1) {
        for (int i = 0; i < n; ++i) {
            scripts.update(scene, time);
            scene.flushDestroyed();
            scene.updateTransforms();
        }
    }
    std::string field(ecs::Entity e, const char* name) {
        auto r = scripts.field(e, name);
        return r ? r.value() : "<" + r.error().message + ">";
    }
};

} // namespace

TEST_SUITE("script") {

TEST_CASE("gameplay from Lua: variables, inventory, quests, dialogue, snapshot") {
    Fixture f;
    const auto e = f.scripted("Game", R"lua(
local G = {}
function G:onStart()
  agr.items.load("assets://data/items.json")
  agr.quests.load("assets://data/quests.json")
  agr.dialogue.load("smith", "assets://data/smith.json")
  agr.vars.set("gold", 25)
  self.added = agr.inventory.add("potion", 7)          -- 5 + 2: two stacks
  self.potions = agr.inventory.count("potion")
  self.swordName = agr.items.get("sword").name
  agr.quests.start("wolves")
  agr.quests.progress("wolves", "kill", 2)
  self.wolvesState = agr.quests.state("wolves")
  self.events = ""
  agr.dialogue.start("smith")
  local c = agr.dialogue.current()
  self.line = c.speaker .. ": " .. c.text
  agr.dialogue.advance()
  self.options = #agr.dialogue.current().options
  agr.dialogue.choose(1)
  self.goldAfter = agr.vars.get("gold")
  self.state = agr.dialogue.state()
  self.check = agr.vars.check("gold >= 15 and gold < 20")
end
function G:onDialogueEvent(event, arg)
  if event == "give" then
    agr.inventory.add(arg)
    agr.inventory.equip(arg)
    self.equipped = agr.inventory.equipped("weapon")
    agr.quests.progressAll("kill", 1)
  end
end
function G:onQuestEvent(kind, quest, objective)
  self.events = self.events .. kind .. ":" .. quest .. ";"
  if kind == "completed" then
    self.goldReward = agr.vars.get("gold")
    self.snap = agr.gameplay.snapshot()
    agr.gameplay.reset()
    self.afterReset = agr.inventory.count("potion")
    agr.gameplay.restore(self.snap)
    self.afterRestore = agr.inventory.count("potion")
    self.questAfterRestore = agr.quests.state("wolves")
  end
end
return G
)lua");
    f.update(3);
    CHECK(f.field(e, "added") == "7");
    CHECK(f.field(e, "potions") == "7");
    CHECK(f.field(e, "swordName") == "Sword");
    CHECK(f.field(e, "wolvesState") == "active");
    CHECK(f.field(e, "line") == "Smith: Need a blade?");
    CHECK(f.field(e, "options") == "2");
    CHECK(f.field(e, "goldAfter") == "15");
    CHECK(f.field(e, "state") == "finished");
    CHECK(f.field(e, "check") == "true");
    CHECK(f.field(e, "equipped") == "sword");
    CHECK(f.field(e, "events").find("completed:wolves") != std::string::npos);
    CHECK(f.field(e, "goldReward") == "65");
    CHECK(f.field(e, "afterReset") == "0");
    CHECK(f.field(e, "afterRestore") == "7");
    CHECK(f.field(e, "questAfterRestore") == "completed");
    CHECK(f.scripts.gameplay().vars().getNumber("gold") == doctest::Approx(65));

    // Play stopped: a new game (the databases stay loaded).
    f.scripts.reset();
    CHECK(f.scripts.gameplay().inventory().count("potion") == 0);
    CHECK(f.scripts.gameplay().items().find("sword") != nullptr);
    CHECK(f.scripts.gameplay().quests().state("wolves") != QuestState::Completed);
}

TEST_CASE("gameplay from Lua: clear errors") {
    Fixture f;
    const auto e = f.scripted("Bad", R"lua(
local B = {}
function B:onStart()
  self.a = select(2, pcall(agr.dialogue.start, "missing"))
  self.b = select(2, pcall(agr.quests.start, "nope"))
  self.c = select(2, pcall(agr.vars.check, "gold >="))
  self.d = select(2, pcall(agr.items.load, "assets://data/none.json"))
end
return B
)lua");
    f.update(2);
    CHECK(f.field(e, "a").find("not loaded") != std::string::npos);
    CHECK(f.field(e, "b").find("agr.quests.start") != std::string::npos);
    CHECK(f.field(e, "c").find("agr.vars.check") != std::string::npos);
    CHECK(f.field(e, "d").find("agr.items.load") != std::string::npos);
}

TEST_CASE("combat from Lua: damage, heal, onDamaged / onHit / onDeath callbacks") {
    Fixture f;
    const auto hero = f.scripted("Hero", R"lua(
local H = { hits = 0 }
function H:onHit(target, amount, killed) self.hits = self.hits + 1; self.lastKilled = killed end
return H
)lua");
    const auto foe = f.scripted("Foe", R"lua(
local F = { damaged = 0 }
function F:onStart()
  local r = agr.combat.damage(self.entity, 30, { attacker = agr.find("Hero"), knockback = 0 })
  self.amount = r.amount
  self.health = agr.combat.health(self.entity)
  self.healed = agr.combat.heal(self.entity, 10)
end
function F:onDamaged(amount, attacker, killed) self.damaged = self.damaged + amount; self.by = attacker:name() end
function F:onDeath(attacker) self.died = true end
return F
)lua");
    f.scene.registry().emplace<Health3DComponent>(foe).onDeath = DeathMode3D::None;
    f.update(2);
    CHECK(f.field(foe, "amount") == "30");
    CHECK(f.field(foe, "health") == "70");
    CHECK(f.field(foe, "healed") == "10");
    // Script callbacks run from the engine's Damage3DEvent (the physics plugin publishes them).
    Damage3DEvent ev;
    ev.attacker = hero;
    ev.target = foe;
    ev.amount = 80.0f;
    ev.killed = true;
    f.scripts.dispatchDamage(f.scene, ev);
    CHECK(f.field(foe, "damaged") == "80");
    CHECK(f.field(foe, "by") == "Hero");
    CHECK(f.field(foe, "died") == "true");
    CHECK(f.field(hero, "hits") == "1");
    CHECK(f.field(hero, "lastKilled") == "true");
}

}  // TEST_SUITE
