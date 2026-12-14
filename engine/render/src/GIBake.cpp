#include "agr/render/GIBake.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace agr::gi {

using math::Aabb;
using math::Vec3;

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr u32 kLeafSize = 4;
constexpr u32 kBins = 12;

Vec3 mul(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
float maxComponent(Vec3 v) { return std::max(v.x, std::max(v.y, v.z)); }
Vec3 clampPositive(Vec3 v) { return {std::max(v.x, 0.0f), std::max(v.y, 0.0f), std::max(v.z, 0.0f)}; }

float surfaceArea(const Aabb& b) {
    if (!b.valid()) return 0.0f;
    const Vec3 d = b.max - b.min;
    return 2.0f * (d.x * d.y + d.y * d.z + d.z * d.x);
}
float axisOf(Vec3 v, u32 a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }

bool rayBox(const Aabb& b, Vec3 o, Vec3 inv, float tMin, float tMax) {
    for (u32 a = 0; a < 3; ++a) {
        const float t0 = (axisOf(b.min, a) - axisOf(o, a)) * axisOf(inv, a);
        const float t1 = (axisOf(b.max, a) - axisOf(o, a)) * axisOf(inv, a);
        tMin = std::max(tMin, std::min(t0, t1));
        tMax = std::min(tMax, std::max(t0, t1));
        if (tMax < tMin) return false;
    }
    return true;
}

// splitmix64: deterministic per-probe rotations.
u64 mix64(u64 x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}
float unit(u64 x) { return static_cast<float>(x >> 40) / static_cast<float>(1ull << 24); }

// Random rotation matrix (uniform quaternion, Shoemake).
void randomRotation(u64 seed, float m[9]) {
    const float u1 = unit(mix64(seed)), u2 = unit(mix64(seed + 1)), u3 = unit(mix64(seed + 2));
    const float a = std::sqrt(1.0f - u1), b = std::sqrt(u1);
    const float x = a * std::sin(2 * kPi * u2), y = a * std::cos(2 * kPi * u2);
    const float z = b * std::sin(2 * kPi * u3), w = b * std::cos(2 * kPi * u3);
    m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y - z * w), m[2] = 2 * (x * z + y * w);
    m[3] = 2 * (x * y + z * w), m[4] = 1 - 2 * (x * x + z * z), m[5] = 2 * (y * z - x * w);
    m[6] = 2 * (x * z - y * w), m[7] = 2 * (y * z + x * w), m[8] = 1 - 2 * (x * x + y * y);
}

// Spherical Fibonacci directions: evenly spread over the sphere.
std::vector<Vec3> fibonacciSphere(u32 n) {
    std::vector<Vec3> d(n);
    const float golden = kPi * (3.0f - std::sqrt(5.0f));
    for (u32 i = 0; i < n; ++i) {
        const float y = 1.0f - (static_cast<float>(i) + 0.5f) * 2.0f / static_cast<float>(n);
        const float r = std::sqrt(std::max(0.0f, 1.0f - y * y));
        const float phi = golden * static_cast<float>(i);
        d[i] = {r * std::cos(phi), y, r * std::sin(phi)};
    }
    return d;
}

float smoothstep(float e0, float e1, float x) {
    if (e1 == e0) return x < e0 ? 0.0f : 1.0f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Irradiance of an unoccluded sky (used for hits outside the grid).
Vec3 skyIrradiance(const BakeScene& s, Vec3 n) {
    if (s.useSkySH) return clampPositive(s.skySH[0] + s.skySH[1] * n.x + s.skySH[2] * n.y + s.skySH[3] * n.z) * s.skyIntensity;
    if (s.gradient) return clampPositive((s.sky + s.ground) * 0.5f + (s.sky - s.ground) * (n.y / 3.0f)) * s.skyIntensity;
    return s.ambient * s.skyIntensity;
}

} // namespace

void BakeScene::addTriangle(Vec3 a, Vec3 b, Vec3 c, u32 material) {
    positions.push_back(a);
    positions.push_back(b);
    positions.push_back(c);
    triangleMaterial.push_back(material);
}

Vec3 ProbeGrid::cellSize() const {
    auto step = [](float lo, float hi, u32 n) { return n > 1 ? (hi - lo) / static_cast<float>(n - 1) : 1.0f; };
    return {step(min.x, max.x, nx), step(min.y, max.y, ny), step(min.z, max.z, nz)};
}

Vec3 ProbeGrid::probePosition(u32 x, u32 y, u32 z) const {
    const Vec3 c = cellSize();
    return min + Vec3{c.x * static_cast<float>(x), c.y * static_cast<float>(y), c.z * static_cast<float>(z)};
}

Vec3 ProbeGrid::irradiance(Vec3 pos, Vec3 n, Vec3 fallback, float normalBias) const {
    if (probes.empty() || nx < 2 || ny < 2 || nz < 2) return fallback;
    const Vec3 cell = cellSize();
    const Vec3 p = pos + n * normalBias;
    // Fade to the fallback over half a cell outside the box.
    const Vec3 outside = math::max(math::max(min - p, p - max), Vec3{0.0f});
    const float fade = std::clamp(1.0f - math::length(outside) / (0.5f * std::min(cell.x, std::min(cell.y, cell.z))), 0.0f, 1.0f);
    if (fade <= 0.0f) return fallback;
    const Vec3 g{(p.x - min.x) / cell.x, (p.y - min.y) / cell.y, (p.z - min.z) / cell.z};
    const u32 dims[3] = {nx, ny, nz};
    u32 i0[3];
    float t[3];
    for (u32 a = 0; a < 3; ++a) {
        const float ga = std::clamp(axisOf(g, a), 0.0f, static_cast<float>(dims[a] - 1));
        i0[a] = std::min(static_cast<u32>(ga), dims[a] - 2);
        t[a] = std::clamp(ga - static_cast<float>(i0[a]), 0.0f, 1.0f);
    }
    Vec3 acc{0.0f};
    float wsum = 0.0f;
    for (u32 k = 0; k < 8; ++k) {
        const u32 dx = k & 1u, dy = (k >> 1) & 1u, dz = (k >> 2) & 1u;
        const Probe& pr = probes[index(i0[0] + dx, i0[1] + dy, i0[2] + dz)];
        if (!pr.valid) continue;
        float w = (dx ? t[0] : 1 - t[0]) * (dy ? t[1] : 1 - t[1]) * (dz ? t[2] : 1 - t[2]);
        const Vec3 toProbe = math::normalize(probePosition(i0[0] + dx, i0[1] + dy, i0[2] + dz) - p);
        const float wrap = math::dot(toProbe, n) * 0.5f + 0.5f;
        w *= wrap * wrap + 0.05f;
        if (w <= 0.0f) continue;
        acc += clampPositive(pr.c[0] + pr.c[1] * n.x + pr.c[2] * n.y + pr.c[3] * n.z) * w;
        wsum += w;
    }
    if (wsum < 1e-6f) return fallback;
    return acc / wsum * fade + fallback * (1.0f - fade);
}

// ------------------------------------------------------------------------------------- BVH

Bvh::Bvh(const BakeScene& scene) : m_scene(scene) {
    const u32 n = static_cast<u32>(scene.triangleCount());
    m_order.resize(n);
    std::iota(m_order.begin(), m_order.end(), 0u);
    if (n == 0) return;
    std::vector<Aabb> boxes(n);
    std::vector<Vec3> centers(n);
    for (u32 i = 0; i < n; ++i) {
        for (u32 v = 0; v < 3; ++v) boxes[i].expand(scene.positions[i * 3 + v]);
        centers[i] = boxes[i].center();
    }
    m_nodes.reserve(2 * n / kLeafSize + 1);
    m_nodes.push_back({});
    build(0, 0, n, boxes, centers);
}

void Bvh::build(u32 node, u32 first, u32 count, std::vector<Aabb>& boxes, std::vector<Vec3>& centers) {
    Aabb box, cbox;
    for (u32 i = first; i < first + count; ++i) {
        box.expand(boxes[m_order[i]].min);
        box.expand(boxes[m_order[i]].max);
        cbox.expand(centers[m_order[i]]);
    }
    m_nodes[node].box = box;
    if (count <= kLeafSize) {
        m_nodes[node].first = first;
        m_nodes[node].count = count;
        return;
    }
    // Binned SAH over the widest centroid axis.
    const Vec3 ext = cbox.max - cbox.min;
    const u32 axis = ext.x >= ext.y && ext.x >= ext.z ? 0 : ext.y >= ext.z ? 1 : 2;
    const float lo = axisOf(cbox.min, axis), span = axisOf(ext, axis);
    u32 mid = first + count / 2;
    if (span > 1e-9f) {
        struct Bin { Aabb box; u32 count = 0; } bins[kBins];
        auto binOf = [&](u32 tri) { return std::min(kBins - 1, static_cast<u32>((axisOf(centers[tri], axis) - lo) / span * kBins)); };
        for (u32 i = first; i < first + count; ++i) {
            Bin& b = bins[binOf(m_order[i])];
            b.box.expand(boxes[m_order[i]].min);
            b.box.expand(boxes[m_order[i]].max);
            ++b.count;
        }
        float best = std::numeric_limits<float>::max();
        u32 bestSplit = kBins / 2;
        for (u32 s = 1; s < kBins; ++s) {
            Aabb l, r;
            u32 cl = 0, cr = 0;
            for (u32 b = 0; b < s; ++b)
                if (bins[b].count) l.expand(bins[b].box.min), l.expand(bins[b].box.max), cl += bins[b].count;
            for (u32 b = s; b < kBins; ++b)
                if (bins[b].count) r.expand(bins[b].box.min), r.expand(bins[b].box.max), cr += bins[b].count;
            if (!cl || !cr) continue;
            const float cost = surfaceArea(l) * static_cast<float>(cl) + surfaceArea(r) * static_cast<float>(cr);
            if (cost < best) best = cost, bestSplit = s;
        }
        auto it = std::partition(m_order.begin() + first, m_order.begin() + first + count, [&](u32 tri) { return binOf(tri) < bestSplit; });
        mid = static_cast<u32>(it - m_order.begin());
    }
    if (mid == first || mid == first + count) {  // degenerate: median split along the axis
        mid = first + count / 2;
        std::nth_element(m_order.begin() + first, m_order.begin() + mid, m_order.begin() + first + count,
                         [&](u32 a, u32 b) { return axisOf(centers[a], axis) < axisOf(centers[b], axis); });
    }
    const u32 left = static_cast<u32>(m_nodes.size());
    m_nodes.push_back({});
    m_nodes.push_back({});
    m_nodes[node].first = left;
    m_nodes[node].count = 0;
    build(left, first, mid - first, boxes, centers);
    build(left + 1, mid, first + count - mid, boxes, centers);
}

template <bool AnyHit>
bool Bvh::traverse(Vec3 o, Vec3 d, float tMin, float tMax, Hit* hit) const {
    if (m_nodes.empty()) return false;
    const Vec3 inv{1.0f / (std::abs(d.x) > 1e-12f ? d.x : 1e-12f), 1.0f / (std::abs(d.y) > 1e-12f ? d.y : 1e-12f),
                   1.0f / (std::abs(d.z) > 1e-12f ? d.z : 1e-12f)};
    u32 stack[64];
    u32 sp = 0;
    stack[sp++] = 0;
    bool found = false;
    float closest = tMax;
    while (sp) {
        const Node& nd = m_nodes[stack[--sp]];
        if (!rayBox(nd.box, o, inv, tMin, closest)) continue;
        if (nd.count == 0) {
            if (sp + 2 > 64) continue;  // cannot happen with SAH depths on real scenes; stays safe
            stack[sp++] = nd.first;
            stack[sp++] = nd.first + 1;
            continue;
        }
        for (u32 i = nd.first; i < nd.first + nd.count; ++i) {
            const u32 tri = m_order[i];
            const Vec3 a = m_scene.positions[tri * 3], b = m_scene.positions[tri * 3 + 1], c = m_scene.positions[tri * 3 + 2];
            // Moller-Trumbore.
            const Vec3 e1 = b - a, e2 = c - a;
            const Vec3 pv = math::cross(d, e2);
            const float det = math::dot(e1, pv);
            if (std::abs(det) < 1e-12f) continue;
            const float invDet = 1.0f / det;
            const Vec3 tv = o - a;
            const float u = math::dot(tv, pv) * invDet;
            if (u < 0.0f || u > 1.0f) continue;
            const Vec3 qv = math::cross(tv, e1);
            const float v = math::dot(d, qv) * invDet;
            if (v < 0.0f || u + v > 1.0f) continue;
            const float t = math::dot(e2, qv) * invDet;
            if (t <= tMin || t >= closest) continue;
            if constexpr (AnyHit) return true;
            closest = t;
            found = true;
            hit->t = t;
            hit->triangle = tri;
            hit->normal = math::normalize(math::cross(e1, e2));
        }
    }
    if (found && hit) {
        hit->backface = math::dot(hit->normal, d) > 0.0f;
        if (hit->backface && m_scene.twoSided) {
            hit->normal = -hit->normal;
            hit->backface = false;
        }
    }
    return found;
}

bool Bvh::intersect(Vec3 origin, Vec3 dir, float tMin, float tMax, Hit& hit) const { return traverse<false>(origin, dir, tMin, tMax, &hit); }
bool Bvh::occluded(Vec3 origin, Vec3 dir, float tMin, float tMax) const { return traverse<true>(origin, dir, tMin, tMax, nullptr); }

// ---------------------------------------------------------------------------------- lighting

Vec3 skyRadiance(const BakeScene& s, Vec3 d) {
    // Radiance from irradiance coefficients: L(d) = a + 1.5 B.d (L1 cosine lobe convolution).
    if (s.useSkySH) return clampPositive(s.skySH[0] + (s.skySH[1] * d.x + s.skySH[2] * d.y + s.skySH[3] * d.z) * 1.5f) * s.skyIntensity;
    if (s.gradient) return (s.ground + (s.sky - s.ground) * (d.y * 0.5f + 0.5f)) * s.skyIntensity;
    return s.ambient * s.skyIntensity;
}

Vec3 directLight(const BakeScene& scene, const Bvh& bvh, Vec3 p, Vec3 n) {
    Vec3 sum{0.0f};
    for (const BakeLight& l : scene.lights) {
        if (l.type == BakeLight::Type::Directional) {
            const Vec3 L = -math::normalize(l.direction);
            const float NoL = math::dot(n, L);
            if (NoL <= 0.0f) continue;
            if (l.shadows && bvh.occluded(p, L, 1e-3f, 1e30f)) continue;
            sum += l.color * NoL;
            continue;
        }
        const Vec3 d = l.position - p;
        const float dist2 = std::max(math::dot(d, d), 1e-8f);
        const float dist = std::sqrt(dist2);
        const Vec3 L = d / dist;
        const float NoL = math::dot(n, L);
        if (NoL <= 0.0f) continue;
        const float r = dist2 / std::max(l.range * l.range, 1e-6f);
        const float window = std::clamp(1.0f - r * r, 0.0f, 1.0f);
        float atten = window * window / (dist2 + 1.0f);
        if (l.type == BakeLight::Type::Spot) atten *= smoothstep(l.cosOuter, l.cosInner, math::dot(-L, math::normalize(l.direction)));
        if (atten <= 0.0f) continue;
        if (l.shadows && bvh.occluded(p, L, 1e-3f, dist - 1e-3f)) continue;
        sum += l.color * (NoL * atten);
    }
    return sum;
}

ProbeGrid bake(const BakeScene& scene, const BakeSettings& settings, const ParallelFor& parallel, const std::atomic<bool>* cancel) {
    ProbeGrid grid;
    grid.nx = std::max(settings.nx, 2u);
    grid.ny = std::max(settings.ny, 2u);
    grid.nz = std::max(settings.nz, 2u);
    grid.min = math::min(settings.min, settings.max);
    grid.max = math::max(settings.min, settings.max);
    const usize count = static_cast<usize>(grid.nx) * grid.ny * grid.nz;
    grid.probes.assign(count, Probe{});
    const Bvh bvh(scene);
    const u32 rays = std::max(settings.rays, 16u);
    const std::vector<Vec3> dirs = fibonacciSphere(rays);
    const u32 bounces = std::max(settings.bounces, 1u);
    // Directly lit radiance leaving each hit is the same at every bounce: only the indirect part
    // changes. Cache nothing (hits differ per bounce because of the rotations): simple and fast
    // enough for a few hundred probes.
    ProbeGrid previous;  // empty at the first bounce: no indirect light yet
    std::vector<Probe> next(count);
    for (u32 bounce = 0; bounce < bounces; ++bounce) {
        auto work = [&](u32 begin, u32 end) {
            for (u32 i = begin; i < end; ++i) {
                if (cancel && cancel->load(std::memory_order_relaxed)) return;
                const u32 x = i % grid.nx, y = (i / grid.nx) % grid.ny, z = i / (grid.nx * grid.ny);
                const Vec3 origin = grid.probePosition(x, y, z);
                float rot[9];
                randomRotation(mix64(settings.seed ^ (static_cast<u64>(i) * 0x100000001B3ull) ^ (static_cast<u64>(bounce) << 48)), rot);
                Vec3 l0{0.0f}, lx{0.0f}, ly{0.0f}, lz{0.0f};
                u32 back = 0;
                for (const Vec3& d0 : dirs) {
                    const Vec3 d{rot[0] * d0.x + rot[1] * d0.y + rot[2] * d0.z, rot[3] * d0.x + rot[4] * d0.y + rot[5] * d0.z,
                                 rot[6] * d0.x + rot[7] * d0.y + rot[8] * d0.z};
                    Vec3 L{0.0f};
                    Bvh::Hit hit;
                    if (!bvh.intersect(origin, d, 0.0f, 1e30f, hit)) {
                        L = skyRadiance(scene, d);
                    } else if (hit.backface) {
                        ++back;
                    } else {
                        const BakeMaterial& m = scene.materials[scene.triangleMaterial[hit.triangle]];
                        const Vec3 p = origin + d * hit.t + hit.normal * 1e-3f;
                        Vec3 incoming = directLight(scene, bvh, p, hit.normal);
                        // Hits outside the grid read its nearest edge probes: an open sky there
                        // would leak light into closed rooms.
                        if (!previous.empty())
                            incoming += previous.irradiance(math::min(math::max(p, previous.min), previous.max), hit.normal,
                                                            skyIrradiance(scene, hit.normal));
                        L = m.emissive + mul(m.albedo, incoming);
                    }
                    l0 += L;
                    lx += L * d.x;
                    ly += L * d.y;
                    lz += L * d.z;
                }
                const float inv = 1.0f / static_cast<float>(rays);
                Probe& pr = next[i];
                pr.c[0] = l0 * inv;
                pr.c[1] = lx * (2.0f * inv);  // irradiance B = 2/3 of the radiance lobe 3 * mean(L d)
                pr.c[2] = ly * (2.0f * inv);
                pr.c[3] = lz * (2.0f * inv);
                pr.valid = scene.twoSided || static_cast<float>(back) <= settings.invalidBackfaces * static_cast<float>(rays);
            }
        };
        if (parallel) parallel(static_cast<u32>(count), work);
        else work(0, static_cast<u32>(count));
        if (cancel && cancel->load()) return {};
        grid.probes = next;
        previous = grid;
    }
    // A buried probe keeps no light: neighbours fill in through the interpolation.
    for (Probe& p : grid.probes)
        if (!p.valid) p = Probe{{}, false};
    (void)maxComponent;
    return grid;
}

} // namespace agr::gi
