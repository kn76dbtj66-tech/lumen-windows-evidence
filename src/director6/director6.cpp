#include "lumen/director6/director6.hpp"
#include <algorithm>
#include <sstream>

namespace lumen::director6 {

bool Director6Config::valid(std::string* err) const {
    if (!director5.valid(err)) return false;
    if (!robust.valid(err)) return false;
    if (!motif.valid(err)) return false;
    if (!forecast.valid(err)) return false;
    if (auditCapacity < 1 || auditCapacity > 1000000) {
        if (err) *err = "audit_capacity_range";
        return false;
    }
    return true;
}

Director6::Director6(Director6Config cfg)
    : cfg_(cfg.valid() ? cfg : Director6Config{}),
      dir5_(cfg_.director5),
      monitor_(cfg_.robust),
      motif_(cfg_.motif),
      audit_(cfg_.auditCapacity) {}

void Director6::reset() {
    dir5_.reset();
    monitor_.reset();
    motif_.clear();
    audit_.clear();
    lastGranted_.reset();
}

Preview6 Director6::preview(const d2::Situation& s, const d3::Signals3& sig,
                            const d2::TasteProfile& taste,
                            const d2::OperatorState& op, std::int64_t nowMs,
                            double songProgress, double showProgress,
                            const d5::SpatialInput& spatial) {
    Preview6 out;
    out.base = dir5_.preview(s, sig, taste, op, nowMs, songProgress,
                             showProgress, spatial);
    const d3::Situation19 kind = out.base.base.base.kind;
    const d2::Intent& granted5 = out.base.finalIntent;

    out.health = monitor_.observe(s, sig, nowMs);
    for (auto& c : out.health.codes) out.codes.push_back(c);

    GuardedRobust robust = applyRobustness(granted5, kind, out.health,
                                           cfg_.robust);
    for (auto& c : robust.codes) out.codes.push_back(c);

    if (cfg_.enableMotif) {
        out.motif = applyMotif(robust.intent, kind, motif_, nowMs, cfg_.motif);
    } else {
        out.motif.intent = robust.intent;
        out.motif.codes.push_back("motif:disabled");
    }
    for (auto& c : out.motif.codes) out.codes.push_back(c);
    out.finalIntent = out.motif.intent;

    // Final tighten-only clamp vs director5 (defence in depth).
    // Emergency is exempt only in the sense that every stage already
    // passed it through; the clamp itself can only lower values, and
    // house-full emergency values equal director5's, so it is a no-op.
    out.finalIntent.intensity =
        std::min(out.finalIntent.intensity, granted5.intensity);
    out.finalIntent.strobeHz =
        std::min(out.finalIntent.strobeHz, granted5.strobeHz);
    out.finalIntent.movementSpeed =
        std::min(out.finalIntent.movementSpeed, granted5.movementSpeed);
    out.finalIntent.movementAmplitude = std::min(
        out.finalIntent.movementAmplitude, granted5.movementAmplitude);
    for (const char* z : {d2::kZoneAudience, d2::kZoneHouse}) {
        auto it = out.finalIntent.zoneWeights.find(z);
        if (it != out.finalIntent.zoneWeights.end())
            it->second = std::min(it->second, granted5.zoneWeight(z, 0));
    }
    out.finalIntent.normalize();

    if (out.grantedVirtual()) {
        lastGranted_ = out.finalIntent;
        if (kind != d3::Situation19::Emergency &&
            out.finalIntent.intensity > 0)
            motif_.record(out.finalIntent, kind, nowMs);
    }

    AuditRecord rec = audit_.append(
        nowMs, d3::toString(kind),
        d4::toString(out.base.base.decision.outcome),
        d5::toString(out.base.chosenKind), out.finalIntent.intensity,
        out.finalIntent.strobeHz, out.codes);
    out.auditSeq = rec.seq;

    std::ostringstream os;
    os << "director6 health " << out.health.score << " (factor "
       << robust.appliedFactor << "), motif repetition "
       << out.motif.repetition << ", audit #" << out.auditSeq << " for "
       << d3::toString(kind) << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

HorizonPlan Director6::planForecast(const std::vector<ForecastStep>& steps,
                                    const d2::TasteProfile& taste) const {
    return planHorizon(steps, cfg_.forecast, cfg_.director5.candidates,
                       cfg_.director5.weights, taste,
                       lastGranted_ ? &*lastGranted_ : nullptr);
}

std::string coverageReport6() {
    return
        "robust: cross-signal conflict/staleness/jitter/flip-flop health "
        "score, tighten-only factor, strobe kill + hold recommendation, "
        "emergency/house never dimmed, speech face floor\n"
        "motif: bounded granted-look memory, theme-hue recall, "
        "anti-photocopy variation, never while strobing or into "
        "saturated red, palette-only\n"
        "forecast: exact DP (Viterbi) horizon over director5 candidates, "
        "discounted expected score - transition/fatigue/repetition, hard "
        "strobe-seconds budget with replan, greedy baseline reported\n"
        "audit: append-only FNV-1a hash-chained decision log, bounded "
        "with visible checkpoint eviction, serialize/parse/verify, "
        "tamper-evident (not cryptography)\n"
        "pipeline: director5 -> robust -> motif -> audit; forecast "
        "advisory only; emergency/blackout passthrough; virtual only, "
        "no output path\n";
}

} // namespace lumen::director6
