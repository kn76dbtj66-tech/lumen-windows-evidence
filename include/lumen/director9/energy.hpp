#pragma once
// Parametric energy budget: a rig has a supply, and a look that
// estimates above it should be derated before a breaker teaches the
// lesson. The estimate is a planning model (idle + full-rig draw
// scaled by intensity, zone weights, saturation and a strobe term),
// integrated over granted virtual looks into kWh with peak and
// over-capacity time. NOT an electrical measurement or certification:
// no meter is read and no real load is switched.
#include "lumen/director9/continuity.hpp"
#include <optional>

namespace lumen::director9 {

struct EnergyConfig {
    double rigCapacityKw = 12.0;   // supply the house policy allows
    double fullRigKw = 18.0;       // estimated draw at full look
    double idleKw = 0.4;           // always-on estimate
    double softRatio = 0.85;       // derate ramp begins (of capacity)
    double minFactor = 0.35;       // derate floor (speech-safe-ish)
    double speechFactorFloor = 0.7;
    double maxDtSec = 10.0;        // per-tick integration clamp
    bool valid(std::string* err = nullptr) const;
};

// Estimated draw of one look in kW. NaN-safe (non-finite reads 0).
double estimateKw(const d2::Intent& intent, const EnergyConfig& cfg = {});

struct EnergyState {
    double lastKw = 0;
    double peakKw = 0;
    double totalKwh = 0;
    double overCapacitySec = 0;
    double observedSec = 0;
    int derateCount = 0;
    std::vector<std::string> codes;
};

class EnergyLedger {
public:
    explicit EnergyLedger(EnergyConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : EnergyConfig{}) {}
    const EnergyConfig& config() const { return cfg_; }
    EnergyState state() const;
    struct Guarded {
        d2::Intent intent;
        double estimatedKw = 0;    // before derate
        double appliedFactor = 1.0;
        std::vector<std::string> codes;
    };
    // Pure gate: soft ramp from softRatio of capacity, buying
    // headroom (factor softRatio at capacity, soft/estimate above), floored at
    // minFactor (speech keeps its higher floor). Emergency exact;
    // house never dimmed (over-capacity labelled, not hidden).
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind) const;
    // Integrate a look actually granted to the virtual output.
    EnergyState observe(const d2::Intent& shown, d3::Situation19 kind,
                        double dtSec);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<EnergyLedger> parse(const std::string& text,
                                             EnergyConfig cfg = {},
                                             std::string* err = nullptr);
private:
    EnergyConfig cfg_;
    double lastKw_ = 0, peakKw_ = 0, totalKwh_ = 0;
    double overSec_ = 0, observedSec_ = 0;
    mutable int derates_ = 0;
    EnergyState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director9
