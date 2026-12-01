#pragma once
// Paths and path followers (Godot's Path2D / Path3D + PathFollow): patrols, rails, moving
// platforms, camera dollies. A Path's control points are its child entities, in hierarchy order,
// so they are placed, moved, undone and saved like any entity (gizmos, inspector, prefabs).
#include <vector>

#include "agr/math/Math.hpp"
#include "agr/scene/Scene.hpp"

namespace agr {

struct PathComponent {
    bool closed = false;  ///< The last point joins the first (loops, race tracks).
    bool smooth = true;   ///< Catmull-Rom curve through the points; off = straight segments.
    u32 samplesPerSegment = 12;
    math::Color color{0.95f, 0.65f, 0.15f, 1.0f};  ///< Drawn in the editor.
};

struct PathFollowComponent {
    enum class End : i32 { Loop = 0, PingPong = 1, Stop = 2 };
    enum class Orient : i32 { None = 0, Face2D = 1, Face3D = 2 };
    ecs::Entity path{};    ///< Entity with a Path.
    float speed = 2.0f;    ///< World units per second (negative: backwards).
    float offset = 0.0f;   ///< Distance travelled along the path.
    End end = End::Loop;
    Orient orient = Orient::Face2D;  ///< Face2D: turns around Z toward the motion; Face3D: -Z toward it, Y up.
    bool active = true;
};

/// A path sampled in world space: points and the distance from the start at each one.
struct PathCurve {
    std::vector<math::Vec3> points;
    std::vector<float> distances;
    bool closed = false;
    float length() const { return distances.empty() ? 0.0f : distances.back(); }
    struct Sample {
        math::Vec3 position{0.0f};
        math::Vec3 tangent{1.0f, 0.0f, 0.0f};  ///< Unit direction of travel.
    };
    /// Point at `distance` from the start (clamped, or wrapped for closed paths).
    Sample sample(float distance) const;
    /// Distance along the path of the point nearest to `p`.
    float nearestDistance(math::Vec3 p) const;
};

/// Builds the curve of a Path entity (world space, after Scene::updateTransforms).
PathCurve buildPathCurve(Scene& scene, ecs::Entity path);

/// Moves every active PathFollow along its path. Returns how many moved.
u32 updatePathFollowers(Scene& scene, float dt);

void registerPathComponents();

} // namespace agr
