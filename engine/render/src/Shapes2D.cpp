#include "agr/render/Shapes2D.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "agr/scene/Reflection.hpp"

namespace agr {

using math::Vec3;

std::vector<Vec3> shapePoints(Scene& scene, ecs::Entity e) {
    std::vector<Vec3> out;
    for (ecs::Entity c : scene.children(e)) out.push_back(scene.worldMatrix(c).translation());
    return out;
}

std::vector<Vec3> linePolyline(const std::vector<Vec3>& p, bool closed, bool smooth) {
    if (p.size() < 2) return p;
    if (!smooth || p.size() < 3) {
        std::vector<Vec3> out = p;
        if (closed && p.size() >= 3) out.push_back(p.front());
        return out;
    }
    const usize n = p.size();
    auto at = [&](i64 i) {
        if (closed) return p[static_cast<usize>(((i % static_cast<i64>(n)) + static_cast<i64>(n)) % static_cast<i64>(n))];
        return p[static_cast<usize>(std::clamp<i64>(i, 0, static_cast<i64>(n) - 1))];
    };
    std::vector<Vec3> out;
    const usize segments = closed ? n : n - 1;
    constexpr int kSteps = 10;
    for (usize s = 0; s < segments; ++s)
        for (int k = 0; k < kSteps; ++k) {
            const float t = static_cast<float>(k) / kSteps, t2 = t * t, t3 = t2 * t;
            const Vec3 p0 = at(static_cast<i64>(s) - 1), p1 = at(static_cast<i64>(s)), p2 = at(static_cast<i64>(s) + 1), p3 = at(static_cast<i64>(s) + 2);
            out.push_back((p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f);
        }
    out.push_back(closed ? p.front() : p.back());
    return out;
}

std::vector<std::array<Vec3, 4>> lineQuads(const std::vector<Vec3>& pts, float width, bool closed) {
    std::vector<std::array<Vec3, 4>> quads;
    const usize n = pts.size();
    if (n < 2) return quads;
    const float hw = std::max(width, 0.0f) * 0.5f;
    auto normalOf = [](Vec3 a, Vec3 b) {
        const float dx = b.x - a.x, dy = b.y - a.y, l = std::sqrt(dx * dx + dy * dy);
        return l > 1e-8f ? Vec3{-dy / l, dx / l, 0.0f} : Vec3{0, 0, 0};
    };
    // Offset of each point: the miter between its two segments.
    const bool loop = closed && n >= 3 && math::length(pts.front() - pts.back()) < 1e-6f;
    std::vector<Vec3> offset(n);
    for (usize i = 0; i < n; ++i) {
        const bool first = i == 0, last = i + 1 == n;
        Vec3 nIn = first ? Vec3{} : normalOf(pts[i - 1], pts[i]);
        Vec3 nOut = last ? Vec3{} : normalOf(pts[i], pts[i + 1]);
        if (loop && first) nIn = normalOf(pts[n - 2], pts[0]);
        if (loop && last) nOut = normalOf(pts[n - 1], pts[1]);
        if (math::length(nIn) < 0.5f) nIn = nOut;
        if (math::length(nOut) < 0.5f) nOut = nIn;
        Vec3 m = nIn + nOut;
        const float ml = math::length(m);
        if (ml < 1e-6f) {
            offset[i] = nIn * hw;  // turns back on itself
            continue;
        }
        m = m * (1.0f / ml);
        const float c = math::dot(m, nIn);
        offset[i] = m * std::min(hw / std::max(c, 1e-4f), hw * 4.0f);
    }
    for (usize i = 0; i + 1 < n; ++i)
        quads.push_back({pts[i] - offset[i], pts[i + 1] - offset[i + 1], pts[i + 1] + offset[i + 1], pts[i] + offset[i]});
    return quads;
}

std::vector<u32> triangulatePolygon(const std::vector<Vec3>& pts) {
    std::vector<u32> out;
    usize n = pts.size();
    if (n >= 3 && math::length(pts.front() - pts.back()) < 1e-6f) --n;  // closed by repeating the first point
    if (n < 3) return out;
    double area = 0.0;
    for (usize i = 0; i < n; ++i) {
        const Vec3 &a = pts[i], &b = pts[(i + 1) % n];
        area += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
    }
    if (std::abs(area) < 1e-10) return out;
    std::vector<u32> idx(n);
    for (usize i = 0; i < n; ++i) idx[i] = static_cast<u32>(area > 0 ? i : n - 1 - i);  // counter-clockwise
    auto cross = [&](u32 a, u32 b, u32 c) {
        return (pts[b].x - pts[a].x) * (pts[c].y - pts[a].y) - (pts[b].y - pts[a].y) * (pts[c].x - pts[a].x);
    };
    auto inside = [&](u32 p, u32 a, u32 b, u32 c) {
        return cross(a, b, p) >= 0.0f && cross(b, c, p) >= 0.0f && cross(c, a, p) >= 0.0f;
    };
    usize guard = 0;
    while (idx.size() > 3 && guard++ < n * n) {
        bool clipped = false;
        for (usize i = 0; i < idx.size(); ++i) {
            const u32 a = idx[(i + idx.size() - 1) % idx.size()], b = idx[i], c = idx[(i + 1) % idx.size()];
            if (cross(a, b, c) <= 1e-12f) continue;  // reflex or flat corner
            bool ear = true;
            for (u32 p : idx)
                if (p != a && p != b && p != c && inside(p, a, b, c)) {
                    ear = false;
                    break;
                }
            if (!ear) continue;
            out.insert(out.end(), {a, b, c});
            idx.erase(idx.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped) break;  // self-intersecting: what was clipped so far
    }
    if (idx.size() == 3) out.insert(out.end(), {idx[0], idx[1], idx[2]});
    return out;
}

void registerShape2DComponents() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<Line2DComponent>()) return;
    reg.add<Line2DComponent>("Line2D")
        .category("2D")
        .description("Line through the child entities (in order): ropes, laser beams, trails, outlines, roads.")
        .field("width", &Line2DComponent::width, {.tooltip = "Thickness in world units", .rangeMin = 0.0f, .rangeMax = 100.0f, .speed = 0.01f})
        .field("color", &Line2DComponent::color, {.flags = FieldFlag_Color})
        .field("closed", &Line2DComponent::closed, {.tooltip = "The last point joins the first"})
        .field("smooth", &Line2DComponent::smooth, {.tooltip = "Curve through the points"})
        .field("sortingLayer", &Line2DComponent::sortingLayer)
        .field("orderInLayer", &Line2DComponent::orderInLayer)
        .field("visible", &Line2DComponent::visible);
    reg.add<Polygon2DComponent>("Polygon2D")
        .category("2D")
        .description("Filled polygon through the child entities (convex or concave): platforms, backgrounds, zones.")
        .field("color", &Polygon2DComponent::color, {.flags = FieldFlag_Color})
        .field("sortingLayer", &Polygon2DComponent::sortingLayer)
        .field("orderInLayer", &Polygon2DComponent::orderInLayer)
        .field("visible", &Polygon2DComponent::visible);
}

} // namespace agr
