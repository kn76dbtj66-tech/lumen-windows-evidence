#include "lumen/director16/director16.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director16 {

bool Director16Config::valid(std::string* err) const {
    if (!director15.valid(err)) return false;
    if (!phoneglow.valid(err)) return false;
    if (!signer.valid(err)) return false;
    if (!aerial.valid(err)) return false;
    if (!revolve.valid(err)) return false;
    return true;
}

Director16::Director16(Director16Config cfg)
    : cfg_(cfg.valid() ? cfg : Director16Config{}),
      dir15_(cfg_.director15),
      phoneglow_(cfg_.phoneglow),
      signer_(cfg_.signer),
      aerial_(cfg_.aerial),
      revolve_(cfg_.revolve) {}

void Director16::reset() {
    dir15_.reset();  // capture/curfew/plan/teach/latch survive there
    phoneglow_.reset();
    signer_.reset();
    aerial_.reset();
    revolve_.reset();
    lastNowMs_ = -1;
}

Preview16 Director16::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input16& input) {
    Preview16 out;
    out.base = dir15_.preview(s, sig, taste, op, nowMs, songProgress,
                              showProgress, spatial, input.input15);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted15 = out.base.finalIntent;
    d2::Intent cur = granted15;

    // Ledger dt mirrors director15's derivation.
    double dtSec = 0;
    const double hold = input.input15.input14.input13.input12.input11
                            .input10.input9.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director16:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enablePhoneglow) {
        PhoneglowGuard::Guarded g =
            phoneglow_.gate(cur, kind, input.phoneglow);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("phoneglow:disabled");
    }

    if (cfg_.enableSigner) {
        SignerGuard::Guarded g = signer_.gate(cur, kind, input.signer);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("signer:disabled");
    }

    if (cfg_.enableAerial) {
        AerialGuard::Guarded g = aerial_.gate(cur, kind, input.aerial);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("aerial:disabled");
    }

    if (cfg_.enableRevolve) {
        RevolveGuard::Guarded g =
            revolve_.gate(cur, kind, input.revolve);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("revolve:disabled");
    }

    // Final tighten-only clamp vs director15 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director16 stage lengthens a fade or
    // widens the beam.
    cur.intensity = std::min(cur.intensity, granted15.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted15.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted15.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted15.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted15.saturation);
    cur.contrast = std::min(cur.contrast, granted15.contrast);
    cur.beamSpread = std::min(cur.beamSpread, granted15.beamSpread);
    cur.transitionSec = std::min(cur.transitionSec, granted15.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted15.zoneWeights.find(id);
        if (it != granted15.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enablePhoneglow) {
            out.phoneglow =
                phoneglow_.observe(kind, dtSec, input.phoneglow);
            for (auto& c : out.phoneglow.codes) out.codes.push_back(c);
        } else {
            out.phoneglow = phoneglow_.state();
        }
        if (cfg_.enableSigner) {
            out.signer = signer_.observe(kind, dtSec, input.signer);
            for (auto& c : out.signer.codes) out.codes.push_back(c);
        } else {
            out.signer = signer_.state();
        }
        if (cfg_.enableAerial) {
            out.aerial = aerial_.observe(kind, dtSec, input.aerial);
            for (auto& c : out.aerial.codes) out.codes.push_back(c);
        } else {
            out.aerial = aerial_.state();
        }
        if (cfg_.enableRevolve) {
            out.revolve = revolve_.observe(kind, dtSec, input.revolve);
            for (auto& c : out.revolve.codes) out.codes.push_back(c);
        } else {
            out.revolve = revolve_.state();
        }
    } else {
        out.phoneglow = phoneglow_.state();
        out.signer = signer_.state();
        out.aerial = aerial_.state();
        out.revolve = revolve_.state();
        out.codes.push_back("director16:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director16 phoneglow severe " << out.phoneglow.severeSec
       << "s, signer severe " << out.signer.severeSec
       << "s, aerial severe " << out.aerial.severeSec
       << "s, revolve severe " << out.revolve.severeSec
       << "s for " << d3::toString(kind)
       << " (virtual only, rule-based, camera optional).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport16() {
    return
        "phoneglow: caller-reported lit-phone audience share "
        "(+raised-phone share) guard, audience/contrast/saturation/"
        "movement caps and mild intensity derate on a severity ramp "
        "with speech floor, phone-glow strobe cap, ledger, "
        "serialize/parse; camera optional, not sensed, not an "
        "audience-behaviour or recording-rights assessment\n"
        "signer: caller-reported sign-language interpreter "
        "prominence (+audience-reliance share) guard, back/contrast/"
        "saturation/movement caps and mild intensity derate on a "
        "severity ramp with high speech floor, signer strobe cap, "
        "ledger, serialize/parse; never raises interpreter light, "
        "not an accessibility or interpreting certification\n"
        "aerial: caller-reported airborne cast share (+normalised "
        "height share) guard, overhead/movement/beam-spread/"
        "saturation caps and mild intensity derate on a severity "
        "ramp with speech floor, aerial strobe cap, ledger, "
        "serialize/parse; camera optional, not sensed, not a "
        "rigging or working-at-height certification\n"
        "revolve: caller-reported revolving-stage speed rpm "
        "(+rider share) guard, movement/beam-spread/front/center "
        "caps and mild intensity derate on a severity ramp with "
        "speech floor, turning-revolve strobe cap, ledger, "
        "serialize/parse; never turns the stage, not a machinery "
        "or stage-engineering assessment\n"
        "pipeline: director15 -> phoneglow -> signer -> aerial -> "
        "revolve gate/observe; emergency/blackout passthrough, "
        "house never dimmed, beam never widened, transition never "
        "lengthened; virtual only, camera optional, no output "
        "path\n";
}

} // namespace lumen::director16
