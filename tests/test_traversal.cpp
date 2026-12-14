#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Physics3DPlugin.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/physics3d/Traversal3D.hpp"
#include "agr/render/RenderComponents.hpp"

using namespace agr;
using math::Vec3;

namespace {

// ---- A tiny world of boxes for the pure motor --------------------------------------------------

struct Box {
    Vec3 min, max;
};

struct MiniWorld {
    std::vector<Box> boxes;
    bool hasWater = false;
    Box water;
    Vec3 flow{0.0f};

    std::optional<TraversalHit3D> raycast(Vec3 o, Vec3 d, float maxDistance) const {
        std::optional<TraversalHit3D> best;
        for (const Box& b : boxes) {
            float tmin = 0.0f, tmax = maxDistance;
            int axis = -1;
            float sign = 0.0f;
            bool miss = false;
            for (int a = 0; a < 3; ++a) {
                const float oa = (&o.x)[a], da = (&d.x)[a], lo = (&b.min.x)[a], hi = (&b.max.x)[a];
                if (std::fabs(da) < 1e-8f) {
                    if (oa < lo || oa > hi) miss = true;
                    continue;
                }
                float t1 = (lo - oa) / da, t2 = (hi - oa) / da;
                float s = -1.0f;
                if (t1 > t2) {
                    std::swap(t1, t2);
                    s = 1.0f;
                }
                if (t1 > tmin) {
                    tmin = t1;
                    axis = a;
                    sign = s;
                }
                tmax = std::min(tmax, t2);
                if (tmin > tmax) miss = true;
            }
            if (miss) continue;
            TraversalHit3D h;
            h.distance = tmin;
            h.point = o + d * tmin;
            h.normal = Vec3{0.0f};
            if (axis >= 0) (&h.normal.x)[axis] = sign;
            if (!best || h.distance < best->distance) best = h;
        }
        return best;
    }

    TraversalQueries3D queries() const {
        TraversalQueries3D q;
        q.raycast = [this](Vec3 o, Vec3 d, float m) { return raycast(o, d, m); };
        q.water = [this](Vec3 p, float& surface, Vec3& f) {
            if (!hasWater) return false;
            if (p.x < water.min.x || p.x > water.max.x || p.y < water.min.y || p.y > water.max.y || p.z < water.min.z || p.z > water.max.z) return false;
            surface = water.max.y;
            f = flow;
            return true;
        };
        return q;
    }
};

/// Integrates the motor like the physics does: gravity scaled by the motor, boxes as obstacles.
struct Sim {
    MiniWorld world;
    Traversal3DComponent cfg;
    TraversalState3D st;
    TraversalBody3D body;
    TraversalInput3D in;
    TraversalOutput3D last;
    float dt = 1.0f / 60.0f;

    Sim() {
        body.position = {0.0f, 0.0f, 0.0f};
        body.velocity = Vec3{0.0f};
        body.grounded = true;
    }

    float groundBelow(Vec3 p) const {
        float best = -1e9f;
        for (const Box& b : world.boxes) {
            if (p.x + body.radius * 0.5f < b.min.x || p.x - body.radius * 0.5f > b.max.x || p.z + body.radius * 0.5f < b.min.z ||
                p.z - body.radius * 0.5f > b.max.z)
                continue;
            if (b.max.y <= p.y + 0.31f) best = std::max(best, b.max.y);
        }
        return best;
    }

    void step(bool jumpHeld = false, bool dash = false, bool grapple = false) {
        in.jump = jumpHeld;
        in.grapple = grapple;
        latchTraversalInput3D(st, jumpHeld, dash, grapple);
        last = stepTraversal3D(cfg, st, in, body, world.queries(), dt);
        if (last.teleport) body.position = *last.teleport;
        Vec3 v = last.velocity;
        if (body.grounded && v.y <= 0.0f) v.y = 0.0f;
        else v += body.gravity * last.gravityScale * dt;
        Vec3 p = body.position + v * dt;
        // Walls: push the capsule out horizontally.
        for (const Box& b : world.boxes) {
            if (p.y >= b.max.y - 0.3f || p.y + body.height <= b.min.y) continue;
            const float cx = std::clamp(p.x, b.min.x, b.max.x), cz = std::clamp(p.z, b.min.z, b.max.z);
            const float dx = p.x - cx, dz = p.z - cz;
            const float d = std::sqrt(dx * dx + dz * dz);
            if (d >= body.radius || d < 1e-6f) continue;
            const Vec3 n{dx / d, 0.0f, dz / d};
            p += n * (body.radius - d);
            const float into = math::dot(v, n);
            if (into < 0.0f) v -= n * into;
        }
        const float g = groundBelow(p);
        body.grounded = false;
        if (p.y <= g + 0.001f && v.y <= 0.0f) {
            p.y = g;
            v.y = 0.0f;
            body.grounded = true;
        }
        body.position = p;
        body.velocity = v;
    }
    void run(float seconds, bool jumpHeld = false) {
        for (int i = 0; i < static_cast<int>(seconds / dt + 0.5f); ++i) step(jumpHeld);
    }
};

}  // namespace

TEST_SUITE("traversal") {

TEST_CASE("jump reaches its height; releasing early cuts it; falling is faster than rising") {
    Sim s;
    s.world.boxes.push_back({{-50, -1, -50}, {50, 0, 50}});
    s.step();
    s.step(true);
    CHECK(s.st.mode == TraversalMode3D::Airborne);
    float apex = 0.0f;
    int rise = 0, fall = 0;
    for (int i = 0; i < 180; ++i) {
        s.step(true);
        apex = std::max(apex, s.body.position.y);
        if (s.body.velocity.y > 0.0f) ++rise;
        else if (!s.body.grounded) ++fall;
        if (s.body.grounded && i > 5) break;
    }
    CHECK(apex == doctest::Approx(s.cfg.jumpHeight).epsilon(0.06));
    CHECK(fall < rise);  // fallGravityScale
    s.step(true);
    CHECK(s.st.mode == TraversalMode3D::Grounded);

    Sim cut;
    cut.world.boxes = s.world.boxes;
    cut.step();
    cut.step(true);
    for (int i = 0; i < 4; ++i) cut.step(true);
    float apexCut = 0.0f;
    for (int i = 0; i < 120; ++i) {
        cut.step(false);
        apexCut = std::max(apexCut, cut.body.position.y);
    }
    CHECK(apexCut < apex * 0.5f);
}

TEST_CASE("coyote time and jump buffer") {
    // Ground ends at x = 0: walking off, a late jump still works within coyoteTime.
    auto makeEdge = [] {
        Sim s;
        s.world.boxes.push_back({{-50, -1, -5}, {0, 0, 5}});
        s.world.boxes.push_back({{-50, -20, -5}, {50, -19, 5}});
        s.body.position = {-0.5f, 0.0f, 0.0f};
        s.in.move = {1, 0, 0};
        return s;
    };
    {
        Sim s = makeEdge();
        int airSteps = 0;
        while (airSteps < 5) {  // 5 steps (83 ms) after leaving the edge
            s.step();
            if (!s.body.grounded) ++airSteps;
        }
        s.step(true);
        CHECK(s.body.velocity.y > 4.0f);
    }
    {
        Sim s = makeEdge();
        int airSteps = 0;
        while (airSteps < 15) {  // 250 ms: too late
            s.step();
            if (!s.body.grounded) ++airSteps;
        }
        s.step(true);
        CHECK(s.body.velocity.y < 0.0f);
    }
    // Jump pressed 100 ms before landing: jumps on touchdown.
    Sim b;
    b.world.boxes.push_back({{-50, -1, -50}, {50, 0, 50}});
    b.body.position = {0, 3, 0};
    b.body.grounded = false;
    while (b.body.position.y > 0.45f) b.step();
    b.step(true);
    bool jumped = false;
    for (int i = 0; i < 20 && !jumped; ++i) {
        b.step(true);
        jumped = b.body.velocity.y > 4.0f;
    }
    CHECK(jumped);
}

TEST_CASE("dash covers its distance, is invulnerable, has a cooldown and limited air dashes") {
    Sim s;
    s.world.boxes.push_back({{-100, -1, -100}, {100, 0, 100}});
    s.step();
    s.st.yaw = 0.0f;
    s.st.yawValid = true;
    const Vec3 start = s.body.position;
    s.step(false, true);
    CHECK(s.st.mode == TraversalMode3D::Dashing);
    CHECK(s.st.invulnerable);
    while (s.st.mode == TraversalMode3D::Dashing) s.step();
    CHECK_FALSE(s.st.invulnerable);
    const float travelled = math::length(s.body.position - start);
    CHECK(travelled == doctest::Approx(s.cfg.dashDistance).epsilon(0.12));
    CHECK(s.body.position.z < -4.0f);  // facing -Z
    s.step(false, false);
    s.step(false, true);  // still cooling down
    CHECK(s.st.mode != TraversalMode3D::Dashing);
    // In the air: one dash, then none until landing.
    Sim a;
    a.world.boxes = s.world.boxes;
    a.body.position = {0, 10, 0};
    a.body.grounded = false;
    a.step();
    a.step(false, true);
    CHECK(a.st.mode == TraversalMode3D::Dashing);
    CHECK(a.st.airDashesLeft == 0);
    while (a.st.mode == TraversalMode3D::Dashing) a.step();
    a.run(1.0f);
    a.step(false, true);
    CHECK(a.st.mode != TraversalMode3D::Dashing);
}

TEST_CASE("wall run along a wall, slower fall, wall jump away from it") {
    Sim s;
    s.world.boxes.push_back({{-100, -21, -100}, {100, -20, 100}});  // ground far below
    s.world.boxes.push_back({{0.6f, -20, -100}, {1.6f, 20, 100}});   // wall on the right (+X)
    s.body.position = {0.0f, 5.0f, 0.0f};
    s.body.grounded = false;
    s.body.velocity = {0.0f, 2.0f, -7.0f};
    s.in.move = {0.0f, 0.0f, -1.0f};
    s.step();
    s.step();
    REQUIRE(s.st.mode == TraversalMode3D::WallRunning);
    CHECK(s.st.wallNormal.x == doctest::Approx(-1.0f));
    const float y0 = s.body.position.y;
    s.run(0.5f);
    CHECK(s.st.mode == TraversalMode3D::WallRunning);
    CHECK(s.body.position.y > y0 - 1.0f);  // free fall would drop ~1.2 m more
    CHECK(s.body.velocity.z < -6.0f);
    s.step(true);
    CHECK(s.st.mode == TraversalMode3D::Airborne);
    CHECK(s.body.velocity.x < -5.0f);  // pushed away from the wall
    CHECK(s.body.velocity.y > 4.0f);
    // The same wall cannot be run again right away.
    s.step();
    CHECK(s.st.mode != TraversalMode3D::WallRunning);
    // Time limit.
    Sim t = s;
    t.st = TraversalState3D{};
    t.body.position = {0.0f, 5.0f, 0.0f};
    t.body.velocity = {0.0f, 2.0f, -7.0f};
    t.cfg.wallRunGravity = 0.0f;
    t.step();
    t.step();
    REQUIRE(t.st.mode == TraversalMode3D::WallRunning);
    t.run(t.cfg.wallRunMaxTime + 0.1f);
    CHECK(t.st.mode != TraversalMode3D::WallRunning);
}

TEST_CASE("ledge grab, shimmy along it, climb up onto it") {
    Sim s;
    s.world.boxes.push_back({{-100, -1, -100}, {100, 0, 100}});
    s.world.boxes.push_back({{-3, 0, -4}, {3, 2, -2}});  // block 2 m high, its face at z = -2
    s.body.position = {0.0f, 0.6f, -1.3f};
    s.body.grounded = false;
    s.body.velocity = {0.0f, 1.0f, -2.0f};
    s.in.move = {0.0f, 0.0f, -1.0f};
    s.step();
    REQUIRE(s.st.mode == TraversalMode3D::LedgeHanging);
    CHECK(s.st.ledgeTop == doctest::Approx(2.0f));
    CHECK(s.st.canClimb);
    CHECK(s.body.position.y == doctest::Approx(2.0f - 1.8f * 0.92f).epsilon(0.01));
    CHECK(s.body.position.z == doctest::Approx(-2.0f + 0.35f + 0.03f).epsilon(0.01));
    // Hangs still.
    s.in.move = Vec3{0.0f};
    const Vec3 hang = s.body.position;
    s.run(0.5f);
    CHECK(math::length(s.body.position - hang) < 0.01f);
    // Shimmy right, stops at the end of the ledge (x = 3).
    s.in.move = {1.0f, 0.0f, 0.0f};
    s.run(1.0f);
    CHECK(s.body.position.x > 1.4f);
    s.run(4.0f);
    CHECK(s.st.mode == TraversalMode3D::LedgeHanging);
    CHECK(s.body.position.x < 3.05f);
    // Climb up.
    s.in.move = {0.0f, 0.0f, -1.0f};
    s.run(0.3f);
    CHECK(s.st.mode == TraversalMode3D::Climbing);
    s.in.move = Vec3{0.0f};  // the top is only 2 m deep
    s.run(s.cfg.climbUpTime + 0.2f);
    INFO("pos " << s.body.position.x << " " << s.body.position.y << " " << s.body.position.z << " grounded " << s.body.grounded);
    CHECK(s.st.mode == TraversalMode3D::Grounded);
    CHECK(s.body.position.y == doctest::Approx(2.0f).epsilon(0.02));
    CHECK(s.body.position.z < -2.3f);
}

TEST_CASE("no ledge grab without room or out of reach; drop and jump back from a ledge") {
    Sim s;
    s.world.boxes.push_back({{-100, -1, -100}, {100, 0, 100}});
    s.world.boxes.push_back({{-3, 0, -4}, {3, 5, -2}});  // 5 m wall: no top in reach
    s.body.position = {0.0f, 0.6f, -1.3f};
    s.body.grounded = false;
    s.in.move = {0.0f, 0.0f, -1.0f};
    s.step();
    CHECK(s.st.mode != TraversalMode3D::LedgeHanging);

    Sim low;  // ceiling right above the ledge: can hang but not climb
    low.world.boxes.push_back({{-100, -1, -100}, {100, 0, 100}});
    low.world.boxes.push_back({{-3, 0, -4}, {3, 2, -2}});
    low.world.boxes.push_back({{-3, 2.8f, -6}, {3, 3.5f, -2.1f}});
    low.body.position = {0.0f, 0.6f, -1.3f};
    low.body.grounded = false;
    low.in.move = {0.0f, 0.0f, -1.0f};
    low.step();
    REQUIRE(low.st.mode == TraversalMode3D::LedgeHanging);
    CHECK_FALSE(low.st.canClimb);
    low.run(0.5f);
    CHECK(low.st.mode == TraversalMode3D::LedgeHanging);
    // Pull back + jump: wall jump away.
    low.in.move = {0.0f, 0.0f, 1.0f};
    low.step(true);
    low.step(true);
    CHECK(low.st.mode == TraversalMode3D::Airborne);
    CHECK(low.body.velocity.z > 4.0f);
}

TEST_CASE("swimming: floats at the surface, dives, jumps out, follows the current") {
    Sim s;
    s.world.boxes.push_back({{-100, -6, -100}, {100, -5, 100}});
    s.world.hasWater = true;
    s.world.water = {{-50, -5, -50}, {50, 0, 50}};
    s.world.flow = {1.0f, 0.0f, 0.0f};
    s.body.position = {0.0f, -3.0f, 0.0f};
    s.body.grounded = false;
    s.step();
    CHECK(s.st.mode == TraversalMode3D::Swimming);
    s.run(4.0f);
    const float floatFeet = -1.8f * s.cfg.floatDepth;
    CHECK(s.body.position.y == doctest::Approx(floatFeet).epsilon(0.05));
    CHECK(s.body.position.x > 2.0f);  // carried by the current
    s.in.descend = true;
    s.run(0.6f);
    CHECK(s.body.position.y < floatFeet - 0.8f);
    s.in.descend = false;
    s.run(3.0f);
    s.step(true);
    s.step(true);
    CHECK(s.st.mode == TraversalMode3D::Airborne);
    CHECK(s.body.velocity.y > 3.0f);
}

TEST_CASE("grappling hook: attaches, the rope holds, reels in, lets go") {
    Sim s;
    s.world.boxes.push_back({{-100, -31, -100}, {100, -30, 100}});
    s.world.boxes.push_back({{-2, 10, -12}, {2, 11, -8}});  // a beam up ahead
    s.body.position = {0.0f, 2.0f, 0.0f};
    s.body.grounded = false;
    s.in.aim = math::normalize(Vec3{0.0f, 10.0f, -10.0f} - Vec3{0.0f, 3.44f, 0.0f});
    s.step(false, false, true);
    REQUIRE(s.st.mode == TraversalMode3D::Grappling);
    const float rope = s.st.ropeLength;
    float maxStretch = 0.0f;
    float minY = 1e9f;
    for (int i = 0; i < 180; ++i) {
        s.step(false, false, true);
        const Vec3 center = s.body.position + Vec3{0.0f, 0.9f, 0.0f};
        maxStretch = std::max(maxStretch, math::length(center - s.st.grappleAnchor) - s.st.ropeLength);
        minY = std::min(minY, s.body.position.y);
    }
    CHECK(maxStretch < 0.15f);
    CHECK(minY > -30.0f);  // held by the rope, not falling to the ground
    CHECK(s.st.ropeLength == doctest::Approx(rope));
    s.in.run = true;  // reel in
    s.run(0.0f);
    for (int i = 0; i < 60; ++i) s.step(false, false, true);
    CHECK(s.st.ropeLength < rope - 5.0f);
    s.in.run = false;
    s.step(false, false, false);
    CHECK(s.st.mode == TraversalMode3D::Airborne);
    // Out of range: nothing happens.
    Sim far;
    far.world.boxes.push_back({{-2, 100, -12}, {2, 101, -8}});
    far.body.grounded = false;
    far.in.aim = {0.0f, 1.0f, 0.0f};
    far.step(false, false, true);
    CHECK(far.st.mode != TraversalMode3D::Grappling);
}

TEST_CASE("Traversal3D on Jolt: a CharacterController3D jumps, dashes and grabs a ledge in the real physics") {
    registerRenderComponents();
    registerPhysics3DComponents();
    registerTraversal3DComponent();
    Scene scene;
    Physics3DWorld physics;
    auto box = [&](const char* name, Vec3 pos, Vec3 size) {
        const auto e = scene.createEntity(name);
        scene.registry().get<TransformComponent>(e).position = pos;
        scene.registry().emplace<RigidBodyComponent>(e).type = BodyType3D::Static;
        scene.registry().emplace<ColliderComponent>(e).size = size;
        return e;
    };
    box("Ground", {0, -0.5f, 0}, {60, 1, 60});
    box("Block", {0, 1.0f, -8}, {6, 2, 2});  // top at y = 2, face at z = -7
    const auto hero = scene.createEntity("Hero");
    scene.registry().emplace<CharacterController3DComponent>(hero);
    auto& t = scene.registry().emplace<Traversal3DComponent>(hero);
    t.autoInput = false;
    t.cameraRelative = false;
    auto frame = [&](int n = 1) {
        for (int i = 0; i < n; ++i) {
            latchTraversalInput3D(t.state, t.inputJump, t.inputDash, t.inputGrapple);
            stepTraversalCharacters3D(physics, scene, 1.0f / 60.0f);
            physics.step(scene, 1.0f / 60.0f);
        }
    };
    auto pos = [&] { return scene.registry().get<TransformComponent>(hero).position; };
    frame(60);
    REQUIRE(physics.isGrounded(hero));
    CHECK(t.mode == static_cast<i32>(TraversalMode3D::Grounded));
    // Jump to its height.
    t.inputJump = true;
    float apex = 0.0f;
    for (int i = 0; i < 90; ++i) {
        frame();
        apex = std::max(apex, pos().y);
    }
    t.inputJump = false;
    CHECK(apex == doctest::Approx(t.jumpHeight).epsilon(0.1));
    frame(30);
    CHECK(physics.isGrounded(hero));
    // Dash along +X.
    t.inputMove = {1.0f, 0.0f};
    frame();
    const float x0 = pos().x;
    t.inputDash = true;
    frame();
    t.inputDash = false;
    CHECK(t.mode == static_cast<i32>(TraversalMode3D::Dashing));
    CHECK(t.invulnerable);
    frame(11);
    CHECK(pos().x - x0 > t.dashDistance * 0.85f);
    t.inputMove = {0.0f, 0.0f};
    frame(60);
    // Run at the block, jump, grab its ledge, climb.
    scene.registry().get<TransformComponent>(hero).position = {0, 0, -4.0f};
    frame(10);
    t.inputMove = {0.0f, 1.0f};
    frame(25);
    t.inputJump = true;
    bool hung = false;
    for (int i = 0; i < 60 && !hung; ++i) {
        frame();
        hung = t.mode == static_cast<i32>(TraversalMode3D::LedgeHanging);
    }
    t.inputJump = false;
    REQUIRE(hung);
    CHECK(pos().y == doctest::Approx(2.0f - 1.8f * 0.92f).epsilon(0.03));
    t.inputMove = {0.0f, 0.0f};
    const Vec3 hangPos = pos();
    frame(30);
    CHECK(t.mode == static_cast<i32>(TraversalMode3D::LedgeHanging));  // holds still on Jolt
    CHECK(math::length(pos() - hangPos) < 0.02f);
    t.inputMove = {0.0f, 1.0f};
    bool climbed = false;
    for (int i = 0; i < 90 && !climbed; ++i) {
        frame();
        climbed = t.mode == static_cast<i32>(TraversalMode3D::Grounded) && pos().y > 1.9f;
    }
    CHECK(climbed);
    t.inputMove = {0.0f, 0.0f};
    frame(30);
    CHECK(pos().y == doctest::Approx(2.0f).epsilon(0.05));
    CHECK(pos().z < -7.2f);
    CHECK(physics.isGrounded(hero));
}

}  // TEST_SUITE

TEST_SUITE("traversal") {

TEST_CASE("Traversal3D on Jolt: wall run, swimming in a WaterVolume3D, grappling hook") {
    registerRenderComponents();
    registerPhysics3DComponents();
    registerTraversal3DComponent();
    Scene scene;
    Physics3DWorld physics;
    auto box = [&](const char* name, Vec3 pos, Vec3 size) {
        const auto e = scene.createEntity(name);
        scene.registry().get<TransformComponent>(e).position = pos;
        scene.registry().emplace<RigidBodyComponent>(e).type = BodyType3D::Static;
        scene.registry().emplace<ColliderComponent>(e).size = size;
        return e;
    };
    box("Ground", {0, -0.5f, 0}, {200, 1, 200});
    box("Wall", {1.2f, 6.0f, -30}, {1, 12, 60});  // face at x = 0.7, along Z
    box("Beam", {-40, 14.0f, -10}, {4, 1, 4});
    const auto pool = scene.createEntity("Pool");
    scene.registry().get<TransformComponent>(pool).position = {140, -2.0f, 0};  // past the ground's edge
    scene.registry().emplace<WaterVolume3DComponent>(pool).size = {20, 6, 20};  // surface at y = 1
    box("PoolFloor", {140, -5.5f, 0}, {20, 1, 20});
    const auto hero = scene.createEntity("Hero");
    scene.registry().emplace<CharacterController3DComponent>(hero);
    auto& t = scene.registry().emplace<Traversal3DComponent>(hero);
    t.autoInput = false;
    t.cameraRelative = false;
    auto frame = [&](int n = 1) {
        for (int i = 0; i < n; ++i) {
            stepTraversalCharacters3D(physics, scene, 1.0f / 60.0f);
            physics.step(scene, 1.0f / 60.0f);
        }
    };
    auto pos = [&] { return scene.registry().get<TransformComponent>(hero).position; };
    auto mode = [&] { return static_cast<TraversalMode3D>(t.mode); };
    auto teleport = [&](Vec3 p) {
        scene.registry().get<TransformComponent>(hero).position = p;
        physics.setVelocity(hero, {0, 0, 0});
    };
    frame(30);

    SUBCASE("wall run") {
        teleport({0.0f, 0.0f, 0.0f});
        frame(20);
        t.inputMove = {0.0f, 1.0f};  // run along -Z, the wall on the right
        t.inputRun = true;
        frame(40);
        t.inputJump = true;
        bool ran = false;
        float yStart = 0.0f;
        for (int i = 0; i < 60 && !ran; ++i) {
            frame();
            ran = mode() == TraversalMode3D::WallRunning;
            yStart = pos().y;
        }
        t.inputJump = false;
        REQUIRE(ran);
        frame(30);
        CHECK(mode() == TraversalMode3D::WallRunning);
        CHECK(pos().y > yStart - 0.8f);
        CHECK(pos().x > 0.0f);  // stays against the wall
        t.inputJump = true;
        frame();
        t.inputJump = false;
        frame();
        CHECK(mode() == TraversalMode3D::Airborne);
        CHECK(physics.velocity(hero)->x < -4.0f);
    }
    SUBCASE("swimming") {
        teleport({140.0f, -3.0f, 0.0f});
        frame(240);
        CHECK(mode() == TraversalMode3D::Swimming);
        CHECK(pos().y == doctest::Approx(1.0f - 1.8f * t.floatDepth).epsilon(0.08));
        t.inputMove = {1.0f, 0.0f};
        frame(60);
        CHECK(pos().x > 142.0f);
        t.inputMove = {0.0f, 0.0f};
        t.inputJump = true;
        frame(2);
        t.inputJump = false;
        CHECK(mode() == TraversalMode3D::Airborne);
        CHECK(physics.velocity(hero)->y > 2.0f);
    }
    SUBCASE("grappling hook") {
        teleport({-40.0f, 0.0f, 0.0f});
        frame(20);
        t.aimDirection = math::normalize(Vec3{-40, 13.5f, -10} - Vec3{-40, 1.44f, 0});
        t.inputGrapple = true;
        frame();
        REQUIRE(mode() == TraversalMode3D::Grappling);
        t.inputRun = true;  // reel in: lifted off the ground
        frame(90);
        CHECK(pos().y > 5.0f);
        t.inputRun = false;
        float maxStretch = 0.0f;
        for (int i = 0; i < 120; ++i) {
            frame();
            maxStretch = std::max(maxStretch, math::length(pos() + Vec3{0, 0.9f, 0} - t.grappleAnchor) - t.state.ropeLength);
        }
        CHECK(maxStretch < 0.25f);
        CHECK(pos().y > 3.0f);
        t.inputGrapple = false;
        frame();
        CHECK(mode() == TraversalMode3D::Airborne);
    }
}

}  // TEST_SUITE
