#pragma once
// Procedural dungeons: binary space partition into rooms, corridors joining sibling partitions
// (every room reachable), optional extra loops (no single dead-end tree), doors where a
// corridor enters a room, walls around every walkable cell, a start room and an exit room as
// far as possible from it (by walking distance), and enemy / treasure spawn points.
// Output is a plain grid; the editor builds it as a GridMap (3D) or a Tilemap (2D).
#include <array>
#include <vector>

#include "agr/core/Types.hpp"

namespace agr::procgen {

enum class DungeonCell : u8 { Empty, Floor, Corridor, Door, Wall };

struct DungeonSettings {
    u32 seed = 7;
    i32 width = 48, height = 48;  ///< Cells (8..512).
    i32 minRoom = 5, maxRoom = 11;  ///< Room side in cells (walls excluded).
    i32 maxDepth = 5;               ///< BSP depth: up to 2^depth rooms.
    float loops = 0.2f;             ///< 0..1: share of extra corridors between nearby rooms.
    i32 corridorWidth = 1;          ///< 1..3.
    float spawnDensity = 0.02f;     ///< Spawn points per floor cell of a room (start room excluded).
};

struct DungeonRoom {
    i32 x = 0, y = 0, w = 0, h = 0;
    i32 centerX() const { return x + w / 2; }
    i32 centerY() const { return y + h / 2; }
};

struct DungeonSpawn {
    i32 x = 0, y = 0;
    i32 room = 0;
    bool treasure = false;  ///< Else an enemy.
};

struct Dungeon {
    i32 width = 0, height = 0;
    std::vector<DungeonCell> cells;  ///< Row-major (y * width + x).
    std::vector<DungeonRoom> rooms;
    i32 startRoom = 0, exitRoom = 0;
    std::vector<DungeonSpawn> spawns;
    DungeonCell at(i32 x, i32 y) const {
        return x < 0 || y < 0 || x >= width || y >= height ? DungeonCell::Empty : cells[static_cast<usize>(y) * width + x];
    }
    static bool walkable(DungeonCell c) { return c == DungeonCell::Floor || c == DungeonCell::Corridor || c == DungeonCell::Door; }
};

Dungeon generateDungeon(const DungeonSettings& settings);

/// Walking distance (4-neighbour steps) from a cell to every cell; -1 = unreachable or a wall.
std::vector<i32> dungeonDistances(const Dungeon& d, i32 fromX, i32 fromY);
/// True when every walkable cell can be reached from the start room.
bool dungeonConnected(const Dungeon& d);

} // namespace agr::procgen
