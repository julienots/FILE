#include "agr/runtime/Dialogue.hpp"

#include <algorithm>
#include <format>
#include <nlohmann/json.hpp>
#include <set>

namespace agr {

using json = nlohmann::ordered_json;

namespace {

constexpr const char* kTypeNames[] = {"line", "choice", "branch", "event", "end"};

Error nodeError(const std::string& id, const std::string& message) {
    return makeError(Error::Code::ParseError, std::format("dialogue node \"{}\": {}", id, message));
}

/// Reads an optional string field; false if present with another type.
bool readString(const json& j, const char* key, std::string& out) {
    if (!j.contains(key)) return true;
    if (!j[key].is_string()) return false;
    out = j[key].get<std::string>();
    return true;
}

const std::string kEmpty;

} // namespace

const char* dialogueNodeTypeName(DialogueNode::Type type) { return kTypeNames[static_cast<usize>(type)]; }

// ---------------------------------------------------------------------------------------------
// DialogueGraph
// ---------------------------------------------------------------------------------------------

Status DialogueGraph::addNode(DialogueNode node) {
    if (node.id.empty()) return makeError(Error::Code::InvalidArgument, "dialogue node: id must not be empty");
    if (m_index.contains(node.id)) return nodeError(node.id, "duplicate id");
    auto fx = Effects::parse(node.effects);
    if (!fx) return nodeError(node.id, "effects: " + fx.error().message);
    node.effectsExpr = std::move(fx.value());
    for (usize i = 0; i < node.choices.size(); ++i) {
        DialogueChoice& c = node.choices[i];
        auto cond = Expression::parse(c.condition);
        if (!cond) return nodeError(node.id, std::format("choices[{}].condition: {}", i, cond.error().message));
        c.conditionExpr = std::move(cond.value());
        auto cfx = Effects::parse(c.effects);
        if (!cfx) return nodeError(node.id, std::format("choices[{}].effects: {}", i, cfx.error().message));
        c.effectsExpr = std::move(cfx.value());
    }
    for (usize i = 0; i < node.branches.size(); ++i) {
        DialogueBranch& b = node.branches[i];
        auto cond = Expression::parse(b.condition);
        if (!cond) return nodeError(node.id, std::format("branches[{}].condition: {}", i, cond.error().message));
        b.conditionExpr = std::move(cond.value());
    }
    m_index.emplace(node.id, m_nodes.size());
    m_nodes.push_back(std::move(node));
    return {};
}

const DialogueNode* DialogueGraph::find(std::string_view id) const {
    auto it = m_index.find(id);
    return it == m_index.end() ? nullptr : &m_nodes[it->second];
}

Result<DialogueGraph> DialogueGraph::fromJson(const json& j) {
    if (!j.is_object()) return makeError(Error::Code::ParseError, "dialogue: root must be an object");
    if (!j.contains("format") || j["format"] != "agr.dialogue") {
        return makeError(Error::Code::Unsupported, "dialogue: format must be \"agr.dialogue\"");
    }
    if (!j.contains("nodes") || !j["nodes"].is_array()) return makeError(Error::Code::ParseError, "dialogue: \"nodes\" must be an array");
    DialogueGraph g;
    if (!readString(j, "start", g.m_start)) return makeError(Error::Code::ParseError, "dialogue: \"start\" must be a string");
    usize index = 0;
    for (const json& nj : j["nodes"]) {
        if (!nj.is_object() || !nj.contains("id") || !nj["id"].is_string() || nj["id"].get<std::string>().empty()) {
            return makeError(Error::Code::ParseError, std::format("dialogue: nodes[{}] needs a non-empty string \"id\"", index));
        }
        DialogueNode n;
        n.id = nj["id"].get<std::string>();
        std::string type = "line";
        if (!readString(nj, "type", type)) return nodeError(n.id, "\"type\" must be a string");
        bool known = false;
        for (usize t = 0; t < std::size(kTypeNames); ++t) {
            if (type == kTypeNames[t]) {
                n.type = static_cast<DialogueNode::Type>(t);
                known = true;
            }
        }
        if (!known) return nodeError(n.id, std::format("unknown type \"{}\" (line, choice, branch, event or end)", type));
        for (auto [key, field] : {std::pair{"speaker", &n.speaker}, {"text", &n.text}, {"textKey", &n.textKey}, {"next", &n.next},
                                  {"else", &n.elseNext}, {"event", &n.event}, {"argument", &n.argument}, {"effects", &n.effects}}) {
            if (!readString(nj, key, *field)) return nodeError(n.id, std::format("\"{}\" must be a string", key));
        }
        if (nj.contains("choices")) {
            if (!nj["choices"].is_array()) return nodeError(n.id, "\"choices\" must be an array");
            usize ci = 0;
            for (const json& cj : nj["choices"]) {
                if (!cj.is_object()) return nodeError(n.id, std::format("choices[{}] must be an object", ci));
                DialogueChoice c;
                for (auto [key, field] : {std::pair{"text", &c.text}, {"textKey", &c.textKey}, {"condition", &c.condition},
                                          {"effects", &c.effects}, {"next", &c.next}}) {
                    if (!readString(cj, key, *field)) return nodeError(n.id, std::format("choices[{}].{} must be a string", ci, key));
                }
                n.choices.push_back(std::move(c));
                ++ci;
            }
        }
        if (n.type == DialogueNode::Type::Branch) {
            if (nj.contains("branches")) {
                if (!nj["branches"].is_array()) return nodeError(n.id, "\"branches\" must be an array");
                usize bi = 0;
                for (const json& bj : nj["branches"]) {
                    DialogueBranch b;
                    if (!bj.is_object() || !readString(bj, "condition", b.condition) || !readString(bj, "next", b.next)) {
                        return nodeError(n.id, std::format("branches[{}] must be {{\"condition\": string, \"next\": string}}", bi));
                    }
                    n.branches.push_back(std::move(b));
                    ++bi;
                }
            }
            if (nj.contains("condition")) {  // short form: one condition + next
                DialogueBranch b;
                if (!readString(nj, "condition", b.condition)) return nodeError(n.id, "\"condition\" must be a string");
                b.next = n.next;
                n.next.clear();
                n.branches.insert(n.branches.begin(), std::move(b));
            }
        }
        if (auto st = g.addNode(std::move(n)); !st) return st.error();
        ++index;
    }
    if (g.m_start.empty() && !g.m_nodes.empty()) g.m_start = g.m_nodes.front().id;
    return g;
}

Result<DialogueGraph> DialogueGraph::parse(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return makeError(Error::Code::ParseError, "dialogue: invalid JSON");
    return fromJson(j);
}

json DialogueGraph::toJson() const {
    json nodes = json::array();
    for (const DialogueNode& n : m_nodes) {
        json o = {{"id", n.id}, {"type", dialogueNodeTypeName(n.type)}};
        auto put = [&o](const char* key, const std::string& v) {
            if (!v.empty()) o[key] = v;
        };
        switch (n.type) {
            case DialogueNode::Type::Line:
                put("speaker", n.speaker);
                put("text", n.text);
                put("textKey", n.textKey);
                put("next", n.next);
                break;
            case DialogueNode::Type::Choice: {
                json choices = json::array();
                for (const DialogueChoice& c : n.choices) {
                    json cj = json::object();
                    if (!c.text.empty()) cj["text"] = c.text;
                    if (!c.textKey.empty()) cj["textKey"] = c.textKey;
                    if (!c.condition.empty()) cj["condition"] = c.condition;
                    if (!c.effects.empty()) cj["effects"] = c.effects;
                    cj["next"] = c.next;
                    choices.push_back(std::move(cj));
                }
                o["choices"] = std::move(choices);
                break;
            }
            case DialogueNode::Type::Branch: {
                json branches = json::array();
                for (const DialogueBranch& b : n.branches) branches.push_back(json{{"condition", b.condition}, {"next", b.next}});
                o["branches"] = std::move(branches);
                put("else", n.elseNext);
                break;
            }
            case DialogueNode::Type::Event:
                put("event", n.event);
                put("argument", n.argument);
                put("next", n.next);
                break;
            case DialogueNode::Type::End: break;
        }
        put("effects", n.effects);
        nodes.push_back(std::move(o));
    }
    return json{{"format", "agr.dialogue"}, {"version", 1}, {"start", m_start}, {"nodes", std::move(nodes)}};
}

DialogueValidation DialogueGraph::validate() const {
    DialogueValidation v;
    auto link = [&](const DialogueNode& n, const std::string& target, const std::string& what) {
        if (!target.empty() && !find(target)) v.errors.push_back(std::format("node \"{}\": {} targets missing node \"{}\"", n.id, what, target));
    };
    if (m_start.empty()) v.errors.push_back("no start node");
    else if (!find(m_start)) v.errors.push_back(std::format("start node \"{}\" does not exist", m_start));

    for (const DialogueNode& n : m_nodes) {
        switch (n.type) {
            case DialogueNode::Type::Line:
            case DialogueNode::Type::Event:
                if (n.next.empty()) v.errors.push_back(std::format("node \"{}\" ({}) has no exit: set \"next\"", n.id, dialogueNodeTypeName(n.type)));
                link(n, n.next, "next");
                if (n.type == DialogueNode::Type::Event && n.event.empty()) {
                    v.warnings.push_back(std::format("node \"{}\": event node without an event name", n.id));
                }
                break;
            case DialogueNode::Type::Choice:
                if (n.choices.empty()) v.errors.push_back(std::format("node \"{}\" (choice) has no exit: no choices", n.id));
                for (usize i = 0; i < n.choices.size(); ++i) {
                    if (n.choices[i].next.empty()) v.errors.push_back(std::format("node \"{}\": choices[{}] has no \"next\"", n.id, i));
                    link(n, n.choices[i].next, std::format("choices[{}]", i));
                }
                break;
            case DialogueNode::Type::Branch:
                if (n.branches.empty() && n.elseNext.empty()) {
                    v.errors.push_back(std::format("node \"{}\" (branch) has no exit", n.id));
                } else if (n.elseNext.empty()) {
                    v.warnings.push_back(std::format("node \"{}\" (branch) has no \"else\": the dialogue ends when no condition holds", n.id));
                }
                for (usize i = 0; i < n.branches.size(); ++i) {
                    if (n.branches[i].next.empty()) v.errors.push_back(std::format("node \"{}\": branches[{}] has no \"next\"", n.id, i));
                    link(n, n.branches[i].next, std::format("branches[{}]", i));
                }
                link(n, n.elseNext, "else");
                break;
            case DialogueNode::Type::End: break;
        }
    }

    // Reachability from the start node.
    std::set<std::string, std::less<>> seen;
    std::vector<const DialogueNode*> stack;
    if (const DialogueNode* s = find(m_start)) {
        stack.push_back(s);
        seen.insert(s->id);
    }
    while (!stack.empty()) {
        const DialogueNode* n = stack.back();
        stack.pop_back();
        auto visit = [&](const std::string& target) {
            const DialogueNode* t = target.empty() ? nullptr : find(target);
            if (t && seen.insert(t->id).second) stack.push_back(t);
        };
        visit(n->next);
        visit(n->elseNext);
        for (const DialogueChoice& c : n->choices) visit(c.next);
        for (const DialogueBranch& b : n->branches) visit(b.next);
    }
    if (find(m_start)) {
        for (const DialogueNode& n : m_nodes) {
            if (!seen.contains(n.id)) v.warnings.push_back(std::format("node \"{}\" is unreachable from \"{}\"", n.id, m_start));
        }
    }
    return v;
}

// ---------------------------------------------------------------------------------------------
// DialogueRunner
// ---------------------------------------------------------------------------------------------

const std::string& DialogueRunner::speaker() const { return m_current ? m_current->speaker : kEmpty; }
const std::string& DialogueRunner::text() const { return m_current ? m_current->text : kEmpty; }
const std::string& DialogueRunner::textKey() const { return m_current ? m_current->textKey : kEmpty; }

Status DialogueRunner::fail(std::string message) {
    m_state = State::Error;
    m_current = nullptr;
    m_options.clear();
    m_error = std::move(message);
    ++m_version;
    return makeError(Error::Code::InvalidArgument, m_error);
}

Status DialogueRunner::start(std::string_view nodeId) {
    m_error.clear();
    const std::string id = nodeId.empty() ? m_graph->start() : std::string(nodeId);
    if (id.empty()) return fail("dialogue: no start node");
    return run(id);
}

void DialogueRunner::stop() {
    m_state = State::Idle;
    m_current = nullptr;
    m_options.clear();
    ++m_version;
}

Status DialogueRunner::advance() {
    if (m_state != State::Line) return makeError(Error::Code::InvalidArgument, "dialogue: advance() needs a line node");
    return run(m_current->next);
}

Status DialogueRunner::choose(usize optionIndex) {
    if (m_state != State::Choice) return makeError(Error::Code::InvalidArgument, "dialogue: choose() needs a choice node");
    if (optionIndex >= m_options.size()) {
        return makeError(Error::Code::InvalidArgument, std::format("dialogue: option {} out of range ({} options)", optionIndex, m_options.size()));
    }
    if (!m_options[optionIndex].enabled) {
        return makeError(Error::Code::InvalidArgument, std::format("dialogue: option {} is disabled", optionIndex));
    }
    const DialogueChoice& c = m_current->choices[m_options[optionIndex].choiceIndex];
    c.effectsExpr.apply(*m_vars);
    return run(c.next);
}

Status DialogueRunner::run(std::string id) {
    m_options.clear();
    for (u32 steps = 0;; ++steps) {
        if (steps >= kMaxAutomaticSteps) {
            return fail(std::format("dialogue: loop without player input ({} automatic steps, last node \"{}\")",
                                    kMaxAutomaticSteps, id));
        }
        if (id.empty()) {  // dead end (line without next, branch without else...): just finish
            m_state = State::Finished;
            m_current = nullptr;
            ++m_version;
            return {};
        }
        const DialogueNode* n = m_graph->find(id);
        if (!n) return fail(std::format("dialogue: missing node \"{}\"", id));
        n->effectsExpr.apply(*m_vars);
        switch (n->type) {
            case DialogueNode::Type::Line:
                m_state = State::Line;
                m_current = n;
                ++m_version;
                return {};
            case DialogueNode::Type::Choice: {
                for (usize i = 0; i < n->choices.size(); ++i) {
                    const DialogueChoice& c = n->choices[i];
                    const bool ok = c.conditionExpr.test(*m_vars);
                    if (ok || m_showDisabled) m_options.push_back(DialogueOption{i, c.text, c.textKey, ok});
                }
                const bool anyEnabled = std::any_of(m_options.begin(), m_options.end(), [](const DialogueOption& o) { return o.enabled; });
                if (!anyEnabled) return fail(std::format("dialogue: no available choice at node \"{}\"", n->id));
                m_state = State::Choice;
                m_current = n;
                ++m_version;
                return {};
            }
            case DialogueNode::Type::Branch: {
                std::string target = n->elseNext;
                for (const DialogueBranch& b : n->branches) {
                    if (b.conditionExpr.test(*m_vars)) {
                        target = b.next;
                        break;
                    }
                }
                id = std::move(target);
                break;
            }
            case DialogueNode::Type::Event:
                if (m_onEvent) m_onEvent(n->event, n->argument);
                id = n->next;
                break;
            case DialogueNode::Type::End:
                m_state = State::Finished;
                m_current = n;
                ++m_version;
                return {};
        }
    }
}

} // namespace agr
