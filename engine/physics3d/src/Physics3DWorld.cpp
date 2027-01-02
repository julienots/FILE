#include "agr/physics3d/Physics3DWorld.hpp"
#include "agr/scene/DynamicMesh.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

// Jolt must be included first.
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/FixedSizeFreeList.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemWithBarrier.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Constraints/PulleyConstraint.h>
#include <Jolt/Physics/SoftBody/SoftBodyCreationSettings.h>
#include <Jolt/Physics/SoftBody/SoftBodyMotionProperties.h>
#include <Jolt/Physics/SoftBody/SoftBodySharedSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/MotorcycleController.h>
#include <Jolt/Physics/Vehicle/TrackedVehicleController.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/RegisterTypes.h>

#include "agr/core/JobSystem.hpp"
#include "agr/core/Log.hpp"
#include "agr/core/Time.hpp"
#include "agr/scene/Reflection.hpp"
#include "agr/scene/Terrain.hpp"

namespace agr {

using math::Mat4;
using math::Quat;
using math::Vec3;

namespace {

// ------------------------------------------------------------ Jolt process setup
std::mutex g_joltMutex;
int g_joltUsers = 0;

void joltTrace(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, args);
    va_end(args);
    AGR_LOG_INFO("Physics3D", "{}", buf);
}

void acquireJolt() {
    std::lock_guard lock(g_joltMutex);
    if (g_joltUsers++ == 0) {
        JPH::RegisterDefaultAllocator();
        JPH::Trace = joltTrace;
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    }
}

void releaseJolt() {
    std::lock_guard lock(g_joltMutex);
    if (--g_joltUsers == 0) {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
}

// ------------------------------------------------------------ layers
namespace Layers {
constexpr JPH::ObjectLayer kStatic = 0;
constexpr JPH::ObjectLayer kMoving = 1;
} // namespace Layers

class BroadPhaseLayers final : public JPH::BroadPhaseLayerInterface {
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override { return JPH::BroadPhaseLayer(static_cast<JPH::uint8>(layer)); }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return static_cast<JPH::BroadPhaseLayer::Type>(layer) == 0 ? "static" : "moving";
    }
#endif
};

class ObjectVsBroadPhase final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer bp) const override {
        return layer == Layers::kMoving || static_cast<JPH::BroadPhaseLayer::Type>(bp) == Layers::kMoving;
    }
};

class ObjectPairs final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override { return a == Layers::kMoving || b == Layers::kMoving; }
};

JPH::Vec3 toJ(Vec3 v) { return {v.x, v.y, v.z}; }
Vec3 fromJ(JPH::Vec3 v) { return {v.GetX(), v.GetY(), v.GetZ()}; }
JPH::Quat toJ(Quat q) { return {q.x, q.y, q.z, q.w}; }
Quat fromJ(JPH::Quat q) { return {q.GetX(), q.GetY(), q.GetZ(), q.GetW()}; }

u64 mix(u64 h, u64 v) { return h ^ (v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2)); }
u64 mixf(u64 h, float f) { return mix(h, std::bit_cast<u32>(f)); }
/// Hash of a derived value (relative pose): rounded so float noise from a moving body does not
/// look like a shape change (which would rebuild the body every frame).
u64 mixq(u64 h, float f) { return mix(h, static_cast<u64>(static_cast<i64>(std::llround(static_cast<double>(f) * 1e4)))); }

struct Pose {
    Vec3 position;
    Quat rotation;
    Vec3 scale{1.0f};
};

Pose poseOf(const Mat4& m) {
    Pose p;
    math::decompose(m, p.position, p.rotation, p.scale);
    return p;
}

u64 pairKey(u32 a, u32 b) { return (static_cast<u64>(std::min(a, b)) << 32) | std::max(a, b); }

/// Collision layer and mask of each body (by Jolt body index); bodies not listed: layer 0, all.
struct LayerTable {
    struct Entry {
        u32 bit = 1u;
        u32 mask = 0xFFFFFFFFu;
    };
    std::unordered_map<u32, Entry> byIndex;
    std::unordered_set<u64> ignoredPairs;  // bodies joined without collideConnected
    Entry of(u32 index) const {
        auto it = byIndex.find(index);
        return it == byIndex.end() ? Entry{} : it->second;
    }
    bool collide(u32 a, u32 b) const {
        const Entry ea = of(a), eb = of(b);
        return (ea.mask & eb.bit) && (eb.mask & ea.bit) && !ignoredPairs.contains(pairKey(a, b));
    }
};

/// Body filter of queries and characters: layer mask, optionally one ignored body.
class MaskBodyFilter final : public JPH::BodyFilter {
public:
    MaskBodyFilter(const LayerTable& t, u32 mask, JPH::BodyID ignore = {}) : m_table(t), m_mask(mask), m_ignore(ignore) {}
    bool ShouldCollide(const JPH::BodyID& id) const override { return id != m_ignore && (m_mask & m_table.of(id.GetIndex()).bit) != 0; }
    bool ShouldCollideLocked(const JPH::Body& body) const override { return ShouldCollide(body.GetID()); }

private:
    const LayerTable& m_table;
    u32 m_mask;
    JPH::BodyID m_ignore;
};

/// Jolt job system running on AGR's JobSystem: physics jobs share the engine's
/// worker threads instead of spawning a second pool (no oversubscription, and
/// the calling thread helps through Jolt's barrier while it waits).
class AgrJoltJobSystem final : public JPH::JobSystemWithBarrier {
public:
    explicit AgrJoltJobSystem(agr::JobSystem& jobs) : JobSystemWithBarrier(JPH::cMaxPhysicsBarriers), m_jobs(jobs) {
        m_pool.Init(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsJobs);
    }
    // A barrier may have finished the actual simulation on the calling thread.
    // The AGR queue still owns job references until each wrapper has released its
    // slot. Drain just this world's wrappers before freeing their Jolt allocator.
    void drain() { m_jobs.wait(m_queued); }
    int GetMaxConcurrency() const override { return static_cast<int>(m_jobs.workerCount()) + 1; }
    JobHandle CreateJob(const char* name, JPH::ColorArg color, const JobFunction& fn, JPH::uint32 numDependencies) override {
        JPH::uint32 index;
        for (;;) {
            index = m_pool.ConstructObject(name, color, this, fn, numDependencies);
            if (index != Pool::cInvalidObjectIndex) break;
            std::this_thread::yield();  // every job slot in flight: let them finish
        }
        Job* job = &m_pool.Get(index);
        JobHandle handle(job);  // keeps the job alive: it may complete right after QueueJob
        if (numDependencies == 0) QueueJob(job);
        return handle;
    }

protected:
    void QueueJob(Job* job) override {
        job->AddRef();
        m_jobs.submit([job] {
            job->Execute();  // no-op when a barrier wait already ran it
            job->Release();
        }, &m_queued);
    }
    void QueueJobs(Job** jobs, JPH::uint count) override {
        for (JPH::uint i = 0; i < count; ++i) QueueJob(jobs[i]);
    }
    void FreeJob(Job* job) override { m_pool.DestructObject(job); }

private:
    using Pool = JPH::FixedSizeFreeList<Job>;
    agr::JobSystem& m_jobs;
    agr::JobCounter m_queued;
    Pool m_pool;
};

/// Records contacts from Jolt's callbacks (collision steps may run on job threads).
class Listener final : public JPH::ContactListener {
public:
    explicit Listener(const LayerTable& t) : table(t) {}
    JPH::ValidateResult OnContactValidate(const JPH::Body& b1, const JPH::Body& b2, JPH::RVec3Arg, const JPH::CollideShapeResult&) override {
        return table.collide(b1.GetID().GetIndex(), b2.GetID().GetIndex()) ? JPH::ValidateResult::AcceptAllContactsForThisBodyPair
                                                                         : JPH::ValidateResult::RejectAllContactsForThisBodyPair;
    }
    struct Pair {
        JPH::BodyID a, b;
        bool begin;
        bool sensor;
    };
    void OnContactAdded(const JPH::Body& b1, const JPH::Body& b2, const JPH::ContactManifold&, JPH::ContactSettings&) override {
        std::lock_guard lock(mutex);
        pairs.push_back({b1.GetID(), b2.GetID(), true, b1.IsSensor() || b2.IsSensor()});
    }
    void OnContactRemoved(const JPH::SubShapeIDPair& pair) override {
        std::lock_guard lock(mutex);
        pairs.push_back({pair.GetBody1ID(), pair.GetBody2ID(), false, false});
    }
    std::mutex mutex;
    std::vector<Pair> pairs;
    const LayerTable& table;
};

} // namespace

struct Physics3DWorld::Impl {
    struct TerrainBody {
        JPH::BodyID id;
        u64 hash = 0;
    };
    std::unordered_map<u64, TerrainBody> terrainBodies;
    CollisionMeshSource meshSource;
    using MeshKey = std::weak_ptr<const CollisionMesh>;
    std::map<MeshKey, std::vector<std::vector<Vec3>>, std::owner_less<>> decompositions;
    const auto& hullsOf(const std::shared_ptr<const CollisionMesh>& mesh) {
        if (auto it = decompositions.find(mesh); it != decompositions.end()) return it->second;
        std::erase_if(decompositions, [](const auto& entry) { return entry.first.expired(); });
        return decompositions.emplace(mesh, decomposeConvex(*mesh)).first->second;
    }
    std::unordered_set<std::string> meshWarnings;  // reported once per model / mesh

    /// Model and mesh of a Mesh / Convex collider: its own fields, else the MeshRenderer of the
    /// entity (read through reflection: physics does not depend on the renderer).
    std::pair<std::string, i32> meshOf(Scene& s, ecs::Entity e, const ColliderComponent& c) {
        std::string model = c.model;
        i32 index = c.meshIndex;
        if (model.empty() || index < 0) {
            if (const ComponentInfo* info = ComponentRegistry::instance().find("MeshRenderer"))
                if (ecs::PoolBase* pool = s.registry().findPool(info->id))
                    if (void* mr = pool->getRaw(e)) {
                        if (const FieldInfo* f = info->field("model"); f && model.empty()) model = f->ref<std::string>(mr);
                        if (const FieldInfo* f = info->field("meshIndex"); f && index < 0) index = f->ref<i32>(mr);
                    }
        }
        return {model, std::max(index, 0)};
    }
    struct DynamicCollision {
        std::shared_ptr<const CollisionMesh> mesh;
        u32 version = 0;
        u64 generation = 0;
    };
    std::unordered_map<u64, DynamicCollision> dynamicMeshes;  // by entity: DynamicMesh colliders
    std::shared_ptr<const CollisionMesh> loadMesh(const std::string& model, i32 index, const std::string& owner) {
        std::shared_ptr<const CollisionMesh> mesh = meshSource && !model.empty() ? meshSource(model, index) : nullptr;
        if ((!mesh || mesh->indices.size() < 3) && meshWarnings.insert(model + "#" + std::to_string(index)).second)
            AGR_LOG_WARN("Physics3D", "'{}': no collision mesh {} #{} ({}): collider skipped", owner, model.empty() ? "(none)" : model, index,
                         meshSource ? "missing file or mesh" : "no mesh source");
        return mesh && mesh->indices.size() >= 3 ? mesh : nullptr;
    }
    struct Body {
        JPH::BodyID id;
        ecs::Entity entity;
        u64 hash = 0;
        BodyType3D type = BodyType3D::Static;
        bool sensor = false;
        Vec3 lastPosition;
        Quat lastRotation;
    };

    struct Joint {
        JPH::Ref<JPH::TwoBodyConstraint> c;
        ecs::Entity entity;
        JointType3D type = JointType3D::Hinge;
        u64 hash = 0, paramHash = 0;
        bool resolved = false, warned = false;
        Vec3 worldB;
        float length = 0.0f;
        JPH::BodyID a, b;  // this body, connected body (invalid = world)
        Vec3 localA, localB;
    };
    struct Vehicle {
        JPH::Ref<JPH::VehicleConstraint> c;
        JPH::Ref<JPH::VehicleCollisionTester> tester;
        ecs::Entity entity;
        JPH::BodyID body;
        u64 hash = 0;
        bool warned = false;
        VehicleKind3D kind = VehicleKind3D::Car;
        std::vector<std::string> wheelNames;  // child entity following each wheel
    };
    std::unordered_map<u64, Vehicle> vehicles;
    struct Character {
        JPH::Ref<JPH::CharacterVirtual> ch;
        ecs::Entity entity;
        u64 hash = 0;
        Vec3 velocity{0.0f};
        Vec3 lastPosition;
        float gravityScale = 1.0f, stepHeight = 0.3f;
        u32 mask = 0xFFFFFFFFu;
        std::unordered_set<u32> contacts;
    };

    LayerTable layers;
    BroadPhaseLayers bpLayers;
    ObjectVsBroadPhase objectVsBp;
    ObjectPairs objectPairs;
    std::unordered_map<u64, Joint> joints;
    std::unordered_map<u64, Character> characters;
    std::vector<JointBreak3DEvent> breaks;
    std::unique_ptr<JPH::TempAllocatorImpl> temp;
    std::unique_ptr<JPH::JobSystem> jobs;
    AgrJoltJobSystem* sharedJobs = nullptr;  // non-owning, points into jobs in parallel mode
    std::unique_ptr<JPH::PhysicsSystem> system;
    Listener listener{layers};
    u64 sceneGeneration = 0;
    std::unordered_map<u64, Body> bodies;           // entity -> body
    std::unordered_map<u32, ecs::Entity> byBodyId;  // Jolt body index -> entity
    std::unordered_map<u64, u32> activePairs;       // body pair -> sub-shape contact count
    std::unordered_map<u64, bool> pairIsSensor;
    std::vector<Collision3DEvent> events;
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    Physics3DStats stats;

    void setJobSystem(JobSystem* js) {
        if (sharedJobs) sharedJobs->drain();
        if (js && js->workerCount() > 0) {
            auto pool = std::make_unique<AgrJoltJobSystem>(*js);
            sharedJobs = pool.get();
            jobs = std::move(pool);
        } else {
            jobs = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
            sharedJobs = nullptr;
        }
    }

    Impl() {
        acquireJolt();
        temp = std::make_unique<JPH::TempAllocatorImpl>(8 * 1024 * 1024);
        jobs = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
        createSystem();
    }
    ~Impl() {
        if (sharedJobs) sharedJobs->drain();
        destroyAll();
        system.reset();
        jobs.reset();
        temp.reset();
        releaseJolt();
    }

    void createSystem() {
        system = std::make_unique<JPH::PhysicsSystem>();
        system->Init(65536, 0, 65536, 16384, bpLayers, objectVsBp, objectPairs);
        system->SetGravity(toJ(gravity));
        system->SetContactListener(&listener);
    }

    void removeJoint(Joint& j) {
        if (j.c) system->RemoveConstraint(j.c);
        if (j.c) layers.ignoredPairs.erase(pairKey(j.a.GetIndex(), j.b.IsInvalid() ? 0xFFFFFFFFu : j.b.GetIndex()));
        j.c = nullptr;
        j.hash = 0;
    }

    void destroyCharacter(Character& c) {
        if (!c.ch) return;
        const JPH::BodyID inner = c.ch->GetInnerBodyID();
        if (!inner.IsInvalid()) {
            byBodyId.erase(inner.GetIndex());
            layers.byIndex.erase(inner.GetIndex());
        }
        c.ch = nullptr;  // removes the inner body
    }

    void removeVehicle(Vehicle& v) {
        if (v.c) {
            system->RemoveStepListener(v.c);
            system->RemoveConstraint(v.c);
        }
        v.c = nullptr;
        v.tester = nullptr;
        v.hash = 0;
    }

    /// Vehicle constraints for Vehicle3D components (rebuilt when their settings or body change).
    // ------------------------------------------------------------ soft bodies
    struct SoftRec {
        ecs::Entity entity;
        JPH::BodyID id;
        u64 hash = 0;
        std::vector<u32> pinned;
        std::vector<Vec3> rest;  // entity-space rest positions (pins follow the entity)
    };
    std::unordered_map<u64, SoftRec> softs;

    static void buildSoftMesh(const SoftBody3DComponent& c, Vec3 scale, std::vector<Vec3>& pos, std::vector<math::Vec2>& uv, std::vector<u32>& idx,
                              std::vector<u32>& pinned) {
        const u32 n = std::clamp<u32>(c.resolution, 2, 64);
        auto weld = [&](Vec3 p, math::Vec2 t) -> u32 {  // shared vertices along box edges
            for (u32 i = 0; i < pos.size(); ++i)
                if (math::length(pos[i] - p) < 1e-5f) return i;
            pos.push_back(p);
            uv.push_back(t);
            return static_cast<u32>(pos.size() - 1);
        };
        if (c.shape == SoftBodyShape3D::Cloth) {
            for (u32 z = 0; z < n; ++z)
                for (u32 x = 0; x < n; ++x) {
                    const float u = static_cast<float>(x) / (n - 1), v = static_cast<float>(z) / (n - 1);
                    pos.push_back(Vec3{(u - 0.5f) * c.size.x, 0.0f, (v - 0.5f) * c.size.z} * scale);
                    uv.push_back({u, v});
                    if ((c.pin == SoftBodyPin3D::Edge && z == 0) || (c.pin == SoftBodyPin3D::Corners && z == 0 && (x == 0 || x == n - 1)))
                        pinned.push_back(z * n + x);
                }
            for (u32 z = 0; z + 1 < n; ++z)
                for (u32 x = 0; x + 1 < n; ++x) {
                    const u32 i = z * n + x;
                    idx.insert(idx.end(), {i, i + n, i + 1, i + 1, i + n, i + n + 1});
                }
        } else if (c.shape == SoftBodyShape3D::Box) {
            const Vec3 h = c.size * 0.5f;
            const Vec3 axes[6][3] = {{{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},
                                     {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},  {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}}};
            for (const auto& a : axes) {  // normal, u axis, v axis
                std::vector<u32> grid(n * n);
                for (u32 j = 0; j < n; ++j)
                    for (u32 i = 0; i < n; ++i) {
                        const float u = static_cast<float>(i) / (n - 1) * 2.0f - 1.0f, v = static_cast<float>(j) / (n - 1) * 2.0f - 1.0f;
                        const Vec3 p = (a[0] + a[1] * u + a[2] * v) * h * scale;
                        grid[j * n + i] = weld(p, {(u + 1) * 0.5f, (v + 1) * 0.5f});
                    }
                for (u32 j = 0; j + 1 < n; ++j)
                    for (u32 i = 0; i + 1 < n; ++i) {
                        const u32 q0 = grid[j * n + i], q1 = grid[j * n + i + 1], q2 = grid[(j + 1) * n + i], q3 = grid[(j + 1) * n + i + 1];
                        idx.insert(idx.end(), {q0, q1, q3, q0, q3, q2});
                    }
            }
        } else {  // sphere
            const u32 rings = std::max<u32>(n, 3), segs = rings * 2;
            const float r = c.size.x * 0.5f;
            pos.push_back(Vec3{0, r, 0} * scale);
            uv.push_back({0.5f, 0.0f});
            for (u32 j = 1; j < rings; ++j)
                for (u32 i = 0; i < segs; ++i) {
                    const float th = 3.14159265f * j / rings, ph = 6.2831853f * i / segs;
                    pos.push_back(Vec3{r * std::sin(th) * std::cos(ph), r * std::cos(th), r * std::sin(th) * std::sin(ph)} * scale);
                    uv.push_back({static_cast<float>(i) / segs, static_cast<float>(j) / rings});
                }
            pos.push_back(Vec3{0, -r, 0} * scale);
            uv.push_back({0.5f, 1.0f});
            const u32 bottom = static_cast<u32>(pos.size() - 1);
            auto ring = [&](u32 j, u32 i) { return 1 + (j - 1) * segs + (i % segs); };
            for (u32 i = 0; i < segs; ++i) idx.insert(idx.end(), {0, ring(1, i + 1), ring(1, i)});
            for (u32 j = 1; j + 1 < rings; ++j)
                for (u32 i = 0; i < segs; ++i) idx.insert(idx.end(), {ring(j, i), ring(j, i + 1), ring(j + 1, i + 1), ring(j, i), ring(j + 1, i + 1), ring(j + 1, i)});
            for (u32 i = 0; i < segs; ++i) idx.insert(idx.end(), {bottom, ring(rings - 1, i), ring(rings - 1, i + 1)});
        }
    }

    void removeSoft(SoftRec& r) {
        if (r.id.IsInvalid()) return;
        JPH::BodyInterface& bi = system->GetBodyInterface();
        bi.RemoveBody(r.id);
        bi.DestroyBody(r.id);
        r.id = {};
    }

    void syncSoftBodies(Scene& s) {
        auto& reg = s.registry();
        std::unordered_set<u64> seen;
        JPH::BodyInterface& bi = system->GetBodyInterface();
        reg.view<SoftBody3DComponent>().each([&](ecs::Entity e, SoftBody3DComponent& c) {
            if (!c.enabled || !s.isActiveInHierarchy(e)) return;
            seen.insert(e.packed());
            const Mat4 world = s.worldMatrix(e);
            const Pose pose = poseOf(world);
            u64 h = mix(static_cast<u64>(c.shape) + 1, static_cast<u64>(c.pin) + 7 * c.resolution + 131 * c.iterations);
            for (float f : {c.size.x, c.size.y, c.size.z, c.mass, c.stiffness, c.bendStiffness, c.pressure, c.damping, c.gravityScale, pose.scale.x,
                            pose.scale.y, pose.scale.z})
                h = mixf(h, f);
            SoftRec& rec = softs[e.packed()];
            rec.entity = e;
            if (!rec.id.IsInvalid() && rec.hash == h) return;
            removeSoft(rec);
            rec.hash = h;
            std::vector<Vec3> pos;
            std::vector<math::Vec2> uv;
            std::vector<u32> idx, pinned;
            buildSoftMesh(c, pose.scale, pos, uv, idx, pinned);
            JPH::Ref<JPH::SoftBodySharedSettings> ss = new JPH::SoftBodySharedSettings;
            const float invMass = static_cast<float>(pos.size()) / std::max(c.mass, 1e-4f);
            std::vector<bool> isPinned(pos.size(), false);
            for (u32 p : pinned) isPinned[p] = true;
            for (usize i = 0; i < pos.size(); ++i)
                ss->mVertices.emplace_back(JPH::Float3(pos[i].x, pos[i].y, pos[i].z), JPH::Float3(0, 0, 0), isPinned[i] ? 0.0f : invMass);
            for (usize t = 0; t + 2 < idx.size(); t += 3) {
                const JPH::SoftBodySharedSettings::Face f(idx[t], idx[t + 1], idx[t + 2]);
                if (!f.IsDegenerate()) ss->AddFace(f);
            }
            const float k = std::clamp(1.0f - c.stiffness, 0.0f, 1.0f), kb = std::clamp(1.0f - c.bendStiffness, 0.0f, 1.0f);
            const JPH::SoftBodySharedSettings::VertexAttributes va(k * k * 0.01f, k * k * 0.01f, kb * kb * 1.0f);
            ss->CreateConstraints(&va, 1, JPH::SoftBodySharedSettings::EBendType::Distance);
            ss->Optimize();
            JPH::SoftBodyCreationSettings cs(ss, JPH::RVec3(pose.position.x, pose.position.y, pose.position.z), toJ(math::normalize(pose.rotation)), Layers::kMoving);
            cs.mNumIterations = std::clamp<u32>(c.iterations, 1, 30);
            cs.mLinearDamping = std::max(c.damping, 0.0f);
            cs.mPressure = c.shape == SoftBodyShape3D::Cloth ? 0.0f : std::max(c.pressure, 0.0f);
            cs.mGravityFactor = c.gravityScale;
            cs.mUserData = e.packed();
            rec.id = bi.CreateAndAddSoftBody(cs, JPH::EActivation::Activate);
            if (rec.id.IsInvalid()) {
                AGR_LOG_ERROR("Physics3D", "'{}': soft body not created", s.nameOf(e));
                return;
            }
            rec.pinned = pinned;
            rec.rest = pos;  // scaled, entity rotation not applied (body space)
            auto& mesh = reg.has<DynamicMeshComponent>(e) ? reg.get<DynamicMeshComponent>(e) : reg.emplace<DynamicMeshComponent>(e);
            mesh.indices = idx;
            mesh.uvs = uv;
            mesh.positions.assign(pos.size(), Vec3{0.0f});
            for (usize i = 0; i < pos.size(); ++i) mesh.positions[i] = pose.position + pose.rotation * pos[i];
            mesh.worldSpace = true;
            mesh.doubleSided = c.shape == SoftBodyShape3D::Cloth;
            ++mesh.version;
        });
        for (auto it = softs.begin(); it != softs.end();) {
            if (seen.count(it->first)) {
                ++it;
                continue;
            }
            removeSoft(it->second);
            if (s.valid(it->second.entity) && s.registry().has<DynamicMeshComponent>(it->second.entity)) s.registry().remove<DynamicMeshComponent>(it->second.entity);
            it = softs.erase(it);
        }
        // Pinned vertices follow the entity (a pole carrying a flag).
        for (auto& [key, rec] : softs) {
            if (rec.id.IsInvalid() || rec.pinned.empty()) continue;
            const Pose pose = poseOf(s.worldMatrix(rec.entity));
            JPH::BodyLockWrite lock(system->GetBodyLockInterface(), rec.id);
            if (!lock.Succeeded()) continue;
            JPH::Body& b = lock.GetBody();
            auto* mp = static_cast<JPH::SoftBodyMotionProperties*>(b.GetMotionProperties());
            const JPH::RMat44 inv = b.GetCenterOfMassTransform().InversedRotationTranslation();
            auto& verts = mp->GetVertices();
            for (u32 p : rec.pinned) {
                if (p >= verts.size()) continue;
                const Vec3 w = pose.position + pose.rotation * rec.rest[p];
                verts[p].mPosition = JPH::Vec3(inv * JPH::RVec3(w.x, w.y, w.z));
                verts[p].mVelocity = JPH::Vec3::sZero();
            }
        }
    }

    void readSoftBodies(Scene& s) {
        for (auto& [key, rec] : softs) {
            if (rec.id.IsInvalid() || !s.valid(rec.entity) || !s.registry().has<DynamicMeshComponent>(rec.entity)) continue;
            JPH::BodyLockRead lock(system->GetBodyLockInterface(), rec.id);
            if (!lock.Succeeded()) continue;
            const JPH::Body& b = lock.GetBody();
            const auto* mp = static_cast<const JPH::SoftBodyMotionProperties*>(b.GetMotionProperties());
            const JPH::RMat44 com = b.GetCenterOfMassTransform();
            auto& mesh = s.registry().get<DynamicMeshComponent>(rec.entity);
            const auto& verts = mp->GetVertices();
            mesh.positions.resize(verts.size());
            for (usize i = 0; i < verts.size(); ++i) {
                const JPH::RVec3 w = com * verts[i].mPosition;
                mesh.positions[i] = {static_cast<float>(w.GetX()), static_cast<float>(w.GetY()), static_cast<float>(w.GetZ())};
            }
            ++mesh.version;
        }
    }

    void syncVehicles(Scene& s) {
        auto& reg = s.registry();
        std::unordered_set<u64> seen;
        reg.view<Vehicle3DComponent>().each([&](ecs::Entity e, Vehicle3DComponent& v) {
            if (!s.isActiveInHierarchy(e)) return;
            Vehicle& rec = vehicles[e.packed()];
            rec.entity = e;
            const Body* body = find(e);
            if (!body || body->type != BodyType3D::Dynamic) {
                if (!rec.warned) AGR_LOG_WARN("Physics3D", "'{}': Vehicle3D needs a dynamic RigidBody and a Collider on the same entity", s.nameOf(e));
                rec.warned = true;
                removeVehicle(rec);
                return;
            }
            seen.insert(e.packed());
            u64 h = mix(body->id.GetIndexAndSequenceNumber(), static_cast<u64>(v.frontDrive) | (static_cast<u64>(v.rearDrive) << 1) |
                                                                (static_cast<u64>(v.kind) << 2) | (static_cast<u64>(std::clamp(v.axles, 0, 15)) << 4));
            for (float f : {v.wheelBase, v.trackWidth, v.wheelHeight, v.wheelRadius, v.wheelWidth, v.suspensionMin, v.suspensionMax, v.suspensionFrequency,
                            v.suspensionDamping, v.maxSteerAngle, v.engineTorque, v.maxRpm, v.brakeTorque, v.handBrakeTorque, v.tireFriction})
                h = mixf(h, f);
            if (rec.c && rec.hash == h) return;
            removeVehicle(rec);
            JPH::VehicleConstraintSettings vs;
            vs.mUp = JPH::Vec3::sAxisY();
            vs.mForward = -JPH::Vec3::sAxisZ();
            vs.mMaxPitchRollAngle = JPH::DegreesToRadians(60.0f);  // also keeps a motorcycle from falling over (its lean stays inside)
            const float hx = v.trackWidth * 0.5f, hz = v.wheelBase * 0.5f;
            rec.kind = v.kind;
            rec.wheelNames.clear();
            const float k = std::max(v.tireFriction, 0.0f);
            auto suspension = [&](JPH::WheelSettings& ws, JPH::Vec3 position) {
                ws.mPosition = position;
                ws.mSuspensionDirection = -JPH::Vec3::sAxisY();
                ws.mSteeringAxis = JPH::Vec3::sAxisY();
                ws.mWheelUp = JPH::Vec3::sAxisY();
                ws.mWheelForward = -JPH::Vec3::sAxisZ();
                ws.mSuspensionMinLength = std::max(v.suspensionMin, 0.0f);
                ws.mSuspensionMaxLength = std::max(v.suspensionMax, ws.mSuspensionMinLength + 0.01f);
                ws.mSuspensionSpring = JPH::SpringSettings(JPH::ESpringMode::FrequencyAndDamping, std::max(v.suspensionFrequency, 0.1f), std::max(v.suspensionDamping, 0.0f));
                ws.mRadius = std::max(v.wheelRadius, 0.05f);
                ws.mWidth = std::max(v.wheelWidth, 0.02f);
            };
            auto wheeled = [&](JPH::Vec3 position, bool steers, bool handBrake) {
                auto* ws = new JPH::WheelSettingsWV();
                suspension(*ws, position);
                ws->mMaxSteerAngle = steers ? std::clamp(v.maxSteerAngle, 0.0f, 1.4f) : 0.0f;
                ws->mMaxBrakeTorque = std::max(v.brakeTorque, 0.0f);
                ws->mMaxHandBrakeTorque = handBrake ? std::max(v.handBrakeTorque, 0.0f) : 0.0f;
                for (JPH::LinearCurve* curve : {&ws->mLongitudinalFriction, &ws->mLateralFriction})
                    for (auto& point : curve->mPoints) point.mY *= k;
                vs.mWheels.push_back(ws);
            };
            auto engine = [&](JPH::VehicleEngineSettings& motor) {
                motor.mMaxTorque = std::max(v.engineTorque, 0.0f);
                motor.mMaxRPM = std::max(v.maxRpm, 500.0f);
                motor.mMinRPM = std::min(1000.0f, motor.mMaxRPM * 0.5f);
            };
            JPH::VehicleControllerSettings* controller = nullptr;
            if (v.kind == VehicleKind3D::Motorcycle) {
                wheeled({0.0f, v.wheelHeight, -hz}, true, false);
                wheeled({0.0f, v.wheelHeight, hz}, false, true);
                rec.wheelNames = {"WheelF", "WheelR"};
                auto* mc = new JPH::MotorcycleControllerSettings();
                engine(mc->mEngine);
                JPH::VehicleDifferentialSettings d;
                d.mLeftWheel = -1, d.mRightWheel = 1, d.mDifferentialRatio = 1.93f * 40.0f / 16.0f;
                mc->mDifferentials.push_back(d);
                controller = mc;
            } else if (v.kind == VehicleKind3D::Tracked) {
                const int perSide = std::clamp(v.axles, 2, 8);
                auto* tc = new JPH::TrackedVehicleControllerSettings();
                engine(tc->mEngine);
                for (int side = 0; side < 2; ++side) {
                    JPH::VehicleTrackSettings& track = tc->mTracks[side];
                    for (int w = 0; w < perSide; ++w) {
                        auto* ws = new JPH::WheelSettingsTV();
                        const float z = -hz + 2.0f * hz * static_cast<float>(w) / static_cast<float>(perSide - 1);
                        suspension(*ws, {side == 0 ? -hx : hx, v.wheelHeight, z});
                        ws->mLongitudinalFriction *= k;
                        ws->mLateralFriction *= k;
                        track.mWheels.push_back(static_cast<JPH::uint>(vs.mWheels.size()));
                        vs.mWheels.push_back(ws);
                        rec.wheelNames.push_back(std::string(side == 0 ? "WheelL" : "WheelR") + std::to_string(w));
                    }
                    track.mDrivenWheel = track.mWheels.back();  // rear sprocket
                }
                controller = tc;
            } else {
                const int axles = std::clamp(v.axles, 2, 4);
                for (int a = 0; a < axles; ++a) {
                    const float z = -hz + 2.0f * hz * static_cast<float>(a) / static_cast<float>(axles - 1);
                    const bool frontAxle = a == 0, rearAxle = a == axles - 1;
                    wheeled({-hx, v.wheelHeight, z}, frontAxle, !frontAxle);
                    wheeled({hx, v.wheelHeight, z}, frontAxle, !frontAxle);
                    const std::string mid = std::to_string(a);
                    rec.wheelNames.push_back(frontAxle ? "WheelFL" : rearAxle ? "WheelRL" : "WheelML" + mid);
                    rec.wheelNames.push_back(frontAxle ? "WheelFR" : rearAxle ? "WheelRR" : "WheelMR" + mid);
                }
                auto* wc = new JPH::WheeledVehicleControllerSettings();
                engine(wc->mEngine);
                const bool front = v.frontDrive || !v.rearDrive, rear = v.rearDrive;
                std::vector<int> driven;
                if (front) driven.push_back(0);
                if (rear)
                    for (int a = 1; a < axles; ++a) driven.push_back(a);  // trucks: every rear axle
                for (int a : driven) {
                    JPH::VehicleDifferentialSettings d;
                    d.mLeftWheel = a * 2, d.mRightWheel = a * 2 + 1, d.mEngineTorqueRatio = 1.0f / static_cast<float>(driven.size());
                    wc->mDifferentials.push_back(d);
                }
                controller = wc;
            }
            vs.mController = controller;
            JPH::BodyLockWrite lock(system->GetBodyLockInterface(), body->id);
            if (!lock.Succeeded()) return;
            rec.c = new JPH::VehicleConstraint(lock.GetBody(), vs);
            if (v.kind == VehicleKind3D::Motorcycle)  // a cylinder cast keeps the thin wheels on edges and bumps
                rec.tester = new JPH::VehicleCollisionTesterCastCylinder(lock.GetBody().GetObjectLayer(), 1.0f);  // rounded tires
            else
                rec.tester = new JPH::VehicleCollisionTesterRay(lock.GetBody().GetObjectLayer());
            rec.c->SetVehicleCollisionTester(rec.tester);
            rec.body = body->id;
            rec.hash = h;
            rec.warned = false;
            system->AddConstraint(rec.c);
            system->AddStepListener(rec.c);
        });
        for (auto it = vehicles.begin(); it != vehicles.end();) {
            if (!seen.count(it->first)) {
                removeVehicle(it->second);
                it = vehicles.erase(it);
            } else {
                ++it;
            }
        }
    }

    /// Driver input before the step.
    void driveVehicles(Scene& s) {
        JPH::BodyInterface& bi = system->GetBodyInterface();
        for (auto& [key, v] : vehicles) {
            if (!v.c || !s.valid(v.entity)) continue;
            const auto* comp = s.registry().tryGet<Vehicle3DComponent>(v.entity);
            if (!comp) continue;
            float forward = std::clamp(comp->throttle, -1.0f, 1.0f);
            const float right = std::clamp(comp->steering, -1.0f, 1.0f), brake = std::clamp(comp->brake, 0.0f, 1.0f);
            if (v.kind == VehicleKind3D::Tracked) {
                // Tracks: steering slows the inner track (reverses it at full lock); standing still, it turns on the spot.
                float left = 1.0f, rightRatio = 1.0f;
                if (forward == 0.0f && right != 0.0f) {
                    forward = std::abs(right);
                    left = right > 0.0f ? 1.0f : -1.0f;
                    rightRatio = -left;
                } else {
                    left = std::clamp(1.0f + 2.0f * right, -1.0f, 1.0f);
                    rightRatio = std::clamp(1.0f - 2.0f * right, -1.0f, 1.0f);
                }
                if (left == 0.0f) left = 0.001f;
                if (rightRatio == 0.0f) rightRatio = 0.001f;
                static_cast<JPH::TrackedVehicleController*>(v.c->GetController())->SetDriverInput(forward, left, rightRatio, comp->handBrake ? 1.0f : brake);
            } else {
                static_cast<JPH::WheeledVehicleController*>(v.c->GetController())->SetDriverInput(forward, right, brake, comp->handBrake ? 1.0f : 0.0f);
            }
            if (forward != 0.0f || right != 0.0f || comp->brake > 0.0f || comp->handBrake) bi.ActivateBody(v.body);
        }
    }

    /// Speed, engine state and the wheel children after the step.
    void readVehicles(Scene& s) {
        JPH::BodyInterface& bi = system->GetBodyInterface();
        for (auto& [key, v] : vehicles) {
            if (!v.c || !s.valid(v.entity)) continue;
            auto* comp = s.registry().tryGet<Vehicle3DComponent>(v.entity);
            if (!comp) continue;
            const JPH::Vec3 vel = bi.GetLinearVelocity(v.body);
            const JPH::Quat rot = bi.GetRotation(v.body);
            comp->speed = vel.Dot(rot * -JPH::Vec3::sAxisZ());
            if (v.kind == VehicleKind3D::Tracked) {
                const auto* controller = static_cast<const JPH::TrackedVehicleController*>(v.c->GetController());
                comp->rpm = controller->GetEngine().GetCurrentRPM();
                comp->gear = controller->GetTransmission().GetCurrentGear();
            } else {
                const auto* controller = static_cast<const JPH::WheeledVehicleController*>(v.c->GetController());
                comp->rpm = controller->GetEngine().GetCurrentRPM();
                comp->gear = controller->GetTransmission().GetCurrentGear();
            }
            for (ecs::Entity child : s.children(v.entity)) {
                const std::string& name = s.nameOf(child);
                for (u32 w = 0; w < v.wheelNames.size(); ++w)
                    if (name == v.wheelNames[w]) {
                        const JPH::RMat44 wheelTransform = v.c->GetWheelWorldTransform(w, JPH::Vec3::sAxisX(), JPH::Vec3::sAxisY());
                        const JPH::RVec3 p = wheelTransform.GetTranslation();
                        const Quat q = fromJ(wheelTransform.GetQuaternion());
                        const Pose current = poseOf(s.worldMatrix(child));
                        s.setWorldMatrix(child, Mat4::trs(Vec3{static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ())}, q,
                                                          current.scale));
                    }
            }
        }
    }

    void destroyAll() {
        if (!system) return;
        for (auto& [key, v] : vehicles) removeVehicle(v);
        vehicles.clear();
        for (auto& [key, r] : softs) removeSoft(r);
        softs.clear();
        for (auto& [key, j] : joints) removeJoint(j);
        joints.clear();
        for (auto& [key, c] : characters) destroyCharacter(c);
        characters.clear();
        layers.byIndex.clear();
        layers.ignoredPairs.clear();
        JPH::BodyInterface& bi = system->GetBodyInterface();
        for (auto& [key, body] : bodies) {
            bi.RemoveBody(body.id);
            bi.DestroyBody(body.id);
        }
        bodies.clear();
        for (auto& [key, t] : terrainBodies) {
            bi.RemoveBody(t.id);
            bi.DestroyBody(t.id);
        }
        terrainBodies.clear();
        byBodyId.clear();
        activePairs.clear();
        pairIsSensor.clear();
        listener.pairs.clear();
    }

    void reset() {
        destroyAll();
        events.clear();
        sceneGeneration = 0;
    }

    ecs::Entity owner(Scene& s, ecs::Entity e) const {
        for (ecs::Entity cur = e; !cur.isNull(); cur = s.parent(cur))
            if (s.registry().has<RigidBodyComponent>(cur)) return cur;
        return {};
    }

    const Body* find(ecs::Entity e) const {
        auto it = bodies.find(e.packed());
        return it == bodies.end() ? nullptr : &it->second;
    }

    void destroyBody(Body& b) {
        JPH::BodyInterface& bi = system->GetBodyInterface();
        // Constraints must go before their bodies.
        for (auto& [key, j] : joints)
            if (j.c && (j.a == b.id || j.b == b.id)) removeJoint(j);
        layers.byIndex.erase(b.id.GetIndex());
        byBodyId.erase(b.id.GetIndex());
        bi.RemoveBody(b.id);
        bi.DestroyBody(b.id);
    }

    void sync(Scene& s) {
        if (s.generation() != sceneGeneration) {
            if (sceneGeneration) reset();
            sceneGeneration = s.generation();
        }
        auto& reg = s.registry();
        JPH::BodyInterface& bi = system->GetBodyInterface();
        stats.rebuilt = 0;
        std::unordered_map<u64, ecs::Entity> owners;
        std::unordered_map<u64, std::vector<ecs::Entity>> owned;
        reg.view<ColliderComponent>().each([&](ecs::Entity e, ColliderComponent&) {
            if (!s.isActiveInHierarchy(e)) return;
            ecs::Entity o = owner(s, e);
            if (o.isNull()) o = e;
            owners[o.packed()] = o;
            owned[o.packed()].push_back(e);
        });
        reg.view<RigidBodyComponent>().each([&](ecs::Entity e, RigidBodyComponent&) {
            if (s.isActiveInHierarchy(e)) owners[e.packed()] = e;
        });
        for (auto it = bodies.begin(); it != bodies.end();) {
            if (!owners.contains(it->first) || !s.valid(it->second.entity)) {
                destroyBody(it->second);
                it = bodies.erase(it);
            } else {
                ++it;
            }
        }
        for (auto& [key, o] : owners) {
            std::vector<ecs::Entity>& cols = owned[key];
            std::sort(cols.begin(), cols.end(), [](ecs::Entity a, ecs::Entity b) { return a.index < b.index; });
            const Pose op = poseOf(s.worldMatrix(o));
            const RigidBodyComponent* rb = reg.tryGet<RigidBodyComponent>(o);
            u64 h = rb ? mix(static_cast<u64>(rb->type) + 1, rb->freezeRotation | (rb->bullet << 1)) : 0;
            if (rb)
                for (float f : {rb->mass, rb->linearDamping, rb->angularDamping, rb->gravityScale, rb->centerOfMassOffset.x, rb->centerOfMassOffset.y,
                                rb->centerOfMassOffset.z})
                    h = mixf(h, f);
            const Mat4 frameInv = math::inverse(Mat4::trs(op.position, op.rotation, Vec3{1.0f}));
            struct Placed {
                const ColliderComponent* col;
                Pose rel;
                std::shared_ptr<const CollisionMesh> mesh;  // Mesh / Convex
            };
            std::vector<Placed> placed;
            for (ecs::Entity c : cols) {
                // The body's own collider sits exactly at its frame (only the world scale applies).
                const Pose rel = c == o ? Pose{Vec3{0.0f}, Quat::identity(), op.scale} : poseOf(frameInv * s.worldMatrix(c));
                const ColliderComponent& col = reg.get<ColliderComponent>(c);
                std::shared_ptr<const CollisionMesh> mesh;
                const auto* dyn = col.model.empty() ? reg.tryGet<DynamicMeshComponent>(c) : nullptr;
                const bool usesMesh = col.shape == ColliderShape3D::Mesh || col.shape == ColliderShape3D::Convex || col.shape == ColliderShape3D::Decomposed;
                if (usesMesh && dyn && !dyn->worldSpace && dyn->indices.size() >= 3) {
                    // Procedural geometry (CSG block-outs): the entity's dynamic mesh, rebuilt with it.
                    auto& cached = dynamicMeshes[c.packed()];
                    if (!cached.mesh || cached.version != dyn->version || cached.generation != s.generation()) {
                        auto cm = std::make_shared<CollisionMesh>();
                        cm->positions = dyn->positions;
                        cm->indices = dyn->indices;
                        cached = {std::move(cm), dyn->version, s.generation()};
                    }
                    mesh = cached.mesh;
                    h = mix(h, 0xD1A3ull ^ (static_cast<u64>(dyn->version) << 1) ^ reinterpret_cast<u64>(mesh.get()));
                } else if (usesMesh) {
                    const auto [model, index] = meshOf(s, c, col);
                    mesh = loadMesh(model, index, s.nameOf(c));
                    h = mix(h, std::hash<std::string>{}(model));
                    h = mix(h, static_cast<u64>(index) ^ reinterpret_cast<u64>(mesh.get()));
                }
                placed.push_back({&col, rel, mesh});
                h = mix(h, c.packed());
                for (float f : {rel.position.x, rel.position.y, rel.position.z, rel.rotation.x, rel.rotation.y, rel.rotation.z, rel.rotation.w,
                                rel.scale.x, rel.scale.y, rel.scale.z})
                    h = mixq(h, f);
                for (float f : {col.size.x, col.size.y, col.size.z, col.radius, col.height, col.offset.x, col.offset.y, col.offset.z, col.density,
                                col.friction, col.restitution})
                    h = mixf(h, f);
                h = mix(h, static_cast<u64>(col.shape) | (static_cast<u64>(col.isTrigger) << 8) | (static_cast<u64>(col.layer & 31) << 16));
                h = mix(h, col.collidesWith);
            }
            auto it = bodies.find(key);
            if (it != bodies.end() && it->second.hash == h) continue;
            const bool rebuilt = it != bodies.end();
            Vec3 keepVel{}, keepAng{};
            bool keep = false;
            if (it != bodies.end()) {
                keepVel = fromJ(bi.GetLinearVelocity(it->second.id));
                keepAng = fromJ(bi.GetAngularVelocity(it->second.id));
                keep = true;
                destroyBody(it->second);
                bodies.erase(it);
            }
            // Shape: single collider at the origin, or a compound of the placed colliders.
            JPH::Ref<JPH::Shape> shape;
            JPH::StaticCompoundShapeSettings compound;
            bool sensor = false;
            usize added = 0;
            for (const Placed& p : placed) {
                const ColliderComponent& c = *p.col;
                const Vec3 sc{std::fabs(p.rel.scale.x), std::fabs(p.rel.scale.y), std::fabs(p.rel.scale.z)};
                JPH::Ref<JPH::ShapeSettings> settings;
                switch (c.shape) {
                    case ColliderShape3D::Box: {
                        const JPH::Vec3 half(std::max(c.size.x * sc.x * 0.5f, 0.01f), std::max(c.size.y * sc.y * 0.5f, 0.01f),
                                             std::max(c.size.z * sc.z * 0.5f, 0.01f));
                        auto* box = new JPH::BoxShapeSettings(half, std::min(0.05f, half.ReduceMin() * 0.5f));
                        box->SetDensity(std::max(c.density, 0.001f));
                        settings = box;
                        break;
                    }
                    case ColliderShape3D::Sphere: {
                        auto* sphere = new JPH::SphereShapeSettings(std::max(c.radius * std::max({sc.x, sc.y, sc.z}), 0.005f));
                        sphere->SetDensity(std::max(c.density, 0.001f));
                        settings = sphere;
                        break;
                    }
                    case ColliderShape3D::Capsule: {
                        const float r = std::max(c.radius * std::max(sc.x, sc.z), 0.005f);
                        const float halfCyl = std::max(c.height * sc.y * 0.5f - r, 0.001f);
                        auto* capsule = new JPH::CapsuleShapeSettings(halfCyl, r);
                        capsule->SetDensity(std::max(c.density, 0.001f));
                        settings = capsule;
                        break;
                    }
                    case ColliderShape3D::Mesh:
                    case ColliderShape3D::Decomposed:
                    case ColliderShape3D::Convex: {
                        if (!p.mesh) continue;  // reported by loadMesh
                        const CollisionMesh& collisionMesh = *p.mesh;
                        // Jolt simulates triangle meshes only on static / kinematic bodies: a dynamic
                        // body uses the convex hull of the same mesh (as Godot does).
                        const bool dynamic = rb && rb->type == BodyType3D::Dynamic;
                        if (c.shape == ColliderShape3D::Mesh && !dynamic) {
                            JPH::TriangleList triangles;
                            triangles.reserve(collisionMesh.indices.size() / 3);
                            auto at = [&](u32 i) {
                                const Vec3 v = i < collisionMesh.positions.size() ? collisionMesh.positions[i] : Vec3{0.0f};
                                return JPH::Float3(v.x * sc.x, v.y * sc.y, v.z * sc.z);
                            };
                            for (usize i = 0; i + 2 < collisionMesh.indices.size(); i += 3)
                                triangles.push_back(JPH::Triangle(at(collisionMesh.indices[i]), at(collisionMesh.indices[i + 1]), at(collisionMesh.indices[i + 2])));
                            settings = new JPH::MeshShapeSettings(triangles);
                        } else {
                            auto makeHull = [&](const std::vector<Vec3>& vertices) {
                                JPH::Array<JPH::Vec3> points;
                                points.reserve(vertices.size());
                                for (const Vec3& v : vertices) points.push_back(JPH::Vec3(v.x * sc.x, v.y * sc.y, v.z * sc.z));
                                auto* hull = new JPH::ConvexHullShapeSettings(points, 0.02f);
                                hull->SetDensity(std::max(c.density, 0.001f));
                                return hull;
                            };
                            if (c.shape == ColliderShape3D::Decomposed) {
                                const auto& hulls = hullsOf(p.mesh);
                                if (!hulls.empty()) {
                                    JPH::Ref<JPH::StaticCompoundShapeSettings> parts = new JPH::StaticCompoundShapeSettings();
                                    for (const auto& vertices : hulls)
                                        parts->AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), makeHull(vertices));
                                    if (!parts->Create().HasError()) {
                                        settings = parts.GetPtr();
                                        break;
                                    }
                                }
                                AGR_LOG_WARN("Physics3D", "'{}': decomposition failed, using a single convex hull", s.nameOf(o));
                            }
                            settings = makeHull(collisionMesh.positions);
                        }
                        break;
                    }
                }
                sensor |= c.isTrigger;
                const Vec3 center = p.rel.position + (p.rel.rotation * Vec3{c.offset.x * sc.x, c.offset.y * sc.y, c.offset.z * sc.z});
                compound.AddShape(toJ(center), toJ(p.rel.rotation), settings);
                ++added;
            }
            if (added == 0) {  // body without (usable) collider: a tiny sphere so it can still move
                shape = new JPH::SphereShape(0.05f);
            } else {
                JPH::ShapeSettings::ShapeResult r = compound.Create();
                if (r.HasError()) {
                    AGR_LOG_ERROR("Physics3D", "'{}': invalid collision shape: {}", s.nameOf(o), r.GetError().c_str());
                    continue;
                }
                shape = r.Get();
            }
            if (rb && rb->type == BodyType3D::Dynamic && math::dot(rb->centerOfMassOffset, rb->centerOfMassOffset) > 0.0f) {
                // Lower (or move) the balance point: stable cars, motorcycles, boats, toys that right themselves.
                JPH::ShapeSettings::ShapeResult r = JPH::OffsetCenterOfMassShapeSettings(toJ(rb->centerOfMassOffset), shape).Create();
                if (!r.HasError()) shape = r.Get();
            }
            Body body;
            body.entity = o;
            body.hash = h;
            body.type = rb ? rb->type : BodyType3D::Static;
            body.sensor = sensor;
            const JPH::EMotionType motion = body.type == BodyType3D::Dynamic   ? JPH::EMotionType::Dynamic
                                            : body.type == BodyType3D::Kinematic ? JPH::EMotionType::Kinematic
                                                                                 : JPH::EMotionType::Static;
            JPH::BodyCreationSettings bs(shape, JPH::RVec3(op.position.x, op.position.y, op.position.z), toJ(math::normalize(op.rotation)), motion,
                                         motion == JPH::EMotionType::Static ? Layers::kStatic : Layers::kMoving);
            bs.mUserData = o.packed();
            bs.mIsSensor = sensor;
            if (!placed.empty()) {
                bs.mFriction = placed.front().col->friction;
                bs.mRestitution = placed.front().col->restitution;
            }
            if (rb) {
                bs.mLinearDamping = rb->linearDamping;
                bs.mAngularDamping = rb->angularDamping;
                bs.mGravityFactor = rb->gravityScale;
                bs.mMotionQuality = rb->bullet ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
                if (rb->freezeRotation) bs.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX | JPH::EAllowedDOFs::TranslationY | JPH::EAllowedDOFs::TranslationZ;
                if (rb->mass > 0.0f) {
                    bs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
                    bs.mMassPropertiesOverride.mMass = rb->mass;
                }
                // Carried over from a rebuilt body: Jolt clamps velocities to exactly its limits, so
                // the length recomputed here can exceed them by rounding; keep a margin.
                auto clampLength = [](Vec3 v, float maxLength) {
                    const float len = math::length(v);
                    const float limit = maxLength * 0.999f;
                    return len > limit ? v * (limit / len) : v;
                };
                bs.mLinearVelocity = toJ(clampLength(keep ? keepVel : rb->initialVelocity, bs.mMaxLinearVelocity));
                bs.mAngularVelocity = toJ(clampLength(keepAng, bs.mMaxAngularVelocity));
            }
            body.id = bi.CreateAndAddBody(bs, JPH::EActivation::Activate);
            if (body.id.IsInvalid()) {
                AGR_LOG_ERROR("Physics3D", "too many bodies: '{}' has no physics", s.nameOf(o));
                continue;
            }
            if (rebuilt) {
                // The shape changed (e.g. a CSG block was cut): bodies resting on it may have lost
                // their support, and sleeping bodies would float. Wake everything around it.
                JPH::AABox box = bi.GetTransformedShape(body.id).GetWorldSpaceBounds();
                box.ExpandBy(JPH::Vec3::sReplicate(0.5f));
                bi.ActivateBodiesInAABox(box, {}, {});
            }
            body.lastPosition = op.position;
            body.lastRotation = op.rotation;
            byBodyId[body.id.GetIndex()] = o;
            if (!placed.empty())
                layers.byIndex[body.id.GetIndex()] = {1u << static_cast<u32>(std::clamp(placed.front().col->layer, 0, 31)), placed.front().col->collidesWith};
            bodies.emplace(key, body);
            ++stats.rebuilt;
        }
        syncTerrains(s);
        syncCharacters(s);
        syncJoints(s);
    }

    // ------------------------------------------------------------ characters
    void syncCharacters(Scene& s) {
        auto& reg = s.registry();
        std::unordered_set<u64> seen;
        reg.view<CharacterController3DComponent>().each([&](ecs::Entity e, CharacterController3DComponent& cc) {
            if (!s.isActiveInHierarchy(e)) return;
            seen.insert(e.packed());
            u64 h = mix(static_cast<u64>(cc.layer & 31) + 1, cc.collidesWith);
            for (float f : {cc.radius, cc.height, cc.maxSlope, cc.stepHeight, cc.mass, cc.pushForce}) h = mixf(h, f);
            Character& c = characters[e.packed()];
            c.gravityScale = cc.gravityScale;
            c.stepHeight = std::max(cc.stepHeight, 0.0f);
            c.mask = cc.collidesWith;
            if (c.ch && c.hash == h) return;
            const Pose p = poseOf(s.worldMatrix(e));
            destroyCharacter(c);
            const float r = std::max(cc.radius, 0.02f);
            const float halfCyl = std::max(cc.height * 0.5f - r, 0.01f);
            JPH::RotatedTranslatedShapeSettings shapeSettings(JPH::Vec3(0.0f, halfCyl + r, 0.0f), JPH::Quat::sIdentity(), new JPH::CapsuleShape(halfCyl, r));
            JPH::ShapeSettings::ShapeResult shape = shapeSettings.Create();
            if (shape.HasError()) {
                AGR_LOG_ERROR("Physics3D", "'{}': invalid character shape: {}", s.nameOf(e), shape.GetError().c_str());
                return;
            }
            JPH::CharacterVirtualSettings cs;
            cs.mShape = shape.Get();
            cs.mMaxSlopeAngle = std::clamp(cc.maxSlope, 0.0f, 1.55f);
            cs.mMass = std::max(cc.mass, 0.1f);
            cs.mMaxStrength = std::max(cc.pushForce, 0.0f);
            cs.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -r);  // contacts below the bottom sphere's center support
            cs.mInnerBodyShape = cs.mShape;
            cs.mInnerBodyLayer = Layers::kMoving;
            c.ch = new JPH::CharacterVirtual(&cs, JPH::RVec3(p.position.x, p.position.y, p.position.z), JPH::Quat::sIdentity(), e.packed(), system.get());
            c.entity = e;
            c.hash = h;
            c.lastPosition = p.position;
            const JPH::BodyID inner = c.ch->GetInnerBodyID();
            if (!inner.IsInvalid()) {
                byBodyId[inner.GetIndex()] = e;
                layers.byIndex[inner.GetIndex()] = {1u << static_cast<u32>(std::clamp(cc.layer, 0, 31)), cc.collidesWith};
            }
            ++stats.rebuilt;
        });
        for (auto it = characters.begin(); it != characters.end();) {
            if (seen.contains(it->first) && s.valid(it->second.entity)) {
                ++it;
                continue;
            }
            destroyCharacter(it->second);
            it = characters.erase(it);
        }
    }

    void stepCharacters(Scene& s, float dt) {
        if (dt <= 0.0f) return;
        for (auto& [key, c] : characters) {
            if (!c.ch || !s.valid(c.entity)) continue;
            const Pose pose = poseOf(s.worldMatrix(c.entity));
            const Vec3 moved = pose.position - c.lastPosition;
            if (math::dot(moved, moved) > 1e-10f) c.ch->SetPosition(JPH::RVec3(pose.position.x, pose.position.y, pose.position.z));  // teleported
            const Vec3 g = gravity * c.gravityScale;
            const bool grounded = c.ch->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
            Vec3 v = c.velocity;
            if (grounded && v.y <= 0.0f) v.y = 0.0f;
            else v += g * dt;
            const Vec3 groundVel = grounded ? fromJ(c.ch->GetGroundVelocity()) : Vec3{0.0f};
            c.ch->SetLinearVelocity(toJ(v + groundVel));
            JPH::CharacterVirtual::ExtendedUpdateSettings us;
            us.mWalkStairsStepUp = JPH::Vec3(0.0f, c.stepHeight, 0.0f);
            us.mStickToFloorStepDown = JPH::Vec3(0.0f, -std::max(c.stepHeight, 0.1f), 0.0f);
            const JPH::DefaultBroadPhaseLayerFilter bpFilter = system->GetDefaultBroadPhaseLayerFilter(Layers::kMoving);
            const JPH::DefaultObjectLayerFilter olFilter = system->GetDefaultLayerFilter(Layers::kMoving);
            const MaskBodyFilter bodyFilter(layers, c.mask, c.ch->GetInnerBodyID());
            const JPH::ShapeFilter shapeFilter;
            c.ch->ExtendedUpdate(dt, toJ(g), us, bpFilter, olFilter, bodyFilter, shapeFilter, *temp);
            const bool nowGrounded = c.ch->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
            Vec3 after = fromJ(c.ch->GetLinearVelocity()) - (nowGrounded ? fromJ(c.ch->GetGroundVelocity()) : Vec3{0.0f});
            if (nowGrounded && after.y < 0.0f) after.y = 0.0f;
            c.velocity = {c.velocity.x, after.y, c.velocity.z};  // horizontal motion stays what the script asked
            const JPH::RVec3 jp = c.ch->GetPosition();
            const Vec3 np{static_cast<float>(jp.GetX()), static_cast<float>(jp.GetY()), static_cast<float>(jp.GetZ())};
            s.setWorldMatrix(c.entity, Mat4::trs(np, pose.rotation, pose.scale));
            c.lastPosition = np;
            // Contacts -> begin / end collision events with the bodies touched.
            std::unordered_set<u32> now;
            for (const auto& ct : c.ch->GetActiveContacts())
                if (ct.mHadCollision && !ct.mIsSensorB && !ct.mBodyB.IsInvalid()) now.insert(ct.mBodyB.GetIndex());
            for (u32 idx : now)
                if (!c.contacts.contains(idx))
                    if (auto it = byBodyId.find(idx); it != byBodyId.end()) events.push_back({c.entity, it->second, true, false});
            for (u32 idx : c.contacts)
                if (!now.contains(idx))
                    if (auto it = byBodyId.find(idx); it != byBodyId.end()) events.push_back({c.entity, it->second, false, false});
            c.contacts = std::move(now);
        }
    }

    const Character* character(ecs::Entity e) const {
        auto it = characters.find(e.packed());
        return it == characters.end() || !it->second.ch ? nullptr : &it->second;
    }

    // ------------------------------------------------------------ joints
    static Vec3 worldPoint(const Mat4& m, Vec3 local) {
        const math::Vec4 w = m * math::Vec4{local.x, local.y, local.z, 1.0f};
        return {w.x, w.y, w.z};
    }

    static JPH::Vec3 perpendicular(JPH::Vec3 axis) {
        const JPH::Vec3 other = std::fabs(axis.GetY()) < 0.9f ? JPH::Vec3::sAxisY() : JPH::Vec3::sAxisX();
        return axis.Cross(other).Normalized();
    }

    void syncJoints(Scene& s) {
        auto& reg = s.registry();
        JPH::BodyInterface& bi = system->GetBodyInterface();
        std::unordered_set<u64> seen;
        reg.view<Joint3DComponent>().each([&](ecs::Entity e, Joint3DComponent& j) {
            if (!s.isActiveInHierarchy(e) || j.broken) return;
            Joint& rec = joints[e.packed()];
            rec.entity = e;
            const ecs::Entity ownerA = owner(s, e);
            const Body* a = ownerA.isNull() ? nullptr : find(ownerA);
            const Body* b = nullptr;
            if (!j.connectedBody.isNull()) {
                if (!s.valid(j.connectedBody) || !s.isActiveInHierarchy(j.connectedBody)) return;
                const ecs::Entity ownerB = owner(s, j.connectedBody);
                b = find(ownerB.isNull() ? j.connectedBody : ownerB);
            }
            if (!a || a->type == BodyType3D::Static || (!j.connectedBody.isNull() && !b) || (b && b == a) || (j.type == JointType3D::Pulley && !b)) {
                if (!rec.warned)
                    AGR_LOG_WARN("Physics3D", "'{}': Joint3D needs a non-static RigidBody on the entity and a body on its connected entity", s.nameOf(e));
                rec.warned = true;
                return;
            }
            seen.insert(e.packed());
            u64 p = mix(static_cast<u64>(j.type) + 1, j.connectedBody.packed());
            for (float f : {j.anchor.x, j.anchor.y, j.anchor.z, j.connectedAnchor.x, j.connectedAnchor.y, j.connectedAnchor.z, j.axis.x, j.axis.y, j.axis.z,
                            j.length, j.springFrequency, j.springDamping, j.lowerAngle, j.upperAngle, j.lowerLimit, j.upperLimit,
                            j.pulleyPoint.x, j.pulleyPoint.y, j.pulleyPoint.z, j.connectedPulleyPoint.x, j.connectedPulleyPoint.y,
                            j.connectedPulleyPoint.z, j.ratio, j.swingLimit})
                p = mixf(p, f);
            p = mix(p, static_cast<u64>(j.autoConnectedAnchor) | (static_cast<u64>(j.enableLimits) << 1) | (static_cast<u64>(j.collideConnected) << 2));
            const JPH::BodyID idA = a->id, idB = b ? b->id : JPH::BodyID();
            const u64 h = mix(mix(p, idA.GetIndexAndSequenceNumber()), idB.GetIndexAndSequenceNumber());
            if (rec.c && rec.hash == h) {
                applyMotor(rec, j);
                return;
            }
            removeJoint(rec);
            if (rec.paramHash != p) {
                rec.paramHash = p;
                rec.resolved = false;
            }
            const Mat4 me = s.worldMatrix(e);
            const Vec3 worldA = worldPoint(me, j.anchor);
            if (!rec.resolved) {
                if (j.autoConnectedAnchor) rec.worldB = worldA;
                else rec.worldB = j.connectedBody.isNull() ? j.connectedAnchor : worldPoint(s.worldMatrix(j.connectedBody), j.connectedAnchor);
                rec.length = j.length > 0.0f ? j.length : math::length(rec.worldB - worldA);
                rec.resolved = true;
            }
            JPH::Vec3 axis = toJ(poseOf(me).rotation * j.axis);
            axis = axis.LengthSq() > 1e-10f ? axis.Normalized() : JPH::Vec3::sAxisY();
            const JPH::RVec3 pA(worldA.x, worldA.y, worldA.z), pB(rec.worldB.x, rec.worldB.y, rec.worldB.z);
            JPH::Ref<JPH::TwoBodyConstraintSettings> settings;
            const JPH::SpringSettings spring(JPH::ESpringMode::FrequencyAndDamping, std::max(j.springFrequency, 0.0f), std::max(j.springDamping, 0.0f));
            switch (j.type) {
                case JointType3D::Fixed: {
                    auto* f = new JPH::FixedConstraintSettings();
                    f->mPoint1 = pB;
                    f->mPoint2 = pA;
                    settings = f;
                    break;
                }
                case JointType3D::Hinge: {
                    auto* hs = new JPH::HingeConstraintSettings();
                    hs->mPoint1 = pB;
                    hs->mPoint2 = pA;
                    hs->mHingeAxis1 = hs->mHingeAxis2 = axis;
                    hs->mNormalAxis1 = hs->mNormalAxis2 = perpendicular(axis);
                    if (j.enableLimits) {
                        hs->mLimitsMin = std::clamp(std::min(j.lowerAngle, j.upperAngle), -JPH::JPH_PI, 0.0f);
                        hs->mLimitsMax = std::clamp(std::max(j.lowerAngle, j.upperAngle), 0.0f, JPH::JPH_PI);
                    }
                    if (j.springFrequency > 0.0f) hs->mLimitsSpringSettings = spring;
                    hs->mMotorSettings = JPH::MotorSettings(2.0f, 1.0f, 0.0f, std::max(j.maxMotorForce, 0.0f));
                    settings = hs;
                    break;
                }
                case JointType3D::Distance: {
                    auto* d = new JPH::DistanceConstraintSettings();
                    d->mPoint1 = pB;
                    d->mPoint2 = pA;
                    if (j.enableLimits) {
                        d->mMinDistance = std::max(0.0f, std::min(j.lowerLimit, j.upperLimit));
                        d->mMaxDistance = std::max({0.0f, j.lowerLimit, j.upperLimit});
                    } else {
                        d->mMinDistance = d->mMaxDistance = rec.length;
                    }
                    if (j.springFrequency > 0.0f) d->mLimitsSpringSettings = spring;
                    settings = d;
                    break;
                }
                case JointType3D::Slider: {
                    auto* sl = new JPH::SliderConstraintSettings();
                    sl->mPoint1 = pB;
                    sl->mPoint2 = pA;
                    sl->SetSliderAxis(axis);
                    if (j.enableLimits) {
                        sl->mLimitsMin = std::min({j.lowerLimit, j.upperLimit, 0.0f});
                        sl->mLimitsMax = std::max({j.lowerLimit, j.upperLimit, 0.0f});
                    }
                    if (j.springFrequency > 0.0f) sl->mLimitsSpringSettings = spring;
                    sl->mMotorSettings = JPH::MotorSettings(2.0f, 1.0f, std::max(j.maxMotorForce, 0.0f), 0.0f);
                    settings = sl;
                    break;
                }
                case JointType3D::Ball: {
                    auto* pt = new JPH::PointConstraintSettings();
                    pt->mPoint1 = pB;
                    pt->mPoint2 = pA;
                    settings = pt;
                    break;
                }
                case JointType3D::Pulley: {
                    // Body 1 = the connected body, body 2 = this one (CreateConstraint(settings, idB, idA)).
                    auto* pu = new JPH::PulleyConstraintSettings();
                    const Vec3 worldB = j.autoConnectedAnchor ? s.worldMatrix(j.connectedBody)[3].xyz() : rec.worldB;
                    pu->mBodyPoint1 = JPH::RVec3(worldB.x, worldB.y, worldB.z);
                    pu->mFixedPoint1 = JPH::RVec3(j.connectedPulleyPoint.x, j.connectedPulleyPoint.y, j.connectedPulleyPoint.z);
                    pu->mBodyPoint2 = pA;
                    pu->mFixedPoint2 = JPH::RVec3(j.pulleyPoint.x, j.pulleyPoint.y, j.pulleyPoint.z);
                    pu->mRatio = std::max(j.ratio, 0.01f);
                    if (j.enableLimits) {
                        pu->mMinLength = std::max(0.0f, std::min(j.lowerLimit, j.upperLimit));
                        pu->mMaxLength = std::max({0.0f, j.lowerLimit, j.upperLimit});
                    } else {
                        pu->mMinLength = 0.0f;
                        pu->mMaxLength = -1.0f;  // the length when created
                    }
                    settings = pu;
                    break;
                }
                case JointType3D::SwingTwist: {
                    auto* st = new JPH::SwingTwistConstraintSettings();
                    st->mPosition1 = pB;
                    st->mPosition2 = pA;
                    st->mTwistAxis1 = st->mTwistAxis2 = axis;
                    st->mPlaneAxis1 = st->mPlaneAxis2 = perpendicular(axis);
                    st->mNormalHalfConeAngle = st->mPlaneHalfConeAngle = std::clamp(j.swingLimit, 0.0f, JPH::JPH_PI);
                    st->mTwistMinAngle = std::clamp(std::min(j.lowerAngle, j.upperAngle), -JPH::JPH_PI, 0.0f);
                    st->mTwistMaxAngle = std::clamp(std::max(j.lowerAngle, j.upperAngle), 0.0f, JPH::JPH_PI);
                    settings = st;
                    break;
                }
            }
            rec.c = bi.CreateConstraint(settings, idB, idA);
            if (!rec.c) return;
            system->AddConstraint(rec.c);
            bi.ActivateConstraint(rec.c);
            rec.type = j.type;
            rec.a = idA;
            rec.b = idB;
            rec.hash = h;
            // Anchors in each body's frame (for jointValue of a distance joint).
            const auto toLocal = [&](JPH::BodyID id, Vec3 w) {
                if (id.IsInvalid()) return w;
                const JPH::RMat44 t = bi.GetWorldTransform(id);
                const JPH::Vec3 l = t.InversedRotationTranslation() * JPH::RVec3(w.x, w.y, w.z);
                return fromJ(l);
            };
            rec.localA = toLocal(idA, worldA);
            rec.localB = toLocal(idB, rec.worldB);
            if (!j.collideConnected) layers.ignoredPairs.insert(pairKey(idA.GetIndex(), idB.IsInvalid() ? 0xFFFFFFFFu : idB.GetIndex()));
            applyMotor(rec, j);
        });
        for (auto it = joints.begin(); it != joints.end();) {
            if (seen.contains(it->first)) {
                ++it;
                continue;
            }
            removeJoint(it->second);
            if (s.valid(it->second.entity) && s.registry().has<Joint3DComponent>(it->second.entity) && it->second.warned) ++it;
            else it = joints.erase(it);
        }
    }

    void applyMotor(Joint& rec, const Joint3DComponent& j) {
        if (!rec.c) return;
        const JPH::EMotorState state = j.enableMotor ? JPH::EMotorState::Velocity : JPH::EMotorState::Off;
        if (rec.type == JointType3D::Hinge) {
            auto* h = static_cast<JPH::HingeConstraint*>(rec.c.GetPtr());
            h->GetMotorSettings().SetTorqueLimit(std::max(j.maxMotorForce, 0.0f));
            h->SetMotorState(state);
            h->SetTargetAngularVelocity(j.motorSpeed);
        } else if (rec.type == JointType3D::Slider) {
            auto* sl = static_cast<JPH::SliderConstraint*>(rec.c.GetPtr());
            sl->GetMotorSettings().SetForceLimit(std::max(j.maxMotorForce, 0.0f));
            sl->SetMotorState(state);
            sl->SetTargetVelocity(j.motorSpeed);
        } else {
            return;
        }
        if (j.enableMotor) system->GetBodyInterface().ActivateConstraint(rec.c);
    }

    float impulseOf(const Joint& rec) const {
        switch (rec.type) {
            case JointType3D::Fixed: return static_cast<JPH::FixedConstraint*>(rec.c.GetPtr())->GetTotalLambdaPosition().Length();
            case JointType3D::Hinge: return static_cast<JPH::HingeConstraint*>(rec.c.GetPtr())->GetTotalLambdaPosition().Length();
            case JointType3D::Distance: return std::fabs(static_cast<JPH::DistanceConstraint*>(rec.c.GetPtr())->GetTotalLambdaPosition());
            case JointType3D::Slider: {
                const auto* sl = static_cast<JPH::SliderConstraint*>(rec.c.GetPtr());
                const JPH::Vector<2> l = sl->GetTotalLambdaPosition();
                return std::sqrt(l[0] * l[0] + l[1] * l[1]) + std::fabs(sl->GetTotalLambdaPositionLimits());
            }
            case JointType3D::Ball: return static_cast<JPH::PointConstraint*>(rec.c.GetPtr())->GetTotalLambdaPosition().Length();
            case JointType3D::Pulley: return std::fabs(static_cast<JPH::PulleyConstraint*>(rec.c.GetPtr())->GetTotalLambdaPosition());
            case JointType3D::SwingTwist: return static_cast<JPH::SwingTwistConstraint*>(rec.c.GetPtr())->GetTotalLambdaPosition().Length();
        }
        return 0.0f;
    }

    void checkBreaks(Scene& s, float dt) {
        breaks.clear();
        if (dt <= 0.0f) return;
        for (auto& [key, rec] : joints) {
            if (!rec.c || !s.valid(rec.entity)) continue;
            auto* j = s.registry().tryGet<Joint3DComponent>(rec.entity);
            if (!j || j->breakForce <= 0.0f) continue;
            const float force = impulseOf(rec) / dt;
            if (force <= j->breakForce) continue;
            system->GetBodyInterface().ActivateConstraint(rec.c);
            removeJoint(rec);
            j->broken = true;
            breaks.push_back({rec.entity, force});
        }
    }

    /// Terrains with collision: static triangle meshes, rebuilt when their shape or place changes.
    void syncTerrains(Scene& s) {
        JPH::BodyInterface& bi = system->GetBodyInterface();
        auto& reg = s.registry();
        std::unordered_map<u64, bool> seen;
        reg.view<TerrainComponent>().each([&](ecs::Entity e, TerrainComponent& t) {
            if (!t.collision || !s.isActiveInHierarchy(e)) return;
            seen[e.packed()] = true;
            const Pose p = poseOf(s.worldMatrix(e));
            u64 h = terrain::heightsHash(t);
            for (float f : {p.position.x, p.position.y, p.position.z, p.rotation.x, p.rotation.y, p.rotation.z, p.rotation.w, p.scale.x, p.scale.y,
                            p.scale.z})
                h = mixq(h, f);
            auto it = terrainBodies.find(e.packed());
            if (it != terrainBodies.end() && it->second.hash == h) return;
            if (it != terrainBodies.end()) {
                byBodyId.erase(it->second.id.GetIndex());
                bi.RemoveBody(it->second.id);
                bi.DestroyBody(it->second.id);
                terrainBodies.erase(it);
            }
            terrain::ensureData(t);
            std::vector<Vec3> positions;
            std::vector<u32> indices;
            terrain::buildMesh(t, positions, indices);
            JPH::TriangleList triangles;
            triangles.reserve(indices.size() / 3);
            auto v = [&](u32 i) {
                const Vec3 q{positions[i].x * p.scale.x, positions[i].y * p.scale.y, positions[i].z * p.scale.z};
                return JPH::Float3(q.x, q.y, q.z);
            };
            for (usize i = 0; i + 2 < indices.size(); i += 3) triangles.push_back(JPH::Triangle(v(indices[i]), v(indices[i + 1]), v(indices[i + 2])));
            JPH::MeshShapeSettings settings(triangles);
            JPH::ShapeSettings::ShapeResult r = settings.Create();
            if (r.HasError()) {
                AGR_LOG_ERROR("Physics3D", "'{}': terrain collision failed: {}", s.nameOf(e), r.GetError().c_str());
                return;
            }
            JPH::BodyCreationSettings bs(r.Get(), JPH::RVec3(p.position.x, p.position.y, p.position.z), toJ(math::normalize(p.rotation)),
                                         JPH::EMotionType::Static, Layers::kStatic);
            bs.mUserData = e.packed();
            bs.mFriction = 0.8f;
            const JPH::BodyID id = bi.CreateAndAddBody(bs, JPH::EActivation::DontActivate);
            if (id.IsInvalid()) {
                AGR_LOG_ERROR("Physics3D", "too many bodies: terrain '{}' has no collision", s.nameOf(e));
                return;
            }
            byBodyId[id.GetIndex()] = e;
            terrainBodies[e.packed()] = {id, h};
            ++stats.rebuilt;
        });
        for (auto it = terrainBodies.begin(); it != terrainBodies.end();) {
            if (seen.contains(it->first)) {
                ++it;
                continue;
            }
            byBodyId.erase(it->second.id.GetIndex());
            bi.RemoveBody(it->second.id);
            bi.DestroyBody(it->second.id);
            it = terrainBodies.erase(it);
        }
    }

    /// Buoyancy, drag and current of the WaterVolume3D boxes on the dynamic bodies inside them.
    void applyWater(Scene& s, float dt) {
        auto& reg = s.registry();
        JPH::BodyInterface& bi = system->GetBodyInterface();
        const JPH::Vec3 g = system->GetGravity();
        reg.view<WaterVolume3DComponent, WorldTransformComponent>().each([&](ecs::Entity e, WaterVolume3DComponent& wv, WorldTransformComponent& w) {
            if (!wv.enabled || !w.activeInHierarchy) return;
            const Mat4 inv = math::inverse(w.matrix);
            const Vec3 half = wv.size * 0.5f;
            const Vec3 top = w.matrix.transformPoint({0.0f, half.y, 0.0f});
            const Vec3 up = math::normalize(w.matrix.transformVector({0.0f, 1.0f, 0.0f}));
            for (auto& [key, body] : bodies) {
                if (body.type != BodyType3D::Dynamic || body.sensor || body.entity == e) continue;
                // Inside the box (with the body's extent, so a hull touching the water counts).
                const JPH::AABox bounds = bi.GetTransformedShape(body.id).GetWorldSpaceBounds();
                const JPH::Vec3 c = bounds.GetCenter(), ext = bounds.GetExtent();
                const Vec3 local = inv.transformPoint({c.GetX(), c.GetY(), c.GetZ()});
                const float margin = std::max({ext.GetX(), ext.GetY(), ext.GetZ()});
                if (std::fabs(local.x) > half.x + margin || std::fabs(local.z) > half.z + margin || local.y > half.y + margin || local.y < -half.y - margin)
                    continue;
                bi.ApplyBuoyancyImpulse(body.id, JPH::RVec3(top.x, top.y, top.z), toJ(up), std::max(wv.buoyancy, 0.0f), std::max(wv.linearDrag, 0.0f),
                                        std::max(wv.angularDrag, 0.0f), toJ(wv.flow), g, dt);
            }
        });
    }

    void step(Scene& s, float dt) {
        Stopwatch sw;
        sync(s);
        events.clear();
        JPH::BodyInterface& bi = system->GetBodyInterface();
        for (auto& [key, body] : bodies) {
            const Pose p = poseOf(s.worldMatrix(body.entity));
            const Vec3 d = p.position - body.lastPosition;
            const bool moved = math::dot(d, d) > 1e-10f || std::fabs(math::dot(p.rotation, body.lastRotation)) < 0.999999f;
            if (!moved) {
                // A kinematic body keeps the velocity MoveKinematic gave it: without a new target
                // (several fixed steps in one frame) it must stop where it is, not drift on.
                if (body.type == BodyType3D::Kinematic) bi.SetLinearAndAngularVelocity(body.id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
                continue;
            }
            if (body.type == BodyType3D::Kinematic && dt > 0.0f) {
                bi.MoveKinematic(body.id, JPH::RVec3(p.position.x, p.position.y, p.position.z), toJ(math::normalize(p.rotation)), dt);
            } else {
                bi.SetPositionAndRotation(body.id, JPH::RVec3(p.position.x, p.position.y, p.position.z), toJ(math::normalize(p.rotation)),
                                          JPH::EActivation::Activate);
            }
        }
        stepCharacters(s, dt);
        syncSoftBodies(s);
        syncVehicles(s);
        driveVehicles(s);
        if (dt > 0.0f) applyWater(s, dt);
        if (dt > 0.0f) {
            const JPH::EPhysicsUpdateError err = system->Update(dt, 1, temp.get(), jobs.get());
            if (err != JPH::EPhysicsUpdateError::None) AGR_LOG_WARN("Physics3D", "simulation limits reached (error {})", static_cast<int>(err));
        }
        u32 active = 0;
        for (auto& [key, body] : bodies) {
            if (body.type == BodyType3D::Static) continue;
            if (bi.IsActive(body.id)) ++active;
            JPH::RVec3 jp;
            JPH::Quat jr;
            bi.GetPositionAndRotation(body.id, jp, jr);
            const Vec3 p{static_cast<float>(jp.GetX()), static_cast<float>(jp.GetY()), static_cast<float>(jp.GetZ())};
            const Quat r = fromJ(jr);
            const Pose current = poseOf(s.worldMatrix(body.entity));
            s.setWorldMatrix(body.entity, Mat4::trs(p, r, current.scale));
            body.lastPosition = p;
            body.lastRotation = r;
        }
        // Contacts: one begin / end per body pair (compound shapes report each sub-shape).
        std::vector<Listener::Pair> pairs;
        {
            std::lock_guard lock(listener.mutex);
            pairs.swap(listener.pairs);
        }
        // Callbacks arrive from several job threads in any order: sort them so that
        // events are identical to a single-threaded step (all begins, then all ends,
        // each by body pair). Jolt reports a sub-shape pair at most once per step.
        std::stable_sort(pairs.begin(), pairs.end(), [](const Listener::Pair& x, const Listener::Pair& y) {
            if (x.begin != y.begin) return x.begin;
            const u32 xa = std::min(x.a.GetIndex(), x.b.GetIndex()), xb = std::max(x.a.GetIndex(), x.b.GetIndex());
            const u32 ya = std::min(y.a.GetIndex(), y.b.GetIndex()), yb = std::max(y.a.GetIndex(), y.b.GetIndex());
            if (xa != ya) return xa < ya;
            if (xb != yb) return xb < yb;
            return x.a.GetIndex() < y.a.GetIndex();
        });
        for (const Listener::Pair& p : pairs) {
            const u32 ia = p.a.GetIndex(), ib = p.b.GetIndex();
            const u64 key = (static_cast<u64>(std::min(ia, ib)) << 32) | std::max(ia, ib);
            auto ea = byBodyId.find(ia), eb = byBodyId.find(ib);
            if (p.begin) {
                if (activePairs[key]++ == 0) {
                    pairIsSensor[key] = p.sensor;
                    if (ea != byBodyId.end() && eb != byBodyId.end()) {
                        Collision3DEvent e{ea->second, eb->second, true, p.sensor};
                        const Body* fa = find(e.a);
                        if (p.sensor && (!fa || !fa->sensor)) std::swap(e.a, e.b);  // a = the sensor
                        events.push_back(e);
                    }
                }
            } else if (auto it = activePairs.find(key); it != activePairs.end() && --it->second == 0) {
                const bool sensor = pairIsSensor[key];
                activePairs.erase(it);
                pairIsSensor.erase(key);
                if (ea != byBodyId.end() && eb != byBodyId.end()) {
                    Collision3DEvent e{ea->second, eb->second, false, sensor};
                    if (sensor && find(e.a) && !find(e.a)->sensor) std::swap(e.a, e.b);
                    events.push_back(e);
                }
            }
        }
        readVehicles(s);
        readSoftBodies(s);
        checkBreaks(s, dt);
        stats.bodies = static_cast<u32>(bodies.size());
        stats.activeBodies = active;
        stats.stepMs = sw.elapsedMilliseconds();
    }
};

Physics3DWorld::Physics3DWorld() : m(std::make_unique<Impl>()) {}
Physics3DWorld::~Physics3DWorld() = default;

void Physics3DWorld::step(Scene& scene, float dt) { m->step(scene, dt); }
void Physics3DWorld::sync(Scene& scene) { m->sync(scene); }
void Physics3DWorld::reset() { m->reset(); }
void Physics3DWorld::setJobSystem(JobSystem* jobs) { m->setJobSystem(jobs); }
const CollisionMeshSource& Physics3DWorld::collisionMeshSource() const { return m->meshSource; }

void Physics3DWorld::setCollisionMeshSource(CollisionMeshSource source) {
    m->meshSource = std::move(source);
    m->meshWarnings.clear();
    m->decompositions.clear();
}
void Physics3DWorld::setGravity(Vec3 g) {
    m->gravity = g;
    m->system->SetGravity(toJ(g));
}
Vec3 Physics3DWorld::gravity() const { return m->gravity; }
const std::vector<Collision3DEvent>& Physics3DWorld::events() const { return m->events; }
Physics3DStats Physics3DWorld::stats() const { return m->stats; }
bool Physics3DWorld::hasBody(ecs::Entity e) const { return m->find(e) != nullptr || m->character(e) != nullptr; }

const std::vector<JointBreak3DEvent>& Physics3DWorld::jointBreaks() const { return m->breaks; }

u32 Physics3DWorld::jointCount() const {
    u32 n = 0;
    for (const auto& [key, j] : m->joints) n += j.c ? 1u : 0u;
    return n;
}

std::optional<float> Physics3DWorld::jointValue(ecs::Entity e) const {
    auto it = m->joints.find(e.packed());
    if (it == m->joints.end() || !it->second.c) return std::nullopt;
    const auto& rec = it->second;
    switch (rec.type) {
        case JointType3D::Hinge: return static_cast<JPH::HingeConstraint*>(rec.c.GetPtr())->GetCurrentAngle();
        case JointType3D::Slider: return static_cast<JPH::SliderConstraint*>(rec.c.GetPtr())->GetCurrentPosition();
        case JointType3D::Distance: {
            const JPH::BodyInterface& bi = m->system->GetBodyInterface();
            auto world = [&](JPH::BodyID id, Vec3 local) {
                if (id.IsInvalid()) return local;
                const JPH::RVec3 w = bi.GetWorldTransform(id) * JPH::RVec3(local.x, local.y, local.z);
                return Vec3{static_cast<float>(w.GetX()), static_cast<float>(w.GetY()), static_cast<float>(w.GetZ())};
            };
            return math::length(world(rec.a, rec.localA) - world(rec.b, rec.localB));
        }
        case JointType3D::Pulley: return static_cast<JPH::PulleyConstraint*>(rec.c.GetPtr())->GetCurrentLength();
        case JointType3D::Fixed:
        case JointType3D::SwingTwist:
        case JointType3D::Ball: return 0.0f;
    }
    return std::nullopt;
}

bool Physics3DWorld::hasCharacter(ecs::Entity e) const { return m->character(e) != nullptr; }
bool Physics3DWorld::isGrounded(ecs::Entity e) const {
    const auto* c = m->character(e);
    return c && c->ch->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
}
std::optional<Vec3> Physics3DWorld::groundNormal(ecs::Entity e) const {
    const auto* c = m->character(e);
    if (!c || !c->ch->IsSupported()) return std::nullopt;
    return fromJ(c->ch->GetGroundNormal());
}

std::optional<RaycastHit3D> Physics3DWorld::raycast(Vec3 origin, Vec3 direction, float maxDistance, u32 layerMask) const {
    const float len = math::length(direction);
    if (len < 1e-8f || maxDistance <= 0.0f) return std::nullopt;
    const Vec3 dir = direction / len * maxDistance;
    JPH::RRayCast ray{JPH::RVec3(origin.x, origin.y, origin.z), toJ(dir)};
    JPH::RayCastResult result;
    const MaskBodyFilter filter(m->layers, layerMask);
    if (!m->system->GetNarrowPhaseQuery().CastRay(ray, result, {}, {}, filter)) return std::nullopt;
    RaycastHit3D hit;
    const JPH::RVec3 point = ray.GetPointOnRay(result.mFraction);
    hit.point = {static_cast<float>(point.GetX()), static_cast<float>(point.GetY()), static_cast<float>(point.GetZ())};
    hit.distance = result.mFraction * maxDistance;
    {
        JPH::BodyLockRead lock(m->system->GetBodyLockInterface(), result.mBodyID);
        if (lock.Succeeded()) {
            hit.normal = fromJ(lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
            const u64 packed = lock.GetBody().GetUserData();
            hit.entity = ecs::Entity{static_cast<u32>(packed), static_cast<u32>(packed >> 32)};
        }
    }
    return hit;
}

namespace {
JPH::RefConst<JPH::Shape> queryShape(const Physics3DWorld::QueryShape3D& q) {
    if (q.box) return new JPH::BoxShape(JPH::Vec3(std::max(q.halfExtents.x, 0.01f), std::max(q.halfExtents.y, 0.01f), std::max(q.halfExtents.z, 0.01f)), 0.0f);
    return new JPH::SphereShape(std::max(q.halfExtents.x, 0.001f));
}
JPH::RMat44 queryTransform(Vec3 p, math::Quat r) {
    return JPH::RMat44::sRotationTranslation(JPH::Quat(r.x, r.y, r.z, r.w), JPH::RVec3(p.x, p.y, p.z));
}
} // namespace

std::vector<ecs::Entity> Physics3DWorld::overlap(const QueryShape3D& q, Vec3 position, math::Quat rotation, u32 layerMask, bool includeTriggers) const {
    const JPH::RefConst<JPH::Shape> shape = queryShape(q);
    JPH::CollideShapeSettings settings;
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    const MaskBodyFilter filter(m->layers, layerMask);
    m->system->GetNarrowPhaseQuery().CollideShape(shape, JPH::Vec3::sReplicate(1.0f), queryTransform(position, rotation), settings, JPH::RVec3::sZero(),
                                                  collector, {}, {}, filter);
    std::vector<ecs::Entity> out;
    for (const JPH::CollideShapeResult& hit : collector.mHits) {
        JPH::BodyLockRead lock(m->system->GetBodyLockInterface(), hit.mBodyID2);
        if (!lock.Succeeded() || (!includeTriggers && lock.GetBody().IsSensor())) continue;
        const u64 packed = lock.GetBody().GetUserData();
        out.push_back(ecs::Entity{static_cast<u32>(packed), static_cast<u32>(packed >> 32)});
    }
    std::sort(out.begin(), out.end(), [](ecs::Entity a, ecs::Entity b) { return a.packed() < b.packed(); });
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::optional<RaycastHit3D> Physics3DWorld::castShape(const QueryShape3D& q, Vec3 position, math::Quat rotation, Vec3 direction, float maxDistance,
                                                      u32 layerMask) const {
    const float len = math::length(direction);
    if (len < 1e-8f || maxDistance <= 0.0f) return std::nullopt;
    const JPH::RefConst<JPH::Shape> shape = queryShape(q);
    const Vec3 travel = direction / len * maxDistance;
    const JPH::RShapeCast cast(shape, JPH::Vec3::sReplicate(1.0f), queryTransform(position, rotation), toJ(travel));
    JPH::ShapeCastSettings settings;
    settings.mReturnDeepestPoint = false;
    JPH::AllHitCollisionCollector<JPH::CastShapeCollector> collector;
    const MaskBodyFilter filter(m->layers, layerMask);
    m->system->GetNarrowPhaseQuery().CastShape(cast, settings, JPH::RVec3::sZero(), collector, {}, {}, filter);
    const JPH::ShapeCastResult* best = nullptr;
    for (const JPH::ShapeCastResult& hit : collector.mHits) {
        if (hit.mFraction <= 0.0f) continue;  // overlapping at the start
        JPH::BodyLockRead lock(m->system->GetBodyLockInterface(), hit.mBodyID2);
        if (!lock.Succeeded() || lock.GetBody().IsSensor()) continue;
        if (!best || hit.mFraction < best->mFraction) best = &hit;
    }
    if (!best) return std::nullopt;
    RaycastHit3D out;
    out.point = fromJ(best->mContactPointOn2);
    out.normal = math::normalize(fromJ(-best->mPenetrationAxis));
    out.distance = best->mFraction * maxDistance;
    JPH::BodyLockRead lock(m->system->GetBodyLockInterface(), best->mBodyID2);
    if (lock.Succeeded()) {
        const u64 packed = lock.GetBody().GetUserData();
        out.entity = ecs::Entity{static_cast<u32>(packed), static_cast<u32>(packed >> 32)};
    }
    return out;
}

std::optional<Vec3> Physics3DWorld::velocity(ecs::Entity e) const {
    if (const auto* c = m->character(e)) return c->velocity;
    const auto* b = m->find(e);
    if (!b) return std::nullopt;
    return fromJ(m->system->GetBodyInterface().GetLinearVelocity(b->id));
}
bool Physics3DWorld::setVelocity(ecs::Entity e, Vec3 v) {
    if (auto it = m->characters.find(e.packed()); it != m->characters.end() && it->second.ch) {
        it->second.velocity = v;
        return true;
    }
    const auto* b = m->find(e);
    if (!b || b->type == BodyType3D::Static) return false;
    m->system->GetBodyInterface().SetLinearVelocity(b->id, toJ(v));
    m->system->GetBodyInterface().ActivateBody(b->id);
    return true;
}
bool Physics3DWorld::setAngularVelocity(ecs::Entity e, Vec3 w) {
    const auto* b = m->find(e);
    if (!b || b->type == BodyType3D::Static) return false;
    m->system->GetBodyInterface().SetAngularVelocity(b->id, toJ(w));
    m->system->GetBodyInterface().ActivateBody(b->id);
    return true;
}
bool Physics3DWorld::applyForce(ecs::Entity e, Vec3 f) {
    const auto* b = m->find(e);
    if (!b || b->type != BodyType3D::Dynamic) return false;
    m->system->GetBodyInterface().AddForce(b->id, toJ(f));
    return true;
}
bool Physics3DWorld::applyImpulse(ecs::Entity e, Vec3 i) {
    const auto* b = m->find(e);
    if (!b || b->type != BodyType3D::Dynamic) return false;
    m->system->GetBodyInterface().AddImpulse(b->id, toJ(i));
    return true;
}
std::optional<float> Physics3DWorld::mass(ecs::Entity e) const {
    const auto* b = m->find(e);
    if (!b) return std::nullopt;
    JPH::BodyLockRead lock(m->system->GetBodyLockInterface(), b->id);
    if (!lock.Succeeded()) return std::nullopt;
    const JPH::MotionProperties* mp = lock.GetBody().GetMotionPropertiesUnchecked();
    if (!mp || lock.GetBody().IsStatic()) return 0.0f;
    const float inv = mp->GetInverseMassUnchecked();
    return inv > 0.0f ? 1.0f / inv : 0.0f;
}

} // namespace agr
