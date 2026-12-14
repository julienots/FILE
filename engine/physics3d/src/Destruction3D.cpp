#include "agr/physics3d/Destruction3D.hpp"

#include <algorithm>
#include <cmath>

#include "agr/core/Log.hpp"
#include "agr/physics3d/Fracture.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/render/Primitives.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/scene/DynamicMesh.hpp"
#include "agr/scene/Reflection.hpp"

namespace agr {

using math::Vec3;

namespace {

FractureMesh boxMesh(Vec3 size, Vec3 offset) {
    FractureMesh m;
    const Vec3 h = size * 0.5f;
    // 6 faces, 4 vertices each (own UVs), counter-clockwise seen from outside.
    const Vec3 n[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const Vec3& f : n) {
        const Vec3 u = std::fabs(f.y) > 0.5f ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        const Vec3 v = math::cross(f, u);
        const u32 base = static_cast<u32>(m.positions.size());
        const float su[4] = {-1, 1, 1, -1}, sv[4] = {-1, -1, 1, 1};
        for (int i = 0; i < 4; ++i) {
            const Vec3 p = f + u * su[i] + v * sv[i];
            m.positions.push_back(offset + Vec3{p.x * h.x, p.y * h.y, p.z * h.z});
            m.uvs.push_back({su[i] * 0.5f + 0.5f, sv[i] * 0.5f + 0.5f});
        }
        // Winding: (u, v, f) is right-handed so u x v = f -> CCW from outside.
        m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    return m;
}

/// The entity's shape in its own space (unscaled), with UVs when known.
bool sourceMesh(Scene& scene, ecs::Entity e, FractureMesh& out,
                const std::function<bool(const std::string&, i32, std::vector<Vec3>&, std::vector<u32>&)>& modelMesh) {
    auto& reg = scene.registry();
    if (const auto* dm = reg.tryGet<DynamicMeshComponent>(e); dm && !dm->worldSpace && dm->indices.size() >= 12) {
        out.positions = dm->positions;
        out.uvs = dm->uvs.size() == dm->positions.size() ? dm->uvs : std::vector<math::Vec2>{};
        out.indices = dm->indices;
        return true;
    }
    if (const auto* mr = reg.tryGet<MeshRendererComponent>(e)) {
        if (mr->model.empty() && (mr->mesh == PrimitiveMesh::Cube || mr->mesh == PrimitiveMesh::Sphere)) {
            const MeshData md = makePrimitive(mr->mesh);
            for (const auto& v : md.vertices) {
                out.positions.push_back(v.position);
                out.uvs.push_back({v.uv.x * mr->uvScale.x, v.uv.y * mr->uvScale.y});
            }
            out.indices = md.indices;
            return out.indices.size() >= 12;
        }
        if (!mr->model.empty() && modelMesh && modelMesh(mr->model, mr->meshIndex, out.positions, out.indices) && out.indices.size() >= 12) return true;
        out = {};
    }
    if (const auto* col = reg.tryGet<ColliderComponent>(e); col && col->shape == ColliderShape3D::Box) {
        out = boxMesh(col->size, col->offset);
        return true;
    }
    return false;
}

} // namespace

std::vector<ecs::Entity> breakDestructible3D(Scene& scene, ecs::Entity e, Vec3 impactPoint, Vec3 impactVelocity,
                                             const std::function<bool(const std::string&, i32, std::vector<Vec3>&, std::vector<u32>&)>& modelMesh) {
    std::vector<ecs::Entity> pieces;
    auto& reg = scene.registry();
    if (!scene.valid(e)) return pieces;
    auto* d = reg.tryGet<Destructible3DComponent>(e);
    if (!d || d->broken) return pieces;
    FractureMesh mesh;
    if (!sourceMesh(scene, e, mesh, modelMesh)) {
        AGR_LOG_WARN("Physics3D", "'{}': Destructible3D needs a mesh (DynamicMesh, MeshRenderer cube / sphere / model) or a box Collider", scene.nameOf(e));
        d->broken = true;
        return pieces;
    }
    Vec3 pos, scale;
    math::Quat rot;
    const math::Mat4 world = scene.worldMatrix(e);
    math::decompose(world, pos, rot, scale);
    // Bake the scale: pieces are unscaled bodies (their colliders stay exact).
    for (Vec3& p : mesh.positions) p = {p.x * scale.x, p.y * scale.y, p.z * scale.z};
    const math::Mat4 inv = math::inverse(math::Mat4::trs(pos, rot, Vec3{1.0f}));
    FractureSettings fs;
    fs.pieces = static_cast<u32>(std::clamp(d->pieces, 1, 128));
    fs.seed = static_cast<u32>(d->seed);
    fs.clusterAtPoint = std::clamp(d->clusterAtImpact, 0.0f, 1.0f);
    fs.impactPoint = inv.transformPoint(impactPoint);
    const float meanScale = (std::fabs(scale.x) + std::fabs(scale.y) + std::fabs(scale.z)) / 3.0f;
    fs.clusterRadius = std::max(d->clusterRadius * meanScale, 0.02f);
    const FractureResult fr = fractureMesh(mesh, fs);
    if (fr.pieces.empty()) {
        d->broken = true;
        return pieces;
    }

    // Pieces copy the look and the physics material of the original.
    // Copies: creating the pieces grows the component pools (pointers into them would dangle).
    const std::optional<MeshRendererComponent> mr = reg.tryGet<MeshRendererComponent>(e) ? std::optional(*reg.tryGet<MeshRendererComponent>(e)) : std::nullopt;
    const std::optional<ColliderComponent> col = reg.tryGet<ColliderComponent>(e) ? std::optional(*reg.tryGet<ColliderComponent>(e)) : std::nullopt;
    const Destructible3DComponent cfg = *d;
    const std::string base = scene.nameOf(e);
    const Vec3 worldCenter = pos;
    u32 index = 0;
    for (const FracturePiece& fp : fr.pieces) {
        const ecs::Entity p = scene.createEntity(base + ".Piece" + std::to_string(++index));
        const Vec3 center = math::Mat4::trs(pos, rot, Vec3{1.0f}).transformPoint(fp.center);
        auto& t = reg.get<TransformComponent>(p);
        t.position = center;
        t.rotation = rot;
        t.scale = Vec3{1.0f};
        auto& dm = reg.emplace<DynamicMeshComponent>(p);
        // 0.5% smaller: neighbours do not start in contact and push each other away.
        dm.positions.reserve(fp.mesh.positions.size());
        for (const Vec3& v : fp.mesh.positions) dm.positions.push_back(v * 0.995f);
        dm.uvs = fp.mesh.uvs;
        dm.indices = fp.mesh.indices;
        dm.version = 1;
        auto& pmr = reg.emplace<MeshRendererComponent>(p);
        if (mr) {
            pmr = *mr;
            pmr.model.clear();
            pmr.skin = -1;
        }
        auto& pcol = reg.emplace<ColliderComponent>(p);
        pcol.shape = ColliderShape3D::Convex;
        if (col) {
            pcol.density = col->density;
            pcol.friction = col->friction;
            pcol.restitution = col->restitution;
            pcol.layer = col->layer;
            pcol.collidesWith = col->collidesWith;
        }
        auto& prb = reg.emplace<RigidBodyComponent>(p);
        prb.type = BodyType3D::Dynamic;
        auto& deb = reg.emplace<Debris3DComponent>(p);
        deb.lifetime = cfg.debrisLifetime;
        deb.fade = cfg.debrisFade;
        deb.source = e;
        Vec3 out = center - impactPoint;
        const float dist = math::length(out);
        out = dist > 1e-4f ? out / dist : math::normalize(center - worldCenter + Vec3{0.0f, 0.01f, 0.0f});
        const float falloff = 1.0f / (1.0f + dist * 0.6f);  // pieces near the impact fly faster
        deb.initialVelocity = out * (cfg.explosion * (0.6f + falloff)) + impactVelocity * cfg.inheritImpact;
        pieces.push_back(p);
    }
    reg.get<Destructible3DComponent>(e).broken = true;
    reg.get<StateComponent>(e).active = false;
    return pieces;
}

void Destruction3DSystem::snapshot(Scene& scene, Physics3DWorld& world) {
    m_prevVelocity.clear();
    auto& reg = scene.registry();
    reg.view<RigidBodyComponent>().each([&](ecs::Entity e, RigidBodyComponent& rb) {
        if (rb.type == BodyType3D::Static) return;
        if (const auto v = world.velocity(e)) m_prevVelocity[e.packed()] = *v;
    });
    reg.view<CharacterController3DComponent>().each([&](ecs::Entity e, CharacterController3DComponent&) {
        if (const auto v = world.velocity(e)) m_prevVelocity[e.packed()] = *v;
    });
}

void Destruction3DSystem::beforeStep(Scene& scene, Physics3DWorld& world, float dt, std::vector<Destruction3DEvent>& broke) {
    auto& reg = scene.registry();
    const auto modelMesh = [&world](const std::string& model, i32 index, std::vector<Vec3>& positions, std::vector<u32>& indices) {
        if (!world.collisionMeshSource()) return false;
        const auto cm = world.collisionMeshSource()(model, index < 0 ? 0 : index);
        if (!cm) return false;
        positions = cm->positions;
        indices = cm->indices;
        return true;
    };
    // Scripted breaks and health.
    std::vector<std::pair<ecs::Entity, Vec3>> toBreak;
    reg.view<Destructible3DComponent>().each([&](ecs::Entity e, Destructible3DComponent& d) {
        if (d.broken || !scene.isActiveInHierarchy(e)) return;
        if (!d.healthReady) {
            d.health = d.maxHealth;
            d.healthReady = true;
        }
        const bool dead = d.maxHealth > 0.0f && d.health <= 0.0f;
        if (!d.breakNow && !dead) return;
        const Vec3 center = scene.worldMatrix(e).translation();
        toBreak.emplace_back(e, math::length(d.breakPoint) > 0.0f ? d.breakPoint : center);
        d.breakNow = false;
    });
    for (auto& [e, point] : toBreak) {
        const auto pieces = breakDestructible3D(scene, e, point, Vec3{0.0f}, modelMesh);
        if (!pieces.empty()) broke.push_back({e, point, static_cast<u32>(pieces.size())});
    }
    // Debris: launch once their body exists, age, shrink away, cap the count.
    std::vector<std::pair<float, ecs::Entity>> alive;
    std::vector<ecs::Entity> remove;
    reg.view<Debris3DComponent>().each([&](ecs::Entity e, Debris3DComponent& deb) {
        if (!deb.launched && world.hasBody(e)) {
            world.setVelocity(e, deb.initialVelocity);
            deb.launched = true;
            deb.baseScale = reg.get<TransformComponent>(e).scale;
        }
        if (deb.lifetime <= 0.0f) return;
        deb.age += dt;
        alive.emplace_back(deb.age, e);
        const float left = deb.lifetime + deb.fade - deb.age;
        if (left <= 0.0f) {
            remove.push_back(e);
        } else if (left < deb.fade) {
            const float k = std::max(left / std::max(deb.fade, 1e-3f), 0.05f);
            reg.get<TransformComponent>(e).scale = deb.baseScale * k;
        }
    });
    if (alive.size() > kMaxDebris) {
        std::sort(alive.begin(), alive.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 0; i < alive.size() - kMaxDebris; ++i) {
            auto& deb = reg.get<Debris3DComponent>(alive[i].second);
            deb.age = std::max(deb.age, deb.lifetime);  // start fading now
        }
    }
    for (ecs::Entity e : remove) scene.destroyEntity(e);
    snapshot(scene, world);
}

void Destruction3DSystem::afterStep(Scene& scene, Physics3DWorld& world, const std::vector<Collision3DEvent>& events,
                                    std::vector<Destruction3DEvent>& broke) {
    auto& reg = scene.registry();
    const auto modelMesh = [&world](const std::string& model, i32 index, std::vector<Vec3>& positions, std::vector<u32>& indices) {
        if (!world.collisionMeshSource()) return false;
        const auto cm = world.collisionMeshSource()(model, index < 0 ? 0 : index);
        if (!cm) return false;
        positions = cm->positions;
        indices = cm->indices;
        return true;
    };
    const auto prev = [&](ecs::Entity e) {
        const auto it = m_prevVelocity.find(e.packed());
        return it != m_prevVelocity.end() ? it->second : Vec3{0.0f};
    };
    for (const Collision3DEvent& ev : events) {
        if (!ev.begin || ev.trigger) continue;
        for (int side = 0; side < 2; ++side) {
            const ecs::Entity self = side == 0 ? ev.a : ev.b;
            const ecs::Entity other = side == 0 ? ev.b : ev.a;
            if (!scene.valid(self) || !scene.valid(other)) continue;
            auto* d = reg.tryGet<Destructible3DComponent>(self);
            if (!d || d->broken || d->breakSpeed <= 0.0f) continue;
            if (const auto* deb = reg.tryGet<Debris3DComponent>(other); deb && deb->source == self) continue;
            const Vec3 hitter = prev(other);
            const Vec3 rel = hitter - prev(self);
            if (math::length(rel) < d->breakSpeed) continue;
            // Impact point: where the hitter meets the object, along its approach.
            const math::Mat4 sm = scene.worldMatrix(self), om = scene.worldMatrix(other);
            const Vec3 sc = sm.translation(), oc = om.translation();
            Vec3 point = (sc + oc) * 0.5f;
            const Vec3 to = sc - oc;
            if (math::length(to) > 1e-4f) {
                const auto hit = world.raycast(oc, math::normalize(to), math::length(to) + 1.0f, 0xFFFFFFFFu, [self](ecs::Entity h) { return h == self; });
                if (hit) point = hit->point;
            }
            const auto pieces = breakDestructible3D(scene, self, point, hitter, modelMesh);
            if (!pieces.empty()) broke.push_back({self, point, static_cast<u32>(pieces.size())});
        }
    }
}

void registerDestruction3DComponents() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<Destructible3DComponent>()) return;
    using D = Destructible3DComponent;
    constexpr u32 kRuntime = FieldFlag_Transient;
    reg.add<D>("Destructible3D")
        .category("Physics 3D")
        .description("Breaks into convex pieces (Voronoi) on a strong impact, at 0 health or from a script (breakNow).")
        .field("pieces", &D::pieces, {.rangeMin = 1.0f, .rangeMax = 128.0f})
        .field("seed", &D::seed)
        .field("breakSpeed", &D::breakSpeed, {.tooltip = "m/s of impact that breaks it; 0 = never by impacts", .rangeMin = 0.0f, .rangeMax = 100.0f, .speed = 0.05f})
        .field("maxHealth", &D::maxHealth, {.tooltip = "> 0: breaks when health reaches 0 (combat damage)", .rangeMin = 0.0f, .rangeMax = 100000.0f, .speed = 0.5f})
        .field("clusterAtImpact", &D::clusterAtImpact, {.tooltip = "0 = even pieces, 1 = small pieces around the impact", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("clusterRadius", &D::clusterRadius, {.rangeMin = 0.01f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("explosion", &D::explosion, {.tooltip = "m/s outward given to the pieces", .rangeMin = 0.0f, .rangeMax = 50.0f, .speed = 0.05f})
        .field("inheritImpact", &D::inheritImpact, {.tooltip = "Fraction of the hitter's velocity given to the pieces", .rangeMin = 0.0f, .rangeMax = 1.0f, .speed = 0.01f})
        .field("debrisLifetime", &D::debrisLifetime, {.tooltip = "s before the pieces shrink away; 0 = they stay", .rangeMin = 0.0f, .rangeMax = 600.0f, .speed = 0.1f})
        .field("debrisFade", &D::debrisFade, {.rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.01f})
        .field("breakNow", &D::breakNow, {.tooltip = "Scripts: break at the next physics step", .flags = kRuntime})
        .field("breakPoint", &D::breakPoint, {.tooltip = "World impact point for breakNow (zero = center)", .flags = kRuntime})
        .field("health", &D::health, {.flags = kRuntime})
        .field("broken", &D::broken, {.flags = kRuntime | FieldFlag_ReadOnly});
}

} // namespace agr
