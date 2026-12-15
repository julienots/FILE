#include <cstring>
#include <cstdlib>
#include "agr/runtime/GameVariables.hpp"

#include <charconv>
#include <cmath>
#include <format>
#include <nlohmann/json.hpp>

namespace agr {
namespace {

/// Whole-string number parse, locale-independent (the engine keeps the C locale). Not
/// std::from_chars: Android's libc++ has no floating-point overloads.
[[maybe_unused]] bool parseNumber(const char* first, const char* last, double& out) {
    char buf[128];
    const auto n = static_cast<std::size_t>(last - first);
    if (n == 0 || n >= sizeof(buf)) return false;
    std::memcpy(buf, first, n);
    buf[n] = '\0';
    char* end = nullptr;
    out = std::strtod(buf, &end);
    return end == buf + n;
}
} // namespace

using json = nlohmann::ordered_json;

// ---------------------------------------------------------------------------------------------
// GameValue
// ---------------------------------------------------------------------------------------------

bool GameValue::truthy() const {
    switch (type) {
        case Type::Null: return false;
        case Type::Bool: return boolean;
        case Type::Number: return number != 0.0 && !std::isnan(number);
        case Type::String: return !string.empty();
    }
    return false;
}

f64 GameValue::asNumber() const {
    switch (type) {
        case Type::Null: return 0.0;
        case Type::Bool: return boolean ? 1.0 : 0.0;
        case Type::Number: return number;
        case Type::String: {
            f64 v = 0.0;
            const char* first = string.data();
            const char* last = first + string.size();
            return parseNumber(first, last, v) ? v : 0.0;
        }
    }
    return 0.0;
}

static std::string formatNumber(f64 n) {
    if (std::isfinite(n) && n == std::floor(n) && std::fabs(n) < 1e15) {
        return std::to_string(static_cast<i64>(n));
    }
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof(buf), n);
    return std::string(buf, res.ptr);
}

std::string GameValue::asString() const {
    switch (type) {
        case Type::Null: return {};
        case Type::Bool: return boolean ? "true" : "false";
        case Type::Number: return formatNumber(number);
        case Type::String: return string;
    }
    return {};
}

bool GameValue::operator==(const GameValue& other) const {
    if (type != other.type) return false;
    switch (type) {
        case Type::Null: return true;
        case Type::Bool: return boolean == other.boolean;
        case Type::Number: return number == other.number;
        case Type::String: return string == other.string;
    }
    return false;
}

const char* gameValueTypeName(GameValue::Type type) {
    switch (type) {
        case GameValue::Type::Null: return "null";
        case GameValue::Type::Bool: return "bool";
        case GameValue::Type::Number: return "number";
        case GameValue::Type::String: return "string";
    }
    return "null";
}

// ---------------------------------------------------------------------------------------------
// Tokenizer + recursive-descent parser
// ---------------------------------------------------------------------------------------------

namespace {

struct Token {
    enum class Kind : u8 { End, Number, String, Ident, Op };
    Kind kind = Kind::End;
    std::string text;  ///< Identifier / operator spelling, or the decoded string literal.
    f64 number = 0.0;
    usize offset = 0;  ///< Byte offset in the source (column = offset + 1).
    usize length = 0;
};

Error parseError(usize offset, const std::string& message) {
    return makeError(Error::Code::ParseError, std::format("column {}: {}", offset + 1, message));
}

bool isIdentStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool isIdentChar(char c) { return isIdentStart(c) || (c >= '0' && c <= '9') || c == '.'; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

Result<std::vector<Token>> tokenize(std::string_view src) {
    std::vector<Token> out;
    usize i = 0;
    while (i < src.size()) {
        const char c = src[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            ++i;
            continue;
        }
        Token t;
        t.offset = i;
        if (isDigit(c) || (c == '.' && i + 1 < src.size() && isDigit(src[i + 1]))) {
            usize j = i;
            while (j < src.size() && isDigit(src[j])) ++j;
            if (j < src.size() && src[j] == '.') {
                ++j;
                while (j < src.size() && isDigit(src[j])) ++j;
            }
            if (j < src.size() && isIdentStart(src[j])) return parseError(j, "invalid character in number");
            t.kind = Token::Kind::Number;
            double num = 0.0;
            if (!parseNumber(src.data() + i, src.data() + j, num)) return parseError(i, "invalid number");
            t.number = num;
            t.length = j - i;
            i = j;
        } else if (c == '"' || c == '\'') {
            usize j = i + 1;
            std::string value;
            bool closed = false;
            while (j < src.size()) {
                const char d = src[j];
                if (d == c) {
                    closed = true;
                    ++j;
                    break;
                }
                if (d == '\\' && j + 1 < src.size()) {
                    const char e = src[j + 1];
                    value += e == 'n' ? '\n' : (e == 't' ? '\t' : e);
                    j += 2;
                    continue;
                }
                value += d;
                ++j;
            }
            if (!closed) return parseError(i, "unterminated string");
            t.kind = Token::Kind::String;
            t.text = std::move(value);
            t.length = j - i;
            i = j;
        } else if (isIdentStart(c)) {
            usize j = i;
            while (j < src.size() && isIdentChar(src[j])) ++j;
            if (src[j - 1] == '.') return parseError(j - 1, "variable name cannot end with '.'");
            t.kind = Token::Kind::Ident;
            t.text = std::string(src.substr(i, j - i));
            t.length = j - i;
            i = j;
        } else {
            static constexpr std::string_view kTwo[] = {"==", "!=", "<=", ">=", "&&", "||", "+=", "-=", "*=", "/="};
            static constexpr std::string_view kOne = "<>!()+-*/,;=";
            t.kind = Token::Kind::Op;
            bool found = false;
            for (std::string_view op : kTwo) {
                if (src.substr(i, 2) == op) {
                    t.text = std::string(op);
                    found = true;
                    break;
                }
            }
            if (!found) {
                if (kOne.find(c) == std::string_view::npos) {
                    return parseError(i, std::format("unexpected character '{}'", c));
                }
                t.text = std::string(1, c);
            }
            t.length = t.text.size();
            i += t.length;
        }
        out.push_back(std::move(t));
    }
    Token end;
    end.offset = src.size();
    out.push_back(end);
    return out;
}

} // namespace

/// Builds Expression ASTs from a token stream (shared by conditions and effect statements).
class ExpressionParser {
public:
    explicit ExpressionParser(const std::vector<Token>& tokens) : m_tokens(tokens) {}

    const Token& peek() const { return m_tokens[m_pos]; }
    usize pos() const { return m_pos; }
    void skip() { if (m_pos + 1 < m_tokens.size()) ++m_pos; }
    bool isOp(std::string_view op) const { return peek().kind == Token::Kind::Op && peek().text == op; }
    bool isWord(std::string_view w) const { return peek().kind == Token::Kind::Ident && peek().text == w; }
    bool atEnd() const { return peek().kind == Token::Kind::End; }

    /// Parses one full expression into `out` (its root is set).
    Status parseInto(Expression& out) {
        m_expr = &out;
        auto root = parseOr();
        if (!root) return root.error();
        out.m_root = root.value();
        return {};
    }

    static std::string describe(const Token& t) {
        switch (t.kind) {
            case Token::Kind::End: return "end of expression";
            case Token::Kind::Number: return "number";
            case Token::Kind::String: return "string";
            case Token::Kind::Ident: return std::format("'{}'", t.text);
            case Token::Kind::Op: return std::format("'{}'", t.text);
        }
        return "token";
    }

private:
    const std::vector<Token>& m_tokens;
    usize m_pos = 0;
    Expression* m_expr = nullptr;
    i32 m_depth = 0;
    static constexpr i32 kMaxDepth = 200;

    i32 add(Expression::Node node) {
        m_expr->m_nodes.push_back(std::move(node));
        return static_cast<i32>(m_expr->m_nodes.size() - 1);
    }
    i32 binary(Expression::Node::Kind kind, char op, i32 a, i32 b) {
        Expression::Node n;
        n.kind = kind;
        n.op = op;
        n.a = a;
        n.b = b;
        return add(std::move(n));
    }

    Result<i32> parseOr() {
        auto lhs = parseAnd();
        if (!lhs) return lhs;
        i32 node = lhs.value();
        while (isWord("or") || isOp("||")) {
            skip();
            auto rhs = parseAnd();
            if (!rhs) return rhs;
            node = binary(Expression::Node::Kind::Or, 0, node, rhs.value());
        }
        return node;
    }

    Result<i32> parseAnd() {
        auto lhs = parseNot();
        if (!lhs) return lhs;
        i32 node = lhs.value();
        while (isWord("and") || isOp("&&")) {
            skip();
            auto rhs = parseNot();
            if (!rhs) return rhs;
            node = binary(Expression::Node::Kind::And, 0, node, rhs.value());
        }
        return node;
    }

    Result<i32> parseNot() {
        if (isWord("not") || isOp("!")) {
            if (++m_depth > kMaxDepth) return parseError(peek().offset, "expression nested too deeply");
            skip();
            auto inner = parseNot();
            --m_depth;
            if (!inner) return inner;
            return binary(Expression::Node::Kind::Not, 0, inner.value(), -1);
        }
        return parseCompare();
    }

    Result<i32> parseCompare() {
        auto lhs = parseAdditive();
        if (!lhs) return lhs;
        i32 node = lhs.value();
        for (;;) {
            char op = 0;
            if (isOp("==")) op = '=';
            else if (isOp("!=")) op = '!';
            else if (isOp("<")) op = '<';
            else if (isOp("<=")) op = 'l';
            else if (isOp(">")) op = '>';
            else if (isOp(">=")) op = 'g';
            else if (isOp("=")) return parseError(peek().offset, "'=' is an assignment; use '==' to compare");
            else break;
            skip();
            auto rhs = parseAdditive();
            if (!rhs) return rhs;
            node = binary(Expression::Node::Kind::Compare, op, node, rhs.value());
        }
        return node;
    }

    Result<i32> parseAdditive() {
        auto lhs = parseMultiplicative();
        if (!lhs) return lhs;
        i32 node = lhs.value();
        while (isOp("+") || isOp("-")) {
            const char op = peek().text[0];
            skip();
            auto rhs = parseMultiplicative();
            if (!rhs) return rhs;
            node = binary(Expression::Node::Kind::Arith, op, node, rhs.value());
        }
        return node;
    }

    Result<i32> parseMultiplicative() {
        auto lhs = parseUnary();
        if (!lhs) return lhs;
        i32 node = lhs.value();
        while (isOp("*") || isOp("/")) {
            const char op = peek().text[0];
            skip();
            auto rhs = parseUnary();
            if (!rhs) return rhs;
            node = binary(Expression::Node::Kind::Arith, op, node, rhs.value());
        }
        return node;
    }

    Result<i32> parseUnary() {
        if (isOp("-")) {
            if (++m_depth > kMaxDepth) return parseError(peek().offset, "expression nested too deeply");
            skip();
            auto inner = parseUnary();
            --m_depth;
            if (!inner) return inner;
            return binary(Expression::Node::Kind::Negate, 0, inner.value(), -1);
        }
        return parsePrimary();
    }

    Result<i32> parsePrimary() {
        const Token& t = peek();
        Expression::Node n;
        switch (t.kind) {
            case Token::Kind::Number:
                n.literal = GameValue(t.number);
                skip();
                return add(std::move(n));
            case Token::Kind::String:
                n.literal = GameValue(t.text);
                skip();
                return add(std::move(n));
            case Token::Kind::Ident: {
                if (t.text == "true" || t.text == "false") {
                    n.literal = GameValue(t.text == "true");
                    skip();
                    return add(std::move(n));
                }
                if (t.text == "and" || t.text == "or" || t.text == "not") {
                    return parseError(t.offset, std::format("expected a value, found '{}'", t.text));
                }
                n.name = t.text;
                skip();
                if (!isOp("(")) {
                    n.kind = Expression::Node::Kind::Variable;
                    return add(std::move(n));
                }
                n.kind = Expression::Node::Kind::Call;
                skip();
                if (!isOp(")")) {
                    for (;;) {
                        auto arg = parseNested();
                        if (!arg) return arg;
                        n.args.push_back(arg.value());
                        if (isOp(",")) {
                            skip();
                            continue;
                        }
                        break;
                    }
                }
                if (!isOp(")")) return parseError(peek().offset, std::format("expected ')' or ',', found {}", describe(peek())));
                skip();
                return add(std::move(n));
            }
            case Token::Kind::Op:
                if (t.text == "(") {
                    skip();
                    auto inner = parseNested();
                    if (!inner) return inner;
                    if (!isOp(")")) return parseError(peek().offset, std::format("expected ')', found {}", describe(peek())));
                    skip();
                    return inner;
                }
                return parseError(t.offset, std::format("expected a value, found '{}'", t.text));
            case Token::Kind::End: return parseError(t.offset, "unexpected end of expression");
        }
        return parseError(t.offset, "unexpected token");
    }

    Result<i32> parseNested() {
        if (++m_depth > kMaxDepth) return parseError(peek().offset, "expression nested too deeply");
        auto r = parseOr();
        --m_depth;
        return r;
    }
};

// ---------------------------------------------------------------------------------------------
// Expression
// ---------------------------------------------------------------------------------------------

static bool isBlank(std::string_view s) {
    for (char c : s) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') return false;
    }
    return true;
}

Result<Expression> Expression::parse(std::string_view source) {
    Expression e;
    e.m_source = std::string(source);
    if (isBlank(source)) return e;
    auto tokens = tokenize(source);
    if (!tokens) return tokens.error();
    ExpressionParser p(tokens.value());
    if (auto st = p.parseInto(e); !st) return st.error();
    if (!p.atEnd()) {
        return parseError(p.peek().offset, std::format("unexpected {} after expression", ExpressionParser::describe(p.peek())));
    }
    return e;
}

GameValue Expression::evaluate(const GameVariables& vars) const {
    if (m_root < 0) return GameValue(true);
    return eval(vars, m_root);
}

namespace {

/// Replaces a Null operand by the empty value of the other operand's type.
void coerceNull(GameValue& a, const GameValue& b) {
    if (!a.isNull() || b.isNull()) return;
    switch (b.type) {
        case GameValue::Type::Bool: a = GameValue(false); break;
        case GameValue::Type::Number: a = GameValue(0.0); break;
        case GameValue::Type::String: a = GameValue(std::string()); break;
        case GameValue::Type::Null: break;
    }
}

bool compareValues(GameValue a, GameValue b, char op) {
    coerceNull(a, b);
    coerceNull(b, a);
    using T = GameValue::Type;
    const bool aStr = a.type == T::String, bStr = b.type == T::String;
    if (op == '=' || op == '!') {
        bool eq;
        if (a.type == T::Null && b.type == T::Null) eq = true;
        else if (aStr && bStr) eq = a.string == b.string;
        else if (aStr || bStr) eq = false;  // string vs number / bool: never equal
        else if (a.type == T::Bool && b.type == T::Bool) eq = a.boolean == b.boolean;
        else eq = a.asNumber() == b.asNumber();
        return op == '=' ? eq : !eq;
    }
    if (aStr != bStr) return false;  // ordering a string against a number is meaningless
    if (aStr) {
        const int c = a.string.compare(b.string);
        return op == '<' ? c < 0 : op == 'l' ? c <= 0 : op == '>' ? c > 0 : c >= 0;
    }
    const f64 x = a.asNumber(), y = b.asNumber();
    return op == '<' ? x < y : op == 'l' ? x <= y : op == '>' ? x > y : x >= y;
}

GameValue arith(const GameValue& a, const GameValue& b, char op) {
    using T = GameValue::Type;
    if (op == '+' && (a.type == T::String || b.type == T::String)) return GameValue(a.asString() + b.asString());
    const f64 x = a.asNumber(), y = b.asNumber();
    switch (op) {
        case '+': return GameValue(x + y);
        case '-': return GameValue(x - y);
        case '*': return GameValue(x * y);
        case '/': return GameValue(y == 0.0 ? 0.0 : x / y);
        default: return GameValue(x);
    }
}

} // namespace

GameValue Expression::eval(const GameVariables& vars, i32 index) const {
    const Node& n = m_nodes[static_cast<usize>(index)];
    switch (n.kind) {
        case Node::Kind::Literal: return n.literal;
        case Node::Kind::Variable: return vars.get(n.name);
        case Node::Kind::Call: {
            std::vector<GameValue> args;
            args.reserve(n.args.size());
            for (i32 a : n.args) args.push_back(eval(vars, a));
            return vars.call(n.name, args);
        }
        case Node::Kind::Not: return GameValue(!eval(vars, n.a).truthy());
        case Node::Kind::Negate: return GameValue(-eval(vars, n.a).asNumber());
        case Node::Kind::And: return GameValue(eval(vars, n.a).truthy() && eval(vars, n.b).truthy());
        case Node::Kind::Or: return GameValue(eval(vars, n.a).truthy() || eval(vars, n.b).truthy());
        case Node::Kind::Compare: return GameValue(compareValues(eval(vars, n.a), eval(vars, n.b), n.op));
        case Node::Kind::Arith: return arith(eval(vars, n.a), eval(vars, n.b), n.op);
    }
    return {};
}

// ---------------------------------------------------------------------------------------------
// Effects
// ---------------------------------------------------------------------------------------------

Result<Effects> Effects::parse(std::string_view source) {
    Effects fx;
    fx.m_source = std::string(source);
    if (isBlank(source)) return fx;
    auto tokens = tokenize(source);
    if (!tokens) return tokens.error();
    ExpressionParser p(tokens.value());
    while (!p.atEnd()) {
        if (p.isOp(";")) {  // empty statement / trailing separator
            p.skip();
            continue;
        }
        const Token& first = p.peek();
        if (first.kind != Token::Kind::Ident || first.text == "true" || first.text == "false" || first.text == "and" ||
            first.text == "or" || first.text == "not") {
            return parseError(first.offset, std::format("expected a variable name, found {}", ExpressionParser::describe(first)));
        }
        Statement st;
        const usize startTok = p.pos();
        const Token& after = tokens.value()[startTok + 1];
        if (after.kind == Token::Kind::Op && after.text == "(") {
            // Bare call statement: parse the whole call as an expression.
            const usize exprStart = first.offset;
            if (auto s = p.parseInto(st.value); !s) return s.error();
            st.value.m_source = std::string(source.substr(exprStart, p.peek().offset - exprStart));
        } else {
            st.target = first.text;
            p.skip();
            const Token& opTok = p.peek();
            if (opTok.kind != Token::Kind::Op ||
                (opTok.text != "=" && opTok.text != "+=" && opTok.text != "-=" && opTok.text != "*=" && opTok.text != "/=")) {
                return parseError(opTok.offset, std::format("expected '=', '+=', '-=', '*=' or '/=' after '{}', found {}",
                                                            st.target, ExpressionParser::describe(opTok)));
            }
            st.op = opTok.text[0];
            p.skip();
            const usize exprStart = p.peek().offset;
            if (auto s = p.parseInto(st.value); !s) return s.error();
            st.value.m_source = std::string(source.substr(exprStart, p.peek().offset - exprStart));
        }
        if (!p.atEnd() && !p.isOp(";")) {
            return parseError(p.peek().offset, std::format("expected ';' between effects, found {}", ExpressionParser::describe(p.peek())));
        }
        fx.m_statements.push_back(std::move(st));
    }
    return fx;
}

void Effects::apply(GameVariables& vars) const {
    for (const Statement& st : m_statements) {
        GameValue v = st.value.evaluate(vars);
        if (st.target.empty()) continue;  // call statement: the call itself was the effect
        if (st.op != '=') v = arith(vars.get(st.target), v, st.op);
        vars.set(st.target, std::move(v));
    }
}

// ---------------------------------------------------------------------------------------------
// GameVariables
// ---------------------------------------------------------------------------------------------

static const GameValue kNullValue{};

void GameVariables::set(const std::string& name, GameValue value) {
    if (value.isNull()) {
        erase(name);
        return;
    }
    auto it = m_values.find(name);
    if (it != m_values.end()) {
        if (it->second == value) return;
        it->second = std::move(value);
        notify(name, it->second);
        return;
    }
    auto [ins, _] = m_values.emplace(name, std::move(value));
    notify(name, ins->second);
}

const GameValue& GameVariables::get(std::string_view name) const {
    auto it = m_values.find(name);
    return it == m_values.end() ? kNullValue : it->second;
}

bool GameVariables::has(std::string_view name) const { return m_values.find(name) != m_values.end(); }

bool GameVariables::erase(std::string_view name) {
    auto it = m_values.find(name);
    if (it == m_values.end()) return false;
    const std::string key = it->first;
    m_values.erase(it);
    notify(key, kNullValue);
    return true;
}

void GameVariables::clear() {
    while (!m_values.empty()) erase(m_values.begin()->first);
}

u32 GameVariables::addListener(ChangeCallback callback) {
    const u32 id = m_nextListener++;
    m_listeners.emplace_back(id, std::move(callback));
    return id;
}

void GameVariables::removeListener(u32 id) {
    std::erase_if(m_listeners, [id](const auto& l) { return l.first == id; });
}

void GameVariables::notify(const std::string& name, const GameValue& value) {
    ++m_version;
    if (m_listeners.empty()) return;
    // Copy: a listener may add / remove listeners or change other variables.
    const auto listeners = m_listeners;
    const GameValue copy = value;
    for (const auto& [id, cb] : listeners) {
        if (cb) cb(name, copy);
    }
}

void GameVariables::setFunction(const std::string& name, GameFunction fn) {
    if (fn) m_functions[name] = std::move(fn);
    else m_functions.erase(name);
}

GameValue GameVariables::call(std::string_view name, std::span<const GameValue> args) const {
    auto it = m_functions.find(name);
    return it == m_functions.end() ? GameValue{} : it->second(args);
}

Result<bool> GameVariables::check(std::string_view condition) const {
    auto e = Expression::parse(condition);
    if (!e) return e.error();
    return e.value().test(*this);
}

Status GameVariables::apply(std::string_view effects) {
    auto fx = Effects::parse(effects);
    if (!fx) return fx.error();
    fx.value().apply(*this);
    return {};
}

Result<GameValue> GameVariables::evaluate(std::string_view expression) const {
    auto e = Expression::parse(expression);
    if (!e) return e.error();
    return e.value().evaluate(*this);
}

json GameVariables::toJson() const {
    json values = json::object();
    for (const auto& [name, v] : m_values) {
        switch (v.type) {
            case GameValue::Type::Bool: values[name] = v.boolean; break;
            case GameValue::Type::Number:
                if (v.number == std::floor(v.number) && std::fabs(v.number) < 9007199254740992.0) {
                    values[name] = static_cast<i64>(v.number);
                } else {
                    values[name] = v.number;
                }
                break;
            case GameValue::Type::String: values[name] = v.string; break;
            case GameValue::Type::Null: break;
        }
    }
    return json{{"format", "agr.vars"}, {"version", 1}, {"values", std::move(values)}};
}

Status GameVariables::fromJson(const json& j) {
    if (!j.is_object()) return makeError(Error::Code::ParseError, "game variables: root must be an object");
    if (j.contains("format") && j["format"] != "agr.vars") {
        return makeError(Error::Code::Unsupported, "game variables: format must be \"agr.vars\"");
    }
    if (!j.contains("values") || !j["values"].is_object()) {
        return makeError(Error::Code::ParseError, "game variables: \"values\" must be an object");
    }
    std::map<std::string, GameValue, std::less<>> next;
    for (const auto& [name, v] : j["values"].items()) {
        if (v.is_boolean()) next[name] = GameValue(v.get<bool>());
        else if (v.is_number()) next[name] = GameValue(v.get<f64>());
        else if (v.is_string()) next[name] = GameValue(v.get<std::string>());
        else if (v.is_null()) continue;
        else return makeError(Error::Code::ParseError, std::format("game variables: \"{}\" must be a bool, number or string", name));
    }
    std::vector<std::string> removed;
    for (const auto& [name, _] : m_values) {
        if (!next.contains(name)) removed.push_back(name);
    }
    for (const std::string& name : removed) erase(name);
    for (auto& [name, v] : next) set(name, std::move(v));
    return {};
}

Status GameVariables::parse(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded()) return makeError(Error::Code::ParseError, "game variables: invalid JSON");
    return fromJson(j);
}

} // namespace agr
