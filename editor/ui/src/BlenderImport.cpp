#include "agr/editor/ui/BlenderImport.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <thread>

#include "agr/assets/Model.hpp"
#include "agr/core/Platform.hpp"
#include "agr/core/Uuid.hpp"

namespace agr::editor {
namespace fs = std::filesystem;

Result<fs::path> importBlend(const fs::path& source, const fs::path& directory) {
#ifdef AGR_PLATFORM_ANDROID
    (void)source;
    (void)directory;
    return makeError(Error::Code::Unsupported, "Import Blender disponible sur ordinateur.");
#else
    std::error_code ec;
    auto ext = source.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (ext != ".blend" || !fs::is_regular_file(source, ec))
        return makeError(Error::Code::InvalidArgument, "Fichier .blend introuvable.");
    if (!fs::is_directory(directory, ec))
        return makeError(Error::Code::NotFound, "Dossier de destination introuvable.");

    const fs::path tempRoot = fs::temp_directory_path(ec);
    if (ec) return makeError(Error::Code::IOError, ec.message());
    const fs::path temp = tempRoot / ("agr_blender_" + Uuid::generate().toString());
    if (!fs::create_directory(temp, ec)) return makeError(Error::Code::IOError, "Dossier temporaire indisponible.");
    struct Cleanup {
        fs::path path;
        ~Cleanup() {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
    } cleanup{temp};

    const fs::path glb = temp / "scene.glb";
    const auto input = fs::absolute(source, ec).u8string();
    if (ec) return makeError(Error::Code::IOError, ec.message());
    const auto output = glb.u8string();
    // Never interpolate a filename into Python or a shell. Disable embedded scripts and drivers.
    const char* exe = SDL_getenv("AGR_BLENDER");
    const char* args[] = {exe && *exe ? exe : "blender", "--background", "--factory-startup", "--disable-autoexec",
                          reinterpret_cast<const char*>(input.c_str()), "--python-exit-code", "1", "--python-expr",
                          "import bpy,sys; bpy.ops.export_scene.gltf(filepath=sys.argv[-1],export_format='GLB')",
                          "--", reinterpret_cast<const char*>(output.c_str()), nullptr};
    SDL_Process* process = SDL_CreateProcess(args, false);
    if (!process) return makeError(Error::Code::NotFound, "Blender inaccessible. Vérifiez le PATH ou AGR_BLENDER.");
    int code = -1;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    while (!SDL_WaitProcess(process, false, &code)) {
        if (std::chrono::steady_clock::now() >= deadline) {
            SDL_KillProcess(process, true);
            SDL_WaitProcess(process, true, &code);
            SDL_DestroyProcess(process);
            return makeError(Error::Code::IOError, "Blender a dépassé le délai de cinq minutes.");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    SDL_DestroyProcess(process);
    if (code != 0 || !fs::is_regular_file(glb, ec))
        return makeError(Error::Code::IOError, "Échec de la conversion Blender. Vérifiez le fichier et l’exporteur glTF.");

    VirtualFileSystem files;
    files.mount("assets", std::make_unique<NativeFileProvider>(temp.string(), true));
    auto model = importModel(files, "assets://scene.glb");
    if (!model) return model.error();
    if (!model.value().triangleCount()) return makeError(Error::Code::ParseError, "Aucun triangle dans la scène Blender.");

    for (int i = 1; i <= 10000; ++i) {
        fs::path target = directory / source.stem();
        if (i > 1) target += "_" + std::to_string(i);
        target += ".glb";
        if (fs::copy_file(glb, target, fs::copy_options::none, ec)) return target;
        if (ec != std::errc::file_exists) return makeError(Error::Code::IOError, ec.message());
    }
    return makeError(Error::Code::AlreadyExists, "Aucun nom de fichier disponible.");
#endif
}

} // namespace agr::editor
