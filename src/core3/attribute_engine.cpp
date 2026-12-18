#include "lumen/core3/attribute_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace lumen::core3 {
namespace {
double clamp01(double v) { return std::isnan(v) ? 0.0 : std::clamp(v, 0.0, 1.0); }
std::uint64_t cellKey(int fixtureIdx, int attrId) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(fixtureIdx)) << 32) |
           static_cast<std::uint32_t>(attrId);
}
} // namespace

AttributeEngine::AttributeEngine(core2::AttributeRegistry registry)
    : registry_(std::move(registry)) {
    attributeDefs_ = registry_.all();
    for (std::size_t i = 0; i < attributeDefs_.size(); ++i) {
        attributeIds_[core2::attributeKey(attributeDefs_[i].name)] =
            static_cast<int>(i);
        for (const auto& alias : attributeDefs_[i].aliases)
            attributeIds_.emplace(core2::attributeKey(alias), static_cast<int>(i));
    }
}

// ----------------------------------------------------------------- fixtures
int AttributeEngine::fixtureIndex(int fixtureId) const {
    for (std::size_t i = 0; i < fixtures_.size(); ++i)
        if (fixtures_[i].binding.fixtureId == fixtureId) return static_cast<int>(i);
    return -1;
}
const FixtureBinding* AttributeEngine::fixture(int fixtureId) const {
    const int idx = fixtureIndex(fixtureId);
    return idx < 0 ? nullptr : &fixtures_[static_cast<std::size_t>(idx)].binding;
}
std::vector<int> AttributeEngine::fixtureIds() const {
    std::vector<int> out;
    for (const auto& f : fixtures_) out.push_back(f.binding.fixtureId);
    std::sort(out.begin(), out.end());
    return out;
}
Result AttributeEngine::addFixture(FixtureBinding binding, bool allowOverlap) {
    if (binding.fixtureId <= 0) return Result::fail("fixture id must be > 0");
    if (fixtureIndex(binding.fixtureId) >= 0)
        return Result::fail("duplicate fixture id " + std::to_string(binding.fixtureId));
    if (binding.universe < 1 || binding.address < 1 || binding.lastAddress() > 512)
        return Result::fail("fixture " + std::to_string(binding.fixtureId) +
                            " patch outside universe");
    if (binding.channels.empty())
        return Result::fail("fixture " + std::to_string(binding.fixtureId) +
                            " has no channels");
    for (auto& ch : binding.channels) {
        const int id = attributeId(ch.attribute);
        if (id < 0) return Result::fail("unknown attribute '" + ch.attribute + "'");
        ch.attribute = attributeDefs_[static_cast<std::size_t>(id)].name;
        if (!core2::scaling::isValidBits(ch.bits))
            return Result::fail("attribute '" + ch.attribute + "' has invalid bits");
    }
    if (!allowOverlap) {
        for (const auto& f : fixtures_) {
            if (f.binding.universe != binding.universe) continue;
            if (binding.address <= f.binding.lastAddress() &&
                f.binding.address <= binding.lastAddress())
                return Result::fail("fixture " + std::to_string(binding.fixtureId) +
                                    " overlaps fixture " +
                                    std::to_string(f.binding.fixtureId));
        }
    }
    FixtureState state;
    state.hasDimmer = binding.hasAttribute("Dimmer");
    state.binding = std::move(binding);
    fixtures_.push_back(std::move(state));
    return Result::success();
}
bool AttributeEngine::removeFixture(int fixtureId) {
    const int idx = fixtureIndex(fixtureId);
    if (idx < 0) return false;
    // Rekey cells: drop the removed fixture's, shift later indices down.
    std::unordered_map<std::uint64_t, Cell> next;
    next.reserve(cells_.size());
    for (auto& [k, cell] : cells_) {
        if (cell.fixtureIndex == idx) continue;
        if (cell.fixtureIndex > idx) --cell.fixtureIndex;
        next.emplace(cellKey(cell.fixtureIndex, cell.attributeId), std::move(cell));
    }
    cells_ = std::move(next);
    fixtures_.erase(fixtures_.begin() + idx);
    if (highlight_ && *highlight_ == fixtureId) highlight_.reset();
    return true;
}

// ------------------------------------------------------------------ sources
int AttributeEngine::addSource(const std::string& name, int priority) {
    if (name.empty() || sourceId(name) >= 0) return -1;
    const int id = nextSourceId_++;
    sources_.push_back(SourceState{id, name, priority, true});
    return id;
}
int AttributeEngine::sourceId(const std::string& name) const {
    for (const auto& s : sources_)
        if (s.name == name) return s.id;
    return -1;
}
const AttributeEngine::SourceState* AttributeEngine::source(int sourceId) const {
    for (const auto& s : sources_)
        if (s.id == sourceId) return &s;
    return nullptr;
}
std::vector<SourceInfo> AttributeEngine::sources() const {
    std::vector<SourceInfo> out;
    for (const auto& s : sources_) {
        SourceInfo info;
        info.id = s.id;
        info.name = s.name;
        info.priority = s.priority;
        info.enabled = s.enabled;
        for (const auto& [k, cell] : cells_)
            for (const auto& c : cell.contributions)
                if (c.sourceId == s.id) ++info.contributions;
        out.push_back(std::move(info));
    }
    return out;
}
bool AttributeEngine::removeSource(int sourceId) {
    const auto it = std::find_if(sources_.begin(), sources_.end(),
                                 [&](const SourceState& s) { return s.id == sourceId; });
    if (it == sources_.end()) return false;
    sources_.erase(it);
    for (auto& [k, cell] : cells_) {
        auto& contribs = cell.contributions;
        contribs.erase(std::remove_if(contribs.begin(), contribs.end(),
                                      [&](const Contribution& c) {
                                          return c.sourceId == sourceId;
                                      }),
                       contribs.end());
        refreshCell(cell);
    }
    return true;
}
bool AttributeEngine::setSourcePriority(int sourceId, int priority) {
    for (auto& s : sources_) {
        if (s.id != sourceId) continue;
        s.priority = priority;
        for (auto& [k, cell] : cells_) refreshCell(cell);
        return true;
    }
    return false;
}
bool AttributeEngine::setSourceEnabled(int sourceId, bool enabled) {
    for (auto& s : sources_) {
        if (s.id != sourceId) continue;
        s.enabled = enabled;
        for (auto& [k, cell] : cells_) refreshCell(cell);
        return true;
    }
    return false;
}

// -------------------------------------------------------------------- cells
int AttributeEngine::attributeId(const std::string& attribute) const {
    const auto it = attributeIds_.find(core2::attributeKey(attribute));
    return it == attributeIds_.end() ? -1 : it->second;
}
AttributeEngine::Cell* AttributeEngine::cellFor(int fixtureIdx, int attrId, bool create) {
    const std::uint64_t k = cellKey(fixtureIdx, attrId);
    auto it = cells_.find(k);
    if (it != cells_.end()) return &it->second;
    if (!create) return nullptr;
    Cell cell;
    cell.fixtureIndex = fixtureIdx;
    cell.attributeId = attrId;
    const auto& binding = fixtures_[static_cast<std::size_t>(fixtureIdx)].binding;
    cell.defaultValue =
        binding.defaultFor(attributeDefs_[static_cast<std::size_t>(attrId)].name)
            .value_or(attributeDefs_[static_cast<std::size_t>(attrId)].defaultNormalized);
    cell.merged = cell.defaultValue;
    cell.lastReported = cell.defaultValue;
    cell.reported = true;
    return &cells_.emplace(k, std::move(cell)).first->second;
}
const AttributeEngine::Cell* AttributeEngine::cellFor(int fixtureIdx, int attrId) const {
    const auto it = cells_.find(cellKey(fixtureIdx, attrId));
    return it == cells_.end() ? nullptr : &it->second;
}

double AttributeEngine::mergeCell(const Cell& cell, int ignoreSourceId,
                                  int* winnerIndex) const {
    const auto& def = attributeDefs_[static_cast<std::size_t>(cell.attributeId)];
    int winner = -1;
    double bestValue = 0.0;
    int bestPriority = 0;
    std::uint64_t bestSeq = 0;
    for (std::size_t i = 0; i < cell.contributions.size(); ++i) {
        const Contribution& c = cell.contributions[i];
        if (c.sourceId == ignoreSourceId) continue;
        const SourceState* src = source(c.sourceId);
        if (!src || !src->enabled) continue;
        bool better = false;
        if (winner < 0) {
            better = true;
        } else if (def.merge == core2::MergeMode::Htp) {
            better = c.value > bestValue ||
                     (c.value == bestValue &&
                      (src->priority > bestPriority ||
                       (src->priority == bestPriority && c.seq > bestSeq)));
        } else {
            better = src->priority > bestPriority ||
                     (src->priority == bestPriority && c.seq > bestSeq);
        }
        if (better) {
            winner = static_cast<int>(i);
            bestValue = c.value;
            bestPriority = src->priority;
            bestSeq = c.seq;
        }
    }
    if (winnerIndex) *winnerIndex = winner;
    return winner < 0 ? cell.defaultValue : bestValue;
}
void AttributeEngine::refreshCell(Cell& cell) { cell.merged = mergeCell(cell); }

// ------------------------------------------------------------------ setting
Result AttributeEngine::setInternal(int sourceId, int fixtureIdx, int attrId, double value,
                                    const FadeSpec& fade) {
    const auto& def = attributeDefs_[static_cast<std::size_t>(attrId)];
    const double target =
        (def.wrap && std::isfinite(value)) ? core2::scaling::wrapNormalized(value)
                                           : clamp01(value);
    Cell* cell = cellFor(fixtureIdx, attrId, true);
    Contribution* existing = nullptr;
    for (auto& c : cell->contributions)
        if (c.sourceId == sourceId) existing = &c;
    const double start = existing ? existing->value : cell->merged;
    if (!existing) {
        cell->contributions.push_back(Contribution{});
        existing = &cell->contributions.back();
        existing->sourceId = sourceId;
    }
    existing->releasing = false;
    existing->seq = ++seq_;
    existing->curve = fade.curve;
    existing->delayRemaining = std::max(0.0, fade.delaySeconds);
    existing->fadeDuration = std::max(0.0, fade.seconds);
    existing->fadeElapsed = 0.0;
    existing->startValue = start;
    existing->target = target;
    existing->value = (existing->fadeDuration <= 0.0 && existing->delayRemaining <= 0.0)
                          ? target
                          : start;
    if (existing->fadeDuration <= 0.0 && existing->delayRemaining > 0.0) {
        // Delayed snap: hold start, then jump when the delay expires.
        existing->fadeDuration = 0.0;
    }
    refreshCell(*cell);
    ++counters_.sets;
    return Result::success();
}

Result AttributeEngine::set(int sourceId, int fixtureId, const std::string& attribute,
                            double value, const FadeSpec& fade) {
    if (!source(sourceId)) return Result::fail("unknown source");
    const int fi = fixtureIndex(fixtureId);
    if (fi < 0) return Result::fail("unknown fixture " + std::to_string(fixtureId));
    const int attrId = attributeId(attribute);
    if (attrId < 0) return Result::fail("unknown attribute '" + attribute + "'");
    if (!fixtures_[static_cast<std::size_t>(fi)].binding.hasAttribute(
            attributeDefs_[static_cast<std::size_t>(attrId)].name))
        return Result::fail("fixture " + std::to_string(fixtureId) + " has no attribute " +
                            attributeDefs_[static_cast<std::size_t>(attrId)].name);
    return setInternal(sourceId, fi, attrId, value, fade);
}
Result AttributeEngine::setMany(int sourceId, std::span<const int> fixtureIds,
                                const std::string& attribute, double value,
                                const FadeSpec& fade) {
    // Validate everything first: atomic.
    std::vector<int> indices;
    indices.reserve(fixtureIds.size());
    for (const int id : fixtureIds) {
        const int fi = fixtureIndex(id);
        if (fi < 0) return Result::fail("unknown fixture " + std::to_string(id));
        indices.push_back(fi);
    }
    if (!source(sourceId)) return Result::fail("unknown source");
    const int attrId = attributeId(attribute);
    if (attrId < 0) return Result::fail("unknown attribute '" + attribute + "'");
    const std::string& canonical = attributeDefs_[static_cast<std::size_t>(attrId)].name;
    for (std::size_t i = 0; i < indices.size(); ++i)
        if (!fixtures_[static_cast<std::size_t>(indices[i])].binding.hasAttribute(canonical))
            return Result::fail("fixture " + std::to_string(fixtureIds[i]) +
                                " has no attribute " + canonical);
    for (const int fi : indices) setInternal(sourceId, fi, attrId, value, fade);
    return Result::success();
}
Result AttributeEngine::recall(int sourceId, const FixtureValueSet& values,
                               const FadeSpec& fade) {
    if (!source(sourceId)) return Result::fail("unknown source");
    struct Pending { int fixtureIdx; int attrId; double value; };
    std::vector<Pending> pending;
    for (const auto& e : values.entries()) {
        const int fi = fixtureIndex(e.fixtureId);
        if (fi < 0) return Result::fail("unknown fixture " + std::to_string(e.fixtureId));
        const int attrId = attributeId(e.attribute);
        if (attrId < 0) return Result::fail("unknown attribute '" + e.attribute + "'");
        if (!fixtures_[static_cast<std::size_t>(fi)].binding.hasAttribute(
                attributeDefs_[static_cast<std::size_t>(attrId)].name))
            return Result::fail("fixture " + std::to_string(e.fixtureId) +
                                " has no attribute " + e.attribute);
        pending.push_back(Pending{fi, attrId, e.value});
    }
    for (const auto& p : pending) setInternal(sourceId, p.fixtureIdx, p.attrId, p.value, fade);
    return Result::success();
}
std::optional<double> AttributeEngine::adjust(int sourceId, int fixtureId,
                                              const std::string& attribute,
                                              double deltaNormalized) {
    if (!source(sourceId)) return std::nullopt;
    const int fi = fixtureIndex(fixtureId);
    const int attrId = attributeId(attribute);
    if (fi < 0 || attrId < 0) return std::nullopt;
    const auto& def = attributeDefs_[static_cast<std::size_t>(attrId)];
    if (!fixtures_[static_cast<std::size_t>(fi)].binding.hasAttribute(def.name))
        return std::nullopt;
    Cell* cell = cellFor(fi, attrId, true);
    double base = cell->merged;
    for (const auto& c : cell->contributions)
        if (c.sourceId == sourceId) base = c.value;
    const double next = core2::scaling::applyDelta(
        base, std::isnan(deltaNormalized) ? 0.0 : deltaNormalized, def.wrap);
    setInternal(sourceId, fi, attrId, next, FadeSpec{});
    return next;
}
std::optional<double> AttributeEngine::encoder(int sourceId, int fixtureId,
                                               const std::string& attribute, int steps,
                                               bool fine, double multiplier) {
    return adjust(sourceId, fixtureId, attribute,
                  core2::scaling::encoderDelta(steps, fine, multiplier));
}

// ---------------------------------------------------------------- releasing
Result AttributeEngine::release(int sourceId, int fixtureId, const std::string& attribute,
                                const FadeSpec& fade) {
    if (!source(sourceId)) return Result::fail("unknown source");
    const int fi = fixtureIndex(fixtureId);
    if (fi < 0) return Result::fail("unknown fixture " + std::to_string(fixtureId));
    const int attrId = attributeId(attribute);
    if (attrId < 0) return Result::fail("unknown attribute '" + attribute + "'");
    Cell* cell = cellFor(fi, attrId, false);
    if (!cell) return Result::success(); // releasing the untouched is a no-op
    auto it = std::find_if(cell->contributions.begin(), cell->contributions.end(),
                           [&](const Contribution& c) { return c.sourceId == sourceId; });
    if (it == cell->contributions.end()) return Result::success();
    ++counters_.releases;
    if (fade.seconds <= 0.0 && fade.delaySeconds <= 0.0) {
        cell->contributions.erase(it);
    } else {
        it->releasing = true;
        it->startValue = it->value;
        it->target = mergeCell(*cell, sourceId); // where the look lands without us
        it->delayRemaining = std::max(0.0, fade.delaySeconds);
        it->fadeDuration = std::max(0.0, fade.seconds);
        it->fadeElapsed = 0.0;
        it->curve = fade.curve;
    }
    refreshCell(*cell);
    return Result::success();
}
int AttributeEngine::releaseSource(int sourceId, const FadeSpec& fade) {
    int released = 0;
    // Snapshot targets first: release() mutates cells, not the map shape,
    // but iterating a snapshot keeps this obviously safe.
    std::vector<std::pair<int, std::string>> targets;
    for (const auto& [k, cell] : cells_)
        for (const auto& c : cell.contributions)
            if (c.sourceId == sourceId)
                targets.emplace_back(
                    fixtures_[static_cast<std::size_t>(cell.fixtureIndex)].binding.fixtureId,
                    attributeDefs_[static_cast<std::size_t>(cell.attributeId)].name);
    for (const auto& [fixtureId, attribute] : targets)
        if (release(sourceId, fixtureId, attribute, fade)) ++released;
    return released;
}
int AttributeEngine::releaseFixture(int sourceId, int fixtureId, const FadeSpec& fade) {
    const FixtureBinding* binding = fixture(fixtureId);
    if (!binding) return 0;
    int released = 0;
    for (const auto& attribute : binding->distinctAttributes()) {
        const int fi = fixtureIndex(fixtureId);
        const int attrId = attributeId(attribute);
        const Cell* cell = (fi >= 0 && attrId >= 0) ? cellFor(fi, attrId) : nullptr;
        bool had = false;
        if (cell)
            for (const auto& c : cell->contributions)
                if (c.sourceId == sourceId) had = true;
        if (had && release(sourceId, fixtureId, attribute, fade)) ++released;
    }
    return released;
}
int AttributeEngine::releaseAttribute(int sourceId, const std::string& attribute,
                                      const FadeSpec& fade) {
    int released = 0;
    for (const int id : fixtureIds()) {
        const FixtureBinding* binding = fixture(id);
        if (binding && binding->hasAttribute(attribute)) {
            const int fi = fixtureIndex(id);
            const int attrId = attributeId(attribute);
            const Cell* cell = cellFor(fi, attrId);
            bool had = false;
            if (cell)
                for (const auto& c : cell->contributions)
                    if (c.sourceId == sourceId) had = true;
            if (had && release(sourceId, id, attribute, fade)) ++released;
        }
    }
    return released;
}
void AttributeEngine::clearAll(const FadeSpec& fade) {
    std::vector<int> ids;
    for (const auto& s : sources_) ids.push_back(s.id);
    for (const int id : ids) releaseSource(id, fade);
}

// ------------------------------------------------------------- home / copy
Result AttributeEngine::home(int sourceId, std::span<const int> fixtureIds,
                             const FadeSpec& fade) {
    FixtureValueSet values;
    for (const int id : fixtureIds) {
        const FixtureBinding* binding = fixture(id);
        if (!binding) return Result::fail("unknown fixture " + std::to_string(id));
        for (const auto& e : homeValues(*binding).entries())
            values.set(e.fixtureId, e.attribute, e.value);
    }
    return recall(sourceId, values, fade);
}
Result AttributeEngine::locate(int sourceId, std::span<const int> fixtureIds,
                               const FadeSpec& fade) {
    FixtureValueSet values;
    for (const int id : fixtureIds) {
        const FixtureBinding* binding = fixture(id);
        if (!binding) return Result::fail("unknown fixture " + std::to_string(id));
        for (const auto& e : locateValues(*binding, registry_).entries())
            values.set(e.fixtureId, e.attribute, e.value);
    }
    return recall(sourceId, values, fade);
}
Result AttributeEngine::copyValues(int sourceId, int fromFixture, int toFixture,
                                   const FadeSpec& fade) {
    const FixtureBinding* from = fixture(fromFixture);
    const FixtureBinding* to = fixture(toFixture);
    if (!from || !to) return Result::fail("unknown fixture");
    FixtureValueSet values;
    for (const auto& attribute : from->distinctAttributes()) {
        if (!to->hasAttribute(attribute)) continue;
        if (const auto v = value(fromFixture, attribute))
            values.set(toFixture, attribute, *v);
    }
    return recall(sourceId, values, fade);
}
Result AttributeEngine::swapValues(int sourceId, int fixtureA, int fixtureB,
                                   const FadeSpec& fade) {
    const FixtureBinding* a = fixture(fixtureA);
    const FixtureBinding* b = fixture(fixtureB);
    if (!a || !b) return Result::fail("unknown fixture");
    FixtureValueSet values;
    for (const auto& attribute : a->distinctAttributes()) {
        if (!b->hasAttribute(attribute)) continue;
        if (const auto v = value(fixtureA, attribute)) values.set(fixtureB, attribute, *v);
        if (const auto v = value(fixtureB, attribute)) values.set(fixtureA, attribute, *v);
    }
    return recall(sourceId, values, fade);
}

// --------------------------------------------------------------------- tick
std::span<const ChangedValue> AttributeEngine::tick(double dtSeconds) {
    const double dt = (std::isnan(dtSeconds) || dtSeconds < 0.0) ? 0.0 : dtSeconds;
    time_ += dt;
    ++counters_.ticks;
    for (auto& [k, cell] : cells_) {
        bool touched = false;
        auto& contribs = cell.contributions;
        for (auto it = contribs.begin(); it != contribs.end();) {
            Contribution& c = *it;
            if (c.fading() && dt > 0.0) {
                touched = true;
                double remaining = dt;
                if (c.delayRemaining > 0.0) {
                    const double used = std::min(remaining, c.delayRemaining);
                    c.delayRemaining -= used;
                    remaining -= used;
                }
                if (c.delayRemaining <= 0.0) {
                    if (c.fadeDuration <= 0.0) {
                        c.value = c.target; // delayed snap
                    } else {
                        c.fadeElapsed = std::min(c.fadeDuration, c.fadeElapsed + remaining);
                        const double t = c.fadeElapsed / c.fadeDuration;
                        const double eased = core2::scaling::applyCurve(t, c.curve);
                        c.value = c.startValue + (c.target - c.startValue) * eased;
                        if (c.fadeElapsed >= c.fadeDuration) c.value = c.target;
                    }
                }
                if (!c.fading() && c.releasing) {
                    it = contribs.erase(it);
                    continue;
                }
            }
            ++it;
        }
        if (touched) refreshCell(cell);
    }
    changed_.clear();
    for (auto& [k, cell] : cells_) {
        refreshCell(cell);
        if (!cell.reported || std::abs(cell.merged - cell.lastReported) > 1e-9) {
            ChangedValue change;
            change.fixtureId =
                fixtures_[static_cast<std::size_t>(cell.fixtureIndex)].binding.fixtureId;
            change.attribute =
                attributeDefs_[static_cast<std::size_t>(cell.attributeId)].name;
            change.value = cell.merged;
            change.previous = cell.lastReported;
            changed_.push_back(std::move(change));
            cell.lastReported = cell.merged;
            cell.reported = true;
        }
    }
    std::sort(changed_.begin(), changed_.end(),
              [](const ChangedValue& a, const ChangedValue& b) {
                  if (a.fixtureId != b.fixtureId) return a.fixtureId < b.fixtureId;
                  return a.attribute < b.attribute;
              });
    counters_.changedTotal += changed_.size();
    return {changed_.data(), changed_.size()};
}
bool AttributeEngine::anyFading() const {
    for (const auto& [k, cell] : cells_)
        for (const auto& c : cell.contributions)
            if (c.fading()) return true;
    return false;
}

// ------------------------------------------------------------------ reading
std::optional<double> AttributeEngine::value(int fixtureId,
                                             const std::string& attribute) const {
    const int fi = fixtureIndex(fixtureId);
    const int attrId = attributeId(attribute);
    if (fi < 0 || attrId < 0) return std::nullopt;
    const auto& binding = fixtures_[static_cast<std::size_t>(fi)].binding;
    const std::string& canonical = attributeDefs_[static_cast<std::size_t>(attrId)].name;
    if (!binding.hasAttribute(canonical)) return std::nullopt;
    const Cell* cell = cellFor(fi, attrId);
    if (cell) return mergeCell(*cell);
    return binding.defaultFor(canonical);
}
bool AttributeEngine::isTouched(int fixtureId, const std::string& attribute) const {
    const int fi = fixtureIndex(fixtureId);
    const int attrId = attributeId(attribute);
    if (fi < 0 || attrId < 0) return false;
    const Cell* cell = cellFor(fi, attrId);
    return cell && !cell->contributions.empty();
}
bool AttributeEngine::masterApplies(const FixtureState& fixture,
                                    const std::string& attribute) const {
    if (attribute == "Dimmer") return true;
    if (fixture.hasDimmer) return false;
    // No dimmer channel: colour-add components carry the intensity.
    return attribute.rfind("ColorAdd_", 0) == 0;
}
double AttributeEngine::applyMaster(const FixtureState& fixture,
                                    const std::string& attribute, double requested) const {
    if (fixture.parked) {
        const auto it = fixture.parkedValues.find(attribute);
        if (it != fixture.parkedValues.end()) return it->second;
        return requested;
    }
    if (!masterApplies(fixture, attribute)) return requested;
    if (blackout_) return 0.0;
    if (highlight_)
        return (*highlight_ == fixture.binding.fixtureId) ? 1.0 : 0.0;
    return requested * grandMaster_;
}
std::optional<double> AttributeEngine::outputValue(int fixtureId,
                                                   const std::string& attribute) const {
    const auto requested = value(fixtureId, attribute);
    if (!requested) return std::nullopt;
    const int fi = fixtureIndex(fixtureId);
    const int attrId = attributeId(attribute);
    const std::string& canonical = attributeDefs_[static_cast<std::size_t>(attrId)].name;
    return applyMaster(fixtures_[static_cast<std::size_t>(fi)], canonical, *requested);
}
Explanation AttributeEngine::explain(int fixtureId, const std::string& attribute) const {
    Explanation out;
    out.fixtureId = fixtureId;
    const int fi = fixtureIndex(fixtureId);
    const int attrId = attributeId(attribute);
    if (fi < 0 || attrId < 0) {
        out.text = "unknown fixture or attribute";
        return out;
    }
    const auto& state = fixtures_[static_cast<std::size_t>(fi)];
    const auto& def = attributeDefs_[static_cast<std::size_t>(attrId)];
    if (!state.binding.hasAttribute(def.name)) {
        out.text = "fixture " + std::to_string(fixtureId) + " has no attribute " + def.name;
        return out;
    }
    out.known = true;
    out.attribute = def.name;
    out.merge = def.merge;
    out.defaultValue = state.binding.defaultFor(def.name).value_or(def.defaultNormalized);
    out.requested = value(fixtureId, def.name).value_or(out.defaultValue);
    out.output = outputValue(fixtureId, def.name).value_or(out.requested);
    out.parked = state.parked;
    out.highlighted = highlight_ && *highlight_ == fixtureId;
    out.blackout = blackout_;
    out.grandMaster = grandMaster_;
    const Cell* cell = cellFor(fi, attrId);
    int winner = -1;
    if (cell) (void)mergeCell(*cell, -1, &winner);
    if (cell) {
        for (std::size_t i = 0; i < cell->contributions.size(); ++i) {
            const Contribution& c = cell->contributions[i];
            const SourceState* src = source(c.sourceId);
            ContributionInfo info;
            info.source = src ? src->name : "(removed)";
            info.priority = src ? src->priority : 0;
            info.value = c.value;
            info.target = c.target;
            info.fading = c.fading();
            info.releasing = c.releasing;
            info.winner = static_cast<int>(i) == winner;
            if (info.winner) out.winnerSource = info.source;
            out.contributions.push_back(std::move(info));
        }
    }
    char buf[256];
    if (out.winnerSource.empty()) {
        std::snprintf(buf, sizeof(buf), "Fixture %d %s = %.0f%% (default, untouched)",
                      fixtureId, def.name.c_str(), out.output * 100.0);
    } else {
        std::snprintf(buf, sizeof(buf), "Fixture %d %s = %.0f%% from '%s' (%s merge)",
                      fixtureId, def.name.c_str(), out.output * 100.0,
                      out.winnerSource.c_str(),
                      def.merge == core2::MergeMode::Htp ? "HTP" : "LTP");
    }
    out.text = buf;
    if (out.parked) out.text += " [parked]";
    else if (blackout_ && masterApplies(state, def.name)) out.text += " [blackout]";
    else if (highlight_ && masterApplies(state, def.name))
        out.text += out.highlighted ? " [highlight]" : " [highlight: others out]";
    else if (grandMaster_ < 1.0 && masterApplies(state, def.name))
        out.text += " [grand master]";
    return out;
}
FixtureValueSet AttributeEngine::capture(bool touchedOnly,
                                         std::span<const int> fixtureIds) const {
    FixtureValueSet out;
    const std::set<int> selected(fixtureIds.begin(), fixtureIds.end());
    for (const auto& state : fixtures_) {
        const int id = state.binding.fixtureId;
        if (!selected.empty() && !selected.count(id)) continue;
        for (const auto& attribute : state.binding.distinctAttributes()) {
            if (touchedOnly && !isTouched(id, attribute)) continue;
            if (const auto v = value(id, attribute)) out.set(id, attribute, *v);
        }
    }
    return out;
}

// ------------------------------------------------------------- master section
void AttributeEngine::setGrandMaster(double v01) { grandMaster_ = clamp01(v01); }
Result AttributeEngine::park(int fixtureId) {
    const int fi = fixtureIndex(fixtureId);
    if (fi < 0) return Result::fail("unknown fixture " + std::to_string(fixtureId));
    auto& state = fixtures_[static_cast<std::size_t>(fi)];
    state.parkedValues.clear();
    for (const auto& attribute : state.binding.distinctAttributes())
        state.parkedValues[attribute] =
            value(fixtureId, attribute).value_or(0.0);
    state.parked = true;
    return Result::success();
}
bool AttributeEngine::unpark(int fixtureId) {
    const int fi = fixtureIndex(fixtureId);
    if (fi < 0 || !fixtures_[static_cast<std::size_t>(fi)].parked) return false;
    fixtures_[static_cast<std::size_t>(fi)].parked = false;
    fixtures_[static_cast<std::size_t>(fi)].parkedValues.clear();
    return true;
}
bool AttributeEngine::isParked(int fixtureId) const {
    const int fi = fixtureIndex(fixtureId);
    return fi >= 0 && fixtures_[static_cast<std::size_t>(fi)].parked;
}

// ------------------------------------------------------------ frame output
FrameWriteReport AttributeEngine::writeUniverse(
    int universe, std::array<std::uint8_t, 512>& frame) const {
    FrameWriteReport report;
    for (const auto& state : fixtures_) {
        const auto& binding = state.binding;
        if (binding.universe != universe) continue;
        bool wrote = false;
        for (const auto& ch : binding.channels) {
            const double v = ch.constant
                                 ? ch.defaultNormalized
                                 : outputValue(binding.fixtureId, ch.attribute)
                                       .value_or(ch.defaultNormalized);
            const auto bytes = ch.scale.toBytes(v);
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                const int slot = binding.address - 1 + ch.offset + static_cast<int>(i);
                if (slot < 0 || slot >= 512) continue;
                frame[static_cast<std::size_t>(slot)] = bytes[i];
                ++report.channelsWritten;
                wrote = true;
            }
        }
        if (wrote) ++report.fixturesWritten;
    }
    return report;
}
FrameWriteReport AttributeEngine::writeAllFrames(
    std::map<int, std::array<std::uint8_t, 512>>& frames) const {
    FrameWriteReport total;
    std::set<int> universes;
    for (const auto& state : fixtures_) universes.insert(state.binding.universe);
    for (const int universe : universes) {
        const auto report = writeUniverse(universe, frames[universe]);
        total.fixturesWritten += report.fixturesWritten;
        total.channelsWritten += report.channelsWritten;
        total.entriesSkipped += report.entriesSkipped;
    }
    return total;
}
AttributeEngineStats AttributeEngine::stats() const {
    AttributeEngineStats out = counters_;
    out.fixtures = fixtures_.size();
    out.sources = sources_.size();
    out.timeSeconds = time_;
    out.cells = 0;
    out.contributions = 0;
    out.activeFades = 0;
    for (const auto& [k, cell] : cells_) {
        if (!cell.contributions.empty()) ++out.cells;
        out.contributions += cell.contributions.size();
        for (const auto& c : cell.contributions)
            if (c.fading()) ++out.activeFades;
    }
    return out;
}

} // namespace lumen::core3
