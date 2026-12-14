#pragma once
// Quests: definitions stored as JSON (format "agr.quests") and a QuestLog tracking the player's
// progress, mirrored into GameVariables so dialogue conditions can test quests.
//
//   {"format": "agr.quests", "version": 1, "quests": [
//     {"id": "wolves", "title": "Wolf trouble", "description": "Thin out the pack.",
//      "prerequisites": "level >= 2 and quest.intro == \"completed\"",
//      "rewards": "gold += 50; reputation += 1",
//      "autoComplete": true,
//      "objectives": [
//        {"id": "kill", "text": "Kill 5 wolves", "kind": "counter", "target": 5},
//        {"id": "pelt", "text": "Keep a pelt", "kind": "flag", "optional": true}]}]}
//
// Mirrored variables (kept up to date by the QuestLog):
//   quest.<id>             "locked" | "available" | "active" | "completed" | "failed"
//   quest.<id>.<objective> progress count (flags: 0 or 1)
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

struct QuestObjective {
    enum class Kind : u8 {
        Counter,  ///< Done when progress reaches `target`.
        Flag,     ///< Done once set (target is 1).
    };
    std::string id;  ///< Unique within its quest.
    std::string text;
    Kind kind = Kind::Flag;
    u32 target = 1;
    bool optional = false;  ///< Not needed for auto-completion.
};

struct QuestDef {
    std::string id;
    std::string title;
    std::string description;
    std::string prerequisites;  ///< Condition; empty = always available.
    std::string rewards;        ///< Effects applied once, on completion.
    bool autoComplete = true;   ///< Completes as soon as every required objective is done.
    std::vector<QuestObjective> objectives;
    Expression prerequisitesExpr;
    Effects rewardsExpr;

    const QuestObjective* findObjective(std::string_view objectiveId) const;
};

/// The quests of a game.
class QuestDatabase {
public:
    /// Parses and validates an "agr.quests" document (duplicate ids, bad kinds / targets and
    /// expression syntax errors are reported with the quest id).
    static Result<QuestDatabase> fromJson(const nlohmann::ordered_json& j);
    static Result<QuestDatabase> parse(std::string_view text);
    nlohmann::ordered_json toJson() const;

    /// Validates (and parses the expressions of) one quest.
    Status add(QuestDef quest);
    const QuestDef* find(std::string_view id) const;
    const std::vector<QuestDef>& quests() const { return m_quests; }

private:
    std::vector<QuestDef> m_quests;
    std::map<std::string, usize, std::less<>> m_index;
};

enum class QuestState : u8 { Locked, Available, Active, Completed, Failed };

/// "locked", "available", "active", "completed", "failed".
const char* questStateName(QuestState state);
/// Inverse of questStateName(); false for an unknown name.
bool questStateFromName(std::string_view name, QuestState& out);

struct QuestEvent {
    enum class Type : u8 {
        Available,             ///< Prerequisites became true.
        Started,
        ObjectiveProgressed,   ///< Progress changed (also sent when it reaches the target).
        ObjectiveCompleted,    ///< Progress reached the target.
        Completed,             ///< Rewards were applied just before this event.
        Failed,
    };
    Type type = Type::Started;
    std::string questId;
    std::string objectiveId;  ///< Objective events only.
    u32 progress = 0;         ///< Objective events only.
    u32 target = 0;           ///< Objective events only.
};

/// The player's quest progress.
///
/// Availability (Locked <-> Available) follows the prerequisites automatically: the log listens
/// to its GameVariables and re-evaluates them whenever a variable changes. Started, completed and
/// failed quests never go back by themselves.
///
/// The database and the variables are referenced and must outlive the log.
class QuestLog {
public:
    using EventHandler = std::function<void(const QuestEvent& event)>;

    QuestLog(const QuestDatabase& db, GameVariables& vars);
    ~QuestLog();
    QuestLog(const QuestLog&) = delete;
    QuestLog& operator=(const QuestLog&) = delete;

    QuestState state(std::string_view questId) const;
    /// Progress of an objective (0 if unknown).
    u32 objectiveProgress(std::string_view questId, std::string_view objectiveId) const;
    bool objectiveDone(std::string_view questId, std::string_view objectiveId) const;
    /// Ids of the quests in `state`, in database order.
    std::vector<std::string> quests(QuestState state) const;

    /// Starts an Available quest (NotFound for an unknown id, InvalidArgument when locked or
    /// already started / finished).
    Status start(std::string_view questId);
    /// Adds `amount` to an objective of an active quest (flags: any amount > 0 sets them).
    /// Progress is clamped to the target; may auto-complete the quest.
    Status progress(std::string_view questId, std::string_view objectiveId, u32 amount = 1);
    /// Progresses `objectiveId` in every active quest that has it ("kill_wolf" counted by any
    /// quest). Returns the number of quests affected.
    u32 progressAll(std::string_view objectiveId, u32 amount = 1);
    /// Completes an active quest (even with objectives left) and applies its rewards once.
    Status complete(std::string_view questId);
    /// Fails an active quest.
    Status fail(std::string_view questId);
    /// Re-evaluates prerequisites (Locked <-> Available). Called automatically on variable changes.
    void refresh();
    /// Every quest back to Locked / Available, progress cleared.
    void reset();

    void setEventHandler(EventHandler handler) { m_onEvent = std::move(handler); }
    /// Incremented on every change.
    u64 version() const { return m_version; }

    /// {"format": "agr.questlog", "version": 1,
    ///  "quests": {"wolves": {"state": "active", "progress": {"kill": 2}}}}
    /// Locked / available quests without progress are not written (they are derived).
    nlohmann::ordered_json toJson() const;
    /// Restores a saved log. Rewards are not applied again and no event is sent. Entries for
    /// quests missing from the database are kept and written back by toJson() (so removing a
    /// quest from a game does not destroy saves); unknown objectives are ignored.
    Status fromJson(const nlohmann::ordered_json& j);
    Status parse(std::string_view text);

private:
    struct Entry {
        QuestState state = QuestState::Locked;
        std::map<std::string, u32, std::less<>> progress;
    };

    const QuestDatabase* m_db;
    GameVariables* m_vars;
    std::map<std::string, Entry, std::less<>> m_entries;
    std::map<std::string, std::string, std::less<>> m_orphans;  ///< Unknown quest id -> saved JSON text.
    EventHandler m_onEvent;
    u32 m_listener = 0;
    u64 m_version = 0;
    bool m_updating = false;

    Entry* entry(std::string_view questId);
    void setState(const QuestDef& q, Entry& e, QuestState s);
    void mirror(const QuestDef& q, const Entry& e);
    void emit(QuestEvent ev);
    bool requiredDone(const QuestDef& q, const Entry& e) const;
    void finish(const QuestDef& q, Entry& e);
    Status progressImpl(const QuestDef& q, Entry& e, const QuestObjective& o, u32 amount);
};

} // namespace agr
