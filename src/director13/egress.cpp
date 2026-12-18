#include "lumen/director13/egress.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director13 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
bool reported01(double v) { return d2::finite01(v); }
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
double rampCap(double pressure, double hardCap) {
    return 1.0 - pressure * (1.0 - hardCap);
}
} // namespace

bool EgressConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(clearHard) || !d2::finite01(clearSoft) ||
        clearHard >= clearSoft)
        return fail("egress_clear_ramp");
    if (!d2::finite01(aisleSoft) || !d2::finite01(aisleHard) ||
        aisleSoft >= aisleHard)
        return fail("egress_aisle_ramp");
    for (double cap : {audienceCapHard, floorCapHard, movementCapHard,
                       saturationCapHard, houseWayfindingFloor})
        if (!d2::finite01(cap)) return fail("egress_caps");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("egress_max_dt");
    return true;
}

EgressVerdict egressVerdict(const EgressInput& in,
                            const EgressConfig& cfgIn) {
    EgressConfig cfg = cfgIn.valid() ? cfgIn : EgressConfig{};
    EgressVerdict v;
    const bool clearKnown = reported01(in.exitClearFraction);
    const bool blockedKnown = in.blockedExits >= 0 && in.blockedExits <= 1000;
    const bool aisleKnown = reported01(in.aisleObstruction);
    v.known = clearKnown || blockedKnown || aisleKnown;
    if (!v.known) return v;
    double pressure = 0;
    if (clearKnown && in.exitClearFraction < cfg.clearSoft) {
        pressure = std::max(pressure,
            std::min(1.0, (cfg.clearSoft - in.exitClearFraction) /
                              (cfg.clearSoft - cfg.clearHard)));
        if (in.exitClearFraction <= cfg.clearHard) v.severe = true;
    }
    if (aisleKnown && in.aisleObstruction > cfg.aisleSoft) {
        pressure = std::max(pressure,
            std::min(1.0, (in.aisleObstruction - cfg.aisleSoft) /
                              (cfg.aisleHard - cfg.aisleSoft)));
        if (in.aisleObstruction >= cfg.aisleHard) v.severe = true;
    }
    if (blockedKnown && in.blockedExits > 0) {
        // One blocked exit is already most of the way to hard;
        // two or more is severe regardless of the other channels.
        pressure = std::max(pressure, in.blockedExits >= 2 ? 1.0 : 0.6);
        if (in.blockedExits >= 2) v.severe = true;
    }
    v.pressure = pressure;
    v.constricted = pressure > 0;
    v.audienceCap = rampCap(pressure, cfg.audienceCapHard);
    v.floorCap = rampCap(pressure, cfg.floorCapHard);
    v.movementCap = rampCap(pressure, cfg.movementCapHard);
    v.saturationCap = rampCap(pressure, cfg.saturationCapHard);
    return v;
}

EgressState EgressGuard::makeState(std::vector<std::string> codes) const {
    EgressState s;
    s.observedSec = observedSec_; s.constrictedSec = constrictedSec_;
    s.severeSec = severeSec_; s.minClearFraction = minClearFraction_;
    s.peakBlockedExits = peakBlockedExits_; s.codes = std::move(codes);
    return s;
}
EgressState EgressGuard::state() const { return makeState({}); }

EgressGuard::Guarded EgressGuard::gate(const d2::Intent& granted,
                                       d3::Situation19 kind,
                                       const EgressInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = egressVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("egress:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("egress:routes_unknown");
        return out;
    }
    // Severe-route strobe removal binds every non-emergency kind,
    // house and blackout included: flashing over a constricted
    // exit route helps nobody find it.
    if (out.verdict.severe &&
        std::isfinite(out.intent.strobeHz) && out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        out.codes.push_back("egress:strobe_removed_severe_routes");
    }
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    // Unmet wayfinding demand is labelled, never raised back.
    if (out.verdict.constricted &&
        granted.zoneWeight(d2::kZoneHouse, 0) <
            cfg_.houseWayfindingFloor) {
        out.unmetWayfinding = true;
        out.codes.push_back("egress:wayfinding_shortfall_unmet");
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("egress:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("egress:blackout_held");
        return out;
    }
    if (out.verdict.constricted) {
        capZone(out.intent, d2::kZoneAudience, out.verdict.audienceCap,
                "egress:audience_capped_routes", out.codes);
        capZone(out.intent, d2::kZoneFloor, out.verdict.floorCap,
                "egress:floor_capped_routes", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "egress:movement_speed_capped_routes", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "egress:movement_amplitude_capped_routes", out.codes);
        capField(out.intent.saturation, out.verdict.saturationCap,
                 "egress:saturation_capped_signage", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("egress:severe_routes_labelled");
    }
    if (out.codes.empty())
        out.codes.push_back("egress:within_egress_budget");
    return out;
}

EgressState EgressGuard::observe(d3::Situation19 kind, double dtSec,
                                 const EgressInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("egress:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("egress:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("egress:dt_clamped");
    }
    EgressVerdict v = egressVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.constricted) constrictedSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (reported01(in.exitClearFraction))
        minClearFraction_ = minClearFraction_ < 0
                                ? in.exitClearFraction
                                : std::min(minClearFraction_,
                                           in.exitClearFraction);
    if (in.blockedExits >= 0 && in.blockedExits <= 1000)
        peakBlockedExits_ = std::max(peakBlockedExits_, in.blockedExits);
    if (v.severe) codes.push_back("egress:severe_routes");
    else if (v.constricted) codes.push_back("egress:constricted_routes");
    return makeState(std::move(codes));
}

void EgressGuard::reset() {
    observedSec_ = constrictedSec_ = severeSec_ = 0;
    minClearFraction_ = -1;
    peakBlockedExits_ = 0;
}

std::string EgressGuard::summary() const {
    std::ostringstream os;
    os << "egress observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (constricted " << constrictedSec_
       << "s, severe " << severeSec_ << "s, min clear "
       << minClearFraction_ << ", peak blocked " << peakBlockedExits_
       << "; caller-reported, not sensed)";
    return os.str();
}

std::string EgressGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-egress13 1 " << std::setprecision(17) << observedSec_
       << ' ' << constrictedSec_ << ' ' << severeSec_ << ' '
       << minClearFraction_ << ' ' << peakBlockedExits_;
    return os.str();
}

std::optional<EgressGuard> EgressGuard::parse(const std::string& text,
                                              EgressConfig cfg,
                                              std::string* err) {
    auto fail = [&](const char* e) -> std::optional<EgressGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    EgressGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >>
          g.constrictedSec_ >> g.severeSec_ >> g.minClearFraction_ >>
          g.peakBlockedExits_))
        return fail("egress_parse");
    std::string extra;
    if (magic != "lumen-egress13" || version != 1 || (is >> extra))
        return fail("egress_parse");
    for (double v : {g.observedSec_, g.constrictedSec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("egress_parse_range");
    if (!std::isfinite(g.minClearFraction_) ||
        (g.minClearFraction_ < 0 && g.minClearFraction_ != -1) ||
        g.minClearFraction_ > 1)
        return fail("egress_parse_range");
    if (g.peakBlockedExits_ < 0 || g.peakBlockedExits_ > 1000)
        return fail("egress_parse_range");
    if (g.constrictedSec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.constrictedSec_ + 1e-9)
        return fail("egress_parse_range");
    return g;
}

} // namespace lumen::director13
