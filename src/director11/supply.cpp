#include "lumen/director11/supply.hpp"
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
} // namespace

const char* toString(SupplySource s) {
    switch (s) {
        case SupplySource::Unknown: return "unknown";
        case SupplySource::Mains: return "mains";
        case SupplySource::Generator: return "generator";
        case SupplySource::Ups: return "ups";
        case SupplySource::Battery: return "battery";
    }
    return "unknown";
}
std::optional<SupplySource> parseSupplySource(const std::string& id) {
    for (SupplySource s : {SupplySource::Unknown, SupplySource::Mains,
                           SupplySource::Generator, SupplySource::Ups,
                           SupplySource::Battery})
        if (id == toString(s)) return s;
    return std::nullopt;
}

bool SupplyConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(brownoutSoftPct) || brownoutSoftPct <= 0 ||
        brownoutSoftPct > 50)
        return fail("supply_brownout_soft");
    if (!std::isfinite(brownoutHardPct) ||
        brownoutHardPct <= brownoutSoftPct || brownoutHardPct > 100)
        return fail("supply_brownout_hard");
    if (!d2::finite01(minFactor) || minFactor <= 0)
        return fail("supply_min_factor");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < minFactor)
        return fail("supply_speech_floor");
    if (!d2::finite01(generatorCap) || generatorCap <= 0)
        return fail("supply_generator_cap");
    if (!d2::finite01(lowReserveBelow) ||
        !d2::finite01(criticalReserveBelow) ||
        criticalReserveBelow >= lowReserveBelow)
        return fail("supply_reserve_thresholds");
    if (!d2::finite01(criticalAudienceCap))
        return fail("supply_audience_cap");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("supply_max_dt");
    return true;
}

SupplyVerdict supplyVerdict(const SupplyInput& in,
                            const SupplyConfig& cfgIn) {
    SupplyConfig cfg = cfgIn.valid() ? cfgIn : SupplyConfig{};
    SupplyVerdict v;
    v.known = in.source != SupplySource::Unknown ||
              reported(in.voltageDeviationPct) ||
              reported(in.reserveFraction);
    if (reported(in.voltageDeviationPct)) {
        v.brownout = in.voltageDeviationPct >= cfg.brownoutSoftPct;
        v.deepBrownout = in.voltageDeviationPct >= cfg.brownoutHardPct;
        if (v.brownout) {
            double t = std::min(
                1.0, (in.voltageDeviationPct - cfg.brownoutSoftPct) /
                         (cfg.brownoutHardPct - cfg.brownoutSoftPct));
            v.factor = std::min(
                v.factor, 1.0 - t * (1.0 - cfg.minFactor));
        }
    }
    if (in.source == SupplySource::Generator)
        v.factor = std::min(v.factor, cfg.generatorCap);
    if (reported(in.reserveFraction)) {
        double reserve = d2::clamp01(in.reserveFraction);
        v.lowReserve = reserve < cfg.lowReserveBelow;
        v.criticalReserve = reserve < cfg.criticalReserveBelow;
        if (v.lowReserve) {
            // Slope to the floor at critical, not a cliff at empty.
            double t = v.criticalReserve
                           ? 0.0
                           : (reserve - cfg.criticalReserveBelow) /
                                 (cfg.lowReserveBelow -
                                  cfg.criticalReserveBelow);
            v.factor = std::min(
                v.factor,
                cfg.minFactor + t * (1.0 - cfg.minFactor));
        }
    }
    return v;
}

SupplyState SupplyGuard::makeState(std::vector<std::string> codes) const {
    SupplyState s;
    s.observedSec = observedSec_; s.brownoutSec = brownoutSec_;
    s.lowReserveSec = lowReserveSec_; s.loadSec = loadSec_;
    s.peakDeviationPct = peakDeviationPct_; s.codes = std::move(codes);
    return s;
}
SupplyState SupplyGuard::state() const { return makeState({}); }

SupplyGuard::Guarded SupplyGuard::gate(const d2::Intent& granted,
                                       d3::Situation19 kind,
                                       const SupplyInput& in) const {
    Guarded out;
    out.intent = granted;
    out.verdict = supplyVerdict(in, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("supply:emergency_passthrough");
        return out;
    }
    if (!out.verdict.known) {
        out.codes.push_back("supply:source_unknown");
        return out;
    }
    // Deep brownout / critical reserve strobe removal binds every
    // non-emergency kind, house and blackout included.
    if ((out.verdict.deepBrownout || out.verdict.criticalReserve) &&
        std::isfinite(out.intent.strobeHz) && out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
        out.codes.push_back("supply:strobe_removed_supply");
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("supply:house_never_dimmed");
        return out;
    }
    if (blackoutOf(granted)) {
        out.codes.push_back("supply:blackout_held");
        return out;
    }
    if (out.verdict.criticalReserve) {
        auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
        if (aud != out.intent.zoneWeights.end() &&
            std::isfinite(aud->second) &&
            aud->second > cfg_.criticalAudienceCap) {
            aud->second = cfg_.criticalAudienceCap;
            out.codes.push_back("supply:audience_capped_critical");
        }
    }
    double factor = out.verdict.factor;
    if (kind == d3::Situation19::Speech &&
        factor < cfg_.speechFactorFloor) {
        factor = cfg_.speechFactorFloor;
        out.codes.push_back("supply:speech_floor_applied");
    }
    out.appliedFactor = factor;
    if (std::isfinite(out.intent.intensity) && factor < 1.0 &&
        out.intent.intensity > 0) {
        out.intent.intensity *= factor;
        if (out.verdict.deepBrownout)
            out.codes.push_back("supply:deep_brownout_derated");
        else if (out.verdict.brownout)
            out.codes.push_back("supply:brownout_derated");
        if (out.verdict.criticalReserve)
            out.codes.push_back("supply:critical_reserve_derated");
        else if (out.verdict.lowReserve)
            out.codes.push_back("supply:low_reserve_derated");
        if (in.source == SupplySource::Generator &&
            !out.verdict.brownout && !out.verdict.lowReserve)
            out.codes.push_back("supply:generator_headroom_cap");
        out.codes.push_back("supply:unmet_supply_demand");
    }
    if (out.codes.empty())
        out.codes.push_back("supply:within_supply_budget");
    return out;
}

SupplyState SupplyGuard::observe(const d2::Intent& shown,
                                 d3::Situation19 kind, double dtSec,
                                 const SupplyInput& in) {
    std::vector<std::string> codes;
    if (kind == d3::Situation19::Emergency) {
        codes.push_back("supply:emergency_not_counted");
        return makeState(std::move(codes));
    }
    double dt = dtSec;
    if (!std::isfinite(dt) || dt < 0) {
        codes.push_back("supply:invalid_dt_ignored");
        return makeState(std::move(codes));
    }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("supply:dt_clamped");
    }
    SupplyVerdict v = supplyVerdict(in, cfg_);
    observedSec_ += dt;
    if (v.brownout) brownoutSec_ += dt;
    if (v.lowReserve) lowReserveSec_ += dt;
    double intensity = std::isfinite(shown.intensity)
                           ? d2::clamp01(shown.intensity) : 0.0;
    loadSec_ += intensity * dt;
    if (reported(in.voltageDeviationPct))
        peakDeviationPct_ =
            std::max(peakDeviationPct_, in.voltageDeviationPct);
    if (v.deepBrownout) codes.push_back("supply:deep_brownout");
    else if (v.criticalReserve) codes.push_back("supply:reserve_critical");
    else if (v.lowReserve) codes.push_back("supply:reserve_low");
    return makeState(std::move(codes));
}

void SupplyGuard::reset() {
    observedSec_ = brownoutSec_ = lowReserveSec_ = loadSec_ = 0;
    peakDeviationPct_ = 0;
}

std::string SupplyGuard::summary() const {
    std::ostringstream os;
    os << "supply observed " << std::fixed << std::setprecision(1)
       << observedSec_ << "s (brownout " << brownoutSec_
       << "s, low reserve " << lowReserveSec_ << "s, load proxy "
       << loadSec_ << ", peak deviation " << peakDeviationPct_
       << "%; caller-reported, not metered)";
    return os.str();
}

std::string SupplyGuard::serialize() const {
    std::ostringstream os;
    os << "lumen-supply11 1 " << std::setprecision(17) << observedSec_
       << ' ' << brownoutSec_ << ' ' << lowReserveSec_ << ' '
       << loadSec_ << ' ' << peakDeviationPct_;
    return os.str();
}

std::optional<SupplyGuard> SupplyGuard::parse(const std::string& text,
                                              SupplyConfig cfg,
                                              std::string* err) {
    auto fail = [&](const char* e) -> std::optional<SupplyGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    if (!cfg.valid(err)) return std::nullopt;
    std::istringstream is(text);
    std::string magic; int version = 0;
    SupplyGuard g(cfg);
    if (!(is >> magic >> version >> g.observedSec_ >> g.brownoutSec_ >>
          g.lowReserveSec_ >> g.loadSec_ >> g.peakDeviationPct_))
        return fail("supply_parse");
    std::string extra;
    if (magic != "lumen-supply11" || version != 1 || (is >> extra))
        return fail("supply_parse");
    for (double v : {g.observedSec_, g.brownoutSec_, g.lowReserveSec_,
                     g.loadSec_, g.peakDeviationPct_})
        if (!std::isfinite(v) || v < 0) return fail("supply_parse_range");
    if (g.brownoutSec_ > g.observedSec_ + 1e-9 ||
        g.lowReserveSec_ > g.observedSec_ + 1e-9 ||
        g.loadSec_ > g.observedSec_ + 1e-9 || g.peakDeviationPct_ > 200)
        return fail("supply_parse_range");
    return g;
}

} // namespace lumen::director11
