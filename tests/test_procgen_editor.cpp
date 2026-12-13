// Editor procedural tools (ProcGenTools.hpp) on a real scene: one undo step per action.
#include <doctest/doctest.h>

#include "agr/editor/ProcGenTools.hpp"
#include "agr/editor/GridMapEditing.hpp"
#include "agr/procgen/TerrainGen.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/twod/GridMap.hpp"

using namespace agr;
using namespace agr::editor;

TEST_SUITE("procgen editor") {

TEST_CASE("dungeon built as GridMap pieces, with markers, rebuilt cleanly") {
    Scene scene;
    registerRenderComponents();
    registerGridMapComponents();
    const auto grid = scene.createEntity("Donjon");
    scene.registry().emplace<GridMapComponent>(grid).palette = "cube, cube, sphere";
    procgen::DungeonSettings ds;
    ds.width = 32, ds.height = 32, ds.seed = 3;
    const procgen::Dungeon d = procgen::generateDungeon(ds);
    DungeonBuild3D o;
    o.floorItem = 0, o.wallItem = 1, o.doorItem = 2, o.wallLevels = 2;
    const DungeonBuildReport r = buildDungeonOnGridMap(scene, grid, d, o);
    u32 walk = 0, walls = 0, doors = 0;
    for (auto c : d.cells) walk += procgen::Dungeon::walkable(c), walls += c == procgen::DungeonCell::Wall, doors += c == procgen::DungeonCell::Door;
    CHECK(r.pieces == walk + walls * 2 + doors);
    CHECK(r.markers == 2 + d.spawns.size());
    CHECK_FALSE(scene.findByName("Départ").isNull());
    CHECK_FALSE(scene.findByName("Sortie").isNull());
    // A wall piece sits where the grid says, at the painted floor.
    const auto& g = scene.registry().get<GridMapComponent>(grid);
    for (i32 z = 0; z < d.height; ++z)
        for (i32 x = 0; x < d.width; ++x)
            if (d.at(x, z) == procgen::DungeonCell::Wall) {
                CHECK_FALSE(gridMapPieceAt(scene, grid, {x - d.width / 2, g.floor, z - d.height / 2}).isNull());
                x = d.width, z = d.height;  // first one is enough
            }
    // Rebuilding replaces everything (no duplicates).
    const DungeonBuildReport r2 = buildDungeonOnGridMap(scene, grid, d, o);
    CHECK(r2.removed == r.pieces + r.markers);
    usize kids = 0;
    scene.forEachChild(grid, [&](ecs::Entity) { ++kids; });
    CHECK(kids == r2.pieces + r2.markers);
}

TEST_CASE("dungeon on a tilemap, then wave function collapse learns from it") {
    TilemapComponent map;
    procgen::DungeonSettings ds;
    ds.width = 30, ds.height = 24, ds.seed = 9;
    const procgen::Dungeon d = procgen::generateDungeon(ds);
    buildDungeonOnTilemap(map, d, {});
    CHECK(map.width == 30u);
    CHECK(map.height == 24u);
    REQUIRE(map.tiles.size() == 30u * 24u);
    // Same layout, rows flipped (tilemap y goes up).
    CHECK(map.tiles[static_cast<usize>(23 - d.rooms[0].centerY()) * 30 + d.rooms[0].centerX()] == 0);
    procgen::WfcSettings ws;
    ws.width = 40, ws.height = 40, ws.seed = 2;
    i32 attempts = 0;
    const auto err = wfcFillTilemap(map, ws, &attempts);
    REQUIRE_FALSE(err.has_value());
    CHECK(map.width == 40u);
    CHECK(map.tiles.size() == 1600u);
    CHECK(attempts >= 1);
    TilemapComponent empty;
    empty.tiles.assign(16 * 10, -1);
    CHECK(wfcFillTilemap(empty, ws).has_value());  // nothing painted: explained, map untouched
    CHECK(empty.width == 16u);
}

TEST_CASE("scatter on a generated terrain: on the ground, spaced, slope rule kept") {
    Scene scene;
    registerRenderComponents();
    registerTerrainComponents();
    const auto te = scene.createEntity("Terrain");
    auto& t = scene.registry().emplace<TerrainComponent>(te);
    t.size = 64.0f, t.resolution = 65;
    procgen::generateTerrain(t, procgen::terrainPresetSettings(procgen::TerrainPreset::Hills, 4));
    ScatterOnTerrain o;
    o.asset = "cube";
    o.poisson.minDistance = 3.0f;
    o.maxSlopeDegrees = 25.0f;
    u32 placed = 0;
    const auto group = scatterOnTerrain(scene, te, o, &placed);
    REQUIRE_FALSE(group.isNull());
    CHECK(placed > 10u);
    const TerrainComponent& tc = scene.registry().get<TerrainComponent>(te);
    std::vector<math::Vec3> pos;
    scene.forEachChild(group, [&](ecs::Entity e) { pos.push_back(scene.registry().get<TransformComponent>(e).position); });
    CHECK(pos.size() == placed);
    for (usize i = 0; i < pos.size(); ++i) {
        CHECK(pos[i].y == doctest::Approx(terrain::heightAt(tc, pos[i].x, pos[i].z)).epsilon(1e-3));
        CHECK(terrain::normalAt(tc, pos[i].x, pos[i].z).y >= std::cos(25.0f * 0.0174533f) - 1e-4f);
        for (usize j = i + 1; j < pos.size(); ++j) {
            const float dx = pos[i].x - pos[j].x, dz = pos[i].z - pos[j].z;
            CHECK(dx * dx + dz * dz >= 9.0f - 1e-3f);
        }
    }
}

} // TEST_SUITE
