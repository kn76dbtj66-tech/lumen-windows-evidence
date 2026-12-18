// Photon script: lexer, parser (diagnostics with positions + suggestions),
// executor with snapshot undo transactions. Demo/virtual model only.
#include "lumen/cmd2/cmd2.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <type_traits>
#include <set>
#include <sstream>

namespace lumen::cmd2 {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
// Input-size caps (fuzz KC1/KC3/KC9/KC12): bounds recursion depth, AST
// size and selection materialisation so hostile scripts fail with a
// diagnostic instead of overflowing the stack or hanging.
constexpr int kMaxExprDepth = 100;
constexpr int kMaxBlockDepth = 64;
constexpr int kMaxExprNodes = 1000;
constexpr int kMaxFixtureId = 100000;
constexpr int kMaxRangeCount = 10000;  // matches core console range cap
constexpr double kMaxObjectId = 1000000.0;
constexpr std::size_t kMaxDiagnostics = 100;

// double -> int only after clamping into [lo, hi]; non-finite maps to lo.
int clampedInt(double v, int lo, int hi) {
    if (!std::isfinite(v)) return lo;
    return int(std::clamp(v, double(lo), double(hi)));
}
int levenshtein(const std::string& a, const std::string& b) {
    std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = int(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = int(i);
        for (std::size_t j = 1; j <= b.size(); ++j)
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1,
                               prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        prev = cur;
    }
    return prev[b.size()];
}
std::string closest(const std::string& word, const std::vector<std::string>& pool) {
    std::string best; int bestD = 3;
    for (auto& p : pool) {
        int d = levenshtein(lower(word), lower(p));
        if (d < bestD) { bestD = d; best = p; }
    }
    return best;
}

struct Token {
    enum class Kind { Ident, Number, String, Color, Var, Symbol, Sep, End } kind = Kind::End;
    std::string text; double number = 0; bool percent = false;
    std::size_t pos = 0, length = 0;
};

std::vector<Token> lex(const std::string& s, std::vector<Diagnostic>& diag) {
    std::vector<Token> out;
    std::size_t i = 0, n = s.size();
    auto diagError = [&](Diagnostic d) {
        if (diag.size() < kMaxDiagnostics) diag.push_back(std::move(d));
    };
    auto push = [&](Token::Kind k, std::string t, std::size_t p, std::size_t len) {
        Token tok; tok.kind = k; tok.text = std::move(t); tok.pos = p; tok.length = len;
        out.push_back(std::move(tok));
    };
    while (i < n) {
        char c = s[i];
        if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
        if (c == '\n' || c == ';') { push(Token::Kind::Sep, ";", i, 1); ++i; continue; }
        if (c == '#') {  // #rrggbb color, otherwise comment
            bool hex = i + 6 < n + 1 && i + 7 <= n;
            if (hex) for (int k = 1; k <= 6; ++k)
                if (!std::isxdigit((unsigned char)s[i + k])) hex = false;
            if (hex && (i + 7 == n || !std::isalnum((unsigned char)s[i + 7]))) {
                push(Token::Kind::Color, s.substr(i, 7), i, 7); i += 7; continue;
            }
            while (i < n && s[i] != '\n') ++i;
            continue;
        }
        if (c == '"' || c == '\'') {
            std::size_t start = i++; std::string val;
            while (i < n && s[i] != c && s[i] != '\n') val += s[i++];
            if (i >= n || s[i] != c)
                diagError({Diagnostic::Severity::Error, start, i - start,
                                "unterminated string", "closing quote", "", 1, 1});
            else ++i;
            push(Token::Kind::String, val, start, i - start); continue;
        }
        if (c == '$') {
            std::size_t start = i++;
            while (i < n && (std::isalnum((unsigned char)s[i]) || s[i] == '_')) ++i;
            if (i == start + 1)
                diagError({Diagnostic::Severity::Error, start, 1,
                                "expected variable name after $", "$name", "", 1, 1});
            push(Token::Kind::Var, s.substr(start + 1, i - start - 1), start, i - start);
            continue;
        }
        if (std::isdigit((unsigned char)c) ||
            (c == '.' && i + 1 < n && std::isdigit((unsigned char)s[i + 1]))) {
            std::size_t start = i; bool dot = false;
            while (i < n && (std::isdigit((unsigned char)s[i]) ||
                             (s[i] == '.' && !dot && i + 1 < n &&
                              std::isdigit((unsigned char)s[i + 1])))) {
                if (s[i] == '.') dot = true;
                ++i;
            }
            Token tok; tok.kind = Token::Kind::Number; tok.pos = start;
            tok.text = s.substr(start, i - start);
            try {
                tok.number = std::stod(tok.text);
            } catch (const std::exception&) {  // KC2: huge literal
                diagError({Diagnostic::Severity::Error, start, i - start,
                           "number literal out of range", "", "", 1, 1});
                tok.number = std::numeric_limits<double>::max();
            }
            if (i < n && s[i] == '%') { tok.percent = true; ++i; }
            tok.length = i - start;
            out.push_back(tok); continue;
        }
        if (std::isalpha((unsigned char)c) || c == '_') {
            std::size_t start = i;
            while (i < n && (std::isalnum((unsigned char)s[i]) || s[i] == '_' ||
                             s[i] == '-')) ++i;
            // trailing '-' belongs to operator, not the word (e.g. "front-3")
            while (i > start && s[i - 1] == '-') --i;
            push(Token::Kind::Ident, s.substr(start, i - start), start, i - start);
            continue;
        }
        std::string two = s.substr(i, 2);
        if (two == ".." || two == "+=" || two == "-=" || two == "->" ||
            two == ">=" || two == "<=" || two == "==" || two == "!=") {
            push(Token::Kind::Symbol, two, i, 2); i += 2; continue;
        }
        if (std::string("=+-*/(){},:<>").find(c) != std::string::npos) {
            push(Token::Kind::Symbol, std::string(1, c), i, 1); ++i; continue;
        }
        diagError({Diagnostic::Severity::Error, i, 1,
                        std::string("unexpected character '") + c + "'", "", "", 1, 1});
        ++i;
    }
    push(Token::Kind::End, "", n, 0);
    return out;
}

const std::vector<std::string>& verbs() {
    static const std::vector<std::string> v = {
        "sel","select","set","store","update","copy","move","delete","label",
        "preset","group","cue","macro","go","release","clear","blackout",
        "full","off","var","run","wait","undo","redo","if","help","all",
        "odd","even","invert","fade","delay","step"};
    return v;
}

struct ParseAbort {};  // unwinds out of pathological nesting (KC1/KC3/KC9)
struct Parser {
    std::vector<Token> toks; std::size_t i = 0;
    int blockDepth = 0;
    int exprNodes = 0;
    const Catalog& cat; const std::string& src;
    std::vector<Diagnostic> diag;
    Parser(std::vector<Token> t, const Catalog& c, const std::string& s)
        : toks(std::move(t)), cat(c), src(s) {}
    const Token& peek(std::size_t k = 0) const {
        return toks[std::min(i + k, toks.size() - 1)];
    }
    Token next() { return toks[std::min(i++, toks.size() - 1)]; }
    bool isSym(const char* s, std::size_t k = 0) const {
        return peek(k).kind == Token::Kind::Symbol && peek(k).text == s;
    }
    bool isIdent(const char* s, std::size_t k = 0) const {
        return peek(k).kind == Token::Kind::Ident && lower(peek(k).text) == s;
    }
    void error(const Token& t, std::string msg, std::string expected = "",
               std::string suggestion = "") {
        if (diag.size() >= kMaxDiagnostics) return;
        diag.push_back({Diagnostic::Severity::Error, t.pos, std::max<std::size_t>(t.length, 1),
                        std::move(msg), std::move(expected), std::move(suggestion), 1, 1});
    }
    void warn(const Token& t, std::string msg) {
        if (diag.size() >= kMaxDiagnostics) return;
        diag.push_back({Diagnostic::Severity::Warning, t.pos, std::max<std::size_t>(t.length, 1),
                        std::move(msg), "", "", 1, 1});
    }
    void skipSeps() { while (peek().kind == Token::Kind::Sep) ++i; }

    ObjectKind kindOf(const std::string& w) {
        if (w == "preset" || w == "palette") return ObjectKind::Preset;
        if (w == "group") return ObjectKind::Group;
        if (w == "cue") return ObjectKind::Cue;
        if (w == "macro") return ObjectKind::Macro;
        if (w == "fixture") return ObjectKind::Fixture;
        if (w == "executor" || w == "exec") return ObjectKind::Executor;
        return ObjectKind::None;
    }
    // [kind] (id | "name" | bare-name)
    ObjectRef parseObjectRef(bool kindRequired = true) {
        ObjectRef ref;
        if (peek().kind == Token::Kind::Ident) {
            auto k = kindOf(lower(peek().text));
            if (k != ObjectKind::None) { ref.kind = k; next(); }
        }
        if (kindRequired && ref.kind == ObjectKind::None) {
            error(peek(), "expected object kind", "preset | group | cue | macro",
                  closest(peek().text, {"preset","group","cue","macro"}));
            return ref;
        }
        if (peek().kind == Token::Kind::Number) {
            Token idTok = next(); ref.id = idTok.number;
            if (!std::isfinite(ref.id) || ref.id < 0 || ref.id > kMaxObjectId)
                error(idTok, "object id out of range");
        }
        else if (peek().kind == Token::Kind::String) {
            ref.name = next().text; ref.byName = true;
        } else if (peek().kind == Token::Kind::Ident &&
                   !isIdent("fade") && !isIdent("delay")) {
            ref.name = next().text; ref.byName = true;
        }
        // optional trailing label: store preset 3 "Warm"
        if (peek().kind == Token::Kind::String && ref.name.empty())
            ref.name = next().text;
        return ref;
    }

    bool startsSelection() {
        if (peek().kind == Token::Kind::Number) return true;
        if (peek().kind != Token::Kind::Ident) return false;
        auto w = lower(peek().text);
        return w == "all" || w == "none" || w == "odd" || w == "even" ||
               w == "invert" || w == "group" || w == "type" || w == "name";
    }
    SelTerm parseSelTerm(bool subtract) {
        SelTerm t; t.subtract = subtract;
        Token tok = peek();
        if (tok.kind == Token::Kind::Number) {
            // KC12: validate before any double->int cast; cap range size so
            // the executor never materialises an unbounded id set.
            auto fixtureId = [&](const Token& tk) {
                if (!std::isfinite(tk.number) || tk.number < 1 ||
                    tk.number > kMaxFixtureId)
                    error(tk, "fixture id out of range 1.." +
                              std::to_string(kMaxFixtureId));
                else if (tk.number != std::floor(tk.number))
                    error(tk, "fixture id must be an integer");
                return clampedInt(tk.number, 1, kMaxFixtureId);
            };
            next(); t.from = t.to = fixtureId(tok);
            if (t.from > cat.fixtureCount)
                warn(tok, "fixture id beyond patched count " +
                          std::to_string(cat.fixtureCount));
            if (isSym("..") || isIdent("thru") || isIdent("through") || isIdent("to")) {
                next();
                if (peek().kind != Token::Kind::Number) {
                    error(peek(), "expected end of range", "fixture id");
                } else {
                    Token end = next(); t.to = fixtureId(end);
                    t.kind = SelTerm::Kind::Range;
                    if (t.to < t.from) error(end, "range end before start",
                                             "end >= start");
                    const int maxCount =
                        std::clamp(cat.fixtureCount, 1, kMaxRangeCount);
                    if (t.to - t.from + 1 > maxCount)
                        error(end, "selection range too large (max " +
                                       std::to_string(maxCount) + " fixtures)");
                }
            }
            if (isIdent("step")) {
                next();
                if (peek().kind == Token::Kind::Number) {
                    Token stepTok = next();
                    if (!std::isfinite(stepTok.number) || stepTok.number < 1 ||
                        stepTok.number > kMaxFixtureId ||
                        stepTok.number != std::floor(stepTok.number))
                        error(stepTok, "step must be an integer >= 1");
                    t.step = clampedInt(stepTok.number, 1, kMaxFixtureId);
                } else error(peek(), "expected step size", "number");
            }
            return t;
        }
        if (tok.kind == Token::Kind::Ident) {
            auto w = lower(tok.text); next();
            if (w == "all") t.kind = SelTerm::Kind::All;
            else if (w == "none") t.kind = SelTerm::Kind::None;
            else if (w == "odd") t.kind = SelTerm::Kind::Odd;
            else if (w == "even") t.kind = SelTerm::Kind::Even;
            else if (w == "invert") t.kind = SelTerm::Kind::Invert;
            else if (w == "group") {
                t.kind = SelTerm::Kind::Group; t.group.kind = ObjectKind::Group;
                if (isSym(":")) next();
                if (peek().kind == Token::Kind::Number) {
                    Token idTok = next(); t.group.id = idTok.number;
                    if (!std::isfinite(t.group.id) || t.group.id < 0 ||
                        t.group.id > kMaxObjectId)
                        error(idTok, "group id out of range");
                }
                else if (peek().kind == Token::Kind::String ||
                         peek().kind == Token::Kind::Ident) {
                    t.group.name = next().text; t.group.byName = true;
                } else error(peek(), "expected group id or name", "group:front");
            } else if (w == "type" || w == "name") {
                t.kind = w == "type" ? SelTerm::Kind::TypeFilter
                                     : SelTerm::Kind::NameFilter;
                if (isSym(":")) next();
                if (peek().kind == Token::Kind::Ident ||
                    peek().kind == Token::Kind::String) t.text = next().text;
                else error(peek(), "expected filter value", w + ":wash");
            } else error(tok, "unknown selection term '" + tok.text + "'",
                         "fixture id, range, group:, all, odd, even",
                         closest(tok.text, verbs()));
            return t;
        }
        error(tok, "expected selection", "fixture id or range");
        next();
        return t;
    }
    Selection parseSelection() {
        Selection sel; bool subtract = false;
        sel.terms.push_back(parseSelTerm(false));
        while (true) {
            if (isSym("+")) { next(); subtract = false; }
            else if (isSym(",")) { next(); /* keep add/subtract mode */ }
            else if (isSym("-")) { next(); subtract = true; }
            else if (startsSelection() && peek().kind == Token::Kind::Ident &&
                     (isIdent("odd") || isIdent("even") || isIdent("invert"))) {
                subtract = false;  // filter applies to accumulated set
            } else break;
            if (!startsSelection()) {
                error(peek(), "expected selection term after operator");
                break;
            }
            sel.terms.push_back(parseSelTerm(subtract));
        }
        return sel;
    }

    void countExprNode(const Token& t) {
        if (++exprNodes > kMaxExprNodes) {
            error(t, "expression too large");
            throw ParseAbort{};
        }
    }
    Expr parseExprRoot() { exprNodes = 0; return parseExpr(0); }
    Expr parseExpr(int depth) {  // + - (lowest)
        Expr lhs = parseTerm(depth);
        while (isSym("+") || isSym("-")) {
            Token opTok = next(); countExprNode(opTok);
            Expr e; e.kind = opTok.text == "+" ? Expr::Kind::Add : Expr::Kind::Sub;
            e.kids = {lhs, parseTerm(depth)}; lhs = e;
        }
        return lhs;
    }
    Expr parseTerm(int depth) {
        Expr lhs = parseFactor(depth);
        while (isSym("*") || isSym("/")) {
            Token opTok = next(); countExprNode(opTok);
            Expr e; e.kind = opTok.text == "*" ? Expr::Kind::Mul : Expr::Kind::Div;
            e.kids = {lhs, parseFactor(depth)}; lhs = e;
        }
        return lhs;
    }
    Expr parseFactor(int depth) {
        Token t = peek();
        if (depth > kMaxExprDepth) {  // KC1: (((...))) / ---... recursion
            error(t, "expression nested too deeply");
            throw ParseAbort{};
        }
        countExprNode(t);
        if (isSym("-")) { next(); Expr e; e.kind = Expr::Kind::Neg;
                          e.kids = {parseFactor(depth + 1)}; return e; }
        if (isSym("(")) { next(); Expr e = parseExpr(depth + 1);
                          if (isSym(")")) next();
                          else error(peek(), "expected )", ")");
                          return e; }
        if (t.kind == Token::Kind::Var) { next(); Expr e;
            e.kind = Expr::Kind::Variable; e.variable = t.text; return e; }
        if (t.kind == Token::Kind::Number) { next(); Expr e;
            e.number = t.number; return e; }
        error(t, "expected value", "number or $variable");
        next(); return Expr{};
    }

    bool startsAssign() {
        return peek().kind == Token::Kind::Ident &&
               (isSym("=", 1) || isSym("+=", 1) || isSym("-=", 1));
    }
    AttrAssign parseAssign() {
        AttrAssign a; Token name = next(); a.pos = name.pos;
        a.attribute = lower(name.text);
        if (!cat.hasAttribute(a.attribute))
            error(name, "unknown attribute '" + name.text + "'", "attribute name",
                  closest(name.text, cat.attributes));
        std::string op = next().text;  // = += -=
        a.op = op == "+=" ? AttrAssign::Op::Add
             : op == "-=" ? AttrAssign::Op::Sub : AttrAssign::Op::Assign;
        Token v = peek();
        if (v.kind == Token::Kind::Color) {
            next(); a.valueKind = AttrAssign::Value::Color; a.text = v.text;
        } else if (v.kind == Token::Kind::Ident && lower(v.text) == "center") {
            next(); a.valueKind = AttrAssign::Value::Center;
        } else if (v.kind == Token::Kind::Ident) {
            next(); a.valueKind = AttrAssign::Value::Named; a.text = lower(v.text);
            auto it = cat.namedValues.find(a.attribute);
            if (it != cat.namedValues.end() &&
                std::find(it->second.begin(), it->second.end(), a.text) == it->second.end())
                error(v, "unknown " + a.attribute + " value '" + v.text + "'",
                      "one of the named values", closest(v.text, it->second));
        } else if (v.kind == Token::Kind::Number && isSym("..", 1)) {
            a.valueKind = AttrAssign::Value::Spread;
            a.v = next().number; next();  // ..
            if (peek().kind == Token::Kind::Number) a.v2 = next().number;
            else error(peek(), "expected spread end", "number");
        } else if (v.kind == Token::Kind::Var || isSym("(") || isSym("-") ||
                   (v.kind == Token::Kind::Number &&
                    (isSym("*", 1) || isSym("/", 1) || isSym("+", 1)))) {
            a.valueKind = AttrAssign::Value::Expr; a.expr = parseExprRoot();
        } else if (v.kind == Token::Kind::Number) {
            next();
            a.valueKind = v.percent ? AttrAssign::Value::Percent
                                    : AttrAssign::Value::Number;
            a.v = v.number;
            if (a.v > 100) warn(v, "value above 100 will be clamped");
            if (isIdent("s")) next();  // tolerate stray unit
        } else {
            error(v, "expected value for " + a.attribute,
                  "number, %, #rrggbb, named value or $variable");
        }
        return a;
    }
    void parseModifiers(Command& c) {
        while (isIdent("fade") || isIdent("delay")) {
            std::string which = lower(next().text);
            if (peek().kind != Token::Kind::Number) {
                error(peek(), "expected " + which + " time", "seconds");
                break;
            }
            double t = next().number;
            if (isIdent("s") || isIdent("sec") || isIdent("seconds")) next();
            if (t < 0) error(peek(), which + " time must be >= 0");
            (which == "fade" ? c.fade : c.delay) = t;
        }
    }
    std::vector<Command> parseBlock() {
        std::vector<Command> out;
        if (!isSym("{")) { error(peek(), "expected {", "{ ... }"); return out; }
        if (++blockDepth > kMaxBlockDepth) {  // KC3: if { if { if { ...
            error(peek(), "blocks nested too deeply");
            throw ParseAbort{};
        }
        next(); skipSeps();
        while (!isSym("}") && peek().kind != Token::Kind::End) {
            out.push_back(parseCommand());
            skipSeps();
        }
        if (isSym("}")) next(); else error(peek(), "expected }", "}");
        --blockDepth;
        return out;
    }

    Command parseCommand() {
        Command c; c.pos = peek().pos;
        std::size_t startTok = i;
        auto finish = [&]() {
            std::size_t end = i > startTok ? toks[i - 1].pos + toks[i - 1].length
                                           : c.pos;
            c.sourceText = src.substr(c.pos, end - c.pos);
            return c;
        };
        if (startsSelection()) {  // bare selection, optionally with assigns
            c.selection = parseSelection();
            if (startsAssign()) {
                c.verb = Verb::Set;
                while (startsAssign()) c.assigns.push_back(parseAssign());
                parseModifiers(c);
            } else c.verb = Verb::Select;
            return finish();
        }
        if (peek().kind != Token::Kind::Ident) {
            error(peek(), "expected command", "verb or selection",
                  closest(peek().text, verbs()));
            next(); c.verb = Verb::Unknown; return finish();
        }
        std::string w = lower(peek().text);
        auto objKind = kindOf(w);
        if (w == "sel" || w == "select" || w == "fixtures" || w == "fixture") {
            next(); c.verb = Verb::Select;
            if (!startsSelection()) error(peek(), "expected selection after " + w);
            else c.selection = parseSelection();
        } else if (w == "set") {
            next(); c.verb = Verb::Set;
            if (startsSelection()) c.selection = parseSelection();
            if (!startsAssign())
                error(peek(), "expected attribute assignment", "dimmer=75");
            while (startsAssign()) c.assigns.push_back(parseAssign());
            parseModifiers(c);
        } else if (w == "store") {
            next(); c.verb = Verb::Store;
            if (startsSelection() && kindOf(lower(peek().text)) == ObjectKind::None)
                c.selection = parseSelection();
            c.target = parseObjectRef();
            if (c.target.kind == ObjectKind::Macro && isSym("{"))
                c.body = parseBlock();
            parseModifiers(c);
        } else if (w == "update") {
            next(); c.verb = Verb::Update; c.target = parseObjectRef();
        } else if (w == "copy" || w == "move") {
            next(); c.verb = w == "copy" ? Verb::Copy : Verb::Move;
            c.source = parseObjectRef();
            if (isSym("->") || isIdent("at") || isIdent("to")) next();
            else error(peek(), "expected -> between source and destination", "->");
            c.target = parseObjectRef(false);
            if (c.target.kind == ObjectKind::None) c.target.kind = c.source.kind;
            if (c.target.kind != c.source.kind)
                error(peek(), "cannot " + w + " across object kinds");
        } else if (w == "delete" || w == "del" || w == "remove") {
            next(); c.verb = Verb::Delete; c.target = parseObjectRef();
        } else if (w == "label" || w == "name" || w == "rename") {
            next(); c.verb = Verb::Label; c.target = parseObjectRef();
            if (peek().kind == Token::Kind::String) c.name = next().text;
            else if (!c.target.name.empty() && c.target.id >= 0) {
                c.name = c.target.name; c.target.name.clear();
            } else error(peek(), "expected new label", "\"name\"");
        } else if (w == "go") {
            next(); c.verb = Verb::Go;
            if (kindOf(lower(peek().text)) != ObjectKind::None ||
                peek().kind == Token::Kind::Number)
                c.target = parseObjectRef(false);
            if (c.target.kind == ObjectKind::None) c.target.kind = ObjectKind::Cue;
            parseModifiers(c);
        } else if (w == "run") {
            next(); c.verb = Verb::RunMacro; c.target = parseObjectRef();
            if (c.target.kind != ObjectKind::Macro)
                error(peek(), "run expects a macro", "macro");
        } else if (objKind != ObjectKind::None) {  // preset 3 / group front ...
            c.verb = objKind == ObjectKind::Macro ? Verb::RunMacro : Verb::Recall;
            c.target = parseObjectRef();
            parseModifiers(c);
        } else if (w == "release") { next(); c.verb = Verb::Release; }
        else if (w == "clear") {
            next(); c.verb = Verb::Clear;
            if (isIdent("all")) { next(); c.clearAll = true; }
            else if (startsSelection()) c.selection = parseSelection();
        } else if (w == "blackout") {
            next(); c.verb = Verb::Blackout;
            if (isIdent("on") || isIdent("off")) c.name = lower(next().text);
        } else if (w == "full") { next(); c.verb = Verb::Full;
            if (startsSelection()) c.selection = parseSelection(); }
        else if (w == "off") { next(); c.verb = Verb::Off;
            if (startsSelection()) c.selection = parseSelection(); }
        else if (w == "var" || w == "let") {
            next(); c.verb = Verb::Var;
            if (peek().kind == Token::Kind::Var) c.variable = next().text;
            else if (peek().kind == Token::Kind::Ident) c.variable = next().text;
            else error(peek(), "expected variable name", "$name");
            if (isSym("=")) next(); else error(peek(), "expected =", "=");
            c.expr = parseExprRoot(); c.hasExpr = true;
        } else if (w == "wait") {
            next(); c.verb = Verb::Wait;
            if (peek().kind == Token::Kind::Number) {
                c.fade = next().number;
                if (isIdent("s") || isIdent("sec")) next();
            } else error(peek(), "expected wait time", "seconds");
        } else if (w == "undo") { next(); c.verb = Verb::Undo; }
        else if (w == "redo") { next(); c.verb = Verb::Redo; }
        else if (w == "help") { next(); c.verb = Verb::Help;
            if (peek().kind == Token::Kind::Ident) c.name = next().text; }
        else if (w == "if") {
            next(); c.verb = Verb::If;
            if (peek().kind == Token::Kind::Var) c.conditionVar = next().text;
            else error(peek(), "expected $variable in condition");
            if (isSym(">") || isSym("<") || isSym(">=") || isSym("<=") ||
                isSym("==") || isSym("!=")) c.conditionOp = next().text;
            else error(peek(), "expected comparison operator", "> < >= <= == !=");
            bool neg = false;
            if (isSym("-")) { next(); neg = true; }
            if (peek().kind == Token::Kind::Number)
                c.conditionValue = next().number * (neg ? -1 : 1);
            else error(peek(), "expected comparison value", "number");
            c.body = parseBlock();
            if (isIdent("else")) { next(); c.elseBody = parseBlock(); }
        } else {
            Token t = next();
            error(t, "unknown command '" + t.text + "'", "verb",
                  closest(t.text, verbs()));
            c.verb = Verb::Unknown;
            while (peek().kind != Token::Kind::Sep &&
                   peek().kind != Token::Kind::End && !isSym("}")) next();
        }
        return finish();
    }
};

void fillLineCol(std::vector<Diagnostic>& ds, const std::string& src) {
    for (auto& d : ds) {
        int line = 1; std::size_t lineStart = 0;
        for (std::size_t k = 0; k < std::min(d.pos, src.size()); ++k)
            if (src[k] == '\n') { ++line; lineStart = k + 1; }
        d.line = line; d.column = int(d.pos - lineStart) + 1;
    }
}
double clamp100(double v) {
    return std::isfinite(v) ? std::clamp(v, 0.0, 100.0) : 0.0;
}
}  // namespace

bool Catalog::hasAttribute(const std::string& a) const {
    return std::find(attributes.begin(), attributes.end(), lower(a)) != attributes.end();
}

ParseResult parse(const std::string& source, const Catalog& catalog) {
    ParseResult r;
    auto toks = lex(source, r.diagnostics);
    Parser p(std::move(toks), catalog, source);
    p.skipSeps();
    try {
        while (p.peek().kind != Token::Kind::End) {
            r.commands.push_back(p.parseCommand());
            if (p.peek().kind != Token::Kind::Sep &&
                p.peek().kind != Token::Kind::End)
                p.error(p.peek(), "unexpected token '" + p.peek().text + "'",
                        "; or end of line");
            p.skipSeps();
        }
    } catch (const ParseAbort&) {
        r.commands.clear();  // pathological input: diagnostic already added
    }
    r.diagnostics.insert(r.diagnostics.end(), p.diag.begin(), p.diag.end());
    fillLineCol(r.diagnostics, source);
    return r;
}

std::string verbName(Verb v) {
    switch (v) {
        case Verb::Select: return "select"; case Verb::Set: return "set";
        case Verb::Store: return "store"; case Verb::Update: return "update";
        case Verb::Copy: return "copy"; case Verb::Move: return "move";
        case Verb::Delete: return "delete"; case Verb::Label: return "label";
        case Verb::Recall: return "recall"; case Verb::Go: return "go";
        case Verb::Release: return "release"; case Verb::Clear: return "clear";
        case Verb::Blackout: return "blackout"; case Verb::Full: return "full";
        case Verb::Off: return "off"; case Verb::Var: return "var";
        case Verb::RunMacro: return "run macro"; case Verb::Wait: return "wait";
        case Verb::Undo: return "undo"; case Verb::Redo: return "redo";
        case Verb::If: return "if"; case Verb::Help: return "help";
        default: return "unknown";
    }
}
std::string objectKindName(ObjectKind k) {
    switch (k) {
        case ObjectKind::Preset: return "preset";
        case ObjectKind::Group: return "group";
        case ObjectKind::Cue: return "cue";
        case ObjectKind::Macro: return "macro";
        case ObjectKind::Fixture: return "fixture";
        case ObjectKind::Executor: return "executor";
        default: return "object";
    }
}
std::string describe(const Command& c) {
    std::ostringstream os; os << verbName(c.verb);
    if (c.target.kind != ObjectKind::None) {
        os << ' ' << objectKindName(c.target.kind);
        if (c.target.id >= 0) os << ' ' << c.target.id;
        if (!c.target.name.empty()) os << " \"" << c.target.name << '"';
    }
    for (auto& a : c.assigns) os << ' ' << a.attribute << '='
        << (a.valueKind == AttrAssign::Value::Color ||
            a.valueKind == AttrAssign::Value::Named ? a.text
                                                  : std::to_string(clampedInt(a.v, -1000000, 1000000)));
    if (c.fade >= 0) os << " fade " << c.fade << 's';
    return os.str();
}

// --------------------------------------------------------------------- model
void ShowModel::ensureFixture(int id) {
    if (!fixtures.count(id)) {
        FixtureState f; f.id = id;
        f.name = "Fixture " + std::to_string(id); f.type = "generic";
        fixtures[id] = f;
    }
}
Catalog ShowModel::catalog() const {
    Catalog c;
    for (auto& [id, g] : groups) if (!g.name.empty()) c.groups[lower(g.name)] = id;
    for (auto& [id, p] : presets) if (!p.name.empty()) c.presets[lower(p.name)] = id;
    for (auto& [id, m] : macros) if (!m.name.empty()) c.macros[lower(m.name)] = id;
    if (!fixtures.empty()) c.fixtureCount = fixtures.rbegin()->first;
    return c;
}

std::vector<int> Executor::resolveSelection(const Selection& sel,
                                            std::vector<Diagnostic>* diag) const {
    std::set<int> cur;
    auto allIds = [&]() {
        std::set<int> s;
        if (!model.fixtures.empty())
            for (auto& [id, f] : model.fixtures) s.insert(id);
        else for (int k = 1; k <= 512; ++k) s.insert(k);
        return s;
    };
    for (auto& t : sel.terms) {
        std::set<int> term;
        switch (t.kind) {
            case SelTerm::Kind::Single: case SelTerm::Kind::Range: {
                const long long step = std::max(t.step, 1);
                const long long count =
                    t.to >= t.from ? (static_cast<long long>(t.to) - t.from) / step + 1 : 0;
                if (t.from < 1 || count > kMaxRangeCount) {
                    if (diag) diag->push_back({Diagnostic::Severity::Error, 0, 1,
                        "selection range too large", "", "", 1, 1});
                    break;
                }
                for (long long k = t.from; k <= t.to; k += step)
                    term.insert(int(k));
                break;
            }
            case SelTerm::Kind::All: term = allIds(); break;
            case SelTerm::Kind::None: cur.clear(); continue;
            case SelTerm::Kind::Odd: case SelTerm::Kind::Even: {
                auto base = cur.empty() ? allIds() : cur;
                for (int id : base)
                    if ((id % 2 == 1) == (t.kind == SelTerm::Kind::Odd))
                        term.insert(id);
                cur = term; continue;
            }
            case SelTerm::Kind::Invert: {
                auto base = allIds();
                for (int id : base) if (!cur.count(id)) term.insert(id);
                cur = term; continue;
            }
            case SelTerm::Kind::Group: {
                const Group* g = nullptr;
                if (t.group.id >= 0) {
                    if (t.group.id <= std::numeric_limits<int>::max()) {
                        auto it = model.groups.find(int(t.group.id));
                        if (it != model.groups.end()) g = &it->second;
                    }
                } else for (auto& [id, gr] : model.groups)
                    if (lower(gr.name) == lower(t.group.name)) g = &gr;
                if (!g) {
                    if (diag) diag->push_back({Diagnostic::Severity::Error, 0, 1,
                        "group not found: " + (t.group.byName ? t.group.name
                            : std::to_string(clampedInt(t.group.id, 0,
                                std::numeric_limits<int>::max()))), "", "", 1, 1});
                } else for (int id : g->fixtures) term.insert(id);
                break;
            }
            case SelTerm::Kind::TypeFilter: case SelTerm::Kind::NameFilter: {
                auto base = cur.empty() ? allIds() : cur;
                for (int id : base) {
                    auto it = model.fixtures.find(id);
                    if (it == model.fixtures.end()) continue;
                    const std::string& hay = t.kind == SelTerm::Kind::TypeFilter
                        ? it->second.type : it->second.name;
                    if (lower(hay).find(lower(t.text)) != std::string::npos)
                        term.insert(id);
                }
                cur = term; continue;
            }
        }
        if (t.subtract) for (int id : term) cur.erase(id);
        else cur.insert(term.begin(), term.end());
    }
    return {cur.begin(), cur.end()};
}

double Executor::eval(const Expr& e, bool& ok) const {
    switch (e.kind) {
        case Expr::Kind::Number: return e.number;
        case Expr::Kind::Variable: {
            auto it = model.variables.find(e.variable);
            if (it == model.variables.end()) { ok = false; return 0; }
            return it->second;
        }
        case Expr::Kind::Neg:
            if (e.kids.empty()) { ok = false; return 0; }
            return -eval(e.kids[0], ok);
        case Expr::Kind::Add: case Expr::Kind::Sub: case Expr::Kind::Mul:
        case Expr::Kind::Div: {
            if (e.kids.size() < 2) { ok = false; return 0; }
            if (e.kind == Expr::Kind::Add)
                return eval(e.kids[0], ok) + eval(e.kids[1], ok);
            if (e.kind == Expr::Kind::Sub)
                return eval(e.kids[0], ok) - eval(e.kids[1], ok);
            if (e.kind == Expr::Kind::Mul)
                return eval(e.kids[0], ok) * eval(e.kids[1], ok);
            double d = eval(e.kids[1], ok);
            if (d == 0) { ok = false; return 0; }
            return eval(e.kids[0], ok) / d;
        }
    }
    return 0;
}

namespace {
bool fail(ExecResult& out, std::string msg) {
    out.diagnostics.push_back({Diagnostic::Severity::Error, 0, 1, msg, "", "", 1, 1});
    out.message = msg; return false;
}
template <typename Map>
auto findObj(Map& m, const ObjectRef& r) -> typename Map::iterator {
    if (r.id >= 0) {
        if constexpr (std::is_same_v<typename Map::key_type, int>) {
            if (!std::isfinite(r.id) ||
                r.id > std::numeric_limits<int>::max())
                return m.end();
        }
        return m.find(typename Map::key_type(r.id));
    }
    if (r.name.empty()) return m.end();
    for (auto it = m.begin(); it != m.end(); ++it)
        if (lower(it->second.name) == lower(r.name)) return it;
    return m.end();
}
template <typename Map>
int nextId(const Map& m) { int id = 1; while (m.count(id)) ++id; return id; }
}  // namespace

bool Executor::runOne(const Command& c, ExecResult& out) {
    auto selectionFor = [&](bool required) -> std::optional<std::vector<int>> {
        std::vector<int> sel = c.selection.empty()
            ? model.selection : resolveSelection(c.selection, &out.diagnostics);
        if (required && sel.empty()) {
            fail(out, "no fixtures selected");
            return std::nullopt;
        }
        return sel;
    };
    auto capture = [&](const std::vector<int>& sel) {
        std::map<int, std::map<std::string, double>> vals;
        for (int id : sel) {
            auto it = model.fixtures.find(id);
            if (it != model.fixtures.end() && !it->second.attrs.empty())
                vals[id] = it->second.attrs;
        }
        return vals;
    };
    switch (c.verb) {
        case Verb::Select: {
            model.selection = resolveSelection(c.selection, &out.diagnostics);
            out.message = std::to_string(model.selection.size()) + " fixture(s) selected";
            return out.diagnostics.empty();
        }
        case Verb::Set: case Verb::Full: case Verb::Off: {
            auto sel = selectionFor(true); if (!sel) return false;
            std::vector<AttrAssign> assigns = c.assigns;
            if (c.verb != Verb::Set) {
                AttrAssign a; a.attribute = "dimmer";
                a.v = c.verb == Verb::Full ? 100 : 0; assigns = {a};
            }
            for (std::size_t idx = 0; idx < sel->size(); ++idx) {
                int id = (*sel)[idx]; model.ensureFixture(id);
                auto& f = model.fixtures[id];
                for (auto& a : assigns) {
                    if (a.valueKind == AttrAssign::Value::Color) {
                        auto byte = [&](int p) {
                            return std::stoi(a.text.substr(p, 2), nullptr, 16) / 2.55;
                        };
                        f.attrs["red"] = byte(1); f.attrs["green"] = byte(3);
                        f.attrs["blue"] = byte(5); f.named["color"] = a.text;
                        continue;
                    }
                    if (a.valueKind == AttrAssign::Value::Named) {
                        f.named[a.attribute] = a.text; continue;
                    }
                    double v = a.v;
                    if (a.valueKind == AttrAssign::Value::Center) v = 50;
                    else if (a.valueKind == AttrAssign::Value::Spread)
                        v = sel->size() > 1
                            ? a.v + (a.v2 - a.v) * double(idx) / (sel->size() - 1)
                            : a.v;
                    else if (a.valueKind == AttrAssign::Value::Expr) {
                        bool ok = true; v = eval(a.expr, ok);
                        if (!ok) return fail(out, "undefined variable or /0 in expression");
                    }
                    double cur = f.attrs.count(a.attribute) ? f.attrs[a.attribute] : 0;
                    if (a.op == AttrAssign::Op::Add) v = cur + v;
                    if (a.op == AttrAssign::Op::Sub) v = cur - v;
                    f.attrs[a.attribute] = clamp100(v);
                }
            }
            if (!c.selection.empty()) model.selection = *sel;
            out.message = describe(c) + " on " + std::to_string(sel->size()) + " fixture(s)";
            return true;
        }
        case Verb::Store: {
            auto sel = selectionFor(c.target.kind != ObjectKind::Macro);
            if (!sel && c.target.kind != ObjectKind::Macro) return false;
            switch (c.target.kind) {
                case ObjectKind::Preset: {
                    int id = c.target.id >= 0 ? clampedInt(c.target.id, 0, std::numeric_limits<int>::max()) : nextId(model.presets);
                    Preset p; p.id = id; p.name = c.target.name;
                    p.values = capture(*sel); model.presets[id] = p;
                    out.message = "stored preset " + std::to_string(id); return true;
                }
                case ObjectKind::Group: {
                    int id = c.target.id >= 0 ? clampedInt(c.target.id, 0, std::numeric_limits<int>::max()) : nextId(model.groups);
                    Group g; g.id = id; g.name = c.target.name; g.fixtures = *sel;
                    model.groups[id] = g;
                    out.message = "stored group " + std::to_string(id); return true;
                }
                case ObjectKind::Cue: {
                    double id = c.target.id >= 0 ? c.target.id
                        : (model.cues.empty() ? 1 : model.cues.rbegin()->first + 1);
                    Cue q; q.id = id; q.name = c.target.name;
                    q.fade = c.fade >= 0 ? c.fade : 0; q.values = capture(*sel);
                    model.cues[id] = q;
                    out.message = "stored cue " + std::to_string(id); return true;
                }
                case ObjectKind::Macro: {
                    int id = c.target.id >= 0 ? clampedInt(c.target.id, 0, std::numeric_limits<int>::max()) : nextId(model.macros);
                    Macro m; m.id = id; m.name = c.target.name;
                    for (auto& b : c.body) m.lines.push_back(b.sourceText);
                    model.macros[id] = m;
                    out.message = "stored macro " + std::to_string(id); return true;
                }
                default: return fail(out, "store needs preset/group/cue/macro");
            }
        }
        case Verb::Update: {
            auto sel = selectionFor(true); if (!sel) return false;
            if (c.target.kind == ObjectKind::Preset) {
                auto it = findObj(model.presets, c.target);
                if (it == model.presets.end()) return fail(out, "preset not found");
                it->second.values = capture(*sel);
            } else if (c.target.kind == ObjectKind::Group) {
                auto it = findObj(model.groups, c.target);
                if (it == model.groups.end()) return fail(out, "group not found");
                it->second.fixtures = *sel;
            } else if (c.target.kind == ObjectKind::Cue) {
                auto it = findObj(model.cues, c.target);
                if (it == model.cues.end()) return fail(out, "cue not found");
                it->second.values = capture(*sel);
            } else return fail(out, "update needs preset/group/cue");
            out.message = "updated " + describe(c); return true;
        }
        case Verb::Copy: case Verb::Move: {
            bool move = c.verb == Verb::Move;
            auto doCopy = [&](auto& map, const char* what) -> bool {
                auto src = findObj(map, c.source);
                if (src == map.end()) return fail(out, std::string(what) + " not found");
                auto key = c.target.id >= 0
                    ? typename std::decay_t<decltype(map)>::key_type(
                          std::isfinite(c.target.id)
                              ? std::clamp(c.target.id, 0.0,
                                           double(std::numeric_limits<int>::max()))
                              : 0.0)
                    : typename std::decay_t<decltype(map)>::key_type(nextId(map));
                if (map.count(key)) return fail(out, std::string(what) + " destination exists");
                auto obj = src->second; obj.id = key;
                if (!c.target.name.empty()) obj.name = c.target.name;
                if (move) map.erase(src);
                map[key] = obj;
                out.message = std::string(move ? "moved " : "copied ") + what;
                return true;
            };
            switch (c.source.kind) {
                case ObjectKind::Preset: return doCopy(model.presets, "preset");
                case ObjectKind::Group:  return doCopy(model.groups, "group");
                case ObjectKind::Cue:    return doCopy(model.cues, "cue");
                case ObjectKind::Macro:  return doCopy(model.macros, "macro");
                default: return fail(out, "copy/move needs preset/group/cue/macro");
            }
        }
        case Verb::Delete: {
            auto doDel = [&](auto& map, const char* what) -> bool {
                auto it = findObj(map, c.target);
                if (it == map.end()) return fail(out, std::string(what) + " not found");
                map.erase(it); out.message = std::string("deleted ") + what;
                return true;
            };
            switch (c.target.kind) {
                case ObjectKind::Preset: return doDel(model.presets, "preset");
                case ObjectKind::Group:  return doDel(model.groups, "group");
                case ObjectKind::Cue:    return doDel(model.cues, "cue");
                case ObjectKind::Macro:  return doDel(model.macros, "macro");
                default: return fail(out, "delete needs preset/group/cue/macro");
            }
        }
        case Verb::Label: {
            auto doLabel = [&](auto& map, const char* what) -> bool {
                auto it = findObj(map, c.target);
                if (it == map.end()) return fail(out, std::string(what) + " not found");
                it->second.name = c.name;
                out.message = std::string("labelled ") + what + " \"" + c.name + "\"";
                return true;
            };
            switch (c.target.kind) {
                case ObjectKind::Preset: return doLabel(model.presets, "preset");
                case ObjectKind::Group:  return doLabel(model.groups, "group");
                case ObjectKind::Cue:    return doLabel(model.cues, "cue");
                case ObjectKind::Macro:  return doLabel(model.macros, "macro");
                default: return fail(out, "label needs preset/group/cue/macro");
            }
        }
        case Verb::Recall: case Verb::Go: {
            if (c.target.kind == ObjectKind::Group) {
                auto it = findObj(model.groups, c.target);
                if (it == model.groups.end()) return fail(out, "group not found");
                model.selection = it->second.fixtures;
                out.message = "selected group " + it->second.name; return true;
            }
            std::map<int, std::map<std::string, double>> vals;
            if (c.target.kind == ObjectKind::Preset) {
                auto it = findObj(model.presets, c.target);
                if (it == model.presets.end()) return fail(out, "preset not found");
                vals = it->second.values;
            } else if (c.target.kind == ObjectKind::Cue) {
                auto it = c.target.id >= 0 ? model.cues.find(c.target.id)
                    : findObj(model.cues, c.target);
                if (it == model.cues.end()) {
                    if (c.verb == Verb::Go && c.target.id < 0 && !model.cues.empty()) {
                        // bare `go`: next cue after active
                        auto nxt = model.cues.upper_bound(model.activeCue);
                        if (nxt == model.cues.end()) return fail(out, "no next cue");
                        it = nxt;
                    } else return fail(out, "cue not found");
                }
                vals = it->second.values; model.activeCue = it->first;
            } else return fail(out, "recall needs preset/group/cue");
            std::set<int> restrict(model.selection.begin(), model.selection.end());
            for (auto& [id, attrs] : vals) {
                if (c.target.kind == ObjectKind::Preset && !restrict.empty() &&
                    !restrict.count(id)) continue;
                model.ensureFixture(id);
                for (auto& [a, v] : attrs) model.fixtures[id].attrs[a] = v;
            }
            out.message = describe(c); return true;
        }
        case Verb::RunMacro: {
            auto it = findObj(model.macros, c.target);
            if (it == model.macros.end()) return fail(out, "macro not found");
            if (macroDepth_ >= 8) return fail(out, "macro recursion too deep");
            std::string joined;
            for (auto& l : it->second.lines) joined += l + ";\n";
            auto parsed = parse(joined, model.catalog());
            if (!parsed.ok()) { out.diagnostics = parsed.diagnostics;
                                 return fail(out, "macro has errors"); }
            ++macroDepth_;
            auto sub = runCommands(parsed.commands, false);
            --macroDepth_;
            out.waitedSeconds += sub.waitedSeconds;
            if (!sub.ok) { out.diagnostics = sub.diagnostics; out.message = sub.message; }
            else out.message = "ran macro " + it->second.name;
            return sub.ok;
        }
        case Verb::Clear: {
            if (c.clearAll) {
                for (auto& [id, f] : model.fixtures) { f.attrs.clear(); f.named.clear(); }
                model.selection.clear();
            } else {
                auto sel = selectionFor(true); if (!sel) return false;
                for (int id : *sel) if (model.fixtures.count(id)) {
                    model.fixtures[id].attrs.clear();
                    model.fixtures[id].named.clear();
                }
            }
            out.message = "cleared"; return true;
        }
        case Verb::Release:
            for (auto& [id, f] : model.fixtures) f.attrs.clear();
            model.activeCue = -1; out.message = "released"; return true;
        case Verb::Blackout:
            model.blackout = c.name == "on" ? true
                           : c.name == "off" ? false : !model.blackout;
            out.message = model.blackout ? "blackout on" : "blackout off";
            return true;
        case Verb::Var: {
            bool ok = true; double v = eval(c.expr, ok);
            if (!ok) return fail(out, "undefined variable or /0 in expression");
            model.variables[c.variable] = v;
            out.message = "$" + c.variable + " = " + std::to_string(v);
            return true;
        }
        case Verb::Wait:
            out.waitedSeconds += std::max(c.fade, 0.0);
            out.message = "wait"; return true;
        case Verb::If: {
            auto it = model.variables.find(c.conditionVar);
            if (it == model.variables.end())
                return fail(out, "undefined variable $" + c.conditionVar);
            double v = it->second, t = c.conditionValue;
            bool cond = c.conditionOp == ">" ? v > t : c.conditionOp == "<" ? v < t
                : c.conditionOp == ">=" ? v >= t : c.conditionOp == "<=" ? v <= t
                : c.conditionOp == "==" ? v == t : v != t;
            auto sub = runCommands(cond ? c.body : c.elseBody, false);
            out.waitedSeconds += sub.waitedSeconds;
            out.diagnostics = sub.diagnostics; out.message = sub.message;
            return sub.ok;
        }
        case Verb::Help:
            out.message = "verbs: sel set store update copy move delete label "
                          "preset group cue macro go release clear blackout "
                          "full off var run wait if undo redo";
            return true;
        default: return fail(out, "cannot execute " + verbName(c.verb));
    }
}

ExecResult Executor::runCommands(const std::vector<Command>& cmds, bool topLevel) {
    ExecResult out; out.ok = true;
    for (auto& c : cmds) {
        if (topLevel && c.verb == Verb::Undo) {
            if (!undo()) { out.ok = false; out.message = "nothing to undo"; }
            else out.message = "undone";
            continue;
        }
        if (topLevel && c.verb == Verb::Redo) {
            if (!redo()) { out.ok = false; out.message = "nothing to redo"; }
            else out.message = "redone";
            continue;
        }
        ExecResult one; one.ok = true;
        if (!runOne(c, one)) {
            out.ok = false; out.message = one.message;
            out.diagnostics.insert(out.diagnostics.end(),
                                   one.diagnostics.begin(), one.diagnostics.end());
            break;  // transaction: caller rolls back on failure
        }
        out.message = one.message;
        out.waitedSeconds += one.waitedSeconds;
        out.diagnostics.insert(out.diagnostics.end(),
                               one.diagnostics.begin(), one.diagnostics.end());
    }
    out.selection = model.selection;
    return out;
}

ExecResult Executor::execute(const ParseResult& parsed) {
    ExecResult out;
    out.diagnostics = parsed.diagnostics;
    if (!parsed.ok()) {
        out.ok = false; out.message = "parse errors";
        out.selection = model.selection; return out;
    }
    bool onlyHistory = std::all_of(parsed.commands.begin(), parsed.commands.end(),
        [](const Command& c) {
            return c.verb == Verb::Undo || c.verb == Verb::Redo ||
                   c.verb == Verb::Help;
        });
    ShowModel before = model;
    auto result = runCommands(parsed.commands, true);
    if (!result.ok) {           // atomic: failed transaction changes nothing
        model = before;
        result.selection = model.selection;
        return result;
    }
    if (!onlyHistory && !parsed.commands.empty()) {
        undo_.push_back({before, describe(parsed.commands.front())});
        if (undo_.size() > 200) undo_.erase(undo_.begin());
        redo_.clear();
    }
    result.diagnostics.insert(result.diagnostics.begin(),
                              parsed.diagnostics.begin(), parsed.diagnostics.end());
    return result;
}
ExecResult Executor::execute(const std::string& source) {
    auto parsed = parse(source, model.catalog());
    auto r = execute(parsed);
    if (r.ok && !source.empty()) history_.push_back(source);
    return r;
}
bool Executor::undo() {
    if (undo_.empty()) return false;
    redo_.push_back({model, undo_.back().label});
    model = undo_.back().model; undo_.pop_back();
    return true;
}
bool Executor::redo() {
    if (redo_.empty()) return false;
    undo_.push_back({model, redo_.back().label});
    model = redo_.back().model; redo_.pop_back();
    return true;
}
std::string Executor::preview(const std::string& source) const {
    Executor copy = *this;
    auto r = copy.execute(source);
    if (!r.ok) return "invalid: " + r.message;
    std::ostringstream os;
    os << r.message << " | selection " << copy.model.selection.size()
       << " | presets " << copy.model.presets.size()
       << " groups " << copy.model.groups.size()
       << " cues " << copy.model.cues.size()
       << " macros " << copy.model.macros.size()
       << (copy.model.blackout ? " | BLACKOUT" : "");
    return os.str();
}

}  // namespace lumen::cmd2
