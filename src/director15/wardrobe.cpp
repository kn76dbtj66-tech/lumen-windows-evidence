#include "lumen/director15/wardrobe.hpp"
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
    return std::isfinite(v) && v >= 0 && v <= 1.0;
}
} // namespace

bool WardrobeConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(soft) || !std::isfinite(hard) || soft < 0 ||
        hard <= soft || hard > 1.0)
        return fail("wardrobe_ramp");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("wardrobe_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard) return fail("wardrobe_speech_floor");
    for (double cap : {frontCapHard, centerCapHard, saturationCapHard, movementCapHard})
        if (!d2::finite01(cap)) return fail("wardrobe_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30) return fail("wardrobe_strobe_cap");
    if (!d2::finite01(modifierBoost)) return fail("wardrobe_modifier_boost");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("wardrobe_max_dt");
    return true;
}

WardrobeVerdict wardrobeVerdict(const WardrobeInput& in, const WardrobeConfig& cfgIn) {
    WardrobeConfig cfg = cfgIn.valid() ? cfgIn : WardrobeConfig{};
    WardrobeVerdict v;
    v.known = primaryKnown(in.reflectiveShare);
    if (!v.known) return v;
    double sev = 0;
    if (in.reflectiveShare > cfg.soft)
        sev = std::min(1.0, (in.reflectiveShare - cfg.soft) /
                                (cfg.hard - cfg.soft));
    // Modifier only ever adds alongside a non-zero primary report;
    // alone it is not a measurement and tightens nothing.
    if (in.reflectiveShare > 0 && d2::finite01(in.uvReactiveShare) &&
        in.uvReactiveShare > 0) {
        v.modifierApplied = true;
        sev = std::min(1.0, sev + cfg.modifierBoost * in.uvReactiveShare);
    }
    v.severity = sev;
    v.active = sev > 0;
    v.severe = sev >= 1.0 - 1e-12;
    if (v.active) {
        v.factor = 1.0 - sev * (1.0 - cfg.factorHard);
        v.frontCap = rampCap(sev, cfg.frontCapHard);
        v.centerCap = rampCap(sev, cfg.centerCapHard);
        v.saturationCap = rampCap(sev, cfg.saturationCapHard);
        v.movementCap = rampCap(sev, cfg.movementCapHard);
        if (sev > 0.5 + 1e-12) {  // flashing cap fades in, second half
            const double u = (sev - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    return v;
}

WardrobeState WardrobeGuard::makeState(std::vector<std::string> codes) const {
    WardrobeState st;
    st.observedSec = observedSec_;
    st.reflectiveSec = activeSec_;
    st.severeSec = severeSec_;
    st.peakReflectiveShare = peak_;
    st.codes = std::move(codes);
    return st;
}
WardrobeState WardrobeGuard::state() const { return makeState({}); }

WardrobeGuard::Guarded WardrobeGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const WardrobeInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = wardrobeVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("wardrobe:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("wardrobe:wardrobe_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "wardrobe:strobe_capped_reflective_wardrobe", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("wardrobe:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("wardrobe:blackout_held");
        return out;
    }
    if (out.verdict.active) {
        capZone(out.intent, d2::kZoneFront, out.verdict.frontCap,
                "wardrobe:front_capped_reflective_wardrobe", out.codes);
        capZone(out.intent, d2::kZoneCenter, out.verdict.centerCap,
                "wardrobe:center_capped_reflective_wardrobe", out.codes);
        capField(out.intent.saturation, out.verdict.saturationCap,
                 "wardrobe:saturation_capped_reflective_wardrobe", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "wardrobe:movement_speed_capped_reflective_wardrobe", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "wardrobe:movement_amplitude_capped_reflective_wardrobe", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("wardrobe:severe_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("wardrobe:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("wardrobe:intensity_derated_reflective_wardrobe");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("wardrobe:within_wardrobe_budget");
    return out;
}

WardrobeState WardrobeGuard::observe(d3::Situation19 kind, double dtSec,
                           const WardrobeInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("wardrobe:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("wardrobe:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("wardrobe:dt_clamped");
    }
    WardrobeVerdict v = wardrobeVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.active) activeSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peak_ = std::max(peak_, in.reflectiveShare);
    if (v.severe) codes.push_back("wardrobe:severe_wardrobe");
    else if (v.active) codes.push_back("wardrobe:reflective_wardrobe");
    return makeState(std::move(codes));
}

void WardrobeGuard::reset() {
    observedSec_ = activeSec_ = severeSec_ = 0;
    peak_ = -1;  // never reported
}

std::string WardrobeGuard::summary() const {
    std::ostringstream os;
    os << "wardrobe observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << activeSec_ << "s, severe " << severeSec_
       << "s, peak peakReflectiveShare " << peak_
       << "; caller-reported, not sensed)";
    return os.str();
}

std::string WardrobeGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-wardrobe15 1 " << std::setprecision(17) << observedSec_
       << ' ' << activeSec_ << ' ' << severeSec_ << ' ' << peak_;
    return os.str();
}

std::optional<WardrobeGuard> WardrobeGuard::parse(const std::string& text,
                                        WardrobeConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<WardrobeGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    WardrobeGuard gd(cfg);
    if (!(is >> magic >> version >> gd.observedSec_ >> gd.activeSec_
          >> gd.severeSec_ >> gd.peak_))
        return fail("wardrobe_parse");
    std::string extra;
    if (magic != "lumen-wardrobe15" || version != 1 || (is >> extra))
        return fail("wardrobe_parse");
    for (double v : {gd.observedSec_, gd.activeSec_, gd.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("wardrobe_parse_range");
    if (!std::isfinite(gd.peak_) || gd.peak_ < -1 ||
        gd.peak_ > 1.0)
        return fail("wardrobe_parse_range");
    if (gd.activeSec_ > gd.observedSec_ + 1e-9 ||
        gd.severeSec_ > gd.activeSec_ + 1e-9)
        return fail("wardrobe_parse_range");
    return gd;
}

} // namespace lumen::director15
