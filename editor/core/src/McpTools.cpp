#include "agr/editor/McpTools.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

#include "agr/animation/ControlRig3D.hpp"
#include "agr/assets/Model.hpp"
#include "agr/editor/ApiReference.hpp"
#include "agr/editor/EditorContext.hpp"
#include "agr/editor/ProcGenTools.hpp"
#include "agr/editor/Project.hpp"
#include "agr/editor/SceneTemplates.hpp"
#include "agr/procgen/Dungeon.hpp"
#include "agr/procgen/TerrainGen.hpp"
#include "agr/render/ModelLibrary.hpp"
#include "agr/render/RenderComponents.hpp"
#include "agr/render/RenderPlugin.hpp"
#include "agr/core/FileSystem.hpp"
#include "agr/runtime/Engine.hpp"
#include "agr/runtime/Input.hpp"
#include "agr/ui/UISystem.hpp"
#include "agr/scene/Components.hpp"
#include "agr/scene/Reflection.hpp"
#include "agr/scene/Terrain.hpp"
#include "agr/script/ScriptEngine.hpp"
#include "agr/script/ScriptPlugin.hpp"
#include "agr/physics3d/Combat3D.hpp"
#include "agr/physics3d/Destruction3D.hpp"
#include "agr/physics3d/Physics3DPlugin.hpp"
#include "agr/physics3d/Ragdoll3D.hpp"
#include "agr/physics3d/Traversal3D.hpp"
#include "agr/runtime/GameplayState.hpp"
#include "agr/ui/UIPlugin.hpp"
#include "agr/twod/GridMap.hpp"

namespace agr::editor {

using mcp::Json;
using mcp::ToolResult;
namespace fs = std::filesystem;

namespace {

/// A tool failure the model can read and correct (becomes isError content).
struct ToolError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ---------------------------------------------------------------- JSON schema helpers
Json schema(Json props, std::vector<std::string> required = {}) {
    Json s{{"type", "object"}, {"properties", std::move(props)}};
    if (!required.empty()) s["required"] = required;
    s["additionalProperties"] = false;
    return s;
}
Json str(std::string d) { return {{"type", "string"}, {"description", std::move(d)}}; }
Json num(std::string d) { return {{"type", "number"}, {"description", std::move(d)}}; }
Json integer(std::string d) { return {{"type", "integer"}, {"description", std::move(d)}}; }
Json boolean(std::string d) { return {{"type", "boolean"}, {"description", std::move(d)}}; }
Json vec3(std::string d) { return {{"type", "array"}, {"items", {{"type", "number"}}}, {"minItems", 3}, {"maxItems", 3}, {"description", std::move(d)}}; }
Json strEnum(std::string d, std::vector<std::string> values) { return {{"type", "string"}, {"enum", std::move(values)}, {"description", std::move(d)}}; }
const Json kEntityArg = str("Entity: its id (16 hex characters, from scene_tree), a path of names like \"Hero/Hips\", or a unique name");

// ---------------------------------------------------------------- arguments
std::string argStr(const Json& a, const char* k, std::string def = {}) {
    if (!a.contains(k) || a[k].is_null()) return def;
    if (!a[k].is_string()) throw ToolError(std::string("'") + k + "' must be a string");
    return a[k].get<std::string>();
}
double argNum(const Json& a, const char* k, double def) {
    if (!a.contains(k) || a[k].is_null()) return def;
    if (!a[k].is_number()) throw ToolError(std::string("'") + k + "' must be a number");
    return a[k].get<double>();
}
bool argBool(const Json& a, const char* k, bool def) {
    if (!a.contains(k) || a[k].is_null()) return def;
    if (!a[k].is_boolean()) throw ToolError(std::string("'") + k + "' must be true or false");
    return a[k].get<bool>();
}
std::optional<math::Vec3> argVec3(const Json& a, const char* k) {
    if (!a.contains(k) || a[k].is_null()) return std::nullopt;
    const Json& v = a[k];
    if (!v.is_array() || v.size() != 3 || !v[0].is_number() || !v[1].is_number() || !v[2].is_number())
        throw ToolError(std::string("'") + k + "' must be [x, y, z]");
    return math::Vec3{v[0].get<float>(), v[1].get<float>(), v[2].get<float>()};
}

float round3(float v) { return std::round(v * 1000.0f) / 1000.0f; }

// ---------------------------------------------------------------- entities
std::string nameOf(Scene& s, ecs::Entity e) {
    const auto* n = s.registry().tryGet<NameComponent>(e);
    return n ? n->name : std::string("Entity");
}
std::string idOf(Scene& s, ecs::Entity e) { return s.uuidOf(e).toString(); }

std::string pathOf(Scene& s, ecs::Entity e) {
    std::string p = nameOf(s, e);
    for (ecs::Entity q = s.parent(e); !q.isNull(); q = s.parent(q)) p = nameOf(s, q) + "/" + p;
    return p;
}

void allEntities(Scene& s, std::vector<ecs::Entity>& out) {
    std::vector<ecs::Entity> stack = s.roots();
    std::reverse(stack.begin(), stack.end());
    while (!stack.empty()) {
        const ecs::Entity e = stack.back();
        stack.pop_back();
        out.push_back(e);
        std::vector<ecs::Entity> kids;
        s.forEachChild(e, [&](ecs::Entity c) { kids.push_back(c); });
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
    }
}

ecs::Entity findEntity(Scene& s, const std::string& ref) {
    if (ref.empty()) throw ToolError("No entity given");
    if (ref.size() == 16) {
        const Uuid id = Uuid::fromString(ref);
        if (!id.isNull()) {
            const ecs::Entity e = s.findByUuid(id);
            if (!e.isNull()) return e;
        }
    }
    std::vector<ecs::Entity> all;
    allEntities(s, all);
    if (ref.find('/') != std::string::npos) {
        for (ecs::Entity e : all)
            if (pathOf(s, e) == ref) return e;
        throw ToolError("No entity at path '" + ref + "' (paths are names joined by '/', from a root; see scene_tree)");
    }
    std::vector<ecs::Entity> hits;
    for (ecs::Entity e : all)
        if (nameOf(s, e) == ref) hits.push_back(e);
    if (hits.size() == 1) return hits[0];
    if (hits.empty()) throw ToolError("No entity named '" + ref + "' (see scene_tree)");
    std::string msg = std::to_string(hits.size()) + " entities are named '" + ref + "': use an id or a path:";
    for (usize i = 0; i < std::min<usize>(hits.size(), 8); ++i) msg += "\n  " + idOf(s, hits[i]) + "  " + pathOf(s, hits[i]);
    throw ToolError(msg);
}

ecs::Entity entityArg(Scene& s, const Json& a, const char* k) {
    if (!a.contains(k) || a[k].is_null()) throw ToolError(std::string("'") + k + "' is required");
    if (!a[k].is_string()) throw ToolError(std::string("'") + k + "' must be a string (id, path or name)");
    return findEntity(s, a[k].get<std::string>());
}

struct ComponentRef {
    const ComponentInfo* info = nullptr;
    void* data = nullptr;
};

std::vector<ComponentRef> componentsOf(Scene& s, ecs::Entity e) {
    std::vector<ComponentRef> out;
    for (const ComponentInfo* info : ComponentRegistry::instance().all()) {
        ecs::PoolBase* pool = s.registry().findPool(info->id);
        if (pool && pool->contains(e)) out.push_back({info, pool->getRaw(e)});
    }
    return out;
}

const ComponentInfo* componentInfo(const std::string& name) {
    if (const ComponentInfo* c = ComponentRegistry::instance().find(name)) return c;
    // Tolerate "TransformComponent", case differences.
    std::string n = lower(name);
    if (n.size() > 9 && n.ends_with("component")) n = n.substr(0, n.size() - 9);
    for (const ComponentInfo* c : ComponentRegistry::instance().all())
        if (lower(c->name) == n) return c;
    throw ToolError("Unknown component '" + name + "' (list_component_types gives the names)");
}

// ---------------------------------------------------------------- reflected fields <-> JSON
const char* typeName(const FieldInfo& f) {
    switch (f.type) {
        case FieldType::Bool: return "bool";
        case FieldType::Int32: return "int";
        case FieldType::UInt32: return "uint";
        case FieldType::Float: return "float";
        case FieldType::Vec2: return "vec2 [x,y]";
        case FieldType::Vec3: return "vec3 [x,y,z]";
        case FieldType::Vec4: return "vec4 [x,y,z,w] (colors: r,g,b,a in 0..1)";
        case FieldType::Quat: return "rotation: Euler degrees [pitch X, yaw Y, roll Z] (or a quaternion [x,y,z,w])";
        case FieldType::String: return "string";
        case FieldType::Entity: return "entity (id, path or name; null = none)";
        case FieldType::Enum: return "enum";
        case FieldType::IntArray: return "int array";
        case FieldType::Vec2Array: return "array of [x,y]";
    }
    return "?";
}

Json fieldValue(Scene& s, const FieldInfo& f, void* comp) {
    switch (f.type) {
        case FieldType::Bool: return f.ref<bool>(comp);
        case FieldType::Int32: return f.ref<i32>(comp);
        case FieldType::UInt32: return f.ref<u32>(comp);
        case FieldType::Float: return round3(f.ref<float>(comp));
        case FieldType::Vec2: { auto v = f.ref<math::Vec2>(comp); return Json::array({round3(v.x), round3(v.y)}); }
        case FieldType::Vec3: { auto v = f.ref<math::Vec3>(comp); return Json::array({round3(v.x), round3(v.y), round3(v.z)}); }
        case FieldType::Vec4: { auto v = f.ref<math::Vec4>(comp); return Json::array({round3(v.x), round3(v.y), round3(v.z), round3(v.w)}); }
        case FieldType::Quat: {
            const math::Vec3 e = f.ref<math::Quat>(comp).toEuler();
            return Json::array({round3(math::degrees(e.x)), round3(math::degrees(e.y)), round3(math::degrees(e.z))});
        }
        case FieldType::String: return f.ref<std::string>(comp);
        case FieldType::Entity: {
            const ecs::Entity t = f.ref<ecs::Entity>(comp);
            if (!s.valid(t)) return nullptr;
            return Json{{"id", idOf(s, t)}, {"name", nameOf(s, t)}};
        }
        case FieldType::Enum: {
            const i32 v = f.ref<i32>(comp);
            for (const auto& e : f.enumEntries)
                if (e.value == v) return e.name;
            return v;
        }
        case FieldType::IntArray: {
            const auto& v = f.ref<std::vector<i32>>(comp);
            if (v.size() <= 64) return v;
            return Json{{"size", v.size()}, {"first", std::vector<i32>(v.begin(), v.begin() + 32)}};
        }
        case FieldType::Vec2Array: {
            const auto& v = f.ref<std::vector<math::Vec2>>(comp);
            Json out = Json::array();
            for (usize i = 0; i < std::min<usize>(v.size(), 64); ++i) out.push_back(Json::array({round3(v[i].x), round3(v[i].y)}));
            if (v.size() > 64) return Json{{"size", v.size()}, {"first", out}};
            return out;
        }
    }
    return nullptr;
}

template <typename V, int N>
V floats(const Json& j, const std::string& what) {
    if (!j.is_array() || j.size() != N) throw ToolError(what + " needs " + std::to_string(N) + " numbers");
    V v{};
    for (int i = 0; i < N; ++i) {
        if (!j[i].is_number()) throw ToolError(what + ": every item must be a number");
        (&v.x)[i] = j[i].get<float>();
    }
    return v;
}

void setField(Scene& s, const ComponentInfo& c, const FieldInfo& f, void* comp, const Json& j) {
    const std::string what = c.name + "." + f.name;
    auto clampRange = [&](float v) { return f.hasRange() ? std::clamp(v, f.rangeMin, f.rangeMax) : v; };
    switch (f.type) {
        case FieldType::Bool:
            if (!j.is_boolean()) throw ToolError(what + " is a bool");
            f.ref<bool>(comp) = j.get<bool>();
            return;
        case FieldType::Int32:
            if (!j.is_number()) throw ToolError(what + " is an int");
            f.ref<i32>(comp) = static_cast<i32>(std::lround(clampRange(j.get<float>())));
            return;
        case FieldType::UInt32:
            if (!j.is_number() || j.get<double>() < 0) throw ToolError(what + " is a non-negative int");
            f.ref<u32>(comp) = static_cast<u32>(std::llround(clampRange(j.get<float>())));
            return;
        case FieldType::Float:
            if (!j.is_number()) throw ToolError(what + " is a number");
            f.ref<float>(comp) = clampRange(j.get<float>());
            return;
        case FieldType::Vec2: f.ref<math::Vec2>(comp) = floats<math::Vec2, 2>(j, what); return;
        case FieldType::Vec3: f.ref<math::Vec3>(comp) = floats<math::Vec3, 3>(j, what); return;
        case FieldType::Vec4: f.ref<math::Vec4>(comp) = floats<math::Vec4, 4>(j, what); return;
        case FieldType::Quat:
            if (j.is_array() && j.size() == 4) {
                f.ref<math::Quat>(comp) = math::normalize(floats<math::Quat, 4>(j, what));
            } else {
                const math::Vec3 d = floats<math::Vec3, 3>(j, what + " (Euler degrees)");
                f.ref<math::Quat>(comp) = math::Quat::fromEuler({math::radians(d.x), math::radians(d.y), math::radians(d.z)});
            }
            return;
        case FieldType::String:
            if (!j.is_string()) throw ToolError(what + " is a string");
            f.ref<std::string>(comp) = j.get<std::string>();
            return;
        case FieldType::Entity:
            if (j.is_null() || (j.is_string() && j.get<std::string>().empty())) {
                f.ref<ecs::Entity>(comp) = {};
                return;
            }
            if (j.is_object() && j.contains("id")) return setField(s, c, f, comp, j["id"]);
            if (!j.is_string()) throw ToolError(what + " is an entity reference (id, path or name)");
            f.ref<ecs::Entity>(comp) = findEntity(s, j.get<std::string>());
            return;
        case FieldType::Enum: {
            if (j.is_number_integer()) {
                f.ref<i32>(comp) = j.get<i32>();
                return;
            }
            if (j.is_string()) {
                const std::string want = lower(j.get<std::string>());
                for (const auto& e : f.enumEntries)
                    if (lower(e.name) == want) {
                        f.ref<i32>(comp) = e.value;
                        return;
                    }
            }
            std::string names;
            for (const auto& e : f.enumEntries) names += (names.empty() ? "" : ", ") + e.name;
            throw ToolError(what + " must be one of: " + names);
        }
        case FieldType::IntArray: {
            if (!j.is_array()) throw ToolError(what + " is an array of integers");
            std::vector<i32> v;
            for (const Json& x : j) {
                if (!x.is_number_integer()) throw ToolError(what + ": integers only");
                v.push_back(x.get<i32>());
            }
            f.ref<std::vector<i32>>(comp) = std::move(v);
            return;
        }
        case FieldType::Vec2Array: {
            if (!j.is_array()) throw ToolError(what + " is an array of [x,y]");
            std::vector<math::Vec2> v;
            for (const Json& x : j) v.push_back(floats<math::Vec2, 2>(x, what));
            f.ref<std::vector<math::Vec2>>(comp) = std::move(v);
            return;
        }
    }
}

Json componentJson(Scene& s, const ComponentRef& c) {
    Json fields = Json::object();
    for (const FieldInfo& f : c.info->fields) fields[f.name] = fieldValue(s, f, c.data);
    return fields;
}

/// Applies {"field": value, ...} to a component; unknown fields are errors (listing the valid ones).
void applyFields(Scene& s, const ComponentInfo& info, void* comp, const Json& fields) {
    if (!fields.is_object()) throw ToolError("fields must be an object {\"field\": value}");
    for (auto it = fields.begin(); it != fields.end(); ++it) {
        const FieldInfo* f = info.field(it.key());
        if (!f) {
            for (const FieldInfo& g : info.fields)
                if (lower(g.name) == lower(it.key())) f = &g;
        }
        if (!f) {
            std::string names;
            for (const FieldInfo& g : info.fields) names += (names.empty() ? "" : ", ") + g.name;
            throw ToolError(info.name + " has no field '" + it.key() + "'. Fields: " + names);
        }
        setField(s, info, *f, comp, it.value());
    }
}

void* componentData(Scene& s, ecs::Entity e, const ComponentInfo& info) {
    ecs::PoolBase* pool = s.registry().findPool(info.id);
    return pool && pool->contains(e) ? pool->getRaw(e) : nullptr;
}

// ---------------------------------------------------------------- project files
struct ProjectFile {
    fs::path absolute;
    std::string relative;  ///< project-relative, '/' separators
    std::string uri;       ///< project://relative
};

ProjectFile projectFile(EditorContext& ctx, std::string path) {
    if (path.rfind("project://", 0) == 0) path = path.substr(10);
    else if (path.rfind("assets://", 0) == 0) path = "assets/" + path.substr(9);
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.empty()) throw ToolError("Empty path");
    if (path.front() == '/' || (path.size() > 1 && path[1] == ':'))
        throw ToolError("Use a path relative to the project (e.g. assets/scripts/hero.lua), not an absolute one");
    const fs::path root = fs::weakly_canonical(ctx.project().root());
    const fs::path abs = fs::weakly_canonical(root / fs::path(path));
    const std::string r = root.generic_string(), a = abs.generic_string();
    if (a.size() < r.size() || a.compare(0, r.size(), r) != 0 || (a.size() > r.size() && a[r.size()] != '/'))
        throw ToolError("Path '" + path + "' is outside the project");
    std::string rel = a.size() > r.size() ? a.substr(r.size() + 1) : std::string();
    return {abs, rel, "project://" + rel};
}

bool textLike(const fs::path& p) {
    static const char* exts[] = {".lua", ".agrscene", ".agrprefab", ".agrshader", ".agrmat", ".agranim", ".agrsheet", ".agrlogic", ".agrcontroller",
                                 ".agrshadergraph", ".json", ".txt", ".md", ".csv", ".glsl", ".agrproject", ".ini", ".cfg", ".xml", ".yaml", ".yml"};
    const std::string e = lower(p.extension().string());
    for (const char* x : exts)
        if (e == x) return true;
    return false;
}

std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// ---------------------------------------------------------------- tool plumbing
struct Env {
    McpEditorHooks hooks;
    EditorContext& ctx() const {
        EditorContext* c = hooks.context ? hooks.context() : nullptr;
        if (!c || !c->hasProject()) throw ToolError("No project is open: call open_project or create_project first");
        return *c;
    }
    EditorContext* maybeCtx() const { return hooks.context ? hooks.context() : nullptr; }
};

/// Runs `fn` as one undo step labelled "IA : label" (edit mode only).
template <typename Fn>
ToolResult edit(EditorContext& ctx, const std::string& label, Fn&& fn) {
    if (ctx.playState() != PlayState::Edit) throw ToolError("The game is running: call stop before editing the scene (changes made while playing are discarded)");
    const usize base = ctx.undoStack().position();
    try {
        ToolResult r = fn();
        ctx.scene().updateTransforms();
        ctx.commit("IA : " + label);
        ctx.squashHistory(base, "IA : " + label);
        return r;
    } catch (...) {
        // Leave the scene as it was: whatever the failed command changed is rolled back.
        ctx.commit("IA : échec");
        ctx.squashHistory(base, "IA : échec");
        if (ctx.undoStack().position() > base) ctx.undo();
        throw;
    }
}

std::string templatesList() {
    std::string s;
    for (const auto& t : namedSceneTemplates()) s += (s.empty() ? "" : ", ") + std::string(t.name);
    return s;
}

std::vector<std::string> templateNames() {
    std::vector<std::string> v;
    for (const auto& t : namedSceneTemplates()) v.emplace_back(t.name);
    return v;
}

const char* levelName(LogLevel l) {
    switch (l) {
        case LogLevel::Trace: return "TRACE";
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warning: return "WARN";
        case LogLevel::Error: return "ERROR";
        case LogLevel::Fatal: return "FATAL";
        default: return "";
    }
}

} // namespace

std::string mcpInstructions() {
    return "AGR Engine editor (C++ game engine, 2D/2.5D/3D, Lua scripting). The tools act live on the editor the user is "
           "watching; every change is one undo step named \"IA : ...\" (undo tool or Ctrl+Z).\n"
           "Workflow: editor_state -> scene_tree -> get_entity before changing things. Entities are addressed by id "
           "(16 hex chars), by path (\"Parent/Child\") or by unique name. Components are reflected: list_component_types "
           "gives every component with its fields and types; add_component / set_fields take {field: value}. Positions are "
           "meters, Y is up; rotations are Euler degrees [x, y, z]; colors are [r, g, b, a] in 0..1.\n"
           "Gameplay is written in Lua (lua_api for the API, write_file under assets/scripts/, then the Script component's "
           "`script` field = \"assets://scripts/name.lua\"). Use play, console_log and screenshot to check the result, then "
           "stop. Ready-made mechanics: setup_character (movement with dash, wall run, ledges, swimming, grappling hook, melee combos, "
           "health, ragdoll), make_destructible, and the gameplay tool for variables / inventory / quests / dialogue. While playing: "
           "send_input and pointer drive the game like a player, script_state reads and sets a script's variables, damage hits an entity. "
           "save_scene writes to disk. Prefer one tool call per meaningful change so the user can undo it cleanly.";
}

void registerEditorTools(mcp::Server& server, McpEditorHooks hooks) {
    auto env = std::make_shared<Env>(Env{std::move(hooks)});

    auto add = [&](std::string name, std::string title, std::string desc, Json sch, std::function<ToolResult(const Json&)> fn,
                   bool readOnly = false, bool destructive = false) {
        server.addTool(std::move(name), std::move(title), std::move(desc), std::move(sch),
                       [fn = std::move(fn)](const Json& a) {
                           try {
                               return fn(a);
                           } catch (const ToolError& e) {
                               return ToolResult::error(e.what());
                           } catch (const Json::exception& e) {
                               return ToolResult::error(std::string("Bad argument: ") + e.what());
                           }
                       },
                       readOnly, destructive);
    };

    // ================================================================ project / state
    add("editor_state", "Editor state",
        "Current project, open scene, unsaved changes, play state, selection, scene tabs and undo history. Call this first.",
        schema(Json::object()),
        [env](const Json&) {
            EditorContext* c = env->maybeCtx();
            Json j;
            j["editor"] = "AGR Editor " + env->hooks.editorVersion;
            if (!c || !c->hasProject()) {
                j["project"] = nullptr;
                return ToolResult::json(j, "No project open (use open_project or create_project).");
            }
            Scene& s = c->scene();
            j["project"] = {{"name", c->project().settings().name}, {"folder", c->project().root().generic_string()}};
            j["scene"] = {{"path", c->scenePath()}, {"unsaved", c->dirty()}, {"entities", s.entityCount()}};
            j["playState"] = c->playState() == PlayState::Edit ? "edit" : c->playState() == PlayState::Playing ? "playing" : "paused";
            Json sel = Json::array();
            for (ecs::Entity e : c->selection().entities(s)) sel.push_back({{"id", idOf(s, e)}, {"path", pathOf(s, e)}});
            j["selection"] = sel;
            Json tabs = Json::array();
            for (const auto& t : c->sceneTabs()) tabs.push_back(t.title);
            j["tabs"] = tabs;
            j["undo"] = c->undoStack().canUndo() ? c->undoStack().undoLabel() : "";
            j["redo"] = c->undoStack().canRedo() ? c->undoStack().redoLabel() : "";
            return ToolResult::json(j);
        },
        true);

    add("open_project", "Open project", "Opens an AGR project folder (the one containing project.agrproject) in the editor.",
        schema({{"folder", str("Absolute path of the project folder")}}, {"folder"}),
        [env](const Json& a) {
            if (!env->hooks.openProject) throw ToolError("This editor cannot open projects from here");
            const std::string folder = argStr(a, "folder");
            if (Status st = env->hooks.openProject(folder); !st) throw ToolError(st.error().message);
            return ToolResult::text("Opened " + folder);
        });

    add("create_project", "Create project",
        "Creates a new AGR project from a template and opens it. Templates: " + templatesList() + ". The empty* ones give a bare scene; the others are complete playable games.",
        schema({{"folder", str("Absolute path of the new project folder (must not exist or be empty)")},
                {"name", str("Game name (default: the folder name)")},
                {"template", strEnum("Starting template", templateNames())}},
               {"folder", "template"}),
        [env](const Json& a) {
            if (!env->hooks.openProject) throw ToolError("This editor cannot open projects from here");
            const std::string folder = argStr(a, "folder"), tname = argStr(a, "template");
            const NamedSceneTemplate* t = nullptr;
            for (const auto& n : namedSceneTemplates())
                if (tname == n.name) t = &n;
            if (!t) throw ToolError("Unknown template '" + tname + "'. Templates: " + templatesList());
            std::error_code ec;
            if (fs::exists(folder, ec) && !fs::is_empty(folder, ec)) throw ToolError("Folder '" + folder + "' exists and is not empty");
            ProjectSettings settings;
            settings.name = argStr(a, "name", fs::path(folder).filename().string());
            settings.mode = templateMode(t->tmpl);
            auto project = Project::create(folder, settings, t->tmpl, env->hooks.templateAssets);
            if (!project) throw ToolError(project.error().message);
            if (Status st = env->hooks.openProject(folder); !st) throw ToolError(st.error().message);
            return ToolResult::text("Created and opened '" + settings.name + "' (" + tname + ") in " + folder);
        });

    // ================================================================ scenes
    add("list_scenes", "List scenes", "Scene files (.agrscene) of the project.", schema(Json::object()),
        [env](const Json&) {
            EditorContext& c = env->ctx();
            Json list = Json::array();
            std::error_code ec;
            for (auto it = fs::recursive_directory_iterator(c.project().root(), ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (ec) break;
                if (it->path().extension() == ".agrscene" && it->path().generic_string().find("/.") == std::string::npos)
                    list.push_back(fs::relative(it->path(), c.project().root(), ec).generic_string());
            }
            return ToolResult::json({{"scenes", list}, {"open", c.scenePath()}});
        },
        true);

    add("open_scene", "Open scene", "Opens a scene file of the project (unsaved changes of the current scene stay in its tab).",
        schema({{"path", str("Project-relative path, e.g. scenes/main.agrscene")}, {"new_tab", boolean("Open in a new tab (default true)")}}, {"path"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const ProjectFile f = projectFile(c, argStr(a, "path"));
            Status st = argBool(a, "new_tab", true) ? c.openSceneInNewTab(f.relative) : c.loadScene(f.relative);
            if (!st) throw ToolError(st.error().message);
            return ToolResult::text("Opened " + f.relative + " (" + std::to_string(c.scene().entityCount()) + " entities)");
        });

    add("new_scene", "New scene", "Opens a new unsaved scene in a new tab, built from a template (default: the empty one matching the project).",
        schema({{"template", strEnum("Scene template", templateNames())}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            SceneTemplate t = defaultTemplateFor(c.project().settings().mode);
            const std::string name = argStr(a, "template");
            if (!name.empty()) {
                bool found = false;
                for (const auto& n : namedSceneTemplates())
                    if (name == n.name) t = n.tmpl, found = true;
                if (!found) throw ToolError("Unknown template. Templates: " + templatesList());
            }
            c.newSceneInNewTab(t);
            return ToolResult::text("New scene opened (unsaved: call save_scene with a path)");
        });

    add("save_scene", "Save scene", "Saves the open scene (to its file, or to `path` = save as).",
        schema({{"path", str("Project-relative path for save-as, e.g. scenes/level2.agrscene (optional)")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const std::string path = argStr(a, "path");
            Status st;
            std::string where;
            if (!path.empty()) {
                ProjectFile f = projectFile(c, path);
                if (!f.relative.ends_with(".agrscene")) f.relative += ".agrscene";
                st = c.saveSceneAs(f.relative);
                where = f.relative;
            } else {
                if (c.scenePath().empty()) throw ToolError("This scene has no file yet: give a path");
                st = c.saveScene();
                where = c.scenePath();
            }
            if (!st) throw ToolError(st.error().message);
            return ToolResult::text("Saved " + where);
        });

    // ================================================================ hierarchy
    add("scene_tree", "Scene tree",
        "Outline of the open scene: one line per entity with its id and components, children indented. Use `root` to look at one branch.",
        schema({{"root", kEntityArg}, {"max_depth", integer("Depth limit (default 12)")}, {"components", boolean("List component names (default true)")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            Scene& s = c.scene();
            const int maxDepth = static_cast<int>(argNum(a, "max_depth", 12));
            const bool comps = argBool(a, "components", true);
            std::vector<ecs::Entity> roots;
            if (a.contains("root") && !a["root"].is_null()) roots.push_back(entityArg(s, a, "root"));
            else roots = s.roots();
            std::string out;
            usize lines = 0;
            const usize maxLines = 1500;
            std::function<void(ecs::Entity, int)> walk = [&](ecs::Entity e, int depth) {
                if (lines >= maxLines) return;
                ++lines;
                out += std::string(static_cast<usize>(depth) * 2, ' ') + "- " + nameOf(s, e) + "  [" + idOf(s, e) + "]";
                if (comps) {
                    std::string names;
                    for (const auto& cr : componentsOf(s, e))
                        if (cr.info->name != "Name" && cr.info->name != "Transform" && cr.info->name != "Hierarchy") names += (names.empty() ? "" : ", ") + cr.info->name;
                    if (!names.empty()) out += "  (" + names + ")";
                }
                out += "\n";
                usize kids = 0;
                s.forEachChild(e, [&](ecs::Entity) { ++kids; });
                if (depth + 1 > maxDepth) {
                    if (kids) out += std::string(static_cast<usize>(depth + 1) * 2, ' ') + "… " + std::to_string(kids) + " children\n";
                    return;
                }
                std::vector<ecs::Entity> children;
                s.forEachChild(e, [&](ecs::Entity ch) { children.push_back(ch); });
                for (ecs::Entity ch : children) walk(ch, depth + 1);
            };
            for (ecs::Entity r : roots) walk(r, 0);
            if (lines >= maxLines) out += "… truncated at " + std::to_string(maxLines) + " entities: use root / max_depth\n";
            if (out.empty()) out = "(empty scene)\n";
            return ToolResult::text("Scene " + (c.scenePath().empty() ? std::string("(unsaved)") : c.scenePath()) + ", " +
                                    std::to_string(s.entityCount()) + " entities\n" + out);
        },
        true);

    add("find_entities", "Find entities", "Entities whose name contains `name` (case-insensitive) and/or that have `component`.",
        schema({{"name", str("Part of the name")}, {"component", str("Component name, e.g. Light, RigidBody, Script")}, {"limit", integer("Max results (default 100)")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            Scene& s = c.scene();
            const std::string name = lower(argStr(a, "name"));
            const ComponentInfo* comp = argStr(a, "component").empty() ? nullptr : componentInfo(argStr(a, "component"));
            const usize limit = static_cast<usize>(argNum(a, "limit", 100));
            std::vector<ecs::Entity> all;
            allEntities(s, all);
            Json out = Json::array();
            for (ecs::Entity e : all) {
                if (!name.empty() && lower(nameOf(s, e)).find(name) == std::string::npos) continue;
                if (comp && !componentData(s, e, *comp)) continue;
                out.push_back({{"id", idOf(s, e)}, {"path", pathOf(s, e)}});
                if (out.size() >= limit) break;
            }
            return ToolResult::json({{"entities", out}}, std::to_string(out.size()) + " match(es)");
        },
        true);

    add("get_entity", "Get entity", "Every component of an entity with all its field values (or only `components`).",
        schema({{"entity", kEntityArg}, {"components", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Only these components"}}}}, {"entity"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            Scene& s = c.scene();
            const ecs::Entity e = entityArg(s, a, "entity");
            std::vector<std::string> only;
            if (a.contains("components") && a["components"].is_array())
                for (const Json& n : a["components"]) only.push_back(lower(n.get<std::string>()));
            Json comps = Json::object();
            for (const auto& cr : componentsOf(s, e)) {
                if (cr.info->name == "Hierarchy") continue;
                if (!only.empty() && std::find(only.begin(), only.end(), lower(cr.info->name)) == only.end()) continue;
                comps[cr.info->name] = componentJson(s, cr);
            }
            Json children = Json::array();
            s.forEachChild(e, [&](ecs::Entity ch) { children.push_back({{"id", idOf(s, ch)}, {"name", nameOf(s, ch)}}); });
            const ecs::Entity p = s.parent(e);
            Json j{{"id", idOf(s, e)}, {"path", pathOf(s, e)}, {"parent", p.isNull() ? Json(nullptr) : Json(idOf(s, p))},
                   {"children", children}, {"components", comps}};
            const math::Vec3 wp = s.worldMatrix(e).transformPoint(math::Vec3{});
            j["worldPosition"] = Json::array({round3(wp.x), round3(wp.y), round3(wp.z)});
            return ToolResult::json(j);
        },
        true);

    std::vector<std::string> kinds;
    for (int k = 0; k <= static_cast<int>(CreateKind::GridMap); ++k) kinds.emplace_back(createKindName(static_cast<CreateKind>(k)));
    add("create_entity", "Create entity",
        "Creates an entity like the editor's Create menu (kind gives it ready-made components: Cube has a mesh, PointLight a light...), "
        "optionally named, parented, placed, with extra components and field values. Returns its id.",
        schema({{"kind", strEnum("What to create (default Empty)", kinds)},
                {"name", str("Name")},
                {"parent", kEntityArg},
                {"position", vec3("Local position (m)")},
                {"rotation", vec3("Local rotation, Euler degrees")},
                {"scale", vec3("Local scale")},
                {"components", {{"type", "object"}, {"description", "Components to add or set: {\"RigidBody\": {\"mass\": 2}, \"Light\": {}}"}}}}),
        [env, kinds](const Json& a) {
            EditorContext& c = env->ctx();
            std::string kind = argStr(a, "kind", "Empty");
            auto lowerOf = [](std::string t) {
                for (char& ch : t) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                return t;
            };
            auto it = std::find_if(kinds.begin(), kinds.end(), [&](const std::string& k) { return lowerOf(k) == lowerOf(kind); });
            if (it == kinds.end()) {
                std::string list;
                for (const std::string& k : kinds) list += (list.empty() ? "" : ", ") + k;
                throw ToolError("Unknown kind '" + kind + "'. Valid kinds: " + list);
            }
            kind = *it;
            ecs::Entity created;
            ToolResult r = edit(c, "Créer " + kind, [&] {
                Scene& s = c.scene();
                const ecs::Entity parent = a.contains("parent") && !a["parent"].is_null() ? entityArg(s, a, "parent") : ecs::Entity{};
                created = c.create(static_cast<CreateKind>(it - kinds.begin()), parent);
                if (created.isNull()) throw ToolError("Could not create " + kind);
                if (const std::string n = argStr(a, "name"); !n.empty()) s.registry().get<NameComponent>(created).name = n;
                auto& t = s.registry().get<TransformComponent>(created);
                if (auto p = argVec3(a, "position")) t.position = *p;
                if (auto r3 = argVec3(a, "rotation")) t.rotation = math::Quat::fromEuler({math::radians(r3->x), math::radians(r3->y), math::radians(r3->z)});
                if (auto sc = argVec3(a, "scale")) t.scale = *sc;
                if (a.contains("components") && a["components"].is_object())
                    for (auto ci = a["components"].begin(); ci != a["components"].end(); ++ci) {
                        const ComponentInfo* info = componentInfo(ci.key());
                        if (!componentData(s, created, *info) && !c.addComponent(created, info->name)) throw ToolError("Cannot add " + info->name);
                        applyFields(s, *info, componentData(s, created, *info), ci.value());
                    }
                c.selection().set(s.uuidOf(created));
                return ToolResult::json({{"id", idOf(s, created)}, {"path", pathOf(s, created)}}, "Created " + kind);
            });
            return r;
        });

    add("delete_entities", "Delete entities", "Deletes entities and their children.",
        schema({{"entities", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Ids, paths or names"}}}}, {"entities"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            if (!a.contains("entities") || !a["entities"].is_array() || a["entities"].empty()) throw ToolError("'entities' must be a non-empty array");
            return edit(c, "Supprimer", [&] {
                Scene& s = c.scene();
                std::vector<Uuid> ids;
                for (const Json& r : a["entities"]) ids.push_back(s.uuidOf(findEntity(s, r.get<std::string>())));
                c.selection().assign(ids);
                c.deleteSelection();
                return ToolResult::text("Deleted " + std::to_string(ids.size()) + " entit" + (ids.size() > 1 ? "ies" : "y") + " (and their children)");
            });
        },
        false, true);

    add("duplicate_entity", "Duplicate entity", "Duplicates an entity with its children; returns the copy's id.",
        schema({{"entity", kEntityArg}, {"offset", vec3("Move the copy by this (m)")}}, {"entity"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            return edit(c, "Dupliquer", [&] {
                Scene& s = c.scene();
                c.selection().set(s.uuidOf(entityArg(s, a, "entity")));
                c.duplicateSelection();
                const auto copies = c.selection().entities(s);
                if (copies.empty()) throw ToolError("Duplication failed");
                if (auto off = argVec3(a, "offset")) s.registry().get<TransformComponent>(copies[0]).position += *off;
                return ToolResult::json({{"id", idOf(s, copies[0])}, {"path", pathOf(s, copies[0])}}, "Duplicated");
            });
        });

    add("set_parent", "Set parent", "Moves an entity under another one (keeps its world placement), or to the root with parent null.",
        schema({{"entity", kEntityArg}, {"parent", {{"type", {"string", "null"}}, {"description", "New parent (id, path, name) or null for the root"}}}}, {"entity"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            return edit(c, "Reparenter", [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "entity");
                const ecs::Entity p = a.contains("parent") && !a["parent"].is_null() ? entityArg(s, a, "parent") : ecs::Entity{};
                if (!c.reparent(e, p)) throw ToolError("Cannot move it there (a parent cannot go under its own child)");
                return ToolResult::text("Now at " + pathOf(s, e));
            });
        });

    add("rename_entity", "Rename entity", "Renames an entity.", schema({{"entity", kEntityArg}, {"name", str("New name")}}, {"entity", "name"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            return edit(c, "Renommer", [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "entity");
                s.registry().get<NameComponent>(e).name = argStr(a, "name");
                return ToolResult::text("Renamed to " + pathOf(s, e));
            });
        });

    add("select", "Select", "Selects entities in the editor (the user sees them highlighted); focus moves the camera onto them.",
        schema({{"entities", {{"type", "array"}, {"items", {{"type", "string"}}}}}, {"focus", boolean("Frame them in the scene view (default true)")}}, {"entities"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            Scene& s = c.scene();
            std::vector<Uuid> ids;
            for (const Json& r : a.at("entities")) ids.push_back(s.uuidOf(findEntity(s, r.get<std::string>())));
            c.selection().assign(ids);
            if (argBool(a, "focus", true)) c.focusSelection();
            return ToolResult::text(std::to_string(ids.size()) + " selected");
        });

    // ================================================================ components
    add("list_component_types", "Component types",
        "Components that can be added, by category. With `component`, its fields (name, type, range, enum values, tooltip).",
        schema({{"component", str("Show this component's fields")}, {"category", str("Only this category (Core, Rendering, Physics...)")}}),
        [env](const Json& a) {
            const std::string one = argStr(a, "component");
            if (!one.empty()) {
                const ComponentInfo* info = componentInfo(one);
                Json fields = Json::array();
                for (const FieldInfo& f : info->fields) {
                    Json j{{"name", f.name}, {"type", typeName(f)}};
                    if (f.hasRange()) j["range"] = Json::array({f.rangeMin, f.rangeMax});
                    if (f.type == FieldType::Enum) {
                        Json v = Json::array();
                        for (const auto& e : f.enumEntries) v.push_back(e.name);
                        j["values"] = v;
                    }
                    if (!f.tooltip.empty()) j["help"] = f.tooltip;
                    fields.push_back(std::move(j));
                }
                return ToolResult::json({{"component", info->name}, {"category", info->category}, {"description", info->description}, {"fields", fields}});
            }
            const std::string cat = lower(argStr(a, "category"));
            std::map<std::string, std::vector<std::string>> byCat;
            for (const ComponentInfo* info : ComponentRegistry::instance().all()) {
                if (!info->userAddable) continue;
                if (!cat.empty() && lower(info->category) != cat) continue;
                byCat[info->category.empty() ? "Other" : info->category].push_back(info->name);
            }
            std::string out;
            for (auto& [k, v] : byCat) {
                std::sort(v.begin(), v.end());
                out += k + ": ";
                for (usize i = 0; i < v.size(); ++i) out += (i ? ", " : "") + v[i];
                out += "\n";
            }
            return ToolResult::text(out + "Use list_component_types with `component` for its fields.");
        },
        true);

    add("add_component", "Add component", "Adds a component (with optional field values). Errors if it is already there: use set_fields then.",
        schema({{"entity", kEntityArg}, {"component", str("Component name")}, {"fields", {{"type", "object"}, {"description", "{field: value}"}}}}, {"entity", "component"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const ComponentInfo* info = componentInfo(argStr(a, "component"));
            return edit(c, "Ajouter " + info->name, [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "entity");
                if (componentData(s, e, *info)) throw ToolError(nameOf(s, e) + " already has " + info->name + ": use set_fields");
                if (!c.addComponent(e, info->name)) throw ToolError("Cannot add " + info->name + " to " + nameOf(s, e));
                if (a.contains("fields")) applyFields(s, *info, componentData(s, e, *info), a["fields"]);
                return ToolResult::json(componentJson(s, {info, componentData(s, e, *info)}), "Added " + info->name + " to " + pathOf(s, e));
            });
        });

    add("remove_component", "Remove component", "Removes a component from an entity.",
        schema({{"entity", kEntityArg}, {"component", str("Component name")}}, {"entity", "component"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const ComponentInfo* info = componentInfo(argStr(a, "component"));
            return edit(c, "Retirer " + info->name, [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "entity");
                if (!componentData(s, e, *info)) throw ToolError(nameOf(s, e) + " has no " + info->name);
                if (!c.removeComponent(e, info->name)) throw ToolError("Cannot remove " + info->name);
                return ToolResult::text("Removed " + info->name + " from " + pathOf(s, e));
            });
        },
        false, true);

    add("set_fields", "Set fields",
        "Sets field values of one component, e.g. {\"entity\": \"Hero\", \"component\": \"Transform\", \"fields\": {\"position\": [0, 1, 0], \"rotation\": [0, 90, 0]}}. "
        "Returns the component after the change.",
        schema({{"entity", kEntityArg}, {"component", str("Component name")}, {"fields", {{"type", "object"}, {"description", "{field: value}"}}}}, {"entity", "component", "fields"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const ComponentInfo* info = componentInfo(argStr(a, "component"));
            return edit(c, "Modifier " + info->name, [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "entity");
                void* data = componentData(s, e, *info);
                if (!data) throw ToolError(nameOf(s, e) + " has no " + info->name + " (add_component first)");
                applyFields(s, *info, data, a.at("fields"));
                return ToolResult::json(componentJson(s, {info, data}), info->name + " of " + pathOf(s, e));
            });
        });

    // ================================================================ assets and files
    add("list_files", "List files", "Files of the project under a folder (default assets/), with sizes.",
        schema({{"folder", str("Project-relative folder or assets://... (default assets)")}, {"pattern", str("Only names containing this, e.g. .lua")}, {"recursive", boolean("Default true")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const ProjectFile dir = projectFile(c, argStr(a, "folder", "assets"));
            const std::string pattern = lower(argStr(a, "pattern"));
            std::error_code ec;
            if (!fs::is_directory(dir.absolute, ec)) throw ToolError("No folder " + dir.relative);
            std::string out;
            usize n = 0;
            auto visit = [&](const fs::directory_entry& d) {
                if (n >= 800) return;
                const std::string rel = fs::relative(d.path(), c.project().root(), ec).generic_string();
                if (rel.find("/.") != std::string::npos || rel.rfind(".", 0) == 0) return;
                if (!pattern.empty() && lower(rel).find(pattern) == std::string::npos) return;
                out += rel + (d.is_directory(ec) ? "/" : "  " + std::to_string(d.file_size(ec) / 1024) + " KB") + "\n";
                ++n;
            };
            if (argBool(a, "recursive", true)) {
                for (auto it = fs::recursive_directory_iterator(dir.absolute, ec); it != fs::recursive_directory_iterator(); it.increment(ec))
                    if (!ec) visit(*it);
            } else {
                for (const auto& d : fs::directory_iterator(dir.absolute, ec)) visit(d);
            }
            if (n >= 800) out += "… more: narrow with folder / pattern\n";
            return ToolResult::text(out.empty() ? "(nothing)" : "In scenes, an asset in assets/x is referenced as \"assets://x\".\n" + out);
        },
        true);

    add("read_file", "Read file", "Reads a text file of the project (Lua script, shader, scene, material, JSON...).",
        schema({{"path", str("Project-relative path or assets://...")}}, {"path"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const ProjectFile f = projectFile(c, argStr(a, "path"));
            std::error_code ec;
            if (!fs::is_regular_file(f.absolute, ec)) throw ToolError("No file " + f.relative);
            if (!textLike(f.absolute)) throw ToolError(f.relative + " is not a text file");
            if (fs::file_size(f.absolute, ec) > (1u << 20)) throw ToolError(f.relative + " is larger than 1 MB");
            return ToolResult::text(readFile(f.absolute));
        },
        true);

    add("write_file", "Write file",
        "Creates or replaces a text file of the project (Lua script, shader, material...). Undoable. Scripts under assets/scripts/ are attached with "
        "the Script component (field `script` = \"assets://scripts/name.lua\").",
        schema({{"path", str("Project-relative path or assets://...")}, {"content", str("Whole file content")}}, {"path", "content"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const ProjectFile f = projectFile(c, argStr(a, "path"));
            if (!textLike(f.absolute)) throw ToolError("Only text files (.lua, .agrshader, .json...) can be written");
            const std::string content = argStr(a, "content");
            if (content.size() > (4u << 20)) throw ToolError("Content larger than 4 MB");
            if (f.relative == Project::kFileName) throw ToolError("The project file is edited through the editor's settings");
            std::error_code ec;
            const bool existed = fs::exists(f.absolute, ec);
            const std::string before = existed ? readFile(f.absolute) : std::string();
            fs::create_directories(f.absolute.parent_path(), ec);
            {
                std::ofstream out(f.absolute, std::ios::binary | std::ios::trunc);
                if (!out) throw ToolError("Cannot write " + f.relative);
                out << content;
            }
            c.commitAssetFile("IA : écrire " + f.relative, f.uri, before, content);
            return ToolResult::text((existed ? "Replaced " : "Created ") + f.relative + " (" + std::to_string(content.size()) + " bytes)");
        });

    add("instantiate_asset", "Instantiate asset",
        "Places an asset in the scene: a 3D model (.glb .gltf .obj .fbx), a prefab (.agrprefab) or an image as a sprite (.png .jpg).",
        schema({{"asset", str("assets://... path (see list_files)")}, {"position", vec3("World position (m)")}, {"parent", kEntityArg}, {"name", str("Name")}}, {"asset"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            std::string uri = argStr(a, "asset");
            if (uri.rfind("assets/", 0) == 0) uri = "assets://" + uri.substr(7);
            const math::Vec3 pos = argVec3(a, "position").value_or(math::Vec3{});
            return edit(c, "Placer " + fs::path(uri).filename().string(), [&] {
                Scene& s = c.scene();
                const ecs::Entity parent = a.contains("parent") && !a["parent"].is_null() ? entityArg(s, a, "parent") : ecs::Entity{};
                const std::string ext = lower(fs::path(uri).extension().string());
                ecs::Entity e;
                if (isModelFile(uri)) {
                    auto* render = c.engine().service<RenderPlugin>();
                    const ModelAsset* model = render && render->models() ? render->models()->load(uri) : nullptr;
                    if (!model) throw ToolError("No model library (the renderer is not running)");
                    if (model->state != AssetState::Ready) throw ToolError("Cannot load " + uri + ": " + model->error);
                    e = c.instantiateModel(*model, pos, parent);
                } else if (ext == ".agrprefab") {
                    auto r = c.instantiatePrefab(uri, pos, parent);
                    if (!r) throw ToolError(r.error().message);
                    e = r.value();
                } else if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".webp") {
                    e = c.createSprite(uri, pos, parent);
                } else {
                    throw ToolError("Unsupported asset type " + ext + " (models, prefabs, images)");
                }
                if (e.isNull()) throw ToolError("Could not place " + uri);
                if (const std::string n = argStr(a, "name"); !n.empty()) s.registry().get<NameComponent>(e).name = n;
                c.selection().set(s.uuidOf(e));
                return ToolResult::json({{"id", idOf(s, e)}, {"path", pathOf(s, e)}}, "Placed " + uri);
            });
        });

    // ================================================================ play, console, view
    add("play", "Play", "Starts the game in the editor (scripts, physics, animation run). Changes made while playing are discarded by stop.",
        schema(Json::object()),
        [env](const Json&) {
            EditorContext& c = env->ctx();
            if (c.playState() != PlayState::Edit) return ToolResult::text("Already playing");
            if (env->hooks.play) env->hooks.play();
            else c.play();
            return ToolResult::text(c.playState() == PlayState::Edit ? "Could not start (see console_log)" : "Playing: use console_log and screenshot, then stop");
        });

    add("stop", "Stop", "Stops the game and restores the scene as it was before play.", schema(Json::object()),
        [env](const Json&) {
            EditorContext& c = env->ctx();
            if (c.playState() == PlayState::Edit) return ToolResult::text("Not playing");
            if (env->hooks.stop) env->hooks.stop();
            else c.stop();
            return ToolResult::text("Stopped");
        });

    add("console_log", "Console log",
        "Recent editor / game log lines (script errors, warnings, prints). Pass `since` (the cursor returned last time) to get only new lines.",
        schema({{"count", integer("Max lines (default 60)")}, {"min_level", strEnum("Lowest level (default info)", {"debug", "info", "warning", "error"})},
                {"since", integer("Cursor from a previous call")}, {"contains", str("Only lines containing this")}}),
        [env](const Json& a) {
            EditorContext* c = env->maybeCtx();
            if (!c) throw ToolError("Editor not ready");
            const auto& sink = c->engine().consoleLog();
            if (!sink) return ToolResult::text("No console");
            const std::string lvl = argStr(a, "min_level", "info");
            const LogLevel min = lvl == "debug" ? LogLevel::Debug : lvl == "warning" ? LogLevel::Warning : lvl == "error" ? LogLevel::Error : LogLevel::Info;
            const usize count = static_cast<usize>(std::clamp(argNum(a, "count", 60), 1.0, 1000.0));
            const std::string contains = lower(argStr(a, "contains"));
            const u64 total = sink->totalWritten();
            const auto entries = sink->snapshot();
            const u64 since = static_cast<u64>(std::max(0.0, argNum(a, "since", 0)));
            const u64 firstIndex = total - entries.size();  // index of entries[0] in the whole log
            std::vector<std::string> lines;
            for (usize i = 0; i < entries.size(); ++i) {
                if (firstIndex + i < since) continue;
                const auto& e = entries[i];
                if (e.level < min) continue;
                std::string line = "[" + std::to_string(static_cast<int>(e.timeSeconds * 10) / 10.0).substr(0, 6) + "s] " + levelName(e.level) + " " + e.channel + ": " + e.text;
                if (!contains.empty() && lower(line).find(contains) == std::string::npos) continue;
                lines.push_back(std::move(line));
            }
            if (lines.size() > count) lines.erase(lines.begin(), lines.end() - static_cast<long>(count));
            std::string out;
            for (const auto& l : lines) out += l + "\n";
            return ToolResult::text((out.empty() ? std::string("(no matching lines)\n") : out) + "cursor: " + std::to_string(total));
        },
        true);

    {
        mcp::Tool t;
        t.name = "screenshot";
        t.title = "Screenshot";
        t.description = "Image of the scene view (or the whole editor window) as the user sees it now. Use it to check what you built.";
        t.inputSchema = schema({{"view", strEnum("scene (default) or window", {"scene", "window"})},
                                {"max_size", integer("Longest side in pixels (default 1024, 256..2048)")},
                                {"wait_frames", integer("Frames to render first (default 2; more after play)")}});
        t.readOnly = true;
        t.idempotent = true;
        t.run = [env](const Json& a, mcp::Reply reply) {
            try {
                if (!env->hooks.screenshot) throw ToolError("Screenshots need the editor window");
                McpScreenshot req;
                req.sceneViewOnly = argStr(a, "view", "scene") != "window";
                req.maxSize = static_cast<u32>(std::clamp(argNum(a, "max_size", 1024), 256.0, 2048.0));
                req.waitFrames = static_cast<u32>(std::clamp(argNum(a, "wait_frames", 2), 0.0, 120.0));
                env->hooks.screenshot(req, [reply](Result<std::string> png) {
                    if (!png) reply(ToolResult::error("Screenshot failed: " + png.error().message));
                    else reply(ToolResult::image(png.value()));
                });
            } catch (const std::exception& e) {
                reply(ToolResult::error(e.what()));
            }
        };
        server.addTool(std::move(t));
    }

    {
        mcp::Tool t;
        t.name = "send_input";
        t.title = "Send input to the game";
        t.description =
            "Playtesting: holds keys in the running game (as if pressed on the keyboard) for a duration, then releases them, "
            "so scripts and input actions react. Call play first. Answers once the keys are released; follow with screenshot "
            "or get_entity to see the effect. Keys: A-Z, 0-9, Space, Return, Escape, Tab, Left, Right, Up, Down, LeftShift, LeftCtrl...";
        t.inputSchema = schema({{"keys", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Keys held together, e.g. [\"Right\", \"Space\"]"}}},
                                {"seconds", num("How long they stay held (default 0.15, max 10)")},
                                {"text", str("Text typed into the game (text fields), optional")}});
        t.run = [env](const Json& a, mcp::Reply reply) {
            try {
                EditorContext& c = env->ctx();
                if (c.playState() != PlayState::Playing) throw ToolError("The game is not running: call play first");
                if (!env->hooks.everyFrame) throw ToolError("Timed input needs the editor window");
                std::vector<Key> keys;
                std::string names;
                if (a.contains("keys") && a["keys"].is_array())
                    for (const Json& k : a["keys"]) {
                        const std::string n = k.is_string() ? k.get<std::string>() : std::string();
                        const Key key = parseKey(n);
                        if (key == Key::Unknown) throw ToolError("Unknown key '" + n + "' (examples: A, Space, Left, Return, LeftShift, 1)");
                        keys.push_back(key);
                        names += (names.empty() ? "" : "+") + std::string(keyName(key));
                    }
                const std::string text = argStr(a, "text");
                if (keys.empty() && text.empty()) throw ToolError("Give keys or text");
                const f64 hold = std::clamp(argNum(a, "seconds", 0.15), 0.02, 10.0);
                Input& input = c.engine().input();
                for (Key k : keys) input.setKey(k, true);
                if (!text.empty()) input.appendText(text);
                auto elapsed = std::make_shared<f64>(0.0);
                env->hooks.everyFrame([env, keys, hold, elapsed, names, text, reply](f64 dt) {
                    *elapsed += dt;
                    EditorContext* ctx = env->maybeCtx();  // looked up each frame: the project may have closed
                    const bool stopped = !ctx || ctx->playState() == PlayState::Edit;
                    if (*elapsed < hold && !stopped) {
                        for (Key k : keys) ctx->engine().input().setKey(k, true);  // a real key event must not cut it short
                        return true;
                    }
                    if (ctx)
                        for (Key k : keys) ctx->engine().input().setKey(k, false);
                    std::string what = names.empty() ? "text" : names;
                    if (!names.empty() && !text.empty()) what += " and text";
                    reply(stopped ? ToolResult::error("The game stopped while " + what + " was held")
                                  : ToolResult::text("Held " + what + " for " + std::to_string(static_cast<int>(*elapsed * 1000.0 + 0.5)) + " ms"));
                    return false;
                });
            } catch (const std::exception& e) {
                reply(ToolResult::error(e.what()));
            }
        };
        server.addTool(std::move(t));
    }

    add("click_ui", "Click a game UI button",
        "Playtesting: clicks a button (or any UI element) of the running game, exactly as a player's click: its onClick and the "
        "button's target message run. Call play first; find buttons with find_entities (component UIButton).",
        schema({{"entity", kEntityArg}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            if (c.playState() != PlayState::Playing) throw ToolError("The game is not running: call play first");
            Scene& s = c.scene();
            const ecs::Entity e = entityArg(s, a, "entity");
            if (!s.isActiveInHierarchy(e)) throw ToolError(nameOf(s, e) + " is hidden (inactive): a player could not click it");
            c.engine().events().publish(UIClickEvent{e});
            return ToolResult::text("Clicked " + pathOf(s, e));
        });

    add("set_camera", "Set editor camera", "Points the scene view camera: at an entity (focus) or a target with distance and angles.",
        schema({{"focus", kEntityArg}, {"target", vec3("Point looked at")}, {"distance", num("Distance (m)")},
                {"yaw", num("Degrees around Y")}, {"pitch", num("Degrees, negative looks down")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            Scene& s = c.scene();
            if (a.contains("focus") && !a["focus"].is_null()) {
                c.selection().set(s.uuidOf(entityArg(s, a, "focus")));
                c.focusSelection();
            }
            auto& cam = c.camera();
            if (auto t = argVec3(a, "target")) cam.target = *t;
            if (a.contains("distance")) cam.distance = std::max(0.1f, static_cast<float>(argNum(a, "distance", cam.distance)));
            if (a.contains("yaw")) cam.yaw = math::radians(static_cast<float>(argNum(a, "yaw", 0)));
            if (a.contains("pitch")) cam.pitch = math::radians(std::clamp(static_cast<float>(argNum(a, "pitch", 0)), -89.0f, 89.0f));
            return ToolResult::text("Camera at " + std::to_string(cam.distance).substr(0, 5) + " m from [" + std::to_string(cam.target.x).substr(0, 5) + ", " +
                                    std::to_string(cam.target.y).substr(0, 5) + ", " + std::to_string(cam.target.z).substr(0, 5) + "]");
        });

    add("undo", "Undo", "Undoes the last change(s), yours or the user's (steps default 1).", schema({{"steps", integer("How many")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            int n = 0;
            for (int i = 0; i < static_cast<int>(argNum(a, "steps", 1)); ++i) n += c.undo() ? 1 : 0;
            return ToolResult::text(std::to_string(n) + " step(s) undone" + (c.undoStack().canUndo() ? ", next: " + c.undoStack().undoLabel() : ""));
        });

    add("redo", "Redo", "Redoes undone changes (steps default 1).", schema({{"steps", integer("How many")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            int n = 0;
            for (int i = 0; i < static_cast<int>(argNum(a, "steps", 1)); ++i) n += c.redo() ? 1 : 0;
            return ToolResult::text(std::to_string(n) + " step(s) redone");
        });

    // ================================================================ procedural generation
    add("generate_terrain", "Generate terrain",
        "Generates a terrain relief (presets: plains, hills, mountains, island, canyons, dunes) with erosion and automatic painting. "
        "Without `entity`, creates a Terrain entity. Deterministic for a given seed.",
        schema({{"entity", kEntityArg},
                {"preset", strEnum("Relief preset (default hills)", {"plains", "hills", "mountains", "island", "canyons", "dunes"})},
                {"seed", integer("Random seed")},
                {"size", num("Width in meters (new terrain only, default 64)")},
                {"amplitude", num("Height range override (m)")},
                {"erosion", boolean("Hydraulic and thermal erosion (default true; slow on big terrains)")},
                {"name", str("Name of the new terrain entity")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            static const std::pair<const char*, procgen::TerrainPreset> presets[] = {
                {"plains", procgen::TerrainPreset::Plains}, {"hills", procgen::TerrainPreset::Hills}, {"mountains", procgen::TerrainPreset::Mountains},
                {"island", procgen::TerrainPreset::Island}, {"canyons", procgen::TerrainPreset::Canyons}, {"dunes", procgen::TerrainPreset::Dunes}};
            const std::string pname = argStr(a, "preset", "hills");
            procgen::TerrainPreset preset = procgen::TerrainPreset::Hills;
            bool found = false;
            for (const auto& [n, p] : presets)
                if (pname == n) preset = p, found = true;
            if (!found) throw ToolError("Unknown preset '" + pname + "'. Valid presets: plains, hills, mountains, island, canyons, dunes");
            return edit(c, "Générer un terrain", [&] {
                Scene& s = c.scene();
                ecs::Entity e = a.contains("entity") && !a["entity"].is_null() ? entityArg(s, a, "entity") : c.create(CreateKind::Terrain);
                auto* t = s.registry().tryGet<TerrainComponent>(e);
                if (!t) throw ToolError(nameOf(s, e) + " has no Terrain component");
                if (!a.contains("entity") && a.contains("size")) t->size = std::clamp(static_cast<float>(argNum(a, "size", 64)), 4.0f, 4096.0f);
                if (const std::string n = argStr(a, "name"); !n.empty()) s.registry().get<NameComponent>(e).name = n;
                procgen::TerrainGenSettings st = procgen::terrainPresetSettings(preset, static_cast<u32>(argNum(a, "seed", 1337)));
                if (a.contains("amplitude")) st.amplitude = static_cast<float>(argNum(a, "amplitude", st.amplitude));
                if (!argBool(a, "erosion", true)) st.hydraulic.droplets = 0, st.thermalIterations = 0;
                const procgen::TerrainGenReport r = procgen::generateTerrain(*t, st);
                return ToolResult::json({{"id", idOf(s, e)}, {"minHeight", round3(r.minHeight)}, {"maxHeight", round3(r.maxHeight)}, {"milliseconds", round3(r.milliseconds)}},
                                        "Terrain " + pname + " generated on " + pathOf(s, e));
            });
        });

    add("build_dungeon", "Build dungeon",
        "Generates a connected dungeon (rooms, corridors, doors, start, exit, enemy and treasure markers) on a GridMap (3D) or a Tilemap (2D). "
        "Without `entity`, creates a GridMap in 3D projects or a Tilemap in 2D ones.",
        schema({{"entity", kEntityArg}, {"seed", integer("Random seed")}, {"width", integer("Cells (default 40)")}, {"height", integer("Cells (default 30)")},
                {"loops", num("0..1 extra corridors (default 0.2)")}, {"corridor_width", integer("1..3")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            procgen::DungeonSettings d;
            d.seed = static_cast<u32>(argNum(a, "seed", 7));
            d.width = std::clamp(static_cast<i32>(argNum(a, "width", 40)), 12, 256);
            d.height = std::clamp(static_cast<i32>(argNum(a, "height", 30)), 12, 256);
            d.loops = std::clamp(static_cast<float>(argNum(a, "loops", 0.2)), 0.0f, 1.0f);
            d.corridorWidth = std::clamp(static_cast<i32>(argNum(a, "corridor_width", 1)), 1, 3);
            return edit(c, "Générer un donjon", [&] {
                Scene& s = c.scene();
                ecs::Entity e;
                if (a.contains("entity") && !a["entity"].is_null()) e = entityArg(s, a, "entity");
                else e = c.create(c.project().settings().mode == ProjectMode::Mode2D ? CreateKind::Tilemap : CreateKind::GridMap);
                const procgen::Dungeon dungeon = procgen::generateDungeon(d);
                if (s.registry().tryGet<GridMapComponent>(e)) {
                    const DungeonBuildReport r = buildDungeonOnGridMap(s, e, dungeon, DungeonBuild3D{});
                    return ToolResult::json({{"id", idOf(s, e)}, {"rooms", dungeon.rooms.size()}, {"pieces", r.pieces}, {"markers", r.markers}},
                                            "Dungeon built on GridMap " + pathOf(s, e) + " (markers: Départ, Sortie, Ennemi n, Trésor n)");
                }
                if (auto* tiles = s.registry().tryGet<TilemapComponent>(e)) {
                    buildDungeonOnTilemap(*tiles, dungeon, DungeonBuild2D{});
                    return ToolResult::json({{"id", idOf(s, e)}, {"rooms", dungeon.rooms.size()}}, "Dungeon painted on Tilemap " + pathOf(s, e));
                }
                throw ToolError(nameOf(s, e) + " is neither a GridMap nor a Tilemap");
            });
        });

    add("scatter", "Scatter on terrain",
        "Spreads copies of an asset (model, prefab, or the built-in cube / sphere) over a terrain with a minimum spacing, avoiding steep slopes and holes.",
        schema({{"terrain", kEntityArg}, {"asset", str("assets://... model or prefab, or cube / sphere")}, {"min_distance", num("Spacing (m, default 3)")},
                {"max_slope", num("Degrees (default 30)")}, {"max_count", integer("Default 300")}, {"seed", integer("Random seed")},
                {"min_scale", num("Default 0.8")}, {"max_scale", num("Default 1.25")}}, {"terrain", "asset"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            return edit(c, "Disperser", [&] {
                Scene& s = c.scene();
                const ecs::Entity t = entityArg(s, a, "terrain");
                if (!s.registry().tryGet<TerrainComponent>(t)) throw ToolError(nameOf(s, t) + " has no Terrain");
                ScatterOnTerrain o;
                o.asset = argStr(a, "asset");
                o.poisson.minDistance = std::max(0.2f, static_cast<float>(argNum(a, "min_distance", 3)));
                o.poisson.seed = static_cast<u32>(argNum(a, "seed", 1));
                o.maxSlopeDegrees = static_cast<float>(argNum(a, "max_slope", 30));
                o.maxCount = static_cast<u32>(std::clamp(argNum(a, "max_count", 300), 1.0, 5000.0));
                o.minScale = static_cast<float>(argNum(a, "min_scale", 0.8));
                o.maxScale = static_cast<float>(argNum(a, "max_scale", 1.25));
                u32 placed = 0;
                const ecs::Entity g = scatterOnTerrain(s, t, o, &placed);
                return ToolResult::json({{"group", s.valid(g) ? Json(idOf(s, g)) : Json(nullptr)}, {"placed", placed}}, std::to_string(placed) + " placed");
            });
        });

    add("wfc_fill", "Wave function collapse",
        "Refills a Tilemap by wave function collapse: learns which tiles may touch from what is painted, then generates a new layout that follows the same rules.",
        schema({{"tilemap", kEntityArg}, {"width", integer("New width (0: keep)")}, {"height", integer("New height (0: keep)")}, {"seed", integer("Random seed")}}, {"tilemap"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            return edit(c, "WFC", [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "tilemap");
                auto* tiles = s.registry().tryGet<TilemapComponent>(e);
                if (!tiles) throw ToolError(nameOf(s, e) + " is not a Tilemap");
                procgen::WfcSettings w;
                w.seed = static_cast<u32>(argNum(a, "seed", 1));
                w.width = static_cast<i32>(argNum(a, "width", 0));
                w.height = static_cast<i32>(argNum(a, "height", 0));
                i32 attempts = 0;
                if (auto err = wfcFillTilemap(*tiles, w, &attempts)) throw ToolError(*err);
                return ToolResult::text("Filled in " + std::to_string(attempts) + " attempt(s)");
            });
        });

    add("setup_control_rig", "Set up control rig",
        "Adds a motion-driven leg rig to a character (feet planted on the ground, no foot sliding, pelvis and lean follow the motion): finds "
        "the bones by name (Mixamo, Rigify, Unreal, French) and applies a preset.",
        schema({{"entity", kEntityArg}, {"preset", strEnum("Tuning (default walk)", {"walk", "run", "heavy", "cartoon"})}}, {"entity"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            const std::string pid = argStr(a, "preset", "walk");
            const ControlRigPreset* preset = nullptr;
            for (const auto& p : controlRigPresets())
                if (pid == p.id) preset = &p;
            if (!preset) throw ToolError("Unknown preset " + pid);
            return edit(c, "Control rig", [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "entity");
                if (!s.registry().tryGet<ControlRig3DComponent>(e) && !c.addComponent(e, "ControlRig3D")) throw ToolError("Cannot add ControlRig3D");
                auto& rig = s.registry().get<ControlRig3DComponent>(e);
                std::string report;
                const bool ok = autoConfigureControlRig(s, e, rig, &report);
                applyControlRigPreset(rig, *preset);
                if (!ok) return ToolResult::error("ControlRig3D added but the legs were not found:\n" + report);
                return ToolResult::text("Control rig ready (" + std::string(preset->name) + ")\n" + report);
            });
        });

    add("check_script", "Check Lua script",
        "Compiles a Lua script without running it: syntax errors, and reads of undefined globals (typos such as `slef`). Give a project file or the code itself.",
        schema({{"path", str("Project-relative path or assets://... of a .lua file")}, {"code", str("Lua source (instead of path)")}}),
        [env](const Json& a) {
            std::string code = argStr(a, "code"), name = "script";
            if (code.empty()) {
                EditorContext& c = env->ctx();
                const ProjectFile f = projectFile(c, argStr(a, "path"));
                std::error_code ec;
                if (!fs::is_regular_file(f.absolute, ec)) throw ToolError("No file " + f.relative);
                code = readFile(f.absolute);
                name = f.relative;
            }
            EditorContext* c = env->maybeCtx();
            ScriptEngine* scripts = nullptr;
            if (c)
                if (auto* sp = c->engine().service<ScriptPlugin>()) scripts = sp->scripts();
            VirtualFileSystem vfs;
            std::unique_ptr<ScriptEngine> own;
            if (!scripts) own = std::make_unique<ScriptEngine>(vfs), scripts = own.get();
            if (auto err = scripts->checkSyntax(code, name)) return ToolResult::error("Syntax error line " + std::to_string(err->line) + ": " + err->message);
            const auto warnings = scripts->lint(code, name);
            if (warnings.empty()) return ToolResult::text("OK: compiles, no undefined globals");
            std::string out = "Compiles, with warnings:\n";
            for (const auto& w : warnings) out += "  line " + std::to_string(w.line) + ": " + w.message + "\n";
            return ToolResult::text(out);
        },
        true);

    // ================================================================ playtest: pointer, script state
    {
        mcp::Tool t;
        t.name = "pointer";
        t.title = "Click or drag in the game";
        t.description =
            "Playtesting: moves the mouse in the running game's view and clicks, holds or drags, as a player would (aiming, "
            "dragging a slider, picking an object, swipes). x and y are 0..1 across the game view (0, 0 = top-left). Call play first.";
        t.inputSchema = schema({{"x", num("0..1 from the left of the game view")}, {"y", num("0..1 from the top")},
                                {"action", strEnum("click (default), hold (press for seconds), drag (to toX, toY over seconds), move", {"click", "hold", "drag", "move"})},
                                {"toX", num("drag: end x (0..1)")}, {"toY", num("drag: end y (0..1)")},
                                {"seconds", num("hold / drag duration (default 0.3, max 10)")},
                                {"button", strEnum("Mouse button (default left)", {"left", "right", "middle"})}},
                               {"x", "y"});
        t.run = [env](const Json& a, mcp::Reply reply) {
            try {
                EditorContext& c = env->ctx();
                if (c.playState() != PlayState::Playing) throw ToolError("The game is not running: call play first");
                if (!env->hooks.everyFrame) throw ToolError("Pointer input needs the editor window");
                const std::string action = argStr(a, "action", "click");
                const std::string bname = argStr(a, "button", "left");
                const MouseButton button = bname == "right" ? MouseButton::Right : bname == "middle" ? MouseButton::Middle : MouseButton::Left;
                auto unit = [&](const char* k, double def) {
                    const double v = argNum(a, k, def);
                    if (v < 0.0 || v > 1.0) throw ToolError(std::string("'") + k + "' is 0..1 across the game view");
                    return static_cast<float>(v);
                };
                const math::Vec2 from{unit("x", 0.5), unit("y", 0.5)};
                const math::Vec2 to = action == "drag" ? math::Vec2{unit("toX", from.x), unit("toY", from.y)} : from;
                const f64 seconds = std::clamp(argNum(a, "seconds", action == "click" ? 0.05 : 0.3), 0.02, 10.0);
                // The game view in window coordinates (editor Play: the scene view; else the window).
                math::Vec4 rect{0.0f, 0.0f, 0.0f, 0.0f};
                if (auto* ui = c.engine().service<UIPlugin>(); ui && ui->viewportRect()) rect = *ui->viewportRect();
                else {
                    const math::Vec2 ws = c.engine().platform().windowSize();
                    rect = {0.0f, 0.0f, ws.x, ws.y};
                }
                auto at = [rect](math::Vec2 p) { return math::Vec2{rect.x + p.x * rect.z, rect.y + p.y * rect.w}; };
                Input& input = c.engine().input();
                input.setMousePosition(at(from));
                auto elapsed = std::make_shared<f64>(0.0);
                auto frame = std::make_shared<int>(0);
                env->hooks.everyFrame([env, action, button, from, to, seconds, at, elapsed, frame, reply](f64 dt) {
                    EditorContext* ctx = env->maybeCtx();
                    if (!ctx || ctx->playState() == PlayState::Edit) {
                        if (ctx) ctx->engine().input().setMouseButton(button, false);
                        reply(ToolResult::error("The game stopped during the pointer action"));
                        return false;
                    }
                    Input& in = ctx->engine().input();
                    ++*frame;
                    if (action == "move") {
                        in.setMousePosition(at(from));
                        reply(ToolResult::text("Pointer moved"));
                        return false;
                    }
                    if (*frame == 1) {  // pressed after one frame at the position (hover first, like a player)
                        in.setMousePosition(at(from));
                        in.setMouseButton(button, true);
                        return true;
                    }
                    *elapsed += dt;
                    const float k = static_cast<float>(std::min(1.0, *elapsed / seconds));
                    in.setMousePosition(at(from + (to - from) * k));
                    if (*elapsed < seconds) return true;
                    in.setMouseButton(button, false);
                    char buf[160];
                    if (action == "drag") std::snprintf(buf, sizeof buf, "Dragged from (%.2f, %.2f) to (%.2f, %.2f) in %.2f s", from.x, from.y, to.x, to.y, *elapsed);
                    else std::snprintf(buf, sizeof buf, "%s at (%.2f, %.2f)", action == "hold" ? "Held" : "Clicked", from.x, from.y);
                    reply(ToolResult::text(buf));
                    return false;
                });
            } catch (const std::exception& e) {
                reply(ToolResult::error(e.what()));
            }
        };
        server.addTool(std::move(t));
    }

    add("script_state", "Read or change a script's variables",
        "While the game runs: the `self` fields of an entity's Lua script (health, score, state machines...). With `set` "
        "({field: value}), changes them live to test a situation (low health, a boss phase). Values: booleans, numbers, strings, null, small tables.",
        schema({{"entity", kEntityArg}, {"set", {{"type", "object"}, {"description", "Fields to change"}}}}, {"entity"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            if (c.playState() == PlayState::Edit) throw ToolError("Scripts run only while playing: call play first");
            auto* sp = c.engine().service<ScriptPlugin>();
            if (!sp || !sp->scripts()) throw ToolError("Scripts are not enabled");
            Scene& s = c.scene();
            const ecs::Entity e = entityArg(s, a, "entity");
            if (a.contains("set") && a["set"].is_object())
                for (auto it = a["set"].begin(); it != a["set"].end(); ++it)
                    if (Status st = sp->scripts()->setField(e, it.key(), it.value()); !st) throw ToolError(it.key() + ": " + st.error().message);
            auto f = sp->scripts()->fields(e);
            if (!f) throw ToolError(nameOf(s, e) + ": " + f.error().message);
            return ToolResult::json(f.value(), pathOf(s, e));
        });

    // ================================================================ mechanics
    add("setup_character", "Set up a playable character",
        "Gives an entity the engine's character mechanics in one undo step: CharacterController3D (capsule), Traversal3D "
        "(run, jump, coyote time, dash with i-frames, wall run, ledge grab and climb, swimming, grappling hook), Health3D, "
        "Combat3D (buffered melee combos, hitstop, knockback) and, when the entity has a skeleton, a Ragdoll3D built from its "
        "bones (hit reactions, death, getting up). player = false makes an AI-driven character (no input; scripts set the inputs).",
        schema({{"entity", kEntityArg}, {"player", boolean("Reads the player's input (default true)")},
                {"combo", str("Combat3D combo, e.g. \"jab 8, cross 10, uppercut 22\"")}, {"team", integer("Team (no friendly fire)")},
                {"maxHealth", num("Hit points (default 100)")}, {"ragdoll", boolean("Build a ragdoll from the skeleton (default true)")},
                {"abilities", {{"type", "object"}, {"description", "Traversal3D fields to change, e.g. {\"enableWallRun\": false, \"enableGrapple\": false}"}}}},
               {"entity"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            return edit(c, "Personnage", [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "entity");
                std::string report = "Character " + pathOf(s, e) + ":\n";
                for (const char* comp : {"CharacterController3D", "Traversal3D", "Health3D", "Combat3D"}) {
                    if (const ComponentInfo* info = ComponentRegistry::instance().find(comp); info && !componentData(s, e, *info)) {
                        if (!c.addComponent(e, comp)) throw ToolError(std::string("Cannot add ") + comp);
                        report += std::string("  + ") + comp + "\n";
                    }
                }
                const bool player = argBool(a, "player", true);
                auto& t = s.registry().get<Traversal3DComponent>(e);
                t.autoInput = player;
                auto& cb = s.registry().get<Combat3DComponent>(e);
                cb.autoInput = player;
                if (a.contains("combo")) cb.combo = argStr(a, "combo");
                auto& h = s.registry().get<Health3DComponent>(e);
                h.maxHealth = static_cast<float>(argNum(a, "maxHealth", h.maxHealth));
                if (a.contains("team")) h.team = static_cast<i32>(argNum(a, "team", 0));
                if (a.contains("abilities") && a["abilities"].is_object()) {
                    const ComponentInfo* info = componentInfo("Traversal3D");
                    applyFields(s, *info, componentData(s, e, *info), a["abilities"]);
                }
                if (argBool(a, "ragdoll", true)) {
                    // Built once here to check the skeleton, then removed: the game builds it at
                    // play (the parts are runtime entities, never saved with the scene).
                    Ragdoll3DComponent probe;
                    std::string rep;
                    const bool ok = buildRagdoll3D(s, e, probe, &rep);
                    const i32 parts = probe.partCount;
                    clearRagdoll3D(s, probe);
                    s.flushDestroyed();
                    if (ok) {
                        if (!s.registry().has<Ragdoll3DComponent>(e) && !c.addComponent(e, "Ragdoll3D")) throw ToolError("Cannot add Ragdoll3D");
                        report += "  + Ragdoll3D (" + std::to_string(parts) + " parts, built when the game starts)\n";
                    } else {
                        report += "  no ragdoll: " + rep + "\n";
                    }
                }
                report += player ? "Player input: move, jump (Space), run (Shift), dash (F), grapple (E / right click), attack (J / left click)."
                                 : "AI character: set Traversal3D.inputMove / inputJump... and Combat3D.attack from a script.";
                return ToolResult::text(report);
            });
        });

    add("make_destructible", "Make destructible",
        "Makes an object break into real convex pieces (Voronoi) when hit hard, when its health runs out (combat) or from a "
        "script. Adds a dynamic rigid body and a collider when missing.",
        schema({{"entity", kEntityArg}, {"pieces", integer("Pieces (default 14)")}, {"breakSpeed", num("Impact speed that breaks it, m/s (default 7, 0 = never)")},
                {"maxHealth", num("> 0: breaks when combat damage reaches it")}, {"explosion", num("m/s outward given to the pieces")}},
               {"entity"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            return edit(c, "Destructible", [&] {
                Scene& s = c.scene();
                const ecs::Entity e = entityArg(s, a, "entity");
                std::string added;
                for (const char* comp : {"RigidBody", "Collider", "Destructible3D"}) {
                    const ComponentInfo* info = ComponentRegistry::instance().find(comp);
                    if (info && !componentData(s, e, *info)) {
                        if (!c.addComponent(e, comp)) throw ToolError(std::string("Cannot add ") + comp);
                        added += std::string(" ") + comp;
                    }
                }
                auto& d = s.registry().get<Destructible3DComponent>(e);
                d.pieces = std::clamp(static_cast<i32>(argNum(a, "pieces", d.pieces)), 1, 128);
                d.breakSpeed = static_cast<float>(argNum(a, "breakSpeed", d.breakSpeed));
                d.maxHealth = static_cast<float>(argNum(a, "maxHealth", d.maxHealth));
                d.explosion = static_cast<float>(argNum(a, "explosion", d.explosion));
                return ToolResult::text(pathOf(s, e) + " breaks into " + std::to_string(d.pieces) + " pieces" + (added.empty() ? "" : " (added" + added + ")"));
            });
        });

    add("damage", "Damage an entity",
        "While the game runs: hits an entity's Health3D / Destructible3D as a weapon would (i-frames, armor, knockback, stagger, "
        "death into ragdoll, breaking). Answers what happened.",
        schema({{"entity", kEntityArg}, {"amount", num("Damage")}, {"attacker", kEntityArg}, {"knockback", num("m/s pushed away from the attacker")},
                {"launch", num("m/s upward")}},
               {"entity", "amount"}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            if (c.playState() == PlayState::Edit) throw ToolError("Damage needs the game running: call play first");
            Scene& s = c.scene();
            DamageInfo3D info;
            info.target = entityArg(s, a, "entity");
            info.amount = static_cast<float>(argNum(a, "amount", 10.0));
            info.point = s.worldMatrix(info.target).translation();
            if (a.contains("attacker") && !a["attacker"].is_null()) {
                info.attacker = entityArg(s, a, "attacker");
                info.direction = info.point - s.worldMatrix(info.attacker).translation();
            }
            info.knockback = static_cast<float>(argNum(a, "knockback", 0.0));
            info.launch = static_cast<float>(argNum(a, "launch", 0.0));
            auto* phys = c.engine().service<Physics3DPlugin>();
            const Damage3DEvent ev = applyDamage3D(s, phys ? &phys->world() : nullptr, info);
            if (!ev.blocked) c.engine().events().publish(ev);  // scripts' onDamaged / onDeath
            Json j{{"amount", ev.amount}, {"killed", ev.killed}, {"blocked", ev.blocked}, {"staggered", ev.staggered}};
            const ecs::Entity target = damageReceiver3D(s, info.target);
            if (target)
                if (const auto* h = s.registry().tryGet<Health3DComponent>(target)) j["health"] = h->health;
            return ToolResult::json(j, ev.blocked ? "blocked (i-frames, dodge, same team or no health)" : "hit");
        });

    add("gameplay", "Game progression",
        "The game's progression shared by the scripts: variables, inventory, quests, dialogue (agr.vars / agr.inventory / "
        "agr.quests / agr.dialogue). Without `action`: the whole state. Actions change it, e.g. to test a quest's end or a "
        "dialogue branch: set_var {name, value}, apply {effects}, give {item, count}, take {item, count}, start_quest {quest}, "
        "progress {quest, objective, count}, complete_quest {quest}, start_dialogue {name, node}, choose {option (1-based)}, "
        "advance, load {kind: items|quests|dialogue, path, name}, reset.",
        schema({{"action", strEnum("What to do (none: read)", {"set_var", "apply", "give", "take", "start_quest", "progress", "complete_quest",
                                                               "start_dialogue", "choose", "advance", "load", "reset"})},
                {"name", str("Variable or dialogue name")}, {"value", {{"description", "Variable value (boolean, number or string)"}}},
                {"effects", str("Effects, e.g. \"gold += 10; met_king = true\"")}, {"item", str("Item id")}, {"count", integer("Count (default 1)")},
                {"quest", str("Quest id")}, {"objective", str("Objective id")}, {"node", str("Dialogue node to start at")},
                {"option", integer("Dialogue option, from 1")}, {"kind", strEnum("load: data kind", {"items", "quests", "dialogue"})},
                {"path", str("load: assets://... JSON file")}}),
        [env](const Json& a) {
            EditorContext& c = env->ctx();
            auto* sp = c.engine().service<ScriptPlugin>();
            if (!sp || !sp->scripts()) throw ToolError("Scripts are not enabled");
            GameplayState& g = sp->scripts()->gameplay();
            const std::string action = argStr(a, "action");
            auto check = [](Status st) { if (!st) throw ToolError(st.error().message); };
            const u32 count = static_cast<u32>(std::max(1.0, argNum(a, "count", 1.0)));
            std::string done;
            if (action == "set_var") {
                const std::string n = argStr(a, "name");
                if (n.empty()) throw ToolError("Give the variable's name");
                const Json& v = a.contains("value") ? a["value"] : Json();
                if (v.is_boolean()) g.vars().setBool(n, v.get<bool>());
                else if (v.is_number()) g.vars().setNumber(n, v.get<double>());
                else if (v.is_string()) g.vars().setString(n, v.get<std::string>());
                else g.vars().erase(n);
                done = "set " + n;
            } else if (action == "apply") { check(g.vars().apply(argStr(a, "effects"))); done = "applied";
            } else if (action == "give") {
                const std::string id = argStr(a, "item");
                if (!g.items().find(id)) throw ToolError("Unknown item '" + id + "' (load the items first)");
                done = "gave " + std::to_string(g.inventory().add(id, count)) + " " + id;
            } else if (action == "take") { done = "took " + std::to_string(g.inventory().remove(argStr(a, "item"), count));
            } else if (action == "start_quest") { check(g.quests().start(argStr(a, "quest"))); done = "quest started";
            } else if (action == "progress") { check(g.quests().progress(argStr(a, "quest"), argStr(a, "objective"), count)); done = "progressed";
            } else if (action == "complete_quest") { check(g.quests().complete(argStr(a, "quest"))); done = "quest completed";
            } else if (action == "start_dialogue") { check(g.startDialogue(argStr(a, "name"), argStr(a, "node"))); done = "dialogue started";
            } else if (action == "choose" || action == "advance") {
                DialogueRunner* r = g.dialogue();
                if (!r || !r->active()) throw ToolError("No dialogue is playing");
                if (action == "advance") check(r->advance());
                else check(r->choose(static_cast<usize>(std::max(1.0, argNum(a, "option", 1.0)) - 1)));
                done = action == "advance" ? "advanced" : "chosen";
            } else if (action == "load") {
                const std::string kind = argStr(a, "kind"), path = argStr(a, "path");
                auto text = c.engine().vfs().readText(path);
                if (!text) throw ToolError(path + ": " + text.error().message);
                if (kind == "items") check(g.loadItems(text.value()));
                else if (kind == "quests") check(g.loadQuests(text.value()));
                else if (kind == "dialogue") check(g.loadDialogue(argStr(a, "name", "dialogue"), text.value()));
                else throw ToolError("kind is items, quests or dialogue");
                done = "loaded " + kind;
            } else if (action == "reset") { g.reset(); done = "new game";
            } else if (!action.empty()) throw ToolError("Unknown action " + action);
            // The state, compact.
            Json j = Json::object();
            Json vars = Json::object();
            for (const auto& [k, v] : g.vars().values()) {
                if (v.type == GameValue::Type::Bool) vars[k] = v.boolean;
                else if (v.type == GameValue::Type::Number) vars[k] = v.number;
                else vars[k] = v.asString();
            }
            j["variables"] = vars;
            Json bag = Json::array();
            for (usize i = 0; i < g.inventory().size(); ++i)
                if (!g.inventory().slot(i).empty()) bag.push_back({{"slot", i + 1}, {"item", g.inventory().slot(i).id}, {"count", g.inventory().slot(i).count}});
            j["inventory"] = bag;
            j["equipment"] = g.inventory().equipment();
            Json quests = Json::array();
            for (const QuestDef& q : g.questDatabase().quests()) {
                Json objs = Json::array();
                for (const QuestObjective& o : q.objectives)
                    objs.push_back({{"id", o.id}, {"progress", g.quests().objectiveProgress(q.id, o.id)}, {"target", o.target}});
                quests.push_back({{"id", q.id}, {"state", questStateName(g.quests().state(q.id))}, {"objectives", objs}});
            }
            j["quests"] = quests;
            if (const DialogueRunner* r = g.dialogue(); r && r->active()) {
                Json opts = Json::array();
                for (const DialogueOption& o : r->options()) opts.push_back({{"text", o.text}, {"enabled", o.enabled}});
                j["dialogue"] = {{"name", g.dialogueName()}, {"speaker", r->speaker()}, {"text", r->text()}, {"options", opts}};
            }
            j["items"] = g.items().size();
            return ToolResult::json(j, done.empty() ? "state" : done);
        });

    // ================================================================ reference
    add("lua_api", "Lua API reference",
        "Reference of the Lua scripting API and of every component. Without `search`: the list of sections. With `search`: the sections containing it.",
        schema({{"search", str("Word to look for, e.g. agr.input, physics, onUpdate")}}),
        [env](const Json& a) {
            static std::string md;
            if (md.empty()) {
                EditorContext* c = env->maybeCtx();
                ScriptEngine* scripts = nullptr;
                if (c)
                    if (auto* sp = c->engine().service<ScriptPlugin>()) scripts = sp->scripts();
                if (scripts) md = apiReferenceMarkdown(scripts);
                else {
                    VirtualFileSystem vfs;
                    ScriptEngine tmp(vfs);
                    md = apiReferenceMarkdown(&tmp);
                }
            }
            std::vector<std::pair<std::string, std::string>> sections;  // heading, body
            std::istringstream in(md);
            std::string line;
            while (std::getline(in, line)) {
                if (line.rfind("#", 0) == 0) sections.emplace_back(line, "");
                else if (!sections.empty()) sections.back().second += line + "\n";
            }
            const std::string q = lower(argStr(a, "search"));
            std::string out;
            if (q.empty()) {
                for (const auto& [h, b] : sections) out += h + "\n";
                return ToolResult::text(out + "\nCall lua_api with `search` to read sections.");
            }
            for (const auto& [h, b] : sections)
                if (lower(h).find(q) != std::string::npos || lower(b).find(q) != std::string::npos) {
                    if (out.size() > 24000) {
                        out += "\n… more sections match: refine the search\n";
                        break;
                    }
                    out += h + "\n" + b + "\n";
                }
            return ToolResult::text(out.empty() ? "Nothing matches '" + q + "'" : out);
        },
        true);
}

} // namespace agr::editor
