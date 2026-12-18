#include "lumen/director14/reflectance.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director14 {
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
} // namespace

bool ReflectanceConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
if (!d2::finite01(reflectSoft) || !d2::finite01(reflectHard) ||
        reflectHard <= reflectSoft) return fail("reflectance_ramp");
    if (!d2::finite01(glossyBoost)) return fail("reflectance_glossy_boost");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("reflectance_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard)
        return fail("reflectance_speech_floor");
    for (double cap : {frontCapHard, centerCapHard, contrastCapHard,
                       saturationCapHard, beamSpreadCapHard})
        if (!d2::finite01(cap)) return fail("reflectance_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30) return fail("reflectance_strobe_cap");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("reflectance_max_dt");
    return true;
}

ReflectanceVerdict reflectanceVerdict(const ReflectanceInput& in, const ReflectanceConfig& cfgIn) {
    ReflectanceConfig cfg = cfgIn.valid() ? cfgIn : ReflectanceConfig{};
    ReflectanceVerdict v;

    v.known = d2::finite01(in.reflectance);
    if (!v.known) return v;
    double eff = in.reflectance;
    if (d2::finite01(in.glossyShare))
        eff = std::min(1.0, eff + in.glossyShare * cfg.glossyBoost);
    v.effectiveReflectance = eff;
    v.severe = eff >= cfg.reflectHard;
    if (eff > cfg.reflectSoft) {
        v.severity = std::min(1.0, (eff - cfg.reflectSoft) /
                                       (cfg.reflectHard - cfg.reflectSoft));
        const double t = v.severity;
        v.factor = 1.0 - t * (1.0 - cfg.factorHard);
        v.frontCap = rampCap(t, cfg.frontCapHard);
        v.centerCap = rampCap(t, cfg.centerCapHard);
        v.contrastCap = rampCap(t, cfg.contrastCapHard);
        v.saturationCap = rampCap(t, cfg.saturationCapHard);
        v.beamSpreadCap = rampCap(t, cfg.beamSpreadCapHard);
        if (t > 0.5) {
            const double u = (t - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    v.brightSet = v.severity > 0;
    return v;
}

ReflectanceState ReflectanceGuard::makeState(std::vector<std::string> codes) const {
    ReflectanceState s;
    s.observedSec = observedSec_;
    s.brightSec = brightSec_;
    s.severeSec = severeSec_;
    s.peakEffectiveReflectance = peakEffectiveReflectance_;
    s.codes = std::move(codes);
    return s;
}
ReflectanceState ReflectanceGuard::state() const { return makeState({}); }

ReflectanceGuard::Guarded ReflectanceGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const ReflectanceInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = reflectanceVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("reflectance:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("reflectance:reflectance_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "reflectance:strobe_capped_bright_set", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("reflectance:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("reflectance:blackout_held");
        return out;
    }
    if (out.verdict.brightSet) {
        capZone(out.intent, d2::kZoneFront, out.verdict.frontCap,
                "reflectance:front_capped_bright_set", out.codes);
        capZone(out.intent, d2::kZoneCenter, out.verdict.centerCap,
                "reflectance:center_capped_bright_set", out.codes);
        capField(out.intent.contrast, out.verdict.contrastCap,
                 "reflectance:contrast_capped_bright_set", out.codes);
        capField(out.intent.saturation, out.verdict.saturationCap,
                 "reflectance:saturation_capped_bright_set", out.codes);
        capField(out.intent.beamSpread, out.verdict.beamSpreadCap,
                 "reflectance:beam_spread_capped_bright_set", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("reflectance:severe_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("reflectance:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("reflectance:intensity_derated_bright_set");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("reflectance:within_reflectance_budget");
    return out;
}

ReflectanceState ReflectanceGuard::observe(d3::Situation19 kind, double dtSec,
                           const ReflectanceInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("reflectance:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("reflectance:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("reflectance:dt_clamped");
    }
    ReflectanceVerdict v = reflectanceVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.brightSet) brightSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peakEffectiveReflectance_ =
            std::max(peakEffectiveReflectance_, v.effectiveReflectance);
    if (v.severe) codes.push_back("reflectance:severe_reflectance");
    else if (v.brightSet) codes.push_back("reflectance:bright_set");
    return makeState(std::move(codes));
}

void ReflectanceGuard::reset() {
    observedSec_ = brightSec_ = severeSec_ = 0;
    peakEffectiveReflectance_ = -1 /* -1 = never reported */;
}

std::string ReflectanceGuard::summary() const {
    std::ostringstream os;
    os << "reflectance observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << brightSec_ << "s, severe " << severeSec_
       << "s, peak peakEffectiveReflectance " << peakEffectiveReflectance_
       << "; caller-reported, not sensed)";
    return os.str();
}

std::string ReflectanceGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-reflect14 1 " << std::setprecision(17) << observedSec_
       << ' ' << brightSec_ << ' ' << severeSec_ << ' ' << peakEffectiveReflectance_;
    return os.str();
}

std::optional<ReflectanceGuard> ReflectanceGuard::parse(const std::string& text,
                                        ReflectanceConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<ReflectanceGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    ReflectanceGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.brightSec_ >> g.severeSec_ >> g.peakEffectiveReflectance_))
        return fail("reflectance_parse");
    std::string extra;
    if (magic != "lumen-reflect14" || version != 1 || (is >> extra))
        return fail("reflectance_parse");
    for (double v : {g.observedSec_, g.brightSec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("reflectance_parse_range");
    if (!std::isfinite(g.peakEffectiveReflectance_) || g.peakEffectiveReflectance_ < -1 ||
        g.peakEffectiveReflectance_ > 1)
        return fail("reflectance_parse_range");
    if (g.brightSec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.brightSec_ + 1e-9)
        return fail("reflectance_parse_range");
    return g;
}

} // namespace lumen::director14
