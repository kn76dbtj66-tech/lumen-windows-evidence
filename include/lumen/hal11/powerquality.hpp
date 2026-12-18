#pragma once
// LUMEN hal11 -- mains power-quality planning (depth layer).
//
// hal9 planned how much current the rig draws and hal10 the earth under
// it; this module plans what that current *looks like*: harmonic spectrum
// and THD, distortion vs displacement power factor, triplen harmonics
// stacking in the neutral of a balanced three-phase feed (the classic
// overheated-neutral mechanism), crest factor, inrush, voltage sag, and
// the capacitor kvar that would correct power factor to a target.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// opens a device, measures mains, switches a capacitor bank or load,
// transmits, or enables output. Harmonic spectra are caller-supplied
// planning inputs; results are estimates, never electrical certification
// and never a substitute for a power-quality analyser / electrician.
#include <string>
#include <utility>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal11 {

// One harmonic component: order (>=2) and current as a fraction of the
// fundamental (0.30 = 30% third harmonic).
struct Harmonic {
    int order = 3;
    double fraction = 0.0;
};

// THD as a fraction: sqrt(sum of harmonic fractions^2). Invalid orders
// (<2) and non-finite fractions are ignored.
[[nodiscard]] double thdFraction(const std::vector<Harmonic>& harmonics);
[[nodiscard]] double thdPercent(const std::vector<Harmonic>& harmonics);
// 1/sqrt(1+THD^2): the PF ceiling harmonics impose even at unity
// displacement.
[[nodiscard]] double distortionPowerFactor(double thdFrac);
// displacement * distortion, displacement clamped [0,1].
[[nodiscard]] double truePowerFactor(double displacementPf, double thdFrac);
// Total RMS current from fundamental + harmonics.
[[nodiscard]] double rmsCurrentA(double fundamentalA,
                                 const std::vector<Harmonic>& harmonics);
// Triplen (3,9,15,...) fraction RSS -- these add in the neutral instead
// of cancelling.
[[nodiscard]] double triplenFraction(const std::vector<Harmonic>& harmonics);
// Neutral current of a balanced 3-phase feed: triplens stack x3 (RSS
// across orders), plus fundamental residual from load imbalance
// (imbalanceFraction of fundamental, heuristic). Single-phase -> the
// full RMS current returns on the neutral.
[[nodiscard]] double neutralCurrentA(double fundamentalA,
                                     const std::vector<Harmonic>& harmonics,
                                     int phases = 3, double imbalanceFraction = 0.0);
// peak/RMS; degenerate RMS -> 0. Sine = 1.414, cheap SMPS can exceed 2.
[[nodiscard]] double crestFactor(double peakA, double rmsA);
// Peak inrush from supply peak voltage and loop impedance.
[[nodiscard]] double inrushPeakA(double supplyRmsV, double loopOhms);
// Retained voltage % during a sag to `sagRmsV` from `nominalRmsV`.
[[nodiscard]] double sagRetainedPercent(double nominalRmsV, double sagRmsV);
// Capacitor kvar to lift PF from `fromPf` to `toPf` at `activeKw`:
// P*(tan(acos from) - tan(acos to)); 0 when already at/above target.
[[nodiscard]] double correctionKvar(double activeKw, double fromPf, double toPf);
// Apparent power and the current penalty of poor PF at fixed kW/voltage.
[[nodiscard]] double apparentKva(double activeKw, double powerFactor);
[[nodiscard]] double currentPenaltyFraction(double powerFactor);  // 1/PF - 1

struct PqLoad {
    std::string id;
    double fundamentalA = 16.0;      // per phase
    std::vector<Harmonic> harmonics; // fractions of fundamental
    double displacementPf = 0.95;
    int phases = 3;                  // 1 or 3
    double imbalanceFraction = 0.0;  // 3-phase load imbalance 0..1
    double peakCurrentA = 0.0;       // 0 = derive sine peak from RMS
    double inrushMultiple = 1.0;     // x fundamental peak at switch-on
    bool critical = false;
};

struct PqTargets {
    double maxThdPercent = 15.0;
    double minTruePf = 0.9;
    double maxNeutralRatio = 1.0;    // neutral vs phase RMS current
    double maxCrestFactor = 2.0;
};

enum class PqVerdict { Clean, Acceptable, Dirty, Hostile };
[[nodiscard]] const char* pqVerdictName(PqVerdict v);

struct PqEvaluation {
    double thdPercent = 0.0;
    double distortionPf = 1.0;
    double truePf = 1.0;
    double rmsA = 0.0;
    double neutralA = 0.0;
    double neutralRatio = 0.0;   // neutral / phase RMS
    double crest = 1.41421356;
    double inrushPeakA = 0.0;
    PqVerdict verdict = PqVerdict::Clean;
    std::vector<hal2::Issue> issues;
};

[[nodiscard]] PqEvaluation evaluateLoad(const PqLoad& load,
                                        const PqTargets& targets = {});

struct PqAggregate {
    double totalFundamentalA = 0.0;  // arithmetic sum (worst-case aligned)
    double aggregateThdPercent = 0.0;  // RSS of harmonic currents / total fund.
    double totalNeutralA = 0.0;        // RSS across loads (uncorrelated)
    double worstTruePf = 1.0;
    std::string dirtiestLoadId;        // highest THD; empty when no loads
};

class PowerQualityPlan {
public:
    bool addLoad(const PqLoad& load, std::string* error = nullptr);
    bool removeLoad(const std::string& id);
    [[nodiscard]] const std::vector<PqLoad>& loads() const { return loads_; }
    [[nodiscard]] const PqLoad* findLoad(const std::string& id) const;

    [[nodiscard]] std::vector<PqEvaluation> evaluateAll(
        const PqTargets& targets = {}) const;
    [[nodiscard]] PqAggregate aggregate() const;
    [[nodiscard]] int countVerdict(PqVerdict v, const PqTargets& targets = {}) const;
    // Capacitor kvar to correct the whole plan's worst PF at a stated
    // active power to a target PF.
    [[nodiscard]] double planCorrectionKvar(double activeKw, double targetPf = 0.95) const;

    // What-if copy: fit harmonic filters attenuating every harmonic
    // fraction by `remainingFraction` (0.2 = 80% removed).
    [[nodiscard]] PowerQualityPlan withFilters(double remainingFraction) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary(const PqTargets& targets = {}) const;
    [[nodiscard]] std::string toCsv(const PqTargets& targets = {}) const;

private:
    std::vector<PqLoad> loads_;
};

}  // namespace lumen::hal11
