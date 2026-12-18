#include "lumen/director12/director12.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director12 {

bool Director12Config::valid(std::string* err) const {
    if (!director11.valid(err)) return false;
    if (!spill.valid(err)) return false;
    if (!crowd.valid(err)) return false;
    if (!sfx.valid(err)) return false;
    if (!glare.valid(err)) return false;
    return true;
}

Director12::Director12(Director12Config cfg)
    : cfg_(cfg.valid() ? cfg : Director12Config{}),
      dir11_(cfg_.director11),
      spill_(cfg_.spill),
      crowd_(cfg_.crowd),
      sfx_(cfg_.sfx),
      glare_(cfg_.glare) {}

void Director12::reset() {
    dir11_.reset();  // capture/curfew/plan/teach/latch survive there
    spill_.reset();
    crowd_.reset();
    sfx_.reset();
    glare_.reset();
    lastNowMs_ = -1;
}

Preview12 Director12::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input12& input) {
    Preview12 out;
    out.base = dir11_.preview(s, sig, taste, op, nowMs, songProgress,
                              showProgress, spatial, input.input11);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted11 = out.base.finalIntent;
    d2::Intent cur = granted11;

    // Ledger dt mirrors director11's derivation.
    double dtSec = 0;
    const double hold =
        input.input11.input10.input9.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director12:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enableSpill) {
        SpillGuard::Guarded g = spill_.gate(cur, kind, input.spill);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("spill:disabled");
    }

    if (cfg_.enableCrowd) {
        CrowdGuard::Guarded g = crowd_.gate(cur, kind, input.crowd);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("crowd:disabled");
    }

    if (cfg_.enableSfx) {
        SfxGuard::Guarded g = sfx_.gate(cur, kind, input.sfx);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("sfx:disabled");
    }

    if (cfg_.enableGlare) {
        GlareGuard::Guarded g = glare_.gate(cur, kind, input.glare);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("glare:disabled");
    }

    // Final tighten-only clamp vs director11 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director12 stage lengthens a fade or
    // widens the beam.
    cur.intensity = std::min(cur.intensity, granted11.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted11.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted11.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted11.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted11.saturation);
    cur.contrast = std::min(cur.contrast, granted11.contrast);
    cur.beamSpread = std::min(cur.beamSpread, granted11.beamSpread);
    cur.transitionSec = std::min(cur.transitionSec, granted11.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted11.zoneWeights.find(id);
        if (it != granted11.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enableSpill) {
            out.spill = spill_.observe(kind, dtSec, input.spill);
            for (auto& c : out.spill.codes) out.codes.push_back(c);
        } else {
            out.spill = spill_.state();
        }
        if (cfg_.enableCrowd) {
            out.crowd = crowd_.observe(kind, dtSec, input.crowd);
            for (auto& c : out.crowd.codes) out.codes.push_back(c);
        } else {
            out.crowd = crowd_.state();
        }
        if (cfg_.enableSfx) {
            out.sfx = sfx_.observe(kind, dtSec, input.sfx);
            for (auto& c : out.sfx.codes) out.codes.push_back(c);
        } else {
            out.sfx = sfx_.state();
        }
        if (cfg_.enableGlare) {
            out.glare = glare_.observe(kind, dtSec, input.glare);
            for (auto& c : out.glare.codes) out.codes.push_back(c);
        } else {
            out.glare = glare_.state();
        }
    } else {
        out.spill = spill_.state();
        out.crowd = crowd_.state();
        out.sfx = sfx_.state();
        out.glare = glare_.state();
        out.codes.push_back("director12:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director12 spill near " << out.spill.nearSec
       << "s, crowd dense " << out.crowd.denseSec << "s, sfx windows "
       << out.sfx.windowsEntered << ", glare " << out.glare.glareSec
       << "s for " << d3::toString(kind)
       << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport12() {
    return
        "spill: caller-reported receptor distance/kind/upward-"
        "fraction guard, outward-zone + beamSpread caps and "
        "intensity derate on a proximity ramp with speech floor, "
        "near-receptor strobe cap, sky-glow caps, exposure ledger, "
        "serialize/parse; not sensed, not a light-pollution or "
        "regulatory certification\n"
        "crowd: caller-reported occupancy/density guard, audience/"
        "movement caps and mild derate on a pressure ramp with "
        "speech floor, dense strobe removal, wayfinding shortfall "
        "labelled never raised, ledger, serialize/parse; not "
        "counted, not a crowd-safety assessment\n"
        "sfx: caller-reported effect-window policy (pyro/flame/"
        "cryo/confetti, active or imminent within lead window), "
        "hot strobe removal + movement/saturation/intensity caps, "
        "cryo contrast/movement/audience caps, confetti speed/"
        "strobe caps, window ledger, serialize/parse; never fires, "
        "arms or controls any effect, not a pyrotechnic safety "
        "system\n"
        "glare: caller-reported front-throw eye-line angle guard, "
        "front/overhead/amplitude caps on a severity ramp, "
        "followspot front tightening, severe Speech/Solo strobe "
        "removal, master intensity never dimmed, ledger, "
        "serialize/parse; not sensed, not an eye-safety "
        "assessment\n"
        "pipeline: director11 -> spill -> crowd -> sfx -> glare "
        "gate/observe; emergency/blackout passthrough, house never "
        "dimmed, beam never widened, transition never lengthened; "
        "virtual only, no output path\n";
}

} // namespace lumen::director12
