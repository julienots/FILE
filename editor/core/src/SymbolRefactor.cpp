#include "agr/editor/SymbolRefactor.hpp"

#include <algorithm>
#include <fstream>
#include <optional>
#include <sstream>

#include <nlohmann/json.hpp>

#include "agr/script/ScriptComponent.hpp"

namespace agr::editor {

namespace fs = std::filesystem;

namespace {

std::optional<std::string> readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

/// Connections and UI messages inside a scene / prefab JSON document. Returns the replacements.
usize renameInDocument(nlohmann::json& j, const std::string& from, const std::string& to, script::SymbolKind kind) {
    usize n = 0;
    if (j.is_object()) {
        if (auto c = j.find("connections"); c != j.end() && c->is_string()) {
            auto list = parseSignalConnections(c->get<std::string>());
            usize changed = 0;
            for (SignalConnection& sc : list) {
                std::string& field = kind == script::SymbolKind::Signal ? sc.signal : sc.function;
                if (field == from) {
                    field = to;
                    ++changed;
                }
            }
            if (changed) {
                *c = formatSignalConnections(list);
                n += changed;
            }
        }
        if (kind == script::SymbolKind::Function)
            if (auto m = j.find("message"); m != j.end() && m->is_string() && m->get<std::string>() == from && j.contains("target")) {
                *m = to;
                ++n;
            }
        for (auto& [key, value] : j.items()) n += renameInDocument(value, from, to, kind);
    } else if (j.is_array()) {
        for (auto& value : j) n += renameInDocument(value, from, to, kind);
    }
    return n;
}

} // namespace

Result<SymbolRenamePlan> planSymbolRename(const fs::path& root, const std::string& from, const std::string& to, script::SymbolKind kind) {
    if (from == to) return makeError(Error::Code::InvalidArgument, "the new name is the same");
    const bool signal = kind == script::SymbolKind::Signal;
    // Signals are strings: any non-empty name without the connection separators; functions are Lua names.
    if (signal ? (to.empty() || to.find_first_of(">\n\"'\\") != std::string::npos) : !script::isLuaIdentifier(to))
        return makeError(Error::Code::InvalidArgument, "'" + to + "' is not a valid " + (signal ? "signal" : "Lua") + " name");
    if (signal ? from.empty() : !script::isLuaIdentifier(from)) return makeError(Error::Code::InvalidArgument, "'" + from + "' is not a valid name");
    SymbolRenamePlan plan;
    plan.from = from;
    plan.to = to;
    plan.kind = kind;
    std::error_code ec;
    for (const fs::path& dir : {root / "assets", root / "scenes"}) {
        for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const std::string ext = it->path().extension().string();
            if (ext != ".lua" && ext != ".agrscene" && ext != ".agrprefab") continue;
            auto text = readFile(it->path());
            if (!text) continue;
            SymbolRenamePlan::File f;
            f.path = it->path();
            if (ext == ".lua") {
                auto r = script::renameSymbol(*text, from, to, kind);
                f.count = r.count;
                f.newText = std::move(r.text);
                f.lines = std::move(r.lines);
            } else {
                auto doc = nlohmann::json::parse(*text, nullptr, false);
                if (doc.is_discarded()) continue;  // binary scenes are rewritten when saved by the editor
                f.count = renameInDocument(doc, from, to, kind);
                if (f.count) f.newText = doc.dump(2);
            }
            if (f.count == 0) continue;
            plan.total += f.count;
            plan.files.push_back(std::move(f));
        }
    }
    std::sort(plan.files.begin(), plan.files.end(), [](const auto& a, const auto& b) { return a.path < b.path; });
    return plan;
}

Result<usize> applySymbolRename(const SymbolRenamePlan& plan) {
    usize written = 0;
    for (const auto& f : plan.files) {
        const fs::path tmp = f.path.string() + ".tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            out.write(f.newText.data(), static_cast<std::streamsize>(f.newText.size()));
            if (!out) return makeError(Error::Code::IOError, "cannot write " + tmp.string());
        }
        std::error_code ec;
        fs::rename(tmp, f.path, ec);
        if (ec) return makeError(Error::Code::IOError, "cannot replace " + f.path.string() + ": " + ec.message());
        ++written;
    }
    return written;
}

} // namespace agr::editor
