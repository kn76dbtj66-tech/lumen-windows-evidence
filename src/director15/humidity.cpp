#include "lumen/director15/humidity.hpp"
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
    return std::isfinite(v) && v >= 0 && v <= 100.0;
}
} // namespace

bool HumidityConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(soft) || !std::isfinite(hard) || soft < 0 ||
        hard <= soft || hard > 100.0)
        return fail("humidity_ramp");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("humidity_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard) return fail("humidity_speech_floor");
    for (double cap : {floorCapHard, overheadCapHard, beamSpreadCapHard, movementCapHard})
        if (!d2::finite01(cap)) return fail("humidity_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30) return fail("humidity_strobe_cap");
    if (!d2::finite01(modifierBoost)) return fail("humidity_modifier_boost");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("humidity_max_dt");
    return true;
}

HumidityVerdict humidityVerdict(const HumidityInput& in, const HumidityConfig& cfgIn) {
    HumidityConfig cfg = cfgIn.valid() ? cfgIn : HumidityConfig{};
    HumidityVerdict v;
    v.known = primaryKnown(in.rhPct);
    if (!v.known) return v;
    double sev = 0;
    if (in.rhPct > cfg.soft)
        sev = std::min(1.0, (in.rhPct - cfg.soft) /
                                (cfg.hard - cfg.soft));
    // Modifier only ever adds alongside a non-zero primary report;
    // alone it is not a measurement and tightens nothing.
    if (in.rhPct > 0 && d2::finite01(in.condensationShare) &&
        in.condensationShare > 0) {
        v.modifierApplied = true;
        sev = std::min(1.0, sev + cfg.modifierBoost * in.condensationShare);
    }
    v.severity = sev;
    v.active = sev > 0;
    v.severe = sev >= 1.0 - 1e-12;
    if (v.active) {
        v.factor = 1.0 - sev * (1.0 - cfg.factorHard);
        v.floorCap = rampCap(sev, cfg.floorCapHard);
        v.overheadCap = rampCap(sev, cfg.overheadCapHard);
        v.beamSpreadCap = rampCap(sev, cfg.beamSpreadCapHard);
        v.movementCap = rampCap(sev, cfg.movementCapHard);
        if (sev > 0.5 + 1e-12) {  // flashing cap fades in, second half
            const double u = (sev - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    return v;
}

HumidityState HumidityGuard::makeState(std::vector<std::string> codes) const {
    HumidityState st;
    st.observedSec = observedSec_;
    st.dampSec = activeSec_;
    st.severeSec = severeSec_;
    st.peakRhPct = peak_;
    st.codes = std::move(codes);
    return st;
}
HumidityState HumidityGuard::state() const { return makeState({}); }

HumidityGuard::Guarded HumidityGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const HumidityInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = humidityVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("humidity:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("humidity:humidity_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "humidity:strobe_capped_damp_room", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("humidity:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("humidity:blackout_held");
        return out;
    }
    if (out.verdict.active) {
        capZone(out.intent, d2::kZoneFloor, out.verdict.floorCap,
                "humidity:floor_capped_damp_room", out.codes);
        capZone(out.intent, d2::kZoneOverhead, out.verdict.overheadCap,
                "humidity:overhead_capped_damp_room", out.codes);
        capField(out.intent.beamSpread, out.verdict.beamSpreadCap,
                 "humidity:beam_spread_capped_damp_room", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "humidity:movement_speed_capped_damp_room", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "humidity:movement_amplitude_capped_damp_room", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("humidity:severe_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("humidity:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("humidity:intensity_derated_damp_room");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("humidity:within_humidity_budget");
    return out;
}

HumidityState HumidityGuard::observe(d3::Situation19 kind, double dtSec,
                           const HumidityInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("humidity:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("humidity:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("humidity:dt_clamped");
    }
    HumidityVerdict v = humidityVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.active) activeSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peak_ = std::max(peak_, in.rhPct);
    if (v.severe) codes.push_back("humidity:severe_humidity");
    else if (v.active) codes.push_back("humidity:damp_room");
    return makeState(std::move(codes));
}

void HumidityGuard::reset() {
    observedSec_ = activeSec_ = severeSec_ = 0;
    peak_ = -1;  // never reported
}

std::string HumidityGuard::summary() const {
    std::ostringstream os;
    os << "humidity observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << activeSec_ << "s, severe " << severeSec_
       << "s, peak peakRhPct " << peak_
       << "; caller-reported, not sensed)";
    return os.str();
}

std::string HumidityGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-humidity15 1 " << std::setprecision(17) << observedSec_
       << ' ' << activeSec_ << ' ' << severeSec_ << ' ' << peak_;
    return os.str();
}

std::optional<HumidityGuard> HumidityGuard::parse(const std::string& text,
                                        HumidityConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<HumidityGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    HumidityGuard gd(cfg);
    if (!(is >> magic >> version >> gd.observedSec_ >> gd.activeSec_
          >> gd.severeSec_ >> gd.peak_))
        return fail("humidity_parse");
    std::string extra;
    if (magic != "lumen-humidity15" || version != 1 || (is >> extra))
        return fail("humidity_parse");
    for (double v : {gd.observedSec_, gd.activeSec_, gd.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("humidity_parse_range");
    if (!std::isfinite(gd.peak_) || gd.peak_ < -1 ||
        gd.peak_ > 100.0)
        return fail("humidity_parse_range");
    if (gd.activeSec_ > gd.observedSec_ + 1e-9 ||
        gd.severeSec_ > gd.activeSec_ + 1e-9)
        return fail("humidity_parse_range");
    return gd;
}

} // namespace lumen::director15
