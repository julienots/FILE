#include <doctest/doctest.h>

#include <cmath>
#include <map>

#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/physics3d/Ragdoll3D.hpp"
#include "agr/render/RenderComponents.hpp"

using namespace agr;
using math::Vec3;

namespace {

/// A Mixamo-style skeleton (facing -Z, arms down at 60°) with an "animation" that keeps the rest pose.
struct Rig {
    Scene scene;
    Physics3DWorld physics;
    ecs::Entity root;
    std::map<std::string, ecs::Entity> bones;
    std::vector<std::pair<ecs::Entity, TransformComponent>> rest;

    Rig() {
        registerRenderComponents();
        registerPhysics3DComponents();
        registerRagdoll3DComponents();
        const auto ground = scene.createEntity("Ground");
        scene.registry().get<TransformComponent>(ground).position = {0, -0.5f, 0};
        scene.registry().emplace<RigidBodyComponent>(ground).type = BodyType3D::Static;
        scene.registry().emplace<ColliderComponent>(ground).size = {40, 1, 40};
        root = scene.createEntity("Hero");
        auto bone = [&](const std::string& name, const std::string& parent, Vec3 world) {
            const ecs::Entity p = parent.empty() ? root : bones.at(parent);
            const auto e = scene.createEntity("mixamorig:" + name, p);
            const Vec3 pw = scene.worldMatrix(p).translation();
            scene.registry().get<TransformComponent>(e).position = world - pw;
            bones[name] = e;
        };
        bone("Hips", "", {0, 1.0f, 0});
        bone("Spine", "Hips", {0, 1.1f, 0});
        bone("Spine1", "Spine", {0, 1.24f, 0});
        bone("Spine2", "Spine1", {0, 1.37f, 0});
        bone("Neck", "Spine2", {0, 1.5f, 0});
        bone("Head", "Neck", {0, 1.58f, 0});
        bone("HeadTop_End", "Head", {0, 1.78f, 0});
        for (int s = 0; s < 2; ++s) {
            const float x = s == 0 ? -1.0f : 1.0f;
            const std::string L = s == 0 ? "Left" : "Right";
            bone(L + "Shoulder", "Spine2", {0.07f * x, 1.44f, 0});
            bone(L + "Arm", L + "Shoulder", {0.18f * x, 1.42f, 0});
            bone(L + "ForeArm", L + "Arm", {0.33f * x, 1.16f, 0});
            bone(L + "Hand", L + "ForeArm", {0.46f * x, 0.94f, 0});
            bone(L + "UpLeg", "Hips", {0.1f * x, 0.94f, 0});
            bone(L + "Leg", L + "UpLeg", {0.1f * x, 0.52f, 0});
            bone(L + "Foot", L + "Leg", {0.1f * x, 0.09f, 0});
            bone(L + "ToeBase", L + "Foot", {0.1f * x, 0.02f, -0.12f});
        }
        for (auto& [n, e] : bones) rest.emplace_back(e, scene.registry().get<TransformComponent>(e));
    }
    Ragdoll3DComponent& rd() { return scene.registry().get<Ragdoll3DComponent>(root); }
    Vec3 pos(const std::string& bone) { return scene.worldMatrix(bones.at(bone)).translation(); }
    /// One frame: physics step, then "animation" (rest pose) and the ragdoll's bone pass.
    void frame(int n = 1) {
        for (int i = 0; i < n; ++i) {
            stepRagdolls3D(scene, physics, 1.0f / 60.0f);
            physics.step(scene, 1.0f / 60.0f);
            for (auto& [e, t] : rest) scene.registry().get<TransformComponent>(e) = t;
            poseRagdollBones3D(scene, 1.0f / 60.0f);
        }
    }
    ecs::Entity part(const std::string& role) {
        ecs::Entity p;
        scene.registry().view<RagdollPartComponent3D>().each([&](ecs::Entity e, RagdollPartComponent3D&) {
            if (scene.nameOf(e) == "Hero.Ragdoll." + role) p = e;
        });
        return p;
    }
    /// Bend of a hinge (radians), positive = the natural way.
    float signedBend(const std::string& upper, const std::string& lower, const std::string& end, const std::string& role) {
        const Vec3 a = math::normalize(pos(lower) - pos(upper)), b = math::normalize(pos(end) - pos(lower));
        const ecs::Entity p = part(role);
        const auto& j = scene.registry().get<Joint3DComponent>(p);
        const Vec3 axis = math::normalize(scene.worldMatrix(p).transformVector(j.axis));
        return std::atan2(math::dot(math::cross(a, b), axis), math::dot(a, b));
    }
};

}  // namespace

TEST_SUITE("ragdoll") {

TEST_CASE("builds 12 parts from a Mixamo skeleton with masses, joints and kinematic hit boxes") {
    Rig r;
    auto& rd = r.scene.registry().emplace<Ragdoll3DComponent>(r.root);
    std::string report;
    REQUIRE(buildRagdoll3D(r.scene, r.root, rd, &report));
    INFO(report);
    CHECK(rd.partCount == 12);
    float mass = 0.0f;
    int joints = 0, hinges = 0;
    r.scene.registry().view<RagdollPartComponent3D>().each([&](ecs::Entity e, RagdollPartComponent3D& tag) {
        CHECK(tag.owner == r.root);
        mass += r.scene.registry().get<RigidBodyComponent>(e).mass;
        CHECK(r.scene.registry().get<RigidBodyComponent>(e).type == BodyType3D::Kinematic);
        if (const auto* j = r.scene.registry().tryGet<Joint3DComponent>(e)) {
            ++joints;
            if (j->type == JointType3D::Hinge) ++hinges;
        }
    });
    CHECK(mass == doctest::Approx(70.0f));
    CHECK(joints == 11);
    CHECK(hinges == 4);  // knees and elbows
    // Animated: the parts follow the bones (hit boxes), the bones keep the animation.
    r.frame(10);
    CHECK(r.pos("Hips").y == doctest::Approx(1.0f));
    const auto hit = r.physics.raycast({0, 1.3f, -3}, {0, 0, 1}, 10.0f);
    REQUIRE(hit);
    CHECK(r.scene.registry().tryGet<RagdollPartComponent3D>(hit->entity));
    // Incomplete skeleton: refused with a report.
    Scene empty;
    const auto blob = empty.createEntity("Blob");
    Ragdoll3DComponent none;
    std::string why;
    CHECK_FALSE(buildRagdoll3D(empty, blob, none, &why));
    CHECK(why.find("incomplet") != std::string::npos);
}

TEST_CASE("limp ragdoll: falls, rests on the ground, joints hold, knees and elbows never bend backward") {
    Rig r;
    auto& rd = r.scene.registry().emplace<Ragdoll3DComponent>(r.root);
    rd.mode = static_cast<i32>(RagdollMode3D::Ragdoll);
    r.frame();
    r.rd().hitImpulse = {0, 0, 60};  // shoved backward at the chest
    r.rd().hitPoint = r.pos("Spine2");
    float worstKnee = 10.0f, worstElbow = 10.0f;
    for (int i = 0; i < 300; ++i) {
        r.frame();
        for (int s = 0; s < 2; ++s) {
            const std::string L = s == 0 ? "Left" : "Right", tag = s == 0 ? ".L" : ".R";
            worstKnee = std::min(worstKnee, r.signedBend(L + "UpLeg", L + "Leg", L + "Foot", "shin" + tag));
            worstElbow = std::min(worstElbow, r.signedBend(L + "Arm", L + "ForeArm", L + "Hand", "forearm" + tag));
        }
    }
    CHECK(r.pos("Hips").y < 0.45f);  // on the ground
    CHECK(r.pos("Hips").z > 0.2f);   // fell backward, where it was pushed
    CHECK(r.rd().settled);
    CHECK(r.rd().faceUp);
    CHECK(worstKnee > -0.15f);
    CHECK(worstElbow > -0.15f);
    // Bones stay attached: segment lengths as in the skeleton.
    CHECK(math::length(r.pos("LeftLeg") - r.pos("LeftUpLeg")) == doctest::Approx(0.42f).epsilon(0.08));
    CHECK(math::length(r.pos("RightFoot") - r.pos("RightLeg")) == doctest::Approx(0.43f).epsilon(0.08));
    CHECK(math::length(r.pos("Head") - r.pos("Hips")) < 0.75f);
    // Nothing went through the floor.
    r.scene.registry().view<RagdollPartComponent3D>().each([&](ecs::Entity e, RagdollPartComponent3D&) {
        CHECK(r.scene.worldMatrix(e).translation().y > -0.02f);
    });
}

TEST_CASE("active ragdoll stands with the animation, staggers when hit, recovers; gets back up after a fall") {
    Rig r;
    auto& rd = r.scene.registry().emplace<Ragdoll3DComponent>(r.root);
    rd.mode = static_cast<i32>(RagdollMode3D::Powered);
    rd.strength = 0.9f;
    r.frame(120);
    CHECK(r.pos("Hips").y == doctest::Approx(1.0f).epsilon(0.04));
    CHECK(r.pos("Head").y == doctest::Approx(1.58f).epsilon(0.04));
    r.rd().hitImpulse = {0, 0, 25};
    r.rd().hitPoint = r.pos("Head");
    float maxLean = 0.0f;
    for (int i = 0; i < 30; ++i) {
        r.frame();
        maxLean = std::max(maxLean, r.pos("Head").z);
    }
    CHECK(maxLean > 0.08f);  // visibly rocked back
    r.frame(90);
    CHECK(std::fabs(r.pos("Head").z) < 0.04f);
    CHECK(r.pos("Head").y == doctest::Approx(1.58f).epsilon(0.04));

    // An animated character hit: staggers in Powered mode, then returns to Animated by itself.
    Rig a;
    auto& ad = a.scene.registry().emplace<Ragdoll3DComponent>(a.root);
    ad.hitRecover = 0.5f;
    a.frame(5);
    a.rd().hitImpulse = {8, 0, 0};
    a.rd().hitPoint = a.pos("Spine2");
    a.frame(2);
    CHECK(a.rd().mode == static_cast<i32>(RagdollMode3D::Powered));
    a.frame(60);
    CHECK(a.rd().mode == static_cast<i32>(RagdollMode3D::Animated));
    a.frame(40);
    CHECK(std::fabs(a.pos("Head").x) < 0.01f);

    // Knocked down, gets back up where it lies and blends back to the animation.
    Rig g;
    auto& gd = g.scene.registry().emplace<Ragdoll3DComponent>(g.root);
    gd.autoGetUp = true;
    gd.getUpDelay = 0.8f;
    gd.blendTime = 0.3f;
    gd.mode = static_cast<i32>(RagdollMode3D::Ragdoll);
    g.frame();
    g.rd().hitImpulse = {0, 0, 60};
    g.rd().hitPoint = g.pos("Spine2");
    bool up = false;
    for (int i = 0; i < 600 && !up; ++i) {
        g.frame();
        up = g.rd().mode == static_cast<i32>(RagdollMode3D::Animated);
    }
    REQUIRE(up);
    g.frame();  // the switch back is applied at the next physics step
    const Vec3 rootAt = g.scene.worldMatrix(g.root).translation();
    CHECK(rootAt.z > 0.2f);  // moved to where the body lay
    CHECK(std::fabs(rootAt.y) < 0.05f);
    g.frame(40);  // blend finished: standing in the rest pose again
    CHECK(g.pos("Hips").y == doctest::Approx(1.0f).epsilon(0.05));
    CHECK(g.pos("Head").y == doctest::Approx(1.58f).epsilon(0.05));
}

}  // TEST_SUITE
