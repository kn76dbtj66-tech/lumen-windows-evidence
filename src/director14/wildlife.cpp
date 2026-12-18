#include "lumen/director14/wildlife.hpp"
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

const char* toString(WildlifeSensitivity s) {
    switch (s) {
        case WildlifeSensitivity::Unknown: return "unknown";
        case WildlifeSensitivity::None: return "none";
        case WildlifeSensitivity::Low: return "low";
        case WildlifeSensitivity::Moderate: return "moderate";
        case WildlifeSensitivity::High: return "high";
        case WildlifeSensitivity::Critical: return "critical";
    }
    return "unknown";
}
std::optional<WildlifeSensitivity> parseWildlifeSensitivity(
    const std::string& id) {
    if (id == "unknown") return WildlifeSensitivity::Unknown;
    if (id == "none") return WildlifeSensitivity::None;
    if (id == "low") return WildlifeSensitivity::Low;
    if (id == "moderate") return WildlifeSensitivity::Moderate;
    if (id == "high") return WildlifeSensitivity::High;
    if (id == "critical") return WildlifeSensitivity::Critical;
    return std::nullopt;
}

bool WildlifeConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
if (!d2::finite01(severeSeverity) || severeSeverity <= 0)
        return fail("wildlife_severe_severity");
    if (!std::isfinite(distanceSoftM) || distanceSoftM <= 0 ||
        distanceSoftM > 100000) return fail("wildlife_distance_soft");
    if (!std::isfinite(distanceHardM) || distanceHardM < 0 ||
        distanceHardM >= distanceSoftM)
        return fail("wildlife_distance_hard");
    if (!d2::finite01(distanceBoost)) return fail("wildlife_distance_boost");
    for (double cap : {audienceCapHard, backCapHard, overheadCapHard,
                       saturationCapHard, movementCapHard})
        if (!d2::finite01(cap)) return fail("wildlife_caps");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("wildlife_max_dt");
    return true;
}

WildlifeVerdict wildlifeVerdict(const WildlifeInput& in, const WildlifeConfig& cfgIn) {
    WildlifeConfig cfg = cfgIn.valid() ? cfgIn : WildlifeConfig{};
    WildlifeVerdict v;

    v.known = in.sensitivity != WildlifeSensitivity::Unknown;
    if (!v.known) return v;
    double sev = 0;
    switch (in.sensitivity) {
        case WildlifeSensitivity::None: sev = 0; break;
        case WildlifeSensitivity::Low: sev = 0.25; break;
        case WildlifeSensitivity::Moderate: sev = 0.55; break;
        case WildlifeSensitivity::High: sev = 0.85; break;
        case WildlifeSensitivity::Critical: sev = 1.0; break;
        case WildlifeSensitivity::Unknown: break;
    }
    if (in.sensitivity != WildlifeSensitivity::None &&
        std::isfinite(in.distanceM) && in.distanceM >= 0 &&
        in.distanceM <= 100000 && in.distanceM < cfg.distanceSoftM) {
        const double u = std::min(
            1.0, (cfg.distanceSoftM - in.distanceM) /
                     (cfg.distanceSoftM - cfg.distanceHardM));
        sev = std::min(1.0, sev + u * cfg.distanceBoost);
    }
    v.severity = sev;
    v.sensitive = sev > 0;
    v.severe = sev >= cfg.severeSeverity;
    if (v.sensitive) {
        v.audienceCap = rampCap(sev, cfg.audienceCapHard);
        v.backCap = rampCap(sev, cfg.backCapHard);
        v.overheadCap = rampCap(sev, cfg.overheadCapHard);
        v.saturationCap = rampCap(sev, cfg.saturationCapHard);
        v.movementCap = rampCap(sev, cfg.movementCapHard);
    }
    if (v.severe) v.strobeCapHz = 0;  // strobe removed, not capped
    return v;
}

WildlifeState WildlifeGuard::makeState(std::vector<std::string> codes) const {
    WildlifeState s;
    s.observedSec = observedSec_;
    s.sensitiveSec = sensitiveSec_;
    s.severeSec = severeSec_;
    s.peakSeverity = peakSeverity_;
    s.minDistanceM = minDistanceM_;
    s.codes = std::move(codes);
    return s;
}
WildlifeState WildlifeGuard::state() const { return makeState({}); }

WildlifeGuard::Guarded WildlifeGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const WildlifeInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = wildlifeVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("wildlife:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("wildlife:sensitivity_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "wildlife:strobe_removed_wildlife", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("wildlife:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("wildlife:blackout_held");
        return out;
    }
    if (out.verdict.sensitive) {
        capZone(out.intent, d2::kZoneAudience, out.verdict.audienceCap,
                "wildlife:audience_capped_wildlife", out.codes);
        capZone(out.intent, d2::kZoneBack, out.verdict.backCap,
                "wildlife:back_capped_wildlife", out.codes);
        capZone(out.intent, d2::kZoneOverhead, out.verdict.overheadCap,
                "wildlife:overhead_capped_wildlife", out.codes);
        capField(out.intent.saturation, out.verdict.saturationCap,
                 "wildlife:saturation_capped_wildlife", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "wildlife:movement_speed_capped_wildlife", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "wildlife:movement_amplitude_capped_wildlife", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("wildlife:severe_labelled");
    }
    if (out.codes.empty())
        out.codes.push_back("wildlife:within_wildlife_budget");
    return out;
}

WildlifeState WildlifeGuard::observe(d3::Situation19 kind, double dtSec,
                           const WildlifeInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("wildlife:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("wildlife:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("wildlife:dt_clamped");
    }
    WildlifeVerdict v = wildlifeVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.sensitive) sensitiveSec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peakSeverity_ = std::max(peakSeverity_, v.severity);
    if (std::isfinite(in.distanceM) && in.distanceM >= 0 &&
        in.distanceM <= 100000)
        minDistanceM_ = minDistanceM_ < 0
                            ? in.distanceM
                            : std::min(minDistanceM_, in.distanceM);
    if (v.severe) codes.push_back("wildlife:severe_wildlife_sensitivity");
    else if (v.sensitive) codes.push_back("wildlife:wildlife_sensitive");
    return makeState(std::move(codes));
}

void WildlifeGuard::reset() {
    observedSec_ = sensitiveSec_ = severeSec_ = 0;
    peakSeverity_ = -1 /* -1 = never reported */; minDistanceM_ = -1 /* -1 = never reported */;
}

std::string WildlifeGuard::summary() const {
    std::ostringstream os;
    os << "wildlife observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << sensitiveSec_ << "s, severe " << severeSec_
       << "s, peak peakSeverity " << peakSeverity_
       << "; caller-reported, not sensed)";
    return os.str();
}

std::string WildlifeGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-wildlife14 1 " << std::setprecision(17) << observedSec_
       << ' ' << sensitiveSec_ << ' ' << severeSec_ << ' ' << peakSeverity_ << ' ' << minDistanceM_;
    return os.str();
}

std::optional<WildlifeGuard> WildlifeGuard::parse(const std::string& text,
                                        WildlifeConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<WildlifeGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    WildlifeGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.sensitiveSec_ >> g.severeSec_ >> g.peakSeverity_ >> g.minDistanceM_))
        return fail("wildlife_parse");
    std::string extra;
    if (magic != "lumen-wildlife14" || version != 1 || (is >> extra))
        return fail("wildlife_parse");
    for (double v : {g.observedSec_, g.sensitiveSec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("wildlife_parse_range");
    if (!std::isfinite(g.peakSeverity_) || g.peakSeverity_ < -1 ||
        g.peakSeverity_ > 1)
        return fail("wildlife_parse_range");
    if (!std::isfinite(g.minDistanceM_) ||
        (g.minDistanceM_ < 0 && g.minDistanceM_ != -1) ||
        g.minDistanceM_ > 100000) return fail("wildlife_parse_range");
    if (g.sensitiveSec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.sensitiveSec_ + 1e-9)
        return fail("wildlife_parse_range");
    return g;
}

} // namespace lumen::director14
