#include <doctest/doctest.h>

#include <cmath>

#include "agr/animation/AnimationSystem.hpp"
#include "agr/animation/ControlRig3D.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Terrain.hpp"

using namespace agr;
using math::Quat;
using math::Vec3;

namespace {

/// A 1.8 m humanoid's legs (Mixamo names): hips at 1 m, ankles 10 cm above the ground, knees
/// slightly forward, plus a spine.
struct Rig {
    Scene scene;
    ecs::Entity root, hips, spine, lThigh, lKnee, lAnkle, rThigh, rKnee, rAnkle;

    Rig() {
        registerTerrainComponents();
        registerControlRigComponents();
        root = scene.createEntity("Hero");
        hips = scene.createEntity("mixamorig:Hips", root);
        pos(hips) = {0, 1.0f, 0};
        spine = scene.createEntity("mixamorig:Spine", hips);
        pos(spine) = {0, 0.12f, 0};
        auto leg = [&](const char* up, const char* mid, const char* foot, float side, ecs::Entity& t, ecs::Entity& k, ecs::Entity& a) {
            t = scene.createEntity(up, hips);
            pos(t) = {side, 0.0f, 0.0f};
            // Props and helper bones listed before the real knee must not be taken for it.
            scene.createEntity("ThighMesh", t);
            scene.createEntity(side > 0 ? "mixamorig:LeftUpLegTwist" : "mixamorig:RightUpLegTwist", t);
            k = scene.createEntity(mid, t);
            pos(k) = {0.0f, -0.45f, 0.03f};
            a = scene.createEntity(foot, k);
            pos(a) = {0.0f, -0.45f, -0.03f};
        };
        leg("mixamorig:LeftUpLeg", "mixamorig:LeftLeg", "mixamorig:LeftFoot", 0.1f, lThigh, lKnee, lAnkle);
        leg("mixamorig:RightUpLeg", "mixamorig:RightLeg", "mixamorig:RightFoot", -0.1f, rThigh, rKnee, rAnkle);
        auto& rig = scene.registry().emplace<ControlRig3DComponent>(root);
        std::string report;
        REQUIRE(autoConfigureControlRig(scene, root, rig, &report));
        CHECK(rig.pelvis == hips);
        CHECK(rig.leftThigh == lThigh);
        CHECK(rig.rightThigh == rThigh);
        CHECK(rig.spine == spine);
        CHECK(rig.leftKnee == lKnee);
        CHECK(rig.rightKnee == rKnee);
        CHECK(rig.leftAnkle == lAnkle);
        CHECK(rig.rightAnkle == rAnkle);
        CHECK(rig.footHeight == doctest::Approx(0.1f).epsilon(0.01));
        CHECK(report.find("Bassin") != std::string::npos);
    }
    Vec3& pos(ecs::Entity e) { return scene.registry().get<TransformComponent>(e).position; }
    Quat& rot(ecs::Entity e) { return scene.registry().get<TransformComponent>(e).rotation; }
    Vec3 world(ecs::Entity e) { return scene.worldMatrix(e).transformPoint(Vec3{}); }
    ControlRig3DComponent& rig() { return scene.registry().get<ControlRig3DComponent>(root); }
    void run(int frames, float dt = 1.0f / 60.0f) {
        for (int i = 0; i < frames; ++i) solveControlRigs(scene, dt);
    }
    float legLength(ecs::Entity t, ecs::Entity k, ecs::Entity a) { return math::length(world(k) - world(t)) + math::length(world(a) - world(k)); }
};

/// Ground made of two heights: x > 0 (left foot) at `left`, else at `right`, optionally sloped.
void stepGround(float left, float right, Vec3 normal = {0, 1, 0}) {
    setControlRigGroundQuery("test", [=](Scene&, Vec3 o, float maxD, Vec3& p, Vec3& n) {
        const float g = o.x > 0.0f ? left : right;
        if (o.y < g || o.y - maxD > g) return false;
        p = {o.x, g, o.z};
        n = math::normalize(normal);
        return true;
    });
}

} // namespace

TEST_SUITE("control rig") {

TEST_CASE("auto-configuration reads Rigify, Unreal and French bone names") {
    registerControlRigComponents();
    const char* names[][7] = {
        {"pelvis", "thigh.L", "shin.L", "foot.L", "thigh.R", "shin.R", "foot.R"},
        {"pelvis", "thigh_l", "calf_l", "foot_l", "thigh_r", "calf_r", "foot_r"},
        {"bassin", "cuisse_g", "genou_g", "pied_g", "cuisse_d", "genou_d", "pied_d"},
    };
    for (const auto& n : names) {
        Scene scene;
        const auto root = scene.createEntity("Perso");
        const auto pelvis = scene.createEntity(n[0], root);
        ecs::Entity bones[6];
        for (int side = 0; side < 2; ++side) {
            bones[side * 3] = scene.createEntity(n[1 + side * 3], pelvis);
            scene.createEntity("thigh_twist_01", bones[side * 3]);
            bones[side * 3 + 1] = scene.createEntity(n[2 + side * 3], bones[side * 3]);
            bones[side * 3 + 2] = scene.createEntity(n[3 + side * 3], bones[side * 3 + 1]);
        }
        ControlRig3DComponent rig;
        CAPTURE(n[1]);
        REQUIRE(autoConfigureControlRig(scene, root, rig));
        CHECK(rig.pelvis == pelvis);
        CHECK(rig.leftThigh == bones[0]);
        CHECK(rig.leftKnee == bones[1]);
        CHECK(rig.leftAnkle == bones[2]);
        CHECK(rig.rightThigh == bones[3]);
        CHECK(rig.rightKnee == bones[4]);
        CHECK(rig.rightAnkle == bones[5]);
    }
}

TEST_CASE("flat ground, standing: the pose is untouched and nothing piles up over time") {
    Rig r;
    stepGround(0.0f, 0.0f);
    const Vec3 la = r.world(r.lAnkle), ra = r.world(r.rAnkle);
    const Quat thigh = r.rot(r.lThigh), knee = r.rot(r.lKnee);
    r.run(240);
    CHECK(math::nearlyEqual(r.world(r.lAnkle), la, 1e-3f));
    CHECK(math::nearlyEqual(r.world(r.rAnkle), ra, 1e-3f));
    CHECK(std::fabs(math::dot(r.rot(r.lThigh), thigh)) > 0.9999f);
    CHECK(std::fabs(math::dot(r.rot(r.lKnee), knee)) > 0.9999f);
    CHECK(r.rig().state.left.contact);
    CHECK(r.rig().state.right.contact);
    CHECK(r.pos(r.hips).y == doctest::Approx(1.0f).epsilon(1e-4));
    setControlRigGroundQuery("test", {});
}

TEST_CASE("uneven ground: a foot steps up on a ledge, the other down into a hole with the pelvis lowered") {
    Rig r;
    const float len = r.legLength(r.lThigh, r.lKnee, r.lAnkle);
    stepGround(0.2f, 0.0f);  // left foot on a 20 cm step
    r.run(120);
    CHECK(r.world(r.lAnkle).y == doctest::Approx(0.3f).epsilon(0.02));
    CHECK(r.world(r.rAnkle).y == doctest::Approx(0.1f).epsilon(0.02));
    CHECK(r.legLength(r.lThigh, r.lKnee, r.lAnkle) == doctest::Approx(len).epsilon(0.002));  // bones never stretch
    CHECK(r.world(r.lKnee).z > r.world(r.lThigh).z);  // knee still bends forward, like the clip
    stepGround(-0.25f, 0.0f);  // left foot in a 25 cm hole: the leg is too short, the hips come down
    r.run(180);
    CHECK(r.world(r.lAnkle).y == doctest::Approx(-0.15f).epsilon(0.03));
    CHECK(r.world(r.hips).y < 0.8f);
    CHECK(r.world(r.rAnkle).y == doctest::Approx(0.1f).epsilon(0.02));  // the other knee bends instead
    CHECK(r.legLength(r.rThigh, r.rKnee, r.rAnkle) == doctest::Approx(len).epsilon(0.002));
    setControlRigGroundQuery("test", {});
}

TEST_CASE("terrain under the feet is found without any physics") {
    Rig r;
    setControlRigGroundQuery("test", {});
    r.rig().groundPlane = false;
    const auto ground = r.scene.createEntity("Ground");
    auto& t = r.scene.registry().emplace<TerrainComponent>(ground);
    t.size = 8.0f;
    t.resolution = 9;
    terrain::ensureData(t);
    for (i32& h : t.heights) h = 150;  // 15 cm high everywhere
    r.run(120);
    CHECK(r.world(r.lAnkle).y == doctest::Approx(0.25f).epsilon(0.02));
    CHECK(r.rig().state.left.groundHit);
}

TEST_CASE("foot locking: a planted foot does not slide while the clip drifts, and releases when lifted") {
    Rig r;
    stepGround(0.0f, 0.0f);
    r.run(10);
    const Vec3 planted = r.world(r.lAnkle);
    // The root walks forward at 0.5 m/s; the clip keeps the feet almost still (3 cm/s of drift,
    // the kind of foot skating a blended or retargeted clip shows).
    const float dt = 1.0f / 60.0f;
    for (int i = 1; i <= 60; ++i) {
        const float tt = static_cast<float>(i) * dt;
        r.pos(r.root).z = 0.5f * tt;
        r.pos(r.hips).z = -0.5f * tt + 0.03f * tt;
        r.run(1, dt);
    }
    CHECK(r.rig().state.left.contact);
    CHECK(math::length(r.world(r.lAnkle) - planted) < 0.004f);  // without the rig: 3 cm of sliding
    // The clip lifts the foot (swing): the lock lets go and the foot follows the clip again.
    for (int i = 0; i < 30; ++i) {
        r.pos(r.lAnkle).y = -0.45f + 0.12f;  // ankle 12 cm higher
        r.run(1, dt);
    }
    CHECK_FALSE(r.rig().state.left.contact);
    CHECK(r.rig().state.left.lockWeight == doctest::Approx(0.0f));
    CHECK(r.world(r.lAnkle).y > 0.2f);
    CHECK(r.rig().state.left.steps >= 1u);
    setControlRigGroundQuery("test", {});
}

TEST_CASE("slope: planted feet tilt to the ground normal, within the limit") {
    Rig r;
    const float slope = 0.35f;  // ~20 degrees
    stepGround(0.0f, 0.0f, {0.0f, std::cos(slope), std::sin(slope)});
    r.run(60);
    const Quat w = [&] {
        Vec3 t, s;
        Quat q;
        math::decompose(r.scene.worldMatrix(r.lAnkle), t, q, s);
        return q;
    }();
    const Vec3 up = w * Vec3{0, 1, 0};
    CHECK(std::acos(std::clamp(up.y, -1.0f, 1.0f)) == doctest::Approx(slope).epsilon(0.05));
    r.rig().maxFootAngle = 0.1f;
    r.run(60);
    Vec3 t, s;
    Quat q;
    math::decompose(r.scene.worldMatrix(r.lAnkle), t, q, s);
    CHECK(std::acos(std::clamp((q * Vec3{0, 1, 0}).y, -1.0f, 1.0f)) <= 0.1f + 1e-3f);
    setControlRigGroundQuery("test", {});
}

TEST_CASE("motion lean: the body leans into acceleration, straightens at constant speed, banks in turns") {
    Rig r;
    stepGround(0.0f, 0.0f);
    r.rig().contactSpeed = 0.0f;  // feet follow the root (no lock) for this test
    const float dt = 1.0f / 60.0f;
    float v = 0.0f, z = 0.0f;
    auto spineUp = [&] {
        Vec3 t, sc;
        Quat q;
        math::decompose(r.scene.worldMatrix(r.spine), t, q, sc);
        return q * Vec3{0, 1, 0};
    };
    auto spineForwardTilt = [&] { return math::dot(spineUp(), r.scene.worldMatrix(r.root).transformVector({0, 0, 1})); };
    for (int i = 0; i < 30; ++i) {  // 3 m/s² forward
        v += 3.0f * dt, z += v * dt;
        r.pos(r.root).z = z;
        r.run(1, dt);
    }
    CHECK(spineForwardTilt() > 0.03f);
    for (int i = 0; i < 120; ++i) {  // constant speed
        z += v * dt;
        r.pos(r.root).z = z;
        r.run(1, dt);
    }
    CHECK(std::fabs(spineForwardTilt()) < 0.01f);
    // Turn left at constant speed: centripetal acceleration toward +x... the body banks inward.
    float yaw = 0.0f;
    Vec3 p = r.pos(r.root);
    for (int i = 0; i < 40; ++i) {
        yaw += 1.2f * dt;
        p = p + Vec3{std::sin(yaw), 0.0f, std::cos(yaw)} * (v * dt);
        r.pos(r.root) = p;
        r.rot(r.root) = Quat::fromAxisAngle({0, 1, 0}, yaw);
        r.run(1, dt);
    }
    const Vec3 up = spineUp();
    const Vec3 right = r.scene.worldMatrix(r.root).transformVector({1, 0, 0});
    CHECK(math::dot(up, right) > 0.01f);  // toward the inside of the turn (+x side when yaw grows)
    // Teleport: no spike, no NaN, locks dropped.
    r.pos(r.root) = {500.0f, 0.0f, 500.0f};
    r.run(1, dt);
    CHECK(std::isfinite(r.world(r.lAnkle).y));
    CHECK(r.rig().state.left.lockWeight == 0.0f);
    setControlRigGroundQuery("test", {});
}

TEST_CASE("spring bones: a tail lags behind a sudden move and settles back") {
    Scene scene;
    registerControlRigComponents();
    const auto body = scene.createEntity("Body");
    const auto t0 = scene.createEntity("Tail0", body);
    const auto t1 = scene.createEntity("Tail1", t0);
    const auto t2 = scene.createEntity("Tail2", t1);
    const auto t3 = scene.createEntity("Tail3", t2);
    for (auto e : {t1, t2, t3}) scene.registry().get<TransformComponent>(e).position = {0.0f, 0.0f, -0.3f};
    auto& sb = scene.registry().emplace<SpringBone3DComponent>(t0);
    sb.boneCount = 3;
    auto tip = [&] { return scene.worldMatrix(t3).transformPoint(Vec3{}); };
    const float dt = 1.0f / 60.0f;
    for (int i = 0; i < 10; ++i) solveSpringBones(scene, dt);
    CHECK(math::nearlyEqual(tip(), Vec3{0.0f, 0.0f, -0.9f}, 1e-3f));
    scene.registry().get<TransformComponent>(body).position.x = 0.5f;  // sudden move to +x
    for (int i = 0; i < 3; ++i) solveSpringBones(scene, dt);
    CHECK(tip().x < 0.5f - 0.02f);  // lags behind
    for (int i = 0; i < 300; ++i) solveSpringBones(scene, dt);
    CHECK(tip().x == doctest::Approx(0.5f).epsilon(0.01));  // settled back
    // Bone lengths kept the whole time.
    CHECK(math::length(scene.worldMatrix(t2).transformPoint(Vec3{}) - tip()) == doctest::Approx(0.3f).epsilon(0.001));
}

TEST_CASE("animation system runs the rigs after the clips") {
    Rig r;
    stepGround(0.2f, 0.0f);
    VirtualFileSystem vfs;
    AnimationSystem anim{vfs};
    for (int i = 0; i < 120; ++i) anim.update(r.scene, 1.0f / 60.0f);
    CHECK(anim.stats().controlRigs == 1u);
    CHECK(r.world(r.lAnkle).y == doctest::Approx(0.3f).epsilon(0.02));
    setControlRigGroundQuery("test", {});
}

} // TEST_SUITE
