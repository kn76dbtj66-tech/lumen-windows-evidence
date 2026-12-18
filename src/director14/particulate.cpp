#include "lumen/director14/particulate.hpp"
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

bool ParticulateConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
if (!std::isfinite(pmSoftUgM3) || pmSoftUgM3 < 0 || pmSoftUgM3 > 1000)
        return fail("particulate_soft");
    if (!std::isfinite(pmHardUgM3) || pmHardUgM3 <= pmSoftUgM3 ||
        pmHardUgM3 > 2000) return fail("particulate_hard");
    if (!std::isfinite(confettiBoostUgM3) || confettiBoostUgM3 < 0 ||
        confettiBoostUgM3 > 1000) return fail("particulate_confetti_boost");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("particulate_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard)
        return fail("particulate_speech_floor");
    for (double cap : {overheadCapHard, backCapHard, movementCapHard,
                       beamSpreadCapHard})
        if (!d2::finite01(cap)) return fail("particulate_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30) return fail("particulate_strobe_cap");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("particulate_max_dt");
    return true;
}

ParticulateVerdict particulateVerdict(const ParticulateInput& in, const ParticulateConfig& cfgIn) {
    ParticulateConfig cfg = cfgIn.valid() ? cfgIn : ParticulateConfig{};
    ParticulateVerdict v;

    v.known = std::isfinite(in.pm25UgM3) && in.pm25UgM3 >= 0 &&
              in.pm25UgM3 <= 1000;
    if (!v.known) return v;
    double eff = in.pm25UgM3;
    if (d2::finite01(in.confettiAirborneShare))
        eff += in.confettiAirborneShare * cfg.confettiBoostUgM3;
    v.effectivePmUgM3 = eff;
    v.severe = eff >= cfg.pmHardUgM3;
    if (eff > cfg.pmSoftUgM3) {
        v.severity = std::min(1.0, (eff - cfg.pmSoftUgM3) /
                                       (cfg.pmHardUgM3 - cfg.pmSoftUgM3));
        const double t = v.severity;
        v.factor = 1.0 - t * (1.0 - cfg.factorHard);
        v.overheadCap = rampCap(t, cfg.overheadCapHard);
        v.backCap = rampCap(t, cfg.backCapHard);
        v.movementCap = rampCap(t, cfg.movementCapHard);
        v.beamSpreadCap = rampCap(t, cfg.beamSpreadCapHard);
        if (t > 0.5) {
            const double u = (t - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    v.dusty = v.severity > 0;
    return v;
}

ParticulateState ParticulateGuard::makeState(std::vector<std::string> codes) const {
    ParticulateState s;
    s.observedSec = observedSec_;
    s.dustySec = dustySec_;
    s.severeSec = severeSec_;
    s.peakEffectivePmUgM3 = peakEffectivePmUgM3_;
    s.codes = std::move(codes);
    return s;
}
ParticulateState ParticulateGuard::state() const { return makeState({}); }

ParticulateGuard::Guarded ParticulateGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const ParticulateInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = particulateVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("particulate:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("particulate:air_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "particulate:strobe_capped_dusty_air", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("particulate:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("particulate:blackout_held");
        return out;
    }
    if (out.verdict.dusty) {
        capZone(out.intent, d2::kZoneOverhead, out.verdict.overheadCap,
                "particulate:overhead_capped_dusty_air", out.codes);
        capZone(out.intent, d2::kZoneBack, out.verdict.backCap,
                "particulate:back_capped_dusty_air", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "particulate:movement_speed_capped_dusty_air", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "particulate:movement_amplitude_capped_dusty_air", out.codes);
        capField(out.intent.beamSpread, out.verdict.beamSpreadCap,
                 "particulate:beam_spread_capped_dusty_air", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("particulate:severe_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("particulate:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("particulate:intensity_derated_dusty_air");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("particulate:within_air_budget");
    return out;
}

ParticulateState ParticulateGuard::observe(d3::Situation19 kind, double dtSec,
                           const ParticulateInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("particulate:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("particulate:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("particulate:dt_clamped");
    }
    ParticulateVerdict v = particulateVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.dusty) dustySec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peakEffectivePmUgM3_ =
            std::max(peakEffectivePmUgM3_, v.effectivePmUgM3);
    if (v.severe) codes.push_back("particulate:severe_particulate");
    else if (v.dusty) codes.push_back("particulate:dusty_air");
    return makeState(std::move(codes));
}

void ParticulateGuard::reset() {
    observedSec_ = dustySec_ = severeSec_ = 0;
    peakEffectivePmUgM3_ = -1 /* -1 = never reported */;
}

std::string ParticulateGuard::summary() const {
    std::ostringstream os;
    os << "particulate observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << dustySec_ << "s, severe " << severeSec_
       << "s, peak peakEffectivePmUgM3 " << peakEffectivePmUgM3_
       << "; caller-reported, not sensed)";
    return os.str();
}

std::string ParticulateGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-particulate14 1 " << std::setprecision(17) << observedSec_
       << ' ' << dustySec_ << ' ' << severeSec_ << ' ' << peakEffectivePmUgM3_;
    return os.str();
}

std::optional<ParticulateGuard> ParticulateGuard::parse(const std::string& text,
                                        ParticulateConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<ParticulateGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    ParticulateGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.dustySec_ >> g.severeSec_ >> g.peakEffectivePmUgM3_))
        return fail("particulate_parse");
    std::string extra;
    if (magic != "lumen-particulate14" || version != 1 || (is >> extra))
        return fail("particulate_parse");
    for (double v : {g.observedSec_, g.dustySec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("particulate_parse_range");
    if (!std::isfinite(g.peakEffectivePmUgM3_) || g.peakEffectivePmUgM3_ < -1 ||
        g.peakEffectivePmUgM3_ > 2000)
        return fail("particulate_parse_range");
    if (g.dustySec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.dustySec_ + 1e-9)
        return fail("particulate_parse_range");
    return g;
}

} // namespace lumen::director14
