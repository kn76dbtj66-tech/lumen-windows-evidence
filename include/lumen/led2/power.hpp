#pragma once
// Electrical power calculation for LED walls / pixel rigs: load at a given
// brightness, circuit + breaker sizing with continuous-load derating,
// first-fit-decreasing assignment of loads to circuits, three-phase balance,
// DC PSU count, cable voltage drop / required section, energy + cost.
// Advisory planning estimates only -- final sign-off belongs to a qualified
// electrician. No output of any kind is produced.
#include "lumen/led2/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led2 {

// One kind of load, `count` identical units (panels, bars, PSUs' loads...).
struct LoadSpec {
    std::string id;
    std::string name;
    int count = 1;
    double maxWattsEach = 0;   // full white, full brightness (nameplate max)
    double avgWattsEach = 0;   // typical content average; 0 = unknown -> use max
    double idleWattsEach = 0;  // electronics idle, brightness-independent
    double powerFactor = 0.95; // 0..1
    double inrushFactor = 1.0; // switch-on surge multiple of max current
    bool operator==(const LoadSpec&) const = default;
};

struct PowerOptions {
    double brightness = 1.0;        // 0..1 master brightness
    double brightnessExponent = 1.0;// power vs brightness curve (1 = linear)
    double safetyMargin = 1.25;     // headroom multiplier on design load
    // Fraction of nameplate max drawn by "typical" content when avg unknown.
    double assumedAvgFraction = 0.5;
};

struct LoadTotals {
    std::int64_t units = 0;
    double nameplateMaxW = 0;  // sum(count * max)
    double designW = 0;        // max scaled by brightness curve, idle included
    double typicalW = 0;       // avg (or assumed) scaled likewise
    double idleW = 0;
    double weightedPowerFactor = 1.0; // by design watts
    double peakInrushW = 0;    // design * worst inrush factor (informational)
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
};
LoadTotals totalLoad(const std::vector<LoadSpec>& loads, const PowerOptions& opt = {});
// Watts of one load kind at the option brightness (design / typical).
double designWatts(const LoadSpec& load, const PowerOptions& opt = {});
double typicalWatts(const LoadSpec& load, const PowerOptions& opt = {});

// ---- AC circuits ----
struct CircuitSpec {
    std::string id;
    std::string name;
    double voltageV = 230.0;   // line-to-neutral (1ph) / line-to-line (3ph)
    double breakerAmps = 16.0;
    int phases = 1;            // 1 or 3
    double derating = 0.8;     // continuous-load factor applied to breaker
    double powerFactor = 0.95; // assumed load pf for capacity in watts
    std::string phaseLabel;    // "L1"/"L2"/"L3" for single-phase circuits
    bool operator==(const CircuitSpec&) const = default;
    // Usable continuous watts: V*A*derating*pf (x sqrt(3) for 3-phase).
    [[nodiscard]] double usableWatts() const;
    [[nodiscard]] double ratedWatts() const; // without derating
};
// Current draw of `watts` on this circuit topology. NaN-safe: 0 on bad spec.
double currentAmps(double watts, const CircuitSpec& circuit, double powerFactor);
int circuitsNeeded(double designW, const CircuitSpec& circuitTemplate,
                   double safetyMargin = 1.0); // ceil, -1 on bad input
int unitsPerCircuit(const LoadSpec& load, const CircuitSpec& circuit,
                    const PowerOptions& opt = {}); // floor, -1 on bad input

struct CircuitLoad {
    std::string circuitId;
    std::vector<std::string> loadIds; // expanded unit ids "panel#3" or kind id
    double designW = 0;
    double usableW = 0;
    double loadFraction = 0;   // design / usable
    double currentA = 0;
    bool overloaded = false;
};
struct CircuitAssignment {
    std::vector<CircuitLoad> circuits;
    std::vector<std::string> unassigned; // unit ids that fit nowhere
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues) && unassigned.empty(); }
};
// Balanced first-fit decreasing: expand loads to units, sort heaviest
// first, place each unit on the least-loaded circuit with room (design watts, safety margin
// applied). Deterministic; ties keep input order. A unit heavier than every
// circuit's usable capacity is reported, never split.
CircuitAssignment assignToCircuits(const std::vector<LoadSpec>& loads,
                                   const std::vector<CircuitSpec>& circuits,
                                   const PowerOptions& opt = {});

// Balance single-phase circuit loads across L1/L2/L3 (greedy LPT).
struct PhaseBalance {
    double wattsL1 = 0, wattsL2 = 0, wattsL3 = 0;
    double imbalanceFraction = 0; // (max-min)/mean, 0 = perfect
    std::vector<std::string> assignment; // per input circuit: "L1"/"L2"/"L3"
    IssueList issues;
};
PhaseBalance balancePhases(const std::vector<CircuitLoad>& circuits);

// ---- DC supplies + cable ----
struct PsuSizing {
    int psuCount = 0;
    double loadW = 0;
    double usablePerPsuW = 0;
    double loadFractionPerPsu = 0; // load / (count * nameplate)
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
};
// PSUs of `psuWatts` nameplate, loaded to at most `maxLoadFraction`
// (default 80%: headroom for inrush, ageing, temperature).
PsuSizing sizePsus(double loadW, double psuWatts, double maxLoadFraction = 0.8);

inline constexpr double kCopperResistivityOhmMm2PerM = 0.0175; // at 20 C
struct VoltageDrop {
    double currentA = 0;
    double loopResistanceOhm = 0; // go + return conductor
    double dropV = 0;
    double dropFraction = 0;      // drop / supply voltage
    double endVoltageV = 0;
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
};
// DC (or single-phase resistive) drop over a two-conductor run.
VoltageDrop voltageDrop(double loadW, double supplyV, double lengthM,
                        double sectionMm2,
                        double resistivity = kCopperResistivityOhmMm2PerM);
// Longest run keeping drop <= maxDropFraction; -1 on bad input.
double maxCableLengthM(double loadW, double supplyV, double sectionMm2,
                       double maxDropFraction = 0.05,
                       double resistivity = kCopperResistivityOhmMm2PerM);
// Smallest standard section (mm2) keeping drop in budget; nullopt if even
// the largest standard size is not enough / bad input.
std::optional<double> requiredSectionMm2(double loadW, double supplyV,
                                         double lengthM,
                                         double maxDropFraction = 0.05,
                                         double resistivity = kCopperResistivityOhmMm2PerM);
const std::vector<double>& standardSectionsMm2();

// ---- energy ----
struct EnergyEstimate {
    double kWh = 0;
    double cost = 0;       // kWh * tariffPerKwh (currency-agnostic)
    double co2Kg = 0;      // kWh * co2KgPerKwh
    IssueList issues;
};
EnergyEstimate energyUse(double watts, double hours, double tariffPerKwh = 0.30,
                         double co2KgPerKwh = 0.25);

std::string powerReport(const LoadTotals& totals,
                        const CircuitAssignment* assignment = nullptr);
std::string circuitCsv(const CircuitAssignment& assignment);

} // namespace lumen::led2
