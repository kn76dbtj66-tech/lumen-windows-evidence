#pragma once
// LUMEN hal12 -- surge-protection (SPD) coordination planning.
//
// hal10 planned the earth and hal11 the shape of the mains current; this
// module plans the bad day: a surge arriving at a node/adapter feed.
// The classic failure is not a missing SPD but long connecting leads --
// lead inductance adds ~1000 V per microhenry per kA/us on top of the
// clamp voltage. Also modelled: protection margin vs equipment
// withstand, SPD energy/rating utilisation, stage coordination
// (separation or decoupling), backup-fuse sanity, end-of-life/unknown
// status (unknown never passes), and a heuristic exposure risk score.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// injects a surge, tests an SPD, measures mains, switches a load,
// transmits, or enables output. Figures are labelled planning
// heuristics under stated assumptions -- not lightning-protection
// design, not certification, and not a substitute for a qualified
// LPS/electrical engineer.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal12 {

enum class SpdType { None, Type1, Type2, Type3 };
[[nodiscard]] const char* spdTypeName(SpdType t);
// Typical planning clamp (Up) heuristics per stage when no datasheet
// value is supplied: T1 2500 V, T2 1500 V, T3 1000 V, none -> 0.
[[nodiscard]] double typicalClampV(SpdType t);

// Lead inductance heuristic ~1 uH per metre of total lead loop.
[[nodiscard]] double leadInductanceUh(double leadLengthM);
// V = L * di/dt: 1 uH at 1 kA/us adds 1000 V.
[[nodiscard]] double leadVoltageV(double leadLengthM, double diDtKaPerUs);
// What the equipment actually sees: clamp + lead drop.
[[nodiscard]] double letThroughVoltageV(double clampV, double leadLengthM,
                                        double diDtKaPerUs);
// (withstand - let-through) / withstand, percent; negative = exposed.
[[nodiscard]] double protectionMarginPercent(double withstandV, double letThroughV);
// Energy absorbed estimate: clamp * current * duration, triangular
// waveform factor 0.5 by default. E[J] = V * kA * us / 1000 * factor.
[[nodiscard]] double spdEnergyJ(double clampV, double surgeCurrentKa,
                                double durationUs, double waveformFactor = 0.5);
// Stage coordination heuristic: adjacent stages coordinate when separated
// by >= 10 m of cable or a decoupling element is fitted; a finer stage
// downstream of a coarser one is required (T3 after T1 alone is a gap).
[[nodiscard]] bool stagesCoordinate(SpdType upstream, SpdType downstream,
                                    double separationM, bool hasDecoupler);

struct ExposureFactors {
    bool overheadSupplyLine = false;
    bool isolatedBuilding = false;
    double buildingHeightM = 10.0;
    double lightningDensityPerKm2Year = 1.0;  // caller-supplied region data
    bool longOutdoorCableRun = false;
    bool criticalLoad = false;
};
// Heuristic 0..100 exposure score (additive factors, clamped). Advice
// about where to spend protection money, not a risk assessment standard.
[[nodiscard]] double exposureRiskScore(const ExposureFactors& f);
// Stage advice from score + position: service entrance vs point of use.
[[nodiscard]] SpdType recommendedSpdType(double riskScore, bool atServiceEntrance);

enum class SpdHealth { Ok, EndOfLife, Unknown };
[[nodiscard]] const char* spdHealthName(SpdHealth h);

struct SurgePath {
    std::string id;
    double equipmentWithstandV = 1500.0;  // impulse withstand of the load
    SpdType spdType = SpdType::Type2;
    double spdClampV = 0.0;        // 0 = use typicalClampV(spdType)
    double leadLengthM = 0.5;      // total in+out lead loop
    double surgeCurrentKa = 10.0;  // design surge at this point
    double diDtKaPerUs = 1.0;
    double durationUs = 20.0;
    double spdRatedKa = 20.0;      // SPD discharge rating (same waveform)
    SpdHealth health = SpdHealth::Ok;
    SpdType upstreamType = SpdType::None;  // stage before this one, if any
    double separationM = 0.0;              // cable between stages
    bool hasDecoupler = false;
    double backupFuseA = 0.0;       // 0 = unknown (never passes silently)
    double maxBackupFuseA = 0.0;    // 0 = manufacturer limit unknown
    bool critical = false;
};

struct SurgeTargets {
    double minMarginPercent = 20.0;  // wanted headroom under withstand
    double maxLeadLengthM = 0.5;     // classic short-lead rule of thumb
};

enum class SurgeVerdict { Protected, Tight, Exposed, Unprotected };
[[nodiscard]] const char* surgeVerdictName(SurgeVerdict v);

struct SurgeEvaluation {
    double clampV = 0.0;
    double leadVoltageV = 0.0;
    double letThroughV = 0.0;
    double marginPercent = 0.0;
    double energyJ = 0.0;
    double ratingUtilisation = 0.0;  // design surge / SPD rating
    bool coordinated = true;
    SurgeVerdict verdict = SurgeVerdict::Protected;
    std::vector<hal2::Issue> issues;
};

[[nodiscard]] SurgeEvaluation evaluatePath(const SurgePath& path,
                                           const SurgeTargets& targets = {});

class SurgePlan {
public:
    bool addPath(const SurgePath& path, std::string* error = nullptr);
    bool removePath(const std::string& id);
    [[nodiscard]] const std::vector<SurgePath>& paths() const { return paths_; }
    [[nodiscard]] const SurgePath* findPath(const std::string& id) const;

    [[nodiscard]] std::vector<SurgeEvaluation> evaluateAll(
        const SurgeTargets& targets = {}) const;
    [[nodiscard]] std::string worstPathId(const SurgeTargets& targets = {}) const;
    [[nodiscard]] int countVerdict(SurgeVerdict v,
                                   const SurgeTargets& targets = {}) const;

    // What-ifs (copies): shorten every lead loop to at most a cap, or
    // fit a finer clamp everywhere (explicit clamp value, type kept).
    [[nodiscard]] SurgePlan withMaxLeadLengthM(double maxLeadLengthM) const;
    [[nodiscard]] SurgePlan withClampV(double clampV) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary(const SurgeTargets& targets = {}) const;
    [[nodiscard]] std::string toCsv(const SurgeTargets& targets = {}) const;

private:
    std::vector<SurgePath> paths_;
};

}  // namespace lumen::hal12
