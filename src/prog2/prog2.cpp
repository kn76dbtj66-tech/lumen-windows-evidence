// LUMEN prog2 implementation. See include/lumen/prog2/prog2.hpp.
#include "lumen/prog2/prog2.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

namespace lumen::prog2 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
std::vector<FixtureId> cleanIds(const std::vector<FixtureId>& in) {
    std::vector<FixtureId> out;
    for (FixtureId id : in)
        if (validFixture(id) && std::find(out.begin(), out.end(), id) == out.end())
            out.push_back(id);
    return out;
}
bool containsId(const std::vector<FixtureId>& v, FixtureId id) {
    return std::find(v.begin(), v.end(), id) != v.end();
}
void pruneEmpty(ValueMap& m) {
    for (auto it = m.begin(); it != m.end();)
        it = it->second.empty() ? m.erase(it) : std::next(it);
}

} // namespace

// ------------------------------------------------------------ attributes
std::string normalizeAttr(const std::string& attribute) {
    std::string s;
    for (char c : attribute)
        if (!std::isspace(static_cast<unsigned char>(c))) s += c;
    return lower(s);
}
bool validFixture(FixtureId id) { return id > 0; }
double clamp01(double v) {
    if (std::isnan(v)) return 0.0;
    return std::clamp(v, 0.0, 1.0);
}
double clampTime(double seconds) {
    if (std::isnan(seconds)) return 0.0;
    return std::clamp(seconds, 0.0, 3600.0);
}
FeatureGroup featureOf(const std::string& attribute) {
    const std::string a = normalizeAttr(attribute);
    if (a == "dimmer" || a == "intensity" || a == "shutter" || a == "strobe")
        return FeatureGroup::Dimmer;
    if (a == "pan" || a == "tilt" || a.rfind("pan", 0) == 0 || a.rfind("tilt", 0) == 0)
        return FeatureGroup::Position;
    static const std::set<std::string> color = {
        "red", "green", "blue", "white", "amber", "cyan", "magenta", "yellow",
        "uv", "lime", "color", "cto", "ctb", "hue", "saturation"};
    if (color.count(a)) return FeatureGroup::Color;
    static const std::set<std::string> beam = {
        "gobo", "prism", "iris", "frost", "beam", "animation", "rotation"};
    if (beam.count(a)) return FeatureGroup::Beam;
    if (a == "zoom" || a == "focus" || a == "edge") return FeatureGroup::Focus;
    static const std::set<std::string> control = {
        "speed", "effect", "macro", "reset", "lamp", "fan", "mode"};
    if (control.count(a)) return FeatureGroup::Control;
    return FeatureGroup::Other;
}
std::string featureName(FeatureGroup f) {
    switch (f) {
        case FeatureGroup::Dimmer: return "dimmer";
        case FeatureGroup::Position: return "position";
        case FeatureGroup::Color: return "color";
        case FeatureGroup::Beam: return "beam";
        case FeatureGroup::Focus: return "focus";
        case FeatureGroup::Control: return "control";
        case FeatureGroup::Other: return "other";
    }
    return "other";
}
std::string storeModeName(StoreMode m) {
    switch (m) {
        case StoreMode::Overwrite: return "overwrite";
        case StoreMode::Merge: return "merge";
        case StoreMode::Subtract: return "subtract";
        case StoreMode::CreateOnly: return "create-only";
    }
    return "merge";
}
std::string recallModeName(RecallMode m) {
    switch (m) {
        case RecallMode::Replace: return "replace";
        case RecallMode::Add: return "add";
        case RecallMode::Remove: return "remove";
        case RecallMode::Intersect: return "intersect";
    }
    return "replace";
}
std::string valueLayerName(ValueLayer l) {
    switch (l) {
        case ValueLayer::Base: return "base";
        case ValueLayer::Extra: return "layer";
        case ValueLayer::Programmer: return "programmer";
        case ValueLayer::Blind: return "blind";
        case ValueLayer::Highlight: return "highlight";
        case ValueLayer::Park: return "park";
    }
    return "base";
}

// ------------------------------------------------------------- selection
void Selection::set(std::vector<FixtureId> ids) { ids_ = cleanIds(ids); }
void Selection::add(const std::vector<FixtureId>& ids) {
    for (FixtureId id : cleanIds(ids))
        if (!contains(id)) ids_.push_back(id);
}
void Selection::remove(const std::vector<FixtureId>& ids) {
    ids_.erase(std::remove_if(ids_.begin(), ids_.end(),
                              [&](FixtureId id) { return containsId(ids, id); }),
               ids_.end());
}
void Selection::toggle(const std::vector<FixtureId>& ids) {
    for (FixtureId id : cleanIds(ids)) {
        auto it = std::find(ids_.begin(), ids_.end(), id);
        if (it == ids_.end()) ids_.push_back(id); else ids_.erase(it);
    }
}
void Selection::intersectWith(const std::vector<FixtureId>& ids) {
    ids_.erase(std::remove_if(ids_.begin(), ids_.end(),
                              [&](FixtureId id) { return !containsId(ids, id); }),
               ids_.end());
}
void Selection::invert(const std::vector<FixtureId>& universe) {
    std::vector<FixtureId> out;
    for (FixtureId id : cleanIds(universe))
        if (!contains(id)) out.push_back(id);
    ids_ = std::move(out);
}
void Selection::reverse() { std::reverse(ids_.begin(), ids_.end()); }
void Selection::sortAscending() { std::sort(ids_.begin(), ids_.end()); }
void Selection::sortDescending() { std::sort(ids_.rbegin(), ids_.rend()); }
void Selection::rotate(int steps) {
    if (ids_.size() < 2) return;
    const long long n = static_cast<long long>(ids_.size());
    long long k = ((steps % n) + n) % n;
    std::rotate(ids_.begin(), ids_.begin() + k, ids_.end());
}
void Selection::keepOddPositions() { keepEvery(2, 0); }
void Selection::keepEvenPositions() { keepEvery(2, 1); }
void Selection::keepEvery(std::size_t n, std::size_t offset) {
    if (n == 0) return;
    std::vector<FixtureId> out;
    for (std::size_t i = offset; i < ids_.size(); i += n) out.push_back(ids_[i]);
    ids_ = std::move(out);
}
bool Selection::contains(FixtureId id) const { return containsId(ids_, id); }
std::optional<std::size_t> Selection::indexOf(FixtureId id) const {
    auto it = std::find(ids_.begin(), ids_.end(), id);
    if (it == ids_.end()) return std::nullopt;
    return static_cast<std::size_t>(it - ids_.begin());
}
std::vector<FixtureId> unionOrdered(const std::vector<FixtureId>& a,
                                    const std::vector<FixtureId>& b) {
    std::vector<FixtureId> out = cleanIds(a);
    for (FixtureId id : cleanIds(b))
        if (!containsId(out, id)) out.push_back(id);
    return out;
}
std::vector<FixtureId> intersectOrdered(const std::vector<FixtureId>& a,
                                        const std::vector<FixtureId>& b) {
    std::vector<FixtureId> out;
    for (FixtureId id : cleanIds(a))
        if (containsId(b, id)) out.push_back(id);
    return out;
}
std::vector<FixtureId> differenceOrdered(const std::vector<FixtureId>& a,
                                         const std::vector<FixtureId>& b) {
    std::vector<FixtureId> out;
    for (FixtureId id : cleanIds(a))
        if (!containsId(b, id)) out.push_back(id);
    return out;
}

// ---------------------------------------------------------------- groups
StoreReport GroupStore::store(Group group, StoreMode mode) {
    StoreReport r;
    if (group.id <= 0) { r.message = "group id must be positive"; return r; }
    group.fixtures = cleanIds(group.fixtures);
    auto it = groups_.find(group.id);
    if (it != groups_.end() && it->second.frozen) {
        r.message = "group is frozen"; r.skipped = group.fixtures.size(); return r;
    }
    if (mode == StoreMode::CreateOnly && it != groups_.end()) {
        r.message = "group already exists"; r.skipped = group.fixtures.size(); return r;
    }
    if (it == groups_.end()) {
        if (mode == StoreMode::Subtract) { r.ok = true; r.message = "nothing to subtract"; return r; }
        r.added = group.fixtures.size();
        groups_.emplace(group.id, std::move(group));
    } else if (mode == StoreMode::Merge) {
        auto merged = unionOrdered(it->second.fixtures, group.fixtures);
        r.added = merged.size() - it->second.fixtures.size();
        r.updated = group.fixtures.size() - r.added;
        it->second.fixtures = std::move(merged);
        if (!group.name.empty()) it->second.name = group.name;
        if (!group.tag.empty()) it->second.tag = group.tag;
    } else if (mode == StoreMode::Subtract) {
        auto before = it->second.fixtures.size();
        it->second.fixtures = differenceOrdered(it->second.fixtures, group.fixtures);
        r.removed = before - it->second.fixtures.size();
        r.skipped = group.fixtures.size() - r.removed;
    } else {  // Overwrite
        for (FixtureId id : group.fixtures)
            (containsId(it->second.fixtures, id) ? r.updated : r.added)++;
        for (FixtureId id : it->second.fixtures)
            if (!containsId(group.fixtures, id)) r.removed++;
        it->second = std::move(group);
    }
    r.ok = true;
    r.message = "stored (" + storeModeName(mode) + ")";
    return r;
}
bool GroupStore::remove(int id) {
    auto it = groups_.find(id);
    if (it == groups_.end() || it->second.frozen) return false;
    groups_.erase(it);
    return true;
}
bool GroupStore::rename(int id, std::string name) {
    auto it = groups_.find(id);
    if (it == groups_.end() || it->second.frozen || name.empty()) return false;
    it->second.name = std::move(name);
    return true;
}
bool GroupStore::setFrozen(int id, bool frozen) {
    auto it = groups_.find(id);
    if (it == groups_.end()) return false;
    it->second.frozen = frozen;
    return true;
}
const Group* GroupStore::find(int id) const {
    auto it = groups_.find(id);
    return it == groups_.end() ? nullptr : &it->second;
}
const Group* GroupStore::findByName(const std::string& name) const {
    const std::string n = lower(name);
    for (const auto& [id, g] : groups_) if (lower(g.name) == n) return &g;
    return nullptr;
}
std::vector<Group> GroupStore::list() const {
    std::vector<Group> out;
    for (const auto& [id, g] : groups_) out.push_back(g);
    return out;
}
std::vector<Group> GroupStore::search(const std::string& needle) const {
    const std::string n = lower(needle);
    std::vector<Group> out;
    for (const auto& [id, g] : groups_)
        if (n.empty() || lower(g.name).find(n) != std::string::npos ||
            lower(g.tag).find(n) != std::string::npos)
            out.push_back(g);
    return out;
}
StoreReport GroupStore::derive(int newId, std::string name, int a, int b, GroupOp op) {
    StoreReport r;
    const Group* ga = find(a);
    const Group* gb = find(b);
    if (!ga || !gb) { r.message = "source group missing"; return r; }
    Group g;
    g.id = newId; g.name = std::move(name);
    g.fixtures = op == GroupOp::Union ? unionOrdered(ga->fixtures, gb->fixtures)
               : op == GroupOp::Intersect ? intersectOrdered(ga->fixtures, gb->fixtures)
                                          : differenceOrdered(ga->fixtures, gb->fixtures);
    return store(std::move(g), StoreMode::Overwrite);
}
bool GroupStore::recall(int id, Selection& selection, RecallMode mode) const {
    const Group* g = find(id);
    if (!g) return false;
    switch (mode) {
        case RecallMode::Replace: selection.set(g->fixtures); break;
        case RecallMode::Add: selection.add(g->fixtures); break;
        case RecallMode::Remove: selection.remove(g->fixtures); break;
        case RecallMode::Intersect: selection.intersectWith(g->fixtures); break;
    }
    return true;
}

// ------------------------------------------------------------ programmer
void Programmer::beginChange() { pending_ = state_; hasPending_ = true; }
void Programmer::endChange() {
    if (!hasPending_) return;
    hasPending_ = false;
    if (pending_ == state_) return;
    undo_.push_back(std::move(pending_));
    if (undo_.size() > historyLimit_)
        undo_.erase(undo_.begin(), undo_.begin() +
                    static_cast<long>(undo_.size() - historyLimit_));
    redo_.clear();
}
void Programmer::record() { beginChange(); }
bool Programmer::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(state_);
    state_ = undo_.back();
    undo_.pop_back();
    return true;
}
bool Programmer::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(state_);
    state_ = redo_.back();
    redo_.pop_back();
    return true;
}
void Programmer::restore(ProgrammerState s) {
    beginChange(); state_ = std::move(s); endChange();
}
void Programmer::select(std::vector<FixtureId> ids, RecallMode mode) {
    beginChange();
    switch (mode) {
        case RecallMode::Replace: state_.selection.set(std::move(ids)); break;
        case RecallMode::Add: state_.selection.add(ids); break;
        case RecallMode::Remove: state_.selection.remove(ids); break;
        case RecallMode::Intersect: state_.selection.intersectWith(ids); break;
    }
    endChange();
}
void Programmer::clearSelection() { beginChange(); state_.selection.clear(); endChange(); }
void Programmer::reverseSelection() { beginChange(); state_.selection.reverse(); endChange(); }
void Programmer::sortSelection(bool ascending) {
    beginChange();
    ascending ? state_.selection.sortAscending() : state_.selection.sortDescending();
    endChange();
}
void Programmer::rotateSelection(int steps) {
    beginChange(); state_.selection.rotate(steps); endChange();
}
void Programmer::keepOddPositions() { beginChange(); state_.selection.keepOddPositions(); endChange(); }
void Programmer::keepEvenPositions() { beginChange(); state_.selection.keepEvenPositions(); endChange(); }

bool Programmer::setAttribute(FixtureId id, const std::string& attr, double value,
                              double fade, double delay) {
    const std::string a = normalizeAttr(attr);
    if (!validFixture(id) || a.empty()) return false;
    beginChange();
    auto& e = state_.entries[id][a];
    e.value = clamp01(value); e.fade = clampTime(fade);
    e.delay = clampTime(delay); e.active = true;
    endChange();
    return true;
}
std::size_t Programmer::setAttribute(const std::string& attr, double value,
                                     double fade, double delay) {
    const std::string a = normalizeAttr(attr);
    if (a.empty() || state_.selection.empty()) return 0;
    beginChange();
    for (FixtureId id : state_.selection.ids()) {
        auto& e = state_.entries[id][a];
        e.value = clamp01(value); e.fade = clampTime(fade);
        e.delay = clampTime(delay); e.active = true;
    }
    const std::size_t n = state_.selection.size();
    endChange();
    return n;
}
std::size_t Programmer::adjustAttribute(const std::string& attr, double delta) {
    const std::string a = normalizeAttr(attr);
    if (a.empty() || std::isnan(delta)) return 0;
    beginChange();
    std::size_t n = 0;
    for (FixtureId id : state_.selection.ids()) {
        auto& e = state_.entries[id][a];   // unseen parameters start at 0
        e.value = clamp01(e.value + delta); e.active = true; ++n;
    }
    endChange();
    return n;
}
std::size_t Programmer::spread(const std::string& attr, double from, double to,
                               SpreadMode mode) {
    const std::string a = normalizeAttr(attr);
    const auto& ids = state_.selection.ids();
    if (a.empty() || ids.empty()) return 0;
    from = clamp01(from); to = clamp01(to);
    beginChange();
    const std::size_t n = ids.size();
    for (std::size_t i = 0; i < n; ++i) {
        double t = 0.0;
        if (n > 1) {
            const double center = static_cast<double>(n - 1) / 2.0;
            const double dist = std::abs(static_cast<double>(i) - center);
            switch (mode) {
                case SpreadMode::Linear: t = static_cast<double>(i) / (n - 1); break;
                case SpreadMode::Mirror: t = center == 0 ? 1.0 : 1.0 - dist / center; break;
                case SpreadMode::CenterOut: t = center == 0 ? 0.0 : dist / center; break;
            }
        }
        auto& e = state_.entries[ids[i]][a];
        e.value = clamp01(from + (to - from) * t); e.active = true;
    }
    endChange();
    return n;
}
std::size_t Programmer::align(const std::string& attr, AlignMode mode) {
    const std::string a = normalizeAttr(attr);
    const auto& ids = state_.selection.ids();
    if (a.empty() || ids.empty()) return 0;
    std::vector<double> vals;
    for (FixtureId id : ids)
        if (auto v = value(id, a)) vals.push_back(*v);
    if (vals.empty()) return 0;
    double target = vals.front();
    switch (mode) {
        case AlignMode::First: target = vals.front(); break;
        case AlignMode::Last: target = vals.back(); break;
        case AlignMode::Average: {
            double s = 0; for (double v : vals) s += v;
            target = s / static_cast<double>(vals.size()); break;
        }
        case AlignMode::Min: target = *std::min_element(vals.begin(), vals.end()); break;
        case AlignMode::Max: target = *std::max_element(vals.begin(), vals.end()); break;
    }
    return setAttribute(a, target);
}
std::size_t Programmer::setFade(const std::string& attr, double seconds) {
    const std::string a = normalizeAttr(attr);
    if (a.empty()) return 0;
    beginChange();
    std::size_t n = 0;
    for (FixtureId id : state_.selection.ids()) {
        state_.entries[id][a].fade = clampTime(seconds); ++n;
    }
    endChange();
    return n;
}
std::size_t Programmer::setDelay(const std::string& attr, double seconds) {
    const std::string a = normalizeAttr(attr);
    if (a.empty()) return 0;
    beginChange();
    std::size_t n = 0;
    for (FixtureId id : state_.selection.ids()) {
        state_.entries[id][a].delay = clampTime(seconds); ++n;
    }
    endChange();
    return n;
}
std::size_t Programmer::deactivate(const std::string& attr) {
    const std::string a = normalizeAttr(attr);
    beginChange();
    std::size_t n = 0;
    for (FixtureId id : state_.selection.ids()) {
        auto fi = state_.entries.find(id);
        if (fi == state_.entries.end()) continue;
        auto ai = fi->second.find(a);
        if (ai != fi->second.end() && ai->second.active) { ai->second.active = false; ++n; }
    }
    endChange();
    return n;
}
std::size_t Programmer::deactivateFeature(FeatureGroup feature) {
    beginChange();
    std::size_t n = 0;
    for (FixtureId id : state_.selection.ids()) {
        auto fi = state_.entries.find(id);
        if (fi == state_.entries.end()) continue;
        for (auto& [a, e] : fi->second)
            if (featureOf(a) == feature && e.active) { e.active = false; ++n; }
    }
    endChange();
    return n;
}
std::size_t Programmer::activate(const std::string& attr) {
    const std::string a = normalizeAttr(attr);
    beginChange();
    std::size_t n = 0;
    for (FixtureId id : state_.selection.ids()) {
        auto fi = state_.entries.find(id);
        if (fi == state_.entries.end()) continue;
        auto ai = fi->second.find(a);
        if (ai != fi->second.end() && !ai->second.active) { ai->second.active = true; ++n; }
    }
    endChange();
    return n;
}
bool Programmer::releaseFixture(FixtureId id) {
    beginChange();
    const bool erased = state_.entries.erase(id) > 0;
    endChange();
    return erased;
}
void Programmer::clearValues() { beginChange(); state_.entries.clear(); endChange(); }
void Programmer::clearAll() {
    beginChange(); state_.entries.clear(); state_.selection.clear(); endChange();
}
std::optional<AttrEntry> Programmer::entry(FixtureId id, const std::string& attr) const {
    auto fi = state_.entries.find(id);
    if (fi == state_.entries.end()) return std::nullopt;
    auto ai = fi->second.find(normalizeAttr(attr));
    if (ai == fi->second.end()) return std::nullopt;
    return ai->second;
}
std::optional<double> Programmer::value(FixtureId id, const std::string& attr) const {
    auto e = entry(id, attr);
    return e ? std::optional<double>(e->value) : std::nullopt;
}
ValueMap Programmer::activeValues() const {
    ValueMap out;
    for (const auto& [id, attrs] : state_.entries)
        for (const auto& [a, e] : attrs)
            if (e.active) out[id][a] = e.value;
    return out;
}
ValueMap Programmer::allValues() const {
    ValueMap out;
    for (const auto& [id, attrs] : state_.entries)
        for (const auto& [a, e] : attrs) out[id][a] = e.value;
    return out;
}
std::vector<FixtureId> Programmer::touchedFixtures() const {
    std::vector<FixtureId> out;
    for (const auto& [id, attrs] : state_.entries)
        if (!attrs.empty()) out.push_back(id);
    return out;
}
std::set<std::string> Programmer::touchedAttributes() const {
    std::set<std::string> out;
    for (const auto& [id, attrs] : state_.entries)
        for (const auto& [a, e] : attrs) out.insert(a);
    return out;
}

// ------------------------------------------------------------ layer stack
ValueMap flatten(const ResolvedMap& resolved) {
    ValueMap out;
    for (const auto& [id, attrs] : resolved)
        for (const auto& [a, rv] : attrs) out[id][a] = rv.value;
    return out;
}
void overlay(ResolvedMap& dst, const ValueMap& src, ValueLayer source,
             const std::string& layerName) {
    for (const auto& [id, attrs] : src) {
        if (!validFixture(id)) continue;
        for (const auto& [a, v] : attrs) {
            const std::string attr = normalizeAttr(a);
            if (!attr.empty())
                dst[id][attr] = {clamp01(v), source, layerName};
        }
    }
}
bool LayerStack::add(Layer layer) {
    if (layer.name.empty()) return false;
    remove(layer.name);
    layers_.push_back(std::move(layer));
    return true;
}
bool LayerStack::remove(const std::string& name) {
    auto it = std::remove_if(layers_.begin(), layers_.end(),
                             [&](const Layer& l) { return l.name == name; });
    const bool removed = it != layers_.end();
    layers_.erase(it, layers_.end());
    return removed;
}
bool LayerStack::setEnabled(const std::string& name, bool enabled) {
    for (auto& l : layers_)
        if (l.name == name) { l.enabled = enabled; return true; }
    return false;
}
const Layer* LayerStack::find(const std::string& name) const {
    for (const auto& l : layers_) if (l.name == name) return &l;
    return nullptr;
}
std::vector<Layer> LayerStack::list() const {
    std::vector<Layer> out = layers_;
    std::stable_sort(out.begin(), out.end(),
                     [](const Layer& a, const Layer& b) { return a.priority < b.priority; });
    return out;
}
void LayerStack::resolveInto(ResolvedMap& dst, bool includeBlind) const {
    for (const Layer& l : list()) {
        if (!l.enabled) continue;
        if (l.blind && !includeBlind) continue;
        overlay(dst, l.values, l.blind ? ValueLayer::Blind : ValueLayer::Extra, l.name);
    }
}

// ------------------------------------------------------------- store modes
ValueMap filterValues(const ValueMap& in, const StoreOptions& options) {
    std::set<std::string> attrs;
    for (const auto& a : options.attributes) attrs.insert(normalizeAttr(a));
    ValueMap out;
    for (const auto& [id, m] : in) {
        if (!validFixture(id)) continue;
        if (options.selectedOnly && !options.selection.contains(id)) continue;
        for (const auto& [a, v] : m) {
            const std::string attr = normalizeAttr(a);
            if (attr.empty()) continue;
            if (!attrs.empty() && !attrs.count(attr)) continue;
            if (!options.features.empty() && !options.features.count(featureOf(attr)))
                continue;
            out[id][attr] = clamp01(v);
        }
    }
    pruneEmpty(out);
    return out;
}
StoreReport applyStore(ValueMap& target, const ValueMap& incoming,
                       const StoreOptions& options) {
    StoreReport r;
    const ValueMap filtered = filterValues(incoming, options);
    std::size_t incomingCount = 0;
    for (const auto& [id, m] : incoming) incomingCount += m.size();
    std::size_t filteredCount = 0;
    for (const auto& [id, m] : filtered) filteredCount += m.size();
    r.skipped = incomingCount - filteredCount;
    if (options.mode == StoreMode::CreateOnly && !target.empty()) {
        r.message = "target already exists";
        r.skipped += filteredCount;
        return r;
    }
    if (options.mode == StoreMode::Overwrite || options.mode == StoreMode::CreateOnly) {
        for (const auto& [id, m] : filtered)
            for (const auto& [a, v] : m) {
                auto fi = target.find(id);
                (fi != target.end() && fi->second.count(a) ? r.updated : r.added)++;
            }
        for (const auto& [id, m] : target)
            for (const auto& [a, v] : m) {
                auto fi = filtered.find(id);
                if (fi == filtered.end() || !fi->second.count(a)) r.removed++;
            }
        target = filtered;
    } else if (options.mode == StoreMode::Merge) {
        for (const auto& [id, m] : filtered)
            for (const auto& [a, v] : m) {
                auto& slot = target[id];
                (slot.count(a) ? r.updated : r.added)++;
                slot[a] = v;
            }
    } else {  // Subtract
        for (const auto& [id, m] : filtered)
            for (const auto& [a, v] : m) {
                auto fi = target.find(id);
                if (fi != target.end() && fi->second.erase(a)) r.removed++;
                else r.skipped++;
            }
        pruneEmpty(target);
    }
    r.ok = true;
    r.message = "stored (" + storeModeName(options.mode) + ")";
    return r;
}
StoreReport storeFromProgrammer(ValueMap& target, const Programmer& programmer,
                                const StoreOptions& options, bool activeOnly) {
    StoreOptions o = options;
    if (o.selectedOnly && o.selection.empty()) o.selection = programmer.selection();
    return applyStore(target, activeOnly ? programmer.activeValues()
                                         : programmer.allValues(), o);
}

// ------------------------------------------------------------------- park
bool ParkRegistry::parkAttribute(FixtureId id, const std::string& attr, double value) {
    const std::string a = normalizeAttr(attr);
    if (!validFixture(id) || a.empty()) return false;
    parked_[id][a] = clamp01(value);
    return true;
}
std::size_t ParkRegistry::parkFixture(FixtureId id,
                                      const std::map<std::string, double>& values) {
    if (!validFixture(id)) return 0;
    std::size_t n = 0;
    for (const auto& [a, v] : values) if (parkAttribute(id, a, v)) ++n;
    return n;
}
bool ParkRegistry::unparkAttribute(FixtureId id, const std::string& attr) {
    auto fi = parked_.find(id);
    if (fi == parked_.end()) return false;
    const bool erased = fi->second.erase(normalizeAttr(attr)) > 0;
    if (fi->second.empty()) parked_.erase(fi);
    return erased;
}
bool ParkRegistry::unparkFixture(FixtureId id) { return parked_.erase(id) > 0; }
bool ParkRegistry::isParked(FixtureId id) const { return parked_.count(id) > 0; }
bool ParkRegistry::isParked(FixtureId id, const std::string& attr) const {
    auto fi = parked_.find(id);
    return fi != parked_.end() && fi->second.count(normalizeAttr(attr)) > 0;
}
std::vector<FixtureId> ParkRegistry::parkedFixtures() const {
    std::vector<FixtureId> out;
    for (const auto& [id, m] : parked_) out.push_back(id);
    return out;
}
std::size_t ParkRegistry::parkedCount() const {
    std::size_t n = 0;
    for (const auto& [id, m] : parked_) n += m.size();
    return n;
}

// -------------------------------------------------------------- highlight
void Highlight::enable(const Selection& selection) {
    enabled_ = true;
    current_ = selection.empty() ? std::nullopt
                                 : std::optional<FixtureId>(selection.ids().front());
}
bool Highlight::setCurrent(FixtureId id) {
    if (!validFixture(id)) return false;
    current_ = id;
    enabled_ = true;
    return true;
}
std::optional<FixtureId> Highlight::next(const Selection& selection) {
    if (selection.empty()) { current_.reset(); return std::nullopt; }
    if (!current_ || !selection.contains(*current_)) {
        current_ = selection.ids().front();
    } else {
        std::size_t i = *selection.indexOf(*current_);
        if (i + 1 < selection.size()) current_ = selection.ids()[i + 1];
        else if (config.wrap) current_ = selection.ids().front();
    }
    enabled_ = true;
    return current_;
}
std::optional<FixtureId> Highlight::previous(const Selection& selection) {
    if (selection.empty()) { current_.reset(); return std::nullopt; }
    if (!current_ || !selection.contains(*current_)) {
        current_ = selection.ids().back();
    } else {
        std::size_t i = *selection.indexOf(*current_);
        if (i > 0) current_ = selection.ids()[i - 1];
        else if (config.wrap) current_ = selection.ids().back();
    }
    enabled_ = true;
    return current_;
}
void Highlight::applyTo(ResolvedMap& dst, const Selection& selection) const {
    if (!enabled_ || !current_) return;
    if (config.solo)
        for (FixtureId id : selection.ids())
            if (id != *current_)
                dst[id]["dimmer"] = {clamp01(config.lowlight),
                                     ValueLayer::Highlight, "lowlight"};
    for (const auto& [a, v] : config.values) {
        const std::string attr = normalizeAttr(a);
        if (!attr.empty())
            dst[*current_][attr] = {clamp01(v), ValueLayer::Highlight, "highlight"};
    }
}

// ------------------------------------------------------------------- desk
bool ProgrammerDesk::enterBlind() {
    if (blindActive_) return false;
    blindProg_ = Programmer{};
    blindProg_.restore(live.state());
    liveAtBlindStart_ = live.activeValues();
    blindActive_ = true;
    touch();
    return true;
}
BlindReport ProgrammerDesk::commitBlind(StoreMode mode) {
    BlindReport r;
    if (!blindActive_) { r.message = "not in blind mode"; return r; }
    // Conflicts: live keys changed since blind started that blind also holds.
    const ValueMap liveNow = live.activeValues();
    const ValueMap blindValues = blindProg_.activeValues();
    for (const auto& [id, m] : blindValues)
        for (const auto& [a, v] : m) {
            auto before = liveAtBlindStart_.find(id);
            auto now = liveNow.find(id);
            const bool hadBefore = before != liveAtBlindStart_.end() && before->second.count(a);
            const bool hasNow = now != liveNow.end() && now->second.count(a);
            if (hadBefore != hasNow ||
                (hadBefore && hasNow && before->second.at(a) != now->second.at(a)))
                r.conflicts++;
        }
    ProgrammerState merged = live.state();
    if (mode == StoreMode::Overwrite) {
        merged = blindProg_.state();
    } else if (mode == StoreMode::Subtract) {
        for (const auto& [id, m] : blindProg_.entries())
            for (const auto& [a, e] : m) {
                auto fi = merged.entries.find(id);
                if (fi != merged.entries.end()) {
                    fi->second.erase(a);
                    if (fi->second.empty()) merged.entries.erase(fi);
                }
            }
    } else {  // Merge / CreateOnly behave as merge onto live entries
        for (const auto& [id, m] : blindProg_.entries())
            for (const auto& [a, e] : m) merged.entries[id][a] = e;
        merged.selection = blindProg_.selection();
    }
    for (const auto& [id, m] : blindValues) r.applied += m.size();
    live.restore(std::move(merged));   // one undo step on the live programmer
    blindActive_ = false;
    r.ok = true;
    r.message = "blind committed (" + storeModeName(mode) + ")";
    touch();
    return r;
}
bool ProgrammerDesk::discardBlind() {
    if (!blindActive_) return false;
    blindActive_ = false;
    blindProg_ = Programmer{};
    touch();
    return true;
}
EditReport ProgrammerDesk::setAttribute(const std::string& attr, double value,
                                        double fade, double delay) {
    EditReport r; r.blind = blindActive_;
    Programmer& p = activeProgrammer();
    for (FixtureId id : p.selection().ids()) {
        if (park.isParked(id, attr)) { r.skippedParked++; continue; }
        if (p.setAttribute(id, attr, value, fade, delay)) r.applied++;
    }
    if (r.applied) touch();
    return r;
}
EditReport ProgrammerDesk::adjustAttribute(const std::string& attr, double delta) {
    EditReport r; r.blind = blindActive_;
    Programmer& p = activeProgrammer();
    const std::string a = normalizeAttr(attr);
    for (FixtureId id : p.selection().ids()) {
        if (park.isParked(id, a)) { r.skippedParked++; continue; }
        const double cur = p.value(id, a).value_or(0.0);
        if (p.setAttribute(id, a, cur + delta)) r.applied++;
    }
    if (r.applied) touch();
    return r;
}
EditReport ProgrammerDesk::spread(const std::string& attr, double from, double to,
                                  SpreadMode mode) {
    // Spread over the unparked subset so the fan stays even.
    EditReport r; r.blind = blindActive_;
    Programmer& p = activeProgrammer();
    std::vector<FixtureId> targets;
    for (FixtureId id : p.selection().ids()) {
        if (park.isParked(id, attr)) r.skippedParked++;
        else targets.push_back(id);
    }
    if (targets.empty()) return r;
    const Selection saved = p.selection();
    p.select(targets);
    r.applied = p.spread(attr, from, to, mode);
    p.select(saved.ids());
    if (r.applied) touch();
    return r;
}
std::size_t ProgrammerDesk::parkSelection(const ValueMap& base) {
    const ValueMap out = outputValues(base);
    std::size_t n = 0;
    for (FixtureId id : activeProgrammer().selection().ids()) {
        auto it = out.find(id);
        if (it != out.end()) n += park.parkFixture(id, it->second);
        else n += park.parkFixture(id, {{"dimmer", 0.0}});
    }
    if (n) touch();
    return n;
}
std::size_t ProgrammerDesk::unparkSelection() {
    std::size_t n = 0;
    for (FixtureId id : activeProgrammer().selection().ids())
        if (park.unparkFixture(id)) ++n;
    if (n) touch();
    return n;
}
StoreReport ProgrammerDesk::storeGroupFromSelection(int id, std::string name,
                                                    StoreMode mode) {
    Group g;
    g.id = id; g.name = std::move(name);
    g.fixtures = activeProgrammer().selection().ids();
    StoreReport r = groups.store(std::move(g), mode);
    if (r.ok) touch();
    return r;
}
bool ProgrammerDesk::recallGroup(int id, RecallMode mode) {
    const Group* g = groups.find(id);
    if (!g) return false;
    activeProgrammer().select(g->fixtures, mode);
    touch();
    return true;
}
ResolvedMap ProgrammerDesk::resolve(const ValueMap& base, bool previewBlind) const {
    ResolvedMap out;
    overlay(out, base, ValueLayer::Base, "playback");
    layers.resolveInto(out, previewBlind);
    overlay(out, live.activeValues(), ValueLayer::Programmer, "programmer");
    if (previewBlind && blindActive_)
        overlay(out, blindProg_.activeValues(), ValueLayer::Blind, "blind");
    highlight.applyTo(out, live.selection());
    overlay(out, park.values(), ValueLayer::Park, "park");
    return out;
}

// ------------------------------------------------------------- persistence
namespace {

std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    return out;
}
std::string num(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}
std::string valuesJson(const ValueMap& m) {
    std::string s = "{";
    bool firstF = true;
    for (const auto& [id, attrs] : m) {
        if (!firstF) s += ",";
        firstF = false;
        s += "\"" + std::to_string(id) + "\":{";
        bool firstA = true;
        for (const auto& [a, v] : attrs) {
            if (!firstA) s += ",";
            firstA = false;
            s += "\"" + jsonEscape(a) + "\":" + num(v);
        }
        s += "}";
    }
    return s + "}";
}

// Minimal JSON value parser (objects/arrays/strings/numbers/bools/null).
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
    const Json* get(const std::string& k) const {
        if (type != Type::Object) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
};
struct JsonParser {
    const char* p;
    bool fail = false;
    void ws() { while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') ++p; }
    Json value() {
        ws();
        Json j;
        if (*p == '{') {
            ++p; j.type = Json::Type::Object; ws();
            if (*p == '}') { ++p; return j; }
            while (true) {
                Json k = value();
                if (fail || k.type != Json::Type::String) { fail = true; return j; }
                ws(); if (*p != ':') { fail = true; return j; } ++p;
                j.obj[k.str] = value();
                ws();
                if (*p == ',') { ++p; continue; }
                if (*p == '}') { ++p; return j; }
                fail = true; return j;
            }
        }
        if (*p == '[') {
            ++p; j.type = Json::Type::Array; ws();
            if (*p == ']') { ++p; return j; }
            while (true) {
                j.arr.push_back(value());
                ws();
                if (*p == ',') { ++p; continue; }
                if (*p == ']') { ++p; return j; }
                fail = true; return j;
            }
        }
        if (*p == '"') {
            ++p; j.type = Json::Type::String;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) {
                    ++p;
                    j.str += *p == 'n' ? '\n' : *p == 't' ? '\t' : *p;
                } else j.str += *p;
                ++p;
            }
            if (*p != '"') { fail = true; return j; }
            ++p; return j;
        }
        if (std::strncmp(p, "true", 4) == 0) { p += 4; j.type = Json::Type::Bool; j.boolean = true; return j; }
        if (std::strncmp(p, "false", 5) == 0) { p += 5; j.type = Json::Type::Bool; return j; }
        if (std::strncmp(p, "null", 4) == 0) { p += 4; return j; }
        char* end = nullptr;
        j.number = std::strtod(p, &end);
        if (end == p) { fail = true; return j; }
        p = end; j.type = Json::Type::Number;
        return j;
    }
};
bool parseValueMap(const Json* j, ValueMap& out) {
    if (!j || j->type != Json::Type::Object) return false;
    for (const auto& [idStr, attrs] : j->obj) {
        if (attrs.type != Json::Type::Object) return false;
        const int id = std::atoi(idStr.c_str());
        if (!validFixture(id)) return false;
        for (const auto& [a, v] : attrs.obj) {
            if (v.type != Json::Type::Number) return false;
            out[id][normalizeAttr(a)] = clamp01(v.number);
        }
    }
    return true;
}

} // namespace

std::string ProgrammerDesk::toJson() const {
    std::string s = "{\"version\":1,\"selection\":[";
    bool first = true;
    for (FixtureId id : live.selection().ids()) {
        if (!first) s += ",";
        first = false;
        s += std::to_string(id);
    }
    s += "],\"entries\":{";
    first = true;
    for (const auto& [id, attrs] : live.entries()) {
        if (!first) s += ",";
        first = false;
        s += "\"" + std::to_string(id) + "\":{";
        bool firstA = true;
        for (const auto& [a, e] : attrs) {
            if (!firstA) s += ",";
            firstA = false;
            s += "\"" + jsonEscape(a) + "\":{\"value\":" + num(e.value) +
                 ",\"fade\":" + num(e.fade) + ",\"delay\":" + num(e.delay) +
                 ",\"active\":" + (e.active ? "true" : "false") + "}";
        }
        s += "}";
    }
    s += "},\"groups\":[";
    first = true;
    for (const Group& g : groups.list()) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":" + std::to_string(g.id) + ",\"name\":\"" + jsonEscape(g.name) +
             "\",\"tag\":\"" + jsonEscape(g.tag) + "\",\"frozen\":" +
             (g.frozen ? "true" : "false") + ",\"fixtures\":[";
        bool firstF = true;
        for (FixtureId id : g.fixtures) {
            if (!firstF) s += ",";
            firstF = false;
            s += std::to_string(id);
        }
        s += "]}";
    }
    s += "],\"park\":" + valuesJson(park.values());
    s += ",\"highlight\":{\"enabled\":";
    s += highlight.enabled() ? "true" : "false";
    s += ",\"current\":";
    s += highlight.current() ? std::to_string(*highlight.current()) : "null";
    s += ",\"solo\":";
    s += highlight.config.solo ? "true" : "false";
    s += ",\"lowlight\":" + num(highlight.config.lowlight) + ",\"values\":{";
    first = true;
    for (const auto& [a, v] : highlight.config.values) {
        if (!first) s += ",";
        first = false;
        s += "\"" + jsonEscape(a) + "\":" + num(v);
    }
    s += "}}}";
    return s;
}

bool ProgrammerDesk::fromJson(const std::string& json, std::string* error) {
    JsonParser parser{json.c_str()};
    const Json root = parser.value();
    parser.ws();
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return false;
    };
    if (parser.fail || *parser.p != '\0' || root.type != Json::Type::Object)
        return fail("malformed JSON");
    // Parse into temporaries first: a bad file mutates nothing.
    ProgrammerState state;
    if (const Json* sel = root.get("selection")) {
        if (sel->type != Json::Type::Array) return fail("selection must be an array");
        std::vector<FixtureId> ids;
        for (const Json& v : sel->arr) {
            if (v.type != Json::Type::Number) return fail("selection ids must be numbers");
            ids.push_back(static_cast<FixtureId>(v.number));
        }
        state.selection.set(ids);
    }
    if (const Json* entries = root.get("entries")) {
        if (entries->type != Json::Type::Object) return fail("entries must be an object");
        for (const auto& [idStr, attrs] : entries->obj) {
            const int id = std::atoi(idStr.c_str());
            if (!validFixture(id) || attrs.type != Json::Type::Object)
                return fail("bad entry fixture");
            for (const auto& [a, e] : attrs.obj) {
                if (e.type != Json::Type::Object) return fail("bad entry");
                AttrEntry entry;
                if (const Json* v = e.get("value")) entry.value = clamp01(v->number);
                if (const Json* v = e.get("fade")) entry.fade = clampTime(v->number);
                if (const Json* v = e.get("delay")) entry.delay = clampTime(v->number);
                if (const Json* v = e.get("active")) entry.active = v->boolean;
                state.entries[id][normalizeAttr(a)] = entry;
            }
        }
    }
    std::map<int, Group> newGroups;
    if (const Json* gs = root.get("groups")) {
        if (gs->type != Json::Type::Array) return fail("groups must be an array");
        for (const Json& gj : gs->arr) {
            Group g;
            if (const Json* v = gj.get("id")) g.id = static_cast<int>(v->number);
            if (const Json* v = gj.get("name")) g.name = v->str;
            if (const Json* v = gj.get("tag")) g.tag = v->str;
            if (const Json* v = gj.get("frozen")) g.frozen = v->boolean;
            if (g.id <= 0) return fail("bad group id");
            if (const Json* fx = gj.get("fixtures")) {
                if (fx->type != Json::Type::Array) return fail("bad group fixtures");
                std::vector<FixtureId> ids;
                for (const Json& v : fx->arr) ids.push_back(static_cast<FixtureId>(v.number));
                g.fixtures = cleanIds(ids);
            }
            newGroups[g.id] = g;
        }
    }
    ValueMap newPark;
    if (root.get("park") && !parseValueMap(root.get("park"), newPark))
        return fail("bad park map");
    Highlight newHighlight;
    if (const Json* h = root.get("highlight")) {
        if (h->type != Json::Type::Object) return fail("bad highlight");
        if (const Json* v = h->get("solo")) newHighlight.config.solo = v->boolean;
        if (const Json* v = h->get("lowlight"))
            newHighlight.config.lowlight = clamp01(v->number);
        if (const Json* v = h->get("values")) {
            if (v->type != Json::Type::Object) return fail("bad highlight values");
            newHighlight.config.values.clear();
            for (const auto& [a, val] : v->obj)
                newHighlight.config.values[normalizeAttr(a)] = clamp01(val.number);
        }
        const Json* enabled = h->get("enabled");
        const Json* current = h->get("current");
        if (enabled && enabled->boolean && current &&
            current->type == Json::Type::Number)
            newHighlight.setCurrent(static_cast<FixtureId>(current->number));
    }
    live = Programmer{};
    live.restore(std::move(state));
    groups.setGroups(std::move(newGroups));
    park.setValues(std::move(newPark));
    highlight = newHighlight;
    blindActive_ = false;
    touch();
    return true;
}

} // namespace lumen::prog2
