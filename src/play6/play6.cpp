// LUMEN play6 implementation. Pure analysis/planning over playback2
// types; no engine mutation, no output path. See play6.hpp.
#include "lumen/play6/play6.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <utility>

namespace lumen::play6 {
namespace {

bool finite(double v) { return std::isfinite(v); }
double clamp01(double v) { return finite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; }
double nonNeg(double v) { return finite(v) ? std::max(0.0, v) : 0.0; }

std::string fmt(const char* pattern, double a) {
    char buf[160];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}
std::string cueTag(double n) { return fmt("cue %.3g", n); }

// Longest delay+fade over cue level and per-class overrides (in side).
double settleIn(const Cue& cue) {
    double s = nonNeg(cue.timing.delayIn) + nonNeg(cue.timing.fadeIn);
    for (const auto& [cls, ct] : cue.timing.perClass) {
        (void)cls;
        const double d = ct.delayIn ? nonNeg(*ct.delayIn)
                                    : nonNeg(cue.timing.delayIn);
        const double f = ct.fadeIn ? nonNeg(*ct.fadeIn)
                                   : nonNeg(cue.timing.fadeIn);
        s = std::max(s, d + f);
    }
    return s;
}

bool mapsEqual(const ValueMap& a, const ValueMap& b, double eps) {
    std::set<ParamId> keys;
    for (const auto& [k, v] : a) { (void)v; keys.insert(k); }
    for (const auto& [k, v] : b) { (void)v; keys.insert(k); }
    for (ParamId k : keys) {
        auto ia = a.find(k), ib = b.find(k);
        if (ia == a.end() || ib == b.end()) return false;
        if (std::abs(ia->second.value - ib->second.value) > eps) return false;
    }
    return true;
}

}  // namespace

// ------------------------------------------------------------------ audit
int AuditReport::count(AuditCode code) const {
    int n = 0;
    for (const auto& f : findings)
        if (f.code == code) ++n;
    return n;
}

std::string AuditReport::describe() const {
    std::string out = "audit score " + std::to_string(score) + ": " +
                      std::to_string(errors) + " errors, " +
                      std::to_string(warnings) + " warnings, " +
                      std::to_string(infos) + " infos";
    for (const auto& f : findings) {
        out += "\n  [";
        out += f.severity == Severity::Error    ? "error"
               : f.severity == Severity::Warning ? "warn"
                                                 : "info";
        out += "] " + f.message;
    }
    return out;
}

AuditReport auditSequence(const Sequence& seq, const AuditOptions& opts) {
    AuditReport rep;
    auto add = [&](Severity sev, AuditCode code,
                   std::optional<double> cue, std::optional<ParamId> param,
                   std::string msg) {
        rep.findings.push_back({sev, code, cue, param, std::move(msg)});
    };

    if (seq.cues.empty()) {
        add(Severity::Warning, AuditCode::EmptySequence, std::nullopt,
            std::nullopt, "sequence has no cues");
    }

    ValueMap settledNow;
    std::set<double> seenNumbers;
    std::set<std::string> seenNames;
    std::optional<double> prevNumber, prevTimecode;
    ValueMap prevSettled;
    int followRun = 0;
    double followRunStart = 0.0;

    for (std::size_t i = 0; i < seq.cues.size(); ++i) {
        const Cue& cue = seq.cues[i];
        const std::string tag = cueTag(cue.number);

        if (!finite(cue.number) || cue.number <= 0.0)
            add(Severity::Error, AuditCode::NonPositiveCueNumber, cue.number,
                std::nullopt, tag + ": cue number must be > 0");
        if (!seenNumbers.insert(cue.number).second)
            add(Severity::Error, AuditCode::DuplicateCueNumber, cue.number,
                std::nullopt, tag + ": duplicate cue number");
        if (prevNumber && cue.number < *prevNumber)
            add(Severity::Warning, AuditCode::UnsortedCues, cue.number,
                std::nullopt, tag + ": cues stored out of number order");
        prevNumber = cue.number;

        if (cue.name.empty()) {
            add(opts.requireNames ? Severity::Warning : Severity::Info,
                AuditCode::MissingName, cue.number, std::nullopt,
                tag + ": no name");
        } else if (!seenNames.insert(cue.name).second) {
            add(Severity::Info, AuditCode::DuplicateName, cue.number,
                std::nullopt, tag + ": duplicate name '" + cue.name + "'");
        }

        if (cue.values.empty()) {
            if (cue.block)
                add(Severity::Warning, AuditCode::BlockWithoutValues,
                    cue.number, std::nullopt,
                    tag + ": block cue stores nothing (clears tracking)");
            else
                add(Severity::Info, AuditCode::EmptyCue, cue.number,
                    std::nullopt, tag + ": stores no values");
        }

        for (const auto& [param, v] : cue.values) {
            if (!finite(v.value) || v.value < 0.0 || v.value > 1.0)
                add(Severity::Error, AuditCode::ValueOutOfRange, cue.number,
                    param,
                    tag + ": param " + std::to_string(param) +
                        " value outside 0..1");
        }

        auto checkTiming = [&](double v, const char* what) {
            if (!finite(v) || v < 0.0)
                add(Severity::Error, AuditCode::NegativeTiming, cue.number,
                    std::nullopt,
                    tag + ": " + what + " is negative or non-finite");
        };
        checkTiming(cue.timing.delayIn, "delayIn");
        checkTiming(cue.timing.fadeIn, "fadeIn");
        checkTiming(cue.timing.delayOut, "delayOut");
        checkTiming(cue.timing.fadeOut, "fadeOut");
        for (const auto& [cls, ct] : cue.timing.perClass) {
            (void)cls;
            if (ct.delayIn) checkTiming(*ct.delayIn, "per-class delayIn");
            if (ct.fadeIn) checkTiming(*ct.fadeIn, "per-class fadeIn");
            if (ct.delayOut) checkTiming(*ct.delayOut, "per-class delayOut");
            if (ct.fadeOut) checkTiming(*ct.fadeOut, "per-class fadeOut");
        }

        if (cue.timing.trigger == pb::TriggerMode::Follow) {
            if (!finite(cue.timing.followTime) || cue.timing.followTime < 0.0)
                add(Severity::Error, AuditCode::FollowWithoutTime, cue.number,
                    std::nullopt,
                    tag + ": follow trigger without a follow time");
            if (followRun == 0) followRunStart = cue.number;
            ++followRun;
        } else {
            if (followRun > opts.followChainWarn)
                add(Severity::Warning, AuditCode::LongFollowChain,
                    followRunStart, std::nullopt,
                    cueTag(followRunStart) + ": " +
                        std::to_string(followRun) +
                        " consecutive follow cues (operator never gets a GO)");
            followRun = 0;
        }

        if (cue.timing.trigger == pb::TriggerMode::Timecode) {
            if (!finite(cue.timing.timecodeSec) || cue.timing.timecodeSec < 0.0) {
                add(Severity::Error, AuditCode::TimecodeWithoutTime,
                    cue.number, std::nullopt,
                    tag + ": timecode trigger without a timecode");
            } else {
                if (prevTimecode && cue.timing.timecodeSec < *prevTimecode)
                    add(Severity::Warning, AuditCode::TimecodeOutOfOrder,
                        cue.number, std::nullopt,
                        tag + ": timecode earlier than a previous cue");
                prevTimecode = cue.timing.timecodeSec;
            }
        }

        const double settle = settleIn(cue);
        if (settle > opts.longFadeWarnSec)
            add(Severity::Warning, AuditCode::LongFade, cue.number,
                std::nullopt,
                tag + fmt(": fade settles in %.1fs", settle));

        if (!seq.tracking) {
            settledNow = cue.values;
        } else {
            if (cue.block) settledNow.clear();
            for (const auto& [k, v] : cue.values) settledNow[k] = v;
        }
        const ValueMap& settled = settledNow;
        if (i > 0 && mapsEqual(settled, prevSettled, opts.epsilon))
            add(Severity::Warning, AuditCode::RedundantCue, cue.number,
                std::nullopt,
                tag + ": settled state identical to previous cue");

        // Snap: zero fade-in (cue level and no per-class fade covering
        // the change) with a large settled delta.
        if (nonNeg(cue.timing.fadeIn) == 0.0 && nonNeg(cue.timing.delayIn) == 0.0) {
            std::set<ParamId> keys;
            for (const auto& [k, v] : settled) { (void)v; keys.insert(k); }
            for (const auto& [k, v] : prevSettled) { (void)v; keys.insert(k); }
            for (ParamId k : keys) {
                auto inSettled = settled.find(k);
                const AttrClass cls = inSettled != settled.end()
                                          ? inSettled->second.cls
                                          : prevSettled.at(k).cls;
                auto ct = cue.timing.perClass.find(cls);
                if (ct != cue.timing.perClass.end() && ct->second.fadeIn &&
                    nonNeg(*ct->second.fadeIn) > 0.0)
                    continue;  // this class does fade
                const double from = prevSettled.count(k)
                                        ? prevSettled.at(k).value : 0.0;
                const double to = inSettled != settled.end()
                                      ? inSettled->second.value : 0.0;
                if (std::abs(to - from) >= opts.snapDeltaWarn)
                    add(Severity::Warning, AuditCode::SnapJump, cue.number, k,
                        tag + ": param " + std::to_string(k) +
                            fmt(" snaps by %.2f with no fade",
                                std::abs(to - from)));
            }
        }
        prevSettled = settled;
    }
    if (followRun > opts.followChainWarn)
        add(Severity::Warning, AuditCode::LongFollowChain, followRunStart,
            std::nullopt,
            cueTag(followRunStart) + ": " + std::to_string(followRun) +
                " consecutive follow cues (operator never gets a GO)");

    std::stable_sort(rep.findings.begin(), rep.findings.end(),
                     [](const AuditFinding& a, const AuditFinding& b) {
                         return static_cast<int>(a.severity) >
                                static_cast<int>(b.severity);
                     });
    for (const auto& f : rep.findings) {
        if (f.severity == Severity::Error) ++rep.errors;
        else if (f.severity == Severity::Warning) ++rep.warnings;
        else ++rep.infos;
    }
    rep.score = std::clamp(100 - 25 * rep.errors - 5 * rep.warnings - rep.infos,
                           0, 100);
    return rep;
}

// ------------------------------------------------------- transition sampler
std::string TransitionReport::describe() const {
    if (!valid) return "transition: invalid indices";
    std::string out = "transition " +
                      (fromCue ? cueTag(*fromCue) : std::string("blackout")) +
                      " -> " + cueTag(toCue.value_or(0)) +
                      fmt(" over %.2fs", durationSec) +
                      fmt(", peak velocity %.2f/s", peakVelocity) +
                      fmt(", dip ratio %.2f", dipRatio) + ", " +
                      std::to_string(snapParams) + " snap, " +
                      std::to_string(visibleMoves) + " visible moves, " +
                      std::to_string(darkMoves) + " dark moves";
    for (const auto& w : warnings) out += "\n  warn: " + w;
    return out;
}

TransitionReport sampleTransition(const Sequence& seq, long fromIndex,
                                  long toIndex,
                                  const TrajectoryOptions& opts) {
    TransitionReport rep;
    const long n = static_cast<long>(seq.cues.size());
    if (toIndex < 0 || toIndex >= n || fromIndex < -1 || fromIndex >= n)
        return rep;
    rep.valid = true;
    const Cue& cue = seq.cues[static_cast<std::size_t>(toIndex)];
    rep.toCue = cue.number;
    if (fromIndex >= 0)
        rep.fromCue = seq.cues[static_cast<std::size_t>(fromIndex)].number;

    const ValueMap from = fromIndex >= 0
                              ? seq.trackedValues(
                                    static_cast<std::size_t>(fromIndex))
                              : ValueMap{};
    const ValueMap to = seq.trackedValues(static_cast<std::size_t>(toIndex));

    struct Leg {
        ParamId param;
        AttrClass cls;
        double fromV, toV, delay, fade;
        pb::Curve curve;
        bool changed;
    };
    std::vector<Leg> legs;
    std::set<ParamId> keys;
    for (const auto& [k, v] : from) { (void)v; keys.insert(k); }
    for (const auto& [k, v] : to) { (void)v; keys.insert(k); }
    for (ParamId k : keys) {
        auto fi = from.find(k), ti = to.find(k);
        const AttrClass cls = ti != to.end() ? ti->second.cls : fi->second.cls;
        const double fromV = fi != from.end() ? clamp01(fi->second.value) : 0.0;
        const double toV = ti != to.end() ? clamp01(ti->second.value) : 0.0;
        const bool leaving = ti == to.end();
        double delay = leaving ? nonNeg(cue.timing.delayOut)
                               : nonNeg(cue.timing.delayIn);
        double fade = leaving ? nonNeg(cue.timing.fadeOut)
                              : nonNeg(cue.timing.fadeIn);
        pb::Curve curve = leaving ? cue.timing.curveOut : cue.timing.curveIn;
        auto ct = cue.timing.perClass.find(cls);
        if (ct != cue.timing.perClass.end()) {
            if (leaving) {
                if (ct->second.delayOut) delay = nonNeg(*ct->second.delayOut);
                if (ct->second.fadeOut) fade = nonNeg(*ct->second.fadeOut);
                if (ct->second.curveOut) curve = *ct->second.curveOut;
            } else {
                if (ct->second.delayIn) delay = nonNeg(*ct->second.delayIn);
                if (ct->second.fadeIn) fade = nonNeg(*ct->second.fadeIn);
                if (ct->second.curveIn) curve = *ct->second.curveIn;
            }
        }
        const bool changed = std::abs(toV - fromV) > opts.epsilon;
        legs.push_back({k, cls, fromV, toV, delay, fade, curve, changed});
        if (changed) {
            rep.durationSec = std::max(rep.durationSec, delay + fade);
            if (fade == 0.0) ++rep.snapParams;
        }
    }

    auto valueAt = [](const Leg& leg, double t) {
        if (!leg.changed) return leg.toV;
        if (t < leg.delay) return leg.fromV;
        if (leg.fade == 0.0) return leg.toV;
        const double p = std::clamp((t - leg.delay) / leg.fade, 0.0, 1.0);
        return leg.fromV + (leg.toV - leg.fromV) * leg.curve.sample(p);
    };

    const double hz = opts.sampleHz > 0 ? opts.sampleHz : 20.0;
    std::size_t steps = 1;
    if (rep.durationSec > 0) {
        steps = static_cast<std::size_t>(
            std::ceil(rep.durationSec * hz));
        const std::size_t cap = opts.maxSamples > 1 ? opts.maxSamples - 1 : 1;
        steps = std::clamp<std::size_t>(steps, 1, cap);
    }
    for (std::size_t s = 0; s <= steps; ++s) {
        const double t = rep.durationSec * static_cast<double>(s) /
                         static_cast<double>(steps);
        TrajectorySample sample;
        sample.t = t;
        for (const Leg& leg : legs) {
            const double v = valueAt(leg, t);
            sample.values[leg.param] = {v, leg.cls};
            if (leg.cls == AttrClass::Intensity) sample.totalIntensity += v;
            if (leg.changed && leg.fade > 0 && t > leg.delay &&
                t < leg.delay + leg.fade)
                ++sample.movingParams;
        }
        rep.samples.push_back(std::move(sample));
    }

    rep.startIntensity = rep.samples.front().totalIntensity;
    rep.endIntensity = rep.samples.back().totalIntensity;
    rep.minIntensity = rep.startIntensity;
    for (const auto& s : rep.samples)
        rep.minIntensity = std::min(rep.minIntensity, s.totalIntensity);
    const double endpointMin = std::min(rep.startIntensity, rep.endIntensity);
    rep.dipRatio = endpointMin > opts.epsilon
                       ? std::clamp(rep.minIntensity / endpointMin, 0.0, 1.0)
                       : 1.0;

    for (std::size_t s = 1; s < rep.samples.size(); ++s) {
        const double dt = rep.samples[s].t - rep.samples[s - 1].t;
        if (dt <= 0) continue;
        for (const Leg& leg : legs) {
            if (!leg.changed) continue;
            const double dv = std::abs(
                rep.samples[s].values.at(leg.param).value -
                rep.samples[s - 1].values.at(leg.param).value);
            const double vel = dv / dt;
            if (vel > rep.peakVelocity) {
                rep.peakVelocity = vel;
                rep.peakVelocityAtSec = rep.samples[s].t;
                rep.peakVelocityParam = leg.param;
            }
        }
    }

    const bool litDuring =
        std::max(rep.startIntensity, rep.endIntensity) > opts.litThreshold;
    for (const Leg& leg : legs) {
        if (!leg.changed || leg.cls == AttrClass::Intensity) continue;
        if (litDuring) ++rep.visibleMoves;
        else ++rep.darkMoves;
    }

    if (rep.snapParams > 0)
        rep.warnings.push_back(std::to_string(rep.snapParams) +
                               " param(s) snap with no fade");
    if (rep.dipRatio < opts.dipWarnRatio)
        rep.warnings.push_back(fmt("intensity dips to %.0f%% of endpoint "
                                   "level mid-fade",
                                   rep.dipRatio * 100.0));
    if (rep.peakVelocity > opts.peakVelocityWarn)
        rep.warnings.push_back(fmt("peak velocity %.2f/s is very fast",
                                   rep.peakVelocity));
    if (rep.visibleMoves > 0)
        rep.warnings.push_back(std::to_string(rep.visibleMoves) +
                               " non-intensity move(s) while lit");
    return rep;
}

// ------------------------------------------------------------- provenance
std::string ProvenanceReport::describe() const {
    std::string out = "provenance over " + std::to_string(cues.size()) +
                      " cues, max tracked age " +
                      std::to_string(maxAgeCues) + " cues, " +
                      std::to_string(staleAtEnd.size()) + " stale at end";
    for (const auto& w : warnings) out += "\n  warn: " + w;
    return out;
}

ProvenanceReport trackedProvenance(const Sequence& seq,
                                   std::size_t staleAfterCues) {
    ProvenanceReport rep;
    std::map<ParamId, ParamProvenance> current;  // origin tracking
    for (std::size_t i = 0; i < seq.cues.size(); ++i) {
        const Cue& cue = seq.cues[i];
        if (!seq.tracking || cue.block) current.clear();
        for (const auto& [param, v] : cue.values) {
            ParamProvenance p;
            p.param = param;
            p.cls = v.cls;
            p.value = v.value;
            p.originCue = cue.number;
            p.originIndex = i;
            p.storedHere = true;
            current[param] = p;
        }
        CueProvenance cp;
        cp.cueNumber = cue.number;
        for (auto& [param, p] : current) {
            ParamProvenance entry = p;
            entry.ageCues = i - p.originIndex;
            entry.storedHere = cue.values.count(param) > 0;
            rep.maxAgeCues = std::max(rep.maxAgeCues, entry.ageCues);
            cp.entries.push_back(entry);
        }
        rep.cues.push_back(std::move(cp));
    }
    if (!rep.cues.empty()) {
        for (const auto& e : rep.cues.back().entries) {
            if (e.ageCues >= staleAfterCues) {
                rep.staleAtEnd.push_back(e.param);
                rep.warnings.push_back(
                    "param " + std::to_string(e.param) + " untouched since " +
                    cueTag(e.originCue) + " (" +
                    std::to_string(e.ageCues) + " cues ago)");
            }
        }
    }
    return rep;
}

// ------------------------------------------------------ executor shadowing
std::string ShadowReport::describe() const {
    std::string out = "shadowing over " + std::to_string(params.size()) +
                      " params: " + std::to_string(fullyShadowed.size()) +
                      " executor(s) fully shadowed, " +
                      std::to_string(partiallyShadowed.size()) + " partially";
    for (const auto& w : warnings) out += "\n  warn: " + w;
    return out;
}

ShadowReport analyzeShadowing(
    const std::vector<ExecutorAssignment>& assignments) {
    ShadowReport rep;
    struct Contrib {
        int index;
        int priority;
        double scaled;  // master-scaled intensity, raw otherwise
        double raw;
        long assertion;
        AttrClass cls;
    };
    std::map<ParamId, std::vector<Contrib>> byParam;
    std::vector<int> contributed(assignments.size(), 0);
    std::vector<int> won(assignments.size(), 0);

    for (std::size_t i = 0; i < assignments.size(); ++i) {
        const auto& a = assignments[i];
        if (!a.enabled) continue;
        if (a.cueIndex < 0 ||
            a.cueIndex >= static_cast<long>(a.sequence.cues.size()))
            continue;
        ValueMap settled =
            a.sequence.trackedValues(static_cast<std::size_t>(a.cueIndex));
        for (const auto& [param, v] : settled) {
            const double raw = clamp01(v.value);
            const double scaled = v.cls == AttrClass::Intensity
                                      ? raw * clamp01(a.master)
                                      : raw;
            byParam[param].push_back({static_cast<int>(i), a.priority, scaled,
                                      raw, a.assertionOrder, v.cls});
            ++contributed[i];
        }
    }

    for (auto& [param, contribs] : byParam) {
        ParamArbitration arb;
        arb.param = param;
        arb.cls = contribs.front().cls;
        for (const auto& c : contribs) arb.contenders.push_back(c.index);

        int topPriority = contribs.front().priority;
        for (const auto& c : contribs)
            topPriority = std::max(topPriority, c.priority);
        std::vector<const Contrib*> tier;
        for (const auto& c : contribs)
            if (c.priority == topPriority) tier.push_back(&c);

        const Contrib* winner = tier.front();
        if (arb.cls == AttrClass::Intensity) {
            for (const Contrib* c : tier)
                if (c->scaled > winner->scaled) winner = c;
            arb.rule = contribs.size() == 1 ? "only"
                       : tier.size() < contribs.size() && tier.size() == 1
                           ? "priority"
                           : "HTP";
        } else {
            for (const Contrib* c : tier)
                if (c->assertion >= winner->assertion) winner = c;
            arb.rule = contribs.size() == 1 ? "only"
                       : tier.size() < contribs.size() && tier.size() == 1
                           ? "priority"
                           : "LTP";
        }
        arb.winner = winner->index;
        arb.winningValue = winner->scaled;
        ++won[static_cast<std::size_t>(winner->index)];

        for (const auto& c : contribs) {
            if (c.index == winner->index) continue;
            arb.shadowed.push_back(c.index);
            if (winner->scaled == 0.0 && c.priority < topPriority &&
                c.scaled > 0.0)
                arb.blockedByZero = true;
        }
        if (arb.blockedByZero)
            rep.warnings.push_back(
                "param " + std::to_string(param) + ": '" +
                assignments[static_cast<std::size_t>(winner->index)].name +
                "' holds 0 at higher priority, blocking lit lower "
                "executor(s)");
        rep.params[param] = std::move(arb);
    }

    for (std::size_t i = 0; i < assignments.size(); ++i) {
        if (contributed[i] == 0) continue;
        if (won[i] == 0) {
            rep.fullyShadowed.push_back(static_cast<int>(i));
            rep.warnings.push_back("executor '" + assignments[i].name +
                                   "' contributes " +
                                   std::to_string(contributed[i]) +
                                   " param(s) but wins none");
        } else if (won[i] < contributed[i]) {
            rep.partiallyShadowed.push_back(static_cast<int>(i));
        }
    }
    return rep;
}

// ------------------------------------------------------------ duration fit
namespace {

Sequence scaledCopy(const Sequence& seq, double scale, const FitOptions& opts) {
    Sequence out = seq;
    auto scaleTime = [&](double v, bool isFade) {
        double r = nonNeg(v) * scale;
        if (isFade && v > 0 && opts.minFadeSec > 0)
            r = std::max(r, opts.minFadeSec);
        return r;
    };
    for (Cue& cue : out.cues) {
        if (opts.scaleFades) {
            cue.timing.delayIn = scaleTime(cue.timing.delayIn, false);
            cue.timing.fadeIn = scaleTime(cue.timing.fadeIn, true);
            cue.timing.delayOut = scaleTime(cue.timing.delayOut, false);
            cue.timing.fadeOut = scaleTime(cue.timing.fadeOut, true);
            for (auto& [cls, ct] : cue.timing.perClass) {
                (void)cls;
                if (ct.delayIn) ct.delayIn = scaleTime(*ct.delayIn, false);
                if (ct.fadeIn) ct.fadeIn = scaleTime(*ct.fadeIn, true);
                if (ct.delayOut) ct.delayOut = scaleTime(*ct.delayOut, false);
                if (ct.fadeOut) ct.fadeOut = scaleTime(*ct.fadeOut, true);
            }
        }
        if (opts.scaleFollows && cue.timing.followTime >= 0)
            cue.timing.followTime = nonNeg(cue.timing.followTime) * scale;
    }
    return out;
}

}  // namespace

double estimateDurationSec(const Sequence& seq, double manualDwellSec) {
    if (seq.cues.empty()) return 0.0;
    double start = 0.0, settle = 0.0;
    for (std::size_t i = 0; i < seq.cues.size(); ++i) {
        const Cue& cue = seq.cues[i];
        if (i == 0) {
            start = cue.timing.trigger == pb::TriggerMode::Timecode &&
                            cue.timing.timecodeSec >= 0
                        ? cue.timing.timecodeSec
                        : 0.0;
        } else if (cue.timing.trigger == pb::TriggerMode::Timecode &&
                   cue.timing.timecodeSec >= 0) {
            start = std::max(start, cue.timing.timecodeSec);
        } else {
            const Cue& prev = seq.cues[i - 1];
            const double gap =
                prev.timing.trigger == pb::TriggerMode::Follow &&
                        prev.timing.followTime >= 0
                    ? prev.timing.followTime
                    : nonNeg(manualDwellSec);
            start = settle + nonNeg(gap);
        }
        settle = start + settleIn(cue);
    }
    return settle;
}

std::string FitPlan::describe() const {
    std::string out = fmt("fit %.1fs", originalSec) +
                      fmt(" -> target %.1fs", targetSec) +
                      fmt(" at scale %.3f", scale) +
                      fmt(", achieved %.1fs", achievedSec) +
                      (feasible ? " (feasible)" : " (INFEASIBLE)");
    for (const auto& w : warnings) out += "\n  warn: " + w;
    return out;
}

FitPlan fitDuration(const Sequence& seq, double targetSec,
                    const FitOptions& opts) {
    FitPlan plan;
    plan.targetSec = targetSec;
    plan.originalSec = estimateDurationSec(seq, opts.manualDwellSec);
    plan.scaled = seq;

    const double lo = std::max(0.01, std::min(opts.minScale, opts.maxScale));
    const double hi = std::max(lo, std::max(opts.minScale, opts.maxScale));
    auto scaledSettle = [&](const Cue& cue, double scale) {
        auto st = [&](double v, bool isFade) {
            if (!opts.scaleFades) return nonNeg(v);
            double r = nonNeg(v) * scale;
            if (isFade && v > 0 && opts.minFadeSec > 0)
                r = std::max(r, opts.minFadeSec);
            return r;
        };
        double best = st(cue.timing.delayIn, false) +
                      st(cue.timing.fadeIn, true);
        for (const auto& [cls, ct] : cue.timing.perClass) {
            (void)cls;
            const double d = ct.delayIn ? st(*ct.delayIn, false)
                                        : st(cue.timing.delayIn, false);
            const double f = ct.fadeIn ? st(*ct.fadeIn, true)
                                       : st(cue.timing.fadeIn, true);
            best = std::max(best, d + f);
        }
        return best;
    };
    auto durationAt = [&](double scale) {
        const double dwell = opts.scaleDwell
                                 ? nonNeg(opts.manualDwellSec) * scale
                                 : nonNeg(opts.manualDwellSec);
        double start = 0.0, settle = 0.0;
        for (std::size_t i = 0; i < seq.cues.size(); ++i) {
            const Cue& cue = seq.cues[i];
            if (i == 0) {
                start = cue.timing.trigger == pb::TriggerMode::Timecode &&
                                cue.timing.timecodeSec >= 0
                            ? cue.timing.timecodeSec
                            : 0.0;
            } else if (cue.timing.trigger == pb::TriggerMode::Timecode &&
                       cue.timing.timecodeSec >= 0) {
                start = std::max(start, cue.timing.timecodeSec);
            } else {
                const Cue& prev = seq.cues[i - 1];
                double gap = dwell;
                if (prev.timing.trigger == pb::TriggerMode::Follow &&
                    prev.timing.followTime >= 0)
                    gap = nonNeg(prev.timing.followTime) *
                          (opts.scaleFollows ? scale : 1.0);
                start = settle + gap;
            }
            settle = start + scaledSettle(cue, scale);
        }
        return settle;
    };

    if (seq.cues.empty() || !finite(targetSec) || targetSec <= 0) {
        plan.warnings.push_back(seq.cues.empty()
                                    ? "empty sequence cannot be fitted"
                                    : "target duration must be > 0");
        plan.achievedSec = plan.originalSec;
        return plan;
    }
    bool hasTimecode = false;
    for (const Cue& c : seq.cues)
        if (c.timing.trigger == pb::TriggerMode::Timecode) hasTimecode = true;
    if (hasTimecode)
        plan.warnings.push_back(
            "timecode cues are fixed anchors and do not scale");

    const double atLo = durationAt(lo), atHi = durationAt(hi);
    double scale;
    if (targetSec <= atLo) {
        scale = lo;
    } else if (targetSec >= atHi) {
        scale = hi;
    } else {
        double a = lo, b = hi;
        for (int it = 0; it < 60; ++it) {
            const double mid = 0.5 * (a + b);
            if (durationAt(mid) < targetSec) a = mid;
            else b = mid;
        }
        scale = 0.5 * (a + b);
    }
    plan.scale = scale;
    plan.scaled = scaledCopy(seq, scale, opts);
    plan.achievedSec = durationAt(scale);
    const double tol = std::max(0.05, 0.01 * targetSec);
    plan.feasible = std::abs(plan.achievedSec - targetSec) <= tol;
    if (!plan.feasible)
        plan.warnings.push_back(
            fmt("target unreachable within scale bounds; closest is %.1fs",
                plan.achievedSec));
    if (opts.minFadeSec > 0 && scale < 1.0)
        plan.warnings.push_back(
            fmt("min fade floor %.2fs applied to scaled fades",
                opts.minFadeSec));
    return plan;
}

// --------------------------------------------------------- tracking cleanup
std::string CleanupResult::describe() const {
    std::string out = "cleanup: removed " + std::to_string(removedValues) +
                      " redundant value(s), snapped " +
                      std::to_string(snappedValues) + ", dropped " +
                      std::to_string(removedCues) + " cue(s), settled states " +
                      (verified ? "verified preserved" : "NOT verified");
    for (const auto& n : notes) out += "\n  " + n;
    return out;
}

CleanupResult cleanupTracking(const Sequence& seq,
                              const CleanupOptions& opts) {
    CleanupResult res;
    res.sequence = seq;
    const double snap = std::clamp(opts.snapThreshold, 0.0, 0.5);

    ValueMap trackedBefore;
    std::vector<Cue> kept;
    for (const Cue& orig : seq.cues) {
        Cue cue = orig;
        if (!seq.tracking || cue.block) trackedBefore.clear();

        if (snap > 0) {
            for (auto& [param, v] : cue.values) {
                if (finite(v.value) && v.value > 0.0 && v.value <= snap) {
                    v.value = 0.0;
                    ++res.snappedValues;
                    res.notes.push_back(cueTag(cue.number) + ": param " +
                                        std::to_string(param) +
                                        " snapped to 0");
                } else if (finite(v.value) && v.value < 1.0 &&
                           v.value >= 1.0 - snap) {
                    v.value = 1.0;
                    ++res.snappedValues;
                    res.notes.push_back(cueTag(cue.number) + ": param " +
                                        std::to_string(param) +
                                        " snapped to 1");
                }
            }
        }

        if (opts.removeRedundant && seq.tracking && !cue.block) {
            for (auto it = cue.values.begin(); it != cue.values.end();) {
                auto before = trackedBefore.find(it->first);
                if (before != trackedBefore.end() &&
                    before->second.cls == it->second.cls &&
                    std::abs(before->second.value - it->second.value) <=
                        opts.epsilon) {
                    res.notes.push_back(cueTag(cue.number) + ": param " +
                                        std::to_string(it->first) +
                                        " restates tracked value, removed");
                    it = cue.values.erase(it);
                    ++res.removedValues;
                } else {
                    ++it;
                }
            }
        }

        // Advance tracked state with the cleaned cue.
        if (seq.tracking) {
            for (const auto& [param, v] : cue.values) trackedBefore[param] = v;
        }

        const bool droppable =
            opts.dropEmptyCues && cue.values.empty() && !cue.block &&
            cue.timing.trigger == pb::TriggerMode::Go;
        if (droppable) {
            ++res.removedCues;
            res.notes.push_back(cueTag(cue.number) +
                                ": empty cue dropped");
        } else {
            kept.push_back(std::move(cue));
        }
    }
    res.sequence.cues = std::move(kept);

    // Verify: every surviving cue's settled state matches the original
    // cue of the same number within tolerance (incremental, O(n)).
    const double tol = std::max(opts.epsilon, snap);
    std::map<double, ValueMap> originalSettled;
    {
        ValueMap cur;
        for (const Cue& cue : seq.cues) {
            if (!seq.tracking) {
                cur = cue.values;
            } else {
                if (cue.block) cur.clear();
                for (const auto& [k, v] : cue.values) cur[k] = v;
            }
            originalSettled.emplace(cue.number, cur);  // first wins
        }
    }
    res.verified = true;
    {
        ValueMap cur;
        for (const Cue& cue : res.sequence.cues) {
            if (!res.sequence.tracking) {
                cur = cue.values;
            } else {
                if (cue.block) cur.clear();
                for (const auto& [k, v] : cue.values) cur[k] = v;
            }
            auto it = originalSettled.find(cue.number);
            if (it == originalSettled.end() ||
                !mapsEqual(cur, it->second, tol)) {
                res.verified = false;
                break;
            }
        }
    }
    if (!seq.tracking && opts.removeRedundant)
        res.notes.push_back(
            "cue-only sequence: redundancy removal skipped (values must "
            "restate)");
    return res;
}

}  // namespace lumen::play6
