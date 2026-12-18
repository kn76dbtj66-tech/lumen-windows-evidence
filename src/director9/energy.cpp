#include "lumen/director9/energy.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director9 {
namespace {
double fin01(double v) {
    return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0;
}
} // namespace

bool EnergyConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!std::isfinite(rigCapacityKw) || rigCapacityKw <= 0 ||
        rigCapacityKw > 10000)
        return fail("energy_capacity");
    if (!std::isfinite(fullRigKw) || fullRigKw <= 0 || fullRigKw > 10000)
        return fail("energy_full_rig");
    if (!std::isfinite(idleKw) || idleKw < 0 || idleKw > rigCapacityKw)
        return fail("energy_idle");
    if (!d2::finite01(softRatio) || softRatio <= 0)
        return fail("energy_soft_ratio");
    if (!d2::finite01(minFactor) || minFactor <= 0)
        return fail("energy_min_factor");
    if (!d2::finite01(speechFactorFloor) ||
        speechFactorFloor < minFactor)
        return fail("energy_speech_floor");
    if (!std::isfinite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("energy_max_dt");
    return true;
}

double estimateKw(const d2::Intent& intent, const EnergyConfig& cfgIn) {
    const EnergyConfig cfg = cfgIn.valid() ? cfgIn : EnergyConfig{};
    double zoneSum = 0;
    int zones = 0;
    for (const auto& [id, w] : intent.zoneWeights) {
        (void)id;
        zoneSum += fin01(w);
        ++zones;
    }
    const double zoneMean = zones ? zoneSum / zones : 1.0;
    const double strobe = std::isfinite(intent.strobeHz)
                              ? std::clamp(intent.strobeHz, 0.0, 30.0)
                              : 0.0;
    return cfg.idleKw +
           cfg.fullRigKw * fin01(intent.intensity) *
               (0.35 + 0.65 * zoneMean) *
               (0.70 + 0.30 * fin01(intent.saturation)) *
               (1.0 + 0.03 * strobe);
}

EnergyState EnergyLedger::makeState(std::vector<std::string> codes) const {
    EnergyState s;
    s.lastKw = lastKw_; s.peakKw = peakKw_; s.totalKwh = totalKwh_;
    s.overCapacitySec = overSec_; s.observedSec = observedSec_;
    s.derateCount = derates_;
    s.codes = std::move(codes);
    return s;
}
EnergyState EnergyLedger::state() const { return makeState({}); }

EnergyLedger::Guarded EnergyLedger::gate(const d2::Intent& granted,
                                         d3::Situation19 kind) const {
    Guarded out;
    out.intent = granted;
    out.estimatedKw = estimateKw(granted, cfg_);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("energy:emergency_passthrough");
        return out;
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("energy:house_never_dimmed");
        if (out.estimatedKw > cfg_.rigCapacityKw)
            out.codes.push_back("energy:house_over_capacity_labelled");
        return out;
    }
    if (!std::isfinite(granted.intensity) || granted.intensity <= 0) {
        out.codes.push_back("energy:blackout_held");
        return out;
    }
    const double soft = cfg_.softRatio * cfg_.rigCapacityKw;
    if (out.estimatedKw <= soft) {
        out.codes.push_back("energy:within_capacity");
        return out;
    }
    // Derate target is the soft threshold, not bare capacity: the
    // ramp buys headroom, so the factor is continuous at capacity
    // (softRatio there, soft/estimate above it).
    double factor;
    if (out.estimatedKw >= cfg_.rigCapacityKw) {
        factor = soft / out.estimatedKw;
        out.codes.push_back("energy:over_capacity_derated");
    } else {
        const double t = (out.estimatedKw - soft) /
                         (cfg_.rigCapacityKw - soft);
        factor = 1.0 + t * (cfg_.softRatio - 1.0);
        out.codes.push_back("energy:soft_derate_ramp");
    }
    const double floor = (kind == d3::Situation19::Speech ||
                          kind == d3::Situation19::Applause)
                             ? cfg_.speechFactorFloor
                             : cfg_.minFactor;
    if (factor < floor) {
        factor = floor;
        out.codes.push_back("energy:derate_floor_applied");
    }
    out.appliedFactor = std::min(1.0, factor);
    out.intent.intensity *= out.appliedFactor;
    ++derates_;
    return out;
}

EnergyState EnergyLedger::observe(const d2::Intent& shown,
                                  d3::Situation19 kind, double dtSec) {
    std::vector<std::string> codes;
    const double kw = estimateKw(shown, cfg_);
    lastKw_ = kw;
    peakKw_ = std::max(peakKw_, kw);
    double dt = std::isfinite(dtSec) ? dtSec : 0.0;
    if (dt < 0) { dt = 0; codes.push_back("energy:negative_dt_ignored"); }
    if (dt > cfg_.maxDtSec) {
        dt = cfg_.maxDtSec;
        codes.push_back("energy:dt_clamped");
    }
    totalKwh_ += kw * dt / 3600.0;
    observedSec_ += dt;
    if (kw > cfg_.rigCapacityKw) {
        overSec_ += dt;
        codes.push_back("energy:over_capacity_observed");
    }
    (void)kind;  // house/emergency draw is real draw: it integrates
    return makeState(std::move(codes));
}

void EnergyLedger::reset() {
    lastKw_ = peakKw_ = totalKwh_ = overSec_ = observedSec_ = 0;
    derates_ = 0;
}

std::string EnergyLedger::summary() const {
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "energy estimate: last %.2f kW, peak %.2f kW, "
                  "%.3f kWh over %.0f s, %.0f s over %.1f kW capacity "
                  "(parametric, not metered)",
                  lastKw_, peakKw_, totalKwh_, observedSec_, overSec_,
                  cfg_.rigCapacityKw);
    return buf;
}

std::string EnergyLedger::serialize() const {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "lumen-energy9 1 %.17g %.17g %.17g %.17g %.17g %d\n",
                  lastKw_, peakKw_, totalKwh_, overSec_, observedSec_,
                  derates_);
    return buf;
}

std::optional<EnergyLedger> EnergyLedger::parse(const std::string& text,
                                                EnergyConfig cfg,
                                                std::string* err) {
    auto fail = [&](const char* e) -> std::optional<EnergyLedger> {
        if (err) *err = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string tag;
    int version = 0;
    EnergyLedger led(cfg);
    if (!(is >> tag >> version >> led.lastKw_ >> led.peakKw_ >>
          led.totalKwh_ >> led.overSec_ >> led.observedSec_ >>
          led.derates_) ||
        tag != "lumen-energy9" || version != 1 || led.derates_ < 0)
        return fail("energy_parse_header");
    for (double v : {led.lastKw_, led.peakKw_, led.totalKwh_, led.overSec_,
                     led.observedSec_})
        if (!std::isfinite(v) || v < 0) return fail("energy_parse_value");
    std::string extra;
    if (is >> extra) return fail("energy_parse_trailing");
    return led;
}

} // namespace lumen::director9
