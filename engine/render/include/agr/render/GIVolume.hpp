#pragma once
// GIVolume3D: global illumination for the box around the entity. A grid of irradiance probes is
// baked on a background thread (GIBake.hpp) from the scene's meshes, terrains, lights and sky,
// then every lit material inside the box takes its indirect diffuse light from the grid instead
// of the flat sky ambient: colour bleeding, darker corners and rooms, light bounced off sunlit
// floors. Static light only: moving objects receive it but are not part of the bake.
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "agr/core/Types.hpp"
#include "agr/ecs/Entity.hpp"
#include "agr/math/Geometry.hpp"
#include "agr/math/Math.hpp"
#include "agr/render/GIBake.hpp"

namespace agr {

class Scene;
class VirtualFileSystem;
class JobSystem;
class MaterialLibrary;
class EnvironmentLibrary;
class ModelLibrary;

enum class GIUpdate : i32 {
    Automatic = 0,  ///< Re-bakes after the scene stays unchanged for `rebakeDelay` (editing).
    OnLoad = 1,     ///< Bakes once; afterwards only when this volume changes or on request (games).
};

struct GIVolumeComponent {
    bool enabled = true;
    math::Vec3 size{20.0f, 8.0f, 20.0f};  ///< Box centered on the entity (world axes; the entity's scale applies).
    i32 probesX = 8, probesY = 4, probesZ = 8;  ///< Probes per axis (2+ each, 336 in all at most).
    float intensity = 1.0f;
    i32 bounces = 2;           ///< Times light bounces off surfaces (1 to 4).
    i32 raysPerProbe = 256;    ///< Quality: more rays, less noise, longer bakes.
    float normalBias = 0.25f;  ///< Shaded points move this far along their normal before reading the grid (less leaking).
    GIUpdate update = GIUpdate::Automatic;
    float rebakeDelay = 0.5f;  ///< Seconds the scene must stay still before an automatic re-bake.
    // Runtime state (shown read-only in the inspector).
    bool baking = false;
    bool baked = false;
    float bakeMilliseconds = 0.0f;
    i32 bakedProbes = 0;
    i32 buriedProbes = 0;
    i32 bakedTriangles = 0;
};

void registerGIComponents();

/// Probes of one baked volume, packed as the shader's GIData block expects (header of 4 vec4,
/// then 3 vec4 per probe).
struct GIPackedVolume {
    math::Aabb box;
    std::vector<math::Vec4> data;
};

/// Packs a grid for the shader. Returns false when the grid has more probes than the block holds.
bool packProbeGrid(const gi::ProbeGrid& grid, float intensity, float normalBias, std::vector<math::Vec4>& out);

/// Bakes and keeps the grids of every GIVolume3D of a scene (RenderPlugin owns one).
class GIVolumes {
public:
    GIVolumes(VirtualFileSystem& vfs, JobSystem* jobs, ModelLibrary* models, MaterialLibrary* materials, EnvironmentLibrary* environments);
    ~GIVolumes();
    GIVolumes(const GIVolumes&) = delete;
    GIVolumes& operator=(const GIVolumes&) = delete;

    /// Main thread, once per frame: detects changes, starts bakes, publishes finished ones.
    void update(Scene& scene, f64 deltaSeconds);
    /// Volumes ready for drawing (main thread).
    const std::vector<GIPackedVolume>& volumes() const { return m_packed; }
    /// Forces a re-bake of every volume at the next update (editor button, Lua).
    void rebake() { m_forceRebake = true; }
    /// Blocks until the running bake ends (tests, screenshots).
    void waitIdle();
    bool baking() const { return m_job != nullptr; }
    /// Called before the scene is replaced: forgets grids and cancels the running bake.
    void clear();

    /// Gathers what a bake of the scene needs (main thread; geometry of imported models is read
    /// on the bake thread). Exposed for tests.
    struct Inputs;
    static std::shared_ptr<Inputs> gather(Scene& scene, MaterialLibrary* materials, EnvironmentLibrary* environments);
    /// Builds the triangle scene from gathered inputs (bake thread).
    gi::BakeScene buildScene(const Inputs& in);

private:
    struct VolumeState {
        ecs::Entity entity;
        u64 volumeHash = 0, sceneHash = 0;
        u64 bakedVolumeHash = 0, bakedSceneHash = 0;
        f64 stillFor = 0.0;
        bool everBaked = false;
        bool seen = false;
    };
    struct Job;
    void startBake(Scene& scene, VolumeState& state, u64 volumeHash, u64 sceneHash);
    void finishBake(Scene& scene);
    math::Vec3 textureAverage(const std::string& uri);

    VirtualFileSystem& m_vfs;
    JobSystem* m_jobs;
    ModelLibrary* m_models;
    MaterialLibrary* m_materials;
    EnvironmentLibrary* m_environments;
    std::vector<VolumeState> m_states;
    std::vector<GIPackedVolume> m_packed;
    std::vector<u32> m_packedEntity;
    std::unique_ptr<Job> m_job;
    bool m_forceRebake = false;
    std::mutex m_cacheMutex;
    std::unordered_map<std::string, math::Vec3> m_textureAverages;  ///< Linear average colour per texture.
};

} // namespace agr
