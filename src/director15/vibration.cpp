#include "lumen/director15/vibration.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director15 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
void capField(double& field, double ceiling, const char* code,
              std::vector<std::string>& codes) {
    if (std::isfinite(field) && field > ceiling) {
        field = ceiling;
        codes.push_back(code);
    }
}
void capZone(d2::Intent& in, const char* zone, double ceiling,
             const char* code, std::vector<std::string>& codes) {
    auto it = in.zoneWeights.find(zone);
    if (it != in.zoneWeights.end()) capField(it->second, ceiling, code, codes);
}
double rampCap(double severity, double hardCap) {
    return 1.0 - severity * (1.0 - hardCap);
}
bool primaryKnown(double v) {
    return std::isfinite(v) && v >= 0 && v <= 50.0;
}
} // namespace

bool VibrationConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(soft) || !std::isfinite(hard) || soft < 0 ||
        hard <= soft || hard > 50.0)
        return fail("vibration_ramp");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("vibration_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard) return fail("vibration_speech_floor");
    for (double cap : {overheadCapHard, backCapHard, movementCapHard, beamSpreadCapHard})
        if (!d2::finite01(cap)) return fail("vibration_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30) return fail("vibration_strobe_cap");
    if (!d2::finite01(modifierBoost)) return fail("vibration_modifier_boost");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("vibration_max_dt");
    return true;
}

VibrationVerdict vibrationVerdict(const VibrationInput& in, const VibrationConfig& cfgIn) {
    VibrationConfig cfg = cfgIn.valid() ? cfgIn : VibrationConfig{};
    VibrationVerdict v;
    v.known = primaryKnown(in.vibrationMmS);
    if (!v.known) return v;
    double sev = 0;
    if (in.vibrationMmS > cfg.soft)
        sev = std::min(1.0, (in.vibrationMmS - cfg.soft) /
                                (cfg.hard - cfg.soft));
    // Modifier only ever adds alongside a non-zero primary report;
    // alone it is not a measurement and tightens nothing.
    if (in.vibrationMmS > 0 && d2::finite01(in.looseShare) &&
        in.looseShare > 0) {
        v.modifierApplied = true;
        sev = std::min(1.0, sev + cfg.modifierBoost * in.looseShare);
    }
    v.severity = sev;
    v.active = sev > 0;
    v.severe = sev >= 1.0 - 1e-12;
    if (v.active) {
        v.factor = 1.0 - sev * (1.0 - cfg.factorHard);
        v.overheadCap = rampCap(sev, cfg.overheadCapHard);
        v.backCap = rampCap(sev, cfg.backCapHard);
        v.movementCap = rampCap(sev, cfg.movementCapHard);
        v.beamSpreadCap = rampCap(sev, cfg.beamSpreadCapHard);
        if (sev > 0.5 + 1e-12) {  // flashing cap fades in, second half
            const double u = (sev - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    return v;
}

VibrationState VibrationGuard::makeState(std::vector<std::string> codes) const {
    VibrationState st;
    st.observedSec = observedSec_;
    st.shakingSec = activeSec_;
    st.severeSec = severeSec_;
    st.peakVibrationMmS = peak_;
    st.codes = std::move(codes);
    return st;
}
VibrationState VibrationGuard::state() const { return makeState({}); }

VibrationGuard::Guarded VibrationGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const VibrationInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = vibrationVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("vibration:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("vibration:vibration_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "vibration:strobe_capped_shaking_deck", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("vibration:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("vibration:blackout_held");
        return out;
    }
    if (out.verdict.active) {
        capZone(out.intent, d2::kZoneOverhead, out.verdict.overheadCap,
                "vibration:overhead_capped_shaking_deck", out.codes);
        capZone(out.intent, d2::kZoneBack, out.verdict.backCap,
                "vibration:back_capped_shaking_deck", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "vibration:movement_speed_capped_shaking_deck", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "vibration:movement_amplitude_capped_shaking_deck", out.codes);
        capField(out.intent.beamSpread, out.verdict.beamSpreadCap,
                 "vibration:beam_spread_capped_shaking_deck", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("vibration:severe_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("vibration:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("vibration:intensity_derated_shaking_deck");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("vibration:within_vibration_budget");
    return out;
}

VibrationState VibrationGuard::observe(d3::Situation19 kind, double dtSec,
                           const VibrationInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("vibration:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("vibration:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("vibration:dt_clamped");
    }
    VibrationVerdict v = vibrationVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.active) activeSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peak_ = std::max(peak_, in.vibrationMmS);
    if (v.severe) codes.push_back("vibration:severe_vibration");
    else if (v.active) codes.push_back("vibration:shaking_deck");
    return makeState(std::move(codes));
}

void VibrationGuard::reset() {
    observedSec_ = activeSec_ = severeSec_ = 0;
    peak_ = -1;  // never reported
}

std::string VibrationGuard::summary() const {
    std::ostringstream os;
    os << "vibration observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << activeSec_ << "s, severe " << severeSec_
       << "s, peak peakVibrationMmS " << peak_
       << "; caller-reported, not sensed)";
    return os.str();
}

std::string VibrationGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-vibration15 1 " << std::setprecision(17) << observedSec_
       << ' ' << activeSec_ << ' ' << severeSec_ << ' ' << peak_;
    return os.str();
}

std::optional<VibrationGuard> VibrationGuard::parse(const std::string& text,
                                        VibrationConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<VibrationGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    VibrationGuard gd(cfg);
    if (!(is >> magic >> version >> gd.observedSec_ >> gd.activeSec_
          >> gd.severeSec_ >> gd.peak_))
        return fail("vibration_parse");
    std::string extra;
    if (magic != "lumen-vibration15" || version != 1 || (is >> extra))
        return fail("vibration_parse");
    for (double v : {gd.observedSec_, gd.activeSec_, gd.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("vibration_parse_range");
    if (!std::isfinite(gd.peak_) || gd.peak_ < -1 ||
        gd.peak_ > 50.0)
        return fail("vibration_parse_range");
    if (gd.activeSec_ > gd.observedSec_ + 1e-9 ||
        gd.severeSec_ > gd.activeSec_ + 1e-9)
        return fail("vibration_parse_range");
    return gd;
}

} // namespace lumen::director15
