#include "lumen/director7/director7.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director7 {

bool Director7Config::valid(std::string* err) const {
    if (!director6.valid(err)) return false;
    if (!consensus.valid(err)) return false;
    if (!budget.valid(err)) return false;
    if (!calibration.valid(err)) return false;
    return true;
}

Director7::Director7(Director7Config cfg)
    : cfg_(cfg.valid() ? cfg : Director7Config{}),
      dir6_(cfg_.director6),
      budget_(cfg_.budget),
      calibration_(cfg_.calibration) {}

void Director7::reset() {
    dir6_.reset();
    budget_.reset();
    lastNowMs_ = -1;
    // Teach calibration intentionally survives a show restart.
}

Preview7 Director7::preview(const d2::Situation& s, const d3::Signals3& sig,
                            const d2::TasteProfile& taste,
                            const d2::OperatorState& op, std::int64_t nowMs,
                            double songProgress, double showProgress,
                            const d5::SpatialInput& spatial,
                            const Input7& input) {
    Preview7 out;
    out.base = dir6_.preview(s, sig, taste, op, nowMs, songProgress,
                             showProgress, spatial);
    const d3::Situation19 kind = out.base.base.base.base.kind;
    const d2::Intent& granted6 = out.base.finalIntent;
    d2::Intent cur = granted6;

    // Budget dt: explicit hold wins; else elapsed since previous tick.
    double dtSec = 0;
    if (std::isfinite(input.holdSec) && input.holdSec >= 0) {
        dtSec = input.holdSec;
    } else {
        if (input.holdSec >= 0)  // NaN hold: labelled, falls back
            out.codes.push_back("director7:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enableConsensus) {
        out.consensus =
            evaluateConsensus(input.votes, nowMs, cfg_.consensus);
        for (auto& c : out.consensus.codes) out.codes.push_back(c);
        GuardedConsensus g =
            applyConsensus(cur, kind, out.consensus, cfg_.consensus);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("consensus:disabled");
    }

    out.calibration = calibration_.capFor(kind, nowMs);
    if (cfg_.enableCalibration) {
        GuardedCalibration g =
            applyCalibration(cur, kind, out.calibration, cfg_.calibration);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("calibration:disabled");
    }

    if (cfg_.enableBudget) {
        GuardedBudget g = budget_.gate(cur, kind, dtSec);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("budget:disabled");
    }

    // Final tighten-only clamp vs director6 (defence in depth; a
    // no-op for emergency/house, which every stage passed through).
    cur.intensity = std::min(cur.intensity, granted6.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted6.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted6.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted6.movementAmplitude);
    for (const char* z : {d2::kZoneAudience, d2::kZoneHouse}) {
        auto it = cur.zoneWeights.find(z);
        if (it != cur.zoneWeights.end())
            it->second = std::min(it->second, granted6.zoneWeight(z, 0));
    }
    cur.normalize();
    out.finalIntent = cur;

    // Debit only looks actually granted to the virtual output; a
    // proposal the operator never saw spends nothing.
    if (cfg_.enableBudget && out.grantedVirtual()) {
        out.budget = budget_.debit(out.finalIntent, kind, dtSec);
        for (auto& c : out.budget.codes) out.codes.push_back(c);
    } else {
        out.budget = budget_.state();
        if (cfg_.enableBudget)
            out.codes.push_back("budget:not_debited_ungranted");
    }

    std::ostringstream os;
    os << "director7 consensus agreement " << out.consensus.agreement
       << " (accepted " << out.consensus.accepted << "), calibration "
       << (out.calibration.active ? "cap active" : "no cap")
       << ", budget worst ratio " << out.budget.worstRatio << " for "
       << d3::toString(kind) << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport7() {
    return
        "consensus: multi-operator votes (approve/cap/veto), any veto "
        "wins, caps by minimum, disagreement tightens with quorum, "
        "stale/invalid/duplicate votes counted and ignored, emergency "
        "and house never dimmed\n"
        "budget: show-long strobe/high-intensity/audience/movement "
        "integration of granted virtual looks, soft ramp before hard "
        "strobe stop, recovery decay optional, serialize/parse; "
        "parametric planning aid, not photosafety certification\n"
        "calibration: per-situation teach verdicts with Beta posterior, "
        "evidence gate and 7-day half-life decay, tighten-only caps, "
        "too-dim recorded as unmet demand never applied as a raise\n"
        "scenario: seeded deterministic show generator + trace "
        "invariant audit (tighten-only, emergency/house, calm strobe, "
        "red strobe, monotonic time, strobe ceiling); synthetic only\n"
        "pipeline: director6 -> consensus -> calibration -> budget "
        "gate/debit; emergency/blackout passthrough, house never "
        "dimmed; virtual only, no output path\n";
}

} // namespace lumen::director7
