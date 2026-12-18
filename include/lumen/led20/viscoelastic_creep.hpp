#pragma once
// LUMEN led20 -- viscoelastic creep / relaxation planning (demo
// only). Models: Prony-series stress-relaxation modulus, Findley
// power-law creep compliance and strain, Burgers four-element
// creep strain and recovery after unloading, WLF time-temperature
// shift factor and reduced time, Larson-Miller creep-rupture
// parameter with life/temperature inverses, and bolted-joint
// preload relaxation from a relaxation-modulus ratio. Distinct
// from led16 fastener fatigue, led13 deflection, led10 aging and
// led19 freeze-thaw damage: this is time-dependent polymer /
// encapsulant / gasket deformation under sustained load.
// Planning estimate only -- not a materials certification.
// Unknown material parameters are errors, never within limits.
#include "lumen/led20/common.hpp"

namespace lumen::led20 {

struct PronyTerm {
    double modulusMpa = 0.0;   // arm modulus Ei
    double tauHours = 1.0;     // relaxation time
};
// Relaxation modulus (MPa): E_inf + sum Ei * exp(-t/tau_i).
// Invalid terms (Ei<0 or tau<=0) make the whole call 0 -- an
// unknown arm is never silently dropped.
double relaxationModulusMpa(double timeHours, double equilibriumMpa,
                            const std::vector<PronyTerm>& terms);
// Instantaneous modulus E0 = E_inf + sum Ei. 0 invalid.
double instantaneousModulusMpa(double equilibriumMpa,
                               const std::vector<PronyTerm>& terms);
// Relaxation ratio E(t)/E0, 0..1. 0 invalid.
double relaxationRatio01(double timeHours, double equilibriumMpa,
                         const std::vector<PronyTerm>& terms);
// Time (h) at which a single-term relaxation falls to a ratio of
// E0. nullopt invalid / ratio unreachable (below E_inf/E0 or >=1).
std::optional<double> timeForRelaxationRatioHours(
    double ratio01, double equilibriumMpa, double armMpa, double tauHours);
// Stress (MPa) under constant strain: epsilon * E(t).
double relaxedStressMpa(double strain01, double timeHours,
                        double equilibriumMpa,
                        const std::vector<PronyTerm>& terms);

// Findley creep compliance (1/MPa): J0 + A * t^n (t in hours).
// 0 invalid (J0<=0, A<0, n outside (0,1], t<0).
double findleyCompliancePerMpa(double timeHours, double j0PerMpa,
                               double aPerMpa, double exponentN);
// Creep strain under constant stress: sigma * J(t).
double findleyStrain01(double stressMpa, double timeHours, double j0PerMpa,
                       double aPerMpa, double exponentN);
// Inverse: hours for creep strain to reach a target above the
// instantaneous strain. nullopt invalid / target <= sigma*J0.
std::optional<double> hoursForFindleyStrain(double strain01,
                                            double stressMpa,
                                            double j0PerMpa, double aPerMpa,
                                            double exponentN);
// Creep rate (strain/h): sigma * A * n * t^(n-1); t=0 with n<1 is
// singular -> nullopt (never reported as a finite rate).
std::optional<double> findleyCreepRatePerHour(double stressMpa,
                                              double timeHours,
                                              double aPerMpa,
                                              double exponentN);
// Secant creep modulus (MPa) at time t: 1/J(t).
double secantCreepModulusMpa(double timeHours, double j0PerMpa,
                             double aPerMpa, double exponentN);

struct BurgersModel {
    double springMpa = 1000.0;        // instantaneous spring E1
    double kelvinMpa = 500.0;         // Kelvin spring E2
    double kelvinViscosityMpaH = 5000.0;  // Kelvin dashpot eta2
    double flowViscosityMpaH = 200000.0;  // Maxwell dashpot eta1
};
// Burgers creep strain: sigma*(1/E1 + (1/E2)(1-exp(-t/tau)) +
// t/eta1), tau = eta2/E2. 0 invalid (any parameter <= 0).
double burgersStrain01(double stressMpa, double timeHours,
                       const BurgersModel& m);
// Retardation time tau = eta2/E2 (h). 0 invalid.
double burgersRetardationHours(const BurgersModel& m);
// Permanent (unrecoverable) strain after unloading: sigma*t_load/
// eta1 (viscous flow only). 0 invalid.
double burgersPermanentStrain01(double stressMpa, double loadHours,
                                const BurgersModel& m);
// Residual strain a recovery time after unloading following a load
// duration (superposition): permanent + Kelvin part decaying as
// (sigma/E2)(1-exp(-t_load/tau)) * exp(-t_rec/tau).
double burgersResidualStrain01(double stressMpa, double loadHours,
                               double recoveryHours, const BurgersModel& m);
// Recovered fraction of the strain at unloading, 0..1. 0 invalid.
double burgersRecovered01(double stressMpa, double loadHours,
                          double recoveryHours, const BurgersModel& m);

// WLF shift factor log10(aT) = -C1 (T-Tref)/(C2 + (T-Tref)).
// nullopt invalid (denominator <= 0: at/below the Vogel point --
// unknown regime, never extrapolated as within limits).
std::optional<double> wlfLog10Shift(double temperatureC, double referenceC,
                                    double c1 = 17.44, double c2 = 51.6);
// Shift factor aT = 10^log10(aT). nullopt as above.
std::optional<double> wlfShiftFactor(double temperatureC, double referenceC,
                                     double c1 = 17.44, double c2 = 51.6);
// Reduced time (h at reference): t / aT. Hotter than reference
// (aT<1) accelerates: reduced time exceeds clock time.
std::optional<double> reducedTimeHours(double timeHours, double temperatureC,
                                       double referenceC, double c1 = 17.44,
                                       double c2 = 51.6);
// Inverse: clock hours at temperature T equivalent to a reduced
// time at reference. nullopt invalid.
std::optional<double> clockHoursForReduced(double reducedHours,
                                           double temperatureC,
                                           double referenceC,
                                           double c1 = 17.44,
                                           double c2 = 51.6);
// Temperature (C) giving a target log10 shift. nullopt invalid /
// shift >= C1 (unreachable asymptote).
std::optional<double> temperatureForWlfShiftC(double log10Shift,
                                              double referenceC,
                                              double c1 = 17.44,
                                              double c2 = 51.6);

// Larson-Miller parameter P = T_K * (C + log10(t_h)) / 1000,
// C ~ 20 illustrative. 0 invalid.
double larsonMillerParameter(double temperatureC, double lifeHours,
                             double constantC = 20.0);
// Inverse: rupture life (h) at a temperature for a parameter P.
std::optional<double> ruptureLifeHours(double parameter, double temperatureC,
                                       double constantC = 20.0);
// Inverse: temperature (C) for a life at a parameter P.
std::optional<double> temperatureForLifeC(double parameter, double lifeHours,
                                          double constantC = 20.0);
// Life fraction consumed: service hours / rupture life. 0 invalid.
double lifeFraction01(double serviceHours, double ruptureLifeHoursValue);

// Preload remaining (N) after relaxation: F0 * E(t)/E0 using a
// Prony ratio supplied by the caller. 0 invalid.
double remainingPreloadN(double initialPreloadN, double relaxationRatio);
// Preload loss fraction 1 - ratio, clamped 0..1. 0 invalid.
double preloadLoss01(double relaxationRatio);
// Re-torque interval (h, single-term model): time for preload to
// fall to a minimum fraction of initial. nullopt unreachable.
std::optional<double> retorqueIntervalHours(double minFraction01,
                                            double equilibriumMpa,
                                            double armMpa, double tauHours);
// Gasket compression set fraction: permanent strain / imposed
// strain, clamped 0..1. 0 invalid.
double compressionSet01(double permanentStrain01, double imposedStrain01);
// Sag (mm) of a span from creep strain growth: strain * span,
// caller geometry factor applied. 0 invalid.
double creepSagMm(double creepStrain01, double spanMm,
                  double geometryFactor = 1.0);

struct CreepExposure {
    std::string id = "GASKET1";
    // Unknown-critical inputs: nullopt = unknown, an error, entry
    // excluded -- never treated as within limits.
    std::optional<double> stressMpa = 1.0;
    std::optional<double> temperatureC = 30.0;
    double referenceC = 23.0;
    double equilibriumMpa = 90.0;
    std::vector<PronyTerm> prony{{20.0, 100.0}, {10.0, 5000.0}};
    double findleyJ0PerMpa = 0.008;
    double findleyAPerMpa = 0.0001;
    double findleyN = 0.25;
    BurgersModel burgers{};
    double serviceYears = 10.0;
    double strainLimit01 = 0.05;        // caller planning limit
    double preloadInitialN = 4000.0;
    double preloadMinFraction01 = 0.6;  // caller planning limit
    double larsonMillerP = 18.0;
    double lifeFractionLimit01 = 0.5;   // caller planning limit
};
IssueList validateCreepExposure(const CreepExposure& e);

struct CreepExposurePlan {
    std::string id;
    bool ok = false;  // within caller limits only; not a certification
    double serviceHours = 0.0;
    std::optional<double> reducedTimeHours;  // nullopt: WLF unknown
    double relaxationRatio01 = 0.0;          // at reduced time
    double remainingPreloadN = 0.0;
    double creepStrain01 = 0.0;              // Findley at reduced time
    double burgersStrain01 = 0.0;            // at clock service time
    std::optional<double> hoursToStrainLimit;  // reduced-time hours
    std::optional<double> ruptureLifeHours;
    double lifeFraction01 = 0.0;
};
struct CreepPlan {
    bool ok = false;
    std::vector<CreepExposurePlan> exposures;
    std::string worstExposureId;  // highest creep strain
    double maxCreepStrain01 = 0.0;
    IssueList issues;
};
CreepPlan planCreep(const std::vector<CreepExposure>& exposures);
std::string creepCsv(const CreepPlan& plan);
std::string creepJson(const CreepPlan& plan);
std::string creepReportText(const CreepPlan& plan);
std::string explainCreepAI(const CreepPlan& plan);

}  // namespace lumen::led20
