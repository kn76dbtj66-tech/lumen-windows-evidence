#pragma once
// LUMEN director10 — depth wave over director9 (continuity / venue /
// energy / recovery). Director9 asked whether the show flows, where
// it plays, what it costs and how it recovers; director10 asks what
// the rig and the room can physically sustain over a whole night:
// fixture heat soak (thermal), the neighbourhood clock (curfew),
// the air the beams travel through (haze) and a partially failed
// rig (rig health).
//
// HONESTY / SAFETY: deterministic rule logic, NOT a trained model,
// NOT a thermal, electrical, licensing, atmospheric or rig-safety
// certification — every number below is a parametric house-policy
// estimate; no sensor, meter, clock or fixture is read. Demo /
// virtual only: intents are data for the visualizer and channel
// monitor — no DMX, network or hardware output, and no
// output-enable path exists here. Every director10 stage only
// tightens what director9 granted (intensity / strobe / movement
// speed+amplitude / zone weights / saturation / contrast never
// rise; transitionSec never grows). Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); a
// blackout is held; unmet demand is recorded, never invented as a
// raise — in particular surviving fixtures are never pushed harder
// to compensate for failed ones.
#include "lumen/director9/director9.hpp"
#include <optional>

namespace lumen::director10 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;

// --- Fixture heat soak ---------------------------------------------------
// Director9's energy gate is instantaneous (kW vs supply); heat is
// cumulative. A rig held at full for an hour is not the rig that
// flashed full for a chorus. ThermalGuard integrates a parametric
// heat state from granted virtual looks (drive ~ intensity^2, zone
// spread and a strobe term; cooling proportional to heat, so a
// blackout genuinely cools) and derates intensity on a soft ramp
// once heat passes softHeat, floored at minFactor (speech keeps a
// higher floor). A hot room lowers the soft threshold. Above
// hardHeat the strobe is also capped: flashing a heat-soaked rig
// is the first thing to give up. This is a planning model, not a
// temperature measurement — no fixture reports anything here.
struct ThermalConfig {
    double heatRate = 0.020;    // heat/s at full drive
    double coolRate = 0.010;    // fraction of heat shed per second
    double softHeat = 0.70;     // derate ramp begins
    double hardHeat = 1.00;     // derate floor + strobe cap
    double maxHeat = 2.00;      // state clamp
    double minFactor = 0.40;    // intensity factor floor at hardHeat
    double speechFactorFloor = 0.75;
    double hardStrobeCapHz = 1.0;
    double ambientC = 20.0;     // parametric room temperature
    double ambientSoftPerC = 0.01;  // softHeat lost per degC > 25
    double maxDtSec = 10.0;     // per-tick integration clamp
    bool valid(std::string* err = nullptr) const;
};

// Effective soft threshold after the ambient derate (never below
// 0.30, never above the configured softHeat).
double effectiveSoftHeat(const ThermalConfig& cfg);
// Parametric heat drive of one look in [0, ~1.2]. NaN-safe.
double heatDrive(const d2::Intent& intent);

struct ThermalState {
    double heat = 0;
    double peakHeat = 0;
    double observedSec = 0;
    double hotSec = 0;          // time at/above effective softHeat
    int derateCount = 0;
    std::vector<std::string> codes;
};

class ThermalGuard {
public:
    explicit ThermalGuard(ThermalConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : ThermalConfig{}) {}
    const ThermalConfig& config() const { return cfg_; }
    void setAmbientC(double c);  // non-finite ignored, clamped [-10,60]
    ThermalState state() const;
    struct Guarded {
        d2::Intent intent;
        double heat = 0;             // heat in force at the gate
        double appliedFactor = 1.0;
        std::vector<std::string> codes;
    };
    // Pure gate against the current heat state (does not observe).
    // Emergency exact; house never dimmed (strobe cap still binds);
    // blackout held exactly.
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind) const;
    // Integrate a look actually granted to the virtual output.
    // Emergency looks are not integrated (egress light must not
    // heat-soak the show rig model); house/blackout are, so a
    // blackout cools. dt is clamped, negative/NaN dt ignored.
    ThermalState observe(const d2::Intent& shown, d3::Situation19 kind,
                         double dtSec);
    void reset();
    std::string summary() const;
    std::string serialize() const;
    static std::optional<ThermalGuard> parse(const std::string& text,
                                             ThermalConfig cfg = {},
                                             std::string* err = nullptr);
private:
    ThermalConfig cfg_;
    double heat_ = 0, peakHeat_ = 0, observedSec_ = 0, hotSec_ = 0;
    mutable int derates_ = 0;
    ThermalState makeState(std::vector<std::string> codes) const;
};

} // namespace lumen::director10
