#include "lumen/director13/director13.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director13 {

bool Director13Config::valid(std::string* err) const {
    if (!director12.valid(err)) return false;
    if (!egress.valid(err)) return false;
    if (!heat.valid(err)) return false;
    if (!floor.valid(err)) return false;
    if (!acoustic.valid(err)) return false;
    return true;
}

Director13::Director13(Director13Config cfg)
    : cfg_(cfg.valid() ? cfg : Director13Config{}),
      dir12_(cfg_.director12),
      egress_(cfg_.egress),
      heat_(cfg_.heat),
      floor_(cfg_.floor),
      acoustic_(cfg_.acoustic) {}

void Director13::reset() {
    dir12_.reset();  // capture/curfew/plan/teach/latch survive there
    egress_.reset();
    heat_.reset();
    floor_.reset();
    acoustic_.reset();
    lastNowMs_ = -1;
}

Preview13 Director13::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input13& input) {
    Preview13 out;
    out.base = dir12_.preview(s, sig, taste, op, nowMs, songProgress,
                              showProgress, spatial, input.input12);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted12 = out.base.finalIntent;
    d2::Intent cur = granted12;

    // Ledger dt mirrors director12's derivation.
    double dtSec = 0;
    const double hold =
        input.input12.input11.input10.input9.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director13:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enableEgress) {
        EgressGuard::Guarded g = egress_.gate(cur, kind, input.egress);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("egress:disabled");
    }

    if (cfg_.enableHeat) {
        HeatGuard::Guarded g = heat_.gate(cur, kind, input.heat);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("heat:disabled");
    }

    if (cfg_.enableFloor) {
        FloorGuard::Guarded g = floor_.gate(cur, kind, input.floor);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("floor:disabled");
    }

    if (cfg_.enableAcoustic) {
        AcousticGuard::Guarded g =
            acoustic_.gate(cur, kind, input.acoustic);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("acoustic:disabled");
    }

    // Final tighten-only clamp vs director12 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director13 stage lengthens a fade or
    // widens the beam.
    cur.intensity = std::min(cur.intensity, granted12.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted12.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted12.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted12.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted12.saturation);
    cur.contrast = std::min(cur.contrast, granted12.contrast);
    cur.beamSpread = std::min(cur.beamSpread, granted12.beamSpread);
    cur.transitionSec = std::min(cur.transitionSec, granted12.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted12.zoneWeights.find(id);
        if (it != granted12.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enableEgress) {
            out.egress = egress_.observe(kind, dtSec, input.egress);
            for (auto& c : out.egress.codes) out.codes.push_back(c);
        } else {
            out.egress = egress_.state();
        }
        if (cfg_.enableHeat) {
            out.heat = heat_.observe(kind, dtSec, input.heat);
            for (auto& c : out.heat.codes) out.codes.push_back(c);
        } else {
            out.heat = heat_.state();
        }
        if (cfg_.enableFloor) {
            out.floor = floor_.observe(kind, dtSec, input.floor);
            for (auto& c : out.floor.codes) out.codes.push_back(c);
        } else {
            out.floor = floor_.state();
        }
        if (cfg_.enableAcoustic) {
            out.acoustic =
                acoustic_.observe(kind, dtSec, input.acoustic);
            for (auto& c : out.acoustic.codes) out.codes.push_back(c);
        } else {
            out.acoustic = acoustic_.state();
        }
    } else {
        out.egress = egress_.state();
        out.heat = heat_.state();
        out.floor = floor_.state();
        out.acoustic = acoustic_.state();
        out.codes.push_back("director13:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director13 egress severe " << out.egress.severeSec
       << "s, heat severe " << out.heat.severeSec
       << "s, floor severe " << out.floor.severeSec
       << "s, acoustic over limit " << out.acoustic.overLimitSec
       << "s for " << d3::toString(kind)
       << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport13() {
    return
        "egress: caller-reported exit-clear/blocked/aisle guard, "
        "audience/floor/movement/saturation caps on a pressure ramp, "
        "severe-route strobe removal, wayfinding shortfall labelled "
        "never raised, master intensity never dimmed, ledger, "
        "serialize/parse; not sensed, not an egress assessment\n"
        "heat: caller-reported heat-index (+humidity) guard, "
        "audience/movement caps and intensity derate on a severity "
        "ramp with speech floor, hot strobe cap, ledger, "
        "serialize/parse; not sensed, not a heat-health assessment\n"
        "floor: caller-reported floor condition/friction guard, "
        "floor/center/movement/contrast caps on a severity ramp, "
        "dance-heavy movement tightening, severe-footing strobe cap, "
        "master intensity never dimmed, ledger, serialize/parse; "
        "not sensed, not a slip-resistance assessment\n"
        "acoustic: caller-reported boundary SPL vs caller limit "
        "(+bass share) guard, audience/movement/saturation caps and "
        "mild intensity derate on an excess ramp with speech floor, "
        "over-limit strobe cap, ledger, serialize/parse; never "
        "turns a PA down, not an acoustic or regulatory assessment\n"
        "pipeline: director12 -> egress -> heat -> floor -> "
        "acoustic gate/observe; emergency/blackout passthrough, "
        "house never dimmed, beam never widened, transition never "
        "lengthened; virtual only, no output path\n";
}

} // namespace lumen::director13
