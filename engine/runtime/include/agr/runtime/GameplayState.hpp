#pragma once

// The game's progression in one place: variables, the player's inventory and its item database,
// dialogue graphs with the dialogue being played, quests and their log. Scripts reach it through
// agr.vars / agr.inventory / agr.items / agr.dialogue / agr.quests, the editor and the MCP server
// through ScriptEngine::gameplay(). One JSON snapshot (toJson) saves the whole progression.

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "agr/core/Result.hpp"
#include "agr/runtime/Dialogue.hpp"
#include "agr/runtime/GameVariables.hpp"
#include "agr/runtime/Inventory.hpp"
#include "agr/runtime/Quest.hpp"

namespace agr {

class GameplayState {
public:
    static constexpr u32 kDefaultSlots = 24;

    GameplayState();
    ~GameplayState();
    GameplayState(const GameplayState&) = delete;
    GameplayState& operator=(const GameplayState&) = delete;

    GameVariables& vars() { return m_vars; }
    const GameVariables& vars() const { return m_vars; }

    // --- Items ------------------------------------------------------------------------------
    /// Replaces the item database (JSON "agr.items"); the inventory keeps its content.
    Status loadItems(std::string_view json);
    const ItemDatabase& items() const { return m_items; }
    Inventory& inventory() { return m_inventory; }
    const Inventory& inventory() const { return m_inventory; }

    // --- Quests -----------------------------------------------------------------------------
    /// Replaces the quest database (JSON "agr.quests"); progress of quests still defined is kept.
    Status loadQuests(std::string_view json);
    const QuestDatabase& questDatabase() const { return m_questDb; }
    QuestLog& quests() { return *m_quests; }
    const QuestLog& quests() const { return *m_quests; }

    // --- Dialogues --------------------------------------------------------------------------
    /// Adds or replaces the dialogue graph `name` (JSON "agr.dialogue").
    Status loadDialogue(const std::string& name, std::string_view json);
    bool hasDialogue(std::string_view name) const;
    std::vector<std::string> dialogueNames() const;
    /// Starts dialogue `name` at `node` (empty: its start). Stops the one playing.
    Status startDialogue(const std::string& name, std::string_view node = {});
    void stopDialogue();
    /// Choices whose condition fails are listed greyed out (enabled = false) instead of hidden.
    /// On by default; applies to the next startDialogue().
    void setShowDisabledChoices(bool show) { m_showDisabled = show; }
    bool showDisabledChoices() const { return m_showDisabled; }
    /// The dialogue being played (also once Finished), or null.
    DialogueRunner* dialogue() { return m_runner.get(); }
    const DialogueRunner* dialogue() const { return m_runner.get(); }
    const std::string& dialogueName() const { return m_dialogueName; }

    // --- Events (taken once per frame by the script engine) ----------------------------------
    std::vector<QuestEvent> takeQuestEvents() { return std::exchange(m_questEvents, {}); }
    /// Dialogue event nodes: (event, argument).
    std::vector<std::pair<std::string, std::string>> takeDialogueEvents() { return std::exchange(m_dialogueEvents, {}); }

    /// Variables, inventory, quest log and the dialogue being played (by name and node).
    nlohmann::ordered_json toJson() const;
    Status fromJson(const nlohmann::ordered_json& j);
    /// Back to a new game: variables, inventory and quest progress cleared; databases and
    /// dialogue graphs are kept.
    void reset();
    /// Incremented by every change visible to a UI (inventory, quests, dialogue, variables).
    u64 version() const;

private:
    GameVariables m_vars;
    ItemDatabase m_items;
    Inventory m_inventory;
    QuestDatabase m_questDb;
    std::unique_ptr<QuestLog> m_quests;
    std::map<std::string, std::unique_ptr<DialogueGraph>, std::less<>> m_dialogues;
    std::unique_ptr<DialogueRunner> m_runner;
    std::string m_dialogueName;
    std::vector<QuestEvent> m_questEvents;
    std::vector<std::pair<std::string, std::string>> m_dialogueEvents;
    bool m_showDisabled = true;
    u64 m_dialogueVersion = 0;      ///< Bumped on start/stop (the runner's own version covers the rest).

    void makeQuestLog();
};

} // namespace agr
