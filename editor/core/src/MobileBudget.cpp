#include "agr/editor/MobileBudget.hpp"

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>

#include "agr/assets/Image.hpp"
#include "agr/editor/Project.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/render/Renderer.hpp"
#include "agr/scene/Scene.hpp"
#include "agr/scene/SceneSerializer.hpp"
#include "agr/script/ScriptComponent.hpp"

namespace agr::editor {

namespace fs = std::filesystem;
using Sev = MobileBudgetIssue::Severity;

namespace {

std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool isImage(const std::string& uri) {
    std::string ext = fs::path(uri).extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    static const std::set<std::string> exts{".png", ".jpg", ".jpeg", ".tga", ".bmp", ".psd", ".gif", ".hdr", ".webp", ".svg"};
    return exts.count(ext) > 0;
}

/// "assets://..." URIs in a text (scene JSON, material).
void collectUris(const std::string& text, std::set<std::string>& out) {
    static const std::string prefix = "assets://";
    for (usize at = text.find(prefix); at != std::string::npos; at = text.find(prefix, at + prefix.size())) {
        usize end = at + prefix.size();
        while (end < text.size() && text[end] != '"' && text[end] != '\'' && text[end] != '\n' && text[end] != ' ' && text[end] != '\\') ++end;
        out.insert(text.substr(at, end - at));
    }
}

std::string mb(double bytes) {
    std::ostringstream ss;
    ss.precision(bytes < 10.0 * 1048576.0 ? 2 : 0);
    ss << std::fixed << bytes / 1048576.0 << " Mo";
    return ss.str();
}

} // namespace

MobileBudgetReport analyzeMobileBudget(const Scene& scene, const Project& project, const RenderStats* stats, const MobileBudgetLimits& L) {
    MobileBudgetReport r;
    auto& reg = const_cast<Scene&>(scene).registry();  // views need a mutable registry; nothing is changed
    auto issue = [&](Sev sev, std::string cat, std::string msg, std::string advice, Uuid e = {}, std::string asset = {}) {
        r.issues.push_back({sev, std::move(cat), std::move(msg), std::move(advice), e, std::move(asset)});
    };

    // ---- Lights and shadows
    u32 local = 0, shadowed = 0;
    reg.view<PointLightComponent>().each([&](ecs::Entity e, const PointLightComponent& l) {
        ++local;
        if (l.castShadows) {
            ++shadowed;
            issue(Sev::Warning, "Ombres", "« " + scene.nameOf(e) + " » : lumière ponctuelle avec ombres (6 vues d'ombre par image)",
                  "Désactivez castShadows ou utilisez un projecteur (SpotLight, 1 vue) ou des ombres pré-calculées dans les textures.", scene.uuidOf(e));
        }
    });
    reg.view<SpotLightComponent>().each([&](ecs::Entity, const SpotLightComponent& l) {
        ++local;
        shadowed += l.castShadows ? 1 : 0;
    });
    r.metrics.push_back({"Lumières locales", static_cast<double>(local), static_cast<double>(L.localLights), ""});
    if (local > L.localLights)
        issue(local > L.localLights * 2 ? Sev::Critical : Sev::Warning, "Lumières",
              std::to_string(local) + " lumières ponctuelles / projecteurs (budget " + std::to_string(L.localLights) + ")",
              "Chaque pixel éclairé paie chaque lumière proche : gardez les lumières importantes, remplacez les autres par des matériaux émissifs.");
    if (shadowed > L.shadowedLights)
        issue(Sev::Warning, "Ombres", std::to_string(shadowed) + " lumières locales avec ombres (budget " + std::to_string(L.shadowedLights) + ")",
              "Une seule lumière locale avec ombres suffit souvent ; le soleil garde les siennes.");

    // ---- Post-processing on the cameras
    reg.view<PostProcessComponent>().each([&](ecs::Entity e, const PostProcessComponent& p) {
        const Uuid id = scene.uuidOf(e);
        const std::string who = "« " + scene.nameOf(e) + " » : ";
        if (p.screenSpaceReflections)
            issue(Sev::Critical, "Post-traitement", who + "réflexions en espace écran (SSR)", "Très coûteuses sur mobile : préférez une sonde de réflexion (ReflectionProbe).", id);
        if (p.ambientOcclusion)
            issue(Sev::Warning, "Post-traitement", who + "occlusion ambiante (SSAO)", "Désactivée automatiquement par les profils Low / Ultra Mobile ; pour tous les téléphones, mettez-la dans les textures (AO).", id);
        if (p.temporalAA)
            issue(Sev::Warning, "Post-traitement", who + "anti-crénelage temporel (TAA)", "FXAA coûte bien moins cher sur mobile.", id);
        if (p.depthOfField)
            issue(Sev::Warning, "Post-traitement", who + "profondeur de champ", "Réservez-la aux cinématiques.", id);
        if (p.motionBlur) issue(Sev::Warning, "Post-traitement", who + "flou de mouvement", "Peu utile à 60 images/s sur un petit écran.", id);
        if (p.lightShafts) issue(Sev::Info, "Post-traitement", who + "rayons de soleil", "Coût moyen : à garder si l'effet compte.", id);
    });

    // ---- Particles
    u32 particles = 0;
    reg.view<ParticleEmitter2DComponent>().each([&](ecs::Entity, const ParticleEmitter2DComponent& p) { particles += p.maxParticles; });
    reg.view<ParticleEmitter3DComponent>().each([&](ecs::Entity, const ParticleEmitter3DComponent& p) { particles += p.maxParticles; });
    r.metrics.push_back({"Particules (max)", static_cast<double>(particles), static_cast<double>(L.particles), ""});
    if (particles > L.particles)
        issue(Sev::Warning, "Particules", std::to_string(particles) + " particules au maximum (budget " + std::to_string(L.particles) + ")",
              "Baissez maxParticles : la transparence superposée coûte cher en remplissage sur mobile.");

    // ---- Scripts
    u32 scripts = 0;
    reg.view<ScriptComponent>().each([&](ecs::Entity, const ScriptComponent& s) { scripts += !s.script.empty() && s.enabled ? 1 : 0; });
    r.metrics.push_back({"Scripts actifs", static_cast<double>(scripts), static_cast<double>(L.updateScripts), ""});
    if (scripts > L.updateScripts)
        issue(Sev::Warning, "Scripts", std::to_string(scripts) + " entités avec script", "Regroupez la logique répétée (un gestionnaire pour 100 ennemis) ou utilisez agr.every au lieu de onUpdate.");

    // ---- Textures referenced by the scene (directly or through materials)
    std::set<std::string> uris;
    collectUris(SceneSerializer::toString(scene, 0), uris);
    const fs::path assets = project.assetsDirectory();
    std::set<std::string> second;
    for (const std::string& u : uris) {
        const std::string ext = fs::path(u).extension().string();
        if (ext == ".agrmat" || ext == ".agrsheet" || ext == ".agrparticle") collectUris(readFile(assets / u.substr(9)), second);
    }
    uris.insert(second.begin(), second.end());
    const bool compressed = project.settings().targetAndroid && project.settings().exportSettings.compressTextures;
    double textureBytes = 0.0;
    for (const std::string& u : uris) {
        if (!isImage(u)) continue;
        const fs::path file = assets / u.substr(9);
        const std::string bytes = readFile(file);
        if (bytes.empty()) continue;
        auto size = imageSize(std::span<const u8>(reinterpret_cast<const u8*>(bytes.data()), bytes.size()), u);
        if (!size) continue;
        const double pixels = static_cast<double>(size.value().width) * size.value().height;
        textureBytes += pixels * (compressed ? 1.0 : 4.0) * 4.0 / 3.0;  // + mip chain
        const u32 side = std::max(size.value().width, size.value().height);
        if (side > L.maxTextureSide)
            issue(side >= L.maxTextureSide * 2 ? Sev::Critical : Sev::Warning, "Textures",
                  u + " : " + std::to_string(size.value().width) + " x " + std::to_string(size.value().height) + " pixels",
                  "Au-delà de " + std::to_string(L.maxTextureSide) + " pixels, réduisez l'image (moitié = 4 fois moins de mémoire).", {}, u);
        if (compressed && (size.value().width % 4 || size.value().height % 4))
            issue(Sev::Info, "Textures", u + " : dimensions non multiples de 4", "La compression ETC2 travaille par blocs de 4 x 4 : l'image est complétée.", {}, u);
    }
    r.metrics.push_back({"Mémoire des textures", textureBytes / 1048576.0, static_cast<double>(L.textureMemoryMB), "Mo"});
    if (textureBytes > static_cast<double>(L.textureMemoryMB) * 1048576.0)
        issue(Sev::Critical, "Textures", "Textures de la scène : " + mb(textureBytes) + " (budget " + std::to_string(L.textureMemoryMB) + " Mo)",
              compressed ? "Réduisez les plus grandes images ou partagez des atlas." : "Activez la compression des textures Android (Exporter > réglages) : 4 fois moins de mémoire.");
    if (project.settings().targetAndroid && !project.settings().exportSettings.compressTextures)
        issue(Sev::Warning, "Export", "Compression des textures Android désactivée", "Activez-la dans les réglages d'export : ETC2, 4 fois moins de mémoire GPU.");

    // ---- Measured on the last rendered frame
    if (stats) {
        r.metrics.push_back({"Appels de dessin", static_cast<double>(stats->drawCalls), static_cast<double>(L.drawCalls), ""});
        r.metrics.push_back({"Triangles", static_cast<double>(stats->triangles), static_cast<double>(L.triangles), ""});
        if (stats->drawCalls > L.drawCalls)
            issue(stats->drawCalls > L.drawCalls * 2 ? Sev::Critical : Sev::Warning, "Rendu",
                  std::to_string(stats->drawCalls) + " appels de dessin (budget " + std::to_string(L.drawCalls) + ")",
                  "Partagez les matériaux (l'instanciation regroupe les objets identiques), fusionnez les petits objets statiques, utilisez des atlas de sprites.");
        if (stats->triangles > L.triangles)
            issue(stats->triangles > L.triangles * 2 ? Sev::Critical : Sev::Warning, "Rendu",
                  std::to_string(stats->triangles) + " triangles (budget " + std::to_string(L.triangles) + ")",
                  "Gardez le LOD automatique actif (lodBias), ajoutez une portée de visibilité aux détails et des occulteurs (Occluder).");
    } else {
        r.metrics.push_back({"Appels de dessin", 0, static_cast<double>(L.drawCalls), "", false});
        r.metrics.push_back({"Triangles", 0, static_cast<double>(L.triangles), "", false});
    }

    // ---- Score: each critical issue costs 20, each warning 8, each info 1.
    for (const auto& i : r.issues) r.score -= i.severity == Sev::Critical ? 20 : i.severity == Sev::Warning ? 8 : 1;
    r.score = std::clamp(r.score, 0, 100);
    std::stable_sort(r.issues.begin(), r.issues.end(), [](const auto& a, const auto& b) { return a.severity > b.severity; });
    return r;
}

} // namespace agr::editor
