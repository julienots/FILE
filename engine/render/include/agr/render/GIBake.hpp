#pragma once
// Global illumination: a grid of irradiance probes baked on the CPU by ray tracing the scene's
// triangles (BVH), with direct light and shadows at every hit, the sky for escaping rays, and
// several bounces (each bounce reads the previous grid at the hit point). Every probe stores
// its irradiance as L1 spherical harmonics: E(n) = a + Bx * n.x + By * n.y + Bz * n.z per
// channel, in the renderer's ambient convention (a uniform sky of radiance L gives E = L).
// Probes buried in geometry (most rays hit back faces) are marked invalid and skipped by the
// interpolation, which limits light and shadow leaking through walls.
//
// Pure CPU code with no device: baked on a worker thread by GIVolumes (RenderPlugin), tested
// headless.
#include <atomic>
#include <functional>
#include <vector>

#include "agr/core/Types.hpp"
#include "agr/math/Geometry.hpp"
#include "agr/math/Math.hpp"

namespace agr::gi {

/// Surface of a triangle, linear colors.
struct BakeMaterial {
    math::Vec3 albedo{0.8f, 0.8f, 0.8f};
    math::Vec3 emissive{0.0f, 0.0f, 0.0f};
};

/// Light as the PBR shader applies it (same units, same falloff).
struct BakeLight {
    enum class Type : u8 { Directional, Point, Spot };
    Type type = Type::Directional;
    math::Vec3 position{0.0f};
    math::Vec3 direction{0.0f, -1.0f, 0.0f};  ///< Where the light travels (directional, spot).
    math::Vec3 color{1.0f};                   ///< Linear color x intensity.
    float range = 10.0f;
    float cosOuter = 0.0f, cosInner = 1.0f;   ///< Spot cone.
    bool shadows = true;
};

/// Everything a bake needs, gathered on the main thread.
struct BakeScene {
    std::vector<math::Vec3> positions;  ///< Three per triangle, world space.
    std::vector<u32> triangleMaterial;  ///< One per triangle, index into materials.
    std::vector<BakeMaterial> materials;
    bool twoSided = false;              ///< Back faces count as surfaces (no validity test).
    std::vector<BakeLight> lights;
    /// Sky seen by escaping rays: a gradient from `ground` (straight down) to `sky` (straight
    /// up) when `gradient`, else `ambient` everywhere. When `useSkySH`, the L1 coefficients
    /// skySH (a, Bx, By, Bz) replace both (image skies).
    bool gradient = false;
    math::Vec3 sky{0.5f}, ground{0.2f}, ambient{0.3f};
    bool useSkySH = false;
    math::Vec3 skySH[4]{};
    float skyIntensity = 1.0f;

    void addTriangle(math::Vec3 a, math::Vec3 b, math::Vec3 c, u32 material);
    usize triangleCount() const { return triangleMaterial.size(); }
};

/// One baked probe: irradiance E(n) = c[0] + c[1] * n.x + c[2] * n.y + c[3] * n.z.
struct Probe {
    math::Vec3 c[4]{};
    bool valid = true;
};

struct ProbeGrid {
    math::Vec3 min{0.0f}, max{0.0f};
    u32 nx = 0, ny = 0, nz = 0;
    std::vector<Probe> probes;  ///< x fastest, then y, then z.

    usize index(u32 x, u32 y, u32 z) const { return (static_cast<usize>(z) * ny + y) * nx + x; }
    math::Vec3 probePosition(u32 x, u32 y, u32 z) const;
    math::Vec3 cellSize() const;
    bool empty() const { return probes.empty(); }
    /// Irradiance at `pos` for the surface normal `n`, interpolated like the shader does
    /// (trilinear, invalid probes and probes behind the surface weigh less). `fallback`
    /// outside the grid or when no probe around is valid.
    math::Vec3 irradiance(math::Vec3 pos, math::Vec3 n, math::Vec3 fallback, float normalBias = 0.0f) const;
};

struct BakeSettings {
    u32 nx = 8, ny = 4, nz = 8;  ///< Probes per axis (>= 2 each).
    math::Vec3 min{-5.0f}, max{5.0f};
    u32 rays = 256;              ///< Per probe and per bounce.
    u32 bounces = 2;             ///< 1 = light that bounced once off surfaces; 2+ adds more.
    float invalidBackfaces = 0.25f;  ///< Fraction of back face hits that marks a probe as buried.
    u64 seed = 1;
};

/// Ray tracing structure over a BakeScene (binned SAH BVH). Built once per bake.
class Bvh {
public:
    explicit Bvh(const BakeScene& scene);
    struct Hit {
        float t = 0.0f;
        u32 triangle = 0;
        math::Vec3 normal{0.0f};  ///< Geometric normal facing the ray's origin side when twoSided.
        bool backface = false;
    };
    /// Closest hit in (tMin, tMax).
    bool intersect(math::Vec3 origin, math::Vec3 dir, float tMin, float tMax, Hit& hit) const;
    /// Any hit in (tMin, tMax): shadow rays.
    bool occluded(math::Vec3 origin, math::Vec3 dir, float tMin, float tMax) const;
    usize nodeCount() const { return m_nodes.size(); }

private:
    struct Node {
        math::Aabb box;
        u32 first = 0, count = 0;  ///< Leaf: triangle range in m_order; inner: count == 0, first = left child.
    };
    template <bool AnyHit>
    bool traverse(math::Vec3 o, math::Vec3 d, float tMin, float tMax, Hit* hit) const;
    void build(u32 node, u32 first, u32 count, std::vector<math::Aabb>& boxes, std::vector<math::Vec3>& centers);

    const BakeScene& m_scene;
    std::vector<Node> m_nodes;
    std::vector<u32> m_order;
};

/// Runs `fn(begin, end)` over [0, count): parallel when a runner is given (JobSystem::parallelFor).
using ParallelFor = std::function<void(u32 count, const std::function<void(u32, u32)>& fn)>;

/// Bakes the grid. Returns an empty grid when `cancel` becomes true.
ProbeGrid bake(const BakeScene& scene, const BakeSettings& settings, const ParallelFor& parallel = {},
               const std::atomic<bool>* cancel = nullptr);

/// Light reaching a surface point directly (sum of lights x N.L x falloff x shadow): the same
/// quantity the shader multiplies by the albedo.
math::Vec3 directLight(const BakeScene& scene, const Bvh& bvh, math::Vec3 p, math::Vec3 n);

/// Sky radiance in direction `d`.
math::Vec3 skyRadiance(const BakeScene& scene, math::Vec3 d);

} // namespace agr::gi
