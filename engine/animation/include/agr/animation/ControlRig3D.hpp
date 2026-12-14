#pragma once
#include <span>
// Motion-driven control rig for 3D characters, solved after the animation clips and before
// the generic IK:
//  * foot contact read from the motion itself (sole height above the animated ground and foot
//    speed, with hysteresis), so the rig follows whatever clip or blend is playing;
//  * foot locking: a planted foot is pinned in the world (no sliding however the root moves),
//    released smoothly when the clip lifts it or when the leg would over-stretch;
//  * ground adaptation: each foot is probed against the real ground (terrains, physics bodies
//    through a hook, a ground plane), keeps its animated lift above it and is tilted to the
//    surface normal within a limit;
//  * pelvis adjustment: the hips drop so the lower foot reaches the ground and the legs never
//    hyper-extend;
//  * knees keep the animator's bend direction (the pole is taken from the animated pose);
//  * motion lean: the spine leans into acceleration and banks into turns;
//  * spring smoothing everywhere (frame-rate independent critically damped springs).
// SpringBone3D adds secondary motion (tails, hair, capes, antennae) reacting to the movement.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "agr/scene/Scene.hpp"

namespace agr {

/// A bone transform the rig wrote this frame, to give the clip's pose back next frame when no
/// clip animates that bone (else corrections would pile up frame after frame).
struct RigWrite {
    ecs::Entity bone{};
    math::Quat baseRotation{}, writtenRotation{};
    math::Vec3 basePosition{}, writtenPosition{};
};

/// Live state of one leg (read by the editor's Control rig panel and the tests).
struct ControlRigFootState {
    bool contact = false;        ///< Foot planted this frame (from the motion).
    float lockWeight = 0.0f;     ///< 0..1: how much the foot is pinned to `lockPosition`.
    math::Vec3 lockPosition{};   ///< World position the planted ankle is pinned to.
    math::Vec3 animatedAnkle{};  ///< Ankle from the clip, before the rig (world).
    math::Vec3 target{};         ///< Ankle position sent to the IK (world).
    math::Vec3 groundPoint{}, groundNormal{0, 1, 0};
    bool groundHit = false;
    float groundOffset = 0.0f;   ///< Smoothed height of the real ground relative to the animated one.
    float groundOffsetVel = 0.0f;
    float lift = 0.0f;           ///< Sole height above the animated ground (m).
    float speed = 0.0f;          ///< Horizontal speed of the animated ankle (m/s).
    math::Vec3 lastAnimated{};
    float plantedTime = 0.0f;    ///< Seconds since the foot was planted.
    u32 steps = 0;               ///< Plants since start (step counter).
};

struct ControlRigState {
    bool initialized = false;
    math::Vec3 lastRoot{};
    math::Vec3 velocity{}, velocityVel{};  ///< Smoothed root velocity (world) and its spring velocity.
    math::Vec3 acceleration{};
    float lastYaw = 0.0f, yawRate = 0.0f;
    float pelvisOffset = 0.0f, pelvisOffsetVel = 0.0f;
    math::Vec3 lean{}, leanVel{};          ///< Smoothed lean (x: pitch, z: roll), radians.
    ControlRigFootState left, right;
    std::vector<RigWrite> writes;
    u32 solves = 0;
};

/// On the character's root entity (the one that moves, with the Animator).
struct ControlRig3DComponent {
    ecs::Entity pelvis{};       ///< Hips bone (moved down / up by the pelvis adjustment).
    ecs::Entity leftThigh{}, rightThigh{};  ///< Upper leg bones; knee = first child, ankle = its first child.
    ecs::Entity leftKnee{}, rightKnee{}, leftAnkle{}, rightAnkle{};  ///< Optional (else first children).
    ecs::Entity spine{};        ///< Optional: bone leaning with the motion.

    float footHeight = 0.08f;   ///< Ankle height above the sole (m); "Mesurer" in the editor.
    float contactHeight = 0.05f;  ///< Sole lift under which a slow foot counts as planted.
    float contactSpeed = 0.6f;    ///< Ankle speed (m/s) under which a low foot counts as planted.
    float releaseTime = 0.12f;    ///< Seconds to blend a released lock back to the clip.
    float maxLockStretch = 0.25f; ///< Release a lock when it pulls the foot this far from the clip (m).

    bool adaptToGround = true;
    float probeUp = 0.6f, probeDown = 1.2f;  ///< Ground search above / below the animated foot (m).
    float maxStep = 0.5f;         ///< Largest height difference absorbed by a leg (m).
    bool alignFeet = true;
    float maxFootAngle = 0.6f;    ///< Radians of tilt toward the ground normal.
    bool groundPlane = true;      ///< Fallback ground: the plane y = groundHeight when nothing is hit.
    float groundHeight = 0.0f;

    bool adjustPelvis = true;
    float pelvisSmoothing = 0.08f;  ///< Spring half-life (s).
    float footSmoothing = 0.05f;

    bool motionLean = true;
    float leanAmount = 0.035f;  ///< Radians per m/s² of acceleration.
    float bankAmount = 0.05f;   ///< Radians per (m/s x rad/s) of turning.
    float maxLean = 0.3f;       ///< Radians.
    float leanSmoothing = 0.15f;

    float weight = 1.0f;
    bool enabled = true;

    ControlRigState state;  ///< Runtime only (not saved).
};

/// Secondary motion on the root bone of a chain of `boneCount` bones (tail, hair, cape strip,
/// antenna, ears): the bones lag behind, swing and settle back to their animated pose.
struct SpringBone3DComponent {
    i32 boneCount = 3;
    float stiffness = 0.35f;  ///< 0..1: pull back toward the animated pose per step.
    float damping = 0.25f;    ///< 0..1: velocity lost per step.
    float gravity = 0.0f;     ///< m/s² pulling the tips down (heavy hair, chains).
    float maxAngle = 1.2f;    ///< Radians from the animated direction.
    float weight = 1.0f;
    bool enabled = true;
    /// Runtime only: simulated tip positions and their previous positions (Verlet).
    std::vector<math::Vec3> particles, previous;
    std::vector<RigWrite> writes;
};

/// Ground probe: from `origin` straight down at most `maxDistance`; fills the hit point and
/// normal. The animation module checks terrains itself; physics plugins add their raycasts.
using GroundQuery = std::function<bool(Scene& scene, math::Vec3 origin, float maxDistance, math::Vec3& point, math::Vec3& normal)>;
/// Extra ground provider (3D physics...). Several can be set by name; empty function removes.
void setControlRigGroundQuery(const std::string& name, GroundQuery query);

/// Passes run by the animation system after every clip, rig, IK and spring bone of the frame (the
/// physics ragdolls write their bones here). Replaced / removed (empty) by name.
using PostAnimationPass = std::function<void(Scene& scene, float dt)>;
void setPostAnimationPass(const std::string& name, PostAnimationPass pass);
void runPostAnimationPasses(Scene& scene, float dt);

void registerControlRigComponents();

/// Solves every enabled ControlRig3D and SpringBone3D of the scene; returns how many rigs ran.
u32 solveControlRigs(Scene& scene, float dt);
u32 solveSpringBones(Scene& scene, float dt);

/// Ground under a point for the rigs (terrains, providers, then nothing).
bool controlRigGround(Scene& scene, math::Vec3 origin, float maxDistance, math::Vec3& point, math::Vec3& normal);

/// Finds the hips, thighs and spine of a skeleton under `root` by their names (Mixamo, Rigify,
/// Blender, Unreal, Unity humanoid conventions, French names) and fills the rig. Measures the
/// foot height from the current pose. Returns a French report of what was found / missing.
bool autoConfigureControlRig(Scene& scene, ecs::Entity root, ControlRig3DComponent& rig, std::string* report = nullptr);

/// Tuning presets of the contact, smoothing and lean settings (editor panel, MCP tools).
struct ControlRigPreset {
    const char* name;  ///< French label: "Marche réaliste", "Course", "Créature lourde", "Stylisé / cartoon"
    const char* id;    ///< walk, run, heavy, cartoon
    const char* tip;
    float contactHeight, contactSpeed, releaseTime, maxLockStretch, pelvisSmoothing, footSmoothing, leanAmount, bankAmount, maxLean;
};
std::span<const ControlRigPreset> controlRigPresets();
void applyControlRigPreset(ControlRig3DComponent& rig, const ControlRigPreset& preset);

/// Frame-rate independent critically damped spring toward `target` (half-life in seconds).
float springDamp(float current, float& velocity, float target, float halfLife, float dt);
math::Vec3 springDamp(math::Vec3 current, math::Vec3& velocity, math::Vec3 target, float halfLife, float dt);

} // namespace agr
