// Gameplay systems for scripts: agr.vars (game variables, conditions, effects), agr.items and
// agr.inventory, agr.dialogue, agr.quests, agr.gameplay (save snapshot) and agr.combat (damage).
#include <cmath>

#include "ScriptInternal.hpp"
#include "agr/physics3d/Combat3D.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/runtime/GameplayState.hpp"

namespace agr {

namespace {

GameplayState& gp(lua_State* L) { return implOf(L).gameplay; }

int fail(lua_State* L, const char* fn, const Error& e) { return luaL_error(L, "%s: %s", fn, e.message.c_str()); }

std::string readFile(lua_State* L, const char* fn, const char* uri) {
    auto text = implOf(L).vfs.readText(uri);
    if (!text) fail(L, fn, text.error());
    return std::move(text.value());
}

/// Whole numbers as Lua integers ("15", not "15.0" when printed or concatenated).
void pushNumber(lua_State* L, double v) {
    if (std::isfinite(v) && v == std::floor(v) && std::abs(v) < 9.0e15) lua_pushinteger(L, static_cast<lua_Integer>(v));
    else lua_pushnumber(L, v);
}

void pushValue(lua_State* L, const GameValue& v) {
    switch (v.type) {
    case GameValue::Type::Null: lua_pushnil(L); break;
    case GameValue::Type::Bool: lua_pushboolean(L, v.boolean); break;
    case GameValue::Type::Number: pushNumber(L, v.number); break;
    case GameValue::Type::String: lua_pushlstring(L, v.string.data(), v.string.size()); break;
    }
}

GameValue toValue(lua_State* L, int idx) {
    switch (lua_type(L, idx)) {
    case LUA_TBOOLEAN: return GameValue(lua_toboolean(L, idx) != 0);
    case LUA_TNUMBER: return GameValue(static_cast<f64>(lua_tonumber(L, idx)));
    case LUA_TSTRING: return GameValue(std::string(lua_tostring(L, idx)));
    case LUA_TNIL:
    case LUA_TNONE: return GameValue();
    default: luaL_error(L, "game variables hold booleans, numbers and strings, not %s", luaL_typename(L, idx));
    }
    return {};
}

void setField(lua_State* L, const char* k, const std::string& v) { lua_pushlstring(L, v.data(), v.size()); lua_setfield(L, -2, k); }
void setField(lua_State* L, const char* k, double v) { pushNumber(L, v); lua_setfield(L, -2, k); }
void setFieldB(lua_State* L, const char* k, bool v) { lua_pushboolean(L, v); lua_setfield(L, -2, k); }

// ---------------------------------------------------------------------------------- agr.vars
int v_get(lua_State* L) { pushValue(L, gp(L).vars().get(luaL_checkstring(L, 1))); return 1; }
int v_set(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    if (lua_isnoneornil(L, 2)) gp(L).vars().erase(name);
    else gp(L).vars().set(name, toValue(L, 2));
    return 0;
}
int v_add(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const f64 v = gp(L).vars().get(name).asNumber() + luaL_optnumber(L, 2, 1.0);
    gp(L).vars().setNumber(name, v);
    pushNumber(L, v);
    return 1;
}
int v_check(lua_State* L) {
    auto r = gp(L).vars().check(luaL_checkstring(L, 1));
    if (!r) return fail(L, "agr.vars.check", r.error());
    lua_pushboolean(L, r.value());
    return 1;
}
int v_apply(lua_State* L) {
    if (Status s = gp(L).vars().apply(luaL_checkstring(L, 1)); !s) return fail(L, "agr.vars.apply", s.error());
    return 0;
}
int v_all(lua_State* L) {
    lua_newtable(L);
    for (const auto& [k, v] : gp(L).vars().values()) {
        pushValue(L, v);
        lua_setfield(L, -2, k.c_str());
    }
    return 1;
}

// ------------------------------------------------------------------------- agr.items / inventory
void pushItem(lua_State* L, const ItemDef& d) {
    lua_newtable(L);
    setField(L, "id", d.id);
    setField(L, "name", d.name);
    setField(L, "description", d.description);
    setField(L, "type", d.type);
    setField(L, "maxStack", static_cast<double>(d.maxStack));
    setField(L, "weight", d.weight);
    setField(L, "slot", d.slot);
    setField(L, "value", static_cast<double>(d.value));
    setField(L, "icon", d.icon);
    lua_newtable(L);
    for (usize i = 0; i < d.tags.size(); ++i) {
        lua_pushlstring(L, d.tags[i].data(), d.tags[i].size());
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    lua_setfield(L, -2, "tags");
}
int it_load(lua_State* L) {
    const std::string text = readFile(L, "agr.items.load", luaL_checkstring(L, 1));
    if (Status s = gp(L).loadItems(text); !s) return fail(L, "agr.items.load", s.error());
    lua_pushinteger(L, static_cast<lua_Integer>(gp(L).items().size()));
    return 1;
}
int it_get(lua_State* L) {
    const ItemDef* d = gp(L).items().find(luaL_checkstring(L, 1));
    if (!d) { lua_pushnil(L); return 1; }
    pushItem(L, *d);
    return 1;
}
u32 checkCount(lua_State* L, int idx) {
    const lua_Number n = luaL_optnumber(L, idx, 1.0);
    if (n < 0) luaL_error(L, "the count must not be negative");
    return static_cast<u32>(std::min<lua_Number>(n, 4294967295.0));
}
int in_add(lua_State* L) { lua_pushinteger(L, gp(L).inventory().add(luaL_checkstring(L, 1), checkCount(L, 2))); return 1; }
int in_remove(lua_State* L) { lua_pushinteger(L, gp(L).inventory().remove(luaL_checkstring(L, 1), checkCount(L, 2))); return 1; }
int in_count(lua_State* L) { lua_pushinteger(L, gp(L).inventory().count(luaL_checkstring(L, 1))); return 1; }
int in_has(lua_State* L) { lua_pushboolean(L, gp(L).inventory().count(luaL_checkstring(L, 1)) >= checkCount(L, 2)); return 1; }
int in_capacity(lua_State* L) { lua_pushinteger(L, gp(L).inventory().capacityFor(luaL_checkstring(L, 1))); return 1; }
int in_slots(lua_State* L) {
    const Inventory& inv = gp(L).inventory();
    lua_newtable(L);
    for (usize i = 0; i < inv.size(); ++i) {
        const ItemStack& s = inv.slot(i);
        lua_newtable(L);
        setField(L, "id", s.id);
        setField(L, "count", static_cast<double>(s.count));
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
}
usize checkSlot(lua_State* L, int idx) {
    const lua_Integer i = luaL_checkinteger(L, idx);
    if (i < 1 || static_cast<usize>(i) > gp(L).inventory().size()) luaL_error(L, "slot %d out of 1..%d", static_cast<int>(i), static_cast<int>(gp(L).inventory().size()));
    return static_cast<usize>(i - 1);
}
int in_equip(lua_State* L) {
    Inventory& inv = gp(L).inventory();
    usize slot;
    if (lua_type(L, 1) == LUA_TSTRING) {  // by item id: its first stack
        const std::string id = lua_tostring(L, 1);
        slot = inv.size();
        for (usize i = 0; i < inv.size(); ++i)
            if (inv.slot(i).id == id) { slot = i; break; }
        if (slot == inv.size()) return luaL_error(L, "agr.inventory.equip: no \"%s\" in the bag", id.c_str());
    } else {
        slot = checkSlot(L, 1);
    }
    if (Status s = inv.equip(slot); !s) return fail(L, "agr.inventory.equip", s.error());
    return 0;
}
int in_unequip(lua_State* L) {
    if (Status s = gp(L).inventory().unequip(luaL_checkstring(L, 1)); !s) return fail(L, "agr.inventory.unequip", s.error());
    return 0;
}
int in_equipped(lua_State* L) {
    const std::string& id = gp(L).inventory().equipped(luaL_checkstring(L, 1));
    if (id.empty()) lua_pushnil(L);
    else lua_pushlstring(L, id.data(), id.size());
    return 1;
}
int in_move(lua_State* L) {
    if (Status s = gp(L).inventory().move(checkSlot(L, 1), checkSlot(L, 2)); !s) return fail(L, "agr.inventory.move", s.error());
    return 0;
}
int in_sort(lua_State* L) {
    const std::string by = luaL_optstring(L, 1, "name");
    gp(L).inventory().sort(by == "type" ? InventorySort::Type : by == "value" ? InventorySort::Value : InventorySort::Name);
    return 0;
}
int in_weight(lua_State* L) { pushNumber(L, gp(L).inventory().totalWeight()); return 1; }
int in_clear(lua_State* L) { gp(L).inventory().clear(); return 0; }
int in_setSlots(lua_State* L) {
    if (Status s = gp(L).inventory().setSlotCount(static_cast<u32>(luaL_checkinteger(L, 1))); !s) return fail(L, "agr.inventory.setSlots", s.error());
    return 0;
}
int in_setMaxWeight(lua_State* L) { gp(L).inventory().setMaxWeight(luaL_checknumber(L, 1)); return 0; }

// --------------------------------------------------------------------------------- agr.dialogue
const char* dialogueStateName(DialogueRunner::State s) {
    switch (s) {
    case DialogueRunner::State::Idle: return "idle";
    case DialogueRunner::State::Line: return "line";
    case DialogueRunner::State::Choice: return "choice";
    case DialogueRunner::State::Finished: return "finished";
    case DialogueRunner::State::Error: return "error";
    }
    return "idle";
}
int d_load(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const std::string text = readFile(L, "agr.dialogue.load", luaL_checkstring(L, 2));
    if (Status s = gp(L).loadDialogue(name, text); !s) return fail(L, "agr.dialogue.load", s.error());
    return 0;
}
int d_start(lua_State* L) {
    if (Status s = gp(L).startDialogue(luaL_checkstring(L, 1), luaL_optstring(L, 2, "")); !s) return fail(L, "agr.dialogue.start", s.error());
    return 0;
}
int d_stop(lua_State* L) { gp(L).stopDialogue(); return 0; }
/// agr.dialogue.showDisabled(bool): list failed-condition choices greyed out (default) or hide them.
int d_showDisabled(lua_State* L) { gp(L).setShowDisabledChoices(lua_toboolean(L, 1) != 0); return 0; }
int d_state(lua_State* L) {
    const DialogueRunner* r = gp(L).dialogue();
    lua_pushstring(L, r ? dialogueStateName(r->state()) : "idle");
    return 1;
}
int d_active(lua_State* L) { const DialogueRunner* r = gp(L).dialogue(); lua_pushboolean(L, r && r->active()); return 1; }
/// agr.dialogue.current() -> {name, node, state, speaker, text, options = {{text, enabled}...}} or nil
int d_current(lua_State* L) {
    const DialogueRunner* r = gp(L).dialogue();
    if (!r || !r->active()) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    setField(L, "name", gp(L).dialogueName());
    setField(L, "node", r->current() ? r->current()->id : std::string());
    lua_pushstring(L, dialogueStateName(r->state()));
    lua_setfield(L, -2, "state");
    setField(L, "speaker", r->speaker());
    setField(L, "text", r->text());
    lua_newtable(L);
    int n = 1;
    for (const DialogueOption& o : r->options()) {
        lua_newtable(L);
        setField(L, "text", o.text);
        setFieldB(L, "enabled", o.enabled);
        lua_rawseti(L, -2, n++);
    }
    lua_setfield(L, -2, "options");
    return 1;
}
int d_advance(lua_State* L) {
    DialogueRunner* r = gp(L).dialogue();
    if (!r) return luaL_error(L, "agr.dialogue.advance: no dialogue is playing");
    if (Status s = r->advance(); !s) return fail(L, "agr.dialogue.advance", s.error());
    return 0;
}
int d_choose(lua_State* L) {
    DialogueRunner* r = gp(L).dialogue();
    if (!r) return luaL_error(L, "agr.dialogue.choose: no dialogue is playing");
    const lua_Integer i = luaL_checkinteger(L, 1);
    if (i < 1) return luaL_error(L, "agr.dialogue.choose: options start at 1");
    if (Status s = r->choose(static_cast<usize>(i - 1)); !s) return fail(L, "agr.dialogue.choose", s.error());
    return 0;
}

// ----------------------------------------------------------------------------------- agr.quests
int q_load(lua_State* L) {
    const std::string text = readFile(L, "agr.quests.load", luaL_checkstring(L, 1));
    if (Status s = gp(L).loadQuests(text); !s) return fail(L, "agr.quests.load", s.error());
    lua_pushinteger(L, static_cast<lua_Integer>(gp(L).questDatabase().quests().size()));
    return 1;
}
int q_start(lua_State* L) {
    if (Status s = gp(L).quests().start(luaL_checkstring(L, 1)); !s) return fail(L, "agr.quests.start", s.error());
    return 0;
}
int q_progress(lua_State* L) {
    const auto amount = checkCount(L, 3);
    if (Status s = gp(L).quests().progress(luaL_checkstring(L, 1), luaL_checkstring(L, 2), amount); !s) return fail(L, "agr.quests.progress", s.error());
    return 0;
}
int q_progressAll(lua_State* L) { lua_pushinteger(L, gp(L).quests().progressAll(luaL_checkstring(L, 1), checkCount(L, 2))); return 1; }
int q_complete(lua_State* L) {
    if (Status s = gp(L).quests().complete(luaL_checkstring(L, 1)); !s) return fail(L, "agr.quests.complete", s.error());
    return 0;
}
int q_fail(lua_State* L) {
    if (Status s = gp(L).quests().fail(luaL_checkstring(L, 1)); !s) return fail(L, "agr.quests.fail", s.error());
    return 0;
}
int q_state(lua_State* L) { lua_pushstring(L, questStateName(gp(L).quests().state(luaL_checkstring(L, 1)))); return 1; }
int q_objective(lua_State* L) {
    const char* q = luaL_checkstring(L, 1);
    const char* o = luaL_checkstring(L, 2);
    lua_pushinteger(L, gp(L).quests().objectiveProgress(q, o));
    lua_pushboolean(L, gp(L).quests().objectiveDone(q, o));
    return 2;
}
/// agr.quests.list([state]) -> {{id, title, state, objectives = {{id, text, progress, target, done, optional}}}}
int q_list(lua_State* L) {
    const GameplayState& g = gp(L);
    QuestState only{};
    const bool filter = !lua_isnoneornil(L, 1);
    if (filter && !questStateFromName(luaL_checkstring(L, 1), only)) return luaL_error(L, "agr.quests.list: unknown state \"%s\"", lua_tostring(L, 1));
    lua_newtable(L);
    int n = 1;
    for (const QuestDef& q : g.questDatabase().quests()) {
        const QuestState st = g.quests().state(q.id);
        if (filter && st != only) continue;
        lua_newtable(L);
        setField(L, "id", q.id);
        setField(L, "title", q.title);
        setField(L, "description", q.description);
        lua_pushstring(L, questStateName(st));
        lua_setfield(L, -2, "state");
        lua_newtable(L);
        int k = 1;
        for (const QuestObjective& o : q.objectives) {
            lua_newtable(L);
            setField(L, "id", o.id);
            setField(L, "text", o.text);
            setField(L, "progress", static_cast<double>(g.quests().objectiveProgress(q.id, o.id)));
            setField(L, "target", static_cast<double>(o.target));
            setFieldB(L, "done", g.quests().objectiveDone(q.id, o.id));
            setFieldB(L, "optional", o.optional);
            lua_rawseti(L, -2, k++);
        }
        lua_setfield(L, -2, "objectives");
        lua_rawseti(L, -2, n++);
    }
    return 1;
}

// --------------------------------------------------------------------------------- agr.gameplay
int g_snapshot(lua_State* L) {
    const std::string s = gp(L).toJson().dump();
    lua_pushlstring(L, s.data(), s.size());
    return 1;
}
int g_restore(lua_State* L) {
    const auto j = nlohmann::ordered_json::parse(luaL_checkstring(L, 1), nullptr, false);
    if (j.is_discarded()) return luaL_error(L, "agr.gameplay.restore: invalid JSON");
    if (Status s = gp(L).fromJson(j); !s) return fail(L, "agr.gameplay.restore", s.error());
    return 0;
}
int g_reset(lua_State* L) { gp(L).reset(); return 0; }

// ----------------------------------------------------------------------------------- agr.combat
/// opts[key] as {x, y, z} or {x = .., y = .., z = ..}; zero when missing.
math::Vec3 optVec3(lua_State* L, int table, const char* key) {
    math::Vec3 v{0.0f};
    lua_getfield(L, table, key);
    if (lua_istable(L, -1)) {
        const int t = lua_gettop(L);
        const char* names[3] = {"x", "y", "z"};
        float* out[3] = {&v.x, &v.y, &v.z};
        for (int i = 0; i < 3; ++i) {
            lua_rawgeti(L, t, i + 1);
            if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_getfield(L, t, names[i]); }
            *out[i] = static_cast<float>(lua_tonumber(L, -1));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return v;
}
float optNumber(lua_State* L, int table, const char* key, float fallback) {
    lua_getfield(L, table, key);
    const float v = lua_isnumber(L, -1) ? static_cast<float>(lua_tonumber(L, -1)) : fallback;
    lua_pop(L, 1);
    return v;
}
void pushDamage(lua_State* L, const Damage3DEvent& e) {
    lua_newtable(L);
    setField(L, "amount", e.amount);
    setFieldB(L, "killed", e.killed);
    setFieldB(L, "blocked", e.blocked);
    setFieldB(L, "staggered", e.staggered);
}
/// agr.combat.damage(target, amount [, {attacker, knockback, launch, direction, point, team, ignoreInvulnerability}])
int c_damage(lua_State* L) {
    Scene& scene = sceneOf(L);
    DamageInfo3D info;
    info.target = checkEntity(L, 1);
    info.amount = static_cast<float>(luaL_checknumber(L, 2));
    info.point = scene.worldMatrix(info.target).translation();
    if (lua_istable(L, 3)) {
        lua_getfield(L, 3, "attacker");
        if (!lua_isnil(L, -1)) info.attacker = checkEntity(L, -1);
        lua_pop(L, 1);
        info.knockback = optNumber(L, 3, "knockback", 0.0f);
        info.launch = optNumber(L, 3, "launch", 0.0f);
        info.team = static_cast<i32>(optNumber(L, 3, "team", 0.0f));
        info.direction = optVec3(L, 3, "direction");
        const math::Vec3 p = optVec3(L, 3, "point");
        if (math::length(p) > 0.0f) info.point = p;
        lua_getfield(L, 3, "ignoreInvulnerability");
        info.ignoreInvulnerability = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        if (math::length(info.direction) == 0.0f && info.attacker && scene.valid(info.attacker))
            info.direction = info.point - scene.worldMatrix(info.attacker).translation();
    }
    pushDamage(L, applyDamage3D(scene, implOf(L).physics3d, info));
    return 1;
}
Health3DComponent* healthOf(lua_State* L, int idx) {
    Scene& scene = sceneOf(L);
    const ecs::Entity e = damageReceiver3D(scene, checkEntity(L, idx));
    return e ? scene.registry().tryGet<Health3DComponent>(e) : nullptr;
}
int c_heal(lua_State* L) {
    Health3DComponent* h = healthOf(L, 1);
    if (!h) return luaL_error(L, "agr.combat.heal: the entity has no Health3D");
    if (!h->ready) { h->health = h->maxHealth; h->ready = true; }
    const float before = h->health;
    h->health = std::min(h->maxHealth, h->health + static_cast<float>(luaL_checknumber(L, 2)));
    if (h->health > 0.0f) h->dead = false;
    pushNumber(L, h->health - before);
    return 1;
}
int c_health(lua_State* L) {
    Health3DComponent* h = healthOf(L, 1);
    if (!h) { lua_pushnil(L); return 1; }
    pushNumber(L, h->ready ? h->health : h->maxHealth);
    pushNumber(L, h->maxHealth);
    return 2;
}
int c_isDead(lua_State* L) { Health3DComponent* h = healthOf(L, 1); lua_pushboolean(L, h && h->dead); return 1; }

} // namespace

void openGameplayBindings(lua_State* L) {
    static const luaL_Reg vars[] = {{"get", v_get}, {"set", v_set}, {"add", v_add}, {"check", v_check}, {"apply", v_apply}, {"all", v_all}, {nullptr, nullptr}};
    addAgrLibrary(L, "vars", vars);
    static const luaL_Reg items[] = {{"load", it_load}, {"get", it_get}, {nullptr, nullptr}};
    addAgrLibrary(L, "items", items);
    static const luaL_Reg inv[] = {{"add", in_add}, {"remove", in_remove}, {"count", in_count}, {"has", in_has}, {"capacity", in_capacity}, {"slots", in_slots},
                                   {"equip", in_equip}, {"unequip", in_unequip}, {"equipped", in_equipped}, {"move", in_move}, {"sort", in_sort},
                                   {"weight", in_weight}, {"clear", in_clear}, {"setSlots", in_setSlots}, {"setMaxWeight", in_setMaxWeight}, {nullptr, nullptr}};
    addAgrLibrary(L, "inventory", inv);
    static const luaL_Reg dlg[] = {{"load", d_load}, {"start", d_start}, {"stop", d_stop}, {"showDisabled", d_showDisabled}, {"state", d_state}, {"active", d_active},
                                   {"current", d_current}, {"advance", d_advance}, {"choose", d_choose}, {nullptr, nullptr}};
    addAgrLibrary(L, "dialogue", dlg);
    static const luaL_Reg quests[] = {{"load", q_load}, {"start", q_start}, {"progress", q_progress}, {"progressAll", q_progressAll}, {"complete", q_complete},
                                      {"fail", q_fail}, {"state", q_state}, {"objective", q_objective}, {"list", q_list}, {nullptr, nullptr}};
    addAgrLibrary(L, "quests", quests);
    static const luaL_Reg game[] = {{"snapshot", g_snapshot}, {"restore", g_restore}, {"reset", g_reset}, {nullptr, nullptr}};
    addAgrLibrary(L, "gameplay", game);
    static const luaL_Reg combat[] = {{"damage", c_damage}, {"heal", c_heal}, {"health", c_health}, {"isDead", c_isDead}, {nullptr, nullptr}};
    addAgrLibrary(L, "combat", combat);
}

} // namespace agr
