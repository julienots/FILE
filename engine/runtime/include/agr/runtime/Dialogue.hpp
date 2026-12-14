#pragma once
// Branching dialogue: a graph of nodes stored as JSON (format "agr.dialogue") and a runner that
// walks it against GameVariables.
//
//   {"format": "agr.dialogue", "version": 1, "start": "greet", "nodes": [
//     {"id": "greet", "type": "line", "speaker": "King", "text": "Welcome!", "next": "check"},
//     {"id": "check", "type": "branch", "condition": "met_king", "next": "again", "else": "ask"},
//     {"id": "ask", "type": "choice", "choices": [
//        {"text": "Buy a sword (10 gold)", "condition": "gold >= 10", "effects": "gold -= 10",
//         "next": "shop"},
//        {"textKey": "dlg.bye", "next": "bye"}]},
//     {"id": "shop", "type": "event", "event": "open_shop", "argument": "blacksmith", "next": "bye"},
//     {"id": "again", "type": "line", "speaker": "King", "text": "Back already?", "next": "bye",
//      "effects": "visits += 1"},
//     {"id": "bye", "type": "end"}]}
//
// Node types: line (speaker, text and/or textKey, next), choice (choices), branch (either
// "condition"/"next" or "branches": [{"condition", "next"}...], plus "else"), event (event,
// argument, next), end. Any node may carry "effects", applied when the runner enters it.
// Conditions and effects use the GameVariables expression language.
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "agr/core/Result.hpp"
#include "agr/core/Types.hpp"
#include "agr/runtime/GameVariables.hpp"

namespace agr {

/// One player option of a choice node.
struct DialogueChoice {
    std::string text;     ///< Literal text (may be empty when textKey is used).
    std::string textKey;  ///< Localization key; UIs prefer it over `text` when set.
    std::string condition;  ///< Shown / selectable only when true; empty = always.
    std::string effects;    ///< Applied when chosen.
    std::string next;       ///< Target node id.
    Expression conditionExpr;  ///< Parsed `condition` (filled by the graph loader / setters).
    Effects effectsExpr;       ///< Parsed `effects`.
};

/// One conditional exit of a branch node.
struct DialogueBranch {
    std::string condition;
    std::string next;
    Expression conditionExpr;
};

struct DialogueNode {
    enum class Type : u8 { Line, Choice, Branch, Event, End };
    std::string id;
    Type type = Type::Line;
    std::string speaker;   ///< Line.
    std::string text;      ///< Line.
    std::string textKey;   ///< Line: localization key.
    std::string next;      ///< Line, Event: following node.
    std::vector<DialogueChoice> choices;    ///< Choice.
    std::vector<DialogueBranch> branches;   ///< Branch: first true condition wins...
    std::string elseNext;                   ///< ...else this (empty: the dialogue ends).
    std::string event;     ///< Event: name passed to the event handler.
    std::string argument;  ///< Event: string argument.
    std::string effects;   ///< Any node: applied when entered.
    Effects effectsExpr;
};

/// "line", "choice", "branch", "event", "end".
const char* dialogueNodeTypeName(DialogueNode::Type type);

/// Result of DialogueGraph::validate().
struct DialogueValidation {
    std::vector<std::string> errors;    ///< Missing targets, nodes without exit, missing start...
    std::vector<std::string> warnings;  ///< Unreachable nodes, branch without else...
    bool ok() const { return errors.empty(); }
};

/// A dialogue: nodes by id plus a start node.
class DialogueGraph {
public:
    /// Parses an "agr.dialogue" document. Fails on malformed JSON, unknown node types, duplicate
    /// or empty ids and expression syntax errors (message names the node and the column).
    /// Dangling links are accepted (so an editor can open a broken file): see validate().
    static Result<DialogueGraph> fromJson(const nlohmann::ordered_json& j);
    static Result<DialogueGraph> parse(std::string_view text);
    nlohmann::ordered_json toJson() const;

    /// Adds a node, parsing its conditions / effects strings (errors name the node).
    Status addNode(DialogueNode node);
    const DialogueNode* find(std::string_view id) const;
    /// Nodes in file order.
    const std::vector<DialogueNode>& nodes() const { return m_nodes; }

    const std::string& start() const { return m_start; }
    void setStart(std::string id) { m_start = std::move(id); }

    /// Structural checks: start node exists, every link targets an existing node, nodes without
    /// exit (line / event without next, choice without choices) are errors; unreachable nodes
    /// (from the start) and branch nodes without else are warnings.
    DialogueValidation validate() const;

private:
    std::vector<DialogueNode> m_nodes;
    std::map<std::string, usize, std::less<>> m_index;
    std::string m_start;
};

/// A choice as presented to the player.
struct DialogueOption {
    usize choiceIndex = 0;  ///< Index in DialogueNode::choices.
    std::string text;
    std::string textKey;
    bool enabled = true;    ///< False when listed only because showDisabledChoices is set.
};

/// Walks a DialogueGraph. Branch and event nodes are processed automatically; the runner stops on
/// line nodes (waiting for advance()) and choice nodes (waiting for choose()).
///
/// The graph and the variables are referenced and must outlive the runner.
class DialogueRunner {
public:
    enum class State : u8 {
        Idle,      ///< Not started / stopped.
        Line,      ///< Showing a line; call advance().
        Choice,    ///< Waiting for choose().
        Finished,  ///< Reached an end node (or a dead end).
        Error,     ///< Runtime error (missing node, loop guard...): see lastError().
    };
    /// Called for each event node: (event name, argument).
    using EventHandler = std::function<void(const std::string& event, const std::string& argument)>;

    /// Maximum number of nodes processed without player input before the runner reports a loop.
    static constexpr u32 kMaxAutomaticSteps = 1000;

    DialogueRunner(const DialogueGraph& graph, GameVariables& vars) : m_graph(&graph), m_vars(&vars) {}

    /// Starts at `nodeId` (empty: the graph's start node). Runs automatic nodes until a line, a
    /// choice or the end. Errors also put the runner in the Error state.
    Status start(std::string_view nodeId = {});
    /// Leaves the dialogue (state Idle).
    void stop();
    /// Line node: goes to its next node.
    Status advance();
    /// Choice node: picks `optionIndex` in options(); applies the choice's effects and continues.
    Status choose(usize optionIndex);

    State state() const { return m_state; }
    bool active() const { return m_state == State::Line || m_state == State::Choice; }
    /// Node the runner waits on (Line / Choice), the end node when Finished, else null.
    const DialogueNode* current() const { return m_current; }
    const std::string& speaker() const;
    const std::string& text() const;
    const std::string& textKey() const;
    /// Choice options: those whose condition holds, plus (when showDisabledChoices) the others
    /// with enabled = false. Conditions are evaluated when the choice node is entered.
    const std::vector<DialogueOption>& options() const { return m_options; }
    /// Lists choices whose condition fails as disabled options instead of hiding them.
    void setShowDisabledChoices(bool show) { m_showDisabled = show; }
    bool showDisabledChoices() const { return m_showDisabled; }

    void setEventHandler(EventHandler handler) { m_onEvent = std::move(handler); }
    const std::string& lastError() const { return m_error; }
    /// Incremented on every state change (for UIs).
    u64 version() const { return m_version; }

private:
    const DialogueGraph* m_graph;
    GameVariables* m_vars;
    State m_state = State::Idle;
    const DialogueNode* m_current = nullptr;
    std::vector<DialogueOption> m_options;
    bool m_showDisabled = false;
    EventHandler m_onEvent;
    std::string m_error;
    u64 m_version = 0;

    /// Enters `id` and processes automatic nodes until the runner needs the player.
    Status run(std::string id);
    Status fail(std::string message);
};

} // namespace agr
