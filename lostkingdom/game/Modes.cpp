// LOST KINGDOM — 3.10.8 God mode and Creative mode (switched on and off from the pause menu, saved with the game).
//
// Creative: free flight (hold jump to climb, hold the shield to come down), cannot be hurt, every item of the game
// in the bag (the bag has no limit), buildings cost nothing and can be placed anywhere (the domain is founded on
// the spot if there is none).
// God: twenty-five times the health (and it comes back fast), eight times the strength, unlimited fast flight;
// every blow makes the ground explode: a real crater, clods of earth and rock thrown into the air, a shockwave;
// landing after a flight digs a huge crater. Everything near is thrown back.
#include "Game.h"
#include "../engine/core/Platform.h"

namespace lk {

bool Game::canFlyNow() const { return hero().canFly || godMode || creativeMode; }

void Game::setGodMode(bool on) {
    if (on == godMode) return;
    godMode = on;
    if (on) storyFlags.insert("mode_god"); else storyFlags.erase("mode_god");
    recomputeStats();
    if (player != NullEntity) {
        Character& c = pc();
        if (on) {
            c.hp = c.maxHp;
            particles.shockwave(c.pos, vec3(1.f, 0.8f, 0.35f), 8.f);
            particles.magicBurst(c.pos + vec3(0, 1.2f, 0), vec3(1.f, 0.85f, 0.4f), 2.5f, 80);
            vfxPillar(c.pos, vec3(1.f, 0.8f, 0.35f), 1.6f, 18.f, 1.f);
            play("boss_intro", 0.8f, 1.1f); addShake(0.5f);
            notify("MODE DIEU : force et vie démesurées, vol illimité (sauter en l'air pour décoller), chaque coup fait exploser le sol.", vec3(1.f, 0.85f, 0.4f), "i_star");
        } else { flying = false; notify("Mode dieu désactivé.", vec3(0.8f, 0.8f, 0.8f), "i_star"); }
    }
}

void Game::setCreativeMode(bool on) {
    if (on == creativeMode) return;
    creativeMode = on;
    if (on) storyFlags.insert("mode_crea"); else storyFlags.erase("mode_crea");
    if (on && !storyFlags.count("crea_items")) {
        // every item of the game, once: one of each piece of equipment, a stack of everything else
        storyFlags.insert("crea_items");
        int n = 0;
        for (const ItemDef& d : allItems()) {
            if (d.kind == ItemKind::Quest || d.kind == ItemKind::MountToken) continue;
            int cnt = (d.kind == ItemKind::Material || d.kind == ItemKind::Consumable) ? std::max(1, std::min(99, d.stack * 5)) : 1;
            if (countItem(d.id) == 0 && addItem(d.id, cnt, Rarity::Count, false)) n++;
        }
        notify("MODE CRÉATIF : " + std::to_string(n) + " objets ajoutés au sac.", vec3(0.6f, 1.f, 0.8f), "i_inventory");
    }
    if (on && !base.founded && player != NullEntity) {   // building needs a domain: plant the banner right here
        Character& c = pc();
        base = PlayerBase(); base.founded = true; base.level = 2;
        base.center = c.pos.xz() + vec2(std::sin(c.yaw), std::cos(c.yaw)) * 6.f;
        base.lastDay = day;
        applyBaseToWorld();
        discover("player_base");
    }
    if (on) base.level = std::max(base.level, 2);
    recomputeStats();
    if (player != NullEntity) {
        Character& c = pc();
        if (on) {
            particles.magicBurst(c.pos + vec3(0, 1.2f, 0), vec3(0.6f, 1.f, 0.8f), 2.f, 60);
            play("magic_burst", 0.8f, 1.3f);
            notify("Créatif : vol libre (sauter en l'air pour décoller, maintenir saut pour monter, bouclier pour descendre), invincible. Construire : Journal, onglet Domaine (gratuit, partout).", vec3(0.6f, 1.f, 0.8f), "i_village");
        } else { if (!godMode) flying = false; notify("Mode créatif désactivé.", vec3(0.8f, 0.8f, 0.8f), "i_village"); }
    }
}

// ---- the ground explodes: crater, clods and rocks thrown up, shockwave, everything near thrown back
void Game::godBlast(vec3 at, float radius, float power) {
    if (godBlastGuard) return;
    godBlastGuard = true;
    at.y = groundAt(at.x, at.z);
    if (realTime - lastCraterT > 0.18f) {   // the terrain is rebuilt around a crater: not more than ~5 per second
        lastCraterT = realTime;
        world.dig(at.xz(), radius * 0.6f, radius * 0.32f, true);   // refused near buildings: the blast still happens
    }
    // clods: earth, grass and stone thrown out in a cone, spinning, falling back
    int n = (int)(radius * 9.f);
    int region = world.regionId(at.x, at.z);
    vec3 earth = region == R_AMBER || region == R_CANYON ? vec3(0.78f, 0.6f, 0.38f) : region == R_FROSTHEIM ? vec3(0.85f, 0.88f, 0.92f) : vec3(0.45f, 0.36f, 0.26f);
    for (int i = 0; i < n && debris.size() < 220; i++) {
        float a = particles.rng.range(0.f, TAU), up = particles.rng.range(0.55f, 1.f);
        float sp = particles.rng.range(6.f, 15.f) * (0.6f + radius * 0.12f);
        Debris d;
        d.p = at + vec3(std::cos(a), 0, std::sin(a)) * particles.rng.range(0.f, radius * 0.5f) + vec3(0, 0.3f, 0);
        d.v = vec3(std::cos(a) * sp * (1.f - up * 0.6f), sp * up, std::sin(a) * sp * (1.f - up * 0.6f));
        d.axis = normalize(vec3(particles.rng.range(-1.f, 1.f), particles.rng.range(-1.f, 1.f), particles.rng.range(-1.f, 1.f)) + vec3(0.01f));
        d.spin = particles.rng.range(4.f, 14.f); d.rot = 0;
        d.size = particles.rng.range(0.12f, 0.38f) * (0.7f + radius * 0.06f);
        float k = particles.rng.f();
        d.col = k < 0.55f ? earth * particles.rng.range(0.8f, 1.15f) : (k < 0.8f ? vec3(0.42f, 0.41f, 0.4f) : vec3(0.3f, 0.5f, 0.2f));
        d.life = particles.rng.range(2.2f, 3.6f);
        debris.push_back(d);
    }
    particles.explosion(at, radius * 0.55f, vec3(1.f, 0.6f, 0.25f));
    particles.dust(at, radius * 0.9f, earth);
    particles.shockwave(at, vec3(1.f, 0.75f, 0.35f), radius * 1.5f);
    vfxShockwave(at, vec3(1.f, 0.65f, 0.25f), radius * 1.6f, 0.6f);
    vfxGround(at, vec3(1.f, 0.6f, 0.2f), vec3(0.5f, 0.15f, 0.03f), radius, 1.5f);
    if (radius > 4.f) { vfxPillar(at, vec3(1.f, 0.6f, 0.2f), radius * 0.35f, radius * 2.f, 0.7f); vfxRays(at, vec3(1.f, 0.75f, 0.35f), radius * 1.2f, 0.6f); }
    areaDamage(player, at, radius * 1.4f, power, Element::Physical, Team::Player, 200);
    reg.each<Character>([&](Entity e, Character& o) {   // everything near is thrown back and up
        if (e == player || o.dead || (o.team != Team::Enemy && o.team != Team::Animal)) return;
        float d = distXZ(o.pos, at);
        if (d > radius * 2.f) return;
        vec3 dir = normalize(vec3(o.pos.x - at.x + 0.01f, 0, o.pos.z - at.z));
        o.knock += dir * (22.f / std::max(1.f, o.mass)) * (1.f - d / (radius * 2.f));
        o.vel.y = std::max(o.vel.y, 7.f * (1.f - d / (radius * 2.f)));
        o.grounded = false;
    });
    play("explosion", std::min(1.f, 0.5f + radius * 0.08f), 1.1f - std::min(0.4f, radius * 0.04f));
    addShake(std::min(1.f, 0.25f + radius * 0.08f)); hitStop = std::max(hitStop, std::min(0.12f, 0.03f + radius * 0.012f));
    haptic(40 + (int)(radius * 15.f), 255);
    lightningFlash = std::max(lightningFlash, std::min(0.4f, radius * 0.04f));
    godBlastGuard = false;
}

void Game::updateModes(float dt) {
    // modes are saved as story flags (they come back with the save)
    godMode = storyFlags.count("mode_god") > 0;
    creativeMode = storyFlags.count("mode_crea") > 0;
    // clods fly, bounce once, roll a little and fade
    for (size_t i = 0; i < debris.size();) {
        Debris& d = debris[i];
        d.life -= dt;
        d.v.y -= 22.f * dt;
        d.p += d.v * dt;
        d.rot += d.spin * dt;
        float g = groundAt(d.p.x, d.p.z);
        if (d.p.y < g + d.size * 0.5f) {
            d.p.y = g + d.size * 0.5f;
            if (d.v.y < -3.f && !d.bounced) { d.v.y *= -0.32f; d.v.x *= 0.5f; d.v.z *= 0.5f; d.bounced = true; if (particles.rng.f() < 0.25f) particles.dust(d.p, 0.3f, d.col); }
            else { d.v *= std::exp(-8.f * dt); d.v.y = 0; d.spin *= std::exp(-6.f * dt); }
        }
        if (d.life <= 0) { debris[i] = debris.back(); debris.pop_back(); continue; }
        ++i;
    }
    if (player == NullEntity) return;
    Character& c = pc();
    if (creativeMode) { c.invuln = std::max(c.invuln, 0.2f); c.hp = c.maxHp; stamina = maxStamina; }
    if (godMode) {
        c.hp = std::min(c.maxHp, c.hp + c.maxHp * 0.06f * dt); stamina = maxStamina; mp = maxMp;
        // a golden aura breathes around the god
        if (particles.rng.f() < dt * 22.f) particles.magicTrail(c.pos + vec3(particles.rng.range(-0.5f, 0.5f), particles.rng.range(0.2f, 2.f), particles.rng.range(-0.5f, 0.5f)), vec3(1.f, 0.82f, 0.38f), 0.5f);
        if (flying && particles.rng.f() < dt * 10.f) particles.sparks(c.pos + vec3(0, 0.5f, 0), vec3(0, -1, 0), 2, vec3(1.f, 0.75f, 0.3f));
        // landing after a flight: the ground shatters
        if (flying) { godAirT += dt; godPendingSlam = godAirT > 0.6f; }
        else {
            godAirT = 0;
            if (godPendingSlam && c.grounded) { godPendingSlam = false; godBlast(c.pos, 7.f, c.atk * 6.f); }
            if (c.grounded && godPendingSlam == false) {}
        }
    }
}

void Game::renderDebris() {
    if (debris.empty()) return;
    static std::shared_ptr<Mesh> m;
    if (!m || !m->valid()) m = cachedMesh("debris_clod", [](MeshBuilder& b) {
        Mat earth(vec3(1.f), 0.95f);
        b.ellipsoid({0, 0, 0}, vec3(0.55f, 0.42f, 0.5f), earth, 6, 4);
        b.ellipsoid({0.25f, 0.12f, -0.1f}, vec3(0.3f, 0.25f, 0.28f), earth, 5, 3);
    });
    for (const Debris& d : debris) {
        float s = d.size * std::min(1.f, d.life * 1.5f);
        DrawItem it; it.mesh = m.get();
        it.model = mat4::translate(d.p) * mat4::rotate(quat::axisAngle(d.axis, d.rot)) * mat4::scale(vec3(s));
        it.tint = vec4(d.col, 0); it.castShadow = false;
        renderer.submit(it);
    }
}

}  // namespace lk
