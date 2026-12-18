#pragma once
// LUMEN led21 -- aeroelastic planning (demo only): vortex shedding
// (Strouhal), lock-in band, Reynolds regime, Scruton number and a
// planning VIV amplitude model, Den Hartog galloping criterion and
// onset speed, oscillatory lift, and shedding-cycle Miner sums for
// masts / truss chords / support members of an LED wall.
// Distinct from led12 static wind load & ballast and led13 SDOF
// isolation: this is flow-induced oscillation. Planning estimate
// only -- not a structural certification. Unknown section, wind,
// geometry or damping inputs are errors, never within limits.
#include "lumen/led21/common.hpp"

namespace lumen::led21 {

enum class SectionShape { Circular, Square, Rectangular, FlatPlate };
const char* toString(SectionShape s);
std::optional<SectionShape> parseSectionShape(const std::string& s);
// Illustrative Strouhal number by section; unknown shape has none.
double strouhalFor(SectionShape s);

// f_s = St * U / D, plus exact inverses. Invalid input -> 0.
double sheddingFrequencyHz(double strouhal, double windMs, double diameterM);
double windSpeedForSheddingMs(double strouhal, double freqHz, double diameterM);
double diameterForSheddingM(double strouhal, double windMs, double freqHz);

// Member natural frequency from modal stiffness / mass, and period.
double naturalFrequencyHz(double stiffnessNPerM, double massKg);
double periodS(double freqHz);

// Reduced velocity Vr = U / (f_n * D); lock-in centres near Vr=1/St.
double reducedVelocity(double windMs, double naturalHz, double diameterM);
// Critical (lock-in centre) wind speed U_crit = f_n * D / St.
double criticalWindSpeedMs(double naturalHz, double diameterM, double strouhal);
struct SpeedBand { double lowMs = 0.0; double highMs = 0.0; };
// Planning lock-in band [0.8, 1.2] * U_crit (caller half-width frac).
SpeedBand lockInBandMs(double naturalHz, double diameterM, double strouhal,
                       double halfWidthFraction = 0.2);
// nullopt when any input is unknown/invalid -- never "not in band".
std::optional<bool> inLockInBand(double windMs, double naturalHz,
                                 double diameterM, double strouhal,
                                 double halfWidthFraction = 0.2);

// Reynolds number Re = U*D/nu and coarse drag regime of a cylinder.
double reynoldsNumber(double windMs, double diameterM,
                      double kinematicViscosityM2S = 1.46e-5);
enum class FlowRegime { Subcritical, Critical, Supercritical };
const char* toString(FlowRegime r);
std::optional<FlowRegime> classifyFlowRegime(double reynolds);

// Log decrement delta ~= 2*pi*zeta (small damping), and inverse.
double logDecrementFromDampingRatio(double zeta);
double dampingRatioFromLogDecrement(double delta);
// Scruton number Sc = 2*pi*m'*delta / (rho*D^2), m' = mass/length.
double scrutonNumber(double massPerLengthKgM, double logDecrement,
                     double diameterM, double airDensityKgM3 = 1.225);
// Exact inverses: damping needed to reach a target Scruton number.
double logDecrementForScruton(double targetSc, double massPerLengthKgM,
                              double diameterM, double airDensityKgM3 = 1.225);
double dampingRatioForScruton(double targetSc, double massPerLengthKgM,
                              double diameterM, double airDensityKgM3 = 1.225);
// Planning VIV peak amplitude model A/D = 1 / (1 + Sc/8): monotone
// decreasing, A/D=1 undamped, 0.5 at Sc=8. Illustrative only.
double vivAmplitudeRatio(double scruton);
double vivAmplitudeM(double scruton, double diameterM);
// Scruton needed so the model amplitude ratio stays <= target.
double scrutonForAmplitudeRatio(double targetRatio);

// Dynamic pressure q = 0.5*rho*U^2; oscillatory lift per unit
// length F' = q*D*C_L and over a member length.
double dynamicPressurePa(double windMs, double airDensityKgM3 = 1.225);
double liftPerLengthN(double windMs, double diameterM, double liftCoeff,
                      double airDensityKgM3 = 1.225);
double totalLiftN(double windMs, double diameterM, double liftCoeff,
                  double lengthM, double airDensityKgM3 = 1.225);

// Den Hartog galloping criterion H = dCl/dalpha + Cd; the section
// is galloping-prone (in this model) when H < 0. nullopt if unknown.
std::optional<double> denHartogCriterion(double dClDalphaPerRad, double dragCoeff);
std::optional<bool> gallopingProne(double dClDalphaPerRad, double dragCoeff);
// Planning onset speed U_g = 4*pi*m'*f_n*delta / (rho*D*|H|);
// 0 when not prone or inputs invalid (never a "safe speed").
double gallopingOnsetMs(double massPerLengthKgM, double naturalHz,
                        double logDecrement, double diameterM,
                        double criterionH, double airDensityKgM3 = 1.225);

// Shedding cycles accumulated over an exposure, and a Miner sum
// over wind bins. A bin with unknown allowable cycles is an error
// in assessMiner, never zero damage.
double sheddingCycles(double freqHz, double hours);
struct CycleBin {
    double freqHz = 0.0;
    double hours = 0.0;
    std::optional<double> allowableCycles;  // unknown -> error
};
struct MinerReport {
    double damage = 0.0;          // sum n_i / N_i
    double totalCycles = 0.0;
    bool complete = false;        // false if any bin unknown/invalid
    IssueList issues;
};
MinerReport assessMiner(const std::vector<CycleBin>& bins);

enum class AeroVerdict {
    Indeterminate,        // missing/unknown input -- never fit
    WithinPlanningLimits,
    LockInRisk,
    HighAmplitudeRisk,
    GallopingRisk
};
const char* toString(AeroVerdict v);
int aeroVerdictRank(AeroVerdict v);  // higher = worse; Indeterminate highest

struct AeroInput {
    std::string id;
    std::optional<SectionShape> shape;      // or explicit strouhal
    std::optional<double> strouhal;
    std::optional<double> windMs;
    std::optional<double> diameterM;
    std::optional<double> naturalHz;
    std::optional<double> massPerLengthKgM;
    std::optional<double> dampingRatio;     // zeta
    std::optional<double> airDensityKgM3 = 1.225;
    std::optional<double> dClDalphaPerRad;  // optional galloping check
    std::optional<double> dragCoeff;
    double amplitudeRatioLimit = 0.5;       // planning limit on A/D
};
struct AeroReport {
    std::string id;
    AeroVerdict verdict = AeroVerdict::Indeterminate;
    std::optional<double> sheddingHz;
    std::optional<double> reducedVelocity;
    std::optional<double> criticalWindMs;
    std::optional<bool> inLockIn;
    std::optional<double> scruton;
    std::optional<double> amplitudeRatio;
    std::optional<double> gallopingOnsetMs;  // set only if prone
    IssueList issues;
};
AeroReport assessAeroelastic(const AeroInput& in);
std::vector<AeroReport> assessAeroelasticBatch(const std::vector<AeroInput>& ins);
std::optional<AeroVerdict> worstAeroVerdict(const std::vector<AeroReport>& rs);
std::string aeroReportJson(const AeroReport& r);
std::string aeroReportsCsv(const std::vector<AeroReport>& rs);

}  // namespace lumen::led21
