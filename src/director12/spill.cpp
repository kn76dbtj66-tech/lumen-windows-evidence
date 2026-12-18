#include "lumen/director12/spill.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director12 {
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
void capZone(d2::Intent& in, const char* zone, double ceiling,
             const char* code, std::vector<std::string>& codes) {
    auto it = in.zoneWeights.find(zone);
    if (it != in.zoneWeights.end()) capField(it->second, ceiling, code, codes);
}
// Sensitive receptors read the same physical distance as closer:
// house policy, not a regulatory weighting.
double sensitivity(ReceptorKind k) {
    switch (k) {
        case ReceptorKind::Hospital: return 1.5;
        case ReceptorKind::NatureReserve: return 1.4;
        case ReceptorKind::Road: return 1.2;
        default: return 1.0;
    }
}
} // namespace

const char* toString(ReceptorKind r) {
    switch (r) {
        case ReceptorKind::Residence: return "residence";
        case ReceptorKind::Hospital: return "hospital";
        case ReceptorKind::NatureReserve: return "nature_reserve";
        case ReceptorKind::Road: return "road";
        default: return "unknown";
    }
}
std::optional<ReceptorKind> parseReceptorKind(const std::string& id) {
    for (ReceptorKind r : {ReceptorKind::Unknown, ReceptorKind::Residence,
                           ReceptorKind::Hospital,
                           ReceptorKind::NatureReserve, ReceptorKind::Road})
        if (id == toString(r)) return r;
    return std::nullopt;
}

bool SpillConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(nearM) || nearM <= 0 || nearM > 5000)
        return fail("spill_near_m");
    if (!std::isfinite(farM) || farM <= nearM || farM > 20000)
        return fail("spill_far_m");
    for (double cap : {zoneCapNear, beamCapNear, skyGlowOverheadCap,
                       skyGlowBeamCap})
        if (!d2::finite01(cap)) return fail("spill_caps");
    if (!d2::finite01(factorNear) || factorNear <= 0)
        return fail("spill_factor_near");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorNear)
        return fail("spill_speech_floor");
    if (!std::isfinite(strobeCapNearHz) || strobeCapNearHz < 0 ||
        strobeCapNearHz > 30)
        return fail("spill_strobe_cap");
    if (!d2::finite01(skyGlowAbove)) return fail("spill_sky_glow_above");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("spill_max_dt");
    return true;
}

SpillVerdict spillVerdict(const SpillInput& in, const SpillConfig& cfgIn) {
    SpillConfig cfg = cfgIn.valid() ? cfgIn : SpillConfig{};
    SpillVerdict v;
    const bool distKnown = reported(in.receptorDistanceM);
    const bool upKnown = reported(in.upwardFraction) &&
                         in.upwardFraction <= 1.0;
    v.known = distKnown || upKnown;
    if (distKnown) {
        const double eff = in.receptorDistanceM / sensitivity(in.kind);
        v.near = eff < cfg.farM;
        v.veryNear = eff <= cfg.nearM;
        if (v.near) {
            v.proximity = std::min(
                1.0, (cfg.farM - eff) / (cfg.farM - cfg.nearM));
            const double t = v.proximity;
            v.factor = 1.0 - t * (1.0 - cfg.factorNear);
            v.zoneCap = 1.0 - t * (1.0 - cfg.zoneCapNear);
            v.beamCap = 1.0 - t * (1.0 - cfg.beamCapNear);
            // Flashing cap fades in over the second half of the ramp.
            if (t > 0.5) {
                const double u = (t - 0.5) * 2.0;
                v.strobeCapHz = cfg.strobeCapNearHz +
                                (1.0 - u) * (8.0 - cfg.strobeCapNearHz);
            }
        }
    }
    if (upKnown && in.upwardFraction > cfg.skyGlowAbove) {
        v.skyGlow = true;
        v.zoneCap = std::min(v.zoneCap, cfg.skyGlowOverheadCap);
        v.beamCap = std::min(v.beamCap, cfg.skyGlowBeamCap);
    }
    return v;
}

SpillState SpillGuard::makeState(std::vector<std::string> codes) const {
    SpillState s;
    s.observedSec = observedSec_; s.nearSec = nearSec_;
    s.veryNearSec = veryNearSec_; s.skyGlowSec = skyGlowSec_;
    s.minDistanceM = minDistanceM_; s.codes = std::move(codes);
    return s;
}
SpillState SpillGuard::state() const { return makeState({}); }

SpillGuard::Guarded SpillGuard::gate(const d2::Intent& granted,
                                     d3::Situation19 kind,
                                     const SpillInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = spillVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("spill:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("spill:receptor_unknown");
        return out;
    }
    // Near-receptor flashing cap binds every non-emergency kind,
    // house and blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "spill:strobe_capped_near_receptor", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("spill:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("spill:blackout_held");
        return out;
    }
    if (out.verdict.near || out.verdict.skyGlow) {
        capZone(out.intent, d2::kZoneAudience, out.verdict.zoneCap,
                "spill:audience_capped_receptor", out.codes);
        capZone(out.intent, d2::kZoneBack, out.verdict.zoneCap,
                "spill:back_capped_receptor", out.codes);
        capZone(out.intent, d2::kZoneOverhead, out.verdict.zoneCap,
                out.verdict.skyGlow ? "spill:overhead_capped_sky_glow"
                                     : "spill:overhead_capped_receptor",
                out.codes);
        capField(out.intent.beamSpread, out.verdict.beamCap,
                 out.verdict.skyGlow ? "spill:beam_narrowed_sky_glow"
                                     : "spill:beam_narrowed_receptor",
                 out.codes);
        if (out.verdict.veryNear)
            out.codes.push_back("spill:very_near_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("spill:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("spill:intensity_derated_receptor");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("spill:within_spill_budget");
    return out;
}

SpillState SpillGuard::observe(d3::Situation19 kind, double dtSec,
                               const SpillInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("spill:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("spill:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("spill:dt_clamped");
    }
    SpillVerdict v = spillVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.near) nearSec_ += dt;
    if (v.veryNear) veryNearSec_ += dt;
    if (v.skyGlow) skyGlowSec_ += dt;
    if (reported(in.receptorDistanceM))
        minDistanceM_ = minDistanceM_ < 0
                            ? in.receptorDistanceM
                            : std::min(minDistanceM_, in.receptorDistanceM);
    if (v.veryNear) codes.push_back("spill:very_near");
    else if (v.skyGlow) codes.push_back("spill:sky_glow");
    else if (v.near) codes.push_back("spill:near");
    return makeState(std::move(codes));
}

void SpillGuard::reset() {
    observedSec_ = nearSec_ = veryNearSec_ = skyGlowSec_ = 0;
    minDistanceM_ = -1;
}

std::string SpillGuard::summary() const {
    std::ostringstream os;
    os << "spill observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (near " << nearSec_ << "s, very near "
       << veryNearSec_ << "s, sky glow " << skyGlowSec_
       << "s, min receptor " << minDistanceM_
       << " m; caller-reported, not sensed)";
    return os.str();
}

std::string SpillGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-spill12 1 " << std::setprecision(17) << observedSec_
       << ' ' << nearSec_ << ' ' << veryNearSec_ << ' ' << skyGlowSec_
       << ' ' << minDistanceM_;
    return os.str();
}

std::optional<SpillGuard> SpillGuard::parse(const std::string& text,
                                            SpillConfig cfg,
                                            std::string* err) {
    auto fail = [&](const char* e) -> std::optional<SpillGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    SpillGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.nearSec_ >>
          g.veryNearSec_ >> g.skyGlowSec_ >> g.minDistanceM_))
        return fail("spill_parse");
    std::string extra;
    if (magic != "lumen-spill12" || version != 1 || (is >> extra))
        return fail("spill_parse");
    for (double v : {g.observedSec_, g.nearSec_, g.veryNearSec_,
                     g.skyGlowSec_})
        if (!std::isfinite(v) || v < 0) return fail("spill_parse_range");
    if (!std::isfinite(g.minDistanceM_) ||
        (g.minDistanceM_ < 0 && g.minDistanceM_ != -1) ||
        g.minDistanceM_ > 100000)
        return fail("spill_parse_range");
    if (g.nearSec_ > g.observedSec_ + 1e-9 ||
        g.veryNearSec_ > g.nearSec_ + 1e-9 ||
        g.skyGlowSec_ > g.observedSec_ + 1e-9)
        return fail("spill_parse_range");
    return g;
}

} // namespace lumen::director12
