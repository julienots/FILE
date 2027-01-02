#include "agr/editor/Production.hpp"
#include "agr/editor/GameExport.hpp"

#include <fstream>
#include <vector>
#include <map>
#include <set>
#include <nlohmann/json.hpp>
#include "agr/core/Uuid.hpp"
#include "agr/runtime/Localization.hpp"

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
    WebJson data = {{"name",project.settings().name},{"scripts",WebJson::object()},{"images",WebJson::object()},
                    {"sounds",WebJson::object()},{"fonts",WebJson::object()},{"languages",WebJson::array()},
                    {"translations",WebJson::object()},{"api",readWebFile(runtime / "api.lua")}};
    const auto assets = project.assetsDirectory();
    if (fs::exists(assets / "localization.csv")) {
        Localization table;
        const auto csv = projectFile(assets, "localization.csv");
        if (csv.empty()) return unsupported("invalid localization path");
        if (auto parsed = table.parse(readWebFile(csv)); !parsed) return parsed;
        data["languages"] = table.languages();
        for (usize row = 0; row < table.keys().size(); ++row) {
            WebJson values = WebJson::array();
            for (usize col = 0; col < table.languages().size(); ++col) values.push_back(table.cell(row, col));
            data["translations"][table.keys()[row]] = std::move(values);
        }
    }
    std::map<std::string, fs::path> files;
    std::vector<std::pair<std::string, std::string>> pending;
    auto collect = [&](const WebJson& c, const char* field, const char* kind) {
        const auto uri = c.value(field, "");
        if (!uri.empty()) pending.emplace_back(uri, kind);
    };
    bool camera = false;
    for (const auto& entity : scene.at("entities")) {
        const auto& components = entity.at("components");
        for (auto it=components.begin(); it!=components.end(); ++it) {
            static const std::set<std::string> known{
                "Name", "State", "Transform", "Camera", "SpriteRenderer", "Script", "AudioSource",
                "UICanvas", "UIRect", "UIText", "UIImage", "UIButton", "ParticleEmitter2D", "Parallax"};
            if (!known.contains(it.key())) return unsupported("unsupported component " + it.key());
        }
        if (components.contains("Camera") && components.at("Camera").value("primary", true)) {
            if (components.at("Camera").at("projection") != "Orthographic") return unsupported("requires an orthographic camera");
            camera = true;
        }
        if (components.contains("SpriteRenderer")) {
            const auto& c = components.at("SpriteRenderer");
            if (!c.value("sheet","").empty() || c.value("lit",false) || !c.value("shader","").empty())
                return unsupported("lit sprites, shaders and sprite sheets are not supported");
            collect(c, "texture", "images");
        }
        if (components.contains("Script")) collect(components.at("Script"), "script", "scripts");
        if (components.contains("AudioSource")) {
            const auto& c = components.at("AudioSource");
            if (c.value("spatial", false)) return unsupported("spatial audio");
            collect(c, "clip", "sounds");
        }
        if (components.contains("UIImage")) collect(components.at("UIImage"), "texture", "images");
        if (components.contains("UIText")) collect(components.at("UIText"), "font", "fonts");
        if (components.contains("ParticleEmitter2D")) {
            const auto& c = components.at("ParticleEmitter2D");
            if (c.value("lit",false) || c.value("collisions",false) || c.value("gpu",false) ||
                !c.value("curves","").empty() || !c.value("subEmitter", WebJson(nullptr)).is_null() ||
                c.value("spawnShape",0) != 0) return unsupported("requires simple CPU particles with point emission");
            collect(c, "texture", "images");
        }
    }
    // Follow literal references transitively, without copying unrelated project files.
    while (!pending.empty()) {
        auto [uri, expected] = std::move(pending.back());
        pending.pop_back();
        if (!uri.starts_with("assets://")) return unsupported("expected assets://");
        const auto ext = fs::path(uri.substr(9)).extension().string();
        std::string kind;
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp") kind = "images";
        else if (ext == ".wav" || ext == ".mp3" || ext == ".ogg") kind = "sounds";
        else if (ext == ".ttf" || ext == ".otf" || ext == ".woff2") kind = "fonts";
        else if (ext == ".lua") kind = "scripts";
        if (kind.empty() || (!expected.empty() && expected != kind)) return unsupported("unsupported asset " + uri);
        if (data[kind].contains(uri)) continue;
        const auto file = projectFile(assets, uri.substr(9));
        if (file.empty()) return unsupported("invalid asset path " + uri);
        if (kind == "scripts") {
            const auto source = readWebFile(file);
            data[kind][uri] = source;
            for (usize pos = 0; (pos = source.find("assets://",pos)) != std::string::npos; pos += 9) {
                if (pos == 0 || (source[pos-1] != '"' && source[pos-1] != '\'')) continue;
                const auto end = source.find_first_of(std::string(1,source[pos-1]) + "\r\n", pos);
                if (end == std::string::npos || source[end] != source[pos-1]) continue;
                const auto path = source.substr(pos,end-pos);
                if (fs::path(path).has_extension()) pending.emplace_back(path, "");
            }
        } else {
            const auto name = kind + "-" + std::to_string(files.size()) + ext;
            files.emplace(name,file);
            if (kind == "fonts") {
                const auto license = file.parent_path() / "Inter-LICENSE.txt";
                if (file.filename() == "Inter-Regular.ttf" && fs::is_regular_file(license) && !fs::is_symlink(license))
                    files.emplace("Inter-LICENSE.txt",license);
            }
            data[kind][uri] = name;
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
    for (const char* file : {"index.html","player.js","ui.js","fengari-web.js","FENGARI-LICENSE.txt"})
        fs::copy_file(runtime / file, temp / file);
    for (const auto& [name,path] : files) fs::copy_file(path,temp / name);
    std::ofstream out(temp / "game.js",std::ios::binary);
    // Preserve author keys such as "__proto__" as ordinary JSON data.
    out << "window.agrGame=JSON.parse(" << WebJson(data.dump()).dump(-1,' ',true) << ");\n";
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

Result<std::string> packageWeb2D(const Project& project, const fs::path& runtime) try {
    const auto temp = project.root() / "build" / ("agr-zip-" + Uuid::generate().toString());
    if (!fs::create_directories(temp)) return makeError(Error::Code::IOError, "Web ZIP staging directory unavailable");
    struct Staging {
        fs::path dir;
        ~Staging() { std::error_code ec; fs::remove_all(dir,ec); }
    } staging{temp};
    const auto folder = temp / "web";
    const auto archive = temp / "game.zip";
    if (auto result = exportWeb2D(project,runtime,folder); !result) return result.error();
    if (auto result = zipFolder(folder,archive); !result) return result.error();
    return readWebFile(archive);
} catch (const std::exception& e) {
    return makeError(Error::Code::IOError, e.what());
}
} // namespace agr::editor
