// LUMEN prog14 implementation. See include/lumen/prog14/prog14.hpp.
#include "lumen/prog14/prog14.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace lumen::prog14 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
bool finite(double v) { return std::isfinite(v); }
bool containsText(const std::string& haystack, const std::string& needle) {
    return needle.empty() ||
           lower(haystack).find(lower(needle)) != std::string::npos;
}
bool nameTaken(const std::vector<std::string>& names, const std::string& name,
               const std::string& exceptLower = "") {
    std::string wanted = lower(trim(name));
    if (wanted.empty()) return true;
    for (const std::string& existing : names)
        if (lower(existing) == wanted && wanted != exceptLower) return true;
    return false;
}
EditReport14 fromReport13(const prog13::EditReport13& r) {
    EditReport14 out;
    out.applied = r.applied;
    out.skippedParked = r.skippedParked;
    out.skippedLocked = r.skippedLocked;
    out.skippedDenied = r.skippedDenied;
    out.skippedOther = r.skippedOther;
    out.removed = r.removed;
    out.shaped = r.shaped;
    out.blind = r.blind;
    return out;
}
int clampCount(int count) { return std::max(0, std::min(65535, count)); }

} // namespace

// ==================================================== coarse/fine pairs
std::vector<std::string> AttributePair::validate() const {
    std::vector<std::string> problems;
    if (prog2::normalizeAttr(coarse).empty())
        problems.push_back("pair with empty coarse attribute");
    if (prog2::normalizeAttr(fine).empty())
        problems.push_back("pair with empty fine attribute");
    if (!coarse.empty() && prog2::normalizeAttr(coarse) ==
                                prog2::normalizeAttr(fine))
        problems.push_back("pair coarse equals fine");
    return problems;
}

bool PairBook::add(AttributePair pair, bool replace) {
    pair.coarse = prog2::normalizeAttr(pair.coarse);
    pair.fine = prog2::normalizeAttr(pair.fine);
    if (!pair.validate().empty()) return false;
    auto existing = pairs_.find(pair.coarse);
    if (existing != pairs_.end() && existing->second == pair) return true;
    std::vector<std::string> conflicts;
    for (const auto& [coarse, other] : pairs_)
        if (other.coarse == pair.coarse || other.coarse == pair.fine ||
            other.fine == pair.coarse || other.fine == pair.fine)
            conflicts.push_back(coarse);
    if (!conflicts.empty() && !replace) return false;
    for (const std::string& coarse : conflicts) pairs_.erase(coarse);
    pairs_[pair.coarse] = std::move(pair);
    return true;
}
bool PairBook::add(const std::string& coarse, const std::string& fine,
                   bool inverted, bool replace) {
    return add(AttributePair{coarse, fine, inverted}, replace);
}
bool PairBook::removeByCoarse(const std::string& coarse) {
    return pairs_.erase(prog2::normalizeAttr(coarse)) > 0;
}
bool PairBook::removeByFine(const std::string& fine) {
    const AttributePair* pair = findByFine(fine);
    return pair != nullptr && pairs_.erase(pair->coarse) > 0;
}
const AttributePair* PairBook::findByCoarse(
    const std::string& coarse) const {
    auto it = pairs_.find(prog2::normalizeAttr(coarse));
    return it == pairs_.end() ? nullptr : &it->second;
}
const AttributePair* PairBook::findByFine(const std::string& fine) const {
    std::string attr = prog2::normalizeAttr(fine);
    for (const auto& [coarse, pair] : pairs_)
        if (pair.fine == attr) return &pair;
    return nullptr;
}
std::vector<AttributePair> PairBook::list() const {
    std::vector<AttributePair> out;
    for (const auto& [coarse, pair] : pairs_) out.push_back(pair);
    return out;
}
std::vector<AttributePair> PairBook::search(const std::string& needle) const {
    std::vector<AttributePair> out;
    for (const AttributePair& pair : list())
        if (containsText(pair.coarse, needle) ||
            containsText(pair.fine, needle))
            out.push_back(pair);
    return out;
}
std::size_t PairBook::useConventionPairs() {
    std::size_t added = 0;
    if (findByCoarse("pan") == nullptr && add("pan", "pan-fine")) ++added;
    if (findByCoarse("tilt") == nullptr && add("tilt", "tilt-fine")) ++added;
    return added;
}
int PairBook::combine(const AttributePair& pair, double coarseValue,
                      double fineValue) {
    auto byteOf = [](double v) {
        return static_cast<int>(std::lround(prog2::clamp01(v) * 255.0));
    };
    int raw = byteOf(coarseValue) * 256 + byteOf(fineValue);
    return pair.inverted ? 65535 - raw : raw;
}
std::pair<double, double> PairBook::split(const AttributePair& pair,
                                          int count) {
    int raw = clampCount(count);
    if (pair.inverted) raw = 65535 - raw;
    return {(raw / 256) / 255.0, (raw % 256) / 255.0};
}
std::optional<int> PairBook::combinedFor(const ValueMap& values,
                                         FixtureId fixture,
                                         const std::string& coarse) const {
    const AttributePair* pair = findByCoarse(coarse);
    if (pair == nullptr) return std::nullopt;
    auto fixtureIt = values.find(fixture);
    if (fixtureIt == values.end() ||
        fixtureIt->second.count(pair->coarse) == 0)
        return std::nullopt;
    double fine = 0.0;
    if (auto it = fixtureIt->second.find(pair->fine);
        it != fixtureIt->second.end())
        fine = it->second;
    return combine(*pair, fixtureIt->second.at(pair->coarse), fine);
}
ValueMap PairBook::planSet(FixtureId fixture, const std::string& coarse,
                           int count) const {
    ValueMap plan;
    const AttributePair* pair = findByCoarse(coarse);
    if (pair == nullptr || !prog2::validFixture(fixture)) return plan;
    auto [coarseValue, fineValue] = split(*pair, count);
    plan[fixture][pair->coarse] = coarseValue;
    plan[fixture][pair->fine] = fineValue;
    return plan;
}
ValueMap PairBook::planAdjust(const ValueMap& values,
                              const std::vector<FixtureId>& fixtures,
                              const std::string& coarse,
                              int deltaCounts) const {
    ValueMap plan;
    for (FixtureId fixture : fixtures) {
        std::optional<int> current = combinedFor(values, fixture, coarse);
        if (!current) continue;
        for (const auto& [id, attrs] :
             planSet(fixture, coarse, clampCount(*current + deltaCounts)))
            for (const auto& [attr, value] : attrs) plan[id][attr] = value;
    }
    return plan;
}
std::vector<std::pair<FixtureId, std::string>> PairBook::orphanFine(
    const ValueMap& values) const {
    std::vector<std::pair<FixtureId, std::string>> out;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs)
            if (const AttributePair* pair = findByFine(attr);
                pair != nullptr && attrs.count(pair->coarse) == 0)
                out.push_back({fixture, attr});
    return out;
}
std::vector<std::pair<FixtureId, std::string>> PairBook::missingFine(
    const ValueMap& values) const {
    std::vector<std::pair<FixtureId, std::string>> out;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs)
            if (const AttributePair* pair = findByCoarse(attr);
                pair != nullptr && attrs.count(pair->fine) == 0)
                out.push_back({fixture, attr});
    return out;
}
std::vector<std::string> PairBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> seen;
    for (const AttributePair& pair : list()) {
        for (const std::string& p : pair.validate()) problems.push_back(p);
        for (const std::string& attr : {pair.coarse, pair.fine})
            if (!seen.insert(attr).second)
                problems.push_back("attribute in two pairs: " + attr);
    }
    return problems;
}
void PairBook::setAll(std::map<std::string, AttributePair> all) {
    pairs_.clear();
    for (auto& [coarse, pair] : all) add(std::move(pair));
}

// ====================================================== tracking preview
std::vector<std::string> TrackedCue::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("tracked cue with invalid id");
    if (trim(name).empty()) problems.push_back("tracked cue with empty name");
    for (const auto& [fixture, attrs] : values) {
        if (!prog2::validFixture(fixture))
            problems.push_back("tracked cue with invalid fixture");
        for (const auto& [attr, value] : attrs) {
            if (prog2::normalizeAttr(attr).empty())
                problems.push_back("tracked cue with empty attribute");
            if (!finite(value))
                problems.push_back("tracked cue with non-finite value");
        }
    }
    return problems;
}

namespace {
ValueMap cleanValues(const ValueMap& in) {
    ValueMap out;
    for (const auto& [fixture, attrs] : in) {
        if (!prog2::validFixture(fixture)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (!name.empty() && finite(value))
                out[fixture][name] = prog2::clamp01(value);
        }
    }
    return out;
}
} // namespace

bool TrackingBook::add(TrackedCue cue, bool replace, bool force) {
    cue.name = trim(cue.name);
    cue.values = cleanValues(cue.values);
    if (!cue.validate().empty()) return false;
    auto existing = cues_.find(cue.id);
    if (existing != cues_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    std::vector<std::string> names;
    for (const auto& [id, other] : cues_)
        if (id != cue.id) names.push_back(other.name);
    if (nameTaken(names, cue.name)) return false;
    if (existing == cues_.end()) order_.push_back(cue.id);
    cues_[cue.id] = std::move(cue);
    return true;
}
bool TrackingBook::remove(int id, bool force) {
    auto it = cues_.find(id);
    if (it == cues_.end() || (it->second.locked && !force)) return false;
    cues_.erase(it);
    order_.erase(std::remove(order_.begin(), order_.end(), id), order_.end());
    return true;
}
TrackedCue* TrackingBook::findMut(int id) {
    auto it = cues_.find(id);
    return it == cues_.end() ? nullptr : &it->second;
}
const TrackedCue* TrackingBook::find(int id) const {
    auto it = cues_.find(id);
    return it == cues_.end() ? nullptr : &it->second;
}
const TrackedCue* TrackingBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (int id : order_)
        if (lower(cues_.at(id).name) == wanted) return &cues_.at(id);
    return nullptr;
}
bool TrackingBook::rename(int id, std::string name) {
    TrackedCue* cue = findMut(id);
    if (cue == nullptr) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, other] : cues_)
        if (otherId != id) names.push_back(other.name);
    if (nameTaken(names, name)) return false;
    cue->name = trim(name);
    return true;
}
bool TrackingBook::setBlock(int id, bool block) {
    TrackedCue* cue = findMut(id);
    if (cue == nullptr) return false;
    cue->block = block;
    return true;
}
bool TrackingBook::setEnabled(int id, bool enabled) {
    TrackedCue* cue = findMut(id);
    if (cue == nullptr) return false;
    cue->enabled = enabled;
    return true;
}
bool TrackingBook::setLocked(int id, bool locked) {
    TrackedCue* cue = findMut(id);
    if (cue == nullptr) return false;
    cue->locked = locked;
    return true;
}
bool TrackingBook::duplicate(int id, int newId, std::string name) {
    const TrackedCue* cue = find(id);
    if (cue == nullptr) return false;
    TrackedCue copy = *cue;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    if (!add(std::move(copy))) return false;
    // The copy sits right after its source in the order.
    order_.erase(std::remove(order_.begin(), order_.end(), newId),
                 order_.end());
    auto at = std::find(order_.begin(), order_.end(), id);
    order_.insert(at + 1, newId);
    return true;
}
bool TrackingBook::move(int id, std::size_t newIndex) {
    auto at = std::find(order_.begin(), order_.end(), id);
    if (at == order_.end()) return false;
    order_.erase(at);
    newIndex = std::min(newIndex, order_.size());
    order_.insert(order_.begin() + static_cast<std::ptrdiff_t>(newIndex), id);
    return true;
}
std::vector<TrackedCue> TrackingBook::list() const {
    std::vector<TrackedCue> out;
    for (int id : order_) out.push_back(cues_.at(id));
    return out;
}
std::vector<TrackedCue> TrackingBook::search(
    const std::string& needle) const {
    std::vector<TrackedCue> out;
    for (const TrackedCue& cue : list())
        if (containsText(cue.name, needle) ||
            containsText(cue.notes, needle) ||
            containsText(std::to_string(cue.id), needle))
            out.push_back(cue);
    return out;
}
std::optional<int> TrackingBook::nextFreeId(int from) const {
    for (int id = std::max(from, 1); id < std::numeric_limits<int>::max();
         ++id)
        if (cues_.count(id) == 0) return id;
    return std::nullopt;
}
std::optional<std::size_t> TrackingBook::indexOf(int id) const {
    auto at = std::find(order_.begin(), order_.end(), id);
    if (at == order_.end()) return std::nullopt;
    return static_cast<std::size_t>(at - order_.begin());
}
TrackedMap TrackingBook::stateAt(int id) const {
    TrackedMap state;
    if (find(id) == nullptr) return state;
    for (int cueId : order_) {
        const TrackedCue& cue = cues_.at(cueId);
        if (cue.enabled) {
            if (cue.block) state.clear();
            for (const auto& [fixture, attrs] : cue.values)
                for (const auto& [attr, value] : attrs)
                    state[fixture][attr] = {value, cueId, cueId != id};
        }
        if (cueId == id) break;
    }
    // Values set by earlier cues are tracked; if a later cue in
    // the walk re-set a key the source is already correct, only
    // the flag needs the final word.
    for (auto& [fixture, attrs] : state)
        for (auto& [attr, tracked] : attrs)
            tracked.tracked = tracked.sourceCueId != id;
    return state;
}
ValueMap TrackingBook::valuesAt(int id) const {
    ValueMap out;
    for (const auto& [fixture, attrs] : stateAt(id))
        for (const auto& [attr, tracked] : attrs)
            out[fixture][attr] = tracked.value;
    return out;
}
ValueMap TrackingBook::changesAt(int id) const {
    const TrackedCue* cue = find(id);
    if (cue == nullptr || !cue->enabled) return {};
    return cue->values;
}
TrackingDiff TrackingBook::diffBetween(int a, int b) const {
    TrackingDiff diff;
    ValueMap from = valuesAt(a);
    ValueMap to = valuesAt(b);
    for (const auto& [fixture, attrs] : to)
        for (const auto& [attr, value] : attrs) {
            auto fixtureIt = from.find(fixture);
            if (fixtureIt == from.end() ||
                fixtureIt->second.count(attr) == 0 ||
                std::abs(fixtureIt->second.at(attr) - value) > 1e-12)
                diff.changed[fixture][attr] = value;
        }
    for (const auto& [fixture, attrs] : from)
        for (const auto& [attr, value] : attrs) {
            auto fixtureIt = to.find(fixture);
            if (fixtureIt == to.end() ||
                fixtureIt->second.count(attr) == 0)
                diff.removed.push_back({fixture, attr});
        }
    return diff;
}
std::vector<std::string> TrackingBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const TrackedCue& cue : list()) {
        for (const std::string& p : cue.validate()) problems.push_back(p);
        if (!names.insert(lower(cue.name)).second)
            problems.push_back("duplicate tracked cue name: " + cue.name);
    }
    if (order_.size() != cues_.size())
        problems.push_back("tracking order does not match cue set");
    return problems;
}
void TrackingBook::setAll(std::vector<TrackedCue> cues) {
    clear();
    for (TrackedCue& cue : cues) add(std::move(cue), true, true);
}

// ================================================= selection step-through
void StepBook::setOrder(std::vector<FixtureId> order) {
    order_.clear();
    for (FixtureId id : order)
        if (prog2::validFixture(id) &&
            std::find(order_.begin(), order_.end(), id) == order_.end())
            order_.push_back(id);
    cursor_.reset();
    visited_.clear();
}
void StepBook::clear() {
    order_.clear();
    cursor_.reset();
    visited_.clear();
}
std::optional<FixtureId> StepBook::land(std::size_t index) {
    if (order_.empty()) return std::nullopt;
    cursor_ = std::min(index, order_.size() - 1);
    visited_.insert(order_[*cursor_]);
    return order_[*cursor_];
}
std::optional<FixtureId> StepBook::start(std::size_t index) {
    return land(index);
}
std::optional<FixtureId> StepBook::next() {
    if (order_.empty()) return std::nullopt;
    if (!cursor_) return land(0);
    std::size_t step = static_cast<std::size_t>(std::max(stepSize, 1));
    std::size_t target = *cursor_ + step;
    if (target >= order_.size()) {
        if (!wrap) return std::nullopt;
        target %= order_.size();
    }
    return land(target);
}
std::optional<FixtureId> StepBook::previous() {
    if (order_.empty()) return std::nullopt;
    if (!cursor_) return land(order_.size() - 1);
    long long step = std::max(stepSize, 1);
    long long target = static_cast<long long>(*cursor_) - step;
    if (target < 0) {
        if (!wrap) return std::nullopt;
        long long n = static_cast<long long>(order_.size());
        target = ((target % n) + n) % n;
    }
    return land(static_cast<std::size_t>(target));
}
std::optional<FixtureId> StepBook::jumpTo(FixtureId fixture) {
    auto at = std::find(order_.begin(), order_.end(), fixture);
    if (at == order_.end()) return std::nullopt;
    return land(static_cast<std::size_t>(at - order_.begin()));
}
std::optional<FixtureId> StepBook::jumpToIndex(std::size_t index) {
    if (index >= order_.size()) return std::nullopt;
    return land(index);
}
std::optional<FixtureId> StepBook::current() const {
    if (!cursor_ || *cursor_ >= order_.size()) return std::nullopt;
    return order_[*cursor_];
}
bool StepBook::setStepSize(int step) {
    stepSize = std::max(1, std::min(1000, step));
    return true;
}
std::vector<FixtureId> StepBook::unvisited() const {
    std::vector<FixtureId> out;
    for (FixtureId id : order_)
        if (visited_.count(id) == 0) out.push_back(id);
    return out;
}
double StepBook::progress() const {
    if (order_.empty()) return 0.0;
    std::size_t seen = 0;
    for (FixtureId id : order_)
        if (visited_.count(id)) ++seen;
    return static_cast<double>(seen) / static_cast<double>(order_.size());
}
void StepBook::resetVisited(bool keepCursor) {
    visited_.clear();
    if (!keepCursor) cursor_.reset();
    else if (auto here = current()) visited_.insert(*here);
}
std::optional<FixtureId> StepBook::nextUnvisited() {
    for (std::size_t i = 0; i < order_.size(); ++i)
        if (visited_.count(order_[i]) == 0) return land(i);
    return std::nullopt;
}
void StepBook::reverse() {
    std::optional<FixtureId> here = current();
    std::reverse(order_.begin(), order_.end());
    if (here) {
        auto at = std::find(order_.begin(), order_.end(), *here);
        cursor_ = static_cast<std::size_t>(at - order_.begin());
    }
}
void StepBook::rotate(int steps) {
    if (order_.empty()) return;
    std::optional<FixtureId> here = current();
    long long n = static_cast<long long>(order_.size());
    long long shift = ((static_cast<long long>(steps) % n) + n) % n;
    std::rotate(order_.begin(),
                order_.begin() + static_cast<std::ptrdiff_t>(shift),
                order_.end());
    if (here) {
        auto at = std::find(order_.begin(), order_.end(), *here);
        cursor_ = static_cast<std::size_t>(at - order_.begin());
    }
}
void StepBook::shuffle(unsigned seed) {
    std::optional<FixtureId> here = current();
    unsigned state = seed == 0 ? 1u : seed;
    auto nextRandom = [&state]() {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    };
    for (std::size_t i = order_.size(); i > 1; --i) {
        std::size_t j = nextRandom() % i;
        std::swap(order_[i - 1], order_[j]);
    }
    if (here) {
        auto at = std::find(order_.begin(), order_.end(), *here);
        cursor_ = static_cast<std::size_t>(at - order_.begin());
    }
}
std::vector<std::vector<FixtureId>> StepBook::batches(
    std::size_t size) const {
    std::vector<std::vector<FixtureId>> out;
    if (size == 0) return out;
    for (std::size_t i = 0; i < order_.size(); i += size) {
        std::vector<FixtureId> batch;
        for (std::size_t j = i; j < std::min(i + size, order_.size()); ++j)
            batch.push_back(order_[j]);
        out.push_back(std::move(batch));
    }
    return out;
}
std::vector<std::string> StepBook::validate() const {
    std::vector<std::string> problems;
    std::set<FixtureId> seen;
    for (FixtureId id : order_) {
        if (!prog2::validFixture(id))
            problems.push_back("stepper with invalid fixture");
        if (!seen.insert(id).second)
            problems.push_back("stepper with duplicate fixture");
    }
    if (cursor_ && *cursor_ >= order_.size())
        problems.push_back("stepper cursor outside order");
    if (stepSize < 1) problems.push_back("stepper step size below 1");
    for (FixtureId id : visited_)
        if (seen.count(id) == 0)
            problems.push_back("stepper visited fixture not in order");
    return problems;
}
void StepBook::setAll(std::vector<FixtureId> order,
                      std::optional<std::size_t> cursor, bool wrapFlag,
                      int step, std::set<FixtureId> visited) {
    setOrder(std::move(order));
    wrap = wrapFlag;
    setStepSize(step);
    visited_.clear();
    for (FixtureId id : visited)
        if (std::find(order_.begin(), order_.end(), id) != order_.end())
            visited_.insert(id);
    if (cursor && *cursor < order_.size()) cursor_ = cursor;
}

// ==================================================== sub-fixture cells
std::vector<std::string> CellLayout::validate() const {
    std::vector<std::string> problems;
    if (!prog2::validFixture(fixture))
        problems.push_back("cell layout with invalid fixture");
    if (cells < 1 || cells > 1024)
        problems.push_back("cell layout cells outside 1..1024");
    if (columns < 0 || columns > cells)
        problems.push_back("cell layout columns outside 0..cells");
    return problems;
}
std::string cellPatternName(CellPattern p) {
    switch (p) {
        case CellPattern::All: return "all";
        case CellPattern::Odd: return "odd";
        case CellPattern::Even: return "even";
        case CellPattern::Checker: return "checker";
        case CellPattern::FirstHalf: return "first-half";
        case CellPattern::SecondHalf: return "second-half";
    }
    return "all";
}
std::optional<CellPattern> cellPatternFromName(const std::string& name) {
    std::string wanted = lower(trim(name));
    for (CellPattern p : {CellPattern::All, CellPattern::Odd,
                          CellPattern::Even, CellPattern::Checker,
                          CellPattern::FirstHalf, CellPattern::SecondHalf})
        if (cellPatternName(p) == wanted) return p;
    return std::nullopt;
}
std::string cellAggregateName(CellAggregate a) {
    switch (a) {
        case CellAggregate::Average: return "average";
        case CellAggregate::Max: return "max";
        case CellAggregate::Min: return "min";
        case CellAggregate::First: return "first";
    }
    return "average";
}
std::optional<CellAggregate> cellAggregateFromName(const std::string& name) {
    std::string wanted = lower(trim(name));
    for (CellAggregate a : {CellAggregate::Average, CellAggregate::Max,
                            CellAggregate::Min, CellAggregate::First})
        if (cellAggregateName(a) == wanted) return a;
    return std::nullopt;
}

bool CellBook::setLayout(FixtureId fixture, int cells, int columns) {
    CellLayout layout{fixture, cells, columns};
    if (!layout.validate().empty()) return false;
    layouts_[fixture] = layout;
    for (auto it = values_.begin(); it != values_.end();)
        if (std::get<0>(it->first) == fixture &&
            std::get<1>(it->first) >= cells)
            it = values_.erase(it);
        else
            ++it;
    return true;
}
bool CellBook::removeLayout(FixtureId fixture) {
    if (layouts_.erase(fixture) == 0) return false;
    clearFixture(fixture);
    return true;
}
const CellLayout* CellBook::layoutOf(FixtureId fixture) const {
    auto it = layouts_.find(fixture);
    return it == layouts_.end() ? nullptr : &it->second;
}
std::vector<CellLayout> CellBook::layouts() const {
    std::vector<CellLayout> out;
    for (const auto& [fixture, layout] : layouts_) out.push_back(layout);
    return out;
}
bool CellBook::setCell(FixtureId fixture, int cell,
                       const std::string& attribute, double value) {
    const CellLayout* layout = layoutOf(fixture);
    std::string attr = prog2::normalizeAttr(attribute);
    if (layout == nullptr || cell < 0 || cell >= layout->cells ||
        attr.empty() || !finite(value))
        return false;
    values_[{fixture, cell, attr}] = prog2::clamp01(value);
    return true;
}
std::optional<double> CellBook::cellValue(FixtureId fixture, int cell,
                                          const std::string& attribute) const {
    auto it = values_.find({fixture, cell, prog2::normalizeAttr(attribute)});
    if (it == values_.end()) return std::nullopt;
    return it->second;
}
bool CellBook::clearCell(FixtureId fixture, int cell,
                         const std::string& attribute) {
    return values_.erase({fixture, cell, prog2::normalizeAttr(attribute)}) >
           0;
}
std::size_t CellBook::clearFixture(FixtureId fixture) {
    std::size_t removed = 0;
    for (auto it = values_.begin(); it != values_.end();)
        if (std::get<0>(it->first) == fixture) {
            it = values_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
std::size_t CellBook::clearAttribute(const std::string& attribute) {
    std::string attr = prog2::normalizeAttr(attribute);
    std::size_t removed = 0;
    for (auto it = values_.begin(); it != values_.end();)
        if (std::get<2>(it->first) == attr) {
            it = values_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
std::vector<std::optional<double>> CellBook::cellValues(
    FixtureId fixture, const std::string& attribute) const {
    std::vector<std::optional<double>> out;
    const CellLayout* layout = layoutOf(fixture);
    if (layout == nullptr) return out;
    for (int cell = 0; cell < layout->cells; ++cell)
        out.push_back(cellValue(fixture, cell, attribute));
    return out;
}
std::set<std::string> CellBook::attributesOf(FixtureId fixture) const {
    std::set<std::string> out;
    for (const auto& [key, value] : values_)
        if (std::get<0>(key) == fixture) out.insert(std::get<2>(key));
    return out;
}
std::vector<int> CellBook::cellsMatching(FixtureId fixture,
                                         CellPattern pattern) const {
    std::vector<int> out;
    const CellLayout* layout = layoutOf(fixture);
    if (layout == nullptr) return out;
    int columns = layout->columns > 0 ? layout->columns : layout->cells;
    int half = (layout->cells + 1) / 2;
    for (int cell = 0; cell < layout->cells; ++cell) {
        bool take = false;
        switch (pattern) {
            case CellPattern::All: take = true; break;
            case CellPattern::Odd: take = cell % 2 == 0; break;
            case CellPattern::Even: take = cell % 2 == 1; break;
            case CellPattern::Checker:
                take = (cell / columns + cell % columns) % 2 == 0;
                break;
            case CellPattern::FirstHalf: take = cell < half; break;
            case CellPattern::SecondHalf: take = cell >= half; break;
        }
        if (take) out.push_back(cell);
    }
    return out;
}
std::size_t CellBook::applyPattern(FixtureId fixture,
                                   const std::string& attribute, double value,
                                   CellPattern pattern) {
    std::size_t written = 0;
    for (int cell : cellsMatching(fixture, pattern))
        if (setCell(fixture, cell, attribute, value)) ++written;
    return written;
}
std::size_t CellBook::applyGradient(FixtureId fixture,
                                    const std::string& attribute, double from,
                                    double to) {
    const CellLayout* layout = layoutOf(fixture);
    if (layout == nullptr || !finite(from) || !finite(to)) return 0;
    std::size_t written = 0;
    for (int cell = 0; cell < layout->cells; ++cell) {
        double t = layout->cells == 1
                       ? 0.0
                       : static_cast<double>(cell) / (layout->cells - 1);
        if (setCell(fixture, cell, attribute, from + (to - from) * t))
            ++written;
    }
    return written;
}
std::optional<double> CellBook::aggregate(FixtureId fixture,
                                          const std::string& attribute,
                                          CellAggregate mode) const {
    std::vector<std::optional<double>> perCell =
        cellValues(fixture, attribute);
    std::optional<double> result;
    double sum = 0.0;
    std::size_t count = 0;
    for (const std::optional<double>& value : perCell) {
        if (!value) continue;
        sum += *value;
        ++count;
        switch (mode) {
            case CellAggregate::Average: break;
            case CellAggregate::Max:
                result = result ? std::max(*result, *value) : value;
                break;
            case CellAggregate::Min:
                result = result ? std::min(*result, *value) : value;
                break;
            case CellAggregate::First:
                if (!result) result = value;
                break;
        }
    }
    if (count == 0) return std::nullopt;
    if (mode == CellAggregate::Average) return sum / count;
    return result;
}
ValueMap CellBook::planCollapse(const std::string& attribute,
                                CellAggregate mode) const {
    ValueMap plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return plan;
    for (const auto& [fixture, layout] : layouts_)
        if (std::optional<double> value = aggregate(fixture, attr, mode))
            plan[fixture][attr] = *value;
    return plan;
}
std::size_t CellBook::expandFrom(const ValueMap& values,
                                 const std::string& attribute) {
    std::string attr = prog2::normalizeAttr(attribute);
    std::size_t written = 0;
    for (const auto& [fixture, attrs] : values) {
        auto it = attrs.find(attr);
        if (it == attrs.end()) continue;
        written += applyPattern(fixture, attr, it->second, CellPattern::All);
    }
    return written;
}
std::vector<std::string> CellBook::validate() const {
    std::vector<std::string> problems;
    for (const CellLayout& layout : layouts())
        for (const std::string& p : layout.validate()) problems.push_back(p);
    for (const auto& [key, value] : values_) {
        const CellLayout* layout = layoutOf(std::get<0>(key));
        if (layout == nullptr)
            problems.push_back("cell value without a layout");
        else if (std::get<1>(key) < 0 || std::get<1>(key) >= layout->cells)
            problems.push_back("cell value outside its layout");
        if (std::get<2>(key).empty())
            problems.push_back("cell value with empty attribute");
        if (!finite(value) || value < 0.0 || value > 1.0)
            problems.push_back("cell value outside 0..1");
    }
    return problems;
}
void CellBook::setAll(std::map<FixtureId, CellLayout> layouts,
                      std::map<CellKey, double> values) {
    clear();
    for (const auto& [fixture, layout] : layouts)
        setLayout(layout.fixture, layout.cells, layout.columns);
    for (const auto& [key, value] : values)
        setCell(std::get<0>(key), std::get<1>(key), std::get<2>(key), value);
}

// ===================================================== value provenance
std::string provenanceSourceName(ProvenanceSource s) {
    switch (s) {
        case ProvenanceSource::Manual: return "manual";
        case ProvenanceSource::Preset: return "preset";
        case ProvenanceSource::Effect: return "effect";
        case ProvenanceSource::Clone: return "clone";
        case ProvenanceSource::Mirror: return "mirror";
        case ProvenanceSource::Relative: return "relative";
        case ProvenanceSource::Pair: return "pair";
        case ProvenanceSource::Cell: return "cell";
        case ProvenanceSource::Tracked: return "tracked";
        case ProvenanceSource::Imported: return "imported";
        case ProvenanceSource::Unknown: return "unknown";
    }
    return "unknown";
}
std::optional<ProvenanceSource> provenanceSourceFromName(
    const std::string& name) {
    std::string wanted = lower(trim(name));
    for (ProvenanceSource s :
         {ProvenanceSource::Manual, ProvenanceSource::Preset,
          ProvenanceSource::Effect, ProvenanceSource::Clone,
          ProvenanceSource::Mirror, ProvenanceSource::Relative,
          ProvenanceSource::Pair, ProvenanceSource::Cell,
          ProvenanceSource::Tracked, ProvenanceSource::Imported,
          ProvenanceSource::Unknown})
        if (provenanceSourceName(s) == wanted) return s;
    return std::nullopt;
}
std::vector<std::string> ProvenanceRecord::validate() const {
    std::vector<std::string> problems;
    if (!prog2::validFixture(fixture))
        problems.push_back("provenance with invalid fixture");
    if (prog2::normalizeAttr(attribute).empty())
        problems.push_back("provenance with empty attribute");
    if (!finite(value)) problems.push_back("provenance with non-finite value");
    return problems;
}
bool ProvenanceBook::record(FixtureId fixture, const std::string& attribute,
                            ProvenanceSource source, const std::string& label,
                            double value) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (!prog2::validFixture(fixture) || attr.empty() || !finite(value))
        return false;
    ProvenanceRecord entry{fixture, attr, source, label, ++clock_,
                           prog2::clamp01(value)};
    latest_[{fixture, attr}] = entry;
    history_.push_back(entry);
    while (history_.size() > historyLimit && !history_.empty())
        history_.erase(history_.begin());
    return true;
}
std::size_t ProvenanceBook::recordMap(const ValueMap& values,
                                      ProvenanceSource source,
                                      const std::string& label) {
    std::size_t recorded = 0;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs)
            if (record(fixture, attr, source, label, value)) ++recorded;
    return recorded;
}
std::optional<ProvenanceRecord> ProvenanceBook::latestFor(
    FixtureId fixture, const std::string& attribute) const {
    auto it = latest_.find({fixture, prog2::normalizeAttr(attribute)});
    if (it == latest_.end()) return std::nullopt;
    return it->second;
}
std::optional<ProvenanceSource> ProvenanceBook::sourceOf(
    FixtureId fixture, const std::string& attribute) const {
    std::optional<ProvenanceRecord> latest = latestFor(fixture, attribute);
    if (!latest) return std::nullopt;
    return latest->source;
}
std::vector<ProvenanceRecord> ProvenanceBook::historyFor(
    FixtureId fixture, const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<ProvenanceRecord> out;
    for (const ProvenanceRecord& entry : history_)
        if (entry.fixture == fixture && entry.attribute == attr)
            out.push_back(entry);
    return out;
}
std::vector<ProvenanceRecord> ProvenanceBook::latestBySource(
    ProvenanceSource source) const {
    std::vector<ProvenanceRecord> out;
    for (const auto& [key, entry] : latest_)
        if (entry.source == source) out.push_back(entry);
    return out;
}
std::map<std::string, std::size_t> ProvenanceBook::countsBySource() const {
    std::map<std::string, std::size_t> out;
    for (const auto& [key, entry] : latest_)
        ++out[provenanceSourceName(entry.source)];
    return out;
}
std::set<FixtureId> ProvenanceBook::fixturesFrom(
    ProvenanceSource source) const {
    std::set<FixtureId> out;
    for (const ProvenanceRecord& entry : latestBySource(source))
        out.insert(entry.fixture);
    return out;
}
std::vector<ProvenanceRecord> ProvenanceBook::staleBefore(
    long long tick) const {
    std::vector<ProvenanceRecord> out;
    for (const auto& [key, entry] : latest_)
        if (entry.tick <= tick) out.push_back(entry);
    std::sort(out.begin(), out.end(),
              [](const ProvenanceRecord& a, const ProvenanceRecord& b) {
                  return a.tick < b.tick;
              });
    return out;
}
std::size_t ProvenanceBook::clearFixture(FixtureId fixture) {
    std::size_t removed = 0;
    for (auto it = latest_.begin(); it != latest_.end();)
        if (it->first.first == fixture) {
            it = latest_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    history_.erase(std::remove_if(history_.begin(), history_.end(),
                                  [fixture](const ProvenanceRecord& e) {
                                      return e.fixture == fixture;
                                  }),
                   history_.end());
    return removed;
}
std::vector<std::string> ProvenanceBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [key, entry] : latest_)
        for (const std::string& p : entry.validate()) problems.push_back(p);
    long long previous = 0;
    for (const ProvenanceRecord& entry : history_) {
        if (entry.tick <= previous)
            problems.push_back("provenance history ticks not increasing");
        previous = entry.tick;
    }
    if (clock_ < previous)
        problems.push_back("provenance clock behind history");
    return problems;
}
void ProvenanceBook::setAll(
    long long clock,
    std::map<std::pair<FixtureId, std::string>, ProvenanceRecord> latest,
    std::vector<ProvenanceRecord> history) {
    clock_ = std::max<long long>(clock, 0);
    latest_.clear();
    for (auto& [key, entry] : latest) {
        entry.attribute = prog2::normalizeAttr(entry.attribute);
        if (entry.validate().empty()) {
            entry.value = prog2::clamp01(entry.value);
            latest_[{entry.fixture, entry.attribute}] = entry;
            clock_ = std::max(clock_, entry.tick);
        }
    }
    history_.clear();
    for (ProvenanceRecord& entry : history) {
        entry.attribute = prog2::normalizeAttr(entry.attribute);
        if (entry.validate().empty()) {
            entry.value = prog2::clamp01(entry.value);
            history_.push_back(entry);
            clock_ = std::max(clock_, entry.tick);
        }
    }
    std::sort(history_.begin(), history_.end(),
              [](const ProvenanceRecord& a, const ProvenanceRecord& b) {
                  return a.tick < b.tick;
              });
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog14Desk::desk() {
    return prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4
        .prog3.desk;
}
const prog2::ProgrammerDesk& Prog14Desk::desk() const {
    return prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4
        .prog3.desk;
}
void Prog14Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.journal.record(
        kind, label, "", applied, skipped, ok);
}
bool Prog14Desk::passesGuards(FixtureId fixture, const std::string& attribute,
                              double value) const {
    std::string attr = prog2::normalizeAttr(attribute);
    if (desk().park.isParked(fixture, attr)) return false;
    if (prog13.prog12.prog11.prog10.prog9.locks.isLocked(fixture, attr))
        return false;
    double shaped = prog13.prog12.shaping.shape(fixture, attr, value);
    return prog13.prog12.prog11.prog10.operators.allows(fixture, attr, shaped);
}
EditReport14 Prog14Desk::writeValues(const ValueMap& values, bool merge,
                                     ProvenanceSource source,
                                     const std::string& label) {
    // Probe guards before writing so provenance only claims keys
    // that actually land (shaping included in the probe).
    ValueMap landed;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs)
            if (finite(value) && passesGuards(fixture, attr, value))
                landed[fixture][prog2::normalizeAttr(attr)] = value;
    EditReport14 report = fromReport13(prog13.applyValues(values, merge));
    provenance.recordMap(landed, source, label);
    return report;
}
EditReport14 Prog14Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> landed;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        if (!attr.empty() && finite(value) && passesGuards(id, attr, value))
            landed.push_back(id);
    EditReport14 report =
        fromReport13(prog13.setAttribute(attribute, value, fade, delay));
    for (FixtureId id : landed)
        provenance.record(id, attr, ProvenanceSource::Manual, "", value);
    return report;
}
EditReport14 Prog14Desk::applyValues(const ValueMap& values, bool merge,
                                     ProvenanceSource source,
                                     const std::string& label) {
    return writeValues(values, merge, source, label);
}

EditReport14 Prog14Desk::setPairSelection(const std::string& coarse,
                                          int count) {
    ValueMap plan;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        for (const auto& [fixture, attrs] : pairs.planSet(id, coarse, count))
            for (const auto& [attr, value] : attrs) plan[fixture][attr] = value;
    EditReport14 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        journal("pairs", "set " + prog2::normalizeAttr(coarse), 0, 1, false);
        return report;
    }
    report = writeValues(plan, true, ProvenanceSource::Pair,
                         prog2::normalizeAttr(coarse));
    journal("pairs", "set " + prog2::normalizeAttr(coarse), report.applied,
            report.skipped());
    return report;
}
EditReport14 Prog14Desk::adjustPairSelection(const std::string& coarse,
                                             int deltaCounts) {
    const std::vector<FixtureId>& selection =
        desk().activeProgrammer().selection().ids();
    ValueMap current = desk().activeProgrammer().allValues();
    ValueMap plan = pairs.planAdjust(current, selection, coarse, deltaCounts);
    EditReport14 report;
    report.blind = desk().blind();
    std::size_t missing = 0;
    for (FixtureId id : selection)
        if (!pairs.combinedFor(current, id, coarse)) ++missing;
    if (plan.empty()) {
        report.skippedOther = missing > 0 ? missing : 1;
        journal("pairs", "adjust " + prog2::normalizeAttr(coarse), 0,
                report.skipped(), false);
        return report;
    }
    report = writeValues(plan, true, ProvenanceSource::Pair,
                         prog2::normalizeAttr(coarse));
    report.skippedOther += missing;
    journal("pairs", "adjust " + prog2::normalizeAttr(coarse),
            report.applied, report.skipped());
    return report;
}
std::vector<std::optional<int>> Prog14Desk::combinedSelection(
    const std::string& coarse) const {
    ValueMap current = desk().activeProgrammer().allValues();
    std::vector<std::optional<int>> out;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        out.push_back(pairs.combinedFor(current, id, coarse));
    return out;
}

bool Prog14Desk::captureProgrammerAsCue(int id, const std::string& name,
                                        bool block, bool replace) {
    TrackedCue cue;
    cue.id = id;
    cue.name = name;
    cue.values = desk().activeProgrammer().activeValues();
    cue.block = block;
    bool ok = tracking.add(std::move(cue), replace);
    journal("tracking", "capture " + trim(name), ok ? 1 : 0, ok ? 0 : 1, ok);
    return ok;
}
EditReport14 Prog14Desk::recallTracked(int cueId, bool merge) {
    EditReport14 report;
    report.blind = desk().blind();
    const TrackedCue* cue = tracking.find(cueId);
    ValueMap values = tracking.valuesAt(cueId);
    if (cue == nullptr || values.empty()) {
        report.skippedOther = 1;
        journal("tracking", "recall " + std::to_string(cueId), 0, 1, false);
        return report;
    }
    report = writeValues(values, merge, ProvenanceSource::Tracked, cue->name);
    journal("tracking", "recall " + cue->name, report.applied,
            report.skipped());
    return report;
}

std::size_t Prog14Desk::loadSelectionIntoStepper() {
    stepper.setOrder(desk().activeProgrammer().selection().ids());
    journal("stepper", "load selection", stepper.size(), 0,
            !stepper.empty());
    return stepper.size();
}
namespace {
void selectOne(prog2::ProgrammerDesk& desk, std::optional<FixtureId> fixture,
               bool selectCurrent) {
    if (selectCurrent && fixture)
        desk.activeProgrammer().select({*fixture},
                                       prog2::RecallMode::Replace);
}
} // namespace
std::optional<FixtureId> Prog14Desk::stepNext(bool selectCurrent) {
    std::optional<FixtureId> fixture = stepper.next();
    selectOne(desk(), fixture, selectCurrent);
    journal("stepper", "next", fixture ? 1 : 0, fixture ? 0 : 1,
            fixture.has_value());
    return fixture;
}
std::optional<FixtureId> Prog14Desk::stepPrevious(bool selectCurrent) {
    std::optional<FixtureId> fixture = stepper.previous();
    selectOne(desk(), fixture, selectCurrent);
    journal("stepper", "previous", fixture ? 1 : 0, fixture ? 0 : 1,
            fixture.has_value());
    return fixture;
}
std::optional<FixtureId> Prog14Desk::stepStart(bool selectCurrent) {
    std::optional<FixtureId> fixture = stepper.start();
    selectOne(desk(), fixture, selectCurrent);
    journal("stepper", "start", fixture ? 1 : 0, fixture ? 0 : 1,
            fixture.has_value());
    return fixture;
}
std::size_t Prog14Desk::selectBatch(std::size_t batchIndex,
                                    std::size_t batchSize) {
    std::vector<std::vector<FixtureId>> batches = stepper.batches(batchSize);
    if (batchIndex >= batches.size()) {
        journal("stepper", "select batch", 0, 1, false);
        return 0;
    }
    desk().activeProgrammer().select(batches[batchIndex],
                                     prog2::RecallMode::Replace);
    journal("stepper", "select batch", batches[batchIndex].size(), 0);
    return batches[batchIndex].size();
}
std::size_t Prog14Desk::selectUnvisited() {
    std::vector<FixtureId> rest = stepper.unvisited();
    if (!rest.empty())
        desk().activeProgrammer().select(rest, prog2::RecallMode::Replace);
    journal("stepper", "select unvisited", rest.size(), 0, !rest.empty());
    return rest.size();
}

EditReport14 Prog14Desk::collapseCells(const std::string& attribute,
                                       CellAggregate mode) {
    EditReport14 report;
    report.blind = desk().blind();
    ValueMap plan = cells.planCollapse(attribute, mode);
    if (plan.empty()) {
        report.skippedOther = 1;
        journal("cells", "collapse " + prog2::normalizeAttr(attribute), 0, 1,
                false);
        return report;
    }
    report = writeValues(plan, true, ProvenanceSource::Cell,
                         cellAggregateName(mode));
    journal("cells", "collapse " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped());
    return report;
}
std::size_t Prog14Desk::expandProgrammerToCells(
    const std::string& attribute) {
    std::size_t written = cells.expandFrom(
        desk().activeProgrammer().allValues(), attribute);
    journal("cells", "expand " + prog2::normalizeAttr(attribute), written, 0,
            written > 0);
    return written;
}

std::vector<std::string> Prog14Desk::validateAll(double loopDuration) const {
    std::vector<std::string> problems = prog13.validateAll(loopDuration);
    for (const std::string& p : pairs.validate())
        problems.push_back("pairs: " + p);
    for (const std::string& p : tracking.validate())
        problems.push_back("tracking: " + p);
    for (const std::string& p : stepper.validate())
        problems.push_back("stepper: " + p);
    for (const std::string& p : cells.validate())
        problems.push_back("cells: " + p);
    for (const std::string& p : provenance.validate())
        problems.push_back("provenance: " + p);
    return problems;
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
    static Json makeObject() {
        Json j; j.type = Type::Object; return j;
    }
    [[nodiscard]] const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    [[nodiscard]] double num(double fallback = 0.0) const {
        return type == Type::Number && finite(number) ? number : fallback;
    }
    [[nodiscard]] bool flag(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    [[nodiscard]] std::string text(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
};
struct JsonParser {
    const char* p;
    const char* end;
    bool fail = false;
    void ws() {
        while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p;
    }
    bool consume(char c) {
        ws();
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    Json value() {
        ws();
        if (p >= end) { fail = true; return {}; }
        if (*p == '{') return objectValue();
        if (*p == '[') return arrayValue();
        if (*p == '"') {
            Json j = Json::makeString(stringValue());
            return fail ? Json{} : j;
        }
        if (p + 4 <= end && std::strncmp(p, "true", 4) == 0) {
            p += 4; return Json::makeBool(true);
        }
        if (p + 5 <= end && std::strncmp(p, "false", 5) == 0) {
            p += 5; return Json::makeBool(false);
        }
        if (p + 4 <= end && std::strncmp(p, "null", 4) == 0) {
            p += 4; return {};
        }
        char* tail = nullptr;
        double number = std::strtod(p, &tail);
        if (tail == p || tail > end) { fail = true; return {}; }
        p = tail;
        return Json::makeNumber(number);
    }
    std::string stringValue() {
        std::string out;
        if (!consume('"')) { fail = true; return out; }
        while (p < end && *p != '"') {
            if (*p == '\\' && p + 1 < end) {
                ++p;
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (p + 4 >= end) { fail = true; return out; }
                        unsigned code = 0;
                        for (int i = 1; i <= 4; ++i) {
                            char c = p[i];
                            code <<= 4;
                            if (c >= '0' && c <= '9') code += c - '0';
                            else if (c >= 'a' && c <= 'f')
                                code += 10 + c - 'a';
                            else if (c >= 'A' && c <= 'F')
                                code += 10 + c - 'A';
                            else { fail = true; return out; }
                        }
                        p += 4;
                        if (code < 0x80) {
                            out += static_cast<char>(code);
                        } else if (code < 0x800) {
                            out += static_cast<char>(0xc0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        } else {
                            out += static_cast<char>(0xe0 | (code >> 12));
                            out += static_cast<char>(
                                0x80 | ((code >> 6) & 0x3f));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        }
                        break;
                    }
                    default: out += *p; break;
                }
                ++p;
            } else {
                out += *p++;
            }
        }
        if (p >= end) { fail = true; return out; }
        ++p;
        return out;
    }
    Json objectValue() {
        Json j = Json::makeObject();
        consume('{');
        if (consume('}')) return j;
        while (true) {
            ws();
            std::string key = stringValue();
            if (fail || !consume(':')) { fail = true; return {}; }
            j.object[key] = value();
            if (fail) return {};
            if (consume('}')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
    Json arrayValue() {
        Json j = Json::makeArray();
        consume('[');
        if (consume(']')) return j;
        while (true) {
            j.array.push_back(value());
            if (fail) return {};
            if (consume(']')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text.data(), text.data() + text.size()};
    Json value = parser.value();
    parser.ws();
    if (parser.fail || parser.p != parser.end) return std::nullopt;
    return value;
}
void dumpJsonInto(const Json& json, std::string& out) {
    switch (json.type) {
        case Json::Type::Null: out += "null"; break;
        case Json::Type::Bool: out += json.boolean ? "true" : "false"; break;
        case Json::Type::Number: {
            if (!finite(json.number)) { out += "0"; break; }
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.17g", json.number);
            out += buf;
            break;
        }
        case Json::Type::String: {
            out += '"';
            for (char c : json.str) {
                switch (c) {
                    case '"': out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\n': out += "\\n"; break;
                    case '\t': out += "\\t"; break;
                    case '\r': out += "\\r"; break;
                    default:
                        if (static_cast<unsigned char>(c) < 0x20) {
                            char buf[8];
                            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                            out += buf;
                        } else {
                            out += c;
                        }
                }
            }
            out += '"';
            break;
        }
        case Json::Type::Array: {
            out += '[';
            for (std::size_t i = 0; i < json.array.size(); ++i) {
                if (i) out += ',';
                dumpJsonInto(json.array[i], out);
            }
            out += ']';
            break;
        }
        case Json::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [key, value] : json.object) {
                if (!first) out += ',';
                first = false;
                dumpJsonInto(Json::makeString(key), out);
                out += ':';
                dumpJsonInto(value, out);
            }
            out += '}';
            break;
        }
    }
}
Json keyJson(FixtureId fixture, const std::string& attribute) {
    Json j = Json::makeObject();
    j.object["fixture"] = Json::makeNumber(fixture);
    j.object["attribute"] = Json::makeString(attribute);
    return j;
}
} // namespace

namespace {
Json valuesJson(const ValueMap& values) {
    Json list = Json::makeArray();
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs) {
            Json j = keyJson(fixture, attr);
            j.object["value"] = Json::makeNumber(value);
            list.array.push_back(std::move(j));
        }
    return list;
}
ValueMap valuesFromJson(const Json* list) {
    ValueMap out;
    if (list == nullptr || list->type != Json::Type::Array) return out;
    for (const Json& item : list->array) {
        FixtureId fixture = 0;
        std::string attr;
        double value = 0.0;
        if (const Json* v = item.find("fixture"))
            fixture = static_cast<FixtureId>(v->num());
        if (const Json* v = item.find("attribute")) attr = v->text();
        if (const Json* v = item.find("value")) value = v->num();
        if (prog2::validFixture(fixture) &&
            !prog2::normalizeAttr(attr).empty())
            out[fixture][prog2::normalizeAttr(attr)] = value;
    }
    return out;
}
Json recordJson(const ProvenanceRecord& entry) {
    Json j = keyJson(entry.fixture, entry.attribute);
    j.object["source"] = Json::makeString(provenanceSourceName(entry.source));
    j.object["label"] = Json::makeString(entry.label);
    j.object["tick"] = Json::makeNumber(static_cast<double>(entry.tick));
    j.object["value"] = Json::makeNumber(entry.value);
    return j;
}
ProvenanceRecord recordFromJson(const Json& item) {
    ProvenanceRecord entry;
    if (const Json* v = item.find("fixture"))
        entry.fixture = static_cast<FixtureId>(v->num());
    if (const Json* v = item.find("attribute")) entry.attribute = v->text();
    if (const Json* v = item.find("source"))
        if (auto source = provenanceSourceFromName(v->text()))
            entry.source = *source;
    if (const Json* v = item.find("label")) entry.label = v->text();
    if (const Json* v = item.find("tick"))
        entry.tick = static_cast<long long>(v->num());
    if (const Json* v = item.find("value")) entry.value = v->num();
    return entry;
}
} // namespace

std::string Prog14Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(14);
    root.object["prog13"] = Json::makeString(prog13.toJson());

    Json pairsJson = Json::makeArray();
    for (const AttributePair& pair : pairs.list()) {
        Json j = Json::makeObject();
        j.object["coarse"] = Json::makeString(pair.coarse);
        j.object["fine"] = Json::makeString(pair.fine);
        j.object["inverted"] = Json::makeBool(pair.inverted);
        pairsJson.array.push_back(std::move(j));
    }
    root.object["pairs"] = std::move(pairsJson);

    Json trackingJson = Json::makeArray();
    for (const TrackedCue& cue : tracking.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(cue.id);
        j.object["name"] = Json::makeString(cue.name);
        j.object["values"] = valuesJson(cue.values);
        j.object["block"] = Json::makeBool(cue.block);
        j.object["enabled"] = Json::makeBool(cue.enabled);
        j.object["locked"] = Json::makeBool(cue.locked);
        j.object["notes"] = Json::makeString(cue.notes);
        trackingJson.array.push_back(std::move(j));
    }
    root.object["tracking"] = std::move(trackingJson);

    Json stepperJson = Json::makeObject();
    Json order = Json::makeArray();
    for (FixtureId id : stepper.order())
        order.array.push_back(Json::makeNumber(id));
    stepperJson.object["order"] = std::move(order);
    stepperJson.object["cursor"] = Json::makeNumber(
        stepper.cursorIndex()
            ? static_cast<double>(*stepper.cursorIndex())
            : -1.0);
    stepperJson.object["wrap"] = Json::makeBool(stepper.wrap);
    stepperJson.object["stepSize"] = Json::makeNumber(stepper.stepSize);
    Json visited = Json::makeArray();
    for (FixtureId id : stepper.visited())
        visited.array.push_back(Json::makeNumber(id));
    stepperJson.object["visited"] = std::move(visited);
    root.object["stepper"] = std::move(stepperJson);

    Json cellsJson = Json::makeObject();
    Json layouts = Json::makeArray();
    for (const CellLayout& layout : cells.layouts()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(layout.fixture);
        j.object["cells"] = Json::makeNumber(layout.cells);
        j.object["columns"] = Json::makeNumber(layout.columns);
        layouts.array.push_back(std::move(j));
    }
    cellsJson.object["layouts"] = std::move(layouts);
    Json cellValues = Json::makeArray();
    for (const auto& [key, value] : cells.values()) {
        Json j = keyJson(std::get<0>(key), std::get<2>(key));
        j.object["cell"] = Json::makeNumber(std::get<1>(key));
        j.object["value"] = Json::makeNumber(value);
        cellValues.array.push_back(std::move(j));
    }
    cellsJson.object["values"] = std::move(cellValues);
    root.object["cells"] = std::move(cellsJson);

    Json provenanceJson = Json::makeObject();
    provenanceJson.object["clock"] =
        Json::makeNumber(static_cast<double>(provenance.clock()));
    provenanceJson.object["historyLimit"] =
        Json::makeNumber(static_cast<double>(provenance.historyLimit));
    Json latest = Json::makeArray();
    for (const auto& [key, entry] : provenance.latest())
        latest.array.push_back(recordJson(entry));
    provenanceJson.object["latest"] = std::move(latest);
    Json history = Json::makeArray();
    for (const ProvenanceRecord& entry : provenance.history())
        history.array.push_back(recordJson(entry));
    provenanceJson.object["history"] = std::move(history);
    root.object["provenance"] = std::move(provenanceJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog14Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog14: malformed JSON");
    const Json* prog13Json = root->find("prog13");
    if (prog13Json == nullptr || prog13Json->type != Json::Type::String)
        return fail("prog14: missing prog13 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog13 document) mutates nothing.
    Prog14Desk scratch;
    std::string nestedError;
    if (!scratch.prog13.fromJson(prog13Json->str, &nestedError))
        return fail("prog14: nested prog13 invalid: " + nestedError);

    if (const Json* list = root->find("pairs");
        list && list->type == Json::Type::Array) {
        std::map<std::string, AttributePair> all;
        for (const Json& item : list->array) {
            AttributePair pair;
            if (const Json* v = item.find("coarse")) pair.coarse = v->text();
            if (const Json* v = item.find("fine")) pair.fine = v->text();
            if (const Json* v = item.find("inverted"))
                pair.inverted = v->flag();
            all[pair.coarse] = pair;
        }
        scratch.pairs.setAll(std::move(all));
    }
    if (const Json* list = root->find("tracking");
        list && list->type == Json::Type::Array) {
        std::vector<TrackedCue> cues;
        for (const Json& item : list->array) {
            TrackedCue cue;
            if (const Json* v = item.find("id"))
                cue.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) cue.name = v->text();
            cue.values = valuesFromJson(item.find("values"));
            if (const Json* v = item.find("block")) cue.block = v->flag();
            if (const Json* v = item.find("enabled"))
                cue.enabled = v->flag(true);
            if (const Json* v = item.find("locked")) cue.locked = v->flag();
            if (const Json* v = item.find("notes")) cue.notes = v->text();
            cues.push_back(std::move(cue));
        }
        scratch.tracking.setAll(std::move(cues));
    }
    if (const Json* stepperJson = root->find("stepper");
        stepperJson && stepperJson->type == Json::Type::Object) {
        std::vector<FixtureId> order;
        if (const Json* list = stepperJson->find("order");
            list && list->type == Json::Type::Array)
            for (const Json& id : list->array)
                order.push_back(static_cast<FixtureId>(id.num()));
        std::optional<std::size_t> cursor;
        if (const Json* v = stepperJson->find("cursor"); v && v->num(-1) >= 0)
            cursor = static_cast<std::size_t>(v->num());
        bool wrap = true;
        if (const Json* v = stepperJson->find("wrap")) wrap = v->flag(true);
        int step = 1;
        if (const Json* v = stepperJson->find("stepSize"))
            step = static_cast<int>(v->num(1));
        std::set<FixtureId> visited;
        if (const Json* list = stepperJson->find("visited");
            list && list->type == Json::Type::Array)
            for (const Json& id : list->array)
                visited.insert(static_cast<FixtureId>(id.num()));
        scratch.stepper.setAll(std::move(order), cursor, wrap, step,
                               std::move(visited));
    }
    if (const Json* cellsJson = root->find("cells");
        cellsJson && cellsJson->type == Json::Type::Object) {
        std::map<FixtureId, CellLayout> layouts;
        if (const Json* list = cellsJson->find("layouts");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                CellLayout layout;
                if (const Json* v = item.find("fixture"))
                    layout.fixture = static_cast<FixtureId>(v->num());
                if (const Json* v = item.find("cells"))
                    layout.cells = static_cast<int>(v->num());
                if (const Json* v = item.find("columns"))
                    layout.columns = static_cast<int>(v->num());
                layouts[layout.fixture] = layout;
            }
        std::map<CellBook::CellKey, double> values;
        if (const Json* list = cellsJson->find("values");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                FixtureId fixture = 0;
                int cell = 0;
                std::string attr;
                double value = 0.0;
                if (const Json* v = item.find("fixture"))
                    fixture = static_cast<FixtureId>(v->num());
                if (const Json* v = item.find("cell"))
                    cell = static_cast<int>(v->num());
                if (const Json* v = item.find("attribute"))
                    attr = v->text();
                if (const Json* v = item.find("value")) value = v->num();
                values[{fixture, cell, attr}] = value;
            }
        scratch.cells.setAll(std::move(layouts), std::move(values));
    }
    if (const Json* provenanceJson = root->find("provenance");
        provenanceJson && provenanceJson->type == Json::Type::Object) {
        long long clock = 0;
        if (const Json* v = provenanceJson->find("clock"))
            clock = static_cast<long long>(v->num());
        if (const Json* v = provenanceJson->find("historyLimit"))
            scratch.provenance.historyLimit =
                static_cast<std::size_t>(std::max(0.0, v->num(1000)));
        std::map<std::pair<FixtureId, std::string>, ProvenanceRecord> latest;
        if (const Json* list = provenanceJson->find("latest");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                ProvenanceRecord entry = recordFromJson(item);
                latest[{entry.fixture, entry.attribute}] = entry;
            }
        std::vector<ProvenanceRecord> history;
        if (const Json* list = provenanceJson->find("history");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array)
                history.push_back(recordFromJson(item));
        scratch.provenance.setAll(clock, std::move(latest),
                                  std::move(history));
    }

    *this = std::move(scratch);
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog14
