#pragma once
// LUMEN led15 -- LED-wall lightning / surge / earthing (demo only).
// Models: IEC 62305-shaped strike density Ng = 0.04*Td^1.25 and
// rectangular collection area, required protection efficiency and
// LPS class, rolling-sphere protected radius, separation distance
// s = ki*kc/km*l, vertical earth-rod / parallel-rod / ring
// resistance, and SPD let-through voltage including connecting-lead
// inductance plus an 8/20 us surge-energy estimate.
// Planning estimate only: NOT a lightning-protection certification
// and NOT an IEC 62305 risk assessment (no loss factors, internal
// systems, or step/touch verification); never replaces a qualified
// LPS designer's sign-off and local codes. No output is enabled.
#include "lumen/led15/common.hpp"

namespace lumen::led15 {

enum class LpsClass { None, IV, III, II, I };
const char* toString(LpsClass c);
// Rolling-sphere radius (m): I=20, II=30, III=45, IV=60, None=0.
double rollingSphereRadiusM(LpsClass c);
// Separation-distance factor ki: I=0.08, II=0.06, III/IV=0.04.
double separationKi(LpsClass c);
// Class from required efficiency E: >=0.98 I, >=0.95 II, >=0.90
// III, >=0.80 IV, else None. Invalid/<=0 -> None.
LpsClass lpsClassForEfficiency(double efficiency01);

// Ground flash density Ng (strikes/km2/yr): 0.04*Td^1.25, Td =
// thunderstorm days/yr. 0 on invalid input.
double groundFlashDensity(double thunderstormDaysPerYear);
// Collection area (m2) of a rectangular structure LxWxH:
// L*W + 6H(L+W) + 9*pi*H^2. 0 on invalid input.
double collectionAreaM2(double lengthM, double widthM, double heightM);
// Expected direct strikes/yr: Ng * Ae * 1e-6.
double expectedStrikesPerYear(double flashDensity, double areaM2);
// Required protection efficiency E = 1 - Rt/R (0 when R<=Rt).
// nullopt on invalid input.
std::optional<double> requiredEfficiency01(double riskPerYear,
                                           double tolerableRiskPerYear);
// Mean years between strikes: 1/rate. nullopt when rate <= 0.
std::optional<double> meanYearsBetweenStrikes(double strikesPerYear);
// Protected radius (m) at ground from a mast of height H under a
// rolling sphere R: sqrt(2RH-H^2), capped at R (H>=R -> R).
// 0 on invalid input.
double protectedRadiusM(double mastHeightM, LpsClass c);
// Protected radius (m) at a protected height h (< H): sphere
// geometry sqrt(2RH-H^2) - sqrt(2Rh-h^2), floored at 0.
double protectedRadiusAtHeightM(double mastHeightM, double protectedHeightM,
                                LpsClass c);
// Separation distance (m): ki*kc/km*l. 0 on invalid input.
double separationDistanceM(LpsClass c, double conductorLengthM,
                           double kc = 1.0, double km = 1.0);

// Single vertical rod resistance (ohm):
// rho/(2*pi*L) * (ln(8L/d) - 1). 0 on invalid input.
double earthRodResistanceOhm(double soilResistivityOhmM, double lengthM,
                             double diameterM = 0.016);
// n parallel rods with a utilisation factor (0,1] (spacing/screening
// losses): R1/(n*util). 0 on invalid input.
double parallelRodsResistanceOhm(double singleRodOhm, int rods,
                                 double utilisation01 = 0.8);
// Rods needed to reach a target resistance. -1 on invalid input,
// 0 when target already met by... (still >=1 in practice: returns
// at least 1 for positive single-rod resistance).
int requiredEarthRods(double singleRodOhm, double targetOhm,
                      double utilisation01 = 0.8);
// Ring/hemisphere earth resistance (ohm): rho/(2*pi*rEq) where
// rEq = sqrt(A/pi) for enclosed area A. 0 on invalid input.
double ringEarthResistanceOhm(double soilResistivityOhmM, double enclosedAreaM2);
// Earth potential rise (V): fault/strike current * earth R.
double earthPotentialRiseV(double currentA, double resistanceOhm);

// SPD let-through (V): clamp voltage + lead inductance drop
// L(uH/m ~1)*length * di/dt(kA/us) -> kV-scale term in volts:
// U = Uclamp + 1000 * leadM * didtKaPerUs (1 uH/m planning value).
double spdLetThroughV(double clampV, double leadLengthM,
                      double didtKaPerUs);
// Surge energy estimate (J) for an 8/20 us wave, documented
// simplification: E ~ Uclamp * Ipeak * 20us * 0.5 (triangular
// charge approximation Q ~ Ipeak*10us). 0 on invalid input.
double surgeEnergyJ(double clampV, double peakCurrentKa);
// Charge estimate (C): Ipeak(kA)*1000 * 10us.
double surgeChargeC(double peakCurrentKa);
// Protection margin ratio: withstand / let-through (>1 = survives
// on paper; planning target >= 1.25 i.e. Up <= 0.8*Uw).
// 0 on invalid input.
double protectionMarginRatio(double withstandV, double letThroughV);
// Max lead length (m) keeping let-through <= fraction*withstand.
// nullopt when clamp alone already exceeds the budget or invalid.
std::optional<double> maxSpdLeadLengthM(double clampV, double withstandV,
                                        double didtKaPerUs,
                                        double fraction01 = 0.8);

struct SurgeCircuit {
    std::string id = "MAINS1";
    double clampV = 1500.0;         // SPD voltage protection level Up
    double withstandV = 4000.0;     // equipment impulse withstand Uw
    double peakCurrentKa = 20.0;    // design surge (8/20)
    double spdRatedKa = 40.0;       // SPD nominal discharge In
    double leadLengthM = 0.5;       // total connecting leads
    double didtKaPerUs = 1.0;       // front steepness planning value
    double spdEnergyRatingJ = 1000.0;
};
IssueList validateSurgeCircuit(const SurgeCircuit& c);

struct LightningInputs {
    std::string id = "WALL1";
    double lengthM = 12.0;
    double widthM = 2.0;
    double heightM = 7.0;
    double thunderstormDaysPerYear = 25.0;
    double tolerableRiskPerYear = 1e-5;
    double lossFactor01 = 0.1;      // fraction of strikes causing loss
    double mastHeightM = 9.0;       // air-termination mast (0 = none)
    double conductorLengthM = 10.0; // down-conductor length l
    double kc = 0.66;               // current-sharing factor
    double km = 1.0;                // material factor (air=1, solid=0.5)
    double soilResistivityOhmM = 100.0;
    double rodLengthM = 3.0;
    double rodDiameterM = 0.016;
    int installedRods = 4;
    double rodUtilisation01 = 0.8;
    double targetEarthOhm = 10.0;
    double designStrikeKa = 100.0;  // for earth potential rise
    std::vector<SurgeCircuit> circuits;
};
IssueList validateLightningInputs(const LightningInputs& in);

struct SurgeCircuitPlan {
    std::string id;
    bool ok = false;
    double letThroughV = 0.0;
    double marginRatio = 0.0;
    double energyJ = 0.0;
    double chargeC = 0.0;
    std::optional<double> maxLeadLengthM;
    IssueList issues;
};

struct LightningPlan {
    bool ok = false;
    double flashDensity = 0.0;
    double collectionAreaM2Value = 0.0;
    double strikesPerYear = 0.0;
    std::optional<double> meanYearsBetween;
    double riskPerYear = 0.0;       // strikes * lossFactor
    std::optional<double> requiredEfficiency;
    LpsClass requiredClass = LpsClass::None;
    double protectedRadiusMValue = 0.0;       // at wall top height
    bool wallTopProtected = false;            // radius covers half-length
    double separationM = 0.0;
    double singleRodOhm = 0.0;
    double earthOhm = 0.0;
    int requiredRods = 0;
    double earthPotentialRiseVValue = 0.0;
    std::vector<SurgeCircuitPlan> circuits;   // input order
    double worstMarginRatio = 0.0;            // min over valid circuits
    std::string worstCircuitId;
    IssueList issues;
};
LightningPlan planLightning(const LightningInputs& in);

std::string lightningCsv(const LightningPlan& plan);
std::string lightningJson(const LightningPlan& plan);
std::string lightningReportText(const LightningInputs& in,
                                const LightningPlan& plan);
std::string explainLightningAI(const LightningPlan& plan);

}  // namespace lumen::led15
