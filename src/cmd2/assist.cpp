// Autocomplete engine, keyboard workflow model, and the rule-based
// natural-language (EN/IT) -> Photon script translator. Offline, zero-cost;
// every AI candidate is re-parsed and rejected if it has errors.
#include "lumen/cmd2/cmd2.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <regex>
#include <sstream>

namespace lumen::cmd2 {
namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string trim(const std::string& s) {
    std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
// Fuzzy subsequence score; -1 = no match. Prefix matches rank highest.
int fuzzy(const std::string& query, const std::string& cand) {
    if (query.empty()) return 50;
    std::string q = lower(query), c = lower(cand);
    if (c.rfind(q, 0) == 0) return 100 - int(c.size() - q.size());
    std::size_t qi = 0; int score = 40;
    for (std::size_t k = 0; k < c.size() && qi < q.size(); ++k)
        if (c[k] == q[qi]) { ++qi; if (k == 0 || c[k - 1] == ' ' || c[k - 1] == '_') score += 5; }
    return qi == q.size() ? score : -1;
}
void addRanked(std::vector<Completion>& out, const std::string& word,
               const std::vector<std::pair<std::string, std::string>>& pool) {
    for (auto& [text, detail] : pool) {
        int s = fuzzy(word, text);
        if (s >= 0) out.push_back({text, text, detail, s});
    }
}
}  // namespace

std::vector<Completion> complete(const std::string& input, std::size_t cursor,
                                 const Catalog& catalog,
                                 const std::vector<std::string>& variables,
                                 std::size_t limit) {
    std::string before = input.substr(0, std::min(cursor, input.size()));
    // current word = trailing [A-Za-z0-9_$] run
    std::size_t wstart = before.size();
    while (wstart > 0 && (std::isalnum((unsigned char)before[wstart - 1]) ||
                          before[wstart - 1] == '_' || before[wstart - 1] == '$'))
        --wstart;
    std::string word = before.substr(wstart);
    std::string context = lower(trim(before.substr(0, wstart)));
    // last command segment only
    auto seg = context.find_last_of(";\n{");
    if (seg != std::string::npos) context = trim(context.substr(seg + 1));

    std::vector<Completion> out;
    auto verbsPool = []() {
        std::vector<std::pair<std::string, std::string>> p;
        for (auto& [v, d] : std::vector<std::pair<std::string, std::string>>{
                 {"sel", "select fixtures"}, {"set", "set attributes"},
                 {"store", "store preset/group/cue/macro"},
                 {"update", "overwrite from programmer"},
                 {"copy", "copy object"}, {"move", "move object"},
                 {"delete", "delete object"}, {"label", "rename object"},
                 {"preset", "recall preset"}, {"group", "select group"},
                 {"cue", "recall cue"}, {"macro", "run macro"},
                 {"go", "go next cue"}, {"release", "release programmer"},
                 {"clear", "clear values"}, {"blackout", "toggle blackout"},
                 {"full", "dimmer 100"}, {"off", "dimmer 0"},
                 {"var", "set $variable"}, {"run", "run macro"},
                 {"wait", "wait seconds"}, {"if", "conditional"},
                 {"undo", "undo"}, {"redo", "redo"}, {"help", "help"}})
            p.push_back({v, d});
        return p;
    };

    if (word.rfind("$", 0) == 0) {
        for (auto& v : variables) {
            std::string cand = "$" + v;
            int s = fuzzy(word, cand);
            if (s >= 0) out.push_back({cand, cand, "variable", s});
        }
    } else if (context.empty()) {
        addRanked(out, word, verbsPool());
        addRanked(out, word, {{"all", "all fixtures"}, {"odd", "odd fixtures"},
                              {"even", "even fixtures"}});
    } else if (context == "store" || context == "update" || context == "delete" ||
               context == "label" || context == "copy" || context == "move" ||
               context == "run" || context == "go") {
        addRanked(out, word, {{"preset", "object"}, {"group", "object"},
                              {"cue", "object"}, {"macro", "object"}});
    } else if (context.rfind("store preset", 0) == 0 ||
               context == "preset" || context.rfind("update preset", 0) == 0 ||
               context.rfind("delete preset", 0) == 0 ||
               context.rfind("copy preset", 0) == 0) {
        for (auto& [name, id] : catalog.presets) {
            int s = fuzzy(word, name);
            if (s >= 0) out.push_back({name, name, "preset " + std::to_string(id), s});
        }
    } else if (context == "group" || context.rfind("sel group", 0) == 0 ||
               context.rfind("sel group:", 0) == 0 ||
               context.rfind("store group", 0) == 0 ||
               context.rfind("delete group", 0) == 0) {
        for (auto& [name, id] : catalog.groups) {
            int s = fuzzy(word, name);
            if (s >= 0) out.push_back({name, name, "group " + std::to_string(id), s});
        }
    } else if (context == "macro" || context.rfind("run macro", 0) == 0 ||
               context.rfind("delete macro", 0) == 0) {
        for (auto& [name, id] : catalog.macros) {
            int s = fuzzy(word, name);
            if (s >= 0) out.push_back({name, name, "macro " + std::to_string(id), s});
        }
    } else if (context.find('=') != std::string::npos &&
               context.find('=') > context.find_last_of(' ')) {
        // after attr= : named values / center / colors
        std::string attr = context.substr(context.find_last_of(' ') + 1);
        attr = attr.substr(0, attr.find('='));
        auto it = catalog.namedValues.find(attr);
        if (it != catalog.namedValues.end())
            for (auto& v : it->second) addRanked(out, word, {{v, attr + " value"}});
        if (attr == "pan" || attr == "tilt")
            addRanked(out, word, {{"center", "50%"}});
        if (attr == "color")
            addRanked(out, word, {{"#ff0000", "red"}, {"#00ff00", "green"},
                                  {"#0000ff", "blue"}, {"#ffffff", "white"},
                                  {"#ff8800", "amber"}, {"#ff00ff", "magenta"},
                                  {"#00ffff", "cyan"}});
    } else if (context == "set" || context.rfind("set ", 0) == 0 ||
               context.find('=') != std::string::npos) {
        std::vector<std::pair<std::string, std::string>> pool;
        for (auto& a : catalog.attributes) pool.push_back({a + "=", "attribute"});
        pool.push_back({"fade", "fade seconds"});
        pool.push_back({"delay", "delay seconds"});
        // match on the attribute part, insert with '='
        for (auto& [text, detail] : pool) {
            std::string bare = text.substr(0, text.find('='));
            int s = fuzzy(word, bare);
            if (s >= 0) out.push_back({text, text, detail, s});
        }
    } else if (context == "sel" || context == "select" || context == "clear" ||
               context == "full" || context == "off") {
        addRanked(out, word, {{"all", "all fixtures"}, {"odd", "odd"},
                              {"even", "even"}, {"invert", "invert selection"},
                              {"group:", "group by name"}, {"type:", "filter by type"},
                              {"name:", "filter by name"}});
        for (auto& [name, id] : catalog.groups) {
            std::string cand = "group:" + name;
            int s = fuzzy(word, cand);
            if (s >= 0) out.push_back({cand, cand, "group " + std::to_string(id), s});
        }
    } else {
        addRanked(out, word, verbsPool());
    }
    std::stable_sort(out.begin(), out.end(), [](const Completion& a, const Completion& b) {
        return a.score > b.score;
    });
    out.erase(std::unique(out.begin(), out.end(),
                          [](const Completion& a, const Completion& b) {
                              return a.insert == b.insert;
                          }), out.end());
    if (out.size() > limit) out.resize(limit);
    return out;
}

// ------------------------------------------------------------ keyboard model
std::vector<std::pair<std::string, std::string>> KeyboardWorkflow::bindings() {
    return {{"Enter", "execute command"}, {"Tab", "autocomplete / cycle"},
            {"Shift+Tab", "previous completion"}, {"Esc", "clear line / close completion"},
            {"Up/Down", "history"}, {"Ctrl+Z", "undo"}, {"Ctrl+Y", "redo"},
            {"Ctrl+A", "start of line"}, {"Ctrl+U", "delete to start"},
            {"Ctrl+K", "delete to end"}, {"Home/End", "cursor start/end"},
            {"F1", "help"}};
}
void KeyboardWorkflow::pushHistory(const std::string& line) {
    if (!trim(line).empty() && (history.empty() || history.back() != line))
        history.push_back(line);
    historyIndex = history.size();
}
KeyAction KeyboardWorkflow::handle(const KeyEvent& ev, const Catalog& catalog,
                                   const std::vector<std::string>& variables) {
    switch (ev.key) {
        case Key::Char:
            if (ev.ch >= 32 && ev.ch < 127) {
                buffer.insert(cursor, 1, char(ev.ch));
                ++cursor; completionOpen = false;
                return KeyAction::Edited;
            }
            return KeyAction::None;
        case Key::Backspace:
            if (cursor > 0) { buffer.erase(--cursor, 1); completionOpen = false;
                              return KeyAction::Edited; }
            return KeyAction::None;
        case Key::Delete:
            if (cursor < buffer.size()) { buffer.erase(cursor, 1);
                                          return KeyAction::Edited; }
            return KeyAction::None;
        case Key::Left: if (cursor > 0) --cursor; return KeyAction::None;
        case Key::Right: if (cursor < buffer.size()) ++cursor; return KeyAction::None;
        case Key::Home: case Key::CtrlA: cursor = 0; return KeyAction::None;
        case Key::End: cursor = buffer.size(); return KeyAction::None;
        case Key::CtrlU:
            buffer.erase(0, cursor); cursor = 0; return KeyAction::Edited;
        case Key::CtrlK:
            buffer.erase(cursor); return KeyAction::Edited;
        case Key::Escape:
            if (completionOpen) { completionOpen = false; return KeyAction::None; }
            buffer.clear(); cursor = 0; return KeyAction::ClearLine;
        case Key::Enter:
            completionOpen = false; return KeyAction::Execute;
        case Key::CtrlZ: return KeyAction::Undo;
        case Key::CtrlY: return KeyAction::Redo;
        case Key::F1: return KeyAction::ShowHelp;
        case Key::Up:
            if (history.empty() || historyIndex == 0) return KeyAction::None;
            if (historyIndex == history.size()) draft_ = buffer;
            buffer = history[--historyIndex]; cursor = buffer.size();
            return KeyAction::HistoryPrev;
        case Key::Down:
            if (historyIndex >= history.size()) return KeyAction::None;
            ++historyIndex;
            buffer = historyIndex == history.size() ? draft_ : history[historyIndex];
            cursor = buffer.size();
            return KeyAction::HistoryNext;
        case Key::Tab: {
            if (!completionOpen) {
                completions = complete(buffer, cursor, catalog, variables);
                completionIndex = 0; completionOpen = !completions.empty();
                if (!completionOpen) return KeyAction::None;
            } else {
                completionIndex = ev.shift
                    ? (completionIndex + completions.size() - 1) % completions.size()
                    : (completionIndex + 1) % completions.size();
            }
            // replace current word with the chosen completion
            std::size_t wstart = cursor;
            while (wstart > 0 && (std::isalnum((unsigned char)buffer[wstart - 1]) ||
                                  buffer[wstart - 1] == '_' ||
                                  buffer[wstart - 1] == '$' ||
                                  buffer[wstart - 1] == ':'))
                --wstart;
            const std::string& ins = completions[completionIndex].insert;
            buffer.replace(wstart, cursor - wstart, ins);
            cursor = wstart + ins.size();
            return KeyAction::AcceptCompletion;
        }
        default: return KeyAction::None;
    }
}

// ------------------------------------------------- AI natural-language -> cmd
namespace {
const std::map<std::string, std::string>& colors() {
    static const std::map<std::string, std::string> c = {
        {"red","#ff0000"},{"rosso","#ff0000"},{"green","#00ff00"},
        {"verde","#00ff00"},{"blue","#0000ff"},{"blu","#0000ff"},
        {"white","#ffffff"},{"bianco","#ffffff"},{"amber","#ff8800"},
        {"ambra","#ff8800"},{"magenta","#ff00ff"},{"cyan","#00ffff"},
        {"ciano","#00ffff"},{"yellow","#ffff00"},{"giallo","#ffff00"},
        {"purple","#8800ff"},{"viola","#8800ff"},{"orange","#ff6600"},
        {"arancione","#ff6600"},{"pink","#ff88cc"},{"rosa","#ff88cc"}};
    return c;
}
// KC11: percent literal of any length, clamped to 0..100 (no stoi throw).
int clampedPercent(const std::string& digits) {
    int v = 0;
    for (char c : digits) {
        v = v * 10 + (c - '0');
        if (v >= 100) return 100;
    }
    return v;
}
bool has(const std::string& s, const std::string& w) {
    return std::regex_search(s, std::regex("\\b" + w + "\\b"));
}
}  // namespace

AiTranslation translateNatural(const std::string& utterance, const Catalog& catalog) {
    AiTranslation t;
    std::string s = lower(trim(utterance));
    std::string cmd; double conf = 0; std::string why;
    std::smatch m;

    // selection fragment shared by several rules
    auto selection = [&]() -> std::string {
        if (std::regex_search(s, m, std::regex(
                "(?:fixtures?|fari|luci|channels?)\\s+(\\d+)\\s*(?:to|-|thru|a|\\.\\.)\\s*(\\d+)")))
            return m[1].str() + ".." + m[2].str();
        if (std::regex_search(s, m, std::regex("(\\d+)\\s*(?:-|\\.\\.)\\s*(\\d+)")))
            return m[1].str() + ".." + m[2].str();
        if (has(s, "all") || has(s, "tutti") || has(s, "tutte")) return "all";
        if (has(s, "odd") || has(s, "dispari")) return "odd";
        if (has(s, "even") || has(s, "pari")) return "even";
        for (auto& [name, id] : catalog.groups)
            if (s.find(name) != std::string::npos) return "group:" + name;
        if (std::regex_search(s, m, std::regex(
                "(?:fixture|faro|luce|channel)\\s+(\\d+)")))
            return m[1].str();
        return "";
    };
    auto fade = [&]() -> std::string {
        if (std::regex_search(s, m, std::regex(
                "(?:fade|in|over|dissolvenza(?: di)?)\\s+(\\d+(?:\\.\\d+)?)\\s*(?:s|sec|seconds|secondi)")))
            return " fade " + m[1].str() + "s";
        return "";
    };

    if (has(s, "blackout") || s.find("buio totale") != std::string::npos) {
        cmd = has(s, "off") || has(s, "via") || has(s, "togli")
            ? "blackout off" : "blackout on";
        conf = 0.95; why = "blackout request";
    } else if (std::regex_search(s, m, std::regex(
                   "(?:store|save|salva|memorizza).*?(preset|group|gruppo|cue|macro)\\s*(\\d+)?"))) {
        std::string kind = m[1].str() == "gruppo" ? "group" : m[1].str();
        cmd = "store " + kind + (m[2].matched ? " " + m[2].str() : "");
        conf = 0.9; why = "store " + kind;
    } else if (std::regex_search(s, m, std::regex(
                   "(?:recall|apply|richiama|applica)\\s+(?:preset\\s+)?(\\d+)"))) {
        cmd = "preset " + m[1].str(); conf = 0.9; why = "recall preset";
    } else if (has(s, "undo") || has(s, "annulla")) {
        cmd = "undo"; conf = 0.95; why = "undo";
    } else if (has(s, "redo") || has(s, "ripeti")) {
        cmd = "redo"; conf = 0.95; why = "redo";
    } else if (has(s, "clear") || has(s, "pulisci") || has(s, "azzera")) {
        cmd = has(s, "all") || has(s, "tutto") ? "clear all" : "clear";
        conf = 0.85; why = "clear programmer";
    } else if (std::regex_search(s, m, std::regex(
                   "(?:go|next|avanti|prossima)(?:\\s+cue)?\\s*(\\d+(?:\\.\\d+)?)?")) &&
               (has(s, "cue") || has(s, "go") || has(s, "avanti"))) {
        cmd = "go cue" + (m[1].matched ? " " + m[1].str() : "");
        conf = 0.85; why = "go cue";
    } else {
        std::string sel = selection();
        std::string colorHex, colorName;
        for (auto& [name, hex] : colors())
            if (has(s, name)) { colorHex = hex; colorName = name; break; }
        std::optional<int> pct;
        if (std::regex_search(s, m, std::regex("(\\d+)\\s*(?:%|percent|per cento)")))
            pct = clampedPercent(m[1].str());
        else if (std::regex_search(s, m, std::regex(
                     "(?:dimmer|intensity|intensita|al|at|to)\\s+(\\d+)\\b")))
            pct = clampedPercent(m[1].str());
        bool turnOff = has(s, "off") || has(s, "spegni") || has(s, "spengi");
        bool turnOn = has(s, "on") || has(s, "accendi") || has(s, "full") ||
                      has(s, "massimo");
        std::vector<std::string> assigns;
        if (!colorHex.empty()) assigns.push_back("color=" + colorHex);
        if (pct) assigns.push_back("dimmer=" + std::to_string(*pct));
        else if (turnOff) assigns.push_back("dimmer=0");
        else if (turnOn && colorHex.empty()) assigns.push_back("dimmer=100");
        else if (turnOn && !colorHex.empty()) assigns.push_back("dimmer=100");
        if (!assigns.empty()) {
            cmd = "set ";
            if (!sel.empty()) cmd += sel + " ";
            for (std::size_t k = 0; k < assigns.size(); ++k)
                cmd += (k ? " " : "") + assigns[k];
            cmd += fade();
            conf = sel.empty() ? 0.7 : 0.88;
            why = "set " + (colorName.empty() ? std::string("dimmer")
                                              : "color " + colorName) +
                  (sel.empty() ? " on current selection" : " on " + sel);
        } else if (!sel.empty() && (has(s, "select") || has(s, "seleziona"))) {
            cmd = "sel " + sel; conf = 0.9; why = "select " + sel;
        }
    }

    if (cmd.empty()) {
        t.ok = false; t.confidence = 0;
        t.explanation = "could not map the request to a command; "
                        "try e.g. 'fixtures 1 to 8 at 50%'";
        return t;
    }
    // Validation gate: AI output must re-parse cleanly against the catalog.
    auto parsed = parse(cmd, catalog);
    t.diagnostics = parsed.diagnostics;
    if (!parsed.ok()) {
        t.ok = false; t.confidence = conf * 0.5;
        t.explanation = "candidate '" + cmd + "' failed validation";
        return t;
    }
    t.ok = true; t.command = cmd; t.confidence = conf;
    t.explanation = why + " -> " + cmd + " (validated, undoable)";
    return t;
}

}  // namespace lumen::cmd2
