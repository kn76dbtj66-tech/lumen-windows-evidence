#include "lumen/director11/weather.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director11 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
bool reported(double v) { return std::isfinite(v) && v >= 0; }
void capField(double& field, double ceiling, const char* code,
              std::vector<std::string>& codes) {
    if (std::isfinite(field) && field > ceiling) {
        field = ceiling;
        codes.push_back(code);
    }
}
void removeStrobe(d2::Intent& in, const char* code,
                  std::vector<std::string>& codes) {
    if (std::isfinite(in.strobeHz) && in.strobeHz > 0) {
        in.strobeHz = 0;
        if (in.movement == d2::Movement::StrobeBurst)
            in.movement = d2::Movement::BeatPulse;
        codes.push_back(code);
    }
}
} // namespace

bool WeatherConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(windSoftMs) || windSoftMs <= 0 || windSoftMs > 60)
        return fail("weather_wind_soft");
    if (!std::isfinite(windHardMs) || windHardMs <= windSoftMs ||
        windHardMs > 80)
        return fail("weather_wind_hard");
    if (!d2::finite01(windMovementCapHard))
        return fail("weather_wind_cap");
    if (!std::isfinite(rainSoftMmH) || rainSoftMmH <= 0 ||
        rainSoftMmH > 100)
        return fail("weather_rain_soft");
    if (!std::isfinite(rainHardMmH) || rainHardMmH <= rainSoftMmH ||
        rainHardMmH > 500)
        return fail("weather_rain_hard");
    for (double cap : {rainContrastCap, rainSaturationCap,
                       rainAudienceCap, lightningAudienceCap,
                       lightningMovementCap})
        if (!d2::finite01(cap)) return fail("weather_caps");
    if (!std::isfinite(lightningNearKm) || lightningNearKm <= 0 ||
        lightningNearKm > 100)
        return fail("weather_lightning_km");
    if (!d2::finite01(lightningFactor) || lightningFactor <= 0)
        return fail("weather_lightning_factor");
    if (!d2::finite01(lightningSpeechFloor) ||
        lightningSpeechFloor < lightningFactor)
        return fail("weather_lightning_speech_floor");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("weather_max_dt");
    return true;
}

WeatherVerdict weatherVerdict(const WeatherInput& in,
                              const WeatherConfig& cfgIn) {
    WeatherConfig cfg = cfgIn.valid() ? cfgIn : WeatherConfig{};
    WeatherVerdict v;
    v.known = reported(in.windMs) || reported(in.rainMmH) ||
              reported(in.lightningKm);
    if (reported(in.windMs)) {
        v.windy = in.windMs >= cfg.windSoftMs;
        v.stormWind = in.windMs >= cfg.windHardMs;
        if (v.windy) {
            double t = std::min(1.0, (in.windMs - cfg.windSoftMs) /
                                         (cfg.windHardMs - cfg.windSoftMs));
            v.movementCap = std::min(
                v.movementCap,
                1.0 - t * (1.0 - cfg.windMovementCapHard));
        }
    }
    if (reported(in.rainMmH)) {
        v.raining = in.rainMmH >= cfg.rainSoftMmH;
        v.heavyRain = in.rainMmH >= cfg.rainHardMmH;
    }
    if (reported(in.lightningKm) &&
        in.lightningKm <= cfg.lightningNearKm) {
        v.lightningNear = true;
        v.factor = cfg.lightningFactor;
        v.movementCap = std::min(v.movementCap,
                                 cfg.lightningMovementCap);
    }
    return v;
}

WeatherState WeatherGuard::makeState(
    std::vector<std::string> codes) const {
    WeatherState s;
    s.observedSec = observedSec_; s.windySec = windySec_;
    s.rainSec = rainSec_; s.lightningSec = lightningSec_;
    s.peakWindMs = peakWindMs_; s.codes = std::move(codes);
    return s;
}
WeatherState WeatherGuard::state() const { return makeState({}); }

WeatherGuard::Guarded WeatherGuard::gate(const d2::Intent& granted,
                                         d3::Situation19 kind,
                                         const WeatherInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = weatherVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("weather:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("weather:conditions_unknown");
        return out;
    }
    // Lightning strobe removal binds every non-emergency kind,
    // house and blackout included.
    if (out.verdict.lightningNear)
        removeStrobe(out.intent, "weather:strobe_removed_lightning",
                     out.codes);
    if (d3::isHouse19(kind)) {
        out.codes.push_back("weather:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("weather:blackout_held");
        return out;
    }
    if (out.verdict.windy || out.verdict.lightningNear) {
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 out.verdict.lightningNear
                     ? "weather:movement_capped_lightning"
                     : "weather:movement_capped_wind",
                 out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 out.verdict.lightningNear
                     ? "weather:movement_capped_lightning"
                     : "weather:movement_capped_wind",
                 out.codes);
        if (out.verdict.stormWind)
            out.codes.push_back("weather:storm_wind_labelled");
    }
    if (out.verdict.raining) {
        capField(out.intent.contrast, cfg_.rainContrastCap,
                 "weather:contrast_capped_rain", out.codes);
        capField(out.intent.saturation, cfg_.rainSaturationCap,
                 "weather:saturation_capped_rain", out.codes);
        if (out.verdict.heavyRain) {
            auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
            if (aud != out.intent.zoneWeights.end())
                capField(aud->second, cfg_.rainAudienceCap,
                         "weather:audience_capped_heavy_rain",
                         out.codes);
        }
    }
    if (out.verdict.lightningNear) {
        auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
        if (aud != out.intent.zoneWeights.end())
            capField(aud->second, cfg_.lightningAudienceCap,
                     "weather:audience_capped_lightning", out.codes);
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.lightningSpeechFloor) {
            factor = cfg_.lightningSpeechFloor;
            out.codes.push_back("weather:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity) && factor < 1.0) {
            out.intent.intensity *= factor;
            out.codes.push_back("weather:lightning_derated");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("weather:within_weather_budget");
    return out;
}

WeatherState WeatherGuard::observe(d3::Situation19 kind, double dtSec,
                                   const WeatherInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("weather:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("weather:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("weather:dt_clamped");
    }
    WeatherVerdict v = weatherVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.windy) windySec_ += dt;
    if (v.raining) rainSec_ += dt;
    if (v.lightningNear) lightningSec_ += dt;
    if (reported(in.windMs))
        peakWindMs_ = std::max(peakWindMs_, in.windMs);
    if (v.lightningNear) codes.push_back("weather:lightning_near");
    else if (v.stormWind) codes.push_back("weather:storm_wind");
    else if (v.heavyRain) codes.push_back("weather:heavy_rain");
    return makeState(std::move(codes));
}

void WeatherGuard::reset() {
    observedSec_ = windySec_ = rainSec_ = lightningSec_ = 0;
    peakWindMs_ = 0;
}

std::string WeatherGuard::summary() const {
    std::ostringstream os;
    os << "weather observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (windy " << windySec_ << "s, rain "
       << rainSec_ << "s, lightning " << lightningSec_
       << "s, peak wind " << peakWindMs_
       << " m/s; caller-reported, not sensed)";
    return os.str();
}

std::string WeatherGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-weather11 1 " << std::setprecision(17) << observedSec_
       << ' ' << windySec_ << ' ' << rainSec_ << ' ' << lightningSec_
       << ' ' << peakWindMs_;
    return os.str();
}

std::optional<WeatherGuard> WeatherGuard::parse(const std::string& text,
                                                WeatherConfig cfg,
                                                std::string* err) {
    auto fail = [&](const char* e) -> std::optional<WeatherGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    WeatherGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.windySec_ >>
          g.rainSec_ >> g.lightningSec_ >> g.peakWindMs_))
        return fail("weather_parse");
    std::string extra;
    if (magic != "lumen-weather11" || version != 1 || (is >> extra))
        return fail("weather_parse");
    for (double v : {g.observedSec_, g.windySec_, g.rainSec_,
                     g.lightningSec_, g.peakWindMs_})
        if (!std::isfinite(v) || v < 0) return fail("weather_parse_range");
    if (g.windySec_ > g.observedSec_ + 1e-9 ||
        g.rainSec_ > g.observedSec_ + 1e-9 ||
        g.lightningSec_ > g.observedSec_ + 1e-9 || g.peakWindMs_ > 200)
        return fail("weather_parse_range");
    return g;
}

} // namespace lumen::director11
