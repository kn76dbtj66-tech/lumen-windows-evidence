// Command palette (fuzzy search, favorites, frecency) + shortcut registry
// (chord parsing, conflicts, contexts, schemes). Demo-blocked commands are
// neither searchable nor executable while demoMode is on.
#include "lumen/workspace/workspace.hpp"
#include "json_util.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::workspace {
using namespace detail;

double fuzzyScore(const std::string& query, const std::string& text) {
    // Allocation-free case-insensitive matching (palette search is hot).
    std::string q = lower(trim(query));
    if (q.empty()) return 1.0;
    if (text.empty()) return 0.0;
    auto lc = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    auto eqAt = [&](std::size_t pos) {
        if (pos + q.size() > text.size()) return false;
        for (std::size_t i = 0; i < q.size(); ++i)
            if (lc(text[pos + i]) != q[i]) return false;
        return true;
    };
    if (text.size() == q.size() && eqAt(0)) return 1000.0;
    double score = 0;
    if (eqAt(0)) score += 400; // prefix
    for (std::size_t pos = 1; pos + q.size() <= text.size(); ++pos)
        if (eqAt(pos)) { score += 300 - static_cast<double>(pos) * 2; break; } // substring
    std::size_t ti = 0;
    int consecutive = 0;
    double sub = 0;
    for (char qc : q) {
        if (qc == ' ') { consecutive = 0; continue; }
        bool found = false;
        while (ti < text.size()) {
            if (lc(text[ti]) == qc) {
                bool wordStart = ti == 0 || text[ti - 1] == ' ' || text[ti - 1] == '-' ||
                                 text[ti - 1] == '.';
                sub += 10 + (wordStart ? 15 : 0) + consecutive * 8;
                ++consecutive;
                ++ti;
                found = true;
                break;
            }
            consecutive = 0;
            ++ti;
        }
        if (!found) return score > 0 ? score : 0.0;
    }
    score += sub - static_cast<double>(text.size()) * 0.1;
    return score;
}

bool CommandPalette::registerCommand(Command cmd, std::string* error) {
    if (cmd.id.empty() || cmd.title.empty()) {
        if (error) *error = "command needs id and title";
        return false;
    }
    if (find(cmd.id)) {
        if (error) *error = "duplicate command id: " + cmd.id;
        return false;
    }
    commands.push_back(std::move(cmd));
    return true;
}
bool CommandPalette::unregisterCommand(const std::string& id) {
    auto before = commands.size();
    commands.erase(std::remove_if(commands.begin(), commands.end(),
                                   [&](const Command& c) { return c.id == id; }),
                   commands.end());
    favorites.erase(std::remove(favorites.begin(), favorites.end(), id), favorites.end());
    history.erase(std::remove(history.begin(), history.end(), id), history.end());
    return commands.size() != before;
}
bool CommandPalette::setEnabled(const std::string& id, bool enabled) {
    for (auto& c : commands)
        if (c.id == id) { c.enabled = enabled; return true; }
    return false;
}
const Command* CommandPalette::find(const std::string& id) const {
    for (const auto& c : commands) if (c.id == id) return &c;
    return nullptr;
}
bool CommandPalette::isFavorite(const std::string& id) const {
    return std::find(favorites.begin(), favorites.end(), id) != favorites.end();
}
bool CommandPalette::toggleFavorite(const std::string& id) {
    if (!find(id)) return false;
    auto it = std::find(favorites.begin(), favorites.end(), id);
    if (it != favorites.end()) favorites.erase(it);
    else favorites.push_back(id);
    return true;
}
void CommandPalette::clearHistory() { history.clear(); useCounts.clear(); }

namespace {
int countOf(const CommandPalette& p, const std::string& id) {
    for (const auto& [cid, n] : p.useCounts) if (cid == id) return n;
    return 0;
}
bool available(const CommandPalette& p, const Command& c) {
    return c.enabled && (!p.demoMode || c.demoSafe);
}
} // namespace

std::vector<CommandHit> CommandPalette::search(const std::string& query,
                                               const std::string& category,
                                               std::size_t limit,
                                               bool includeUnavailable) const {
    std::vector<CommandHit> hits;
    std::string q = trim(query);
    for (const auto& c : commands) {
        if (!category.empty() && lower(c.category) != lower(category)) continue;
        if (!includeUnavailable && !available(*this, c)) continue;
        double score = 0;
        if (q.empty()) {
            score = 1;
            if (isFavorite(c.id)) score += 100;
            auto hit = std::find(history.begin(), history.end(), c.id);
            if (hit != history.end())
                score += 50 - static_cast<double>(hit - history.begin());
            score += std::min(countOf(*this, c.id), 20);
        } else {
            score = fuzzyScore(q, c.title);
            score = std::max(score, fuzzyScore(q, c.id) * 0.9);
            score = std::max(score, fuzzyScore(q, c.category) * 0.5);
            for (const auto& kw : c.keywords)
                score = std::max(score, fuzzyScore(q, kw) * 0.8);
            if (score <= 0) continue;
            if (isFavorite(c.id)) score += 25;
            score += std::min(countOf(*this, c.id), 20) * 1.5; // frecency boost
        }
        hits.push_back(CommandHit{&c, score, isFavorite(c.id), countOf(*this, c.id)});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const CommandHit& a, const CommandHit& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.command->title < b.command->title;
    });
    if (hits.size() > limit) hits.resize(limit);
    return hits;
}

bool CommandPalette::recordExecution(const std::string& id) {
    const Command* c = find(id);
    if (!c || !available(*this, *c)) return false;
    history.erase(std::remove(history.begin(), history.end(), id), history.end());
    history.insert(history.begin(), id);
    if (history.size() > 50) history.resize(50);
    for (auto& [cid, n] : useCounts)
        if (cid == id) { ++n; return true; }
    useCounts.emplace_back(id, 1);
    return true;
}

std::string CommandPalette::toJson() const {
    Value::Object o;
    o.emplace_back("favorites", strArray(favorites));
    o.emplace_back("history", strArray(history));
    Value::Object counts;
    for (const auto& [id, n] : useCounts) counts.emplace_back(id, Value(n));
    o.emplace_back("useCounts", Value(std::move(counts)));
    return Value(std::move(o)).dump(true);
}
void CommandPalette::loadStateJson(const std::string& text) {
    auto parsed = lumen::core::json::parse(text);
    if (!parsed.ok || !parsed.value.isObject()) return;
    const Value& o = parsed.value;
    favorites.clear(); history.clear(); useCounts.clear();
    for (const auto& id : toStrVec(o, "favorites"))
        if (find(id) && !isFavorite(id)) favorites.push_back(id);
    for (const auto& id : toStrVec(o, "history"))
        if (find(id) && std::find(history.begin(), history.end(), id) == history.end())
            history.push_back(id);
    if (history.size() > 50) history.resize(50);
    if (const Value* v = get(o, "useCounts"); v && v->isObject())
        for (const auto& [id, n] : v->asObject())
            if (find(id)) useCounts.emplace_back(id, std::max(0, n.asInt()));
}

CommandPalette makeDefaultPalette() {
    CommandPalette p;
    auto add = [&](const char* id, const char* title, const char* cat,
                   std::vector<std::string> kw = {}, bool confirm = false, bool demoSafe = true) {
        Command c; c.id = id; c.title = title; c.category = cat;
        c.keywords = std::move(kw); c.requiresConfirmation = confirm; c.demoSafe = demoSafe;
        p.registerCommand(std::move(c));
    };
    add("palette.open", "Open Command Palette", "Workspace", {"commands", "search"});
    add("project.new", "New Project", "Project", {"create", "show"});
    add("project.open", "Open Project", "Project", {"load"});
    add("project.save", "Save Project", "Project", {"write"});
    add("project.save-as", "Save Project As", "Project", {});
    add("layout.save", "Save Workspace Layout", "Layout", {"dock", "panels"});
    add("layout.restore", "Restore Workspace Layout", "Layout", {"dock"});
    add("layout.reset", "Reset Layout to Preset", "Layout", {}, true);
    add("panel.toggle-programmer", "Toggle Programmer Panel", "Layout", {});
    add("panel.toggle-stage", "Toggle Stage 3D Panel", "Layout", {"visualizer"});
    add("playback.go", "GO — Next Cue", "Playback", {"fire", "advance"});
    add("playback.pause", "Pause Playback", "Playback", {"hold"});
    add("playback.back", "Back — Previous Cue", "Playback", {});
    add("playback.blackout", "Blackout (Virtual)", "Playback", {"panic", "dark"}, true);
    add("playback.grand-master", "Grand Master", "Playback", {"gm", "intensity"});
    add("programmer.clear", "Clear Programmer", "Programmer", {"release"});
    add("programmer.store-cue", "Store Cue", "Programmer", {"record"});
    add("programmer.update", "Update Cue", "Programmer", {});
    add("fixtures.patch", "Patch Fixtures", "Fixtures", {"address", "universe"});
    add("fixtures.select-all", "Select All Fixtures", "Fixtures", {});
    add("fixtures.identify", "Identify Selected Fixtures", "Fixtures", {"highlight", "flash"});
    add("effects.open", "Open Effects Engine", "Effects", {"fx", "chase"});
    add("audio.toggle-analysis", "Toggle Audio Analysis", "Audio", {"bpm", "beat"});
    add("ai.director-toggle", "Toggle AI Director (Virtual)", "AI", {"auto", "automatic"});
    add("ai.copilot-ask", "Ask Copilot", "AI", {"help", "assistant"});
    add("ai.teach", "Teach: Rate Last AI Suggestion", "AI", {"feedback"});
    add("output.enable-physical", "Enable Physical Output", "Output",
        {"dmx", "artnet", "sacn"}, true, /*demoSafe=*/false);
    add("settings.open", "Open Settings", "Workspace", {"preferences", "options"});
    add("settings.accessibility", "Accessibility Settings", "Workspace", {"contrast", "font"});
    add("help.shortcuts", "Keyboard Shortcuts Reference", "Help", {"keys"});
    add("help.onboarding", "Re-run Setup Wizard", "Help", {"onboarding", "wizard"});
    return p;
}

// ---------------------------------------------------------------- shortcuts
namespace {
std::string normalizeKey(std::string k) {
    k = trim(k);
    std::string l = lower(k);
    static const std::map<std::string, std::string> aliases = {
        {"esc", "Escape"}, {"escape", "Escape"}, {"return", "Enter"}, {"enter", "Enter"},
        {"del", "Delete"}, {"delete", "Delete"}, {"ins", "Insert"}, {"insert", "Insert"},
        {"pgup", "PageUp"}, {"pageup", "PageUp"}, {"pgdn", "PageDown"}, {"pagedown", "PageDown"},
        {"spacebar", "Space"}, {"space", "Space"}, {"tab", "Tab"}, {"backspace", "Backspace"},
        {"home", "Home"}, {"end", "End"}, {"left", "Left"}, {"right", "Right"},
        {"up", "Up"}, {"down", "Down"}, {"plus", "+"}, {"minus", "-"},
        {"comma", ","}, {"period", "."}, {"slash", "/"}, {"backslash", "\\"},
    };
    auto it = aliases.find(l);
    if (it != aliases.end()) return it->second;
    if (l.size() >= 2 && l[0] == 'f' &&
        std::all_of(l.begin() + 1, l.end(), [](unsigned char c) { return std::isdigit(c); })) {
        int n = std::stoi(l.substr(1));
        if (n >= 1 && n <= 24) return "F" + std::to_string(n);
        return {};
    }
    if (k.size() == 1) {
        char c = k[0];
        if (std::isalpha(static_cast<unsigned char>(c)))
            return std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        return k; // digit or punctuation
    }
    return {};
}
} // namespace

std::optional<KeyChord> KeyChord::parse(const std::string& text, std::string* error) {
    KeyChord chord;
    std::string rest = trim(text);
    if (rest.empty()) { if (error) *error = "empty shortcut"; return std::nullopt; }
    std::size_t start = 0;
    while (true) {
        auto plus = rest.find('+', start);
        // trailing '+' means the key itself is '+': "Ctrl++"
        bool last = plus == std::string::npos || plus == rest.size() - 1;
        std::string token = trim(rest.substr(start, last ? std::string::npos : plus - start));
        if (last) {
            if (token == "+") token = "plus";
            chord.key = normalizeKey(token);
            if (chord.key.empty()) {
                if (error) *error = "unknown key: " + token;
                return std::nullopt;
            }
            break;
        }
        std::string lt = lower(token);
        if (lt == "ctrl" || lt == "control") chord.ctrl = true;
        else if (lt == "alt" || lt == "option") chord.alt = true;
        else if (lt == "shift") chord.shift = true;
        else if (lt == "meta" || lt == "cmd" || lt == "command" || lt == "super" || lt == "win")
            chord.meta = true;
        else {
            if (error) *error = "unknown modifier: " + token;
            return std::nullopt;
        }
        start = plus + 1;
    }
    return chord;
}
std::string KeyChord::toString() const {
    std::string out;
    if (ctrl) out += "Ctrl+";
    if (alt) out += "Alt+";
    if (shift) out += "Shift+";
    if (meta) out += "Meta+";
    out += key;
    return out;
}
bool KeyChord::isReserved() const {
    if (alt && key == "F4") return true;
    if (ctrl && alt && key == "Delete") return true;
    if (meta && (key == "L" || key == "D" || key == "E" || key == "Tab")) return true;
    if (ctrl && alt && key == "F4") return true;
    return false;
}

const char* toString(ShortcutContext c) {
    switch (c) {
    case ShortcutContext::Global: return "global";
    case ShortcutContext::Programmer: return "programmer";
    case ShortcutContext::Live: return "live";
    case ShortcutContext::Stage: return "stage";
    case ShortcutContext::TextInput: return "text-input";
    case ShortcutContext::Dialog: return "dialog";
    }
    return "global";
}
std::optional<ShortcutContext> shortcutContextFromString(const std::string& s) {
    for (int i = 0; i <= static_cast<int>(ShortcutContext::Dialog); ++i) {
        auto c = static_cast<ShortcutContext>(i);
        if (s == toString(c)) return c;
    }
    return std::nullopt;
}

bool ShortcutRegistry::bind(const std::string& commandId, KeyChord chord,
                            ShortcutContext context, bool replace, std::string* error) {
    if (commandId.empty() || chord.empty()) {
        if (error) *error = "binding needs command and key";
        return false;
    }
    if (chord.isReserved()) {
        if (error) *error = "reserved OS shortcut: " + chord.toString();
        return false;
    }
    for (auto& b : bindings) {
        if (b.context == context && b.chord == chord && b.commandId != commandId) {
            if (!replace) {
                if (error)
                    *error = chord.toString() + " already bound to " + b.commandId +
                             " in " + toString(context);
                return false;
            }
            b.commandId = commandId;
            b.userOverride = true;
            return true;
        }
    }
    for (auto& b : bindings) {
        if (b.commandId == commandId && b.context == context) {
            b.chord = chord;
            b.userOverride = true;
            return true;
        }
    }
    bindings.push_back(ShortcutBinding{commandId, chord, context, true});
    return true;
}
bool ShortcutRegistry::unbind(const std::string& commandId, ShortcutContext context) {
    auto before = bindings.size();
    bindings.erase(std::remove_if(bindings.begin(), bindings.end(),
                                   [&](const ShortcutBinding& b) {
                                       return b.commandId == commandId && b.context == context;
                                   }),
                   bindings.end());
    return bindings.size() != before;
}
void ShortcutRegistry::unbindAll(const std::string& commandId) {
    bindings.erase(std::remove_if(bindings.begin(), bindings.end(),
                                   [&](const ShortcutBinding& b) { return b.commandId == commandId; }),
                   bindings.end());
}
std::optional<std::string> ShortcutRegistry::lookup(const KeyChord& chord,
                                                    ShortcutContext context) const {
    for (const auto& b : bindings)
        if (b.context == context && b.chord == chord) return b.commandId;
    return std::nullopt;
}
std::optional<std::string> ShortcutRegistry::resolve(const KeyChord& chord,
                                                     ShortcutContext activeContext) const {
    if (auto hit = lookup(chord, activeContext)) return hit;
    if (activeContext == ShortcutContext::TextInput &&
        !chord.ctrl && !chord.alt && !chord.meta)
        return std::nullopt; // typing must never fire show commands
    if (activeContext != ShortcutContext::Global)
        return lookup(chord, ShortcutContext::Global);
    return std::nullopt;
}
std::vector<ShortcutBinding> ShortcutRegistry::bindingsFor(const std::string& commandId) const {
    std::vector<ShortcutBinding> out;
    for (const auto& b : bindings)
        if (b.commandId == commandId) out.push_back(b);
    return out;
}
std::vector<ShortcutConflict> ShortcutRegistry::conflicts() const {
    std::vector<ShortcutConflict> out;
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        std::vector<std::string> ids{bindings[i].commandId};
        for (std::size_t j = i + 1; j < bindings.size(); ++j)
            if (bindings[j].context == bindings[i].context &&
                bindings[j].chord == bindings[i].chord &&
                std::find(ids.begin(), ids.end(), bindings[j].commandId) == ids.end())
                ids.push_back(bindings[j].commandId);
        if (ids.size() > 1) {
            bool already = false;
            for (const auto& c : out)
                if (c.chord == bindings[i].chord && c.context == bindings[i].context) already = true;
            if (!already) out.push_back(ShortcutConflict{bindings[i].chord, bindings[i].context, ids});
        }
    }
    return out;
}

namespace {
struct SchemeEntry { const char* command; const char* chord; ShortcutContext ctx; };
// Generic ergonomic families (original LUMEN assignments, not copied console syntax).
std::vector<SchemeEntry> schemeEntries(const std::string& scheme) {
    using C = ShortcutContext;
    if (scheme == "theatre")
        return {{"palette.open", "Ctrl+Shift+P", C::Global},
                {"playback.go", "Space", C::Live},
                {"playback.back", "Shift+Space", C::Live},
                {"programmer.clear", "Ctrl+Backspace", C::Programmer},
                {"programmer.store-cue", "Ctrl+S", C::Programmer},
                {"project.save", "Ctrl+Shift+S", C::Global},
                {"fixtures.select-all", "Ctrl+A", C::Programmer},
                {"help.shortcuts", "F1", C::Global}};
    if (scheme == "live")
        return {{"palette.open", "Ctrl+P", C::Global},
                {"playback.go", "Enter", C::Live},
                {"playback.pause", "P", C::Live},
                {"playback.back", "Shift+Enter", C::Live},
                {"playback.blackout", "Ctrl+B", C::Global},
                {"programmer.clear", "Escape", C::Programmer},
                {"programmer.store-cue", "Ctrl+R", C::Programmer},
                {"project.save", "Ctrl+S", C::Global},
                {"help.shortcuts", "F1", C::Global}};
    if (scheme == "pc")
        return {{"palette.open", "Ctrl+Shift+P", C::Global},
                {"project.new", "Ctrl+N", C::Global},
                {"project.open", "Ctrl+O", C::Global},
                {"project.save", "Ctrl+S", C::Global},
                {"playback.go", "F5", C::Live},
                {"playback.pause", "F6", C::Live},
                {"fixtures.select-all", "Ctrl+A", C::Global},
                {"settings.open", "Ctrl+Comma", C::Global},
                {"help.shortcuts", "F1", C::Global}};
    return {{"palette.open", "Ctrl+K", C::Global},
            {"project.new", "Ctrl+N", C::Global},
            {"project.open", "Ctrl+O", C::Global},
            {"project.save", "Ctrl+S", C::Global},
            {"layout.save", "Ctrl+Shift+L", C::Global},
            {"playback.go", "Space", C::Live},
            {"playback.pause", "Shift+Space", C::Live},
            {"playback.back", "Ctrl+Space", C::Live},
            {"playback.blackout", "Ctrl+Shift+B", C::Global},
            {"programmer.clear", "Escape", C::Programmer},
            {"programmer.store-cue", "Ctrl+Enter", C::Programmer},
            {"fixtures.select-all", "Ctrl+A", C::Programmer},
            {"ai.copilot-ask", "Ctrl+J", C::Global},
            {"settings.open", "Ctrl+Comma", C::Global},
            {"help.shortcuts", "F1", C::Global}};
}
} // namespace

void ShortcutRegistry::applyScheme(const std::string& schemeId) {
    scheme = schemeId;
    std::vector<ShortcutBinding> kept;
    for (const auto& b : bindings) if (b.userOverride) kept.push_back(b);
    bindings = kept;
    for (const auto& e : schemeEntries(schemeId)) {
        auto chord = KeyChord::parse(e.chord);
        if (!chord) continue;
        // user override for same command+context wins over scheme default
        bool overridden = false;
        for (const auto& b : bindings)
            if (b.commandId == e.command && b.context == e.ctx) overridden = true;
        // also skip if a user override grabbed this chord in this context
        if (!overridden && lookup(*chord, e.ctx)) overridden = true;
        if (!overridden)
            bindings.push_back(ShortcutBinding{e.command, *chord, e.ctx, false});
    }
}
void ShortcutRegistry::resetToScheme() {
    bindings.clear();
    applyScheme(scheme);
}
ShortcutRegistry makeDefaultShortcuts(const std::string& scheme) {
    ShortcutRegistry r;
    r.applyScheme(scheme);
    return r;
}

std::string ShortcutRegistry::toJson() const {
    Value::Object o;
    o.emplace_back("scheme", Value(scheme));
    Value::Array arr;
    for (const auto& b : bindings) {
        Value::Object bo;
        bo.emplace_back("commandId", Value(b.commandId));
        bo.emplace_back("chord", Value(b.chord.toString()));
        bo.emplace_back("context", Value(toString(b.context)));
        bo.emplace_back("userOverride", Value(b.userOverride));
        arr.push_back(Value(std::move(bo)));
    }
    o.emplace_back("bindings", Value(std::move(arr)));
    return Value(std::move(o)).dump(true);
}
ShortcutRegistry ShortcutRegistry::fromJson(const std::string& text, std::string* error) {
    auto parsed = lumen::core::json::parse(text);
    ShortcutRegistry r;
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = parsed.ok ? "shortcuts JSON is not an object" : parsed.error;
        return makeDefaultShortcuts();
    }
    const Value& o = parsed.value;
    r.scheme = getS(o, "scheme", "lumen");
    if (const Value* v = get(o, "bindings"); v && v->isArray()) {
        for (const auto& e : v->asArray()) {
            if (!e.isObject()) continue;
            auto chord = KeyChord::parse(getS(e, "chord"));
            auto ctx = shortcutContextFromString(getS(e, "context", "global"));
            std::string cmd = getS(e, "commandId");
            if (!chord || !ctx || cmd.empty() || chord->isReserved()) continue;
            // raw insert (not bind) so conflicts in file surface via conflicts()
            r.bindings.push_back(ShortcutBinding{cmd, *chord, *ctx, getB(e, "userOverride")});
        }
    }
    if (r.bindings.empty()) r.applyScheme(r.scheme);
    return r;
}

} // namespace lumen::workspace
