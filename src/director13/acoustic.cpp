#include "lumen/director13/acoustic.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director13 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
bool dbReported(double v) {
    return std::isfinite(v) && v >= 0 && v <= 140;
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

bool AcousticConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(defaultLimitDb) || defaultLimitDb < 0 ||
        defaultLimitDb > 140)
        return fail("acoustic_default_limit");
    if (!std::isfinite(hardExcessDb) || hardExcessDb <= 0 ||
        hardExcessDb > 60)
        return fail("acoustic_hard_excess");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("acoustic_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard)
        return fail("acoustic_speech_floor");
    for (double cap : {audienceCapHard, movementCapHard,
                       saturationCapHard})
        if (!d2::finite01(cap)) return fail("acoustic_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30)
        return fail("acoustic_strobe_cap");
    if (!d2::finite01(bassAbove)) return fail("acoustic_bass_above");
    if (!d2::finite01(bassSeverityBoost))
        return fail("acoustic_bass_boost");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("acoustic_max_dt");
    return true;
}

AcousticVerdict acousticVerdict(const AcousticInput& in,
                                const AcousticConfig& cfgIn) {
    AcousticConfig cfg = cfgIn.valid() ? cfgIn : AcousticConfig{};
    AcousticVerdict v;
    v.known = dbReported(in.boundarySplDb);
    if (!v.known) return v;
    const double limit = dbReported(in.limitDb) ? in.limitDb
                                                : cfg.defaultLimitDb;
    v.excessDb = in.boundarySplDb - limit;
    v.overLimit = v.excessDb > 0;
    v.severe = v.excessDb >= cfg.hardExcessDb;
    if (v.overLimit) {
        double severity =
            std::min(1.0, v.excessDb / cfg.hardExcessDb);
        // Bass carries: a bass-heavy report reads worse at the
        // same excess, but never creates severity under the limit.
        if (d2::finite01(in.bassFraction) &&
            in.bassFraction > cfg.bassAbove)
            severity = std::min(1.0, severity + cfg.bassSeverityBoost);
        v.severity = severity;
        v.factor = 1.0 - severity * (1.0 - cfg.factorHard);
        v.audienceCap = rampCap(severity, cfg.audienceCapHard);
        v.movementCap = rampCap(severity, cfg.movementCapHard);
        v.saturationCap = rampCap(severity, cfg.saturationCapHard);
        // Flashing cap fades in over the second half of the ramp.
        if (severity > 0.5) {
            const double u = (severity - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    return v;
}

AcousticState AcousticGuard::makeState(
    std::vector<std::string> codes) const {
    AcousticState s;
    s.observedSec = observedSec_; s.overLimitSec = overLimitSec_;
    s.severeSec = severeSec_; s.peakExcessDb = peakExcessDb_;
    s.peakSplDb = peakSplDb_; s.codes = std::move(codes);
    return s;
}
AcousticState AcousticGuard::state() const { return makeState({}); }

AcousticGuard::Guarded AcousticGuard::gate(const d2::Intent& granted,
                                           d3::Situation19 kind,
                                           const AcousticInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = acousticVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("acoustic:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("acoustic:boundary_unknown");
        return out;
    }
    // Over-limit flashing cap binds every non-emergency kind,
    // house and blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "acoustic:strobe_capped_over_limit", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("acoustic:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("acoustic:blackout_held");
        return out;
    }
    if (out.verdict.overLimit) {
        capZone(out.intent, d2::kZoneAudience, out.verdict.audienceCap,
                "acoustic:audience_capped_over_limit", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "acoustic:movement_speed_capped_over_limit", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "acoustic:movement_amplitude_capped_over_limit",
                 out.codes);
        capField(out.intent.saturation, out.verdict.saturationCap,
                 "acoustic:saturation_capped_over_limit", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("acoustic:severe_excess_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("acoustic:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("acoustic:intensity_derated_over_limit");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("acoustic:within_acoustic_budget");
    return out;
}

AcousticState AcousticGuard::observe(d3::Situation19 kind, double dtSec,
                                     const AcousticInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("acoustic:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("acoustic:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("acoustic:dt_clamped");
    }
    AcousticVerdict v = acousticVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.overLimit) overLimitSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) {
        peakExcessDb_ = std::max(peakExcessDb_, v.excessDb);
        peakSplDb_ = std::max(peakSplDb_, in.boundarySplDb);
    }
    if (v.severe) codes.push_back("acoustic:severe_excess");
    else if (v.overLimit) codes.push_back("acoustic:over_limit");
    return makeState(std::move(codes));
}

void AcousticGuard::reset() {
    observedSec_ = overLimitSec_ = severeSec_ = 0;
    peakExcessDb_ = -999;
    peakSplDb_ = -1;
}

std::string AcousticGuard::summary() const {
    std::ostringstream os;
    os << "acoustic observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (over limit " << overLimitSec_
       << "s, severe " << severeSec_ << "s, peak excess "
       << peakExcessDb_ << " dB, peak boundary " << peakSplDb_
       << " dB; caller-reported, not sensed)";
    return os.str();
}

std::string AcousticGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-acoustic13 1 " << std::setprecision(17) << observedSec_
       << ' ' << overLimitSec_ << ' ' << severeSec_ << ' '
       << peakExcessDb_ << ' ' << peakSplDb_;
    return os.str();
}

std::optional<AcousticGuard> AcousticGuard::parse(
    const std::string& text, AcousticConfig cfg, std::string* err) {
    auto fail = [&](const char* e) -> std::optional<AcousticGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    AcousticGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >>
          g.overLimitSec_ >> g.severeSec_ >> g.peakExcessDb_ >>
          g.peakSplDb_))
        return fail("acoustic_parse");
    std::string extra;
    if (magic != "lumen-acoustic13" || version != 1 || (is >> extra))
        return fail("acoustic_parse");
    for (double v : {g.observedSec_, g.overLimitSec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0)
            return fail("acoustic_parse_range");
    if (!std::isfinite(g.peakExcessDb_) ||
        (g.peakExcessDb_ < -140 && g.peakExcessDb_ != -999) ||
        g.peakExcessDb_ > 140)
        return fail("acoustic_parse_range");
    if (!std::isfinite(g.peakSplDb_) ||
        (g.peakSplDb_ < 0 && g.peakSplDb_ != -1) || g.peakSplDb_ > 140)
        return fail("acoustic_parse_range");
    if (g.overLimitSec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.overLimitSec_ + 1e-9)
        return fail("acoustic_parse_range");
    return g;
}

} // namespace lumen::director13
