#pragma once
// Voronoi fracture of a closed triangle mesh into convex pieces (destruction: each piece becomes a
// physics body with a convex hull collider). Pure geometry: depends only on core types and math.
//
// Algorithm: Voronoi sites are scattered inside the solid (optionally clustered around an impact
// point). Each site's cell is the solid clipped by the bisector half-spaces of the other sites
// (Sutherland-Hodgman polygon clipping of every face, then a cap polygon built on each cut plane).
// Convex inputs are fractured exactly; original faces keep their interpolated UVs (planar UVs when the
// input has none) and cut faces get a planar projection on the dominant axis of the cut plane, scaled
// to the input's texel density. A NON-convex input is first replaced by its convex hull (robustness
// over ambition): pieces are always convex, and FractureResult::convexified tells the caller.
// Cost: O(sites * neighbours * cell size); a cube into 32 pieces takes ~1 ms (release build).
#include <span>
#include <vector>

#include "agr/core/Types.hpp"
#include "agr/math/Math.hpp"

namespace agr {

/// Triangle mesh, same layout as DynamicMeshComponent.
struct FractureMesh {
    std::vector<math::Vec3> positions;
    std::vector<math::Vec2> uvs;  ///< Optional: same count as positions, or empty.
    std::vector<u32> indices;     ///< Triangles (counter-clockwise seen from outside).
};

struct FractureSettings {
    u32 pieces = 12;               ///< Number of Voronoi sites (clamped to 1..256).
    u32 seed = 1;                  ///< Same seed + same mesh = same sites everywhere, identical output per build.
    float clusterAtPoint = 0.0f;   ///< 0 = sites uniform in the solid; 1 = all sites around impactPoint.
    math::Vec3 impactPoint{0.0f};  ///< Center of the clustered sites (input mesh space).
    float clusterRadius = 0.5f;    ///< Radius of the ball the clustered sites are drawn from.
    float minPieceVolume = 1e-5f;  ///< Pieces smaller than this are dropped (see FractureResult::droppedVolume).
};

struct FracturePiece {
    FractureMesh mesh;        ///< Closed, outward-facing triangles; positions relative to `center`.
    math::Vec3 center{0.0f};  ///< Volume-weighted centroid, in the input mesh's space.
    float volume = 0.0f;
    std::vector<math::Vec3> hull;  ///< Extreme vertices of the convex piece, relative to `center`.
};

struct FractureResult {
    std::vector<FracturePiece> pieces;
    float inputVolume = 0.0f;    ///< Volume of the fractured solid (the convex hull when `convexified`).
    float droppedVolume = 0.0f;  ///< Total volume of the pieces smaller than minPieceVolume.
    bool convexified = false;    ///< The input was not convex: its convex hull was fractured instead.
};

/// Fractures `mesh` into up to `s.pieces` convex pieces around seeded Voronoi sites.
/// pieces == 1 returns the whole input mesh (even non-convex) as a single piece.
/// An empty, flat or otherwise degenerate mesh returns an empty result.
FractureResult fractureMesh(const FractureMesh& mesh, const FractureSettings& s);

/// Same as fractureMesh with explicit Voronoi sites (custom patterns, tests). A site outside the
/// solid still owns the part of it closest to it; cells that miss the solid produce no piece.
/// Duplicate sites are merged.
FractureResult fractureMeshWithSites(const FractureMesh& mesh, std::span<const math::Vec3> sites,
                                     float minPieceVolume = 1e-5f);

/// Signed-volume integral of the triangles: positive for a closed mesh with outward faces.
float meshVolume(const FractureMesh& mesh);

/// Convex hull of a point cloud as a closed, outward-facing triangle mesh (no UVs).
/// Returns an empty mesh when the points are fewer than 4, coplanar or collinear.
FractureMesh convexHullMesh(std::span<const math::Vec3> points);

}  // namespace agr
