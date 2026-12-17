// LOST KINGDOM — 3.10.9 the ships of the breach.
//
// One day the breach trembles and lets through ships from another world: heavy iron hulls on two engine pods,
// spitting fire. They cross the kingdom, look, and go on into the distance. After that first arrival (a short
// cinematic, once per game), groups of one to three ships pass now and then high in the sky, with their roar and
// their flames. Nobody knows what they are looking for. The model is the player's "Vaisseau Lost Kingdom".
#include "Game.h"
#include "Props.h"
#include "../engine/core/Platform.h"

namespace lk {

static const vec3 RIFT_DIR{0.596f, 0.298f, -0.745f};   // the breach's direction in the sky (sky shader)

static PropModel* shipModel() {
    static std::unique_ptr<PropModel> m;
    static bool tried = false;
    if (!tried) {
        tried = true;
        auto p = std::make_unique<PropModel>();
        if (p->data.loadFiles("models/props/spaceship.lkm", "models/props/spaceship.jpg", nullptr, false)) {   // 3.13.0 texture decoded at upload
            p->bmin = vec3(1e9f); p->bmax = vec3(-1e9f);
            for (const Vertex& v : p->data.verts) { vec3 q(v.px, v.py, v.pz); p->bmin = vmin(p->bmin, q); p->bmax = vmax(p->bmax, q); }
            m = std::move(p);
        } else AGR_WARN("spaceship model missing");
    }
    return m.get();
}

void Game::spawnShips(vec3 from, vec3 dir, int n, float speed, bool cine) {
    dir = normalize(dir);
    vec3 side = normalize(vec3(-dir.z, 0, dir.x));
    for (int i = 0; i < n; i++) {
        Ship s;
        // a loose wedge: the leader ahead, the others behind and to the sides, a little higher or lower
        float row = (float)((i + 1) / 2), sgn = (i % 2) ? 1.f : -1.f;
        s.pos = from - dir * row * 38.f + side * (i == 0 ? 0.f : sgn * 34.f) + vec3(0, (i == 1 ? 9.f : i == 2 ? -7.f : 0.f), 0);
        s.vel = dir * speed;
        s.yaw = std::atan2(dir.x, dir.z);
        s.phase = particles.rng.range(0.f, TAU);
        s.cine = cine;
        ships.push_back(s);
    }
    AGR_LOG("fleet: %d ship(s) at %.0f %.0f %.0f", n, from.x, from.y, from.z);
}

void Game::updateFleet(float dt) {
    if (player == NullEntity) return;
    Character& c = pc();
    riftAgitT = std::max(0.f, riftAgitT - dt * 0.4f);
    // ---- the first arrival: a short cinematic, once, about five minutes into the game, outdoors and calm
    if (!storyFlags.count("fleet_arrival") && storyFlags.count("prologue_seen") && !cine.active && !dungeon.active && !amber && menu == Menu::None
        && playSeconds > 300.f && bossEnt == NullEntity && comboHitT <= 0.f && c.grounded && !c.dead) startFleetArrival();
    // ---- now and then, after that: a group crosses the sky
    if (storyFlags.count("fleet_arrival") && !cine.active && !dungeon.active && !amber) {
        fleetTimer -= dt;
        if (fleetTimer <= 0.f) {
            fleetTimer = particles.rng.range(70.f, 160.f);
            float a = particles.rng.range(0.f, TAU);
            vec3 dir{std::cos(a), 0, std::sin(a)};
            vec3 side{-dir.z, 0, dir.x};
            vec3 from = c.pos - dir * 520.f + side * particles.rng.range(-90.f, 90.f);   // they pass within sight (the far sky haze hides what is beyond ~250 m)
            from.y = c.pos.y + particles.rng.range(55.f, 95.f);
            int n = particles.rng.f() < 0.35f ? 1 : (particles.rng.f() < 0.6f ? 2 : 3);
            spawnShips(from, dir, n, particles.rng.range(42.f, 60.f), false);
        }
    }
    // ---- flight: straight on, a slow sway and bank, fire from the engines, the roar near the hero
    for (size_t i = 0; i < ships.size();) {
        Ship& s = ships[i];
        s.t += dt;
        s.pos += s.vel * dt;
        if (s.vel.y < 0.f && s.pos.y < groundAt(s.pos.x, s.pos.z) + 65.f) s.vel.y = 0.f;   // the descent from the breach levels off
        s.pos.y += std::sin(s.t * 0.7f + s.phase) * 0.6f * dt;
        float d = length(s.pos - c.pos);
        if ((s.t > 8.f && d > 1100.f) || s.t > 60.f) { ships[i] = ships.back(); ships.pop_back(); continue; }
        float sh = std::sin(s.t * 0.5f + s.phase);
        s.bank = sh * 0.08f;
        mat4 m = shipMatrix(s);
        // engines: the main nozzle at the stern and the two side pods
        static const vec3 nozzles[3] = {{0.f, 0.22f, -0.48f}, {0.44f, 0.11f, -0.12f}, {-0.44f, 0.11f, -0.12f}};
        vec3 back = normalize(m.transformDir({0, 0, -1}));
        for (int k = 0; k < 3; k++) {
            vec3 n = m.transformPoint(nozzles[k]);
            float L = (k == 0 ? 9.f : 6.f) * (0.85f + 0.15f * std::sin(realTime * 23.f + k + s.phase));
            if (d < 900.f) {
                vfxBeam(n, n + back * L, vec3(1.f, 0.55f, 0.15f), k == 0 ? 1.4f : 0.9f, 0.05f, k == 0 && d < 400.f ? 1.2f : 0.f);
                vfxBeam(n, n + back * L * 0.45f, vec3(1.f, 0.9f, 0.6f), k == 0 ? 0.7f : 0.45f, 0.05f, 0.f);
            }
            if (d < 500.f && particles.rng.f() < dt * 30.f) particles.magicTrail(n + back * particles.rng.range(1.f, L), vec3(1.f, 0.5f + 0.3f * particles.rng.f(), 0.15f), 2.2f);
            if (d < 500.f && particles.rng.f() < dt * 6.f) particles.smoke(n + back * L, 1.6f, 0.4f, vec3(0.35f, 0.33f, 0.32f));
        }
        // the roar: a deep engine drone, louder as they pass over
        s.soundT -= dt;
        if (s.soundT <= 0.f && d < 600.f) {
            s.soundT = 1.1f;
            float vol = clampf(1.2f - d / 500.f, 0.08f, 0.9f);
            play("engine", vol, 0.45f + 0.05f * (i % 3));
            if (d < 250.f && particles.rng.f() < 0.4f) play("thunder", vol * 0.5f, 0.55f);
        }
        ++i;
    }
}

mat4 Game::shipMatrix(const Ship& s) const {
    PropModel* p = shipModel();
    float len = p ? std::max(0.1f, p->bmax.z - p->bmin.z) : 1.f;
    float k = 24.f / len;   // a ship about 24 m long
    return mat4::translate(s.pos) * mat4::rotate(quat::axisAngle({0, 1, 0}, s.yaw)) * mat4::rotate(quat::axisAngle({0, 0, 1}, s.bank)) * mat4::scale(vec3(k));
}

void Game::renderFleet() {
    if (ships.empty() || dungeon.active) return;
    PropModel* P = shipModel();
    if (!P) return;
    if ((!P->mesh || !P->mesh->valid()) && P->data.ensureGeometry()) { P->mesh = std::make_shared<Mesh>(); P->mesh->upload(P->data.verts, P->data.idx); P->data.releaseGeometry(); }
    if (!textureLive(P->tex)) P->data.uploadTexture(P->tex);
    else if (!P->data.etcKey.empty()) P->data.upgradeTexture(P->tex);   // 3.13.0 ETC2 once cached (one stat() while pending)
    for (const Ship& s : ships) {
        DrawItem d; d.mesh = P->mesh.get(); d.model = shipMatrix(s); d.flags = LIT_TEXTURED; d.albedo = P->tex.id; d.castShadow = false;
        renderer.submit(d);
    }
}

// ---- the arrival: the breach trembles, the ships come out of it, cross over the hero and leave into the distance
void Game::startFleetArrival() {
    storyFlags.insert("fleet_arrival");
    Character& c = pc();
    vec2 Rh = normalize(vec2(RIFT_DIR.x, RIFT_DIR.z));
    vec3 eye = c.pos + vec3(-Rh.x * 6.f, 3.f, -Rh.y * 6.f);
    // the path: out of the breach's direction, high, down over the hero, then on and away
    fleetStart = c.pos + vec3(Rh.x, 0, Rh.y) * 430.f; fleetStart.y = c.pos.y + 150.f;
    fleetDir = normalize(c.pos + vec3(0, 60.f, 0) - fleetStart); fleetSpeed = 50.f;
    auto along = [&](float t) { vec3 q = fleetStart + fleetDir * fleetSpeed * t; q.y = std::max(q.y, c.pos.y + 60.f); return q; };
    std::vector<CineShot> s;
    CineShot k;
    k = CineShot(); k.dur = 6.f; k.text = "Ce jour-là, la brèche se mit à trembler.";
    k.from = eye; k.to = eye + vec3(0, 1.f, 0); k.lookFrom = eye + vec3(Rh.x, 0.25f, Rh.y) * 60.f; k.lookTo = eye + vec3(Rh.x, 0.33f, Rh.y) * 60.f;
    k.shake = 0.25f; k.sfx = "thunder"; k.fov = 50.f * DEG; k.fogMul = 0.25f; k.riftFrom = k.riftTo = 1.f; k.riftAgit = true; k.music = "-";
    s.push_back(k);
    k = CineShot(); k.dur = 8.f; k.text = "Et de l'autre monde sortirent des vaisseaux de fer et de feu.";
    k.from = eye; k.to = eye + vec3(Rh.y * 4.f, 2.f, -Rh.x * 4.f); k.lookFrom = along(1.f); k.lookTo = along(7.5f);
    k.fov = 38.f * DEG; k.fogMul = 0.2f; k.riftFrom = k.riftTo = 1.f; k.riftAgit = true; k.fleet = 1; k.shake = 0.1f;
    s.push_back(k);
    k = CineShot(); k.dur = 9.f; k.text = "Ils passèrent au-dessus du royaume sans un regard, et s'en allèrent explorer le monde.";
    vec3 low = c.pos + vec3(Rh.y * 8.f, 1.6f, -Rh.x * 8.f);
    k.from = low; k.to = low + vec3(0, 0.6f, 0); k.lookFrom = along(8.5f); k.lookTo = along(16.f);
    k.fov = 55.f * DEG; k.fogMul = 0.2f; k.riftFrom = k.riftTo = 1.f; k.shake = 0.15f;
    s.push_back(k);
    startShots(s, "fleet");
    unlockLore("vaisseaux", false);
}

void Game::onCinematicShotBegin(const CineShot& k) {
    if (k.riftAgit) riftAgitT = 1.5f;
    if (k.fleet == 1 && player != NullEntity) {
        Character& c = pc();
        spawnShips(fleetStart, fleetDir, 3, fleetSpeed, true);
        vfxSphere(fleetStart, vec3(1.f, 0.9f, 0.6f), vec3(1.f, 0.6f, 0.2f), 18.f, 0.8f, 1, 1.5f);   // the flash where they come through
        play("thunder", 0.9f, 0.6f); addShake(0.4f);
        lightningFlash = std::max(lightningFlash, 0.5f);
    }
}

}  // namespace lk
