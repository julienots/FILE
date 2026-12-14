#pragma once
#include <functional>
#include <optional>
#include <string_view>
#include "agr/math/Math.hpp"
#include "agr/scene/Scene.hpp"

namespace agr {

/// What a Traversal3D character is doing.
enum class TraversalMode3D : i32 {
    Grounded = 0,
    Airborne,
    Dashing,
    WallRunning,
    LedgeHanging,
    Climbing,
    Swimming,
    Grappling,
};
std::string_view traversalModeName(TraversalMode3D mode);

/// Runtime state of a Traversal3D character (never saved).
struct TraversalState3D {
    TraversalMode3D mode = TraversalMode3D::Airborne;
    bool initialized = false;
    float modeTime = 0.0f;          ///< s in the current mode.
    float coyote = 0.0f;            ///< s left to jump after leaving the ground.
    float jumpBuffer = 0.0f;        ///< s left on a jump pressed too early.
    bool jumpCutDone = false;
    bool jumpRising = false;        ///< In a jump that can still be cut short.
    float dashCooldown = 0.0f;
    i32 airDashesLeft = 0;
    math::Vec3 dashDirection{0.0f, 0.0f, -1.0f};
    math::Vec3 wallNormal{0.0f};    ///< Wall run, ledge.
    math::Vec3 lastWallNormal{0.0f};
    float wallCooldown = 0.0f;      ///< s before the last wall can be run again.
    float ledgeCooldown = 0.0f;
    float controlLock = 0.0f;       ///< s of reduced air control after a wall jump.
    float ledgeTop = 0.0f;          ///< y of the ledge's top surface.
    bool canClimb = false;
    math::Vec3 climbFrom{0.0f}, climbTo{0.0f};
    math::Vec3 grappleAnchor{0.0f};
    float ropeLength = 0.0f;
    ecs::Entity grappleTarget;
    float waterSurface = 0.0f;
    math::Vec3 waterFlow{0.0f};
    float yaw = 0.0f;               ///< Facing (radians around +Y, 0 = -Z).
    bool yawValid = false;
    bool invulnerable = false;
    // Input edges latched by the variable-rate update, consumed by the next fixed step.
    bool jumpPressed = false, dashPressed = false, grapplePressed = false;
    bool prevJump = false, prevDash = false, prevGrapple = false;
};

/// Advanced 3D movement on a CharacterController3D: run and jump with coyote time, a jump buffer and
/// a variable height, dash (ground / air, cooldown, invulnerability), wall run and wall jump, ledge
/// grab, shimmy and climb up, swimming in WaterVolume3D boxes and a grappling hook (pendulum rope
/// that can be reeled in). Scripts read `mode` and drive it through the input fields when
/// `autoInput` is off; with it on, the input actions move_x / move_y / jump / run / dash / grapple /
/// descend are read, relative to the primary camera.
struct Traversal3DComponent {
    // Ground and air
    float walkSpeed = 4.5f;
    float runSpeed = 7.5f;
    float acceleration = 45.0f;     ///< m/s² toward the target speed on the ground.
    float airControl = 0.45f;       ///< Fraction of the acceleration in the air.
    float turnSpeed = 14.0f;        ///< rad/s; 0 = the entity is not turned.
    float jumpHeight = 1.4f;
    float jumpCut = 0.45f;          ///< Upward speed kept when jump is released early.
    float fallGravityScale = 1.7f;  ///< Gravity multiplier while falling (snappier arcs).
    float maxFallSpeed = 32.0f;
    float coyoteTime = 0.12f;
    float jumpBufferTime = 0.14f;
    // Dash
    bool enableDash = true;
    float dashDistance = 5.0f;
    float dashDuration = 0.18f;
    float dashCooldown = 0.55f;
    i32 airDashes = 1;
    bool dashInvulnerable = true;
    // Wall run
    bool enableWallRun = true;
    float wallRunSpeed = 8.0f;
    float wallRunMaxTime = 1.3f;
    float wallRunGravity = 0.22f;   ///< Gravity multiplier along the wall.
    float wallRunMinHeight = 0.9f;  ///< m of air needed under the feet to start.
    float wallJumpUp = 6.8f;
    float wallJumpOut = 6.5f;
    // Ledge
    bool enableLedge = true;
    float ledgeReach = 0.45f;       ///< m in front of the capsule where a wall is looked for.
    float ledgeMinHeight = 1.0f;    ///< m above the feet, lowest grabbable top.
    float ledgeMaxHeight = 2.3f;    ///< m above the feet, highest grabbable top.
    float climbUpTime = 0.5f;
    float shimmySpeed = 1.6f;
    // Swim
    bool enableSwim = true;
    float swimSpeed = 3.2f;
    float swimVerticalSpeed = 2.6f;
    float floatDepth = 0.75f;       ///< Fraction of the height under the surface when floating.
    // Grapple
    bool enableGrapple = true;
    float grappleRange = 28.0f;
    float grappleReelSpeed = 9.0f;
    float grappleMinLength = 1.5f;
    float grappleMaxSpeed = 26.0f;
    u32 environmentMask = 0xFFFFFFFFu; ///< Layers of walls, ledges and grapple points.

    // Input
    bool autoInput = true;
    bool cameraRelative = true;
    math::Vec2 inputMove{0.0f};     ///< x = right, y = forward, -1..1 (world X / -Z without a camera).
    bool inputRun = false;
    bool inputJump = false;         ///< Held.
    bool inputDash = false;
    bool inputGrapple = false;      ///< Held: fire, reel in; released: let go.
    bool inputDescend = false;      ///< Dive under water, drop from a ledge.
    math::Vec3 aimDirection{0.0f};  ///< Grapple aim; zero = camera / facing, raised 35°.

    // Read only
    i32 mode = 1;                   ///< TraversalMode3D.
    bool invulnerable = false;
    math::Vec3 grappleAnchor{0.0f};

    TraversalState3D state;         ///< Runtime only (not saved).
};

// ---- Pure motor (no physics engine: tested with fake queries) ----

struct TraversalHit3D {
    math::Vec3 point;
    math::Vec3 normal;
    float distance = 0.0f;
    ecs::Entity entity;
};

/// The world around the character, answered by the physics (or by tests).
struct TraversalQueries3D {
    /// First static / kinematic surface along the ray (the character itself is skipped).
    std::function<std::optional<TraversalHit3D>(math::Vec3 origin, math::Vec3 direction, float maxDistance)> raycast;
    /// Water at a point: surface height and current.
    std::function<bool(math::Vec3 point, float& surfaceY, math::Vec3& flow)> water;
};

struct TraversalBody3D {
    math::Vec3 position;            ///< Feet.
    math::Vec3 velocity;
    bool grounded = false;
    float radius = 0.35f;
    float height = 1.8f;
    math::Vec3 gravity{0.0f, -9.81f, 0.0f};
};

struct TraversalInput3D {
    math::Vec3 move{0.0f};          ///< World, horizontal, length 0..1.
    bool run = false;
    bool jump = false;              ///< Held.
    bool grapple = false;           ///< Held.
    bool descend = false;
    math::Vec3 aim{0.0f};           ///< World direction (zero = facing raised).
};

struct TraversalOutput3D {
    math::Vec3 velocity;
    float gravityScale = 1.0f;      ///< Applied by the physics to this velocity.
    std::optional<math::Vec3> teleport;  ///< New feet position (ledge snap, climb).
    float yaw = 0.0f;
    bool turn = false;
};

/// One fixed step. Consumes the latched presses in `st`.
TraversalOutput3D stepTraversal3D(const Traversal3DComponent& cfg, TraversalState3D& st, const TraversalInput3D& in,
                                  const TraversalBody3D& body, const TraversalQueries3D& q, float dt);

/// Latches the press edges of the held inputs (call every frame, before the fixed steps).
void latchTraversalInput3D(TraversalState3D& st, bool jump, bool dash, bool grapple);

void registerTraversal3DComponent();

} // namespace agr
