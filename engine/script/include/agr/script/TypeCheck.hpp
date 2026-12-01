#pragma once
#include <string>
#include <string_view>
#include <vector>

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

} // namespace agr::script
