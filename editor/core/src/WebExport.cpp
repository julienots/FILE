#include "agr/editor/Production.hpp"
#include "agr/editor/GameExport.hpp"

#include <fstream>
#include <vector>
#include <map>
#include <set>
#include <nlohmann/json.hpp>
#include "agr/core/Uuid.hpp"
#include "agr/runtime/Localization.hpp"
#include "agr/render/SpriteSheet.hpp"

namespace agr::editor {
namespace fs = std::filesystem;
using WebJson = nlohmann::json;

namespace {
fs::path projectFile(const fs::path& base, const std::string& path) {
    fs::path relative(path);
    if (path.empty() || relative.has_root_path() || path.find_first_of("\\:") != std::string::npos ||
        path.find('\0') != std::string::npos) return {};
    for (const auto& part : relative) if (part == ".." || part == ".") return {};
    std::error_code ec;
    auto file = fs::canonical(base / relative, ec);
    if (ec) return {};
    auto check = file.lexically_relative(fs::canonical(base));
    if (check.empty() || *check.begin()==".." || !fs::is_regular_file(file)) return {};
    return file;
}
std::string readWebFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("Cannot open " + file.string());
    const auto length = static_cast<std::streamoff>(in.tellg());
    if (length < 0 || static_cast<u64>(length) > std::string().max_size())
        throw std::runtime_error("Invalid file length " + file.string());
    std::string contents(static_cast<usize>(length), '\0');
    in.seekg(0);
    if (!in.read(contents.data(),length)) throw std::runtime_error("Cannot read " + file.string());
    return contents;
}

Error unsupported(const std::string& reason) {
    return makeError(Error::Code::Unsupported, "Web 2D: " + reason);
}

Status pendingSceneAssets(const WebJson& scene, std::vector<std::pair<std::string, std::string>>& pending) {
    if (scene.at("format") != "agr.scene" || !scene.at("entities").is_array()) return unsupported("invalid scene");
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
                "UICanvas", "UIRect", "UIText", "UIImage", "UIButton", "ParticleEmitter2D", "Parallax", "Tilemap"};
            if (!known.contains(it.key())) return unsupported("unsupported component " + it.key());
        }
        if (components.contains("Camera") && components.at("Camera").value("primary", true)) {
            if (components.at("Camera").at("projection") != "Orthographic") return unsupported("requires an orthographic camera");
            camera = true;
        }
        if (components.contains("SpriteRenderer")) {
            const auto& c = components.at("SpriteRenderer");
            if (c.value("lit",false) || !c.value("shader","").empty())
                return unsupported("lit sprites and shaders are not supported");
            if (c.value("sheet","").empty()) collect(c, "texture", "images");
            else collect(c, "sheet", "sheets");
        }
        if (components.contains("Tilemap")) {
            const auto& c = components.at("Tilemap");
            if (c.value("lit",false) || !c.value("animatedTiles","").empty() || !c.value("autotile","").empty())
                return unsupported("requires unlit, static tilemaps");
            if (c.value("tileset","").empty()) return unsupported("tilemap requires a sprite sheet");
            collect(c,"tileset","sheets");
        }
        if (components.contains("Script")) {
            const auto& script = components.at("Script");
            collect(script, "script", "scripts");
            // Scene selectors can be edited in the inspector. The built-in
            // launcher stores a semicolon-separated list in its scenes property.
            const auto properties = script.value("properties", "");
            if (!properties.empty()) {
                const auto props = WebJson::parse(properties);
                for (const auto& value : props) {
                    if (!value.is_string()) continue;
                    const auto& list = value.get_ref<const std::string&>();
                    for (usize pos = 0; pos < list.size();) {
                        const auto end = list.find(';', pos);
                        const auto uri = list.substr(pos, end-pos);
                        if (uri.starts_with("game://") && uri.ends_with(".agrscene"))
                            pending.emplace_back(uri, "scenes");
                        if (end == std::string::npos) break;
                        pos = end + 1;
                    }
                }
            }
        }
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
    if (!camera) return unsupported("missing primary camera");
    return {};
}
} // namespace

Status exportWeb2D(const Project& project, const fs::path& runtime, const fs::path& output) try {
    if (project.settings().mode != ProjectMode::Mode2D) return unsupported("requires a 2D project");
    if (fs::exists(output) && (!fs::is_directory(output) || !fs::is_empty(output)))
        return makeError(Error::Code::AlreadyExists, "Select a new or empty Web output folder");
    WebJson data = {{"name",project.settings().name},{"scripts",WebJson::object()},{"images",WebJson::object()},
                    {"sheets",WebJson::object()},{"sounds",WebJson::object()},{"fonts",WebJson::object()},{"languages",WebJson::array()},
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
    const auto startup = "game://" + project.settings().startupScene;
    data["startup"] = startup;
    data["scenes"] = WebJson::object();
    pending.emplace_back(startup, "scenes");
    // Follow literal references transitively, without copying unrelated project files.
    while (!pending.empty()) {
        auto [uri, expected] = std::move(pending.back());
        pending.pop_back();
        if (expected == "scenes") {
            if (data["scenes"].contains(uri)) continue; // menus may lead back to themselves
            if (uri != startup && (!uri.starts_with("game://scenes/") || !uri.ends_with(".agrscene")))
                return unsupported("invalid scene URI " + uri);
            const auto file = projectFile(project.root(), uri.substr(7));
            if (file.empty()) return unsupported("invalid scene path " + uri);
            auto scene = WebJson::parse(readWebFile(file));
            if (auto status = pendingSceneAssets(scene, pending); !status)
                return makeError(status.error().code, status.error().message + " in " + uri);
            data["scenes"][uri] = std::move(scene["entities"]);
            continue;
        }
        if (!uri.starts_with("assets://")) return unsupported("expected assets://");
        const auto ext = fs::path(uri.substr(9)).extension().string();
        std::string kind;
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp") kind = "images";
        else if (ext == ".wav" || ext == ".mp3" || ext == ".ogg") kind = "sounds";
        else if (ext == ".ttf" || ext == ".otf" || ext == ".woff2") kind = "fonts";
        else if (ext == ".lua") kind = "scripts";
        else if (ext == ".agrsheet") kind = "sheets";
        if (kind.empty() || (!expected.empty() && expected != kind)) return unsupported("unsupported asset " + uri);
        if (data[kind].contains(uri)) continue;
        const auto file = projectFile(assets, uri.substr(9));
        if (file.empty()) return unsupported("invalid asset path " + uri);
        if (kind == "sheets") {
            const auto parsed = SpriteSheet::parse(readWebFile(file));
            if (!parsed) return parsed.error();
            const auto& sheet = parsed.value();
            WebJson frames = WebJson::array();
            for (const auto& frame : sheet.frames) {
                frames.push_back({{"rect",{frame.x,frame.y,frame.w,frame.h}},{"pivot",{frame.pivot.x,frame.pivot.y}}});
            }
            data[kind][uri] = {{"texture",sheet.texture},{"pixelArt",sheet.pixelArt},{"frames",std::move(frames)}};
            pending.emplace_back(sheet.texture, "images");
        } else if (kind == "scripts") {
            const auto source = readWebFile(file);
            if (source.find("agr.net.") != std::string::npos)
                return unsupported("network transport in " + uri);
            data[kind][uri] = source;
            // Keep the export self-contained. Never enumerate the project or load files at play time.
            for (usize pos = 0; (pos = source.find("game://", pos)) != std::string::npos; pos += 7) {
                if (!pos || (source[pos-1] != '"' && source[pos-1] != '\'')) continue;
                const auto end = source.find_first_of(std::string(1, source[pos-1]) + "\r\n", pos);
                if (end == std::string::npos || source[end] != source[pos-1]) continue;
                const auto path = source.substr(pos, end-pos);
                if (path.ends_with(".agrscene")) pending.emplace_back(path, "scenes");
            }
            for (usize pos = 0; (pos = source.find("assets://",pos)) != std::string::npos; pos += 9) {
                if (pos == 0 || (source[pos-1] != '"' && source[pos-1] != '\'')) continue;
                const auto end = source.find_first_of(std::string(1,source[pos-1]) + "\r\n", pos);
                if (end == std::string::npos || source[end] != source[pos-1]) continue;
                const auto path = source.substr(pos,end-pos);
                if (fs::path(path).has_extension()) {
                    pending.emplace_back(path, "");
                } else if (path.ends_with('_')) {
                    // A numbered texture sequence such as "assets://images/stage_" .. n .. ".png".
                    // Only collect numbered siblings of the first frame, never a whole directory.
                    const auto suffix = source.find_first_not_of(" \t",end+1);
                    if (suffix == std::string::npos || source.compare(suffix,2,"..") != 0) continue;
                    const auto last = source.find_first_of("\r\n",suffix);
                    const auto line = source.substr(suffix,last-suffix);
                    for (const char* extension : {".png",".jpg",".jpeg",".webp"}) {
                        if (line.find(extension) == std::string::npos) continue;
                        const auto stem = fs::path(path.substr(9));
                        const auto first = stem.string() + "0" + extension;
                        const auto second = stem.string() + "1" + extension;
                        const auto initial = fs::exists(assets / first) ? first : second;
                        const auto firstFile = projectFile(assets,initial);
                        if (firstFile.empty()) return unsupported("invalid image sequence " + path);
                        const auto prefix = stem.filename().string();
                        for (const auto& entry : fs::directory_iterator(firstFile.parent_path())) {
                            const auto basename = entry.path().stem().string();
                            if (entry.path().extension() != extension || !basename.starts_with(prefix)) continue;
                            const auto number = basename.substr(prefix.size());
                            if (!number.empty() && number.find_first_not_of("0123456789") == std::string::npos)
                                pending.emplace_back(path + number + extension, "images");
                        }
                    }
                }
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
