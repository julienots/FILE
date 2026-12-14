#include <doctest/doctest.h>

#include <cmath>

#include "agr/physics3d/Combat3D.hpp"
#include "agr/physics3d/Destruction3D.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/physics3d/Traversal3D.hpp"
#include "agr/scene/Components.hpp"

using namespace agr;
using math::Vec3;

namespace {

struct Arena {
    Scene scene;
    Physics3DWorld physics;
    Combat3DSystem combat;
    std::vector<Damage3DEvent> events;
    float hitstop = 0.0f;
    Arena() {
        registerPhysics3DComponents();
        const auto g = scene.createEntity("Ground");
        scene.registry().get<TransformComponent>(g).position = {0, -0.5f, 0};
        scene.registry().emplace<RigidBodyComponent>(g).type = BodyType3D::Static;
        scene.registry().emplace<ColliderComponent>(g).size = {60, 1, 60};
    }
    ecs::Entity character(const char* name, Vec3 pos, i32 team = 0) {
        const auto e = scene.createEntity(name);
        scene.registry().get<TransformComponent>(e).position = pos;
        scene.registry().emplace<CharacterController3DComponent>(e);
        scene.registry().emplace<Health3DComponent>(e).team = team;
        return e;
    }
    void step(int n = 1) {
        for (int i = 0; i < n; ++i) {
            combat.step(scene, physics, nullptr, 1.0f / 60.0f);
            physics.step(scene, 1.0f / 60.0f);
            for (auto& e : combat.takeEvents()) events.push_back(e);
            hitstop = std::max(hitstop, combat.takeHitstop());
            scene.flushDestroyed();
        }
    }
    Health3DComponent& health(ecs::Entity e) { return scene.registry().get<Health3DComponent>(e); }
    Vec3 pos(ecs::Entity e) { return scene.worldMatrix(e).translation(); }
};

} // namespace

TEST_CASE("Combat3D: combo text parsing") {
    const auto steps = parseCombo3D(" jab 8, cross 10 ;heavy kick 25,  sweep ");
    REQUIRE(steps.size() == 4);
    CHECK(steps[0].name == "jab");
    CHECK(steps[0].damage == doctest::Approx(8));
    CHECK(steps[2].name == "heavy kick");
    CHECK(steps[2].damage == doctest::Approx(25));
    CHECK(steps[3].name == "sweep");
    CHECK(steps[3].damage == doctest::Approx(10));
    CHECK(parseCombo3D("").empty());
}

TEST_CASE("Combat3D: a combo chains, knocks back, ends on a finisher, and needs the window") {
    Arena a;
    const auto hero = a.character("Hero", {0, 0, 0}, 1);
    const auto dummy = a.character("Dummy", {0, 0, -1.3f}, 2);
    a.health(dummy).maxHealth = 1000.0f;
    a.health(dummy).invulnerableAfterHit = 0.0f;
    auto& c = a.scene.registry().emplace<Combat3DComponent>(hero);
    c.combo = "jab 8, cross 10, uppercut 20";
    c.autoInput = false;
    a.step(30);
    REQUIRE(a.health(dummy).health == doctest::Approx(1000));

    c.attack = true;
    a.step(2);
    CHECK(c.step == 1);
    CHECK(c.phase == AttackPhase3D::Windup);
    // A press during the swing is buffered and chains as soon as it ends.
    a.step(8);
    c.attack = true;
    a.step(12);
    CHECK(a.health(dummy).health == doctest::Approx(992));
    CHECK(a.hitstop > 0.0f);
    a.step(10);
    CHECK(c.step == 2);
    a.step(20);
    CHECK(a.health(dummy).health == doctest::Approx(982));
    // Third press inside the window: the finisher (x1.8) launches.
    c.attack = true;
    const float zBefore = a.pos(dummy).z;
    a.step(12);
    CHECK(c.step == 3);
    CHECK(a.health(dummy).health == doctest::Approx(982 - 20 * 1.8f));
    a.step(4);
    CHECK(a.pos(dummy).z < zBefore - 0.05f);           // pushed away from the hero (-Z)
    CHECK(a.physics.velocity(dummy)->y > 0.5f);        // launched
    a.step(60);
    CHECK(c.step == 0);                                 // combo over
    CHECK(c.hitsLanded == 3);
    // Each swing hits a target once.
    int landed = 0;
    for (const auto& e : a.events) landed += e.blocked ? 0 : 1;
    CHECK(landed == 3);

    // Too late for the window: back to the first step.
    c.attack = true;
    a.step(30);
    c.attack = true;
    a.step(2);
    CHECK(c.step == 2);
    a.step(90);
    c.attack = true;
    a.step(2);
    CHECK(c.step == 1);
}

TEST_CASE("Combat3D: i-frames, dash dodge, friendly fire, armor and death") {
    Arena a;
    const auto hero = a.character("Hero", {0, 0, 0}, 1);
    const auto ally = a.character("Ally", {4, 0, 0}, 1);
    const auto foe = a.character("Foe", {-4, 0, 0}, 2);
    a.step(10);

    DamageInfo3D hit;
    hit.attacker = hero;
    hit.amount = 30.0f;
    hit.target = ally;
    CHECK(applyDamage3D(a.scene, &a.physics, hit).blocked);  // same team
    CHECK(a.health(ally).health == doctest::Approx(100));

    hit.target = foe;
    auto ev = applyDamage3D(a.scene, &a.physics, hit);
    CHECK_FALSE(ev.blocked);
    CHECK(ev.amount == doctest::Approx(30));
    CHECK(applyDamage3D(a.scene, &a.physics, hit).blocked);  // i-frames
    a.step(20);
    a.health(foe).armor = 5.0f;
    ev = applyDamage3D(a.scene, &a.physics, hit);
    CHECK(ev.amount == doctest::Approx(25));
    CHECK(a.health(foe).health == doctest::Approx(45));

    // A dash (Traversal3D invulnerable) dodges.
    a.step(20);
    a.scene.registry().emplace<Traversal3DComponent>(foe).invulnerable = true;
    CHECK(applyDamage3D(a.scene, &a.physics, hit).blocked);
    a.scene.registry().get<Traversal3DComponent>(foe).invulnerable = false;

    // Death without a ragdoll deactivates.
    a.health(foe).onDeath = DeathMode3D::Ragdoll;
    hit.amount = 500.0f;
    ev = applyDamage3D(a.scene, &a.physics, hit);
    CHECK(ev.killed);
    CHECK(ev.amount == doctest::Approx(45));
    CHECK(a.health(foe).dead);
    CHECK_FALSE(a.scene.registry().get<StateComponent>(foe).active);
    CHECK(applyDamage3D(a.scene, &a.physics, hit).blocked);  // already dead

    // Regeneration after the delay.
    a.health(hero).health = 50.0f;
    a.health(hero).regenPerSecond = 30.0f;
    a.health(hero).regenDelay = 0.5f;
    a.health(hero).sinceDamage = 0.0f;  // just hit: waits 0.5 s, then 0.5 s of regeneration
    a.step(60);
    CHECK(a.health(hero).health == doctest::Approx(65).epsilon(0.05));
}

TEST_CASE("Combat3D: hitboxes for traps and projectiles, destructibles take damage") {
    Arena a;
    const auto hero = a.character("Hero", {0, 0, 0});
    a.health(hero).invulnerableAfterHit = 0.0f;
    const auto spikes = a.scene.createEntity("Spikes");
    a.scene.registry().get<TransformComponent>(spikes).position = {0, 0.3f, 0};
    auto& hb = a.scene.registry().emplace<Hitbox3DComponent>(spikes);
    hb.radius = 0.6f;
    hb.damage = 10.0f;
    hb.rehit = 0.5f;
    a.step(60);  // one second inside the spikes: hit at 0, 0.5 (and maybe at the very end)
    const float h = a.health(hero).health;
    CHECK(h <= 80.0f);
    CHECK(h >= 70.0f);
    hb.active = false;
    a.step(60);
    CHECK(a.health(hero).health == doctest::Approx(h));

    // A projectile vanishes on its first hit and credits its owner.
    const auto shooter = a.character("Shooter", {10, 0, 0});
    const auto arrow = a.scene.createEntity("Arrow");
    a.scene.registry().get<TransformComponent>(arrow).position = {0.3f, 1.0f, 0};
    auto& ab = a.scene.registry().emplace<Hitbox3DComponent>(arrow);
    ab.destroyOnHit = true;
    ab.damage = 15.0f;
    ab.owner = shooter;
    a.events.clear();
    a.step(2);
    CHECK_FALSE(a.scene.valid(arrow));
    REQUIRE_FALSE(a.events.empty());
    CHECK(a.events.front().attacker == shooter);
    CHECK(a.health(hero).lastAttacker == shooter);

    // A crate with Destructible3D health only.
    const auto crate = a.scene.createEntity("Crate");
    a.scene.registry().get<TransformComponent>(crate).position = {-5, 0.5f, 0};
    a.scene.registry().emplace<RigidBodyComponent>(crate).type = BodyType3D::Dynamic;
    a.scene.registry().emplace<ColliderComponent>(crate);
    a.scene.registry().emplace<Destructible3DComponent>(crate).maxHealth = 30.0f;
    a.step(5);
    DamageInfo3D hit;
    hit.attacker = hero;
    hit.target = crate;
    hit.amount = 12.0f;
    hit.direction = {-1, 0, 0};
    hit.knockback = 2.0f;
    CHECK(applyDamage3D(a.scene, &a.physics, hit).amount == doctest::Approx(12));
    CHECK(a.scene.registry().get<Destructible3DComponent>(crate).health == doctest::Approx(18));
    a.step(5);
    CHECK(a.physics.velocity(crate)->x < -0.5f);  // knocked
    hit.amount = 40.0f;
    CHECK(applyDamage3D(a.scene, &a.physics, hit).killed);
}
