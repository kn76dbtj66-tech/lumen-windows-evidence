#include "lumen/director11/director11.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::director11 {

bool Director11Config::valid(std::string* err) const {
    if (!director10.valid(err)) return false;
    if (!weather.valid(err)) return false;
    if (!capture.valid(err)) return false;
    if (!supply.valid(err)) return false;
    if (!changeover.valid(err)) return false;
    return true;
}

Director11::Director11(Director11Config cfg)
    : cfg_(cfg.valid() ? cfg : Director11Config{}),
      dir10_(cfg_.director10),
      weather_(cfg_.weather),
      supply_(cfg_.supply),
      changeover_(cfg_.changeover) {}

void Director11::reset() {
    dir10_.reset();  // curfew/rig-health/plan/teach/latch survive
    weather_.reset();
    supply_.reset();
    changeover_.reset();
    lastNowMs_ = -1;
    // Capture config survives inside cfg_: it is a rig fact, not
    // per-show state (as director10 keeps its curfew config).
}

Preview11 Director11::preview(const d2::Situation& s,
                              const d3::Signals3& sig,
                              const d2::TasteProfile& taste,
                              const d2::OperatorState& op,
                              std::int64_t nowMs, double songProgress,
                              double showProgress,
                              const d5::SpatialInput& spatial,
                              const Input11& input) {
    Preview11 out;
    out.base = dir10_.preview(s, sig, taste, op, nowMs, songProgress,
                              showProgress, spatial, input.input10);
    const d3::Situation19 kind =
        out.base.base.base.base.base.base.base.base.kind;
    const d2::Intent& granted10 = out.base.finalIntent;
    d2::Intent cur = granted10;

    // Ledger dt mirrors director10's thermal/haze derivation.
    double dtSec = 0;
    const double hold = input.input10.input9.input8.input7.holdSec;
    if (std::isfinite(hold) && hold >= 0) {
        dtSec = hold;
    } else {
        if (hold >= 0)  // NaN hold: labelled, falls back to elapsed
            out.codes.push_back("director11:invalid_hold_elapsed_used");
        if (lastNowMs_ >= 0 && nowMs > lastNowMs_)
            dtSec = static_cast<double>(nowMs - lastNowMs_) / 1000.0;
    }
    lastNowMs_ = std::max(lastNowMs_, nowMs);

    if (cfg_.enableWeather) {
        WeatherGuard::Guarded g = weather_.gate(cur, kind, input.weather);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("weather:disabled");
    }

    if (cfg_.enableCapture) {
        GuardedCapture g =
            applyCapture(cur, kind, input.capture, cfg_.capture);
        cur = g.intent;
        out.capture = g.verdict;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.capture = captureVerdict(input.capture, cfg_.capture);
        out.codes.push_back("capture:disabled");
    }

    if (cfg_.enableSupply) {
        SupplyGuard::Guarded g = supply_.gate(cur, kind, input.supply);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("supply:disabled");
    }

    if (cfg_.enableChangeover) {
        // A reported phase updates the stored crew state; an
        // unreported tick never erases it.
        changeover_.setPhase(input.changeover.phase);
        ChangeoverGuard::Guarded g =
            changeover_.gate(cur, kind, input.changeover);
        cur = g.intent;
        for (auto& c : g.codes) out.codes.push_back(c);
    } else {
        out.codes.push_back("changeover:disabled");
    }

    // Final tighten-only clamp vs director10 (defence in depth; a
    // no-op for emergency/house, which every stage passed through,
    // and for blackout). No director11 stage lengthens a fade.
    cur.intensity = std::min(cur.intensity, granted10.intensity);
    cur.strobeHz = std::min(cur.strobeHz, granted10.strobeHz);
    cur.movementSpeed = std::min(cur.movementSpeed, granted10.movementSpeed);
    cur.movementAmplitude =
        std::min(cur.movementAmplitude, granted10.movementAmplitude);
    cur.saturation = std::min(cur.saturation, granted10.saturation);
    cur.contrast = std::min(cur.contrast, granted10.contrast);
    cur.transitionSec = std::min(cur.transitionSec, granted10.transitionSec);
    for (auto& [id, w] : cur.zoneWeights) {
        auto it = granted10.zoneWeights.find(id);
        if (it != granted10.zoneWeights.end())
            w = std::min(w, it->second);
    }
    cur.normalize();
    out.finalIntent = cur;

    // Observe only looks actually granted to the virtual output.
    if (out.grantedVirtual()) {
        if (cfg_.enableWeather) {
            out.weather = weather_.observe(kind, dtSec, input.weather);
            for (auto& c : out.weather.codes) out.codes.push_back(c);
        } else {
            out.weather = weather_.state();
        }
        if (cfg_.enableSupply) {
            out.supply =
                supply_.observe(out.finalIntent, kind, dtSec, input.supply);
            for (auto& c : out.supply.codes) out.codes.push_back(c);
        } else {
            out.supply = supply_.state();
        }
        if (cfg_.enableChangeover) {
            out.changeover =
                changeover_.observe(kind, dtSec, input.changeover);
            for (auto& c : out.changeover.codes) out.codes.push_back(c);
        } else {
            out.changeover = changeover_.state();
        }
    } else {
        out.weather = weather_.state();
        out.supply = supply_.state();
        out.changeover = changeover_.state();
        out.codes.push_back("director11:not_observed_ungranted");
    }

    std::ostringstream os;
    os << "director11 weather windy " << out.weather.windySec
       << "s, capture " << (out.capture.known ? "known" : "unknown")
       << ", supply brownout " << out.supply.brownoutSec
       << "s, changeover " << toString(out.changeover.phase)
       << " for " << d3::toString(kind)
       << " (virtual only, rule-based).";
    out.explanation = os.str();
    return out;
}

std::string coverageReport11() {
    return
        "weather: caller-reported wind/rain/lightning guard, wind "
        "movement ramp, rain contrast/saturation/audience caps, "
        "near-lightning strobe removal + derate with speech floor, "
        "exposure ledger, serialize/parse; not sensed, not a "
        "meteorological or show-safety certification\n"
        "capture: caller-reported fps/mains/HDR/LED-wall/rolling-"
        "shutter guard, strobe capped to an fps fraction and "
        "snapped down out of fps/k alias bands, mains-mismatch "
        "halving, SDR/LED-wall/skin-tone ceilings; not sensed, "
        "not a broadcast certification\n"
        "supply: caller-reported source/voltage-deviation/reserve "
        "guard, brownout derate ramp, generator headroom cap, "
        "finite-reserve slope to a floor with speech floor and "
        "critical strobe/audience removal, load-proxy ledger, "
        "serialize/parse; not metered, not an electrical design\n"
        "changeover: caller-reported crew phase policy, work-light "
        "caps + strobe removal during changeover/soundcheck, "
        "line-check strobe allowance, overrun tightening, house "
        "work-light shortfall labelled never raised, phase ledger, "
        "serialize/parse; not sensed, not a rigging certification\n"
        "pipeline: director10 -> weather -> capture -> supply -> "
        "changeover gate/observe; emergency/blackout passthrough, "
        "house never dimmed, transition never lengthened; "
        "virtual only, no output path\n";
}

} // namespace lumen::director11
