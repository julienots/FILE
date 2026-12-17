// LOST KINGDOM — 3.10.7 the Lumi: little spirits hidden all over the kingdom.
//
// When Aldric broke the Crown-Mother, the light of the six jewels burst into sparks. Most went out. Some did not:
// they became the Lumi, shy, playful, hiding in the land and waiting for someone who carries the mark. Each one
// found joins the hero; every five give his body a little more breath (stamina).
//
// Three kinds of hiding places (the joy of exploration-first adventures: something to find behind every curiosity):
//   0 a mossy boulder a bit too round, alone in a meadow: lift it
//   1 a wisp floating above the grass: it flees when you come near, three times, then lets itself be caught
//   2 a glimmer on a summit (the highest point of a hill or a peak): climb up there
// Positions are planned once, deterministically (the same in every game); what was found is saved as story flags.
#include "Game.h"
#include "../engine/core/Platform.h"

namespace lk {

static const vec3 LUMI_COL{0.75f, 1.f, 0.55f};

int Game::lumiFound() const {
    int n = 0;
    for (int i = 0; i < (int)lumiSpots.size(); i++) if (storyFlags.count("lumi_" + std::to_string(i))) n++;
    return n;
}

void Game::planLumi() {
    lumiSpots.clear(); lumiState.clear();
    Rng r(0x1A31u);
    const Poi* bp = world.poiById("brindlemere");
    vec2 home = bp ? bp->pos : vec2(1480, 1620);
    auto okGround = [&](vec2 p) {
        if (p.x < 40 || p.y < 40 || p.x > WORLD_SIZE - 40 || p.y > WORLD_SIZE - 40) return false;
        float wl = world.waterLevel(p.x, p.y);
        float h = world.groundHeight(p.x, p.y);
        if (wl > -1e8f && h < wl + 0.5f) return false;
        for (const Poi& q : world.pois) if (length(q.pos - p) < q.radius + 12.f) return false;   // never inside a place
        float sx = world.groundHeight(p.x + 2, p.y) - world.groundHeight(p.x - 2, p.y), sz = world.groundHeight(p.x, p.y + 2) - world.groundHeight(p.x, p.y - 2);
        return std::sqrt(sx * sx + sz * sz) < 2.2f;   // not on a cliff
    };
    int tries = 0;
    while ((int)lumiSpots.size() < LUMI_TOTAL && tries < 20000) {
        tries++;
        // a third of them around the first village (found early), the rest anywhere on land
        vec2 p = (int)lumiSpots.size() < 30 ? home + r.inDisk() * 650.f : vec2(r.range(60.f, WORLD_SIZE - 60.f), r.range(60.f, WORLD_SIZE - 60.f));
        if (!okGround(p)) continue;
        bool tooClose = false;
        for (const vec4& s : lumiSpots) if (length(vec2(s.x, s.z) - p) < 60.f) { tooClose = true; break; }
        if (tooClose) continue;
        int type = r.irange(0, 2);
        if (type == 2) {   // climb to the highest point around
            vec2 best = p; float bh = world.groundHeight(p.x, p.y);
            for (int j = -6; j <= 6; j++) for (int i = -6; i <= 6; i++) {
                vec2 q = p + vec2(i * 8.f, j * 8.f);
                float h = world.groundHeight(q.x, q.y);
                if (h > bh) { bh = h; best = q; }
            }
            float around = 0; for (int k = 0; k < 8; k++) { vec2 q = best + vec2(std::cos(k * 0.785f), std::sin(k * 0.785f)) * 40.f; around += world.groundHeight(q.x, q.y); }
            around /= 8.f;
            float wl = world.waterLevel(best.x, best.y);
            if (bh - around < 7.f || (wl > -1e8f && bh < wl + 0.5f)) type = 0; else p = best;
        }
        lumiSpots.push_back(vec4(p.x, world.groundHeight(p.x, p.y), p.y, (float)type));
    }
    lumiState.assign(lumiSpots.size(), LumiState{});
    for (int i = 0; i < (int)lumiSpots.size(); i++) { lumiState[i].pos = vec3(lumiSpots[i].x, lumiSpots[i].y, lumiSpots[i].z); lumiState[i].from = lumiState[i].to = lumiState[i].pos; }
    // the boulders are interactive
    for (Entity e : lumiEnts) if (reg.valid(e)) reg.destroy(e);
    lumiEnts.clear();
    for (int i = 0; i < (int)lumiSpots.size(); i++) {
        if ((int)lumiSpots[i].w != 0) continue;
        Entity e = reg.create();
        reg.add<AmberSpot>(e, AmberSpot{2, i, lumiState[i].pos});
        Interact it; it.kind = InterKind::Amber; it.radius = 2.4f; it.text = "Soulever la pierre";
        reg.add<Interact>(e, it);
        lumiEnts.push_back(e);
    }
    AGR_LOG("lumi: %zu planned (%d tries)", lumiSpots.size(), tries);
}

void Game::findLumi(int i) {
    std::string flag = "lumi_" + std::to_string(i);
    if (i < 0 || i >= (int)lumiSpots.size() || storyFlags.count(flag)) return;
    storyFlags.insert(flag);
    vec3 p = lumiState[i].pos + vec3(0, 1.1f, 0);
    lumiState[i].popT = 2.4f;
    particles.magicBurst(p, LUMI_COL, 1.5f, 40);
    particles.shockwave(lumiState[i].pos, LUMI_COL, 3.f);
    play("secret", 0.9f);
    static const char* lines[] = {"Hihi ! Tu m'as trouvé !", "Oh ! Encore toi !", "Tu as des yeux de chouette !", "Zut, j'étais si bien caché…", "Tu sens la Couronne, toi."};
    floatText(p + vec3(0, 1.f, 0), lines[i % 5], LUMI_COL, 22);
    int n = lumiFound();
    char b[96]; snprintf(b, sizeof b, "Lumi trouvé ! %d / %d", n, (int)lumiSpots.size());
    notify(b, LUMI_COL, "i_star");
    gainXp(30); gold += 10;
    if (n == 1) unlockLore("lumi", true);
    if (n % 5 == 0) { recomputeStats(); stamina = maxStamina; char c2[96]; snprintf(c2, sizeof c2, "%d Lumi : ton souffle s'allonge (+8 endurance max)", n); notify(c2, LUMI_COL, "i_star"); }
    AGR_LOG("lumi %d found (%d / %zu)", i, n, lumiSpots.size());
}

void Game::updateLumi(float dt) {
    if (player == NullEntity || dungeon.active) return;
    if (lumiSpots.empty()) planLumi();
    Character& c = pc();
    for (int i = 0; i < (int)lumiSpots.size(); i++) {
        LumiState& s = lumiState[i];
        if (s.popT > 0) {   // the little spirit dances up and fades
            s.popT -= dt;
            vec3 q = s.pos + vec3(std::sin(s.popT * 9.f) * 0.3f, 1.2f + (2.4f - s.popT) * 0.9f, std::cos(s.popT * 9.f) * 0.3f);
            if (particles.rng.f() < dt * 40.f) particles.magicTrail(q, LUMI_COL, 0.7f);
            continue;
        }
        if (storyFlags.count("lumi_" + std::to_string(i))) continue;
        float d = distXZ(s.pos, camFocus);
        if (d > 80.f) continue;
        int type = (int)lumiSpots[i].w;
        if (type == 1) {
            // the wisp: drifts, flees three times, then can be caught
            if (s.moveT < 1.f) { s.moveT = std::min(1.f, s.moveT + dt / 0.7f); float u = s.moveT * s.moveT * (3.f - 2.f * s.moveT); s.pos = lerp(s.from, s.to, u); }
            float dp = distXZ(s.pos, c.pos);
            if (s.hops < 3 && dp < 7.f && s.moveT >= 1.f) {
                vec3 away = normalize(vec3(s.pos.x - c.pos.x + 0.01f, 0, s.pos.z - c.pos.z));
                float a = particles.rng.range(-0.9f, 0.9f);
                vec3 dir{away.x * std::cos(a) - away.z * std::sin(a), 0, away.x * std::sin(a) + away.z * std::cos(a)};
                vec3 t = s.pos + dir * 11.f; t.y = groundAt(t.x, t.z);
                float wl = waterAt(t.x, t.z);
                if (wl > -1e8f && t.y < wl + 0.3f) { t = s.pos - dir * 9.f; t.y = groundAt(t.x, t.z); }
                s.from = s.pos; s.to = t; s.moveT = 0; s.hops++;
                play("whistle", 0.35f, 1.6f + 0.15f * s.hops);
            } else if (s.hops >= 3 && dp < 1.7f) { findLumi(i); continue; }
            vec3 q = s.pos + vec3(0, 1.1f + 0.15f * std::sin(gameTime * 3.f + i), 0);
            if (particles.rng.f() < dt * 30.f) particles.magicTrail(q + vec3(particles.rng.range(-0.1f, 0.1f), particles.rng.range(-0.1f, 0.1f), particles.rng.range(-0.1f, 0.1f)), LUMI_COL, 0.5f);
            if (particles.rng.f() < dt * 4.f) vfxSphere(q, vec3(0.9f, 1.f, 0.7f), LUMI_COL, 0.12f, 0.3f, 1);
        } else if (type == 2) {
            // the summit glimmer: a soft column of motes visible from below
            if (particles.rng.f() < dt * 8.f) particles.magicTrail(s.pos + vec3(particles.rng.range(-0.3f, 0.3f), particles.rng.range(0.2f, 2.5f), particles.rng.range(-0.3f, 0.3f)), LUMI_COL, 0.45f);
            if (distXZ(s.pos, c.pos) < 2.6f && std::fabs(c.pos.y - s.pos.y) < 2.5f) findLumi(i);
        } else {
            // the boulder: now and then a spark escapes from under it
            if (d < 25.f && particles.rng.f() < dt * 1.2f) particles.magicTrail(s.pos + vec3(particles.rng.range(-0.5f, 0.5f), 0.15f, particles.rng.range(-0.5f, 0.5f)), LUMI_COL, 0.35f);
        }
    }
}

void Game::renderLumi() {
    if (lumiSpots.empty() || dungeon.active) return;
    static std::shared_ptr<Mesh> rock;
    if (!rock || !rock->valid()) rock = cachedMesh("lumi_rock", [](MeshBuilder& b) {
        Mat stone(hexColor(0x8a8478), 0.9f), moss(hexColor(0x5e7a3a), 0.95f), dark(hexColor(0x5a5650), 0.9f);
        b.ellipsoid({0, 0.32f, 0}, vec3(0.62f, 0.42f, 0.55f), stone, 14, 10);
        b.ellipsoid({0.05f, 0.58f, -0.02f}, vec3(0.48f, 0.16f, 0.42f), moss, 12, 6);   // a cap of moss
        b.ellipsoid({-0.42f, 0.12f, 0.2f}, vec3(0.2f, 0.14f, 0.18f), dark, 8, 6);
    });
    for (int i = 0; i < (int)lumiSpots.size(); i++) {
        if ((int)lumiSpots[i].w != 0) continue;
        const LumiState& s = lumiState[i];
        bool found = storyFlags.count("lumi_" + std::to_string(i)) > 0;
        if (distXZ(s.pos, camFocus) > 70.f) continue;
        // a lifted boulder lies tipped over beside its hollow
        mat4 m = found ? mat4::translate(s.pos + vec3(0.9f, -0.05f, 0.3f)) * mat4::rotate(quat::axisAngle({0, 0, 1}, 1.2f))
                       : mat4::translate(s.pos + vec3(0, -0.06f, 0)) * mat4::rotate(quat::axisAngle({0, 1, 0}, i * 1.3f));
        DrawItem d; d.mesh = rock.get(); d.model = m; d.castShadow = distXZ(s.pos, camFocus) < 40.f;
        renderer.submit(d);
    }
}

}  // namespace lk
