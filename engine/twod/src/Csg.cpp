// CSG by binary space partitioning: each solid becomes a BSP tree of its polygons; clipping one
// tree by the other keeps the parts of polygons outside (or inside) the other solid.
#include "agr/twod/Csg.hpp"

#include <cmath>
#include <algorithm>
#include <cstring>
#include <memory>

#include "agr/scene/Components.hpp"
#include "agr/scene/DynamicMesh.hpp"
#include "agr/scene/Reflection.hpp"

namespace agr {

using math::Vec3;

namespace {

constexpr float kEps = 1e-5f;

struct Plane {
    Vec3 n{0, 1, 0};
    float w = 0.0f;
    static bool from(const std::vector<Vec3>& v, Plane& out) {
        // Newell's method: robust for any convex polygon.
        Vec3 n{0, 0, 0};
        for (usize i = 0; i < v.size(); ++i) {
            const Vec3& a = v[i];
            const Vec3& b = v[(i + 1) % v.size()];
            n.x += (a.y - b.y) * (a.z + b.z);
            n.y += (a.z - b.z) * (a.x + b.x);
            n.z += (a.x - b.x) * (a.y + b.y);
        }
        const float l = math::length(n);
        if (l < 1e-12f) return false;
        out.n = n * (1.0f / l);
        out.w = math::dot(out.n, v[0]);
        return true;
    }
    void flip() {
        n = n * -1.0f;
        w = -w;
    }
};

struct Poly {
    std::vector<Vec3> v;
    Plane plane;
    void flip() {
        std::reverse(v.begin(), v.end());
        plane.flip();
    }
};

enum : int { Coplanar = 0, Front = 1, Back = 2, Spanning = 3 };

void splitPolygon(const Plane& pl, const Poly& p, std::vector<Poly>& coFront, std::vector<Poly>& coBack, std::vector<Poly>& front,
                  std::vector<Poly>& back) {
    int polyType = 0;
    std::vector<int> types(p.v.size());
    for (usize i = 0; i < p.v.size(); ++i) {
        const float t = math::dot(pl.n, p.v[i]) - pl.w;
        types[i] = t < -kEps ? Back : t > kEps ? Front : Coplanar;
        polyType |= types[i];
    }
    switch (polyType) {
        case Coplanar: (math::dot(pl.n, p.plane.n) > 0 ? coFront : coBack).push_back(p); break;
        case Front: front.push_back(p); break;
        case Back: back.push_back(p); break;
        default: {
            Poly f, b;
            for (usize i = 0; i < p.v.size(); ++i) {
                const usize j = (i + 1) % p.v.size();
                const int ti = types[i], tj = types[j];
                const Vec3 &vi = p.v[i], &vj = p.v[j];
                if (ti != Back) f.v.push_back(vi);
                if (ti != Front) b.v.push_back(vi);
                if ((ti | tj) == Spanning) {
                    const float t = (pl.w - math::dot(pl.n, vi)) / math::dot(pl.n, vj - vi);
                    const Vec3 v = vi + (vj - vi) * t;
                    f.v.push_back(v);
                    b.v.push_back(v);
                }
            }
            f.plane = b.plane = p.plane;
            if (f.v.size() >= 3) front.push_back(std::move(f));
            if (b.v.size() >= 3) back.push_back(std::move(b));
        }
    }
}

struct Node {
    bool hasPlane = false;
    Plane plane;
    std::unique_ptr<Node> front, back;
    std::vector<Poly> polys;

    void invert() {
        for (Poly& p : polys) p.flip();
        plane.flip();
        if (front) front->invert();
        if (back) back->invert();
        std::swap(front, back);
    }
    std::vector<Poly> clipPolygons(const std::vector<Poly>& list) const {
        if (!hasPlane) return list;
        std::vector<Poly> f, b;
        for (const Poly& p : list) splitPolygon(plane, p, f, b, f, b);
        if (front) f = front->clipPolygons(f);
        if (back) b = back->clipPolygons(b);
        else b.clear();  // behind a leaf: inside the solid
        f.insert(f.end(), std::make_move_iterator(b.begin()), std::make_move_iterator(b.end()));
        return f;
    }
    void clipTo(const Node& other) {
        polys = other.clipPolygons(polys);
        if (front) front->clipTo(other);
        if (back) back->clipTo(other);
    }
    void all(std::vector<Poly>& out) const {
        out.insert(out.end(), polys.begin(), polys.end());
        if (front) front->all(out);
        if (back) back->all(out);
    }
    void build(const std::vector<Poly>& list) {
        if (list.empty()) return;
        if (!hasPlane) {
            plane = list[0].plane;
            hasPlane = true;
        }
        std::vector<Poly> f, b;
        for (const Poly& p : list) splitPolygon(plane, p, polys, polys, f, b);
        if (!f.empty()) {
            if (!front) front = std::make_unique<Node>();
            front->build(f);
        }
        if (!b.empty()) {
            if (!back) back = std::make_unique<Node>();
            back->build(b);
        }
    }
};

std::vector<Poly> toPolys(const CsgSolid& s) {
    std::vector<Poly> out;
    out.reserve(s.size());
    for (const CsgPolygon& p : s) {
        if (p.vertices.size() < 3) continue;
        Poly q;
        q.v = p.vertices;
        if (Plane::from(q.v, q.plane)) out.push_back(std::move(q));
    }
    return out;
}

CsgSolid toSolid(const std::vector<Poly>& ps) {
    CsgSolid out;
    out.reserve(ps.size());
    for (const Poly& p : ps) out.push_back({p.v});
    return out;
}

enum class Op { Union, Subtract, Intersect };

CsgSolid combine(const CsgSolid& sa, const CsgSolid& sb, Op op) {
    Node a, b;
    a.build(toPolys(sa));
    b.build(toPolys(sb));
    std::vector<Poly> bp;
    switch (op) {
        case Op::Union:
            a.clipTo(b);
            b.clipTo(a);
            b.invert();
            b.clipTo(a);
            b.invert();
            b.all(bp);
            a.build(bp);
            break;
        case Op::Subtract:
            a.invert();
            a.clipTo(b);
            b.clipTo(a);
            b.invert();
            b.clipTo(a);
            b.invert();
            b.all(bp);
            a.build(bp);
            a.invert();
            break;
        case Op::Intersect:
            a.invert();
            b.clipTo(a);
            b.invert();
            a.clipTo(b);
            b.clipTo(a);
            b.all(bp);
            a.build(bp);
            a.invert();
            break;
    }
    std::vector<Poly> out;
    a.all(out);
    return toSolid(out);
}

u64 mixHash(u64 h, u64 v) { return (h ^ (v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2))) * 0x100000001B3ull; }
u64 floatBits(float f) {
    u32 u;
    std::memcpy(&u, &f, 4);
    return u;
}

/// The node's solid in its own space, combined with its CsgShape children.
CsgSolid buildNode(Scene& scene, ecs::Entity e, u64& hash) {
    const auto& c = scene.registry().get<CsgShapeComponent>(e);
    hash = mixHash(hash, static_cast<u64>(c.shape) | (static_cast<u64>(c.operation) << 8) | (static_cast<u64>(c.segments) << 16));
    for (float f : {c.size.x, c.size.y, c.size.z}) hash = mixHash(hash, floatBits(f));
    CsgSolid solid = csgShape(c);
    for (ecs::Entity child : scene.children(e)) {
        const auto* cc = scene.registry().tryGet<CsgShapeComponent>(child);
        const auto* t = scene.registry().tryGet<TransformComponent>(child);
        if (!cc || !t) continue;
        const math::Mat4 local = t->localMatrix();
        for (int i = 0; i < 16; ++i) hash = mixHash(hash, floatBits((&local.c[0].x)[i]));
        const CsgSolid operand = csgTransform(buildNode(scene, child, hash), local);
        switch (cc->operation) {
            case CsgShapeComponent::Operation::Union: solid = csgUnion(solid, operand); break;
            case CsgShapeComponent::Operation::Subtract: solid = csgSubtract(solid, operand); break;
            case CsgShapeComponent::Operation::Intersect: solid = csgIntersect(solid, operand); break;
        }
    }
    return solid;
}

} // namespace

CsgSolid csgShape(const CsgShapeComponent& c) {
    CsgSolid s;
    const Vec3 h = c.size * 0.5f;
    if (c.shape == CsgShapeComponent::Shape::Box) {
        const Vec3 p[8] = {{-h.x, -h.y, -h.z}, {h.x, -h.y, -h.z}, {h.x, h.y, -h.z}, {-h.x, h.y, -h.z},
                           {-h.x, -h.y, h.z},  {h.x, -h.y, h.z},  {h.x, h.y, h.z},  {-h.x, h.y, h.z}};
        const int f[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 4, 7, 3}, {1, 2, 6, 5}, {0, 1, 5, 4}, {3, 7, 6, 2}};
        for (const auto& q : f) s.push_back({{p[q[0]], p[q[1]], p[q[2]], p[q[3]]}});
        return s;
    }
    const u32 n = std::clamp<u32>(c.segments, 3, 128);
    constexpr float kPi = 3.14159265358979f;
    if (c.shape == CsgShapeComponent::Shape::Cylinder) {
        std::vector<Vec3> top, bottom;
        for (u32 i = 0; i < n; ++i) {
            const float a = 2.0f * kPi * static_cast<float>(i) / static_cast<float>(n);
            top.push_back({std::cos(a) * h.x, h.y, -std::sin(a) * h.z});
            bottom.push_back({std::cos(a) * h.x, -h.y, -std::sin(a) * h.z});
        }
        for (u32 i = 0; i < n; ++i) {
            const u32 k = (i + 1) % n;
            s.push_back({{bottom[i], bottom[k], top[k], top[i]}});
        }
        s.push_back({top});
        s.push_back({bottom});
    } else {  // sphere (ellipsoid): n longitudes, n / 2 latitudes, triangles at the poles
        const u32 rings = std::max<u32>(2, n / 2);
        auto point = [&](u32 i, u32 j) {
            const float theta = 2.0f * kPi * static_cast<float>(i % n) / static_cast<float>(n);
            const float phi = kPi * static_cast<float>(j) / static_cast<float>(rings);
            return Vec3{std::cos(theta) * std::sin(phi) * h.x, std::cos(phi) * h.y, -std::sin(theta) * std::sin(phi) * h.z};
        };
        for (u32 j = 0; j < rings; ++j)
            for (u32 i = 0; i < n; ++i) {
                if (j == 0) s.push_back({{point(i, 0), point(i, 1), point(i + 1, 1)}});
                else if (j + 1 == rings) s.push_back({{point(i, j), point(i, j + 1), point(i + 1, j)}});
                else s.push_back({{point(i, j), point(i, j + 1), point(i + 1, j + 1), point(i + 1, j)}});
            }
    }
    // Outward winding (convex shape centered on the origin: the normal points away from it).
    for (CsgPolygon& poly : s) {
        Plane pl;
        if (!Plane::from(poly.vertices, pl)) continue;
        Vec3 m{0, 0, 0};
        for (const Vec3& v : poly.vertices) m = m + v;
        if (math::dot(pl.n, m) < 0.0f) std::reverse(poly.vertices.begin(), poly.vertices.end());
    }
    return s;
}

CsgSolid csgTransform(const CsgSolid& solid, const math::Mat4& m) {
    CsgSolid out = solid;
    const bool mirrored = math::dot(math::cross(m.transformVector({1, 0, 0}), m.transformVector({0, 1, 0})), m.transformVector({0, 0, 1})) < 0.0f;
    for (CsgPolygon& p : out) {
        for (Vec3& v : p.vertices) v = m.transformPoint(v);
        if (mirrored) std::reverse(p.vertices.begin(), p.vertices.end());
    }
    return out;
}

CsgSolid csgUnion(const CsgSolid& a, const CsgSolid& b) { return combine(a, b, Op::Union); }
CsgSolid csgSubtract(const CsgSolid& a, const CsgSolid& b) { return combine(a, b, Op::Subtract); }
CsgSolid csgIntersect(const CsgSolid& a, const CsgSolid& b) { return combine(a, b, Op::Intersect); }

float csgVolume(const CsgSolid& s) {
    double v = 0.0;
    for (const CsgPolygon& p : s)
        for (usize i = 1; i + 1 < p.vertices.size(); ++i) v += math::dot(p.vertices[0], math::cross(p.vertices[i], p.vertices[i + 1]));
    return static_cast<float>(v / 6.0);
}

u32 updateCsg(Scene& scene) {
    auto& reg = scene.registry();
    std::vector<ecs::Entity> roots;
    reg.view<CsgShapeComponent>().each([&](ecs::Entity e, CsgShapeComponent&) {
        const ecs::Entity p = scene.parent(e);
        if (p.isNull() || !reg.has<CsgShapeComponent>(p)) roots.push_back(e);
    });
    u32 rebuilt = 0;
    for (ecs::Entity root : roots) {
        u64 hash = 0xCBF29CE484222325ull;
        // Cheap pass: hash only (no geometry) would need a second traversal; the build itself is
        // fast for block-out sizes, so build and compare.
        const CsgSolid solid = buildNode(scene, root, hash);
        auto& c = reg.get<CsgShapeComponent>(root);
        if (c.builtHash == hash && reg.has<DynamicMeshComponent>(root)) continue;
        c.builtHash = hash;
        auto& dm = reg.has<DynamicMeshComponent>(root) ? reg.get<DynamicMeshComponent>(root) : reg.emplace<DynamicMeshComponent>(root);
        dm.positions.clear();
        dm.uvs.clear();
        dm.indices.clear();
        dm.worldSpace = false;
        for (const CsgPolygon& p : solid) {
            Plane pl;
            if (!Plane::from(p.vertices, pl)) continue;
            // Box projection: the two axes across the face's main direction.
            const Vec3 an{std::abs(pl.n.x), std::abs(pl.n.y), std::abs(pl.n.z)};
            const u32 base = static_cast<u32>(dm.positions.size());
            for (const Vec3& v : p.vertices) {  // vertices not shared: flat faces
                dm.positions.push_back(v);
                math::Vec2 uv = an.x >= an.y && an.x >= an.z ? math::Vec2{v.z, v.y} : an.y >= an.z ? math::Vec2{v.x, v.z} : math::Vec2{v.x, v.y};
                dm.uvs.push_back({uv.x * c.uvScale, -uv.y * c.uvScale});
            }
            for (u32 i = 1; i + 1 < p.vertices.size(); ++i) {
                dm.indices.push_back(base);
                dm.indices.push_back(base + i);
                dm.indices.push_back(base + i + 1);
            }
        }
        ++dm.version;
        ++rebuilt;
    }
    return rebuilt;
}

void registerCsgComponents() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<CsgShapeComponent>()) return;
    reg.add<CsgShapeComponent>("CsgShape")
        .category("3D")
        .description("Constructive solid geometry: boxes, spheres and cylinders combined (union, subtract, intersect) to block out levels.")
        .field("shape", &CsgShapeComponent::shape, {.enumEntries = {{"Box", 0}, {"Sphere", 1}, {"Cylinder", 2}}})
        .field("operation", &CsgShapeComponent::operation,
               {.tooltip = "How this shape combines with its parent CsgShape (ignored on a root)", .enumEntries = {{"Union", 0}, {"Subtract", 1}, {"Intersect", 2}}})
        .field("size", &CsgShapeComponent::size, {.tooltip = "Full size (sphere / cylinder: diameter on X and Z, height on Y)", .speed = 0.05f})
        .field("segments", &CsgShapeComponent::segments, {.tooltip = "Smoothness of spheres and cylinders", .rangeMin = 3.0f, .rangeMax = 128.0f})
        .field("uvScale", &CsgShapeComponent::uvScale, {.tooltip = "Texture repeats per unit", .rangeMin = 0.01f, .rangeMax = 100.0f, .speed = 0.01f});
}

} // namespace agr
