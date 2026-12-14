#include "agr/physics3d/Traversal3D.hpp"
#include <algorithm>
#include <cmath>
#include "agr/scene/Reflection.hpp"

namespace agr {

using math::Vec3;

namespace {

constexpr Vec3 kUp{0.0f, 1.0f, 0.0f};

Vec3 horizontal(Vec3 v) { return {v.x, 0.0f, v.z}; }

Vec3 moveTowards(Vec3 from, Vec3 to, float maxDelta) {
    const Vec3 d = to - from;
    const float l = math::length(d);
    if (l <= maxDelta || l < 1e-6f) return to;
    return from + d * (maxDelta / l);
}

float moveTowards(float from, float to, float maxDelta) {
    if (std::fabs(to - from) <= maxDelta) return to;
    return from + (to > from ? maxDelta : -maxDelta);
}

Vec3 yawDirection(float yaw) { return {-std::sin(yaw), 0.0f, -std::cos(yaw)}; }
float directionYaw(Vec3 d) { return std::atan2(-d.x, -d.z); }

float wrapAngle(float a) {
    while (a > math::kPi) a -= 2.0f * math::kPi;
    while (a < -math::kPi) a += 2.0f * math::kPi;
    return a;
}

float smoothstep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Ctx {
    const Traversal3DComponent& cfg;
    TraversalState3D& st;
    const TraversalInput3D& in;
    const TraversalBody3D& body;
    const TraversalQueries3D& q;
    float dt;
    float g;           // |gravity|
    float jumpSpeed;
    TraversalOutput3D out;

    std::optional<TraversalHit3D> ray(Vec3 o, Vec3 d, float maxDistance) const {
        if (!q.raycast) return std::nullopt;
        return q.raycast(o, d, maxDistance);
    }
    Vec3 facing() const { return st.yawValid ? yawDirection(st.yaw) : Vec3{0.0f, 0.0f, -1.0f}; }
    void setMode(TraversalMode3D m) {
        if (st.mode != m) st.modeTime = 0.0f;
        st.mode = m;
    }
    void face(Vec3 d) {
        d = horizontal(d);
        if (math::length(d) < 1e-3f) return;
        const float target = directionYaw(math::normalize(d));
        if (!st.yawValid) {
            st.yaw = target;
            st.yawValid = true;
            return;
        }
        const float maxStep = cfg.turnSpeed > 0.0f ? cfg.turnSpeed * dt : 2.0f * math::kPi;
        st.yaw = wrapAngle(st.yaw + std::clamp(wrapAngle(target - st.yaw), -maxStep, maxStep));
    }
    void refill() { st.airDashesLeft = std::max(cfg.airDashes, 0); }
};

// ---- Ledge -------------------------------------------------------------------------------------

struct LedgeFound {
    Vec3 hangFeet;
    Vec3 normal;
    float top = 0.0f;
    bool canClimb = false;
};

std::optional<LedgeFound> findLedge(const Ctx& c, Vec3 feet, Vec3 forward) {
    const auto& cfg = c.cfg;
    const float r = c.body.radius, h = c.body.height;
    const Vec3 origin = feet + kUp * (cfg.ledgeMinHeight * 0.85f);
    const auto wall = c.ray(origin, forward, r + cfg.ledgeReach);
    if (!wall || std::fabs(wall->normal.y) > 0.3f) return std::nullopt;
    const Vec3 n = math::normalize(horizontal(wall->normal));
    if (math::length(n) < 0.5f) return std::nullopt;
    const Vec3 probe = wall->point - n * 0.12f;
    const float startY = feet.y + cfg.ledgeMaxHeight + 0.15f;
    const float span = startY - origin.y + 0.05f;
    // A probe starting inside a ceiling or an overhang is moved down until it starts in the open.
    std::optional<TraversalHit3D> top;
    for (float drop = 0.0f; drop < span; drop += 0.2f) {
        top = c.ray({probe.x, startY - drop, probe.z}, -kUp, span - drop);
        if (!top || top->distance >= 0.02f) break;
    }
    if (!top || top->distance < 0.02f || top->normal.y < 0.7f) return std::nullopt;
    const float rel = top->point.y - feet.y;
    if (rel < cfg.ledgeMinHeight || rel > cfg.ledgeMaxHeight) return std::nullopt;
    // Nothing between the hands and the top (an overhang would trap the hands).
    const Vec3 handsOrigin{feet.x, top->point.y + 0.08f, feet.z};
    if (const auto block = c.ray(handsOrigin, forward, wall->distance + 0.2f); block && block->distance < wall->distance - 0.05f) return std::nullopt;
    LedgeFound f;
    f.normal = n;
    f.top = top->point.y;
    const Vec3 wallAt = {wall->point.x, 0.0f, wall->point.z};
    const Vec3 xz = wallAt + n * (r + 0.03f);
    f.hangFeet = {xz.x, f.top - h * 0.92f, xz.z};
    // Room to stand on top.
    const Vec3 standAt = top->point + kUp * 0.05f - n * r;
    f.canClimb = !c.ray(standAt, kUp, h - 0.05f) && !c.ray({standAt.x, f.top + h * 0.5f, standAt.z}, n, r + 0.05f);
    return f;
}

bool tryGrabLedge(Ctx& c) {
    const auto& cfg = c.cfg;
    if (!cfg.enableLedge || c.st.ledgeCooldown > 0.0f || c.body.velocity.y > 3.0f) return false;
    if (math::length(c.in.move) < 0.3f) return false;
    const Vec3 fwd = math::normalize(horizontal(c.in.move));
    const auto f = findLedge(c, c.body.position, fwd);
    if (!f) return false;
    c.st.wallNormal = f->normal;
    c.st.ledgeTop = f->top;
    c.st.canClimb = f->canClimb;
    c.setMode(TraversalMode3D::LedgeHanging);
    c.refill();
    c.st.jumpRising = false;
    c.st.jumpBuffer = 0.0f;
    c.out.teleport = f->hangFeet;
    c.out.velocity = Vec3{0.0f};
    c.out.gravityScale = 0.0f;
    c.st.yaw = directionYaw(-f->normal);
    c.st.yawValid = true;
    return true;
}

void startClimb(Ctx& c) {
    const float r = c.body.radius;
    c.st.climbFrom = c.body.position;
    const Vec3 onTop = horizontal(c.body.position) - c.st.wallNormal * (r * 2.0f + 0.12f);
    c.st.climbTo = {onTop.x, c.st.ledgeTop + 0.03f, onTop.z};
    c.setMode(TraversalMode3D::Climbing);
}

void stepLedge(Ctx& c) {
    auto& st = c.st;
    const auto& cfg = c.cfg;
    c.out.gravityScale = 0.0f;
    c.out.velocity = Vec3{0.0f};
    const Vec3 n = st.wallNormal;
    const Vec3 right = math::normalize(math::cross(-n, kUp));
    const float side = math::dot(c.in.move, right);
    const float toward = math::dot(c.in.move, -n);
    c.st.yaw = directionYaw(-n);
    if (st.modeTime > 0.12f) {
        if (st.jumpBuffer > 0.0f) {
            st.jumpBuffer = 0.0f;
            if (toward < -0.3f) {  // jump away from the wall
                c.out.velocity = n * cfg.wallJumpOut + kUp * (cfg.wallJumpUp * 0.9f);
                st.ledgeCooldown = 0.4f;
                st.controlLock = 0.2f;
                c.setMode(TraversalMode3D::Airborne);
                return;
            }
            if (st.canClimb) {
                startClimb(c);
                return;
            }
            c.out.velocity = kUp * (c.jumpSpeed * 0.65f);  // hop up to a higher ledge
            st.ledgeCooldown = 0.2f;
            c.setMode(TraversalMode3D::Airborne);
            return;
        }
        if (toward > 0.6f && st.canClimb && st.modeTime > 0.25f) {
            startClimb(c);
            return;
        }
        if (c.in.descend || toward < -0.6f) {
            c.out.velocity = n * 1.0f;
            st.ledgeCooldown = 0.45f;
            c.setMode(TraversalMode3D::Airborne);
            return;
        }
    }
    if (std::fabs(side) > 0.2f) {
        const float dir = side > 0.0f ? 1.0f : -1.0f;
        const Vec3 chest = c.body.position + kUp * (c.body.height * 0.6f);
        if (c.ray(chest, right * dir, c.body.radius + 0.06f)) return;  // blocked sideways
        const Vec3 next = c.body.position + right * (side * cfg.shimmySpeed * c.dt);
        const auto f = findLedge(c, {next.x, st.ledgeTop - c.body.height * 0.92f, next.z}, -n);
        if (!f || std::fabs(f->top - st.ledgeTop) > 0.15f) return;  // end of the ledge
        st.wallNormal = f->normal;
        st.ledgeTop = f->top;
        st.canClimb = f->canClimb;
        c.out.teleport = f->hangFeet;
    }
}

void stepClimb(Ctx& c) {
    auto& st = c.st;
    c.out.gravityScale = 0.0f;
    c.out.velocity = Vec3{0.0f};
    const float t = st.modeTime / std::max(c.cfg.climbUpTime, 0.05f);
    const float split = 0.6f;
    Vec3 p;
    if (t < split) {
        const float k = smoothstep(t / split);
        p = st.climbFrom;
        p.y = math::lerp(st.climbFrom.y, st.ledgeTop + 0.05f, k);
    } else {
        const float k = smoothstep((t - split) / (1.0f - split));
        const Vec3 up = {st.climbFrom.x, st.ledgeTop + 0.05f, st.climbFrom.z};
        p = math::lerp(up, st.climbTo, k);
    }
    c.out.teleport = p;
    if (t >= 1.0f) {
        c.out.teleport = st.climbTo;
        c.setMode(TraversalMode3D::Grounded);
        st.ledgeCooldown = 0.3f;
    }
}

// ---- Wall run -----------------------------------------------------------------------------------

bool tryWallRun(Ctx& c) {
    const auto& cfg = c.cfg;
    auto& st = c.st;
    if (!cfg.enableWallRun || c.body.velocity.y < -7.0f) return false;
    const Vec3 hv = horizontal(c.body.velocity);
    const float speed = math::length(hv);
    if (speed < cfg.walkSpeed * 0.6f) return false;
    const Vec3 dir = hv / speed;
    if (math::dot(c.in.move, dir) < 0.3f) return false;
    if (c.ray(c.body.position + kUp * 0.1f, -kUp, cfg.wallRunMinHeight + 0.1f)) return false;  // too close to the ground
    const Vec3 right = math::normalize(math::cross(dir, kUp));
    const Vec3 mid = c.body.position + kUp * (c.body.height * 0.5f);
    for (float s : {1.0f, -1.0f}) {
        const auto hit = c.ray(mid, right * s, c.body.radius + 0.45f);
        if (!hit || std::fabs(hit->normal.y) > 0.25f) continue;
        const Vec3 n = math::normalize(horizontal(hit->normal));
        if (math::dot(dir, -n) > 0.85f) continue;  // head-on: that is a ledge or a wall, not a run
        if (st.wallCooldown > 0.0f && math::dot(n, st.lastWallNormal) > 0.9f) continue;
        st.wallNormal = n;
        c.setMode(TraversalMode3D::WallRunning);
        c.refill();
        c.out.velocity.y = std::max(c.out.velocity.y * 0.5f, 1.2f);
        st.jumpRising = false;
        return true;
    }
    return false;
}

void leaveWall(Ctx& c, float cooldown) {
    c.st.lastWallNormal = c.st.wallNormal;
    c.st.wallCooldown = cooldown;
    c.setMode(TraversalMode3D::Airborne);
}

void stepWallRun(Ctx& c) {
    const auto& cfg = c.cfg;
    auto& st = c.st;
    if (c.body.grounded) {
        leaveWall(c, 0.0f);
        c.setMode(TraversalMode3D::Grounded);
        return;
    }
    const Vec3 mid = c.body.position + kUp * (c.body.height * 0.5f);
    const auto hit = c.ray(mid, -st.wallNormal, c.body.radius + 0.6f);
    if (!hit || std::fabs(hit->normal.y) > 0.3f) {
        leaveWall(c, 0.35f);
        return;
    }
    const Vec3 n = math::normalize(horizontal(hit->normal));
    st.wallNormal = n;
    Vec3 hv = horizontal(c.body.velocity);
    Vec3 tangent = hv - n * math::dot(hv, n);
    if (math::length(tangent) < 0.1f) tangent = math::cross(n, kUp) * (math::dot(math::cross(n, kUp), c.facing()) >= 0.0f ? 1.0f : -1.0f);
    tangent = math::normalize(tangent);
    if (st.jumpBuffer > 0.0f) {  // wall jump
        st.jumpBuffer = 0.0f;
        const float along = std::max(math::length(hv), cfg.walkSpeed) * 0.75f;
        c.out.velocity = n * cfg.wallJumpOut + tangent * along + kUp * cfg.wallJumpUp;
        st.controlLock = 0.18f;
        st.jumpRising = false;
        leaveWall(c, 0.4f);
        c.face(c.out.velocity);
        return;
    }
    if (st.modeTime > cfg.wallRunMaxTime || math::dot(c.in.move, tangent) < 0.1f) {
        c.out.velocity = horizontal(c.body.velocity) + n * 1.5f + kUp * c.body.velocity.y;
        leaveWall(c, 0.35f);
        return;
    }
    const float speed = moveTowards(math::length(hv), cfg.wallRunSpeed, cfg.acceleration * c.dt);
    const float vy = std::max(c.body.velocity.y, -3.0f);
    c.out.velocity = tangent * speed - n * 1.5f + kUp * vy;
    c.out.gravityScale = cfg.wallRunGravity;
    c.face(tangent);
}

// ---- Dash ---------------------------------------------------------------------------------------

bool tryDash(Ctx& c) {
    const auto& cfg = c.cfg;
    auto& st = c.st;
    if (!cfg.enableDash || st.dashCooldown > 0.0f) return false;
    const bool grounded = c.body.grounded && st.mode != TraversalMode3D::Airborne;
    if (!grounded && st.airDashesLeft <= 0) return false;
    if (!grounded) --st.airDashesLeft;
    st.dashDirection = math::length(c.in.move) > 0.2f ? math::normalize(horizontal(c.in.move)) : c.facing();
    st.dashCooldown = cfg.dashCooldown + cfg.dashDuration;
    st.invulnerable = cfg.dashInvulnerable;
    st.jumpRising = false;
    c.setMode(TraversalMode3D::Dashing);
    return true;
}

void stepDash(Ctx& c) {
    const auto& cfg = c.cfg;
    auto& st = c.st;
    const float duration = std::max(cfg.dashDuration, 0.02f);
    const Vec3 d = st.dashDirection;
    c.face(d);
    if (st.jumpBuffer > 0.0f && c.body.grounded) {  // dash jump keeps the momentum
        st.jumpBuffer = 0.0f;
        st.invulnerable = false;
        c.out.velocity = d * (cfg.runSpeed * 1.25f) + kUp * c.jumpSpeed;
        st.jumpRising = true;
        st.jumpCutDone = false;
        c.setMode(TraversalMode3D::Airborne);
        return;
    }
    if (st.modeTime >= duration) {
        st.invulnerable = false;
        c.out.velocity = d * cfg.runSpeed;
        c.setMode(c.body.grounded ? TraversalMode3D::Grounded : TraversalMode3D::Airborne);
        return;
    }
    c.out.velocity = d * (cfg.dashDistance / duration);
    c.out.gravityScale = 0.0f;
}

// ---- Swim ---------------------------------------------------------------------------------------

void stepSwim(Ctx& c, float depth) {
    const auto& cfg = c.cfg;
    auto& st = c.st;
    const float h = c.body.height;
    c.out.gravityScale = 0.0f;
    c.refill();
    st.jumpRising = false;
    const float floatFeet = st.waterSurface - h * cfg.floatDepth;
    const bool atSurface = c.body.position.y >= floatFeet - 0.2f;
    if (st.jumpBuffer > 0.0f && atSurface) {  // jump out of the water
        st.jumpBuffer = 0.0f;
        c.out.velocity = horizontal(c.body.velocity) + kUp * (c.jumpSpeed * 0.85f);
        st.jumpRising = true;
        st.jumpCutDone = true;
        c.setMode(TraversalMode3D::Airborne);
        return;
    }
    const float speed = cfg.swimSpeed * (c.in.run ? 1.45f : 1.0f);
    Vec3 target = horizontal(c.in.move) * speed + st.waterFlow;
    float vy;
    if (c.in.descend) vy = -cfg.swimVerticalSpeed;
    else if (c.in.jump && !atSurface) vy = cfg.swimVerticalSpeed;
    else vy = std::clamp((floatFeet - c.body.position.y) * 2.5f, -cfg.swimVerticalSpeed, cfg.swimVerticalSpeed);
    target.y = vy;
    (void)depth;
    c.out.velocity = moveTowards(c.body.velocity, target, 10.0f * c.dt);
    c.face(math::length(horizontal(c.in.move)) > 0.1f ? c.in.move : horizontal(c.body.velocity));
}

// ---- Grapple ------------------------------------------------------------------------------------

bool tryGrapple(Ctx& c) {
    const auto& cfg = c.cfg;
    auto& st = c.st;
    if (!cfg.enableGrapple) return false;
    Vec3 aim = c.in.aim;
    if (math::length(aim) < 0.1f) {
        const float a = math::radians(35.0f);
        aim = c.facing() * std::cos(a) + kUp * std::sin(a);
    }
    aim = math::normalize(aim);
    const Vec3 origin = c.body.position + kUp * (c.body.height * 0.8f);
    const auto hit = c.ray(origin, aim, cfg.grappleRange);
    if (!hit) return false;
    st.grappleAnchor = hit->point;
    st.grappleTarget = hit->entity;
    const Vec3 center = c.body.position + kUp * (c.body.height * 0.5f);
    st.ropeLength = std::max(math::length(center - hit->point), cfg.grappleMinLength);
    c.setMode(TraversalMode3D::Grappling);
    c.refill();
    st.jumpRising = false;
    return true;
}

void stepGrapple(Ctx& c) {
    const auto& cfg = c.cfg;
    auto& st = c.st;
    if (!c.in.grapple) {
        c.setMode(TraversalMode3D::Airborne);
        return;
    }
    Vec3 v = c.body.velocity;
    if (st.jumpBuffer > 0.0f) {  // let go with a kick
        st.jumpBuffer = 0.0f;
        v.y = std::max(v.y, 0.0f) + c.jumpSpeed * 0.6f;
        c.out.velocity = v;
        c.setMode(TraversalMode3D::Airborne);
        return;
    }
    c.out.gravityScale = 0.0f;
    v += c.body.gravity * c.dt;
    v += horizontal(c.in.move) * (cfg.acceleration * cfg.airControl * 0.6f * c.dt);  // pump the swing
    if (c.in.run) st.ropeLength = std::max(cfg.grappleMinLength, st.ropeLength - cfg.grappleReelSpeed * c.dt);
    const Vec3 center = c.body.position + kUp * (c.body.height * 0.5f);
    const Vec3 r = center - st.grappleAnchor;
    const float d = math::length(r);
    if (d > 1e-4f) {
        const Vec3 rn = r / d;
        const float predicted = math::length(center + v * c.dt - st.grappleAnchor);
        if (d >= st.ropeLength - 1e-3f || predicted > st.ropeLength) {
            const float vr = math::dot(v, rn);
            if (vr > 0.0f) v -= rn * vr;  // the rope does not stretch
            // Tangential motion still lengthens the rope over a step (chord): pull back to it.
            const float after = math::length(center + v * c.dt - st.grappleAnchor);
            if (after > st.ropeLength) v -= rn * std::min((after - st.ropeLength) / c.dt, cfg.grappleReelSpeed * 2.0f);
        }
    }
    const float sp = math::length(v);
    if (sp > cfg.grappleMaxSpeed) v *= cfg.grappleMaxSpeed / sp;
    c.out.velocity = v;
    c.face(v);
}

// ---- Ground / air -------------------------------------------------------------------------------

void stepLocomotion(Ctx& c) {
    const auto& cfg = c.cfg;
    auto& st = c.st;
    Vec3 v = c.body.velocity;
    // Right after a jump the capsule can still touch the ground for a step.
    const bool grounded = c.body.grounded && !(st.jumpRising && v.y > 0.1f);
    if (grounded) {
        c.setMode(TraversalMode3D::Grounded);
        st.coyote = cfg.coyoteTime;
        c.refill();
        st.jumpRising = false;
        st.lastWallNormal = Vec3{0.0f};
        st.wallCooldown = 0.0f;
    } else {
        c.setMode(TraversalMode3D::Airborne);
    }
    const float speed = c.in.run ? cfg.runSpeed : cfg.walkSpeed;
    const Vec3 target = horizontal(c.in.move) * speed;
    Vec3 hv = horizontal(v);
    if (grounded) {
        hv = moveTowards(hv, target, cfg.acceleration * c.dt);
    } else if (st.controlLock <= 0.0f) {
        const float accel = cfg.acceleration * cfg.airControl;
        if (math::length(target) > 0.05f) {
            // Never brake below the current speed in the direction held (keeps wall-jump / dash momentum).
            const Vec3 next = moveTowards(hv, target, accel * c.dt);
            const float hs = math::length(hv);
            hv = (hs > speed && math::dot(math::normalize(hv), math::normalize(target)) > 0.7f) ? math::normalize(next) * hs : next;
        } else {
            hv = moveTowards(hv, Vec3{0.0f}, accel * 0.2f * c.dt);
        }
    }
    v = {hv.x, v.y, hv.z};
    // Jump: buffered presses and coyote time.
    if (st.jumpBuffer > 0.0f && (grounded || st.coyote > 0.0f)) {
        st.jumpBuffer = 0.0f;
        st.coyote = 0.0f;
        v.y = c.jumpSpeed;
        st.jumpRising = true;
        st.jumpCutDone = false;
        c.setMode(TraversalMode3D::Airborne);
    }
    if (st.jumpRising) {
        if (!c.in.jump && !st.jumpCutDone && v.y > 0.0f) {
            v.y *= cfg.jumpCut;
            st.jumpCutDone = true;
        }
        if (v.y <= 0.0f) st.jumpRising = false;
    }
    if (st.mode == TraversalMode3D::Airborne) {
        c.out.gravityScale = v.y < 0.0f ? cfg.fallGravityScale : 1.0f;
        v.y = std::max(v.y, -cfg.maxFallSpeed);
    }
    c.out.velocity = v;
    c.face(math::length(target) > 0.05f ? target : hv);
    if (st.mode == TraversalMode3D::Airborne) {
        if (tryGrabLedge(c)) return;
        tryWallRun(c);
    }
}

} // namespace

std::string_view traversalModeName(TraversalMode3D mode) {
    switch (mode) {
    case TraversalMode3D::Grounded: return "Grounded";
    case TraversalMode3D::Airborne: return "Airborne";
    case TraversalMode3D::Dashing: return "Dashing";
    case TraversalMode3D::WallRunning: return "WallRunning";
    case TraversalMode3D::LedgeHanging: return "LedgeHanging";
    case TraversalMode3D::Climbing: return "Climbing";
    case TraversalMode3D::Swimming: return "Swimming";
    case TraversalMode3D::Grappling: return "Grappling";
    }
    return "?";
}

void latchTraversalInput3D(TraversalState3D& st, bool jump, bool dash, bool grapple) {
    if (jump && !st.prevJump) st.jumpPressed = true;
    if (dash && !st.prevDash) st.dashPressed = true;
    if (grapple && !st.prevGrapple) st.grapplePressed = true;
    st.prevJump = jump;
    st.prevDash = dash;
    st.prevGrapple = grapple;
}

TraversalOutput3D stepTraversal3D(const Traversal3DComponent& cfg, TraversalState3D& st, const TraversalInput3D& in,
                                  const TraversalBody3D& body, const TraversalQueries3D& q, float dt) {
    Ctx c{cfg, st, in, body, q, dt, math::length(body.gravity), 0.0f, {}};
    c.jumpSpeed = std::sqrt(2.0f * std::max(c.g, 0.01f) * std::max(cfg.jumpHeight, 0.0f));
    c.out.velocity = body.velocity;
    c.out.gravityScale = 1.0f;
    if (dt <= 0.0f) return c.out;

    if (!st.initialized) {  // spawned in the air: the air dashes are available
        st.initialized = true;
        st.airDashesLeft = std::max(cfg.airDashes, 0);
    }
    st.modeTime += dt;
    for (float* t : {&st.coyote, &st.jumpBuffer, &st.dashCooldown, &st.wallCooldown, &st.ledgeCooldown, &st.controlLock}) *t = std::max(*t - dt, 0.0f);
    if (st.jumpPressed) st.jumpBuffer = std::max(cfg.jumpBufferTime, dt);
    const bool dashReq = st.dashPressed, grappleReq = st.grapplePressed;
    st.jumpPressed = st.dashPressed = st.grapplePressed = false;

    // Water under the feet.
    float depth = 0.0f;
    bool inWater = false;
    if (cfg.enableSwim && q.water) {
        float surface = 0.0f;
        Vec3 flow{0.0f};
        if (q.water(body.position + kUp * 0.05f, surface, flow)) {
            inWater = true;
            depth = surface - body.position.y;
            st.waterSurface = surface;
            st.waterFlow = flow;
        }
    }
    const float h = body.height;
    // Leaving the water with a jump: not caught back until falling again.
    const bool jumpingOut = st.jumpRising && body.velocity.y > 0.0f && st.mode == TraversalMode3D::Airborne;
    const bool swimDeep = inWater && !jumpingOut && (depth > h * 0.6f || (st.mode == TraversalMode3D::Swimming && depth > h * 0.4f));

    switch (st.mode) {
    case TraversalMode3D::Climbing: stepClimb(c); break;
    case TraversalMode3D::LedgeHanging: stepLedge(c); break;
    case TraversalMode3D::Grappling:
        if (swimDeep) {
            c.setMode(TraversalMode3D::Swimming);
            stepSwim(c, depth);
        } else {
            stepGrapple(c);
        }
        break;
    case TraversalMode3D::Dashing: stepDash(c); break;
    default:
        if (swimDeep) {
            if (st.mode != TraversalMode3D::Swimming) c.setMode(TraversalMode3D::Swimming);
            if (dashReq && cfg.enableDash && st.dashCooldown <= 0.0f) {  // underwater burst
                st.dashCooldown = cfg.dashCooldown;
                c.out.velocity = (math::length(in.move) > 0.2f ? math::normalize(horizontal(in.move)) : c.facing()) * (cfg.swimSpeed * 2.5f);
                c.out.gravityScale = 0.0f;
                break;
            }
            stepSwim(c, depth);
            break;
        }
        if (grappleReq && tryGrapple(c)) {
            stepGrapple(c);
            break;
        }
        if (dashReq && tryDash(c)) {
            stepDash(c);
            break;
        }
        if (st.mode == TraversalMode3D::WallRunning) {
            stepWallRun(c);
            if (st.mode == TraversalMode3D::WallRunning) break;
            if (st.mode == TraversalMode3D::Airborne && c.out.velocity.y > 0.0f) break;  // wall jump this step
        }
        if (st.mode == TraversalMode3D::Swimming) c.setMode(TraversalMode3D::Airborne);
        stepLocomotion(c);
        break;
    }
    c.out.yaw = st.yaw;
    c.out.turn = cfg.turnSpeed > 0.0f && st.yawValid;
    return c.out;
}

void registerTraversal3DComponent() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<Traversal3DComponent>()) return;
    using T = Traversal3DComponent;
    constexpr u32 kOut = FieldFlag_ReadOnly | FieldFlag_Transient;
    reg.add<T>("Traversal3D")
        .category("Physics 3D")
        .description("Advanced movement on the CharacterController3D: coyote jump, dash, wall run and wall jump, ledge grab and climb, swimming, grappling hook.")
        .field("walkSpeed", &T::walkSpeed, {.rangeMin = 0.0f, .rangeMax = 30.0f, .speed = 0.05f})
        .field("runSpeed", &T::runSpeed, {.rangeMin = 0.0f, .rangeMax = 40.0f, .speed = 0.05f})
        .field("acceleration", &T::acceleration, {.tooltip = "m/s² on the ground", .rangeMin = 0.0f, .rangeMax = 300.0f, .speed = 0.5f})
        .field("airControl", &T::airControl, {.tooltip = "Fraction of the acceleration in the air", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("turnSpeed", &T::turnSpeed, {.tooltip = "rad/s, 0 = never turn the entity", .rangeMin = 0.0f, .rangeMax = 60.0f, .speed = 0.1f})
        .field("jumpHeight", &T::jumpHeight, {.rangeMin = 0.0f, .rangeMax = 20.0f, .speed = 0.02f})
        .field("jumpCut", &T::jumpCut, {.tooltip = "Upward speed kept when jump is released early (variable height)", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("fallGravityScale", &T::fallGravityScale, {.rangeMin = 0.1f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("maxFallSpeed", &T::maxFallSpeed, {.rangeMin = 1.0f, .rangeMax = 100.0f, .speed = 0.1f})
        .field("coyoteTime", &T::coyoteTime, {.tooltip = "s to still jump after walking off an edge", .rangeMin = 0.0f, .rangeMax = 0.5f, .speed = 0.005f})
        .field("jumpBufferTime", &T::jumpBufferTime, {.tooltip = "s a jump pressed before landing is remembered", .rangeMin = 0.0f, .rangeMax = 0.5f, .speed = 0.005f})
        .field("enableDash", &T::enableDash)
        .field("dashDistance", &T::dashDistance, {.rangeMin = 0.0f, .rangeMax = 30.0f, .speed = 0.05f})
        .field("dashDuration", &T::dashDuration, {.rangeMin = 0.02f, .rangeMax = 2.0f, .speed = 0.005f})
        .field("dashCooldown", &T::dashCooldown, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("airDashes", &T::airDashes, {.rangeMin = 0.0f, .rangeMax = 10.0f})
        .field("dashInvulnerable", &T::dashInvulnerable, {.tooltip = "Invulnerable while dashing (read by the combat)"})
        .field("enableWallRun", &T::enableWallRun)
        .field("wallRunSpeed", &T::wallRunSpeed, {.rangeMin = 0.0f, .rangeMax = 40.0f, .speed = 0.05f})
        .field("wallRunMaxTime", &T::wallRunMaxTime, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("wallRunGravity", &T::wallRunGravity, {.rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("wallRunMinHeight", &T::wallRunMinHeight, {.tooltip = "m of air under the feet to start a wall run", .rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("wallJumpUp", &T::wallJumpUp, {.rangeMin = 0.0f, .rangeMax = 30.0f, .speed = 0.05f})
        .field("wallJumpOut", &T::wallJumpOut, {.rangeMin = 0.0f, .rangeMax = 30.0f, .speed = 0.05f})
        .field("enableLedge", &T::enableLedge)
        .field("ledgeReach", &T::ledgeReach, {.rangeMin = 0.05f, .rangeMax = 2.0f, .speed = 0.01f})
        .field("ledgeMinHeight", &T::ledgeMinHeight, {.tooltip = "m above the feet", .rangeMin = 0.2f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("ledgeMaxHeight", &T::ledgeMaxHeight, {.tooltip = "m above the feet", .rangeMin = 0.3f, .rangeMax = 6.0f, .speed = 0.01f})
        .field("climbUpTime", &T::climbUpTime, {.rangeMin = 0.05f, .rangeMax = 3.0f, .speed = 0.01f})
        .field("shimmySpeed", &T::shimmySpeed, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("enableSwim", &T::enableSwim)
        .field("swimSpeed", &T::swimSpeed, {.rangeMin = 0.0f, .rangeMax = 20.0f, .speed = 0.05f})
        .field("swimVerticalSpeed", &T::swimVerticalSpeed, {.rangeMin = 0.0f, .rangeMax = 20.0f, .speed = 0.05f})
        .field("floatDepth", &T::floatDepth, {.tooltip = "Fraction of the height under water when floating", .rangeMin = 0.1f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("enableGrapple", &T::enableGrapple)
        .field("grappleRange", &T::grappleRange, {.rangeMin = 1.0f, .rangeMax = 200.0f, .speed = 0.1f})
        .field("grappleReelSpeed", &T::grappleReelSpeed, {.tooltip = "m/s while run is held", .rangeMin = 0.0f, .rangeMax = 60.0f, .speed = 0.05f})
        .field("grappleMinLength", &T::grappleMinLength, {.rangeMin = 0.2f, .rangeMax = 20.0f, .speed = 0.01f})
        .field("grappleMaxSpeed", &T::grappleMaxSpeed, {.rangeMin = 1.0f, .rangeMax = 100.0f, .speed = 0.1f})
        .field("environmentMask", &T::environmentMask, {.tooltip = "Layers of walls, ledges and grapple points", .flags = FieldFlag_LayerMask})
        .field("autoInput", &T::autoInput, {.tooltip = "Read move_x / move_y / jump / run / dash / grapple / descend"})
        .field("cameraRelative", &T::cameraRelative, {.tooltip = "Move relative to the primary camera"})
        .field("inputMove", &T::inputMove, {.tooltip = "x = right, y = forward", .flags = FieldFlag_Transient})
        .field("inputRun", &T::inputRun, {.flags = FieldFlag_Transient})
        .field("inputJump", &T::inputJump, {.flags = FieldFlag_Transient})
        .field("inputDash", &T::inputDash, {.flags = FieldFlag_Transient})
        .field("inputGrapple", &T::inputGrapple, {.flags = FieldFlag_Transient})
        .field("inputDescend", &T::inputDescend, {.flags = FieldFlag_Transient})
        .field("aimDirection", &T::aimDirection, {.tooltip = "Grapple aim (world); zero = facing, raised 35°", .flags = FieldFlag_Transient})
        .field("mode", &T::mode,
               {.flags = kOut,
                .enumEntries = {{"Grounded", 0}, {"Airborne", 1}, {"Dashing", 2}, {"WallRunning", 3}, {"LedgeHanging", 4}, {"Climbing", 5}, {"Swimming", 6}, {"Grappling", 7}}})
        .field("invulnerable", &T::invulnerable, {.flags = kOut})
        .field("grappleAnchor", &T::grappleAnchor, {.flags = kOut});
}

} // namespace agr
