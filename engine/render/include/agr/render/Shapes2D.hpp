#pragma once
// Lines and filled polygons in 2D (Godot's Line2D / Polygon2D). Their points are the entity's
// child entities, in hierarchy order (like Path): placed with the gizmos, undone, saved with the
// scene. Drawn with the sprites (sorting layer, order in layer).
#include <array>
#include <vector>

#include "agr/math/Math.hpp"
#include "agr/scene/Scene.hpp"

namespace agr {

struct Line2DComponent {
    float width = 0.1f;   ///< World units.
    math::Color color{1.0f, 1.0f, 1.0f, 1.0f};
    bool closed = false;  ///< The last point joins the first.
    bool smooth = false;  ///< Catmull-Rom curve through the points.
    i32 sortingLayer = 0;
    i32 orderInLayer = 0;
    bool visible = true;
};

struct Polygon2DComponent {
    math::Color color{0.3f, 0.6f, 0.9f, 1.0f};
    i32 sortingLayer = 0;
    i32 orderInLayer = -1;  ///< Behind sprites of the same layer by default (backgrounds, platforms).
    bool visible = true;
};

/// World positions of the child entities of `e` (the shape's points).
std::vector<math::Vec3> shapePoints(Scene& scene, ecs::Entity e);
/// The polyline drawn for a Line2D: its points, smoothed when asked (closed lines end on the first point).
std::vector<math::Vec3> linePolyline(const std::vector<math::Vec3>& points, bool closed, bool smooth);
/// Quads (4 corners each: bl, br, tr, tl) covering a polyline of `width`, joined with miters
/// (limited to 4 x the half width at sharp turns).
std::vector<std::array<math::Vec3, 4>> lineQuads(const std::vector<math::Vec3>& polyline, float width, bool closed);
/// Ear-clipping triangulation of a simple polygon (convex or concave, either winding) in the XY
/// plane: triangles as indices into `points`. Empty when it is degenerate.
std::vector<u32> triangulatePolygon(const std::vector<math::Vec3>& points);

void registerShape2DComponents();

} // namespace agr
