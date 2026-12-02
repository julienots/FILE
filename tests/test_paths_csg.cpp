#include <doctest/doctest.h>

#include <cmath>

#include "agr/render/RenderComponents.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/DynamicMesh.hpp"
#include "agr/twod/Csg.hpp"
#include "agr/twod/Paths.hpp"
#include "agr/render/Shapes2D.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"

using namespace agr;
using math::Vec3;

namespace {

ecs::Entity point(Scene& s, ecs::Entity parent, Vec3 p) {
    const auto e = s.createEntity("P", parent);
    s.registry().get<TransformComponent>(e).position = p;
    return e;
}

bool near(Vec3 a, Vec3 b, float eps = 1e-3f) { return math::length(a - b) < eps; }

}  // namespace

TEST_SUITE("paths_csg") {

TEST_CASE("paths: straight and smooth curves through the child points, open and closed") {
    registerPathComponents();
    Scene s;
    const auto path = s.createEntity("Path");
    auto& pc = s.registry().emplace<PathComponent>(path);
    pc.smooth = false;
    s.registry().get<TransformComponent>(path).position = {10, 0, 0};  // points are in its space
    point(s, path, {0, 0, 0});
    point(s, path, {4, 0, 0});
    point(s, path, {4, 3, 0});
    s.updateTransforms();
    PathCurve c = buildPathCurve(s, path);
    CHECK(c.length() == doctest::Approx(7.0f));
    CHECK(near(c.sample(2.0f).position, {12, 0, 0}));
    CHECK(near(c.sample(5.0f).position, {14, 1, 0}));
    CHECK(near(c.sample(5.0f).tangent, {0, 1, 0}));
    CHECK(near(c.sample(100.0f).position, {14, 3, 0}));  // clamped
    CHECK(c.nearestDistance({14.5f, 2, 0}) == doctest::Approx(6.0f));
    pc.closed = true;  // back to the start: 7 + 5
    c = buildPathCurve(s, path);
    CHECK(c.length() == doctest::Approx(12.0f));
    CHECK(near(c.sample(13.0f).position, c.sample(1.0f).position));  // wraps
    pc.closed = false;
    pc.smooth = true;  // the curve passes through every point, a bit longer than the polyline
    c = buildPathCurve(s, path);
    CHECK(near(c.points.front(), {10, 0, 0}));
    CHECK(near(c.points.back(), {14, 3, 0}));
    CHECK(c.length() > 7.0f);
    CHECK(c.length() < 8.0f);
    bool passes = false;
    for (const Vec3& p : c.points) passes |= near(p, {14, 0, 0});
    CHECK(passes);
}

TEST_CASE("path followers: loop, ping-pong, stop, facing the motion, under a parent") {
    registerPathComponents();
    Scene s;
    const auto path = s.createEntity("Path");
    s.registry().emplace<PathComponent>(path).smooth = false;
    point(s, path, {0, 0, 0});
    point(s, path, {10, 0, 0});
    const auto mover = s.createEntity("Mover");
    auto& f = s.registry().emplace<PathFollowComponent>(mover);
    f.path = path;
    f.speed = 4.0f;
    s.updateTransforms();
    CHECK(updatePathFollowers(s, 1.0f) == 1);
    CHECK(near(s.registry().get<TransformComponent>(mover).position, {4, 0, 0}));
    updatePathFollowers(s, 2.0f);  // 12 -> loops to 2
    CHECK(near(s.registry().get<TransformComponent>(mover).position, {2, 0, 0}));
    f.end = PathFollowComponent::End::PingPong;
    f.offset = 8.0f;
    updatePathFollowers(s, 1.0f);  // 12 -> bounces to 8, now going back
    CHECK(f.offset == doctest::Approx(8.0f));
    CHECK(f.speed < 0.0f);
    // Face2D: the mover turns around Z toward its motion (backwards = 180 degrees).
    const math::Quat r = s.registry().get<TransformComponent>(mover).rotation;
    CHECK(near(math::Mat4::rotate(r).transformVector({1, 0, 0}), {-1, 0, 0}));
    f.end = PathFollowComponent::End::Stop;
    f.speed = 100.0f;
    updatePathFollowers(s, 1.0f);
    CHECK(near(s.registry().get<TransformComponent>(mover).position, {10, 0, 0}));
    // A follower under a moved parent still lands on the path (world space).
    const auto holder = s.createEntity("Holder");
    s.registry().get<TransformComponent>(holder).position = {0, 5, 0};
    const auto child = s.createEntity("Child", holder);
    auto& cf = s.registry().emplace<PathFollowComponent>(child);
    cf.path = path;
    cf.speed = 3.0f;
    cf.orient = PathFollowComponent::Orient::Face3D;
    s.updateTransforms();
    updatePathFollowers(s, 1.0f);
    s.updateTransforms();
    CHECK(near(s.worldMatrix(child).translation(), {3, 0, 0}));
    CHECK(near(math::Mat4::rotate(s.registry().get<TransformComponent>(child).rotation).transformVector({0, 0, -1}), {1, 0, 0}));  // -Z along +X
    cf.active = false;
    CHECK(updatePathFollowers(s, 1.0f) == 1);  // only the first one
}

TEST_CASE("CSG: union, subtraction and intersection give exact volumes") {
    CsgShapeComponent box;
    box.size = {2, 2, 2};
    const CsgSolid a = csgShape(box);
    CHECK(csgVolume(a) == doctest::Approx(8.0f));
    CsgShapeComponent small;
    small.size = {1, 1, 1};
    const CsgSolid inner = csgShape(small);
    CHECK(csgVolume(csgSubtract(a, inner)) == doctest::Approx(7.0f));  // a hollow cube
    const CsgSolid shifted = csgTransform(a, math::Mat4::trs({1, 0, 0}, {}, Vec3{1.0f}));
    CHECK(csgVolume(csgUnion(a, shifted)) == doctest::Approx(12.0f));     // 8 + 8 - 4
    CHECK(csgVolume(csgIntersect(a, shifted)) == doctest::Approx(4.0f));
    CHECK(csgVolume(csgSubtract(a, shifted)) == doctest::Approx(4.0f));
    // Cutting through: a box minus a cylinder crossing it entirely.
    CsgShapeComponent cyl;
    cyl.shape = CsgShapeComponent::Shape::Cylinder;
    cyl.size = {1, 4, 1};
    cyl.segments = 64;
    const float hole = 3.14159265f * 0.25f * 2.0f;  // pi r^2 h inside the box
    CHECK(csgVolume(csgSubtract(a, csgShape(cyl))) == doctest::Approx(8.0f - hole).epsilon(0.01));
    CsgShapeComponent sphere;
    sphere.shape = CsgShapeComponent::Shape::Sphere;
    sphere.size = {2, 2, 2};
    sphere.segments = 48;
    CHECK(csgVolume(csgShape(sphere)) == doctest::Approx(4.18879f).epsilon(0.02));  // 4/3 pi
    CHECK(csgVolume(csgIntersect(a, csgShape(sphere))) == doctest::Approx(4.18879f).epsilon(0.02));  // sphere inside the box
}

TEST_CASE("CSG roots build a mesh from their children, rebuilt only when something changes") {
    registerCsgComponents();
    Scene s;
    const auto root = s.createEntity("Block");
    s.registry().emplace<CsgShapeComponent>(root).size = {4, 2, 4};
    const auto hole = s.createEntity("Hole", root);
    auto& h = s.registry().emplace<CsgShapeComponent>(hole);
    h.operation = CsgShapeComponent::Operation::Subtract;
    h.size = {1, 4, 1};
    s.updateTransforms();
    CHECK(updateCsg(s) == 1);
    REQUIRE(s.registry().has<DynamicMeshComponent>(root));
    CHECK_FALSE(s.registry().has<DynamicMeshComponent>(hole));  // operands are not drawn
    const auto& dm = s.registry().get<DynamicMeshComponent>(root);
    REQUIRE(dm.indices.size() % 3 == 0);
    CHECK(dm.uvs.size() == dm.positions.size());
    double vol = 0.0;
    for (usize i = 0; i < dm.indices.size(); i += 3)
        vol += math::dot(dm.positions[dm.indices[i]], math::cross(dm.positions[dm.indices[i + 1]], dm.positions[dm.indices[i + 2]]));
    CHECK(vol / 6.0 == doctest::Approx(32.0 - 2.0));  // the mesh is the solid
    const u32 version = dm.version;
    CHECK(updateCsg(s) == 0);  // nothing changed
    s.registry().get<TransformComponent>(hole).position = {1, 0, 0};
    CHECK(updateCsg(s) == 1);
    CHECK(s.registry().get<DynamicMeshComponent>(root).version == version + 1);
}

TEST_CASE("CSG collision: a Mesh collider uses the block's mesh; a ball lands on it and falls through the hole") {
    registerCsgComponents();
    registerRenderComponents();
    registerPhysics3DComponents();
    Scene s;
    const auto floor = s.createEntity("Floor");
    s.registry().emplace<CsgShapeComponent>(floor).size = {8, 1, 8};
    s.registry().emplace<ColliderComponent>(floor).shape = ColliderShape3D::Mesh;  // static: no RigidBody
    const auto hole = s.createEntity("Hole", floor);
    auto& h = s.registry().emplace<CsgShapeComponent>(hole);
    h.operation = CsgShapeComponent::Operation::Subtract;
    h.size = {2, 3, 2};
    s.registry().get<TransformComponent>(hole).position = {2, 0, 2};
    auto ball = [&](const char* name, Vec3 p) {
        const auto e = s.createEntity(name);
        s.registry().get<TransformComponent>(e).position = p;
        s.registry().emplace<RigidBodyComponent>(e).type = BodyType3D::Dynamic;
        auto& c = s.registry().emplace<ColliderComponent>(e);
        c.shape = ColliderShape3D::Sphere;
        c.radius = 0.3f;
        return e;
    };
    const auto onSolid = ball("OnSolid", {-2, 3, -2});
    const auto overHole = ball("OverHole", {2, 3, 2});
    s.updateTransforms();
    REQUIRE(updateCsg(s) == 1);
    Physics3DWorld physics;
    for (int i = 0; i < 180; ++i) {
        physics.step(s, 1.0f / 60.0f);
        s.updateTransforms();
    }
    const float ySolid = s.registry().get<TransformComponent>(onSolid).position.y;
    const float yHole = s.registry().get<TransformComponent>(overHole).position.y;
    CHECK(ySolid == doctest::Approx(0.8f).epsilon(0.05));  // floor top 0.5 + radius 0.3
    CHECK(yHole < -1.0f);                                     // through the hole
    // Moving the hole rebuilds both the mesh and its collision.
    s.registry().get<TransformComponent>(hole).position = {-2, 0, -2};
    s.updateTransforms();
    REQUIRE(updateCsg(s) == 1);
    for (int i = 0; i < 120; ++i) {
        physics.step(s, 1.0f / 60.0f);
        s.updateTransforms();
    }
    CHECK(s.registry().get<TransformComponent>(onSolid).position.y < -1.0f);  // its support is gone
}

TEST_CASE("Polygon2D triangulation: concave polygons, either winding, exact area; Line2D miter joins") {
    auto area = [](const std::vector<Vec3>& p, const std::vector<u32>& t) {
        double a = 0.0;
        for (usize i = 0; i + 2 < t.size(); i += 3) {
            const Vec3 &x = p[t[i]], &y = p[t[i + 1]], &z = p[t[i + 2]];
            a += std::abs((y.x - x.x) * (z.y - x.y) - (y.y - x.y) * (z.x - x.x)) * 0.5;
        }
        return a;
    };
    const std::vector<Vec3> L = {{-2, -1, 0}, {2, -1, 0}, {2, 1, 0}, {0, 1, 0}, {0, 0, 0}, {-2, 0, 0}};  // area 4 + 2
    auto t = triangulatePolygon(L);
    CHECK(t.size() == 12);  // n - 2 triangles
    CHECK(area(L, t) == doctest::Approx(6.0));
    std::vector<Vec3> rev(L.rbegin(), L.rend());  // clockwise
    CHECK(area(rev, triangulatePolygon(rev)) == doctest::Approx(6.0));
    // No triangle covers the notch (the concave corner region).
    for (usize i = 0; i + 2 < t.size(); i += 3) {
        const Vec3 c = (L[t[i]] + L[t[i + 1]] + L[t[i + 2]]) * (1.0f / 3.0f);
        CHECK_FALSE((c.x < -0.05f && c.y > 0.05f));
    }
    CHECK(triangulatePolygon({{0, 0, 0}, {1, 0, 0}, {2, 0, 0}}).empty());  // flat
    // Line: a right angle, width 0.2: the corner offset is a miter (0.1 * sqrt 2), not a gap.
    const auto q = lineQuads({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}}, 0.2f, false);
    REQUIRE(q.size() == 2);
    CHECK(near(q[0][1], q[1][0]));  // the two segments share their corner points
    CHECK(near(q[0][2], q[1][3]));
    CHECK(math::length(q[0][2] - Vec3{2, 0, 0}) == doctest::Approx(0.1f * std::sqrt(2.0f)).epsilon(0.01));
    const auto smooth = linePolyline({{0, 0, 0}, {1, 1, 0}, {2, 0, 0}}, false, true);
    CHECK(smooth.size() > 3);
    CHECK(near(smooth.back(), {2, 0, 0}));
}

}
