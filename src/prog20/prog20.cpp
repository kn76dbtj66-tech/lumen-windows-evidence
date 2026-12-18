// LUMEN prog20 implementation. See include/lumen/prog20/prog20.hpp.
#include "lumen/prog20/prog20.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>

namespace lumen::prog20 {
namespace {

bool finite(double v) { return std::isfinite(v); }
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
bool containsText(const std::string& haystack, const std::string& needle) {
    return needle.empty() ||
           lower(haystack).find(lower(needle)) != std::string::npos;
}
double clampRange(double v, double lo, double hi) {
    if (!finite(v)) return lo;
    return std::min(hi, std::max(lo, v));
}
std::vector<FixtureId> dedupFixtures(
    const std::vector<FixtureId>& fixtures) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : fixtures)
        if (prog2::validFixture(id) && seen.insert(id).second)
            out.push_back(id);
    return out;
}
std::optional<double> valueAt(const ValueMap& values, FixtureId fixture,
                              const std::string& attribute) {
    auto fi = values.find(fixture);
    if (fi == values.end()) return std::nullopt;
    auto ai = fi->second.find(attribute);
    if (ai == fi->second.end() || !finite(ai->second)) return std::nullopt;
    return prog2::clamp01(ai->second);
}
template <typename T>
std::optional<int> nextFree(const std::map<int, T>& book, int from) {
    for (int id = std::max(1, from); id < std::numeric_limits<int>::max();
         ++id)
        if (!book.count(id)) return id;
    return std::nullopt;
}
EditReport20 fromReport14(const prog14::EditReport14& r) {
    EditReport20 out;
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
EditReport20 fromReport19(const prog19::EditReport19& r) {
    EditReport20 out;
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
struct Present {
    FixtureId fixture;
    double value;
    double weight;
};
std::vector<Present> presentValues(
    const std::vector<FixtureId>& fixtures, const std::string& attribute,
    const ValueMap& current, const WeightBook& book, double defaultWeight,
    std::vector<FixtureId>* missing) {
    std::vector<Present> out;
    double fallback = clampRange(defaultWeight, 0.0, 10.0);
    for (FixtureId id : dedupFixtures(fixtures)) {
        std::optional<double> v = valueAt(current, id, attribute);
        if (!v) {
            if (missing) missing->push_back(id);
            continue;
        }
        out.push_back({id, *v, book.weightOr(id, fallback)});
    }
    return out;
}
double weightedMeanOf(const std::vector<Present>& present,
                      const std::vector<double>* values = nullptr) {
    double wsum = 0.0, vsum = 0.0;
    for (std::size_t i = 0; i < present.size(); ++i) {
        wsum += present[i].weight;
        vsum += present[i].weight *
                (values ? (*values)[i] : present[i].value);
    }
    return wsum > 0.0 ? vsum / wsum : 0.0;
}

} // namespace

// =========================================================== fixture weights
std::vector<std::string> WeightEntry::validate() const {
    std::vector<std::string> problems;
    if (!prog2::validFixture(fixture))
        problems.push_back("weight: fixture id must be > 0");
    if (!finite(weight) || weight < 0.0 || weight > 10.0)
        problems.push_back("weight: weight out of range 0..10");
    return problems;
}

bool WeightBook::set(WeightEntry entry, bool replace) {
    if (!entry.validate().empty()) return false;
    if (!replace && entries_.count(entry.fixture)) return false;
    entries_[entry.fixture] = entry;
    return true;
}
bool WeightBook::remove(FixtureId fixture) {
    return entries_.erase(fixture) > 0;
}
std::size_t WeightBook::setRange(const std::vector<FixtureId>& fixtures,
                                 double weight) {
    std::size_t done = 0;
    for (FixtureId id : dedupFixtures(fixtures))
        if (set({id, weight})) ++done;
    return done;
}
const WeightEntry* WeightBook::find(FixtureId fixture) const {
    auto it = entries_.find(fixture);
    return it == entries_.end() ? nullptr : &it->second;
}
double WeightBook::weightOr(FixtureId fixture, double fallback) const {
    const WeightEntry* entry = find(fixture);
    return entry ? entry->weight : clampRange(fallback, 0.0, 10.0);
}
std::vector<WeightEntry> WeightBook::list() const {
    std::vector<WeightEntry> out;
    for (const auto& [id, entry] : entries_) {
        (void)id;
        out.push_back(entry);
    }
    return out;
}
double WeightBook::totalWeight(const std::vector<FixtureId>& fixtures,
                               double fallback) const {
    double total = 0.0;
    for (FixtureId id : dedupFixtures(fixtures))
        total += weightOr(id, fallback);
    return total;
}
std::size_t WeightBook::scaleAll(double factor) {
    if (!finite(factor) || factor <= 0.0) return 0;
    std::size_t changed = 0;
    for (auto& [id, entry] : entries_) {
        (void)id;
        double scaled = clampRange(entry.weight * factor, 0.0, 10.0);
        if (scaled != entry.weight) {
            entry.weight = scaled;
            ++changed;
        }
    }
    return changed;
}
std::size_t WeightBook::normaliseToMax() {
    double heaviest = 0.0;
    for (const auto& [id, entry] : entries_) {
        (void)id;
        heaviest = std::max(heaviest, entry.weight);
    }
    if (heaviest <= 0.0 || heaviest == 1.0) return 0;
    return scaleAll(1.0 / heaviest);
}
std::vector<std::string> WeightBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [id, entry] : entries_) {
        if (entry.fixture != id)
            problems.push_back("weight: entry keyed under wrong fixture");
        for (const std::string& p : entry.validate())
            problems.push_back(p);
    }
    return problems;
}
void WeightBook::setAll(std::map<FixtureId, WeightEntry> entries) {
    entries_.clear();
    for (auto& [id, entry] : entries) {
        entry.fixture = id;
        if (entry.validate().empty()) entries_[id] = entry;
    }
}

double WeightedStats::weightedStdDev() const {
    return std::sqrt(std::max(0.0, weightedVariance));
}
WeightedStats weightedStats(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current, const WeightBook& book,
                            double defaultWeight) {
    WeightedStats stats;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<Present> present = presentValues(
        fixtures, attr, current, book, defaultWeight, &stats.missing);
    stats.present = present.size();
    if (present.empty()) return stats;
    stats.minValue = stats.maxValue = present.front().value;
    for (const Present& p : present) {
        stats.totalWeight += p.weight;
        stats.minValue = std::min(stats.minValue, p.value);
        stats.maxValue = std::max(stats.maxValue, p.value);
        if (p.weight == 0.0) stats.zeroWeight.push_back(p.fixture);
    }
    stats.weightedMean = weightedMeanOf(present);
    if (stats.totalWeight > 0.0) {
        double acc = 0.0;
        for (const Present& p : present) {
            double d = p.value - stats.weightedMean;
            acc += p.weight * d * d;
        }
        stats.weightedVariance = acc / stats.totalWeight;
    }
    return stats;
}

WeightPlan planWeightedPull(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current, const WeightBook& book,
                            double target, double amount,
                            double defaultWeight) {
    WeightPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<Present> present = presentValues(
        fixtures, attr, current, book, defaultWeight, &plan.missing);
    plan.beforeMean = weightedMeanOf(present);
    double goal = prog2::clamp01(target);
    double travel = prog2::clamp01(amount);
    double heaviest = 0.0;
    for (const Present& p : present)
        heaviest = std::max(heaviest, p.weight);
    std::vector<double> values;
    for (const Present& p : present) {
        double factor =
            heaviest > 0.0 ? travel * (p.weight / heaviest) : 0.0;
        double next = prog2::clamp01(p.value + (goal - p.value) * factor);
        values.push_back(next);
        plan.values[p.fixture][attr] = next;
    }
    plan.afterMean = weightedMeanOf(present, &values);
    plan.feasible = !present.empty();
    return plan;
}

WeightPlan planWeightedBalance(const std::vector<FixtureId>& fixtures,
                               const std::string& attribute,
                               const ValueMap& current,
                               const WeightBook& book, double targetMean,
                               double defaultWeight) {
    WeightPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<Present> present = presentValues(
        fixtures, attr, current, book, defaultWeight, &plan.missing);
    plan.beforeMean = weightedMeanOf(present);
    std::vector<double> values;
    for (const Present& p : present) values.push_back(p.value);
    double totalWeight = 0.0;
    for (const Present& p : present) totalWeight += p.weight;
    if (!present.empty() && totalWeight > 0.0 && finite(targetMean)) {
        // Weighted sum still to move; delta_i = k * w_i over the
        // fixtures not yet frozen at a rail.
        double remaining =
            (prog2::clamp01(targetMean) - plan.beforeMean) * totalWeight;
        std::vector<bool> frozen(present.size(), false);
        for (std::size_t i = 0; i < present.size(); ++i)
            if (present[i].weight == 0.0) frozen[i] = true;
        for (int round = 0; round < 64 && std::abs(remaining) > 1e-12;
             ++round) {
            double w2 = 0.0;
            for (std::size_t i = 0; i < present.size(); ++i)
                if (!frozen[i]) w2 += present[i].weight * present[i].weight;
            if (w2 <= 0.0) break;
            double k = remaining / w2;
            bool frozeAny = false;
            for (std::size_t i = 0; i < present.size(); ++i) {
                if (frozen[i]) continue;
                double wanted = values[i] + k * present[i].weight;
                double clamped = prog2::clamp01(wanted);
                remaining -= present[i].weight * (clamped - values[i]);
                values[i] = clamped;
                if (clamped != wanted) {
                    frozen[i] = true;
                    frozeAny = true;
                }
            }
            if (!frozeAny) break;
        }
    }
    for (std::size_t i = 0; i < present.size(); ++i)
        plan.values[present[i].fixture][attr] = values[i];
    plan.afterMean = weightedMeanOf(present, &values);
    plan.feasible = !present.empty() && totalWeight > 0.0 &&
                    finite(targetMean) &&
                    std::abs(plan.afterMean - prog2::clamp01(targetMean)) <=
                        1e-9;
    return plan;
}

// ============================================================ hysteresis gate
std::vector<std::string> GateSpec::validate() const {
    std::vector<std::string> problems;
    if (!finite(onThreshold) || onThreshold < 0.0 || onThreshold > 1.0)
        problems.push_back("gate: onThreshold out of range 0..1");
    if (!finite(offThreshold) || offThreshold < 0.0 || offThreshold > 1.0)
        problems.push_back("gate: offThreshold out of range 0..1");
    if (finite(onThreshold) && finite(offThreshold) &&
        offThreshold >= onThreshold)
        problems.push_back("gate: offThreshold must be below onThreshold");
    if (!finite(onLevel) || onLevel < 0.0 || onLevel > 1.0)
        problems.push_back("gate: onLevel out of range 0..1");
    if (!finite(offLevel) || offLevel < 0.0 || offLevel > 1.0)
        problems.push_back("gate: offLevel out of range 0..1");
    return problems;
}
bool nextGateState(const GateSpec& spec, bool wasOn, double input) {
    double v = prog2::clamp01(input);
    if (!wasOn && v >= clampRange(spec.onThreshold, 0.0, 1.0)) return true;
    if (wasOn && v <= clampRange(spec.offThreshold, 0.0, 1.0)) return false;
    return wasOn;
}
double gateOutput(const GateSpec& spec, bool on) {
    bool effective = spec.invert ? !on : on;
    return prog2::clamp01(effective ? spec.onLevel : spec.offLevel);
}

bool GateStateBook::isOn(FixtureId fixture,
                         const std::string& attribute) const {
    auto it = states_.find({fixture, prog2::normalizeAttr(attribute)});
    return it != states_.end() && it->second;
}
void GateStateBook::set(FixtureId fixture, const std::string& attribute,
                        bool on) {
    if (!prog2::validFixture(fixture)) return;
    states_[{fixture, prog2::normalizeAttr(attribute)}] = on;
}
bool GateStateBook::remove(FixtureId fixture,
                           const std::string& attribute) {
    return states_.erase({fixture, prog2::normalizeAttr(attribute)}) > 0;
}
std::size_t GateStateBook::clearFixture(FixtureId fixture) {
    std::size_t removed = 0;
    for (auto it = states_.begin(); it != states_.end();) {
        if (it->first.first == fixture) {
            it = states_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}
std::vector<GateStateEntry> GateStateBook::list() const {
    std::vector<GateStateEntry> out;
    for (const auto& [key, on] : states_)
        out.push_back({key.first, key.second, on});
    return out;
}
std::size_t GateStateBook::onCount() const {
    std::size_t count = 0;
    for (const auto& [key, on] : states_) {
        (void)key;
        if (on) ++count;
    }
    return count;
}
void GateStateBook::setAll(
    std::map<std::pair<FixtureId, std::string>, bool> states) {
    states_.clear();
    for (const auto& [key, on] : states)
        if (prog2::validFixture(key.first))
            states_[{key.first, prog2::normalizeAttr(key.second)}] = on;
}

GatePlan planGate(const std::vector<FixtureId>& fixtures,
                  const std::string& attribute, const ValueMap& current,
                  const GateSpec& spec, const GateStateBook& states,
                  const std::string& targetAttribute) {
    GatePlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::string target = targetAttribute.empty()
                             ? attr
                             : prog2::normalizeAttr(targetAttribute);
    for (FixtureId id : dedupFixtures(fixtures)) {
        std::optional<double> input = valueAt(current, id, attr);
        if (!input) {
            plan.missing.push_back(id);
            continue;
        }
        bool wasOn = states.isOn(id, attr);
        bool nowOn = nextGateState(spec, wasOn, *input);
        plan.newStates[{id, attr}] = nowOn;
        plan.values[id][target] = gateOutput(spec, nowOn);
        if (nowOn && !wasOn) ++plan.turnedOn;
        else if (!nowOn && wasOn) ++plan.turnedOff;
        else ++plan.held;
    }
    return plan;
}

// ===================================================== error-diffusion dither
std::vector<std::string> DitherSpec::validate() const {
    std::vector<std::string> problems;
    if (levels < 2 || levels > 256)
        problems.push_back("dither: levels out of range 2..256");
    if (!finite(strength) || strength < 0.0 || strength > 1.0)
        problems.push_back("dither: strength out of range 0..1");
    if (columns < 0 || columns > 1024)
        problems.push_back("dither: columns out of range 0..1024");
    return problems;
}
double quantizeLevel(double value, int levels) {
    int n = std::min(256, std::max(2, levels));
    double steps = static_cast<double>(n - 1);
    return std::round(prog2::clamp01(value) * steps) / steps;
}

DitherPlan planDither(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const ValueMap& current, const DitherSpec& spec) {
    DitherPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    int levels = std::min(256, std::max(2, spec.levels));
    double strength = prog2::clamp01(spec.strength);
    std::vector<std::optional<double>> inputs(ids.size());
    std::size_t present = 0;
    double sumBefore = 0.0, sumAfter = 0.0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        inputs[i] = valueAt(current, ids[i], attr);
        if (inputs[i]) {
            ++present;
            sumBefore += *inputs[i];
        } else {
            plan.missing.push_back(ids[i]);
        }
    }
    std::vector<double> carry(ids.size(), 0.0);
    auto emit = [&](std::size_t i, double adjusted) {
        double out = quantizeLevel(adjusted, levels);
        plan.values[ids[i]][attr] = out;
        sumAfter += out;
        plan.maxError =
            std::max(plan.maxError, std::abs(*inputs[i] - out));
        return (adjusted - out) * strength;
    };
    if (spec.columns <= 0) {
        double error = 0.0;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (!inputs[i]) {
                error = 0.0;  // a gap breaks the carry chain
                continue;
            }
            error = emit(i, *inputs[i] + error);
        }
    } else {
        std::size_t cols = static_cast<std::size_t>(spec.columns);
        std::size_t rows = (ids.size() + cols - 1) / cols;
        for (std::size_t row = 0; row < rows; ++row) {
            bool reversed = spec.serpentine && (row % 2 == 1);
            for (std::size_t step = 0; step < cols; ++step) {
                std::size_t col = reversed ? (cols - 1 - step) : step;
                std::size_t i = row * cols + col;
                if (i >= ids.size() || !inputs[i]) continue;
                double error = emit(i, *inputs[i] + carry[i]);
                int dir = reversed ? -1 : 1;
                auto spread = [&](long long r, long long c, double share) {
                    if (r < 0 || c < 0 ||
                        c >= static_cast<long long>(cols))
                        return;
                    std::size_t j = static_cast<std::size_t>(r) * cols +
                                    static_cast<std::size_t>(c);
                    if (j < ids.size()) carry[j] += error * share;
                };
                long long r = static_cast<long long>(row);
                long long c = static_cast<long long>(col);
                spread(r, c + dir, 7.0 / 16.0);
                spread(r + 1, c - dir, 3.0 / 16.0);
                spread(r + 1, c, 5.0 / 16.0);
                spread(r + 1, c + dir, 1.0 / 16.0);
            }
        }
    }
    if (present > 0) {
        plan.meanBefore = sumBefore / static_cast<double>(present);
        plan.meanAfter = sumAfter / static_cast<double>(present);
    }
    return plan;
}

// ======================================================= anchor interpolation
std::string anchorInterpName(AnchorInterp i) {
    switch (i) {
        case AnchorInterp::Linear: return "linear";
        case AnchorInterp::Smooth: return "smooth";
        case AnchorInterp::Step: return "step";
    }
    return "linear";
}
std::optional<AnchorInterp> anchorInterpFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "linear") return AnchorInterp::Linear;
    if (n == "smooth") return AnchorInterp::Smooth;
    if (n == "step") return AnchorInterp::Step;
    return std::nullopt;
}
std::string anchorExtrapolateName(AnchorExtrapolate e) {
    switch (e) {
        case AnchorExtrapolate::Hold: return "hold";
        case AnchorExtrapolate::Extend: return "extend";
    }
    return "hold";
}
std::optional<AnchorExtrapolate> anchorExtrapolateFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "hold") return AnchorExtrapolate::Hold;
    if (n == "extend") return AnchorExtrapolate::Extend;
    return std::nullopt;
}
std::vector<std::string> Anchor::validate() const {
    std::vector<std::string> problems;
    if (!prog2::validFixture(fixture))
        problems.push_back("anchor: fixture id must be > 0");
    if (!finite(value) || value < 0.0 || value > 1.0)
        problems.push_back("anchor: value out of range 0..1");
    return problems;
}
std::vector<std::string> AnchorSpec::validate() const { return {}; }

AnchorPlan planAnchors(const std::vector<FixtureId>& fixtures,
                       const std::string& attribute,
                       const std::vector<Anchor>& anchors,
                       const AnchorSpec& spec) {
    AnchorPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::map<FixtureId, std::size_t> position;
    for (std::size_t i = 0; i < ids.size(); ++i) position[ids[i]] = i;
    // Landed anchors by selection position; later duplicate wins.
    std::map<std::size_t, double> pinned;
    std::set<FixtureId> unknownSeen;
    for (const Anchor& anchor : anchors) {
        auto it = position.find(anchor.fixture);
        if (it == position.end() || !finite(anchor.value)) {
            if (unknownSeen.insert(anchor.fixture).second)
                plan.unknownAnchors.push_back(anchor.fixture);
            continue;
        }
        pinned[it->second] = prog2::clamp01(anchor.value);
    }
    plan.anchorCount = pinned.size();
    plan.feasible = !pinned.empty();
    if (pinned.empty()) return plan;
    std::vector<std::pair<std::size_t, double>> points(pinned.begin(),
                                                       pinned.end());
    auto segmentValue = [&](std::size_t i) {
        if (i <= points.front().first) {
            if (spec.extrapolate == AnchorExtrapolate::Extend &&
                points.size() >= 2 && i < points.front().first) {
                double slope = (points[1].second - points[0].second) /
                               static_cast<double>(points[1].first -
                                                   points[0].first);
                return prog2::clamp01(
                    points[0].second -
                    slope * static_cast<double>(points[0].first - i));
            }
            return points.front().second;
        }
        if (i >= points.back().first) {
            if (spec.extrapolate == AnchorExtrapolate::Extend &&
                points.size() >= 2 && i > points.back().first) {
                std::size_t last = points.size() - 1;
                double slope =
                    (points[last].second - points[last - 1].second) /
                    static_cast<double>(points[last].first -
                                        points[last - 1].first);
                return prog2::clamp01(
                    points[last].second +
                    slope * static_cast<double>(i - points[last].first));
            }
            return points.back().second;
        }
        for (std::size_t s = 0; s + 1 < points.size(); ++s) {
            if (i < points[s].first || i > points[s + 1].first) continue;
            if (i == points[s + 1].first) return points[s + 1].second;
            if (spec.interp == AnchorInterp::Step) return points[s].second;
            double t = static_cast<double>(i - points[s].first) /
                       static_cast<double>(points[s + 1].first -
                                           points[s].first);
            if (spec.interp == AnchorInterp::Smooth)
                t = t * t * (3.0 - 2.0 * t);
            return prog2::clamp01(points[s].second +
                                  (points[s + 1].second - points[s].second) *
                                      t);
        }
        return points.back().second;
    };
    for (std::size_t i = 0; i < ids.size(); ++i)
        plan.values[ids[i]][attr] = segmentValue(i);
    return plan;
}

// ======================================================== harmonic synthesis
std::vector<std::string> Harmonic::validate() const {
    std::vector<std::string> problems;
    if (order < 1 || order > 64)
        problems.push_back("harmonic: order out of range 1..64");
    if (!finite(amplitude) || amplitude < -4.0 || amplitude > 4.0)
        problems.push_back("harmonic: amplitude out of range -4..4");
    if (!finite(phaseTurns))
        problems.push_back("harmonic: phase must be finite");
    return problems;
}
std::vector<std::string> HarmonicRecipe::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("recipe: id must be > 0");
    if (trim(name).empty()) problems.push_back("recipe: name is empty");
    if (partials.empty())
        problems.push_back("recipe: needs at least one partial");
    std::set<int> orders;
    for (const Harmonic& partial : partials) {
        for (const std::string& p : partial.validate())
            problems.push_back(p);
        if (!orders.insert(partial.order).second)
            problems.push_back("recipe: duplicate partial order");
    }
    if (!finite(base) || base < 0.0 || base > 1.0)
        problems.push_back("recipe: base out of range 0..1");
    if (!finite(gain) || gain < 0.0 || gain > 4.0)
        problems.push_back("recipe: gain out of range 0..4");
    return problems;
}
double HarmonicRecipe::sampleRaw(double u) const {
    if (!finite(u)) u = 0.0;
    constexpr double kTwoPi = 6.28318530717958647692;
    double sum = 0.0;
    for (const Harmonic& partial : partials)
        sum += partial.amplitude *
               std::sin(kTwoPi * (partial.order * u + partial.phaseTurns));
    return base + gain * sum;
}
double HarmonicRecipe::sample(double u) const {
    return prog2::clamp01(sampleRaw(u));
}
double HarmonicRecipe::peakSwing() const {
    double peak = 0.0;
    for (int i = 0; i <= 1024; ++i) {
        double u = static_cast<double>(i) / 1024.0;
        peak = std::max(peak, std::abs(sampleRaw(u) - base));
    }
    return peak;
}
HarmonicRecipe sanitiseRecipe(HarmonicRecipe recipe) {
    recipe.name = trim(recipe.name);
    recipe.base = prog2::clamp01(recipe.base);
    recipe.gain = clampRange(recipe.gain, 0.0, 4.0);
    std::map<int, Harmonic> byOrder;
    for (Harmonic partial : recipe.partials) {
        if (partial.order < 1 || partial.order > 64) continue;
        partial.amplitude = clampRange(partial.amplitude, -4.0, 4.0);
        if (!finite(partial.phaseTurns)) partial.phaseTurns = 0.0;
        partial.phaseTurns -= std::floor(partial.phaseTurns);
        byOrder[partial.order] = partial;  // later duplicate wins
    }
    recipe.partials.clear();
    for (const auto& [order, partial] : byOrder) {
        (void)order;
        recipe.partials.push_back(partial);
    }
    return recipe;
}

bool HarmonicBook::prepare(HarmonicRecipe& recipe, bool replace,
                           bool force) const {
    recipe = sanitiseRecipe(std::move(recipe));
    if (!recipe.validate().empty()) return false;
    auto existing = recipes_.find(recipe.id);
    if (existing != recipes_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    for (const auto& [id, other] : recipes_)
        if (id != recipe.id && lower(other.name) == lower(recipe.name))
            return false;
    return true;
}
bool HarmonicBook::add(HarmonicRecipe recipe, bool replace, bool force) {
    if (!prepare(recipe, replace, force)) return false;
    recipes_[recipe.id] = std::move(recipe);
    return true;
}
HarmonicRecipe* HarmonicBook::findMut(int id) {
    auto it = recipes_.find(id);
    return it == recipes_.end() ? nullptr : &it->second;
}
bool HarmonicBook::remove(int id, bool force) {
    const HarmonicRecipe* recipe = find(id);
    if (recipe == nullptr || (recipe->locked && !force)) return false;
    recipes_.erase(id);
    return true;
}
bool HarmonicBook::rename(int id, std::string name) {
    HarmonicRecipe* recipe = findMut(id);
    name = trim(name);
    if (recipe == nullptr || name.empty()) return false;
    for (const auto& [otherId, other] : recipes_)
        if (otherId != id && lower(other.name) == lower(name)) return false;
    recipe->name = std::move(name);
    return true;
}
bool HarmonicBook::duplicate(int id, int newId, std::string name) {
    const HarmonicRecipe* recipe = find(id);
    if (recipe == nullptr) return false;
    HarmonicRecipe copy = *recipe;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
bool HarmonicBook::setLocked(int id, bool locked) {
    HarmonicRecipe* recipe = findMut(id);
    if (recipe == nullptr) return false;
    recipe->locked = locked;
    return true;
}
bool HarmonicBook::addPartial(int id, Harmonic partial, bool force) {
    HarmonicRecipe* recipe = findMut(id);
    if (recipe == nullptr || (recipe->locked && !force)) return false;
    for (const Harmonic& existing : recipe->partials)
        if (existing.order == partial.order) return false;
    HarmonicRecipe edited = *recipe;
    edited.partials.push_back(partial);
    edited = sanitiseRecipe(std::move(edited));
    if (!edited.validate().empty()) return false;
    *recipe = std::move(edited);
    return true;
}
bool HarmonicBook::removePartial(int id, int order, bool force) {
    HarmonicRecipe* recipe = findMut(id);
    if (recipe == nullptr || (recipe->locked && !force)) return false;
    if (recipe->partials.size() <= 1) return false;
    auto it = std::find_if(recipe->partials.begin(), recipe->partials.end(),
                           [&](const Harmonic& p) { return p.order == order; });
    if (it == recipe->partials.end()) return false;
    recipe->partials.erase(it);
    return true;
}
const HarmonicRecipe* HarmonicBook::find(int id) const {
    auto it = recipes_.find(id);
    return it == recipes_.end() ? nullptr : &it->second;
}
const HarmonicRecipe* HarmonicBook::findByName(
    const std::string& name) const {
    for (const auto& [id, recipe] : recipes_) {
        (void)id;
        if (lower(recipe.name) == lower(trim(name))) return &recipe;
    }
    return nullptr;
}
std::vector<HarmonicRecipe> HarmonicBook::list() const {
    std::vector<HarmonicRecipe> out;
    for (const auto& [id, recipe] : recipes_) {
        (void)id;
        out.push_back(recipe);
    }
    return out;
}
std::vector<HarmonicRecipe> HarmonicBook::search(
    const std::string& needle) const {
    std::vector<HarmonicRecipe> out;
    for (const HarmonicRecipe& recipe : list())
        if (containsText(recipe.name, needle) ||
            containsText(recipe.notes, needle))
            out.push_back(recipe);
    return out;
}
std::optional<int> HarmonicBook::nextFreeId(int from) const {
    return nextFree(recipes_, from);
}
std::size_t HarmonicBook::useStarterRecipes(bool replace) {
    std::vector<HarmonicRecipe> starters;
    HarmonicRecipe square;
    square.id = 1;
    square.name = "Square-ish";
    square.notes = "odd partials, 1/order falloff";
    for (int order : {1, 3, 5, 7})
        square.partials.push_back({order, 1.0 / order, 0.0});
    square.gain = 0.6;
    starters.push_back(square);
    HarmonicRecipe saw;
    saw.id = 2;
    saw.name = "Saw-ish";
    saw.notes = "all partials, alternating sign";
    for (int order = 1; order <= 6; ++order)
        saw.partials.push_back(
            {order, (order % 2 ? 1.0 : -1.0) / order, 0.0});
    saw.gain = 0.6;
    starters.push_back(saw);
    HarmonicRecipe organ;
    organ.id = 3;
    organ.name = "Organ";
    organ.partials = {{1, 1.0, 0.0}, {2, 0.5, 0.0}, {4, 0.25, 0.0}};
    organ.gain = 0.45;
    starters.push_back(organ);
    HarmonicRecipe pulse;
    pulse.id = 4;
    pulse.name = "Pulse";
    pulse.partials = {{1, 1.0, 0.0}, {2, 1.0, 0.0}, {3, 1.0, 0.0}};
    pulse.base = 0.35;
    pulse.gain = 0.3;
    starters.push_back(pulse);
    std::size_t done = 0;
    for (HarmonicRecipe& recipe : starters)
        if (add(recipe, replace)) ++done;
    return done;
}
std::vector<std::string> HarmonicBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, recipe] : recipes_) {
        if (recipe.id != id)
            problems.push_back("recipe: keyed under wrong id");
        if (!names.insert(lower(recipe.name)).second)
            problems.push_back("recipe: duplicate name " + recipe.name);
        for (const std::string& p : recipe.validate())
            problems.push_back(p);
    }
    return problems;
}
void HarmonicBook::setAll(std::map<int, HarmonicRecipe> recipes) {
    recipes_.clear();
    for (auto& [id, recipe] : recipes) {
        recipe.id = id;
        recipe = sanitiseRecipe(std::move(recipe));
        if (recipe.validate().empty()) recipes_[id] = std::move(recipe);
    }
}

std::vector<std::string> HarmonicSpec::validate() const {
    std::vector<std::string> problems;
    if (!finite(phase)) problems.push_back("harmonicSpec: phase not finite");
    if (!finite(cycles) || cycles <= 0.0 || cycles > 1024.0)
        problems.push_back("harmonicSpec: cycles out of range (0,1024]");
    return problems;
}
HarmonicPlan planHarmonics(const std::vector<FixtureId>& fixtures,
                           const std::string& attribute,
                           const HarmonicRecipe& recipe,
                           const HarmonicSpec& spec) {
    HarmonicPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    plan.peakSwing = recipe.peakSwing();
    double cycles = clampRange(spec.cycles, 1e-9, 1024.0);
    double phase = finite(spec.phase) ? spec.phase : 0.0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        double v = ids.size() == 1
                       ? 0.5
                       : static_cast<double>(i) /
                             static_cast<double>(ids.size() - 1);
        double u = phase + cycles * (spec.reverse ? 1.0 - v : v);
        double raw = recipe.sampleRaw(u);
        if (raw < 0.0 || raw > 1.0) ++plan.clipped;
        plan.values[ids[i]][attr] = prog2::clamp01(raw);
    }
    return plan;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog20Desk::desk() {
    return prog19.prog18.prog17.prog16.prog15.prog14.prog13.prog12.prog11
        .prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog20Desk::desk() const {
    return prog19.prog18.prog17.prog16.prog15.prog14.prog13.prog12.prog11
        .prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog20Desk::journal(const std::string& kind,
                         const std::string& label, std::size_t applied,
                         std::size_t skipped, bool ok) {
    prog19.prog18.prog17.prog16.prog15.prog14.prog13.prog12.prog11.prog10
        .prog9.prog8.prog7.prog6.prog5.journal.record(kind, label, "",
                                                     applied, skipped, ok);
}
EditReport20 Prog20Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport20 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(
        prog19.prog18.prog17.prog16.prog15.prog14.applyValues(
            plan, merge, source, label));
}
std::vector<FixtureId> Prog20Desk::selectionIds() const {
    return desk().activeProgrammer().selection().ids();
}
ValueMap Prog20Desk::activeValues() const {
    return desk().activeProgrammer().activeValues();
}
EditReport20 Prog20Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport19(
        prog19.setAttribute(attribute, value, fade, delay));
}
EditReport20 Prog20Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport19(prog19.applyValues(values, merge));
}

WeightedStats Prog20Desk::selectionWeightedStats(
    const std::string& attribute) const {
    return weightedStats(selectionIds(), attribute, activeValues(),
                         weights, weightDefault);
}
EditReport20 Prog20Desk::pullSelection(const std::string& attribute) {
    WeightPlan plan = planWeightedPull(selectionIds(), attribute,
                                       activeValues(), weights, pullTarget,
                                       pullAmount, weightDefault);
    EditReport20 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "weighted pull " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("weights", "weighted pull " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
EditReport20 Prog20Desk::balanceSelection(const std::string& attribute,
                                          double targetMean) {
    WeightPlan plan = planWeightedBalance(selectionIds(), attribute,
                                          activeValues(), weights,
                                          targetMean, weightDefault);
    EditReport20 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "weighted balance " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size() + (plan.feasible ? 0 : 1);
    journal("weights",
            "weighted balance " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), plan.feasible);
    return report;
}

GatePlan Prog20Desk::previewGate(const std::string& attribute) const {
    return planGate(selectionIds(), attribute, activeValues(), gate,
                    gateStates, gateTarget);
}
EditReport20 Prog20Desk::applyGateSelection(
    const std::string& attribute) {
    GatePlan plan = previewGate(attribute);
    EditReport20 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "gate " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    // The gate has evaluated: commit states even where the
    // write itself was parked/locked (documented in header).
    for (const auto& [key, on] : plan.newStates)
        gateStates.set(key.first, key.second, on);
    journal("gate", "gate " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

DitherPlan Prog20Desk::previewDither(const std::string& attribute) const {
    return planDither(selectionIds(), attribute, activeValues(), dither);
}
EditReport20 Prog20Desk::applyDitherSelection(
    const std::string& attribute) {
    DitherPlan plan = previewDither(attribute);
    EditReport20 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "dither " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("dither", "dither " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

std::size_t Prog20Desk::captureAnchors(const std::string& attribute,
                                       int stride) {
    std::vector<FixtureId> ids = selectionIds();
    ValueMap current = activeValues();
    std::string attr = prog2::normalizeAttr(attribute);
    int step = std::max(1, stride);
    std::vector<Anchor> captured;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        bool wanted = (i % static_cast<std::size_t>(step) == 0) ||
                      i + 1 == ids.size();
        if (!wanted) continue;
        std::optional<double> v = valueAt(current, ids[i], attr);
        if (v) captured.push_back({ids[i], *v});
    }
    anchors = std::move(captured);
    journal("anchors", "capture anchors " + attr, anchors.size(), 0,
            !anchors.empty());
    return anchors.size();
}
AnchorPlan Prog20Desk::previewAnchors(const std::string& attribute) const {
    return planAnchors(selectionIds(), attribute, anchors, anchorSpec);
}
EditReport20 Prog20Desk::applyAnchorsSelection(
    const std::string& attribute) {
    AnchorPlan plan = previewAnchors(attribute);
    EditReport20 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "anchors " + prog2::normalizeAttr(attribute));
    report.skippedOther +=
        plan.unknownAnchors.size() + (plan.feasible ? 0 : 1);
    journal("anchors", "anchors " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), plan.feasible);
    return report;
}

HarmonicPlan Prog20Desk::previewHarmonics(const std::string& attribute,
                                          int recipeId) const {
    const HarmonicRecipe* recipe = harmonics.find(recipeId);
    if (recipe == nullptr) return {};
    return planHarmonics(selectionIds(), attribute, *recipe,
                         harmonicSpec);
}
EditReport20 Prog20Desk::applyHarmonicsSelection(
    const std::string& attribute, int recipeId) {
    HarmonicPlan plan = previewHarmonics(attribute, recipeId);
    EditReport20 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "harmonics " + prog2::normalizeAttr(attribute));
    journal("harmonics", "harmonics " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

std::vector<std::string> Prog20Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog19.validateAll(loopDuration);
    for (const std::string& p : weights.validate())
        problems.push_back("weights: " + p);
    if (!finite(weightDefault) || weightDefault < 0.0 ||
        weightDefault > 10.0)
        problems.push_back("weights: default out of range 0..10");
    if (!finite(pullTarget) || pullTarget < 0.0 || pullTarget > 1.0)
        problems.push_back("weights: pull target out of range 0..1");
    if (!finite(pullAmount) || pullAmount < 0.0 || pullAmount > 1.0)
        problems.push_back("weights: pull amount out of range 0..1");
    for (const std::string& p : gate.validate())
        problems.push_back(p);
    for (const std::string& p : dither.validate())
        problems.push_back(p);
    for (const Anchor& anchor : anchors)
        for (const std::string& p : anchor.validate())
            problems.push_back(p);
    for (const std::string& p : harmonics.validate())
        problems.push_back("harmonics: " + p);
    for (const std::string& p : harmonicSpec.validate())
        problems.push_back(p);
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
} // namespace

std::string Prog20Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(20);
    root.object["prog19"] = Json::makeString(prog19.toJson());

    Json weightsJson = Json::makeArray();
    for (const WeightEntry& entry : weights.list()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(entry.fixture);
        j.object["weight"] = Json::makeNumber(entry.weight);
        weightsJson.array.push_back(std::move(j));
    }
    root.object["weights"] = std::move(weightsJson);
    root.object["weightDefault"] = Json::makeNumber(weightDefault);
    root.object["pullTarget"] = Json::makeNumber(pullTarget);
    root.object["pullAmount"] = Json::makeNumber(pullAmount);

    Json gateJson = Json::makeObject();
    gateJson.object["onThreshold"] = Json::makeNumber(gate.onThreshold);
    gateJson.object["offThreshold"] = Json::makeNumber(gate.offThreshold);
    gateJson.object["onLevel"] = Json::makeNumber(gate.onLevel);
    gateJson.object["offLevel"] = Json::makeNumber(gate.offLevel);
    gateJson.object["invert"] = Json::makeBool(gate.invert);
    root.object["gate"] = std::move(gateJson);
    root.object["gateTarget"] = Json::makeString(gateTarget);
    Json gateStatesJson = Json::makeArray();
    for (const GateStateEntry& entry : gateStates.list()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(entry.fixture);
        j.object["attribute"] = Json::makeString(entry.attribute);
        j.object["on"] = Json::makeBool(entry.on);
        gateStatesJson.array.push_back(std::move(j));
    }
    root.object["gateStates"] = std::move(gateStatesJson);

    Json ditherJson = Json::makeObject();
    ditherJson.object["levels"] = Json::makeNumber(dither.levels);
    ditherJson.object["strength"] = Json::makeNumber(dither.strength);
    ditherJson.object["columns"] = Json::makeNumber(dither.columns);
    ditherJson.object["serpentine"] = Json::makeBool(dither.serpentine);
    root.object["dither"] = std::move(ditherJson);

    Json anchorsJson = Json::makeArray();
    for (const Anchor& anchor : anchors) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(anchor.fixture);
        j.object["value"] = Json::makeNumber(anchor.value);
        anchorsJson.array.push_back(std::move(j));
    }
    root.object["anchors"] = std::move(anchorsJson);
    Json anchorSpecJson = Json::makeObject();
    anchorSpecJson.object["interp"] =
        Json::makeString(anchorInterpName(anchorSpec.interp));
    anchorSpecJson.object["extrapolate"] =
        Json::makeString(anchorExtrapolateName(anchorSpec.extrapolate));
    root.object["anchorSpec"] = std::move(anchorSpecJson);

    Json harmonicsJson = Json::makeArray();
    for (const HarmonicRecipe& recipe : harmonics.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(recipe.id);
        j.object["name"] = Json::makeString(recipe.name);
        j.object["base"] = Json::makeNumber(recipe.base);
        j.object["gain"] = Json::makeNumber(recipe.gain);
        j.object["locked"] = Json::makeBool(recipe.locked);
        j.object["notes"] = Json::makeString(recipe.notes);
        Json partials = Json::makeArray();
        for (const Harmonic& partial : recipe.partials) {
            Json p = Json::makeObject();
            p.object["order"] = Json::makeNumber(partial.order);
            p.object["amplitude"] = Json::makeNumber(partial.amplitude);
            p.object["phaseTurns"] = Json::makeNumber(partial.phaseTurns);
            partials.array.push_back(std::move(p));
        }
        j.object["partials"] = std::move(partials);
        harmonicsJson.array.push_back(std::move(j));
    }
    root.object["harmonics"] = std::move(harmonicsJson);
    Json harmonicSpecJson = Json::makeObject();
    harmonicSpecJson.object["phase"] = Json::makeNumber(harmonicSpec.phase);
    harmonicSpecJson.object["cycles"] =
        Json::makeNumber(harmonicSpec.cycles);
    harmonicSpecJson.object["reverse"] =
        Json::makeBool(harmonicSpec.reverse);
    root.object["harmonicSpec"] = std::move(harmonicSpecJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog20Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog20: malformed JSON");
    const Json* prog19Json = root->find("prog19");
    if (prog19Json == nullptr || prog19Json->type != Json::Type::String)
        return fail("prog20: missing prog19 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog19 document) mutates nothing.
    Prog20Desk scratch;
    std::string nestedError;
    if (!scratch.prog19.fromJson(prog19Json->str, &nestedError))
        return fail("prog20: nested prog19 invalid: " + nestedError);

    std::map<FixtureId, WeightEntry> weightMap;
    if (const Json* list = root->find("weights");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            WeightEntry entry;
            if (const Json* v = item.find("fixture"))
                entry.fixture = static_cast<FixtureId>(v->num());
            if (const Json* v = item.find("weight"))
                entry.weight = clampRange(v->num(1.0), 0.0, 10.0);
            if (prog2::validFixture(entry.fixture))
                weightMap[entry.fixture] = entry;
        }
    }
    scratch.weights.setAll(std::move(weightMap));
    if (const Json* v = root->find("weightDefault"))
        scratch.weightDefault = clampRange(v->num(1.0), 0.0, 10.0);
    if (const Json* v = root->find("pullTarget"))
        scratch.pullTarget = prog2::clamp01(v->num(1.0));
    if (const Json* v = root->find("pullAmount"))
        scratch.pullAmount = prog2::clamp01(v->num(0.5));

    if (const Json* j = root->find("gate");
        j && j->type == Json::Type::Object) {
        GateSpec spec;
        if (const Json* v = j->find("onThreshold"))
            spec.onThreshold = prog2::clamp01(v->num(0.7));
        if (const Json* v = j->find("offThreshold"))
            spec.offThreshold = prog2::clamp01(v->num(0.3));
        if (spec.offThreshold >= spec.onThreshold) {
            spec.offThreshold = std::max(0.0, spec.onThreshold - 0.01);
            if (spec.offThreshold >= spec.onThreshold) {
                spec.onThreshold = 0.7;
                spec.offThreshold = 0.3;
            }
        }
        if (const Json* v = j->find("onLevel"))
            spec.onLevel = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("offLevel"))
            spec.offLevel = prog2::clamp01(v->num());
        if (const Json* v = j->find("invert")) spec.invert = v->flag();
        scratch.gate = spec;
    }
    if (const Json* v = root->find("gateTarget"))
        scratch.gateTarget = prog2::normalizeAttr(v->text());
    std::map<std::pair<FixtureId, std::string>, bool> stateMap;
    if (const Json* list = root->find("gateStates");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            FixtureId fixture = 0;
            std::string attribute;
            bool on = false;
            if (const Json* v = item.find("fixture"))
                fixture = static_cast<FixtureId>(v->num());
            if (const Json* v = item.find("attribute"))
                attribute = v->text();
            if (const Json* v = item.find("on")) on = v->flag();
            if (prog2::validFixture(fixture) && !attribute.empty())
                stateMap[{fixture, attribute}] = on;
        }
    }
    scratch.gateStates.setAll(std::move(stateMap));

    if (const Json* j = root->find("dither");
        j && j->type == Json::Type::Object) {
        DitherSpec spec;
        if (const Json* v = j->find("levels"))
            spec.levels =
                std::min(256, std::max(2, static_cast<int>(v->num(2.0))));
        if (const Json* v = j->find("strength"))
            spec.strength = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("columns"))
            spec.columns =
                std::min(1024, std::max(0, static_cast<int>(v->num())));
        if (const Json* v = j->find("serpentine"))
            spec.serpentine = v->flag();
        scratch.dither = spec;
    }

    if (const Json* list = root->find("anchors");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            Anchor anchor;
            if (const Json* v = item.find("fixture"))
                anchor.fixture = static_cast<FixtureId>(v->num());
            if (const Json* v = item.find("value"))
                anchor.value = prog2::clamp01(v->num());
            if (prog2::validFixture(anchor.fixture))
                scratch.anchors.push_back(anchor);
        }
    }
    if (const Json* j = root->find("anchorSpec");
        j && j->type == Json::Type::Object) {
        AnchorSpec spec;
        if (const Json* v = j->find("interp"))
            if (auto parsed = anchorInterpFromName(v->text()))
                spec.interp = *parsed;
        if (const Json* v = j->find("extrapolate"))
            if (auto parsed = anchorExtrapolateFromName(v->text()))
                spec.extrapolate = *parsed;
        scratch.anchorSpec = spec;
    }

    std::map<int, HarmonicRecipe> recipeMap;
    if (const Json* list = root->find("harmonics");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            HarmonicRecipe recipe;
            if (const Json* v = item.find("id"))
                recipe.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) recipe.name = v->text();
            if (const Json* v = item.find("base")) recipe.base = v->num(0.5);
            if (const Json* v = item.find("gain")) recipe.gain = v->num(0.5);
            if (const Json* v = item.find("locked"))
                recipe.locked = v->flag();
            if (const Json* v = item.find("notes"))
                recipe.notes = v->text();
            if (const Json* v = item.find("partials");
                v && v->type == Json::Type::Array) {
                for (const Json& p : v->array) {
                    Harmonic partial;
                    if (const Json* f = p.find("order"))
                        partial.order = static_cast<int>(f->num(1.0));
                    if (const Json* f = p.find("amplitude"))
                        partial.amplitude = f->num();
                    if (const Json* f = p.find("phaseTurns"))
                        partial.phaseTurns = f->num();
                    recipe.partials.push_back(partial);
                }
            }
            if (recipe.id > 0) recipeMap[recipe.id] = std::move(recipe);
        }
    }
    scratch.harmonics.setAll(std::move(recipeMap));
    if (const Json* j = root->find("harmonicSpec");
        j && j->type == Json::Type::Object) {
        HarmonicSpec spec;
        if (const Json* v = j->find("phase"))
            spec.phase = finite(v->num()) ? v->num() : 0.0;
        if (const Json* v = j->find("cycles"))
            spec.cycles = clampRange(v->num(1.0), 1e-9, 1024.0);
        if (const Json* v = j->find("reverse")) spec.reverse = v->flag();
        scratch.harmonicSpec = spec;
    }

    *this = std::move(scratch);
    return true;
}

} // namespace lumen::prog20
