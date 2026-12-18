#pragma once
// Power-supply quality + finite reserve: director9's energy gate
// budgets rig capacity (kW) and director10's thermal integrates
// heat; neither knows that the supply itself can sag or run out.
// SupplyGuard is parametric house policy over caller-reported
// supply facts (no meter is read, this is not an electrical
// design): voltage deviation (brownout) derates intensity on a
// ramp and removes strobe when deep, a generator source keeps
// headroom under a cap, and a finite reserve (generator fuel,
// UPS/battery charge) derates progressively as it empties so the
// end of the reserve is a slope, not a cliff — speech keeps its
// floor throughout, and the lost light is unmet demand, never
// raised back. Unknown supply is labelled and tightens nothing.
#include "lumen/director11/weather.hpp"
#include <optional>

namespace lumen::director11 {

enum class SupplySource { Unknown, Mains, Generator, Ups, Battery };
const char* toString(SupplySource s);  // stable snake_case id
std::optional<SupplySource> parseSupplySource(const std::string& id);

struct SupplyConfig {
    double brownoutSoftPct = 5.0;   // deviation %: derate begins
    double brownoutHardPct = 15.0;  // deviation %: floor + no strobe
    double minFactor = 0.40;        // intensity factor floor
    double speechFactorFloor = 0.75;
    double generatorCap = 0.85;     // headroom factor on generator
    double lowReserveBelow = 0.25;  // reserve ramp begins
    double criticalReserveBelow = 0.10;  // floor + no strobe
    double criticalAudienceCap = 0.10;
    double maxDtSec = 60.0;         // per-tick ledger clamp
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported supply facts; voltageDeviationPct /
// reserveFraction < 0 (or non-finite) mean "not reported".
struct SupplyInput {
    SupplySource source = SupplySource::Unknown;
    double voltageDeviationPct = -1;
    double reserveFraction = -1;  // fuel/charge remaining, [0,1]
};

struct SupplyVerdict {
    bool known = false;        // any supply fact reported
    bool brownout = false;     // deviation >= soft
    bool deepBrownout = false; // deviation >= hard
    bool lowReserve = false;   // reserve < lowReserveBelow
    bool criticalReserve = false;
    double factor = 1.0;       // combined intensity factor
};

// Pure supply arithmetic for one report (no state). The factor is
// the minimum of the brownout ramp, the generator headroom cap
// and the reserve ramp — stages combine by tightening only.
SupplyVerdict supplyVerdict(const SupplyInput& in,
                            const SupplyConfig& cfg = {});

struct SupplyState {
    double observedSec = 0;
    double brownoutSec = 0;
    double lowReserveSec = 0;
    double loadSec = 0;         // sum intensity*dt (proxy, not kWh)
    double peakDeviationPct = 0;
    std::vector<std::string> codes;
};

class SupplyGuard {
public:
    explicit SupplyGuard(SupplyConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : SupplyConfig{}) {}
    const SupplyConfig& config() const { return cfg_; }
    SupplyState state() const;
    struct Guarded {
        d2::Intent intent;
        SupplyVerdict verdict;
        double appliedFactor = 1.0;
        std::vector<std::string> codes;
    };
    // Pure gate against one supply report (does not observe).
    // Emergency exact (verdict still honest); house never dimmed
    // (deep-brownout/critical strobe removal still binds);
    // blackout held.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind,
                 const SupplyInput& in) const;
    // Ledger over a granted look under the reported supply.
    // Emergency time is not counted; dt clamped, invalid ignored.
    SupplyState observe(const d2::Intent& shown, d3::Situation19 kind,
                        double dtSec, const SupplyInput& in);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<SupplyGuard> parse(const std::string& text,
                                            SupplyConfig cfg = {},
                                            std::string* err = nullptr);
private:
    SupplyConfig cfg_;
    double observedSec_ = 0, brownoutSec_ = 0, lowReserveSec_ = 0;
    double loadSec_ = 0, peakDeviationPct_ = 0;
    SupplyState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director11
