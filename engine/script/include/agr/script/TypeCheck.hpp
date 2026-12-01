#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "agr/core/Types.hpp"

namespace agr::script {

/// Gradual typing of Lua scripts through annotations (the LuaLS / EmmyLua comment syntax, so
/// existing tools understand them too). Nothing changes at run time: like GDScript's static types,
/// the annotations let the editor catch mistakes while typing.
///
///   ---@param speed number          parameters of the function that follows
///   ---@param target? Entity        optional (nil allowed); also `number|nil`, `string?`
///   ---@return boolean              its return value
///   function M.move(speed, target) ... end
///
///   ---@type integer                the local that follows
///   local lives = 3
///
/// Checked: arguments written as literals (numbers, strings, true / false, nil, tables, functions)
/// against the parameter types; too many arguments; literal return values; literals assigned to
/// typed locals (at the declaration and later). Built-in types: number, integer, string, boolean,
/// table, function, nil, any (aliases: int, float, bool, T[], table<K,V>, fun(...)). Values of other
/// types (Entity, aliases, literal types) and non-literal expressions are never reported: every
/// warning is certain. Calls are checked for this script's own functions and self:methods.
struct TypeWarning {
    int line = 0;
    std::string message;  ///< French, like the other script warnings.
};
std::vector<TypeWarning> checkTypes(std::string_view code);

/// Renaming a script symbol without touching strings, comments or the engine's API.
enum class SymbolKind {
    Function,  ///< A function, method, field or variable name: every identifier with that name,
               ///< except members of the agr.* API (agr.audio.play stays when renaming `play`).
    Signal,    ///< A signal: string arguments of connect / emit / waitSignal / disconnect and the
               ///< keys of `signals = { ... }`.
};
struct RenameResult {
    std::string text;        ///< The code with the symbol renamed.
    usize count = 0;
    std::vector<int> lines;  ///< Line of each replacement.
};
RenameResult renameSymbol(std::string_view code, std::string_view from, std::string_view to, SymbolKind kind);
bool isLuaIdentifier(std::string_view name);

} // namespace agr::script
