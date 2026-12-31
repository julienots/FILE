#include "agr/physics3d/Physics3DWorld.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

#define ENABLE_VHACD_IMPLEMENTATION 1
#include <VHACD.h>

namespace agr {

std::vector<std::vector<math::Vec3>> decomposeConvex(const CollisionMesh& mesh) {
    if (mesh.indices.size() < 12 || mesh.indices.size() % 3 || mesh.positions.size() < 4 ||
        mesh.indices.size() > std::numeric_limits<u32>::max() || mesh.positions.size() > std::numeric_limits<u32>::max())
        return {};
    for (u32 index : mesh.indices)
        if (index >= mesh.positions.size()) return {};

    std::vector<float> xyz;
    xyz.reserve(mesh.positions.size() * 3);
    math::Vec3 lo = mesh.positions.front(), hi = lo;
    for (const auto& v : mesh.positions) {
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return {};
        xyz.insert(xyz.end(), {v.x, v.y, v.z});
        lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
        hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
    }
    if (lo.x == hi.x || lo.y == hi.y || lo.z == hi.z) return {};

    // Bounded work for the first spawn. All instances share the unscaled result.
    VHACD::IVHACD::Parameters params;
    params.m_asyncACD = false;
    params.m_resolution = 64000;
    params.m_maxRecursionDepth = 5;
    params.m_maxConvexHulls = 12;
    params.m_maxNumVerticesPerCH = 48;
    auto release = [](VHACD::IVHACD* d) { d->Release(); };
    std::unique_ptr<VHACD::IVHACD, decltype(release)> solver(VHACD::CreateVHACD(), release);
    if (!solver || !solver->Compute(xyz.data(), static_cast<u32>(mesh.positions.size()), mesh.indices.data(),
                                     static_cast<u32>(mesh.indices.size() / 3), params)) return {};

    std::vector<std::vector<math::Vec3>> hulls;
    for (u32 i = 0; i < solver->GetNConvexHulls(); ++i) {
        VHACD::IVHACD::ConvexHull part;
        if (!solver->GetConvexHull(i, part) || part.m_points.size() < 4) return {};
        auto& points = hulls.emplace_back();
        for (const auto& v : part.m_points)
            points.push_back({static_cast<float>(v.mX), static_cast<float>(v.mY), static_cast<float>(v.mZ)});
    }
    return hulls;
}

} // namespace agr
