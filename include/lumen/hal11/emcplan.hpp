#pragma once
// LUMEN hal11 -- EMC / cable-segregation planning (depth layer).
//
// hal10 asked whether the DMX waveform survives its own cable and whether
// the earth reference is quiet; this module plans the interference that
// arrives from *neighbouring* cables: separation attenuation, shield
// coverage effectiveness, twisted-pair rejection, ferrite common-mode
// insertion loss, parallel-run coupling length, and a margin verdict per
// victim run with segregation advice (move it, shield it, twist it,
// ferrite it) as what-ifs.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here opens
// a device, energises a cable, injects interference, measures emissions,
// transmits, or enables output. Coupling numbers are stated planning
// heuristics (20 dB/decade separation, coverage-derived shield figure),
// not EMC certification and not a substitute for a compliance test.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal11 {

// 20*log10(distance/reference); degenerate inputs -> 0. Below the
// reference distance the result is negative (worse than reference).
[[nodiscard]] double separationAttenuationDb(double distanceM, double referenceM = 1.0);
// Distance needed for `targetDb` of separation attenuation.
[[nodiscard]] double requiredSeparationM(double targetDb, double referenceM = 1.0);
// -20*log10(1-coverage), coverage clamped [0, 0.999999], capped 120 dB:
// 90% braid ~20 dB, 99% ~40 dB, foil+braid 99.9% ~60 dB (heuristic).
[[nodiscard]] double shieldEffectivenessDb(double coverageFraction);
// Common-mode insertion loss of a series ferrite impedance between a
// source and load: 20*log10((Zs+Zl+Zf)/(Zs+Zl)). Degenerate -> 0.
[[nodiscard]] double ferriteInsertionLossDb(double ferriteOhms, double sourceOhms = 50.0,
                                            double loadOhms = 50.0);
// Differential signal converted to common mode by pair imbalance:
// imbalanceFraction (0..1) of the differential voltage.
[[nodiscard]] double commonModeVoltageV(double differentialV, double imbalanceFraction);
// Parallel-run coupling penalty vs a 10 m reference run:
// 10*log10(length/10), floored at 0 (shorter runs are not credited).
[[nodiscard]] double parallelRunPenaltyDb(double parallelLengthM);

enum class CableRole { Power, Dmx, Network, Audio, Control };
[[nodiscard]] const char* cableRoleName(CableRole r);
// Heuristic minimum separation (m) between an aggressor and victim role:
// power next to signal is the classic rig mistake.
[[nodiscard]] double recommendedSeparationM(CableRole aggressor, CableRole victim);

struct EmcRun {
    std::string id;                       // the victim run being protected
    CableRole victim = CableRole::Dmx;
    CableRole aggressor = CableRole::Power;
    double separationM = 0.3;             // closest parallel approach
    double parallelLengthM = 10.0;        // length run alongside aggressor
    double aggressorCurrentA = 16.0;      // dimmer/PSU load driving coupling
    double shieldCoverage = 0.0;          // 0 = unshielded, 0.99 = foil+braid
    bool shieldBondedBothEnds = false;    // RF shield wants both ends
    bool twistedPair = true;              // DMX/network pairs normally are
    double ferriteOhms = 0.0;             // common-mode choke impedance
    bool critical = false;                // show-critical victim
};

struct EmcTargets {
    double requiredMarginDb = 40.0;  // attenuation wanted over aggressor level
};

enum class EmcVerdict { Quiet, Acceptable, Noisy, Hostile };
[[nodiscard]] const char* emcVerdictName(EmcVerdict v);

struct EmcEvaluation {
    double separationDb = 0.0;
    double shieldDb = 0.0;        // halved when bonded at one end only
    double twistDb = 0.0;         // 20 dB heuristic when twisted
    double ferriteDb = 0.0;
    double parallelPenaltyDb = 0.0;
    double totalAttenuationDb = 0.0;
    double aggressorLevelDb = 0.0;  // 20*log10(current A), 1 A reference
    double marginDb = 0.0;          // attenuation - aggressor - required
    EmcVerdict verdict = EmcVerdict::Quiet;
    std::vector<hal2::Issue> issues;
};

[[nodiscard]] EmcEvaluation evaluateRun(const EmcRun& run,
                                        const EmcTargets& targets = {});

class EmcPlan {
public:
    bool addRun(const EmcRun& run, std::string* error = nullptr);
    bool removeRun(const std::string& id);
    [[nodiscard]] const std::vector<EmcRun>& runs() const { return runs_; }
    [[nodiscard]] const EmcRun* findRun(const std::string& id) const;

    [[nodiscard]] std::vector<EmcEvaluation> evaluateAll(
        const EmcTargets& targets = {}) const;
    // Id of the run with the smallest margin; empty when no runs.
    [[nodiscard]] std::string worstRunId(const EmcTargets& targets = {}) const;
    [[nodiscard]] int countVerdict(EmcVerdict v, const EmcTargets& targets = {}) const;

    // What-ifs (copies; the plan itself is unchanged): reroute every run
    // to at least `separationM`, or fit foil+braid shields bonded both
    // ends everywhere.
    [[nodiscard]] EmcPlan withMinSeparation(double separationM) const;
    [[nodiscard]] EmcPlan withShielding(double coverage = 0.99) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary(const EmcTargets& targets = {}) const;
    [[nodiscard]] std::string toCsv(const EmcTargets& targets = {}) const;

private:
    std::vector<EmcRun> runs_;
};

}  // namespace lumen::hal11
