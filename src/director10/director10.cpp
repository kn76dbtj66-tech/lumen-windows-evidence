#include "lumen/director10/director10.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director10 {

bool Director10Config::valid(std::string* err) const {
    if (!director9.valid(err)) return false;
    if (!thermal.valid(err)) return false;
    if (!curfew.valid(err)) return false;
    if (!haze.valid(err)) return false;
    if (!rigHealth.valid(err)) return false;
    return true;
}

Director10::Director10(Director10Config cfg)
    : cfg_(cfg.valid() ? cfg : Director10Config{}),
      dir9_(cfg_.director9),
      thermal_(cfg_.thermal),
      haze_(cfg_.haze),
      rigHealth_(cfg_.rigHealth) {}

void Director10::reset() {
    dir9_.reset();  // severe recovery latch survives inside director9
    thermal_.reset();
    haze_.reset();
    lastNowMs_ = -1;
    // Curfew config and the rig-health table survive: they are
    // venue/rig facts, not per-show state (as director9 keeps its
    // venue and director8 its plan).
}

Preview10 Director10::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input10& input) {
    Preview10 out;
    out.base = dir9_.preview(s, sig, taste, op, nowMs, songProgress,
                             showProgress, spatial, input.input9);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted9 = out.base.finalIntent;
    d2::Intent cur = granted9;

    // Thermal/haze dt mirrors director9's energy dt derivation.
    double dtSec = 0;
    const double hold = input.input9.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director10:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (input.ambientOverride) thermal_.setAmbientC(input.ambientC);

    if (cfg_.enableThermal) {
        ThermalGuard::Guarded g = thermal_.gate(cur, kind);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("thermal:disabled");
    }

    if (cfg_.enableCurfew) {
        GuardedCurfew g = applyCurfew(cur, kind, input.minuteOfDay,
                                      cfg_.curfew);
        cur = g.intent;
        out.curfew = g.verdict;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.curfew = curfewVerdict(input.minuteOfDay, cfg_.curfew);
        out.codes.push_back("curfew:disabled");
    }

    if (cfg_.enableHaze) {
        HazeGuard::Guarded g = haze_.gate(cur, kind);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("haze:disabled");
    }

    if (cfg_.enableRigHealth) {
        RigHealth::Guarded g = rigHealth_.gate(cur, kind);
        cur = g.intent;
        out.rigHealth = g.report;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.rigHealth.known = rigHealth_.known();
        out.rigHealth.overallHealthy = rigHealth_.overallHealthy();
        out.codes.push_back("righealth:disabled");
    }

    // Final tighten-only clamp vs director9 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director10 stage lengthens a fade.
    cur.intensity = std::min(cur.intensity, granted9.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted9.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted9.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted9.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted9.saturation);
    cur.contrast = std::min(cur.contrast, granted9.contrast);
    cur.transitionSec = std::min(cur.transitionSec, granted9.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted9.zoneWeights.find(id);
        if (it != granted9.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    // (Emergency is granted but thermal/haze handle it specially:
    // no heat integration, air still decays.)
    if (out.grantedVirtual()) {
        if (cfg_.enableThermal) {
            out.thermal = thermal_.observe(out.finalIntent, kind, dtSec);
            for (auto& c : out.thermal.codes) out.codes.push_back(c);
        } else {
            out.thermal = thermal_.state();
        }
        if (cfg_.enableHaze) {
            out.haze = haze_.observe(out.finalIntent, kind, dtSec,
                                     input.hazeRefill);
            for (auto& c : out.haze.codes) out.codes.push_back(c);
        } else {
            out.haze = haze_.state();
        }
    } else {
        out.thermal = thermal_.state();
        out.haze = haze_.state();
        out.codes.push_back("director10:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director10 thermal heat " << out.thermal.heat
       << ", curfew " << toString(out.curfew.phase)
       << ", haze density " << out.haze.density
       << ", rig health " << out.rigHealth.overallHealthy
       << (out.rigHealth.known ? "" : " (unknown)") << " for "
       << d3::toString(kind) << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport10() {
    return
        "thermal: parametric heat-soak integration of granted "
        "virtual looks (drive ~ intensity^2 x zones + strobe term, "
        "proportional cooling, ambient-derated soft threshold), "
        "soft derate ramp with speech floor, hot strobe cap, "
        "serialize/parse; not sensed, not a thermal certification\n"
        "curfew: caller-supplied minute-of-day spill clock, ramp "
        "window interpolating intensity/audience/movement/strobe "
        "caps to after-curfew floors, midnight wrap, bounded "
        "after-window, unknown time labelled never invented; "
        "house policy, not licensing compliance\n"
        "haze: parametric atmosphere density (exponential decay + "
        "reported virtual bursts), thin-air narrow-beam movement/"
        "contrast caps with unmet atmosphere demand, thick-air "
        "contrast/saturation/audience caps + strobe removal, "
        "serialize/parse; not sensed, no hazer driven\n"
        "righealth: caller-reported per-zone healthy fractions, "
        "degraded zones capped to healthy share, master/movement "
        "derate, critical strobe/audience removal, lost light as "
        "unmet demand with explicit no-compensation-raise, "
        "serialize/parse; not polled, no hardware path\n"
        "pipeline: director9 -> thermal -> curfew -> haze -> "
        "righealth gate/observe; emergency/blackout passthrough, "
        "house never dimmed, transition never lengthened; "
        "virtual only, no output path\n";
}

} // namespace lumen::director10
