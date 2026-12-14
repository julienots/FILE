#include "agr/physics3d/Physics3DPlugin.hpp"

#include <mutex>
#include <unordered_map>

#include "agr/animation/AnimationPlugin.hpp"
#include "agr/animation/ControlRig3D.hpp"
#include "agr/assets/Model.hpp"
#include "agr/physics3d/Physics3DComponents.hpp"
#include "agr/physics3d/Traversal3D.hpp"
#include "agr/physics3d/Destruction3D.hpp"
#include "agr/physics3d/Ragdoll3D.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/runtime/Input.hpp"
#include "agr/runtime/InputActions.hpp"
#include "agr/runtime/Engine.hpp"

namespace agr {

bool lineBlocked(const Physics3DWorld& world, const Scene& scene, math::Vec3 from, math::Vec3 to, ecs::Entity ignore) {
    math::Vec3 start = from;
    for (int tries = 0; tries < 12; ++tries) {
        const math::Vec3 d = to - start;
        const float dist = math::length(d);
        if (dist < 0.05f) return false;
        const auto hit = world.raycast(start, d / dist, dist - 0.05f);
        if (!hit) return false;
        bool own = false;  // the source's own body (or a parent body carrying it)
        for (ecs::Entity e = ignore; !e.isNull() && !own; e = scene.parent(e)) own = e == hit->entity;
        if (!own && hit->distance > 0.02f) return true;
        // Started inside a collider (the listener's head or capsule), or met the source's own body:
        // continue past it (25 cm steps inside, just past the hit otherwise).
        start = (hit->distance <= 0.02f ? start : hit->point) + d / dist * (hit->distance <= 0.02f ? 0.25f : 0.05f);
    }
    return false;
}

PluginInfo Physics3DPlugin::info() const {
    return {"Physics3D", "1.0", "3D rigid bodies, colliders and triggers (Jolt Physics)", "Superessence Studio", {}};
}

bool probeGround3D(Physics3DWorld& world, Scene& scene, math::Vec3 origin, float maxDistance, math::Vec3& point, math::Vec3& normal) {
    // Rays go through dynamic props and character capsules; a ray starting inside a static body
    // (a foot sunk in a step) moves down past it.
    const auto ground = [&scene](ecs::Entity e) {
        if (!scene.valid(e)) return true;
        if (scene.registry().tryGet<CharacterController3DComponent>(e)) return false;
        const auto* rb = scene.registry().tryGet<RigidBodyComponent>(e);
        return !rb || rb->type != BodyType3D::Dynamic;
    };
    math::Vec3 start = origin;
    float left = maxDistance;
    for (int tries = 0; tries < 16 && left > 0.0f; ++tries) {
        const auto hit = world.raycast(start, {0.0f, -1.0f, 0.0f}, left, 0xFFFFFFFFu, ground);
        if (!hit) return false;
        if (hit->distance > 1e-3f) {
            point = hit->point;
            normal = hit->normal;
            return true;
        }
        start.y -= 0.02f;
        left -= 0.02f;
    }
    return false;
}

Status Physics3DPlugin::onLoad(Engine& engine) {
    registerPhysics3DComponents();
    registerTraversal3DComponent();
    registerDestruction3DComponents();
    registerRagdoll3DComponents();
    setPostAnimationPass("physics3d.ragdoll", poseRagdollBones3D);
    m_world = std::make_unique<Physics3DWorld>();
    m_world->setJobSystem(&engine.jobs());
    // Mesh / Convex colliders: geometry imported from the model files (glTF, OBJ, FBX), cached.
    struct MeshCache {
        std::mutex mutex;
        std::unordered_map<std::string, std::shared_ptr<const CollisionMesh>> meshes;
    };
    m_world->setCollisionMeshSource([&vfs = engine.vfs(), cache = std::make_shared<MeshCache>()](const std::string& model, i32 index)
                                        -> std::shared_ptr<const CollisionMesh> {
        std::lock_guard lock(cache->mutex);
        const std::string key = model + "#" + std::to_string(index);
        if (auto it = cache->meshes.find(key); it != cache->meshes.end()) return it->second;
        std::shared_ptr<const CollisionMesh> result;
        if (auto data = importModel(vfs, model); data && index >= 0 && static_cast<usize>(index) < data.value().meshes.size()) {
            const ModelMesh& src = data.value().meshes[static_cast<usize>(index)];
            auto mesh = std::make_shared<CollisionMesh>();
            mesh->positions.reserve(src.vertices.size());
            for (const ModelVertex& v : src.vertices) mesh->positions.push_back(v.position);
            mesh->indices = src.indices;
            result = std::move(mesh);
        }
        cache->meshes[key] = result;  // failures too: no retry every rebuild
        return result;
    });
    engine.registerService<Physics3DPlugin>(this);
    m_lineOfSight.blocked = [this, &engine](math::Vec3 from, math::Vec3 to, ecs::Entity ignore) {
        return lineBlocked(*m_world, engine.scene(), from, to, ignore);
    };
    engine.registerService<LineOfSightService>(&m_lineOfSight);
    // Feet of ControlRig3D characters stand on static and kinematic bodies (floors, stairs,
    // platforms), never on dynamic props nor on the character's own capsule.
    setControlRigGroundQuery("physics3d", [world = m_world.get()](Scene& scene, math::Vec3 origin, float maxDistance, math::Vec3& point, math::Vec3& normal) {
        return probeGround3D(*world, scene, origin, maxDistance, point, normal);
    });
    return {};
}

void Physics3DPlugin::onUnload(Engine& engine) {
    engine.registerService<Physics3DPlugin>(nullptr);
    engine.registerService<LineOfSightService>(nullptr);
    setControlRigGroundQuery("physics3d", {});
    setPostAnimationPass("physics3d.ragdoll", {});
    if (m_hitstopLeft > 0.0f) engine.setTimeScale(m_savedTimeScale);
    m_hitstopLeft = 0.0f;
    m_world.reset();  // detaches from engine.jobs() before the engine shuts it down
}

namespace {

/// Horizontal forward / right of the primary camera (world -Z / +X without one).
void cameraAxes(Scene& scene, math::Vec3& forward, math::Vec3& right) {
    forward = {0.0f, 0.0f, -1.0f};
    right = {1.0f, 0.0f, 0.0f};
    bool found = false;
    scene.registry().view<CameraComponent>().each([&](ecs::Entity ce, CameraComponent& cam) {
        if (found || !cam.primary || !scene.isActiveInHierarchy(ce)) return;
        const math::Mat4 m = scene.worldMatrix(ce);
        math::Vec3 f = m.transformVector({0.0f, 0.0f, -1.0f});
        f.y = 0.0f;
        if (math::length(f) < 1e-3f) {  // looking straight down: the top of the screen is forward
            f = m.transformVector({0.0f, 1.0f, 0.0f});
            f.y = 0.0f;
        }
        if (math::length(f) < 1e-3f) return;
        forward = math::normalize(f);
        right = math::normalize(math::cross(forward, {0.0f, 1.0f, 0.0f}));
        found = true;
    });
}

bool actionDown(const InputActions& a, const Input& in, const char* name, std::initializer_list<Key> fallback) {
    if (a.has(name)) return a.down(name);
    for (Key k : fallback)
        if (in.keyDown(k)) return true;
    return false;
}

} // namespace

void Physics3DPlugin::onUpdate(Engine& engine, const FrameTime& time) {
    if (m_hitstopLeft > 0.0f) {
        m_hitstopLeft -= static_cast<float>(time.unscaledDeltaSeconds);
        if (m_hitstopLeft <= 0.0f) {
            m_hitstopLeft = 0.0f;
            engine.setTimeScale(m_savedTimeScale);
        }
    }
    // Read the player's input every frame and latch the presses, so a tap shorter than a fixed
    // step is not lost.
    Scene& scene = engine.scene();
    auto& reg = scene.registry();
    bool haveAxes = false;
    math::Vec3 camF, camR;
    reg.view<Traversal3DComponent>().each([&](ecs::Entity e, Traversal3DComponent& t) {
        if (!scene.isActiveInHierarchy(e)) return;
        if (t.autoInput) {
            const InputActions& a = engine.actions();
            const Input& in = engine.input();
            t.inputMove = {a.has("move_x") ? a.value("move_x") : 0.0f, a.has("move_y") ? a.value("move_y") : 0.0f};
            t.inputJump = actionDown(a, in, "jump", {Key::Space});
            t.inputRun = actionDown(a, in, "run", {Key::LeftShift});
            t.inputDash = actionDown(a, in, "dash", {Key::F});
            t.inputGrapple = actionDown(a, in, "grapple", {Key::E});
            t.inputDescend = actionDown(a, in, "descend", {Key::C});
            if (t.cameraRelative && !haveAxes) {
                cameraAxes(scene, camF, camR);
                haveAxes = true;
            }
            if (t.cameraRelative) {
                math::Vec3 aim = camF;
                bool aimFound = false;
                scene.registry().view<CameraComponent>().each([&](ecs::Entity ce, CameraComponent& cam) {
                    if (aimFound || !cam.primary || !scene.isActiveInHierarchy(ce)) return;
                    aim = math::normalize(scene.worldMatrix(ce).transformVector({0.0f, 0.0f, -1.0f}));
                    aimFound = true;
                });
                t.aimDirection = aim + math::Vec3{0.0f, 0.35f, 0.0f};  // aim a bit above the screen center
            }
        }
        latchTraversalInput3D(t.state, t.inputJump, t.inputDash, t.inputGrapple);
    });
    reg.view<Combat3DComponent>().each([&](ecs::Entity e, Combat3DComponent& c) {
        if (!c.autoInput || c.action.empty() || !scene.isActiveInHierarchy(e)) return;
        const InputActions& a = engine.actions();
        if (a.has(c.action) && a.pressed(c.action)) c.state.pressLatched = true;
    });
}

void stepTraversalCharacters3D(Physics3DWorld& world, Scene& scene, float dt) {
    auto& reg = scene.registry();
    math::Vec3 camF, camR;
    bool haveAxes = false;
    reg.view<Traversal3DComponent, CharacterController3DComponent>().each([&](ecs::Entity e, Traversal3DComponent& t, CharacterController3DComponent& cc) {
        if (!scene.isActiveInHierarchy(e) || !world.hasCharacter(e)) return;
        latchTraversalInput3D(t.state, t.inputJump, t.inputDash, t.inputGrapple);
        TraversalQueries3D q;
        const auto accept = [&scene, e](ecs::Entity hit) {
            if (hit == e || !scene.valid(hit)) return false;
            if (scene.registry().tryGet<CharacterController3DComponent>(hit)) return false;
            const auto* rb = scene.registry().tryGet<RigidBodyComponent>(hit);
            return !rb || rb->type != BodyType3D::Dynamic;
        };
        const u32 mask = t.environmentMask;
        q.raycast = [&world, accept, mask](math::Vec3 o, math::Vec3 d, float maxDistance) -> std::optional<TraversalHit3D> {
            const auto hit = world.raycast(o, d, maxDistance, mask, accept);
            if (!hit) return std::nullopt;
            return TraversalHit3D{hit->point, hit->normal, hit->distance, hit->entity};
        };
        q.water = [&reg, &scene](math::Vec3 p, float& surfaceY, math::Vec3& flow) {
            bool inside = false;
            reg.view<WaterVolume3DComponent>().each([&](ecs::Entity we, WaterVolume3DComponent& wv) {
                if (inside || !wv.enabled || !scene.isActiveInHierarchy(we)) return;
                const math::Mat4 m = scene.worldMatrix(we);
                const math::Vec3 local = math::inverse(m).transformPoint(p);
                const math::Vec3 half = wv.size * 0.5f;
                if (std::fabs(local.x) > half.x || std::fabs(local.z) > half.z || local.y > half.y || local.y < -half.y) return;
                surfaceY = m.transformPoint({local.x, half.y, local.z}).y;
                flow = wv.flow;
                inside = true;
            });
            return inside;
        };
        TraversalBody3D body;
        math::Vec3 pos, scale;
        math::Quat rot;
        math::decompose(scene.worldMatrix(e), pos, rot, scale);
        body.position = pos;
        body.velocity = world.velocity(e).value_or(math::Vec3{});
        body.grounded = world.isGrounded(e);
        body.radius = cc.radius;
        body.height = cc.height;
        body.gravity = world.gravity() * cc.gravityScale;
        TraversalInput3D in;
        math::Vec2 mv = t.inputMove;
        if (math::length(mv) > 1.0f) mv = math::normalize(mv);
        if (t.cameraRelative) {
            if (!haveAxes) {
                cameraAxes(scene, camF, camR);
                haveAxes = true;
            }
            in.move = camR * mv.x + camF * mv.y;
        } else {
            in.move = {mv.x, 0.0f, -mv.y};
        }
        in.run = t.inputRun;
        in.jump = t.inputJump;
        in.grapple = t.inputGrapple;
        in.descend = t.inputDescend;
        in.aim = t.aimDirection;
        const TraversalOutput3D out = stepTraversal3D(t, t.state, in, body, q, dt);
        if (out.turn) rot = math::Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, out.yaw);
        if (out.teleport || out.turn) scene.setWorldMatrix(e, math::Mat4::trs(out.teleport.value_or(pos), rot, scale));
        world.setVelocity(e, out.velocity);
        world.setCharacterGravityScale(e, out.gravityScale);
        t.mode = static_cast<i32>(t.state.mode);
        t.invulnerable = t.state.invulnerable;
        t.grappleAnchor = t.state.mode == TraversalMode3D::Grappling ? t.state.grappleAnchor : math::Vec3{0.0f};
    });
}

void Physics3DPlugin::onFixedUpdate(Engine& engine, const FrameTime& time) {
    // The world creates the characters on its first step; the motor drives them from then on.
    const float dt = static_cast<float>(time.fixedDeltaSeconds);
    std::vector<Destruction3DEvent> broke;
    m_destruction.beforeStep(engine.scene(), *m_world, dt, broke);
    stepTraversalCharacters3D(*m_world, engine.scene(), dt);
    {
        auto* anim = engine.service<AnimationPlugin>();
        m_combat.step(engine.scene(), *m_world, anim ? &anim->animation() : nullptr, dt);
        for (const Damage3DEvent& e : m_combat.takeEvents()) engine.events().publish(e);
        if (const float stop = m_combat.takeHitstop(); stop > 0.0f) {
            constexpr f64 kHitstopScale = 0.05;
            if (m_hitstopLeft <= 0.0f) m_savedTimeScale = time.timeScale;
            m_hitstopLeft = std::max(m_hitstopLeft, stop);
            engine.setTimeScale(kHitstopScale);
        }
    }
    stepRagdolls3D(engine.scene(), *m_world, dt);
    m_world->step(engine.scene(), dt);
    m_destruction.afterStep(engine.scene(), *m_world, m_world->events(), broke);
    for (const Destruction3DEvent& e : broke) engine.events().publish(e);
    for (const Collision3DEvent& e : m_world->events()) engine.events().publish(e);
    for (const JointBreak3DEvent& e : m_world->jointBreaks()) engine.events().publish(e);
}

} // namespace agr
