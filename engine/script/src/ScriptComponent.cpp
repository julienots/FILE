#include "agr/script/ScriptComponent.hpp"

#include "agr/scene/Reflection.hpp"

namespace agr {

std::vector<SignalConnection> parseSignalConnections(std::string_view text) {
    std::vector<SignalConnection> out;
    usize start = 0;
    while (start <= text.size()) {
        usize end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view line = text.substr(start, end - start);
        const usize a = line.find('>');
        const usize b = a == std::string_view::npos ? a : line.find('>', a + 1);
        if (b != std::string_view::npos) {
            SignalConnection c;
            c.signal = std::string(line.substr(0, a));
            c.target = Uuid::fromString(line.substr(a + 1, b - a - 1));
            c.function = std::string(line.substr(b + 1));
            while (!c.function.empty() && (c.function.back() == '\r' || c.function.back() == ' ')) c.function.pop_back();
            if (!c.signal.empty() && !c.function.empty() && !c.target.isNull()) out.push_back(std::move(c));
        }
        start = end + 1;
    }
    return out;
}

std::string formatSignalConnections(const std::vector<SignalConnection>& list) {
    std::string s;
    for (const SignalConnection& c : list) s += (s.empty() ? "" : "\n") + c.signal + ">" + c.target.toString() + ">" + c.function;
    return s;
}

void registerScriptComponent() {
    auto& reg = ComponentRegistry::instance();
    if (reg.find<ScriptComponent>()) return;
    reg.add<ScriptComponent>("Script")
        .category("Scripting")
        .description("Lua script: onStart, onUpdate, onFixedUpdate, onCollision, onTrigger, onDestroy.")
        .field("script", &ScriptComponent::script, {.tooltip = "Lua file, e.g. assets://scripts/player.lua", .flags = FieldFlag_AssetPath})
        .field("properties", &ScriptComponent::properties, {.tooltip = "Values of the script's properties (JSON)", .flags = FieldFlag_Hidden})
        .field("enabled", &ScriptComponent::enabled)
        .field("connections", &ScriptComponent::connections, {.tooltip = "Signal connections made in the editor", .flags = FieldFlag_Hidden});
    reg.add<GroupsComponent>("Groups")
        .category("Scripting")
        .description("Groups of the entity (comma-separated): agr.group(\"enemies\") lists their members.")
        .field("groups", &GroupsComponent::groups, {.tooltip = "Comma-separated names, e.g. enemies,flying"});
}

} // namespace agr
