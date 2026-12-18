#include "lumen/director17/director17.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director17 {

bool Director17Config::valid(std::string* err) const {
    if (!director16.valid(err)) return false;
    if (!surtitle.valid(err)) return false;
    if (!pit.valid(err)) return false;
    if (!wristband.valid(err)) return false;
    if (!followspot.valid(err)) return false;
    return true;
}

Director17::Director17(Director17Config cfg)
    : cfg_(cfg.valid() ? cfg : Director17Config{}),
      dir16_(cfg_.director16),
      surtitle_(cfg_.surtitle),
      pit_(cfg_.pit),
      wristband_(cfg_.wristband),
      followspot_(cfg_.followspot) {}

void Director17::reset() {
    dir16_.reset();  // capture/curfew/plan/teach/latch survive there
    surtitle_.reset();
    pit_.reset();
    wristband_.reset();
    followspot_.reset();
    lastNowMs_ = -1;
}

Preview17 Director17::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input17& input) {
    Preview17 out;
    out.base = dir16_.preview(s, sig, taste, op, nowMs, songProgress,
                              showProgress, spatial, input.input16);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted16 = out.base.finalIntent;
    d2::Intent cur = granted16;

    // Ledger dt mirrors director16's derivation.
    double dtSec = 0;
    const double hold = input.input16.input15.input14.input13.input12
                            .input11.input10.input9.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director17:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enableSurtitle) {
        SurtitleGuard::Guarded g =
            surtitle_.gate(cur, kind, input.surtitle);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("surtitle:disabled");
    }

    if (cfg_.enablePit) {
        PitGuard::Guarded g = pit_.gate(cur, kind, input.pit);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("pit:disabled");
    }

    if (cfg_.enableWristband) {
        WristbandGuard::Guarded g =
            wristband_.gate(cur, kind, input.wristband);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("wristband:disabled");
    }

    if (cfg_.enableFollowspot) {
        FollowspotGuard::Guarded g =
            followspot_.gate(cur, kind, input.followspot);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("followspot:disabled");
    }

    // Final tighten-only clamp vs director16 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director17 stage lengthens a fade or
    // widens the beam.
    cur.intensity = std::min(cur.intensity, granted16.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted16.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted16.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted16.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted16.saturation);
    cur.contrast = std::min(cur.contrast, granted16.contrast);
    cur.beamSpread = std::min(cur.beamSpread, granted16.beamSpread);
    cur.transitionSec = std::min(cur.transitionSec, granted16.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted16.zoneWeights.find(id);
        if (it != granted16.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enableSurtitle) {
            out.surtitle =
                surtitle_.observe(kind, dtSec, input.surtitle);
            for (auto& c : out.surtitle.codes) out.codes.push_back(c);
        } else {
            out.surtitle = surtitle_.state();
        }
        if (cfg_.enablePit) {
            out.pit = pit_.observe(kind, dtSec, input.pit);
            for (auto& c : out.pit.codes) out.codes.push_back(c);
        } else {
            out.pit = pit_.state();
        }
        if (cfg_.enableWristband) {
            out.wristband =
                wristband_.observe(kind, dtSec, input.wristband);
            for (auto& c : out.wristband.codes) out.codes.push_back(c);
        } else {
            out.wristband = wristband_.state();
        }
        if (cfg_.enableFollowspot) {
            out.followspot =
                followspot_.observe(kind, dtSec, input.followspot);
            for (auto& c : out.followspot.codes) out.codes.push_back(c);
        } else {
            out.followspot = followspot_.state();
        }
    } else {
        out.surtitle = surtitle_.state();
        out.pit = pit_.state();
        out.wristband = wristband_.state();
        out.followspot = followspot_.state();
        out.codes.push_back("director17:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director17 surtitle severe " << out.surtitle.severeSec
       << "s, pit severe " << out.pit.severeSec
       << "s, wristband severe " << out.wristband.severeSec
       << "s, followspot severe " << out.followspot.severeSec
       << "s for " << d3::toString(kind)
       << " (virtual only, rule-based, camera optional).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport17() {
    return
        "surtitle: caller-reported surtitle/caption-text "
        "prominence (+audience-reading share) guard, overhead/back/"
        "contrast/movement caps and mild intensity derate on a "
        "severity ramp with speech floor, surtitle strobe cap, "
        "ledger, serialize/parse; camera optional, not sensed, "
        "never raises text light, not an accessibility or "
        "translation certification\n"
        "pit: caller-reported orchestra-pit occupancy share "
        "(+score-reading share) guard, front/floor/contrast/"
        "movement caps and mild intensity derate on a severity "
        "ramp with high speech floor, pit strobe cap, ledger, "
        "serialize/parse; never raises pit light, not a "
        "musician-welfare or pit-engineering certification\n"
        "wristband: caller-reported lit LED-wristband audience "
        "share (+synchronised share) guard, audience/saturation/"
        "contrast/movement caps and mild intensity derate on a "
        "severity ramp with speech floor, wristband strobe cap, "
        "ledger, serialize/parse; camera optional, not sensed, "
        "not a wearable-hardware or RF assessment\n"
        "followspot: caller-reported followspot-carried look "
        "share (+solo-in-the-spot share) guard, front/center/"
        "contrast/movement caps and intensity derate on a "
        "severity ramp with speech floor, followspot strobe cap, "
        "ledger, serialize/parse; never aims any spot, not a "
        "followspot-operation certification\n"
        "pipeline: director16 -> surtitle -> pit -> wristband -> "
        "followspot gate/observe; emergency/blackout passthrough, "
        "house never dimmed, beam never widened, transition never "
        "lengthened; virtual only, camera optional, no output "
        "path\n";
}

} // namespace lumen::director17
