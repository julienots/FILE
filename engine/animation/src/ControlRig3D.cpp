#include "agr/animation/ControlRig3D.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <mutex>

#include "agr/animation/IK3D.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Reflection.hpp"
#include "agr/scene/Terrain.hpp"

namespace agr {

using math::Quat;
using math::Vec3;

namespace {

constexpr Vec3 kUp{0.0f, 1.0f, 0.0f};

struct Pose {
    Vec3 position;
    Quat rotation;
};

Pose worldPose(Scene& scene, ecs::Entity e) {
    Vec3 t, s;
    Quat r;
    math::decompose(scene.worldMatrix(e), t, r, s);
    return {t, math::normalize(r)};
}

Vec3 horizontal(Vec3 v) { return {v.x, 0.0f, v.z}; }

/// Shortest rotation taking unit vector a onto unit vector b, limited to maxAngle.
Quat fromTo(Vec3 a, Vec3 b, float maxAngle = 3.1416f) {
    const float d = std::clamp(math::dot(a, b), -1.0f, 1.0f);
    Vec3 axis = math::cross(a, b);
    const float len = math::length(axis);
    if (len < 1e-6f) return Quat::identity();
    axis = axis * (1.0f / len);
    return Quat::fromAxisAngle(axis, std::min(std::acos(d), maxAngle));
}

/// Local rotation such that the bone's world rotation becomes `r` * (its current world rotation).
Quat rotateInWorld(const Quat& local, const Quat& world, const Quat& r) { return math::normalize(local * (world.conjugate() * r * world)); }

bool sameRot(const Quat& a, const Quat& b) { return std::fabs(std::fabs(math::dot(a, b)) - 1.0f) < 1e-6f; }

/// Gives back the clip's pose for bones the rig touched last frame and no clip rewrote.
void restoreWrites(Scene& scene, std::vector<RigWrite>& writes) {
    auto& reg = scene.registry();
    for (const RigWrite& w : writes) {
        if (!scene.valid(w.bone)) continue;
        auto& t = reg.get<TransformComponent>(w.bone);
        if (sameRot(t.rotation, w.writtenRotation)) t.rotation = w.baseRotation;
        // Per axis: a clip may animate only some of them (a root bob on y, a sway on x).
        for (int c = 0; c < 3; ++c)
            if (std::fabs(t.position[c] - w.writtenPosition[c]) <= 1e-6f) t.position[c] = w.basePosition[c];
    }
    writes.clear();
}

void noteWrite(Scene& scene, std::vector<RigWrite>& writes, ecs::Entity bone) {
    if (!scene.valid(bone)) return;
    for (const RigWrite& w : writes)
        if (w.bone == bone) return;
    const auto& t = scene.registry().get<TransformComponent>(bone);
    writes.push_back({bone, t.rotation, t.rotation, t.position, t.position});
}

void finishWrites(Scene& scene, std::vector<RigWrite>& writes) {
    auto& reg = scene.registry();
    for (RigWrite& w : writes) {
        if (!scene.valid(w.bone)) continue;
        const auto& t = reg.get<TransformComponent>(w.bone);
        w.writtenRotation = t.rotation;
        w.writtenPosition = t.position;
    }
}

std::mutex& queriesMutex() {
    static std::mutex m;
    return m;
}
std::map<std::string, GroundQuery>& queries() {
    static std::map<std::string, GroundQuery> q;
    return q;
}

/// Minimal drop of the hip (along up) so that a leg of length `len` from `hip` reaches `target`.
float reachDrop(Vec3 hip, Vec3 target, float len) {
    const Vec3 d = hip - target;
    const float dd = math::dot(d, d);
    if (dd <= len * len) return 0.0f;
    const float dy = d.y, h2 = dd - dy * dy;
    if (h2 >= len * len) return std::max(0.0f, dy);  // too far sideways: just come down to its level
    return std::max(0.0f, dy - std::sqrt(len * len - h2));
}

struct Leg {
    ecs::Entity thigh, knee, ankle;
    ControlRigFootState* foot;
    Vec3 hip, kneePos, anklePos;
    Quat ankleRot;
    float length = 0.0f;
    bool valid = false;
};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool hasAny(const std::string& s, std::initializer_list<const char*> keys) {
    for (const char* k : keys)
        if (s.find(k) != std::string::npos) return true;
    return false;
}

bool endsWith(const std::string& s, const char* e) {
    const usize n = std::char_traits<char>::length(e);
    return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
}

/// -1 left, 1 right, 0 unknown.
int sideOf(const std::string& n) {
    if (hasAny(n, {"left", "gauche"}) || endsWith(n, ".l") || endsWith(n, "_l") || endsWith(n, "-l") || endsWith(n, " l") ||
        n.rfind("l_", 0) == 0 || n.rfind("l.", 0) == 0 || hasAny(n, {"_l_", ".l.", "_l.", ".l_"}) || endsWith(n, "_g") || endsWith(n, ".g"))
        return -1;
    if (hasAny(n, {"right", "droit"}) || endsWith(n, ".r") || endsWith(n, "_r") || endsWith(n, "-r") || endsWith(n, " r") ||
        n.rfind("r_", 0) == 0 || n.rfind("r.", 0) == 0 || hasAny(n, {"_r_", ".r.", "_r.", ".r_"}) || endsWith(n, "_d") || endsWith(n, ".d"))
        return 1;
    return 0;
}

bool helperBone(const std::string& n) {
    return hasAny(n, {"roll", "twist", "mch", "_ik", "ik_", ".ik", "ik.", "fk", "pole", "target", "ctrl", "_end", "end_", "nub", "socket"});
}

i32 subtreeDepth(Scene& scene, ecs::Entity e, i32 guard = 0) {
    i32 d = 0;
    if (guard > 64) return d;
    scene.forEachChild(e, [&](ecs::Entity c) { d = std::max(d, 1 + subtreeDepth(scene, c, guard + 1)); });
    return d;
}

// The child that continues a limb chain: skips helper bones and leaf props (meshes, markers)
// by preferring the deepest subtree, so "Knee" wins over a "Joint" sphere or a twist bone.
ecs::Entity chainChild(Scene& scene, ecs::Entity e) {
    ecs::Entity best{};
    i32 bestScore = -1000;
    if (!scene.valid(e)) return best;
    scene.forEachChild(e, [&](ecs::Entity c) {
        const auto* nc = scene.registry().tryGet<NameComponent>(c);
        const std::string n = nc ? lower(nc->name) : std::string{};
        const i32 score = subtreeDepth(scene, c) * 4 - (helperBone(n) ? 100 : 0);
        if (score > bestScore) {
            bestScore = score;
            best = c;
        }
    });
    return best;
}

} // namespace

float springDamp(float x, float& v, float target, float halfLife, float dt) {
    if (halfLife <= 1e-5f || dt <= 0.0f) {
        v = 0.0f;
        return dt > 0.0f ? target : x;
    }
    const float y = (4.0f * 0.69314718f) / halfLife * 0.5f;
    const float j0 = x - target, j1 = v + j0 * y, e = std::exp(-y * dt);
    v = e * (v - j1 * y * dt);
    return e * (j0 + j1 * dt) + target;
}

Vec3 springDamp(Vec3 x, Vec3& v, Vec3 target, float halfLife, float dt) {
    return {springDamp(x.x, v.x, target.x, halfLife, dt), springDamp(x.y, v.y, target.y, halfLife, dt),
            springDamp(x.z, v.z, target.z, halfLife, dt)};
}

void setControlRigGroundQuery(const std::string& name, GroundQuery query) {
    std::lock_guard lock(queriesMutex());
    if (query) queries()[name] = std::move(query);
    else queries().erase(name);
}

namespace {
std::mutex& passesMutex() {
    static std::mutex m;
    return m;
}
std::map<std::string, PostAnimationPass>& passes() {
    static std::map<std::string, PostAnimationPass> p;
    return p;
}
} // namespace

void setPostAnimationPass(const std::string& name, PostAnimationPass pass) {
    std::lock_guard lock(passesMutex());
    if (pass) passes()[name] = std::move(pass);
    else passes().erase(name);
}

void runPostAnimationPasses(Scene& scene, float dt) {
    std::vector<PostAnimationPass> run;
    {
        std::lock_guard lock(passesMutex());
        for (auto& [name, p] : passes()) run.push_back(p);
    }
    for (auto& p : run) p(scene, dt);
}

bool controlRigGround(Scene& scene, Vec3 origin, float maxDistance, Vec3& point, Vec3& normal) {
    bool hit = false;
    float best = maxDistance;
    // Terrains: ray in the terrain's local space (handles moved, rotated and scaled terrains).
    scene.registry().view<TerrainComponent>().each([&](ecs::Entity e, TerrainComponent& t) {
        const math::Mat4 world = scene.worldMatrix(e), inv = math::inverse(world);
        const Vec3 lo = inv.transformPoint(origin), ldRaw = inv.transformVector(Vec3{0.0f, -1.0f, 0.0f});
        const float scale = math::length(ldRaw);
        if (scale < 1e-6f) return;
        const math::Ray ray{lo, ldRaw * (1.0f / scale)};
        float d = 0.0f;
        if (!terrain::raycast(t, ray, best * scale, d)) return;
        const Vec3 lp = ray.at(d);
        const Vec3 wp = world.transformPoint(lp);
        const float wd = origin.y - wp.y;
        if (wd < 0.0f || wd > best) return;
        best = wd;
        point = wp;
        normal = math::normalize(math::transpose(inv).transformVector(terrain::normalAt(t, lp.x, lp.z)));
        if (math::length(normal) < 0.5f) normal = kUp;
        hit = true;
    });
    std::lock_guard lock(queriesMutex());
    for (auto& [name, q] : queries()) {
        Vec3 p, n;
        if (q(scene, origin, best, p, n)) {
            const float d = origin.y - p.y;
            if (d >= 0.0f && d <= best) {
                best = d, point = p, normal = math::length(n) > 0.5f ? math::normalize(n) : kUp, hit = true;
            }
        }
    }
    return hit;
}

void registerControlRigComponents() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<ControlRig3DComponent>()) return;
    reg.add<ControlRig3DComponent>("ControlRig3D")
        .category("Animation")
        .description("Motion-driven leg rig: feet planted from the motion (no sliding), adapted to the ground, pelvis adjusted, body leaning with the movement.")
        .field("pelvis", &ControlRig3DComponent::pelvis, {.tooltip = "Hips bone (lowered on uneven ground)"})
        .field("leftThigh", &ControlRig3DComponent::leftThigh, {.tooltip = "Left upper leg (knee and ankle: its first children)"})
        .field("rightThigh", &ControlRig3DComponent::rightThigh)
        .field("leftKnee", &ControlRig3DComponent::leftKnee, {.tooltip = "Optional (default: the child continuing the thigh chain)"})
        .field("rightKnee", &ControlRig3DComponent::rightKnee)
        .field("leftAnkle", &ControlRig3DComponent::leftAnkle, {.tooltip = "Optional (default: the child continuing the knee chain)"})
        .field("rightAnkle", &ControlRig3DComponent::rightAnkle)
        .field("spine", &ControlRig3DComponent::spine, {.tooltip = "Optional: leans into acceleration and turns"})
        .field("footHeight", &ControlRig3DComponent::footHeight, {.tooltip = "Ankle height above the sole (m)", .rangeMin = 0.0f, .rangeMax = 0.5f, .speed = 0.005f})
        .field("contactHeight", &ControlRig3DComponent::contactHeight, {.tooltip = "Sole lift under which a slow foot is planted (m)", .rangeMin = 0.0f, .rangeMax = 0.5f, .speed = 0.005f})
        .field("contactSpeed", &ControlRig3DComponent::contactSpeed, {.tooltip = "Foot speed under which a low foot is planted (m/s)", .rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("releaseTime", &ControlRig3DComponent::releaseTime, {.tooltip = "Seconds to give a released foot back to the clip", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.005f})
        .field("maxLockStretch", &ControlRig3DComponent::maxLockStretch, {.tooltip = "A planted foot is released when it lags this far behind the clip (m)", .rangeMin = 0.0f, .rangeMax = 2.0f, .speed = 0.005f})
        .field("adaptToGround", &ControlRig3DComponent::adaptToGround)
        .field("probeUp", &ControlRig3DComponent::probeUp, {.rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("probeDown", &ControlRig3DComponent::probeDown, {.rangeMin = 0.0f, .rangeMax = 5.0f, .speed = 0.01f})
        .field("maxStep", &ControlRig3DComponent::maxStep, {.tooltip = "Largest ground height difference absorbed by a leg (m)", .rangeMin = 0.0f, .rangeMax = 3.0f, .speed = 0.01f})
        .field("alignFeet", &ControlRig3DComponent::alignFeet)
        .field("maxFootAngle", &ControlRig3DComponent::maxFootAngle, {.flags = FieldFlag_Angle, .rangeMin = 0.0f, .rangeMax = 1.5f, .speed = 0.01f})
        .field("groundPlane", &ControlRig3DComponent::groundPlane, {.tooltip = "Use the plane y = groundHeight when nothing else is under the foot"})
        .field("groundHeight", &ControlRig3DComponent::groundHeight, {.speed = 0.01f})
        .field("adjustPelvis", &ControlRig3DComponent::adjustPelvis)
        .field("pelvisSmoothing", &ControlRig3DComponent::pelvisSmoothing, {.tooltip = "Spring half-life (s)", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.005f})
        .field("footSmoothing", &ControlRig3DComponent::footSmoothing, {.tooltip = "Spring half-life (s)", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.005f})
        .field("motionLean", &ControlRig3DComponent::motionLean)
        .field("leanAmount", &ControlRig3DComponent::leanAmount, {.tooltip = "Radians per m/s² of acceleration", .rangeMin = 0.0f, .rangeMax = 0.5f, .speed = 0.001f})
        .field("bankAmount", &ControlRig3DComponent::bankAmount, {.tooltip = "Extra lean into turns (x sideways acceleration)", .rangeMin = 0.0f, .rangeMax = 0.5f, .speed = 0.001f})
        .field("maxLean", &ControlRig3DComponent::maxLean, {.flags = FieldFlag_Angle, .rangeMin = 0.0f, .rangeMax = 1.2f, .speed = 0.01f})
        .field("leanSmoothing", &ControlRig3DComponent::leanSmoothing, {.rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.005f})
        .field("weight", &ControlRig3DComponent::weight, {.rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("enabled", &ControlRig3DComponent::enabled);
    reg.add<SpringBone3DComponent>("SpringBone3D")
        .category("Animation")
        .description("On the root bone of a chain (tail, hair, cape, antenna): the bones lag, swing with the movement and settle back.")
        .field("boneCount", &SpringBone3DComponent::boneCount, {.tooltip = "Bones in the chain (following the first child)", .rangeMin = 1.0f, .rangeMax = 64.0f})
        .field("stiffness", &SpringBone3DComponent::stiffness, {.rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.005f})
        .field("damping", &SpringBone3DComponent::damping, {.rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.005f})
        .field("gravity", &SpringBone3DComponent::gravity, {.tooltip = "m/s² pulling the tips down", .rangeMin = 0.0f, .rangeMax = 30.0f, .speed = 0.05f})
        .field("maxAngle", &SpringBone3DComponent::maxAngle, {.flags = FieldFlag_Angle, .rangeMin = 0.0f, .rangeMax = 3.1416f, .speed = 0.01f})
        .field("weight", &SpringBone3DComponent::weight, {.rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("enabled", &SpringBone3DComponent::enabled);
}

namespace {

void solveRig(Scene& scene, ecs::Entity e, ControlRig3DComponent& rig, float dt) {
    ControlRigState& st = rig.state;
    auto& reg = scene.registry();
    restoreWrites(scene, st.writes);
    if (!rig.enabled || rig.weight <= 0.0f) return;
    const float W = std::clamp(rig.weight, 0.0f, 1.0f);
    const Pose root = worldPose(scene, e);
    const Vec3 fwd = math::normalize(horizontal(root.rotation * Vec3{0.0f, 0.0f, 1.0f}));
    const float yaw = std::atan2(fwd.x, fwd.z);

    // ---- Legs from the animated pose.
    Leg legs[2];
    const ecs::Entity thighs[2] = {rig.leftThigh, rig.rightThigh};
    const ecs::Entity knees[2] = {rig.leftKnee, rig.rightKnee};
    const ecs::Entity ankles[2] = {rig.leftAnkle, rig.rightAnkle};
    ControlRigFootState* feet[2] = {&st.left, &st.right};
    for (int i = 0; i < 2; ++i) {
        Leg& L = legs[i];
        L.foot = feet[i];
        L.thigh = thighs[i];
        if (!scene.valid(L.thigh)) continue;
        L.knee = scene.valid(knees[i]) ? knees[i] : chainChild(scene, L.thigh);
        L.ankle = scene.valid(ankles[i]) ? ankles[i] : chainChild(scene, L.knee);
        if (!scene.valid(L.knee) || !scene.valid(L.ankle)) continue;
        const Pose h = worldPose(scene, L.thigh), k = worldPose(scene, L.knee), a = worldPose(scene, L.ankle);
        L.hip = h.position, L.kneePos = k.position, L.anklePos = a.position, L.ankleRot = a.rotation;
        L.length = math::length(k.position - h.position) + math::length(a.position - k.position);
        L.valid = L.length > 1e-4f;
    }

    // ---- Motion of the root (velocity, acceleration, turning), teleport-safe.
    bool teleported = false;
    if (!st.initialized) {
        st.initialized = true;
        st.lastRoot = root.position;
        st.lastYaw = yaw;
        for (Leg& L : legs)
            if (L.valid) L.foot->lastAnimated = L.anklePos;
    }
    Vec3 rawVel = (root.position - st.lastRoot) * (1.0f / dt);
    if (math::length(rawVel) > 60.0f) {  // teleport / respawn: no lean spike, locks dropped
        teleported = true;
        rawVel = st.velocity;
    }
    const Vec3 prevVel = st.velocity;
    st.velocity = springDamp(st.velocity, st.velocityVel, rawVel, 0.06f, dt);
    st.acceleration = (st.velocity - prevVel) * (1.0f / dt);
    float dyaw = yaw - st.lastYaw;
    while (dyaw > 3.14159265f) dyaw -= 6.2831853f;
    while (dyaw < -3.14159265f) dyaw += 6.2831853f;
    st.yawRate = dyaw / dt;
    st.lastRoot = root.position;
    st.lastYaw = yaw;
    const float groundY = root.position.y;  // the clip's ground is the root's level

    // ---- Feet: contact from the motion, ground probe, locking.
    for (Leg& L : legs) {
        if (!L.valid) continue;
        ControlRigFootState& f = *L.foot;
        f.animatedAnkle = L.anklePos;
        f.lift = (L.anklePos.y - groundY) - rig.footHeight;
        f.speed = teleported ? 0.0f : math::length(horizontal(L.anklePos - f.lastAnimated)) / dt;
        f.lastAnimated = L.anklePos;
        float rawOffset = 0.0f;
        f.groundHit = false;
        f.groundNormal = kUp;
        if (rig.adaptToGround) {
            const Vec3 origin = L.anklePos + kUp * rig.probeUp;
            const float maxD = rig.probeUp + rig.probeDown + std::max(0.0f, f.lift);
            Vec3 p, n;
            if (controlRigGround(scene, origin, maxD, p, n)) {
                f.groundHit = true;
            } else if (rig.groundPlane && origin.y >= rig.groundHeight && origin.y - maxD <= rig.groundHeight) {
                p = {origin.x, rig.groundHeight, origin.z}, n = kUp, f.groundHit = true;
            }
            if (f.groundHit) {
                f.groundPoint = p, f.groundNormal = n;
                rawOffset = std::clamp(p.y - groundY, -rig.maxStep, rig.maxStep);
            }
        }
        f.groundOffset = springDamp(f.groundOffset, f.groundOffsetVel, rawOffset, rig.footSmoothing, dt);
        // Ankle above the real ground, keeping the clip's lift; on a slope the sole lies along it.
        Vec3 desired = L.anklePos + kUp * f.groundOffset;
        if (rig.alignFeet && f.groundHit) desired = desired + (f.groundNormal - kUp) * rig.footHeight;
        const bool low = f.lift < rig.contactHeight, slow = f.speed < rig.contactSpeed;
        const bool wasContact = f.contact;
        if (teleported) f.contact = false;
        else if (!f.contact) f.contact = low && slow;
        else if (f.lift > rig.contactHeight * 1.6f || f.speed > rig.contactSpeed * 1.8f) f.contact = false;
        if (f.contact && !wasContact) {
            f.lockPosition = desired;
            f.plantedTime = 0.0f;
            ++f.steps;
        }
        if (f.contact) {
            f.plantedTime += dt;
            f.lockPosition.y = desired.y;  // follow the ground under the pinned spot
            if (math::length(horizontal(f.lockPosition - desired)) > rig.maxLockStretch) f.contact = false;  // over-stretched
        }
        const float rate = f.contact ? dt / 0.04f : (rig.releaseTime > 1e-4f ? dt / rig.releaseTime : 1.0f);
        f.lockWeight = std::clamp(f.lockWeight + (f.contact ? rate : -rate), 0.0f, 1.0f);
        if (teleported) f.lockWeight = 0.0f;
        const float lw = f.lockWeight * f.lockWeight * (3.0f - 2.0f * f.lockWeight);  // smooth in / out
        f.target = desired + (f.lockPosition - desired) * lw;
    }

    // ---- Pelvis: the lower foot reaches its ground, no leg over-stretched.
    float pelvisTarget = 0.0f;
    if (rig.adjustPelvis && scene.valid(rig.pelvis)) {
        float lowest = 1e9f;
        for (const Leg& L : legs)
            if (L.valid) lowest = std::min(lowest, L.foot->target.y - L.anklePos.y);
        if (lowest < 1e8f) pelvisTarget = std::clamp(lowest, -rig.maxStep, rig.maxStep * 0.5f);
        float drop = 0.0f;
        for (const Leg& L : legs)
            if (L.valid) {
                // Never straighter than the clip itself made the leg (or 99.5 % of its length).
                const float reach = std::max(L.length * 0.995f, math::length(L.anklePos - L.hip) + 1e-4f);
                drop = std::max(drop, reachDrop(L.hip + kUp * pelvisTarget, L.foot->target, reach));
            }
        pelvisTarget = std::max(pelvisTarget - drop, -rig.maxStep * 1.5f);
    }
    st.pelvisOffset = springDamp(st.pelvisOffset, st.pelvisOffsetVel, pelvisTarget, rig.pelvisSmoothing, dt);
    if (scene.valid(rig.pelvis) && std::fabs(st.pelvisOffset) > 1e-6f) {
        noteWrite(scene, st.writes, rig.pelvis);
        const ecs::Entity parent = scene.parent(rig.pelvis);
        const Vec3 worldDelta = kUp * (st.pelvisOffset * W);
        const Vec3 localDelta = parent.isNull() ? worldDelta : math::inverse(scene.worldMatrix(parent)).transformVector(worldDelta);
        reg.get<TransformComponent>(rig.pelvis).position += localDelta;
    }

    // ---- Legs: two-bone IK, knees keep the clip's bend direction.
    for (Leg& L : legs) {
        if (!L.valid) continue;
        const Vec3 shift = kUp * (st.pelvisOffset * W);
        const Vec3 mid = (L.hip + L.anklePos) * 0.5f;
        Vec3 bend = L.kneePos - mid;
        if (math::length(bend) < 1e-3f) bend = fwd;  // straight leg: knees forward
        const Vec3 pole = L.kneePos + shift + math::normalize(bend) * L.length;
        noteWrite(scene, st.writes, L.thigh);
        noteWrite(scene, st.writes, L.knee);
        solveTwoBoneIK3DWorld(scene, L.thigh, L.knee, L.ankle, L.foot->target, &pole, W);
        // Foot tilted to the ground, as much as it is planted.
        if (rig.alignFeet && L.foot->groundHit) {
            const float plant = std::max(std::clamp(1.0f - L.foot->lift / std::max(1e-3f, rig.contactHeight * 4.0f), 0.0f, 1.0f), L.foot->lockWeight);
            const Quat align = math::slerp(Quat::identity(), fromTo(kUp, L.foot->groundNormal, rig.maxFootAngle), plant * W);
            const Quat wanted = math::normalize(align * L.ankleRot);
            const Pose parent = worldPose(scene, L.knee);
            noteWrite(scene, st.writes, L.ankle);
            reg.get<TransformComponent>(L.ankle).rotation = math::normalize(parent.rotation.conjugate() * wanted);
        }
    }

    // ---- Motion lean: into the acceleration (forward / braking) and into turns.
    Vec3 leanTarget{};
    if (rig.motionLean && !teleported) {
        const Vec3 a = horizontal(st.acceleration);
        const Vec3 side = math::cross(kUp, fwd);
        const float af = math::dot(a, fwd), as = math::dot(a, side);
        const float speed = math::length(horizontal(st.velocity));
        const float turn = speed * st.yawRate;  // centripetal acceleration of the turn
        const Vec3 tilted = fwd * (af * rig.leanAmount) + side * (as * rig.leanAmount + turn * rig.bankAmount);
        // Rotation vector: tilt the top toward `tilted` (axis = up x direction).
        leanTarget = math::cross(kUp, tilted);
        const float m = math::length(leanTarget);
        if (m > rig.maxLean && m > 1e-6f) leanTarget = leanTarget * (rig.maxLean / m);
    }
    st.lean = springDamp(st.lean, st.leanVel, leanTarget, rig.leanSmoothing, dt);
    if (scene.valid(rig.spine) && math::length(st.lean) > 1e-5f) {
        const float ang = math::length(st.lean) * W;
        const Quat q = Quat::fromAxisAngle(math::normalize(st.lean), ang);
        const Pose sp = worldPose(scene, rig.spine);
        noteWrite(scene, st.writes, rig.spine);
        auto& t = reg.get<TransformComponent>(rig.spine);
        t.rotation = rotateInWorld(t.rotation, sp.rotation, q);
    }
    finishWrites(scene, st.writes);
    ++st.solves;
}

void solveSpring(Scene& scene, ecs::Entity rootBone, SpringBone3DComponent& sb, float dt) {
    restoreWrites(scene, sb.writes);
    if (!sb.enabled || sb.weight <= 0.0f) {
        sb.particles.clear();
        return;
    }
    std::vector<ecs::Entity> bones{rootBone};
    for (i32 i = 1; i <= std::clamp(sb.boneCount, 1, 64); ++i) {
        const ecs::Entity c = chainChild(scene, bones.back());
        if (c.isNull()) break;
        bones.push_back(c);
    }
    const usize n = bones.size() - 1;  // simulated segments: bone i -> its child
    if (n == 0) return;
    auto& reg = scene.registry();
    if (sb.particles.size() != n) {
        sb.particles.resize(n);
        sb.previous.resize(n);
        for (usize i = 0; i < n; ++i) sb.particles[i] = sb.previous[i] = worldPose(scene, bones[i + 1]).position;
    }
    const i32 sub = std::clamp(static_cast<i32>(std::ceil(dt * 60.0f)), 1, 4);
    const float h = dt / static_cast<float>(sub);
    const float W = std::clamp(sb.weight, 0.0f, 1.0f);
    for (usize i = 0; i < n; ++i) noteWrite(scene, sb.writes, bones[i]);
    for (usize i = 0; i < n; ++i) {
        const Pose head = worldPose(scene, bones[i]);
        const Vec3 childLocal = reg.get<TransformComponent>(bones[i + 1]).position;
        const Vec3 rest = head.rotation * (childLocal * reg.get<TransformComponent>(bones[i]).scale);
        const float len = math::length(scene.worldMatrix(bones[i + 1]).transformPoint(Vec3{}) - head.position);
        if (len < 1e-5f) continue;
        const Vec3 restDir = math::normalize(rest), restTip = head.position + restDir * len;
        Vec3& p = sb.particles[i];
        Vec3& prev = sb.previous[i];
        if (math::length(p - restTip) > len * 6.0f) p = prev = restTip;  // teleport: snap back
        for (i32 s = 0; s < sub; ++s) {
            const Vec3 vel = (p - prev) * (1.0f - std::clamp(sb.damping, 0.0f, 1.0f));
            Vec3 next = p + vel + Vec3{0.0f, -sb.gravity * h * h, 0.0f};
            next = next + (restTip - next) * std::clamp(sb.stiffness, 0.0f, 1.0f);
            Vec3 dir = math::normalize(next - head.position);
            if (math::length(dir) < 0.5f) dir = restDir;
            const float ang = std::acos(std::clamp(math::dot(dir, restDir), -1.0f, 1.0f));
            if (ang > sb.maxAngle) dir = fromTo(restDir, dir, sb.maxAngle) * restDir;
            prev = p;
            p = head.position + dir * len;
        }
        const Quat q = math::slerp(Quat::identity(), fromTo(restDir, math::normalize(p - head.position)), W);
        auto& t = reg.get<TransformComponent>(bones[i]);
        t.rotation = rotateInWorld(t.rotation, head.rotation, q);
    }
    finishWrites(scene, sb.writes);
}

} // namespace

u32 solveControlRigs(Scene& scene, float dt) {
    if (dt <= 0.0f) return 0;
    dt = std::min(dt, 0.1f);
    u32 n = 0;
    scene.registry().view<ControlRig3DComponent>().each([&](ecs::Entity e, ControlRig3DComponent& rig) {
        solveRig(scene, e, rig, dt);
        n += rig.enabled ? 1u : 0u;
    });
    return n;
}

u32 solveSpringBones(Scene& scene, float dt) {
    if (dt <= 0.0f) return 0;
    dt = std::min(dt, 0.1f);
    u32 n = 0;
    scene.registry().view<SpringBone3DComponent>().each([&](ecs::Entity e, SpringBone3DComponent& sb) {
        solveSpring(scene, e, sb, dt);
        n += sb.enabled ? 1u : 0u;
    });
    return n;
}

bool autoConfigureControlRig(Scene& scene, ecs::Entity root, ControlRig3DComponent& rig, std::string* report) {
    if (!scene.valid(root)) return false;
    struct Cand {
        ecs::Entity e;
        std::string name;
        i32 depth;
    };
    std::vector<Cand> all;
    std::vector<std::pair<ecs::Entity, i32>> stack{{root, 0}};
    while (!stack.empty()) {
        auto [cur, depth] = stack.back();
        stack.pop_back();
        if (cur != root) {
            const auto* nc = scene.registry().tryGet<NameComponent>(cur);
            std::string n = nc ? lower(nc->name) : std::string{};
            const auto colon = n.find(':');  // "mixamorig:LeftUpLeg"
            if (colon != std::string::npos) n = n.substr(colon + 1);
            all.push_back({cur, n, depth});
        }
        scene.forEachChild(cur, [&](ecs::Entity c) { stack.push_back({c, depth + 1}); });
    }
    auto best = [&](auto pred) {
        const Cand* b = nullptr;
        for (const Cand& c : all)
            if (!helperBone(c.name) && pred(c.name) && (!b || c.depth < b->depth || (c.depth == b->depth && c.name.size() < b->name.size()))) b = &c;
        return b ? b->e : ecs::Entity{};
    };
    rig.pelvis = best([](const std::string& n) { return n == "hips" || n == "hip" || hasAny(n, {"pelvis", "bassin", "hips"}); });
    auto thigh = [](const std::string& n) { return hasAny(n, {"upleg", "upperleg", "upper_leg", "thigh", "cuisse", "femur"}); };
    rig.leftThigh = best([&](const std::string& n) { return thigh(n) && sideOf(n) < 0; });
    rig.rightThigh = best([&](const std::string& n) { return thigh(n) && sideOf(n) > 0; });
    rig.spine = best([](const std::string& n) { return hasAny(n, {"spine", "colonne", "chest", "torse"}); });
    rig.leftKnee = chainChild(scene, rig.leftThigh);
    rig.rightKnee = chainChild(scene, rig.rightThigh);
    rig.leftAnkle = chainChild(scene, rig.leftKnee);
    rig.rightAnkle = chainChild(scene, rig.rightKnee);
    std::string r;
    auto name = [&](ecs::Entity e) {
        const auto* nc = scene.valid(e) ? scene.registry().tryGet<NameComponent>(e) : nullptr;
        return nc ? nc->name : std::string("(absent)");
    };
    r += "Bassin : " + name(rig.pelvis) + "\n";
    r += "Cuisse gauche : " + name(rig.leftThigh) + "\n";
    r += "Cuisse droite : " + name(rig.rightThigh) + "\n";
    r += "Colonne : " + name(rig.spine) + "\n";
    r += "Genoux : " + name(rig.leftKnee) + " / " + name(rig.rightKnee) + "\n";
    r += "Chevilles : " + name(rig.leftAnkle) + " / " + name(rig.rightAnkle) + "\n";
    // Foot height from the current pose: ankle above the root's level.
    const ecs::Entity ank = rig.leftAnkle;
    if (scene.valid(ank)) {
        const float h = worldPose(scene, ank).position.y - worldPose(scene, root).position.y;
        if (h > 0.01f && h < 0.4f) {
            rig.footHeight = h;
            r += "Hauteur de cheville mesurée : " + std::to_string(static_cast<int>(std::lround(h * 1000.0f))) + " mm\n";
        }
    }
    const bool ok = scene.valid(rig.leftThigh) && scene.valid(rig.rightThigh);
    if (!ok) r += "Jambes introuvables : choisis les cuisses à la main dans l'inspecteur.\n";
    if (report) *report = r;
    return ok;
}

namespace {

constexpr ControlRigPreset kPresets[] = {
    {"Marche réaliste", "walk", "Humain qui marche : pieds bien plantés, bassin souple, légère inclinaison.", 0.05f, 0.6f, 0.12f, 0.25f, 0.08f, 0.05f, 0.035f, 0.05f, 0.3f},
    {"Course", "run", "Appuis courts et rapides, plus d'inclinaison dans les accélérations et les virages.", 0.07f, 1.2f, 0.06f, 0.35f, 0.05f, 0.03f, 0.05f, 0.08f, 0.45f},
    {"Créature lourde", "heavy", "Appuis longs et lourds (ogre, golem, mécha) : peu de glisse tolérée, bassin lent.", 0.06f, 0.45f, 0.2f, 0.4f, 0.15f, 0.08f, 0.02f, 0.03f, 0.2f},
    {"Stylisé / cartoon", "cartoon", "Réactions vives et exagérées : forte inclinaison, ressorts rapides.", 0.06f, 0.8f, 0.08f, 0.3f, 0.04f, 0.03f, 0.08f, 0.12f, 0.6f},
};

} // namespace

std::span<const ControlRigPreset> controlRigPresets() { return kPresets; }

void applyControlRigPreset(ControlRig3DComponent& r, const ControlRigPreset& p) {
    r.contactHeight = p.contactHeight, r.contactSpeed = p.contactSpeed, r.releaseTime = p.releaseTime, r.maxLockStretch = p.maxLockStretch;
    r.pelvisSmoothing = p.pelvisSmoothing, r.footSmoothing = p.footSmoothing;
    r.leanAmount = p.leanAmount, r.bankAmount = p.bankAmount, r.maxLean = p.maxLean;
}

} // namespace agr
