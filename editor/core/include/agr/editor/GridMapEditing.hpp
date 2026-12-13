#pragma once
// Painting a GridMap (agr/twod/GridMap.hpp): cell under the mouse on the painted floor, placing
// and erasing pieces (child entities at cell centers).
#include <array>
#include <optional>

#include "agr/math/Geometry.hpp"
#include "agr/scene/Scene.hpp"
#include "agr/twod/GridMap.hpp"

namespace agr::editor {

class EditorContext;
using GridCell = std::array<i32, 3>;

/// Cell of `floor` hit by a world ray (the grid's local horizontal plane at the floor's bottom).
std::optional<GridCell> gridMapCellAt(const math::Mat4& gridWorld, const GridMapComponent& g, const math::Ray& ray);
/// Local position of a cell's center.
math::Vec3 gridMapCellCenter(const GridMapComponent& g, const GridCell& cell);
/// The piece occupying a cell (a child at its center), or null.
ecs::Entity gridMapPieceAt(Scene& scene, ecs::Entity grid, const GridCell& cell);
/// Places palette entry `item` in a cell (replacing what is there). No undo step: the caller
/// commits once per stroke. Returns the new piece, or null (bad entry, missing prefab).
/// `replace` false skips the search for an existing piece (bulk building into cleared cells)
/// and the transform update (call scene.updateTransforms() once at the end).
ecs::Entity gridMapPlace(Scene& scene, ecs::Entity grid, const GridCell& cell, i32 item, bool replace = true);
/// Removes the piece of a cell. Returns false when the cell was empty.
bool gridMapErase(Scene& scene, ecs::Entity grid, const GridCell& cell);

} // namespace agr::editor
