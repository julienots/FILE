#include <doctest/doctest.h>

#include "agr/render/GIBake.hpp"

using namespace agr;
using math::Vec3;

namespace {

// Axis-aligned box as 12 triangles facing inward (inside = room) or outward (solid).
void addBox(gi::BakeScene& s, Vec3 lo, Vec3 hi, u32 material, bool inward, u32 skipFace = 99) {
    const Vec3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z},
                       {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
    // Outward counter-clockwise faces: -x, +x, -y, +y, -z, +z.
    const int f[6][4] = {{0, 4, 7, 3}, {1, 2, 6, 5}, {0, 1, 5, 4}, {3, 7, 6, 2}, {0, 3, 2, 1}, {4, 5, 6, 7}};
    for (u32 i = 0; i < 6; ++i) {
        if (i == skipFace) continue;
        const Vec3 a = c[f[i][0]], b = c[f[i][1]], d = c[f[i][2]], e = c[f[i][3]];
        if (inward) {
            s.addTriangle(a, d, b, material);
            s.addTriangle(a, e, d, material);
        } else {
            s.addTriangle(a, b, d, material);
            s.addTriangle(a, d, e, material);
        }
    }
}

gi::BakeSettings settings(Vec3 lo, Vec3 hi, u32 n, u32 bounces, u32 rays = 512) {
    gi::BakeSettings st;
    st.min = lo;
    st.max = hi;
    st.nx = st.ny = st.nz = n;
    st.bounces = bounces;
    st.rays = rays;
    return st;
}

} // namespace

TEST_CASE("gi: an open sky gives back the sky's irradiance for every normal") {
    gi::BakeScene s;
    s.materials.push_back({});
    s.ambient = Vec3{0.4f, 0.5f, 0.6f};
    const gi::ProbeGrid g = gi::bake(s, settings(Vec3{-1.0f}, Vec3{1.0f}, 2, 1));
    REQUIRE(g.probes.size() == 8);
    for (Vec3 n : {Vec3{0, 1, 0}, Vec3{0, -1, 0}, Vec3{1, 0, 0}, Vec3{0, 0, -1}}) {
        const Vec3 e = g.irradiance(Vec3{0.1f, 0.2f, -0.3f}, n, Vec3{0.0f});
        CHECK(e.x == doctest::Approx(0.4f).epsilon(0.02));
        CHECK(e.y == doctest::Approx(0.5f).epsilon(0.02));
        CHECK(e.z == doctest::Approx(0.6f).epsilon(0.02));
    }
    // A gradient sky: the up-facing side gets more light than the down-facing one, as the
    // cosine-weighted average predicts (mid +- (sky - ground) / 3).
    s.gradient = true;
    s.sky = Vec3{1.0f};
    s.ground = Vec3{0.0f};
    const gi::ProbeGrid h = gi::bake(s, settings(Vec3{-1.0f}, Vec3{1.0f}, 2, 1));
    CHECK(h.irradiance(Vec3{0.0f}, Vec3{0, 1, 0}, Vec3{0.0f}).x == doctest::Approx(0.5f + 1.0f / 3.0f).epsilon(0.03));
    CHECK(h.irradiance(Vec3{0.0f}, Vec3{0, -1, 0}, Vec3{0.0f}).x == doctest::Approx(0.5f - 1.0f / 3.0f).epsilon(0.05));
}

TEST_CASE("gi: colour bleeds from a sunlit wall, more with more bounces, and stops at a closed room") {
    // A floor lit by the sun next to a red wall: probes near the wall see red light coming from it.
    gi::BakeScene s;
    s.materials.push_back({Vec3{0.8f, 0.8f, 0.8f}, {}});  // floor
    s.materials.push_back({Vec3{0.9f, 0.1f, 0.1f}, {}});  // red wall
    s.addTriangle({-5, 0, -5}, {-5, 0, 5}, {5, 0, 5}, 0);
    s.addTriangle({-5, 0, -5}, {5, 0, 5}, {5, 0, -5}, 0);
    addBox(s, Vec3{2.0f, 0.0f, -5.0f}, Vec3{2.5f, 4.0f, 5.0f}, 1, false);  // solid wall at x = 2
    gi::BakeLight sun;
    sun.direction = math::normalize(Vec3{0.6f, -1.0f, 0.2f});  // hits the wall's -x face
    sun.color = Vec3{3.0f};
    s.lights.push_back(sun);
    const gi::ProbeGrid g = gi::bake(s, settings(Vec3{-1.0f, 0.5f, -1.0f}, Vec3{1.5f, 2.5f, 1.0f}, 4, 2));
    const Vec3 towardWall = g.irradiance(Vec3{1.3f, 1.0f, 0.0f}, Vec3{1, 0, 0}, Vec3{0.0f});
    const Vec3 awayFromWall = g.irradiance(Vec3{1.3f, 1.0f, 0.0f}, Vec3{-1, 0, 0}, Vec3{0.0f});
    CHECK(towardWall.x > towardWall.y * 2.0f);    // the wall's light is red
    CHECK(towardWall.x > awayFromWall.x);          // and comes from the wall's side
    CHECK(g.irradiance(Vec3{0.0f, 1.0f, 0.0f}, Vec3{0, -1, 0}, Vec3{0.0f}).x > 0.1f);  // sunlit floor bounces up

    // Second bounce adds energy (light reflected twice), it never removes any.
    const gi::ProbeGrid one = gi::bake(s, settings(Vec3{-1.0f, 0.5f, -1.0f}, Vec3{1.5f, 2.5f, 1.0f}, 4, 1));
    const gi::ProbeGrid three = gi::bake(s, settings(Vec3{-1.0f, 0.5f, -1.0f}, Vec3{1.5f, 2.5f, 1.0f}, 4, 3));
    const Vec3 p{0.0f, 1.5f, 0.0f}, n{0, 1, 0};
    CHECK(three.irradiance(p, n, {}).x >= one.irradiance(p, n, {}).x - 1e-3f);

    // A sealed dark room: the sun outside does not leak in.
    gi::BakeScene room;
    room.materials.push_back({Vec3{0.8f}, {}});
    addBox(room, Vec3{-3.0f}, Vec3{3.0f}, 0, true);
    room.lights.push_back(sun);
    room.ambient = Vec3{1.0f};
    const gi::ProbeGrid dark = gi::bake(room, settings(Vec3{-2.0f}, Vec3{2.0f}, 3, 2, 256));
    CHECK(dark.irradiance(Vec3{0.0f}, Vec3{0, 1, 0}, Vec3{0.0f}).x < 1e-3f);
}

TEST_CASE("gi: probes buried in walls are discarded and do not darken their neighbours") {
    gi::BakeScene s;
    s.materials.push_back({});
    s.ambient = Vec3{1.0f};
    addBox(s, Vec3{0.6f, -2.0f, -2.0f}, Vec3{2.0f, 2.0f, 2.0f}, 0, false);  // solid block over the +x probes
    const gi::ProbeGrid g = gi::bake(s, settings(Vec3{-1.0f}, Vec3{1.0f}, 2, 1, 256));
    u32 invalid = 0;
    for (const gi::Probe& p : g.probes) invalid += p.valid ? 0u : 1u;
    CHECK(invalid == 4);  // the four probes at x = +1 are inside the block
    // A point on the free side facing away from the block reads only the valid probes: open sky
    // in its hemisphere, about half the block's side shadowed.
    const Vec3 e = g.irradiance(Vec3{0.0f}, Vec3{-1, 0, 0}, Vec3{0.0f});
    CHECK(e.x > 0.7f);
    // Outside the grid (beyond the fade), the fallback is returned.
    CHECK(g.irradiance(Vec3{10.0f}, Vec3{0, 1, 0}, Vec3{0.25f}).x == doctest::Approx(0.25f));
}

TEST_CASE("gi: point light falloff and shadow rays match the shader's model") {
    gi::BakeScene s;
    s.materials.push_back({});
    s.addTriangle({-1, 0, -1}, {-1, 0, 1}, {1, 0, 1}, 0);
    s.addTriangle({-1, 0, -1}, {1, 0, 1}, {1, 0, -1}, 0);
    gi::BakeLight l;
    l.type = gi::BakeLight::Type::Point;
    l.position = Vec3{0.0f, 2.0f, 0.0f};
    l.color = Vec3{5.0f};
    l.range = 10.0f;
    s.lights.push_back(l);
    const gi::Bvh bvh(s);
    const Vec3 lit = gi::directLight(s, bvh, Vec3{0.0f, 0.001f, 0.0f}, Vec3{0, 1, 0});
    const float r = 4.0f / 100.0f, window = (1.0f - r * r) * (1.0f - r * r);
    CHECK(lit.x == doctest::Approx(5.0f * window / 5.0f).epsilon(0.001));
    CHECK(gi::directLight(s, bvh, Vec3{0.0f, -0.5f, 0.0f}, Vec3{0, 1, 0}).x == 0.0f);  // under the floor: shadowed
    // BVH over many triangles agrees with brute force.
    gi::BakeScene many;
    many.materials.push_back({});
    for (int i = 0; i < 400; ++i) {
        const float x = static_cast<float>(i % 20) - 10.0f, z = static_cast<float>(i / 20) - 10.0f;
        many.addTriangle({x, 0.0f, z}, {x, 0.3f, z + 0.5f}, {x + 0.5f, 0.0f, z}, 0);
    }
    const gi::Bvh big(many);
    CHECK(big.nodeCount() > 50);
    gi::Bvh::Hit hit;
    REQUIRE(big.intersect(Vec3{-9.8f, 5.0f, -9.9f}, Vec3{0, -1, 0}, 0.0f, 100.0f, hit));
    CHECK(hit.triangle == 0);
    CHECK(!big.intersect(Vec3{50.0f, 5.0f, 0.0f}, Vec3{0, -1, 0}, 0.0f, 100.0f, hit));
}

#include "agr/core/FileSystem.hpp"
#include "agr/render/GIVolume.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/scene/Scene.hpp"

TEST_CASE("gi: a GIVolume3D in a scene bakes in the background and bleeds the wall's colour") {
    registerRenderComponents();
    Scene scene;
    auto& reg = scene.registry();
    auto add = [&](const char* name, Vec3 pos, Vec3 scale, PrimitiveMesh mesh, math::Color color) {
        const auto e = scene.createEntity(name);
        reg.get<TransformComponent>(e).position = pos;
        reg.get<TransformComponent>(e).scale = scale;
        auto& m = reg.emplace<MeshRendererComponent>(e);
        m.mesh = mesh;
        m.color = color;
        return e;
    };
    add("Floor", Vec3{0.0f}, Vec3{12.0f, 1.0f, 12.0f}, PrimitiveMesh::Plane, {0.8f, 0.8f, 0.8f, 1.0f});
    add("RedWall", Vec3{3.2f, 2.0f, 0.0f}, Vec3{0.5f, 4.0f, 8.0f}, PrimitiveMesh::Cube, {1.0f, 0.05f, 0.05f, 1.0f});
    const auto sun = scene.createEntity("Sun");
    reg.get<TransformComponent>(sun).rotation = math::Quat::fromEuler(Vec3{math::radians(-40.0f), math::radians(-90.0f), 0.0f});  // travels toward +x: lights the wall's -x face
    reg.emplace<DirectionalLightComponent>(sun).intensity = 3.0f;
    const auto vol = scene.createEntity("GI");
    reg.get<TransformComponent>(vol).position = Vec3{0.0f, 1.5f, 0.0f};
    auto& v = reg.emplace<GIVolumeComponent>(vol);
    v.size = Vec3{5.0f, 3.0f, 6.0f};
    v.probesX = 6, v.probesY = 3, v.probesZ = 6;
    v.raysPerProbe = 128;
    scene.updateTransforms();

    VirtualFileSystem vfs;
    GIVolumes gi(vfs, nullptr, nullptr, nullptr, nullptr);
    gi.update(scene, 0.016);
    CHECK(gi.baking());
    gi.waitIdle();
    gi.update(scene, 0.016);  // publishes the grid
    REQUIRE(gi.volumes().size() == 1);
    const auto& c = reg.get<GIVolumeComponent>(vol);
    CHECK(c.baked);
    CHECK(c.bakedProbes == 108);
    CHECK(c.bakedTriangles == 2 + 12);
    CHECK(gi.volumes()[0].data.size() == 4 + 108 * 3);

    // Nothing changed: no new bake. Moving the wall re-bakes after the calm delay.
    gi.update(scene, 0.016);
    CHECK(!gi.baking());
    reg.get<TransformComponent>(scene.findByName("RedWall")).position.x = 3.0f;
    scene.updateTransforms();
    gi.update(scene, 0.1);
    CHECK(!gi.baking());  // still moving / not calm long enough
    for (int i = 0; i < 8 && !gi.baking(); ++i) gi.update(scene, 0.1);
    CHECK(gi.baking());
    gi.waitIdle();
    gi.update(scene, 0.016);

    // The grid as the shader reads it: probes next to the wall (last column) get redder light
    // than the ones on the far side.
    const auto& d = gi.volumes()[0].data;
    auto redness = [&](u32 x) {
        float r = 0.0f, g = 0.0f;
        for (u32 z = 0; z < 6; ++z)
            for (u32 y = 0; y < 3; ++y) {
                const math::Vec4 a = d[4 + ((z * 3 + y) * 6 + x) * 3];
                if (a.x >= 0.0f) r += a.x, g += a.y;
            }
        return r / std::max(g, 1e-6f);
    };
    CHECK(redness(5) > redness(0) * 1.2f);
    CHECK(redness(5) > 1.2f);
    gi::BakeScene s = gi.buildScene(*GIVolumes::gather(scene, nullptr, nullptr));
    CHECK(s.triangleCount() == 14);
    CHECK(s.lights.size() == 1);
}
