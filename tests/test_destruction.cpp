#include <doctest/doctest.h>

#include <cmath>

#include "agr/physics3d/Destruction3D.hpp"
#include "agr/physics3d/Fracture.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/scene/DynamicMesh.hpp"

using namespace agr;
using math::Vec3;

namespace {

struct DWorld {
    Scene scene;
    Physics3DWorld physics;
    Destruction3DSystem destruction;
    std::vector<Destruction3DEvent> broke;
    DWorld() {
        registerRenderComponents();
        registerPhysics3DComponents();
        registerDestruction3DComponents();
    }
    ecs::Entity box(const char* name, Vec3 pos, Vec3 size, BodyType3D type) {
        const auto e = scene.createEntity(name);
        scene.registry().get<TransformComponent>(e).position = pos;
        scene.registry().emplace<RigidBodyComponent>(e).type = type;
        scene.registry().emplace<ColliderComponent>(e).size = size;
        return e;
    }
    void step(int n = 1) {
        for (int i = 0; i < n; ++i) {
            destruction.beforeStep(scene, physics, 1.0f / 60.0f, broke);
            physics.step(scene, 1.0f / 60.0f);
            destruction.afterStep(scene, physics, physics.events(), broke);
        }
    }
    std::vector<ecs::Entity> debris() {
        std::vector<ecs::Entity> out;
        scene.registry().view<Debris3DComponent>().each([&](ecs::Entity e, Debris3DComponent&) { out.push_back(e); });
        return out;
    }
    float debrisVolume() {
        float v = 0.0f;
        for (ecs::Entity e : debris()) {
            const auto& dm = scene.registry().get<DynamicMeshComponent>(e);
            v += meshVolume(FractureMesh{dm.positions, {}, dm.indices});
        }
        return v;
    }
};

}  // namespace

TEST_SUITE("destruction") {

TEST_CASE("a fast ball breaks a crate into convex bodies; a slow one does not") {
    DWorld w;
    w.box("Ground", {0, -0.5f, 0}, {40, 1, 40}, BodyType3D::Static);
    const auto crate = w.box("Crate", {0, 1.0f, 0}, {1, 1, 1}, BodyType3D::Static);
    w.scene.registry().get<TransformComponent>(crate).scale = {2, 2, 2};  // the 1 m cube mesh, 2 m wide
    auto& d = w.scene.registry().emplace<Destructible3DComponent>(crate);
    d.pieces = 16;
    d.breakSpeed = 6.0f;
    w.scene.registry().emplace<MeshRendererComponent>(crate).color = {0.6f, 0.4f, 0.2f, 1.0f};
    w.scene.registry().get<MeshRendererComponent>(crate).model.clear();
    const auto ball = w.box("Ball", {-4, 1.0f, 0}, {0.5f, 0.5f, 0.5f}, BodyType3D::Dynamic);
    w.scene.registry().get<ColliderComponent>(ball).shape = ColliderShape3D::Sphere;
    w.scene.registry().get<ColliderComponent>(ball).radius = 0.25f;
    w.step();
    w.physics.setVelocity(ball, {3, 0, 0});  // slow
    w.step(90);
    CHECK_FALSE(w.scene.registry().get<Destructible3DComponent>(crate).broken);
    w.scene.registry().get<TransformComponent>(ball).position = {-4, 1.0f, 0};
    w.step();
    w.physics.setVelocity(ball, {20, 0, 0});
    w.step(30);
    REQUIRE(w.scene.registry().get<Destructible3DComponent>(crate).broken);
    CHECK_FALSE(w.scene.isActiveInHierarchy(crate));
    REQUIRE(w.broke.size() == 1);
    CHECK(w.broke[0].entity == crate);
    CHECK(w.broke[0].point.x < -0.8f);  // the side that was hit
    const auto pieces = w.debris();
    CHECK(pieces.size() == 16);
    // The pieces carry the crate's volume (shrunk 0.5% each axis), its look, and are dynamic convex bodies.
    CHECK(w.debrisVolume() == doctest::Approx(8.0f * std::pow(0.995f, 3.0f)).epsilon(0.01));
    for (ecs::Entity p : pieces) {
        CHECK(w.scene.registry().get<ColliderComponent>(p).shape == ColliderShape3D::Convex);
        CHECK(w.scene.registry().get<MeshRendererComponent>(p).color.x == doctest::Approx(0.6f));
        CHECK(w.physics.hasBody(p));
    }
    // They fly away from the impact, then settle on the ground (none falls through).
    w.step(240);
    int beyond = 0;
    for (ecs::Entity p : pieces) {
        const Vec3 pos = w.scene.registry().get<TransformComponent>(p).position;
        CHECK(pos.y > -0.2f);
        if (pos.x > 0.5f) ++beyond;
    }
    CHECK(beyond >= 4);
}

TEST_CASE("health, scripted breaks, debris lifetime and fade") {
    DWorld w;
    w.box("Ground", {0, -0.5f, 0}, {40, 1, 40}, BodyType3D::Static);
    const auto pillar = w.box("Pillar", {0, 2.0f, 0}, {1, 4, 1}, BodyType3D::Static);
    auto& d = w.scene.registry().emplace<Destructible3DComponent>(pillar);
    d.maxHealth = 50.0f;
    d.pieces = 6;
    d.debrisLifetime = 1.0f;
    d.debrisFade = 0.5f;
    w.step();
    CHECK(d.health == doctest::Approx(50.0f));
    d.health -= 30.0f;
    w.step();
    CHECK_FALSE(d.broken);
    d.health -= 30.0f;
    w.step();
    CHECK(w.scene.registry().get<Destructible3DComponent>(pillar).broken);
    CHECK(w.debris().size() == 6);
    w.step(60 + 10);  // into the fade: smaller
    const auto ds = w.debris();
    REQUIRE_FALSE(ds.empty());
    CHECK(w.scene.registry().get<TransformComponent>(ds[0]).scale.x < 0.9f);
    w.step(40);
    CHECK(w.debris().empty());

    const auto vase = w.box("Vase", {5, 0.5f, 0}, {0.5f, 1, 0.5f}, BodyType3D::Static);
    auto& v = w.scene.registry().emplace<Destructible3DComponent>(vase);
    v.pieces = 5;
    v.breakNow = true;
    v.breakPoint = {5, 1.0f, 0};
    w.step();
    CHECK(v.broken);
    CHECK(w.broke.back().point.y == doctest::Approx(1.0f));
}

TEST_CASE("a falling dynamic destructible breaks on the ground with its scale baked into the pieces") {
    DWorld w;
    w.box("Ground", {0, -0.5f, 0}, {40, 1, 40}, BodyType3D::Static);
    const auto pot = w.box("Pot", {0, 8.0f, 0}, {1, 1, 1}, BodyType3D::Dynamic);
    w.scene.registry().get<TransformComponent>(pot).scale = {2.0f, 1.0f, 1.0f};
    auto& mr = w.scene.registry().emplace<MeshRendererComponent>(pot);
    mr.mesh = PrimitiveMesh::Sphere;
    auto& d = w.scene.registry().emplace<Destructible3DComponent>(pot);
    d.pieces = 10;
    d.breakSpeed = 8.0f;
    w.step(120);
    REQUIRE(d.broken);
    const auto pieces = w.debris();
    REQUIRE(pieces.size() >= 8);
    float minX = 1e9f, maxX = -1e9f;
    for (ecs::Entity p : pieces) {
        const auto& dm = w.scene.registry().get<DynamicMeshComponent>(p);
        const Vec3 c = w.scene.registry().get<TransformComponent>(p).position;
        CHECK(dm.uvs.size() == dm.positions.size());
        for (const Vec3& q : dm.positions) {
            minX = std::min(minX, c.x + q.x);
            maxX = std::max(maxX, c.x + q.x);
        }
    }
    CHECK(maxX - minX > 1.6f);  // the 2x stretched sphere (pieces have scattered a little)
}

}  // TEST_SUITE
