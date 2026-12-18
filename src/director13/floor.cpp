#include "lumen/director13/floor.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director13 {
namespace {
bool blackoutOf(const d2::Intent& in) {
    return std::isfinite(in.intensity) && in.intensity <= 0;
}
bool frictionReported(double v) {
    return std::isfinite(v) && v >= 0 && v <= 1.5;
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
double conditionSeverity(FloorCondition f) {
    switch (f) {
        case FloorCondition::Damp: return 0.35;
        case FloorCondition::ConfettiCovered: return 0.55;
        case FloorCondition::Wet: return 0.70;
        case FloorCondition::Icy: return 1.0;
        default: return 0.0;  // Dry / Unknown
    }
}
} // namespace

const char* toString(FloorCondition f) {
    switch (f) {
        case FloorCondition::Dry: return "dry";
        case FloorCondition::Damp: return "damp";
        case FloorCondition::Wet: return "wet";
        case FloorCondition::Icy: return "icy";
        case FloorCondition::ConfettiCovered: return "confetti_covered";
        default: return "unknown";
    }
}
std::optional<FloorCondition> parseFloorCondition(const std::string& id) {
    for (FloorCondition f : {FloorCondition::Unknown, FloorCondition::Dry,
                             FloorCondition::Damp, FloorCondition::Wet,
                             FloorCondition::Icy,
                             FloorCondition::ConfettiCovered})
        if (id == toString(f)) return f;
    return std::nullopt;
}

bool FloorConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(frictionHard) || frictionHard < 0 ||
        frictionHard > 1.5)
        return fail("floor_friction_hard");
    if (!std::isfinite(frictionSoft) || frictionSoft <= frictionHard ||
        frictionSoft > 1.5)
        return fail("floor_friction_soft");
    if (!d2::finite01(severeSeverity) || severeSeverity <= 0)
        return fail("floor_severe_severity");
    for (double cap : {floorCapHard, centerCapHard, movementSpeedCapHard,
                       movementAmplitudeCapHard, contrastCapHard,
                       danceMovementFactor})
        if (!d2::finite01(cap)) return fail("floor_caps");
    if (danceMovementFactor <= 0) return fail("floor_dance_factor");
    if (!std::isfinite(strobeCapSevereHz) || strobeCapSevereHz < 0 ||
        strobeCapSevereHz > 30)
        return fail("floor_strobe_cap");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("floor_max_dt");
    return true;
}

FloorVerdict floorVerdict(const FloorInput& in,
                          const FloorConfig& cfgIn) {
    FloorConfig cfg = cfgIn.valid() ? cfgIn : FloorConfig{};
    FloorVerdict v;
    const bool condKnown = in.condition != FloorCondition::Unknown;
    const bool fricKnown = frictionReported(in.frictionCoefficient);
    v.known = condKnown || fricKnown;
    if (!v.known) return v;
    double severity = condKnown ? conditionSeverity(in.condition) : 0;
    if (fricKnown && in.frictionCoefficient < cfg.frictionSoft)
        severity = std::max(severity,
            std::min(1.0, (cfg.frictionSoft - in.frictionCoefficient) /
                              (cfg.frictionSoft - cfg.frictionHard)));
    v.severity = severity;
    v.slippery = severity > 0;
    v.severe = severity >= cfg.severeSeverity;
    v.floorCap = rampCap(severity, cfg.floorCapHard);
    v.centerCap = rampCap(severity, cfg.centerCapHard);
    v.movementSpeedCap = rampCap(severity, cfg.movementSpeedCapHard);
    v.movementAmplitudeCap =
        rampCap(severity, cfg.movementAmplitudeCapHard);
    v.contrastCap = rampCap(severity, cfg.contrastCapHard);
    if (in.danceHeavy && severity > 0) {
        v.movementSpeedCap *= cfg.danceMovementFactor;
        v.movementAmplitudeCap *= cfg.danceMovementFactor;
    }
    if (v.severe) v.strobeCapHz = cfg.strobeCapSevereHz;
    return v;
}

FloorState FloorGuard::makeState(std::vector<std::string> codes) const {
    FloorState s;
    s.observedSec = observedSec_; s.slipperySec = slipperySec_;
    s.severeSec = severeSec_; s.minFriction = minFriction_;
    s.codes = std::move(codes);
    return s;
}
FloorState FloorGuard::state() const { return makeState({}); }

FloorGuard::Guarded FloorGuard::gate(const d2::Intent& granted,
                                     d3::Situation19 kind,
                                     const FloorInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = floorVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("floor:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("floor:floor_unknown");
        return out;
    }
    // Severe-footing flashing cap binds every non-emergency kind,
    // house and blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "floor:strobe_capped_severe_footing", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("floor:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("floor:blackout_held");
        return out;
    }
    if (out.verdict.slippery) {
        capZone(out.intent, d2::kZoneFloor, out.verdict.floorCap,
                "floor:floor_capped_footing", out.codes);
        capZone(out.intent, d2::kZoneCenter, out.verdict.centerCap,
                "floor:center_capped_footing", out.codes);
        capField(out.intent.movementSpeed,
                 out.verdict.movementSpeedCap,
                 in.danceHeavy
                     ? "floor:movement_speed_capped_dance_footing"
                     : "floor:movement_speed_capped_footing",
                 out.codes);
        capField(out.intent.movementAmplitude,
                 out.verdict.movementAmplitudeCap,
                 "floor:movement_amplitude_capped_footing", out.codes);
        capField(out.intent.contrast, out.verdict.contrastCap,
                 "floor:contrast_capped_reflections", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("floor:severe_footing_labelled");
    }
    if (out.codes.empty())
        out.codes.push_back("floor:within_floor_budget");
    return out;
}

FloorState FloorGuard::observe(d3::Situation19 kind, double dtSec,
                               const FloorInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("floor:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("floor:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("floor:dt_clamped");
    }
    FloorVerdict v = floorVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.slippery) slipperySec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (frictionReported(in.frictionCoefficient))
        minFriction_ = minFriction_ < 0
                           ? in.frictionCoefficient
                           : std::min(minFriction_,
                                      in.frictionCoefficient);
    if (v.severe) codes.push_back("floor:severe_footing");
    else if (v.slippery) codes.push_back("floor:slippery_floor");
    return makeState(std::move(codes));
}

void FloorGuard::reset() {
    observedSec_ = slipperySec_ = severeSec_ = 0;
    minFriction_ = -1;
}

std::string FloorGuard::summary() const {
    std::ostringstream os;
    os << "floor observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (slippery " << slipperySec_
       << "s, severe " << severeSec_ << "s, min friction "
       << minFriction_ << "; caller-reported, not sensed)";
    return os.str();
}

std::string FloorGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-floor13 1 " << std::setprecision(17) << observedSec_
       << ' ' << slipperySec_ << ' ' << severeSec_ << ' '
       << minFriction_;
    return os.str();
}

std::optional<FloorGuard> FloorGuard::parse(const std::string& text,
                                            FloorConfig cfg,
                                            std::string* err) {
    auto fail = [&](const char* e) -> std::optional<FloorGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    FloorGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.slipperySec_ >>
          g.severeSec_ >> g.minFriction_))
        return fail("floor_parse");
    std::string extra;
    if (magic != "lumen-floor13" || version != 1 || (is >> extra))
        return fail("floor_parse");
    for (double v : {g.observedSec_, g.slipperySec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("floor_parse_range");
    if (!std::isfinite(g.minFriction_) ||
        (g.minFriction_ < 0 && g.minFriction_ != -1) ||
        g.minFriction_ > 1.5)
        return fail("floor_parse_range");
    if (g.slipperySec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.slipperySec_ + 1e-9)
        return fail("floor_parse_range");
    return g;
}

} // namespace lumen::director13
