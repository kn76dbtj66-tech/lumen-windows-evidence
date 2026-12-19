#include "lumen/play8/play8.hpp"

#include <iterator>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <set>
#include <utility>

namespace lumen::play8 {
namespace {

bool finite(double v) { return std::isfinite(v); }
double clamp01(double v) { return finite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; }

std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

// Settled state per cue, mirroring Sequence::trackedValues (cue-only =
// stored values; block restarts tracking) but incremental.
std::vector<ValueMap> settledStates(const Sequence& seq) {
    std::vector<ValueMap> out;
    out.reserve(seq.cues.size());
    ValueMap running;
    for (const Cue& cue : seq.cues) {
        if (!seq.tracking) {
            out.push_back(cue.values);
            continue;
        }
        if (cue.block) running.clear();
        for (const auto& [k, v] : cue.values) running[k] = v;
        out.push_back(running);
    }
    return out;
}

bool mapsNear(const ValueMap& a, const ValueMap& b, double eps = 1e-9) {
    if (a.size() != b.size()) return false;
    for (const auto& [k, v] : a) {
        auto it = b.find(k);
        if (it == b.end() || it->second.cls != v.cls ||
            std::abs(it->second.value - v.value) > eps)
            return false;
    }
    return true;
}

std::vector<double> sortedNumbers(const Sequence& seq) {
    std::vector<double> nums;
    nums.reserve(seq.cues.size());
    for (const Cue& c : seq.cues) nums.push_back(c.number);
    std::sort(nums.begin(), nums.end());
    return nums;
}

bool hasDuplicates(const std::vector<double>& sorted) {
    for (std::size_t i = 1; i < sorted.size(); ++i)
        if (std::abs(sorted[i] - sorted[i - 1]) <= 1e-9) return true;
    return false;
}

}  // namespace

// ------------------------------------------------------------- renumbering
RenumberPlan planRenumber(const Sequence& seq, const RenumberOptions& opts) {
    RenumberPlan plan;
    if (!finite(opts.start) || opts.start <= 0.0) {
        plan.error = "renumber start must be a positive number";
        return plan;
    }
    if (!finite(opts.step) || opts.step <= 0.0) {
        plan.error = "renumber step must be a positive number";
        return plan;
    }
    std::set<double> seen;
    for (const Cue& c : seq.cues) {
        if (!finite(c.number) || c.number <= 0.0) {
            plan.error = "cue number " + fmt(c.number) + " is not positive";
            return plan;
        }
        if (!seen.insert(c.number).second) {
            plan.error = "duplicate cue number " + fmt(c.number);
            return plan;
        }
    }
    plan.sequence = seq;
    bool alreadyClean = true;
    for (std::size_t i = 0; i < plan.sequence.cues.size(); ++i) {
        Cue& c = plan.sequence.cues[i];
        const double fresh = opts.start + opts.step * static_cast<double>(i);
        if (std::abs(c.number - fresh) > 1e-9) alreadyClean = false;
        plan.mapping.push_back({c.number, fresh, c.name});
        c.number = fresh;
    }
    const auto before = settledStates(seq);
    const auto after = settledStates(plan.sequence);
    plan.verified = before.size() == after.size();
    for (std::size_t i = 0; plan.verified && i < before.size(); ++i)
        plan.verified = mapsNear(before[i], after[i], 1e-12);
    if (alreadyClean && !seq.cues.empty())
        plan.warnings.push_back("sequence is already on this numbering grid");
    if (seq.cues.empty()) plan.warnings.push_back("sequence has no cues");
    plan.valid = true;
    return plan;
}

std::string RenumberPlan::describe() const {
    if (!valid) return "renumber invalid: " + error;
    std::string s = "renumber " + std::to_string(mapping.size()) + " cues";
    if (!mapping.empty())
        s += " " + fmt(mapping.front().oldNumber) + ".." +
             fmt(mapping.back().oldNumber) + " -> " +
             fmt(mapping.front().newNumber) + ".." +
             fmt(mapping.back().newNumber);
    s += verified ? ", settled states verified" : ", NOT verified";
    return s;
}

GapReport analyzeGaps(const Sequence& seq, double tightThreshold) {
    GapReport r;
    r.cues = seq.cues.size();
    r.tightThreshold = std::max(0.0, tightThreshold);
    const auto nums = sortedNumbers(seq);
    for (double n : nums)
        if (std::abs(n - std::round(n)) > 1e-9) ++r.fractional;
    bool first = true;
    for (std::size_t i = 1; i < nums.size(); ++i) {
        const double gap = nums[i] - nums[i - 1];
        if (first || gap < r.minGap) {
            r.minGap = gap;
            r.minGapAfter = nums[i - 1];
            first = false;
        }
        if (gap < r.tightThreshold) r.tightPairs.push_back({nums[i - 1], nums[i]});
    }
    return r;
}

InsertSuggestion suggestInsertNumber(const Sequence& seq,
                                     std::optional<double> afterCue) {
    InsertSuggestion s;
    const auto nums = sortedNumbers(seq);
    for (double n : nums)
        if (!finite(n) || n <= 0.0) {
            s.error = "sequence has a non-positive cue number";
            return s;
        }
    if (hasDuplicates(nums)) {
        s.error = "sequence has duplicate cue numbers";
        return s;
    }
    if (!afterCue) {
        s.valid = true;
        if (nums.empty()) {
            s.number = 1.0;
        } else if (nums.front() > 1.0) {
            s.number = nums.front() - 1.0;
            s.gap = nums.front();
        } else {
            s.number = nums.front() / 2.0;
            s.gap = nums.front();
            if (s.number <= 1e-9) {
                s.valid = false;
                s.exhausted = true;
                s.error = "no room before the first cue; renumber first";
            }
        }
        return s;
    }
    auto it = std::find_if(nums.begin(), nums.end(), [&](double n) {
        return std::abs(n - *afterCue) <= 1e-9;
    });
    if (it == nums.end()) {
        s.error = "cue " + fmt(*afterCue) + " not found";
        return s;
    }
    if (std::next(it) == nums.end()) {
        s.valid = true;
        s.number = *it + 1.0;
        s.gap = 0.0;
        return s;
    }
    const double next = *std::next(it);
    s.gap = next - *it;
    if (s.gap < 1e-6) {
        s.exhausted = true;
        s.error = "gap after cue " + fmt(*it) + " is exhausted (" +
                  fmt(s.gap) + "); renumber first";
        return s;
    }
    s.valid = true;
    s.number = (*it + next) / 2.0;
    return s;
}

// ------------------------------------------------------------------- morph
MorphPlan generateMorph(const ValueMap& a, const ValueMap& b,
                        const MorphSpec& spec) {
    MorphPlan plan;
    for (const auto* m : {&a, &b})
        for (const auto& [k, v] : *m)
            if (!finite(v.value)) {
                plan.error = "parameter " + std::to_string(k) +
                             " has a non-finite value";
                return plan;
            }
    if (!finite(spec.fadeSec) || spec.fadeSec < 0.0) {
        plan.error = "morph fade must be >= 0";
        return plan;
    }
    if (!finite(spec.followSec)) {
        plan.error = "morph follow must be finite";
        return plan;
    }
    std::string why;
    if (!spec.curve.valid(&why)) {
        plan.error = "morph curve invalid: " + why;
        return plan;
    }
    for (const auto& [cls, curve] : spec.perClassCurve)
        if (!curve.valid(&why)) {
            plan.error = std::string("morph curve for ") + pb::toString(cls) +
                         " invalid: " + why;
            return plan;
        }
    int steps = spec.steps;
    if (steps < 1 || steps > 512) {
        steps = std::clamp(steps, 1, 512);
        plan.warnings.push_back("steps clamped to " + std::to_string(steps));
    }
    struct ParamBlend {
        ParamId id;
        AttrClass cls;
        double ea, eb;  // effective endpoints for interpolation
    };
    std::vector<ParamBlend> blends;
    std::set<ParamId> ids;
    for (const auto& [k, v] : a) ids.insert(k);
    for (const auto& [k, v] : b) ids.insert(k);
    std::size_t clamped = 0, held = 0;
    for (ParamId id : ids) {
        auto ia = a.find(id), ib = b.find(id);
        const bool inA = ia != a.end(), inB = ib != b.end();
        if (!inB) ++plan.onlyInA;
        if (!inA) ++plan.onlyInB;
        AttrClass cls = inB ? ib->second.cls : ia->second.cls;
        if (inA && inB && ia->second.cls != ib->second.cls)
            plan.warnings.push_back("parameter " + std::to_string(id) +
                                    " changes class; using target class");
        auto clean = [&](double v) {
            if (v < 0.0 || v > 1.0) ++clamped;
            return clamp01(v);
        };
        double ea, eb;
        if (inA) ea = clean(ia->second.value);
        else ea = (cls == AttrClass::Intensity) ? 0.0 : clean(ib->second.value);
        if (inB) eb = clean(ib->second.value);
        else eb = (cls == AttrClass::Intensity) ? 0.0 : clean(ia->second.value);
        if ((!inA || !inB) && cls != AttrClass::Intensity) ++held;
        blends.push_back({id, cls, ea, eb});
    }
    plan.params = blends.size();
    if (clamped)
        plan.warnings.push_back(std::to_string(clamped) +
                                " values clamped to 0..1");
    if (held)
        plan.warnings.push_back(std::to_string(held) +
                                " non-intensity parameters exist on one side "
                                "only; held through the morph, jumping at "
                                "the endpoint that lacks them");

    const int total = steps + (spec.includeEndpoints ? 2 : 0);
    Sequence& seq = plan.sequence;
    seq.id = spec.sequenceId;
    const std::string prefix = spec.namePrefix.empty() ? "Morph" : spec.namePrefix;
    seq.name = prefix;
    seq.tracking = true;
    seq.loop = false;
    std::vector<std::vector<double>> series(blends.size());
    for (int i = 0; i < total; ++i) {
        const double t = spec.includeEndpoints
                             ? static_cast<double>(i) / (total - 1)
                             : static_cast<double>(i + 1) / (steps + 1);
        Cue cue;
        cue.number = i + 1.0;
        cue.block = true;
        const bool endpointA = spec.includeEndpoints && i == 0;
        const bool endpointB = spec.includeEndpoints && i == total - 1;
        cue.name = prefix + " " +
                   std::to_string(static_cast<int>(std::lround(t * 100.0))) + "%";
        cue.timing.fadeIn = spec.fadeSec;
        if (spec.followSec >= 0.0 && i + 1 < total) {
            cue.timing.trigger = pb::TriggerMode::Follow;
            cue.timing.followTime = spec.followSec;
        }
        for (std::size_t p = 0; p < blends.size(); ++p) {
            const ParamBlend& bl = blends[p];
            double v;
            if (endpointA) {
                v = bl.ea;
                auto ia = a.find(bl.id);
                if (ia != a.end()) cue.values[bl.id] = {clamp01(ia->second.value),
                                                        ia->second.cls};
            } else if (endpointB) {
                v = bl.eb;
                auto ib = b.find(bl.id);
                if (ib != b.end()) cue.values[bl.id] = {clamp01(ib->second.value),
                                                        ib->second.cls};
            } else {
                auto cit = spec.perClassCurve.find(bl.cls);
                const pb::Curve& curve =
                    cit != spec.perClassCurve.end() ? cit->second : spec.curve;
                v = bl.ea + (bl.eb - bl.ea) * curve.sample(t);
                // Curve::sample clamps to 0..1, so an aggressive easing
                // saturates: intermediates pinned at an endpoint value
                // long before the morph ends.
                if (std::abs(bl.eb - bl.ea) > 1e-9 &&
                    (std::abs(v - bl.eb) <= 1e-9 ||
                     std::abs(v - bl.ea) <= 1e-9))
                    ++plan.saturatedSteps;
                cue.values[bl.id] = {clamp01(v), bl.cls};
                v = clamp01(v);
            }
            series[p].push_back(v);
        }
        seq.cues.push_back(std::move(cue));
    }
    for (std::size_t p = 0; p < blends.size(); ++p) {
        const double dir = blends[p].eb - blends[p].ea;
        for (std::size_t i = 1; i < series[p].size(); ++i) {
            const double d = series[p][i] - series[p][i - 1];
            plan.maxStepDelta = std::max(plan.maxStepDelta, std::abs(d));
            if (std::abs(dir) > 1e-12 && d * dir < -1e-9)
                ++plan.monotonicViolations;
        }
    }
    if (plan.saturatedSteps)
        plan.warnings.push_back(std::to_string(plan.saturatedSteps) +
                                " intermediate values already sit at an "
                                "endpoint (easing curve saturates)");
    if (plan.monotonicViolations)
        plan.warnings.push_back(std::to_string(plan.monotonicViolations) +
                                " steps move against the A->B direction");
    plan.valid = true;
    return plan;
}

std::string MorphPlan::describe() const {
    if (!valid) return "morph invalid: " + error;
    return "morph " + std::to_string(sequence.cues.size()) + " cues, " +
           std::to_string(params) + " params, max step " + fmt(maxStepDelta) +
           ", saturated steps " + std::to_string(saturatedSteps);
}

// ---------------------------------------------------------- scene recall
const char* toString(RecallAction a) {
    switch (a) {
        case RecallAction::Keep: return "keep";
        case RecallAction::Release: return "release";
        case RecallAction::GotoCue: return "goto";
    }
    return "?";
}

RecallPlan planSceneRecall(const std::vector<RecallExecutor>& execs,
                           const ValueMap& target,
                           const RecallOptions& opts) {
    RecallPlan plan;
    if (!finite(opts.tolerance) || opts.tolerance < 0.0) {
        plan.error = "tolerance must be >= 0";
        return plan;
    }
    if (opts.maxCombinations == 0) {
        plan.error = "maxCombinations must be > 0";
        return plan;
    }
    ValueMap cleanTarget = target;
    for (auto& [k, v] : cleanTarget) {
        if (!finite(v.value)) {
            plan.error = "target parameter " + std::to_string(k) +
                         " has a non-finite value";
            return plan;
        }
        v.value = clamp01(v.value);
    }
    struct Option {
        RecallAction action;
        double cueNumber;
        ValueMap values;      // settled contribution (empty = none)
        bool contributes;
    };
    std::vector<std::vector<Option>> options(execs.size());
    std::set<ExecId> seenIds;
    std::set<ParamId> producible;
    std::uint64_t maxSeq = 0;
    for (std::size_t i = 0; i < execs.size(); ++i) {
        const RecallExecutor& e = execs[i];
        if (!seenIds.insert(e.id).second) {
            plan.error = "duplicate executor " + std::to_string(e.id.page) +
                         "." + std::to_string(e.id.slot);
            return plan;
        }
        if (!finite(e.master))
            plan.warnings.push_back(e.name + ": master not finite, treated as 0");
        else if (e.master < 0.0 || e.master > 1.0)
            plan.warnings.push_back(e.name + ": master clamped to 0..1");
        maxSeq = std::max(maxSeq, e.assertionSeq);
        options[i].push_back({RecallAction::Keep, -1.0,
                              e.active ? e.currentValues : ValueMap{},
                              e.active});
        if (!e.protectedExec && opts.allowRelease && e.canRelease && e.active)
            options[i].push_back({RecallAction::Release, -1.0, {}, false});
        if (!e.protectedExec && opts.allowGoto && e.canGoto) {
            const auto settled = settledStates(e.sequence);
            for (std::size_t c = 0; c < e.sequence.cues.size(); ++c)
                options[i].push_back({RecallAction::GotoCue,
                                      e.sequence.cues[c].number, settled[c],
                                      true});
            if (e.sequence.cues.empty())
                plan.warnings.push_back(e.name + ": no cues to goto");
        }
        for (const Option& o : options[i])
            for (const auto& [k, v] : o.values) {
                (void)v;
                producible.insert(k);
            }
    }
    for (const auto& [k, v] : cleanTarget) {
        (void)v;
        if (!producible.count(k)) plan.unreachable.push_back(k);
    }
    std::size_t combos = 1;
    for (const auto& o : options) {
        if (combos > opts.maxCombinations / o.size()) {
            plan.error = "search space exceeds maxCombinations (" +
                         std::to_string(opts.maxCombinations) +
                         "); narrow executors/cues or raise the cap";
            return plan;
        }
        combos *= o.size();
    }

    struct Scored {
        bool feasible = false;
        int actions = 0;
        double maxError = 0.0, meanError = 0.0;
        std::size_t extras = 0, classMismatch = 0;
        ValueMap predicted;
        std::vector<ParamId> unmatched, extra;
    };
    auto evaluate = [&](const std::vector<std::size_t>& choice) {
        Scored s;
        struct Cand {
            int priority;
            std::uint64_t seq;
            std::size_t exec;
            ParamValue raw;
            double scaled;
        };
        std::map<ParamId, std::vector<Cand>> byParam;
        for (std::size_t i = 0; i < execs.size(); ++i) {
            const Option& o = options[i][choice[i]];
            if (o.action != RecallAction::Keep) ++s.actions;
            if (!o.contributes) continue;
            const std::uint64_t seq =
                o.action == RecallAction::GotoCue
                    ? maxSeq + 1 + static_cast<std::uint64_t>(i)
                    : execs[i].assertionSeq;
            const double master = clamp01(execs[i].master);
            for (const auto& [k, v] : o.values)
                byParam[k].push_back({execs[i].priority, seq, i, v,
                                      v.cls == AttrClass::Intensity
                                          ? clamp01(v.value) * master
                                          : clamp01(v.value)});
        }
        for (const auto& [k, cands] : byParam) {
            const int tier = std::max_element(
                                 cands.begin(), cands.end(),
                                 [](const Cand& x, const Cand& y) {
                                     return x.priority < y.priority;
                                 })
                                 ->priority;
            const Cand* winner = nullptr;
            for (const Cand& c : cands) {
                if (c.priority != tier) continue;
                if (!winner) { winner = &c; continue; }
                const bool intensity = c.raw.cls == AttrClass::Intensity;
                bool better;
                if (intensity && c.scaled != winner->scaled)
                    better = c.scaled > winner->scaled;
                else if (c.seq != winner->seq)
                    better = c.seq > winner->seq;
                else
                    better = c.exec < winner->exec;
                if (better) winner = &c;
            }
            s.predicted[k] = {winner->scaled, winner->raw.cls};
        }
        double errSum = 0.0;
        for (const auto& [k, tv] : cleanTarget) {
            auto it = s.predicted.find(k);
            const double got = it == s.predicted.end() ? 0.0 : it->second.value;
            const double err = std::abs(got - tv.value);
            errSum += err;
            s.maxError = std::max(s.maxError, err);
            const bool clsBad =
                it != s.predicted.end() && it->second.cls != tv.cls;
            if (clsBad) ++s.classMismatch;
            if (err > opts.tolerance || clsBad) s.unmatched.push_back(k);
        }
        s.meanError = cleanTarget.empty()
                          ? 0.0
                          : errSum / static_cast<double>(cleanTarget.size());
        for (const auto& [k, v] : s.predicted)
            if (!cleanTarget.count(k) && v.value > opts.tolerance)
                s.extra.push_back(k);
        s.extras = s.extra.size();
        s.feasible = s.unmatched.empty() && s.extra.empty();
        return s;
    };
    // Feasible plans minimise actions first; infeasible ones minimise
    // error first (best effort), then actions. DFS visits option
    // vectors lexicographically, so strict improvement keeps the
    // lexicographically smallest optimum.
    auto better = [](const Scored& x, const Scored& y) {
        if (x.feasible != y.feasible) return x.feasible;
        if (x.feasible && x.actions != y.actions) return x.actions < y.actions;
        if (x.maxError != y.maxError) return x.maxError < y.maxError;
        if (x.meanError != y.meanError) return x.meanError < y.meanError;
        if (x.extras != y.extras) return x.extras < y.extras;
        if (x.classMismatch != y.classMismatch)
            return x.classMismatch < y.classMismatch;
        return x.actions < y.actions;
    };

    std::vector<std::size_t> choice(execs.size(), 0), bestChoice;
    std::optional<Scored> best;
    std::function<void(std::size_t, int)> dfs = [&](std::size_t i, int actions) {
        if (opts.maxActions >= 0 && actions > opts.maxActions) return;
        // A feasible plan is beaten only by one with no more actions.
        if (best && best->feasible && actions > best->actions) return;
        if (i == execs.size()) {
            ++plan.combinationsSearched;
            Scored s = evaluate(choice);
            if (!best || better(s, *best)) {
                best = std::move(s);
                bestChoice = choice;
            }
            return;
        }
        for (std::size_t o = 0; o < options[i].size(); ++o) {
            choice[i] = o;
            dfs(i + 1, actions +
                           (options[i][o].action != RecallAction::Keep ? 1 : 0));
        }
    };
    dfs(0, 0);
    if (!best) {  // maxActions < 0 handled above; only if cap logic broke
        plan.error = "no plan within maxActions";
        return plan;
    }
    plan.valid = true;
    plan.feasible = best->feasible;
    plan.actions = best->actions;
    plan.predicted = best->predicted;
    plan.maxError = best->maxError;
    plan.meanError = best->meanError;
    plan.unmatched = best->unmatched;
    plan.extra = best->extra;
    for (std::size_t i = 0; i < execs.size(); ++i) {
        const Option& o = options[i][bestChoice[i]];
        plan.steps.push_back({execs[i].id, execs[i].name, o.action, o.cueNumber});
    }
    if (!plan.feasible)
        plan.warnings.push_back("target not reachable within tolerance; "
                                "best-effort plan returned");
    if (!plan.unreachable.empty())
        plan.warnings.push_back(std::to_string(plan.unreachable.size()) +
                                " target parameters no executor can produce");
    return plan;
}

std::string RecallPlan::describe() const {
    if (!valid) return "scene recall invalid: " + error;
    std::string s = feasible ? "scene recall feasible" : "scene recall INFEASIBLE";
    s += ", " + std::to_string(actions) + " actions, max error " +
         fmt(maxError) + ", unmatched " + std::to_string(unmatched.size()) +
         ", extra " + std::to_string(extra.size());
    for (const RecallStep& st : steps)
        if (st.action != RecallAction::Keep) {
            s += "; " + st.name + " " + toString(st.action);
            if (st.action == RecallAction::GotoCue) s += " " + fmt(st.cueNumber);
        }
    return s;
}

// ---------------------------------------------------------- tracking impact
ImpactReport analyzeEditImpact(const Sequence& seq, double cueNumber,
                               ParamId param,
                               std::optional<ParamValue> newValue) {
    ImpactReport r;
    r.cueNumber = cueNumber;
    r.param = param;
    r.erased = !newValue.has_value();
    std::size_t idx = seq.cues.size();
    for (std::size_t i = 0; i < seq.cues.size(); ++i)
        if (std::abs(seq.cues[i].number - cueNumber) <= 1e-9) { idx = i; break; }
    if (idx == seq.cues.size()) {
        r.error = "cue " + fmt(cueNumber) + " not found";
        return r;
    }
    if (newValue && !finite(newValue->value)) {
        r.error = "new value is not finite";
        return r;
    }
    auto stored = seq.cues[idx].values.find(param);
    if (stored != seq.cues[idx].values.end()) r.oldStored = stored->second.value;
    if (newValue && (newValue->value < 0.0 || newValue->value > 1.0)) {
        newValue->value = clamp01(newValue->value);
        r.warnings.push_back("new value clamped to 0..1");
    }
    if (!newValue && !r.oldStored)
        r.warnings.push_back("parameter is not stored in this cue; erase is a no-op");
    if (newValue && r.oldStored &&
        std::abs(*r.oldStored - newValue->value) <= 1e-12 &&
        stored->second.cls == newValue->cls)
        r.warnings.push_back("edit restates the stored value; no change");
    if (!seq.tracking)
        r.warnings.push_back("cue-only sequence: impact cannot track forward");

    Sequence edited = seq;
    if (newValue) edited.cues[idx].values[param] = *newValue;
    else edited.cues[idx].values.erase(param);
    const auto before = settledStates(seq);
    const auto after = settledStates(edited);
    r.cuesScanned = seq.cues.size() - idx;
    for (std::size_t i = idx + 1; i < seq.cues.size(); ++i)
        if (seq.cues[i].values.count(param)) {
            r.overwrittenAt = seq.cues[i].number;
            break;
        }
    for (std::size_t i = idx; i < seq.cues.size(); ++i) {
        ImpactCue ic;
        ic.cueNumber = seq.cues[i].number;
        ic.name = seq.cues[i].name;
        std::set<ParamId> ids;
        for (const auto& [k, v] : before[i]) { (void)v; ids.insert(k); }
        for (const auto& [k, v] : after[i]) { (void)v; ids.insert(k); }
        for (ParamId id : ids) {
            auto ib = before[i].find(id), ia = after[i].find(id);
            const bool inB = ib != before[i].end(), inA = ia != after[i].end();
            const double vb = inB ? ib->second.value : 0.0;
            const double va = inA ? ia->second.value : 0.0;
            const bool clsDiff = inB && inA && ib->second.cls != ia->second.cls;
            if (inB == inA && !clsDiff && std::abs(vb - va) <= 1e-9) continue;
            ic.changedParams.push_back(id);
            ic.maxDelta = std::max(ic.maxDelta, std::abs(vb - va));
            const AttrClass cls = inA ? ia->second.cls : ib->second.cls;
            if (cls == AttrClass::Intensity && std::abs(vb - va) > 1e-9)
                ic.intensityChanged = true;
        }
        if (!ic.changedParams.empty()) {
            r.blastRadius += ic.maxDelta;
            if (r.firstAffected < 0) r.firstAffected = ic.cueNumber;
            r.lastAffected = ic.cueNumber;
            r.affected.push_back(std::move(ic));
        }
    }
    r.valid = true;
    return r;
}

std::string ImpactReport::describe() const {
    if (!valid) return "edit impact invalid: " + error;
    return "edit cue " + fmt(cueNumber) + " param " + std::to_string(param) +
           (erased ? " (erase)" : "") + ": " +
           std::to_string(affected.size()) + " of " +
           std::to_string(cuesScanned) + " cues change, blast radius " +
           fmt(blastRadius) +
           (overwrittenAt >= 0 ? ", overwritten at cue " + fmt(overwrittenAt)
                               : ", tracks to the end");
}

// ------------------------------------------------------------ look clusters
LookReport clusterLooks(const Sequence& seq, double threshold,
                        std::size_t maxClusters, double duplicateEpsilon) {
    LookReport r;
    r.duplicateEpsilon = std::max(0.0, duplicateEpsilon);
    const double thr = std::max(0.0, threshold);
    const auto settled = settledStates(seq);
    // Mean absolute difference over the union (absent = 0), merging
    // the two sorted maps in one pass -- no allocation, this is the
    // O(cues^2) inner loop.
    auto distance = [](const ValueMap& x, const ValueMap& y) {
        auto ix = x.begin(), iy = y.begin();
        double sum = 0.0;
        std::size_t count = 0;
        while (ix != x.end() || iy != y.end()) {
            double vx = 0.0, vy = 0.0;
            if (iy == y.end() || (ix != x.end() && ix->first < iy->first)) {
                vx = clamp01(ix->second.value);
                ++ix;
            } else if (ix == x.end() || iy->first < ix->first) {
                vy = clamp01(iy->second.value);
                ++iy;
            } else {
                vx = clamp01(ix->second.value);
                vy = clamp01(iy->second.value);
                ++ix;
                ++iy;
            }
            sum += std::abs(vx - vy);
            ++count;
        }
        return count == 0 ? 0.0 : sum / static_cast<double>(count);
    };
    const std::size_t n = seq.cues.size();
    // Pairwise distances once (matrix up to 2000 cues, on-the-fly
    // above that): nearest, duplicates, leader assignment and cluster
    // stats all read the same values.
    std::vector<double> matrix;
    if (n > 1 && n <= 2000) {
        matrix.assign(n * n, 0.0);
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = i + 1; j < n; ++j) {
                const double d = distance(settled[i], settled[j]);
                matrix[i * n + j] = d;
                matrix[j * n + i] = d;
            }
    }
    auto dist = [&](std::size_t i, std::size_t j) {
        return matrix.empty() ? distance(settled[i], settled[j])
                              : matrix[i * n + j];
    };
    r.nearest.assign(n, {-1.0, 0.0});
    for (std::size_t i = 0; i < n; ++i) {
        double bestD = std::numeric_limits<double>::max();
        for (std::size_t j = 0; j < n; ++j) {
            if (i == j) continue;
            const double d = dist(i, j);
            if (d < bestD) {
                bestD = d;
                r.nearest[i] = {seq.cues[j].number, d};
            }
            if (j > i && d <= r.duplicateEpsilon)
                r.duplicatePairs.push_back({seq.cues[i].number,
                                            seq.cues[j].number});
        }
    }
    std::vector<std::size_t> repIndex;  // cue index of each representative
    std::vector<std::vector<std::size_t>> members;
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t chosen = members.size();
        double chosenD = std::numeric_limits<double>::max();
        for (std::size_t c = 0; c < members.size(); ++c) {
            const double d = dist(i, repIndex[c]);
            if (d <= thr) { chosen = c; break; }  // first fit, stored order
            if (d < chosenD) { chosenD = d; }
        }
        if (chosen == members.size()) {
            if (maxClusters > 0 && members.size() >= maxClusters && !members.empty()) {
                // Cap reached: nearest representative instead of a new one.
                chosen = 0;
                double bd = std::numeric_limits<double>::max();
                for (std::size_t c = 0; c < members.size(); ++c) {
                    const double d = dist(i, repIndex[c]);
                    if (d < bd) { bd = d; chosen = c; }
                }
            } else {
                repIndex.push_back(i);
                members.push_back({});
                chosen = members.size() - 1;
            }
        }
        members[chosen].push_back(i);
    }
    for (std::size_t c = 0; c < members.size(); ++c) {
        LookCluster lc;
        lc.representative = seq.cues[repIndex[c]].number;
        double distSum = 0.0, intenSum = 0.0;
        for (std::size_t m : members[c]) {
            lc.members.push_back(seq.cues[m].number);
            const double d = dist(m, repIndex[c]);
            lc.maxDistance = std::max(lc.maxDistance, d);
            distSum += d;
            for (const auto& [k, v] : settled[m]) {
                (void)k;
                if (v.cls == AttrClass::Intensity) intenSum += clamp01(v.value);
            }
        }
        lc.meanDistance = distSum / static_cast<double>(members[c].size());
        lc.meanIntensity = intenSum / static_cast<double>(members[c].size());
        if (lc.members.size() == 1) r.singletons.push_back(lc.representative);
        r.clusters.push_back(std::move(lc));
    }
    return r;
}

std::string LookReport::describe() const {
    return std::to_string(clusters.size()) + " look clusters, " +
           std::to_string(duplicatePairs.size()) + " duplicate pairs, " +
           std::to_string(singletons.size()) + " singletons";
}

// ------------------------------------------------------- timecode drift fit
namespace {
struct LineFit {
    bool ok = false;
    double offset = 0.0, rate = 1.0;
};
LineFit weightedLine(const std::vector<TcObservation>& obs,
                     const std::vector<std::size_t>& idx) {
    double sw = 0, sx = 0, sy = 0;
    for (std::size_t i : idx) {
        sw += obs[i].weight;
        sx += obs[i].weight * obs[i].expectedTc;
        sy += obs[i].weight * obs[i].observedWall;
    }
    if (sw <= 0) return {};
    const double mx = sx / sw, my = sy / sw;
    double sxx = 0, sxy = 0;
    for (std::size_t i : idx) {
        const double dx = obs[i].expectedTc - mx;
        sxx += obs[i].weight * dx * dx;
        sxy += obs[i].weight * dx * (obs[i].observedWall - my);
    }
    if (sxx <= 1e-12) return {};
    LineFit f;
    f.ok = true;
    f.rate = sxy / sxx;
    f.offset = my - f.rate * mx;
    return f;
}
}  // namespace

DriftFit fitTimecodeDrift(const std::vector<TcObservation>& observations,
                          double outlierFloorSec) {
    DriftFit r;
    std::vector<std::size_t> idx;
    for (std::size_t i = 0; i < observations.size(); ++i) {
        const TcObservation& o = observations[i];
        if (!finite(o.expectedTc) || !finite(o.observedWall) ||
            !finite(o.weight) || o.weight <= 0.0) {
            ++r.dropped;
            continue;
        }
        idx.push_back(i);
    }
    if (idx.size() < 2) {
        r.error = "need at least two usable observations";
        return r;
    }
    LineFit fit = weightedLine(observations, idx);
    if (!fit.ok) {
        r.error = "observations have no timecode spread to fit a rate";
        return r;
    }
    auto residualsOf = [&](const LineFit& f,
                           const std::vector<std::size_t>& ids) {
        std::vector<double> res;
        for (std::size_t i : ids)
            res.push_back(observations[i].observedWall -
                          (f.offset + f.rate * observations[i].expectedTc));
        return res;
    };
    auto rmsOf = [](const std::vector<double>& res) {
        double s = 0;
        for (double v : res) s += v * v;
        return res.empty() ? 0.0 : std::sqrt(s / static_cast<double>(res.size()));
    };
    std::vector<double> res = residualsOf(fit, idx);
    const double limit = std::max(3.0 * rmsOf(res), std::max(0.0, outlierFloorSec));
    std::vector<std::size_t> keep, out;
    for (std::size_t j = 0; j < idx.size(); ++j)
        (std::abs(res[j]) > limit ? out : keep).push_back(idx[j]);
    if (!out.empty() && keep.size() >= 2) {
        LineFit refit = weightedLine(observations, keep);
        if (refit.ok && finite(refit.rate) && refit.rate > 0.0) {
            fit = refit;
            idx = keep;
            r.outliers = out;
            res = residualsOf(fit, idx);
            r.warnings.push_back(std::to_string(out.size()) +
                                 " outlier observations rejected and refit");
        } else {
            r.warnings.push_back("outliers present but refit impossible; "
                                 "keeping the full fit");
        }
    }
    if (!finite(fit.rate) || fit.rate <= 0.0 || !finite(fit.offset)) {
        r.error = "fit produced a non-positive rate (clock running backwards?)";
        return r;
    }
    r.valid = true;
    r.offsetSec = fit.offset;
    r.rate = fit.rate;
    r.driftPpm = (fit.rate - 1.0) * 1e6;
    r.residuals = res;
    r.rmsResidual = rmsOf(res);
    for (double v : res) r.maxResidual = std::max(r.maxResidual, std::abs(v));
    r.used = idx.size();
    if (std::abs(r.driftPpm) > 1000.0)
        r.warnings.push_back("drift over 1000 ppm: check the timecode source");
    if (std::abs(r.offsetSec) > 1.0)
        r.warnings.push_back("offset over 1s: check the timecode start point");
    if (r.dropped)
        r.warnings.push_back(std::to_string(r.dropped) +
                             " unusable observations dropped");
    return r;
}

std::string DriftFit::describe() const {
    if (!valid) return "timecode drift fit invalid: " + error;
    return "wall = " + fmt(offsetSec) + " + " + fmt(rate) + " * tc (drift " +
           fmt(driftPpm) + " ppm, rms residual " + fmt(rmsResidual) + "s, " +
           std::to_string(used) + " observations, " +
           std::to_string(outliers.size()) + " outliers)";
}

// ------------------------------------------------------------ musical snap
SnapPlan snapToGrid(const Sequence& seq, const SnapOptions& opts) {
    SnapPlan plan;
    if (!finite(opts.bpm) || opts.bpm <= 0.0) {
        plan.error = "bpm must be > 0";
        return plan;
    }
    if (!finite(opts.division) || opts.division <= 0.0) {
        plan.error = "division must be > 0";
        return plan;
    }
    if (!finite(opts.phaseSec) || !finite(opts.maxShiftSec) ||
        opts.maxShiftSec < 0.0) {
        plan.error = "phase/maxShift must be finite, maxShift >= 0";
        return plan;
    }
    double swing = opts.swing;
    if (!finite(swing) || swing < 0.0 || swing > 0.75) {
        swing = finite(swing) ? std::clamp(swing, 0.0, 0.75) : 0.0;
        plan.warnings.push_back("swing clamped to 0..0.75");
    }
    const double step = 60.0 / opts.bpm / opts.division;
    plan.stepSeconds = step;
    plan.sequence = seq;

    auto snapDuration = [&](double v) {
        return std::max(0.0, std::round(v / step)) * step;
    };
    auto snapAbsolute = [&](double t) {
        const double k0 = std::round((t - opts.phaseSec) / step);
        double best = t, bestD = std::numeric_limits<double>::max();
        for (double dk : {-1.0, 0.0, 1.0}) {
            const double k = k0 + dk;
            const bool odd = std::fmod(std::abs(k), 2.0) == 1.0;
            const double cand = opts.phaseSec + k * step +
                                (odd ? swing * step : 0.0);
            const double d = std::abs(cand - t);
            if (d < bestD - 1e-12) { bestD = d; best = cand; }
        }
        return best;
    };
    auto apply = [&](double cueNumber, const std::string& field, double& slot,
                     bool absolute) {
        if (!finite(slot) || slot < 0.0) { ++plan.skipped; return; }
        const double cand = absolute ? snapAbsolute(slot) : snapDuration(slot);
        const double shift = std::abs(cand - slot);
        if (shift > opts.maxShiftSec + 1e-12) { ++plan.skipped; return; }
        if (shift <= 1e-12) return;
        plan.changes.push_back({cueNumber, field, slot, cand});
        plan.maxShift = std::max(plan.maxShift, shift);
        plan.totalShift += shift;
        slot = cand;
    };

    double prevTc = -std::numeric_limits<double>::infinity();
    for (Cue& cue : plan.sequence.cues) {
        if (opts.snapFades) {
            apply(cue.number, "fadeIn", cue.timing.fadeIn, false);
            apply(cue.number, "fadeOut", cue.timing.fadeOut, false);
        }
        if (opts.snapDelays) {
            apply(cue.number, "delayIn", cue.timing.delayIn, false);
            apply(cue.number, "delayOut", cue.timing.delayOut, false);
        }
        for (auto& [cls, ct] : cue.timing.perClass) {
            const std::string p = std::string(pb::toString(cls)) + ".";
            if (opts.snapFades) {
                if (ct.fadeIn) apply(cue.number, p + "fadeIn", *ct.fadeIn, false);
                if (ct.fadeOut) apply(cue.number, p + "fadeOut", *ct.fadeOut, false);
            }
            if (opts.snapDelays) {
                if (ct.delayIn) apply(cue.number, p + "delayIn", *ct.delayIn, false);
                if (ct.delayOut)
                    apply(cue.number, p + "delayOut", *ct.delayOut, false);
            }
        }
        if (opts.snapFollow && cue.timing.followTime >= 0.0)
            apply(cue.number, "follow", cue.timing.followTime, false);
        if (cue.timing.trigger == pb::TriggerMode::Timecode &&
            cue.timing.timecodeSec >= 0.0) {
            if (opts.snapTimecode) {
                const double before = cue.timing.timecodeSec;
                const double cand = snapAbsolute(before);
                const double shift = std::abs(cand - before);
                if (cand < 0.0 || cand < prevTc - 1e-9 ||
                    shift > opts.maxShiftSec + 1e-12) {
                    ++plan.skipped;
                    if (cand < prevTc - 1e-9)
                        plan.warnings.push_back(
                            "cue " + fmt(cue.number) +
                            " timecode not snapped: would break cue order");
                } else if (shift > 1e-12) {
                    plan.changes.push_back(
                        {cue.number, "timecode", before, cand});
                    plan.maxShift = std::max(plan.maxShift, shift);
                    plan.totalShift += shift;
                    cue.timing.timecodeSec = cand;
                }
            }
            prevTc = cue.timing.timecodeSec;
        }
    }
    if (plan.skipped)
        plan.warnings.push_back(std::to_string(plan.skipped) +
                                " fields left unsnapped (shift budget / order)");
    plan.valid = true;
    return plan;
}

std::string SnapPlan::describe() const {
    if (!valid) return "grid snap invalid: " + error;
    return "grid snap step " + fmt(stepSeconds) + "s: " +
           std::to_string(changes.size()) + " changes, max shift " +
           fmt(maxShift) + "s, " + std::to_string(skipped) + " skipped";
}

}  // namespace lumen::play8
