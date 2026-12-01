// Gradual typing of Lua scripts from ---@param / ---@return / ---@type annotations (TypeCheck.hpp).
// A small tokenizer and a statement-level scan: only literals are typed, so every report is certain.
#include "agr/script/TypeCheck.hpp"

#include <cctype>
#include <map>
#include <optional>
#include <set>

#include "agr/core/Types.hpp"

namespace agr::script {

using agr::usize;

namespace {

enum class Tok { Name, Number, String, Punct, Eof };

struct Token {
    Tok kind = Tok::Eof;
    std::string text;
    int line = 1;
    usize offset = 0;  // byte offset of the token in the source
};

struct Annotation {
    int line = 0;
    std::string tag;   // param, return, type
    std::string name;  // param name
    std::string type;
    bool optional = false;
};

/// Lua tokens; ---@ comments become annotations attached to the next token's position.
struct Lexer {
    std::string_view src;
    usize pos = 0;
    int line = 1;
    std::vector<Token> tokens;
    std::vector<std::pair<usize, Annotation>> annotations;  // token index the annotation precedes

    static bool nameStart(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
    static bool nameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

    /// Length of "[[" / "[==[" at pos (0 if not a long bracket); level in `level`.
    usize longOpen(usize at, usize& level) const {
        if (at >= src.size() || src[at] != '[') return 0;
        usize i = at + 1;
        level = 0;
        while (i < src.size() && src[i] == '=') ++level, ++i;
        return i < src.size() && src[i] == '[' ? i - at + 1 : 0;
    }
    void skipLong(usize level) {
        const std::string close = "]" + std::string(level, '=') + "]";
        const usize end = src.find(close, pos);
        const usize stop = end == std::string_view::npos ? src.size() : end + close.size();
        for (; pos < stop; ++pos)
            if (src[pos] == '\n') ++line;
    }

    void annotation(std::string_view text) {
        // text after "---@"
        Annotation a;
        a.line = line;
        usize i = 0;
        auto word = [&]() {
            while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
            const usize s = i;
            while (i < text.size() && text[i] != ' ' && text[i] != '\t') ++i;
            return std::string(text.substr(s, i - s));
        };
        a.tag = word();
        if (a.tag == "param") {
            a.name = word();
            if (!a.name.empty() && a.name.back() == '?') {
                a.optional = true;
                a.name.pop_back();
            }
            a.type = word();
        } else if (a.tag == "return" || a.tag == "type") {
            a.type = word();
        } else {
            return;
        }
        if (a.type.empty()) return;
        annotations.push_back({tokens.size(), std::move(a)});
    }

    void run() {
        while (pos < src.size()) {
            const char c = src[pos];
            if (c == '\n') {
                ++line;
                ++pos;
                continue;
            }
            if (std::isspace(static_cast<unsigned char>(c))) {
                ++pos;
                continue;
            }
            if (c == '-' && pos + 1 < src.size() && src[pos + 1] == '-') {
                pos += 2;
                usize level = 0;
                if (const usize n = longOpen(pos, level)) {
                    pos += n;
                    skipLong(level);
                    continue;
                }
                const usize end = std::min(src.find('\n', pos), src.size());
                const std::string_view text = src.substr(pos, end - pos);
                if (text.size() >= 2 && text[0] == '-' && text[1] == '@') annotation(text.substr(2));
                pos = end;
                continue;
            }
            Token t;
            t.line = line;
            t.offset = pos;
            if (nameStart(c)) {
                const usize s = pos;
                while (pos < src.size() && nameChar(src[pos])) ++pos;
                t.kind = Tok::Name;
                t.text = std::string(src.substr(s, pos - s));
            } else if (std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && pos + 1 < src.size() && std::isdigit(static_cast<unsigned char>(src[pos + 1])))) {
                const usize s = pos;
                const bool hex = c == '0' && pos + 1 < src.size() && (src[pos + 1] == 'x' || src[pos + 1] == 'X');
                if (hex) pos += 2;
                while (pos < src.size()) {
                    const char d = src[pos];
                    const bool expSign = (d == '+' || d == '-') && pos > s &&
                                         (hex ? (src[pos - 1] == 'p' || src[pos - 1] == 'P') : (src[pos - 1] == 'e' || src[pos - 1] == 'E'));
                    if (std::isalnum(static_cast<unsigned char>(d)) || d == '.' || expSign) ++pos;
                    else break;
                }
                t.kind = Tok::Number;
                t.text = std::string(src.substr(s, pos - s));
            } else if (c == '"' || c == '\'') {
                const usize s = pos++;
                while (pos < src.size() && src[pos] != c && src[pos] != '\n') pos += src[pos] == '\\' ? 2 : 1;
                ++pos;
                t.kind = Tok::String;
                t.text = std::string(src.substr(s, std::min(pos, src.size()) - s));
            } else if (usize level = 0; const usize n = longOpen(pos, level)) {
                const usize s = pos;
                pos += n;
                skipLong(level);
                t.kind = Tok::String;
                t.text = std::string(src.substr(s, pos - s));
            } else {
                static const char* kLong[] = {"...", "..", "==", "~=", "<=", ">=", "//", "::", "<<", ">>"};
                t.kind = Tok::Punct;
                t.text = std::string(1, c);
                for (const char* op : kLong)
                    if (src.substr(pos, std::char_traits<char>::length(op)) == op) {
                        t.text = op;
                        break;
                    }
                pos += t.text.size();
            }
            tokens.push_back(std::move(t));
        }
        tokens.push_back({Tok::Eof, "", line, src.size()});
    }
};

// ------------------------------------------------------------------ types
struct Type {
    std::set<std::string> names;  // union members, "any" = anything
    bool known() const {  // every member a built-in type: literals can be judged
        static const std::set<std::string> builtin{"number", "integer", "string", "boolean", "table", "function", "nil"};
        if (names.empty()) return false;
        for (const auto& n : names)
            if (!builtin.count(n)) return false;
        return true;
    }
    std::string text() const {
        std::string s;
        for (const auto& n : names) s += (s.empty() ? "" : "|") + n;
        return s;
    }
};

Type parseType(std::string text, bool optional) {
    Type t;
    if (!text.empty() && text.back() == '?') {
        optional = true;
        text.pop_back();
    }
    usize start = 0;
    for (usize i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == '|') {
            std::string n = text.substr(start, i - start);
            if (!n.empty() && n.back() == '?') {
                optional = true;
                n.pop_back();
            }
            if (n == "float" || n == "double") n = "number";
            if (n == "int") n = "integer";
            if (n == "bool") n = "boolean";
            if (n.size() > 2 && n.substr(n.size() - 2) == "[]") n = "table";  // number[]
            if (n.rfind("table<", 0) == 0) n = "table";
            if (n.rfind("fun(", 0) == 0) n = "function";
            if (!n.empty()) t.names.insert(n);
            start = i + 1;
        }
    }
    if (optional) t.names.insert("nil");
    if (t.names.count("any") || t.names.count("unknown")) t.names = {"any"};
    return t;
}

/// The literal kind of a value ("number", "integer", "string", ...) or "" when not a literal.
struct Literal {
    std::string kind;
    bool integral = false;  // a number written without fraction or exponent
};


/// A literal value as a type name for messages.
std::string describe(const Literal& v) {
    if (v.kind == "number") return v.integral ? "un nombre entier" : "un nombre décimal";
    if (v.kind == "string") return "une chaîne";
    if (v.kind == "boolean") return "un booléen";
    if (v.kind == "nil") return "nil";
    if (v.kind == "table") return "une table";
    if (v.kind == "function") return "une fonction";
    return v.kind;
}

/// The type of an expression when it is certain: a literal, a typed variable or parameter, a call
/// of an annotated function, or an operator whose result type is fixed (comparison, not, #, ..,
/// arithmetic on numbers).
struct Value {
    std::set<std::string> kinds;  // built-in type names (number, integer, string...) or custom ones
    bool integral = false;        // a number literal written without fraction
    bool literal = false;
    std::string literalKind;      // for messages
};

Value fromLiteral(const Literal& l) {
    Value v;
    v.literal = true;
    v.literalKind = l.kind;
    v.integral = l.integral;
    v.kinds = {l.kind == "number" && l.integral ? "integer" : l.kind};
    return v;
}

bool builtinName(const std::string& n) {
    static const std::set<std::string> b{"number", "integer", "string", "boolean", "table", "function", "nil"};
    return b.count(n) > 0;
}

/// Every possible type of the value is accepted by `t` (integer values fit number).
bool acceptsValue(const Type& t, const Value& v) {
    if (t.names.count("any") || v.kinds.empty() || v.kinds.count("any")) return true;
    if (!t.known()) return true;  // custom / literal types: never judged
    for (const auto& k : v.kinds) {
        if (!builtinName(k)) return true;  // a custom type might be an alias: no certainty
        const bool ok = t.names.count(k) || (k == "integer" && t.names.count("number"));
        if (!ok) return false;
    }
    return true;
}

std::string describeValue(const Value& v) {
    if (v.literal) {
        Literal l;
        l.kind = v.literalKind;
        l.integral = v.integral;
        return describe(l);
    }
    std::string s;
    for (const auto& k : v.kinds) s += (s.empty() ? "" : "|") + k;
    return "une valeur " + s;
}

struct Signature {
    std::vector<std::pair<std::string, Type>> params;  // without self for methods
    bool variadic = false;
    std::optional<Type> ret;
    int line = 0;
};

struct Checker {
    const std::vector<Token>& t;
    std::map<usize, std::vector<Annotation>> notes;  // by token index
    std::map<std::string, Signature> functions;      // "move", "M.move", "M:move" -> also "move" key for methods
    std::map<std::string, Signature> methods;        // method name -> signature
    std::vector<TypeWarning> out;
    std::set<std::string> reported;

    explicit Checker(const std::vector<Token>& tokens) : t(tokens) {}

    void warn(int line, std::string message) {
        if (reported.insert(std::to_string(line) + message).second) out.push_back({line, std::move(message)});
    }
    const Token& at(usize i) const { return i < t.size() ? t[i] : t.back(); }
    bool is(usize i, const char* text) const { return at(i).text == text && at(i).kind != Tok::String; }

    /// Index after the matching closer of the opener at i ("(", "{", "[").
    usize skipGroup(usize i) const {
        const std::string open = at(i).text;
        const std::string close = open == "(" ? ")" : open == "{" ? "}" : "]";
        int depth = 0;
        for (; i < t.size() && at(i).kind != Tok::Eof; ++i) {
            if (at(i).kind == Tok::Punct && at(i).text == open) ++depth;
            if (at(i).kind == Tok::Punct && at(i).text == close && --depth == 0) return i + 1;
        }
        return i;
    }
    /// Index after the `end` closing a `function` keyword at i.
    usize skipFunction(usize i) const {
        int depth = 0;
        for (; i < t.size() && at(i).kind != Tok::Eof; ++i) {
            if (at(i).kind != Tok::Name) continue;
            const std::string& w = at(i).text;
            if (w == "function" || w == "if" || w == "do") ++depth;  // while / for open with `do`
            else if (w == "repeat") ++depth;
            else if (w == "until" || w == "end") {
                if (--depth == 0) return i + 1;
            }
        }
        return i;
    }

    /// The literal spanning tokens [b, e), or kind "" if the range is not exactly one literal.
    Literal literal(usize b, usize e) const {
        Literal v;
        if (b >= e) return v;
        usize s = b;
        bool negative = false;
        if (is(s, "-") && e - s >= 2 && at(s + 1).kind == Tok::Number) {
            negative = true;
            ++s;
        }
        (void)negative;
        const Token& k = at(s);
        if (k.kind == Tok::Number && s + 1 == e) {
            v.kind = "number";
            const bool hex = k.text.size() > 1 && (k.text[1] == 'x' || k.text[1] == 'X');
            v.integral = hex ? k.text.find_first_of(".pP") == std::string::npos : k.text.find_first_of(".eE") == std::string::npos;
        } else if (k.kind == Tok::String && s + 1 == e) {
            v.kind = "string";
        } else if (k.kind == Tok::Name && s + 1 == e && (k.text == "true" || k.text == "false")) {
            v.kind = "boolean";
        } else if (k.kind == Tok::Name && s + 1 == e && k.text == "nil") {
            v.kind = "nil";
        } else if (is(s, "{") && skipGroup(s) == e) {
            v.kind = "table";
        } else if (k.kind == Tok::Name && k.text == "function" && skipFunction(s) == e) {
            v.kind = "function";
        }
        return v;
    }

    /// Splits the arguments between "(" at i and its ")" into [begin, end) ranges.
    std::vector<std::pair<usize, usize>> arguments(usize open, usize& after) const {
        std::vector<std::pair<usize, usize>> args;
        after = skipGroup(open);
        const usize close = after - 1;
        if (close <= open + 1) return args;
        usize start = open + 1;
        int depth = 0;
        for (usize i = open + 1; i < close; ++i) {
            const Token& k = at(i);
            if (k.kind == Tok::Punct && (k.text == "(" || k.text == "{" || k.text == "[")) ++depth;
            else if (k.kind == Tok::Punct && (k.text == ")" || k.text == "}" || k.text == "]")) --depth;
            else if (k.kind == Tok::Name && k.text == "function") {
                i = skipFunction(i) - 1;
                continue;
            } else if (depth == 0 && k.kind == Tok::Punct && k.text == ",") {
                args.push_back({start, i});
                start = i + 1;
            }
        }
        args.push_back({start, close});
        return args;
    }

    /// End of the expression starting at b (statement level): stops at a keyword starting a new
    /// statement, ",", ";", or a closing bracket of an enclosing group.
    usize expressionEnd(usize b) const {
        static const std::set<std::string> stops{"end", "else", "elseif", "until", "local", "return", "if", "for", "while", "repeat", "do", "then", "break", "goto"};
        int depth = 0;
        usize i = b;
        for (; i < t.size() && at(i).kind != Tok::Eof; ++i) {
            const Token& k = at(i);
            if (k.kind == Tok::Name && k.text == "function") {
                i = skipFunction(i) - 1;
                continue;
            }
            if (k.kind == Tok::Punct && (k.text == "(" || k.text == "{" || k.text == "[")) ++depth;
            else if (k.kind == Tok::Punct && (k.text == ")" || k.text == "}" || k.text == "]")) {
                if (depth == 0) return i;
                --depth;
            } else if (depth == 0) {
                if (k.kind == Tok::Punct && (k.text == "," || k.text == ";" || k.text == "=")) return i;
                if (k.kind == Tok::Name && stops.count(k.text)) return i;
                // Two operands in a row (a name / literal / ")" then a name / literal): new statement.
                if (i > b && (k.kind == Tok::Name || k.kind == Tok::Number || k.kind == Tok::String)) {
                    const Token& prev = at(i - 1);
                    const bool prevOperand = prev.kind == Tok::Number || prev.kind == Tok::String ||
                                             (prev.kind == Tok::Name && prev.text != "and" && prev.text != "or" && prev.text != "not") ||
                                             (prev.kind == Tok::Punct && (prev.text == ")" || prev.text == "}" || prev.text == "]"));
                    const bool keywordOp = k.kind == Tok::Name && (k.text == "and" || k.text == "or");
                    if (prevOperand && !keywordOp) return i;
                }
            }
        }
        return i;
    }

    // ------------------------------------------------------------ pass 1: signatures
    void collect() {
        for (usize i = 0; i < t.size(); ++i) {
            if (at(i).kind != Tok::Name || at(i).text != "function") continue;
            // Annotations directly before "function" or before "local function".
            usize anchor = i;
            if (i > 0 && at(i - 1).text == "local") anchor = i - 1;
            auto it = notes.find(anchor);
            if (it == notes.end()) continue;
            // Name: a, a.b, a:b
            usize j = i + 1;
            std::string full, last;
            bool method = false;
            while (at(j).kind == Tok::Name) {
                full += at(j).text;
                last = at(j).text;
                if (is(j + 1, ".") || is(j + 1, ":")) {
                    method = is(j + 1, ":");
                    full += at(j + 1).text;
                    j += 2;
                } else {
                    ++j;
                    break;
                }
            }
            if (full.empty() || !is(j, "(")) continue;
            Signature sig;
            sig.line = at(i).line;
            usize after = 0;
            std::map<std::string, Type> types;
            for (const Annotation& a : it->second) {
                if (a.tag == "param") types[a.name] = parseType(a.type, a.optional);
                else if (a.tag == "return" && !sig.ret) sig.ret = parseType(a.type, false);
            }
            for (const auto& [b, e] : arguments(j, after)) {
                if (b >= e) continue;
                const std::string p = at(b).text;
                if (p == "...") {
                    sig.variadic = true;
                    continue;
                }
                auto tt = types.find(p);
                sig.params.push_back({p, tt == types.end() ? Type{{"any"}} : tt->second});
            }
            for (const auto& [name, ty] : types)
                if (name != "..." && name != "self") {
                    bool found = false;
                    for (const auto& pr : sig.params) found |= pr.first == name;
                    if (!found) warn(sig.line, "@param '" + name + "' : la fonction " + full + " n'a pas de paramètre de ce nom");
                }
            functions[full] = sig;
            if (method) methods[last] = sig;
        }
    }

    // ------------------------------------------------------------ pass 2: uses
    void checkCall(const std::string& fname, const Signature& sig, usize open) {
        usize after = 0;
        const auto args = arguments(open, after);
        if (!sig.variadic && args.size() > sig.params.size())
            warn(at(open).line, fname + " attend " + std::to_string(sig.params.size()) + " argument(s), " + std::to_string(args.size()) + " donné(s)");
        for (usize k = 0; k < args.size() && k < sig.params.size(); ++k) {
            const auto v = valueOf(args[k].first, args[k].second);
            if (!v) continue;
            const auto& [pname, ptype] = sig.params[k];
            if (!acceptsValue(ptype, *v))
                warn(at(args[k].first).line, fname + " : '" + pname + "' attend " + ptype.text() + ", reçoit " + describeValue(*v));
        }
        // Missing required arguments (a literal call site with fewer values).
        for (usize k = args.size(); k < sig.params.size(); ++k) {
            const Type& pt = sig.params[k].second;
            if (pt.known() && !pt.names.count("nil")) {
                warn(at(open).line, fname + " : argument '" + sig.params[k].first + "' (" + pt.text() + ") manquant");
                break;
            }
        }
    }

    struct Fn {
        std::optional<Type> ret;
        std::string name;
        int depth;  // block depth after its `function` keyword
        std::map<std::string, Type> params;  // annotated parameters, typed inside the body
    };
    std::vector<Fn> stack;
    std::map<std::string, Type> typedLocals;

    /// Declared type of a variable visible here (parameters of the enclosing functions, then
    /// typed locals).
    const Type* typeOf(const std::string& name) const {
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
            auto p = it->params.find(name);
            if (p != it->params.end()) return &p->second;
        }
        auto l = typedLocals.find(name);
        return l == typedLocals.end() ? nullptr : &l->second;
    }

    /// Range [b, e) is exactly one call (name, a.b, self:m) of an annotated function: its return type.
    std::optional<Type> callResult(usize b, usize e) const {
        if (at(b).kind != Tok::Name) return std::nullopt;
        std::string full = at(b).text, last = full;
        bool method = false;
        usize j = b;
        while ((is(j + 1, ".") || is(j + 1, ":")) && at(j + 2).kind == Tok::Name) {
            method = is(j + 1, ":");
            full += at(j + 1).text + at(j + 2).text;
            last = at(j + 2).text;
            j += 2;
        }
        if (!is(j + 1, "(") || skipGroup(j + 1) != e) return std::nullopt;
        auto f = functions.find(full);
        if (f != functions.end()) return f->second.ret;
        if (method && at(b).text == "self") {
            auto m = methods.find(last);
            if (m != methods.end()) return m->second.ret;
        }
        return std::nullopt;
    }

    /// Certain type of the expression [b, e), or nullopt.
    std::optional<Value> valueOf(usize b, usize e, int guard = 0) const {
        if (b >= e || guard > 8) return std::nullopt;
        const Literal lit = literal(b, e);
        if (!lit.kind.empty()) return fromLiteral(lit);
        if (e == b + 1 && at(b).kind == Tok::Name) {
            if (const Type* declared = typeOf(at(b).text)) {
                Value v;
                v.kinds = declared->names;
                return v;
            }
            return std::nullopt;
        }
        if (is(b, "(") && skipGroup(b) == e) return valueOf(b + 1, e - 1, guard + 1);
        if (auto r = callResult(b, e)) {
            Value v;
            v.kinds = r->names;
            return v;
        }
        // Operators at the top level of the expression.
        static const std::set<std::string> compare{"==", "~=", "<", ">", "<=", ">="};
        static const std::set<std::string> arith{"+", "-", "*", "/", "%", "^", "//"};
        bool hasCompare = false, hasConcat = false, hasLogic = false, hasArith = false, floatOp = false;
        std::vector<std::pair<usize, usize>> operands;
        usize start = b;
        int depth = 0;
        for (usize i = b; i < e; ++i) {
            const Token& k = at(i);
            if (k.kind == Tok::Name && k.text == "function") {
                i = skipFunction(i) - 1;
                continue;
            }
            if (k.kind == Tok::Punct && (k.text == "(" || k.text == "{" || k.text == "[")) ++depth;
            else if (k.kind == Tok::Punct && (k.text == ")" || k.text == "}" || k.text == "]")) --depth;
            if (depth != 0) continue;
            const bool unary = i == start;  // operator with nothing before it in this operand
            if (k.kind == Tok::Name && (k.text == "and" || k.text == "or")) hasLogic = true;
            else if (k.kind == Tok::Punct && compare.count(k.text)) hasCompare = true;
            else if (k.kind == Tok::Punct && k.text == "..") hasConcat = true;
            else if (k.kind == Tok::Punct && arith.count(k.text) && !unary) {
                hasArith = true;
                floatOp |= k.text == "/" || k.text == "^";
            } else {
                continue;
            }
            operands.push_back({start, i});
            start = i + 1;
        }
        operands.push_back({start, e});
        Value v;
        if (hasLogic) return std::nullopt;  // a and b / a or b: one of the operands
        if (hasCompare) {
            v.kinds = {"boolean"};
            return v;
        }
        if (is(b, "not") && !hasConcat && !hasArith) {
            v.kinds = {"boolean"};
            return v;
        }
        if (is(b, "#") && operands.size() == 1) {
            v.kinds = {"integer"};
            return v;
        }
        if (operands.size() < 2) {
            if (is(b, "-") && at(b + 1).kind == Tok::Name) {  // -x of a number
                auto inner = valueOf(b + 1, e, guard + 1);
                if (inner && (inner->kinds == std::set<std::string>{"number"} || inner->kinds == std::set<std::string>{"integer"})) return inner;
            }
            return std::nullopt;
        }
        bool allInteger = true, allNumeric = true, allConcatable = true;
        for (const auto& [ob, oe] : operands) {
            usize sb = ob;
            if (is(sb, "-") && sb + 1 < oe) ++sb;  // unary minus
            auto ov = valueOf(sb, oe, guard + 1);
            if (!ov) return std::nullopt;  // an unknown operand: metamethods could change the result
            for (const auto& kk : ov->kinds) {
                allInteger &= kk == "integer";
                allNumeric &= kk == "integer" || kk == "number";
                allConcatable &= kk == "integer" || kk == "number" || kk == "string";
            }
        }
        if (hasConcat && !hasArith && allConcatable) {
            v.kinds = {"string"};
            return v;
        }
        if (hasArith && !hasConcat && allNumeric) {
            v.kinds = {allInteger && !floatOp ? "integer" : "number"};
            return v;
        }
        return std::nullopt;
    }

    void check() {
        int depth = 0;
        for (usize i = 0; i < t.size() && at(i).kind != Tok::Eof; ++i) {
            const Token& k = at(i);
            if (k.kind == Tok::Name) {
                if (k.text == "function") {
                    ++depth;
                    // Its signature (same lookup as collect).
                    std::optional<Type> ret;
                    std::string full;
                    for (usize j = i + 1; at(j).kind == Tok::Name; j += 2) {
                        full += at(j).text;
                        if (!(is(j + 1, ".") || is(j + 1, ":"))) break;
                        full += at(j + 1).text;
                    }
                    auto f = functions.find(full);
                    std::map<std::string, Type> params;
                    if (f != functions.end() && f->second.line == k.line) {
                        ret = f->second.ret;
                        for (const auto& [pn, pt] : f->second.params)
                            if (!pt.names.count("any")) params[pn] = pt;
                    }
                    stack.push_back({ret, full, depth, std::move(params)});
                    continue;
                }
                if (k.text == "if" || k.text == "do" || k.text == "repeat") {
                    ++depth;
                    continue;
                }
                if (k.text == "end" || k.text == "until") {
                    if (!stack.empty() && stack.back().depth == depth) stack.pop_back();
                    --depth;
                    continue;
                }
                if (k.text == "return" && !stack.empty() && stack.back().ret) {
                    const usize e = expressionEnd(i + 1);
                    const auto v = valueOf(i + 1, e);
                    const Type& rt = *stack.back().ret;
                    if (e == i + 1) {
                        if (rt.known() && !rt.names.count("nil")) warn(k.line, stack.back().name + " doit retourner " + rt.text() + ", ne retourne rien");
                    } else if (v && !acceptsValue(rt, *v)) {
                        warn(k.line, stack.back().name + " doit retourner " + rt.text() + ", retourne " + describeValue(*v));
                    }
                    continue;
                }
                if (k.text == "local" && at(i + 1).kind == Tok::Name && at(i + 1).text != "function") {
                    // local a [, b] = ...
                    const auto note = notes.find(i);
                    std::optional<Type> declared;
                    if (note != notes.end())
                        for (const Annotation& a : note->second)
                            if (a.tag == "type") declared = parseType(a.type, false);
                    const std::string name = at(i + 1).text;
                    if (declared && is(i + 2, "=")) {  // checked before the name is in scope
                        const usize e = expressionEnd(i + 3);
                        const auto v = valueOf(i + 3, e);
                        if (v && !acceptsValue(*declared, *v))
                            warn(k.line, "'" + name + "' est de type " + declared->text() + ", reçoit " + describeValue(*v));
                    }
                    if (declared) typedLocals[name] = *declared;
                    else typedLocals.erase(name);  // a new, untyped variable of that name
                    for (auto& fn : stack) fn.params.erase(name);  // shadows a parameter
                    continue;
                }
                // Assignment to a typed local: start of statement `name = literal`.
                const Type* tl = typeOf(k.text);
                if (tl && is(i + 1, "=") && (i == 0 || at(i - 1).kind != Tok::Punct || at(i - 1).text == ";" || at(i - 1).text == ")")) {
                    const bool member = i > 0 && (is(i - 1, ".") || is(i - 1, ":"));
                    if (!member) {
                        const usize e = expressionEnd(i + 2);
                        const auto v = valueOf(i + 2, e);
                        if (v && !acceptsValue(*tl, *v))
                            warn(k.line, "'" + k.text + "' est de type " + tl->text() + ", reçoit " + describeValue(*v));
                    }
                }
                // Calls: name(...), a.b(...), obj:m(...)
                if (is(i + 1, "(") || is(i + 1, ".") || is(i + 1, ":")) {
                    std::string full = k.text;
                    usize j = i;
                    bool method = false;
                    std::string last = k.text;
                    while ((is(j + 1, ".") || is(j + 1, ":")) && at(j + 2).kind == Tok::Name) {
                        method = is(j + 1, ":");
                        full += at(j + 1).text + at(j + 2).text;
                        last = at(j + 2).text;
                        j += 2;
                    }
                    const bool definition = i > 0 && at(i - 1).text == "function";
                    if (!definition && is(j + 1, "(") && !(i > 0 && (is(i - 1, ".") || is(i - 1, ":")))) {
                        auto f = functions.find(full);
                        if (f != functions.end()) checkCall(full, f->second, j + 1);
                        else if (method && k.text == "self") {  // self:m(...): this script's method
                            auto m = methods.find(last);
                            if (m != methods.end()) checkCall(":" + last, m->second, j + 1);
                        }
                    }
                }
            }
        }
    }
};

} // namespace

std::vector<TypeWarning> checkTypes(std::string_view code) {
    Lexer lex{code};
    lex.run();
    Checker c(lex.tokens);
    for (auto& [index, a] : lex.annotations) c.notes[index].push_back(std::move(a));
    // Annotations of one block apply to the declaration right after them: carry each group to
    // the next token index (already the case) and also to "local" / "function" one token later.
    c.collect();
    c.check();
    return c.out;
}

bool isLuaIdentifier(std::string_view name) {
    static const std::set<std::string, std::less<>> keywords{"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if",
                                                             "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"};
    if (name.empty() || !(std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_')) return false;
    for (char c : name)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
    return !keywords.count(name);
}

RenameResult renameSymbol(std::string_view code, std::string_view from, std::string_view to, SymbolKind kind) {
    RenameResult r;
    r.text = std::string(code);
    if (from.empty() || from == to) return r;
    Lexer lex{code};
    lex.run();
    const std::vector<Token>& t = lex.tokens;
    auto at = [&](usize i) -> const Token& { return i < t.size() ? t[i] : t.back(); };
    auto punct = [&](usize i, const char* p) { return at(i).kind == Tok::Punct && at(i).text == p; };
    std::vector<std::pair<usize, usize>> spans;  // offset, length to replace
    const std::string quoted1 = "\"" + std::string(from) + "\"", quoted2 = "'" + std::string(from) + "'";
    for (usize i = 0; i + 1 < t.size(); ++i) {
        const Token& k = t[i];
        if (kind == SymbolKind::Function) {
            if (k.kind != Tok::Name || k.text != from) continue;
            // Engine API members (agr.audio.play) are not the script's: walk back to the chain root.
            usize root = i;
            while (root >= 2 && (punct(root - 1, ".") || punct(root - 1, ":")) && at(root - 2).kind == Tok::Name) root -= 2;
            if (root != i && at(root).text == "agr") continue;
            spans.push_back({k.offset, k.text.size()});
            r.lines.push_back(k.line);
        } else {  // signal names
            if (k.kind == Tok::String && (k.text == quoted1 || k.text == quoted2)) {
                // An argument of connect / emit / waitSignal: name ( ... "sig"
                usize j = i;
                int depth = 0;
                bool inCall = false;
                while (j > 0) {
                    --j;
                    if (punct(j, ")")) ++depth;
                    else if (punct(j, "(")) {
                        if (depth == 0) {
                            const std::string& fn = at(j - 1).text;
                            inCall = j > 0 && (fn == "connect" || fn == "emit" || fn == "waitSignal" || fn == "disconnect");
                            break;
                        }
                        --depth;
                    } else if (depth == 0 && (at(j).kind == Tok::Name && (at(j).text == "end" || at(j).text == "local" || at(j).text == "function"))) {
                        break;
                    }
                }
                if (inCall) {
                    spans.push_back({k.offset + 1, from.size()});
                    r.lines.push_back(k.line);
                }
            } else if (k.kind == Tok::Name && k.text == from && punct(i + 1, "=")) {
                // A key of a `signals = { ... }` table.
                usize j = i;
                int depth = 0;
                bool inSignals = false;
                while (j > 0) {
                    --j;
                    if (punct(j, "}")) ++depth;
                    else if (punct(j, "{")) {
                        if (depth == 0) {
                            inSignals = j >= 2 && punct(j - 1, "=") && at(j - 2).text == "signals";
                            break;
                        }
                        --depth;
                    }
                }
                if (inSignals) {
                    spans.push_back({k.offset, k.text.size()});
                    r.lines.push_back(k.line);
                }
            }
        }
    }
    for (auto it = spans.rbegin(); it != spans.rend(); ++it) r.text.replace(it->first, it->second, to);
    r.count = spans.size();
    return r;
}

} // namespace agr::script
