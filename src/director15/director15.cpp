#include "lumen/director15/director15.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director15 {

bool Director15Config::valid(std::string* err) const {
    if (!director14.valid(err)) return false;
    if (!vibration.valid(err)) return false;
    if (!humidity.valid(err)) return false;
    if (!screen.valid(err)) return false;
    if (!wardrobe.valid(err)) return false;
    return true;
}

Director15::Director15(Director15Config cfg)
    : cfg_(cfg.valid() ? cfg : Director15Config{}),
      dir14_(cfg_.director14),
      vibration_(cfg_.vibration),
      humidity_(cfg_.humidity),
      screen_(cfg_.screen),
      wardrobe_(cfg_.wardrobe) {}

void Director15::reset() {
    dir14_.reset();  // capture/curfew/plan/teach/latch survive there
    vibration_.reset();
    humidity_.reset();
    screen_.reset();
    wardrobe_.reset();
    lastNowMs_ = -1;
}

Preview15 Director15::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input15& input) {
    Preview15 out;
    out.base = dir14_.preview(s, sig, taste, op, nowMs, songProgress,
                              showProgress, spatial, input.input14);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted14 = out.base.finalIntent;
    d2::Intent cur = granted14;

    // Ledger dt mirrors director14's derivation.
    double dtSec = 0;
    const double hold = input.input14.input13.input12.input11.input10
                            .input9.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director15:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enableVibration) {
        VibrationGuard::Guarded g =
            vibration_.gate(cur, kind, input.vibration);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("vibration:disabled");
    }

    if (cfg_.enableHumidity) {
        HumidityGuard::Guarded g = humidity_.gate(cur, kind, input.humidity);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("humidity:disabled");
    }

    if (cfg_.enableScreen) {
        ScreenGuard::Guarded g = screen_.gate(cur, kind, input.screen);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("screen:disabled");
    }

    if (cfg_.enableWardrobe) {
        WardrobeGuard::Guarded g = wardrobe_.gate(cur, kind, input.wardrobe);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("wardrobe:disabled");
    }

    // Final tighten-only clamp vs director14 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director15 stage lengthens a fade or
    // widens the beam.
    cur.intensity = std::min(cur.intensity, granted14.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted14.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted14.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted14.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted14.saturation);
    cur.contrast = std::min(cur.contrast, granted14.contrast);
    cur.beamSpread = std::min(cur.beamSpread, granted14.beamSpread);
    cur.transitionSec = std::min(cur.transitionSec, granted14.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted14.zoneWeights.find(id);
        if (it != granted14.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enableVibration) {
            out.vibration = vibration_.observe(kind, dtSec, input.vibration);
            for (auto& c : out.vibration.codes) out.codes.push_back(c);
        } else {
            out.vibration = vibration_.state();
        }
        if (cfg_.enableHumidity) {
            out.humidity = humidity_.observe(kind, dtSec, input.humidity);
            for (auto& c : out.humidity.codes) out.codes.push_back(c);
        } else {
            out.humidity = humidity_.state();
        }
        if (cfg_.enableScreen) {
            out.screen = screen_.observe(kind, dtSec, input.screen);
            for (auto& c : out.screen.codes) out.codes.push_back(c);
        } else {
            out.screen = screen_.state();
        }
        if (cfg_.enableWardrobe) {
            out.wardrobe = wardrobe_.observe(kind, dtSec, input.wardrobe);
            for (auto& c : out.wardrobe.codes) out.codes.push_back(c);
        } else {
            out.wardrobe = wardrobe_.state();
        }
    } else {
        out.vibration = vibration_.state();
        out.humidity = humidity_.state();
        out.screen = screen_.state();
        out.wardrobe = wardrobe_.state();
        out.codes.push_back("director15:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director15 vibration severe " << out.vibration.severeSec
       << "s, humidity severe " << out.humidity.severeSec
       << "s, screen severe " << out.screen.severeSec
       << "s, wardrobe severe " << out.wardrobe.severeSec
       << "s for " << d3::toString(kind)
       << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport15() {
    return
        "vibration: caller-reported stage vibration (+loose-rig "
        "share) guard, overhead/back/movement/beam-spread caps and "
        "mild intensity derate on a severity ramp with speech floor, "
        "shaking-deck strobe cap, ledger, serialize/parse; not "
        "sensed, not a structural or rigging certification\n"
        "humidity: caller-reported relative humidity (+condensation "
        "share) guard, floor/overhead/beam-spread/movement caps and "
        "mild intensity derate on a severity ramp with speech floor, "
        "damp-room strobe cap, ledger, serialize/parse; never "
        "dehumidifies, not an HVAC or electrical-safety assessment\n"
        "screen: caller-reported lit-screen share (+screen "
        "brightness) guard, back/center/contrast/saturation caps and "
        "intensity derate on a severity ramp with speech floor, "
        "bright-screen strobe cap, ledger, serialize/parse; never "
        "drives a screen, not a display-calibration assessment\n"
        "wardrobe: caller-reported reflective-wardrobe share "
        "(+UV-reactive share) guard, front/center/saturation/"
        "movement caps and mild intensity derate on a severity ramp "
        "with speech floor, reflective-wardrobe strobe cap, ledger, "
        "serialize/parse; not sensed, not a costume or "
        "performer-safety assessment\n"
        "pipeline: director14 -> vibration -> humidity -> screen -> "
        "wardrobe gate/observe; emergency/blackout passthrough, "
        "house never dimmed, beam never widened, transition never "
        "lengthened; virtual only, no output path\n";
}

} // namespace lumen::director15
