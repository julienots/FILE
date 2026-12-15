#include <cstring>
#include <cstdlib>
#include "agr/physics3d/Combat3D.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>

#include "agr/animation/AnimationSystem.hpp"
#include "agr/physics3d/Destruction3D.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/physics3d/Ragdoll3D.hpp"
#include "agr/physics3d/Traversal3D.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Reflection.hpp"
#include "agr/scene/Scene.hpp"

namespace agr {
namespace {

/// Whole-string number parse, locale-independent (the engine keeps the C locale). Not
/// std::from_chars: Android's libc++ has no floating-point overloads.
[[maybe_unused]] bool parseNumber(const char* first, const char* last, double& out) {
    char buf[128];
    const auto n = static_cast<std::size_t>(last - first);
    if (n == 0 || n >= sizeof(buf)) return false;
    std::memcpy(buf, first, n);
    buf[n] = '\0';
    char* end = nullptr;
    out = std::strtod(buf, &end);
    return end == buf + n;
}
} // namespace

using math::Vec3;

namespace {

constexpr u32 kAllLayers = 0xFFFFFFFFu;

Vec3 forwardOf(const Scene& scene, ecs::Entity e) {
    const math::Mat4 m = scene.worldMatrix(e);
    Vec3 f{-m.c[2].x, 0.0f, -m.c[2].z};  // -Z is forward
    f = math::normalize(f);
    return math::length(f) > 0.5f ? f : Vec3{0.0f, 0.0f, -1.0f};
}

Vec3 flat(Vec3 v) { return {v.x, 0.0f, v.z}; }

bool isInside(const Scene& scene, ecs::Entity e, ecs::Entity ancestor) {
    for (ecs::Entity p = e; p; p = scene.parent(p))
        if (p == ancestor) return true;
    return false;
}

i32 teamOf(Scene& scene, ecs::Entity e) {
    if (!e || !scene.registry().valid(e)) return 0;
    if (const auto* h = scene.registry().tryGet<Health3DComponent>(e)) return h->team;
    return 0;
}

/// Runs the death of `e` (its health reached 0).
void kill(Scene& scene, Physics3DWorld* world, ecs::Entity e, Health3DComponent& h, Vec3 push, Vec3 point) {
    h.dead = true;
    h.stagger = 0.0f;
    auto& reg = scene.registry();
    if (auto* c = reg.tryGet<Combat3DComponent>(e)) {
        c->phase = AttackPhase3D::Idle;
        c->step = 0;
        c->attack = false;
    }
    if (auto* t = reg.tryGet<Traversal3DComponent>(e)) {
        t->inputMove = {0.0f, 0.0f};
        t->inputJump = t->inputDash = t->inputGrapple = t->inputRun = false;
    }
    DeathMode3D mode = h.onDeath;
    if (mode == DeathMode3D::Ragdoll && !reg.has<Ragdoll3DComponent>(e)) mode = DeathMode3D::Deactivate;
    switch (mode) {
    case DeathMode3D::None:
        break;
    case DeathMode3D::Ragdoll: {
        auto& r = reg.get<Ragdoll3DComponent>(e);
        r.mode = 1;  // RagdollMode3D::Ragdoll
        r.autoGetUp = false;
        r.hitImpulse = r.hitImpulse + push * (r.totalMass * 0.35f);
        r.hitPoint = point;
        break;
    }
    case DeathMode3D::Deactivate:
        if (auto* s = reg.tryGet<StateComponent>(e)) s->active = false;
        break;
    case DeathMode3D::Destroy:
        scene.destroyDeferred(e);
        break;
    }
    (void)world;
}

} // namespace

std::vector<ComboStep3D> parseCombo3D(std::string_view text) {
    std::vector<ComboStep3D> out;
    usize i = 0;
    while (i <= text.size()) {
        usize end = text.find_first_of(",;", i);
        if (end == std::string_view::npos) end = text.size();
        std::string_view part = text.substr(i, end - i);
        while (!part.empty() && std::isspace(static_cast<unsigned char>(part.front()))) part.remove_prefix(1);
        while (!part.empty() && std::isspace(static_cast<unsigned char>(part.back()))) part.remove_suffix(1);
        if (!part.empty()) {
            ComboStep3D s;
            const usize sp = part.find_last_of(" \t");
            std::string_view name = part, num;
            if (sp != std::string_view::npos) {
                num = part.substr(sp + 1);
                name = part.substr(0, sp);
                while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.remove_suffix(1);
            }
            double parsed = 0.0;
            const bool ok = !num.empty() && parseNumber(num.data(), num.data() + num.size(), parsed);
            const float v = static_cast<float>(parsed);
            if (ok) {
                s.damage = std::max(0.0f, v);
                s.name = std::string(name);
            } else {
                s.name = std::string(part);  // "kick" alone: default damage
            }
            if (s.name.empty()) s.name = "hit";
            out.push_back(std::move(s));
        }
        i = end + 1;
    }
    return out;
}

ecs::Entity damageReceiver3D(const Scene& scene, ecs::Entity e) {
    auto& reg = const_cast<Scene&>(scene).registry();
    if (!e || !reg.valid(e)) return {};
    if (const auto* part = reg.tryGet<RagdollPartComponent3D>(e)) {
        if (part->owner && reg.valid(part->owner)) e = part->owner;
    }
    for (ecs::Entity p = e; p; p = scene.parent(p))
        if (reg.has<Health3DComponent>(p) || reg.has<Destructible3DComponent>(p)) return p;
    return {};
}

Damage3DEvent applyDamage3D(Scene& scene, Physics3DWorld* world, const DamageInfo3D& info) {
    Damage3DEvent ev;
    ev.attacker = info.attacker;
    ev.point = info.point;
    ev.direction = info.direction;
    const ecs::Entity target = damageReceiver3D(scene, info.target);
    ev.target = target ? target : info.target;
    if (!target) {
        ev.blocked = true;
        return ev;
    }
    auto& reg = scene.registry();
    const i32 attackerTeam = info.team != 0 ? info.team : teamOf(scene, info.attacker);
    const i32 targetTeam = teamOf(scene, target);
    if ((attackerTeam != 0 && attackerTeam == targetTeam) || target == info.attacker) {
        ev.blocked = true;
        return ev;
    }
    if (const auto* t = reg.tryGet<Traversal3DComponent>(target); t && t->invulnerable && !info.ignoreInvulnerability) {
        ev.blocked = true;  // dodged through a dash
        return ev;
    }

    Vec3 dir = flat(info.direction);
    dir = math::normalize(dir);
    float knockScale = 1.0f;
    if (auto* h = reg.tryGet<Health3DComponent>(target)) {
        if (!h->ready) {
            h->health = h->maxHealth;
            h->ready = true;
        }
        if (h->dead || (h->invulnerable > 0.0f && !info.ignoreInvulnerability)) {
            ev.blocked = true;
            return ev;
        }
        const float amount = std::max(0.0f, info.amount * h->damageScale - h->armor);
        ev.amount = std::min(amount, h->health);
        h->health = std::max(0.0f, h->health - amount);
        h->invulnerable = h->invulnerableAfterHit;
        h->sinceDamage = 0.0f;
        h->lastDamage = amount;
        h->lastAttacker = info.attacker;
        knockScale = h->knockbackScale;
        const Vec3 push = dir * (info.knockback * knockScale) + Vec3{0.0f, info.launch * knockScale, 0.0f};
        if (h->health <= 0.0f && h->maxHealth > 0.0f) {
            ev.killed = true;
            kill(scene, world, target, *h, push, info.point);
            // A ragdoll death takes the push through the ragdoll; the capsule stops.
            if (world && world->hasCharacter(target)) world->setVelocity(target, Vec3{0.0f});
            if (auto* d = reg.tryGet<Destructible3DComponent>(target)) { d->breakNow = true; d->breakPoint = info.point; }
            return ev;
        }
        if (h->poise <= 0.0f || amount >= h->poise) {
            ev.staggered = true;
            h->stagger = h->staggerTime;
        }
    }
    if (auto* d = reg.tryGet<Destructible3DComponent>(target); d && !reg.has<Health3DComponent>(target)) {
        if (!d->healthReady) { d->health = d->maxHealth; d->healthReady = true; }
        if (d->maxHealth > 0.0f) {
            ev.amount = std::min(info.amount, d->health);
            d->health = std::max(0.0f, d->health - info.amount);
            d->breakPoint = info.point;
            ev.killed = d->health <= 0.0f;
        }
    }

    // Knockback: characters (kept by the stagger), dynamic bodies, ragdoll parts.
    const Vec3 push = dir * (info.knockback * knockScale) + Vec3{0.0f, info.launch * knockScale, 0.0f};
    if (world && math::length(push) > 0.0f) {
        if (world->hasCharacter(target)) {
            const Vec3 v = world->velocity(target).value_or(Vec3{0.0f});
            world->setVelocity(target, Vec3{push.x, std::max(v.y, 0.0f) + push.y, push.z});
            if (auto* h = reg.tryGet<Health3DComponent>(target); h && h->stagger <= 0.0f) h->stagger = 0.12f;  // keep the push a moment
        } else if (const auto m = world->mass(target); m && *m > 0.0f) {
            world->applyImpulse(target, push * *m);
        }
    }
    if (auto* r = reg.tryGet<Ragdoll3DComponent>(target)) {
        r->hitImpulse = r->hitImpulse + push * (r->totalMass * 0.25f);
        r->hitPoint = info.point;
    }
    return ev;
}

float Combat3DSystem::takeHitstop() {
    const float h = m_hitstop;
    m_hitstop = 0.0f;
    return h;
}

void Combat3DSystem::step(Scene& scene, Physics3DWorld& world, AnimationSystem* animation, float dt) {
    auto& reg = scene.registry();

    // Health timers, regeneration, staggered characters keep their push and lose control.
    reg.view<Health3DComponent>().each([&](ecs::Entity e, Health3DComponent& h) {
        if (!h.ready) {
            h.health = h.maxHealth;
            h.ready = true;
        }
        if (h.dead) {
            if (h.health > 0.0f) h.dead = false;  // revived by a script
            else return;
        }
        h.invulnerable = std::max(0.0f, h.invulnerable - dt);
        h.sinceDamage += dt;
        if (h.regenPerSecond > 0.0f && h.sinceDamage >= h.regenDelay)
            h.health = std::min(h.maxHealth, h.health + h.regenPerSecond * dt);
        if (h.stagger > 0.0f) {
            h.stagger = std::max(0.0f, h.stagger - dt);
            if (world.hasCharacter(e)) {
                // Overrides the movement motor: the push decays, the input is ignored.
                Vec3 v = world.velocity(e).value_or(Vec3{0.0f});
                const float keep = std::exp(-6.0f * dt);
                world.setVelocity(e, Vec3{v.x * keep, v.y, v.z * keep});
            }
        }
    });

    // Melee combos.
    std::vector<std::pair<ecs::Entity, Combat3DComponent*>> attackers;
    reg.view<Combat3DComponent>().each([&](ecs::Entity e, Combat3DComponent& c) {
        if (scene.isActiveInHierarchy(e)) attackers.emplace_back(e, &c);
    });
    for (auto& [e, cp] : attackers) {
        Combat3DComponent& c = *cp;
        CombatState3D& s = c.state;
        if (s.parsedFrom != c.combo || s.steps.empty()) {
            s.steps = parseCombo3D(c.combo);
            s.parsedFrom = c.combo;
            if (s.steps.empty()) s.steps.push_back({"hit", 10.0f});
        }
        const auto* health = reg.tryGet<Health3DComponent>(e);
        const bool disabled = health && (health->dead || health->stagger > 0.0f);
        if (c.attack || s.pressLatched) s.buffer = c.inputBuffer > 0.0f ? c.inputBuffer : dt;
        c.attack = false;
        s.pressLatched = false;
        if (disabled) {
            if (c.phase != AttackPhase3D::Idle) { c.phase = AttackPhase3D::Idle; s.sinceRecovery = 1e6f; c.step = 0; }
            s.buffer = 0.0f;
            continue;
        }

        if (c.phase == AttackPhase3D::Idle) s.sinceRecovery += dt;
        if (c.phase == AttackPhase3D::Idle && s.buffer > 0.0f) {
            const bool chain = c.step > 0 && s.sinceRecovery <= c.comboWindow && c.step < static_cast<i32>(s.steps.size());
            c.step = chain ? c.step + 1 : 1;
            c.phase = AttackPhase3D::Windup;
            s.phaseTime = 0.0f;
            s.buffer = 0.0f;
            s.hitThisSwing.clear();
            if (animation) {
                if (!c.stepParameter.empty()) animation->setFloat(scene, e, c.stepParameter, static_cast<float>(c.step));
                if (!c.animTrigger.empty()) animation->setTrigger(scene, e, c.animTrigger);
                animation->play(scene, e, s.steps[static_cast<usize>(c.step - 1)].name, 0.05f);
            }
        }
        s.buffer = std::max(0.0f, s.buffer - dt);
        if (c.phase == AttackPhase3D::Idle) {
            if (s.sinceRecovery > c.comboWindow) c.step = 0;
            continue;
        }

        s.phaseTime += dt;
        const bool finisher = c.step == static_cast<i32>(s.steps.size()) && s.steps.size() > 1;
        const ComboStep3D& stepDef = s.steps[static_cast<usize>(std::clamp(c.step, 1, static_cast<i32>(s.steps.size())) - 1)];
        const Vec3 fwd = forwardOf(scene, e);

        if (c.phase == AttackPhase3D::Windup && s.phaseTime >= c.windup) { c.phase = AttackPhase3D::Active; s.phaseTime -= c.windup; }
        if (c.phase == AttackPhase3D::Active) {
            // Hit sphere in front of the attacker.
            const Vec3 origin = scene.worldMatrix(e).translation();
            const Vec3 center = origin + fwd * c.reach + Vec3{0.0f, c.height, 0.0f};
            for (ecs::Entity hit : world.overlap(Physics3DWorld::QueryShape3D::sphere(c.radius), center, {}, c.layerMask)) {
                if (isInside(scene, hit, e)) continue;
                const ecs::Entity target = damageReceiver3D(scene, hit);
                if (!target || target == e || isInside(scene, target, e)) continue;
                if (const auto* part = reg.tryGet<RagdollPartComponent3D>(hit); part && part->owner == e) continue;
                if (std::find(s.hitThisSwing.begin(), s.hitThisSwing.end(), target.index) != s.hitThisSwing.end()) continue;
                s.hitThisSwing.push_back(target.index);
                const Vec3 tpos = scene.worldMatrix(target).translation();
                Vec3 dir = math::normalize(flat(tpos - origin));
                if (math::length(dir) < 0.5f) dir = fwd;
                DamageInfo3D info;
                info.attacker = e;
                info.target = hit;
                info.amount = stepDef.damage * (finisher ? c.finisherScale : 1.0f);
                info.point = center;
                info.direction = dir;
                info.knockback = c.knockback * (finisher ? c.finisherScale : 1.0f);
                info.launch = finisher ? c.launch : 0.0f;
                const Damage3DEvent ev = applyDamage3D(scene, &world, info);
                m_events.push_back(ev);
                if (!ev.blocked) {
                    ++c.hitsLanded;
                    m_hitstop = std::max(m_hitstop, c.hitstop * (finisher || ev.killed ? 2.0f : 1.0f));
                }
            }
            if (s.phaseTime >= c.active) { c.phase = AttackPhase3D::Recovery; s.phaseTime -= c.active; }
        }
        if (c.phase == AttackPhase3D::Recovery && s.phaseTime >= c.recovery) {
            c.phase = AttackPhase3D::Idle;
            s.phaseTime = 0.0f;
            s.sinceRecovery = 0.0f;
            if (finisher) c.step = 0;  // the combo ends on its finisher
        }

        // Committed swing: lunge, then stand still.
        if (c.lockMovement && world.hasCharacter(e)) {
            const Vec3 v = world.velocity(e).value_or(Vec3{0.0f});
            const bool forward = c.phase == AttackPhase3D::Windup || c.phase == AttackPhase3D::Active;
            const Vec3 h = forward ? fwd * c.lunge : Vec3{0.0f};
            world.setVelocity(e, Vec3{h.x, v.y, h.z});
        }
    }

    // Damage volumes: traps, weapons, projectiles.
    std::vector<ecs::Entity> spent;
    reg.view<Hitbox3DComponent>().each([&](ecs::Entity e, Hitbox3DComponent& hb) {
        for (auto& cd : hb.cooldowns) cd.second -= dt;
        std::erase_if(hb.cooldowns, [](const auto& cd) { return cd.second <= 0.0f; });
        if (!hb.active || !scene.isActiveInHierarchy(e)) return;
        const math::Mat4 m = scene.worldMatrix(e);
        const Vec3 center = m.transformPoint(hb.offset);
        bool landed = false;
        for (ecs::Entity hit : world.overlap(Physics3DWorld::QueryShape3D::sphere(hb.radius), center, {}, hb.layerMask, true)) {
            if (isInside(scene, hit, e) || (hb.owner && isInside(scene, hit, hb.owner))) continue;
            const ecs::Entity target = damageReceiver3D(scene, hit);
            if (!target || target == hb.owner || isInside(scene, target, e)) continue;
            const bool cooling = std::any_of(hb.cooldowns.begin(), hb.cooldowns.end(), [&](const auto& cd) { return cd.first == target.index; });
            if (cooling) continue;
            hb.cooldowns.emplace_back(target.index, hb.rehit > 0.0f ? hb.rehit : 1e9f);
            const Vec3 tpos = scene.worldMatrix(target).translation();
            Vec3 dir = math::normalize(flat(tpos - center));
            if (math::length(dir) < 0.5f) {
                const Vec3 v = world.velocity(e).value_or(Vec3{0.0f});
                dir = math::normalize(flat(v));
            }
            DamageInfo3D info;
            info.attacker = hb.owner ? hb.owner : e;
            info.target = hit;
            info.amount = hb.damage;
            info.point = center;
            info.direction = dir;
            info.knockback = hb.knockback;
            info.launch = hb.launch;
            info.team = hb.team;
            const Damage3DEvent ev = applyDamage3D(scene, &world, info);
            m_events.push_back(ev);
            landed = landed || !ev.blocked;
        }
        if (landed && hb.destroyOnHit) spent.push_back(e);
    });
    for (ecs::Entity e : spent) scene.destroyDeferred(e);
}

void registerCombat3DComponents() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<Health3DComponent>()) return;
    constexpr u32 kRuntime = FieldFlag_Transient;
    constexpr u32 kOut = FieldFlag_Transient | FieldFlag_ReadOnly;
    {
        using H = Health3DComponent;
        reg.add<H>("Health3D")
            .category("Gameplay")
            .description("Hit points: damage from Combat3D, Hitbox3D and scripts, i-frames, armor, stagger, knockback and death.")
            .field("maxHealth", &H::maxHealth, {.rangeMin = 0.0f, .rangeMax = 100000.0f, .speed = 0.5f})
            .field("team", &H::team, {.tooltip = "Same non-zero team = no friendly fire"})
            .field("armor", &H::armor, {.tooltip = "Flat damage removed from every hit", .rangeMin = 0.0f, .rangeMax = 10000.0f, .speed = 0.1f})
            .field("damageScale", &H::damageScale, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
            .field("invulnerableAfterHit", &H::invulnerableAfterHit, {.tooltip = "s of i-frames after a hit", .rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
            .field("poise", &H::poise, {.tooltip = "A hit of at least this much staggers (0 = every hit)", .rangeMin = 0.0f, .rangeMax = 10000.0f, .speed = 0.1f})
            .field("staggerTime", &H::staggerTime, {.rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
            .field("knockbackScale", &H::knockbackScale, {.tooltip = "0 = immovable", .rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
            .field("regenPerSecond", &H::regenPerSecond, {.rangeMin = 0.0f, .rangeMax = 1000.0f, .speed = 0.1f})
            .field("regenDelay", &H::regenDelay, {.rangeMin = 0.0f, .rangeMax = 60.0f, .speed = 0.05f})
            .field("onDeath", &H::onDeath, {.enumEntries = {{"None", 0}, {"Deactivate", 1}, {"Ragdoll", 2}, {"Destroy", 3}}})
            .field("health", &H::health, {.flags = kRuntime})
            .field("dead", &H::dead, {.flags = kOut})
            .field("invulnerable", &H::invulnerable, {.tooltip = "s of i-frames left", .flags = kRuntime})
            .field("stagger", &H::stagger, {.flags = kOut})
            .field("lastDamage", &H::lastDamage, {.flags = kOut})
            .field("lastAttacker", &H::lastAttacker, {.flags = kOut});
    }
    {
        using C = Combat3DComponent;
        reg.add<C>("Combat3D")
            .category("Gameplay")
            .description("Melee combos: buffered presses, windup / active / recovery, lunge, knockback, finisher and hitstop.")
            .field("combo", &C::combo, {.tooltip = "Steps \"name damage\", comma separated; the last one is the finisher"})
            .field("action", &C::action, {.tooltip = "Input action that attacks"})
            .field("autoInput", &C::autoInput, {.tooltip = "Reads the action (player); off for AI, which sets attack"})
            .field("windup", &C::windup, {.rangeMin = 0.0f, .rangeMax = 2.0f, .speed = 0.005f})
            .field("active", &C::active, {.tooltip = "s the hit sphere is live", .rangeMin = 0.0f, .rangeMax = 2.0f, .speed = 0.005f})
            .field("recovery", &C::recovery, {.rangeMin = 0.0f, .rangeMax = 2.0f, .speed = 0.005f})
            .field("comboWindow", &C::comboWindow, {.tooltip = "s after a swing to chain the next step", .rangeMin = 0.0f, .rangeMax = 3.0f, .speed = 0.005f})
            .field("inputBuffer", &C::inputBuffer, {.tooltip = "s an early press stays queued", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.005f})
            .field("reach", &C::reach, {.rangeMin = 0.0f, .rangeMax = 20.0f, .speed = 0.01f})
            .field("radius", &C::radius, {.rangeMin = 0.01f, .rangeMax = 20.0f, .speed = 0.01f})
            .field("height", &C::height, {.rangeMin = -10.0f, .rangeMax = 10.0f, .speed = 0.01f})
            .field("knockback", &C::knockback, {.rangeMin = 0.0f, .rangeMax = 100.0f, .speed = 0.05f})
            .field("launch", &C::launch, {.tooltip = "m/s upward on the finisher", .rangeMin = 0.0f, .rangeMax = 100.0f, .speed = 0.05f})
            .field("finisherScale", &C::finisherScale, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
            .field("lunge", &C::lunge, {.rangeMin = 0.0f, .rangeMax = 30.0f, .speed = 0.05f})
            .field("lockMovement", &C::lockMovement)
            .field("hitstop", &C::hitstop, {.tooltip = "s of slow motion when a hit lands", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.002f})
            .field("layerMask", &C::layerMask, {.flags = FieldFlag_LayerMask})
            .field("animTrigger", &C::animTrigger)
            .field("stepParameter", &C::stepParameter)
            .field("attack", &C::attack, {.tooltip = "Scripts: press attack once", .flags = kRuntime})
            .field("step", &C::step, {.flags = kOut})
            .field("phase", &C::phase, {.flags = kOut, .enumEntries = {{"Idle", 0}, {"Windup", 1}, {"Active", 2}, {"Recovery", 3}}})
            .field("hitsLanded", &C::hitsLanded, {.flags = kOut});
    }
    {
        using B = Hitbox3DComponent;
        reg.add<B>("Hitbox3D")
            .category("Gameplay")
            .description("Damage volume (trap, weapon, projectile): hurts what overlaps its sphere, again every rehit seconds.")
            .field("active", &B::active)
            .field("radius", &B::radius, {.rangeMin = 0.01f, .rangeMax = 100.0f, .speed = 0.01f})
            .field("offset", &B::offset)
            .field("damage", &B::damage, {.rangeMin = 0.0f, .rangeMax = 100000.0f, .speed = 0.5f})
            .field("knockback", &B::knockback, {.rangeMin = 0.0f, .rangeMax = 100.0f, .speed = 0.05f})
            .field("launch", &B::launch, {.rangeMin = 0.0f, .rangeMax = 100.0f, .speed = 0.05f})
            .field("team", &B::team)
            .field("rehit", &B::rehit, {.tooltip = "s before the same target is hurt again; 0 = once", .rangeMin = 0.0f, .rangeMax = 60.0f, .speed = 0.01f})
            .field("destroyOnHit", &B::destroyOnHit, {.tooltip = "Projectile: removed after its first hit"})
            .field("owner", &B::owner, {.tooltip = "Credited attacker, never hit"})
            .field("layerMask", &B::layerMask, {.flags = FieldFlag_LayerMask});
    }
}

} // namespace agr
