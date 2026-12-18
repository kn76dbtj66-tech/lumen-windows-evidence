#include "lumen/core7/expression.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <set>
#include <stdexcept>

namespace lumen::core7 {
namespace {
namespace json = lumen::core::json;
constexpr std::size_t kMaxDepth = 256;
constexpr std::size_t kMaxNodes = 10000;
constexpr double kPi = 3.14159265358979323846;

[[noreturn]] void fail(const std::string& msg) {
    throw std::invalid_argument("expression: " + msg);
}

struct FuncSpec { std::size_t minArgs, maxArgs; };
const std::map<std::string, FuncSpec>& functions() {
    static const std::map<std::string, FuncSpec> f = {
        {"abs", {1, 1}}, {"floor", {1, 1}}, {"ceil", {1, 1}}, {"round", {1, 1}},
        {"trunc", {1, 1}}, {"sign", {1, 1}}, {"sqrt", {1, 1}}, {"exp", {1, 1}},
        {"log", {1, 1}}, {"log10", {1, 1}}, {"sin", {1, 1}}, {"cos", {1, 1}},
        {"tan", {1, 1}}, {"asin", {1, 1}}, {"acos", {1, 1}}, {"atan", {1, 1}},
        {"deg2rad", {1, 1}}, {"rad2deg", {1, 1}},
        {"atan2", {2, 2}}, {"pow", {2, 2}}, {"hypot", {2, 2}},
        {"clamp", {3, 3}}, {"lerp", {3, 3}},
        {"min", {1, 64}}, {"max", {1, 64}},
    };
    return f;
}
bool isConstantName(const std::string& n) {
    return n == "pi" || n == "tau" || n == "e" || n == "true" || n == "false";
}
double constantValueOf(const std::string& n) {
    if (n == "pi") return kPi;
    if (n == "tau") return 2.0 * kPi;
    if (n == "e") return 2.71828182845904523536;
    if (n == "true") return 1.0;
    return 0.0; // false
}
std::string formatNumber(double v) {
    if (v == 0.0) return "0"; // also normalises -0
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}
} // namespace

struct Expression::Node {
    enum class Kind { Number, Variable, Unary, Binary, Ternary, Call } kind;
    double number = 0.0;
    std::string name; // variable / operator / function
    std::vector<std::shared_ptr<const Node>> kids;
};
using Node = Expression::Node;
using NodePtr = std::shared_ptr<const Node>;

namespace {
NodePtr makeNode(Node::Kind kind, std::string name, std::vector<NodePtr> kids,
                 double number = 0.0) {
    auto n = std::make_shared<Node>();
    n->kind = kind;
    n->name = std::move(name);
    n->kids = std::move(kids);
    n->number = number;
    return n;
}

struct Parser {
    const std::string& s;
    std::size_t pos = 0;
    std::size_t nodes = 0;
    explicit Parser(const std::string& text) : s(text) {}

    [[noreturn]] void error(const std::string& msg) const {
        fail(msg + " at offset " + std::to_string(pos));
    }
    void skipWs() { while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos; }
    void expect(char c) {
        skipWs();
        if (pos >= s.size() || s[pos] != c) error(std::string("expected '") + c + "'");
        ++pos;
    }
    NodePtr counted(NodePtr n) {
        if (++nodes > kMaxNodes) error("expression too large");
        return n;
    }

    NodePtr parseExpr(int depth) { // ternary
        if (depth > static_cast<int>(kMaxDepth)) error("nesting too deep");
        NodePtr cond = parseOr(depth);
        skipWs();
        if (pos < s.size() && s[pos] == '?') {
            ++pos;
            NodePtr a = parseExpr(depth + 1);
            expect(':');
            NodePtr b = parseExpr(depth + 1);
            return counted(makeNode(Node::Kind::Ternary, "?:", {cond, a, b}));
        }
        return cond;
    }
    NodePtr binaryLevel(int depth, NodePtr (Parser::*next)(int),
                        std::initializer_list<const char*> ops) {
        NodePtr lhs = (this->*next)(depth);
        for (;;) {
            skipWs();
            const char* matched = nullptr;
            for (const char* op : ops)
                if (s.compare(pos, std::string(op).size(), op) == 0) { matched = op; break; }
            if (!matched) return lhs;
            // A lone '=' / '!' / '&' / '|' is a typo, not an operator.
            pos += std::string(matched).size();
            NodePtr rhs = (this->*next)(depth);
            lhs = counted(makeNode(Node::Kind::Binary, matched, {lhs, rhs}));
        }
    }
    NodePtr parseOr(int d) { return binaryLevel(d, &Parser::parseAnd, {"||"}); }
    NodePtr parseAnd(int d) { return binaryLevel(d, &Parser::parseEquality, {"&&"}); }
    NodePtr parseEquality(int d) { return binaryLevel(d, &Parser::parseCompare, {"==", "!="}); }
    NodePtr parseCompare(int d) {
        return binaryLevel(d, &Parser::parseAdd, {"<=", ">=", "<", ">"});
    }
    NodePtr parseAdd(int d) { return binaryLevel(d, &Parser::parseMul, {"+", "-"}); }
    NodePtr parseMul(int d) { return binaryLevel(d, &Parser::parseUnary, {"*", "/", "%"}); }
    NodePtr parseUnary(int depth) {
        skipWs();
        if (pos < s.size() && (s[pos] == '-' || s[pos] == '+' || s[pos] == '!')) {
            const char op = s[pos++];
            // '!=' here would have been consumed by equality level; a '!'
            // directly before '=' at operand position is still an error.
            if (op == '!' && pos < s.size() && s[pos] == '=') error("unexpected '!='");
            NodePtr operand = parseUnary(depth + 1);
            if (op == '+') return operand;
            return counted(makeNode(Node::Kind::Unary, std::string(1, op), {operand}));
        }
        return parsePower(depth);
    }
    NodePtr parsePower(int depth) {
        NodePtr base = parseAtom(depth);
        skipWs();
        if (pos < s.size() && s[pos] == '^') {
            ++pos;
            NodePtr exponent = parseUnary(depth + 1); // right-assoc, signed ok
            return counted(makeNode(Node::Kind::Binary, "^", {base, exponent}));
        }
        return base;
    }
    NodePtr parseAtom(int depth) {
        skipWs();
        if (pos >= s.size()) error("unexpected end of expression");
        const char c = s[pos];
        if (c == '(') {
            ++pos;
            NodePtr inner = parseExpr(depth + 1);
            expect(')');
            return inner;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') return parseNumber();
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') return parseName(depth);
        error(std::string("unexpected character '") + c + "'");
    }
    NodePtr parseNumber() {
        const std::size_t start = pos;
        double value = 0.0;
        if (s.compare(pos, 2, "0x") == 0 || s.compare(pos, 2, "0X") == 0) {
            pos += 2;
            const std::size_t hexStart = pos;
            unsigned long long v = 0;
            while (pos < s.size() && std::isxdigit(static_cast<unsigned char>(s[pos]))) {
                const char h = s[pos++];
                const unsigned digit = h <= '9' ? h - '0' : (h | 32) - 'a' + 10;
                if (v > (std::numeric_limits<unsigned long long>::max() - digit) / 16)
                    error("hex literal too large");
                v = v * 16 + digit;
            }
            if (pos == hexStart) error("malformed hex literal");
            value = static_cast<double>(v);
        } else {
            bool anyDigit = false, anyDot = false;
            while (pos < s.size() &&
                   (std::isdigit(static_cast<unsigned char>(s[pos])) || s[pos] == '.')) {
                if (s[pos] == '.') {
                    if (anyDot) break;
                    anyDot = true;
                } else anyDigit = true;
                ++pos;
            }
            if (!anyDigit) error("malformed number");
            if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
                std::size_t q = pos + 1;
                if (q < s.size() && (s[q] == '+' || s[q] == '-')) ++q;
                if (q >= s.size() || !std::isdigit(static_cast<unsigned char>(s[q])))
                    error("malformed exponent");
                pos = q;
                while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
            }
            try {
                value = std::stod(s.substr(start, pos - start));
            } catch (const std::exception&) {
                error("number out of range");
            }
        }
        if (!std::isfinite(value)) error("number is not finite");
        return counted(makeNode(Node::Kind::Number, "", {}, value));
    }
    NodePtr parseName(int depth) {
        const std::size_t start = pos;
        while (pos < s.size() &&
               (std::isalnum(static_cast<unsigned char>(s[pos])) || s[pos] == '_'))
            ++pos;
        std::string name = s.substr(start, pos - start);
        // Dotted variable segments: audio.level (each starts letter/_).
        while (pos + 1 < s.size() && s[pos] == '.' &&
               (std::isalpha(static_cast<unsigned char>(s[pos + 1])) || s[pos + 1] == '_')) {
            ++pos;
            const std::size_t seg = pos;
            while (pos < s.size() &&
                   (std::isalnum(static_cast<unsigned char>(s[pos])) || s[pos] == '_'))
                ++pos;
            name += "." + s.substr(seg, pos - seg);
        }
        skipWs();
        if (pos < s.size() && s[pos] == '(') {
            auto it = functions().find(name);
            if (it == functions().end()) error("unknown function '" + name + "'");
            ++pos;
            std::vector<NodePtr> args;
            skipWs();
            if (!(pos < s.size() && s[pos] == ')')) {
                for (;;) {
                    args.push_back(parseExpr(depth + 1));
                    skipWs();
                    if (pos < s.size() && s[pos] == ',') { ++pos; continue; }
                    break;
                }
            }
            expect(')');
            if (args.size() < it->second.minArgs || args.size() > it->second.maxArgs)
                error("function '" + name + "' takes " +
                      (it->second.minArgs == it->second.maxArgs
                           ? std::to_string(it->second.minArgs)
                           : std::to_string(it->second.minArgs) + ".." +
                                 std::to_string(it->second.maxArgs)) +
                      " arguments, got " + std::to_string(args.size()));
            return counted(makeNode(Node::Kind::Call, name, std::move(args)));
        }
        if (isConstantName(name))
            return counted(makeNode(Node::Kind::Number, name, {}, constantValueOf(name)));
        return counted(makeNode(Node::Kind::Variable, name, {}));
    }
};

double checked(double v, const std::string& what) {
    if (std::isnan(v)) fail("domain error in " + what);
    if (!std::isfinite(v)) fail("non-finite result in " + what);
    return v;
}

double evalNode(const Node& n, const std::map<std::string, double>& env) {
    switch (n.kind) {
    case Node::Kind::Number: return n.number;
    case Node::Kind::Variable: {
        auto it = env.find(n.name);
        if (it == env.end()) fail("unknown variable '" + n.name + "'");
        if (!std::isfinite(it->second)) fail("variable '" + n.name + "' is not finite");
        return it->second;
    }
    case Node::Kind::Unary: {
        const double v = evalNode(*n.kids[0], env);
        if (n.name == "-") return -v;
        return v == 0.0 ? 1.0 : 0.0; // !
    }
    case Node::Kind::Ternary:
        return evalNode(*n.kids[evalNode(*n.kids[0], env) != 0.0 ? 1 : 2], env);
    case Node::Kind::Binary: {
        if (n.name == "&&") {
            if (evalNode(*n.kids[0], env) == 0.0) return 0.0;
            return evalNode(*n.kids[1], env) != 0.0 ? 1.0 : 0.0;
        }
        if (n.name == "||") {
            if (evalNode(*n.kids[0], env) != 0.0) return 1.0;
            return evalNode(*n.kids[1], env) != 0.0 ? 1.0 : 0.0;
        }
        const double a = evalNode(*n.kids[0], env);
        const double b = evalNode(*n.kids[1], env);
        if (n.name == "+") return checked(a + b, "addition");
        if (n.name == "-") return checked(a - b, "subtraction");
        if (n.name == "*") return checked(a * b, "multiplication");
        if (n.name == "/") {
            if (b == 0.0) fail("division by zero");
            return checked(a / b, "division");
        }
        if (n.name == "%") {
            if (b == 0.0) fail("modulo by zero");
            return checked(std::fmod(a, b), "modulo");
        }
        if (n.name == "^") return checked(std::pow(a, b), "power");
        if (n.name == "==") return a == b ? 1.0 : 0.0;
        if (n.name == "!=") return a != b ? 1.0 : 0.0;
        if (n.name == "<") return a < b ? 1.0 : 0.0;
        if (n.name == "<=") return a <= b ? 1.0 : 0.0;
        if (n.name == ">") return a > b ? 1.0 : 0.0;
        if (n.name == ">=") return a >= b ? 1.0 : 0.0;
        fail("unknown operator '" + n.name + "'");
    }
    case Node::Kind::Call: {
        std::vector<double> a;
        a.reserve(n.kids.size());
        for (const NodePtr& k : n.kids) a.push_back(evalNode(*k, env));
        const std::string& f = n.name;
        double r = 0.0;
        if (f == "abs") r = std::abs(a[0]);
        else if (f == "floor") r = std::floor(a[0]);
        else if (f == "ceil") r = std::ceil(a[0]);
        else if (f == "round") r = std::round(a[0]);
        else if (f == "trunc") r = std::trunc(a[0]);
        else if (f == "sign") r = (a[0] > 0) - (a[0] < 0);
        else if (f == "sqrt") { if (a[0] < 0) fail("sqrt of negative"); r = std::sqrt(a[0]); }
        else if (f == "exp") r = std::exp(a[0]);
        else if (f == "log") { if (a[0] <= 0) fail("log of non-positive"); r = std::log(a[0]); }
        else if (f == "log10") { if (a[0] <= 0) fail("log10 of non-positive"); r = std::log10(a[0]); }
        else if (f == "sin") r = std::sin(a[0]);
        else if (f == "cos") r = std::cos(a[0]);
        else if (f == "tan") r = std::tan(a[0]);
        else if (f == "asin") { if (std::abs(a[0]) > 1) fail("asin outside [-1,1]"); r = std::asin(a[0]); }
        else if (f == "acos") { if (std::abs(a[0]) > 1) fail("acos outside [-1,1]"); r = std::acos(a[0]); }
        else if (f == "atan") r = std::atan(a[0]);
        else if (f == "deg2rad") r = a[0] * kPi / 180.0;
        else if (f == "rad2deg") r = a[0] * 180.0 / kPi;
        else if (f == "atan2") r = std::atan2(a[0], a[1]);
        else if (f == "pow") r = std::pow(a[0], a[1]);
        else if (f == "hypot") r = std::hypot(a[0], a[1]);
        else if (f == "clamp") {
            if (a[1] > a[2]) fail("clamp with lo > hi");
            r = std::clamp(a[0], a[1], a[2]);
        } else if (f == "lerp") r = a[0] + (a[1] - a[0]) * a[2];
        else if (f == "min") r = *std::min_element(a.begin(), a.end());
        else if (f == "max") r = *std::max_element(a.begin(), a.end());
        else fail("unknown function '" + f + "'");
        return checked(r, f + "()");
    }
    }
    fail("corrupt expression node");
}

void collectVars(const Node& n, std::set<std::string>& out) {
    if (n.kind == Node::Kind::Variable) out.insert(n.name);
    for (const NodePtr& k : n.kids) collectVars(*k, out);
}
std::size_t countNodes(const Node& n) {
    std::size_t c = 1;
    for (const NodePtr& k : n.kids) c += countNodes(*k);
    return c;
}
std::size_t nodeDepth(const Node& n) {
    std::size_t d = 0;
    for (const NodePtr& k : n.kids) d = std::max(d, nodeDepth(*k));
    return d + 1;
}
std::string nodeToString(const Node& n) {
    switch (n.kind) {
    case Node::Kind::Number:
        return n.name.empty() ? formatNumber(n.number) : n.name;
    case Node::Kind::Variable: return n.name;
    case Node::Kind::Unary: return "(" + n.name + nodeToString(*n.kids[0]) + ")";
    case Node::Kind::Binary:
        return "(" + nodeToString(*n.kids[0]) + " " + n.name + " " +
               nodeToString(*n.kids[1]) + ")";
    case Node::Kind::Ternary:
        return "(" + nodeToString(*n.kids[0]) + " ? " + nodeToString(*n.kids[1]) + " : " +
               nodeToString(*n.kids[2]) + ")";
    case Node::Kind::Call: {
        std::string s = n.name + "(";
        for (std::size_t i = 0; i < n.kids.size(); ++i) {
            if (i) s += ", ";
            s += nodeToString(*n.kids[i]);
        }
        return s + ")";
    }
    }
    return "?";
}

json::Value nodeToJson(const Node& n) {
    json::Value::Object obj;
    auto kidsJson = [&] {
        json::Value::Array arr;
        for (const NodePtr& k : n.kids) arr.push_back(nodeToJson(*k));
        return json::Value(std::move(arr));
    };
    switch (n.kind) {
    case Node::Kind::Number:
        obj.emplace_back("kind", json::Value("number"));
        obj.emplace_back("value", json::Value(n.number));
        if (!n.name.empty()) obj.emplace_back("name", json::Value(n.name));
        break;
    case Node::Kind::Variable:
        obj.emplace_back("kind", json::Value("variable"));
        obj.emplace_back("name", json::Value(n.name));
        break;
    case Node::Kind::Unary:
        obj.emplace_back("kind", json::Value("unary"));
        obj.emplace_back("op", json::Value(n.name));
        obj.emplace_back("kids", kidsJson());
        break;
    case Node::Kind::Binary:
        obj.emplace_back("kind", json::Value("binary"));
        obj.emplace_back("op", json::Value(n.name));
        obj.emplace_back("kids", kidsJson());
        break;
    case Node::Kind::Ternary:
        obj.emplace_back("kind", json::Value("ternary"));
        obj.emplace_back("kids", kidsJson());
        break;
    case Node::Kind::Call:
        obj.emplace_back("kind", json::Value("call"));
        obj.emplace_back("name", json::Value(n.name));
        obj.emplace_back("kids", kidsJson());
        break;
    }
    return json::Value(std::move(obj));
}

bool validVariableName(const std::string& name) {
    if (name.empty() || isConstantName(name)) return false;
    std::size_t i = 0;
    while (i < name.size()) {
        if (!(std::isalpha(static_cast<unsigned char>(name[i])) || name[i] == '_')) return false;
        ++i;
        while (i < name.size() &&
               (std::isalnum(static_cast<unsigned char>(name[i])) || name[i] == '_'))
            ++i;
        if (i < name.size()) {
            if (name[i] != '.') return false;
            ++i;
            if (i >= name.size()) return false;
        }
    }
    return true;
}

NodePtr nodeFromJson(const json::Value& v, std::size_t depth, std::size_t& budget) {
    if (depth > kMaxDepth) fail("JSON expression nesting too deep");
    if (budget == 0) fail("JSON expression too large");
    --budget;
    if (!v.isObject()) fail("JSON expression node is not an object");
    const json::Value* kindV = v.find("kind");
    if (!kindV || !kindV->isString()) fail("JSON expression node missing kind");
    const std::string kind = kindV->asString();
    auto strField = [&](const char* key) -> std::string {
        const json::Value* f = v.find(key);
        if (!f || !f->isString() || f->asString().empty())
            fail(std::string("JSON expression node missing '") + key + "'");
        return f->asString();
    };
    auto kidsField = [&] {
        const json::Value* f = v.find("kids");
        if (!f || !f->isArray()) fail("JSON expression node missing kids");
        std::vector<NodePtr> kids;
        for (const json::Value& k : f->asArray())
            kids.push_back(nodeFromJson(k, depth + 1, budget));
        return kids;
    };
    auto noExtraKeys = [&](std::initializer_list<const char*> allowed) {
        for (const auto& [key, val] : v.asObject()) {
            bool ok = false;
            for (const char* a : allowed) ok = ok || key == a;
            if (!ok) fail("JSON expression node has unknown key '" + key + "'");
        }
    };
    if (kind == "number") {
        noExtraKeys({"kind", "value", "name"});
        const json::Value* val = v.find("value");
        if (!val || !val->isNumber() || !std::isfinite(val->asNumber()))
            fail("JSON number node has bad value");
        std::string name;
        if (const json::Value* n = v.find("name")) {
            if (!n->isString() || !isConstantName(n->asString()) ||
                constantValueOf(n->asString()) != val->asNumber())
                fail("JSON number node has inconsistent constant name");
            name = n->asString();
        }
        return makeNode(Node::Kind::Number, name, {}, val->asNumber());
    }
    if (kind == "variable") {
        noExtraKeys({"kind", "name"});
        const std::string name = strField("name");
        if (!validVariableName(name)) fail("JSON variable has bad name '" + name + "'");
        return makeNode(Node::Kind::Variable, name, {});
    }
    if (kind == "unary") {
        noExtraKeys({"kind", "op", "kids"});
        const std::string op = strField("op");
        if (op != "-" && op != "!") fail("JSON unary has bad op '" + op + "'");
        auto kids = kidsField();
        if (kids.size() != 1) fail("JSON unary needs exactly 1 kid");
        return makeNode(Node::Kind::Unary, op, std::move(kids));
    }
    if (kind == "binary") {
        noExtraKeys({"kind", "op", "kids"});
        const std::string op = strField("op");
        static const std::set<std::string> ops = {"+", "-", "*", "/", "%", "^", "==", "!=",
                                                  "<", "<=", ">", ">=", "&&", "||"};
        if (!ops.count(op)) fail("JSON binary has bad op '" + op + "'");
        auto kids = kidsField();
        if (kids.size() != 2) fail("JSON binary needs exactly 2 kids");
        return makeNode(Node::Kind::Binary, op, std::move(kids));
    }
    if (kind == "ternary") {
        noExtraKeys({"kind", "kids"});
        auto kids = kidsField();
        if (kids.size() != 3) fail("JSON ternary needs exactly 3 kids");
        return makeNode(Node::Kind::Ternary, "?:", std::move(kids));
    }
    if (kind == "call") {
        noExtraKeys({"kind", "name", "kids"});
        const std::string name = strField("name");
        auto it = functions().find(name);
        if (it == functions().end()) fail("JSON call has unknown function '" + name + "'");
        auto kids = kidsField();
        if (kids.size() < it->second.minArgs || kids.size() > it->second.maxArgs)
            fail("JSON call '" + name + "' has wrong arity");
        return makeNode(Node::Kind::Call, name, std::move(kids));
    }
    fail("JSON expression has unknown kind '" + kind + "'");
}
} // namespace

Expression Expression::parse(const std::string& text) {
    Parser p(text);
    p.skipWs();
    if (p.pos >= text.size()) fail("empty expression");
    NodePtr root = p.parseExpr(0);
    p.skipWs();
    if (p.pos != text.size())
        fail("trailing characters at offset " + std::to_string(p.pos) + ": '" +
             text.substr(p.pos) + "'");
    return Expression(root);
}

double Expression::evaluate(const std::map<std::string, double>& env) const {
    return evalNode(*root_, env);
}
Expression::Result Expression::tryEvaluate(const std::map<std::string, double>& env) const {
    try {
        return Result{true, evaluate(env), {}};
    } catch (const std::invalid_argument& e) {
        return Result{false, 0.0, e.what()};
    }
}
std::vector<std::string> Expression::variables() const {
    std::set<std::string> out;
    collectVars(*root_, out);
    return {out.begin(), out.end()};
}
std::optional<double> Expression::constantValue() const {
    if (!isConstant()) return std::nullopt;
    auto r = tryEvaluate({});
    if (!r.ok) return std::nullopt;
    return r.value;
}
std::size_t Expression::nodeCount() const { return countNodes(*root_); }
std::size_t Expression::depth() const { return nodeDepth(*root_); }
std::string Expression::toString() const { return nodeToString(*root_); }

json::Value Expression::toJson() const {
    json::Value::Object obj;
    obj.emplace_back("format", json::Value("lumen-core7-expression/1"));
    obj.emplace_back("root", nodeToJson(*root_));
    return json::Value(std::move(obj));
}
Expression Expression::fromJson(const json::Value& v) {
    if (!v.isObject()) fail("JSON expression document is not an object");
    for (const auto& [key, val] : v.asObject())
        if (key != "format" && key != "root") fail("JSON expression has unknown key '" + key + "'");
    const json::Value* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core7-expression/1")
        fail("JSON expression has bad format tag");
    const json::Value* root = v.find("root");
    if (!root) fail("JSON expression missing root");
    std::size_t budget = kMaxNodes;
    return Expression(nodeFromJson(*root, 0, budget));
}

} // namespace lumen::core7
