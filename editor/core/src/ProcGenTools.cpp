#include "agr/editor/ProcGenTools.hpp"

#include <algorithm>
#include <cmath>

#include "agr/editor/GridMapEditing.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/procgen/Noise.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Prefab.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/twod/GridMap.hpp"

namespace agr::editor {

using math::Vec3;

DungeonBuildReport buildDungeonOnGridMap(Scene& scene, ecs::Entity grid, const procgen::Dungeon& d, const DungeonBuild3D& o) {
    DungeonBuildReport rep;
    auto* g = scene.registry().tryGet<GridMapComponent>(grid);
    if (!g) return rep;
    const i32 floor = g->floor;
    if (o.clearFirst) {
        std::vector<ecs::Entity> kids;
        scene.forEachChild(grid, [&](ecs::Entity c) { kids.push_back(c); });
        for (ecs::Entity c : kids) scene.destroyEntity(c);
        rep.removed = static_cast<u32>(kids.size());
    }
    // Centered on the grid's origin.
    const i32 ox = -d.width / 2, oz = -d.height / 2;
    auto place = [&](i32 x, i32 y, i32 z, i32 item) {
        if (item < 0) return;
        if (!gridMapPlace(scene, grid, {x + ox, y, z + oz}, item, !o.clearFirst).isNull()) ++rep.pieces;
    };
    for (i32 z = 0; z < d.height; ++z)
        for (i32 x = 0; x < d.width; ++x) {
            const procgen::DungeonCell c = d.at(x, z);
            if (procgen::Dungeon::walkable(c)) place(x, floor - 1, z, o.floorItem);
            if (c == procgen::DungeonCell::Wall)
                for (i32 l = 0; l < std::max(1, o.wallLevels); ++l) place(x, floor + l, z, o.wallItem);
            if (c == procgen::DungeonCell::Door) place(x, floor, z, o.doorItem);
        }
    if (o.markers) {
        g = scene.registry().tryGet<GridMapComponent>(grid);
        const GridMapComponent gc = *g;
        auto marker = [&](const std::string& name, i32 x, i32 z) {
            const auto e = scene.createEntity(name, grid);
            scene.registry().get<TransformComponent>(e).position = gridMapCellCenter(gc, {x + ox, floor, z + oz});
            ++rep.markers;
        };
        const auto& s = d.rooms[static_cast<usize>(d.startRoom)];
        const auto& e = d.rooms[static_cast<usize>(d.exitRoom)];
        marker("Départ", s.centerX(), s.centerY());
        marker("Sortie", e.centerX(), e.centerY());
        i32 enemies = 0, chests = 0;
        for (const auto& sp : d.spawns) marker(sp.treasure ? "Trésor " + std::to_string(++chests) : "Ennemi " + std::to_string(++enemies), sp.x, sp.y);
    }
    scene.updateTransforms();
    return rep;
}

void buildDungeonOnTilemap(TilemapComponent& map, const procgen::Dungeon& d, const DungeonBuild2D& o) {
    map.width = static_cast<u32>(d.width);
    map.height = static_cast<u32>(d.height);
    map.dataWidth = map.width;
    map.tiles.assign(static_cast<usize>(d.width) * d.height, -1);
    auto tileOf = [&](procgen::DungeonCell c) {
        switch (c) {
            case procgen::DungeonCell::Floor: return o.floorTile;
            case procgen::DungeonCell::Corridor: return o.corridorTile == -2 ? o.floorTile : o.corridorTile;
            case procgen::DungeonCell::Door: return o.doorTile == -2 ? o.floorTile : o.doorTile;
            case procgen::DungeonCell::Wall: return o.wallTile;
            case procgen::DungeonCell::Empty: return -1;
        }
        return -1;
    };
    // Tilemap rows go up (y = 0 at the bottom): flip so the map reads like the grid.
    for (i32 y = 0; y < d.height; ++y)
        for (i32 x = 0; x < d.width; ++x) map.tiles[static_cast<usize>(d.height - 1 - y) * d.width + x] = tileOf(d.at(x, y));
}

std::optional<std::string> wfcFillTilemap(TilemapComponent& map, const procgen::WfcSettings& settings, i32* attemptsOut) {
    const i32 w = static_cast<i32>(map.width), h = static_cast<i32>(map.height), dw = static_cast<i32>(std::max(1u, map.dataWidth));
    std::vector<i32> sample(static_cast<usize>(w) * h, -1);
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x) {
            const usize i = static_cast<usize>(y) * dw + x;
            if (x < dw && i < map.tiles.size()) sample[static_cast<usize>(y) * w + x] = map.tiles[i];
        }
    const procgen::WfcRules rules = procgen::learnWfcRules(sample, w, h, false, -1);
    if (rules.tiles.size() < 2) return std::string("Peins d'abord un exemple avec au moins 2 tuiles différentes côte à côte.");
    procgen::WfcSettings s = settings;
    if (s.width <= 0) s.width = w;
    if (s.height <= 0) s.height = h;
    const auto out = procgen::runWfc(rules, s);
    if (!out) return std::string("Aucune carte possible avec ces règles (exemple trop contraint) : peins un exemple plus varié.");
    map.width = static_cast<u32>(s.width);
    map.height = static_cast<u32>(s.height);
    map.dataWidth = map.width;
    map.tiles = out->tiles;
    if (attemptsOut) *attemptsOut = out->attempts;
    return std::nullopt;
}

namespace {

ecs::Entity spawnAsset(Scene& scene, const std::string& entry, ecs::Entity parent) {
    const std::string_view ext = prefab::kExtension;
    if (entry.size() > ext.size() && entry.compare(entry.size() - ext.size(), ext.size(), ext) == 0) {
        auto inst = prefab::instantiate(scene, entry, parent);
        return inst ? inst.value() : ecs::Entity{};
    }
    const bool prim = entry == "cube" || entry == "sphere" || entry == "plane";
    const auto e = scene.createEntity(entry.rfind("assets://", 0) == 0 ? entry.substr(entry.find_last_of('/') + 1) : entry, parent);
    auto& mr = scene.registry().emplace<MeshRendererComponent>(e);
    if (prim) {
        mr.mesh = entry == "cube" ? PrimitiveMesh::Cube : entry == "sphere" ? PrimitiveMesh::Sphere : PrimitiveMesh::Plane;
    } else {
        mr.model = entry;
    }
    return e;
}

} // namespace

ecs::Entity scatterOnTerrain(Scene& scene, ecs::Entity terrainEntity, ScatterOnTerrain o, u32* placed) {
    if (placed) *placed = 0;
    const auto* tp = scene.registry().tryGet<TerrainComponent>(terrainEntity);
    if (!tp) return {};
    const TerrainComponent t = *tp;  // copy: creating entities may move components
    const float half = t.size * 0.5f;
    if (o.poisson.max.x <= o.poisson.min.x || o.poisson.max.y <= o.poisson.min.y) o.poisson.min = {-half, -half}, o.poisson.max = {half, half};
    o.poisson.min = {std::max(o.poisson.min.x, -half), std::max(o.poisson.min.y, -half)};
    o.poisson.max = {std::min(o.poisson.max.x, half), std::min(o.poisson.max.y, half)};
    o.poisson.maxPoints = std::min<u32>(o.poisson.maxPoints, 200000u);
    const float maxSlopeCos = std::cos(std::clamp(o.maxSlopeDegrees, 0.0f, 90.0f) * 0.0174533f);
    auto pts = procgen::poissonDisk(o.poisson);
    const auto group = scene.createEntity("Dispersion", terrainEntity);
    procgen::Random rng(o.poisson.seed, 0x5CA7u);
    u32 n = 0;
    for (const math::Vec2 p : pts) {
        if (n >= o.maxCount) break;
        const i32 cx = static_cast<i32>(std::floor((p.x + half) / std::max(1e-4f, terrain::spacing(t))));
        const i32 cz = static_cast<i32>(std::floor((p.y + half) / std::max(1e-4f, terrain::spacing(t))));
        if (terrain::isHole(t, cx, cz)) continue;
        const float y = terrain::heightAt(t, p.x, p.y);
        if (y < o.minHeight || y > o.maxHeight) continue;
        const Vec3 nrm = terrain::normalAt(t, p.x, p.y);
        if (nrm.y < maxSlopeCos) continue;
        const ecs::Entity e = spawnAsset(scene, o.asset, group);
        if (e.isNull()) break;  // missing prefab: stop rather than loop on errors
        auto& tr = scene.registry().get<TransformComponent>(e);
        tr.position = {p.x, y, p.y};
        const float sc = rng.range(std::min(o.minScale, o.maxScale), std::max(o.minScale, o.maxScale));
        tr.scale = tr.scale * sc;
        math::Quat q = o.randomYaw ? math::Quat::fromAxisAngle({0, 1, 0}, rng.range(0.0f, 6.2831853f)) : math::Quat::identity();
        if (o.alignToSlope) {
            const Vec3 axis = math::cross(Vec3{0, 1, 0}, nrm);
            const float l = math::length(axis);
            if (l > 1e-5f) q = math::Quat::fromAxisAngle(axis * (1.0f / l), std::acos(std::clamp(nrm.y, -1.0f, 1.0f))) * q;
        }
        tr.rotation = q;
        ++n;
    }
    scene.updateTransforms();
    if (placed) *placed = n;
    return group;
}

} // namespace agr::editor
