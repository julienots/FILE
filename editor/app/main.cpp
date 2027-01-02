// AGR Editor — entry point.
//
// Usage: agr_editor [PROJECT_DIR] [--vulkan | --opengl | --gles] [--validation]
//                   [--smoke-test DIR] [--hub-screenshot FILE.png]
#include "agr/core/StreamText.hpp"
#include <cstdlib>
#include <cstdio>
#include "agr/editor/Production.hpp"
#include <cstring>
#include <filesystem>
#include <string>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <fstream>

#include "agr/core/Platform.hpp"
#include "agr/editor/PackageRepository.hpp"
#include "agr/script/ScriptEngine.hpp"
#include "agr/editor/ApiReference.hpp"
#include "agr/assets/ShaderGraph.hpp"
#include "agr/editor/ui/EditorApp.hpp"
#include "agr/editor/ui/BlenderImport.hpp"
#include "agr/platform/SdlPlatform.hpp"
#include "agr/animation/AnimationPlugin.hpp"
#include "agr/audio/AudioPlugin.hpp"
#include "agr/net/NetPlugin.hpp"
#include "agr/navigation/NavigationPlugin.hpp"
#include "agr/physics2d/Physics2DPlugin.hpp"
#include "agr/physics3d/Physics3DPlugin.hpp"
#include "agr/render/RenderPlugin.hpp"
#include "agr/script/ScriptPlugin.hpp"
#include "agr/ui/UIPlugin.hpp"
#include "agr/runtime/Engine.hpp"
#include "agr/editor/AndroidExport.hpp"
#include "agr/editor/GameExport.hpp"
#include "agr/editor/SceneTemplates.hpp"

namespace {

/// Command-line tasks without a window (continuous integration, scripts):
///   agr_editor --create-project DIR [--template showcase2d|showcase3d|empty2d|empty25d|empty3d|duel|rpg3d|platformer|rpg2d|towerdefense|cards|farm|idle|tycoon|survival|strategy|racing|arena|adventure25d|ombreval] [--name NAME]
///   agr_editor --project DIR --export web|web-zip|desktop|windows|server|windows-server|android-apk|android-release-apk|android-aab --output DIR
///   agr_editor --project DIR --export patch --base OLD.agrpak --output PATCH.agrpak
///   agr_editor --import-blend FILE.blend --output EXISTING_DIRECTORY
///   agr_editor --compile-shader-graph FILE.agrshadergraph   (writes the .agrshader next to it)
///   agr_editor --compress-textures FOLDER                   (images -> ETC2 KTX in place, as the Android export)
///   agr_editor --api-reference OUT.md                      (components and Lua API, from the engine)
///   agr_editor --package-index FOLDER [--name TITLE]        (index.json to publish a folder of .agrpkg)
///   agr_editor --project DIR --install-package NAME --repository URL
///   agr_editor --project DIR --create-package NAME --include a,b [--version V] [--depends x,y] --output F.agrpkg
///   agr_editor --project DIR --export android-apk --deploy [--device SERIAL]  (install and start on a phone)
///   agr_editor --list-devices                               (Android devices seen by adb)
///   agr_editor --project DIR --preset NAME [--output DIR]     (an export preset; --list-presets to see them)
///   (release builds read the keystore passwords from AGR_STORE_PASSWORD / AGR_KEY_PASSWORD)
/// Returns -1 when no command-line task was given (the editor opens).
[[maybe_unused]] int runCommandLine(int argc, char** argv, const std::filesystem::path& exeDir) {  // desktop only
    using namespace agr;
    using namespace agr::editor;
    namespace fs = std::filesystem;
    std::string create, tmplName = "showcase2d", name, projectDir, exportKind, output, basePack, indexFolder, installName, repository, apiOut, graphFile, description, author, compressFolder, packageName, includes, version = "1.0.0", depends, device;
    bool deploy = false, listDevices = false, listPresets = false;
    std::string presetName, blendFile;
    bool importBlender = false, bake = false;
    std::string sourceMesh, sun = "0.5,1,0.3", size = "256";
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
        if (a == "--create-project") create = next();
        else if (a == "--bake-lightmap") { bake = true; sourceMesh = next(); }
        else if (a == "--sun") sun = next();
        else if (a == "--resolution") size = next();
        else if (a == "--import-blend") {
            importBlender = true;
            blendFile = next();
        }
        else if (a == "--template") tmplName = next();
        else if (a == "--name") name = next();
        else if (a == "--project") projectDir = next();
        else if (a == "--export") exportKind = next();
        else if (a == "--deploy") deploy = true;
        else if (a == "--device") device = next();
        else if (a == "--list-devices") listDevices = true;
        else if (a == "--preset") presetName = next();
        else if (a == "--list-presets") listPresets = true;
        else if (a == "--output") output = next();
        else if (a == "--base") basePack = next();
        else if (a == "--package-index") indexFolder = next();
        else if (a == "--api-reference") apiOut = next();
        else if (a == "--compile-shader-graph") graphFile = next();
        else if (a == "--compress-textures") compressFolder = next();
        else if (a == "--description") description = next();
        else if (a == "--author") author = next();
        else if (a == "--install-package") installName = next();
        else if (a == "--repository") repository = next();
        else if (a == "--create-package") packageName = next();
        else if (a == "--include") includes = next();
        else if (a == "--version") version = next();
        else if (a == "--depends") depends = next();
    }
    if (!bake && !importBlender && create.empty() && exportKind.empty() && indexFolder.empty() && installName.empty() && packageName.empty() && apiOut.empty() && graphFile.empty() && compressFolder.empty() && !listDevices && presetName.empty() && !listPresets) return -1;
    Log::addSink(std::make_shared<ConsoleSink>());
    if (bake) {
        math::Vec3 dir{};
        char trailing = 0;
        unsigned resolution = 0;
        if (sourceMesh.empty() || output.empty() || std::sscanf(sun.c_str(), "%f,%f,%f%c", &dir.x, &dir.y, &dir.z, &trailing) != 3 ||
            std::sscanf(size.c_str(), "%u%c", &resolution, &trailing) != 1) {
            AGR_LOG_ERROR("Editor", "Usage: --bake-lightmap FILE.obj --output FILE.png [--resolution 256] [--sun 0.5,1,0.3]");
            return 1;
        }
        auto result = bakeLightmap(sourceMesh, output, resolution, dir);
        if (!result) AGR_LOG_ERROR("Lightmap", "{}", result.error().message);
        return result ? 0 : 1;
    }
    if (importBlender) {
        if (blendFile.empty() || output.empty()) {
            AGR_LOG_ERROR("Editor", "Usage: agr_editor --import-blend FILE.blend --output EXISTING_DIRECTORY");
            return 1;
        }
        auto result = importBlend(blendFile, output);
        if (!result) {
            AGR_LOG_ERROR("Editor", "{}", result.error().message);
            return 1;
        }
        AGR_LOG_INFO("Editor", "Blender: {}", result.value().string());
        return 0;
    }
    if (!compressFolder.empty()) {
        u64 saved = 0;
        const u32 n = compressTexturesInFolder(compressFolder, "fonts/**", &saved);
        AGR_LOG_INFO("Editor", "{} image(s) converted to ETC2 ({:.1f} MB of GPU memory saved)", n, static_cast<double>(saved) / (1024.0 * 1024.0));
        return 0;
    }
    if (!graphFile.empty()) {
        std::ifstream in(graphFile, std::ios::binary);
        const std::string text = agr::readStreamText(in);
        auto graph = ShaderGraph::fromJson(text);
        if (!graph) {
            AGR_LOG_ERROR("Editor", "{}: {}", graphFile, graph.error().message);
            return 1;
        }
        const auto result = compileShaderGraph(graph.value());
        for (const std::string& e : result.errors) AGR_LOG_ERROR("Editor", "{}: {}", graphFile, e);
        if (!result.ok()) return 1;
        const std::string out = shaderUriForGraph(graphFile);
        std::ofstream(out, std::ios::binary) << result.source;
        AGR_LOG_INFO("Editor", "shader written: {}", out);
        return 0;
    }
    if (!apiOut.empty()) {
        VirtualFileSystem vfs;
        ScriptEngine scripts(vfs);
        const std::string md = apiReferenceMarkdown(&scripts);
        std::ofstream out(apiOut, std::ios::binary);
        if (!out || !(out << md)) {
            AGR_LOG_ERROR("Editor", "cannot write {}", apiOut);
            return 1;
        }
        AGR_LOG_INFO("Editor", "API reference written: {} ({} KB)", apiOut, md.size() / 1024);
        return 0;
    }
    if (!indexFolder.empty()) {
        auto idx = writeRepositoryIndex(indexFolder, name.empty() ? std::string("AGR packages") : name);
        if (!idx) {
            AGR_LOG_ERROR("Packages", "{}", idx.error().message);
            return 1;
        }
        AGR_LOG_INFO("Packages", "index.json: {} package(s) in {}", idx.value().packages.size(), indexFolder);
        return 0;
    }
    auto split = [](const std::string& list) {
        std::vector<std::string> out;
        usize start = 0;
        while (start < list.size()) {
            usize end = list.find(',', start);
            if (end == std::string::npos) end = list.size();
            if (end > start) out.push_back(list.substr(start, end - start));
            start = end + 1;
        }
        return out;
    };
    if (!packageName.empty()) {
        auto project = Project::open(projectDir);
        if (!project) {
            AGR_LOG_ERROR("Editor", "{}", project.error().message);
            return 1;
        }
        PackageManifest m;
        m.name = packageName;
        m.version = version;
        m.dependencies = split(depends);
        m.description = description;
        m.author = author;
        const fs::path out = output.empty() ? fs::path(projectDir) / "packages" / (packageName + "-" + version + ".agrpkg") : fs::path(output);
        std::error_code ec;
        fs::create_directories(out.parent_path(), ec);
        auto written = writePackage(out, m, project.value().assetsDirectory(), split(includes));
        if (!written) {
            AGR_LOG_ERROR("Packages", "{}", written.error().message);
            return 1;
        }
        AGR_LOG_INFO("Packages", "{}: {} file(s)", out.string(), written.value().files.size());
        return 0;
    }
    if (!installName.empty()) {
        auto project = Project::open(projectDir);
        if (!project) {
            AGR_LOG_ERROR("Editor", "{}", project.error().message);
            return 1;
        }
        auto idx = fetchRepositoryIndex(repository);
        if (!idx) {
            AGR_LOG_ERROR("Packages", "{}", idx.error().message);
            return 1;
        }
        auto done = installFromRepository(installName, idx.value(), fs::path(projectDir) / "packages", project.value().assetsDirectory(), false);
        if (!done) {
            AGR_LOG_ERROR("Packages", "{}", done.error().message);
            return 1;
        }
        AGR_LOG_INFO("Packages", "installed: {} package(s)", done.value().size());
        return 0;
    }
    if (!create.empty()) {
        struct Named {
            const char* name;
            SceneTemplate tmpl;
            ProjectMode mode;
        };
        static const Named templates[] = {{"empty2d", SceneTemplate::Empty2D, ProjectMode::Mode2D},
                                          {"empty25d", SceneTemplate::Empty25D, ProjectMode::Mode25D},
                                          {"empty3d", SceneTemplate::Empty3D, ProjectMode::Mode3D},
                                          {"showcase2d", SceneTemplate::Showcase2D, ProjectMode::Mode2D},
                                          {"showcase3d", SceneTemplate::Showcase3D, ProjectMode::Mode3D},
                                          {"duel", SceneTemplate::GameArenaBattle, ProjectMode::Mode3D},
                                          {"rpg3d", SceneTemplate::GameRpg3D, ProjectMode::Mode3D},
                                          {"platformer", SceneTemplate::GamePlatformer, ProjectMode::Mode2D},
                                          {"rpg2d", SceneTemplate::GameRpg2D, ProjectMode::Mode2D},
                                          {"towerdefense", SceneTemplate::GameTowerDefense, ProjectMode::Mode2D},
                                          {"cards", SceneTemplate::GameCards, ProjectMode::Mode2D},
                                          {"farm", SceneTemplate::GameFarm, ProjectMode::Mode2D},
                                          {"idle", SceneTemplate::GameIdle, ProjectMode::Mode2D},
                                          {"tycoon", SceneTemplate::GameTycoon, ProjectMode::Mode2D},
                                          {"survival", SceneTemplate::GameSurvival, ProjectMode::Mode2D},
                                          {"strategy", SceneTemplate::GameStrategy, ProjectMode::Mode2D},
                                          {"racing", SceneTemplate::GameRacing, ProjectMode::Mode3D},
                                          {"arena", SceneTemplate::GameArena, ProjectMode::Mode2D},
                                          {"adventure25d", SceneTemplate::GameAdventure25D, ProjectMode::Mode25D},
                                          {"ombreval", SceneTemplate::GameActionRpg25D, ProjectMode::Mode25D}};
        const Named* chosen = nullptr;
        for (const Named& t : templates)
            if (tmplName == t.name) chosen = &t;
        if (!chosen) {
            AGR_LOG_ERROR("Editor", "unknown template '{}'", tmplName);
            return 2;
        }
        ProjectSettings settings;
        settings.name = name.empty() ? fs::path(create).filename().string() : name;
        settings.mode = templateMode(chosen->tmpl);
        auto project = Project::create(create, settings, chosen->tmpl, exeDir / "editor_resources" / "templates" / "assets");
        if (!project) {
            AGR_LOG_ERROR("Editor", "{}", project.error().message);
            return 1;
        }
        if (projectDir.empty()) projectDir = create;
    }
    if (listDevices) {
        auto devices = listAndroidDevices(findAndroidToolchain(exeDir));
        if (!devices) {
            AGR_LOG_ERROR("Android", "{}", devices.error().message);
            return 1;
        }
        for (const AndroidDevice& d : devices.value()) std::printf("%s\t%s\t%s\n", d.serial.c_str(), d.state.c_str(), d.model.c_str());
        if (exportKind.empty()) return 0;
    }
    if (listPresets || !presetName.empty()) {  // export presets of the project
        auto p = Project::open(projectDir);
        if (!p) {
            AGR_LOG_ERROR("Editor", "{}", p.error().message);
            return 1;
        }
        if (listPresets) {
            for (const ExportPreset& pr : p.value().settings().exportPresets) std::printf("%s\t%s\t%s\n", pr.name.c_str(), pr.target.c_str(), pr.output.c_str());
            if (presetName.empty()) return 0;
        }
        const auto& presets = p.value().settings().exportPresets;
        auto it = std::find_if(presets.begin(), presets.end(), [&](const ExportPreset& pr) { return pr.name == presetName; });
        if (it == presets.end()) {
            AGR_LOG_ERROR("Editor", "no export preset named '{}' (--list-presets)", presetName);
            return 1;
        }
        exportKind = it->target;
        if (output.empty() && !it->output.empty()) output = (fs::path(projectDir) / it->output).string();
    }
    if (exportKind.empty()) return 0;
    auto project = Project::open(projectDir);
    if (!project) {
        AGR_LOG_ERROR("Editor", "{}", project.error().message);
        return 1;
    }
    if (!presetName.empty())  // the preset's own settings for this export (the project file is not changed)
        for (const ExportPreset& pr : project.value().settings().exportPresets)
            if (pr.name == presetName) project.value().settings().exportSettings = pr.settings;
    if (exportKind == "web-zip") {
        const auto dest = output.empty() ? fs::path(projectDir) / "build" / "web.zip" : fs::path(output);
        if (fs::exists(dest)) {
            AGR_LOG_ERROR("Web", "Select a new Web ZIP filename");
            return 1;
        }
        auto zip = packageWeb2D(project.value(), exeDir / "editor_resources" / "web");
        if (!zip) {
            AGR_LOG_ERROR("Web", "{}", zip.error().message);
            return 1;
        }
        std::error_code ec;
        if (dest.has_parent_path()) fs::create_directories(dest.parent_path(), ec);
        std::ofstream out(dest, std::ios::binary);
        out.write(zip.value().data(), static_cast<std::streamsize>(zip.value().size()));
        out.close();
        if (!out) {
            AGR_LOG_ERROR("Web", "Cannot write {}", dest.string());
            return 1;
        }
        AGR_LOG_INFO("Web", "{}", dest.string());
        return 0;
    }
    if (output.empty()) output = (fs::path(projectDir) / "build" / exportKind).string();
    if (exportKind == "web") {
        auto result = exportWeb2D(project.value(), exeDir / "editor_resources" / "web", output);
        if (!result) AGR_LOG_ERROR("Web", "{}", result.error().message);
        else AGR_LOG_INFO("Web", "{}", (fs::path(output) / "index.html").string());
        return result ? 0 : 1;
    }
    Result<ExportReport> report = makeError(Error::Code::InvalidArgument,
                                            "unknown export '" + exportKind + "' (web, web-zip, desktop, windows, server, windows-server, patch, android-apk, android-release-apk, android-aab)");
#if defined(_WIN32)
    const fs::path player = exeDir / "agr_player.exe";
#else
    const fs::path player = exeDir / "agr_player";
#endif
    if (exportKind == "desktop") report = exportDesktop(project.value(), output, player);
    if (exportKind == "server") report = exportDedicatedServer(project.value(), output, player);
    if (exportKind == "windows-server") {
        const fs::path winPlayer = findWindowsPlayer(exeDir);
        report = winPlayer.empty() ? Result<ExportReport>(makeError(Error::Code::NotFound, "Windows player not found"))
                                   : exportDedicatedServer(project.value(), output, winPlayer);
    }
    if (exportKind == "patch")
        report = basePack.empty() ? Result<ExportReport>(makeError(Error::Code::InvalidArgument, "--export patch needs --base GAME_OR_PATCH.agrpak"))
                                  : exportPatch(project.value(), basePack, output);
    if (exportKind == "windows") {
        const fs::path winPlayer = findWindowsPlayer(exeDir);
        report = winPlayer.empty() ? Result<ExportReport>(makeError(Error::Code::NotFound, "Windows player not found (export_templates/windows-x64/agr_player.exe)"))
                                   : exportDesktop(project.value(), output, winPlayer);
    }
    if (exportKind.rfind("android", 0) == 0) {
        AndroidBuildOptions o;
        o.kind = exportKind == "android-aab" ? AndroidBuildKind::ReleaseBundle
                 : exportKind == "android-release-apk" ? AndroidBuildKind::ReleaseApk
                                                       : AndroidBuildKind::DebugApk;
        if (const char* p = std::getenv("AGR_STORE_PASSWORD")) o.storePassword = p;
        if (const char* p = std::getenv("AGR_KEY_PASSWORD")) o.keyPassword = p;
        const AndroidToolchain tools = findAndroidToolchain(exeDir);
        report = buildAndroid(project.value(), tools, output, o, [](const std::string& line) { std::printf("%s\n", line.c_str()); });
        if (report && deploy) {
            if (o.kind == AndroidBuildKind::ReleaseBundle) {
                AGR_LOG_ERROR("Android", "--deploy needs an APK (android-apk or android-release-apk), not an AAB");
                return 1;
            }
            const auto print = [](const std::string& line) { std::printf("%s\n", line.c_str()); };
            if (Status s = deployToAndroid(tools, report.value().output, gameManifest(project.value()).packageId, device, print); !s) {
                AGR_LOG_ERROR("Android", "{}", s.error().message);
                return 1;
            }
            AGR_LOG_INFO("Android", "running on the device; its log: {}", androidLogcatCommand(tools, device));
        }
    }
    if (!report) {
        AGR_LOG_ERROR("Export", "{}", report.error().message);
        return 1;
    }
    for (const std::string& w : report.value().warnings) AGR_LOG_WARN("Export", "{}", w);
    AGR_LOG_INFO("Export", "done: {}", report.value().output.string());
    return 0;
}

#if defined(AGR_PLATFORM_ANDROID)
/// The editor's resources (fonts, project templates) travel in the APK assets under
/// game/assets/editor_resources, listed in files.txt (first line: content version). The editor
/// works with real files: they are copied to internal storage once per version.
bool extractAndroidResources(const std::filesystem::path& dest) {
    namespace fs = std::filesystem;
    const std::string root = "game/assets/editor_resources/";
    size_t size = 0;
    void* data = SDL_LoadFile((root + "files.txt").c_str(), &size);
    if (!data) {
        SDL_Log("AGR editor: no packed resources (%s)", SDL_GetError());
        return fs::exists(dest / "fonts");
    }
    const std::string list(static_cast<const char*>(data), size);
    SDL_free(data);
    const std::size_t firstEnd = list.find('\n');
    const std::string version = list.substr(0, firstEnd);
    std::error_code ec;
    {
        std::ifstream stamp(dest / ".version");
        std::string current;
        std::getline(stamp, current);
        if (current == version && fs::exists(dest / "fonts", ec)) return true;
    }
    std::size_t pos = firstEnd == std::string::npos ? list.size() : firstEnd + 1, copied = 0;
    while (pos < list.size()) {
        std::size_t end = list.find('\n', pos);
        if (end == std::string::npos) end = list.size();
        const std::string rel = list.substr(pos, end - pos);
        pos = end + 1;
        if (rel.empty()) continue;
        void* bytes = SDL_LoadFile((root + rel).c_str(), &size);
        if (!bytes) {
            SDL_Log("AGR editor: missing packed resource %s", rel.c_str());
            continue;
        }
        const fs::path out = dest / rel;
        fs::create_directories(out.parent_path(), ec);
        std::ofstream(out, std::ios::binary).write(static_cast<const char*>(bytes), static_cast<std::streamsize>(size));
        SDL_free(bytes);
        ++copied;
    }
    std::ofstream(dest / ".version") << version << "\n";
    SDL_Log("AGR editor: %zu resource files extracted", copied);
    return copied > 0;
}
#endif

} // namespace

int main(int argc, char** argv) {
    using namespace agr;
    namespace fs = std::filesystem;
#if defined(AGR_PLATFORM_ANDROID)
    // Internal storage: resources extracted from the APK, projects, settings.
    fs::path exeDir;
    if (char* pref = SDL_GetPrefPath("Superessence Studio", "AGR Editor")) {
        exeDir = pref;
        SDL_free(pref);
    }
    if (!extractAndroidResources(exeDir / "editor_resources")) SDL_Log("AGR editor: resources could not be prepared");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    (void)argc;
    (void)argv;
#else
    const fs::path exeDir = fs::path(argc > 0 ? argv[0] : ".").parent_path();
    if (const int code = runCommandLine(argc, argv, exeDir); code >= 0) return code;
#endif

    EngineConfig config;
    config.appName = "AGR Editor";
    config.window.title = "AGR ENGINE";
    config.window.width = 1600;
    config.window.height = 900;
    config.pluginsDirectory = exeDir.string();
    config.assetsDirectory = (exeDir / "editor_resources" / "templates" / "assets").string();
    editor::EditorOptions options;
    options.resourcesDir = (exeDir / "editor_resources").string();
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--vulkan") config.window.graphics = GraphicsApi::Vulkan;
        else if (a == "--opengl") config.window.graphics = GraphicsApi::OpenGL;
        else if (a == "--gles") config.window.graphics = GraphicsApi::OpenGLES;
        else if (a == "--validation") config.window.graphicsValidation = true;
        else if (a == "--smoke-test" && i + 1 < argc) options.smokeTestDir = argv[++i];
        else if (a == "--hub-screenshot" && i + 1 < argc) options.hubScreenshot = argv[++i];
        else if (a == "--template-gallery" && i + 1 < argc) options.galleryDir = argv[++i];
        else if (a == "--mobile") options.mobile = true;
        else if (a == "--mobile-test" && i + 1 < argc) options.mobileTestDir = argv[++i];
        else if (a == "--screenshot" && i + 1 < argc) options.screenshot = argv[++i];
        else if (!a.empty() && a[0] != '-') options.projectPath = a;
    }
    // User data (settings, scratch) lives in the per-user preference folder.
    if (char* pref = SDL_GetPrefPath("Superessence Studio", "AGR Editor")) {
        config.userDirectory = std::string(pref) + "user";
        SDL_free(pref);
    }
#if defined(AGR_PLATFORM_ANDROID)
    options.mobile = true;
#endif
    if (options.mobile || !options.mobileTestDir.empty()) {  // phone-like window on a desktop
        config.window.width = 1520;
        config.window.height = 720;
    }
    if (!options.mobileTestDir.empty()) {
        const fs::path previous = fs::path(options.mobileTestDir) / "MobileProject";
        std::error_code ec;
        if (fs::exists(previous / "project.agrproject", ec)) fs::remove_all(previous, ec);
        fs::remove_all(fs::path(options.mobileTestDir) / "settings", ec);
        config.userDirectory = (fs::path(options.mobileTestDir) / "user").string();
    }
    if (!options.galleryDir.empty()) {
        const fs::path previous = fs::path(options.galleryDir) / "GalleryProject";
        std::error_code ec;
        if (fs::exists(previous / "project.agrproject", ec)) fs::remove_all(previous, ec);
        fs::remove_all(fs::path(options.galleryDir) / "settings", ec);  // default window layout
        config.userDirectory = (fs::path(options.galleryDir) / "user").string();
    }
    if (!options.smokeTestDir.empty()) {
        // Re-runs start clean, but only a folder this test created is ever removed.
        const fs::path previous = fs::path(options.smokeTestDir) / "SmokeProject";
        std::error_code ec;
        if (fs::exists(previous / "project.agrproject", ec)) fs::remove_all(previous, ec);
        fs::remove_all(fs::path(options.smokeTestDir) / "settings", ec);
        config.userDirectory = (fs::path(options.smokeTestDir) / "user").string();
        config.window.graphicsValidation = true;
    }

    Engine engine(config);
    engine.plugins().addStatic(std::make_unique<RenderPlugin>());
    engine.plugins().addStatic(std::make_unique<TwoDPlugin>());
    engine.plugins().addStatic(std::make_unique<UIPlugin>());  // after RenderPlugin (draws over its views), before scripts (input first)
    engine.plugins().addStatic(std::make_unique<ScriptPlugin>());  // before physics: scripts move bodies, then physics steps
    engine.plugins().addStatic(std::make_unique<AnimationPlugin>());  // after scripts: they set animator parameters
    engine.plugins().addStatic(std::make_unique<NetPlugin>());
    engine.plugins().addStatic(std::make_unique<NavigationPlugin>());  // after scripts (destinations), before physics
    engine.plugins().addStatic(std::make_unique<Physics2DPlugin>());
    engine.plugins().addStatic(std::make_unique<Physics3DPlugin>());
    engine.plugins().addStatic(std::make_unique<AudioPlugin>());
    auto platform = std::make_unique<SdlPlatform>();
    SdlPlatform* window = platform.get();
    if (Status s = engine.initialize(std::move(platform)); !s) {
        // No display: the scripted test is "skipped" for CTest unless CI requires GPUs.
        if (!options.smokeTestDir.empty() && !std::getenv("AGR_REQUIRE_GPU_TESTS")) return 77;
        return 1;
    }

    editor::EditorApp app(window, options);
    const int code = engine.run(app);
    return code != 0 ? code : app.exitCode();
}
