#include "lumen/director16/revolve.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director16 {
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
    return std::isfinite(v) && v >= 0 && v <= 6.0;
}
} // namespace

bool RevolveConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(soft) || !std::isfinite(hard) || soft < 0 ||
        hard <= soft || hard > 6.0)
        return fail("revolve_ramp");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("revolve_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard) return fail("revolve_speech_floor");
    for (double cap : {movementCapHard, beamSpreadCapHard, frontCapHard, centerCapHard})
        if (!d2::finite01(cap)) return fail("revolve_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30) return fail("revolve_strobe_cap");
    if (!d2::finite01(modifierBoost)) return fail("revolve_modifier_boost");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("revolve_max_dt");
    return true;
}

RevolveVerdict revolveVerdict(const RevolveInput& in, const RevolveConfig& cfgIn) {
    RevolveConfig cfg = cfgIn.valid() ? cfgIn : RevolveConfig{};
    RevolveVerdict v;
    v.known = primaryKnown(in.revolveRpm);
    if (!v.known) return v;
    double sev = 0;
    if (in.revolveRpm > cfg.soft)
        sev = std::min(1.0, (in.revolveRpm - cfg.soft) /
                                (cfg.hard - cfg.soft));
    // Modifier only ever adds alongside a non-zero primary report;
    // alone it is not a measurement and tightens nothing.
    if (in.revolveRpm > 0 && d2::finite01(in.riderShare) &&
        in.riderShare > 0) {
        v.modifierApplied = true;
        sev = std::min(1.0, sev + cfg.modifierBoost * in.riderShare);
    }
    v.severity = sev;
    v.active = sev > 0;
    v.severe = sev >= 1.0 - 1e-12;
    if (v.active) {
        v.factor = 1.0 - sev * (1.0 - cfg.factorHard);
        v.movementCap = rampCap(sev, cfg.movementCapHard);
        v.beamSpreadCap = rampCap(sev, cfg.beamSpreadCapHard);
        v.frontCap = rampCap(sev, cfg.frontCapHard);
        v.centerCap = rampCap(sev, cfg.centerCapHard);
        if (sev > 0.5 + 1e-12) {  // flashing cap fades in, second half
            const double u = (sev - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    return v;
}

RevolveState RevolveGuard::makeState(std::vector<std::string> codes) const {
    RevolveState st;
    st.observedSec = observedSec_;
    st.revolveSec = activeSec_;
    st.severeSec = severeSec_;
    st.peakRevolveRpm = peak_;
    st.codes = std::move(codes);
    return st;
}
RevolveState RevolveGuard::state() const { return makeState({}); }

RevolveGuard::Guarded RevolveGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const RevolveInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = revolveVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("revolve:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("revolve:revolve_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "revolve:strobe_capped_turning_revolve", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("revolve:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("revolve:blackout_held");
        return out;
    }
    if (out.verdict.active) {
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "revolve:movement_speed_capped_turning_revolve", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "revolve:movement_amplitude_capped_turning_revolve", out.codes);
        capField(out.intent.beamSpread, out.verdict.beamSpreadCap,
                 "revolve:beam_spread_capped_turning_revolve", out.codes);
        capZone(out.intent, d2::kZoneFront, out.verdict.frontCap,
                "revolve:front_capped_turning_revolve", out.codes);
        capZone(out.intent, d2::kZoneCenter, out.verdict.centerCap,
                "revolve:center_capped_turning_revolve", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("revolve:severe_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("revolve:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("revolve:intensity_derated_turning_revolve");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("revolve:within_revolve_budget");
    return out;
}

RevolveState RevolveGuard::observe(d3::Situation19 kind, double dtSec,
                           const RevolveInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("revolve:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("revolve:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("revolve:dt_clamped");
    }
    RevolveVerdict v = revolveVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.active) activeSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peak_ = std::max(peak_, in.revolveRpm);
    if (v.severe) codes.push_back("revolve:severe_revolve");
    else if (v.active) codes.push_back("revolve:revolve_turning");
    return makeState(std::move(codes));
}

void RevolveGuard::reset() {
    observedSec_ = activeSec_ = severeSec_ = 0;
    peak_ = -1;  // never reported
}

std::string RevolveGuard::summary() const {
    std::ostringstream os;
    os << "revolve observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << activeSec_ << "s, severe " << severeSec_
       << "s, peak peakRevolveRpm " << peak_
       << "; caller-reported, not sensed, camera optional)";
    return os.str();
}

std::string RevolveGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-revolve16 1 " << std::setprecision(17) << observedSec_
       << ' ' << activeSec_ << ' ' << severeSec_ << ' ' << peak_;
    return os.str();
}

std::optional<RevolveGuard> RevolveGuard::parse(const std::string& text,
                                        RevolveConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<RevolveGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    RevolveGuard gd(cfg);
    if (!(is >> magic >> version >> gd.observedSec_ >> gd.activeSec_
          >> gd.severeSec_ >> gd.peak_))
        return fail("revolve_parse");
    std::string extra;
    if (magic != "lumen-revolve16" || version != 1 || (is >> extra))
        return fail("revolve_parse");
    for (double v : {gd.observedSec_, gd.activeSec_, gd.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("revolve_parse_range");
    if (!std::isfinite(gd.peak_) || gd.peak_ < -1 ||
        gd.peak_ > 6.0)
        return fail("revolve_parse_range");
    if (gd.activeSec_ > gd.observedSec_ + 1e-9 ||
        gd.severeSec_ > gd.activeSec_ + 1e-9)
        return fail("revolve_parse_range");
    return gd;
}

} // namespace lumen::director16
