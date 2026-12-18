#include "lumen/director14/minors.hpp"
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

bool MinorsConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
if (!d2::finite01(shareSoft) || !d2::finite01(shareHard) ||
        shareHard <= shareSoft) return fail("minors_share_ramp");
    if (!d2::finite01(factorHard) || factorHard <= 0)
        return fail("minors_factor_hard");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorHard) return fail("minors_speech_floor");
    for (double cap : {audienceCapHard, movementCapHard, saturationCapHard})
        if (!d2::finite01(cap)) return fail("minors_caps");
    if (!std::isfinite(strobeCapHardHz) || strobeCapHardHz < 0 ||
        strobeCapHardHz > 30) return fail("minors_strobe_cap");
    if (!d2::finite01(youngBoost)) return fail("minors_young_boost");
    if (!std::isfinite(youngAgeMax) || youngAgeMax < 0 || youngAgeMax > 17)
        return fail("minors_young_age_max");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("minors_max_dt");
    return true;
}

MinorsVerdict minorsVerdict(const MinorsInput& in, const MinorsConfig& cfgIn) {
    MinorsConfig cfg = cfgIn.valid() ? cfgIn : MinorsConfig{};
    MinorsVerdict v;

    v.known = d2::finite01(in.minorsShare);
    if (!v.known) return v;
    v.youngChild = std::isfinite(in.youngestAgeYears) &&
                   in.youngestAgeYears >= 0 &&
                   in.youngestAgeYears <= cfg.youngAgeMax;
    double sev = 0;
    if (in.minorsShare > cfg.shareSoft)
        sev = std::min(1.0, (in.minorsShare - cfg.shareSoft) /
                                (cfg.shareHard - cfg.shareSoft));
    if (v.youngChild && in.minorsShare > 0)
        sev = std::min(1.0, sev + cfg.youngBoost);
    v.severity = sev;
    v.familyHeavy = sev > 0;
    v.severe = sev >= 1.0 - 1e-12;
    if (v.familyHeavy) {
        v.factor = 1.0 - sev * (1.0 - cfg.factorHard);
        v.audienceCap = rampCap(sev, cfg.audienceCapHard);
        v.movementCap = rampCap(sev, cfg.movementCapHard);
        v.saturationCap = rampCap(sev, cfg.saturationCapHard);
        if (sev > 0.5) {  // flashing cap fades in, second half
            const double u = (sev - 0.5) * 2.0;
            v.strobeCapHz = cfg.strobeCapHardHz +
                            (1.0 - u) * (8.0 - cfg.strobeCapHardHz);
        }
    }
    return v;
}

MinorsState MinorsGuard::makeState(std::vector<std::string> codes) const {
    MinorsState s;
    s.observedSec = observedSec_;
    s.familySec = familySec_;
    s.severeSec = severeSec_;
    s.peakShare = peakShare_;
    s.codes = std::move(codes);
    return s;
}
MinorsState MinorsGuard::state() const { return makeState({}); }

MinorsGuard::Guarded MinorsGuard::gate(const d2::Intent& granted,
                                 d3::Situation19 kind,
                                 const MinorsInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = minorsVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("minors:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("minors:share_unknown");
        return out;
    }
    // Strobe rule binds every non-emergency kind, house and
    // blackout included.
    if (out.verdict.strobeCapHz >= 0)
        capField(out.intent.strobeHz, out.verdict.strobeCapHz,
                 "minors:strobe_capped_family_room", out.codes);
    if (out.intent.strobeHz <= 0 &&
        out.intent.movement == d2::Movement::StrobeBurst &&
        std::isfinite(granted.strobeHz) && granted.strobeHz > 0)
        out.intent.movement = d2::Movement::BeatPulse;
    if (d3::isHouse19(kind)) {
        out.codes.push_back("minors:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("minors:blackout_held");
        return out;
    }
    if (out.verdict.familyHeavy) {
        capZone(out.intent, d2::kZoneAudience, out.verdict.audienceCap,
                "minors:audience_capped_family_room", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "minors:movement_speed_capped_family_room", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "minors:movement_amplitude_capped_family_room", out.codes);
        capField(out.intent.saturation, out.verdict.saturationCap,
                 "minors:saturation_capped_family_room", out.codes);
        if (out.verdict.severe)
            out.codes.push_back("minors:severe_labelled");
    }
    if (out.verdict.factor < 1.0) {
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("minors:speech_floor_applied");
        }
        if (std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("minors:intensity_derated_family_room");
        }
    }
    if (out.codes.empty())
        out.codes.push_back("minors:within_family_budget");
    return out;
}

MinorsState MinorsGuard::observe(d3::Situation19 kind, double dtSec,
                           const MinorsInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("minors:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("minors:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("minors:dt_clamped");
    }
    MinorsVerdict v = minorsVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.familyHeavy) familySec_ += dt;
    if (v.severe) severeSec_ += dt;
    if (v.known) peakShare_ = std::max(peakShare_, in.minorsShare);
    if (v.severe) codes.push_back("minors:severe_family_share");
    else if (v.familyHeavy) codes.push_back("minors:family_room");
    return makeState(std::move(codes));
}

void MinorsGuard::reset() {
    observedSec_ = familySec_ = severeSec_ = 0;
    peakShare_ = -1 /* -1 = never reported */;
}

std::string MinorsGuard::summary() const {
    std::ostringstream os;
    os << "minors observed " << std::fixed
       << std::setprecision(1) << observedSec_ << "s (active "
       << familySec_ << "s, severe " << severeSec_
       << "s, peak peakShare " << peakShare_
       << "; caller-reported, not sensed)";
    return os.str();
}

std::string MinorsGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-minors14 1 " << std::setprecision(17) << observedSec_
       << ' ' << familySec_ << ' ' << severeSec_ << ' ' << peakShare_;
    return os.str();
}

std::optional<MinorsGuard> MinorsGuard::parse(const std::string& text,
                                        MinorsConfig cfg,
                                        std::string* err) {
    auto fail = [&](const char* e) -> std::optional<MinorsGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    MinorsGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.familySec_ >> g.severeSec_ >> g.peakShare_))
        return fail("minors_parse");
    std::string extra;
    if (magic != "lumen-minors14" || version != 1 || (is >> extra))
        return fail("minors_parse");
    for (double v : {g.observedSec_, g.familySec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("minors_parse_range");
    if (!std::isfinite(g.peakShare_) || g.peakShare_ < -1 ||
        g.peakShare_ > 1)
        return fail("minors_parse_range");
    if (g.familySec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.familySec_ + 1e-9)
        return fail("minors_parse_range");
    return g;
}

} // namespace lumen::director14
