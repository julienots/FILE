#include <doctest/doctest.h>

#include <chrono>
#include <cmath>

#include "agr/procgen/Dungeon.hpp"
#include "agr/procgen/Noise.hpp"
#include "agr/procgen/Poisson.hpp"
#include "agr/procgen/TerrainGen.hpp"
#include "agr/procgen/Wfc.hpp"

using namespace agr;
using namespace agr::procgen;

TEST_SUITE("procgen") {

TEST_CASE("random: deterministic, in range, uniform enough") {
    Random a(42), b(42), c(43);
    bool differ = false;
    for (int i = 0; i < 100; ++i) {
        const u32 x = a.next();
        CHECK(x == b.next());
        differ |= x != c.next();
    }
    CHECK(differ);
    Random r(7);
    int buckets[10] = {};
    for (int i = 0; i < 100000; ++i) {
        const float u = r.uniform();
        REQUIRE(u >= 0.0f);
        REQUIRE(u < 1.0f);
        ++buckets[static_cast<int>(u * 10.0f)];
        const i32 k = r.rangeInt(-3, 5);
        REQUIRE(k >= -3);
        REQUIRE(k <= 5);
    }
    for (int bkt : buckets) CHECK(std::abs(bkt - 10000) < 600);
}

TEST_CASE("noise: seeded, bounded, continuous, zero on the lattice") {
    Noise n(1), m(1), o(2);
    float maxAbs = 0.0f;
    bool differ = false;
    for (int i = 0; i < 2000; ++i) {
        const float x = static_cast<float>(i) * 0.137f, y = static_cast<float>(i) * 0.071f;
        const float v = n.perlin(x, y);
        CHECK(v == m.perlin(x, y));
        differ |= std::fabs(v - o.perlin(x, y)) > 1e-3f;
        maxAbs = std::max(maxAbs, std::fabs(v));
        CHECK(std::fabs(n.perlin(x, y) - n.perlin(x + 1e-3f, y)) < 0.01f);  // continuous
        const float f = n.fbm(x, y);
        CHECK(f >= -1.0f);
        CHECK(f <= 1.0f);
        const float r = n.ridged(x, y), b = n.billow(x, y);
        CHECK(r >= 0.0f);
        CHECK(r <= 1.0f);
        CHECK(b >= 0.0f);
        CHECK(b <= 1.0f);
        CHECK(std::fabs(n.perlin(x, y, 0.37f)) <= 1.0f);
    }
    CHECK(differ);
    CHECK(maxAbs > 0.4f);  // not degenerate
    CHECK(n.perlin(3.0f, 5.0f) == doctest::Approx(0.0f));
    const Noise::Cell c = n.cellular(2.3f, 4.7f);
    CHECK(c.f1 <= c.f2);
    CHECK(c.f1 < 1.5f);
}

TEST_CASE("terrain: every preset in range, deterministic, painted, borders of an island under the sea") {
    for (int p = 0; p < 6; ++p) {
        TerrainComponent t;
        t.size = 96.0f;
        t.resolution = 65;
        const TerrainGenSettings s = terrainPresetSettings(static_cast<TerrainPreset>(p), 99);
        const TerrainGenReport r = generateTerrain(t, s);
        CAPTURE(p);
        REQUIRE(t.heights.size() == 65u * 65u);
        CHECK(r.maxHeight > r.minHeight + s.amplitude * 0.2f);  // real relief
        CHECK(r.minHeight >= s.baseHeight - s.amplitude * 0.25f);
        CHECK(r.maxHeight <= s.baseHeight + s.amplitude * 1.25f);
        for (i32 w : t.splat) {
            const u32 u = static_cast<u32>(w);
            const u32 sum = (u & 0xFF) + ((u >> 8) & 0xFF) + ((u >> 16) & 0xFF) + (u >> 24);
            REQUIRE(sum >= 252u);
            REQUIRE(sum <= 258u);
        }
        TerrainComponent t2;
        t2.size = 96.0f;
        t2.resolution = 65;
        generateTerrain(t2, s);
        CHECK(t2.heights == t.heights);
    }
    TerrainComponent island;
    island.size = 128.0f;
    island.resolution = 65;
    generateTerrain(island, terrainPresetSettings(TerrainPreset::Island, 5));
    double center = 0.0, border = 0.0;
    int nc = 0, nb = 0;
    for (u32 z = 0; z < 65; ++z)
        for (u32 x = 0; x < 65; ++x) {
            const float h = static_cast<float>(island.heights[z * 65 + x]);
            const bool edge = x < 3 || z < 3 || x > 61 || z > 61;
            const bool mid = x > 24 && x < 40 && z > 24 && z < 40;
            if (edge) border += h, ++nb;
            if (mid) center += h, ++nc;
        }
    CHECK(center / nc > border / nb + 2000.0);  // 2 m higher in the middle
    TerrainComponent other;
    other.size = 128.0f;
    other.resolution = 65;
    generateTerrain(other, terrainPresetSettings(TerrainPreset::Island, 6));
    CHECK(other.heights != island.heights);
}

TEST_CASE("erosion: thermal erosion brings slopes down to the talus angle, hydraulic stays finite") {
    const u32 n = 33;
    std::vector<float> h(n * n, 0.0f);
    h[16 * n + 16] = 20.0f;  // a spike
    float massBefore = 0.0f;
    for (float v : h) massBefore += v;
    erodeThermal(h, n, 1.0f, 400, 35.0f);
    float massAfter = 0.0f;
    for (float v : h) massAfter += v;
    CHECK(massAfter == doctest::Approx(massBefore).epsilon(0.001));  // material moves, none is created or lost
    float maxSlope = 0.0f;
    for (u32 y = 0; y < n; ++y)
        for (u32 x = 0; x + 1 < n; ++x) maxSlope = std::max(maxSlope, std::fabs(h[y * n + x + 1] - h[y * n + x]));
    CHECK(maxSlope < std::tan(35.0f * 0.0174533f) + 0.15f);
    std::vector<float> hy(64 * 64);
    Noise noise(3);
    for (u32 i = 0; i < hy.size(); ++i) hy[i] = noise.fbm(static_cast<float>(i % 64) * 0.07f, static_cast<float>(i / 64) * 0.07f) * 10.0f;
    const std::vector<float> before = hy;
    HydraulicErosionSettings hs;
    hs.droplets = 20000;
    erodeHydraulic(hy, 64, 1.0f, hs, 11);
    float changed = 0.0f;
    for (u32 i = 0; i < hy.size(); ++i) {
        REQUIRE(std::isfinite(hy[i]));
        changed = std::max(changed, std::fabs(hy[i] - before[i]));
    }
    CHECK(changed > 0.01f);
    CHECK(changed < 10.0f);
}

TEST_CASE("dungeon: connected, walled, rooms apart, deterministic, spawns on floors") {
    for (u32 seed = 1; seed <= 12; ++seed) {
        DungeonSettings s;
        s.seed = seed;
        s.width = 40 + static_cast<i32>(seed) * 3;
        s.height = 44;
        const Dungeon d = generateDungeon(s);
        CAPTURE(seed);
        REQUIRE(d.rooms.size() >= 3u);
        CHECK(dungeonConnected(d));
        CHECK(d.startRoom != d.exitRoom);
        for (i32 y = 0; y < d.height; ++y)
            for (i32 x = 0; x < d.width; ++x) {
                if (!Dungeon::walkable(d.at(x, y))) continue;
                // Never open to the void.
                for (i32 dy = -1; dy <= 1; ++dy)
                    for (i32 dx = -1; dx <= 1; ++dx) REQUIRE(d.at(x + dx, y + dy) != DungeonCell::Empty);
                REQUIRE(x > 0);
                REQUIRE(y > 0);
                REQUIRE(x < d.width - 1);
                REQUIRE(y < d.height - 1);
            }
        for (usize a = 0; a < d.rooms.size(); ++a)
            for (usize b = a + 1; b < d.rooms.size(); ++b) {
                const DungeonRoom &A = d.rooms[a], &B = d.rooms[b];
                const bool overlap = A.x < B.x + B.w && B.x < A.x + A.w && A.y < B.y + B.h && B.y < A.y + A.h;
                CHECK_FALSE(overlap);
            }
        for (const DungeonSpawn& sp : d.spawns) CHECK(d.at(sp.x, sp.y) == DungeonCell::Floor);
        const Dungeon again = generateDungeon(s);
        CHECK(again.cells == d.cells);
    }
}

TEST_CASE("wave function collapse: learns adjacency, fills a bigger valid map, keeps fixed cells, refuses the impossible") {
    // Example: grass (0) never touches water (2) directly, sand (1) in between.
    const std::vector<i32> sample = {
        0, 0, 0, 1, 2, 2,  //
        0, 0, 1, 1, 2, 2,  //
        0, 0, 1, 2, 2, 2,  //
        0, 0, 0, 1, 1, 2,  //
    };
    const WfcRules rules = learnWfcRules(sample, 6, 4);
    REQUIRE(rules.tiles.size() == 3u);
    WfcSettings s;
    s.width = 24, s.height = 18, s.seed = 4;
    const auto out = runWfc(rules, s);
    REQUIRE(out.has_value());
    CHECK(wfcValid(rules, out->tiles, 24, 18));
    bool grassNextToWater = false;
    for (i32 y = 0; y < 18; ++y)
        for (i32 x = 0; x + 1 < 24; ++x) {
            const i32 a = out->tiles[static_cast<usize>(y * 24 + x)], b = out->tiles[static_cast<usize>(y * 24 + x + 1)];
            grassNextToWater |= (a == 0 && b == 2) || (a == 2 && b == 0);
        }
    CHECK_FALSE(grassNextToWater);
    std::vector<i32> fixed(24 * 18, kWfcFree);
    fixed[0] = 2;
    fixed[24 * 18 - 1] = 0;
    const auto fx = runWfc(rules, s, fixed);
    REQUIRE(fx.has_value());
    CHECK(fx->tiles[0] == 2);
    CHECK(fx->tiles[24 * 18 - 1] == 0);
    CHECK(wfcValid(rules, fx->tiles, 24, 18));
    // Water next to grass is forbidden: forcing it must be refused, not produce a broken map.
    std::vector<i32> bad(24 * 18, kWfcFree);
    bad[0] = 0;
    bad[1] = 2;
    CHECK_FALSE(runWfc(rules, s, bad).has_value());
    const auto again = runWfc(rules, s);
    REQUIRE(again.has_value());
    CHECK(again->tiles == out->tiles);
}

TEST_CASE("poisson disk: minimum distance kept, area covered, density thins out") {
    PoissonSettings s;
    s.min = {0, 0}, s.max = {40, 40};
    s.minDistance = 2.0f;
    const auto pts = poissonDisk(s);
    CHECK(pts.size() > 200u);  // dense packing: ~0.7 / (pi r²/4) per unit²
    for (usize i = 0; i < pts.size(); ++i) {
        REQUIRE(pts[i].x >= 0.0f);
        REQUIRE(pts[i].x < 40.0f);
        for (usize j = i + 1; j < pts.size(); ++j) {
            const float dx = pts[i].x - pts[j].x, dy = pts[i].y - pts[j].y;
            REQUIRE(dx * dx + dy * dy >= 4.0f - 1e-4f);
        }
    }
    CHECK(poissonDisk(s).size() == pts.size());
    s.density = [](math::Vec2 p) { return p.x < 20.0f ? 1.0f : 0.0f; };
    const auto half = poissonDisk(s);
    for (const auto& p : half) CHECK(p.x < 20.0f);
    CHECK(half.size() < pts.size() * 0.7);
}

} // TEST_SUITE

// Timings quoted in docs/PROCGEN.md. Skipped by default: agr_tests -ts="procgen bench" -nse
TEST_SUITE("procgen bench" * doctest::skip()) {
TEST_CASE("timings") {
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::time_point a) { return std::chrono::duration<double, std::milli>(Clock::now() - a).count(); };
    for (u32 res : {129u, 257u, 513u}) {
        TerrainComponent t;
        t.resolution = res;
        TerrainGenSettings s = terrainPresetSettings(TerrainPreset::Mountains, 3);
        const u32 drops = s.hydraulic.droplets;
        s.hydraulic.droplets = 0, s.thermalIterations = 0;
        auto t0 = Clock::now();
        generateTerrain(t, s);
        const double shape = ms(t0);
        s = terrainPresetSettings(TerrainPreset::Mountains, 3);
        t0 = Clock::now();
        generateTerrain(t, s);
        MESSAGE("terrain " << res << ": shape " << shape << " ms, full (" << drops << " drops/128^2) " << ms(t0) << " ms");
    }
    DungeonSettings d;
    d.width = 96, d.height = 64;
    auto t0 = Clock::now();
    for (int i = 0; i < 100; ++i) d.seed = static_cast<u32>(i), (void)generateDungeon(d);
    MESSAGE("dungeon 96x64: " << ms(t0) / 100.0 << " ms");
    const std::vector<i32> sample = {0, 0, 0, 1, 2, 2, 0, 0, 1, 1, 2, 2, 0, 0, 1, 2, 2, 2, 0, 0, 0, 1, 1, 2};
    const WfcRules rules = learnWfcRules(sample, 6, 4);
    WfcSettings w;
    w.width = 48, w.height = 48;
    t0 = Clock::now();
    for (int i = 0; i < 20; ++i) w.seed = static_cast<u32>(i), (void)runWfc(rules, w);
    MESSAGE("wfc 48x48: " << ms(t0) / 20.0 << " ms");
    PoissonSettings p;
    p.max = {100.0f, 100.0f}, p.minDistance = 2.0f;
    t0 = Clock::now();
    const auto pts = poissonDisk(p);
    MESSAGE("poisson 100x100 d=2: " << pts.size() << " points, " << ms(t0) << " ms");
}
}
