// LUMEN prog5 — see include/lumen/prog5/prog5.hpp. Demo/virtual only.
#include "lumen/prog5/prog5.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <utility>

namespace lumen::prog5 {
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
void pruneEmpty(EntryMap& entries) {
    for (auto it = entries.begin(); it != entries.end();) {
        if (it->second.empty())
            it = entries.erase(it);
        else
            ++it;
    }
}
// Run a mutation over the desk's active programmer as one undo step.
// fn receives the mutable state and the report; the state is only
// restored (recording undo) when something was applied.
EditReport editActive(
    prog2::ProgrammerDesk& desk,
    const std::function<void(prog2::ProgrammerState&, EditReport&)>& fn) {
    EditReport report;
    report.blind = desk.blind();
    prog2::Programmer& prog = desk.activeProgrammer();
    prog2::ProgrammerState state = prog.state();
    fn(state, report);
    pruneEmpty(state.entries);
    if (report.applied > 0) prog.restore(std::move(state));
    return report;
}
std::optional<double> entryValue(const EntryMap& entries, FixtureId id,
                                 const std::string& attr) {
    auto fi = entries.find(id);
    if (fi == entries.end()) return std::nullopt;
    auto ai = fi->second.find(attr);
    if (ai == fi->second.end()) return std::nullopt;
    return ai->second.value;
}
void setEntry(EntryMap& entries, FixtureId id, const std::string& attr,
              double value) {
    auto& e = entries[id][attr];
    e.value = prog2::clamp01(value);
    e.active = true;
}
// Sanitise a programmer state in place: valid fixtures, normalised
// attributes, clamped values/timing, deduped selection.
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
WorldFilter sanitiseFilter(WorldFilter filter) {
    std::set<FixtureId> fixtures;
    for (FixtureId id : filter.fixtures)
        if (prog2::validFixture(id)) fixtures.insert(id);
    filter.fixtures = std::move(fixtures);
    std::set<std::string> attrs;
    for (const std::string& attr : filter.attributes) {
        std::string a = prog2::normalizeAttr(attr);
        if (!a.empty()) attrs.insert(a);
    }
    filter.attributes = std::move(attrs);
    return filter;
}
ValueMap activeValuesOf(const prog2::ProgrammerState& state) {
    ValueMap out;
    for (const auto& [id, attrs] : state.entries)
        for (const auto& [attr, entry] : attrs)
            if (entry.active) out[id][attr] = entry.value;
    return out;
}

} // namespace

// ------------------------------------------------------------ state diff
std::size_t StateDiff::added() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [](const StateDiffEntry& e) {
            return e.kind == StateDiffEntry::Kind::Added;
        }));
}
std::size_t StateDiff::removed() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [](const StateDiffEntry& e) {
            return e.kind == StateDiffEntry::Kind::Removed;
        }));
}
std::size_t StateDiff::changed() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [](const StateDiffEntry& e) {
            return e.kind == StateDiffEntry::Kind::Changed;
        }));
}
StateDiff diffValueMaps(const ValueMap& a, const ValueMap& b, double epsilon) {
    StateDiff diff;
    std::set<FixtureId> fixtures;
    for (const auto& [id, attrs] : a) { (void)attrs; fixtures.insert(id); }
    for (const auto& [id, attrs] : b) { (void)attrs; fixtures.insert(id); }
    for (FixtureId id : fixtures) {
        std::set<std::string> attrs;
        auto ia = a.find(id), ib = b.find(id);
        if (ia != a.end())
            for (const auto& [attr, v] : ia->second) { (void)v; attrs.insert(attr); }
        if (ib != b.end())
            for (const auto& [attr, v] : ib->second) { (void)v; attrs.insert(attr); }
        for (const std::string& attr : attrs) {
            std::optional<double> va, vb;
            if (ia != a.end()) {
                auto it = ia->second.find(attr);
                if (it != ia->second.end()) va = it->second;
            }
            if (ib != b.end()) {
                auto it = ib->second.find(attr);
                if (it != ib->second.end()) vb = it->second;
            }
            if (va && !vb)
                diff.entries.push_back({id, attr, va, vb,
                                        StateDiffEntry::Kind::Removed});
            else if (!va && vb)
                diff.entries.push_back({id, attr, va, vb,
                                        StateDiffEntry::Kind::Added});
            else if (va && vb && std::abs(*va - *vb) > epsilon)
                diff.entries.push_back({id, attr, va, vb,
                                        StateDiffEntry::Kind::Changed});
        }
    }
    return diff;
}
StateDiff diffStates(const prog2::ProgrammerState& a,
                     const prog2::ProgrammerState& b, double epsilon) {
    StateDiff diff = diffValueMaps(activeValuesOf(a), activeValuesOf(b), epsilon);
    for (FixtureId id : b.selection.ids())
        if (!a.selection.contains(id)) diff.selectionAdded.push_back(id);
    for (FixtureId id : a.selection.ids())
        if (!b.selection.contains(id)) diff.selectionRemoved.push_back(id);
    return diff;
}

// ====================================================== programmer worlds
bool WorldFilter::allowsAttribute(const std::string& attr) const {
    if (attributes.empty()) return true;
    return attributes.count(prog2::normalizeAttr(attr)) > 0;
}

ProgrammerWorld* WorldBook::findMut(int id) {
    auto it = worlds_.find(id);
    return it == worlds_.end() ? nullptr : &it->second;
}
const ProgrammerWorld* WorldBook::find(int id) const {
    auto it = worlds_.find(id);
    return it == worlds_.end() ? nullptr : &it->second;
}
const ProgrammerWorld* WorldBook::findByName(const std::string& name) const {
    for (const auto& [id, world] : worlds_) {
        (void)id;
        if (lowerTrim(world.name) == lowerTrim(name)) return &world;
    }
    return nullptr;
}
bool WorldBook::add(ProgrammerWorld world, bool replace, bool force) {
    if (world.id <= 0 || trim(world.name).empty()) return false;
    world.name = trim(world.name);
    if (const ProgrammerWorld* clash = findByName(world.name))
        if (clash->id != world.id) return false;
    auto it = worlds_.find(world.id);
    if (it != worlds_.end()) {
        if (!replace) return false;
        if (it->second.locked && !force) return false;
    }
    world.filter = sanitiseFilter(std::move(world.filter));
    sanitiseState(world.state);
    worlds_[world.id] = std::move(world);
    return true;
}
bool WorldBook::remove(int id, bool force) {
    auto it = worlds_.find(id);
    if (it == worlds_.end()) return false;
    if (it->second.locked && !force) return false;
    worlds_.erase(it);
    if (active_ && *active_ == id) active_.reset();
    return true;
}
bool WorldBook::rename(int id, std::string name) {
    ProgrammerWorld* world = findMut(id);
    if (!world || trim(name).empty()) return false;
    if (const ProgrammerWorld* clash = findByName(name))
        if (clash->id != id) return false;
    world->name = trim(std::move(name));
    return true;
}
bool WorldBook::setLocked(int id, bool locked) {
    ProgrammerWorld* w = findMut(id);
    if (!w) return false;
    w->locked = locked;
    return true;
}
bool WorldBook::setHidden(int id, bool hidden) {
    ProgrammerWorld* w = findMut(id);
    if (!w) return false;
    w->hidden = hidden;
    return true;
}
bool WorldBook::setPriority(int id, int priority) {
    ProgrammerWorld* w = findMut(id);
    if (!w) return false;
    w->priority = priority;
    return true;
}
bool WorldBook::setOwner(int id, std::string owner) {
    ProgrammerWorld* w = findMut(id);
    if (!w) return false;
    w->owner = std::move(owner);
    return true;
}
bool WorldBook::setFilter(int id, WorldFilter filter) {
    ProgrammerWorld* w = findMut(id);
    if (!w) return false;
    w->filter = sanitiseFilter(std::move(filter));
    return true;
}
std::vector<ProgrammerWorld> WorldBook::list(bool includeHidden) const {
    std::vector<ProgrammerWorld> out;
    for (const auto& [id, world] : worlds_) {
        (void)id;
        if (includeHidden || !world.hidden) out.push_back(world);
    }
    std::sort(out.begin(), out.end(),
              [](const ProgrammerWorld& a, const ProgrammerWorld& b) {
                  if (a.priority != b.priority) return a.priority > b.priority;
                  return a.id < b.id;
              });
    return out;
}
std::vector<ProgrammerWorld> WorldBook::search(const std::string& needle) const {
    std::vector<ProgrammerWorld> out;
    for (const ProgrammerWorld& world : list())
        if (containsCi(world.name, needle) || containsCi(world.owner, needle) ||
            containsCi(world.notes, needle))
            out.push_back(world);
    return out;
}
std::optional<int> WorldBook::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < 1000000; ++id)
        if (!worlds_.count(id)) return id;
    return std::nullopt;
}
const ProgrammerWorld* WorldBook::active() const {
    return active_ ? find(*active_) : nullptr;
}
bool WorldBook::setActive(std::optional<int> id) {
    if (id && !worlds_.count(*id)) return false;
    active_ = id;
    return true;
}
BatchReport WorldBook::captureFrom(const prog2::ProgrammerDesk& desk, int id) {
    ProgrammerWorld* world = findMut(id);
    if (!world) return fail("unknown world");
    if (world->locked) return fail("world is locked");
    prog2::ProgrammerState source = desk.activeProgrammer().state();
    prog2::ProgrammerState kept;
    std::size_t affected = 0, skipped = 0;
    for (const auto& [fixture, attrs] : source.entries)
        for (const auto& [attr, entry] : attrs) {
            if (world->filter.allows(fixture, attr)) {
                kept.entries[fixture][attr] = entry;
                ++affected;
            } else {
                ++skipped;
            }
        }
    std::vector<FixtureId> selection;
    for (FixtureId fixture : source.selection.ids())
        if (world->filter.allowsFixture(fixture)) selection.push_back(fixture);
    kept.selection.set(selection);
    world->state = std::move(kept);
    ++world->revision;
    return okReport(affected, skipped);
}
BatchReport WorldBook::applyTo(prog2::ProgrammerDesk& desk, int id,
                               WorldApplyMode mode) const {
    const ProgrammerWorld* world = find(id);
    if (!world) return fail("unknown world");
    std::size_t affected = 0, skipped = 0;
    EditReport edit = editActive(
        desk, [&](prog2::ProgrammerState& state, EditReport& report) {
            if (mode == WorldApplyMode::Replace) state.entries.clear();
            for (const auto& [fixture, attrs] : world->state.entries)
                for (const auto& [attr, entry] : attrs) {
                    if (!world->filter.allows(fixture, attr)) {
                        ++skipped;
                        continue;
                    }
                    if (desk.park.isParked(fixture, attr)) {
                        ++skipped;
                        ++report.skippedParked;
                        continue;
                    }
                    state.entries[fixture][attr] = entry;
                    ++affected;
                    ++report.applied;
                }
            if (mode == WorldApplyMode::Replace)
                state.selection.set(world->state.selection.ids());
            else
                state.selection.add(world->state.selection.ids());
            // A selection-only replace still counts as an edit.
            if (report.applied == 0 &&
                mode == WorldApplyMode::Replace)
                report.applied = 1;
        });
    (void)edit;
    return okReport(affected, skipped);
}
BatchReport WorldBook::switchTo(prog2::ProgrammerDesk& desk, int id) {
    if (!find(id)) return fail("unknown world");
    if (active_ && *active_ == id) return okReport(0, 0, "already active");
    std::size_t skipped = 0;
    if (active_) {
        BatchReport captured = captureFrom(desk, *active_);
        if (!captured.ok) return captured;  // locked active world: no switch
        skipped = captured.skipped;
    }
    BatchReport applied = applyTo(desk, id, WorldApplyMode::Replace);
    if (!applied.ok) return applied;
    active_ = id;
    applied.skipped += skipped;
    return applied;
}
BatchReport WorldBook::cloneWorld(int fromId, int newId, std::string name) {
    const ProgrammerWorld* source = find(fromId);
    if (!source) return fail("unknown world");
    ProgrammerWorld copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    copy.revision = 0;
    if (!add(std::move(copy))) return fail("invalid id or duplicate name");
    return okReport(1);
}
BatchReport WorldBook::mergeWorlds(const std::vector<int>& ids, int newId,
                                   std::string name) {
    if (ids.empty()) return fail("no worlds to merge");
    std::vector<const ProgrammerWorld*> sources;
    for (int id : ids) {
        const ProgrammerWorld* world = find(id);
        if (!world) return fail("unknown world in merge");
        sources.push_back(world);
    }
    // Overlay ascending priority (stable: later in list wins ties).
    std::stable_sort(sources.begin(), sources.end(),
                     [](const ProgrammerWorld* a, const ProgrammerWorld* b) {
                         return a->priority < b->priority;
                     });
    ProgrammerWorld merged;
    merged.id = newId;
    merged.name = std::move(name);
    bool filterAllFixtures = false, filterAllAttrs = false;
    std::vector<FixtureId> selection;
    for (const ProgrammerWorld* world : sources) {
        merged.priority = std::max(merged.priority, world->priority);
        if (world->filter.fixtures.empty())
            filterAllFixtures = true;
        else
            merged.filter.fixtures.insert(world->filter.fixtures.begin(),
                                          world->filter.fixtures.end());
        if (world->filter.attributes.empty())
            filterAllAttrs = true;
        else
            merged.filter.attributes.insert(world->filter.attributes.begin(),
                                            world->filter.attributes.end());
        for (const auto& [fixture, attrs] : world->state.entries)
            for (const auto& [attr, entry] : attrs)
                merged.state.entries[fixture][attr] = entry;
        selection = prog2::unionOrdered(selection, world->state.selection.ids());
    }
    if (filterAllFixtures) merged.filter.fixtures.clear();
    if (filterAllAttrs) merged.filter.attributes.clear();
    merged.state.selection.set(selection);
    std::size_t values = 0;
    for (const auto& [fixture, attrs] : merged.state.entries) {
        (void)fixture;
        values += attrs.size();
    }
    if (!add(std::move(merged))) return fail("invalid id or duplicate name");
    return okReport(values);
}
std::vector<WorldConflict> WorldBook::conflicts(const std::vector<int>& ids,
                                                double epsilon) const {
    std::vector<const ProgrammerWorld*> sources;
    if (ids.empty()) {
        for (const auto& [id, world] : worlds_) { (void)id; sources.push_back(&world); }
    } else {
        for (int id : ids)
            if (const ProgrammerWorld* world = find(id)) sources.push_back(world);
    }
    std::map<std::pair<FixtureId, std::string>,
             std::vector<std::pair<int, double>>> holders;
    for (const ProgrammerWorld* world : sources)
        for (const auto& [fixture, attrs] : world->state.entries)
            for (const auto& [attr, entry] : attrs)
                if (entry.active)
                    holders[{fixture, attr}].push_back({world->id, entry.value});
    std::vector<WorldConflict> out;
    for (const auto& [key, list] : holders) {
        if (list.size() < 2) continue;
        double lo = list.front().second, hi = lo;
        for (const auto& [id, value] : list) {
            (void)id;
            lo = std::min(lo, value);
            hi = std::max(hi, value);
        }
        if (hi - lo > epsilon)
            out.push_back({key.first, key.second, list});
    }
    return out;
}
BatchReport WorldBook::stealFixture(int fromId, int toId, FixtureId fixture) {
    ProgrammerWorld* from = findMut(fromId);
    ProgrammerWorld* to = findMut(toId);
    if (!from || !to) return fail("unknown world");
    if (fromId == toId) return fail("source and destination are the same");
    if (from->locked || to->locked) return fail("world is locked");
    if (!prog2::validFixture(fixture)) return fail("invalid fixture");
    if (!to->filter.allowsFixture(fixture))
        return fail("destination filter excludes the fixture");
    auto it = from->state.entries.find(fixture);
    if (it == from->state.entries.end()) return fail("fixture not in source world");
    std::size_t moved = 0, skipped = 0;
    for (const auto& [attr, entry] : it->second) {
        if (to->filter.allowsAttribute(attr)) {
            to->state.entries[fixture][attr] = entry;
            ++moved;
        } else {
            ++skipped;
        }
    }
    from->state.entries.erase(it);
    std::vector<FixtureId> selection;
    for (FixtureId id : from->state.selection.ids())
        if (id != fixture) selection.push_back(id);
    from->state.selection.set(selection);
    to->state.selection.add({fixture});
    ++from->revision;
    ++to->revision;
    return okReport(moved, skipped);
}
BatchReport WorldBook::releaseFixture(int id, FixtureId fixture) {
    ProgrammerWorld* world = findMut(id);
    if (!world) return fail("unknown world");
    if (world->locked) return fail("world is locked");
    std::size_t removed = 0;
    auto it = world->state.entries.find(fixture);
    if (it != world->state.entries.end()) {
        removed = it->second.size();
        world->state.entries.erase(it);
    }
    std::vector<FixtureId> selection;
    for (FixtureId f : world->state.selection.ids())
        if (f != fixture) selection.push_back(f);
    bool wasSelected = selection.size() != world->state.selection.size();
    world->state.selection.set(selection);
    if (removed == 0 && !wasSelected) return fail("fixture not in world");
    ++world->revision;
    return okReport(removed);
}
std::optional<StateDiff> WorldBook::diffWorlds(int a, int b) const {
    const ProgrammerWorld* wa = find(a);
    const ProgrammerWorld* wb = find(b);
    if (!wa || !wb) return std::nullopt;
    return diffStates(wa->state, wb->state);
}
std::vector<std::string> WorldBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, world] : worlds_) {
        if (!names.insert(lowerTrim(world.name)).second)
            problems.push_back("duplicate world name: " + world.name);
        if (world.state.entries.empty() && world.state.selection.empty())
            problems.push_back("world " + std::to_string(id) + " (" + world.name +
                               ") is empty");
        for (const auto& [fixture, attrs] : world.state.entries)
            for (const auto& [attr, entry] : attrs) {
                (void)entry;
                if (!world.filter.allows(fixture, attr))
                    problems.push_back("world " + std::to_string(id) +
                                       " holds value outside its filter: fixture " +
                                       std::to_string(fixture) + " " + attr);
            }
    }
    if (active_ && !worlds_.count(*active_))
        problems.push_back("active world does not exist");
    return problems;
}

// ======================================================== value transforms
std::string transformKindName(TransformKind k) {
    switch (k) {
        case TransformKind::Offset: return "offset";
        case TransformKind::ScaleAroundPivot: return "scale";
        case TransformKind::Invert: return "invert";
        case TransformKind::Quantize: return "quantize";
        case TransformKind::Gamma: return "gamma";
        case TransformKind::Threshold: return "threshold";
        case TransformKind::Randomize: return "randomize";
    }
    return "offset";
}
std::optional<TransformKind> transformKindFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    for (TransformKind k : {TransformKind::Offset, TransformKind::ScaleAroundPivot,
                            TransformKind::Invert, TransformKind::Quantize,
                            TransformKind::Gamma, TransformKind::Threshold,
                            TransformKind::Randomize})
        if (transformKindName(k) == n) return k;
    return std::nullopt;
}
ValueTransform ValueTransform::offset(double delta, bool wrap) {
    ValueTransform t; t.kind = TransformKind::Offset; t.amount = delta; t.wrap = wrap;
    return t;
}
ValueTransform ValueTransform::scale(double factor, double pivot) {
    ValueTransform t; t.kind = TransformKind::ScaleAroundPivot;
    t.factor = factor; t.pivot = pivot; return t;
}
ValueTransform ValueTransform::invert() {
    ValueTransform t; t.kind = TransformKind::Invert; return t;
}
ValueTransform ValueTransform::quantize(int steps) {
    ValueTransform t; t.kind = TransformKind::Quantize; t.steps = steps; return t;
}
ValueTransform ValueTransform::gamma(double exponent) {
    ValueTransform t; t.kind = TransformKind::Gamma; t.factor = exponent; return t;
}
ValueTransform ValueTransform::threshold(double level) {
    ValueTransform t; t.kind = TransformKind::Threshold; t.amount = level; return t;
}
ValueTransform ValueTransform::randomize(double width, std::uint32_t seed) {
    ValueTransform t; t.kind = TransformKind::Randomize;
    t.amount = width; t.seed = seed; return t;
}
double applyTransformValue(double value, const ValueTransform& t,
                           std::uint32_t salt) {
    double v = prog2::clamp01(value);
    switch (t.kind) {
        case TransformKind::Offset: {
            double out = v + (std::isnan(t.amount) ? 0.0 : t.amount);
            if (t.wrap) {
                out = std::fmod(out, 1.0);
                if (out < 0.0) out += 1.0;
                // fmod keeps 1.0-ish inputs in [0,1); exact 1 wraps to 0.
                return out >= 1.0 ? 0.0 : out;
            }
            return prog2::clamp01(out);
        }
        case TransformKind::ScaleAroundPivot: {
            double pivot = prog2::clamp01(t.pivot);
            double factor = std::isnan(t.factor) ? 1.0 : t.factor;
            return prog2::clamp01(pivot + (v - pivot) * factor);
        }
        case TransformKind::Invert:
            return 1.0 - v;
        case TransformKind::Quantize: {
            int steps = std::max(2, t.steps);
            double level = std::round(v * (steps - 1));
            return prog2::clamp01(level / (steps - 1));
        }
        case TransformKind::Gamma: {
            double exponent = (std::isnan(t.factor) || t.factor <= 0.0)
                                  ? 1.0 : t.factor;
            return prog2::clamp01(std::pow(v, exponent));
        }
        case TransformKind::Threshold:
            return v >= prog2::clamp01(t.amount) ? 1.0 : 0.0;
        case TransformKind::Randomize: {
            double width = std::isnan(t.amount) ? 0.0 : std::abs(t.amount);
            std::mt19937 rng(t.seed * 2654435761u + salt * 40503u + 1u);
            std::uniform_real_distribution<double> dist(-0.5, 0.5);
            return prog2::clamp01(v + dist(rng) * width);
        }
    }
    return v;
}
namespace {
// Shared selection-scoped attribute transform over a set of attributes.
EditReport transformAttributes(prog2::ProgrammerDesk& desk,
                               const std::vector<std::string>& attrs,
                               const ValueTransform& t) {
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        for (const std::string& attr : attrs) {
            for (FixtureId id : state.selection.ids()) {
                if (desk.park.isParked(id, attr)) { ++r.skippedParked; continue; }
                auto current = entryValue(state.entries, id, attr);
                if (!current && !t.createMissing) continue;
                setEntry(state.entries, id, attr,
                         applyTransformValue(current.value_or(0.0), t,
                                             static_cast<std::uint32_t>(id)));
                ++r.applied;
            }
        }
    });
}
} // namespace
EditReport transformAttribute(prog2::ProgrammerDesk& desk,
                              const std::string& attr,
                              const ValueTransform& t) {
    std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return transformAttributes(desk, {a}, t);
}
EditReport transformGroup(prog2::ProgrammerDesk& desk,
                          const prog3::AttributeGroupRegistry& reg,
                          const std::string& group,
                          const ValueTransform& t) {
    const prog3::AttributeGroup* g = reg.find(group);
    if (!g) { EditReport r; r.blind = desk.blind(); return r; }
    return transformAttributes(desk, g->attributes, t);
}
namespace {
struct Hsv { double h, s, v; };  // h 0..360, s/v 0..1
Hsv rgbToHsv(double r, double g, double b) {
    double mx = std::max({r, g, b}), mn = std::min({r, g, b});
    double d = mx - mn;
    double h = 0.0;
    if (d > 1e-12) {
        if (mx == r) h = 60.0 * std::fmod((g - b) / d, 6.0);
        else if (mx == g) h = 60.0 * ((b - r) / d + 2.0);
        else h = 60.0 * ((r - g) / d + 4.0);
        if (h < 0.0) h += 360.0;
    }
    return {h, mx <= 1e-12 ? 0.0 : d / mx, mx};
}
void hsvToRgb(const Hsv& hsv, double& r, double& g, double& b) {
    double h = std::fmod(hsv.h, 360.0);
    if (h < 0.0) h += 360.0;
    double c = hsv.v * hsv.s;
    double x = c * (1.0 - std::abs(std::fmod(h / 60.0, 2.0) - 1.0));
    double m = hsv.v - c;
    if (h < 60) { r = c; g = x; b = 0; }
    else if (h < 120) { r = x; g = c; b = 0; }
    else if (h < 180) { r = 0; g = c; b = x; }
    else if (h < 240) { r = 0; g = x; b = c; }
    else if (h < 300) { r = x; g = 0; b = c; }
    else { r = c; g = 0; b = x; }
    r += m; g += m; b += m;
}
} // namespace
EditReport adjustColor(prog2::ProgrammerDesk& desk, double hueDegrees,
                       double saturationFactor, double valueFactor) {
    if (std::isnan(hueDegrees)) hueDegrees = 0.0;
    if (std::isnan(saturationFactor)) saturationFactor = 1.0;
    if (std::isnan(valueFactor)) valueFactor = 1.0;
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        for (FixtureId id : state.selection.ids()) {
            double red = entryValue(state.entries, id, "red").value_or(0.0);
            double green = entryValue(state.entries, id, "green").value_or(0.0);
            double blue = entryValue(state.entries, id, "blue").value_or(0.0);
            Hsv hsv = rgbToHsv(red, green, blue);
            hsv.h += hueDegrees;
            hsv.s = prog2::clamp01(hsv.s * saturationFactor);
            hsv.v = prog2::clamp01(hsv.v * valueFactor);
            hsvToRgb(hsv, red, green, blue);
            const std::pair<const char*, double> channels[3] = {
                {"red", red}, {"green", green}, {"blue", blue}};
            for (const auto& [attr, value] : channels) {
                if (desk.park.isParked(id, attr)) { ++r.skippedParked; continue; }
                setEntry(state.entries, id, attr, value);
                ++r.applied;
            }
        }
    });
}
EditReport transformPosition(prog2::ProgrammerDesk& desk, double centrePan,
                             double centreTilt, double rotateDegrees,
                             double scale, double dPan, double dTilt) {
    centrePan = prog2::clamp01(centrePan);
    centreTilt = prog2::clamp01(centreTilt);
    if (std::isnan(rotateDegrees)) rotateDegrees = 0.0;
    if (std::isnan(scale)) scale = 1.0;
    if (std::isnan(dPan)) dPan = 0.0;
    if (std::isnan(dTilt)) dTilt = 0.0;
    const double rad = rotateDegrees * 3.14159265358979323846 / 180.0;
    const double cosR = std::cos(rad), sinR = std::sin(rad);
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        for (FixtureId id : state.selection.ids()) {
            double pan = entryValue(state.entries, id, "pan").value_or(centrePan);
            double tilt = entryValue(state.entries, id, "tilt").value_or(centreTilt);
            double dx = (pan - centrePan) * scale;
            double dy = (tilt - centreTilt) * scale;
            double newPan = centrePan + dx * cosR - dy * sinR + dPan;
            double newTilt = centreTilt + dx * sinR + dy * cosR + dTilt;
            if (desk.park.isParked(id, "pan")) ++r.skippedParked;
            else { setEntry(state.entries, id, "pan", newPan); ++r.applied; }
            if (desk.park.isParked(id, "tilt")) ++r.skippedParked;
            else { setEntry(state.entries, id, "tilt", newTilt); ++r.applied; }
        }
    });
}
EditReport copyAttribute(prog2::ProgrammerDesk& desk, const std::string& from,
                         const std::string& to, bool clearSource) {
    std::string src = prog2::normalizeAttr(from);
    std::string dst = prog2::normalizeAttr(to);
    if (src.empty() || dst.empty() || src == dst) {
        EditReport r; r.blind = desk.blind(); return r;
    }
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        for (FixtureId id : state.selection.ids()) {
            auto value = entryValue(state.entries, id, src);
            if (!value) continue;
            if (desk.park.isParked(id, dst)) { ++r.skippedParked; continue; }
            auto timing = state.entries[id][src];
            auto& e = state.entries[id][dst];
            e.value = *value; e.fade = timing.fade; e.delay = timing.delay;
            e.active = true;
            ++r.applied;
            if (clearSource && !desk.park.isParked(id, src))
                state.entries[id].erase(src);
        }
    });
}
EditReport swapAttributes(prog2::ProgrammerDesk& desk, const std::string& a,
                          const std::string& b) {
    std::string attrA = prog2::normalizeAttr(a);
    std::string attrB = prog2::normalizeAttr(b);
    if (attrA.empty() || attrB.empty() || attrA == attrB) {
        EditReport r; r.blind = desk.blind(); return r;
    }
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        for (FixtureId id : state.selection.ids()) {
            if (desk.park.isParked(id, attrA) || desk.park.isParked(id, attrB)) {
                ++r.skippedParked;
                continue;
            }
            auto va = entryValue(state.entries, id, attrA);
            auto vb = entryValue(state.entries, id, attrB);
            if (!va && !vb) continue;
            if (vb) setEntry(state.entries, id, attrA, *vb);
            else state.entries[id].erase(attrA);
            if (va) setEntry(state.entries, id, attrB, *va);
            else state.entries[id].erase(attrB);
            ++r.applied;
        }
    });
}
EditReport cloneFixture(prog2::ProgrammerDesk& desk, FixtureId source,
                        const std::vector<FixtureId>& targets,
                        const std::set<std::string>& attributes) {
    std::set<std::string> filter;
    for (const std::string& attr : attributes) {
        std::string a = prog2::normalizeAttr(attr);
        if (!a.empty()) filter.insert(a);
    }
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        auto srcIt = state.entries.find(source);
        if (srcIt == state.entries.end()) return;
        std::map<std::string, prog2::AttrEntry> snapshot = srcIt->second;
        for (FixtureId target : dedupeValid(targets)) {
            if (target == source) continue;
            for (const auto& [attr, entry] : snapshot) {
                if (!entry.active) continue;
                if (!filter.empty() && !filter.count(attr)) continue;
                if (desk.park.isParked(target, attr)) {
                    ++r.skippedParked;
                    continue;
                }
                state.entries[target][attr] = entry;
                ++r.applied;
            }
        }
    });
}
EditReport swapFixtures(prog2::ProgrammerDesk& desk, FixtureId a, FixtureId b) {
    if (!prog2::validFixture(a) || !prog2::validFixture(b) || a == b) {
        EditReport r; r.blind = desk.blind(); return r;
    }
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        std::map<std::string, prog2::AttrEntry> entriesA, entriesB;
        if (auto it = state.entries.find(a); it != state.entries.end())
            entriesA = it->second;
        if (auto it = state.entries.find(b); it != state.entries.end())
            entriesB = it->second;
        std::set<std::string> attrs;
        for (const auto& [attr, e] : entriesA) { (void)e; attrs.insert(attr); }
        for (const auto& [attr, e] : entriesB) { (void)e; attrs.insert(attr); }
        std::map<std::string, prog2::AttrEntry> newA, newB;
        for (const std::string& attr : attrs) {
            bool parkedA = desk.park.isParked(a, attr);
            bool parkedB = desk.park.isParked(b, attr);
            if (parkedA || parkedB) {
                ++r.skippedParked;
                if (entriesA.count(attr)) newA[attr] = entriesA[attr];
                if (entriesB.count(attr)) newB[attr] = entriesB[attr];
                continue;
            }
            if (entriesB.count(attr)) newA[attr] = entriesB[attr];
            if (entriesA.count(attr)) newB[attr] = entriesA[attr];
            ++r.applied;
        }
        if (newA.empty()) state.entries.erase(a);
        else state.entries[a] = std::move(newA);
        if (newB.empty()) state.entries.erase(b);
        else state.entries[b] = std::move(newB);
    });
}
namespace {
// Reassign values of one attribute along the selection. `order`
// permutes the indices of fixtures that hold the attribute.
EditReport reassignSelection(
    prog2::ProgrammerDesk& desk, const std::string& attr,
    const std::function<std::vector<std::size_t>(std::size_t)>& order) {
    std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        std::vector<FixtureId> holders;
        std::vector<double> values;
        for (FixtureId id : state.selection.ids()) {
            if (auto v = entryValue(state.entries, id, a)) {
                holders.push_back(id);
                values.push_back(*v);
            }
        }
        if (holders.size() < 2) return;
        std::vector<std::size_t> perm = order(holders.size());
        for (std::size_t i = 0; i < holders.size(); ++i) {
            if (desk.park.isParked(holders[i], a)) { ++r.skippedParked; continue; }
            setEntry(state.entries, holders[i], a, values[perm[i]]);
            ++r.applied;
        }
    });
}
std::vector<std::string> selectionAttributes(
    const prog2::ProgrammerState& state) {
    std::set<std::string> attrs;
    for (FixtureId id : state.selection.ids()) {
        auto it = state.entries.find(id);
        if (it == state.entries.end()) continue;
        for (const auto& [attr, entry] : it->second) { (void)entry; attrs.insert(attr); }
    }
    return {attrs.begin(), attrs.end()};
}
} // namespace
EditReport mirrorSelectionValues(prog2::ProgrammerDesk& desk,
                                 const std::string& attr) {
    auto reverseOrder = [](std::size_t n) {
        std::vector<std::size_t> perm(n);
        for (std::size_t i = 0; i < n; ++i) perm[i] = n - 1 - i;
        return perm;
    };
    if (!trim(attr).empty()) return reassignSelection(desk, attr, reverseOrder);
    EditReport total;
    total.blind = desk.blind();
    for (const std::string& a :
         selectionAttributes(desk.activeProgrammer().state())) {
        EditReport r = reassignSelection(desk, a, reverseOrder);
        total.applied += r.applied;
        total.skippedParked += r.skippedParked;
    }
    return total;
}
EditReport rotateSelectionValues(prog2::ProgrammerDesk& desk,
                                 const std::string& attr, int steps) {
    return reassignSelection(desk, attr, [steps](std::size_t n) {
        std::vector<std::size_t> perm(n);
        long long s = n == 0 ? 0
                              : ((steps % static_cast<long long>(n)) +
                                 static_cast<long long>(n)) %
                                    static_cast<long long>(n);
        // Value at position i moves to i+steps: holder i receives
        // the value previously at i-steps.
        for (std::size_t i = 0; i < n; ++i)
            perm[i] = (i + n - static_cast<std::size_t>(s)) % n;
        return perm;
    });
}
EditReport sortSelectionValues(prog2::ProgrammerDesk& desk,
                               const std::string& attr, bool ascending) {
    std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        std::vector<FixtureId> holders;
        std::vector<double> values;
        for (FixtureId id : state.selection.ids())
            if (auto v = entryValue(state.entries, id, a)) {
                holders.push_back(id);
                values.push_back(*v);
            }
        if (holders.size() < 2) return;
        std::sort(values.begin(), values.end(),
                  [ascending](double x, double y) {
                      return ascending ? x < y : x > y;
                  });
        for (std::size_t i = 0; i < holders.size(); ++i) {
            if (desk.park.isParked(holders[i], a)) { ++r.skippedParked; continue; }
            setEntry(state.entries, holders[i], a, values[i]);
            ++r.applied;
        }
    });
}
EditReport shuffleSelectionValues(prog2::ProgrammerDesk& desk,
                                  const std::string& attr,
                                  std::uint32_t seed) {
    return reassignSelection(desk, attr, [seed](std::size_t n) {
        std::vector<std::size_t> perm(n);
        for (std::size_t i = 0; i < n; ++i) perm[i] = i;
        std::mt19937 rng(seed * 2654435761u + 97u);
        std::shuffle(perm.begin(), perm.end(), rng);
        return perm;
    });
}
EditReport transformTiming(prog2::ProgrammerDesk& desk,
                           const std::string& attr, double fadeFactor,
                           double delayFactor, double fadeOffset,
                           double delayOffset) {
    std::string a = prog2::normalizeAttr(attr);
    auto fix = [](double v, double fallback) {
        return std::isnan(v) ? fallback : v;
    };
    fadeFactor = fix(fadeFactor, 1.0);
    delayFactor = fix(delayFactor, 1.0);
    fadeOffset = fix(fadeOffset, 0.0);
    delayOffset = fix(delayOffset, 0.0);
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        for (FixtureId id : state.selection.ids()) {
            auto fit = state.entries.find(id);
            if (fit == state.entries.end()) continue;
            for (auto& [name, entry] : fit->second) {
                if (!a.empty() && name != a) continue;
                entry.fade = prog2::clampTime(entry.fade * fadeFactor + fadeOffset);
                entry.delay =
                    prog2::clampTime(entry.delay * delayFactor + delayOffset);
                ++r.applied;
            }
        }
    });
}

// ============================================ knockout / extract / update
namespace {
EditReport knockoutWhere(
    prog2::ProgrammerDesk& desk, KnockoutMode mode,
    const std::function<bool(FixtureId, const std::string&,
                             const prog2::AttrEntry&,
                             const prog2::ProgrammerState&)>& match) {
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        for (auto& [fixture, attrs] : state.entries) {
            for (auto it = attrs.begin(); it != attrs.end();) {
                if (match(fixture, it->first, it->second, state)) {
                    if (mode == KnockoutMode::Remove) {
                        it = attrs.erase(it);
                    } else {
                        it->second.active = false;
                        ++it;
                    }
                    ++r.applied;
                } else {
                    ++it;
                }
            }
        }
    });
}
bool inSelection(const prog2::ProgrammerState& state, FixtureId id,
                 bool selectedOnly) {
    return !selectedOnly || state.selection.contains(id);
}
} // namespace
EditReport knockoutAttribute(prog2::ProgrammerDesk& desk,
                             const std::string& attr, KnockoutMode mode,
                             bool selectedOnly) {
    std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return knockoutWhere(desk, mode,
                         [&](FixtureId id, const std::string& name,
                             const prog2::AttrEntry& entry,
                             const prog2::ProgrammerState& state) {
                             return entry.active && name == a &&
                                    inSelection(state, id, selectedOnly);
                         });
}
EditReport knockoutGroup(prog2::ProgrammerDesk& desk,
                         const prog3::AttributeGroupRegistry& reg,
                         const std::string& group, KnockoutMode mode,
                         bool selectedOnly) {
    std::set<std::string> attrs = reg.attributesOf(group);
    if (attrs.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return knockoutWhere(desk, mode,
                         [&](FixtureId id, const std::string& name,
                             const prog2::AttrEntry& entry,
                             const prog2::ProgrammerState& state) {
                             return entry.active && attrs.count(name) > 0 &&
                                    inSelection(state, id, selectedOnly);
                         });
}
EditReport knockoutFixture(prog2::ProgrammerDesk& desk, FixtureId fixture,
                           KnockoutMode mode) {
    return knockoutWhere(desk, mode,
                         [&](FixtureId id, const std::string&,
                             const prog2::AttrEntry& entry,
                             const prog2::ProgrammerState&) {
                             return entry.active && id == fixture;
                         });
}
EditReport knockoutSelection(prog2::ProgrammerDesk& desk, KnockoutMode mode) {
    return knockoutWhere(desk, mode,
                         [&](FixtureId id, const std::string&,
                             const prog2::AttrEntry& entry,
                             const prog2::ProgrammerState& state) {
                             return entry.active && state.selection.contains(id);
                         });
}
EditReport releaseUnchanged(prog2::ProgrammerDesk& desk,
                            const ValueMap& reference, double epsilon,
                            KnockoutMode mode) {
    return knockoutWhere(desk, mode,
                         [&](FixtureId id, const std::string& name,
                             const prog2::AttrEntry& entry,
                             const prog2::ProgrammerState&) {
                             if (!entry.active) return false;
                             auto fit = reference.find(id);
                             if (fit == reference.end()) return false;
                             auto ait = fit->second.find(name);
                             return ait != fit->second.end() &&
                                    std::abs(ait->second - entry.value) <= epsilon;
                         });
}
EditReport extractValues(prog2::ProgrammerDesk& desk,
                         const ValueMap& reference,
                         const std::vector<FixtureId>& fixtures,
                         const std::set<std::string>& attributes,
                         bool overwrite) {
    std::set<std::string> filter;
    for (const std::string& attr : attributes) {
        std::string a = prog2::normalizeAttr(attr);
        if (!a.empty()) filter.insert(a);
    }
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        std::vector<FixtureId> targets = fixtures.empty()
                                             ? state.selection.ids()
                                             : dedupeValid(fixtures);
        for (FixtureId id : targets) {
            auto fit = reference.find(id);
            if (fit == reference.end()) continue;
            for (const auto& [rawAttr, value] : fit->second) {
                std::string attr = prog2::normalizeAttr(rawAttr);
                if (attr.empty()) continue;
                if (!filter.empty() && !filter.count(attr)) continue;
                if (desk.park.isParked(id, attr)) { ++r.skippedParked; continue; }
                auto existing = entryValue(state.entries, id, attr);
                bool existingActive = false;
                if (auto f = state.entries.find(id); f != state.entries.end())
                    if (auto e = f->second.find(attr); e != f->second.end())
                        existingActive = e->second.active;
                if (existing && existingActive && !overwrite) continue;
                setEntry(state.entries, id, attr, value);
                ++r.applied;
            }
        }
    });
}
ValueMap deltaValues(const ValueMap& active, const ValueMap& reference,
                     double epsilon) {
    ValueMap out;
    for (const auto& [id, attrs] : active)
        for (const auto& [attr, value] : attrs) {
            auto fit = reference.find(id);
            bool differs = true;
            if (fit != reference.end()) {
                auto ait = fit->second.find(attr);
                if (ait != fit->second.end() &&
                    std::abs(ait->second - value) <= epsilon)
                    differs = false;
            }
            if (differs) out[id][attr] = value;
        }
    return out;
}
BatchReport storeDeltaPreset(prog3::PresetPools& pools,
                             const prog2::ProgrammerDesk& desk,
                             const prog3::AttributeGroupRegistry& reg,
                             const std::string& pool, int slot,
                             const ValueMap& reference,
                             const std::string& name, const std::string& tag,
                             double epsilon, bool overwrite) {
    ValueMap delta = deltaValues(desk.activeProgrammer().activeValues(),
                                 reference, epsilon);
    if (delta.empty()) return fail("no delta against the reference");
    Preset preset;
    preset.id = slot;
    preset.name = name.empty() ? "Delta " + std::to_string(slot) : name;
    preset.group = pool;
    preset.scope = PresetScope::Selective;
    preset.values = std::move(delta);
    preset.tag = tag;
    prog2::StoreReport stored = pools.storeValues(
        pool, std::move(preset), reg,
        overwrite ? StoreMode::Overwrite : StoreMode::CreateOnly);
    if (!stored.ok) return fail(stored.message);
    return okReport(stored.added + stored.updated, stored.skipped);
}
namespace {
// Overlap between a preset and the active values. For global
// presets the shared keys are attributes present on selected
// fixtures; changed compares against the first such fixture.
void presetOverlap(const Preset& preset, const ValueMap& active,
                   const std::vector<FixtureId>& selection, double epsilon,
                   std::size_t& overlap, std::size_t& changed) {
    overlap = 0;
    changed = 0;
    if (preset.scope == PresetScope::Selective) {
        for (const auto& [id, attrs] : preset.values) {
            auto fit = active.find(id);
            if (fit == active.end()) continue;
            for (const auto& [attr, value] : attrs) {
                auto ait = fit->second.find(attr);
                if (ait == fit->second.end()) continue;
                ++overlap;
                if (std::abs(ait->second - value) > epsilon) ++changed;
            }
        }
    } else {
        auto git = preset.values.find(0);
        if (git == preset.values.end()) return;
        for (const auto& [attr, value] : git->second) {
            for (FixtureId id : selection) {
                auto fit = active.find(id);
                if (fit == active.end()) continue;
                auto ait = fit->second.find(attr);
                if (ait == fit->second.end()) continue;
                ++overlap;
                if (std::abs(ait->second - value) > epsilon) ++changed;
                break;  // first selected fixture decides
            }
        }
    }
}
} // namespace
std::vector<UpdateCandidate> updateCandidates(
    const prog3::PresetPools& pools, const prog2::ProgrammerDesk& desk,
    const std::string& pool, double epsilon) {
    ValueMap active = desk.activeProgrammer().activeValues();
    std::vector<FixtureId> selection =
        desk.activeProgrammer().selection().ids();
    std::vector<UpdateCandidate> out;
    std::vector<std::string> poolNames =
        pool.empty() ? pools.poolNames() : std::vector<std::string>{pool};
    for (const std::string& name : poolNames)
        for (const Preset& preset : pools.list(name)) {
            std::size_t overlap = 0, changed = 0;
            presetOverlap(preset, active, selection, epsilon, overlap, changed);
            if (overlap == 0) continue;
            out.push_back({preset.group.empty() ? name : preset.group,
                           preset.id, preset.name, preset.scope,
                           preset.locked, overlap, changed});
        }
    std::sort(out.begin(), out.end(),
              [](const UpdateCandidate& a, const UpdateCandidate& b) {
                  if (a.changed != b.changed) return a.changed > b.changed;
                  if (lowerTrim(a.pool) != lowerTrim(b.pool))
                      return lowerTrim(a.pool) < lowerTrim(b.pool);
                  return a.slot < b.slot;
              });
    return out;
}
BatchReport applyPresetUpdate(prog3::PresetPools& pools,
                              const prog2::ProgrammerDesk& desk,
                              const std::string& pool, int slot) {
    const Preset* existing = pools.find(pool, slot);
    if (!existing) return fail("preset not found");
    if (existing->locked) return fail("preset is locked");
    Preset updated = *existing;
    ValueMap active = desk.activeProgrammer().activeValues();
    std::vector<FixtureId> selection =
        desk.activeProgrammer().selection().ids();
    std::size_t affected = 0;
    if (updated.scope == PresetScope::Selective) {
        for (auto& [id, attrs] : updated.values) {
            auto fit = active.find(id);
            if (fit == active.end()) continue;
            for (auto& [attr, value] : attrs) {
                auto ait = fit->second.find(attr);
                if (ait == fit->second.end()) continue;
                if (std::abs(ait->second - value) > 1e-12) ++affected;
                value = ait->second;
            }
        }
    } else {
        auto git = updated.values.find(0);
        if (git != updated.values.end())
            for (auto& [attr, value] : git->second)
                for (FixtureId id : selection) {
                    auto fit = active.find(id);
                    if (fit == active.end()) continue;
                    auto ait = fit->second.find(attr);
                    if (ait == fit->second.end()) continue;
                    if (std::abs(ait->second - value) > 1e-12) ++affected;
                    value = ait->second;
                    break;
                }
    }
    if (affected == 0) return okReport(0, 0, "already up to date");
    // Write back through the pool map directly: storeValues would
    // filter to the pool group, which is already true of `updated`,
    // but it also renames/re-tags from the preset; keep it simple
    // and exact by committing the edited copy.
    auto all = pools.pools();
    auto pit = all.find(lowerTrim(pool));
    if (pit == all.end() || !pit->second.count(slot))
        return fail("preset not found");
    pit->second[slot] = updated;
    pools.setPools(std::move(all));
    return okReport(affected);
}

// ========================================= selection query / stored picks
std::vector<FixtureId> queryFixtures(const ValueMap& values,
                                     const std::vector<FixtureId>& universe,
                                     const SelectionQuery& query,
                                     const prog2::ParkRegistry* park) {
    std::string attr = prog2::normalizeAttr(query.attribute);
    double lo = std::min(query.minValue, query.maxValue);
    double hi = std::max(query.minValue, query.maxValue);
    std::vector<FixtureId> out;
    for (FixtureId id : dedupeValid(universe)) {
        auto fit = values.find(id);
        bool touched = fit != values.end() && !fit->second.empty();
        if (query.touchedOnly && !touched) continue;
        if (query.untouchedOnly && touched) continue;
        if (park) {
            bool parked = attr.empty() ? park->isParked(id)
                                       : park->isParked(id, attr);
            if (query.parked == ParkedFilter::OnlyParked && !parked) continue;
            if (query.parked == ParkedFilter::ExcludeParked && parked) continue;
        } else if (query.parked == ParkedFilter::OnlyParked) {
            continue;  // no park info: nothing counts as parked
        }
        if (!attr.empty()) {
            if (fit == values.end()) continue;
            auto ait = fit->second.find(attr);
            if (ait == fit->second.end()) continue;
            if (ait->second < lo || ait->second > hi) continue;
        } else if (query.anyAttributeInRange) {
            if (!touched) continue;
            bool any = false;
            for (const auto& [name, value] : fit->second) {
                (void)name;
                if (value >= lo && value <= hi) { any = true; break; }
            }
            if (!any) continue;
        }
        out.push_back(id);
    }
    return out;
}
std::vector<FixtureId> queryDesk(const prog2::ProgrammerDesk& desk,
                                 const std::vector<FixtureId>& universe,
                                 const SelectionQuery& query) {
    return queryFixtures(desk.activeProgrammer().activeValues(), universe,
                         query, &desk.park);
}
std::vector<FixtureId> selectByQuery(prog2::ProgrammerDesk& desk,
                                     const std::vector<FixtureId>& universe,
                                     const SelectionQuery& query,
                                     RecallMode mode) {
    std::vector<FixtureId> hits = queryDesk(desk, universe, query);
    desk.activeProgrammer().select(hits, mode);
    return hits;
}
std::optional<FixtureId> nextTouched(const prog2::ProgrammerDesk& desk,
                                     std::optional<FixtureId> from,
                                     bool forward, bool wrap) {
    const prog2::Programmer& prog = desk.activeProgrammer();
    std::vector<FixtureId> touched = prog.touchedFixtures();
    if (touched.empty()) return std::nullopt;
    // Order: selection order first, then remaining touched ascending.
    std::vector<FixtureId> order;
    std::set<FixtureId> seen;
    for (FixtureId id : prog.selection().ids())
        if (std::find(touched.begin(), touched.end(), id) != touched.end() &&
            seen.insert(id).second)
            order.push_back(id);
    std::sort(touched.begin(), touched.end());
    for (FixtureId id : touched)
        if (seen.insert(id).second) order.push_back(id);
    if (!from) return forward ? order.front() : order.back();
    auto it = std::find(order.begin(), order.end(), *from);
    if (it == order.end()) {
        // Step from an untouched fixture: nearest touched after/before
        // it in ascending id order.
        if (forward) {
            for (FixtureId id : touched)
                if (id > *from) return id;
            return wrap ? std::optional<FixtureId>(touched.front())
                        : std::nullopt;
        }
        for (auto rit = touched.rbegin(); rit != touched.rend(); ++rit)
            if (*rit < *from) return *rit;
        return wrap ? std::optional<FixtureId>(touched.back()) : std::nullopt;
    }
    std::size_t index = static_cast<std::size_t>(it - order.begin());
    if (forward) {
        if (index + 1 < order.size()) return order[index + 1];
        return wrap ? std::optional<FixtureId>(order.front()) : std::nullopt;
    }
    if (index > 0) return order[index - 1];
    return wrap ? std::optional<FixtureId>(order.back()) : std::nullopt;
}

StoredSelection* StoredSelections::findMut(int id) {
    auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second;
}
const StoredSelection* StoredSelections::find(int id) const {
    auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second;
}
const StoredSelection* StoredSelections::findByName(
    const std::string& name) const {
    for (const auto& [id, entry] : entries_) {
        (void)id;
        if (lowerTrim(entry.name) == lowerTrim(name)) return &entry;
    }
    return nullptr;
}
bool StoredSelections::add(StoredSelection entry, bool replace, bool force) {
    if (entry.id <= 0 || trim(entry.name).empty()) return false;
    entry.name = trim(entry.name);
    if (const StoredSelection* clash = findByName(entry.name))
        if (clash->id != entry.id) return false;
    auto it = entries_.find(entry.id);
    if (it != entries_.end()) {
        if (!replace) return false;
        if (it->second.locked && !force) return false;
    }
    entry.fixtures = dedupeValid(entry.fixtures);
    entries_[entry.id] = std::move(entry);
    return true;
}
bool StoredSelections::remove(int id, bool force) {
    auto it = entries_.find(id);
    if (it == entries_.end()) return false;
    if (it->second.locked && !force) return false;
    entries_.erase(it);
    return true;
}
bool StoredSelections::rename(int id, std::string name) {
    StoredSelection* entry = findMut(id);
    if (!entry || trim(name).empty()) return false;
    if (const StoredSelection* clash = findByName(name))
        if (clash->id != id) return false;
    entry->name = trim(std::move(name));
    return true;
}
bool StoredSelections::setLocked(int id, bool locked) {
    StoredSelection* entry = findMut(id);
    if (!entry) return false;
    entry->locked = locked;
    return true;
}
std::vector<StoredSelection> StoredSelections::list() const {
    std::vector<StoredSelection> out;
    for (const auto& [id, entry] : entries_) { (void)id; out.push_back(entry); }
    return out;
}
std::vector<StoredSelection> StoredSelections::search(
    const std::string& needle) const {
    std::vector<StoredSelection> out;
    for (const StoredSelection& entry : list())
        if (containsCi(entry.name, needle) || containsCi(entry.tag, needle) ||
            containsCi(entry.notes, needle))
            out.push_back(entry);
    return out;
}
std::optional<int> StoredSelections::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < 1000000; ++id)
        if (!entries_.count(id)) return id;
    return std::nullopt;
}
BatchReport StoredSelections::captureFrom(const prog2::ProgrammerDesk& desk,
                                          int id, std::string name,
                                          bool replace) {
    StoredSelection entry;
    entry.id = id;
    entry.name = std::move(name);
    entry.fixtures = desk.activeProgrammer().selection().ids();
    if (!add(std::move(entry), replace))
        return fail("invalid id, duplicate name or locked entry");
    return okReport(desk.activeProgrammer().selection().size());
}
bool StoredSelections::recallTo(prog2::ProgrammerDesk& desk, int id,
                                RecallMode mode) const {
    const StoredSelection* entry = find(id);
    if (!entry) return false;
    desk.activeProgrammer().select(entry->fixtures, mode);
    return true;
}
BatchReport StoredSelections::derive(int newId, std::string name, int a, int b,
                                     prog2::GroupOp op) {
    const StoredSelection* ea = find(a);
    const StoredSelection* eb = find(b);
    if (!ea || !eb) return fail("unknown stored selection");
    StoredSelection entry;
    entry.id = newId;
    entry.name = std::move(name);
    switch (op) {
        case prog2::GroupOp::Union:
            entry.fixtures = prog2::unionOrdered(ea->fixtures, eb->fixtures);
            break;
        case prog2::GroupOp::Intersect:
            entry.fixtures = prog2::intersectOrdered(ea->fixtures, eb->fixtures);
            break;
        case prog2::GroupOp::Difference:
            entry.fixtures = prog2::differenceOrdered(ea->fixtures, eb->fixtures);
            break;
    }
    std::size_t count = entry.fixtures.size();
    if (!add(std::move(entry))) return fail("invalid id or duplicate name");
    return okReport(count);
}
std::vector<int> StoredSelections::containing(FixtureId fixture) const {
    std::vector<int> out;
    for (const auto& [id, entry] : entries_)
        if (std::find(entry.fixtures.begin(), entry.fixtures.end(), fixture) !=
            entry.fixtures.end())
            out.push_back(id);
    return out;
}
std::vector<std::string> StoredSelections::validate(
    const std::vector<FixtureId>& universe) const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    std::set<FixtureId> known(universe.begin(), universe.end());
    for (const auto& [id, entry] : entries_) {
        if (!names.insert(lowerTrim(entry.name)).second)
            problems.push_back("duplicate stored selection name: " + entry.name);
        if (entry.fixtures.empty())
            problems.push_back("stored selection " + std::to_string(id) + " (" +
                               entry.name + ") is empty");
        if (!universe.empty())
            for (FixtureId fixture : entry.fixtures)
                if (!known.count(fixture))
                    problems.push_back("stored selection " + std::to_string(id) +
                                       " references unknown fixture " +
                                       std::to_string(fixture));
    }
    return problems;
}

// ==================================================== preset morph timeline
std::string easingName(Easing e) {
    switch (e) {
        case Easing::Linear: return "linear";
        case Easing::SmoothStep: return "smoothstep";
        case Easing::EaseIn: return "ease-in";
        case Easing::EaseOut: return "ease-out";
        case Easing::EaseInOut: return "ease-in-out";
        case Easing::Sine: return "sine";
        case Easing::Step: return "step";
    }
    return "linear";
}
std::optional<Easing> easingFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    for (Easing e : {Easing::Linear, Easing::SmoothStep, Easing::EaseIn,
                     Easing::EaseOut, Easing::EaseInOut, Easing::Sine,
                     Easing::Step})
        if (easingName(e) == n) return e;
    return std::nullopt;
}
double easeValue(Easing e, double t) {
    t = prog2::clamp01(t);
    switch (e) {
        case Easing::Linear: return t;
        case Easing::SmoothStep: return t * t * (3.0 - 2.0 * t);
        case Easing::EaseIn: return t * t;
        case Easing::EaseOut: return 1.0 - (1.0 - t) * (1.0 - t);
        case Easing::EaseInOut:
            return t < 0.5 ? 2.0 * t * t
                           : 1.0 - std::pow(-2.0 * t + 2.0, 2.0) / 2.0;
        case Easing::Sine:
            return 0.5 - 0.5 * std::cos(t * 3.14159265358979323846);
        case Easing::Step: return t >= 1.0 ? 1.0 : 0.0;
    }
    return t;
}
std::string morphLoopName(MorphLoop m) {
    switch (m) {
        case MorphLoop::Once: return "once";
        case MorphLoop::Loop: return "loop";
        case MorphLoop::PingPong: return "pingpong";
    }
    return "once";
}
std::optional<MorphLoop> morphLoopFromName(const std::string& name) {
    std::string n = lowerTrim(name);
    for (MorphLoop m : {MorphLoop::Once, MorphLoop::Loop, MorphLoop::PingPong})
        if (morphLoopName(m) == n) return m;
    return std::nullopt;
}
bool MorphTimeline::addKeyframe(MorphKeyframe keyframe, bool replaceSameTime) {
    if (keyframe.slot <= 0 || trim(keyframe.pool).empty()) return false;
    if (std::isnan(keyframe.time) || keyframe.time < 0.0) return false;
    for (MorphKeyframe& existing : keyframes_)
        if (std::abs(existing.time - keyframe.time) <= 1e-9) {
            if (!replaceSameTime) return false;
            existing = std::move(keyframe);
            return true;
        }
    auto pos = std::lower_bound(
        keyframes_.begin(), keyframes_.end(), keyframe.time,
        [](const MorphKeyframe& k, double time) { return k.time < time; });
    keyframes_.insert(pos, std::move(keyframe));
    return true;
}
bool MorphTimeline::removeKeyframe(std::size_t index) {
    if (index >= keyframes_.size()) return false;
    keyframes_.erase(keyframes_.begin() + static_cast<long>(index));
    return true;
}
std::size_t MorphTimeline::removePreset(const std::string& pool, int slot) {
    std::size_t before = keyframes_.size();
    keyframes_.erase(
        std::remove_if(keyframes_.begin(), keyframes_.end(),
                       [&](const MorphKeyframe& k) {
                           return k.slot == slot &&
                                  lowerTrim(k.pool) == lowerTrim(pool);
                       }),
        keyframes_.end());
    return before - keyframes_.size();
}
void MorphTimeline::setKeyframes(std::vector<MorphKeyframe> k) {
    keyframes_.clear();
    for (MorphKeyframe& keyframe : k) addKeyframe(std::move(keyframe), false);
}
double MorphTimeline::duration() const {
    if (keyframes_.size() < 2) return 0.0;
    return keyframes_.back().time - keyframes_.front().time;
}
std::vector<std::string> MorphTimeline::validate(
    const prog3::PresetPools& pools) const {
    std::vector<std::string> problems;
    if (keyframes_.empty()) problems.push_back("morph timeline is empty");
    for (const MorphKeyframe& k : keyframes_)
        if (!pools.find(k.pool, k.slot))
            problems.push_back("missing preset " + k.pool + " " +
                               std::to_string(k.slot) + " at t=" +
                               std::to_string(k.time));
    return problems;
}
double MorphTimeline::mapTime(double time, MorphLoop loop) const {
    if (keyframes_.empty() || std::isnan(time)) return 0.0;
    double start = keyframes_.front().time;
    double end = keyframes_.back().time;
    double span = end - start;
    if (span <= 0.0) return start;
    switch (loop) {
        case MorphLoop::Once:
            return std::clamp(time, start, end);
        case MorphLoop::Loop: {
            double t = std::fmod(time - start, span);
            if (t < 0.0) t += span;
            return start + t;
        }
        case MorphLoop::PingPong: {
            double period = 2.0 * span;
            double t = std::fmod(time - start, period);
            if (t < 0.0) t += period;
            return start + (t <= span ? t : period - t);
        }
    }
    return std::clamp(time, start, end);
}
namespace {
// Preset values as a plain map: selective as stored, global
// expanded onto the selection.
ValueMap expandPreset(const Preset& preset,
                      const std::vector<FixtureId>& selection) {
    if (preset.scope == PresetScope::Selective) return preset.values;
    ValueMap out;
    auto git = preset.values.find(0);
    if (git == preset.values.end()) return out;
    for (FixtureId id : dedupeValid(selection)) out[id] = git->second;
    return out;
}
} // namespace
MorphSample MorphTimeline::sample(const prog3::PresetPools& pools,
                                  const std::vector<FixtureId>& selection,
                                  double time, MorphLoop loop) const {
    MorphSample result;
    if (keyframes_.empty()) return result;
    double t = mapTime(time, loop);
    result.time = t;
    std::size_t from = 0;
    while (from + 1 < keyframes_.size() && keyframes_[from + 1].time <= t)
        ++from;
    std::size_t to = std::min(from + 1, keyframes_.size() - 1);
    result.fromIndex = from;
    result.toIndex = to;
    const Preset* presetA = pools.find(keyframes_[from].pool,
                                       keyframes_[from].slot);
    const Preset* presetB = pools.find(keyframes_[to].pool,
                                       keyframes_[to].slot);
    if (!presetA || !presetB) return result;
    double span = keyframes_[to].time - keyframes_[from].time;
    double rawT = span <= 0.0 ? 0.0 : (t - keyframes_[from].time) / span;
    double eased = easeValue(keyframes_[from].easingToNext, rawT);
    result.localT = eased;
    ValueMap a = expandPreset(*presetA, selection);
    ValueMap b = expandPreset(*presetB, selection);
    result.values = a;
    for (const auto& [id, attrs] : b)
        for (const auto& [attr, valueB] : attrs) {
            auto fit = a.find(id);
            double valueA = valueB;  // only in b: hold, do not fade in
            if (fit != a.end()) {
                auto ait = fit->second.find(attr);
                if (ait != fit->second.end()) valueA = ait->second;
            }
            result.values[id][attr] = valueA + (valueB - valueA) * eased;
        }
    result.fade = presetA->fade + (presetB->fade - presetA->fade) * eased;
    result.delay = presetA->delay + (presetB->delay - presetA->delay) * eased;
    result.ok = true;
    return result;
}
EditReport MorphTimeline::applyToDesk(prog2::ProgrammerDesk& desk,
                                      const prog3::PresetPools& pools,
                                      double time, MorphLoop loop) const {
    MorphSample sampled = sample(
        pools, desk.activeProgrammer().selection().ids(), time, loop);
    EditReport report;
    report.blind = desk.blind();
    if (!sampled.ok) return report;
    return editActive(desk, [&](prog2::ProgrammerState& state, EditReport& r) {
        for (const auto& [id, attrs] : sampled.values)
            for (const auto& [attr, value] : attrs) {
                if (desk.park.isParked(id, attr)) { ++r.skippedParked; continue; }
                auto& e = state.entries[id][attr];
                e.value = prog2::clamp01(value);
                e.fade = prog2::clampTime(sampled.fade);
                e.delay = prog2::clampTime(sampled.delay);
                e.active = true;
                ++r.applied;
            }
    });
}
void MorphTimeline::shiftTimes(double delta) {
    if (std::isnan(delta)) return;
    for (MorphKeyframe& k : keyframes_)
        k.time = std::max(0.0, k.time + delta);
    std::stable_sort(keyframes_.begin(), keyframes_.end(),
                     [](const MorphKeyframe& a, const MorphKeyframe& b) {
                         return a.time < b.time;
                     });
}
void MorphTimeline::scaleTimes(double factor) {
    if (std::isnan(factor) || factor < 0.0) return;
    for (MorphKeyframe& k : keyframes_) k.time *= factor;
    std::stable_sort(keyframes_.begin(), keyframes_.end(),
                     [](const MorphKeyframe& a, const MorphKeyframe& b) {
                         return a.time < b.time;
                     });
}
void MorphTimeline::reverse() {
    if (keyframes_.size() < 2) return;
    double start = keyframes_.front().time;
    double end = keyframes_.back().time;
    for (MorphKeyframe& k : keyframes_) k.time = start + (end - k.time);
    std::stable_sort(keyframes_.begin(), keyframes_.end(),
                     [](const MorphKeyframe& a, const MorphKeyframe& b) {
                         return a.time < b.time;
                     });
    // Easing belonged to the segment after each keyframe; after
    // mirroring, segment i is the old segment (n-2-i) reversed.
    std::vector<Easing> easings;
    for (const MorphKeyframe& k : keyframes_) easings.push_back(k.easingToNext);
    std::reverse(easings.begin(), easings.end());
    for (std::size_t i = 0; i < keyframes_.size(); ++i)
        keyframes_[i].easingToNext = easings[i];
}

// ================================================= branching history + log
int HistoryTree::push(prog2::ProgrammerState state, std::string label) {
    sanitiseState(state);
    Node node;
    node.id = nextId_++;
    node.parent = current_.value_or(0);
    node.label = std::move(label);
    node.state = std::move(state);
    node.tick = ++tick_;
    int id = node.id;
    nodes_[id] = std::move(node);
    current_ = id;
    return id;
}
const HistoryTree::Node* HistoryTree::find(int id) const {
    auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second;
}
const HistoryTree::Node* HistoryTree::current() const {
    return current_ ? find(*current_) : nullptr;
}
std::optional<prog2::ProgrammerState> HistoryTree::checkout(int id) {
    const Node* node = find(id);
    if (!node) return std::nullopt;
    current_ = id;
    return node->state;
}
bool HistoryTree::renameNode(int id, std::string label) {
    auto it = nodes_.find(id);
    if (it == nodes_.end()) return false;
    it->second.label = std::move(label);
    return true;
}
std::vector<int> HistoryTree::children(int id) const {
    std::vector<int> out;
    for (const auto& [nodeId, node] : nodes_)
        if (node.parent == id) out.push_back(nodeId);
    return out;
}
std::vector<int> HistoryTree::leaves() const {
    std::set<int> parents;
    for (const auto& [id, node] : nodes_) {
        (void)id;
        if (node.parent != 0) parents.insert(node.parent);
    }
    std::vector<int> out;
    for (const auto& [id, node] : nodes_) {
        (void)node;
        if (!parents.count(id)) out.push_back(id);
    }
    return out;
}
std::vector<int> HistoryTree::path(int id) const {
    std::vector<int> reversed;
    std::set<int> seen;
    int cursor = id;
    while (cursor != 0 && seen.insert(cursor).second) {
        const Node* node = find(cursor);
        if (!node) return {};
        reversed.push_back(cursor);
        cursor = node->parent;
    }
    return {reversed.rbegin(), reversed.rend()};
}
int HistoryTree::depth(int id) const {
    std::vector<int> p = path(id);
    return p.empty() ? -1 : static_cast<int>(p.size()) - 1;
}
std::optional<StateDiff> HistoryTree::diffNodes(int a, int b) const {
    const Node* na = find(a);
    const Node* nb = find(b);
    if (!na || !nb) return std::nullopt;
    return diffStates(na->state, nb->state);
}
std::size_t HistoryTree::prune(std::size_t maxNodes) {
    std::size_t removed = 0;
    std::set<int> protectedIds;
    if (current_)
        for (int id : path(*current_)) protectedIds.insert(id);
    while (nodes_.size() > maxNodes) {
        std::optional<int> victim;
        for (int leaf : leaves()) {
            if (protectedIds.count(leaf)) continue;
            if (!victim || leaf < *victim) victim = leaf;
        }
        if (!victim) break;  // only protected nodes remain
        nodes_.erase(*victim);
        ++removed;
    }
    return removed;
}
std::vector<std::string> HistoryTree::validate() const {
    std::vector<std::string> problems;
    for (const auto& [id, node] : nodes_) {
        if (node.id != id)
            problems.push_back("history node key/id mismatch at " +
                               std::to_string(id));
        if (node.parent != 0 && !nodes_.count(node.parent))
            problems.push_back("history node " + std::to_string(id) +
                               " has missing parent");
        if (path(id).empty())
            problems.push_back("history node " + std::to_string(id) +
                               " is in a cycle or orphaned");
    }
    if (current_ && !nodes_.count(*current_))
        problems.push_back("current history node does not exist");
    return problems;
}
void HistoryTree::setNodes(std::map<int, Node> nodes,
                           std::optional<int> current, int nextId) {
    nodes_ = std::move(nodes);
    current_ = current;
    nextId_ = std::max(nextId, 1);
    tick_ = 0;
    for (const auto& [id, node] : nodes_) {
        (void)id;
        tick_ = std::max(tick_, node.tick);
        nextId_ = std::max(nextId_, node.id + 1);
    }
}

void EditJournal::record(std::string kind, std::string label,
                         std::string detail, std::size_t applied,
                         std::size_t skipped, bool ok) {
    JournalEntry entry;
    entry.tick = ++tick_;
    entry.kind = std::move(kind);
    entry.label = std::move(label);
    entry.detail = std::move(detail);
    entry.applied = applied;
    entry.skipped = skipped;
    entry.ok = ok;
    entries_.push_back(std::move(entry));
    if (limit_ > 0)
        while (entries_.size() > limit_)
            entries_.erase(entries_.begin());
}
std::vector<JournalEntry> EditJournal::filter(const std::string& kind,
                                              const std::string& needle) const {
    std::vector<JournalEntry> out;
    for (const JournalEntry& entry : entries_) {
        if (!kind.empty() && lowerTrim(entry.kind) != lowerTrim(kind)) continue;
        if (!needle.empty() && !containsCi(entry.label, needle) &&
            !containsCi(entry.detail, needle))
            continue;
        out.push_back(entry);
    }
    return out;
}
std::vector<JournalEntry> EditJournal::last(std::size_t n) const {
    if (n >= entries_.size()) return entries_;
    return {entries_.end() - static_cast<long>(n), entries_.end()};
}
void EditJournal::setLimit(std::size_t n) {
    limit_ = n;
    if (limit_ > 0)
        while (entries_.size() > limit_)
            entries_.erase(entries_.begin());
}

// ------------------------------------------------------------------ facade
BatchReport Prog5Desk::createWorldFromDesk(int id, std::string name,
                                           std::string owner) {
    ProgrammerWorld world;
    world.id = id;
    world.name = name;
    world.owner = std::move(owner);
    if (!worlds.add(std::move(world))) {
        journal.record("world", "create", name, 0, 0, false);
        return fail("invalid id or duplicate name");
    }
    BatchReport captured = worlds.captureFrom(prog4.prog3.desk, id);
    journal.record("world", "create", name, captured.affected,
                   captured.skipped, captured.ok);
    return captured;
}
BatchReport Prog5Desk::switchWorld(int id) {
    BatchReport report = worlds.switchTo(prog4.prog3.desk, id);
    journal.record("world", "switch", std::to_string(id), report.affected,
                   report.skipped, report.ok);
    return report;
}
BatchReport Prog5Desk::captureWorld(int id) {
    BatchReport report = worlds.captureFrom(prog4.prog3.desk, id);
    journal.record("world", "capture", std::to_string(id), report.affected,
                   report.skipped, report.ok);
    return report;
}
BatchReport Prog5Desk::applyWorld(int id, WorldApplyMode mode) {
    BatchReport report = worlds.applyTo(prog4.prog3.desk, id, mode);
    journal.record("world", "apply", std::to_string(id), report.affected,
                   report.skipped, report.ok);
    return report;
}
EditReport Prog5Desk::transform(const std::string& attr,
                                const ValueTransform& t) {
    EditReport report = transformAttribute(prog4.prog3.desk, attr, t);
    journal.record("transform", transformKindName(t.kind), attr,
                   report.applied, report.skippedParked, report.applied > 0);
    return report;
}
EditReport Prog5Desk::knockout(const std::string& attr, KnockoutMode mode) {
    EditReport report = knockoutAttribute(prog4.prog3.desk, attr, mode);
    journal.record("knockout", attr,
                   mode == KnockoutMode::Remove ? "remove" : "deactivate",
                   report.applied, report.skippedParked, true);
    return report;
}
EditReport Prog5Desk::extract(const ValueMap& reference, bool overwrite) {
    EditReport report = extractValues(prog4.prog3.desk, reference, {}, {},
                                      overwrite);
    journal.record("extract", "reference", "", report.applied,
                   report.skippedParked, true);
    return report;
}
EditReport Prog5Desk::applyMorph(double time, MorphLoop loop) {
    EditReport report =
        morph.applyToDesk(prog4.prog3.desk, prog4.prog3.presets, time, loop);
    journal.record("morph", morphLoopName(loop), std::to_string(time),
                   report.applied, report.skippedParked, report.applied > 0);
    return report;
}
int Prog5Desk::pushHistory(std::string label) {
    int id = history.push(prog4.prog3.desk.activeProgrammer().state(),
                          std::move(label));
    journal.record("history", "push", std::to_string(id), 1, 0, true);
    return id;
}
bool Prog5Desk::checkoutHistory(int nodeId) {
    auto state = history.checkout(nodeId);
    if (!state) {
        journal.record("history", "checkout", std::to_string(nodeId), 0, 0,
                       false);
        return false;
    }
    prog4.prog3.desk.activeProgrammer().restore(std::move(*state));
    journal.record("history", "checkout", std::to_string(nodeId), 1, 0, true);
    return true;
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
    static Json makeBool(bool b) { Json j; j.type = Type::Bool; j.boolean = b; return j; }
    static Json makeNumber(double n) { Json j; j.type = Type::Number; j.number = n; return j; }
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
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos])))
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
                            if (pos + 4 >= s.size()) { ok = false; return {}; }
                            unsigned code = 0;
                            for (int i = 0; i < 4; ++i) {
                                char h = s[++pos];
                                code *= 16;
                                if (h >= '0' && h <= '9') code += h - '0';
                                else if (h >= 'a' && h <= 'f') code += h - 'a' + 10;
                                else if (h >= 'A' && h <= 'F') code += h - 'A' + 10;
                                else { ok = false; return {}; }
                            }
                            if (code < 0x80) {
                                out += static_cast<char>(code);
                            } else if (code < 0x800) {
                                out += static_cast<char>(0xC0 | (code >> 6));
                                out += static_cast<char>(0x80 | (code & 0x3F));
                            } else {
                                out += static_cast<char>(0xE0 | (code >> 12));
                                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                                out += static_cast<char>(0x80 | (code & 0x3F));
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
            if (std::isfinite(j.number) && j.number == std::floor(j.number) &&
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
            if (e.type != Json::Type::Array || e.array.size() != 6) return false;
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

std::string Prog5Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(5);
    if (auto prog4Json = parseJson(prog4.toJson()))
        root.object["prog4"] = *prog4Json;

    Json worldList = Json::makeArray();
    for (const auto& [id, world] : worlds.worlds()) {
        (void)id;
        Json filterFixtures = Json::makeArray();
        for (FixtureId f : world.filter.fixtures)
            filterFixtures.array.push_back(Json::makeNumber(f));
        Json filterAttrs = Json::makeArray();
        for (const std::string& a : world.filter.attributes)
            filterAttrs.array.push_back(Json::makeString(a));
        worldList.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(world.id)},
            {"name", Json::makeString(world.name)},
            {"owner", Json::makeString(world.owner)},
            {"color", Json::makeString(world.color)},
            {"notes", Json::makeString(world.notes)},
            {"locked", Json::makeBool(world.locked)},
            {"hidden", Json::makeBool(world.hidden)},
            {"priority", Json::makeNumber(world.priority)},
            {"revision", Json::makeNumber(static_cast<double>(world.revision))},
            {"filterFixtures", std::move(filterFixtures)},
            {"filterAttributes", std::move(filterAttrs)},
            {"state", stateToJson(world.state)},
        }));
    }
    root.object["worlds"] = Json::makeObject({
        {"list", std::move(worldList)},
        {"active", worlds.activeId()
                       ? Json::makeNumber(*worlds.activeId())
                       : Json{}},
    });

    Json selectionList = Json::makeArray();
    for (const StoredSelection& entry : selections.list())
        selectionList.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(entry.id)},
            {"name", Json::makeString(entry.name)},
            {"fixtures", intsJson(entry.fixtures)},
            {"tag", Json::makeString(entry.tag)},
            {"color", Json::makeString(entry.color)},
            {"notes", Json::makeString(entry.notes)},
            {"locked", Json::makeBool(entry.locked)},
        }));
    root.object["selections"] = std::move(selectionList);

    Json keyframes = Json::makeArray();
    for (const MorphKeyframe& k : morph.keyframes())
        keyframes.array.push_back(Json::makeObject({
            {"time", Json::makeNumber(k.time)},
            {"pool", Json::makeString(k.pool)},
            {"slot", Json::makeNumber(k.slot)},
            {"easing", Json::makeString(easingName(k.easingToNext))},
            {"label", Json::makeString(k.label)},
        }));
    root.object["morph"] = std::move(keyframes);

    Json nodes = Json::makeArray();
    for (const auto& [id, node] : history.nodes()) {
        (void)id;
        nodes.array.push_back(Json::makeObject({
            {"id", Json::makeNumber(node.id)},
            {"parent", Json::makeNumber(node.parent)},
            {"label", Json::makeString(node.label)},
            {"tick", Json::makeNumber(static_cast<double>(node.tick))},
            {"state", stateToJson(node.state)},
        }));
    }
    root.object["history"] = Json::makeObject({
        {"nodes", std::move(nodes)},
        {"current", history.currentId()
                        ? Json::makeNumber(*history.currentId())
                        : Json{}},
        {"nextId", Json::makeNumber(history.nextId())},
    });

    Json journalEntries = Json::makeArray();
    for (const JournalEntry& entry : journal.entries())
        journalEntries.array.push_back(Json::makeObject({
            {"tick", Json::makeNumber(static_cast<double>(entry.tick))},
            {"kind", Json::makeString(entry.kind)},
            {"label", Json::makeString(entry.label)},
            {"detail", Json::makeString(entry.detail)},
            {"applied", Json::makeNumber(static_cast<double>(entry.applied))},
            {"skipped", Json::makeNumber(static_cast<double>(entry.skipped))},
            {"ok", Json::makeBool(entry.ok)},
        }));
    root.object["journal"] = Json::makeObject({
        {"entries", std::move(journalEntries)},
        {"tick", Json::makeNumber(static_cast<double>(journal.tick()))},
    });
    return dumpJson(root);
}

bool Prog5Desk::fromJson(const std::string& json, std::string* error) {
    auto parsed = parseJson(json);
    auto failWith = [&](std::string message) {
        if (error) *error = std::move(message);
        return false;
    };
    if (!parsed || parsed->type != Json::Type::Object)
        return failWith("malformed JSON");
    const Json& root = *parsed;
    Prog5Desk next;
    const Json* prog4Json = root.find("prog4");
    if (!prog4Json) return failWith("missing prog4 state");
    std::string prog4Error;
    if (!next.prog4.fromJson(dumpJson(*prog4Json), &prog4Error))
        return failWith("prog4 state: " + prog4Error);

    if (const Json* worldsJson = root.find("worlds")) {
        if (worldsJson->type != Json::Type::Object)
            return failWith("worlds must be an object");
        if (const Json* list = worldsJson->find("list")) {
            if (list->type != Json::Type::Array)
                return failWith("world list must be an array");
            for (const Json& entry : list->array) {
                ProgrammerWorld world;
                world.id = entry.find("id") ? entry.find("id")->integer() : 0;
                world.name = entry.find("name") ? entry.find("name")->text() : "";
                world.owner = entry.find("owner") ? entry.find("owner")->text() : "";
                world.color = entry.find("color") ? entry.find("color")->text() : "";
                world.notes = entry.find("notes") ? entry.find("notes")->text() : "";
                world.locked = entry.find("locked") ? entry.find("locked")->flag() : false;
                world.hidden = entry.find("hidden") ? entry.find("hidden")->flag() : false;
                world.priority = entry.find("priority") ? entry.find("priority")->integer() : 0;
                world.revision = static_cast<std::uint64_t>(
                    entry.find("revision")
                        ? std::max(0.0, entry.find("revision")->num()) : 0.0);
                for (int f : intsFrom(entry.find("filterFixtures")))
                    world.filter.fixtures.insert(f);
                if (const Json* attrs = entry.find("filterAttributes"))
                    if (attrs->type == Json::Type::Array)
                        for (const Json& a : attrs->array)
                            world.filter.attributes.insert(a.text());
                if (const Json* state = entry.find("state"))
                    if (!stateFromJson(*state, world.state))
                        return failWith("malformed world state");
                if (next.worlds.find(world.id))
                    return failWith("duplicate world id in JSON");
                if (!next.worlds.add(std::move(world), true, true))
                    return failWith("invalid or duplicate world in JSON");
            }
        }
        if (const Json* active = worldsJson->find("active"))
            if (active->type == Json::Type::Number)
                if (!next.worlds.setActive(active->integer()))
                    return failWith("active world does not exist");
    }

    if (const Json* selectionsJson = root.find("selections")) {
        if (selectionsJson->type != Json::Type::Array)
            return failWith("selections must be an array");
        for (const Json& entry : selectionsJson->array) {
            StoredSelection stored;
            stored.id = entry.find("id") ? entry.find("id")->integer() : 0;
            stored.name = entry.find("name") ? entry.find("name")->text() : "";
            stored.fixtures = intsFrom(entry.find("fixtures"));
            stored.tag = entry.find("tag") ? entry.find("tag")->text() : "";
            stored.color = entry.find("color") ? entry.find("color")->text() : "";
            stored.notes = entry.find("notes") ? entry.find("notes")->text() : "";
            stored.locked = entry.find("locked") ? entry.find("locked")->flag() : false;
            if (next.selections.find(stored.id))
                return failWith("duplicate stored selection id in JSON");
            if (!next.selections.add(std::move(stored), true, true))
                return failWith("invalid or duplicate stored selection in JSON");
        }
    }

    if (const Json* morphJson = root.find("morph")) {
        if (morphJson->type != Json::Type::Array)
            return failWith("morph must be an array");
        for (const Json& entry : morphJson->array) {
            MorphKeyframe keyframe;
            keyframe.time = entry.find("time") ? entry.find("time")->num() : 0.0;
            keyframe.pool = entry.find("pool") ? entry.find("pool")->text() : "";
            keyframe.slot = entry.find("slot") ? entry.find("slot")->integer() : 0;
            keyframe.easingToNext =
                easingFromName(entry.find("easing")
                                   ? entry.find("easing")->text() : "linear")
                    .value_or(Easing::Linear);
            keyframe.label = entry.find("label") ? entry.find("label")->text() : "";
            if (!next.morph.addKeyframe(std::move(keyframe), false))
                return failWith("invalid or duplicate morph keyframe in JSON");
        }
    }

    if (const Json* historyJson = root.find("history")) {
        if (historyJson->type != Json::Type::Object)
            return failWith("history must be an object");
        std::map<int, HistoryTree::Node> nodes;
        if (const Json* list = historyJson->find("nodes")) {
            if (list->type != Json::Type::Array)
                return failWith("history nodes must be an array");
            for (const Json& entry : list->array) {
                HistoryTree::Node node;
                node.id = entry.find("id") ? entry.find("id")->integer() : 0;
                node.parent = entry.find("parent") ? entry.find("parent")->integer() : 0;
                node.label = entry.find("label") ? entry.find("label")->text() : "";
                node.tick = static_cast<std::uint64_t>(
                    entry.find("tick") ? std::max(0.0, entry.find("tick")->num()) : 0.0);
                if (node.id <= 0 || nodes.count(node.id))
                    return failWith("invalid or duplicate history node in JSON");
                if (const Json* state = entry.find("state"))
                    if (!stateFromJson(*state, node.state))
                        return failWith("malformed history state");
                nodes[node.id] = std::move(node);
            }
        }
        std::optional<int> current;
        if (const Json* c = historyJson->find("current"))
            if (c->type == Json::Type::Number) current = c->integer();
        int nextId = historyJson->find("nextId")
                         ? historyJson->find("nextId")->integer(1) : 1;
        next.history.setNodes(std::move(nodes), current, nextId);
        if (!next.history.validate().empty())
            return failWith("invalid history tree in JSON");
    }

    if (const Json* journalJson = root.find("journal")) {
        if (journalJson->type != Json::Type::Object)
            return failWith("journal must be an object");
        std::vector<JournalEntry> entries;
        if (const Json* list = journalJson->find("entries")) {
            if (list->type != Json::Type::Array)
                return failWith("journal entries must be an array");
            for (const Json& entry : list->array) {
                JournalEntry e;
                e.tick = static_cast<std::uint64_t>(
                    entry.find("tick") ? std::max(0.0, entry.find("tick")->num()) : 0.0);
                e.kind = entry.find("kind") ? entry.find("kind")->text() : "";
                e.label = entry.find("label") ? entry.find("label")->text() : "";
                e.detail = entry.find("detail") ? entry.find("detail")->text() : "";
                e.applied = static_cast<std::size_t>(
                    entry.find("applied") ? std::max(0.0, entry.find("applied")->num()) : 0.0);
                e.skipped = static_cast<std::size_t>(
                    entry.find("skipped") ? std::max(0.0, entry.find("skipped")->num()) : 0.0);
                e.ok = entry.find("ok") ? entry.find("ok")->flag(true) : true;
                entries.push_back(std::move(e));
            }
        }
        std::uint64_t tick = static_cast<std::uint64_t>(
            journalJson->find("tick")
                ? std::max(0.0, journalJson->find("tick")->num()) : 0.0);
        next.journal.setEntries(std::move(entries), tick);
    }

    *this = std::move(next);
    return true;
}

} // namespace lumen::prog5
