#pragma once
// Game variables: a typed key/value store (bool, number, string) shared by dialogue, quests,
// inventory scripts and save games, plus a tiny, safe expression language to test and change it.
//
// Conditions (return a value, tested for truthiness):
//   gold >= 10 and not met_king
//   quest.dragon == "active" or (level > 5 && !cursed)
//   has("key_red")                       -- calls a host function registered with setFunction()
// Precedence, lowest first: or (||), and (&&), not (!), comparisons (== != < <= > >=),
// + -, * /, unary minus, primary (number, "string" or 'string', true, false, name, call, (expr)).
//
// Effects (statements separated by ';'):
//   gold -= 10; met_king = true; reputation += 2; give("potion", 1)
// Assignment operators: = += -= *= /=. A bare call statement invokes a host function.
//
// Nothing is ever evaluated beyond this grammar: there is no access to the engine, the file system
// or a scripting VM. Unknown variables read as an empty value that behaves like false, 0 or "",
// whichever the context needs. Division by zero gives 0. Unknown functions return an empty value.
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "agr/core/Result.hpp"
#include "agr/core/Types.hpp"

namespace agr {

/// A dynamically typed game value. `Null` is the value of a variable that was never set.
struct GameValue {
    enum class Type : u8 { Null, Bool, Number, String };
    Type type = Type::Null;
    bool boolean = false;
    f64 number = 0.0;
    std::string string;

    GameValue() = default;
    GameValue(bool v) : type(Type::Bool), boolean(v) {}
    GameValue(f64 v) : type(Type::Number), number(v) {}
    GameValue(i32 v) : type(Type::Number), number(static_cast<f64>(v)) {}
    GameValue(i64 v) : type(Type::Number), number(static_cast<f64>(v)) {}
    GameValue(u32 v) : type(Type::Number), number(static_cast<f64>(v)) {}
    GameValue(std::string v) : type(Type::String), string(std::move(v)) {}
    GameValue(const char* v) : type(Type::String), string(v) {}

    bool isNull() const { return type == Type::Null; }
    /// false / 0 / "" / Null are false, everything else is true.
    bool truthy() const;
    /// Bool -> 0/1, string -> parsed number or 0, Null -> 0.
    f64 asNumber() const;
    /// Numbers without a fractional part print as integers ("3", not "3.000000").
    std::string asString() const;
    /// Same type and same content.
    bool operator==(const GameValue& other) const;
};

/// Name of a value type: "null", "bool", "number" or "string".
const char* gameValueTypeName(GameValue::Type type);

class GameVariables;

/// Host function callable from expressions, e.g. has("key_red") backed by the player's inventory.
using GameFunction = std::function<GameValue(std::span<const GameValue> args)>;

/// A parsed condition / value expression. Cheap to copy, immutable, evaluated without allocation
/// except for string results.
class Expression {
public:
    /// Parses `source`. An empty (or blank) source gives an expression that evaluates to true.
    /// Errors are ParseError with a message like "column 7: expected ')'".
    static Result<Expression> parse(std::string_view source);

    GameValue evaluate(const GameVariables& vars) const;
    /// evaluate(vars).truthy().
    bool test(const GameVariables& vars) const { return evaluate(vars).truthy(); }
    bool empty() const { return m_nodes.empty(); }
    const std::string& source() const { return m_source; }

    /// Internal AST node (public so the parser in the .cpp can build it).
    struct Node {
        enum class Kind : u8 { Literal, Variable, Call, Not, Negate, And, Or, Compare, Arith };
        Kind kind = Kind::Literal;
        char op = 0;  ///< Compare: '=' '!' '<' 'l'(<=) '>' 'g'(>=); Arith: + - * /.
        GameValue literal;
        std::string name;
        i32 a = -1, b = -1;
        std::vector<i32> args;
    };

private:
    friend class ExpressionParser;
    friend class Effects;
    GameValue eval(const GameVariables& vars, i32 node) const;

    std::string m_source;
    std::vector<Node> m_nodes;
    i32 m_root = -1;
};

/// A parsed list of effect statements ("gold -= 10; met_king = true").
class Effects {
public:
    /// Parses `source`; an empty source gives no statement. Errors carry the column.
    static Result<Effects> parse(std::string_view source);

    /// Runs every statement in order against `vars` (later statements see earlier changes).
    void apply(GameVariables& vars) const;
    bool empty() const { return m_statements.empty(); }
    const std::string& source() const { return m_source; }

    struct Statement {
        std::string target;  ///< Variable name; empty for a bare call statement.
        char op = '=';       ///< '=', '+', '-', '*', '/' (compound assignment).
        Expression value;
    };
    const std::vector<Statement>& statements() const { return m_statements; }

private:
    std::string m_source;
    std::vector<Statement> m_statements;
};

/// Typed variable store keyed by name ("gold", "quest.dragon", "npc.king.met").
class GameVariables {
public:
    /// Called after a variable changed (set to a different value, or erased: then `value` is Null).
    using ChangeCallback = std::function<void(const std::string& name, const GameValue& value)>;

    GameVariables() = default;
    GameVariables(const GameVariables&) = default;
    GameVariables& operator=(const GameVariables&) = default;

    /// Sets `name`; listeners and the version counter only react if the value actually changed.
    void set(const std::string& name, GameValue value);
    void setBool(const std::string& name, bool v) { set(name, GameValue(v)); }
    void setNumber(const std::string& name, f64 v) { set(name, GameValue(v)); }
    void setString(const std::string& name, std::string v) { set(name, GameValue(std::move(v))); }

    /// The value, or Null if unset.
    const GameValue& get(std::string_view name) const;
    bool getBool(std::string_view name) const { return get(name).truthy(); }
    f64 getNumber(std::string_view name) const { return get(name).asNumber(); }
    std::string getString(std::string_view name) const { return get(name).asString(); }
    bool has(std::string_view name) const;
    /// Removes `name`; false if it was not set.
    bool erase(std::string_view name);
    /// Removes every variable (functions and listeners are kept).
    void clear();
    /// All variables, sorted by name.
    const std::map<std::string, GameValue, std::less<>>& values() const { return m_values; }

    /// Incremented on every change; UIs compare it with the value they last drew.
    u64 version() const { return m_version; }
    /// Registers a change listener; returns an id for removeListener().
    u32 addListener(ChangeCallback callback);
    void removeListener(u32 id);

    /// Registers (or replaces, or with an empty function removes) a host function for expressions.
    void setFunction(const std::string& name, GameFunction fn);
    /// Calls a registered function; Null if there is none.
    GameValue call(std::string_view name, std::span<const GameValue> args) const;

    /// Parses and tests a condition. Empty condition = true.
    Result<bool> check(std::string_view condition) const;
    /// Parses and runs effects.
    Status apply(std::string_view effects);
    /// Parses and evaluates an expression.
    Result<GameValue> evaluate(std::string_view expression) const;

    /// {"format": "agr.vars", "version": 1, "values": {"gold": 10, "met_king": true, "name": "Ann"}}
    /// Null values are not saved. Functions and listeners are not part of the state.
    nlohmann::ordered_json toJson() const;
    /// Replaces every value by the content of `j` (listeners are notified of each change).
    Status fromJson(const nlohmann::ordered_json& j);
    /// Same, from JSON text.
    Status parse(std::string_view text);

private:
    std::map<std::string, GameValue, std::less<>> m_values;
    std::map<std::string, GameFunction, std::less<>> m_functions;
    std::vector<std::pair<u32, ChangeCallback>> m_listeners;
    u32 m_nextListener = 1;
    u64 m_version = 0;

    void notify(const std::string& name, const GameValue& value);
};

} // namespace agr
