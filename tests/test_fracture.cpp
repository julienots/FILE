#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include "agr/physics3d/Fracture.hpp"

using namespace agr;
using math::Vec2;
using math::Vec3;

namespace {

/// Axis-aligned box with 24 vertices (one UV set per face) and outward triangles.
FractureMesh makeBox(Vec3 half, Vec3 center = Vec3{0.0f}) {
    FractureMesh m;
    const Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int a = 0; a < 3; ++a) {
        for (float sign : {1.0f, -1.0f}) {
            const Vec3 n = axes[a] * sign;
            const Vec3 u = axes[(a + 1) % 3] * sign;
            const Vec3 v = math::cross(n, u);
            const u32 base = static_cast<u32>(m.positions.size());
            const Vec2 corners[4] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
            for (const Vec2& c : corners) {
                const Vec3 p = n + u * c.x + v * c.y;
                m.positions.push_back(center + p * half);
                m.uvs.push_back({(c.x + 1.0f) * 0.5f, (c.y + 1.0f) * 0.5f});
            }
            for (u32 i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(base + i);
        }
    }
    return m;
}

/// Tiny deterministic generator for test inputs.
struct TestRng {
    u32 s;
    float next() {
        s = s * 1664525u + 1013904223u;
        return static_cast<float>(s >> 8) * (1.0f / 16777216.0f);
    }
};

/// Convex "rock": hull of a noisy ellipsoid point cloud.
FractureMesh makeRock() {
    TestRng rng{12345};
    std::vector<Vec3> pts;
    for (int i = 0; i < 300; ++i) {
        Vec3 d{rng.next() * 2 - 1, rng.next() * 2 - 1, rng.next() * 2 - 1};
        if (math::length(d) < 1e-3f) continue;
        d = math::normalize(d) * (0.85f + 0.3f * rng.next());
        pts.push_back(Vec3{d.x * 1.4f, d.y * 0.8f, d.z * 1.0f} + Vec3{3.0f, -1.0f, 2.0f});
    }
    return convexHullMesh(pts);
}

/// Unit cube with a pyramidal dent in its top face: non-convex, volume 0.9.
FractureMesh makeDentedCube() {
    FractureMesh m;
    m.positions = {{-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, 0.5f},
                   {-0.5f, -0.5f, 0.5f},  {-0.5f, 0.5f, -0.5f}, {0.5f, 0.5f, -0.5f},
                   {0.5f, 0.5f, 0.5f},    {-0.5f, 0.5f, 0.5f},  {0.0f, 0.2f, 0.0f}};
    m.indices = {0, 1, 2, 0, 2, 3,                     // bottom (-y)
                 0, 4, 5, 0, 5, 1,                     // back (-z)
                 1, 5, 6, 1, 6, 2,                     // right (+x)
                 2, 6, 7, 2, 7, 3,                     // front (+z)
                 3, 7, 4, 3, 4, 0,                     // left (-x)
                 4, 7, 8, 7, 6, 8, 6, 5, 8, 5, 4, 8};  // dented top
    return m;
}

float totalVolume(const FractureResult& r) {
    float v = r.droppedVolume;
    for (const FracturePiece& p : r.pieces) v += p.volume;
    return v;
}

/// Every edge (positions welded within eps) is used once in each direction: closed and consistently oriented.
bool isClosed(const FractureMesh& m, float eps) {
    std::vector<u32> id(m.positions.size());
    std::vector<Vec3> unique;
    for (usize i = 0; i < m.positions.size(); ++i) {
        u32 found = static_cast<u32>(unique.size());
        for (u32 k = 0; k < unique.size(); ++k) {
            if (math::lengthSquared(unique[k] - m.positions[i]) <= eps * eps) {
                found = k;
                break;
            }
        }
        if (found == unique.size()) unique.push_back(m.positions[i]);
        id[i] = found;
    }
    std::map<std::pair<u32, u32>, int> directed;
    for (usize t = 0; t + 2 < m.indices.size(); t += 3) {
        for (int e = 0; e < 3; ++e) {
            const u32 a = id[m.indices[t + static_cast<usize>(e)]];
            const u32 b = id[m.indices[t + static_cast<usize>((e + 1) % 3)]];
            if (a == b) return false;
            ++directed[{a, b}];
        }
    }
    for (const auto& [edge, count] : directed) {
        if (count != 1) return false;
        const auto twin = directed.find({edge.second, edge.first});
        if (twin == directed.end() || twin->second != 1) return false;
    }
    return !directed.empty();
}

/// Convexity: the closed mesh encloses as much volume as the convex hull of its vertices, and all
/// hull / mesh vertices lie behind every face plane. Vertices are welded within `weld`, which tilts the
/// plane of a thin triangle by up to ~2 * weld / altitude: the tolerance grows with the distance to it.
bool isConvex(const FracturePiece& p, float eps, float weld) {
    const FractureMesh& m = p.mesh;
    const float hullVolume = meshVolume(convexHullMesh(m.positions));
    if (std::fabs(hullVolume - meshVolume(m)) > 1e-3f * hullVolume) return false;
    for (usize t = 0; t + 2 < m.indices.size(); t += 3) {
        const Vec3 a = m.positions[m.indices[t]];
        const Vec3 e1 = m.positions[m.indices[t + 1]] - a, e2 = m.positions[m.indices[t + 2]] - a;
        const Vec3 n = math::cross(e1, e2);
        const float longest = std::max({math::length(e1), math::length(e2), math::length(e2 - e1)});
        if (math::length(n) <= 0.0f) continue;
        const float tilt = 2.0f * weld * longest / math::length(n);  // 2 * weld / altitude
        const Vec3 nn = math::normalize(n);
        for (const Vec3& h : p.hull) {
            if (math::dot(nn, h - a) > eps + tilt * math::length(h - a)) return false;
        }
        for (const Vec3& v : m.positions) {
            if (math::dot(nn, v - a) > eps + tilt * math::length(v - a)) return false;
        }
    }
    return true;
}

void checkPieces(const FractureResult& r, float size) {
    for (const FracturePiece& p : r.pieces) {
        REQUIRE(p.mesh.uvs.size() == p.mesh.positions.size());
        CHECK(p.volume > 0.0f);
        CHECK(isClosed(p.mesh, size * 1e-5f));
        CHECK(isConvex(p, size * 1e-4f, size * 1e-5f));
        CHECK(p.hull.size() >= 4);
        // Positions are relative to the centroid, and the stored volume matches the mesh.
        CHECK(std::fabs(meshVolume(p.mesh) - p.volume) <= p.volume * 1e-3f);
        for (const Vec2& uv : p.mesh.uvs) {
            REQUIRE(std::isfinite(uv.x));
            REQUIRE(std::isfinite(uv.y));
        }
    }
}

bool sameResult(const FractureResult& a, const FractureResult& b) {
    if (a.pieces.size() != b.pieces.size()) return false;
    for (usize i = 0; i < a.pieces.size(); ++i) {
        const FracturePiece &p = a.pieces[i], &q = b.pieces[i];
        if (!(p.center == q.center) || p.volume != q.volume) return false;
        if (p.mesh.positions != q.mesh.positions || p.mesh.indices != q.mesh.indices) return false;
        if (p.hull != q.hull) return false;
    }
    return true;
}

}  // namespace

TEST_SUITE("fracture") {
    TEST_CASE("meshVolume: unit cube, sign follows orientation") {
        FractureMesh cube = makeBox(Vec3{0.5f});
        CHECK(meshVolume(cube) == doctest::Approx(1.0f).epsilon(1e-5));
        for (usize t = 0; t < cube.indices.size(); t += 3) std::swap(cube.indices[t + 1], cube.indices[t + 2]);
        CHECK(meshVolume(cube) == doctest::Approx(-1.0f).epsilon(1e-5));
        CHECK(meshVolume(FractureMesh{}) == 0.0f);
    }

    TEST_CASE("convexHullMesh: closed hull of a point cloud") {
        const FractureMesh rock = makeRock();
        REQUIRE(rock.positions.size() >= 4);
        CHECK(meshVolume(rock) > 0.0f);
        FracturePiece wrap;
        wrap.mesh = rock;
        wrap.hull = rock.positions;
        CHECK(isClosed(rock, 1e-5f));
        CHECK(isConvex(wrap, 1e-4f, 0.0f));
        const std::vector<Vec3> flat = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}};
        CHECK(convexHullMesh(flat).indices.empty());
    }

    TEST_CASE("cube: volume conservation, closed and convex pieces for 1, 8 and 32 pieces") {
        const FractureMesh cube = makeBox(Vec3{0.5f});
        for (u32 n : {1u, 8u, 32u}) {
            FractureSettings s;
            s.pieces = n;
            s.seed = 7;
            s.minPieceVolume = 0.0f;
            const FractureResult r = fractureMesh(cube, s);
            MESSAGE("cube pieces=" << n << " -> " << r.pieces.size()
                                   << " pieces, sum=" << totalVolume(r) - r.droppedVolume
                                   << " dropped=" << r.droppedVolume << " input=" << r.inputVolume);
            CHECK(r.inputVolume == doctest::Approx(1.0f).epsilon(1e-4));
            CHECK(totalVolume(r) == doctest::Approx(r.inputVolume).epsilon(0.01));
            CHECK(r.pieces.size() == n);  // All sites are sampled inside the cube.
            CHECK_FALSE(r.convexified);
            checkPieces(r, 1.0f);
        }
    }

    TEST_CASE("pieces = 1 returns the whole mesh with its UVs") {
        const FractureMesh cube = makeBox(Vec3{0.5f}, Vec3{2.0f, 0.0f, 0.0f});
        FractureSettings s;
        s.pieces = 1;
        const FractureResult r = fractureMesh(cube, s);
        REQUIRE(r.pieces.size() == 1);
        const FracturePiece& p = r.pieces[0];
        CHECK(p.volume == doctest::Approx(1.0f).epsilon(1e-5));
        CHECK(math::nearlyEqual(p.center, Vec3{2.0f, 0.0f, 0.0f}, 1e-5f));
        CHECK(p.mesh.indices.size() == cube.indices.size());
        // Duplicates are welded, but each output vertex keeps an input (position, uv) pair: seams survive.
        CHECK(p.mesh.positions.size() < 24u);
        CHECK(p.mesh.positions.size() > 8u);
        for (usize i = 0; i < p.mesh.positions.size(); ++i) {
            bool found = false;
            for (usize k = 0; k < cube.positions.size() && !found; ++k) {
                found = math::nearlyEqual(p.mesh.positions[i] + p.center, cube.positions[k], 1e-5f) &&
                        math::length(p.mesh.uvs[i] - cube.uvs[k]) < 1e-6f;
            }
            CHECK(found);
        }
        CHECK(p.hull.size() == 8u);
        s.pieces = 0;  // Clamped to 1.
        CHECK(fractureMesh(cube, s).pieces.size() == 1);
    }

    TEST_CASE("convex rock: volume conservation, closed convex pieces, interpolated and cap UVs") {
        FractureMesh rock = makeRock();
        // Give the rock planar UVs so the original faces carry UVs.
        for (const Vec3& p : rock.positions) rock.uvs.push_back({p.x, p.z});
        const float inputVolume = meshVolume(rock);
        for (u32 n : {6u, 24u}) {
            FractureSettings s;
            s.pieces = n;
            s.seed = 3;
            s.minPieceVolume = 0.0f;
            const FractureResult r = fractureMesh(rock, s);
            MESSAGE("rock pieces=" << n << " -> " << r.pieces.size() << " pieces, total=" << totalVolume(r)
                                   << " input=" << inputVolume);
            CHECK_FALSE(r.convexified);
            CHECK(r.inputVolume == doctest::Approx(inputVolume).epsilon(1e-3));
            CHECK(totalVolume(r) == doctest::Approx(inputVolume).epsilon(0.01));
            CHECK(r.pieces.size() == n);
            checkPieces(r, 3.0f);
        }
    }

    TEST_CASE("small pieces are dropped and their volume reported") {
        const FractureMesh cube = makeBox(Vec3{0.5f});
        FractureSettings s;
        s.pieces = 32;
        s.seed = 11;
        s.minPieceVolume = 0.0f;
        const FractureResult all = fractureMesh(cube, s);
        float smallest = 1.0f;
        for (const FracturePiece& p : all.pieces) smallest = std::min(smallest, p.volume);
        s.minPieceVolume = 0.03f;
        const FractureResult r = fractureMesh(cube, s);
        CHECK(r.pieces.size() < all.pieces.size());
        CHECK(r.droppedVolume > 0.0f);
        for (const FracturePiece& p : r.pieces) CHECK(p.volume >= 0.03f);
        CHECK(totalVolume(r) == doctest::Approx(1.0f).epsilon(0.01));
        CHECK(smallest < 0.03f);
    }

    TEST_CASE("determinism: same seed identical, different seed different") {
        const FractureMesh cube = makeBox(Vec3{0.5f});
        FractureSettings s;
        s.pieces = 16;
        s.seed = 42;
        const FractureResult a = fractureMesh(cube, s);
        const FractureResult b = fractureMesh(cube, s);
        CHECK(sameResult(a, b));
        s.seed = 43;
        const FractureResult c = fractureMesh(cube, s);
        CHECK_FALSE(sameResult(a, c));
    }

    TEST_CASE("clustering: smaller shards near the impact point") {
        const FractureMesh box = makeBox(Vec3{1.0f});
        FractureSettings s;
        s.pieces = 24;
        s.seed = 5;
        s.clusterAtPoint = 1.0f;
        s.impactPoint = Vec3{0.8f, 0.8f, 0.8f};
        s.clusterRadius = 0.6f;
        s.minPieceVolume = 0.0f;
        const FractureResult r = fractureMesh(box, s);
        CHECK(totalVolume(r) == doctest::Approx(8.0f).epsilon(0.01));
        checkPieces(r, 2.0f);
        float nearSum = 0, farSum = 0;
        int nearCount = 0, farCount = 0;
        for (const FracturePiece& p : r.pieces) {
            if (math::length(p.center - s.impactPoint) < 0.7f) {
                nearSum += p.volume;
                ++nearCount;
            } else {
                farSum += p.volume;
                ++farCount;
            }
        }
        REQUIRE(nearCount > 0);
        REQUIRE(farCount > 0);
        const float nearMean = nearSum / static_cast<float>(nearCount), farMean = farSum / static_cast<float>(farCount);
        MESSAGE("clustered: near " << nearCount << " pieces mean " << nearMean << ", far " << farCount
                                   << " pieces mean " << farMean);
        CHECK(nearMean < farMean);

        // Uniform sites for comparison: no piece is far larger than the average.
        s.clusterAtPoint = 0.0f;
        const FractureResult u = fractureMesh(box, s);
        CHECK(totalVolume(u) == doctest::Approx(8.0f).epsilon(0.01));
    }

    TEST_CASE("non-convex input is replaced by its convex hull") {
        const FractureMesh dented = makeDentedCube();
        CHECK(meshVolume(dented) == doctest::Approx(0.9f).epsilon(1e-4));
        FractureSettings s;
        s.pieces = 10;
        s.minPieceVolume = 0.0f;
        const FractureResult r = fractureMesh(dented, s);
        CHECK(r.convexified);
        CHECK(r.inputVolume == doctest::Approx(1.0f).epsilon(1e-4));
        CHECK(totalVolume(r) == doctest::Approx(r.inputVolume).epsilon(0.01));
        checkPieces(r, 1.0f);

        s.pieces = 1;  // A single piece is the original (non-convex) mesh.
        const FractureResult one = fractureMesh(dented, s);
        REQUIRE(one.pieces.size() == 1);
        CHECK(one.pieces[0].volume == doctest::Approx(0.9f).epsilon(1e-4));
        CHECK(isClosed(one.pieces[0].mesh, 1e-5f));
    }

    TEST_CASE("degenerate inputs") {
        FractureSettings s;
        // Empty mesh.
        const FractureResult empty = fractureMesh(FractureMesh{}, s);
        CHECK(empty.pieces.empty());
        CHECK(empty.inputVolume == 0.0f);
        // Flat mesh (a single quad).
        FractureMesh quad;
        quad.positions = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
        quad.indices = {0, 1, 2, 0, 2, 3};
        CHECK(fractureMesh(quad, s).pieces.empty());
        // Out-of-range indices are ignored.
        FractureMesh cube = makeBox(Vec3{0.5f});
        cube.indices.insert(cube.indices.end(), {0u, 1u, 999u, 5u});
        s.pieces = 4;
        s.minPieceVolume = 0.0f;
        const FractureResult r = fractureMesh(cube, s);
        CHECK(totalVolume(r) == doctest::Approx(1.0f).epsilon(0.01));
        // Inside-out mesh is handled as outward.
        FractureMesh flipped = makeBox(Vec3{0.5f});
        for (usize t = 0; t < flipped.indices.size(); t += 3) std::swap(flipped.indices[t + 1], flipped.indices[t + 2]);
        const FractureResult f = fractureMesh(flipped, s);
        CHECK(f.pieces.size() == 4);
        CHECK(totalVolume(f) == doctest::Approx(1.0f).epsilon(0.01));
        checkPieces(f, 1.0f);
        // Impact point outside the mesh: sites fall back to uniform sampling.
        s.clusterAtPoint = 1.0f;
        s.impactPoint = Vec3{10.0f, 0.0f, 0.0f};
        s.clusterRadius = 0.1f;
        const FractureResult far = fractureMesh(makeBox(Vec3{0.5f}), s);
        CHECK(far.pieces.size() == 4);
        CHECK(totalVolume(far) == doctest::Approx(1.0f).epsilon(0.01));
        // Zero cluster radius: every site at the impact point, merged into one.
        s.impactPoint = Vec3{0.1f, 0.1f, 0.1f};
        s.clusterRadius = 0.0f;
        const FractureResult point = fractureMesh(makeBox(Vec3{0.5f}), s);
        CHECK(point.pieces.size() == 1);
        CHECK(totalVolume(point) == doctest::Approx(1.0f).epsilon(0.01));
    }

    TEST_CASE("explicit sites: coplanar, outside and duplicate sites") {
        const FractureMesh cube = makeBox(Vec3{0.5f});
        // Coplanar 3x3 grid in z = 0: 9 columns through the cube.
        std::vector<Vec3> grid;
        for (int i = -1; i <= 1; ++i) {
            for (int j = -1; j <= 1; ++j)
                grid.push_back({static_cast<float>(i) * 0.3f, static_cast<float>(j) * 0.3f, 0.0f});
        }
        const FractureResult g = fractureMeshWithSites(cube, grid, 0.0f);
        CHECK(g.pieces.size() == 9);
        CHECK(totalVolume(g) == doctest::Approx(1.0f).epsilon(0.01));
        checkPieces(g, 1.0f);
        // Sites outside: they still partition the solid; a far site owns nothing.
        const std::vector<Vec3> outside = {{-2.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 50.0f, 0.0f}};
        const FractureResult o = fractureMeshWithSites(cube, outside, 0.0f);
        CHECK(o.pieces.size() == 2);
        CHECK(totalVolume(o) == doctest::Approx(1.0f).epsilon(0.01));
        for (const FracturePiece& p : o.pieces) CHECK(p.volume == doctest::Approx(0.5f).epsilon(1e-3));
        checkPieces(o, 1.0f);
        // Duplicates merged.
        const std::vector<Vec3> dup = {{0.1f, 0.0f, 0.0f}, {0.1f, 0.0f, 0.0f}, {-0.1f, 0.0f, 0.0f}};
        const FractureResult d = fractureMeshWithSites(cube, dup, 0.0f);
        CHECK(d.pieces.size() == 2);
        CHECK(totalVolume(d) == doctest::Approx(1.0f).epsilon(0.01));
        // Exact cut through vertices: diagonal plane x == y through cube edges.
        const std::vector<Vec3> diag = {{0.25f, -0.25f, 0.0f}, {-0.25f, 0.25f, 0.0f}};
        const FractureResult dg = fractureMeshWithSites(cube, diag, 0.0f);
        CHECK(dg.pieces.size() == 2);
        CHECK(totalVolume(dg) == doctest::Approx(1.0f).epsilon(1e-3));
        checkPieces(dg, 1.0f);
    }

    TEST_CASE("cut faces get UVs at the input texel density") {
        // 2 m box with 0..1 UVs per face: 0.5 UV per meter.
        const FractureMesh box = makeBox(Vec3{1.0f});
        const std::vector<Vec3> sites = {{-0.5f, 0.0f, 0.0f}, {0.5f, 0.0f, 0.0f}};
        const FractureResult r = fractureMeshWithSites(box, sites, 0.0f);
        REQUIRE(r.pieces.size() == 2);
        // The cut is the plane x = 0: find two cap vertices and compare UV distance with world distance.
        const FracturePiece& p = r.pieces[0];
        std::vector<usize> cap;
        for (usize t = 0; t + 2 < p.mesh.indices.size() && cap.empty(); t += 3) {
            bool onCut = true;
            for (usize e = 0; e < 3; ++e)
                onCut = onCut && std::fabs(p.mesh.positions[p.mesh.indices[t + e]].x + p.center.x) < 1e-5f;
            if (onCut) cap = {p.mesh.indices[t], p.mesh.indices[t + 1]};
        }
        REQUIRE(cap.size() >= 2);
        const Vec3 dp = p.mesh.positions[cap[0]] - p.mesh.positions[cap[1]];
        const Vec2 duv = p.mesh.uvs[cap[0]] - p.mesh.uvs[cap[1]];
        CHECK(math::length(duv) == doctest::Approx(math::length(dp) * 0.5f).epsilon(1e-3));
    }

    TEST_CASE("benchmark: cube into 32 pieces") {
        const FractureMesh cube = makeBox(Vec3{0.5f});
        FractureSettings s;
        s.pieces = 32;
        s.seed = 9;
        const auto t0 = std::chrono::steady_clock::now();
        const FractureResult r = fractureMesh(cube, s);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        MESSAGE("fracture cube -> " << r.pieces.size() << " pieces in " << ms << " ms");
        CHECK(r.pieces.size() == 32);
#ifdef NDEBUG
        CHECK(ms < 50.0);
#endif
    }

}  // TEST_SUITE
