#pragma once
// 3D grid of placed pieces (Godot's GridMap): walls, floors, props snapped to cells, painted in the
// editor floor by floor. Each piece is an ordinary child entity at its cell's center (rendered
// with automatic instancing, with its colliders, prefabs and undo like any entity).
#include <string>
#include <vector>

#include "agr/core/Types.hpp"
#include "agr/math/Math.hpp"

namespace agr {

struct GridMapComponent {
    math::Vec3 cellSize{1.0f, 1.0f, 1.0f};
    /// Pieces that can be painted, comma-separated: "cube", "sphere", "plane", a model
    /// ("assets://walls/corner.glb") or a prefab ("assets://props/barrel.agrprefab").
    std::string palette = "cube";
    i32 item = 0;   ///< Editor: palette entry painted.
    i32 floor = 0;  ///< Editor: level painted (cells with y = floor).
};

/// Palette entries, trimmed.
std::vector<std::string> gridMapPalette(const GridMapComponent& g);

void registerGridMapComponents();

} // namespace agr
