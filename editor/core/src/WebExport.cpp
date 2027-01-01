#include "agr/editor/Production.hpp"

#include <fstream>
#include <map>
#include <set>
#include <nlohmann/json.hpp>
#include "agr/core/Uuid.hpp"

namespace agr::editor {
namespace fs = std::filesystem;
using WebJson = nlohmann::json;

namespace {
fs::path projectFile(const fs::path& base, const std::string& path) {
    fs::path relative(path);
    if (path.empty() || relative.has_root_path() || path.find_first_of("\\:") != std::string::npos ||
        path.find('\0') != std::string::npos) return {};
    for (const auto& part : relative) if (part == ".." || part == ".") return {};
    auto file = fs::canonical(base / relative);
    auto check = file.lexically_relative(fs::canonical(base));
    if (check.empty() || *check.begin()==".." || !fs::is_regular_file(file)) return {};
    return file;
}
std::string readWebFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open " + file.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
} // namespace

Status exportWeb2D(const Project& project, const fs::path& runtime, const fs::path& output) try {
    auto unsupported = [](const std::string& reason) { return makeError(Error::Code::Unsupported, "Web 2D: " + reason); };
    if (project.settings().mode != ProjectMode::Mode2D) return unsupported("requires a 2D project");
    if (fs::exists(output) && (!fs::is_directory(output) || !fs::is_empty(output)))
        return makeError(Error::Code::AlreadyExists, "Select a new or empty Web output folder");
    auto scene = WebJson::parse(readWebFile(projectFile(project.root(),project.settings().startupScene)));
    if (scene.at("format") != "agr.scene" || !scene.at("entities").is_array()) return unsupported("invalid startup scene");
    WebJson data = {{"name",project.settings().name},{"scripts",WebJson::object()},{"images",WebJson::object()}};
    std::map<std::string, fs::path> textures;
    bool camera = false;
    for (const auto& entity : scene.at("entities")) {
        const auto& components = entity.at("components");
        for (auto it=components.begin(); it!=components.end(); ++it) {
            static const std::set<std::string> known{"Name","State","Transform","Camera","SpriteRenderer","Script"};
            if (!known.contains(it.key())) return unsupported("unsupported component " + it.key());
        }
        if (components.contains("Camera") && components.at("Camera").value("primary", true)) {
            if (components.at("Camera").at("projection") != "Orthographic") return unsupported("requires an orthographic camera");
            camera = true;
        }
        for (bool script : {true,false}) {
            const char* type = script ? "Script" : "SpriteRenderer";
            if (!components.contains(type)) continue;
            const auto& c = components.at(type);
            if (!script && (!c.value("sheet","").empty() || c.value("lit",false) || !c.value("shader","").empty()))
                return unsupported("lit sprites, shaders and sprite sheets are not supported");
            const auto uri = c.value(script ? "script" : "texture","");
            if (uri.empty()) continue;
            if (!uri.starts_with("assets://")) return unsupported("expected assets://");
            const fs::path file = projectFile(project.assetsDirectory(), uri.substr(9));
            if (file.empty()) return unsupported("invalid asset path");
            if (script) {
                if (file.extension() != ".lua") return unsupported("requires Lua source");
                data["scripts"][uri] = readWebFile(file);
            } else if (!data["images"].contains(uri)) {
                const auto ext = file.extension().string();
                if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".webp") return unsupported("unsupported texture " + ext);
                const auto name = "sprite-" + std::to_string(textures.size()) + ext;
                data["images"][uri] = name;
                textures[name]=file;
            }
        }
    }
    if (!camera) return unsupported("missing primary camera");
    data["entities"]=std::move(scene["entities"]);
    // Only delete the private staging folder on failure. Never replace an existing game.
    fs::create_directories(fs::absolute(output).parent_path());
    const fs::path temp = fs::absolute(output).parent_path() / ("agr-web-" + Uuid::generate().toString());
    if (!fs::create_directory(temp)) return unsupported("staging directory unavailable");
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path,ec); }
    } cleanup{temp};
    for (const char* file : {"index.html","player.js","fengari-web.js","FENGARI-LICENSE.txt"})
        fs::copy_file(runtime / file, temp / file);
    for (const auto& [name,path] : textures) fs::copy_file(path,temp / name);
    std::ofstream out(temp / "game.js",std::ios::binary);
    out << "window.agrGame=" << data.dump(-1,' ',true) << ";\n";
    out.close();
    if (!out) return makeError(Error::Code::IOError, "Cannot write game.js");
    if (fs::exists(output)) {
        // Windows cannot rename over an existing directory.
        for (const auto& f : fs::directory_iterator(temp)) fs::copy_file(f.path(),output/f.path().filename());
    } else fs::rename(temp,output);
    return {};
} catch (const std::exception& e) {
    return makeError(Error::Code::IOError, e.what());
}
} // namespace agr::editor
