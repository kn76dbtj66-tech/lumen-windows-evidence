// LUMEN prog6 — see include/lumen/prog6/prog6.hpp. Demo/virtual only.
#include "lumen/prog6/prog6.hpp"

#include <iterator>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <utility>

namespace lumen::prog6 {
namespace {

std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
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
std::vector<FixtureId> dedupeValid(const std::vector<FixtureId>& in) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : in)
        if (prog2::validFixture(id) && seen.insert(id).second) out.push_back(id);
    return out;
}
BatchReport fail(std::string message) {
    BatchReport r;
    r.message = std::move(message);
    return r;
}
BatchReport okReport(std::size_t affected, std::size_t skipped = 0,
                     std::string message = "") {
    BatchReport r;
    r.ok = true;
    r.affected = affected;
    r.skipped = skipped;
    r.message = std::move(message);
    return r;
}
void pruneEmptyValues(ValueMap& values) {
    for (auto it = values.begin(); it != values.end();)
        it = it->second.empty() ? values.erase(it) : std::next(it);
}
void pruneEmptyEntries(EntryMap& entries) {
    for (auto it = entries.begin(); it != entries.end();)
        it = it->second.empty() ? entries.erase(it) : std::next(it);
}
ValueMap sanitiseValues(const ValueMap& in, bool allowZeroFixture = false) {
    ValueMap out;
    for (const auto& [id, attrs] : in) {
        if (!prog2::validFixture(id) && !(allowZeroFixture && id == 0))
            continue;
        for (const auto& [attr, value] : attrs) {
            std::string a = prog2::normalizeAttr(attr);
            if (!a.empty()) out[id][a] = prog2::clamp01(value);
        }
    }
    pruneEmptyValues(out);
    return out;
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
// Mutate the desk's active programmer as one undo step (blind-aware).
EditReport editActive(
    prog2::ProgrammerDesk& desk,
    const std::function<void(prog2::ProgrammerState&, EditReport&)>& fn) {
    EditReport report;
    report.blind = desk.blind();
    prog2::Programmer& prog = desk.activeProgrammer();
    prog2::ProgrammerState state = prog.state();
    fn(state, report);
    pruneEmptyEntries(state.entries);
    if (report.applied > 0) prog.restore(std::move(state));
    return report;
}
bool nearEqual(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}

} // namespace

// ============================================================ cue sheet
std::string cueStoreModeName(CueStoreMode m) {
    switch (m) {
        case CueStoreMode::Tracking: return "tracking";
        case CueStoreMode::CueOnly: return "cue-only";
        case CueStoreMode::Block: return "block";
    }
    return "tracking";
}
std::optional<CueStoreMode> cueStoreModeFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    if (n == "tracking") return CueStoreMode::Tracking;
    if (n == "cue-only" || n == "cueonly" || n == "cue only")
        return CueStoreMode::CueOnly;
    if (n == "block") return CueStoreMode::Block;
    return std::nullopt;
}
std::optional<double> sanitiseCueNumber(double number) {
    if (!std::isfinite(number)) return std::nullopt;
    double q = std::round(number * 1000.0) / 1000.0;
    if (q < 0.001 || q > 9999.999) return std::nullopt;
    return q;
}
std::size_t Cue::valueCount() const { return countValues(values); }

namespace {
Cue sanitiseCue(Cue cue) {
    cue.values = sanitiseValues(cue.values);
    std::set<std::pair<FixtureId, std::string>> releases;
    for (const auto& [id, attr] : cue.releases) {
        std::string a = prog2::normalizeAttr(attr);
        if (prog2::validFixture(id) && !a.empty()) releases.insert({id, a});
    }
    cue.releases = std::move(releases);
    cue.fade = prog2::clampTime(cue.fade);
    cue.delay = prog2::clampTime(cue.delay);
    if (cue.follow) cue.follow = prog2::clampTime(*cue.follow);
    if (cue.block) cue.cueOnly = false;  // block wins: full assert
    return cue;
}
} // namespace

Cue* CueSheet::findMut(double number) {
    auto q = sanitiseCueNumber(number);
    if (!q) return nullptr;
    auto it = cues_.find(*q);
    return it == cues_.end() ? nullptr : &it->second;
}
const Cue* CueSheet::find(double number) const {
    auto q = sanitiseCueNumber(number);
    if (!q) return nullptr;
    auto it = cues_.find(*q);
    return it == cues_.end() ? nullptr : &it->second;
}
const Cue* CueSheet::findByLabel(const std::string& label) const {
    for (const auto& [number, cue] : cues_) {
        (void)number;
        if (lowerTrim(cue.label) == lowerTrim(label)) return &cue;
    }
    return nullptr;
}
bool CueSheet::addCue(Cue cue, bool replace, bool force) {
    auto q = sanitiseCueNumber(cue.number);
    if (!q) return false;
    cue.number = *q;
    auto it = cues_.find(*q);
    if (it != cues_.end()) {
        if (!replace) return false;
        if (it->second.locked && !force) return false;
    }
    cues_[*q] = sanitiseCue(std::move(cue));
    return true;
}
bool CueSheet::removeCue(double number, bool force) {
    Cue* cue = findMut(number);
    if (!cue || (cue->locked && !force)) return false;
    cues_.erase(cue->number);
    return true;
}
bool CueSheet::renameCue(double number, std::string label) {
    Cue* cue = findMut(number);
    if (!cue) return false;
    cue->label = std::move(label);
    return true;
}
bool CueSheet::setLocked(double number, bool locked) {
    Cue* cue = findMut(number);
    if (!cue) return false;
    cue->locked = locked;
    return true;
}
bool CueSheet::setTiming(double number, double fade, double delay,
                         std::optional<double> follow) {
    Cue* cue = findMut(number);
    if (!cue) return false;
    cue->fade = prog2::clampTime(fade);
    cue->delay = prog2::clampTime(delay);
    cue->follow = follow ? std::optional<double>(prog2::clampTime(*follow))
                         : std::nullopt;
    return true;
}
bool CueSheet::setMode(double number, CueStoreMode mode) {
    Cue* cue = findMut(number);
    if (!cue) return false;
    cue->cueOnly = mode == CueStoreMode::CueOnly;
    cue->block = mode == CueStoreMode::Block;
    return true;
}
std::vector<Cue> CueSheet::list() const {
    std::vector<Cue> out;
    for (const auto& [number, cue] : cues_) {
        (void)number;
        out.push_back(cue);
    }
    return out;
}
std::vector<Cue> CueSheet::search(const std::string& needle) const {
    std::vector<Cue> out;
    for (const Cue& cue : list())
        if (containsCi(cue.label, needle) || containsCi(cue.notes, needle) ||
            containsCi(cue.tag, needle))
            out.push_back(cue);
    return out;
}
std::optional<double> CueSheet::firstNumber() const {
    if (cues_.empty()) return std::nullopt;
    return cues_.begin()->first;
}
std::optional<double> CueSheet::lastNumber() const {
    if (cues_.empty()) return std::nullopt;
    return cues_.rbegin()->first;
}
std::optional<double> CueSheet::nextNumber(double after) const {
    auto q = sanitiseCueNumber(after);
    if (!q) return std::nullopt;
    auto it = cues_.upper_bound(*q);
    if (it == cues_.end()) return std::nullopt;
    return it->first;
}
std::optional<double> CueSheet::previousNumber(double before) const {
    auto q = sanitiseCueNumber(before);
    if (!q) return std::nullopt;
    auto it = cues_.lower_bound(*q);
    if (it == cues_.begin()) return std::nullopt;
    return std::prev(it)->first;
}
double CueSheet::nextFreeNumber(double from) const {
    double n = std::max(1.0, std::ceil(std::isfinite(from) ? from : 1.0));
    while (cues_.count(n) > 0) n += 1.0;
    return n;
}
std::optional<double> CueSheet::insertNumberBetween(double a, double b) const {
    const Cue* ca = find(a);
    const Cue* cb = find(b);
    if (!ca || !cb || ca->number >= cb->number) return std::nullopt;
    // Must be adjacent cues: nothing between them.
    if (nextNumber(ca->number) != std::optional<double>(cb->number))
        return std::nullopt;
    double mid = std::round((ca->number + cb->number) * 500.0) / 1000.0;
    if (mid <= ca->number || mid >= cb->number) return std::nullopt;
    return mid;
}
bool CueSheet::moveCue(double from, double to, bool overwrite) {
    const Cue* src = find(from);
    auto q = sanitiseCueNumber(to);
    if (!src || !q || src->locked) return false;
    if (nearEqual(src->number, *q)) return true;
    Cue moved = *src;
    moved.number = *q;
    if (!addCue(moved, overwrite)) return false;
    cues_.erase(src->number);
    return true;
}
bool CueSheet::copyCue(double from, double to, bool overwrite) {
    const Cue* src = find(from);
    auto q = sanitiseCueNumber(to);
    if (!src || !q) return false;
    if (nearEqual(src->number, *q)) return overwrite;
    Cue copied = *src;
    copied.number = *q;
    copied.locked = false;  // a copy starts unlocked
    return addCue(std::move(copied), overwrite);
}
std::map<double, double> CueSheet::renumberAll(double start, double step) {
    std::map<double, double> remap;
    auto qStart = sanitiseCueNumber(start);
    if (!qStart || !std::isfinite(step)) return remap;
    double qStep = std::round(step * 1000.0) / 1000.0;
    if (qStep < 0.001) return remap;
    double last = *qStart + qStep * static_cast<double>(
                                      cues_.empty() ? 0 : cues_.size() - 1);
    if (!sanitiseCueNumber(last)) return remap;
    for (const auto& [number, cue] : cues_) {
        (void)number;
        if (cue.locked) return {};
    }
    std::map<double, Cue> next;
    double n = *qStart;
    for (const auto& [number, cue] : cues_) {
        Cue moved = cue;
        moved.number = n;
        remap[number] = n;
        next[n] = std::move(moved);
        n = std::round((n + qStep) * 1000.0) / 1000.0;
    }
    cues_ = std::move(next);
    return remap;
}
BatchReport CueSheet::updateCueValues(double number, const ValueMap& values) {
    Cue* cue = findMut(number);
    if (!cue) return fail("unknown cue");
    if (cue->locked) return fail("cue is locked");
    ValueMap clean = sanitiseValues(values);
    std::size_t applied = 0;
    for (const auto& [id, attrs] : clean)
        for (const auto& [attr, value] : attrs) {
            cue->values[id][attr] = value;
            cue->releases.erase({id, attr});
            ++applied;
        }
    return okReport(applied);
}
BatchReport CueSheet::removeCueValues(
    double number,
    const std::set<std::pair<FixtureId, std::string>>& keys) {
    Cue* cue = findMut(number);
    if (!cue) return fail("unknown cue");
    if (cue->locked) return fail("cue is locked");
    std::size_t removed = 0;
    for (const auto& [id, rawAttr] : keys) {
        std::string attr = prog2::normalizeAttr(rawAttr);
        auto fi = cue->values.find(id);
        if (fi != cue->values.end() && fi->second.erase(attr) > 0) ++removed;
    }
    pruneEmptyValues(cue->values);
    return okReport(removed);
}

ValueMap CueSheet::fold(double limit, bool inclusive) const {
    ValueMap state;
    // Pending cue-only revert: keys touched, with prior values.
    std::set<std::pair<FixtureId, std::string>> revertKeys;
    ValueMap revertValues;
    bool hasRevert = false;
    auto applyRevert = [&] {
        if (!hasRevert) return;
        for (const auto& [id, attr] : revertKeys) {
            auto fi = revertValues.find(id);
            if (fi != revertValues.end() && fi->second.count(attr) > 0)
                state[id][attr] = fi->second.at(attr);
            else if (auto si = state.find(id); si != state.end())
                si->second.erase(attr);
        }
        pruneEmptyValues(state);
        hasRevert = false;
        revertKeys.clear();
        revertValues.clear();
    };
    for (const auto& [number, cue] : cues_) {
        if (number > limit || (!inclusive && nearEqual(number, limit))) break;
        applyRevert();
        if (cue.block) state.clear();
        std::set<std::pair<FixtureId, std::string>> touched = cue.releases;
        for (const auto& [id, attrs] : cue.values)
            for (const auto& [attr, value] : attrs) {
                (void)value;
                touched.insert({id, attr});
            }
        ValueMap before;
        if (cue.cueOnly)
            for (const auto& [id, attr] : touched) {
                auto fi = state.find(id);
                if (fi != state.end() && fi->second.count(attr) > 0)
                    before[id][attr] = fi->second.at(attr);
            }
        for (const auto& [id, attr] : cue.releases) {
            auto fi = state.find(id);
            if (fi != state.end()) fi->second.erase(attr);
        }
        for (const auto& [id, attrs] : cue.values)
            for (const auto& [attr, value] : attrs) state[id][attr] = value;
        pruneEmptyValues(state);
        if (cue.cueOnly) {
            revertKeys = std::move(touched);
            revertValues = std::move(before);
            hasRevert = true;
        }
    }
    if (!inclusive) applyRevert();  // state before `limit` reverts cue-only
    return state;
}
ValueMap CueSheet::trackedStateAt(double number) const {
    auto q = sanitiseCueNumber(number);
    if (!q || !find(*q)) return {};
    return fold(*q, true);
}
ValueMap CueSheet::trackedStateBefore(double number) const {
    auto q = sanitiseCueNumber(number);
    if (!q) return {};
    return fold(*q, false);
}
prog5::StateDiff CueSheet::diffAt(double number) const {
    if (!find(number)) return {};
    return prog5::diffValueMaps(trackedStateBefore(number),
                                 trackedStateAt(number));
}
std::vector<double> CueSheet::deleteImpact(double number) const {
    std::vector<double> out;
    const Cue* target = find(number);
    if (!target) return out;
    CueSheet without = *this;
    without.cues_.erase(target->number);
    for (const auto& [n, cue] : cues_) {
        (void)cue;
        ValueMap withState = trackedStateAt(n);
        ValueMap withoutState =
            nearEqual(n, target->number) ? ValueMap{}
                                         : without.trackedStateAt(n);
        if (!prog5::diffValueMaps(withState, withoutState).identical() ||
            nearEqual(n, target->number))
            out.push_back(n);
    }
    return out;
}
BatchReport CueSheet::storeFromDesk(const prog2::ProgrammerDesk& desk,
                                    double number,
                                    const CueStoreOptions& options) {
    auto q = sanitiseCueNumber(number);
    if (!q) return fail("invalid cue number");
    const Cue* existing = find(*q);
    if (existing && !options.overwrite) return fail("cue already exists");
    if (existing && existing->locked) return fail("cue is locked");
    ValueMap captured =
        activeValuesOf(desk.activeProgrammer().state());
    if (options.selectedOnly) {
        const Selection& sel = desk.activeProgrammer().selection();
        for (auto it = captured.begin(); it != captured.end();)
            it = sel.contains(it->first) ? std::next(it) : captured.erase(it);
    }
    Cue cue;
    cue.number = *q;
    cue.cueOnly = options.mode == CueStoreMode::CueOnly;
    cue.block = options.mode == CueStoreMode::Block;
    if (options.mode == CueStoreMode::Block || !options.deltaOnly) {
        cue.values = captured;
    } else {
        ValueMap prev = trackedStateBefore(*q);
        for (const auto& [id, attrs] : captured)
            for (const auto& [attr, value] : attrs) {
                auto fi = prev.find(id);
                bool same = fi != prev.end() && fi->second.count(attr) > 0 &&
                            nearEqual(fi->second.at(attr), value);
                if (!same) cue.values[id][attr] = value;
            }
    }
    if (cue.values.empty())
        return fail(captured.empty() ? "nothing programmed to store"
                                     : "no change vs tracked state");
    cue.label = options.label;
    cue.tag = options.tag;
    cue.fade = options.fade;
    cue.delay = options.delay;
    cue.follow = options.follow;
    if (existing) {  // keep identity/timing the caller did not specify
        if (cue.label.empty()) cue.label = existing->label;
        if (cue.tag.empty()) cue.tag = existing->tag;
        if (cue.fade == 0.0 && cue.delay == 0.0 && !cue.follow) {
            cue.fade = existing->fade;
            cue.delay = existing->delay;
            cue.follow = existing->follow;
        }
        cue.notes = existing->notes;
    }
    std::size_t stored = cue.valueCount();
    std::size_t skipped = countValues(captured) - stored;
    if (!addCue(std::move(cue), options.overwrite))
        return fail("cue store refused");
    return okReport(stored, skipped);
}
EditReport CueSheet::applyToDesk(prog2::ProgrammerDesk& desk, double number,
                                 bool merge, bool selectFixtures) const {
    EditReport report;
    report.blind = desk.blind();
    if (!find(number)) return report;
    ValueMap tracked = trackedStateAt(number);
    const ValueMap& park = desk.park.values();
    return editActive(desk, [&](prog2::ProgrammerState& state,
                                EditReport& rep) {
        if (!merge) state.entries.clear();
        for (const auto& [id, attrs] : tracked)
            for (const auto& [attr, value] : attrs) {
                auto pi = park.find(id);
                if (pi != park.end() && pi->second.count(attr) > 0) {
                    ++rep.skippedParked;
                    continue;
                }
                auto& entry = state.entries[id][attr];
                entry.value = value;
                entry.active = true;
                ++rep.applied;
            }
        if (selectFixtures) {
            std::vector<FixtureId> fixtures;
            for (const auto& [id, attrs] : tracked) {
                (void)attrs;
                fixtures.push_back(id);
            }
            if (merge)
                fixtures = prog2::unionOrdered(state.selection.ids(),
                                               fixtures);
            state.selection.set(fixtures);
            if (rep.applied == 0) rep.applied = 1;  // selection-only step
        }
    });
}
std::vector<CueScheduleEvent> CueSheet::schedule(double manualGap) const {
    std::vector<CueScheduleEvent> out;
    double gap = prog2::clampTime(manualGap);
    double start = 0.0;
    bool automatic = false;
    for (const auto& [number, cue] : cues_) {
        out.push_back({number, start, start + cue.delay + cue.fade,
                       automatic});
        if (cue.follow) {
            start += *cue.follow;
            automatic = true;
        } else {
            start += gap;
            automatic = false;
        }
    }
    return out;
}
ValueMap CueSheet::sampleAt(double time, double manualGap) const {
    if (!std::isfinite(time) || time < 0.0 || cues_.empty()) return {};
    std::vector<CueScheduleEvent> events = schedule(manualGap);
    const CueScheduleEvent* current = nullptr;
    for (const CueScheduleEvent& e : events)
        if (e.start <= time) current = &e;
    if (!current) return {};
    const Cue* cue = find(current->number);
    ValueMap curr = trackedStateAt(current->number);
    double elapsed = time - current->start - cue->delay;
    double progress =
        cue->fade <= 0.0 ? (elapsed >= 0.0 ? 1.0 : 0.0)
                         : std::clamp(elapsed / cue->fade, 0.0, 1.0);
    if (progress >= 1.0) return curr;
    ValueMap prev = trackedStateBefore(current->number);
    ValueMap out = curr;
    std::set<FixtureId> fixtures;
    for (const auto& [id, attrs] : prev) { (void)attrs; fixtures.insert(id); }
    for (const auto& [id, attrs] : curr) { (void)attrs; fixtures.insert(id); }
    for (FixtureId id : fixtures) {
        std::set<std::string> attrs;
        if (prev.count(id))
            for (const auto& [a, v] : prev[id]) { (void)v; attrs.insert(a); }
        if (curr.count(id))
            for (const auto& [a, v] : curr[id]) { (void)v; attrs.insert(a); }
        for (const std::string& attr : attrs) {
            std::optional<double> from, to;
            if (prev.count(id) && prev[id].count(attr)) from = prev[id][attr];
            if (curr.count(id) && curr[id].count(attr)) to = curr[id][attr];
            if (from && to && nearEqual(*from, *to)) continue;
            double a = from.value_or(0.0), b = to.value_or(0.0);
            out[id][attr] = prog2::clamp01(a + (b - a) * progress);
        }
    }
    pruneEmptyValues(out);
    return out;
}
std::vector<std::string> CueSheet::validate() const {
    std::vector<std::string> problems;
    std::map<std::string, double> labels;
    for (const auto& [number, cue] : cues_) {
        std::string at = "cue " + std::to_string(number) + ": ";
        if (cue.values.empty() && cue.releases.empty())
            problems.push_back(at + "empty cue");
        if (cue.block && cue.values.empty())
            problems.push_back(at + "block cue asserts nothing");
        if (cue.follow && *cue.follow < cue.delay + cue.fade)
            problems.push_back(at + "follow starts before fade completes");
        for (const auto& [id, attr] : cue.releases) {
            auto fi = cue.values.find(id);
            if (fi != cue.values.end() && fi->second.count(attr) > 0)
                problems.push_back(at + "release shadowed by value");
        }
        std::string label = lowerTrim(cue.label);
        if (!label.empty()) {
            if (labels.count(label) > 0)
                problems.push_back(at + "duplicate label '" + cue.label + "'");
            labels[label] = number;
        }
    }
    if (!cues_.empty() && cues_.rbegin()->second.cueOnly)
        problems.push_back("last cue is cue-only (nothing reverts it)");
    return problems;
}

// ================================================= calibration + home
double applyCalibrationValue(double value, const AttrCalibration& cal) {
    double v = prog2::clamp01(value);
    double deadband = std::clamp(std::isfinite(cal.deadband) ? cal.deadband
                                                             : 0.0,
                                 0.0, 1.0);
    if (v <= deadband) v = 0.0;
    else if (v >= 1.0 - deadband) v = 1.0;
    if (cal.invert) v = 1.0 - v;
    double gamma = std::isfinite(cal.gamma) && cal.gamma > 0.0 ? cal.gamma
                                                                : 1.0;
    v = std::pow(v, gamma);
    double lo = prog2::clamp01(cal.minOut), hi = prog2::clamp01(cal.maxOut);
    return prog2::clamp01(lo + (hi - lo) * v);
}
std::optional<double> defaultHomeValue(const std::string& attribute) {
    std::string a = prog2::normalizeAttr(attribute);
    if (a.empty()) return std::nullopt;
    switch (prog2::featureOf(a)) {
        case prog2::FeatureGroup::Position: return 0.5;
        case prog2::FeatureGroup::Dimmer:
        case prog2::FeatureGroup::Color:
        case prog2::FeatureGroup::Beam:
        case prog2::FeatureGroup::Focus: return 0.0;
        case prog2::FeatureGroup::Control:
        case prog2::FeatureGroup::Other: return std::nullopt;
    }
    return std::nullopt;
}
namespace {
AttrCalibration sanitiseCalibration(AttrCalibration cal) {
    cal.minOut = prog2::clamp01(cal.minOut);
    cal.maxOut = prog2::clamp01(cal.maxOut);
    if (!std::isfinite(cal.gamma) || cal.gamma <= 0.0) cal.gamma = 1.0;
    cal.gamma = std::min(cal.gamma, 10.0);
    cal.deadband = std::clamp(std::isfinite(cal.deadband) ? cal.deadband
                                                          : 0.0,
                              0.0, 1.0);
    cal.home = prog2::clamp01(cal.home);
    return cal;
}
FixtureProfile sanitiseProfile(FixtureProfile profile) {
    std::map<std::string, AttrCalibration> clean;
    for (const auto& [attr, cal] : profile.attributes) {
        std::string a = prog2::normalizeAttr(attr);
        if (!a.empty()) clean[a] = sanitiseCalibration(cal);
    }
    profile.attributes = std::move(clean);
    return profile;
}
} // namespace

bool CalibrationBook::add(FixtureProfile profile, bool replace) {
    if (!prog2::validFixture(profile.id)) return false;
    if (profiles_.count(profile.id) > 0 && !replace) return false;
    profiles_[profile.id] = sanitiseProfile(std::move(profile));
    return true;
}
bool CalibrationBook::remove(FixtureId id) {
    return profiles_.erase(id) > 0;
}
bool CalibrationBook::setCalibration(FixtureId id, const std::string& attr,
                                     AttrCalibration cal) {
    std::string a = prog2::normalizeAttr(attr);
    if (!prog2::validFixture(id) || a.empty()) return false;
    FixtureProfile& profile = profiles_[id];
    profile.id = id;
    profile.attributes[a] = sanitiseCalibration(cal);
    return true;
}
bool CalibrationBook::removeCalibration(FixtureId id,
                                        const std::string& attr) {
    auto it = profiles_.find(id);
    if (it == profiles_.end()) return false;
    return it->second.attributes.erase(prog2::normalizeAttr(attr)) > 0;
}
bool CalibrationBook::setHome(FixtureId id, const std::string& attr,
                              double home) {
    std::string a = prog2::normalizeAttr(attr);
    if (!prog2::validFixture(id) || a.empty()) return false;
    FixtureProfile& profile = profiles_[id];
    profile.id = id;
    AttrCalibration& cal = profile.attributes[a];
    cal.hasHome = true;
    cal.home = prog2::clamp01(home);
    return true;
}
const FixtureProfile* CalibrationBook::find(FixtureId id) const {
    auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}
const AttrCalibration* CalibrationBook::calibration(
    FixtureId id, const std::string& attr) const {
    const FixtureProfile* profile = find(id);
    if (!profile) return nullptr;
    auto it = profile->attributes.find(prog2::normalizeAttr(attr));
    return it == profile->attributes.end() ? nullptr : &it->second;
}
std::vector<FixtureProfile> CalibrationBook::list() const {
    std::vector<FixtureProfile> out;
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        out.push_back(profile);
    }
    return out;
}
std::optional<double> CalibrationBook::homeValue(
    FixtureId id, const std::string& attr) const {
    if (const AttrCalibration* cal = calibration(id, attr))
        if (cal->hasHome) return cal->home;
    return defaultHomeValue(attr);
}
ValueMap CalibrationBook::homeValues(
    const std::vector<FixtureId>& fixtures,
    const std::set<std::string>& attributes) const {
    ValueMap out;
    for (FixtureId id : dedupeValid(fixtures)) {
        std::set<std::string> attrs;
        for (const std::string& a : attributes) {
            std::string n = prog2::normalizeAttr(a);
            if (!n.empty()) attrs.insert(n);
        }
        if (const FixtureProfile* profile = find(id))
            for (const auto& [attr, cal] : profile->attributes)
                if (cal.hasHome) attrs.insert(attr);
        for (const std::string& attr : attrs)
            if (auto home = homeValue(id, attr)) out[id][attr] = *home;
    }
    pruneEmptyValues(out);
    return out;
}
ValueMap CalibrationBook::applyToValues(const ValueMap& values,
                                        const ValueMap& park) const {
    ValueMap out = values;
    for (auto& [id, attrs] : out)
        for (auto& [attr, value] : attrs) {
            auto pi = park.find(id);
            if (pi != park.end() && pi->second.count(attr) > 0) continue;
            if (const AttrCalibration* cal = calibration(id, attr))
                value = applyCalibrationValue(value, *cal);
        }
    return out;
}
void CalibrationBook::applyToResolved(ResolvedMap& resolved,
                                      const ValueMap& park) const {
    for (auto& [id, attrs] : resolved)
        for (auto& [attr, resolvedValue] : attrs) {
            auto pi = park.find(id);
            if (pi != park.end() && pi->second.count(attr) > 0) continue;
            if (const AttrCalibration* cal = calibration(id, attr))
                resolvedValue.value =
                    applyCalibrationValue(resolvedValue.value, *cal);
        }
}
std::vector<std::string> CalibrationBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [id, profile] : profiles_)
        for (const auto& [attr, cal] : profile.attributes) {
            std::string at = "fixture " + std::to_string(id) + " " + attr +
                             ": ";
            if (nearEqual(cal.minOut, cal.maxOut))
                problems.push_back(at + "stuck output range (min == max)");
            else if (cal.minOut > cal.maxOut)
                problems.push_back(at + "inverted output range");
            if (cal.deadband >= 0.5)
                problems.push_back(at + "deadband swallows the whole range");
            if (cal.hasHome) {
                double out = applyCalibrationValue(cal.home, cal);
                if (nearEqual(out, prog2::clamp01(cal.minOut)) ||
                    nearEqual(out, prog2::clamp01(cal.maxOut)))
                    if (!nearEqual(cal.minOut, cal.maxOut))
                        problems.push_back(
                            at + "home calibrates to a range end");
            }
        }
    return problems;
}
EditReport goHome(prog2::ProgrammerDesk& desk, const CalibrationBook& book,
                  const std::vector<FixtureId>& fixtures,
                  const std::set<std::string>& attributes) {
    const ValueMap& park = desk.park.values();
    return editActive(desk, [&](prog2::ProgrammerState& state,
                                EditReport& rep) {
        std::vector<FixtureId> targets = fixtures.empty()
                                             ? state.selection.ids()
                                             : dedupeValid(fixtures);
        for (FixtureId id : targets) {
            std::set<std::string> attrs;
            for (const std::string& a : attributes) {
                std::string n = prog2::normalizeAttr(a);
                if (!n.empty()) attrs.insert(n);
            }
            if (attributes.empty()) {
                if (const FixtureProfile* profile = book.find(id))
                    for (const auto& [attr, cal] : profile->attributes)
                        if (cal.hasHome) attrs.insert(attr);
                auto fi = state.entries.find(id);
                if (fi != state.entries.end())
                    for (const auto& [attr, entry] : fi->second) {
                        (void)entry;
                        attrs.insert(attr);
                    }
            }
            for (const std::string& attr : attrs) {
                auto home = book.homeValue(id, attr);
                if (!home) continue;
                auto pi = park.find(id);
                if (pi != park.end() && pi->second.count(attr) > 0) {
                    ++rep.skippedParked;
                    continue;
                }
                auto& entry = state.entries[id][attr];
                entry.value = *home;
                entry.active = true;
                ++rep.applied;
            }
        }
    });
}

// ======================================================== look library
std::size_t Look::activeValueCount() const {
    return countValues(activeValuesOf(state));
}
namespace {
Look sanitiseLook(Look look) {
    sanitiseState(look.state);
    std::set<std::string> tags;
    for (const std::string& tag : look.tags) {
        std::string t = lowerTrim(tag);
        if (!t.empty()) tags.insert(t);
    }
    look.tags = std::move(tags);
    return look;
}
} // namespace

Look* LookBook::findMut(int id) {
    auto it = looks_.find(id);
    return it == looks_.end() ? nullptr : &it->second;
}
const Look* LookBook::find(int id) const {
    auto it = looks_.find(id);
    return it == looks_.end() ? nullptr : &it->second;
}
const Look* LookBook::findByName(const std::string& name) const {
    for (const auto& [id, look] : looks_) {
        (void)id;
        if (lowerTrim(look.name) == lowerTrim(name)) return &look;
    }
    return nullptr;
}
bool LookBook::add(Look look, bool replace, bool force) {
    if (look.id <= 0 || trim(look.name).empty()) return false;
    auto it = looks_.find(look.id);
    if (it != looks_.end()) {
        if (!replace) return false;
        if (it->second.locked && !force) return false;
    }
    for (const auto& [id, other] : looks_)
        if (id != look.id && lowerTrim(other.name) == lowerTrim(look.name))
            return false;
    looks_[look.id] = sanitiseLook(std::move(look));
    return true;
}
bool LookBook::remove(int id, bool force) {
    const Look* look = find(id);
    if (!look || (look->locked && !force)) return false;
    looks_.erase(id);
    return true;
}
bool LookBook::rename(int id, std::string name) {
    Look* look = findMut(id);
    if (!look || trim(name).empty()) return false;
    for (const auto& [otherId, other] : looks_)
        if (otherId != id && lowerTrim(other.name) == lowerTrim(name))
            return false;
    look->name = std::move(name);
    return true;
}
bool LookBook::setLocked(int id, bool locked) {
    Look* look = findMut(id);
    if (!look) return false;
    look->locked = locked;
    return true;
}
bool LookBook::addTag(int id, std::string tag) {
    Look* look = findMut(id);
    std::string t = lowerTrim(tag);
    if (!look || t.empty()) return false;
    return look->tags.insert(t).second;
}
bool LookBook::removeTag(int id, std::string tag) {
    Look* look = findMut(id);
    if (!look) return false;
    return look->tags.erase(lowerTrim(tag)) > 0;
}
std::vector<Look> LookBook::list() const {
    std::vector<Look> out;
    for (const auto& [id, look] : looks_) {
        (void)id;
        out.push_back(look);
    }
    return out;
}
std::vector<Look> LookBook::search(const std::string& needle) const {
    std::vector<Look> out;
    for (const Look& look : list()) {
        bool hit = containsCi(look.name, needle) ||
                   containsCi(look.notes, needle);
        for (const std::string& tag : look.tags)
            hit = hit || containsCi(tag, needle);
        if (hit) out.push_back(look);
    }
    return out;
}
std::vector<Look> LookBook::withAllTags(
    const std::set<std::string>& tags) const {
    std::set<std::string> wanted;
    for (const std::string& t : tags) wanted.insert(lowerTrim(t));
    std::vector<Look> out;
    for (const Look& look : list())
        if (std::includes(look.tags.begin(), look.tags.end(), wanted.begin(),
                          wanted.end()))
            out.push_back(look);
    return out;
}
std::vector<Look> LookBook::withAnyTag(
    const std::set<std::string>& tags) const {
    std::vector<Look> out;
    for (const Look& look : list())
        for (const std::string& t : tags)
            if (look.tags.count(lowerTrim(t)) > 0) {
                out.push_back(look);
                break;
            }
    return out;
}
std::set<std::string> LookBook::allTags() const {
    std::set<std::string> out;
    for (const auto& [id, look] : looks_) {
        (void)id;
        out.insert(look.tags.begin(), look.tags.end());
    }
    return out;
}
std::optional<int> LookBook::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < 1000000; ++id)
        if (looks_.count(id) == 0) return id;
    return std::nullopt;
}
BatchReport LookBook::captureFrom(const prog2::ProgrammerDesk& desk, int id,
                                  std::string name, bool replace) {
    const Look* existing = find(id);
    if (existing && !replace) return fail("look already exists");
    if (existing && existing->locked) return fail("look is locked");
    Look look;
    look.id = id;
    look.name = std::move(name);
    look.state = desk.activeProgrammer().state();
    if (existing) {
        look.tags = existing->tags;
        look.color = existing->color;
        look.notes = existing->notes;
        look.revision = existing->revision + 1;
    }
    std::size_t values = look.activeValueCount();
    if (!add(std::move(look), replace)) return fail("invalid look");
    return okReport(values);
}
BatchReport LookBook::applyTo(prog2::ProgrammerDesk& desk, int id,
                              bool merge) const {
    const Look* look = find(id);
    if (!look) return fail("unknown look");
    const ValueMap& park = desk.park.values();
    std::size_t skipped = 0;
    EditReport rep = editActive(
        desk, [&](prog2::ProgrammerState& state, EditReport& report) {
            if (!merge) {
                prog2::ProgrammerState next = look->state;
                // Parked parameters keep the programmer's own entry.
                for (const auto& [fid, attrs] : park)
                    for (const auto& [attr, value] : attrs) {
                        (void)value;
                        auto cur = state.entries.find(fid);
                        bool had = cur != state.entries.end() &&
                                   cur->second.count(attr) > 0;
                        auto nxt = next.entries.find(fid);
                        bool wants = nxt != next.entries.end() &&
                                     nxt->second.count(attr) > 0;
                        if (wants) ++skipped;
                        if (had)
                            next.entries[fid][attr] = cur->second.at(attr);
                        else if (wants)
                            next.entries[fid].erase(attr);
                    }
                pruneEmptyEntries(next.entries);
                report.applied = countValues(activeValuesOf(next)) + 1;
                state = std::move(next);
            } else {
                for (const auto& [fid, attrs] : look->state.entries)
                    for (const auto& [attr, entry] : attrs) {
                        auto pi = park.find(fid);
                        if (pi != park.end() && pi->second.count(attr) > 0) {
                            ++skipped;
                            continue;
                        }
                        state.entries[fid][attr] = entry;
                        ++report.applied;
                    }
                state.selection.set(prog2::unionOrdered(
                    state.selection.ids(), look->state.selection.ids()));
                if (report.applied == 0) report.applied = 1;
            }
        });
    BatchReport out = okReport(rep.applied, skipped);
    return out;
}
BatchReport LookBook::blend(int a, int b, double t, int newId,
                            std::string name) {
    const Look* la = find(a);
    const Look* lb = find(b);
    if (!la || !lb) return fail("unknown look");
    double tt = std::clamp(std::isfinite(t) ? t : 0.0, 0.0, 1.0);
    Look out;
    out.id = newId;
    out.name = std::move(name);
    out.tags = la->tags;
    out.tags.insert(lb->tags.begin(), lb->tags.end());
    out.color = la->color;
    out.state.selection.set(prog2::unionOrdered(
        la->state.selection.ids(), lb->state.selection.ids()));
    std::set<FixtureId> fixtures;
    for (const auto& [id, attrs] : la->state.entries) {
        (void)attrs;
        fixtures.insert(id);
    }
    for (const auto& [id, attrs] : lb->state.entries) {
        (void)attrs;
        fixtures.insert(id);
    }
    for (FixtureId id : fixtures) {
        std::set<std::string> attrs;
        if (la->state.entries.count(id))
            for (const auto& [attr, e] : la->state.entries.at(id)) {
                (void)e;
                attrs.insert(attr);
            }
        if (lb->state.entries.count(id))
            for (const auto& [attr, e] : lb->state.entries.at(id)) {
                (void)e;
                attrs.insert(attr);
            }
        for (const std::string& attr : attrs) {
            std::optional<prog2::AttrEntry> ea, eb;
            if (la->state.entries.count(id) &&
                la->state.entries.at(id).count(attr))
                ea = la->state.entries.at(id).at(attr);
            if (lb->state.entries.count(id) &&
                lb->state.entries.at(id).count(attr))
                eb = lb->state.entries.at(id).at(attr);
            if (tt == 0.0 && !ea) continue;
            if (tt == 1.0 && !eb) continue;
            prog2::AttrEntry entry;
            auto lerp = [tt](double x, double y) { return x + (y - x) * tt; };
            entry.value = prog2::clamp01(
                lerp(ea ? ea->value : 0.0, eb ? eb->value : 0.0));
            entry.fade = prog2::clampTime(
                lerp(ea ? ea->fade : 0.0, eb ? eb->fade : 0.0));
            entry.delay = prog2::clampTime(
                lerp(ea ? ea->delay : 0.0, eb ? eb->delay : 0.0));
            entry.active = (ea && ea->active) || (eb && eb->active);
            out.state.entries[id][attr] = entry;
        }
    }
    std::size_t values = out.activeValueCount();
    if (!add(std::move(out))) return fail("invalid or duplicate look");
    return okReport(values);
}
std::optional<prog5::StateDiff> LookBook::diffLooks(int a, int b) const {
    const Look* la = find(a);
    const Look* lb = find(b);
    if (!la || !lb) return std::nullopt;
    return prog5::diffStates(la->state, lb->state);
}
double valueSimilarity(const ValueMap& a, const ValueMap& b) {
    std::set<std::pair<FixtureId, std::string>> keys;
    for (const auto& [id, attrs] : a)
        for (const auto& [attr, v] : attrs) {
            (void)v;
            keys.insert({id, attr});
        }
    for (const auto& [id, attrs] : b)
        for (const auto& [attr, v] : attrs) {
            (void)v;
            keys.insert({id, attr});
        }
    if (keys.empty()) return 1.0;
    double total = 0.0;
    for (const auto& [id, attr] : keys) {
        double va = 0.0, vb = 0.0;
        if (a.count(id) && a.at(id).count(attr)) va = a.at(id).at(attr);
        if (b.count(id) && b.at(id).count(attr)) vb = b.at(id).at(attr);
        total += std::abs(va - vb);
    }
    return std::clamp(1.0 - total / static_cast<double>(keys.size()), 0.0,
                      1.0);
}
std::optional<double> LookBook::similarity(int a, int b) const {
    const Look* la = find(a);
    const Look* lb = find(b);
    if (!la || !lb) return std::nullopt;
    return valueSimilarity(activeValuesOf(la->state),
                           activeValuesOf(lb->state));
}
std::vector<std::pair<int, double>> LookBook::nearest(
    int id, std::size_t limit) const {
    std::vector<std::pair<int, double>> out;
    if (!find(id)) return out;
    for (const auto& [otherId, look] : looks_) {
        (void)look;
        if (otherId == id) continue;
        out.push_back({otherId, similarity(id, otherId).value_or(0.0)});
    }
    std::sort(out.begin(), out.end(), [](const auto& x, const auto& y) {
        if (!nearEqual(x.second, y.second)) return x.second > y.second;
        return x.first < y.first;
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}
std::vector<std::pair<int, int>> LookBook::duplicates(double epsilon) const {
    std::vector<std::pair<int, int>> out;
    std::vector<int> ids;
    for (const auto& [id, look] : looks_) {
        (void)look;
        ids.push_back(id);
    }
    for (std::size_t i = 0; i < ids.size(); ++i)
        for (std::size_t j = i + 1; j < ids.size(); ++j)
            if (similarity(ids[i], ids[j]).value_or(0.0) >= 1.0 - epsilon)
                out.push_back({ids[i], ids[j]});
    return out;
}
std::vector<std::string> LookBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, look] : looks_) {
        if (look.activeValueCount() == 0)
            problems.push_back("look " + std::to_string(id) + " '" +
                               look.name + "' holds no active values");
        if (!names.insert(lowerTrim(look.name)).second)
            problems.push_back("duplicate look name '" + look.name + "'");
    }
    return problems;
}

// ==================================================== show-wide remap
RemapPlan RemapPlan::swapFixtures(FixtureId a, FixtureId b) {
    RemapPlan plan;
    plan.fixtures[a] = b;
    plan.fixtures[b] = a;
    return plan;
}
RemapPlan RemapPlan::shiftFixtures(const std::vector<FixtureId>& ids,
                                   int delta) {
    RemapPlan plan;
    for (FixtureId id : ids) plan.fixtures[id] = id + delta;
    return plan;
}
RemapPlan RemapPlan::renameAttribute(std::string from, std::string to) {
    RemapPlan plan;
    plan.attributes[std::move(from)] = std::move(to);
    return plan;
}
std::size_t RemapReport::totalTouched() const {
    std::size_t n = 0;
    for (const auto& [container, count] : touched) {
        (void)container;
        n += count;
    }
    return n;
}

namespace {
FixtureId mapFixture(const RemapPlan& plan, FixtureId id) {
    auto it = plan.fixtures.find(id);
    return it == plan.fixtures.end() ? id : it->second;
}
std::string mapAttr(const RemapPlan& plan, const std::string& attr) {
    auto it = plan.attributes.find(attr);
    return it == plan.attributes.end() ? attr : it->second;
}
// Rewrite a value map. Non-moving entries land first, so with
// allowMerge an existing unremapped target wins over a remapped
// source; without it the plan is refused before commit anyway.
// Returns how many entries moved.
std::size_t remapValues(ValueMap& values, const RemapPlan& plan) {
    ValueMap out;
    std::size_t moved = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& [id, attrs] : values)
            for (const auto& [attr, value] : attrs) {
                FixtureId nid = mapFixture(plan, id);
                std::string nattr = mapAttr(plan, attr);
                bool moving = nid != id || nattr != attr;
                if (moving != (pass == 1)) continue;
                if (moving) ++moved;
                if (out[nid].count(nattr) == 0) out[nid][nattr] = value;
            }
    pruneEmptyValues(out);
    values = std::move(out);
    return moved;
}
std::size_t remapEntries(EntryMap& entries, const RemapPlan& plan) {
    EntryMap out;
    std::size_t moved = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& [id, attrs] : entries)
            for (const auto& [attr, entry] : attrs) {
                FixtureId nid = mapFixture(plan, id);
                std::string nattr = mapAttr(plan, attr);
                bool moving = nid != id || nattr != attr;
                if (moving != (pass == 1)) continue;
                if (moving) ++moved;
                if (out[nid].count(nattr) == 0) out[nid][nattr] = entry;
            }
    pruneEmptyEntries(out);
    entries = std::move(out);
    return moved;
}
std::size_t remapIdList(std::vector<FixtureId>& ids, const RemapPlan& plan) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    std::size_t moved = 0;
    for (FixtureId id : ids) {
        FixtureId nid = mapFixture(plan, id);
        if (nid != id) ++moved;
        if (seen.insert(nid).second) out.push_back(nid);
    }
    ids = std::move(out);
    return moved;
}
std::size_t remapIdSet(std::set<FixtureId>& ids, const RemapPlan& plan) {
    std::set<FixtureId> out;
    std::size_t moved = 0;
    for (FixtureId id : ids) {
        FixtureId nid = mapFixture(plan, id);
        if (nid != id) ++moved;
        out.insert(nid);
    }
    ids = std::move(out);
    return moved;
}
std::size_t remapAttrSet(std::set<std::string>& attrs,
                         const RemapPlan& plan) {
    std::set<std::string> out;
    std::size_t moved = 0;
    for (const std::string& attr : attrs) {
        std::string nattr = mapAttr(plan, attr);
        if (nattr != attr) ++moved;
        out.insert(nattr);
    }
    attrs = std::move(out);
    return moved;
}
std::size_t remapAttrValues(std::map<std::string, double>& values,
                            const RemapPlan& plan) {
    std::map<std::string, double> out;
    std::size_t moved = 0;
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& [attr, value] : values) {
            std::string nattr = mapAttr(plan, prog2::normalizeAttr(attr));
            bool moving = nattr != prog2::normalizeAttr(attr);
            if (moving != (pass == 1)) continue;
            if (moving) ++moved;
            if (out.count(nattr) == 0) out[nattr] = value;
        }
    values = std::move(out);
    return moved;
}
std::size_t remapState(prog2::ProgrammerState& state,
                       const RemapPlan& plan) {
    std::vector<FixtureId> selection = state.selection.ids();
    std::size_t moved = remapIdList(selection, plan);
    state.selection.set(selection);
    moved += remapEntries(state.entries, plan);
    return moved;
}
bool smartHasIdRange(const prog4::SmartRule& rule) {
    if (rule.kind == prog4::SmartRule::Kind::IdRange) return true;
    for (const prog4::SmartRule& child : rule.children)
        if (smartHasIdRange(child)) return true;
    return false;
}

struct Presence {
    std::set<FixtureId> fixtures;
    std::set<std::string> attributes;
    void values(const ValueMap& map) {
        for (const auto& [id, attrs] : map) {
            if (prog2::validFixture(id)) fixtures.insert(id);
            for (const auto& [attr, v] : attrs) {
                (void)v;
                attributes.insert(prog2::normalizeAttr(attr));
            }
        }
    }
    void entries(const EntryMap& map) {
        for (const auto& [id, attrs] : map) {
            if (prog2::validFixture(id)) fixtures.insert(id);
            for (const auto& [attr, e] : attrs) {
                (void)e;
                attributes.insert(prog2::normalizeAttr(attr));
            }
        }
    }
    void state(const prog2::ProgrammerState& s) {
        for (FixtureId id : s.selection.ids()) fixtures.insert(id);
        entries(s.entries);
    }
    void ids(const std::vector<FixtureId>& list) {
        for (FixtureId id : list)
            if (prog2::validFixture(id)) fixtures.insert(id);
    }
};

Presence collectPresence(const prog5::Prog5Desk& desk,
                         const CueSheet* cues,
                         const CalibrationBook* calibration,
                         const LookBook* looks) {
    Presence p;
    const prog2::ProgrammerDesk& d = desk.prog4.prog3.desk;
    p.state(d.live.state());
    p.values(d.park.values());
    for (const auto& [id, group] : d.groups.groups()) {
        (void)id;
        p.ids(group.fixtures);
    }
    for (const prog2::Layer& layer : d.layers.list()) p.values(layer.values);
    if (d.highlight.current()) p.fixtures.insert(*d.highlight.current());
    for (const auto& [attr, v] : d.highlight.config.values) {
        (void)v;
        p.attributes.insert(prog2::normalizeAttr(attr));
    }
    const prog3::Prog3Desk& p3 = desk.prog4.prog3;
    for (const auto& [pool, presets] : p3.presets.pools()) {
        (void)pool;
        for (const auto& [slot, preset] : presets) {
            (void)slot;
            p.values(preset.values);
        }
    }
    for (const prog3::AttributeGroup& group : p3.groups.groups())
        for (const std::string& attr : group.attributes)
            p.attributes.insert(attr);
    for (const prog3::EncoderBank& bank : p3.encoders.banks())
        for (const prog3::EncoderSlot& slot : bank.slots)
            if (slot.assigned()) p.attributes.insert(slot.attribute);
    for (const auto& [name, snap] : p3.blindWorkspace.snapshots()) {
        (void)name;
        p.state(snap.state);
    }
    if (p3.highlight.current()) p.fixtures.insert(*p3.highlight.current());
    p.ids(p3.solo.ids());
    for (const auto& [id, group] : desk.prog4.groups.groups()) {
        (void)id;
        p.ids(group.fixtures);
    }
    for (const prog4::FixtureInfo& info : desk.prog4.groups.catalog())
        if (prog2::validFixture(info.id)) p.fixtures.insert(info.id);
    for (const prog4::GridPlacement& placement :
         desk.prog4.grid.placements())
        p.fixtures.insert(placement.id);
    p.ids(desk.prog4.grid.selection());
    for (const auto& [id, world] : desk.worlds.worlds()) {
        (void)id;
        p.state(world.state);
        for (FixtureId f : world.filter.fixtures) p.fixtures.insert(f);
        for (const std::string& a : world.filter.attributes)
            p.attributes.insert(a);
    }
    for (const auto& [id, entry] : desk.selections.entries()) {
        (void)id;
        p.ids(entry.fixtures);
    }
    for (const auto& [id, node] : desk.history.nodes()) {
        (void)id;
        p.state(node.state);
    }
    if (cues)
        for (const auto& [number, cue] : cues->cues()) {
            (void)number;
            p.values(cue.values);
            for (const auto& [fid, attr] : cue.releases) {
                p.fixtures.insert(fid);
                p.attributes.insert(attr);
            }
        }
    if (calibration)
        for (const auto& [id, profile] : calibration->profiles()) {
            p.fixtures.insert(id);
            for (const auto& [attr, cal] : profile.attributes) {
                (void)cal;
                p.attributes.insert(attr);
            }
        }
    if (looks)
        for (const auto& [id, look] : looks->looks()) {
            (void)id;
            p.state(look.state);
        }
    p.attributes.erase("");
    return p;
}

// Normalise + validate a plan; fills problems, returns clean plan.
RemapPlan normalisePlan(const RemapPlan& plan,
                        std::vector<std::string>& problems) {
    RemapPlan clean;
    clean.allowMerge = plan.allowMerge;
    for (const auto& [from, to] : plan.fixtures) {
        if (!prog2::validFixture(from) || !prog2::validFixture(to)) {
            problems.push_back("invalid fixture remap " +
                               std::to_string(from) + " -> " +
                               std::to_string(to));
            continue;
        }
        if (from != to) clean.fixtures[from] = to;
    }
    for (const auto& [fromRaw, toRaw] : plan.attributes) {
        std::string from = prog2::normalizeAttr(fromRaw);
        std::string to = prog2::normalizeAttr(toRaw);
        if (from.empty() || to.empty()) {
            problems.push_back("invalid attribute remap '" + fromRaw +
                               "' -> '" + toRaw + "'");
            continue;
        }
        if (from == to) continue;
        auto it = clean.attributes.find(from);
        if (it != clean.attributes.end() && it->second != to) {
            problems.push_back("conflicting attribute remap for '" + from +
                               "'");
            continue;
        }
        clean.attributes[from] = to;
    }
    return clean;
}

// Rewrite every container of the copies; report counts/collisions.
RemapReport transformAll(prog5::Prog5Desk& desk, CueSheet* cues,
                         CalibrationBook* calibration, LookBook* looks,
                         const RemapPlan& rawPlan) {
    RemapReport report;
    RemapPlan plan = normalisePlan(rawPlan, report.problems);
    if (desk.prog4.prog3.desk.blind())
        report.problems.push_back(
            "desk is blind: commit or discard blind before remapping");
    if (plan.empty() && report.problems.empty())
        report.problems.push_back("empty remap plan");

    Presence presence = collectPresence(desk, cues, calibration, looks);
    std::map<FixtureId, std::size_t> fixtureTargets;
    for (const auto& [from, to] : plan.fixtures) {
        if (presence.fixtures.count(from) == 0) continue;
        ++fixtureTargets[to];
        if (presence.fixtures.count(to) > 0 &&
            plan.fixtures.count(to) == 0)
            ++report.collisions;
    }
    for (const auto& [to, sources] : fixtureTargets) {
        (void)to;
        if (sources > 1) report.collisions += sources - 1;
    }
    std::map<std::string, std::size_t> attrTargets;
    for (const auto& [from, to] : plan.attributes) {
        if (presence.attributes.count(from) == 0) continue;
        ++attrTargets[to];
        if (presence.attributes.count(to) > 0 &&
            plan.attributes.count(to) == 0)
            ++report.collisions;
    }
    for (const auto& [to, sources] : attrTargets) {
        (void)to;
        if (sources > 1) report.collisions += sources - 1;
    }
    if (report.collisions > 0 && !plan.allowMerge)
        report.problems.push_back(
            std::to_string(report.collisions) +
            " remap collision(s): target already holds data "
            "(allowMerge to merge, existing target wins)");

    auto note = [&](const std::string& container, std::size_t moved) {
        if (moved > 0) report.touched[container] += moved;
    };
    prog2::ProgrammerDesk& d = desk.prog4.prog3.desk;
    {
        prog2::ProgrammerState state = d.live.state();
        note("programmer", remapState(state, plan));
        // Direct state swap on the copy; undo cleared at commit.
        d.live.setHistoryLimit(0);
        d.live.restore(state);
        d.live.setHistoryLimit(100);
    }
    {
        ValueMap park = d.park.values();
        note("park", remapValues(park, plan));
        d.park.setValues(std::move(park));
    }
    {
        auto groups = d.groups.groups();
        std::size_t moved = 0;
        for (auto& [id, group] : groups) {
            (void)id;
            moved += remapIdList(group.fixtures, plan);
        }
        note("groups", moved);
        d.groups.setGroups(std::move(groups));
    }
    {
        std::vector<prog2::Layer> layers = d.layers.list();
        std::size_t moved = 0;
        for (prog2::Layer& layer : layers)
            moved += remapValues(layer.values, plan);
        note("layers", moved);
        d.layers.clear();
        for (prog2::Layer& layer : layers) d.layers.add(std::move(layer));
    }
    {
        std::size_t moved = remapAttrValues(d.highlight.config.values, plan);
        if (d.highlight.current()) {
            FixtureId nid = mapFixture(plan, *d.highlight.current());
            if (nid != *d.highlight.current()) {
                d.highlight.setCurrent(nid);
                ++moved;
            }
        }
        note("highlight", moved);
    }
    prog3::Prog3Desk& p3 = desk.prog4.prog3;
    {
        auto pools = p3.presets.pools();
        std::size_t moved = 0;
        for (auto& [pool, presets] : pools) {
            (void)pool;
            for (auto& [slot, preset] : presets) {
                (void)slot;
                moved += remapValues(preset.values, plan);
            }
        }
        note("presets", moved);
        p3.presets.setPools(std::move(pools));
    }
    {
        std::vector<prog3::AttributeGroup> groups = p3.groups.groups();
        std::size_t moved = 0;
        for (prog3::AttributeGroup& group : groups) {
            std::vector<std::string> attrs;
            std::set<std::string> seen;
            for (const std::string& attr : group.attributes) {
                std::string nattr = mapAttr(plan, attr);
                if (nattr != attr) ++moved;
                if (seen.insert(nattr).second) attrs.push_back(nattr);
            }
            group.attributes = std::move(attrs);
        }
        note("attributeGroups", moved);
        p3.groups.setGroups(std::move(groups));
    }
    {
        std::optional<int> activeBank = p3.encoders.activeBankId();
        std::size_t page = p3.encoders.page();
        std::vector<prog3::EncoderBank> banks = p3.encoders.banks();
        std::size_t moved = 0;
        for (prog3::EncoderBank& bank : banks)
            for (prog3::EncoderSlot& slot : bank.slots) {
                if (!slot.assigned()) continue;
                std::string nattr = mapAttr(plan, slot.attribute);
                if (nattr != slot.attribute) {
                    if (lowerTrim(slot.label) == slot.attribute)
                        slot.label = nattr;
                    slot.attribute = nattr;
                    ++moved;
                }
            }
        note("encoders", moved);
        p3.encoders.setBanks(std::move(banks));
        if (activeBank) p3.encoders.selectBank(*activeBank);
        p3.encoders.setPage(page);
    }
    {
        auto snapshots = p3.blindWorkspace.snapshots();
        std::size_t moved = 0;
        for (auto& [name, snap] : snapshots) {
            (void)name;
            moved += remapState(snap.state, plan);
        }
        note("blindSnapshots", moved);
        p3.blindWorkspace.setSnapshots(std::move(snapshots));
    }
    {
        std::size_t moved =
            remapAttrValues(p3.highlight.config.values, plan);
        if (p3.highlight.current()) {
            FixtureId nid = mapFixture(plan, *p3.highlight.current());
            if (nid != *p3.highlight.current()) {
                p3.highlight.setCurrent(nid);
                ++moved;
            }
        }
        note("highlightSession", moved);
        std::vector<FixtureId> solo = p3.solo.ids();
        note("solo", remapIdList(solo, plan));
        p3.solo.set(solo);
    }
    {
        auto groups = desk.prog4.groups.groups();
        std::size_t moved = 0;
        for (auto& [id, group] : groups) {
            if (group.smart && smartHasIdRange(*group.smart))
                report.warnings.push_back(
                    "smart group " + std::to_string(id) +
                    " has an id-range rule that remap does not rewrite");
            moved += remapIdList(group.fixtures, plan);
        }
        note("extGroups", moved);
        desk.prog4.groups.setGroups(std::move(groups));
        std::vector<prog4::FixtureInfo> catalog =
            desk.prog4.groups.catalog();
        std::vector<prog4::FixtureInfo> kept;
        std::set<FixtureId> seen;
        moved = 0;
        // Unremapped catalogue entries win their id under merge.
        for (int pass = 0; pass < 2; ++pass)
            for (prog4::FixtureInfo info : catalog) {
                FixtureId nid = mapFixture(plan, info.id);
                bool moving = nid != info.id;
                if (moving != (pass == 1)) continue;
                if (moving) ++moved;
                info.id = nid;
                if (seen.insert(nid).second) kept.push_back(std::move(info));
            }
        note("catalog", moved);
        desk.prog4.groups.setCatalog(std::move(kept));
    }
    {
        std::map<FixtureId, prog4::GridCell> cells;
        std::size_t moved = 0;
        std::vector<prog4::GridPlacement> placements =
            desk.prog4.grid.placements();
        for (int pass = 0; pass < 2; ++pass)
            for (const prog4::GridPlacement& placement : placements) {
                FixtureId nid = mapFixture(plan, placement.id);
                bool moving = nid != placement.id;
                if (moving != (pass == 1)) continue;
                if (moving) ++moved;
                if (cells.count(nid) == 0) cells[nid] = placement.cell;
            }
        std::vector<FixtureId> selection = desk.prog4.grid.selection();
        moved += remapIdList(selection, plan);
        note("grid", moved);
        desk.prog4.grid.setState(std::move(cells), std::move(selection),
                                 desk.prog4.grid.cursor());
    }
    {
        auto worlds = desk.worlds.worlds();
        std::size_t moved = 0;
        for (auto& [id, world] : worlds) {
            (void)id;
            moved += remapState(world.state, plan);
            moved += remapIdSet(world.filter.fixtures, plan);
            moved += remapAttrSet(world.filter.attributes, plan);
        }
        note("worlds", moved);
        desk.worlds.setWorlds(std::move(worlds), desk.worlds.activeId());
    }
    {
        auto entries = desk.selections.entries();
        std::size_t moved = 0;
        for (auto& [id, entry] : entries) {
            (void)id;
            moved += remapIdList(entry.fixtures, plan);
        }
        note("storedSelections", moved);
        desk.selections.setEntries(std::move(entries));
    }
    {
        auto nodes = desk.history.nodes();
        std::size_t moved = 0;
        for (auto& [id, node] : nodes) {
            (void)id;
            moved += remapState(node.state, plan);
        }
        note("history", moved);
        desk.history.setNodes(std::move(nodes), desk.history.currentId(),
                              desk.history.nextId());
    }
    if (cues) {
        auto map = cues->cues();
        std::size_t moved = 0;
        for (auto& [number, cue] : map) {
            (void)number;
            moved += remapValues(cue.values, plan);
            std::set<std::pair<FixtureId, std::string>> releases;
            for (const auto& [fid, attr] : cue.releases) {
                FixtureId nid = mapFixture(plan, fid);
                std::string nattr = mapAttr(plan, attr);
                if (nid != fid || nattr != attr) ++moved;
                releases.insert({nid, nattr});
            }
            cue.releases = std::move(releases);
        }
        note("cues", moved);
        cues->setCues(std::move(map));
    }
    if (calibration) {
        auto profiles = calibration->profiles();
        std::map<FixtureId, FixtureProfile> out;
        std::size_t moved = 0;
        for (int pass = 0; pass < 2; ++pass)
            for (auto& [id, profile] : profiles) {
                FixtureId nid = mapFixture(plan, id);
                bool moving = nid != id;
                // Attribute renames inside the profile move it too.
                bool attrMoving = false;
                for (const auto& [attr, cal] : profile.attributes) {
                    (void)cal;
                    if (mapAttr(plan, attr) != attr) attrMoving = true;
                }
                if ((moving || attrMoving) != (pass == 1)) continue;
                std::map<std::string, AttrCalibration> attrs;
                for (const auto& [attr, cal] : profile.attributes) {
                    std::string nattr = mapAttr(plan, attr);
                    if (nattr != attr) ++moved;
                    if (attrs.count(nattr) == 0) attrs[nattr] = cal;
                }
                profile.attributes = std::move(attrs);
                if (moving) ++moved;
                profile.id = nid;
                if (out.count(nid) == 0) out[nid] = profile;
            }
        note("calibration", moved);
        calibration->setProfiles(std::move(out));
    }
    if (looks) {
        auto map = looks->looks();
        std::size_t moved = 0;
        for (auto& [id, look] : map) {
            (void)id;
            moved += remapState(look.state, plan);
        }
        note("looks", moved);
        looks->setLooks(std::move(map));
    }

    report.ok = report.problems.empty();
    report.message = report.ok
                         ? "remapped " +
                               std::to_string(report.totalTouched()) +
                               " entries"
                         : report.problems.front();
    return report;
}
} // namespace

RemapReport planRemap(const prog5::Prog5Desk& desk, const RemapPlan& plan,
                      const RemapTargets& targets) {
    prog5::Prog5Desk copy = desk;
    std::optional<CueSheet> cues;
    std::optional<CalibrationBook> calibration;
    std::optional<LookBook> looks;
    if (targets.cues) cues = *targets.cues;
    if (targets.calibration) calibration = *targets.calibration;
    if (targets.looks) looks = *targets.looks;
    return transformAll(copy, cues ? &*cues : nullptr,
                        calibration ? &*calibration : nullptr,
                        looks ? &*looks : nullptr, plan);
}
RemapReport applyRemap(prog5::Prog5Desk& desk, const RemapPlan& plan,
                       RemapTargets targets) {
    prog5::Prog5Desk copy = desk;
    std::optional<CueSheet> cues;
    std::optional<CalibrationBook> calibration;
    std::optional<LookBook> looks;
    if (targets.cues) cues = *targets.cues;
    if (targets.calibration) calibration = *targets.calibration;
    if (targets.looks) looks = *targets.looks;
    RemapReport report = transformAll(
        copy, cues ? &*cues : nullptr, calibration ? &*calibration : nullptr,
        looks ? &*looks : nullptr, plan);
    if (!report.ok) return report;  // nothing committed
    desk = std::move(copy);
    if (targets.cues) *targets.cues = std::move(*cues);
    if (targets.calibration) *targets.calibration = std::move(*calibration);
    if (targets.looks) *targets.looks = std::move(*looks);
    // Programmer undo states hold pre-remap ids: clear them so an
    // undo cannot resurrect a mixed-id show.
    prog2::Programmer& live = desk.prog4.prog3.desk.live;
    prog2::ProgrammerState current = live.state();
    prog2::ProgrammerState dummy;
    dummy.selection.set({current.selection.contains(1) ? 2 : 1});
    live.setHistoryLimit(0);
    live.restore(dummy);
    live.restore(current);
    live.setHistoryLimit(100);
    desk.journal.record("remap", "apply", report.message,
                        report.totalTouched(), report.collisions, true);
    return report;
}

// ============================================================== audit
std::string auditSeverityName(AuditSeverity s) {
    switch (s) {
        case AuditSeverity::Info: return "info";
        case AuditSeverity::Warning: return "warning";
        case AuditSeverity::Error: return "error";
    }
    return "info";
}
std::size_t AuditReport::errors() const {
    return static_cast<std::size_t>(std::count_if(
        issues.begin(), issues.end(), [](const AuditIssue& i) {
            return i.severity == AuditSeverity::Error;
        }));
}
std::size_t AuditReport::warnings() const {
    return static_cast<std::size_t>(std::count_if(
        issues.begin(), issues.end(), [](const AuditIssue& i) {
            return i.severity == AuditSeverity::Warning;
        }));
}
bool AuditReport::hasCode(const std::string& code) const {
    return countsByCode.count(code) > 0;
}

AuditReport auditDesk(const prog5::Prog5Desk& desk, const CueSheet* cues,
                      const CalibrationBook* calibration,
                      const LookBook* looks, const AuditOptions& options) {
    AuditReport report;
    auto add = [&](AuditSeverity severity, std::string code,
                   std::string message, FixtureId fixture = 0,
                   std::string attribute = "") {
        report.countsByCode[code] += 1;
        report.issues.push_back({severity, std::move(code),
                                 std::move(message), fixture,
                                 std::move(attribute)});
    };
    const prog2::ProgrammerDesk& d = desk.prog4.prog3.desk;
    const prog2::Programmer& prog = d.activeProgrammer();
    const prog2::ProgrammerState state = prog.state();
    ValueMap active = activeValuesOf(state);
    report.selected = state.selection.size();
    report.touched = active.size();
    report.activeValues = countValues(active);

    std::size_t inactive = 0, longTiming = 0;
    for (const auto& [id, attrs] : state.entries) {
        (void)id;
        for (const auto& [attr, entry] : attrs) {
            (void)attr;
            if (!entry.active) ++inactive;
            if (entry.fade > options.longTimingSeconds ||
                entry.delay > options.longTimingSeconds)
                ++longTiming;
        }
    }
    report.inactiveValues = inactive;
    if (inactive > 0)
        add(AuditSeverity::Warning, "inactive-entries",
            std::to_string(inactive) +
                " inactive programmer entries linger (not output)");
    if (longTiming > 0)
        add(AuditSeverity::Warning, "long-timing",
            std::to_string(longTiming) + " entries fade/delay over " +
                std::to_string(options.longTimingSeconds) + "s");
    if (state.selection.empty() && report.activeValues > 0)
        add(AuditSeverity::Info, "empty-selection-with-values",
            "values are programmed but nothing is selected");
    std::vector<FixtureId> touchedNotSelected, selectedUntouched;
    for (const auto& [id, attrs] : active) {
        (void)attrs;
        if (!state.selection.contains(id)) touchedNotSelected.push_back(id);
    }
    for (FixtureId id : state.selection.ids())
        if (active.count(id) == 0) selectedUntouched.push_back(id);
    if (!touchedNotSelected.empty())
        add(AuditSeverity::Warning, "touched-not-selected",
            std::to_string(touchedNotSelected.size()) +
                " touched fixtures are not selected (edits miss them)",
            touchedNotSelected.front());
    if (!selectedUntouched.empty())
        add(AuditSeverity::Info, "selected-untouched",
            std::to_string(selectedUntouched.size()) +
                " selected fixtures hold no active values",
            selectedUntouched.front());
    // Parked-shadowed edits: programmer value hidden behind park.
    std::size_t shadowed = 0;
    FixtureId firstShadowed = 0;
    std::string firstShadowedAttr;
    for (const auto& [id, attrs] : active) {
        auto pi = d.park.values().find(id);
        if (pi == d.park.values().end()) continue;
        for (const auto& [attr, value] : attrs) {
            auto ai = pi->second.find(attr);
            if (ai != pi->second.end() && !nearEqual(ai->second, value)) {
                if (shadowed == 0) {
                    firstShadowed = id;
                    firstShadowedAttr = attr;
                }
                ++shadowed;
            }
        }
    }
    report.parkedShadowed = shadowed;
    if (shadowed > 0)
        add(AuditSeverity::Warning, "parked-shadowed",
            std::to_string(shadowed) +
                " programmer values are shadowed by park (park wins)",
            firstShadowed, firstShadowedAttr);
    if (d.blind()) {
        report.blindDivergent = prog3::blindDiff(d).entries.size();
        if (report.blindDivergent > 0)
            add(AuditSeverity::Warning, "blind-divergent",
                std::to_string(report.blindDivergent) +
                    " blind edits not yet committed to live");
    }
    // Partial attribute coverage across the selection.
    if (state.selection.size() > 1) {
        std::map<std::string, std::size_t> coverage;
        for (FixtureId id : state.selection.ids()) {
            auto fi = active.find(id);
            if (fi == active.end()) continue;
            for (const auto& [attr, value] : fi->second) {
                (void)value;
                coverage[attr] += 1;
            }
        }
        for (const auto& [attr, count] : coverage)
            if (count < state.selection.size())
                add(AuditSeverity::Info, "partial-coverage",
                    "attribute '" + attr + "' held by " +
                        std::to_string(count) + " of " +
                        std::to_string(state.selection.size()) +
                        " selected fixtures",
                    0, attr);
    }
    // Identical looks among touched fixtures.
    std::size_t identicalPairs = 0;
    std::vector<FixtureId> touchedIds;
    for (const auto& [id, attrs] : active) {
        (void)attrs;
        touchedIds.push_back(id);
    }
    for (std::size_t i = 0; i < touchedIds.size(); ++i)
        for (std::size_t j = i + 1; j < touchedIds.size(); ++j)
            if (active[touchedIds[i]] == active[touchedIds[j]])
                ++identicalPairs;
    if (identicalPairs > 0)
        add(AuditSeverity::Info, "identical-fixture-looks",
            std::to_string(identicalPairs) +
                " fixture pairs hold identical active values");
    std::vector<prog5::WorldConflict> conflicts = desk.worlds.conflicts();
    if (!conflicts.empty())
        add(AuditSeverity::Warning, "world-conflicts",
            std::to_string(conflicts.size()) +
                " fixture+attribute keys conflict across worlds",
            conflicts.front().fixture, conflicts.front().attribute);
    std::vector<std::string> morphProblems =
        desk.morph.size() == 0
            ? std::vector<std::string>{}
            : desk.morph.validate(desk.prog4.prog3.presets);
    if (!morphProblems.empty())
        add(AuditSeverity::Warning, "morph-timeline",
            std::to_string(morphProblems.size()) +
                " morph timeline problem(s): " + morphProblems.front());
    if (!options.universe.empty()) {
        std::set<FixtureId> universe(options.universe.begin(),
                                     options.universe.end());
        std::size_t untouched = 0;
        for (FixtureId id : universe)
            if (active.count(id) == 0) ++untouched;
        if (untouched > 0)
            add(AuditSeverity::Info, "universe-untouched",
                std::to_string(untouched) + " of " +
                    std::to_string(universe.size()) +
                    " universe fixtures hold no active values");
        std::size_t outside = 0;
        for (const auto& [id, entry] : desk.selections.entries()) {
            (void)id;
            for (FixtureId f : entry.fixtures)
                if (universe.count(f) == 0) ++outside;
        }
        if (outside > 0)
            add(AuditSeverity::Warning,
                "stored-selection-outside-universe",
                std::to_string(outside) +
                    " stored-selection fixtures are outside the universe");
        if (calibration && options.checkCalibration) {
            std::size_t stray = 0;
            for (const auto& [id, profile] : calibration->profiles()) {
                (void)profile;
                if (universe.count(id) == 0) ++stray;
            }
            if (stray > 0)
                add(AuditSeverity::Warning, "calibration-outside-universe",
                    std::to_string(stray) +
                        " calibration profiles are outside the universe");
        }
    }
    if (cues && options.checkCues) {
        std::vector<std::string> problems = cues->validate();
        if (!problems.empty())
            add(AuditSeverity::Warning, "cue-sheet",
                std::to_string(problems.size()) + " cue problem(s): " +
                    problems.front());
    }
    if (calibration && options.checkCalibration) {
        std::vector<std::string> problems = calibration->validate();
        if (!problems.empty())
            add(AuditSeverity::Warning, "calibration",
                std::to_string(problems.size()) +
                    " calibration problem(s): " + problems.front());
    }
    if (looks && options.checkLooks) {
        std::vector<std::string> problems = looks->validate();
        if (!problems.empty())
            add(AuditSeverity::Info, "look-library",
                std::to_string(problems.size()) + " look problem(s): " +
                    problems.front());
        std::vector<std::pair<int, int>> dupes = looks->duplicates();
        if (!dupes.empty())
            add(AuditSeverity::Info, "duplicate-looks",
                std::to_string(dupes.size()) +
                    " near-duplicate look pair(s)");
    }
    double penalty = 0.0;
    for (const AuditIssue& issue : report.issues)
        penalty += issue.severity == AuditSeverity::Error    ? 10.0
                   : issue.severity == AuditSeverity::Warning ? 3.0
                                                              : 0.5;
    report.healthScore = std::clamp(100.0 - penalty, 0.0, 100.0);
    return report;
}

BatchReport applyAuditFixes(prog5::Prog5Desk& desk,
                            const std::set<std::string>& codes,
                            double longTimingSeconds) {
    static const std::set<std::string> supported = {
        "inactive-entries", "touched-not-selected", "parked-shadowed",
        "long-timing"};
    std::size_t skipped = 0;
    for (const std::string& code : codes)
        if (supported.count(code) == 0) ++skipped;
    prog2::ProgrammerDesk& d = desk.prog4.prog3.desk;
    const ValueMap& park = d.park.values();
    EditReport rep = editActive(
        d, [&](prog2::ProgrammerState& state, EditReport& report) {
            if (codes.count("inactive-entries") > 0)
                for (auto& [id, attrs] : state.entries) {
                    (void)id;
                    for (auto it = attrs.begin(); it != attrs.end();)
                        if (!it->second.active) {
                            it = attrs.erase(it);
                            ++report.applied;
                        } else {
                            ++it;
                        }
                }
            if (codes.count("parked-shadowed") > 0)
                for (auto& [id, attrs] : state.entries) {
                    auto pi = park.find(id);
                    if (pi == park.end()) continue;
                    for (auto it = attrs.begin(); it != attrs.end();) {
                        auto ai = pi->second.find(it->first);
                        if (ai != pi->second.end() && it->second.active &&
                            !nearEqual(ai->second, it->second.value)) {
                            it = attrs.erase(it);
                            ++report.applied;
                        } else {
                            ++it;
                        }
                    }
                }
            if (codes.count("long-timing") > 0)
                for (auto& [id, attrs] : state.entries) {
                    (void)id;
                    for (auto& [attr, entry] : attrs) {
                        (void)attr;
                        bool changed = false;
                        if (entry.fade > longTimingSeconds) {
                            entry.fade = longTimingSeconds;
                            changed = true;
                        }
                        if (entry.delay > longTimingSeconds) {
                            entry.delay = longTimingSeconds;
                            changed = true;
                        }
                        if (changed) ++report.applied;
                    }
                }
            if (codes.count("touched-not-selected") > 0) {
                std::vector<FixtureId> selection = state.selection.ids();
                for (const auto& [id, attrs] : state.entries) {
                    bool anyActive = false;
                    for (const auto& [attr, entry] : attrs) {
                        (void)attr;
                        anyActive = anyActive || entry.active;
                    }
                    if (anyActive && !state.selection.contains(id)) {
                        selection.push_back(id);
                        ++report.applied;
                    }
                }
                state.selection.set(selection);
            }
        });
    BatchReport out = okReport(rep.applied, skipped);
    desk.journal.record("audit", "fix", "", rep.applied, skipped, true);
    return out;
}

// ---------------------------------------------------------------- facade
BatchReport Prog6Desk::storeCue(double number,
                                const CueStoreOptions& options) {
    BatchReport rep = cues.storeFromDesk(prog5.prog4.prog3.desk, number,
                                         options);
    prog5.journal.record("cue", "store", std::to_string(number),
                         rep.affected, rep.skipped, rep.ok);
    return rep;
}
EditReport Prog6Desk::applyCue(double number, bool merge) {
    EditReport rep =
        cues.applyToDesk(prog5.prog4.prog3.desk, number, merge);
    prog5.journal.record("cue", "apply", std::to_string(number), rep.applied,
                         rep.skippedParked, true);
    return rep;
}
BatchReport Prog6Desk::captureLook(int id, std::string name, bool replace) {
    BatchReport rep =
        looks.captureFrom(prog5.prog4.prog3.desk, id, std::move(name),
                          replace);
    prog5.journal.record("look", "capture", std::to_string(id), rep.affected,
                         rep.skipped, rep.ok);
    return rep;
}
BatchReport Prog6Desk::applyLook(int id, bool merge) {
    BatchReport rep = looks.applyTo(prog5.prog4.prog3.desk, id, merge);
    prog5.journal.record("look", "apply", std::to_string(id), rep.affected,
                         rep.skipped, rep.ok);
    return rep;
}
EditReport Prog6Desk::goHome(const std::vector<FixtureId>& fixtures,
                             const std::set<std::string>& attributes) {
    EditReport rep =
        prog6::goHome(prog5.prog4.prog3.desk, calibration, fixtures,
                      attributes);
    prog5.journal.record("calibration", "go-home", "", rep.applied,
                         rep.skippedParked, true);
    return rep;
}
RemapReport Prog6Desk::remap(const RemapPlan& plan) {
    RemapTargets targets{&cues, &calibration, &looks};
    return applyRemap(prog5, plan, targets);
}
AuditReport Prog6Desk::audit(const AuditOptions& options) const {
    return auditDesk(prog5, &cues, &calibration, &looks, options);
}
BatchReport Prog6Desk::fixAudit(const std::set<std::string>& codes) {
    return applyAuditFixes(prog5, codes);
}
ResolvedMap Prog6Desk::resolve(const ValueMap& base,
                               bool previewBlind) const {
    ResolvedMap resolved = prog5.resolve(base, previewBlind);
    calibration.applyToResolved(
        resolved, prog5.prog4.prog3.desk.park.values());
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

std::string Prog6Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(6);
    if (auto prog5Json = parseJson(prog5.toJson()))
        root.object["prog5"] = *prog5Json;

    Json cueList = Json::makeArray();
    for (const auto& [number, cue] : cues.cues()) {
        (void)number;
        Json values = Json::makeArray();
        for (const auto& [id, attrs] : cue.values)
            for (const auto& [attr, value] : attrs)
                values.array.push_back(Json::makeArray(
                    {Json::makeNumber(id), Json::makeString(attr),
                     Json::makeNumber(value)}));
        Json releases = Json::makeArray();
        for (const auto& [id, attr] : cue.releases)
            releases.array.push_back(Json::makeArray(
                {Json::makeNumber(id), Json::makeString(attr)}));
        cueList.array.push_back(Json::makeObject({
            {"number", Json::makeNumber(cue.number)},
            {"label", Json::makeString(cue.label)},
            {"notes", Json::makeString(cue.notes)},
            {"tag", Json::makeString(cue.tag)},
            {"values", std::move(values)},
            {"releases", std::move(releases)},
            {"fade", Json::makeNumber(cue.fade)},
            {"delay", Json::makeNumber(cue.delay)},
            {"follow", cue.follow ? Json::makeNumber(*cue.follow) : Json{}},
            {"cueOnly", Json::makeBool(cue.cueOnly)},
            {"block", Json::makeBool(cue.block)},
            {"locked", Json::makeBool(cue.locked)},
        }));
    }
    root.object["cues"] = std::move(cueList);

    Json profileList = Json::makeArray();
    for (const auto& [id, profile] : calibration.profiles()) {
        Json attrs = Json::makeArray();
        for (const auto& [attr, cal] : profile.attributes)
            attrs.array.push_back(Json::makeArray({
                Json::makeString(attr), Json::makeNumber(cal.minOut),
                Json::makeNumber(cal.maxOut), Json::makeBool(cal.invert),
                Json::makeNumber(cal.gamma), Json::makeNumber(cal.deadband),
                Json::makeBool(cal.hasHome), Json::makeNumber(cal.home)}));
        profileList.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(id)},
            {"name", Json::makeString(profile.name)},
            {"attributes", std::move(attrs)},
        }));
    }
    root.object["calibration"] = std::move(profileList);

    Json lookList = Json::makeArray();
    for (const auto& [id, look] : looks.looks()) {
        (void)id;
        Json tags = Json::makeArray();
        for (const std::string& tag : look.tags)
            tags.array.push_back(Json::makeString(tag));
        lookList.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(look.id)},
            {"name", Json::makeString(look.name)},
            {"tags", std::move(tags)},
            {"color", Json::makeString(look.color)},
            {"notes", Json::makeString(look.notes)},
            {"locked", Json::makeBool(look.locked)},
            {"revision",
             Json::makeNumber(static_cast<double>(look.revision))},
            {"state", stateToJson(look.state)},
        }));
    }
    root.object["looks"] = std::move(lookList);
    return dumpJson(root);
}

bool Prog6Desk::fromJson(const std::string& json, std::string* error) {
    auto parsed = parseJson(json);
    auto failWith = [&](std::string message) {
        if (error) *error = std::move(message);
        return false;
    };
    if (!parsed || parsed->type != Json::Type::Object)
        return failWith("malformed JSON");
    const Json& root = *parsed;
    Prog6Desk next;
    const Json* prog5Json = root.find("prog5");
    if (!prog5Json) return failWith("missing prog5 state");
    std::string prog5Error;
    if (!next.prog5.fromJson(dumpJson(*prog5Json), &prog5Error))
        return failWith("prog5 state: " + prog5Error);

    if (const Json* cueList = root.find("cues")) {
        if (cueList->type != Json::Type::Array)
            return failWith("cues must be an array");
        for (const Json& entry : cueList->array) {
            Cue cue;
            cue.number = entry.find("number") ? entry.find("number")->num()
                                              : 0.0;
            cue.label = entry.find("label") ? entry.find("label")->text()
                                            : "";
            cue.notes = entry.find("notes") ? entry.find("notes")->text()
                                            : "";
            cue.tag = entry.find("tag") ? entry.find("tag")->text() : "";
            if (const Json* values = entry.find("values")) {
                if (values->type != Json::Type::Array)
                    return failWith("cue values must be an array");
                for (const Json& v : values->array) {
                    if (v.type != Json::Type::Array || v.array.size() != 3)
                        return failWith("malformed cue value");
                    cue.values[v.array[0].integer()][v.array[1].text()] =
                        v.array[2].num();
                }
            }
            if (const Json* releases = entry.find("releases")) {
                if (releases->type != Json::Type::Array)
                    return failWith("cue releases must be an array");
                for (const Json& r : releases->array) {
                    if (r.type != Json::Type::Array || r.array.size() != 2)
                        return failWith("malformed cue release");
                    cue.releases.insert(
                        {r.array[0].integer(), r.array[1].text()});
                }
            }
            cue.fade = entry.find("fade") ? entry.find("fade")->num() : 0.0;
            cue.delay =
                entry.find("delay") ? entry.find("delay")->num() : 0.0;
            if (const Json* follow = entry.find("follow"))
                if (follow->type == Json::Type::Number)
                    cue.follow = follow->num();
            cue.cueOnly =
                entry.find("cueOnly") ? entry.find("cueOnly")->flag() : false;
            cue.block =
                entry.find("block") ? entry.find("block")->flag() : false;
            cue.locked =
                entry.find("locked") ? entry.find("locked")->flag() : false;
            if (next.cues.find(cue.number))
                return failWith("duplicate cue number in JSON");
            if (!next.cues.addCue(std::move(cue)))
                return failWith("invalid cue in JSON");
        }
    }
    if (const Json* profileList = root.find("calibration")) {
        if (profileList->type != Json::Type::Array)
            return failWith("calibration must be an array");
        for (const Json& entry : profileList->array) {
            FixtureProfile profile;
            profile.id = entry.find("id") ? entry.find("id")->integer() : 0;
            profile.name =
                entry.find("name") ? entry.find("name")->text() : "";
            if (const Json* attrs = entry.find("attributes")) {
                if (attrs->type != Json::Type::Array)
                    return failWith("calibration attributes must be array");
                for (const Json& a : attrs->array) {
                    if (a.type != Json::Type::Array || a.array.size() != 8)
                        return failWith("malformed calibration attribute");
                    AttrCalibration cal;
                    cal.minOut = a.array[1].num();
                    cal.maxOut = a.array[2].num();
                    cal.invert = a.array[3].flag();
                    cal.gamma = a.array[4].num(1.0);
                    cal.deadband = a.array[5].num();
                    cal.hasHome = a.array[6].flag();
                    cal.home = a.array[7].num();
                    profile.attributes[a.array[0].text()] = cal;
                }
            }
            if (next.calibration.find(profile.id))
                return failWith("duplicate calibration profile in JSON");
            if (!next.calibration.add(std::move(profile)))
                return failWith("invalid calibration profile in JSON");
        }
    }
    if (const Json* lookList = root.find("looks")) {
        if (lookList->type != Json::Type::Array)
            return failWith("looks must be an array");
        for (const Json& entry : lookList->array) {
            Look look;
            look.id = entry.find("id") ? entry.find("id")->integer() : 0;
            look.name = entry.find("name") ? entry.find("name")->text() : "";
            if (const Json* tags = entry.find("tags"))
                if (tags->type == Json::Type::Array)
                    for (const Json& t : tags->array)
                        look.tags.insert(t.text());
            look.color =
                entry.find("color") ? entry.find("color")->text() : "";
            look.notes =
                entry.find("notes") ? entry.find("notes")->text() : "";
            look.locked =
                entry.find("locked") ? entry.find("locked")->flag() : false;
            look.revision = static_cast<std::uint64_t>(
                entry.find("revision")
                    ? std::max(0.0, entry.find("revision")->num())
                    : 0.0);
            if (const Json* state = entry.find("state"))
                if (!stateFromJson(*state, look.state))
                    return failWith("malformed look state");
            if (next.looks.find(look.id))
                return failWith("duplicate look id in JSON");
            if (!next.looks.add(std::move(look), true, true))
                return failWith("invalid or duplicate look in JSON");
        }
    }
    *this = std::move(next);
    return true;
}

} // namespace lumen::prog6
