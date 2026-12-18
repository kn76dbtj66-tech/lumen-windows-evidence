#include "lumen/director14/director14.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director14 {

bool Director14Config::valid(std::string* err) const {
    if (!director13.valid(err)) return false;
    if (!minors.valid(err)) return false;
    if (!reflectance.valid(err)) return false;
    if (!particulate.valid(err)) return false;
    if (!wildlife.valid(err)) return false;
    return true;
}

Director14::Director14(Director14Config cfg)
    : cfg_(cfg.valid() ? cfg : Director14Config{}),
      dir13_(cfg_.director13),
      minors_(cfg_.minors),
      reflectance_(cfg_.reflectance),
      particulate_(cfg_.particulate),
      wildlife_(cfg_.wildlife) {}

void Director14::reset() {
    dir13_.reset();  // capture/curfew/plan/teach/latch survive there
    minors_.reset();
    reflectance_.reset();
    particulate_.reset();
    wildlife_.reset();
    lastNowMs_ = -1;
}

Preview14 Director14::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input14& input) {
    Preview14 out;
    out.base = dir13_.preview(s, sig, taste, op, nowMs, songProgress,
                              showProgress, spatial, input.input13);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted13 = out.base.finalIntent;
    d2::Intent cur = granted13;

    // Ledger dt mirrors director13's derivation.
    double dtSec = 0;
    const double hold = input.input13.input12.input11.input10.input9
                            .input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director14:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enableMinors) {
        MinorsGuard::Guarded g = minors_.gate(cur, kind, input.minors);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("minors:disabled");
    }

    if (cfg_.enableReflectance) {
        ReflectanceGuard::Guarded g =
            reflectance_.gate(cur, kind, input.reflectance);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("reflectance:disabled");
    }

    if (cfg_.enableParticulate) {
        ParticulateGuard::Guarded g =
            particulate_.gate(cur, kind, input.particulate);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("particulate:disabled");
    }

    if (cfg_.enableWildlife) {
        WildlifeGuard::Guarded g =
            wildlife_.gate(cur, kind, input.wildlife);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("wildlife:disabled");
    }

    // Final tighten-only clamp vs director13 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director14 stage lengthens a fade or
    // widens the beam.
    cur.intensity = std::min(cur.intensity, granted13.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted13.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted13.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted13.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted13.saturation);
    cur.contrast = std::min(cur.contrast, granted13.contrast);
    cur.beamSpread = std::min(cur.beamSpread, granted13.beamSpread);
    cur.transitionSec = std::min(cur.transitionSec, granted13.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted13.zoneWeights.find(id);
        if (it != granted13.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enableMinors) {
            out.minors = minors_.observe(kind, dtSec, input.minors);
            for (auto& c : out.minors.codes) out.codes.push_back(c);
        } else {
            out.minors = minors_.state();
        }
        if (cfg_.enableReflectance) {
            out.reflectance =
                reflectance_.observe(kind, dtSec, input.reflectance);
            for (auto& c : out.reflectance.codes) out.codes.push_back(c);
        } else {
            out.reflectance = reflectance_.state();
        }
        if (cfg_.enableParticulate) {
            out.particulate =
                particulate_.observe(kind, dtSec, input.particulate);
            for (auto& c : out.particulate.codes) out.codes.push_back(c);
        } else {
            out.particulate = particulate_.state();
        }
        if (cfg_.enableWildlife) {
            out.wildlife = wildlife_.observe(kind, dtSec, input.wildlife);
            for (auto& c : out.wildlife.codes) out.codes.push_back(c);
        } else {
            out.wildlife = wildlife_.state();
        }
    } else {
        out.minors = minors_.state();
        out.reflectance = reflectance_.state();
        out.particulate = particulate_.state();
        out.wildlife = wildlife_.state();
        out.codes.push_back("director14:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director14 minors severe " << out.minors.severeSec
       << "s, reflectance severe " << out.reflectance.severeSec
       << "s, particulate severe " << out.particulate.severeSec
       << "s, wildlife severe " << out.wildlife.severeSec
       << "s for " << d3::toString(kind)
       << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport14() {
    return
        "minors: caller-reported minors-share (+youngest age) guard, "
        "audience/movement/saturation caps and mild intensity derate "
        "on a severity ramp with speech floor, family strobe cap, "
        "ledger, serialize/parse; not sensed, not a child-safety or "
        "age-rating assessment\n"
        "reflectance: caller-reported set reflectance (+glossy share) "
        "guard, front/center/contrast/saturation/beam-spread caps and "
        "intensity derate on a severity ramp with speech floor, "
        "bright-set strobe cap, ledger, serialize/parse; not sensed, "
        "not a photometric assessment\n"
        "particulate: caller-reported PM2.5 (+airborne confetti) "
        "guard, overhead/back/movement/beam-spread caps and mild "
        "intensity derate on a severity ramp with speech floor, "
        "dusty-air strobe cap, ledger, serialize/parse; never "
        "ventilates or filters, not an air-quality assessment\n"
        "wildlife: caller-reported wildlife sensitivity (+distance) "
        "guard, audience/back/overhead/saturation/movement caps on a "
        "severity ramp, severe-sensitivity strobe removal, master "
        "intensity never dimmed, ledger, serialize/parse; not "
        "sensed, not an ecological assessment\n"
        "pipeline: director13 -> minors -> reflectance -> "
        "particulate -> wildlife gate/observe; emergency/blackout "
        "passthrough, house never dimmed, beam never widened, "
        "transition never lengthened; virtual only, no output path\n";
}

} // namespace lumen::director14
