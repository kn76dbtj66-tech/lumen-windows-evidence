#include "lumen/director12/crowd.hpp"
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
double channelPressure(double value, double busy, double dense) {
    if (value < busy) return 0;
    return std::min(1.0, (value - busy) / (dense - busy));
}
} // namespace

bool CrowdConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(busyOccupancy) || busyOccupancy <= 0)
        return fail("crowd_busy_occupancy");
    if (!std::isfinite(denseOccupancy) ||
        denseOccupancy <= busyOccupancy || denseOccupancy > 2)
        return fail("crowd_dense_occupancy");
    if (!std::isfinite(busyDensityPerM2) || busyDensityPerM2 <= 0 ||
        busyDensityPerM2 > 20)
        return fail("crowd_busy_density");
    if (!std::isfinite(denseDensityPerM2) ||
        denseDensityPerM2 <= busyDensityPerM2 || denseDensityPerM2 > 30)
        return fail("crowd_dense_density");
    for (double cap : {audienceCapDense, movementCapDense,
                       houseWayfindingFloor})
        if (!d2::finite01(cap)) return fail("crowd_caps");
    if (!d2::finite01(factorDense) || factorDense <= 0)
        return fail("crowd_factor_dense");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < factorDense)
        return fail("crowd_speech_floor");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("crowd_max_dt");
    return true;
}

CrowdVerdict crowdVerdict(const CrowdInput& in, const CrowdConfig& cfgIn) {
    CrowdConfig cfg = cfgIn.valid() ? cfgIn : CrowdConfig{};
    CrowdVerdict v;
    const bool occKnown = reported(in.occupancyFraction);
    const bool denKnown = reported(in.densityPerM2);
    v.known = occKnown || denKnown;
    double p = 0;
    if (occKnown) {
        p = std::max(p, channelPressure(in.occupancyFraction,
                                        cfg.busyOccupancy,
                                        cfg.denseOccupancy));
        v.overCapacity = in.occupancyFraction > 1.0;
    }
    if (denKnown && !in.seated) {
        p = std::max(p, channelPressure(in.densityPerM2,
                                        cfg.busyDensityPerM2,
                                        cfg.denseDensityPerM2));
        if (in.densityPerM2 > cfg.denseDensityPerM2 * 1.5)
            v.overCapacity = true;
    }
    v.pressure = p;
    v.busy = p > 0;
    v.dense = p >= 1.0;
    if (p > 0) {
        v.factor = 1.0 - p * (1.0 - cfg.factorDense);
        v.audienceCap = 1.0 - p * (1.0 - cfg.audienceCapDense);
        v.movementCap = 1.0 - p * (1.0 - cfg.movementCapDense);
    }
    return v;
}

CrowdState CrowdGuard::makeState(std::vector<std::string> codes) const {
    CrowdState s;
    s.observedSec = observedSec_; s.busySec = busySec_;
    s.denseSec = denseSec_; s.peakOccupancy = peakOccupancy_;
    s.peakDensityPerM2 = peakDensityPerM2_; s.codes = std::move(codes);
    return s;
}
CrowdState CrowdGuard::state() const { return makeState({}); }

CrowdGuard::Guarded CrowdGuard::gate(const d2::Intent& granted,
                                     d3::Situation19 kind,
                                     const CrowdInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = crowdVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("crowd:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("crowd:occupancy_unknown");
        return out;
    }
    // Dense-crowd strobe removal binds every non-emergency kind,
    // house and blackout included.
    if (out.verdict.dense && std::isfinite(out.intent.strobeHz) &&
        out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
        out.codes.push_back("crowd:strobe_removed_dense");
    }
    // Wayfinding shortfall is labelled in every non-emergency
    // branch and never raised back.
    if (out.verdict.dense &&
        granted.zoneWeight(d2::kZoneHouse, 0) <
            cfg_.houseWayfindingFloor) {
        out.unmetWayfinding = true;
        out.codes.push_back("crowd:wayfinding_shortfall_labelled");
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("crowd:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("crowd:blackout_held");
        return out;
    }
    if (out.verdict.busy) {
        auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
        if (aud != out.intent.zoneWeights.end())
            capField(aud->second, out.verdict.audienceCap,
                     "crowd:audience_capped_density", out.codes);
        capField(out.intent.movementSpeed, out.verdict.movementCap,
                 "crowd:movement_capped_density", out.codes);
        capField(out.intent.movementAmplitude, out.verdict.movementCap,
                 "crowd:movement_capped_density", out.codes);
        double factor = out.verdict.factor;
        if (kind == d3::Situation19::Speech &&
            factor < cfg_.speechFactorFloor) {
            factor = cfg_.speechFactorFloor;
            out.codes.push_back("crowd:speech_floor_applied");
        }
        if (factor < 1.0 && std::isfinite(out.intent.intensity)) {
            out.intent.intensity *= factor;
            out.codes.push_back("crowd:intensity_derated_density");
        }
        if (out.verdict.overCapacity)
            out.codes.push_back("crowd:over_capacity_labelled");
    }
    if (out.codes.empty())
        out.codes.push_back("crowd:within_crowd_budget");
    return out;
}

CrowdState CrowdGuard::observe(d3::Situation19 kind, double dtSec,
                               const CrowdInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("crowd:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("crowd:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("crowd:dt_clamped");
    }
    CrowdVerdict v = crowdVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.busy) busySec_ += dt;
    if (v.dense) denseSec_ += dt;
    if (reported(in.occupancyFraction))
        peakOccupancy_ = std::max(peakOccupancy_, in.occupancyFraction);
    if (reported(in.densityPerM2))
        peakDensityPerM2_ = std::max(peakDensityPerM2_, in.densityPerM2);
    if (v.overCapacity) codes.push_back("crowd:over_capacity");
    else if (v.dense) codes.push_back("crowd:dense");
    else if (v.busy) codes.push_back("crowd:busy");
    return makeState(std::move(codes));
}

void CrowdGuard::reset() {
    observedSec_ = busySec_ = denseSec_ = 0;
    peakOccupancy_ = peakDensityPerM2_ = 0;
}

std::string CrowdGuard::summary() const {
    std::ostringstream os;
    os << "crowd observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (busy " << busySec_ << "s, dense "
       << denseSec_ << "s, peak occupancy " << peakOccupancy_
       << ", peak density " << peakDensityPerM2_
       << "/m2; caller-reported, not counted)";
    return os.str();
}

std::string CrowdGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-crowd12 1 " << std::setprecision(17) << observedSec_
       << ' ' << busySec_ << ' ' << denseSec_ << ' ' << peakOccupancy_
       << ' ' << peakDensityPerM2_;
    return os.str();
}

std::optional<CrowdGuard> CrowdGuard::parse(const std::string& text,
                                            CrowdConfig cfg,
                                            std::string* err) {
    auto fail = [&](const char* e) -> std::optional<CrowdGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    CrowdGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.busySec_ >>
          g.denseSec_ >> g.peakOccupancy_ >> g.peakDensityPerM2_))
        return fail("crowd_parse");
    std::string extra;
    if (magic != "lumen-crowd12" || version != 1 || (is >> extra))
        return fail("crowd_parse");
    for (double v : {g.observedSec_, g.busySec_, g.denseSec_,
                     g.peakOccupancy_, g.peakDensityPerM2_})
        if (!std::isfinite(v) || v < 0) return fail("crowd_parse_range");
    if (g.busySec_ > g.observedSec_ + 1e-9 ||
        g.denseSec_ > g.busySec_ + 1e-9 || g.peakOccupancy_ > 10 ||
        g.peakDensityPerM2_ > 100)
        return fail("crowd_parse_range");
    return g;
}

} // namespace lumen::director12
