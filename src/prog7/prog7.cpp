// LUMEN prog7 — see include/lumen/prog7/prog7.hpp. Demo/virtual only.
#include "lumen/prog7/prog7.hpp"

#include <iterator>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <utility>

namespace lumen::prog7 {
namespace {

std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
std::string trimCopy(const std::string& s) { return trim(s); }
std::string lowerTrim(const std::string& s) {
    std::string out = trim(s);
    for (char& c : out)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool containsCi(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    return lowerTrim(haystack).find(lowerTrim(needle)) != std::string::npos;
}
bool finite(double v) { return std::isfinite(v); }
double clampTimePos(double v) {  // chase/recorder clock: >= 0, NaN -> 0
    return finite(v) ? std::max(0.0, v) : 0.0;
}
std::vector<FixtureId> dedupeValid(const std::vector<FixtureId>& in) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : in)
        if (prog2::validFixture(id) && seen.insert(id).second) out.push_back(id);
    return out;
}
void pruneEmptyValues(ValueMap& values) {
    for (auto it = values.begin(); it != values.end();)
        it = it->second.empty() ? values.erase(it) : std::next(it);
}
void pruneEmptyEntries(EntryMap& entries) {
    for (auto it = entries.begin(); it != entries.end();)
        it = it->second.empty() ? entries.erase(it) : std::next(it);
}
void sanitiseState(prog2::ProgrammerState& state) {
    EntryMap clean;
    for (const auto& [id, attrs] : state.entries) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, entry] : attrs) {
            std::string a = prog2::normalizeAttr(attr);
            if (a.empty()) continue;
            prog2::AttrEntry e = entry;
            e.value = prog2::clamp01(e.value);
            e.fade = prog2::clampTime(e.fade);
            e.delay = prog2::clampTime(e.delay);
            clean[id][a] = e;
        }
    }
    state.entries = std::move(clean);
    Selection sel;
    sel.set(dedupeValid(state.selection.ids()));
    state.selection = sel;
}
ValueMap activeValuesOf(const prog2::ProgrammerState& state) {
    ValueMap out;
    for (const auto& [id, attrs] : state.entries)
        for (const auto& [attr, entry] : attrs)
            if (entry.active) out[id][attr] = entry.value;
    return out;
}
std::size_t countValues(const ValueMap& values) {
    std::size_t n = 0;
    for (const auto& [id, attrs] : values) {
        (void)id;
        n += attrs.size();
    }
    return n;
}
std::optional<double> lookup(const ValueMap& values, FixtureId id,
                             const std::string& attr) {
    auto fi = values.find(id);
    if (fi == values.end()) return std::nullopt;
    auto ai = fi->second.find(attr);
    if (ai == fi->second.end()) return std::nullopt;
    return ai->second;
}
bool nearEqual(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
std::string fmtNum(double v) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.4g", v);
    return buf;
}

} // namespace

// ============================================================ timecode
bool Timecode::valid() const {
    return fps >= 1 && fps <= 120 && hours >= 0 && hours < 24 &&
           minutes >= 0 && minutes < 60 && seconds >= 0 && seconds < 60 &&
           frames >= 0 && frames < fps;
}
double Timecode::toSeconds() const {
    if (!valid()) return 0.0;
    return hours * 3600.0 + minutes * 60.0 + seconds +
           static_cast<double>(frames) / fps;
}
std::string Timecode::format() const {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d:%02d", hours, minutes,
                  seconds, frames);
    return buf;
}
std::optional<Timecode> timecodeFromSeconds(double seconds, int fps) {
    if (!finite(seconds) || seconds < 0.0 || fps < 1 || fps > 120)
        return std::nullopt;
    double wrapped = std::fmod(seconds, 86400.0);
    long long totalFrames =
        static_cast<long long>(std::llround(wrapped * fps));
    if (totalFrames >= 86400LL * fps) totalFrames = 0;  // rounded over 24h
    Timecode tc;
    tc.fps = fps;
    tc.frames = static_cast<int>(totalFrames % fps);
    long long totalSeconds = totalFrames / fps;
    tc.seconds = static_cast<int>(totalSeconds % 60);
    tc.minutes = static_cast<int>((totalSeconds / 60) % 60);
    tc.hours = static_cast<int>(totalSeconds / 3600);
    return tc;
}
std::optional<Timecode> parseTimecode(const std::string& text, int fps) {
    if (fps < 1 || fps > 120) return std::nullopt;
    std::string s = trim(text);
    if (s.empty()) return std::nullopt;
    if (s.find(':') == std::string::npos) {  // plain decimal seconds
        char* end = nullptr;
        double value = std::strtod(s.c_str(), &end);
        if (end == s.c_str() || *end != '\0') return std::nullopt;
        return timecodeFromSeconds(value, fps);
    }
    std::vector<int> parts;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        std::size_t colon = s.find(':', pos);
        std::string part = s.substr(
            pos, colon == std::string::npos ? std::string::npos : colon - pos);
        if (part.empty() || part.size() > 2) return std::nullopt;
        for (char c : part)
            if (!std::isdigit(static_cast<unsigned char>(c)))
                return std::nullopt;
        parts.push_back(std::stoi(part));
        if (colon == std::string::npos) break;
        pos = colon + 1;
    }
    if (parts.size() < 2 || parts.size() > 4) return std::nullopt;
    Timecode tc;
    tc.fps = fps;
    tc.frames = parts.back();
    tc.seconds = parts[parts.size() - 2];
    if (parts.size() >= 3) tc.minutes = parts[parts.size() - 3];
    if (parts.size() == 4) tc.hours = parts[0];
    if (!tc.valid()) return std::nullopt;
    return tc;
}

std::string triggerActionName(TriggerAction a) {
    switch (a) {
        case TriggerAction::Cue: return "cue";
        case TriggerAction::Look: return "look";
        case TriggerAction::Macro: return "macro";
        case TriggerAction::Blackout: return "blackout";
    }
    return "cue";
}
std::optional<TriggerAction> triggerActionFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    if (n == "cue") return TriggerAction::Cue;
    if (n == "look") return TriggerAction::Look;
    if (n == "macro") return TriggerAction::Macro;
    if (n == "blackout") return TriggerAction::Blackout;
    return std::nullopt;
}

namespace {
TriggerEvent sanitiseTrigger(TriggerEvent e) {
    e.name = trim(e.name);
    e.atSeconds = clampTimePos(e.atSeconds);
    if (auto cue = prog6::sanitiseCueNumber(e.cueNumber))
        e.cueNumber = *cue;
    else if (e.action == TriggerAction::Cue)
        e.cueNumber = 0.0;
    return e;
}
bool triggerOrder(const TriggerEvent& a, const TriggerEvent& b) {
    if (!nearEqual(a.atSeconds, b.atSeconds))
        return a.atSeconds < b.atSeconds;
    return a.id < b.id;
}
} // namespace

TriggerEvent* TriggerList::findMut(int id) {
    auto it = events_.find(id);
    return it == events_.end() ? nullptr : &it->second;
}
bool TriggerList::add(TriggerEvent event, bool replace) {
    event = sanitiseTrigger(std::move(event));
    if (event.id <= 0) return false;
    if (!replace && events_.count(event.id) > 0) return false;
    if (!event.name.empty())
        for (const auto& [id, other] : events_)
            if (id != event.id && lowerTrim(other.name) == lowerTrim(event.name))
                return false;
    events_[event.id] = std::move(event);
    return true;
}
bool TriggerList::remove(int id) { return events_.erase(id) > 0; }
bool TriggerList::rename(int id, std::string name) {
    TriggerEvent* e = findMut(id);
    if (!e) return false;
    std::string clean = trim(name);
    if (!clean.empty())
        for (const auto& [otherId, other] : events_)
            if (otherId != id && lowerTrim(other.name) == lowerTrim(clean))
                return false;
    e->name = std::move(clean);
    return true;
}
bool TriggerList::setEnabled(int id, bool enabled) {
    TriggerEvent* e = findMut(id);
    if (!e) return false;
    e->enabled = enabled;
    return true;
}
bool TriggerList::setTime(int id, double atSeconds) {
    TriggerEvent* e = findMut(id);
    if (!e || !finite(atSeconds) || atSeconds < 0.0) return false;
    e->atSeconds = atSeconds;
    return true;
}
const TriggerEvent* TriggerList::find(int id) const {
    auto it = events_.find(id);
    return it == events_.end() ? nullptr : &it->second;
}
const TriggerEvent* TriggerList::findByName(const std::string& name) const {
    for (const auto& [id, e] : events_) {
        (void)id;
        if (!e.name.empty() && lowerTrim(e.name) == lowerTrim(name)) return &e;
    }
    return nullptr;
}
std::vector<TriggerEvent> TriggerList::list() const {
    std::vector<TriggerEvent> out;
    for (const auto& [id, e] : events_) {
        (void)id;
        out.push_back(e);
    }
    std::sort(out.begin(), out.end(), triggerOrder);
    return out;
}
std::vector<TriggerEvent> TriggerList::search(const std::string& needle) const {
    std::vector<TriggerEvent> out;
    for (const TriggerEvent& e : list())
        if (containsCi(e.name, needle) || containsCi(e.notes, needle) ||
            containsCi(triggerActionName(e.action), needle))
            out.push_back(e);
    return out;
}
std::optional<int> TriggerList::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < 1000000; ++id)
        if (events_.count(id) == 0) return id;
    return std::nullopt;
}
std::optional<Timecode> TriggerList::timecodeOf(int id) const {
    const TriggerEvent* e = find(id);
    if (!e) return std::nullopt;
    return timecodeFromSeconds(e->atSeconds, fps);
}
std::optional<TriggerEvent> TriggerList::nextAfter(
    double time, bool includeDisabled) const {
    for (const TriggerEvent& e : list())
        if ((includeDisabled || e.enabled) && e.atSeconds > time + 1e-9)
            return e;
    return std::nullopt;
}
std::optional<TriggerEvent> TriggerList::previousBefore(
    double time, bool includeDisabled) const {
    std::optional<TriggerEvent> best;
    for (const TriggerEvent& e : list())
        if ((includeDisabled || e.enabled) && e.atSeconds < time - 1e-9)
            best = e;
    return best;
}
std::vector<TriggerEvent> TriggerList::between(double from, double to,
                                               bool includeDisabled) const {
    std::vector<TriggerEvent> out;
    if (!(to > from)) return out;
    for (const TriggerEvent& e : list())
        if ((includeDisabled || e.enabled) && e.atSeconds > from + 1e-9 &&
            e.atSeconds <= to + 1e-9)
            out.push_back(e);
    return out;
}
std::vector<TriggerEvent> TriggerList::crossed(double prev, double now,
                                               double loopDuration,
                                               bool includeDisabled) const {
    if (!finite(prev) || !finite(now)) return {};
    if (now >= prev) return between(prev, now, includeDisabled);
    if (!(loopDuration > 0.0)) return {};  // seek back: nothing fires
    std::vector<TriggerEvent> out;
    for (const TriggerEvent& e : list())
        if ((includeDisabled || e.enabled) && e.atSeconds > prev + 1e-9 &&
            e.atSeconds < loopDuration - 1e-9)
            out.push_back(e);
    for (const TriggerEvent& e : list())
        if ((includeDisabled || e.enabled) && e.atSeconds <= now + 1e-9)
            out.push_back(e);
    return out;
}
bool TriggerList::shiftAll(double deltaSeconds) {
    if (!finite(deltaSeconds)) return false;
    for (const auto& [id, e] : events_) {
        (void)id;
        if (e.atSeconds + deltaSeconds < 0.0) return false;
    }
    for (auto& [id, e] : events_) {
        (void)id;
        e.atSeconds += deltaSeconds;
    }
    return true;
}
bool TriggerList::scaleAll(double factor) {
    if (!finite(factor) || factor <= 0.0) return false;
    for (auto& [id, e] : events_) {
        (void)id;
        e.atSeconds *= factor;
    }
    return true;
}
std::vector<std::string> TriggerList::validate(
    const prog6::CueSheet* cues, const prog6::LookBook* looks,
    const MacroBook* macros, double loopDuration) const {
    std::vector<std::string> problems;
    std::vector<TriggerEvent> all = list();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const TriggerEvent& e = all[i];
        std::string who = "trigger " + std::to_string(e.id);
        if (e.action == TriggerAction::Cue) {
            if (!prog6::sanitiseCueNumber(e.cueNumber))
                problems.push_back(who + " has no valid cue number");
            else if (cues && !cues->find(e.cueNumber))
                problems.push_back(who + " references missing cue " +
                                   fmtNum(e.cueNumber));
        }
        if (e.action == TriggerAction::Look && looks &&
            !looks->find(e.targetId))
            problems.push_back(who + " references missing look " +
                               std::to_string(e.targetId));
        if (e.action == TriggerAction::Macro && macros &&
            !macros->find(e.targetId))
            problems.push_back(who + " references missing macro " +
                               std::to_string(e.targetId));
        if (loopDuration > 0.0 && e.atSeconds >= loopDuration)
            problems.push_back(who + " sits past the loop duration");
        for (std::size_t j = i + 1; j < all.size(); ++j) {
            if (!nearEqual(all[j].atSeconds, e.atSeconds)) break;
            if (e.enabled && all[j].enabled &&
                (e.action != all[j].action ||
                 e.cueNumber != all[j].cueNumber ||
                 e.targetId != all[j].targetId))
                problems.push_back(
                    "triggers " + std::to_string(e.id) + " and " +
                    std::to_string(all[j].id) +
                    " share a timecode but do different things");
        }
    }
    return problems;
}

// ================================================================ macros
std::string macroStepKindName(MacroStepKind k) {
    switch (k) {
        case MacroStepKind::Select: return "select";
        case MacroStepKind::SetAttribute: return "set";
        case MacroStepKind::AdjustAttribute: return "adjust";
        case MacroStepKind::ClearValues: return "clear-values";
        case MacroStepKind::ClearSelection: return "clear-selection";
        case MacroStepKind::ApplyCue: return "apply-cue";
        case MacroStepKind::ApplyLook: return "apply-look";
        case MacroStepKind::CallMacro: return "call";
        case MacroStepKind::Wait: return "wait";
        case MacroStepKind::ParkSelection: return "park-selection";
        case MacroStepKind::UnparkSelection: return "unpark-selection";
        case MacroStepKind::Comment: return "comment";
    }
    return "comment";
}
std::optional<MacroStepKind> macroStepKindFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    for (MacroStepKind k :
         {MacroStepKind::Select, MacroStepKind::SetAttribute,
          MacroStepKind::AdjustAttribute, MacroStepKind::ClearValues,
          MacroStepKind::ClearSelection, MacroStepKind::ApplyCue,
          MacroStepKind::ApplyLook, MacroStepKind::CallMacro,
          MacroStepKind::Wait, MacroStepKind::ParkSelection,
          MacroStepKind::UnparkSelection, MacroStepKind::Comment})
        if (macroStepKindName(k) == n) return k;
    return std::nullopt;
}

MacroStep MacroStep::select(std::vector<FixtureId> fixtures) {
    MacroStep s;
    s.kind = MacroStepKind::Select;
    s.fixtures = std::move(fixtures);
    return s;
}
MacroStep MacroStep::set(std::string attribute, double value,
                         std::vector<FixtureId> fixtures) {
    MacroStep s;
    s.kind = MacroStepKind::SetAttribute;
    s.attribute = std::move(attribute);
    s.value = value;
    s.fixtures = std::move(fixtures);
    return s;
}
MacroStep MacroStep::setVar(std::string attribute, std::string variable,
                            std::vector<FixtureId> fixtures) {
    MacroStep s = set(std::move(attribute), 0.0, std::move(fixtures));
    s.variable = std::move(variable);
    return s;
}
MacroStep MacroStep::adjust(std::string attribute, double delta,
                            std::vector<FixtureId> fixtures) {
    MacroStep s;
    s.kind = MacroStepKind::AdjustAttribute;
    s.attribute = std::move(attribute);
    s.value = delta;
    s.fixtures = std::move(fixtures);
    return s;
}
MacroStep MacroStep::clearValues(std::vector<FixtureId> fixtures) {
    MacroStep s;
    s.kind = MacroStepKind::ClearValues;
    s.fixtures = std::move(fixtures);
    return s;
}
MacroStep MacroStep::applyCue(double cueNumber, bool merge) {
    MacroStep s;
    s.kind = MacroStepKind::ApplyCue;
    s.cueNumber = cueNumber;
    s.merge = merge;
    return s;
}
MacroStep MacroStep::applyLook(int lookId, bool merge) {
    MacroStep s;
    s.kind = MacroStepKind::ApplyLook;
    s.targetId = lookId;
    s.merge = merge;
    return s;
}
MacroStep MacroStep::call(int macroId) {
    MacroStep s;
    s.kind = MacroStepKind::CallMacro;
    s.targetId = macroId;
    return s;
}
MacroStep MacroStep::wait(double seconds) {
    MacroStep s;
    s.kind = MacroStepKind::Wait;
    s.waitSeconds = seconds;
    return s;
}
MacroStep MacroStep::comment(std::string text) {
    MacroStep s;
    s.kind = MacroStepKind::Comment;
    s.text = std::move(text);
    return s;
}

namespace {
MacroStep sanitiseStep(MacroStep s) {
    s.fixtures = dedupeValid(s.fixtures);
    s.attribute = prog2::normalizeAttr(s.attribute);
    s.variable = trim(s.variable);
    s.value = finite(s.value) ? s.value : 0.0;
    s.fade = prog2::clampTime(s.fade);
    s.delay = prog2::clampTime(s.delay);
    s.waitSeconds = clampTimePos(s.waitSeconds);
    if (auto cue = prog6::sanitiseCueNumber(s.cueNumber))
        s.cueNumber = *cue;
    return s;
}
Macro sanitiseMacro(Macro m) {
    m.name = trim(m.name);
    for (MacroStep& s : m.steps) s = sanitiseStep(std::move(s));
    std::map<std::string, double> vars;
    for (const auto& [name, value] : m.variables) {
        std::string clean = trim(name);
        if (!clean.empty()) vars[clean] = finite(value) ? value : 0.0;
    }
    m.variables = std::move(vars);
    return m;
}
} // namespace

Macro* MacroBook::findMut(int id) {
    auto it = macros_.find(id);
    return it == macros_.end() ? nullptr : &it->second;
}
bool MacroBook::add(Macro macro, bool replace, bool force) {
    macro = sanitiseMacro(std::move(macro));
    if (macro.id <= 0 || macro.name.empty()) return false;
    auto existing = macros_.find(macro.id);
    if (existing != macros_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
        macro.revision = existing->second.revision + 1;
    }
    for (const auto& [id, other] : macros_)
        if (id != macro.id && lowerTrim(other.name) == lowerTrim(macro.name))
            return false;
    macros_[macro.id] = std::move(macro);
    return true;
}
bool MacroBook::remove(int id, bool force) {
    auto it = macros_.find(id);
    if (it == macros_.end() || (it->second.locked && !force)) return false;
    macros_.erase(it);
    return true;
}
bool MacroBook::rename(int id, std::string name) {
    Macro* m = findMut(id);
    std::string clean = trim(name);
    if (!m || clean.empty()) return false;
    for (const auto& [otherId, other] : macros_)
        if (otherId != id && lowerTrim(other.name) == lowerTrim(clean))
            return false;
    m->name = std::move(clean);
    ++m->revision;
    return true;
}
bool MacroBook::setLocked(int id, bool locked) {
    Macro* m = findMut(id);
    if (!m) return false;
    m->locked = locked;
    return true;
}
bool MacroBook::appendStep(int id, MacroStep step) {
    Macro* m = findMut(id);
    if (!m || m->locked) return false;
    m->steps.push_back(sanitiseStep(std::move(step)));
    ++m->revision;
    return true;
}
bool MacroBook::removeStep(int id, std::size_t index) {
    Macro* m = findMut(id);
    if (!m || m->locked || index >= m->steps.size()) return false;
    m->steps.erase(m->steps.begin() + static_cast<std::ptrdiff_t>(index));
    ++m->revision;
    return true;
}
bool MacroBook::setVariable(int id, std::string name, double value) {
    Macro* m = findMut(id);
    std::string clean = trim(name);
    if (!m || m->locked || clean.empty() || !finite(value)) return false;
    m->variables[clean] = value;
    ++m->revision;
    return true;
}
const Macro* MacroBook::find(int id) const {
    auto it = macros_.find(id);
    return it == macros_.end() ? nullptr : &it->second;
}
const Macro* MacroBook::findByName(const std::string& name) const {
    for (const auto& [id, m] : macros_) {
        (void)id;
        if (lowerTrim(m.name) == lowerTrim(name)) return &m;
    }
    return nullptr;
}
std::vector<Macro> MacroBook::list() const {
    std::vector<Macro> out;
    for (const auto& [id, m] : macros_) {
        (void)id;
        out.push_back(m);
    }
    return out;
}
std::vector<Macro> MacroBook::search(const std::string& needle) const {
    std::vector<Macro> out;
    for (const Macro& m : list())
        if (containsCi(m.name, needle) || containsCi(m.description, needle))
            out.push_back(m);
    return out;
}
std::optional<int> MacroBook::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < 1000000; ++id)
        if (macros_.count(id) == 0) return id;
    return std::nullopt;
}
std::set<int> MacroBook::dependencies(int id) const {
    std::set<int> out;
    std::vector<int> stack{id};
    std::set<int> visited;
    while (!stack.empty()) {
        int current = stack.back();
        stack.pop_back();
        if (!visited.insert(current).second) continue;
        const Macro* m = find(current);
        if (!m) continue;
        for (const MacroStep& s : m->steps)
            if (s.kind == MacroStepKind::CallMacro) {
                out.insert(s.targetId);
                stack.push_back(s.targetId);
            }
    }
    return out;
}
std::optional<std::vector<MacroStep>> MacroBook::expand(
    int id, std::size_t maxDepth) const {
    std::vector<MacroStep> out;
    std::function<bool(int, std::size_t, std::set<int>&)> walk =
        [&](int macroId, std::size_t depth, std::set<int>& path) -> bool {
        const Macro* m = find(macroId);
        if (!m || depth > maxDepth || path.count(macroId) > 0) return false;
        path.insert(macroId);
        for (const MacroStep& s : m->steps) {
            if (s.kind == MacroStepKind::CallMacro) {
                if (!walk(s.targetId, depth + 1, path)) return false;
            } else {
                out.push_back(s);
            }
        }
        path.erase(macroId);
        return true;
    };
    std::set<int> path;
    if (!walk(id, 0, path)) return std::nullopt;
    return out;
}
std::vector<std::string> MacroBook::validate(
    const prog6::CueSheet* cues, const prog6::LookBook* looks) const {
    std::vector<std::string> problems;
    for (const auto& [id, m] : macros_) {
        std::string who = "macro " + std::to_string(id) + " '" + m.name + "'";
        if (m.steps.empty()) problems.push_back(who + " has no steps");
        std::set<std::string> defaulted;
        for (const auto& [name, value] : m.variables) {
            (void)value;
            defaulted.insert(name);
        }
        for (int dep : dependencies(id))
            if (!find(dep))
                problems.push_back(who + " calls missing macro " +
                                   std::to_string(dep));
            else if (dep == id)
                problems.push_back(who + " calls itself (cycle)");
        for (const MacroStep& s : m.steps) {
            switch (s.kind) {
                case MacroStepKind::SetAttribute:
                case MacroStepKind::AdjustAttribute:
                    if (s.attribute.empty())
                        problems.push_back(who + " has a " +
                                           macroStepKindName(s.kind) +
                                           " step with no attribute");
                    if (!s.variable.empty() &&
                        defaulted.count(s.variable) == 0)
                        problems.push_back(who + " uses variable '" +
                                           s.variable +
                                           "' with no default");
                    break;
                case MacroStepKind::ApplyCue:
                    if (!prog6::sanitiseCueNumber(s.cueNumber))
                        problems.push_back(who +
                                           " applies an invalid cue number");
                    else if (cues && !cues->find(s.cueNumber))
                        problems.push_back(who + " applies missing cue " +
                                           fmtNum(s.cueNumber));
                    break;
                case MacroStepKind::ApplyLook:
                    if (looks && !looks->find(s.targetId))
                        problems.push_back(who + " applies missing look " +
                                           std::to_string(s.targetId));
                    break;
                default:
                    break;
            }
        }
    }
    return problems;
}

MacroRunReport MacroBook::execute(
    prog6::Prog6Desk& desk, int id,
    const std::map<std::string, double>& variables, bool atomic) const {
    MacroRunReport report;
    const Macro* top = find(id);
    if (!top) {
        report.message = "unknown macro " + std::to_string(id);
        return report;
    }
    auto expanded = expand(id);
    if (!expanded) {
        report.message = "macro expansion failed (cycle, depth or missing "
                         "call)";
        return report;
    }
    // Variable scope: run-time > called macros' defaults > top default.
    std::map<std::string, double> scope = top->variables;
    for (int dep : dependencies(id))
        if (const Macro* m = find(dep))
            for (const auto& [name, value] : m->variables) scope[name] = value;
    for (const auto& [name, value] : variables) scope[trim(name)] = value;

    std::optional<prog6::Prog6Desk> snapshot;
    if (atomic) snapshot = desk;
    prog2::ProgrammerDesk& d = desk.prog5.prog4.prog3.desk;

    auto fail = [&](std::string message) {
        if (snapshot) desk = *snapshot;
        report.ok = false;
        report.message = std::move(message);
        return report;
    };

    for (const MacroStep& step : *expanded) {
        ++report.stepsRun;
        std::string line = macroStepKindName(step.kind);
        switch (step.kind) {
            case MacroStepKind::Comment:
                line += " " + step.text;
                break;
            case MacroStepKind::Wait:
                report.waitSeconds += step.waitSeconds;
                line += " " + fmtNum(step.waitSeconds) + "s (simulated)";
                break;
            case MacroStepKind::Select: {
                prog2::ProgrammerState state =
                    d.activeProgrammer().state();
                state.selection.set(step.fixtures);
                d.activeProgrammer().restore(std::move(state));
                line += " " + std::to_string(step.fixtures.size()) +
                        " fixture(s)";
                break;
            }
            case MacroStepKind::ClearSelection: {
                prog2::ProgrammerState state =
                    d.activeProgrammer().state();
                state.selection.clear();
                d.activeProgrammer().restore(std::move(state));
                break;
            }
            case MacroStepKind::SetAttribute:
            case MacroStepKind::AdjustAttribute: {
                if (step.attribute.empty())
                    return fail("set/adjust step with no attribute");
                double amount = step.value;
                if (!step.variable.empty()) {
                    auto it = scope.find(step.variable);
                    if (it == scope.end())
                        return fail("unknown variable '" + step.variable +
                                    "'");
                    amount = it->second;
                }
                prog2::ProgrammerState state =
                    d.activeProgrammer().state();
                std::vector<FixtureId> targets = step.fixtures.empty()
                                                     ? state.selection.ids()
                                                     : step.fixtures;
                for (FixtureId fixture : targets) {
                    if (d.park.isParked(fixture, step.attribute)) {
                        ++report.skippedParked;
                        continue;
                    }
                    prog2::AttrEntry& entry =
                        state.entries[fixture][step.attribute];
                    double current = entry.value;
                    entry.value = prog2::clamp01(
                        step.kind == MacroStepKind::SetAttribute
                            ? amount
                            : current + amount);
                    if (step.fade > 0.0) entry.fade = step.fade;
                    if (step.delay > 0.0) entry.delay = step.delay;
                    entry.active = true;
                    ++report.valuesApplied;
                }
                pruneEmptyEntries(state.entries);
                d.activeProgrammer().restore(std::move(state));
                line += " " + step.attribute + " " + fmtNum(amount);
                break;
            }
            case MacroStepKind::ClearValues: {
                prog2::ProgrammerState state =
                    d.activeProgrammer().state();
                if (step.fixtures.empty()) {
                    report.valuesApplied +=
                        countValues(activeValuesOf(state));
                    state.entries.clear();
                } else {
                    for (FixtureId fixture : step.fixtures) {
                        auto it = state.entries.find(fixture);
                        if (it != state.entries.end()) {
                            report.valuesApplied += it->second.size();
                            state.entries.erase(it);
                        }
                    }
                }
                d.activeProgrammer().restore(std::move(state));
                break;
            }
            case MacroStepKind::ApplyCue: {
                if (!desk.cues.find(step.cueNumber))
                    return fail("apply-cue: missing cue " +
                                fmtNum(step.cueNumber));
                EditReport rep =
                    desk.cues.applyToDesk(d, step.cueNumber, step.merge);
                report.valuesApplied += rep.applied;
                report.skippedParked += rep.skippedParked;
                line += " " + fmtNum(step.cueNumber);
                break;
            }
            case MacroStepKind::ApplyLook: {
                if (!desk.looks.find(step.targetId))
                    return fail("apply-look: missing look " +
                                std::to_string(step.targetId));
                BatchReport rep =
                    desk.looks.applyTo(d, step.targetId, step.merge);
                if (!rep.ok) return fail("apply-look: " + rep.message);
                report.valuesApplied += rep.affected;
                report.skippedParked += rep.skipped;
                line += " " + std::to_string(step.targetId);
                break;
            }
            case MacroStepKind::ParkSelection:
                report.valuesApplied += d.parkSelection();
                break;
            case MacroStepKind::UnparkSelection:
                report.valuesApplied += d.unparkSelection();
                break;
            case MacroStepKind::CallMacro:
                return fail("unexpanded call step");  // expand() flattens
        }
        report.log.push_back(std::move(line));
    }
    report.ok = true;
    report.message = "macro '" + top->name + "' ran " +
                     std::to_string(report.stepsRun) + " step(s)";
    return report;
}

// ============================================================ interlocks
std::string interlockKindName(InterlockKind k) {
    switch (k) {
        case InterlockKind::ValueCap: return "value-cap";
        case InterlockKind::ValueFloor: return "value-floor";
        case InterlockKind::RateLimit: return "rate-limit";
        case InterlockKind::ConditionalCap: return "conditional-cap";
        case InterlockKind::SumBudget: return "sum-budget";
    }
    return "value-cap";
}
std::optional<InterlockKind> interlockKindFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    for (InterlockKind k :
         {InterlockKind::ValueCap, InterlockKind::ValueFloor,
          InterlockKind::RateLimit, InterlockKind::ConditionalCap,
          InterlockKind::SumBudget})
        if (interlockKindName(k) == n) return k;
    return std::nullopt;
}

namespace {
InterlockRule sanitiseRule(InterlockRule r) {
    r.name = trim(r.name);
    r.fixtures = dedupeValid(r.fixtures);
    r.attribute = prog2::normalizeAttr(r.attribute);
    r.conditionAttribute = prog2::normalizeAttr(r.conditionAttribute);
    r.limit = finite(r.limit) ? std::max(0.0, r.limit) : 0.0;
    if (r.kind != InterlockKind::RateLimit &&
        r.kind != InterlockKind::SumBudget)
        r.limit = prog2::clamp01(r.limit);
    r.conditionThreshold = prog2::clamp01(r.conditionThreshold);
    return r;
}
// Fixtures a rule applies to within a value map (present keys only).
std::vector<FixtureId> ruleFixtures(const InterlockRule& rule,
                                    const ValueMap& values) {
    std::vector<FixtureId> out;
    if (rule.fixtures.empty()) {
        for (const auto& [id, attrs] : values)
            if (attrs.count(rule.attribute) > 0) out.push_back(id);
    } else {
        for (FixtureId id : rule.fixtures)
            if (lookup(values, id, rule.attribute)) out.push_back(id);
    }
    return out;
}
} // namespace

InterlockRule* InterlockBook::findMut(int id) {
    auto it = rules_.find(id);
    return it == rules_.end() ? nullptr : &it->second;
}
bool InterlockBook::add(InterlockRule rule, bool replace) {
    rule = sanitiseRule(std::move(rule));
    if (rule.id <= 0 || rule.attribute.empty()) return false;
    if (rule.kind == InterlockKind::ConditionalCap &&
        rule.conditionAttribute.empty())
        return false;
    if (!replace && rules_.count(rule.id) > 0) return false;
    rules_[rule.id] = std::move(rule);
    return true;
}
bool InterlockBook::remove(int id) { return rules_.erase(id) > 0; }
bool InterlockBook::setEnabled(int id, bool enabled) {
    InterlockRule* r = findMut(id);
    if (!r) return false;
    r->enabled = enabled;
    return true;
}
bool InterlockBook::setLimit(int id, double limit) {
    InterlockRule* r = findMut(id);
    if (!r || !finite(limit)) return false;
    InterlockRule copy = *r;
    copy.limit = limit;
    r->limit = sanitiseRule(copy).limit;
    return true;
}
const InterlockRule* InterlockBook::find(int id) const {
    auto it = rules_.find(id);
    return it == rules_.end() ? nullptr : &it->second;
}
std::vector<InterlockRule> InterlockBook::list() const {
    std::vector<InterlockRule> out;
    for (const auto& [id, r] : rules_) {
        (void)id;
        out.push_back(r);
    }
    return out;
}
std::optional<int> InterlockBook::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < 1000000; ++id)
        if (rules_.count(id) == 0) return id;
    return std::nullopt;
}

std::vector<InterlockViolation> InterlockBook::evaluate(
    const ValueMap& values, const ValueMap& previous,
    double dtSeconds) const {
    std::vector<InterlockViolation> out;
    for (const auto& [id, rule] : rules_) {
        (void)id;
        if (!rule.enabled) continue;
        auto addViolation = [&](FixtureId fixture, double actual,
                                double limit, std::string message) {
            InterlockViolation v;
            v.ruleId = rule.id;
            v.fixture = fixture;
            v.attribute = rule.attribute;
            v.actual = actual;
            v.limit = limit;
            v.message = std::move(message);
            out.push_back(std::move(v));
        };
        if (rule.kind == InterlockKind::SumBudget) {
            double sum = 0.0;
            for (FixtureId fixture : ruleFixtures(rule, values))
                sum += *lookup(values, fixture, rule.attribute);
            if (sum > rule.limit + 1e-9)
                addViolation(0, sum, rule.limit,
                             "sum of '" + rule.attribute + "' is " +
                                 fmtNum(sum) + " over budget " +
                                 fmtNum(rule.limit));
            continue;
        }
        for (FixtureId fixture : ruleFixtures(rule, values)) {
            double value = *lookup(values, fixture, rule.attribute);
            switch (rule.kind) {
                case InterlockKind::ValueCap:
                    if (value > rule.limit + 1e-9)
                        addViolation(fixture, value, rule.limit,
                                     "'" + rule.attribute + "' above cap");
                    break;
                case InterlockKind::ValueFloor:
                    if (value < rule.limit - 1e-9)
                        addViolation(fixture, value, rule.limit,
                                     "'" + rule.attribute + "' below floor");
                    break;
                case InterlockKind::ConditionalCap: {
                    auto cond =
                        lookup(values, fixture, rule.conditionAttribute);
                    if (cond && *cond > rule.conditionThreshold &&
                        value > rule.limit + 1e-9)
                        addViolation(fixture, value, rule.limit,
                                     "'" + rule.attribute + "' above cap "
                                     "while '" +
                                         rule.conditionAttribute + "' is " +
                                         fmtNum(*cond));
                    break;
                }
                case InterlockKind::RateLimit: {
                    if (!(dtSeconds > 0.0)) break;
                    auto prev = lookup(previous, fixture, rule.attribute);
                    if (!prev) break;
                    double allowed = rule.limit * dtSeconds;
                    if (std::abs(value - *prev) > allowed + 1e-9)
                        addViolation(fixture, std::abs(value - *prev),
                                     allowed,
                                     "'" + rule.attribute +
                                         "' moved too fast");
                    break;
                }
                case InterlockKind::SumBudget:
                    break;  // handled above
            }
        }
    }
    return out;
}

ValueMap InterlockBook::clamp(const ValueMap& values,
                              const ValueMap& previous,
                              double dtSeconds) const {
    ValueMap out = values;
    // Sanitise values first so NaN/out-of-range cannot slip through.
    for (auto& [id, attrs] : out) {
        (void)id;
        for (auto& [attr, value] : attrs) {
            (void)attr;
            value = prog2::clamp01(value);
        }
    }
    auto applyKinds = [&](const std::set<InterlockKind>& kinds) {
        for (const auto& [id, rule] : rules_) {
            (void)id;
            if (!rule.enabled || kinds.count(rule.kind) == 0) continue;
            if (rule.kind == InterlockKind::SumBudget) {
                std::vector<FixtureId> fixtures = ruleFixtures(rule, out);
                double sum = 0.0;
                for (FixtureId f : fixtures)
                    sum += out[f][rule.attribute];
                if (sum > rule.limit && sum > 0.0) {
                    double scale = rule.limit / sum;
                    for (FixtureId f : fixtures)
                        out[f][rule.attribute] *= scale;
                }
                continue;
            }
            for (FixtureId fixture : ruleFixtures(rule, out)) {
                double& value = out[fixture][rule.attribute];
                switch (rule.kind) {
                    case InterlockKind::ValueCap:
                        value = std::min(value, rule.limit);
                        break;
                    case InterlockKind::ValueFloor:
                        value = std::max(value, rule.limit);
                        break;
                    case InterlockKind::ConditionalCap: {
                        auto cond = lookup(out, fixture,
                                           rule.conditionAttribute);
                        if (cond && *cond > rule.conditionThreshold)
                            value = std::min(value, rule.limit);
                        break;
                    }
                    case InterlockKind::RateLimit: {
                        if (!(dtSeconds > 0.0)) break;
                        auto prev =
                            lookup(previous, fixture, rule.attribute);
                        if (!prev) break;
                        double allowed = rule.limit * dtSeconds;
                        value = std::clamp(value, *prev - allowed,
                                           *prev + allowed);
                        value = prog2::clamp01(value);
                        break;
                    }
                    case InterlockKind::SumBudget:
                        break;
                }
            }
        }
    };
    // Caps/budgets/conditional/rate, then floors, then caps again so
    // a cap always wins over a conflicting floor or budget scale-up
    // (budgets only scale down, floors only lift: re-capping is the
    // safety-first tie-break). Conditional caps re-run because a
    // floor may have lifted the condition attribute.
    applyKinds({InterlockKind::ValueCap, InterlockKind::ConditionalCap,
                InterlockKind::SumBudget, InterlockKind::RateLimit});
    applyKinds({InterlockKind::ValueFloor});
    applyKinds({InterlockKind::ValueCap, InterlockKind::ConditionalCap,
                InterlockKind::SumBudget});
    pruneEmptyValues(out);
    return out;
}
void InterlockBook::applyToResolved(ResolvedMap& resolved,
                                    const ValueMap& previous,
                                    double dtSeconds) const {
    if (rules_.empty()) return;
    ValueMap clamped = clamp(prog2::flatten(resolved), previous, dtSeconds);
    for (auto& [id, attrs] : resolved)
        for (auto& [attr, resolvedValue] : attrs)
            if (auto v = lookup(clamped, id, attr))
                resolvedValue.value = *v;
}
std::optional<double> InterlockBook::headroom(const ValueMap& values,
                                              int ruleId) const {
    const InterlockRule* rule = find(ruleId);
    if (!rule || !rule->enabled) return std::nullopt;
    switch (rule->kind) {
        case InterlockKind::SumBudget: {
            double sum = 0.0;
            for (FixtureId f : ruleFixtures(*rule, values))
                sum += *lookup(values, f, rule->attribute);
            return rule->limit - sum;
        }
        case InterlockKind::ValueCap:
        case InterlockKind::ConditionalCap: {
            double worst = 0.0;
            bool any = false;
            for (FixtureId f : ruleFixtures(*rule, values)) {
                if (rule->kind == InterlockKind::ConditionalCap) {
                    auto cond =
                        lookup(values, f, rule->conditionAttribute);
                    if (!cond || *cond <= rule->conditionThreshold)
                        continue;
                }
                worst = std::max(worst, *lookup(values, f, rule->attribute));
                any = true;
            }
            if (!any) return rule->limit;
            return rule->limit - worst;
        }
        default:
            return std::nullopt;
    }
}
std::vector<std::string> InterlockBook::validate() const {
    std::vector<std::string> problems;
    // Floor above cap on the same attribute+fixture scope can never
    // be satisfied (cap wins in clamp, but flag it).
    for (const auto& [id, rule] : rules_) {
        (void)id;
        if (!rule.enabled) continue;
        if (rule.kind == InterlockKind::SumBudget && rule.limit <= 0.0)
            problems.push_back("interlock " + std::to_string(rule.id) +
                               " has a zero sum budget (everything off)");
        if (rule.kind != InterlockKind::ValueFloor) continue;
        for (const auto& [otherId, other] : rules_) {
            (void)otherId;
            if (!other.enabled || other.kind != InterlockKind::ValueCap ||
                other.attribute != rule.attribute)
                continue;
            bool scopeOverlap =
                rule.fixtures.empty() || other.fixtures.empty() ||
                std::any_of(rule.fixtures.begin(), rule.fixtures.end(),
                            [&](FixtureId f) {
                                return std::count(other.fixtures.begin(),
                                                  other.fixtures.end(),
                                                  f) > 0;
                            });
            if (scopeOverlap && rule.limit > other.limit)
                problems.push_back(
                    "interlock floor " + std::to_string(rule.id) + " (" +
                    fmtNum(rule.limit) + ") sits above cap " +
                    std::to_string(other.id) + " (" + fmtNum(other.limit) +
                    ") for '" + rule.attribute + "'");
        }
    }
    return problems;
}

// ============================================================== recorder
std::size_t RecordedSnapshot::activeValueCount() const {
    return countValues(activeValuesOf(state));
}
bool SessionRecorder::record(double atSeconds, std::string label,
                             prog2::ProgrammerState state) {
    if (!finite(atSeconds) || atSeconds < 0.0) return false;
    sanitiseState(state);
    RecordedSnapshot snap;
    snap.atSeconds = atSeconds;
    snap.label = trimCopy(label);
    snap.state = std::move(state);
    snapshots_[atSeconds] = std::move(snap);
    return true;
}
bool SessionRecorder::captureFrom(const prog2::ProgrammerDesk& desk,
                                 double atSeconds, std::string label) {
    return record(atSeconds, std::move(label),
                  desk.activeProgrammer().state());
}
bool SessionRecorder::removeAt(double atSeconds) {
    auto it = snapshots_.find(atSeconds);
    if (it == snapshots_.end()) return false;
    snapshots_.erase(it);
    return true;
}
std::vector<RecordedSnapshot> SessionRecorder::list() const {
    std::vector<RecordedSnapshot> out;
    for (const auto& [at, snap] : snapshots_) {
        (void)at;
        out.push_back(snap);
    }
    return out;
}
std::optional<double> SessionRecorder::firstTime() const {
    if (snapshots_.empty()) return std::nullopt;
    return snapshots_.begin()->first;
}
std::optional<double> SessionRecorder::lastTime() const {
    if (snapshots_.empty()) return std::nullopt;
    return snapshots_.rbegin()->first;
}
double SessionRecorder::duration() const {
    if (snapshots_.size() < 2) return 0.0;
    return *lastTime() - *firstTime();
}
namespace {
ValueMap lerpValues(const ValueMap& a, const ValueMap& b, double t) {
    ValueMap out;
    std::set<std::pair<FixtureId, std::string>> keys;
    for (const auto& [id, attrs] : a)
        for (const auto& [attr, value] : attrs) {
            (void)value;
            keys.insert({id, attr});
        }
    for (const auto& [id, attrs] : b)
        for (const auto& [attr, value] : attrs) {
            (void)value;
            keys.insert({id, attr});
        }
    for (const auto& [id, attr] : keys) {
        double va = lookup(a, id, attr).value_or(0.0);
        double vb = lookup(b, id, attr).value_or(0.0);
        double v = va + (vb - va) * t;
        if (v > 1e-12 || (t <= 0.0 && lookup(a, id, attr)) ||
            (t >= 1.0 && lookup(b, id, attr)))
            out[id][attr] = prog2::clamp01(v);
    }
    pruneEmptyValues(out);
    return out;
}
} // namespace
ValueMap SessionRecorder::sample(double atSeconds, bool loop,
                                 double wrapSeconds) const {
    if (snapshots_.empty() || !finite(atSeconds)) return {};
    std::vector<RecordedSnapshot> snaps = list();
    if (snaps.size() == 1) return activeValuesOf(snaps.front().state);
    double first = snaps.front().atSeconds;
    double last = snaps.back().atSeconds;
    double t = atSeconds;
    if (loop) {
        double wrap = wrapSeconds > 0.0
                          ? wrapSeconds
                          : std::max(1e-9, duration() /
                                                static_cast<double>(
                                                    snaps.size() - 1));
        double period = (last - first) + wrap;
        double rel = std::fmod(t - first, period);
        if (rel < 0.0) rel += period;
        if (rel > last - first) {  // wrap segment: last -> first
            double u = (rel - (last - first)) / wrap;
            return lerpValues(activeValuesOf(snaps.back().state),
                              activeValuesOf(snaps.front().state), u);
        }
        t = first + rel;
    }
    if (t <= first) return activeValuesOf(snaps.front().state);
    if (t >= last) return activeValuesOf(snaps.back().state);
    for (std::size_t i = 1; i < snaps.size(); ++i) {
        if (t <= snaps[i].atSeconds) {
            double span = snaps[i].atSeconds - snaps[i - 1].atSeconds;
            double u = span > 0.0 ? (t - snaps[i - 1].atSeconds) / span : 0.0;
            return lerpValues(activeValuesOf(snaps[i - 1].state),
                              activeValuesOf(snaps[i].state), u);
        }
    }
    return activeValuesOf(snaps.back().state);
}
std::vector<FixtureId> SessionRecorder::selectionAt(double atSeconds) const {
    if (snapshots_.empty()) return {};
    const RecordedSnapshot* best = &snapshots_.begin()->second;
    for (const auto& [at, snap] : snapshots_)
        if (at <= atSeconds + 1e-9) best = &snap;
    return best->state.selection.ids();
}
std::optional<RecordedSnapshot> SessionRecorder::nearest(
    double atSeconds) const {
    if (snapshots_.empty() || !finite(atSeconds)) return std::nullopt;
    const RecordedSnapshot* best = nullptr;
    double bestDist = 0.0;
    for (const auto& [at, snap] : snapshots_) {
        double dist = std::abs(at - atSeconds);
        if (!best || dist < bestDist - 1e-12) {
            best = &snap;
            bestDist = dist;
        }
    }
    return *best;
}
std::size_t SessionRecorder::trim(double from, double to, bool rebase) {
    std::map<double, RecordedSnapshot> kept;
    std::size_t dropped = 0;
    for (const auto& [at, snap] : snapshots_) {
        if (at < from - 1e-9 || at > to + 1e-9) {
            ++dropped;
            continue;
        }
        RecordedSnapshot copy = snap;
        double newAt = rebase ? at - from : at;
        copy.atSeconds = newAt;
        kept[newAt] = std::move(copy);
    }
    snapshots_ = std::move(kept);
    return dropped;
}
bool SessionRecorder::shiftTimes(double deltaSeconds) {
    if (!finite(deltaSeconds)) return false;
    for (const auto& [at, snap] : snapshots_) {
        (void)snap;
        if (at + deltaSeconds < 0.0) return false;
    }
    std::map<double, RecordedSnapshot> moved;
    for (const auto& [at, snap] : snapshots_) {
        RecordedSnapshot copy = snap;
        copy.atSeconds = at + deltaSeconds;
        moved[copy.atSeconds] = std::move(copy);
    }
    snapshots_ = std::move(moved);
    return true;
}
bool SessionRecorder::scaleTimes(double factor) {
    if (!finite(factor) || factor <= 0.0 || snapshots_.empty())
        return snapshots_.empty() && finite(factor) && factor > 0.0;
    double first = *firstTime();
    std::map<double, RecordedSnapshot> moved;
    for (const auto& [at, snap] : snapshots_) {
        RecordedSnapshot copy = snap;
        copy.atSeconds = first + (at - first) * factor;
        moved[copy.atSeconds] = std::move(copy);
    }
    snapshots_ = std::move(moved);
    return true;
}
RecorderStats SessionRecorder::stats() const {
    RecorderStats stats;
    stats.snapshots = snapshots_.size();
    stats.duration = duration();
    std::set<FixtureId> fixtures;
    std::optional<ValueMap> previous;
    for (const auto& [at, snap] : snapshots_) {
        (void)at;
        ValueMap values = activeValuesOf(snap.state);
        stats.peakValues = std::max(stats.peakValues, countValues(values));
        for (const auto& [id, attrs] : values) {
            (void)attrs;
            fixtures.insert(id);
        }
        if (previous) {
            std::set<std::pair<FixtureId, std::string>> keys;
            for (const auto& [id, attrs] : *previous)
                for (const auto& [attr, v] : attrs) {
                    (void)v;
                    keys.insert({id, attr});
                }
            for (const auto& [id, attrs] : values)
                for (const auto& [attr, v] : attrs) {
                    (void)v;
                    keys.insert({id, attr});
                }
            for (const auto& [id, attr] : keys) {
                double delta = std::abs(
                    lookup(values, id, attr).value_or(0.0) -
                    lookup(*previous, id, attr).value_or(0.0));
                if (delta > 1e-9) {
                    stats.totalTravel += delta;
                    stats.attributeChanges[attr] += 1;
                }
            }
        }
        previous = std::move(values);
    }
    stats.fixturesTouched = fixtures.size();
    return stats;
}
std::vector<std::string> SessionRecorder::validate(
    double maxGapSeconds) const {
    std::vector<std::string> problems;
    std::optional<double> previousAt;
    std::set<std::string> labels;
    for (const auto& [at, snap] : snapshots_) {
        if (snap.activeValueCount() == 0)
            problems.push_back("snapshot at " + fmtNum(at) +
                               "s holds no active values");
        if (previousAt && maxGapSeconds > 0.0 &&
            at - *previousAt > maxGapSeconds)
            problems.push_back("gap of " + fmtNum(at - *previousAt) +
                               "s before snapshot at " + fmtNum(at) + "s");
        if (!snap.label.empty() &&
            !labels.insert(lowerTrim(snap.label)).second)
            problems.push_back("duplicate snapshot label '" + snap.label +
                               "'");
        previousAt = at;
    }
    return problems;
}
prog6::CueSheet SessionRecorder::toCueSheet(double startNumber,
                                            double step) const {
    prog6::CueSheet sheet;
    double number = startNumber;
    for (const auto& [at, snap] : snapshots_) {
        (void)at;
        prog6::Cue cue;
        cue.number = number;
        cue.label = snap.label;
        cue.values = activeValuesOf(snap.state);
        cue.block = true;  // tracked state == snapshot, no folding
        sheet.addCue(std::move(cue));
        number += step;
    }
    return sheet;
}

// ============================================================ 3-way merge
std::string mergeStrategyName(MergeStrategy s) {
    switch (s) {
        case MergeStrategy::Ours: return "ours";
        case MergeStrategy::Theirs: return "theirs";
        case MergeStrategy::Max: return "max";
        case MergeStrategy::Min: return "min";
        case MergeStrategy::Average: return "average";
        case MergeStrategy::Manual: return "manual";
    }
    return "ours";
}
std::optional<MergeStrategy> mergeStrategyFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    for (MergeStrategy s :
         {MergeStrategy::Ours, MergeStrategy::Theirs, MergeStrategy::Max,
          MergeStrategy::Min, MergeStrategy::Average, MergeStrategy::Manual})
        if (mergeStrategyName(s) == n) return s;
    return std::nullopt;
}

namespace {
std::optional<prog2::AttrEntry> entryOf(const prog2::ProgrammerState& state,
                                        FixtureId id,
                                        const std::string& attr) {
    auto fi = state.entries.find(id);
    if (fi == state.entries.end()) return std::nullopt;
    auto ai = fi->second.find(attr);
    if (ai == fi->second.end()) return std::nullopt;
    return ai->second;
}
std::optional<double> activeOf(const std::optional<prog2::AttrEntry>& e) {
    if (!e || !e->active) return std::nullopt;
    return e->value;
}
} // namespace

MergeResult mergeStates(const prog2::ProgrammerState& baseIn,
                        const prog2::ProgrammerState& oursIn,
                        const prog2::ProgrammerState& theirsIn,
                        const MergeOptions& options) {
    prog2::ProgrammerState base = baseIn, ours = oursIn, theirs = theirsIn;
    sanitiseState(base);
    sanitiseState(ours);
    sanitiseState(theirs);
    MergeResult result;

    std::set<std::pair<FixtureId, std::string>> keys;
    for (const prog2::ProgrammerState* state : {&base, &ours, &theirs})
        for (const auto& [id, attrs] : state->entries)
            for (const auto& [attr, entry] : attrs) {
                (void)entry;
                keys.insert({id, attr});
            }

    for (const auto& [id, attr] : keys) {
        auto b = entryOf(base, id, attr);
        auto o = entryOf(ours, id, attr);
        auto t = entryOf(theirs, id, attr);
        std::optional<prog2::AttrEntry> chosen;
        if (o == t) {
            chosen = o;
            if (o == b) ++result.unchanged;
            else ++result.autoMerged;  // both made the same change
        } else if (o == b) {
            chosen = t;  // only theirs changed (incl. deletion)
            ++result.autoMerged;
        } else if (t == b) {
            chosen = o;  // only ours changed
            ++result.autoMerged;
        } else {
            MergeConflict conflict;
            conflict.fixture = id;
            conflict.attribute = attr;
            conflict.base = activeOf(b);
            conflict.ours = activeOf(o);
            conflict.theirs = activeOf(t);
            result.conflicts.push_back(conflict);
            auto manual = options.resolutions.find({id, attr});
            if (manual != options.resolutions.end()) {
                chosen = manual->second == MergeSide::Base    ? b
                         : manual->second == MergeSide::Theirs ? t
                                                               : o;
            } else {
                switch (options.strategy) {
                    case MergeStrategy::Ours:
                    case MergeStrategy::Manual:
                        chosen = o;
                        break;
                    case MergeStrategy::Theirs:
                        chosen = t;
                        break;
                    case MergeStrategy::Max:
                    case MergeStrategy::Min:
                    case MergeStrategy::Average: {
                        double ov = activeOf(o).value_or(0.0);
                        double tv = activeOf(t).value_or(0.0);
                        prog2::AttrEntry entry = o.value_or(
                            t.value_or(prog2::AttrEntry{}));
                        entry.value = prog2::clamp01(
                            options.strategy == MergeStrategy::Max
                                ? std::max(ov, tv)
                            : options.strategy == MergeStrategy::Min
                                ? std::min(ov, tv)
                                : (ov + tv) / 2.0);
                        entry.active = true;
                        chosen = entry;
                        break;
                    }
                }
            }
        }
        if (chosen) result.state.entries[id][attr] = *chosen;
    }
    pruneEmptyEntries(result.state.entries);

    if (!options.mergeSelection) {
        result.state.selection = ours.selection;
    } else {
        std::set<FixtureId> baseSel(base.selection.ids().begin(),
                                    base.selection.ids().end());
        std::set<FixtureId> oursSel(ours.selection.ids().begin(),
                                    ours.selection.ids().end());
        std::set<FixtureId> theirsSel(theirs.selection.ids().begin(),
                                      theirs.selection.ids().end());
        auto keep = [&](FixtureId id) {
            bool inBase = baseSel.count(id) > 0;
            bool inOurs = oursSel.count(id) > 0;
            bool inTheirs = theirsSel.count(id) > 0;
            // Kept by both, or added by either side.
            return (inOurs && inTheirs) || (inOurs && !inBase) ||
                   (inTheirs && !inBase);
        };
        std::vector<FixtureId> merged;
        for (FixtureId id : ours.selection.ids())
            if (keep(id)) merged.push_back(id);
        for (FixtureId id : theirs.selection.ids())
            if (keep(id) &&
                std::count(merged.begin(), merged.end(), id) == 0)
                merged.push_back(id);
        result.state.selection.set(merged);
    }
    return result;
}

EditReport applyMerge(prog2::ProgrammerDesk& desk,
                      const MergeResult& result) {
    EditReport report;
    report.blind = desk.blind();
    prog2::ProgrammerState state = desk.activeProgrammer().state();
    prog2::ProgrammerState next = result.state;
    sanitiseState(next);
    // Parked keys keep their current programmer entry.
    for (const auto& [id, attrs] : desk.park.values()) {
        for (const auto& [attr, parkedValue] : attrs) {
            (void)parkedValue;
            auto current = entryOf(state, id, attr);
            auto incoming = entryOf(next, id, attr);
            if (current != incoming) ++report.skippedParked;
            if (current)
                next.entries[id][attr] = *current;
            else if (next.entries.count(id) > 0)
                next.entries[id].erase(attr);
        }
    }
    pruneEmptyEntries(next.entries);
    report.applied = countValues(activeValuesOf(next));
    desk.activeProgrammer().restore(std::move(next));
    return report;
}

// ---------------------------------------------------------------- facade
MacroRunReport Prog7Desk::runMacro(
    int id, const std::map<std::string, double>& variables, bool atomic) {
    MacroRunReport report = macros.execute(prog6, id, variables, atomic);
    prog6.prog5.journal.record("macro", "run", std::to_string(id),
                               report.valuesApplied,
                               report.skippedParked, report.ok);
    return report;
}
TriggerFireReport Prog7Desk::fireTriggers(double prev, double now,
                                          double loopDuration) {
    TriggerFireReport report;
    prog2::ProgrammerDesk& d = prog6.prog5.prog4.prog3.desk;
    for (const TriggerEvent& event :
         triggers.crossed(prev, now, loopDuration)) {
        report.fired.push_back(event.id);
        switch (event.action) {
            case TriggerAction::Cue:
                if (!prog6.cues.find(event.cueNumber)) {
                    report.failures.push_back(
                        "trigger " + std::to_string(event.id) +
                        ": missing cue " + fmtNum(event.cueNumber));
                } else {
                    report.applied +=
                        prog6.applyCue(event.cueNumber).applied;
                }
                break;
            case TriggerAction::Look:
                if (!prog6.looks.find(event.targetId)) {
                    report.failures.push_back(
                        "trigger " + std::to_string(event.id) +
                        ": missing look " + std::to_string(event.targetId));
                } else {
                    report.applied += prog6.applyLook(event.targetId).affected;
                }
                break;
            case TriggerAction::Macro: {
                MacroRunReport run = runMacro(event.targetId);
                if (!run.ok)
                    report.failures.push_back("trigger " +
                                              std::to_string(event.id) +
                                              ": " + run.message);
                else
                    report.applied += run.valuesApplied;
                break;
            }
            case TriggerAction::Blackout: {
                prog2::ProgrammerState state =
                    d.activeProgrammer().state();
                std::size_t zeroed = 0;
                for (auto& [id, attrs] : state.entries) {
                    (void)id;
                    auto it = attrs.find("dimmer");
                    if (it != attrs.end() && it->second.active &&
                        it->second.value > 0.0) {
                        it->second.value = 0.0;
                        ++zeroed;
                    }
                }
                if (zeroed == 0)
                    for (FixtureId id : state.selection.ids()) {
                        if (d.park.isParked(id, "dimmer")) continue;
                        prog2::AttrEntry& entry =
                            state.entries[id]["dimmer"];
                        entry.value = 0.0;
                        entry.active = true;
                        ++zeroed;
                    }
                d.activeProgrammer().restore(std::move(state));
                report.applied += zeroed;
                break;
            }
        }
    }
    prog6.prog5.journal.record("trigger", "fire",
                               std::to_string(report.fired.size()) +
                                   " event(s)",
                               report.applied, report.failures.size(),
                               report.ok());
    return report;
}
bool Prog7Desk::recordSnapshot(double atSeconds, std::string label) {
    return recorder.captureFrom(prog6.prog5.prog4.prog3.desk, atSeconds,
                                std::move(label));
}
EditReport Prog7Desk::mergeInto(const prog2::ProgrammerState& base,
                                const prog2::ProgrammerState& ours,
                                const prog2::ProgrammerState& theirs,
                                const MergeOptions& options,
                                MergeResult* resultOut) {
    MergeResult result = mergeStates(base, ours, theirs, options);
    EditReport report =
        applyMerge(prog6.prog5.prog4.prog3.desk, result);
    prog6.prog5.journal.record("merge", "3-way",
                               std::to_string(result.conflicts.size()) +
                                   " conflict(s)",
                               report.applied, report.skippedParked, true);
    if (resultOut) *resultOut = std::move(result);
    return report;
}
std::vector<std::string> Prog7Desk::validateAll(double loopDuration) const {
    std::vector<std::string> problems;
    auto append = [&](const std::vector<std::string>& more) {
        problems.insert(problems.end(), more.begin(), more.end());
    };
    append(triggers.validate(&prog6.cues, &prog6.looks, &macros,
                             loopDuration));
    append(macros.validate(&prog6.cues, &prog6.looks));
    append(interlocks.validate());
    append(recorder.validate());
    return problems;
}
ResolvedMap Prog7Desk::resolve(const ValueMap& base,
                               bool previewBlind) const {
    ResolvedMap resolved = prog6.resolve(base, previewBlind);
    interlocks.applyToResolved(resolved);  // safety last, incl. park
    return resolved;
}
ResolvedMap Prog7Desk::resolveRate(const ValueMap& base, double dtSeconds,
                                   bool previewBlind) {
    ResolvedMap resolved = prog6.resolve(base, previewBlind);
    interlocks.applyToResolved(
        resolved, lastOutput_.value_or(ValueMap{}),
        lastOutput_ ? dtSeconds : 0.0);
    lastOutput_ = prog2::flatten(resolved);
    return resolved;
}
// ------------------------------------------------------------- persistence
namespace {
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Json> array;
    std::map<std::string, Json> object;
    static Json makeBool(bool b) {
        Json j; j.type = Type::Bool; j.boolean = b; return j;
    }
    static Json makeNumber(double n) {
        Json j; j.type = Type::Number; j.number = n; return j;
    }
    static Json makeString(std::string s) {
        Json j; j.type = Type::String; j.str = std::move(s); return j;
    }
    static Json makeArray(std::vector<Json> a = {}) {
        Json j; j.type = Type::Array; j.array = std::move(a); return j;
    }
    static Json makeObject(std::map<std::string, Json> o = {}) {
        Json j; j.type = Type::Object; j.object = std::move(o); return j;
    }
    [[nodiscard]] const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    [[nodiscard]] double num(double fallback = 0.0) const {
        return type == Type::Number ? number : fallback;
    }
    [[nodiscard]] int integer(int fallback = 0) const {
        return type == Type::Number ? static_cast<int>(number) : fallback;
    }
    [[nodiscard]] bool flag(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    [[nodiscard]] std::string text(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
};
struct JsonParser {
    std::string_view s;
    std::size_t pos = 0;
    bool ok = true;
    void ws() {
        while (pos < s.size() &&
               std::isspace(static_cast<unsigned char>(s[pos])))
            ++pos;
    }
    bool consume(char c) {
        ws();
        if (pos < s.size() && s[pos] == c) { ++pos; return true; }
        return false;
    }
    Json parseValue() {
        ws();
        if (pos >= s.size()) { ok = false; return {}; }
        char c = s[pos];
        if (c == '{') {
            ++pos;
            Json out = Json::makeObject();
            if (consume('}')) return out;
            while (true) {
                Json key = parseValue();
                if (!ok || key.type != Json::Type::String || !consume(':')) {
                    ok = false;
                    return {};
                }
                out.object[key.str] = parseValue();
                if (!ok) return {};
                if (consume('}')) return out;
                if (!consume(',')) { ok = false; return {}; }
            }
        }
        if (c == '[') {
            ++pos;
            Json out = Json::makeArray();
            if (consume(']')) return out;
            while (true) {
                out.array.push_back(parseValue());
                if (!ok) return {};
                if (consume(']')) return out;
                if (!consume(',')) { ok = false; return {}; }
            }
        }
        if (c == '"') {
            ++pos;
            std::string out;
            while (pos < s.size() && s[pos] != '"') {
                if (s[pos] == '\\' && pos + 1 < s.size()) {
                    char e = s[++pos];
                    switch (e) {
                        case 'n': out += '\n'; break;
                        case 't': out += '\t'; break;
                        case 'r': out += '\r'; break;
                        case 'u': {
                            if (pos + 4 >= s.size()) {
                                ok = false;
                                return {};
                            }
                            unsigned code = 0;
                            for (int i = 0; i < 4; ++i) {
                                char h = s[++pos];
                                code *= 16;
                                if (h >= '0' && h <= '9') code += h - '0';
                                else if (h >= 'a' && h <= 'f')
                                    code += h - 'a' + 10;
                                else if (h >= 'A' && h <= 'F')
                                    code += h - 'A' + 10;
                                else { ok = false; return {}; }
                            }
                            if (code < 0x80) {
                                out += static_cast<char>(code);
                            } else if (code < 0x800) {
                                out += static_cast<char>(0xC0 | (code >> 6));
                                out += static_cast<char>(0x80 |
                                                         (code & 0x3F));
                            } else {
                                out += static_cast<char>(0xE0 | (code >> 12));
                                out += static_cast<char>(
                                    0x80 | ((code >> 6) & 0x3F));
                                out += static_cast<char>(0x80 |
                                                         (code & 0x3F));
                            }
                            break;
                        }
                        default: out += e; break;
                    }
                    ++pos;
                } else {
                    out += s[pos++];
                }
            }
            if (pos >= s.size()) { ok = false; return {}; }
            ++pos;
            return Json::makeString(std::move(out));
        }
        if (s.substr(pos, 4) == "true") { pos += 4; return Json::makeBool(true); }
        if (s.substr(pos, 5) == "false") { pos += 5; return Json::makeBool(false); }
        if (s.substr(pos, 4) == "null") { pos += 4; return {}; }
        const char* begin = s.data() + pos;
        char* end = nullptr;
        double value = std::strtod(begin, &end);
        if (end == begin) { ok = false; return {}; }
        pos += static_cast<std::size_t>(end - begin);
        return Json::makeNumber(value);
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text, 0, true};
    Json value = parser.parseValue();
    parser.ws();
    if (!parser.ok || parser.pos != text.size()) return std::nullopt;
    return value;
}
std::string escapeJson(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out + "\"";
}
std::string dumpJson(const Json& j) {
    switch (j.type) {
        case Json::Type::Null: return "null";
        case Json::Type::Bool: return j.boolean ? "true" : "false";
        case Json::Type::Number: {
            if (std::isfinite(j.number) &&
                j.number == std::floor(j.number) &&
                std::abs(j.number) < 9e15)
                return std::to_string(static_cast<long long>(j.number));
            char buf[40];
            std::snprintf(buf, sizeof(buf), "%.17g", j.number);
            return buf;
        }
        case Json::Type::String: return escapeJson(j.str);
        case Json::Type::Array: {
            std::string out = "[";
            for (std::size_t i = 0; i < j.array.size(); ++i) {
                if (i) out += ",";
                out += dumpJson(j.array[i]);
            }
            return out + "]";
        }
        case Json::Type::Object: {
            std::string out = "{";
            bool first = true;
            for (const auto& [key, value] : j.object) {
                if (!first) out += ",";
                first = false;
                out += escapeJson(key) + ":" + dumpJson(value);
            }
            return out + "}";
        }
    }
    return "null";
}
Json intsJson(const std::vector<int>& values) {
    Json out = Json::makeArray();
    for (int v : values) out.array.push_back(Json::makeNumber(v));
    return out;
}
std::vector<int> intsFrom(const Json* j) {
    std::vector<int> out;
    if (j && j->type == Json::Type::Array)
        for (const Json& v : j->array) out.push_back(v.integer());
    return out;
}
Json stateToJson(const prog2::ProgrammerState& state) {
    Json entries = Json::makeArray();
    for (const auto& [id, attrs] : state.entries)
        for (const auto& [attr, entry] : attrs)
            entries.array.push_back(Json::makeArray({
                Json::makeNumber(id), Json::makeString(attr),
                Json::makeNumber(entry.value), Json::makeNumber(entry.fade),
                Json::makeNumber(entry.delay), Json::makeBool(entry.active)}));
    return Json::makeObject({
        {"selection", intsJson(state.selection.ids())},
        {"entries", std::move(entries)},
    });
}
bool stateFromJson(const Json& j, prog2::ProgrammerState& state) {
    if (j.type != Json::Type::Object) return false;
    state.selection.set(intsFrom(j.find("selection")));
    state.entries.clear();
    if (const Json* entries = j.find("entries")) {
        if (entries->type != Json::Type::Array) return false;
        for (const Json& e : entries->array) {
            if (e.type != Json::Type::Array || e.array.size() != 6)
                return false;
            prog2::AttrEntry entry;
            entry.value = e.array[2].num();
            entry.fade = e.array[3].num();
            entry.delay = e.array[4].num();
            entry.active = e.array[5].flag(true);
            state.entries[e.array[0].integer()][e.array[1].text()] = entry;
        }
    }
    sanitiseState(state);
    return true;
}
} // namespace

std::string Prog7Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(7);
    if (auto prog6Json = parseJson(prog6.toJson()))
        root.object["prog6"] = *prog6Json;
    root.object["triggerFps"] = Json::makeNumber(triggers.fps);

    Json triggerList = Json::makeArray();
    for (const TriggerEvent& e : triggers.list())
        triggerList.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(e.id)},
            {"name", Json::makeString(e.name)},
            {"at", Json::makeNumber(e.atSeconds)},
            {"action", Json::makeString(triggerActionName(e.action))},
            {"cue", Json::makeNumber(e.cueNumber)},
            {"target", Json::makeNumber(e.targetId)},
            {"enabled", Json::makeBool(e.enabled)},
            {"notes", Json::makeString(e.notes)},
        }));
    root.object["triggers"] = std::move(triggerList);

    Json macroList = Json::makeArray();
    for (const Macro& m : macros.list()) {
        Json steps = Json::makeArray();
        for (const MacroStep& s : m.steps)
            steps.array.push_back(Json::makeObject({
                {"kind", Json::makeString(macroStepKindName(s.kind))},
                {"fixtures", intsJson(s.fixtures)},
                {"attribute", Json::makeString(s.attribute)},
                {"value", Json::makeNumber(s.value)},
                {"variable", Json::makeString(s.variable)},
                {"fade", Json::makeNumber(s.fade)},
                {"delay", Json::makeNumber(s.delay)},
                {"cue", Json::makeNumber(s.cueNumber)},
                {"target", Json::makeNumber(s.targetId)},
                {"wait", Json::makeNumber(s.waitSeconds)},
                {"merge", Json::makeBool(s.merge)},
                {"text", Json::makeString(s.text)},
            }));
        Json vars = Json::makeObject();
        for (const auto& [name, value] : m.variables)
            vars.object[name] = Json::makeNumber(value);
        macroList.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(m.id)},
            {"name", Json::makeString(m.name)},
            {"description", Json::makeString(m.description)},
            {"locked", Json::makeBool(m.locked)},
            {"revision", Json::makeNumber(static_cast<double>(m.revision))},
            {"variables", std::move(vars)},
            {"steps", std::move(steps)},
        }));
    }
    root.object["macros"] = std::move(macroList);

    Json ruleList = Json::makeArray();
    for (const InterlockRule& r : interlocks.list())
        ruleList.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(r.id)},
            {"name", Json::makeString(r.name)},
            {"kind", Json::makeString(interlockKindName(r.kind))},
            {"enabled", Json::makeBool(r.enabled)},
            {"fixtures", intsJson(r.fixtures)},
            {"attribute", Json::makeString(r.attribute)},
            {"limit", Json::makeNumber(r.limit)},
            {"conditionAttribute", Json::makeString(r.conditionAttribute)},
            {"conditionThreshold", Json::makeNumber(r.conditionThreshold)},
            {"notes", Json::makeString(r.notes)},
        }));
    root.object["interlocks"] = std::move(ruleList);

    Json snapshotList = Json::makeArray();
    for (const RecordedSnapshot& snap : recorder.list())
        snapshotList.array.push_back(Json::makeObject({
            {"at", Json::makeNumber(snap.atSeconds)},
            {"label", Json::makeString(snap.label)},
            {"state", stateToJson(snap.state)},
        }));
    root.object["recorder"] = std::move(snapshotList);
    return dumpJson(root);
}

bool Prog7Desk::fromJson(const std::string& json, std::string* error) {
    auto parsed = parseJson(json);
    auto failWith = [&](std::string message) {
        if (error) *error = std::move(message);
        return false;
    };
    if (!parsed || parsed->type != Json::Type::Object)
        return failWith("malformed JSON");
    const Json& root = *parsed;
    Prog7Desk next;
    const Json* prog6Json = root.find("prog6");
    if (!prog6Json) return failWith("missing prog6 state");
    std::string prog6Error;
    if (!next.prog6.fromJson(dumpJson(*prog6Json), &prog6Error))
        return failWith("prog6 state: " + prog6Error);
    if (const Json* fps = root.find("triggerFps"))
        next.triggers.fps = std::clamp(fps->integer(25), 1, 120);

    auto textOf = [](const Json& j, const char* key) {
        const Json* v = j.find(key);
        return v ? v->text() : std::string{};
    };
    auto numOf = [](const Json& j, const char* key, double fallback = 0.0) {
        const Json* v = j.find(key);
        return v ? v->num(fallback) : fallback;
    };
    auto flagOf = [](const Json& j, const char* key, bool fallback = false) {
        const Json* v = j.find(key);
        return v ? v->flag(fallback) : fallback;
    };

    if (const Json* list = root.find("triggers")) {
        if (list->type != Json::Type::Array)
            return failWith("triggers must be an array");
        for (const Json& entry : list->array) {
            TriggerEvent e;
            e.id = static_cast<int>(numOf(entry, "id"));
            e.name = textOf(entry, "name");
            e.atSeconds = numOf(entry, "at");
            auto action = triggerActionFromName(textOf(entry, "action"));
            if (!action) return failWith("unknown trigger action in JSON");
            e.action = *action;
            e.cueNumber = numOf(entry, "cue");
            e.targetId = static_cast<int>(numOf(entry, "target"));
            e.enabled = flagOf(entry, "enabled", true);
            e.notes = textOf(entry, "notes");
            if (!next.triggers.add(std::move(e)))
                return failWith("invalid or duplicate trigger in JSON");
        }
    }
    if (const Json* list = root.find("macros")) {
        if (list->type != Json::Type::Array)
            return failWith("macros must be an array");
        for (const Json& entry : list->array) {
            Macro m;
            m.id = static_cast<int>(numOf(entry, "id"));
            m.name = textOf(entry, "name");
            m.description = textOf(entry, "description");
            m.locked = flagOf(entry, "locked");
            m.revision = static_cast<std::uint64_t>(
                std::max(0.0, numOf(entry, "revision")));
            if (const Json* vars = entry.find("variables")) {
                if (vars->type != Json::Type::Object)
                    return failWith("macro variables must be an object");
                for (const auto& [name, value] : vars->object)
                    m.variables[name] = value.num();
            }
            if (const Json* steps = entry.find("steps")) {
                if (steps->type != Json::Type::Array)
                    return failWith("macro steps must be an array");
                for (const Json& s : steps->array) {
                    MacroStep step;
                    auto kind = macroStepKindFromName(textOf(s, "kind"));
                    if (!kind)
                        return failWith("unknown macro step kind in JSON");
                    step.kind = *kind;
                    step.fixtures = intsFrom(s.find("fixtures"));
                    step.attribute = textOf(s, "attribute");
                    step.value = numOf(s, "value");
                    step.variable = textOf(s, "variable");
                    step.fade = numOf(s, "fade");
                    step.delay = numOf(s, "delay");
                    step.cueNumber = numOf(s, "cue");
                    step.targetId = static_cast<int>(numOf(s, "target"));
                    step.waitSeconds = numOf(s, "wait");
                    step.merge = flagOf(s, "merge");
                    step.text = textOf(s, "text");
                    m.steps.push_back(std::move(step));
                }
            }
            if (!next.macros.add(std::move(m), false, true))
                return failWith("invalid or duplicate macro in JSON");
        }
    }
    if (const Json* list = root.find("interlocks")) {
        if (list->type != Json::Type::Array)
            return failWith("interlocks must be an array");
        for (const Json& entry : list->array) {
            InterlockRule r;
            r.id = static_cast<int>(numOf(entry, "id"));
            r.name = textOf(entry, "name");
            auto kind = interlockKindFromName(textOf(entry, "kind"));
            if (!kind) return failWith("unknown interlock kind in JSON");
            r.kind = *kind;
            r.enabled = flagOf(entry, "enabled", true);
            r.fixtures = intsFrom(entry.find("fixtures"));
            r.attribute = textOf(entry, "attribute");
            r.limit = numOf(entry, "limit", 1.0);
            r.conditionAttribute = textOf(entry, "conditionAttribute");
            r.conditionThreshold = numOf(entry, "conditionThreshold");
            r.notes = textOf(entry, "notes");
            if (!next.interlocks.add(std::move(r)))
                return failWith("invalid or duplicate interlock in JSON");
        }
    }
    if (const Json* list = root.find("recorder")) {
        if (list->type != Json::Type::Array)
            return failWith("recorder must be an array");
        for (const Json& entry : list->array) {
            prog2::ProgrammerState state;
            if (const Json* stateJson = entry.find("state"))
                if (!stateFromJson(*stateJson, state))
                    return failWith("malformed recorder state");
            if (!next.recorder.record(numOf(entry, "at"),
                                      textOf(entry, "label"),
                                      std::move(state)))
                return failWith("invalid recorder snapshot in JSON");
        }
    }
    *this = std::move(next);
    return true;
}

} // namespace lumen::prog7
