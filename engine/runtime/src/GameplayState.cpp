#include "agr/runtime/GameplayState.hpp"

#include <format>

namespace agr {

GameplayState::GameplayState() : m_inventory(&m_items, kDefaultSlots) {
    m_inventory.setEquipmentSlots({"weapon", "offhand", "head", "body", "hands", "legs", "feet", "accessory"});
    makeQuestLog();
}

GameplayState::~GameplayState() {
    m_runner.reset();
    m_quests.reset();
}

void GameplayState::makeQuestLog() {
    nlohmann::ordered_json saved;
    if (m_quests) saved = m_quests->toJson();
    m_quests = std::make_unique<QuestLog>(m_questDb, m_vars);
    m_quests->setEventHandler([this](const QuestEvent& e) { m_questEvents.push_back(e); });
    if (!saved.is_null()) (void)m_quests->fromJson(saved);  // unknown quests are kept as orphans
}

Status GameplayState::loadItems(std::string_view json) {
    auto db = ItemDatabase::parse(json);
    if (!db) return db.error();
    m_items = std::move(db.value());
    m_inventory.setDatabase(&m_items);
    return {};
}

Status GameplayState::loadQuests(std::string_view json) {
    auto db = QuestDatabase::parse(json);
    if (!db) return db.error();
    nlohmann::ordered_json saved = m_quests->toJson();
    m_quests.reset();  // references the old database
    m_questDb = std::move(db.value());
    m_quests = std::make_unique<QuestLog>(m_questDb, m_vars);
    m_quests->setEventHandler([this](const QuestEvent& e) { m_questEvents.push_back(e); });
    (void)m_quests->fromJson(saved);
    m_quests->refresh();
    return {};
}

Status GameplayState::loadDialogue(const std::string& name, std::string_view json) {
    if (name.empty()) return makeError(Error::Code::InvalidArgument, "dialogue: the name must not be empty");
    auto g = DialogueGraph::parse(json);
    if (!g) return g.error();
    const DialogueValidation v = g.value().validate();
    if (!v.ok()) return makeError(Error::Code::ParseError, std::format("dialogue \"{}\": {}", name, v.errors.front()));
    if (m_dialogueName == name) stopDialogue();  // the runner points into the old graph
    m_dialogues[name] = std::make_unique<DialogueGraph>(std::move(g.value()));
    return {};
}

bool GameplayState::hasDialogue(std::string_view name) const { return m_dialogues.find(name) != m_dialogues.end(); }

std::vector<std::string> GameplayState::dialogueNames() const {
    std::vector<std::string> out;
    for (const auto& [n, g] : m_dialogues) out.push_back(n);
    return out;
}

Status GameplayState::startDialogue(const std::string& name, std::string_view node) {
    const auto it = m_dialogues.find(name);
    if (it == m_dialogues.end()) return makeError(Error::Code::NotFound, std::format("dialogue \"{}\" is not loaded", name));
    m_runner = std::make_unique<DialogueRunner>(*it->second, m_vars);
    m_runner->setShowDisabledChoices(m_showDisabled);
    m_runner->setEventHandler([this](const std::string& ev, const std::string& arg) { m_dialogueEvents.emplace_back(ev, arg); });
    m_dialogueName = name;
    ++m_dialogueVersion;
    return m_runner->start(node);
}

void GameplayState::stopDialogue() {
    m_runner.reset();
    m_dialogueName.clear();
    ++m_dialogueVersion;
}

nlohmann::ordered_json GameplayState::toJson() const {
    nlohmann::ordered_json j;
    j["format"] = "agr.gameplay";
    j["version"] = 1;
    j["variables"] = m_vars.toJson();
    j["inventory"] = m_inventory.toJson();
    j["quests"] = m_quests->toJson();
    if (m_runner && m_runner->active() && m_runner->current()) {
        j["dialogue"] = {{"name", m_dialogueName}, {"node", m_runner->current()->id}};
    }
    return j;
}

Status GameplayState::fromJson(const nlohmann::ordered_json& j) {
    if (!j.is_object() || j.value("format", "") != "agr.gameplay")
        return makeError(Error::Code::ParseError, "gameplay: not an \"agr.gameplay\" snapshot");
    // Validate on copies first so a bad snapshot changes nothing.
    GameVariables vars;
    if (j.contains("variables")) {
        if (Status s = vars.fromJson(j["variables"]); !s) return s;
    }
    Inventory inv(&m_items);
    if (j.contains("inventory")) {
        if (Status s = inv.fromJson(j["inventory"]); !s) return s;
    }
    m_vars.clear();
    for (const auto& [k, v] : vars.values()) m_vars.set(k, v);
    if (j.contains("inventory")) (void)m_inventory.fromJson(j["inventory"]);
    if (j.contains("quests")) {
        if (Status s = m_quests->fromJson(j["quests"]); !s) return s;
    } else {
        m_quests->reset();
    }
    stopDialogue();
    if (j.contains("dialogue")) {
        const auto& d = j["dialogue"];
        const std::string name = d.value("name", "");
        if (hasDialogue(name)) (void)startDialogue(name, d.value("node", ""));
    }
    return {};
}

void GameplayState::reset() {
    stopDialogue();
    m_vars.clear();
    m_inventory.clear();  // bag and equipment
    m_quests->reset();
    m_questEvents.clear();
    m_dialogueEvents.clear();
}

u64 GameplayState::version() const {
    return m_vars.version() + m_inventory.version() + m_quests->version() + m_dialogueVersion +
           (m_runner ? m_runner->version() : 0);
}

} // namespace agr
