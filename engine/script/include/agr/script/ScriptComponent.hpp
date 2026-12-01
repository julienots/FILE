#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "agr/core/Uuid.hpp"

namespace agr {

/// Attaches a Lua script (a .lua asset returning a table of callbacks) to the entity.
/// `properties` holds the values edited in the inspector for the script's declared
/// `properties` (JSON object); missing keys use the script's defaults.
struct ScriptComponent {
    std::string script;      ///< e.g. "assets://scripts/player.lua"
    std::string properties;  ///< JSON object, e.g. {"speed": 6}
    bool enabled = true;
    /// Signal connections made in the editor (like Godot's Node > Signals dock): when this entity
    /// emits a signal, the target entity's script function is called with the signal's
    /// arguments. One per line: "signal>targetId>function" (see SignalConnection).
    std::string connections;
};

/// A signal of an entity connected, in the editor, to a function of another entity's script.
struct SignalConnection {
    std::string signal;
    Uuid target;
    std::string function;
    bool operator==(const SignalConnection&) const = default;
};
/// ScriptComponent::connections <-> list (malformed lines are skipped).
std::vector<SignalConnection> parseSignalConnections(std::string_view text);
std::string formatSignalConnections(const std::vector<SignalConnection>& list);

/// Groups of the entity (comma-separated names, e.g. "enemies,flying"): agr.group("enemies")
/// lists the members; entity:addToGroup / removeFromGroup / inGroup from scripts.
struct GroupsComponent {
    std::string groups;
};

void registerScriptComponent();

} // namespace agr
