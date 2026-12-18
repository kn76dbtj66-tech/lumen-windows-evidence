#pragma once
// Safe arithmetic expression evaluator: the formula substrate under
// programmer macros, effect parameter mapping, AI-proposed value rules
// ("dimmer = clamp(audio.level * 1.2, 0, 1)") and conditional cues.
// Parsed to an AST once, evaluated against a named-variable environment;
// there is no code execution, no I/O and no physical output (demo mode).
// Errors name the variable/function/offset -- never a silent 0 or NaN.
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core7 {

// Grammar (loosest to tightest): ternary ?:, ||, &&, == !=, < <= > >=,
// + -, * / %, unary - + !, ^ (right-assoc, binds tighter than unary
// minus: -2^2 = -4, 2^-2 = 0.25), atoms. Numbers (decimal, exponent,
// 0x hex), variables (dotted names allowed: fixture.12.dimmer is NOT --
// segments must start with a letter/underscore: audio.level, bpm),
// constants pi / tau / e / true / false, calls f(a, ...).
// Functions: abs floor ceil round trunc sign sqrt exp log log10 sin cos
// tan asin acos atan atan2(y,x) pow hypot min(...) max(...) clamp(x,lo,hi)
// lerp(a,b,t) deg2rad rad2deg. Angles are radians.
// Semantics: booleans are 1/0, truthy is != 0, comparisons/logic yield
// 1/0, && || ?: short-circuit (a guarded division really is guarded).
// Division/modulo by zero, domain errors (sqrt(-1), log(0), asin(2)),
// unknown variables and non-finite inputs/results throw
// std::invalid_argument naming the cause; nothing propagates as NaN.
class Expression {
public:
    // Throws std::invalid_argument with the byte offset of the problem.
    // Empty input, trailing junk, unknown functions, wrong arity and
    // nesting beyond 256 levels are all parse errors.
    static Expression parse(const std::string& text);

    [[nodiscard]] double evaluate(const std::map<std::string, double>& env) const;
    struct Result {
        bool ok = false;
        double value = 0.0;
        std::string error; // empty when ok
    };
    [[nodiscard]] Result tryEvaluate(const std::map<std::string, double>& env) const;

    [[nodiscard]] std::vector<std::string> variables() const; // sorted, unique
    [[nodiscard]] bool isConstant() const { return variables().empty(); }
    // Value when constant and evaluable, else nullopt (e.g. "1/0").
    [[nodiscard]] std::optional<double> constantValue() const;
    [[nodiscard]] std::size_t nodeCount() const;
    [[nodiscard]] std::size_t depth() const;
    // Canonical fully-parenthesised form; re-parsing it yields an equal
    // expression (numbers round-trip exactly).
    [[nodiscard]] std::string toString() const;
    bool operator==(const Expression& o) const { return toString() == o.toString(); }

    // Strict JSON AST ({"format":"lumen-core7-expression/1","root":{...}}):
    // a stored formula is data, revalidated node by node on load -- an
    // unknown node kind/function/arity throws, never half-loads.
    [[nodiscard]] lumen::core::json::Value toJson() const;
    static Expression fromJson(const lumen::core::json::Value& v);

    struct Node; // opaque AST node (defined in the .cpp)
private:
    std::shared_ptr<const Node> root_;
    explicit Expression(std::shared_ptr<const Node> root) : root_(std::move(root)) {}
};

} // namespace lumen::core7
