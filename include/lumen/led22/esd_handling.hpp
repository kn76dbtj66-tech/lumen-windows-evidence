#pragma once
// LUMEN led22 -- ESD handling planning (demo only): static charge,
// discharge energy/peak current, RC decay, triboelectric charging
// vs humidity, surface-resistance classes, wrist-strap band and
// ionizer offset for LED module/driver service benches. Distinct
// from led14 radiated/conducted EMC: this is charge on people and
// surfaces. Planning estimates only -- not an ESD-programme audit
// or certification. Unknown voltage, withstand rating, resistance
// or humidity inputs are errors, never treated as safe.
#include "lumen/led22/common.hpp"

namespace lumen::led22 {

// Illustrative discharge source models (capacitance / series R).
enum class DischargeModel { HumanBody, Machine, ChargedDevice };
const char* toString(DischargeModel m);
std::optional<DischargeModel> parseDischargeModel(const std::string& s);
double modelCapacitancePf(DischargeModel m);   // 100 / 200 / 10 pF
double modelResistanceOhm(DischargeModel m);   // 1500 / 10 / 10 ohm

// Q = C*V (coulombs, C in pF). 0 on invalid input.
double chargeCoulomb(double capacitancePf, double voltageV);
// E = 0.5*C*V^2 (joules). Sign of V irrelevant; 0 on invalid.
double dischargeEnergyJ(double capacitancePf, double voltageV);
// Peak current planning estimate V/R (A). 0 on invalid.
double peakCurrentA(double voltageV, double resistanceOhm);
// RC time constant (s), C in pF. 0 on invalid.
double timeConstantS(double resistanceOhm, double capacitancePf);
// V(t) = V0 * exp(-t/tau). nullopt on invalid input.
std::optional<double> voltageAfterDecayV(double v0, double elapsedS,
                                         double tauS);
// Time to decay |V0| -> |Vtarget| (s); 0 if already there.
std::optional<double> decayTimeS(double v0, double vTarget, double tauS);
// Inverse: largest R (ohm) that decays V0->Vtarget within timeS.
std::optional<double> maxResistanceForDecayOhm(double v0, double vTarget,
                                               double capacitancePf,
                                               double timeS);
// Charge-relaxation time in a bulk material: tau = eps0*epsR*rho
// (rho in ohm*m). 0 on invalid.
double relaxationTimeS(double relativePermittivity, double resistivityOhmM);

// Triboelectric series position (illustrative, + charges positive).
enum class TriboMaterial {
    Glass, Nylon, Wool, HumanSkin, Cotton, Polyester, Pvc, Ptfe
};
const char* toString(TriboMaterial m);
std::optional<TriboMaterial> parseTriboMaterial(const std::string& s);
double triboRank(TriboMaterial m);  // +4 .. -4 planning scale
// Separation index 0..1 from rank distance.
double triboSeparationIndex(TriboMaterial a, TriboMaterial b);
// Walking/separation body-voltage planning model (V): 15 kV at full
// separation and <=15 %RH, falling exponentially with humidity.
// nullopt on invalid separation/RH -- unknown is not zero volts.
std::optional<double> triboVoltageV(double separationIndex, double rhPercent);

// Surface resistance classes (planning bands, ohm).
enum class ResistanceClass { Conductive, Dissipative, Insulative };
const char* toString(ResistanceClass c);
// <1e4 conductive, [1e4,1e11) dissipative, >=1e11 insulative.
std::optional<ResistanceClass> classifyResistance(double ohm);
// Wrist-strap system planning band check (caller limits govern).
std::optional<bool> wristStrapInBand(double ohm, double lowOhm = 7.5e5,
                                     double highOhm = 3.5e7);
// Ionizer balance: |offset| within caller limit (default 35 V).
std::optional<bool> ionizerBalanced(double offsetV, double limitV = 35.0);

enum class EsdVerdict {
    Indeterminate,        // missing/unknown input -- never safe
    WithinPlanningLimits,
    ControlsRequired,     // strap/surface/RH/ionizer control issue
    ExceedsWithstand      // body voltage above device rating
};
const char* toString(EsdVerdict v);
int esdVerdictRank(EsdVerdict v);  // Indeterminate ranks worst

struct EsdInput {
    std::string id;
    std::optional<double> bodyVoltageV;
    std::optional<double> deviceWithstandV;   // e.g. HBM rating
    std::optional<DischargeModel> model;
    std::optional<double> worksurfaceOhm;
    std::optional<double> wristStrapOhm;
    std::optional<double> rhPercent;
    std::optional<double> ionizerOffsetV;     // omit only if no ionizer
    bool ionizerFitted = false;
};
struct EsdReport {
    std::string id;
    EsdVerdict verdict = EsdVerdict::Indeterminate;
    std::optional<double> chargeMicroCoulomb;
    std::optional<double> energyMilliJoule;
    std::optional<double> peakCurrentA;
    std::optional<double> withstandMarginV;   // rating - |body V|
    std::optional<ResistanceClass> surfaceClass;
    IssueList issues;
};
EsdReport assessEsd(const EsdInput& in);
std::vector<EsdReport> assessEsdBatch(const std::vector<EsdInput>& ins);
std::optional<EsdVerdict> worstEsdVerdict(const std::vector<EsdReport>& rs);
std::string esdReportJson(const EsdReport& r);
std::string esdReportsCsv(const std::vector<EsdReport>& rs);

}  // namespace lumen::led22
