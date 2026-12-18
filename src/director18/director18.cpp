#include "lumen/director18/director18.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director18 {

bool Director18Config::valid(std::string* err) const {
    if (!director17.valid(err)) return false;
    if (!scrim.valid(err)) return false;
    if (!practical.valid(err)) return false;
    if (!mirrorball.valid(err)) return false;
    if (!footlight.valid(err)) return false;
    return true;
}

Director18::Director18(Director18Config cfg)
    : cfg_(cfg.valid() ? cfg : Director18Config{}),
      dir17_(cfg_.director17),
      scrim_(cfg_.scrim),
      practical_(cfg_.practical),
      mirrorball_(cfg_.mirrorball),
      footlight_(cfg_.footlight) {}

void Director18::reset() {
    dir17_.reset();  // capture/curfew/plan/teach/latch survive there
    scrim_.reset();
    practical_.reset();
    mirrorball_.reset();
    footlight_.reset();
    lastNowMs_ = -1;
}

Preview18 Director18::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input18& input) {
    Preview18 out;
    out.base = dir17_.preview(s, sig, taste, op, nowMs, songProgress,
                              showProgress, spatial, input.input17);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.base.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted17 = out.base.finalIntent;
    d2::Intent cur = granted17;

    // Ledger dt mirrors director17's derivation.
    double dtSec = 0;
    const double hold = input.input17.input16.input15.input14.input13.input12
                            .input11.input10.input9.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director18:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enableScrim) {
        ScrimGuard::Guarded g =
            scrim_.gate(cur, kind, input.scrim);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("scrim:disabled");
    }

    if (cfg_.enablePractical) {
        PracticalGuard::Guarded g = practical_.gate(cur, kind, input.practical);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("practical:disabled");
    }

    if (cfg_.enableMirrorball) {
        MirrorballGuard::Guarded g =
            mirrorball_.gate(cur, kind, input.mirrorball);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("mirrorball:disabled");
    }

    if (cfg_.enableFootlight) {
        FootlightGuard::Guarded g =
            footlight_.gate(cur, kind, input.footlight);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("footlight:disabled");
    }

    // Final tighten-only clamp vs director17 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director18 stage lengthens a fade or
    // widens the beam.
    cur.intensity = std::min(cur.intensity, granted17.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted17.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted17.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted17.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted17.saturation);
    cur.contrast = std::min(cur.contrast, granted17.contrast);
    cur.beamSpread = std::min(cur.beamSpread, granted17.beamSpread);
    cur.transitionSec = std::min(cur.transitionSec, granted17.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted17.zoneWeights.find(id);
        if (it != granted17.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enableScrim) {
            out.scrim =
                scrim_.observe(kind, dtSec, input.scrim);
            for (auto& c : out.scrim.codes) out.codes.push_back(c);
        } else {
            out.scrim = scrim_.state();
        }
        if (cfg_.enablePractical) {
            out.practical = practical_.observe(kind, dtSec, input.practical);
            for (auto& c : out.practical.codes) out.codes.push_back(c);
        } else {
            out.practical = practical_.state();
        }
        if (cfg_.enableMirrorball) {
            out.mirrorball =
                mirrorball_.observe(kind, dtSec, input.mirrorball);
            for (auto& c : out.mirrorball.codes) out.codes.push_back(c);
        } else {
            out.mirrorball = mirrorball_.state();
        }
        if (cfg_.enableFootlight) {
            out.footlight =
                footlight_.observe(kind, dtSec, input.footlight);
            for (auto& c : out.footlight.codes) out.codes.push_back(c);
        } else {
            out.footlight = footlight_.state();
        }
    } else {
        out.scrim = scrim_.state();
        out.practical = practical_.state();
        out.mirrorball = mirrorball_.state();
        out.footlight = footlight_.state();
        out.codes.push_back("director18:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director18 scrim severe " << out.scrim.severeSec
       << "s, practical severe " << out.practical.severeSec
       << "s, mirrorball severe " << out.mirrorball.severeSec
       << "s, footlight severe " << out.footlight.severeSec
       << "s for " << d3::toString(kind)
       << " (virtual only, rule-based, camera optional).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport18() {
    return
        "scrim: caller-reported scrim/gauze reveal reliance "
        "(+reveal-through share) guard, front/overhead/contrast/"
        "movement caps and mild intensity derate on a severity "
        "ramp with speech floor, scrim strobe cap, ledger, "
        "serialize/parse; camera optional, not sensed, never "
        "raises backlight through the scrim, not a scenic or "
        "textile certification\n"
        "practical: caller-reported on-set practical-carried "
        "share (+flicker share) guard, center/saturation/"
        "contrast/movement caps and mild intensity derate on a "
        "severity ramp with speech floor, practical strobe cap, "
        "ledger, serialize/parse; never raises any practical, "
        "not an electrical or scenic certification\n"
        "mirrorball: caller-reported mirrorball-scatter share "
        "(+rotation share) guard, overhead/audience/contrast/"
        "movement caps and intensity derate on a severity ramp "
        "with speech floor, mirrorball strobe cap, ledger, "
        "serialize/parse; camera optional, not sensed, never "
        "spins or lights a mirrorball, not a rigging "
        "certification\n"
        "footlight: caller-reported footlight-row-carried share "
        "(+apron-edge share) guard, front/floor/contrast/"
        "movement caps and mild intensity derate on a severity "
        "ramp with high speech floor, footlight strobe cap, "
        "ledger, serialize/parse; never raises the footlight "
        "row, not a stage-edge or electrical certification\n"
        "pipeline: director17 -> scrim -> practical -> "
        "mirrorball -> footlight gate/observe; emergency/"
        "blackout passthrough, house never dimmed, beam never "
        "widened, transition never lengthened; virtual only, "
        "camera optional, no output path\n";
}

} // namespace lumen::director18
