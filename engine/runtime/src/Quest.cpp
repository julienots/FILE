#include "agr/runtime/Quest.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <nlohmann/json.hpp>
#include <set>

namespace agr {

using json = nlohmann::ordered_json;

namespace {

constexpr const char* kStateNames[] = {"locked", "available", "active", "completed", "failed"};

Error questError(const std::string& id, const std::string& message) {
    return makeError(Error::Code::InvalidArgument, std::format("quest \"{}\": {}", id, message));
}

bool readString(const json& j, const char* key, std::string& out) {
    if (!j.contains(key)) return true;
    if (!j[key].is_string()) return false;
    out = j[key].get<std::string>();
    return true;
}

bool readCount(const json& v, u32& out) {
    if (!v.is_number()) return false;
    const f64 d = v.get<f64>();
    if (!std::isfinite(d) || d != std::floor(d) || d < 0.0 || d > 4294967295.0) return false;
    out = static_cast<u32>(d);
    return true;
}

/// Restores the previous value of a flag on scope exit.
struct FlagGuard {
    bool& flag;
    bool saved;
    explicit FlagGuard(bool& f) : flag(f), saved(f) { flag = true; }
    ~FlagGuard() { flag = saved; }
    FlagGuard(const FlagGuard&) = delete;
    FlagGuard& operator=(const FlagGuard&) = delete;
};

} // namespace

const char* questStateName(QuestState state) { return kStateNames[static_cast<usize>(state)]; }

bool questStateFromName(std::string_view name, QuestState& out) {
    for (usize i = 0; i < std::size(kStateNames); ++i) {
        if (name == kStateNames[i]) {
            out = static_cast<QuestState>(i);
            return true;
        }
    }
    return false;
}

const QuestObjective* QuestDef::findObjective(std::string_view objectiveId) const {
    for (const QuestObjective& o : objectives) {
        if (o.id == objectiveId) return &o;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------------------------
// QuestDatabase
// ---------------------------------------------------------------------------------------------

Status QuestDatabase::add(QuestDef q) {
    if (q.id.empty()) return makeError(Error::Code::InvalidArgument, "quest: id must not be empty");
    if (m_index.contains(q.id)) return makeError(Error::Code::AlreadyExists, std::format("quest \"{}\": duplicate id", q.id));
    std::set<std::string, std::less<>> objectiveIds;
    for (QuestObjective& o : q.objectives) {
        if (o.id.empty()) return questError(q.id, "objective id must not be empty");
        if (!objectiveIds.insert(o.id).second) return questError(q.id, std::format("duplicate objective id \"{}\"", o.id));
        if (o.kind == QuestObjective::Kind::Flag) o.target = 1;
        if (o.target < 1) return questError(q.id, std::format("objective \"{}\": target must be >= 1", o.id));
    }
    auto pre = Expression::parse(q.prerequisites);
    if (!pre) return questError(q.id, "prerequisites: " + pre.error().message);
    q.prerequisitesExpr = std::move(pre.value());
    auto rew = Effects::parse(q.rewards);
    if (!rew) return questError(q.id, "rewards: " + rew.error().message);
    q.rewardsExpr = std::move(rew.value());
    if (q.title.empty()) q.title = q.id;
    m_index.emplace(q.id, m_quests.size());
    m_quests.push_back(std::move(q));
    return {};
}

const QuestDef* QuestDatabase::find(std::string_view id) const {
    auto it = m_index.find(id);
    return it == m_index.end() ? nullptr : &m_quests[it->second];
}

Result<QuestDatabase> QuestDatabase::fromJson(const json& j) {
    if (!j.is_object()) return makeError(Error::Code::ParseError, "quests: root must be an object");
    if (!j.contains("format") || j["format"] != "agr.quests") {
        return makeError(Error::Code::Unsupported, "quests: format must be \"agr.quests\"");
    }
    if (!j.contains("quests") || !j["quests"].is_array()) return makeError(Error::Code::ParseError, "quests: \"quests\" must be an array");
    QuestDatabase db;
    usize index = 0;
    for (const json& qj : j["quests"]) {
        if (!qj.is_object() || !qj.contains("id") || !qj["id"].is_string() || qj["id"].get<std::string>().empty()) {
            return makeError(Error::Code::ParseError, std::format("quests[{}] needs a non-empty string \"id\"", index));
        }
        QuestDef q;
        q.id = qj["id"].get<std::string>();
        for (auto [key, field] : {std::pair{"title", &q.title}, {"description", &q.description},
                                  {"prerequisites", &q.prerequisites}, {"rewards", &q.rewards}}) {
            if (!readString(qj, key, *field)) return questError(q.id, std::format("\"{}\" must be a string", key));
        }
        if (qj.contains("autoComplete")) {
            if (!qj["autoComplete"].is_boolean()) return questError(q.id, "\"autoComplete\" must be a boolean");
            q.autoComplete = qj["autoComplete"].get<bool>();
        }
        if (qj.contains("objectives")) {
            if (!qj["objectives"].is_array()) return questError(q.id, "\"objectives\" must be an array");
            usize oi = 0;
            for (const json& oj : qj["objectives"]) {
                if (!oj.is_object() || !oj.contains("id") || !oj["id"].is_string()) {
                    return questError(q.id, std::format("objectives[{}] needs a string \"id\"", oi));
                }
                QuestObjective o;
                o.id = oj["id"].get<std::string>();
                if (!readString(oj, "text", o.text)) return questError(q.id, std::format("objective \"{}\": \"text\" must be a string", o.id));
                std::string kind = oj.contains("target") ? "counter" : "flag";
                if (!readString(oj, "kind", kind)) return questError(q.id, std::format("objective \"{}\": \"kind\" must be a string", o.id));
                if (kind == "counter") o.kind = QuestObjective::Kind::Counter;
                else if (kind == "flag") o.kind = QuestObjective::Kind::Flag;
                else return questError(q.id, std::format("objective \"{}\": unknown kind \"{}\" (counter or flag)", o.id, kind));
                if (oj.contains("target")) {
                    if (!readCount(oj["target"], o.target) || o.target < 1) {
                        return questError(q.id, std::format("objective \"{}\": \"target\" must be an integer >= 1", o.id));
                    }
                    if (o.kind == QuestObjective::Kind::Flag && o.target != 1) {
                        return questError(q.id, std::format("objective \"{}\": a flag objective has no target", o.id));
                    }
                }
                if (oj.contains("optional")) {
                    if (!oj["optional"].is_boolean()) return questError(q.id, std::format("objective \"{}\": \"optional\" must be a boolean", o.id));
                    o.optional = oj["optional"].get<bool>();
                }
                q.objectives.push_back(std::move(o));
                ++oi;
            }
        }
        if (auto st = db.add(std::move(q)); !st) return st.error();
        ++index;
    }
    return db;
}

Result<QuestDatabase> QuestDatabase::parse(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return makeError(Error::Code::ParseError, "quests: invalid JSON");
    return fromJson(j);
}

json QuestDatabase::toJson() const {
    json quests = json::array();
    for (const QuestDef& q : m_quests) {
        json o = {{"id", q.id}, {"title", q.title}};
        if (!q.description.empty()) o["description"] = q.description;
        if (!q.prerequisites.empty()) o["prerequisites"] = q.prerequisites;
        if (!q.rewards.empty()) o["rewards"] = q.rewards;
        o["autoComplete"] = q.autoComplete;
        json objectives = json::array();
        for (const QuestObjective& ob : q.objectives) {
            json oj = {{"id", ob.id}, {"text", ob.text}, {"kind", ob.kind == QuestObjective::Kind::Counter ? "counter" : "flag"}};
            if (ob.kind == QuestObjective::Kind::Counter) oj["target"] = ob.target;
            if (ob.optional) oj["optional"] = true;
            objectives.push_back(std::move(oj));
        }
        o["objectives"] = std::move(objectives);
        quests.push_back(std::move(o));
    }
    return json{{"format", "agr.quests"}, {"version", 1}, {"quests", std::move(quests)}};
}

// ---------------------------------------------------------------------------------------------
// QuestLog
// ---------------------------------------------------------------------------------------------

QuestLog::QuestLog(const QuestDatabase& db, GameVariables& vars) : m_db(&db), m_vars(&vars) {
    for (const QuestDef& q : m_db->quests()) m_entries[q.id] = Entry{};
    m_listener = m_vars->addListener([this](const std::string&, const GameValue&) {
        if (!m_updating) refresh();
    });
    {
        FlagGuard guard(m_updating);
        for (const QuestDef& q : m_db->quests()) mirror(q, m_entries[q.id]);
    }
    refresh();
}

QuestLog::~QuestLog() { m_vars->removeListener(m_listener); }

QuestLog::Entry* QuestLog::entry(std::string_view questId) {
    auto it = m_entries.find(questId);
    return it == m_entries.end() ? nullptr : &it->second;
}

QuestState QuestLog::state(std::string_view questId) const {
    auto it = m_entries.find(questId);
    return it == m_entries.end() ? QuestState::Locked : it->second.state;
}

u32 QuestLog::objectiveProgress(std::string_view questId, std::string_view objectiveId) const {
    auto it = m_entries.find(questId);
    if (it == m_entries.end()) return 0;
    auto p = it->second.progress.find(objectiveId);
    return p == it->second.progress.end() ? 0 : p->second;
}

bool QuestLog::objectiveDone(std::string_view questId, std::string_view objectiveId) const {
    const QuestDef* q = m_db->find(questId);
    const QuestObjective* o = q ? q->findObjective(objectiveId) : nullptr;
    return o && objectiveProgress(questId, objectiveId) >= o->target;
}

std::vector<std::string> QuestLog::quests(QuestState s) const {
    std::vector<std::string> out;
    for (const QuestDef& q : m_db->quests()) {
        if (state(q.id) == s) out.push_back(q.id);
    }
    return out;
}

void QuestLog::emit(QuestEvent ev) {
    ++m_version;
    if (m_onEvent) m_onEvent(ev);
}

void QuestLog::mirror(const QuestDef& q, const Entry& e) {
    const std::string base = "quest." + q.id;
    m_vars->setString(base, questStateName(e.state));
    const bool tracked = e.state != QuestState::Locked && e.state != QuestState::Available;
    for (const QuestObjective& o : q.objectives) {
        auto p = e.progress.find(o.id);
        const u32 value = p == e.progress.end() ? 0 : p->second;
        if (tracked) m_vars->setNumber(base + "." + o.id, static_cast<f64>(value));
        else m_vars->erase(base + "." + o.id);
    }
}

void QuestLog::setState(const QuestDef& q, Entry& e, QuestState s) {
    e.state = s;
    FlagGuard guard(m_updating);
    mirror(q, e);
    ++m_version;
}

void QuestLog::refresh() {
    if (m_updating) return;
    // Iterate: making a quest available can satisfy another quest's prerequisites.
    for (usize pass = 0; pass <= m_db->quests().size(); ++pass) {
        bool changed = false;
        for (const QuestDef& q : m_db->quests()) {
            Entry& e = m_entries[q.id];
            if (e.state != QuestState::Locked && e.state != QuestState::Available) continue;
            const QuestState next = q.prerequisitesExpr.test(*m_vars) ? QuestState::Available : QuestState::Locked;
            if (next == e.state) continue;
            setState(q, e, next);
            changed = true;
            if (next == QuestState::Available) emit(QuestEvent{QuestEvent::Type::Available, q.id, {}, 0, 0});
        }
        if (!changed) break;
    }
}

Status QuestLog::start(std::string_view questId) {
    const QuestDef* q = m_db->find(questId);
    if (!q) return makeError(Error::Code::NotFound, std::format("quest \"{}\" does not exist", questId));
    refresh();
    Entry& e = m_entries[q->id];
    if (e.state == QuestState::Locked) return questError(q->id, "prerequisites not met");
    if (e.state != QuestState::Available) return questError(q->id, std::format("cannot start a {} quest", questStateName(e.state)));
    e.progress.clear();
    setState(*q, e, QuestState::Active);
    emit(QuestEvent{QuestEvent::Type::Started, q->id, {}, 0, 0});
    refresh();
    return {};
}

bool QuestLog::requiredDone(const QuestDef& q, const Entry& e) const {
    bool anyRequired = false;
    for (const QuestObjective& o : q.objectives) {
        if (o.optional) continue;
        anyRequired = true;
        auto p = e.progress.find(o.id);
        if (p == e.progress.end() || p->second < o.target) return false;
    }
    return anyRequired;
}

void QuestLog::finish(const QuestDef& q, Entry& e) {
    setState(q, e, QuestState::Completed);
    {
        FlagGuard guard(m_updating);
        q.rewardsExpr.apply(*m_vars);
    }
    emit(QuestEvent{QuestEvent::Type::Completed, q.id, {}, 0, 0});
    refresh();
}

Status QuestLog::progressImpl(const QuestDef& q, Entry& e, const QuestObjective& o, u32 amount) {
    if (e.state != QuestState::Active) return questError(q.id, std::format("cannot progress a {} quest", questStateName(e.state)));
    u32& p = e.progress[o.id];
    const u32 old = p;
    if (o.kind == QuestObjective::Kind::Flag) {
        if (amount > 0) p = 1;
    } else {
        p = static_cast<u32>(std::min<u64>(static_cast<u64>(p) + amount, o.target));
    }
    if (p == old) return {};
    {
        FlagGuard guard(m_updating);
        mirror(q, e);
    }
    emit(QuestEvent{QuestEvent::Type::ObjectiveProgressed, q.id, o.id, p, o.target});
    if (p >= o.target) emit(QuestEvent{QuestEvent::Type::ObjectiveCompleted, q.id, o.id, p, o.target});
    if (q.autoComplete && e.state == QuestState::Active && requiredDone(q, e)) finish(q, e);
    else refresh();
    return {};
}

Status QuestLog::progress(std::string_view questId, std::string_view objectiveId, u32 amount) {
    const QuestDef* q = m_db->find(questId);
    if (!q) return makeError(Error::Code::NotFound, std::format("quest \"{}\" does not exist", questId));
    const QuestObjective* o = q->findObjective(objectiveId);
    if (!o) return makeError(Error::Code::NotFound, std::format("quest \"{}\" has no objective \"{}\"", questId, objectiveId));
    return progressImpl(*q, m_entries[q->id], *o, amount);
}

u32 QuestLog::progressAll(std::string_view objectiveId, u32 amount) {
    u32 affected = 0;
    for (const QuestDef& q : m_db->quests()) {
        Entry& e = m_entries[q.id];
        const QuestObjective* o = q.findObjective(objectiveId);
        if (!o || e.state != QuestState::Active) continue;
        const u32 before = objectiveProgress(q.id, objectiveId);
        if (progressImpl(q, e, *o, amount) && objectiveProgress(q.id, objectiveId) != before) ++affected;
    }
    return affected;
}

Status QuestLog::complete(std::string_view questId) {
    const QuestDef* q = m_db->find(questId);
    if (!q) return makeError(Error::Code::NotFound, std::format("quest \"{}\" does not exist", questId));
    Entry& e = m_entries[q->id];
    if (e.state != QuestState::Active) return questError(q->id, std::format("cannot complete a {} quest", questStateName(e.state)));
    finish(*q, e);
    return {};
}

Status QuestLog::fail(std::string_view questId) {
    const QuestDef* q = m_db->find(questId);
    if (!q) return makeError(Error::Code::NotFound, std::format("quest \"{}\" does not exist", questId));
    Entry& e = m_entries[q->id];
    if (e.state != QuestState::Active) return questError(q->id, std::format("cannot fail a {} quest", questStateName(e.state)));
    setState(*q, e, QuestState::Failed);
    emit(QuestEvent{QuestEvent::Type::Failed, q->id, {}, 0, 0});
    refresh();
    return {};
}

void QuestLog::reset() {
    m_orphans.clear();
    for (const QuestDef& q : m_db->quests()) {
        Entry& e = m_entries[q.id];
        e.progress.clear();
        setState(q, e, QuestState::Locked);
    }
    refresh();
}

json QuestLog::toJson() const {
    json quests = json::object();
    for (const QuestDef& q : m_db->quests()) {
        auto it = m_entries.find(q.id);
        if (it == m_entries.end()) continue;
        const Entry& e = it->second;
        json progress = json::object();
        for (const auto& [id, value] : e.progress) {
            if (value > 0) progress[id] = value;
        }
        if ((e.state == QuestState::Locked || e.state == QuestState::Available) && progress.empty()) continue;
        quests[q.id] = json{{"state", questStateName(e.state)}, {"progress", std::move(progress)}};
    }
    for (const auto& [id, text] : m_orphans) {
        json saved = json::parse(text, nullptr, false);
        if (!saved.is_discarded()) quests[id] = std::move(saved);
    }
    return json{{"format", "agr.questlog"}, {"version", 1}, {"quests", std::move(quests)}};
}

Status QuestLog::fromJson(const json& j) {
    auto bad = [](const std::string& msg) { return makeError(Error::Code::ParseError, "quest log: " + msg); };
    if (!j.is_object()) return bad("root must be an object");
    if (!j.contains("format") || j["format"] != "agr.questlog") {
        return makeError(Error::Code::Unsupported, "quest log: format must be \"agr.questlog\"");
    }
    if (!j.contains("quests") || !j["quests"].is_object()) return bad("\"quests\" must be an object");
    std::map<std::string, Entry, std::less<>> entries;
    std::map<std::string, std::string, std::less<>> orphans;
    for (const QuestDef& q : m_db->quests()) entries[q.id] = Entry{};
    for (const auto& [id, qj] : j["quests"].items()) {
        if (!qj.is_object() || !qj.contains("state") || !qj["state"].is_string()) {
            return bad(std::format("quest \"{}\" needs a string \"state\"", id));
        }
        QuestState s = QuestState::Locked;
        if (!questStateFromName(qj["state"].get<std::string>(), s)) {
            return bad(std::format("quest \"{}\": unknown state \"{}\"", id, qj["state"].get<std::string>()));
        }
        const QuestDef* q = m_db->find(id);
        if (!q) {
            orphans[id] = qj.dump();
            continue;
        }
        Entry& e = entries[id];
        e.state = s;
        if (qj.contains("progress")) {
            if (!qj["progress"].is_object()) return bad(std::format("quest \"{}\": \"progress\" must be an object", id));
            for (const auto& [objectiveId, pv] : qj["progress"].items()) {
                u32 value = 0;
                if (!readCount(pv, value)) return bad(std::format("quest \"{}\": progress of \"{}\" must be an integer >= 0", id, objectiveId));
                const QuestObjective* o = q->findObjective(objectiveId);
                if (!o) continue;  // objective removed from the game: ignore
                if (value > 0) e.progress[objectiveId] = std::min(value, o->target);
            }
        }
    }
    m_entries = std::move(entries);
    m_orphans = std::move(orphans);
    EventHandler handler = std::move(m_onEvent);
    m_onEvent = nullptr;
    {
        FlagGuard guard(m_updating);
        for (const QuestDef& q : m_db->quests()) mirror(q, m_entries[q.id]);
    }
    // Locked / available are derived from the prerequisites, whatever the save says.
    refresh();
    m_onEvent = std::move(handler);
    ++m_version;
    return {};
}

Status QuestLog::parse(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return makeError(Error::Code::ParseError, "quest log: invalid JSON");
    return fromJson(j);
}

} // namespace agr
