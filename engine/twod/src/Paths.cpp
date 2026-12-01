#include "agr/twod/Paths.hpp"

#include <algorithm>
#include <cmath>

#include "agr/scene/Components.hpp"
#include "agr/scene/Reflection.hpp"

namespace agr {

using math::Vec3;

namespace {

Vec3 catmullRom(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, float t) {
    const float t2 = t * t, t3 = t2 * t;
    return (p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f;
}

} // namespace

PathCurve::Sample PathCurve::sample(float d) const {
    Sample s;
    if (points.empty()) return s;
    if (points.size() == 1) {
        s.position = points[0];
        return s;
    }
    const float len = length();
    if (closed && len > 0.0f) {
        d = std::fmod(d, len);
        if (d < 0.0f) d += len;
    } else {
        d = std::clamp(d, 0.0f, len);
    }
    const auto it = std::upper_bound(distances.begin(), distances.end(), d);
    const usize i = std::clamp<usize>(static_cast<usize>(it - distances.begin()), 1, points.size() - 1);
    const float seg = distances[i] - distances[i - 1];
    const float t = seg > 1e-6f ? (d - distances[i - 1]) / seg : 0.0f;
    s.position = points[i - 1] + (points[i] - points[i - 1]) * t;
    const Vec3 dir = points[i] - points[i - 1];
    const float l = math::length(dir);
    if (l > 1e-6f) s.tangent = dir * (1.0f / l);
    return s;
}

float PathCurve::nearestDistance(Vec3 p) const {
    float best = 1e30f, at = 0.0f;
    for (usize i = 1; i < points.size(); ++i) {
        const Vec3 a = points[i - 1], ab = points[i] - a;
        const float ll = math::dot(ab, ab);
        const float t = ll > 1e-12f ? std::clamp(math::dot(p - a, ab) / ll, 0.0f, 1.0f) : 0.0f;
        const Vec3 q = a + ab * t;
        const float dist = math::length(p - q);
        if (dist < best) {
            best = dist;
            at = distances[i - 1] + (distances[i] - distances[i - 1]) * t;
        }
    }
    return at;
}

PathCurve buildPathCurve(Scene& scene, ecs::Entity path) {
    PathCurve c;
    if (path.isNull() || !scene.valid(path)) return c;
    const auto* pc = scene.registry().tryGet<PathComponent>(path);
    if (!pc) return c;
    std::vector<Vec3> ctrl;
    for (ecs::Entity child : scene.children(path)) ctrl.push_back(scene.worldMatrix(child).transformPoint({0, 0, 0}));
    c.closed = pc->closed && ctrl.size() >= 3;
    if (ctrl.empty()) return c;
    if (!pc->smooth || ctrl.size() < 3) {
        c.points = ctrl;
        if (c.closed) c.points.push_back(ctrl.front());
    } else {
        const usize n = ctrl.size();
        const usize segments = c.closed ? n : n - 1;
        const u32 steps = std::clamp<u32>(pc->samplesPerSegment, 1, 128);
        auto at = [&](i64 i) {
            if (c.closed) return ctrl[static_cast<usize>(((i % static_cast<i64>(n)) + static_cast<i64>(n)) % static_cast<i64>(n))];
            return ctrl[static_cast<usize>(std::clamp<i64>(i, 0, static_cast<i64>(n) - 1))];
        };
        for (usize s = 0; s < segments; ++s) {
            const i64 i = static_cast<i64>(s);
            for (u32 k = 0; k < steps; ++k) c.points.push_back(catmullRom(at(i - 1), at(i), at(i + 1), at(i + 2), static_cast<float>(k) / static_cast<float>(steps)));
        }
        c.points.push_back(c.closed ? ctrl.front() : ctrl.back());
    }
    c.distances.resize(c.points.size(), 0.0f);
    for (usize i = 1; i < c.points.size(); ++i) c.distances[i] = c.distances[i - 1] + math::length(c.points[i] - c.points[i - 1]);
    return c;
}

u32 updatePathFollowers(Scene& scene, float dt) {
    u32 moved = 0;
    auto& reg = scene.registry();
    std::vector<ecs::Entity> followers;
    reg.view<PathFollowComponent, TransformComponent>().each([&](ecs::Entity e, PathFollowComponent& f, TransformComponent&) {
        if (f.active && !f.path.isNull()) followers.push_back(e);
    });
    for (ecs::Entity e : followers) {
        auto& f = reg.get<PathFollowComponent>(e);
        const PathCurve curve = buildPathCurve(scene, f.path);
        const float len = curve.length();
        if (len <= 0.0f) continue;
        f.offset += f.speed * dt;
        if (!curve.closed) {
            switch (f.end) {
                case PathFollowComponent::End::Loop:
                    f.offset = std::fmod(f.offset, len);
                    if (f.offset < 0.0f) f.offset += len;
                    break;
                case PathFollowComponent::End::PingPong:
                    if (f.offset > len) {
                        f.offset = 2.0f * len - f.offset;
                        f.speed = -std::abs(f.speed);
                    } else if (f.offset < 0.0f) {
                        f.offset = -f.offset;
                        f.speed = std::abs(f.speed);
                    }
                    break;
                case PathFollowComponent::End::Stop: f.offset = std::clamp(f.offset, 0.0f, len); break;
            }
        }
        const PathCurve::Sample s = curve.sample(f.offset);
        Vec3 dir = s.tangent * (f.speed < 0.0f ? -1.0f : 1.0f);
        // World position (and orientation) -> local, under the follower's parent.
        auto& t = reg.get<TransformComponent>(e);
        math::Quat rot = t.rotation;
        const ecs::Entity parent = scene.parent(e);
        math::Quat parentRot{};
        if (!parent.isNull()) parentRot = reg.has<TransformComponent>(parent) ? reg.get<TransformComponent>(parent).rotation : math::Quat{};
        if (f.orient == PathFollowComponent::Orient::Face2D && (std::abs(dir.x) > 1e-6f || std::abs(dir.y) > 1e-6f)) {
            rot = math::Quat::fromAxisAngle({0, 0, 1}, std::atan2(dir.y, dir.x));
        } else if (f.orient == PathFollowComponent::Orient::Face3D && math::length(dir) > 1e-6f) {
            const float yaw = std::atan2(-dir.x, -dir.z);
            const float pitch = std::asin(std::clamp(dir.y, -1.0f, 1.0f));
            rot = math::Quat::fromEuler({pitch, yaw, 0.0f});
        }
        if (!parent.isNull()) {
            const math::Mat4 inv = math::inverse(scene.worldMatrix(parent));
            t.position = inv.transformPoint(s.position);
            if (f.orient != PathFollowComponent::Orient::None) t.rotation = parentRot.conjugate() * rot;
        } else {
            t.position = s.position;
            if (f.orient != PathFollowComponent::Orient::None) t.rotation = rot;
        }
        ++moved;
    }
    return moved;
}

void registerPathComponents() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<PathComponent>()) return;
    reg.add<PathComponent>("Path")
        .category("2D / 3D")
        .description("Curve through the child entities (in order): patrols, rails, moving platforms, camera paths.")
        .field("closed", &PathComponent::closed, {.tooltip = "The last point joins the first"})
        .field("smooth", &PathComponent::smooth, {.tooltip = "Curve through the points (Catmull-Rom); off = straight segments"})
        .field("samplesPerSegment", &PathComponent::samplesPerSegment, {.tooltip = "Precision of the curve", .rangeMin = 1.0f, .rangeMax = 128.0f})
        .field("color", &PathComponent::color, {.tooltip = "Color in the editor", .flags = FieldFlag_Color});
    reg.add<PathFollowComponent>("PathFollow")
        .category("2D / 3D")
        .description("Moves the entity along a Path at a speed: loop, ping-pong or stop at the end, facing the motion.")
        .field("path", &PathFollowComponent::path, {.tooltip = "Entity with a Path"})
        .field("speed", &PathFollowComponent::speed, {.tooltip = "World units per second (negative: backwards)", .speed = 0.05f})
        .field("offset", &PathFollowComponent::offset, {.tooltip = "Distance travelled along the path", .speed = 0.05f})
        .field("end", &PathFollowComponent::end, {.tooltip = "At the end of an open path", .enumEntries = {{"Loop", 0}, {"PingPong", 1}, {"Stop", 2}}})
        .field("orient", &PathFollowComponent::orient, {.tooltip = "Turn toward the motion", .enumEntries = {{"None", 0}, {"Face2D", 1}, {"Face3D", 2}}})
        .field("active", &PathFollowComponent::active);
}

} // namespace agr
