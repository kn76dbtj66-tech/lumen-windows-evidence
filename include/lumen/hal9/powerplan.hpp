#pragma once
// LUMEN hal9 -- mains power planning (depth layer).
//
// hal6 planned topology/PoE, hal8 heat; this module plans the *mains* side
// a rig actually trips on: per-circuit continuous loading vs breaker size,
// power-factor-aware current, inrush headroom at switch-on, cable voltage
// drop, three-phase load balancing (greedy LPT), and UPS runtime / battery
// sizing for the critical loads.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here opens a
// device/socket, switches a relay, reads a meter, or enables output.
// Numbers are planning estimates with documented heuristics (continuous
// derate, copper resistivity); they are not electrical certification and
// not a substitute for a qualified electrician / local code check.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal9 {

enum class LoadKind { Fixture, Console, NetworkNode, Switch, Audio, Other };
[[nodiscard]] const char* loadKindName(LoadKind k);

// Apparent power for real power at a power factor (clamped to (0,1]).
[[nodiscard]] double apparentPowerVA(double watts, double powerFactor);
// Single-phase current draw. Non-positive voltage -> 0.
[[nodiscard]] double currentA(double watts, double powerFactor, double voltageV);
// Copper voltage drop over a two-wire run (go + return):
//   drop = 2 * lengthM * rho * currentA / areaMm2, rho = 0.0175 ohm*mm2/m.
[[nodiscard]] double voltageDropV(double currentAmps, double lengthM, double areaMm2);
// Smallest standard-ish section (from a fixed ladder) keeping drop <=
// maxDropPercent of voltage; 0 if even the largest ladder size fails.
[[nodiscard]] double requiredSectionMm2(double currentAmps, double lengthM,
                                        double voltageV, double maxDropPercent);

struct PowerLoad {
    std::string id;
    LoadKind kind = LoadKind::Fixture;
    std::string circuitId;
    double watts = 100.0;        // per unit, nameplate/peak real power
    int quantity = 1;
    double powerFactor = 0.95;   // (0,1]
    double dutyCycle = 1.0;      // 0..1 average vs peak (dimming, idle)
    double inrushMultiplier = 1.0;  // switch-on surge vs running current
    bool critical = false;       // show stops without it
    bool onUps = false;          // fed through the UPS plan
};

struct Circuit {
    std::string id;
    double breakerAmps = 16.0;
    double voltageV = 230.0;     // per phase
    int phases = 1;              // 1 or 3
    double continuousDerate = 0.8;  // planning headroom for continuous load
    double cableLengthM = 10.0;  // one-way run to the load cluster
    double cableMm2 = 2.5;
};

enum class CircuitVerdict { Comfortable, Tight, Overloaded, TripRisk };
[[nodiscard]] const char* circuitVerdictName(CircuitVerdict v);

struct CircuitEvaluation {
    double peakWatts = 0.0;      // quantity * watts (duty ignored)
    double averageWatts = 0.0;   // duty-weighted
    double apparentVA = 0.0;     // peak, power-factor aware
    double currentAmps = 0.0;    // peak, per phase (balanced assumption)
    double capacityVA = 0.0;     // V * A * phases * continuousDerate
    double loadFraction = 0.0;   // apparentVA / capacityVA
    double headroomVA = 0.0;     // capacityVA - apparentVA (may be negative)
    double inrushAmps = 0.0;     // summed switch-on surge, per phase
    double inrushFraction = 0.0; // inrushAmps / breakerAmps (no derate)
    double dropV = 0.0;
    double dropPercent = 0.0;
    CircuitVerdict verdict = CircuitVerdict::Comfortable;
    std::vector<hal2::Issue> issues;
};

// Verdict: loadFraction > 1 or inrushFraction > 3 (typical magnetic-trip
// neighbourhood, heuristic) -> TripRisk when inrush alone exceeds that,
// Overloaded when continuous load exceeds derated capacity, Tight above
// 85% of derated capacity or drop > 3%, else Comfortable.
[[nodiscard]] CircuitEvaluation evaluateCircuit(const Circuit& circuit,
                                                const std::vector<PowerLoad>& loads);

struct PhaseAssignment {
    std::string loadId;
    int phase = 1;  // 1..3
    double watts = 0.0;
};
struct PhaseBalance {
    std::vector<PhaseAssignment> assignments;  // input order preserved
    double phaseWatts[3] = {0.0, 0.0, 0.0};
    double imbalancePercent = 0.0;  // (max-min)/mean * 100, 0 when empty
};
// Greedy longest-processing-time assignment of load groups (quantity*watts)
// onto 3 phases, heaviest first, ties by id then lowest phase. Deterministic.
[[nodiscard]] PhaseBalance balancePhases(const std::vector<PowerLoad>& loads);

struct UpsSpec {
    double ratingVA = 1500.0;
    double batteryWh = 500.0;       // nameplate stored energy
    double efficiency = 0.9;        // inverter, (0,1]
    double depthOfDischarge = 0.8;  // usable fraction, (0,1]
    double agingFactor = 0.9;       // end-of-life capacity factor, (0,1]
    double targetMinutes = 10.0;    // ride-through the show wants
};

struct UpsEvaluation {
    double loadWatts = 0.0;       // peak watts of onUps loads
    double loadVA = 0.0;
    double loadFraction = 0.0;    // loadVA / ratingVA
    double usableWh = 0.0;        // batteryWh * DoD * aging * efficiency
    double runtimeMinutes = 0.0;  // at peak load; +inf modelled as 1e9 cap
    double requiredBatteryWh = 0.0;  // nameplate Wh to hit targetMinutes
    bool meetsTarget = false;
    std::vector<hal2::Issue> issues;
};
[[nodiscard]] UpsEvaluation evaluateUps(const UpsSpec& ups,
                                        const std::vector<PowerLoad>& loads);
// Nameplate battery Wh needed for `minutes` at `watts` under a spec's
// efficiency/DoD/aging. Non-positive watts -> 0.
[[nodiscard]] double requiredBatteryWh(double watts, double minutes, const UpsSpec& ups);

class PowerPlan {
public:
    bool addCircuit(const Circuit& circuit, std::string* error = nullptr);
    bool addLoad(const PowerLoad& load, std::string* error = nullptr);
    bool removeCircuit(const std::string& id);  // loads keep dangling id -> validate flags
    bool removeLoad(const std::string& id);
    [[nodiscard]] const std::vector<Circuit>& circuits() const { return circuits_; }
    [[nodiscard]] const std::vector<PowerLoad>& loads() const { return loads_; }
    [[nodiscard]] const Circuit* findCircuit(const std::string& id) const;
    [[nodiscard]] std::vector<PowerLoad> loadsOn(const std::string& circuitId) const;

    [[nodiscard]] double totalPeakWatts() const;
    [[nodiscard]] double totalAverageWatts() const;
    [[nodiscard]] double criticalPeakWatts() const;
    // Circuit with the highest loadFraction (nullopt when no circuits).
    [[nodiscard]] std::optional<std::string> worstCircuitId() const;

    [[nodiscard]] std::vector<hal2::Issue> validate(const UpsSpec* ups = nullptr) const;
    [[nodiscard]] std::string summary(const UpsSpec* ups = nullptr) const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<Circuit> circuits_;
    std::vector<PowerLoad> loads_;
};

}  // namespace lumen::hal9
