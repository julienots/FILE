#include "agr/editor/GridMapEditing.hpp"

#include <cmath>

#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Prefab.hpp"

namespace agr::editor {

using math::Vec3;

Vec3 gridMapCellCenter(const GridMapComponent& g, const GridCell& c) {
    return {(static_cast<float>(c[0]) + 0.5f) * g.cellSize.x, (static_cast<float>(c[1]) + 0.5f) * g.cellSize.y,
            (static_cast<float>(c[2]) + 0.5f) * g.cellSize.z};
}

std::optional<GridCell> gridMapCellAt(const math::Mat4& world, const GridMapComponent& g, const math::Ray& ray) {
    const math::Mat4 inv = math::inverse(world);
    const Vec3 o = inv.transformPoint(ray.origin);
    const Vec3 d = inv.transformVector(ray.direction);
    if (std::abs(d.y) < 1e-6f) return std::nullopt;
    const float planeY = static_cast<float>(g.floor) * g.cellSize.y;
    const float t = (planeY - o.y) / d.y;
    if (t < 0.0f) return std::nullopt;
    const Vec3 p = o + d * t;
    return GridCell{static_cast<i32>(std::floor(p.x / std::max(g.cellSize.x, 1e-4f))), g.floor,
                    static_cast<i32>(std::floor(p.z / std::max(g.cellSize.z, 1e-4f)))};
}

ecs::Entity gridMapPieceAt(Scene& scene, ecs::Entity grid, const GridCell& cell) {
    const auto* g = scene.registry().tryGet<GridMapComponent>(grid);
    if (!g) return {};
    const Vec3 center = gridMapCellCenter(*g, cell);
    const float eps = 0.01f * std::min({g->cellSize.x, g->cellSize.y, g->cellSize.z});
    for (ecs::Entity c : scene.children(grid))
        if (math::length(scene.registry().get<TransformComponent>(c).position - center) < eps) return c;
    return {};
}

bool gridMapErase(Scene& scene, ecs::Entity grid, const GridCell& cell) {
    const ecs::Entity piece = gridMapPieceAt(scene, grid, cell);
    if (piece.isNull()) return false;
    scene.destroyEntity(piece);
    scene.flushDestroyed();
    return true;
}

ecs::Entity gridMapPlace(Scene& scene, ecs::Entity grid, const GridCell& cell, i32 item, bool replace) {
    const auto* g = scene.registry().tryGet<GridMapComponent>(grid);
    if (!g) return {};
    const auto palette = gridMapPalette(*g);
    if (item < 0 || static_cast<usize>(item) >= palette.size()) return {};
    const std::string& entry = palette[static_cast<usize>(item)];
    const Vec3 center = gridMapCellCenter(*g, cell);
    const Vec3 cellSize = g->cellSize;  // `g` may move when entities are created
    if (replace) gridMapErase(scene, grid, cell);
    ecs::Entity piece;
    const std::string_view ext = prefab::kExtension;
    if (entry.size() > ext.size() && entry.compare(entry.size() - ext.size(), ext.size(), ext) == 0) {
        auto inst = prefab::instantiate(scene, entry, grid);
        if (!inst) return {};
        piece = inst.value();
    } else {
        piece = scene.createEntity(entry.rfind("assets://", 0) == 0 ? entry.substr(entry.find_last_of('/') + 1) : entry, grid);
        auto& mr = scene.registry().emplace<MeshRendererComponent>(piece);
        if (entry == "cube" || entry == "sphere" || entry == "plane") {
            mr.mesh = entry == "cube" ? PrimitiveMesh::Cube : entry == "sphere" ? PrimitiveMesh::Sphere : PrimitiveMesh::Plane;
            auto& col = scene.registry().emplace<ColliderComponent>(piece);  // static: walls you collide with
            col.shape = entry == "sphere" ? ColliderShape3D::Sphere : ColliderShape3D::Box;
            col.size = entry == "plane" ? Vec3{1.0f, 0.02f, 1.0f} : Vec3{1.0f};
            col.radius = 0.5f;
        } else {
            mr.model = entry;
            scene.registry().emplace<ColliderComponent>(piece).shape = ColliderShape3D::Mesh;
        }
        // Built-in pieces fill the cell.
        if (entry == "cube" || entry == "sphere" || entry == "plane") scene.registry().get<TransformComponent>(piece).scale = cellSize;
    }
    scene.registry().get<TransformComponent>(piece).position = center;
    if (replace) scene.updateTransforms();
    return piece;
}

} // namespace agr::editor
