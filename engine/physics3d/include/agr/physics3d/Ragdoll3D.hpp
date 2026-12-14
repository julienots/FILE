#pragma once
#include <string>
#include <vector>
#include "agr/math/Math.hpp"
#include "agr/scene/Scene.hpp"

namespace agr {

class Physics3DWorld;

/// How a Ragdoll3D moves its skeleton.
enum class RagdollMode3D : i32 {
    Animated = 0,  ///< The animation drives the bones; the parts follow as kinematic hit boxes.
    Ragdoll = 1,   ///< Limp: physics drives the bones (death, knock-out, explosion).
    Powered = 2,   ///< Active ragdoll: the parts chase the animated pose with `strength`, hits push them.
};

/// One physics part of a ragdoll (a capsule on a bone segment).
struct RagdollPart3D {
    ecs::Entity bone;
    ecs::Entity part;            ///< Scene entity holding the RigidBody / Collider / Joint3D.
    i32 parent = -1;             ///< Index of the parent part.
    math::Mat4 boneInPart;       ///< Bone world = part world * boneInPart (scale removed).
    math::Vec3 boneScale{1.0f};  ///< Local scale of the bone, kept when its pose is written.
    math::Mat4 animated;         ///< Last animated world pose of the bone.
    math::Mat4 captured;         ///< Bone pose when the blend back to the animation started.
    math::Vec3 lastPosition{0.0f};
    bool hasAnimated = false;
    math::Vec3 lastTarget{0.0f};
    bool hasTarget = false;
    std::string role;
};

struct RagdollState3D {
    std::vector<RagdollPart3D> parts;
    bool built = false;
    RagdollMode3D applied = RagdollMode3D::Animated;
    float blend = 1.0f;          ///< 1 = bones fully from the animation (Animated).
    float still = 0.0f;          ///< s spent at rest in Ragdoll mode.
    float stagger = 0.0f;        ///< s of a hit reaction left (Powered strength lowered).
    u32 savedMask = 0xFFFFFFFFu;
    bool maskSaved = false;
    std::vector<std::pair<i32, math::Vec3>> pendingVelocity;
    bool changedThisStep = false;
    math::Vec3 backInPelvis{0.0f, 0.0f, 1.0f};  ///< The body's back, in the pelvis part's space.
};

/// Physics ragdoll generated from a humanoid skeleton (Mixamo, Rigify, Unreal, Unity, Blender or
/// French bone names): capsules on the pelvis, spine, chest, head, arms and legs, joined with
/// swing-twist cones and hinge knees / elbows, masses from `totalMass`. Hit reactions, a limp mode
/// and an active mode that follows the animation; gets back up by itself.
struct Ragdoll3DComponent {
    i32 mode = 0;                   ///< RagdollMode3D.
    float totalMass = 70.0f;        ///< kg.
    float strength = 0.85f;         ///< Powered: how hard the parts follow the animation (0..1).
    float hitStrength = 0.12f;      ///< Powered: strength right after a hit (staggering).
    float hitRecover = 0.7f;        ///< s back to full strength.
    float jointLimitScale = 1.0f;   ///< Scales every joint's range (stiffer < 1 < looser).
    float damping = 0.25f;          ///< Linear / angular damping of the parts.
    float friction = 0.7f;
    bool autoGetUp = false;         ///< Back to Animated once at rest for `getUpDelay`.
    float getUpDelay = 2.0f;
    float blendTime = 0.45f;        ///< s from the ragdoll pose back to the animation.
    i32 layer = 31;                 ///< Collision layer of the parts (the character's capsule ignores it).

    // Script inputs (runtime)
    math::Vec3 hitImpulse{0.0f};    ///< N·s applied once at hitPoint (then cleared).
    math::Vec3 hitPoint{0.0f};      ///< World point; the closest part takes the impulse.
    // Read only
    bool settled = false;
    bool faceUp = false;            ///< Lying on the back (choose the get-up clip).
    i32 partCount = 0;

    RagdollState3D state;           ///< Runtime only (not saved).
};

/// A part of a Ragdoll3D: raycasts and collisions on it lead back to the character.
struct RagdollPartComponent3D {
    ecs::Entity owner;
    std::string bone;
};

/// Finds the bones under `root`, creates the parts and their joints. Returns a French report.
bool buildRagdoll3D(Scene& scene, ecs::Entity root, Ragdoll3DComponent& rd, std::string* report = nullptr);
/// Removes the parts (editor: rebuild after a skeleton change).
void clearRagdoll3D(Scene& scene, Ragdoll3DComponent& rd);
/// Before Physics3DWorld::step: builds missing ragdolls, applies modes, drives the parts.
void stepRagdolls3D(Scene& scene, Physics3DWorld& world, float dt);
/// After the animation of the frame: records the animated pose, writes the physics pose on the bones.
void poseRagdollBones3D(Scene& scene, float dt);

void registerRagdoll3DComponents();

} // namespace agr
