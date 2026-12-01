#pragma once
// Constructive solid geometry (Godot's CSG nodes): block out levels from boxes, spheres and
// cylinders combined by union, subtraction and intersection. A CsgShape whose parent is not a
// CsgShape is a root: it combines its own shape with its CsgShape children (each child first
// combined with its own children, in hierarchy order) and shows the result as a mesh
// (DynamicMesh + its MeshRenderer). Children are only operands. Rebuilt when any of them changes.
#include <vector>

#include "agr/math/Math.hpp"
#include "agr/scene/Scene.hpp"

namespace agr {

struct CsgShapeComponent {
    enum class Shape : i32 { Box = 0, Sphere = 1, Cylinder = 2 };
    enum class Operation : i32 { Union = 0, Subtract = 1, Intersect = 2 };
    Shape shape = Shape::Box;
    Operation operation = Operation::Union;  ///< How this shape combines with its parent shape.
    math::Vec3 size{1.0f, 1.0f, 1.0f};      ///< Full size (sphere / cylinder: diameter on x and z, height on y).
    u32 segments = 16;                       ///< Sphere / cylinder smoothness.
    float uvScale = 1.0f;                    ///< Texture repeats per world unit (box projection).
    u64 builtHash = 0;                       ///< Runtime: inputs of the last build (not saved).
};

/// A convex polygon (counter-clockwise seen from outside).
struct CsgPolygon {
    std::vector<math::Vec3> vertices;
};
using CsgSolid = std::vector<CsgPolygon>;

CsgSolid csgShape(const CsgShapeComponent& shape);                 ///< Centered on the origin.
CsgSolid csgTransform(const CsgSolid& solid, const math::Mat4& m);
CsgSolid csgUnion(const CsgSolid& a, const CsgSolid& b);
CsgSolid csgSubtract(const CsgSolid& a, const CsgSolid& b);
CsgSolid csgIntersect(const CsgSolid& a, const CsgSolid& b);
/// Volume enclosed by a closed solid (tests, debugging).
float csgVolume(const CsgSolid& solid);

/// Rebuilds the meshes of the CSG roots whose inputs changed. Returns how many were rebuilt.
u32 updateCsg(Scene& scene);

void registerCsgComponents();

} // namespace agr
