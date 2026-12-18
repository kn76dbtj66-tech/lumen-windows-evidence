#include "lumen/director13/heat.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director13 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
bool heatReported(double v) {
    return std::isfinite(v) && v >= -20 && v <= 60;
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

bool HeatConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(softHeatC) || softHeatC < -20 || softHeatC > 60)
        return fail("heat_soft_c");
    if (!std::isfinite(hardHeatC) || hardHeatC <= softHeatC ||
        hardHeatC > 70)
        return fail("heat_hard_c");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("heat_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard)
        return fail("heat_speech_floor");
    for (double cap : {audienceCapHard, movementCapHard})
        if (!d2::finite01(cap)) return fail("heat_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30)
        return fail("heat_strobe_cap");
    if (!d2::finite01(humidityAbove)) return fail("heat_humidity_above");
    if (!std::isfinite(humidityHeatPerUnit) ||
        humidityHeatPerUnit < 0 || humidityHeatPerUnit > 50)
        return fail("heat_humidity_per_unit");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("heat_max_dt");
    return true;
}

HeatVerdict heatVerdict(const HeatInput& in, const HeatConfig& cfgIn) {
    HeatConfig cfg = cfgIn.valid() ? cfgIn : HeatConfig{};
    HeatVerdict v;
    v.known = heatReported(in.heatIndexC);
    if (!v.known) return v;
    double eff = in.heatIndexC;
    if (d2::finite01(in.humidityFraction) &&
        in.humidityFraction > cfg.humidityAbove)
        eff += (in.humidityFraction - cfg.humidityAbove) *
               cfg.humidityHeatPerUnit;
    v.effectiveHeatC = eff;
    v.hot = eff > cfg.softHeatC;
    v.severeHeat = eff >= cfg.hardHeatC;
    if (v.hot) {
        v.severity = std::min(
            1.0, (eff - cfg.softHeatC) / (cfg.hardHeatC - cfg.softHeatC));
        const double t = v.severity;
        v.factor = 1.0 - t * (1.0 - cfg.factorHard);
        v.audienceCap = rampCap(t, cfg.audienceCapHard);
        v.movementCap = rampCap(t, cfg.movementCapHard);
        // Flashing cap fades in over the second half of the ramp.
        if (t > 0.5) {
            const double u = (t - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    return v;
}

HeatState HeatGuard::makeState(std::vector<std::string> codes) const {
    HeatState s;
    s.observedSec = observedSec_; s.hotSec = hotSec_;
    s.severeSec = severeSec_; s.peakEffectiveHeatC = peakEffectiveHeatC_;
    s.codes = std::move(codes);
    return s;
}
HeatState HeatGuard::state() const { return makeState({}); }

HeatGuard::Guarded HeatGuard::gate(const d2::Intent& granted,
                                   d3::Situation19 kind,
                                   const HeatInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = heatVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("heat:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("heat:climate_unknown");
        return out;
    }
    // Hot flashing cap binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "heat:strobe_capped_hot_room", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("heat:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("heat:blackout_held");
        return out;
    }
    if (out.verdict.hot) {
        capZone(out.intent, d2::kZoneAudience, out.verdict.audienceCap,
                "heat:audience_capped_hot_room", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "heat:movement_speed_capped_hot_room", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "heat:movement_amplitude_capped_hot_room", out.codes);
        if (out.verdict.severeHeat)
            out.codes.push_back("heat:severe_heat_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("heat:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("heat:intensity_derated_hot_room");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("heat:within_heat_budget");
    return out;
}

HeatState HeatGuard::observe(d3::Situation19 kind, double dtSec,
                             const HeatInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("heat:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("heat:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("heat:dt_clamped");
    }
    HeatVerdict v = heatVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.hot) hotSec_ += dt;
    if (v.severeHeat) severeSec_ += dt;
    if (v.known)
        peakEffectiveHeatC_ =
            std::max(peakEffectiveHeatC_, v.effectiveHeatC);
    if (v.severeHeat) codes.push_back("heat:severe_heat");
    else if (v.hot) codes.push_back("heat:hot_room");
    return makeState(std::move(codes));
}

void HeatGuard::reset() {
    observedSec_ = hotSec_ = severeSec_ = 0;
    peakEffectiveHeatC_ = -100;
}

std::string HeatGuard::summary() const {
    std::ostringstream os;
    os << "heat observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (hot " << hotSec_ << "s, severe "
       << severeSec_ << "s, peak effective " << peakEffectiveHeatC_
       << " C; caller-reported, not sensed)";
    return os.str();
}

std::string HeatGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-heat13 1 " << std::setprecision(17) << observedSec_
       << ' ' << hotSec_ << ' ' << severeSec_ << ' '
       << peakEffectiveHeatC_;
    return os.str();
}

std::optional<HeatGuard> HeatGuard::parse(const std::string& text,
                                          HeatConfig cfg,
                                          std::string* err) {
    auto fail = [&](const char* e) -> std::optional<HeatGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    HeatGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.hotSec_ >>
          g.severeSec_ >> g.peakEffectiveHeatC_))
        return fail("heat_parse");
    std::string extra;
    if (magic != "lumen-heat13" || version != 1 || (is >> extra))
        return fail("heat_parse");
    for (double v : {g.observedSec_, g.hotSec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("heat_parse_range");
    if (!std::isfinite(g.peakEffectiveHeatC_) ||
        (g.peakEffectiveHeatC_ < -20 && g.peakEffectiveHeatC_ != -100) ||
        g.peakEffectiveHeatC_ > 80)
        return fail("heat_parse_range");
    if (g.hotSec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.hotSec_ + 1e-9)
        return fail("heat_parse_range");
    return g;
}

} // namespace lumen::director13
