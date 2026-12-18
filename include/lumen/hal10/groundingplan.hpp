#pragma once
// LUMEN hal10 -- earthing / bonding / ground-loop planning (depth layer).
//
// hal9 planned mains loading; this module plans the earth the rig stands
// on: parallel electrode resistance, single-rod resistance from soil
// resistivity (Dwight approximation), bonding-conductor resistance and
// adiabatic fault sizing, prospective touch voltage under a stated fault
// current and bonding effectiveness, and ground-loop potential difference
// between nodes (the hum / corrupted-DMX-reference mechanism), with
// isolation flagged where the loop voltage says so.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here opens
// a device, injects a test current, measures earth, switches power,
// transmits, or enables output. Every number is a planning estimate with
// stated assumptions -- never electrical certification and never a
// substitute for a qualified electrician and local code.
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal10 {

// Parallel combination; non-positive / non-finite entries are ignored,
// empty (or all-invalid) -> 0 (meaning "no earth modelled", flagged by
// validation, never silently treated as a perfect earth).
[[nodiscard]] double parallelResistanceOhms(const std::vector<double>& resistances);
// Dwight single vertical rod: R = rho/(2*pi*L) * (ln(8L/d) - 1).
// rho in ohm*m, length in m, diameter in mm. Degenerate inputs -> 0.
[[nodiscard]] double rodResistanceOhms(double soilResistivityOhmM, double rodLengthM,
                                       double rodDiameterMm);
// Copper bonding conductor resistance, rho = 0.0175 ohm*mm2/m.
[[nodiscard]] double conductorResistanceOhms(double lengthM, double sectionMm2);
// Adiabatic minimum section S = I*sqrt(t)/k (k = 115 for copper/PVC,
// planning heuristic). Degenerate inputs -> 0.
[[nodiscard]] double adiabaticSectionMm2(double faultCurrentA, double durationS,
                                         double kFactor = 115.0);
// faultCurrent * earthResistance * (1 - bondingEffectiveness clamped 0..1).
[[nodiscard]] double prospectiveTouchVoltageV(double faultCurrentA, double earthOhms,
                                              double bondingEffectiveness);
// Circulating loop current for a potential difference across a loop.
[[nodiscard]] double loopCurrentA(double potentialDifferenceV, double loopOhms);

enum class LoopRisk { Negligible, Low, High, Severe };
[[nodiscard]] const char* loopRiskName(LoopRisk r);
// Heuristic bands on inter-node potential difference: <10 mV negligible,
// <100 mV low, <1 V high, else severe.
[[nodiscard]] LoopRisk loopRisk(double potentialDifferenceV);

struct EarthNode {
    std::string id;
    double resistanceOhms = 10.0;   // electrode / earth point resistance
    bool bondedToMain = true;       // bonded to the main earthing terminal
    double bondLengthM = 5.0;
    double bondMm2 = 6.0;
    bool isolatedInterface = false; // galvanically isolated DMX/network port
    bool critical = false;          // show stops / safety-relevant position
};

struct GroundingTargets {
    double maxEarthOhms = 10.0;          // planning target for equivalent R
    double maxTouchVoltageV = 50.0;      // conventional planning ceiling
    double faultCurrentA = 20.0;         // stated fault assumption
    double bondingEffectiveness = 0.9;   // fraction of rise bonded away
    double bondFaultCurrentA = 1000.0;   // for adiabatic bond sizing
    double faultDurationS = 0.4;
    double strayCurrentA = 0.5;          // drives inter-node potential diff
    double maxLoopVoltageV = 0.1;
};

enum class GroundVerdict { Sound, Marginal, Poor, Unsafe };
[[nodiscard]] const char* groundVerdictName(GroundVerdict v);

struct GroundEvaluation {
    double equivalentOhms = 0.0;     // parallel of all modelled electrodes
    double bondedOhms = 0.0;         // parallel of bonded nodes only
    double touchVoltageV = 0.0;      // under the targets' fault assumption
    double maxLoopVoltageV = 0.0;    // worst non-isolated node pair
    double requiredBondMm2 = 0.0;    // adiabatic minimum under targets
    std::size_t unbondedCritical = 0;
    GroundVerdict verdict = GroundVerdict::Sound;
    std::vector<hal2::Issue> issues;
};

// Crude pair model, documented as such: potential difference =
// strayCurrent * |Ra - Rb|, reduced x0.1 when both nodes are bonded to
// the main terminal (bonding is doing its job), 0 when either interface
// is galvanically isolated.
[[nodiscard]] double pairPotentialDifferenceV(const EarthNode& a, const EarthNode& b,
                                             double strayCurrentA);

class GroundPlan {
public:
    bool addNode(const EarthNode& node, std::string* error = nullptr);
    bool removeNode(const std::string& id);
    [[nodiscard]] const std::vector<EarthNode>& nodes() const { return nodes_; }
    [[nodiscard]] const EarthNode* findNode(const std::string& id) const;

    [[nodiscard]] double equivalentResistanceOhms() const;
    [[nodiscard]] double maxBondResistanceOhms() const;
    [[nodiscard]] std::optional<std::string> worstNodeId() const;  // highest R
    // What-if copy with every node bonded (plan itself unchanged).
    [[nodiscard]] GroundPlan withAllBonded() const;

    [[nodiscard]] GroundEvaluation evaluate(const GroundingTargets& targets = {}) const;
    [[nodiscard]] std::vector<hal2::Issue> validate(const GroundingTargets& targets = {}) const;
    [[nodiscard]] std::string summary(const GroundingTargets& targets = {}) const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<EarthNode> nodes_;
};

}  // namespace lumen::hal10
