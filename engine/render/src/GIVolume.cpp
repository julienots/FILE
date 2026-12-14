#include "agr/render/GIVolume.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>

#include "RenderUniforms.hpp"
#include "agr/assets/Image.hpp"
#include "agr/assets/Material.hpp"
#include "agr/assets/Model.hpp"
#include "agr/core/FileSystem.hpp"
#include "agr/core/Log.hpp"
#include "agr/render/EnvironmentLibrary.hpp"
#include "agr/render/ModelLibrary.hpp"
#include "agr/render/Primitives.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/scene/Reflection.hpp"
#include "agr/scene/Scene.hpp"
#include "agr/scene/Terrain.hpp"

namespace agr {

using math::Mat4;
using math::Vec3;
using math::Vec4;

// ------------------------------------------------------------------------------ registration

void registerGIComponents() {
    constexpr u32 kOut = FieldFlag_Transient | FieldFlag_ReadOnly;
    if (ComponentRegistry::instance().find<GIVolumeComponent>()) return;
    ComponentRegistry::instance()
        .add<GIVolumeComponent>("GIVolume3D")
        .category("Rendering")
        .description("Global illumination in its box: light bounces off walls and floors (colour bleeding, darker corners), "
                     "baked from the scene's meshes, terrains, lights and sky.")
        .field("enabled", &GIVolumeComponent::enabled)
        .field("size", &GIVolumeComponent::size, {.tooltip = "Box of influence (full size, world axes)", .speed = 0.1f})
        .field("probesX", &GIVolumeComponent::probesX, {.tooltip = "Probes across X (336 probes in all at most)", .rangeMin = 2.0f, .rangeMax = 32.0f})
        .field("probesY", &GIVolumeComponent::probesY, {.tooltip = "Probes across Y", .rangeMin = 2.0f, .rangeMax = 32.0f})
        .field("probesZ", &GIVolumeComponent::probesZ, {.tooltip = "Probes across Z", .rangeMin = 2.0f, .rangeMax = 32.0f})
        .field("intensity", &GIVolumeComponent::intensity, {.rangeMin = 0.0f, .rangeMax = 4.0f, .speed = 0.01f})
        .field("bounces", &GIVolumeComponent::bounces, {.tooltip = "Times light bounces off surfaces", .rangeMin = 1.0f, .rangeMax = 4.0f})
        .field("raysPerProbe", &GIVolumeComponent::raysPerProbe, {.tooltip = "More rays: less noise, longer bakes", .rangeMin = 32.0f, .rangeMax = 2048.0f})
        .field("normalBias", &GIVolumeComponent::normalBias,
               {.tooltip = "Shaded points move along their normal before reading the grid (less leaking)", .rangeMin = 0.0f, .rangeMax = 2.0f, .speed = 0.01f})
        .field("update", &GIVolumeComponent::update,
               {.tooltip = "Automatic: re-bakes when the scene changes. OnLoad: once (games), then on request",
                .enumEntries = {{"Automatic", 0}, {"OnLoad", 1}}})
        .field("rebakeDelay", &GIVolumeComponent::rebakeDelay, {.tooltip = "Seconds of calm before an automatic re-bake", .rangeMin = 0.0f, .rangeMax = 10.0f, .speed = 0.05f})
        .field("baking", &GIVolumeComponent::baking, {.flags = kOut})
        .field("baked", &GIVolumeComponent::baked, {.flags = kOut})
        .field("bakeMilliseconds", &GIVolumeComponent::bakeMilliseconds, {.flags = kOut})
        .field("bakedProbes", &GIVolumeComponent::bakedProbes, {.flags = kOut})
        .field("buriedProbes", &GIVolumeComponent::buriedProbes, {.tooltip = "Probes inside walls, skipped", .flags = kOut})
        .field("bakedTriangles", &GIVolumeComponent::bakedTriangles, {.flags = kOut});
}

// ------------------------------------------------------------------------------------ packing

bool packProbeGrid(const gi::ProbeGrid& grid, float intensity, float normalBias, std::vector<Vec4>& out) {
    if (grid.probes.size() > detail::kMaxGIProbes || grid.nx < 2 || grid.ny < 2 || grid.nz < 2) return false;
    out.assign(4 + grid.probes.size() * 3, Vec4(0.0f, 0.0f, 0.0f, 0.0f));
    out[0] = Vec4(grid.min, 1.0f);
    out[1] = Vec4(grid.cellSize(), std::max(intensity, 0.0f));
    out[2] = Vec4(static_cast<float>(grid.nx), static_cast<float>(grid.ny), static_cast<float>(grid.nz), std::max(normalBias, 0.0f));
    out[3] = Vec4(grid.max, 0.0f);
    for (usize i = 0; i < grid.probes.size(); ++i) {
        const gi::Probe& p = grid.probes[i];
        Vec4* v = &out[4 + i * 3];
        if (!p.valid) {
            v[0] = Vec4(-1.0f, 0.0f, 0.0f, 0.0f);
            continue;
        }
        v[0] = Vec4(p.c[0], p.c[1].x);
        v[1] = Vec4(p.c[1].y, p.c[1].z, p.c[2].x, p.c[2].y);
        v[2] = Vec4(p.c[2].z, p.c[3].x, p.c[3].y, p.c[3].z);
    }
    return true;
}

// ------------------------------------------------------------------------------------- inputs

struct GIVolumes::Inputs {
    struct Mesh {
        std::string model;
        i32 meshIndex = 0;
        PrimitiveMesh primitive = PrimitiveMesh::Cube;
        Mat4 world;
        Vec3 tint{1.0f};
        std::string texture;  ///< Built-in material texture.
        std::optional<MaterialData> material;  ///< .agrmat override.
    };
    struct Terrain {
        TerrainComponent data;
        Mat4 world;
    };
    std::vector<Mesh> meshes;
    std::vector<Terrain> terrains;
    gi::BakeScene sky;  ///< Lights and sky only (no triangles).
};

namespace {

u64 hashBytes(u64 h, const void* data, usize size) {
    const auto* b = static_cast<const u8*>(data);
    for (usize i = 0; i < size; ++i) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}
template <class T>
u64 hashValue(u64 h, const T& v) { return hashBytes(h, &v, sizeof v); }
u64 hashString(u64 h, const std::string& s) { return hashBytes(hashValue(h, s.size()), s.data(), s.size()); }
constexpr u64 kFnvBasis = 1469598103934665603ull;

Vec3 linear(math::Color c) { return detail::srgbToLinear(c); }

// Probe counts fitting the shader's block, keeping the requested proportions.
void fitProbeCounts(i32& x, i32& y, i32& z) {
    x = std::clamp(x, 2, 32), y = std::clamp(y, 2, 32), z = std::clamp(z, 2, 32);
    while (x * y * z > static_cast<i32>(detail::kMaxGIProbes)) {
        i32& big = x >= y && x >= z ? x : (y >= z ? y : z);
        --big;
    }
}

math::Aabb volumeBox(const GIVolumeComponent& v, const Mat4& world) {
    Vec3 t, s;
    math::Quat r;
    math::decompose(world, t, r, s);
    const Vec3 half{std::abs(v.size.x * s.x) * 0.5f, std::abs(v.size.y * s.y) * 0.5f, std::abs(v.size.z * s.z) * 0.5f};
    return math::Aabb::fromCenterExtents(t, math::max(half, Vec3{0.05f}));
}

u64 volumeHashOf(const GIVolumeComponent& v, const Mat4& world) {
    u64 h = kFnvBasis;
    h = hashValue(h, world);
    for (auto f : {v.size.x, v.size.y, v.size.z, v.normalBias}) h = hashValue(h, f);
    for (auto i : {v.probesX, v.probesY, v.probesZ, v.bounces, v.raysPerProbe}) h = hashValue(h, i);
    return h;
}

// Everything the bake reads from the scene, hashed every frame (cheap: no geometry).
u64 sceneHashOf(Scene& scene, ModelLibrary* models, EnvironmentLibrary* envs) {
    auto& reg = scene.registry();
    u64 h = kFnvBasis;
    reg.view<MeshRendererComponent, WorldTransformComponent>().each([&](ecs::Entity e, MeshRendererComponent& m, WorldTransformComponent& w) {
        if (!w.activeInHierarchy || !m.visible || m.skin >= 0) return;
        h = hashValue(h, e.packed());
        h = hashValue(h, w.matrix);
        h = hashString(h, m.model);
        h = hashString(h, m.material);
        h = hashString(h, m.texture);
        h = hashValue(h, m.meshIndex);
        h = hashValue(h, m.mesh);
        h = hashValue(h, m.color);
        if (models && !m.model.empty())
            if (const ModelAsset* a = models->get(m.model)) h = hashValue(hashValue(h, a->version), a->state);
    });
    reg.view<TerrainComponent, WorldTransformComponent>().each([&](ecs::Entity, TerrainComponent& t, WorldTransformComponent& w) {
        if (!w.activeInHierarchy) return;
        h = hashValue(h, w.matrix);
        h = hashValue(h, terrain::heightsHash(t));
        for (const std::string* s : {&t.layer0, &t.layer1, &t.layer2, &t.layer3}) h = hashString(h, *s);
    });
    reg.view<DirectionalLightComponent, WorldTransformComponent>().each([&](ecs::Entity, DirectionalLightComponent& l, WorldTransformComponent& w) {
        if (!w.activeInHierarchy) return;
        h = hashValue(hashValue(hashValue(hashValue(h, w.matrix), l.color), l.intensity), l.castShadows);
    });
    reg.view<PointLightComponent, WorldTransformComponent>().each([&](ecs::Entity, PointLightComponent& l, WorldTransformComponent& w) {
        if (!w.activeInHierarchy) return;
        h = hashValue(hashValue(hashValue(hashValue(h, w.matrix), l.color), l.intensity), l.range);
    });
    reg.view<SpotLightComponent, WorldTransformComponent>().each([&](ecs::Entity, SpotLightComponent& l, WorldTransformComponent& w) {
        if (!w.activeInHierarchy) return;
        h = hashValue(hashValue(hashValue(hashValue(h, w.matrix), l.color), l.intensity), l.range);
        h = hashValue(hashValue(h, l.innerAngle), l.outerAngle);
    });
    reg.view<EnvironmentComponent>().each([&](ecs::Entity e, EnvironmentComponent& env) {
        if (!scene.isActiveInHierarchy(e)) return;
        h = hashValue(h, env.sky);
        for (math::Color c : {env.ambientColor, env.skyColor, env.groundColor}) h = hashValue(h, c);
        for (float f : {env.ambientIntensity, env.skyIntensity, env.skyRotation}) h = hashValue(h, f);
        h = hashString(h, env.skyTexture);
        if (envs && env.sky == SkyMode::Image)
            if (const EnvironmentAsset* a = envs->get(env.skyTexture)) h = hashValue(hashValue(h, a->version), a->state);
    });
    return h;
}

} // namespace

std::shared_ptr<GIVolumes::Inputs> GIVolumes::gather(Scene& scene, MaterialLibrary* materials, EnvironmentLibrary* environments) {
    auto in = std::make_shared<Inputs>();
    auto& reg = scene.registry();
    reg.view<MeshRendererComponent, WorldTransformComponent>().each([&](ecs::Entity, MeshRendererComponent& m, WorldTransformComponent& w) {
        if (!w.activeInHierarchy || !m.visible || m.skin >= 0) return;  // skinned meshes move: not baked
        Inputs::Mesh mesh;
        mesh.model = m.model;
        mesh.meshIndex = m.meshIndex;
        mesh.primitive = m.mesh;
        mesh.world = w.matrix;
        mesh.tint = linear(m.color);
        mesh.texture = m.texture;
        if (!m.material.empty() && materials)
            if (const MaterialData* md = materials->get(m.material)) mesh.material = *md;
        in->meshes.push_back(std::move(mesh));
    });
    reg.view<TerrainComponent, WorldTransformComponent>().each([&](ecs::Entity, TerrainComponent& t, WorldTransformComponent& w) {
        if (w.activeInHierarchy) in->terrains.push_back({t, w.matrix});
    });
    gi::BakeScene& s = in->sky;
    bool sun = false;
    reg.view<DirectionalLightComponent, WorldTransformComponent>().each([&](ecs::Entity, DirectionalLightComponent& l, WorldTransformComponent& w) {
        if (sun || !w.activeInHierarchy || l.intensity <= 0.0f) return;  // the renderer uses the first one only
        sun = true;
        gi::BakeLight b;
        b.type = gi::BakeLight::Type::Directional;
        b.direction = math::normalize(w.matrix.transformVector({0, 0, -1}));
        b.color = linear(l.color) * l.intensity;
        b.shadows = l.castShadows;
        s.lights.push_back(b);
    });
    reg.view<PointLightComponent, WorldTransformComponent>().each([&](ecs::Entity, PointLightComponent& l, WorldTransformComponent& w) {
        if (!w.activeInHierarchy || l.intensity <= 0.0f || l.range <= 0.0f) return;
        gi::BakeLight b;
        b.type = gi::BakeLight::Type::Point;
        b.position = w.matrix.translation();
        b.color = linear(l.color) * l.intensity;
        b.range = l.range;
        s.lights.push_back(b);  // shadows always: a bake has time for them
    });
    reg.view<SpotLightComponent, WorldTransformComponent>().each([&](ecs::Entity, SpotLightComponent& l, WorldTransformComponent& w) {
        if (!w.activeInHierarchy || l.intensity <= 0.0f || l.range <= 0.0f) return;
        const float outer = std::clamp(l.outerAngle, 0.001f, math::radians(89.0f));
        const float inner = std::clamp(l.innerAngle, 0.0f, outer - 0.0005f);
        gi::BakeLight b;
        b.type = gi::BakeLight::Type::Spot;
        b.position = w.matrix.translation();
        b.direction = math::normalize(w.matrix.transformVector({0, 0, -1}));
        b.color = linear(l.color) * l.intensity;
        b.range = l.range;
        b.cosOuter = std::cos(outer);
        b.cosInner = std::cos(inner);
        s.lights.push_back(b);
    });
    // Sky: the same choices as the renderer's ambient (Renderer::renderView).
    EnvironmentComponent env;
    bool found = false;
    reg.view<EnvironmentComponent>().each([&](ecs::Entity e, EnvironmentComponent& c) {
        if (!found && scene.isActiveInHierarchy(e)) env = c, found = true;
    });
    const EnvironmentAsset* image = nullptr;
    if (env.sky == SkyMode::Image && environments) {
        image = environments->get(env.skyTexture);
        if (image && image->state != AssetState::Ready) image = nullptr;
    }
    s.skyIntensity = env.ambientIntensity;
    if (image) {
        // The environment's L2 irradiance (shader agrEnvIrradiance), reduced to L1 and turned
        // from image space to world space (the image is rotated by skyRotation around Y).
        const float k0 = 0.282095f, k1 = 0.488603f;
        const Vec3 bx = image->sh[3] * k1, by = image->sh[1] * k1, bz = image->sh[2] * k1;
        const float c = std::cos(env.skyRotation), sn = std::sin(env.skyRotation);
        // n_image = (c n.x - s n.z, n.y, s n.x + c n.z) => world coefficients:
        s.useSkySH = true;
        s.skySH[0] = image->sh[0] * k0;
        s.skySH[1] = bx * c + bz * sn;
        s.skySH[2] = by;
        s.skySH[3] = bz * c - bx * sn;
        s.skyIntensity = env.ambientIntensity * std::max(env.skyIntensity, 0.0f);
    } else if (env.sky == SkyMode::Gradient || env.sky == SkyMode::Image) {
        s.gradient = true;
        s.sky = linear(env.skyColor);
        s.ground = linear(env.groundColor);
    } else {
        s.ambient = linear(env.ambientColor);
    }
    return in;
}

Vec3 GIVolumes::textureAverage(const std::string& uri) {
    if (uri.empty()) return Vec3{1.0f};
    {
        std::lock_guard lock(m_cacheMutex);
        if (auto it = m_textureAverages.find(uri); it != m_textureAverages.end()) return it->second;
    }
    Vec3 avg{1.0f};
    if (auto bytes = m_vfs.readBytes(uri)) {
        if (auto img = decodeImage(bytes.value(), uri); img && img.value().width > 0) {
            const Image& im = img.value();
            Vec3 sum{0.0f};
            usize n = 0;
            const usize stride = std::max<usize>(1, (static_cast<usize>(im.width) * im.height) / 65536);  // sample at most ~64k texels
            for (usize i = 0; i < static_cast<usize>(im.width) * im.height; i += stride) {
                const u8* p = &im.pixels[i * 4];
                sum += detail::srgbToLinear(Vec4(p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, 1.0f));
                ++n;
            }
            if (n) avg = sum / static_cast<float>(n);
        }
    }
    std::lock_guard lock(m_cacheMutex);
    m_textureAverages[uri] = avg;
    return avg;
}

gi::BakeScene GIVolumes::buildScene(const Inputs& in) {
    gi::BakeScene s = in.sky;
    auto addMaterial = [&](Vec3 albedo, Vec3 emissive) {
        s.materials.push_back({math::min(math::max(albedo, Vec3{0.0f}), Vec3{0.98f}), emissive});  // no surface reflects all the light
        return static_cast<u32>(s.materials.size() - 1);
    };
    auto materialOf = [&](const MaterialData& m, Vec3 tint) {
        const Vec3 base = linear(m.baseColor) * textureAverage(m.baseColorTexture);
        const Vec3 emissive = linear(m.emissive) * m.emissiveIntensity;
        return addMaterial(Vec3{base.x * tint.x, base.y * tint.y, base.z * tint.z}, emissive);
    };
    auto addMesh = [&](const ModelMesh& mesh, const Mat4& world, const std::vector<u32>& submeshMaterial, u32 fallback,
                       const std::vector<ModelSubmesh>& submeshes) {
        auto tri = [&](u32 i0, u32 material) {
            for (u32 k = 0; k + 2 < 3 * 1; k += 3) (void)k;
            const Vec3 a = world.transformPoint(mesh.vertices[mesh.indices[i0]].position);
            const Vec3 b = world.transformPoint(mesh.vertices[mesh.indices[i0 + 1]].position);
            const Vec3 c = world.transformPoint(mesh.vertices[mesh.indices[i0 + 2]].position);
            s.addTriangle(a, b, c, material);
        };
        // Negative scale flips the winding: keep front faces outward.
        const bool flip = math::dot(math::cross(world.transformVector({1, 0, 0}), world.transformVector({0, 1, 0})), world.transformVector({0, 0, 1})) < 0.0f;
        auto emit = [&](u32 first, u32 count, u32 material) {
            for (u32 i = first; i + 2 < first + count + 0 && i + 2 < mesh.indices.size(); i += 3) {
                if (mesh.indices[i] >= mesh.vertices.size() || mesh.indices[i + 1] >= mesh.vertices.size() || mesh.indices[i + 2] >= mesh.vertices.size()) continue;
                if (!flip) {
                    tri(i, material);
                } else {
                    const Vec3 a = world.transformPoint(mesh.vertices[mesh.indices[i]].position);
                    const Vec3 b = world.transformPoint(mesh.vertices[mesh.indices[i + 1]].position);
                    const Vec3 c = world.transformPoint(mesh.vertices[mesh.indices[i + 2]].position);
                    s.addTriangle(a, c, b, material);
                }
            }
        };
        if (submeshes.empty()) {
            emit(0, static_cast<u32>(mesh.indices.size()), fallback);
            return;
        }
        for (usize k = 0; k < submeshes.size(); ++k) emit(submeshes[k].firstIndex, submeshes[k].indexCount, k < submeshMaterial.size() ? submeshMaterial[k] : fallback);
    };

    std::unordered_map<std::string, std::shared_ptr<ModelData>> models;
    for (const Inputs::Mesh& m : in.meshes) {
        if (m.model.empty()) {
            const MeshData mesh = makePrimitive(m.primitive);
            MaterialData md;
            md.baseColorTexture = m.texture;
            const u32 mat = m.material ? materialOf(*m.material, m.tint) : materialOf(md, m.tint);
            addMesh(mesh, m.world, {}, mat, mesh.submeshes);
            continue;
        }
        auto& data = models[m.model];
        if (!data) {
            auto r = importModel(m_vfs, m.model);
            data = r ? std::make_shared<ModelData>(std::move(r.value())) : std::make_shared<ModelData>();
        }
        if (m.meshIndex < 0 || static_cast<usize>(m.meshIndex) >= data->meshes.size()) continue;
        const ModelMesh& mesh = data->meshes[static_cast<usize>(m.meshIndex)];
        std::vector<u32> subMaterials;
        const u32 fallback = m.material ? materialOf(*m.material, m.tint) : materialOf(MaterialData{}, m.tint);
        for (const ModelSubmesh& sm : mesh.submeshes) {
            if (m.material || sm.material < 0 || static_cast<usize>(sm.material) >= data->materials.size()) subMaterials.push_back(fallback);
            else subMaterials.push_back(materialOf(data->materials[static_cast<usize>(sm.material)], m.tint));
        }
        addMesh(mesh, m.world, subMaterials, fallback, mesh.submeshes);
    }
    for (const Inputs::Terrain& t : in.terrains) {
        const TerrainComponent& td = t.data;
        const i32 res = static_cast<i32>(terrain::resolution(td));
        // Average colour of the layers, weighted by how much of the terrain each covers.
        float cover[4] = {td.splat.empty() ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
        for (i32 v : td.splat)
            for (u32 l = 0; l < 4; ++l) cover[l] += static_cast<float>((static_cast<u32>(v) >> (8 * l)) & 255u);
        const float total = std::max(cover[0] + cover[1] + cover[2] + cover[3], 1e-6f);
        const std::string* layers[4] = {&td.layer0, &td.layer1, &td.layer2, &td.layer3};
        const float w[4] = {cover[0] / total, cover[1] / total, cover[2] / total, cover[3] / total};
        Vec3 albedo{0.0f};
        for (u32 l = 0; l < 4; ++l)
            if (w[l] > 0.0f) albedo += (layers[l]->empty() ? Vec3{0.35f, 0.4f, 0.3f} : textureAverage(*layers[l])) * w[l];
        const u32 mat = addMaterial(albedo, Vec3{0.0f});
        const i32 step = std::max(1, (res - 1) / 128);  // at most 128 x 128 quads per terrain
        for (i32 z = 0; z + step < res; z += step)
            for (i32 x = 0; x + step < res; x += step) {
                const Vec3 a = t.world.transformPoint(terrain::vertex(td, x, z)), b = t.world.transformPoint(terrain::vertex(td, x + step, z));
                const Vec3 c = t.world.transformPoint(terrain::vertex(td, x + step, z + step)), d = t.world.transformPoint(terrain::vertex(td, x, z + step));
                // Counter-clockwise seen from above (normal +Y).
                s.addTriangle(a, d, c, mat);
                s.addTriangle(a, c, b, mat);
            }
    }
    return s;
}

// --------------------------------------------------------------------------------------- jobs

struct GIVolumes::Job {
    std::thread thread;
    std::atomic<bool> cancel{false}, done{false};
    ecs::Entity entity;
    u64 volumeHash = 0, sceneHash = 0;
    float intensity = 1.0f, normalBias = 0.25f;
    gi::ProbeGrid grid;
    math::Aabb box;
    float milliseconds = 0.0f;
    i32 triangles = 0;
};

GIVolumes::GIVolumes(VirtualFileSystem& vfs, JobSystem* jobs, ModelLibrary* models, MaterialLibrary* materials, EnvironmentLibrary* environments)
    : m_vfs(vfs), m_jobs(jobs), m_models(models), m_materials(materials), m_environments(environments) {}

GIVolumes::~GIVolumes() { clear(); }

void GIVolumes::clear() {
    if (m_job) {
        m_job->cancel = true;
        if (m_job->thread.joinable()) m_job->thread.join();
        m_job.reset();
    }
    m_states.clear();
    m_packed.clear();
    m_packedEntity.clear();
}

void GIVolumes::waitIdle() {
    if (m_job && m_job->thread.joinable()) m_job->thread.join();
}

void GIVolumes::startBake(Scene& scene, VolumeState& state, u64 volumeHash, u64 sceneHash) {
    auto& reg = scene.registry();
    GIVolumeComponent& v = reg.get<GIVolumeComponent>(state.entity);
    const Mat4& world = reg.get<WorldTransformComponent>(state.entity).matrix;
    i32 nx = v.probesX, ny = v.probesY, nz = v.probesZ;
    fitProbeCounts(nx, ny, nz);
    gi::BakeSettings settings;
    const math::Aabb box = volumeBox(v, world);
    settings.min = box.min;
    settings.max = box.max;
    settings.nx = static_cast<u32>(nx), settings.ny = static_cast<u32>(ny), settings.nz = static_cast<u32>(nz);
    settings.rays = static_cast<u32>(std::clamp(v.raysPerProbe, 32, 2048));
    settings.bounces = static_cast<u32>(std::clamp(v.bounces, 1, 4));
    settings.seed = volumeHash;

    auto job = std::make_unique<Job>();
    job->entity = state.entity;
    job->volumeHash = volumeHash;
    job->sceneHash = sceneHash;
    job->intensity = v.intensity;
    job->normalBias = v.normalBias;
    job->box = box;
    std::shared_ptr<Inputs> inputs = gather(scene, m_materials, m_environments);
    Job* j = job.get();
    job->thread = std::thread([this, j, inputs, settings] {
        const auto t0 = std::chrono::steady_clock::now();
        const gi::BakeScene bakeScene = buildScene(*inputs);
        j->triangles = static_cast<i32>(bakeScene.triangleCount());
        // Own worker threads: the engine's job system stays free for loading and the frame.
        const u32 workers = std::max(1u, std::thread::hardware_concurrency() > 2 ? std::thread::hardware_concurrency() - 1 : 1u);
        gi::ParallelFor parallel = [workers](u32 count, const std::function<void(u32, u32)>& fn) {
            std::atomic<u32> next{0};
            auto run = [&] {
                for (;;) {
                    const u32 b = next.fetch_add(4);
                    if (b >= count) return;
                    fn(b, std::min(count, b + 4));
                }
            };
            std::vector<std::thread> pool;
            for (u32 i = 1; i < workers; ++i) pool.emplace_back(run);
            run();
            for (std::thread& t : pool) t.join();
        };
        j->grid = gi::bake(bakeScene, settings, parallel, &j->cancel);
        j->milliseconds = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
        j->done = true;
    });
    v.baking = true;
    m_job = std::move(job);
}

void GIVolumes::finishBake(Scene& scene) {
    if (!m_job || !m_job->done) return;
    if (m_job->thread.joinable()) m_job->thread.join();
    std::unique_ptr<Job> job = std::move(m_job);
    auto& reg = scene.registry();
    if (!reg.valid(job->entity) || !reg.has<GIVolumeComponent>(job->entity) || job->grid.empty()) return;
    GIVolumeComponent& v = reg.get<GIVolumeComponent>(job->entity);
    v.baking = false;
    GIPackedVolume packed;
    packed.box = job->box;
    if (!packProbeGrid(job->grid, job->intensity, job->normalBias, packed.data)) {
        AGR_LOG_ERROR("Render", "GIVolume3D: {} probes do not fit the shader's {}", job->grid.probes.size(), detail::kMaxGIProbes);
        return;
    }
    i32 buried = 0;
    for (const gi::Probe& p : job->grid.probes) buried += p.valid ? 0 : 1;
    v.baked = true;
    v.bakeMilliseconds = job->milliseconds;
    v.bakedProbes = static_cast<i32>(job->grid.probes.size());
    v.buriedProbes = buried;
    v.bakedTriangles = job->triangles;
    const u32 id = job->entity.index;
    auto it = std::find(m_packedEntity.begin(), m_packedEntity.end(), id);
    if (it == m_packedEntity.end()) {
        m_packedEntity.push_back(id);
        m_packed.push_back(std::move(packed));
    } else {
        m_packed[static_cast<usize>(it - m_packedEntity.begin())] = std::move(packed);
    }
    for (VolumeState& s : m_states)
        if (s.entity == job->entity) {
            s.bakedVolumeHash = job->volumeHash;
            s.bakedSceneHash = job->sceneHash;
            s.everBaked = true;
        }
    AGR_LOG_INFO("Render", "GI baked: {} probes ({} buried), {} triangles, {:.0f} ms", v.bakedProbes, buried, job->triangles, job->milliseconds);
}

void GIVolumes::update(Scene& scene, f64 deltaSeconds) {
    finishBake(scene);
    auto& reg = scene.registry();
    for (VolumeState& s : m_states) s.seen = false;
    bool any = false;
    reg.view<GIVolumeComponent, WorldTransformComponent>().each([&](ecs::Entity e, GIVolumeComponent& v, WorldTransformComponent& w) {
        if (!v.enabled || !w.activeInHierarchy) return;
        any = true;
        auto it = std::find_if(m_states.begin(), m_states.end(), [&](const VolumeState& s) { return s.entity == e; });
        if (it == m_states.end()) {
            m_states.push_back({});
            it = m_states.end() - 1;
            it->entity = e;
        }
        it->seen = true;
        const u64 vh = volumeHashOf(v, w.matrix);
        it->stillFor = vh == it->volumeHash ? it->stillFor + deltaSeconds : 0.0;
        it->volumeHash = vh;
        v.baking = m_job && m_job->entity == e;
    });
    // Volumes gone or disabled: drop their grids.
    for (usize i = m_states.size(); i-- > 0;) {
        if (m_states[i].seen) continue;
        const u32 id = m_states[i].entity.index;
        if (auto it = std::find(m_packedEntity.begin(), m_packedEntity.end(), id); it != m_packedEntity.end()) {
            m_packed.erase(m_packed.begin() + (it - m_packedEntity.begin()));
            m_packedEntity.erase(it);
        }
        if (m_job && m_job->entity == m_states[i].entity) m_job->cancel = true;
        m_states.erase(m_states.begin() + static_cast<std::ptrdiff_t>(i));
    }
    if (!any || m_job) return;
    const u64 sh = sceneHashOf(scene, m_models, m_environments);
    for (VolumeState& s : m_states) {
        const GIVolumeComponent& v = reg.get<GIVolumeComponent>(s.entity);
        if (s.sceneHash != sh) {
            s.sceneHash = sh;
            s.stillFor = 0.0;
        }
        const bool volumeChanged = s.volumeHash != s.bakedVolumeHash;
        const bool sceneChanged = s.sceneHash != s.bakedSceneHash;
        bool due = !s.everBaked || m_forceRebake;
        if (!due && volumeChanged) due = s.stillFor >= v.rebakeDelay;
        if (!due && sceneChanged && v.update == GIUpdate::Automatic) due = s.stillFor >= v.rebakeDelay;
        if (!due) continue;
        startBake(scene, s, s.volumeHash, s.sceneHash);
        break;  // one bake at a time
    }
    m_forceRebake = false;
}

} // namespace agr
