#include "lumen/director9/director9.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director9 {

bool Director9Config::valid(std::string* err) const {
    if (!director8.valid(err)) return false;
    if (!continuity.valid(err)) return false;
    if (!venue.valid(err)) return false;
    if (!energy.valid(err)) return false;
    if (!recovery.valid(err)) return false;
    return true;
}

Director9::Director9(Director9Config cfg)
    : cfg_(cfg.valid() ? cfg : Director9Config{}),
      dir8_(cfg_.director8),
      continuity_(cfg_.continuity),
      energy_(cfg_.energy),
      recovery_(cfg_.recovery) {}

void Director9::reset() {
    dir8_.reset();
    continuity_.reset();
    energy_.reset();
    recovery_.resetNonSevere();  // a severe latch is not reset away
    lastNowMs_ = -1;
    // Venue, plan (tonight's running order) and teach calibration
    // survive, exactly as director8 keeps its plan.
}

Preview9 Director9::preview(const d2::Situation& s,
                            const d3::Signals3& sig,
                            const d2::TasteProfile& taste,
                            const d2::OperatorState& op,
                            std::int64_t nowMs, double songProgress,
                            double showProgress,
                            const d5::SpatialInput& spatial,
                            const Input9& input) {
    Preview9 out;
    out.base = dir8_.preview(s, sig, taste, op, nowMs, songProgress,
                             showProgress, spatial, input.input8);
    const d3::Situation19 kind = out.base.base.base.base.base.base.kind;
    const d2::Intent& granted8 = out.base.finalIntent;
    d2::Intent cur = granted8;

    // Energy dt mirrors director8's fatigue dt derivation.
    double dtSec = 0;
    const double hold = input.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director9:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    // Disturbance reports/clears land before the gate, so the tick
    // that reports an incident is already a calm tick.
    if (cfg_.enableRecovery) {
        if (input.disturbance != Disturbance::None)
            for (auto& c : recovery_.report(input.disturbance, nowMs))
                out.codes.push_back(c);
        if (input.clearRecovery) {
            std::vector<std::string> codes;
            recovery_.clear(nowMs, input.operatorConfirmed, &codes);
            for (auto& c : codes) out.codes.push_back(c);
        }
    }

    VenueConfig venueCfg = cfg_.venue;
    if (input.venueOverride) venueCfg.venue = input.venue;
    if (cfg_.enableVenue) {
        out.venue = applyVenue(cur, kind, venueCfg);
        cur = out.venue.intent;
        for (auto& c : out.venue.codes) out.codes.push_back(c);
    } else {
        out.venue.intent = cur;
        out.venue.caps = effectiveCaps(venueCfg);
        out.codes.push_back("venue:disabled");
    }

    if (cfg_.enableContinuity) {
        ContinuityGuard::Guarded g = continuity_.gate(cur, kind);
        cur = g.intent;
        out.jump = g.report;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("continuity:disabled");
    }

    if (cfg_.enableEnergy) {
        EnergyLedger::Guarded g = energy_.gate(cur, kind);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("energy:disabled");
    }

    if (cfg_.enableRecovery) {
        RecoveryGuard::Guarded g = recovery_.gate(cur, kind, nowMs);
        cur = g.intent;
        out.recovery = g.state;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.recovery = recovery_.state(nowMs);
        out.codes.push_back("recovery:disabled");
    }

    // Final tighten-only clamp vs director8 (defence in depth; a
    // no-op for emergency/house, which every stage passed through).
    // transitionSec is exempt up to the largest floor a stage set.
    cur.intensity = std::min(cur.intensity, granted8.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted8.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted8.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted8.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted8.saturation);
    cur.contrast = std::min(cur.contrast, granted8.contrast);
    for (const char* z : {d2::kZoneAudience, d2::kZoneHouse}) {
        auto it = cur.zoneWeights.find(z);
        if (it != cur.zoneWeights.end())
            it->second = std::min(it->second, granted8.zoneWeight(z, 0));
    }
    double transitionCap = granted8.transitionSec;
    if (cfg_.enableContinuity)
        transitionCap = std::max(transitionCap,
                                 cfg_.continuity.jumpMinTransitionSec);
    if (cfg_.enableRecovery && out.recovery.active)
        transitionCap = std::max(transitionCap,
                                 cfg_.recovery.minTransitionSec);
    if (cur.transitionSec > transitionCap)
        cur.transitionSec = transitionCap;
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enableContinuity)
            continuity_.observe(out.finalIntent, kind);
        if (cfg_.enableEnergy) {
            out.energy = energy_.observe(out.finalIntent, kind, dtSec);
            for (auto& c : out.energy.codes) out.codes.push_back(c);
        } else {
            out.energy = energy_.state();
        }
    } else {
        out.energy = energy_.state();
        out.codes.push_back("director9:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director9 venue " << toString(venueCfg.venue)
       << ", continuity " << (out.jump.capped ? "capped" : "smooth")
       << ", energy " << out.energy.lastKw << " kW est, recovery "
       << toString(out.recovery.disturbance) << " for "
       << d3::toString(kind) << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport9() {
    return
        "continuity: rise caps vs last granted virtual look "
        "(intensity/saturation/movement/audience), hue-jump "
        "desaturation + fade floor, downward jumps labelled never "
        "raised, emergency/house/blackout never the reference, "
        "serialize/parse\n"
        "venue: parametric profiles (theatre/club/arena/outdoor "
        "day+night/broadcast/intimate) + custom caps by minimum, "
        "broadcast strobe removal, daylight shortfall recorded as "
        "unmet demand never raised; house policy, not certification\n"
        "energy: parametric kW estimate (idle + full-rig x intensity "
        "x zones x saturation x strobe), soft derate ramp to "
        "rig capacity with speech floor, kWh/peak/over-capacity "
        "integration, serialize/parse; not metered, not electrical "
        "certification\n"
        "recovery: disturbance hold (crowd surge/medical/technical "
        "fault/weather/security), timed hold + ramp back, severe "
        "medical/security latch cleared only by confirmed operator "
        "action and surviving reset, escalation never downgrades, "
        "serialize/parse; not a crowd-safety system\n"
        "pipeline: director8 -> venue -> continuity -> energy -> "
        "recovery gate/observe; emergency/blackout passthrough, "
        "house never dimmed, transition only ever lengthened for "
        "lit non-house looks; virtual only, no output path\n";
}

} // namespace lumen::director9
