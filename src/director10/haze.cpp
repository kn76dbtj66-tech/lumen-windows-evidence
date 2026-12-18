#include "lumen/director10/haze.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director10 {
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
} // namespace

bool HazeConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(initialDensity)) return fail("haze_initial");
    if (!std::isfinite(decayTauSec) || decayTauSec <= 0 ||
        decayTauSec > 86400)
        return fail("haze_tau");
    if (!d2::finite01(thinBelow) || !d2::finite01(thickAbove) ||
        thinBelow >= thickAbove)
        return fail("haze_thresholds");
    if (!d2::finite01(narrowBeamBelow)) return fail("haze_narrow_beam");
    for (double cap : {thinMovementCap, thinContrastCap, thickContrastCap,
                       thickSaturationCap, thickAudienceCap})
        if (!d2::finite01(cap)) return fail("haze_caps");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("haze_max_dt");
    return true;
}

HazeState HazeGuard::makeState(std::vector<std::string> codes) const {
    HazeState s;
    s.density = density_; s.peakDensity = peakDensity_;
    s.observedSec = observedSec_; s.thinSec = thinSec_;
    s.thickSec = thickSec_; s.burstCount = bursts_;
    s.codes = std::move(codes);
    return s;
}
HazeState HazeGuard::state() const { return makeState({}); }

HazeGuard::Guarded HazeGuard::gate(const d2::Intent& granted,
                                   d3::Situation19 kind) const {
    Guarded out;
    out.intent = granted;
    out.density = density_;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("haze:emergency_passthrough");
        return out;
    }
    const bool thick = density_ > cfg_.thickAbove;
    const bool thin = density_ < cfg_.thinBelow;
    if (thick && std::isfinite(out.intent.strobeHz) &&
        out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
        out.codes.push_back("haze:strobe_removed_thick");
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("haze:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("haze:blackout_held");
        return out;
    }
    if (thick) {
        capField(out.intent.contrast, cfg_.thickContrastCap,
                 "haze:contrast_capped_thick", out.codes);
        capField(out.intent.saturation, cfg_.thickSaturationCap,
                 "haze:saturation_capped_thick", out.codes);
        auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
        if (aud != out.intent.zoneWeights.end())
            capField(aud->second, cfg_.thickAudienceCap,
                     "haze:audience_capped_thick", out.codes);
        if (out.codes.empty())
            out.codes.push_back("haze:thick_air_labelled");
        return out;
    }
    if (thin) {
        const bool narrow = std::isfinite(granted.beamSpread) &&
                            granted.beamSpread < cfg_.narrowBeamBelow;
        if (narrow) {
            // Beams with nothing to travel through: cap the
            // invisible motion and the harsh separation, record
            // the shortfall — never compensate with intensity.
            out.unmetAtmosphere = true;
            capField(out.intent.movementAmplitude, cfg_.thinMovementCap,
                     "haze:movement_capped_thin", out.codes);
            capField(out.intent.contrast, cfg_.thinContrastCap,
                     "haze:contrast_capped_thin", out.codes);
            out.codes.push_back("haze:unmet_atmosphere_demand");
        } else {
            out.codes.push_back("haze:thin_air_wide_beams_ok");
        }
        return out;
    }
    out.codes.push_back("haze:within_atmosphere_budget");
    return out;
}

HazeState HazeGuard::observe(const d2::Intent& shown,
                             d3::Situation19 kind, double dtSec,
                             double refill) {
    (void)shown;
    std::vector<std::string> codes;
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("haze:invalid_dt_ignored");
        dt = 0;
    } else if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("haze:dt_clamped");
    }
    if (dt > 0) {
        if (kind != d3::Situation19::Emergency) {
            if (density_ < cfg_.thinBelow) thinSec_ += dt;
            if (density_ > cfg_.thickAbove) thickSec_ += dt;
            observedSec_ += dt;
        }
        density_ *= std::exp(-dt / cfg_.decayTauSec);
    }
    if (std::isfinite(refill) && refill > 0) {
        density_ = std::min(1.0, density_ + std::min(refill, 1.0));
        ++bursts_;
        codes.push_back("haze:burst_reported");
    } else if (!std::isfinite(refill) || refill < 0) {
        codes.push_back("haze:invalid_refill_ignored");
    }
    density_ = d2::clamp01(density_);
    peakDensity_ = std::max(peakDensity_, density_);
    if (density_ > cfg_.thickAbove) codes.push_back("haze:air_thick");
    else if (density_ < cfg_.thinBelow) codes.push_back("haze:air_thin");
    return makeState(std::move(codes));
}

void HazeGuard::reset() {
    density_ = peakDensity_ = cfg_.initialDensity;
    observedSec_ = thinSec_ = thickSec_ = 0;
    bursts_ = 0;
}

std::string HazeGuard::summary() const {
    std::ostringstream os;
    os << "haze density " << std::fixed << std::setprecision(3) << density_
       << " (thin " << thinSec_ << "s, thick " << thickSec_
       << "s, bursts " << bursts_ << "; parametric, not sensed)";
    return os.str();
}

std::string HazeGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-haze10 1 " << std::setprecision(17) << density_ << ' '
       << peakDensity_ << ' ' << observedSec_ << ' ' << thinSec_ << ' '
       << thickSec_ << ' ' << bursts_;
    return os.str();
}

std::optional<HazeGuard> HazeGuard::parse(const std::string& text,
                                          HazeConfig cfg, std::string* err) {
    auto fail = [&](const char* e) -> std::optional<HazeGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    HazeGuard g(cfg);
    if (!(is >> magic >> version >> g.density_ >> g.peakDensity_ >>
          g.observedSec_ >> g.thinSec_ >> g.thickSec_ >> g.bursts_))
        return fail("haze_parse");
    std::string extra;
    if (magic != "lumen-haze10" || version != 1 || (is >> extra))
        return fail("haze_parse");
    if (!d2::finite01(g.density_) || !d2::finite01(g.peakDensity_) ||
        g.peakDensity_ < g.density_)
        return fail("haze_parse_range");
    for (double v : {g.observedSec_, g.thinSec_, g.thickSec_})
        if (!std::isfinite(v) || v < 0) return fail("haze_parse_range");
    if (g.thinSec_ + g.thickSec_ > g.observedSec_ + 1e-9 || g.bursts_ < 0)
        return fail("haze_parse_range");
    return g;
}

} // namespace lumen::director10
