#pragma once
// LUMEN led16 -- LED-wall fasteners, anchors & fatigue (demo only).
// Models: ISO-metric bolt tensile stress area, torque/preload via
// the nut-factor relation T = K*F*d, proof-strength utilisation,
// preload relaxation, friction-grip (slip) capacity and its inverse,
// bolt shear capacity, minimum thread engagement, concrete anchor
// breakout in CCD shape (k*sqrt(fck)*hef^1.5), prying amplification,
// Basquin S-N fatigue life with its inverse, and Miner cumulative
// damage over a caller-supplied stress spectrum. Planning estimate
// only: NOT a structural certification and NOT a connection design
// (no partial factors, prying geometry, group/edge effects, thread
// stripping model or weld checks); never replaces a qualified
// structural engineer and the anchor manufacturer's data.
#include "lumen/led16/common.hpp"

namespace lumen::led16 {

// Tensile stress area (mm2) of an ISO metric thread:
// pi/4 * (d - 0.9382*pitch)^2. 0 on invalid input.
double boltStressAreaMm2(double diameterMm, double pitchMm);

enum class BoltClass { Class48, Class88, Class109, StainlessA270 };
const char* toString(BoltClass c);
// Planning proof strength (MPa): 4.8 -> 310, 8.8 -> 640,
// 10.9 -> 830, A2-70 -> 450.
double proofStrengthMpa(BoltClass c);
// Planning ultimate tensile strength (MPa): 400 / 800 / 1000 / 700.
double ultimateStrengthMpa(BoltClass c);

// Preload (N) from tightening torque: F = T/(K*d). K = nut factor
// (planning: 0.20 dry steel, 0.15 oiled, 0.12 waxed). 0 invalid.
double preloadFromTorqueN(double torqueNm, double nutFactorK,
                          double diameterMm);
// Inverse: torque (Nm) for a target preload. nullopt invalid.
std::optional<double> torqueForPreloadNm(double preloadN, double nutFactorK,
                                         double diameterMm);
// Preload stress (MPa = N/mm2): F/As. 0 on invalid input.
double preloadStressMpa(double preloadN, double stressAreaMm2);
// Utilisation of proof strength (0..>1): stress/proof. 0 invalid.
double proofUtilisation01(double preloadN, double stressAreaMm2,
                          BoltClass c);
// Largest preload (N) at a target proof utilisation (e.g. 0.7).
// 0 on invalid input.
double maxPreloadN(double utilisation01, double stressAreaMm2, BoltClass c);
// Clamp force (N) left after relaxation/embedment loss fraction.
// 0 on invalid input.
double clampAfterRelaxationN(double preloadN, double relaxation01);
// Friction-grip slip capacity (N) of a joint: mu * total clamp *
// friction interfaces. 0 on invalid input.
double slipCapacityN(double frictionMu, double totalClampN, int interfaces);
// Inverse: total clamp (N) needed to resist a shear load by
// friction with a safety factor. nullopt invalid / mu or
// interfaces zero (friction alone can never hold it).
std::optional<double> requiredClampN(double shearLoadN, double frictionMu,
                                     int interfaces,
                                     double safetyFactor = 1.25);
// Bolt shear capacity (N), planning: 0.6*fu*As*shear planes.
// 0 on invalid input.
double boltShearCapacityN(double stressAreaMm2, BoltClass c, int shearPlanes);
// Minimum thread engagement (mm), planning: factor * diameter
// (1.0 steel nut, 1.5 aluminium, 2.0 plastic insert). 0 invalid.
double minEngagementMm(double diameterMm, double materialFactor = 1.0);
// Concrete anchor breakout capacity (kN), CCD shape:
// N = k*sqrt(fck)*hef^1.5 / 1000, k = 7.2 cracked concrete
// (10.1 uncracked), fck MPa, hef mm. Single anchor, no edge/group
// reduction. 0 on invalid input.
double anchorBreakoutKn(double fckMpa, double embedmentMm,
                        bool crackedConcrete = true);
// Inverse: embedment (mm) needed for a target breakout capacity.
// nullopt on invalid input.
std::optional<double> requiredEmbedmentMm(double targetKn, double fckMpa,
                                          bool crackedConcrete = true);
// Prying-amplified bolt tension (N): applied * (1 + lever ratio),
// lever ratio = prying arm / bolt gauge, caller-supplied.
// 0 on invalid input.
double pryingTensionN(double appliedTensionN, double leverRatio);

// Basquin S-N life (cycles): N = Nref * (Sref/S)^m. 0 invalid.
double fatigueLifeCycles(double stressRangeMpa, double refStressMpa,
                         double refCycles, double slopeM);
// Inverse: allowable stress range (MPa) for a target life.
// nullopt on invalid input.
std::optional<double> allowableStressRangeMpa(double targetCycles,
                                              double refStressMpa,
                                              double refCycles, double slopeM);

struct FatigueBlock {
    double cycles = 100000.0;
    double stressRangeMpa = 60.0;
};
// Miner cumulative damage sum(n_i/N_i) over a spectrum; invalid
// blocks are skipped. nullopt when S-N parameters invalid or no
// valid block. Damage >= 1 predicts failure (planning rule).
std::optional<double> minerDamage(const std::vector<FatigueBlock>& spectrum,
                                  double refStressMpa, double refCycles,
                                  double slopeM);
// Remaining-life multiplier for repeating the same spectrum:
// 1/damage. nullopt when damage invalid or zero (unbounded).
std::optional<double> remainingLifeFactor(double damage);

struct JointSpec {
    std::string id = "BRACKET1";
    int boltCount = 8;
    double diameterMm = 12.0;         // M12
    double pitchMm = 1.75;
    BoltClass boltClass = BoltClass::Class88;
    double torqueNm = 86.0;
    double nutFactorK = 0.20;
    double relaxation01 = 0.10;
    double frictionMu = 0.30;         // faying surface
    int interfaces = 1;
    double shearLoadN = 20000.0;      // joint shear to resist
    double tensileLoadN = 8000.0;     // joint tension (prying incl.)
    double pryingLeverRatio = 0.25;
    double engagementMm = 14.0;
    double engagementFactor = 1.0;
    double anchorFckMpa = 30.0;
    double anchorEmbedmentMm = 100.0;
    bool crackedConcrete = true;
    double anchorTensileN = 15000.0;  // per anchor
    std::vector<FatigueBlock> spectrum{{100000.0, 60.0}, {10000.0, 90.0}};
    double snRefStressMpa = 90.0;     // detail category planning value
    double snRefCycles = 2000000.0;
    double snSlopeM = 3.0;
};
IssueList validateJointSpec(const JointSpec& j);

struct JointPlan {
    std::string id;
    bool ok = false;
    double stressAreaMm2 = 0.0;
    double preloadPerBoltN = 0.0;
    double proofUtilisation = 0.0;
    double clampPerBoltN = 0.0;          // after relaxation
    double slipCapacityNValue = 0.0;     // whole joint
    double slipUtilisation01 = 0.0;      // shear / capacity
    double shearCapacityNValue = 0.0;    // whole joint, bolt shear
    double boltTensionN = 0.0;           // prying, per bolt
    double minEngagementMmValue = 0.0;
    double anchorBreakoutKnValue = 0.0;
    double anchorUtilisation01 = 0.0;
    std::optional<double> fatigueDamage;
    std::optional<double> remainingLife;
    IssueList issues;
};

struct FastenerPlan {
    bool ok = false;
    std::vector<JointPlan> joints;  // input order, invalid excluded
    double worstUtilisation01 = 0.0;  // max of slip/anchor/proof/damage
    std::string worstJointId;
    IssueList issues;  // aggregated (joint issues + plan-level)
};
FastenerPlan planFasteners(const std::vector<JointSpec>& joints);

std::string fastenerCsv(const FastenerPlan& plan);
std::string fastenerJson(const FastenerPlan& plan);
std::string fastenerReportText(const FastenerPlan& plan);
std::string explainFastenerAI(const FastenerPlan& plan);

}  // namespace lumen::led16
