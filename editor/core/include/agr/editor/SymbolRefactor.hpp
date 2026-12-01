#pragma once
// Renaming a script function or signal across the whole project (beyond Godot 4, which has no
// project-wide rename): every Lua script (token-exact: strings, comments and the agr.* API are left
// alone), the signal connections made in the editor and the UI messages (Button / Slider...
// `message` fields) of every scene and prefab. Planned first (preview), then applied.
#include <filesystem>
#include <string>
#include <vector>

#include "agr/core/Result.hpp"
#include "agr/core/Types.hpp"
#include "agr/script/TypeCheck.hpp"

namespace agr::editor {

struct SymbolRenamePlan {
    struct File {
        std::filesystem::path path;
        std::string newText;
        usize count = 0;
        std::vector<int> lines;  ///< Scripts: lines changed (empty for scenes / prefabs).
    };
    std::string from, to;
    script::SymbolKind kind = script::SymbolKind::Function;
    std::vector<File> files;
    usize total = 0;
};

/// Scans assets/ (.lua, .agrprefab) and scenes/ (.agrscene). Fails when `to` is not a valid Lua
/// name (keywords included) or equals `from`.
Result<SymbolRenamePlan> planSymbolRename(const std::filesystem::path& projectRoot, const std::string& from, const std::string& to,
                                          script::SymbolKind kind);
/// Writes every planned file (atomically, one by one). Returns the number of files written.
Result<usize> applySymbolRename(const SymbolRenamePlan& plan);

} // namespace agr::editor
