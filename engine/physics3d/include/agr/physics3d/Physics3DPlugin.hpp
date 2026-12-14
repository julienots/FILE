#pragma once
#include "agr/physics3d/Combat3D.hpp"
#include "agr/physics3d/Destruction3D.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/runtime/LineOfSight.hpp"
#include "agr/runtime/Plugin.hpp"

namespace agr {

/// Runs the 3D physics of the active scene at the fixed timestep and publishes
/// Collision3DEvent. Static plugin:
///     engine.plugins().addStatic(std::make_unique<Physics3DPlugin>());
class Physics3DWorld;
/// True when a collider (other than `ignore`'s own body or a parent body) is between the points.
bool lineBlocked(const Physics3DWorld& world, const Scene& scene, math::Vec3 from, math::Vec3 to, ecs::Entity ignore);

class Physics3DPlugin final : public Plugin {
public:
    PluginInfo info() const override;
    Status onLoad(Engine& engine) override;
    void onUnload(Engine& engine) override;
    void onFixedUpdate(Engine& engine, const FrameTime& time) override;
    void onUpdate(Engine& engine, const FrameTime& time) override;

    Physics3DWorld& world() { return *m_world; }

private:
    std::unique_ptr<Physics3DWorld> m_world;
    LineOfSightService m_lineOfSight;
    Destruction3DSystem m_destruction;
    Combat3DSystem m_combat;
    float m_hitstopLeft = 0.0f;     // real seconds of hitstop slow motion left
    f64 m_savedTimeScale = 1.0;  // audio occlusion
};

/// One fixed step of every Traversal3D character (before Physics3DWorld::step): reads its inputs,
/// runs the motor, sets the velocity, gravity and pose of its CharacterController3D.
void stepTraversalCharacters3D(Physics3DWorld& world, Scene& scene, float dt);

/// Ground under `origin` for ControlRig3D feet: casts straight down up to `maxDistance` and returns
/// the first static or kinematic surface, skipping dynamic props and character capsules. Registered
/// as the "physics3d" ground query while the plugin is loaded.
bool probeGround3D(Physics3DWorld& world, Scene& scene, math::Vec3 origin, float maxDistance, math::Vec3& point, math::Vec3& normal);

} // namespace agr
