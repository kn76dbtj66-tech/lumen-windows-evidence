// cmd3 macros: parameterized macro library, expansion, safety audit,
// versioning, search, call graph, text interchange, cmd2 model bridge.
#include "internal.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <set>
#include <sstream>

namespace lumen::cmd3 {
using namespace detail;
namespace {

Issue err(const std::string& code, std::string en, std::string it, int line = -1) {
    return {Issue::Severity::Error, code, {std::move(en), std::move(it)}, line};
}
Issue warn(const std::string& code, std::string en, std::string it, int line = -1) {
    return {Issue::Severity::Warning, code, {std::move(en), std::move(it)}, line};
}

bool isColorHex(const std::string& s) {
    if (s.size() != 7 && s.size() != 4) return false;
    if (s[0] != '#') return false;
    for (std::size_t i = 1; i < s.size(); ++i)
        if (!std::isxdigit((unsigned char)s[i])) return false;
    return true;
}
std::string namedColor(const std::string& raw) {
    static const std::map<std::string, std::string> colors = {
        {"red","#ff0000"},{"rosso","#ff0000"},{"green","#00ff00"},
        {"verde","#00ff00"},{"blue","#0000ff"},{"blu","#0000ff"},
        {"white","#ffffff"},{"bianco","#ffffff"},{"black","#000000"},
        {"nero","#000000"},{"amber","#ff8800"},{"ambra","#ff8800"},
        {"magenta","#ff00ff"},{"cyan","#00ffff"},{"ciano","#00ffff"},
        {"yellow","#ffff00"},{"giallo","#ffff00"},{"orange","#ff6600"},
        {"arancione","#ff6600"},{"purple","#8800ff"},{"viola","#8800ff"},
        {"pink","#ff88cc"},{"rosa","#ff88cc"}};
    auto it = colors.find(fold(trim(raw)));
    return it == colors.end() ? "" : it->second;
}

struct Bound { std::string text; bool quoteIfBare = false; };

// Validate + coerce one argument value for a parameter. Returns issue text
// (empty = ok) and fills `out` with the substitution text.
std::string coerce(const MacroParam& p, const std::string& rawIn, Bound& out,
                   Lang lang) {
    std::string raw = trim(rawIn);
    std::string unq;
    if (unquote(raw, unq)) raw = unq;
    auto bad = [&](const std::string& en, const std::string& it) {
        return lang == Lang::It ? it : en;
    };
    switch (p.type) {
    case ParamType::Number:
    case ParamType::Percent: {
        std::string v = raw;
        if (!v.empty() && v.back() == '%') v.pop_back();
        std::replace(v.begin(), v.end(), ',', '.');  // decimal comma accepted
        double n;
        if (!parseNumber(v, n))
            return bad("parameter $" + p.name + " expects a number, got '" + raw + "'",
                       "il parametro $" + p.name + " richiede un numero, ricevuto '" + raw + "'");
        double lo = p.hasRange ? p.minValue : (p.type == ParamType::Percent ? 0 : -1e18);
        double hi = p.hasRange ? p.maxValue : (p.type == ParamType::Percent ? 100 : 1e18);
        if (n < lo || n > hi)
            return bad("parameter $" + p.name + " = " + formatNumber(n) +
                           " is outside " + formatNumber(lo) + ".." + formatNumber(hi),
                       "il parametro $" + p.name + " = " + formatNumber(n) +
                           " è fuori da " + formatNumber(lo) + ".." + formatNumber(hi));
        out = {formatNumber(n), false};
        return "";
    }
    case ParamType::Bool: {
        std::string f = fold(raw);
        if (f == "1" || f == "true" || f == "on" || f == "yes" || f == "si")
            out = {"1", false};
        else if (f == "0" || f == "false" || f == "off" || f == "no")
            out = {"0", false};
        else
            return bad("parameter $" + p.name + " expects on/off, got '" + raw + "'",
                       "il parametro $" + p.name + " richiede on/off, ricevuto '" + raw + "'");
        return "";
    }
    case ParamType::Color: {
        if (isColorHex(raw)) {
            std::string h = lowerAscii(raw);
            if (h.size() == 4)  // #rgb -> #rrggbb
                h = std::string("#") + h[1] + h[1] + h[2] + h[2] + h[3] + h[3];
            out = {h, false};
            return "";
        }
        std::string named = namedColor(raw);
        if (!named.empty()) { out = {named, false}; return ""; }
        return bad("parameter $" + p.name + " expects a color (#rrggbb or name), got '" + raw + "'",
                   "il parametro $" + p.name + " richiede un colore (#rrggbb o nome), ricevuto '" + raw + "'");
    }
    case ParamType::Selection: {
        if (raw.empty() || raw.find_first_of(";{}") != std::string::npos)
            return bad("parameter $" + p.name + " expects a selection like 1..8",
                       "il parametro $" + p.name + " richiede una selezione tipo 1..8");
        auto parsed = cmd2::parse("sel " + raw);
        if (!parsed.ok())
            return bad("parameter $" + p.name + " is not a valid selection: '" + raw + "'",
                       "il parametro $" + p.name + " non è una selezione valida: '" + raw + "'");
        out = {raw, false};
        return "";
    }
    case ParamType::Text: {
        if (raw.find_first_of("\n\r") != std::string::npos)
            return bad("parameter $" + p.name + " must be single-line text",
                       "il parametro $" + p.name + " deve essere testo su una riga");
        bool needsQuote = raw.empty() ||
            raw.find_first_of(" \t;{}#\"") != std::string::npos;
        out = {raw, needsQuote};
        return "";
    }
    }
    return "invalid parameter";
}

std::string sampleValue(const MacroParam& p) {
    if (p.hasDefault()) return p.defaultValue;
    switch (p.type) {
    case ParamType::Number: return p.hasRange ? formatNumber(p.minValue) : "50";
    case ParamType::Percent: return "50";
    case ParamType::Text: return "Sample";
    case ParamType::Selection: return "1";
    case ParamType::Color: return "#ffffff";
    case ParamType::Bool: return "1";
    }
    return "1";
}

// Substitute $name placeholders. Inside quotes the value is escaped; a bare
// text value that needs it is quoted. Unknown $names are left untouched
// (they may be show variables resolved by the executor).
std::string substitute(const std::string& text,
                       const std::map<std::string, Bound>& bound) {
    std::string out;
    bool inQuotes = false;
    for (std::size_t i = 0; i < text.size();) {
        char c = text[i];
        if (c == '\\' && inQuotes && i + 1 < text.size()) {
            out += c; out += text[i + 1]; i += 2; continue;
        }
        if (c == '"') { inQuotes = !inQuotes; out += c; ++i; continue; }
        if (c == '$' && i + 1 < text.size() && isIdentStart(text[i + 1])) {
            std::size_t j = i + 1;
            while (j < text.size() &&
                   (std::isalnum((unsigned char)text[j]) || text[j] == '_')) ++j;
            std::string name = text.substr(i + 1, j - i - 1);
            auto it = bound.find(name);
            if (it != bound.end()) {
                // cmd2 strings have no escape sequences: a double quote in
                // a text value becomes a single quote, which is safe both
                // inside "..." and when we add the quotes ourselves.
                std::string safe = it->second.text;
                std::replace(safe.begin(), safe.end(), '"', '\'');
                if (inQuotes) out += safe;
                else if (it->second.quoteIfBare) out += "\"" + safe + "\"";
                else out += safe;
                i = j; continue;
            }
        }
        out += c; ++i;
    }
    return out;
}

struct CallSite {
    bool isCall = false;
    std::string ref;                             // id digits or name
    std::map<std::string, std::string> args;
    std::string error;                           // malformed argument list
};
CallSite parseCall(const std::string& segment) {
    CallSite cs;
    auto words = splitWords(trim(segment));
    if (words.empty()) return cs;
    std::size_t at = 0;
    std::string w0 = fold(words[0]);
    if (w0 == "run") {
        if (words.size() < 3 || fold(words[1]) != "macro") return cs;
        at = 2;
    } else if (w0 == "macro") {
        if (words.size() < 2) return cs;
        at = 1;
    } else return cs;
    cs.isCall = true;
    std::string ref = words[at++];
    std::string unq;
    cs.ref = unquote(ref, unq) ? unq : ref;
    for (; at < words.size(); ++at) {
        auto eq = words[at].find('=');
        if (eq == std::string::npos || eq == 0) {
            cs.error = words[at];
            return cs;
        }
        std::string value = words[at].substr(eq + 1);
        if (unquote(value, unq)) value = unq;
        cs.args[words[at].substr(0, eq)] = value;
    }
    return cs;
}

double waitSeconds(const std::string& segment) {
    auto words = splitWords(trim(segment));
    if (words.size() >= 2 && fold(words[0]) == "wait") {
        double n;
        if (parseNumber(words[1], n)) return std::max(0.0, n);
    }
    return 0;
}
bool isWait(const std::string& segment) {
    auto words = splitWords(trim(segment));
    return !words.empty() && fold(words[0]) == "wait";
}


// A macro bool/number parameter substituted into `if $on > 0 {..} else {..}`
// makes the condition static: cmd2 only accepts $variables there, so the
// expansion resolves the branch itself and emits only the taken side.
// Returns false when the segment is not a static if.
bool resolveStaticIf(const std::string& segment, std::string& taken) {
    std::string t = trim(segment);
    if (t.rfind("if ", 0) != 0 && t.rfind("if\t", 0) != 0) return false;
    auto brace = t.find('{');
    if (brace == std::string::npos) return false;
    auto words = splitWords(t.substr(0, brace));
    if (words.size() != 4) return false;
    double lhs, rhs;
    if (!parseNumber(words[1], lhs) || !parseNumber(words[3], rhs)) return false;
    const std::string& op = words[2];
    bool cond;
    if (op == ">") cond = lhs > rhs;
    else if (op == "<") cond = lhs < rhs;
    else if (op == ">=") cond = lhs >= rhs;
    else if (op == "<=") cond = lhs <= rhs;
    else if (op == "==") cond = lhs == rhs;
    else if (op == "!=") cond = lhs != rhs;
    else return false;
    auto block = [&](std::size_t open, std::size_t& close) {
        int depth = 0;
        for (std::size_t i = open; i < t.size(); ++i) {
            if (t[i] == '{') ++depth;
            else if (t[i] == '}' && --depth == 0) { close = i; return true; }
        }
        return false;
    };
    std::size_t close;
    if (!block(brace, close)) return false;
    std::string thenPart = t.substr(brace + 1, close - brace - 1);
    std::string elsePart;
    std::string rest = trim(t.substr(close + 1));
    if (rest.rfind("else", 0) == 0) {
        auto elseBrace = rest.find('{');
        if (elseBrace != std::string::npos) {
            // Re-run block matching on the remainder string.
            int depth = 0; std::size_t elseClose = std::string::npos;
            for (std::size_t i = elseBrace; i < rest.size(); ++i) {
                if (rest[i] == '{') ++depth;
                else if (rest[i] == '}' && --depth == 0) { elseClose = i; break; }
            }
            if (elseClose != std::string::npos)
                elsePart = rest.substr(elseBrace + 1, elseClose - elseBrace - 1);
        }
    }
    taken = trim(cond ? thenPart : elsePart);
    return true;
}
}  // namespace

std::string paramTypeName(ParamType t, Lang lang) {
    switch (t) {
    case ParamType::Number: return lang == Lang::It ? "numero" : "number";
    case ParamType::Percent: return lang == Lang::It ? "percentuale" : "percent";
    case ParamType::Text: return lang == Lang::It ? "testo" : "text";
    case ParamType::Selection: return lang == Lang::It ? "selezione" : "selection";
    case ParamType::Color: return lang == Lang::It ? "colore" : "color";
    case ParamType::Bool: return lang == Lang::It ? "on/off" : "bool";
    }
    return "number";
}
std::optional<ParamType> paramTypeFromName(const std::string& name) {
    std::string f = fold(trim(name));
    if (f == "number" || f == "numero" || f == "num") return ParamType::Number;
    if (f == "percent" || f == "percentuale" || f == "pct") return ParamType::Percent;
    if (f == "text" || f == "testo" || f == "string") return ParamType::Text;
    if (f == "selection" || f == "selezione" || f == "sel") return ParamType::Selection;
    if (f == "color" || f == "colore") return ParamType::Color;
    if (f == "bool" || f == "boolean" || f == "onoff") return ParamType::Bool;
    return std::nullopt;
}

const MacroParam* MacroDef::param(const std::string& name) const {
    for (auto& p : params) if (p.name == name) return &p;
    return nullptr;
}
std::string MacroDef::signature() const {
    std::string out = name + "(";
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (i) out += ", ";
        out += params[i].name;
        if (params[i].hasDefault()) out += "=" + params[i].defaultValue;
        else if (!params[i].required) out += "?";
    }
    return out + ")";
}

bool hasErrors(const std::vector<Issue>& issues) {
    for (auto& i : issues) if (i.isError()) return true;
    return false;
}

std::vector<std::string> macroCallsIn(const std::vector<std::string>& lines) {
    std::vector<std::string> out;
    for (auto& line : lines)
        for (auto& seg : splitCommands(line)) {
            auto cs = parseCall(seg);
            if (cs.isCall) out.push_back(cs.ref);
        }
    return out;
}

std::vector<std::string> placeholdersIn(const std::vector<std::string>& lines) {
    std::set<std::string> locals, found;
    for (auto& line : lines) {
        auto words = splitWords(line);
        for (std::size_t i = 0; i + 1 < words.size(); ++i)
            if ((fold(words[i]) == "var" || fold(words[i]) == "let") &&
                !words[i + 1].empty() && words[i + 1][0] == '$')
                locals.insert(words[i + 1].substr(1));
        bool inQ = false;
        for (std::size_t i = 0; i < line.size(); ++i) {
            if (line[i] == '"') inQ = !inQ;
            if (line[i] == '$' && i + 1 < line.size() && isIdentStart(line[i + 1])) {
                std::size_t j = i + 1;
                while (j < line.size() &&
                       (std::isalnum((unsigned char)line[j]) || line[j] == '_')) ++j;
                found.insert(line.substr(i + 1, j - i - 1));
                i = j - 1;
            }
        }
        (void)inQ;
    }
    std::vector<std::string> out;
    for (auto& f : found) if (!locals.count(f)) out.push_back(f);
    return out;
}

MacroSafety auditMacro(const MacroDef& def) {
    MacroSafety s;
    for (auto& line : def.lines) {
        for (auto& seg : splitCommands(line)) {
            std::string f = fold(seg);
            auto words = splitWords(f);
            if (words.empty()) continue;
            if (words[0] == "delete" || words[0] == "del" ||
                (words[0] == "clear" && words.size() > 1 && words[1] == "all"))
                s.destructive = true;
            if (words[0] == "blackout" &&
                !(words.size() > 1 && words[1] == "off")) s.blackout = true;
            if (words[0] == "full") s.full = true;
            if (f.find("dimmer=100") != std::string::npos ||
                f.find("dimmer = 100") != std::string::npos) s.full = true;
            if (words[0] == "store" || words[0] == "update") s.storesObjects = true;
            s.totalWaitSeconds += waitSeconds(seg);
            if (parseCall(seg).isCall) ++s.nestedCalls;
        }
    }
    return s;
}
Localized MacroSafety::summary() const {
    std::vector<std::string> en, it;
    if (destructive) { en.push_back("deletes/clears objects"); it.push_back("elimina/azzera oggetti"); }
    if (blackout) { en.push_back("blackout"); it.push_back("blackout"); }
    if (full) { en.push_back("goes to full"); it.push_back("va a pieno"); }
    if (storesObjects) { en.push_back("stores objects"); it.push_back("salva oggetti"); }
    if (nestedCalls) {
        en.push_back(std::to_string(nestedCalls) + " nested macro call(s)");
        it.push_back(std::to_string(nestedCalls) + " chiamata/e macro annidata/e");
    }
    if (totalWaitSeconds > 0) {
        en.push_back("waits " + formatNumber(totalWaitSeconds) + "s total");
        it.push_back("attende " + formatNumber(totalWaitSeconds) + "s in totale");
    }
    if (en.empty()) return {"no side effects beyond programmer values",
                            "nessun effetto oltre i valori del programmer"};
    return {join(en, ", "), join(it, ", ")};
}

std::vector<Issue> validateMacro(const MacroDef& def, const Catalog& catalog) {
    std::vector<Issue> issues;
    if (def.id <= 0)
        issues.push_back(err("macro-id", "macro id must be positive",
                             "l'id della macro deve essere positivo"));
    if (trim(def.name).empty())
        issues.push_back(err("macro-name", "macro name is empty",
                             "il nome della macro è vuoto"));
    else if (!isValidIdent(def.name))
        issues.push_back(warn("macro-name-spaces",
            "macro name '" + def.name + "' needs quotes when called",
            "il nome macro '" + def.name + "' richiede le virgolette quando viene chiamata"));
    if (def.lines.empty())
        issues.push_back(err("macro-empty", "macro body is empty",
                             "il corpo della macro è vuoto"));

    std::set<std::string> seenParams;
    for (auto& p : def.params) {
        if (!isValidIdent(p.name) || p.name.find('-') != std::string::npos)
            issues.push_back(err("param-name",
                "invalid parameter name '" + p.name + "'",
                "nome parametro non valido '" + p.name + "'"));
        if (!seenParams.insert(p.name).second)
            issues.push_back(err("param-duplicate",
                "duplicate parameter $" + p.name,
                "parametro duplicato $" + p.name));
        if (p.hasRange && p.minValue > p.maxValue)
            issues.push_back(err("param-range",
                "parameter $" + p.name + " has an inverted range",
                "il parametro $" + p.name + " ha un intervallo invertito"));
        if (p.required && p.hasDefault())
            issues.push_back(warn("param-required-default",
                "parameter $" + p.name + " is required but has a default",
                "il parametro $" + p.name + " è obbligatorio ma ha un default"));
        if (p.hasDefault()) {
            Bound b;
            std::string msg = coerce(p, p.defaultValue, b, Lang::En);
            if (!msg.empty())
                issues.push_back(err("param-default", msg,
                                     coerce(p, p.defaultValue, b, Lang::It)));
        }
    }

    auto placeholders = placeholdersIn(def.lines);
    for (auto& ph : placeholders)
        if (!def.param(ph))
            issues.push_back(warn("placeholder-unknown",
                "$" + ph + " is not a parameter (treated as a show variable)",
                "$" + ph + " non è un parametro (trattata come variabile dello show)"));
    for (auto& p : def.params)
        if (std::find(placeholders.begin(), placeholders.end(), p.name) ==
            placeholders.end())
            issues.push_back(warn("param-unused",
                "parameter $" + p.name + " is never used in the body",
                "il parametro $" + p.name + " non è mai usato nel corpo"));

    for (auto& call : macroCallsIn(def.lines)) {
        double n;
        if (fold(call) == fold(def.name) ||
            (parseNumber(call, n) && int(n) == def.id))
            issues.push_back(err("macro-self-call",
                "macro '" + def.name + "' calls itself",
                "la macro '" + def.name + "' chiama se stessa"));
    }

    // Body must parse once parameters are bound to defaults/samples and
    // nested calls (which cmd2 cannot parse with arguments) are stubbed.
    std::map<std::string, Bound> bound;
    for (auto& p : def.params) {
        Bound b;
        if (coerce(p, sampleValue(p), b, Lang::En).empty()) bound[p.name] = b;
    }
    // Unknown placeholders (show variables, or params lost through the cmd2
    // model bridge) get a context-shaped sample so the body can be checked.
    {
        std::string joined;
        for (auto& l : def.lines) joined += l + "\n";
        for (auto& ph : placeholders) {
            if (bound.count(ph)) continue;
            std::string sample = "50";
            if (joined.find("color=$" + ph) != std::string::npos ||
                joined.find("color = $" + ph) != std::string::npos)
                sample = "#ffffff";
            else if (joined.find("sel $" + ph) != std::string::npos)
                sample = "1..2";
            else if (joined.find("\"$" + ph + "\"") != std::string::npos)
                sample = "Sample";
            bound[ph] = {sample, false};
        }
    }
    for (std::size_t li = 0; li < def.lines.size(); ++li) {
        std::vector<std::string> queue = splitCommands(def.lines[li]);
        for (std::size_t qi = 0; qi < queue.size(); ++qi) {
            std::string seg = queue[qi];
            std::string sub = substitute(seg, bound);
            std::string taken;
            if (resolveStaticIf(sub, taken)) {
                for (auto& inner : splitCommands(taken)) queue.push_back(inner);
                continue;
            }
            if (parseCall(sub).isCall) continue;  // checked at expansion
            auto parsed = cmd2::parse(sub, catalog);
            for (auto& d : parsed.diagnostics)
                if (d.severity == Diagnostic::Severity::Error)
                    issues.push_back(err("macro-body-parse",
                        "line " + std::to_string(li + 1) + ": " + d.message,
                        "riga " + std::to_string(li + 1) + ": " +
                            localizeDiagnostic(d, Lang::It),
                        int(li)));
        }
    }

    auto safety = auditMacro(def);
    if (safety.destructive)
        issues.push_back(warn("macro-destructive",
            "macro deletes or clears objects", "la macro elimina o azzera oggetti"));
    if (safety.blackout)
        issues.push_back(warn("macro-blackout",
            "macro triggers blackout", "la macro attiva il blackout"));
    return issues;
}

// ------------------------------------------------------------- library CRUD
const MacroDef* MacroLibrary::find(int id) const {
    for (auto& m : macros_) if (m.id == id) return &m;
    return nullptr;
}
MacroDef* MacroLibrary::findMut(int id) {
    for (auto& m : macros_) if (m.id == id) return &m;
    return nullptr;
}
const MacroDef* MacroLibrary::findByName(const std::string& name) const {
    std::string f = fold(trim(name));
    for (auto& m : macros_) if (fold(m.name) == f) return &m;
    return nullptr;
}
int MacroLibrary::nextFreeId() const {
    int id = 1;
    while (find(id)) ++id;
    return id;
}

std::vector<Issue> MacroLibrary::add(MacroDef def, bool replace,
                                     const Catalog& catalog) {
    auto issues = validateMacro(def, catalog);
    const MacroDef* sameId = find(def.id);
    const MacroDef* sameName = findByName(def.name);
    if (sameId && !replace)
        issues.push_back(err("macro-id-taken",
            "macro id " + std::to_string(def.id) + " already exists ('" +
                sameId->name + "')",
            "l'id macro " + std::to_string(def.id) + " esiste già ('" +
                sameId->name + "')"));
    if (sameName && sameName->id != def.id)
        issues.push_back(err("macro-name-taken",
            "macro name '" + def.name + "' already exists (id " +
                std::to_string(sameName->id) + ")",
            "il nome macro '" + def.name + "' esiste già (id " +
                std::to_string(sameName->id) + ")"));
    if (hasErrors(issues)) return issues;
    if (sameId) {
        MacroDef old = *sameId;
        def.runCount = old.runCount;
        def.lastRunTick = old.lastRunTick;
        def.history = old.history;
        if (def.lines != old.lines) {
            def.history.push_back({old.version, old.lines, "replaced"});
            def.version = old.version + 1;
        } else def.version = old.version;
        *findMut(def.id) = std::move(def);
    } else {
        if (def.version < 1) def.version = 1;
        macros_.push_back(std::move(def));
        std::sort(macros_.begin(), macros_.end(),
                  [](const MacroDef& a, const MacroDef& b) { return a.id < b.id; });
    }
    return issues;
}

bool MacroLibrary::remove(int id) {
    auto it = std::remove_if(macros_.begin(), macros_.end(),
                             [&](const MacroDef& m) { return m.id == id; });
    bool removed = it != macros_.end();
    macros_.erase(it, macros_.end());
    return removed;
}
bool MacroLibrary::removeByName(const std::string& name) {
    const MacroDef* m = findByName(name);
    return m && remove(m->id);
}

std::vector<Issue> MacroLibrary::rename(int id, const std::string& newName) {
    MacroDef* m = findMut(id);
    if (!m) return {err("macro-missing", "no macro with id " + std::to_string(id),
                        "nessuna macro con id " + std::to_string(id))};
    if (trim(newName).empty())
        return {err("macro-name", "macro name is empty", "il nome della macro è vuoto")};
    const MacroDef* clash = findByName(newName);
    if (clash && clash->id != id)
        return {err("macro-name-taken",
                    "macro name '" + newName + "' already exists",
                    "il nome macro '" + newName + "' esiste già")};
    m->name = newName;
    return {};
}

int MacroLibrary::duplicate(int id, const std::string& newName,
                            std::vector<Issue>* issues) {
    const MacroDef* src = find(id);
    if (!src) {
        if (issues) *issues = {err("macro-missing",
            "no macro with id " + std::to_string(id),
            "nessuna macro con id " + std::to_string(id))};
        return -1;
    }
    MacroDef copy = *src;
    copy.id = nextFreeId();
    copy.name = newName;
    copy.version = 1;
    copy.history.clear();
    copy.runCount = 0;
    copy.lastRunTick = -1;
    auto result = add(copy);
    if (issues) *issues = result;
    return hasErrors(result) ? -1 : copy.id;
}

std::vector<Issue> MacroLibrary::updateBody(int id,
                                            std::vector<std::string> lines,
                                            const std::string& note,
                                            const Catalog& catalog) {
    const MacroDef* cur = find(id);
    if (!cur) return {err("macro-missing", "no macro with id " + std::to_string(id),
                          "nessuna macro con id " + std::to_string(id))};
    MacroDef candidate = *cur;
    candidate.lines = lines;
    auto issues = validateMacro(candidate, catalog);
    if (hasErrors(issues)) return issues;
    MacroDef* m = findMut(id);
    m->history.push_back({m->version, m->lines, note});
    m->lines = std::move(lines);
    ++m->version;
    return issues;
}

bool MacroLibrary::rollback(int id, int version) {
    MacroDef* m = findMut(id);
    if (!m) return false;
    for (auto& rev : m->history) {
        if (rev.version == version) {
            std::vector<std::string> restored = rev.lines;
            m->history.push_back({m->version, m->lines,
                                  "rollback to v" + std::to_string(version)});
            m->lines = std::move(restored);
            ++m->version;
            return true;
        }
    }
    return false;
}

bool MacroLibrary::setFavorite(int id, bool fav) {
    MacroDef* m = findMut(id);
    if (!m) return false;
    m->favorite = fav;
    return true;
}

std::vector<const MacroDef*> MacroLibrary::search(
    const std::string& query, const std::string& tag,
    const std::string& category, bool favoritesOnly, std::size_t limit) const {
    struct Scored { const MacroDef* m; int score; };
    std::vector<Scored> scored;
    for (auto& m : macros_) {
        if (favoritesOnly && !m.favorite) continue;
        if (!category.empty() && fold(m.category) != fold(category)) continue;
        if (!tag.empty()) {
            bool has = false;
            for (auto& t : m.tags) if (fold(t) == fold(tag)) has = true;
            if (!has) continue;
        }
        int score = 0;
        if (!trim(query).empty()) {
            score = fuzzyScore(query, m.name) * 3;
            for (auto& t : m.tags) score = std::max(score, fuzzyScore(query, t) * 2);
            score = std::max(score, fuzzyScore(query, m.category) * 2);
            score = std::max(score, fuzzyScore(query, m.description.en));
            score = std::max(score, fuzzyScore(query, m.description.it));
            if (score < 0) continue;
        }
        if (m.favorite) score += 25;
        score += int(std::min<std::int64_t>(m.runCount, 50));
        scored.push_back({&m, score});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const Scored& a,
                                                      const Scored& b) {
        if (a.score != b.score) return a.score > b.score;
        return fold(a.m->name) < fold(b.m->name);
    });
    std::vector<const MacroDef*> out;
    for (auto& s : scored) {
        if (out.size() >= limit) break;
        out.push_back(s.m);
    }
    return out;
}

std::vector<std::string> MacroLibrary::categories() const {
    std::set<std::string> set;
    for (auto& m : macros_) if (!m.category.empty()) set.insert(m.category);
    return {set.begin(), set.end()};
}
std::vector<std::string> MacroLibrary::tags() const {
    std::set<std::string> set;
    for (auto& m : macros_) for (auto& t : m.tags) set.insert(t);
    return {set.begin(), set.end()};
}

// --------------------------------------------------------------- call graph
std::map<int, std::vector<int>> MacroLibrary::callGraph() const {
    std::map<int, std::vector<int>> graph;
    for (auto& m : macros_) {
        std::set<int> targets;
        for (auto& ref : macroCallsIn(m.lines)) {
            double n;
            const MacroDef* target = nullptr;
            if (parseNumber(ref, n)) target = find(int(n));
            if (!target) target = findByName(ref);
            if (target) targets.insert(target->id);
        }
        graph[m.id] = {targets.begin(), targets.end()};
    }
    return graph;
}
std::vector<int> MacroLibrary::dependencies(int id) const {
    auto graph = callGraph();
    std::set<int> seen;
    std::vector<int> stack = graph.count(id) ? graph[id] : std::vector<int>{};
    while (!stack.empty()) {
        int cur = stack.back(); stack.pop_back();
        if (cur == id || !seen.insert(cur).second) continue;
        for (int next : graph[cur]) stack.push_back(next);
    }
    return {seen.begin(), seen.end()};
}
std::vector<int> MacroLibrary::dependents(int id) const {
    std::vector<int> out;
    for (auto& m : macros_) {
        if (m.id == id) continue;
        auto deps = dependencies(m.id);
        if (std::find(deps.begin(), deps.end(), id) != deps.end())
            out.push_back(m.id);
    }
    return out;
}
std::vector<std::vector<int>> MacroLibrary::findCycles() const {
    auto graph = callGraph();
    std::vector<std::vector<int>> cycles;
    std::map<int, int> state;  // 0 unvisited, 1 on stack, 2 done
    std::vector<int> stack;
    std::function<void(int)> dfs = [&](int node) {
        state[node] = 1;
        stack.push_back(node);
        for (int next : graph[node]) {
            if (state[next] == 1) {
                auto it = std::find(stack.begin(), stack.end(), next);
                std::vector<int> cycle(it, stack.end());
                cycle.push_back(next);
                if (std::find(cycles.begin(), cycles.end(), cycle) == cycles.end())
                    cycles.push_back(cycle);
            } else if (state[next] == 0) dfs(next);
        }
        stack.pop_back();
        state[node] = 2;
    };
    for (auto& [id, _] : graph) if (state[id] == 0) dfs(id);
    return cycles;
}
std::vector<Issue> MacroLibrary::validateAll(const Catalog& catalog) const {
    std::vector<Issue> issues;
    for (auto& m : macros_) {
        for (auto& i : validateMacro(m, catalog)) {
            Issue copy = i;
            copy.message.en = m.name + ": " + copy.message.en;
            copy.message.it = m.name + ": " + copy.message.it;
            issues.push_back(copy);
        }
        for (auto& ref : macroCallsIn(m.lines)) {
            double n;
            const MacroDef* target = nullptr;
            if (parseNumber(ref, n)) target = find(int(n));
            if (!target) target = findByName(ref);
            if (!target)
                issues.push_back(warn("macro-call-unresolved",
                    m.name + " calls unknown macro '" + ref + "'",
                    m.name + " chiama la macro sconosciuta '" + ref + "'"));
        }
    }
    for (auto& cycle : findCycles()) {
        std::vector<std::string> names;
        for (int id : cycle) {
            const MacroDef* m = find(id);
            names.push_back(m ? m->name : std::to_string(id));
        }
        issues.push_back(err("macro-cycle",
            "macro call cycle: " + join(names, " -> "),
            "ciclo di chiamate macro: " + join(names, " -> ")));
    }
    return issues;
}

// ---------------------------------------------------------------- expansion
Expansion MacroLibrary::expandRec(
    const MacroDef& def, const std::map<std::string, std::string>& args,
    const Catalog& catalog, int depth, std::vector<int>& stack,
    Expansion& out) const {
    if (depth > 8) {
        out.issues.push_back(err("macro-depth",
            "macro nesting deeper than 8 at '" + def.name + "'",
            "annidamento macro oltre 8 livelli a '" + def.name + "'"));
        return out;
    }
    if (std::find(stack.begin(), stack.end(), def.id) != stack.end()) {
        out.issues.push_back(err("macro-cycle",
            "macro call cycle through '" + def.name + "'",
            "ciclo di chiamate macro attraverso '" + def.name + "'"));
        return out;
    }
    // Bind parameters.
    std::map<std::string, Bound> bound;
    for (auto& [key, value] : args)
        if (!def.param(key))
            out.issues.push_back(err("macro-arg-unknown",
                "macro '" + def.name + "' has no parameter $" + key,
                "la macro '" + def.name + "' non ha il parametro $" + key));
    for (auto& p : def.params) {
        auto it = args.find(p.name);
        if (it != args.end()) {
            Bound b;
            std::string msgEn = coerce(p, it->second, b, Lang::En);
            if (!msgEn.empty())
                out.issues.push_back(err("macro-arg-invalid", msgEn,
                                         coerce(p, it->second, b, Lang::It)));
            else bound[p.name] = b;
        } else if (p.hasDefault()) {
            Bound b;
            coerce(p, p.defaultValue, b, Lang::En);
            bound[p.name] = b;
        } else if (p.required) {
            out.issues.push_back(err("macro-arg-missing",
                "macro '" + def.name + "' requires $" + p.name + " (" +
                    paramTypeName(p.type) + ")",
                "la macro '" + def.name + "' richiede $" + p.name + " (" +
                    paramTypeName(p.type, Lang::It) + ")"));
        }
    }
    if (hasErrors(out.issues)) return out;

    stack.push_back(def.id);
    for (std::size_t li = 0; li < def.lines.size(); ++li) {
        std::vector<std::string> queue = splitCommands(def.lines[li]);
        for (std::size_t qi = 0; qi < queue.size(); ++qi) {
            std::string seg = queue[qi];
            std::string sub = trim(substitute(seg, bound));
            if (sub.empty()) continue;
            std::string taken;
            if (resolveStaticIf(sub, taken)) {
                for (auto& inner : splitCommands(taken)) queue.push_back(inner);
                continue;
            }
            CallSite call = parseCall(sub);
            if (call.isCall) {
                if (!call.error.empty()) {
                    out.issues.push_back(err("macro-call-args",
                        "bad macro argument '" + call.error +
                            "' (expected name=value)",
                        "argomento macro non valido '" + call.error +
                            "' (atteso nome=valore)", int(li)));
                    continue;
                }
                double n;
                const MacroDef* target = nullptr;
                if (parseNumber(call.ref, n)) target = find(int(n));
                if (!target) target = findByName(call.ref);
                if (!target) {
                    out.issues.push_back(err("macro-call-unresolved",
                        "unknown macro '" + call.ref + "'",
                        "macro sconosciuta '" + call.ref + "'", int(li)));
                    continue;
                }
                expandRec(*target, call.args, catalog, depth + 1, stack, out);
                if (hasErrors(out.issues)) { stack.pop_back(); return out; }
                continue;
            }
            ExpansionStep step;
            step.depth = depth;
            step.macroName = def.name;
            step.sourceLine = int(li);
            step.text = sub;
            step.atSeconds = out.totalWaitSeconds;
            step.isWait = isWait(sub);
            if (step.isWait) out.totalWaitSeconds += waitSeconds(sub);
            out.steps.push_back(step);
        }
    }
    stack.pop_back();
    return out;
}

Expansion MacroLibrary::expand(int id,
                               const std::map<std::string, std::string>& args,
                               const Catalog& catalog) const {
    Expansion out;
    const MacroDef* def = find(id);
    if (!def) {
        out.issues.push_back(err("macro-missing",
            "no macro with id " + std::to_string(id),
            "nessuna macro con id " + std::to_string(id)));
        return out;
    }
    std::vector<int> stack;
    expandRec(*def, args, catalog, 0, stack, out);
    if (hasErrors(out.issues)) return out;
    std::vector<std::string> texts;
    for (auto& s : out.steps) texts.push_back(s.text);
    out.script = join(texts, ";\n");
    auto parsed = cmd2::parse(out.script, catalog);
    for (auto& d : parsed.diagnostics)
        if (d.severity == Diagnostic::Severity::Error)
            out.issues.push_back(err("macro-expand-parse",
                "expanded script does not parse: " + d.message,
                "lo script espanso non è valido: " +
                    localizeDiagnostic(d, Lang::It)));
    out.ok = !hasErrors(out.issues);
    return out;
}
Expansion MacroLibrary::expandByName(
    const std::string& name, const std::map<std::string, std::string>& args,
    const Catalog& catalog) const {
    const MacroDef* def = findByName(name);
    if (!def) {
        Expansion out;
        out.issues.push_back(err("macro-missing",
            "no macro named '" + name + "'", "nessuna macro chiamata '" + name + "'"));
        return out;
    }
    return expand(def->id, args, catalog);
}

std::string Expansion::preview(Lang lang) const {
    std::ostringstream os;
    if (!ok) {
        os << (lang == Lang::It ? "Espansione non valida:\n" : "Invalid expansion:\n");
        for (auto& i : issues) os << "  - " << i.message.get(lang) << "\n";
        return os.str();
    }
    os << (lang == Lang::It ? "Piano macro (" : "Macro plan (")
       << steps.size() << (lang == Lang::It ? " passi, attesa totale " : " steps, total wait ")
       << formatNumber(totalWaitSeconds) << "s):\n";
    for (auto& s : steps) {
        os << "  [" << formatNumber(s.atSeconds) << "s] "
           << std::string(std::size_t(s.depth) * 2, ' ') << s.text
           << "   (" << s.macroName << ":" << (s.sourceLine + 1) << ")\n";
    }
    return os.str();
}

std::string MacroLibrary::preview(cmd2::Executor& exec, int id,
                                  const std::map<std::string, std::string>& args,
                                  Lang lang) {
    Expansion ex = expand(id, args, exec.model.catalog());
    std::string out = ex.preview(lang);
    if (ex.ok) out += exec.preview(ex.script) + "\n";
    return out;
}

cmd2::ExecResult MacroLibrary::run(cmd2::Executor& exec, int id,
                                   const std::map<std::string, std::string>& args,
                                   std::int64_t tick) {
    Expansion ex = expand(id, args, exec.model.catalog());
    cmd2::ExecResult result;
    if (!ex.ok) {
        result.ok = false;
        result.message = ex.issues.empty() ? "macro expansion failed"
                                           : ex.issues[0].message.en;
        return result;
    }
    result = exec.execute(ex.script);  // one undo transaction
    if (result.ok) {
        if (MacroDef* m = findMut(id)) {
            ++m->runCount;
            if (tick >= 0) m->lastRunTick = tick;
        }
        const MacroDef* m = find(id);
        result.message = "ran macro " + (m ? m->name : std::to_string(id));
        result.waitedSeconds = ex.totalWaitSeconds;
    }
    return result;
}

// -------------------------------------------------------------- interchange
std::string MacroLibrary::exportText() const {
    std::ostringstream os;
    os << "# LUMEN macros v1\n";
    for (auto& m : macros_) {
        os << "macro " << m.id << ' ' << quote(m.name)
           << " category=" << quote(m.category)
           << " tags=" << quote(join(m.tags, ","))
           << " favorite=" << (m.favorite ? 1 : 0)
           << " version=" << m.version << "\n";
        if (!m.description.en.empty()) os << "desc-en " << quote(m.description.en) << "\n";
        if (!m.description.it.empty()) os << "desc-it " << quote(m.description.it) << "\n";
        for (auto& p : m.params) {
            os << "param " << p.name << ' ' << paramTypeName(p.type);
            if (p.hasDefault()) os << " default=" << quote(p.defaultValue);
            os << " required=" << (p.required ? 1 : 0);
            if (p.hasRange)
                os << " range=" << formatNumber(p.minValue) << ".."
                   << formatNumber(p.maxValue);
            if (!p.description.en.empty())
                os << " desc-en=" << quote(p.description.en);
            if (!p.description.it.empty())
                os << " desc-it=" << quote(p.description.it);
            os << "\n";
        }
        for (auto& line : m.lines) os << "| " << line << "\n";
        os << "end\n\n";
    }
    return os.str();
}

namespace {
// key=value tokens after the first `skip` words; values may be quoted.
std::map<std::string, std::string> keyValues(const std::vector<std::string>& words,
                                             std::size_t skip) {
    std::map<std::string, std::string> out;
    for (std::size_t i = skip; i < words.size(); ++i) {
        auto eq = words[i].find('=');
        if (eq == std::string::npos) continue;
        std::string v = words[i].substr(eq + 1), unq;
        out[words[i].substr(0, eq)] = unquote(v, unq) ? unq : v;
    }
    return out;
}
}  // namespace

ImportReport MacroLibrary::importText(const std::string& text,
                                      ImportPolicy policy,
                                      const Catalog& catalog) {
    ImportReport report;
    std::vector<MacroDef> parsed;
    std::optional<MacroDef> current;
    auto lines = splitChar(text, '\n');
    for (std::size_t li = 0; li < lines.size(); ++li) {
        std::string line = trim(lines[li]);
        int lineNo = int(li) + 1;
        if (line.empty() || line[0] == '#') continue;
        if (line.rfind("|", 0) == 0) {
            if (!current) {
                report.issues.push_back(err("import-body",
                    "body line outside a macro", "riga corpo fuori da una macro",
                    lineNo));
                continue;
            }
            current->lines.push_back(trim(line.substr(1)));
            continue;
        }
        auto words = splitWords(line);
        std::string head = fold(words[0]);
        if (head == "macro") {
            if (current)
                report.issues.push_back(err("import-macro",
                    "macro block not closed with 'end'",
                    "blocco macro non chiuso con 'end'", lineNo));
            current = MacroDef{};
            double idNum;
            if (words.size() < 3 || !parseNumber(words[1], idNum)) {
                report.issues.push_back(err("import-macro",
                    "expected: macro <id> \"<name>\"",
                    "atteso: macro <id> \"<nome>\"", lineNo));
                continue;
            }
            current->id = int(idNum);
            std::string unq;
            current->name = unquote(words[2], unq) ? unq : words[2];
            auto kv = keyValues(words, 3);
            current->category = kv["category"];
            if (!kv["tags"].empty())
                for (auto& t : splitChar(kv["tags"], ','))
                    if (!trim(t).empty()) current->tags.push_back(trim(t));
            current->favorite = kv["favorite"] == "1";
            double v;
            if (parseNumber(kv["version"], v)) current->version = int(v);
        } else if (head == "desc-en" || head == "desc-it") {
            if (!current || words.size() < 2) continue;
            std::string unq;
            std::string value = unquote(words[1], unq) ? unq : words[1];
            (head == "desc-en" ? current->description.en
                               : current->description.it) = value;
        } else if (head == "param") {
            if (!current || words.size() < 3) {
                report.issues.push_back(err("import-param",
                    "expected: param <name> <type> ...",
                    "atteso: param <nome> <tipo> ...", lineNo));
                continue;
            }
            MacroParam p;
            p.name = words[1];
            auto type = paramTypeFromName(words[2]);
            if (!type) {
                report.issues.push_back(err("import-param",
                    "unknown parameter type '" + words[2] + "'",
                    "tipo parametro sconosciuto '" + words[2] + "'", lineNo));
                continue;
            }
            p.type = *type;
            auto kv = keyValues(words, 3);
            p.defaultValue = kv["default"];
            p.required = kv["required"] == "1";
            p.description.en = kv["desc-en"];
            p.description.it = kv["desc-it"];
            auto dots = kv["range"].find("..");
            if (dots != std::string::npos) {
                double lo, hi;
                if (parseNumber(kv["range"].substr(0, dots), lo) &&
                    parseNumber(kv["range"].substr(dots + 2), hi)) {
                    p.hasRange = true; p.minValue = lo; p.maxValue = hi;
                }
            }
            current->params.push_back(p);
        } else if (head == "end") {
            if (!current) {
                report.issues.push_back(err("import-end",
                    "'end' without a macro block", "'end' senza blocco macro",
                    lineNo));
                continue;
            }
            parsed.push_back(*current);
            current.reset();
        } else {
            report.issues.push_back(err("import-line",
                "unknown import line: " + line,
                "riga di import sconosciuta: " + line, lineNo));
        }
    }
    if (current)
        report.issues.push_back(err("import-macro",
            "last macro block not closed with 'end'",
            "ultimo blocco macro non chiuso con 'end'", int(lines.size())));
    if (hasErrors(report.issues)) return report;

    // Apply onto a copy: import is atomic.
    MacroLibrary work = *this;
    for (auto def : parsed) {
        const MacroDef* idClash = work.find(def.id);
        const MacroDef* nameClash = work.findByName(def.name);
        bool clash = idClash || (nameClash && nameClash->id != def.id);
        if (clash) {
            switch (policy) {
            case ImportPolicy::Fail:
                report.issues.push_back(err("import-conflict",
                    "macro '" + def.name + "' (id " + std::to_string(def.id) +
                        ") conflicts with an existing macro",
                    "la macro '" + def.name + "' (id " + std::to_string(def.id) +
                        ") è in conflitto con una macro esistente"));
                return report;
            case ImportPolicy::Skip:
                ++report.skipped;
                continue;
            case ImportPolicy::Replace:
                if (nameClash && nameClash->id != def.id) work.remove(nameClash->id);
                break;
            case ImportPolicy::Rename: {
                def.id = work.nextFreeId();
                std::string base = def.name;
                int n = 2;
                while (work.findByName(def.name))
                    def.name = base + " (" + std::to_string(n++) + ")";
                ++report.renamed;
                break;
            }
            }
        }
        auto issues = work.add(def, policy == ImportPolicy::Replace, catalog);
        for (auto& i : issues) report.issues.push_back(i);
        if (hasErrors(issues)) return report;  // atomic: nothing committed
        ++report.imported;
    }
    *this = std::move(work);
    report.ok = true;
    return report;
}

// ------------------------------------------------------------------- bridge
int MacroLibrary::importFromModel(const cmd2::ShowModel& model) {
    int touched = 0;
    for (auto& [id, macro] : model.macros) {
        MacroDef def;
        def.id = id;
        def.name = macro.name.empty() ? "macro " + std::to_string(id) : macro.name;
        def.lines = macro.lines;
        if (const MacroDef* existing = find(id)) {
            def.params = existing->params;
            def.tags = existing->tags;
            def.category = existing->category;
            def.description = existing->description;
            def.favorite = existing->favorite;
        }
        if (!hasErrors(add(def, true))) ++touched;
    }
    return touched;
}
void MacroLibrary::syncToModel(cmd2::ShowModel& model) const {
    for (auto& m : macros_)
        model.macros[m.id] = cmd2::Macro{m.id, m.name, m.lines};
}

}  // namespace lumen::cmd3
