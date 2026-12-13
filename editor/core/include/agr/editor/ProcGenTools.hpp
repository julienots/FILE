#pragma once
// Editor side of procedural generation (agr/procgen): building a generated dungeon as GridMap
// pieces (3D) or tilemap cells (2D), filling a tilemap by wave function collapse learned from
// what is already painted, and scattering props over a terrain by Poisson disk sampling with
// slope / altitude rules. No undo step here: the caller commits once per action.
#include <optional>
#include <string>

#include "agr/procgen/Dungeon.hpp"
#include "agr/procgen/Poisson.hpp"
#include "agr/procgen/Wfc.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/scene/Scene.hpp"

namespace agr::editor {

struct DungeonBuild3D {
    i32 floorItem = 0;      ///< GridMap palette entry under walkable cells (-1: none).
    i32 wallItem = 0;       ///< Palette entry of the walls (-1: none).
    i32 doorItem = -1;      ///< Palette entry in doorways (-1: leave them open).
    i32 wallLevels = 2;     ///< Wall height in cells.
    bool clearFirst = true; ///< Remove the grid's existing pieces before building.
    bool markers = true;    ///< "Départ", "Sortie", "Ennemi n", "Trésor n" empty entities (scripts find them by name).
};

struct DungeonBuildReport {
    u32 pieces = 0, markers = 0, removed = 0;
};

/// Builds `d` in the GridMap `grid` at its painted floor (cells y = floor - 1 for floors,
/// floor .. floor + wallLevels - 1 for walls). Returns what was placed.
DungeonBuildReport buildDungeonOnGridMap(Scene& scene, ecs::Entity grid, const procgen::Dungeon& d, const DungeonBuild3D& options);

struct DungeonBuild2D {
    i32 floorTile = 0, wallTile = 1, doorTile = -2, corridorTile = -2;  ///< -2: same as the floor; -1: empty.
};
/// Resizes the tilemap to the dungeon and writes its cells.
void buildDungeonOnTilemap(TilemapComponent& map, const procgen::Dungeon& d, const DungeonBuild2D& options);

/// Learns adjacency from the tilemap's painted cells (empty cells ignored) and refills it at
/// `width` x `height` (0: keep). Returns the attempts used, or an error message.
std::optional<std::string> wfcFillTilemap(TilemapComponent& map, const procgen::WfcSettings& settings, i32* attemptsOut = nullptr);

struct ScatterOnTerrain {
    std::string asset = "sphere";  ///< "cube", "sphere", a model (.glb...) or a prefab (.agrprefab).
    procgen::PoissonSettings poisson;  ///< Area in the terrain's local XZ (default: the whole terrain).
    float maxSlopeDegrees = 30.0f;
    float minHeight = -1e9f, maxHeight = 1e9f;  ///< Local heights allowed (m).
    float minScale = 0.8f, maxScale = 1.25f;
    bool randomYaw = true;
    bool alignToSlope = false;
    u32 maxCount = 2000;
};
/// Places instances under a new child group of the terrain entity ("Dispersion"). Returns the
/// group, and the count in `placed`.
ecs::Entity scatterOnTerrain(Scene& scene, ecs::Entity terrainEntity, ScatterOnTerrain options, u32* placed = nullptr);

} // namespace agr::editor
