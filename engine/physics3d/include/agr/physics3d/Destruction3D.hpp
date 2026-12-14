#pragma once
#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>
#include "agr/math/Math.hpp"
#include "agr/scene/Scene.hpp"

namespace agr {

class Physics3DWorld;
struct Collision3DEvent;

/// Breaks the entity into convex pieces (Voronoi fracture) that fly apart as dynamic bodies: when a
/// body or a character hits it faster than `breakSpeed`, when its `health` falls to 0 (combat) or
/// when a script sets `breakNow`. The mesh is the entity's DynamicMesh, its built-in MeshRenderer
/// shape, its MeshRenderer model or else its box Collider. The entity is deactivated (not deleted:
/// rewinds and the editor's stop restore it); the pieces fade out after `debrisLifetime`.
struct Destructible3DComponent {
    i32 pieces = 14;
    i32 seed = 1;
    float breakSpeed = 7.0f;        ///< m/s of impact; 0 = never broken by impacts.
    float maxHealth = 0.0f;         ///< > 0: breaks when `health` reaches 0.
    float clusterAtImpact = 0.55f;  ///< 0 = even pieces, 1 = all small pieces around the impact.
    float clusterRadius = 0.35f;    ///< m, scaled with the object.
    float explosion = 2.5f;         ///< m/s outward given to the pieces.
    float inheritImpact = 0.35f;    ///< Fraction of the hitting body's velocity given to the pieces.
    float debrisLifetime = 8.0f;    ///< s before the pieces shrink away (0 = they stay).
    float debrisFade = 0.8f;        ///< s of shrinking.

    // Runtime
    bool breakNow = false;          ///< Set by a script: breaks at the next fixed step.
    math::Vec3 breakPoint{0.0f};    ///< World point used with breakNow (zero = the center).
    float health = 0.0f;            ///< Set to maxHealth on the first step.
    bool healthReady = false;       ///< Runtime only (not saved).
    bool broken = false;
};

/// A piece of a broken Destructible3D (removed after its lifetime).
struct Debris3DComponent {
    float age = 0.0f;
    float lifetime = 8.0f;
    float fade = 0.8f;
    math::Vec3 baseScale{1.0f};
    math::Vec3 initialVelocity{0.0f};
    bool launched = false;
    ecs::Entity source;
};

/// Published when an entity breaks.
struct Destruction3DEvent {
    ecs::Entity entity;
    math::Vec3 point;
    u32 pieces = 0;
};

/// Breaks `e` now (no-op without a Destructible3D or a usable mesh, or when already broken). Returns
/// the piece entities.
std::vector<ecs::Entity> breakDestructible3D(Scene& scene, ecs::Entity e, math::Vec3 impactPoint, math::Vec3 impactVelocity,
                                             const std::function<bool(const std::string& model, i32 meshIndex, std::vector<math::Vec3>& positions,
                                                                      std::vector<u32>& indices)>& modelMesh = {});

/// Drives the destructibles and their debris around Physics3DWorld::step.
class Destruction3DSystem {
public:
    static constexpr u32 kMaxDebris = 400;  ///< Oldest pieces start fading past this.

    /// Before the step: scripted breaks, health, debris launch / aging / removal.
    void beforeStep(Scene& scene, Physics3DWorld& world, float dt, std::vector<Destruction3DEvent>& broke);
    /// After the step: impacts from the collision events.
    void afterStep(Scene& scene, Physics3DWorld& world, const std::vector<Collision3DEvent>& events, std::vector<Destruction3DEvent>& broke);
    void reset() { m_prevVelocity.clear(); }

private:
    void snapshot(Scene& scene, Physics3DWorld& world);
    std::unordered_map<u64, math::Vec3> m_prevVelocity;
};

void registerDestruction3DComponents();

} // namespace agr
