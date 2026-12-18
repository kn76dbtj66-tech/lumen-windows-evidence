#include "lumen/director12/glare.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::director12 {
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
bool angleKnown(const GlareInput& in) {
    return in.known && std::isfinite(in.frontAngleDeg) &&
           in.frontAngleDeg >= 0 && in.frontAngleDeg <= 90;
}
} // namespace

bool GlareConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(hardAngleDeg) || hardAngleDeg < 0 ||
        hardAngleDeg > 90)
        return fail("glare_hard_angle");
    if (!std::isfinite(softAngleDeg) || softAngleDeg <= hardAngleDeg ||
        softAngleDeg > 90)
        return fail("glare_soft_angle");
    for (double cap : {frontCapHard, overheadCapHard, amplitudeCapHard})
        if (!d2::finite01(cap)) return fail("glare_caps");
    if (!d2::finite01(followspotFrontFactor) ||
        followspotFrontFactor <= 0)
        return fail("glare_followspot_factor");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("glare_max_dt");
    return true;
}

GlareVerdict glareVerdict(const GlareInput& in, const GlareConfig& cfgIn) {
    GlareConfig cfg = cfgIn.valid() ? cfgIn : GlareConfig{};
    GlareVerdict v;
    v.known = angleKnown(in);
    if (!v.known) return v;
    v.glare = in.frontAngleDeg < cfg.softAngleDeg;
    v.severeGlare = in.frontAngleDeg <= cfg.hardAngleDeg;
    if (v.glare) {
        v.severity = std::min(
            1.0, (cfg.softAngleDeg - in.frontAngleDeg) /
                     (cfg.softAngleDeg - cfg.hardAngleDeg));
        const double t = v.severity;
        v.frontCap = 1.0 - t * (1.0 - cfg.frontCapHard);
        v.overheadCap = 1.0 - t * (1.0 - cfg.overheadCapHard);
        v.amplitudeCap = 1.0 - t * (1.0 - cfg.amplitudeCapHard);
        if (in.followspotOn)
            v.frontCap *= cfg.followspotFrontFactor;
    }
    return v;
}

GlareState GlareGuard::makeState(std::vector<std::string> codes) const {
    GlareState s;
    s.observedSec = observedSec_; s.glareSec = glareSec_;
    s.severeSec = severeSec_; s.minAngleDeg = minAngleDeg_;
    s.codes = std::move(codes);
    return s;
}
GlareState GlareGuard::state() const { return makeState({}); }

GlareGuard::Guarded GlareGuard::gate(const d2::Intent& granted,
                                     d3::Situation19 kind,
                                     const GlareInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = glareVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("glare:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("glare:geometry_unknown");
        return out;
    }
    // Severe-angle strobe removal while someone speaks or solos
    // binds house/blackout too (the eye line does not care which
    // look granted the strobe).
    if (out.verdict.severeGlare &&
        (kind == d3::Situation19::Speech ||
         kind == d3::Situation19::Solo) &&
        std::isfinite(out.intent.strobeHz) && out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
        out.codes.push_back("glare:strobe_removed_eye_line");
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("glare:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("glare:blackout_held");
        return out;
    }
    if (out.verdict.glare) {
        capZone(out.intent, d2::kZoneFront, out.verdict.frontCap,
                in.followspotOn ? "glare:front_capped_followspot"
                                : "glare:front_capped_eye_line",
                out.codes);
        capZone(out.intent, d2::kZoneOverhead, out.verdict.overheadCap,
                "glare:overhead_capped_eye_line", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.amplitudeCap,
                 "glare:amplitude_capped_eye_line", out.codes);
        if (out.verdict.severeGlare)
            out.codes.push_back("glare:severe_labelled");
    }
    if (out.codes.empty())
        out.codes.push_back("glare:within_glare_budget");
    return out;
}

GlareState GlareGuard::observe(d3::Situation19 kind, double dtSec,
                               const GlareInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("glare:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("glare:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("glare:dt_clamped");
    }
    GlareVerdict v = glareVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.glare) glareSec_ += dt;
    if (v.severeGlare) severeSec_ += dt;
    if (v.known)
        minAngleDeg_ = minAngleDeg_ < 0
                           ? in.frontAngleDeg
                           : std::min(minAngleDeg_, in.frontAngleDeg);
    if (v.severeGlare) codes.push_back("glare:severe");
    else if (v.glare) codes.push_back("glare:glare");
    return makeState(std::move(codes));
}

void GlareGuard::reset() {
    observedSec_ = glareSec_ = severeSec_ = 0;
    minAngleDeg_ = -1;
}

std::string GlareGuard::summary() const {
    std::ostringstream os;
    os << "glare observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (glare " << glareSec_ << "s, severe "
       << severeSec_ << "s, min angle " << minAngleDeg_
       << " deg; caller-reported, not sensed)";
    return os.str();
}

std::string GlareGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-glare12 1 " << std::setprecision(17) << observedSec_
       << ' ' << glareSec_ << ' ' << severeSec_ << ' ' << minAngleDeg_;
    return os.str();
}

std::optional<GlareGuard> GlareGuard::parse(const std::string& text,
                                            GlareConfig cfg,
                                            std::string* err) {
    auto fail = [&](const char* e) -> std::optional<GlareGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    GlareGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.glareSec_ >>
          g.severeSec_ >> g.minAngleDeg_))
        return fail("glare_parse");
    std::string extra;
    if (magic != "lumen-glare12" || version != 1 || (is >> extra))
        return fail("glare_parse");
    for (double v : {g.observedSec_, g.glareSec_, g.severeSec_})
        if (!std::isfinite(v) || v < 0) return fail("glare_parse_range");
    if (!std::isfinite(g.minAngleDeg_) ||
        (g.minAngleDeg_ < 0 && g.minAngleDeg_ != -1) ||
        g.minAngleDeg_ > 90)
        return fail("glare_parse_range");
    if (g.glareSec_ > g.observedSec_ + 1e-9 ||
        g.severeSec_ > g.glareSec_ + 1e-9)
        return fail("glare_parse_range");
    return g;
}

} // namespace lumen::director12
