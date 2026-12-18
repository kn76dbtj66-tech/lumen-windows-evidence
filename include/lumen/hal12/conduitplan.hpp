#pragma once
// LUMEN hal12 -- conduit / cable-tray fill, bend and pull planning.
//
// hal9 planned owning enough cable and hal11 keeping neighbouring cables
// apart; this module plans the hole they all have to fit through: conduit
// fill percentage, effective bundle diameter, minimum bend radius by cable
// class, pull tension through bends (capstan equation), sidewall pressure
// on the tightest bend, tray loading, and the grouping derating that a
// bundle of loaded circuits imposes on each other.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here pulls
// a cable, energises a circuit, measures tension, transmits, or enables
// output. Fill limits, bend factors and derating tables are labelled
// planning heuristics, not a wiring-code compliance check.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal12 {

enum class BendClass { Data, ShieldedData, Fibre, Power, FlexibleCord };
[[nodiscard]] const char* bendClassName(BendClass c);
// Heuristic minimum bend radius as a multiple of cable diameter
// (installed, unloaded): data 4x, shielded data 8x, fibre 10x,
// power 6x, flexible cord 5x.
[[nodiscard]] double bendRadiusFactor(BendClass c);
// While pulling, the allowed radius grows (heuristic 1.5x installed).
[[nodiscard]] double minBendRadiusMm(double diameterMm, BendClass c,
                                     bool underPullTension = false);

[[nodiscard]] double cableAreaMm2(double diameterMm);
[[nodiscard]] double conduitInnerAreaMm2(double innerDiameterMm);
// Sum of cable areas / conduit area, percent. Invalid geometry -> 0.
[[nodiscard]] double fillPercent(const std::vector<double>& diametersMm,
                                 double innerDiameterMm);
// Effective bundle diameter from summed areas and a packing efficiency
// (circles never pack perfectly; 0.82 is a planning heuristic).
[[nodiscard]] double bundleDiameterMm(const std::vector<double>& diametersMm,
                                      double packingEfficiency = 0.82);
// How many identical cables fit under a fill cap (floor, never rounds up).
[[nodiscard]] int maxCablesThatFit(double cableDiameterMm, double innerDiameterMm,
                                   double maxFillPercent = 40.0);
// Grouping derating for bundled loaded circuits (heuristic table in the
// spirit of IEC grouping factors): 1 circuit -> 1.0, many -> ~0.45.
[[nodiscard]] double groupingDeratingFactor(int loadedCircuits);

// Pull tension, capstan model: straight friction mu*m*g*L amplified by
// exp(mu * total bend angle). Heuristic; lubrication/rollers change mu.
[[nodiscard]] double pullTensionN(double weightKgPerM, double lengthM,
                                  double frictionCoeff, double totalBendAngleDeg);
// Sidewall pressure on a bend: tension / bend radius (N per metre).
[[nodiscard]] double sidewallPressureNPerM(double tensionN, double bendRadiusMm);

struct CableInConduit {
    double diameterMm = 6.0;
    double weightKgPerM = 0.05;
    BendClass bendClass = BendClass::Data;
    int count = 1;
    bool loadedCircuit = false;  // counts toward grouping derating
};

struct ConduitRun {
    std::string id;
    double innerDiameterMm = 32.0;
    double lengthM = 20.0;
    std::vector<CableInConduit> cables;
    double tightestBendRadiusMm = 150.0;
    double totalBendAngleDeg = 180.0;
    double frictionCoeff = 0.35;
    double maxFillPercent = 40.0;
    double maxPullTensionN = 500.0;
    double maxSidewallNPerM = 7000.0;
    double trayRatedKgPerM = 0.0;  // 0 = not a tray / unknown, never passes
    bool critical = false;
};

enum class ConduitVerdict { Roomy, Tight, Overfull, Unsafe };
[[nodiscard]] const char* conduitVerdictName(ConduitVerdict v);

struct ConduitEvaluation {
    double fillPercent = 0.0;
    double bundleDiameterMm = 0.0;
    int cableCount = 0;
    int loadedCircuits = 0;
    double groupingFactor = 1.0;
    double requiredBendRadiusMm = 0.0;  // installed, worst cable
    double requiredPullBendRadiusMm = 0.0;
    double bendMarginMm = 0.0;  // tightest actual - required installed
    double pullTensionN = 0.0;
    double sidewallNPerM = 0.0;
    double loadKgPerM = 0.0;
    double totalWeightKg = 0.0;
    ConduitVerdict verdict = ConduitVerdict::Roomy;
    std::vector<hal2::Issue> issues;
};

[[nodiscard]] ConduitEvaluation evaluateRun(const ConduitRun& run);

class ConduitPlan {
public:
    bool addRun(const ConduitRun& run, std::string* error = nullptr);
    bool removeRun(const std::string& id);
    [[nodiscard]] const std::vector<ConduitRun>& runs() const { return runs_; }
    [[nodiscard]] const ConduitRun* findRun(const std::string& id) const;

    [[nodiscard]] std::vector<ConduitEvaluation> evaluateAll() const;
    [[nodiscard]] std::string worstRunId() const;
    [[nodiscard]] double totalLengthM() const;
    [[nodiscard]] double totalWeightKg() const;
    [[nodiscard]] int countVerdict(ConduitVerdict v) const;

    // What-ifs (copies): upsize every conduit, or split every run's cables
    // across two parallel conduits (halved counts, rounded up per type).
    [[nodiscard]] ConduitPlan withInnerDiameterMm(double innerDiameterMm) const;
    [[nodiscard]] ConduitPlan withSplitRuns() const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    std::vector<ConduitRun> runs_;
};

}  // namespace lumen::hal12
