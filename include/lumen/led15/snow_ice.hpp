#pragma once
// LUMEN led15 -- LED-wall snow & ice loading planning (demo only).
// Models: EN 1991-1-3-shaped roof snow load s = mu*Ce*Ct*sg with a
// slope shape factor, drift surcharge at a parapet/step, glaze/rime
// ice accretion mass and pressure, melt energy (sensible + latent)
// and de-icing heater power/time, and sliding-snow force vs
// friction for snow guards.
// Planning estimate only: NOT a structural certification and NOT a
// snow-code check (no load combinations, accidental drift cases,
// ponding, creep or connection verification); never replaces a
// qualified engineer's sign-off and the local snow code.
#include "lumen/led15/common.hpp"

namespace lumen::led15 {

enum class IceKind { Glaze, Rime, WetSnow };
const char* toString(IceKind k);
// Planning densities (kg/m3): glaze 917, rime 600, wet snow 400.
double iceDensityKgM3(IceKind k);

// Roof shape factor mu for a mono-pitch slope (deg): 0.8 up to 30,
// linear to 0 at 60, 0 beyond. 0 on invalid input.
double snowShapeFactorMu(double slopeDeg);
// Roof snow load (kPa): mu*Ce*Ct*sg. 0 on invalid input.
double roofSnowLoadKpa(double groundSnowKpa, double mu, double exposureCe,
                       double thermalCt);
// Drift surcharge load (kPa) at a step/parapet: driftFactor times
// the roof load (factor typically 1..3, caller-supplied).
double driftSnowLoadKpa(double roofLoadKpa, double driftFactor);
// Inverse: largest ground snow (kPa) whose roof load stays within a
// rating. nullopt when mu/Ce/Ct make the load identically zero
// (unbounded) or input invalid.
std::optional<double> maxGroundSnowKpa(double ratedKpa, double mu,
                                       double exposureCe, double thermalCt);
// Ice pressure (Pa): rho*g*t. 0 on invalid input.
double icePressurePa(double thicknessMm, IceKind kind = IceKind::Glaze);
// Inverse of icePressurePa (mm). nullopt on invalid input.
std::optional<double> iceThicknessMmForPressure(double pressurePa,
                                                IceKind kind = IceKind::Glaze);
// Accreted mass (kg) over an area. 0 on invalid input.
double iceMassKg(double areaM2, double thicknessMm,
                 IceKind kind = IceKind::Glaze);
// Snow mass (kg) from a load over an area: load(kPa)*area*1000/g.
double snowMassKg(double loadKpa, double areaM2);
// Melt energy (kWh): m*(cpIce*dT + Lf)/3.6e6, cpIce=2100 J/kgK,
// Lf=334 kJ/kg; dT = degrees below 0 the ice starts at (>=0).
// 0 on invalid input.
double meltEnergyKwh(double massKg, double startBelowZeroC = 0.0);
// Heater power (W) to melt mass in targetHours at efficiency01.
// 0 on invalid input.
double deicingPowerW(double massKg, double targetHours,
                     double efficiency01 = 0.7, double startBelowZeroC = 0.0);
// Inverse: hours to melt with an installed heater. nullopt when
// power/efficiency invalid or zero (never melts).
std::optional<double> meltTimeHours(double massKg, double heaterW,
                                    double efficiency01 = 0.7,
                                    double startBelowZeroC = 0.0);
// Net sliding force (N) of a snow/ice mass on a slope after
// friction: max(0, m*g*(sin - muF*cos)). 0 on invalid input.
double slidingSnowForceN(double massKg, double slopeDeg, double frictionMu);
// Required snow-guard line load (N/m) across a width, with a safety
// factor. 0 on invalid input.
double snowGuardLineLoadNPerM(double massKg, double slopeDeg,
                              double frictionMu, double widthM,
                              double safetyFactor = 1.5);
// Critical slope (deg) where sliding starts: atan(muF).
// nullopt on invalid input.
std::optional<double> criticalSlidingSlopeDeg(double frictionMu);

struct SnowZone {
    std::string id = "TOP1";
    double areaM2 = 20.0;
    double widthM = 10.0;           // guard line width
    double slopeDeg = 10.0;
    double groundSnowKpa = 1.5;     // sg
    double exposureCe = 1.0;
    double thermalCt = 1.0;
    double driftFactor = 1.0;       // 1 = no drift surcharge
    double iceThicknessMm = 10.0;
    IceKind iceKind = IceKind::Glaze;
    double ratedLoadKpa = 2.5;      // cabinet/structure rating
    double frictionMu = 0.3;        // snow-on-surface friction
    double installedHeaterW = 2000.0;
    double targetMeltHours = 4.0;
    double heaterEfficiency01 = 0.7;
    double startBelowZeroC = 5.0;
};
IssueList validateSnowZone(const SnowZone& z);

struct SnowZonePlan {
    std::string id;
    bool ok = false;
    double shapeMu = 0.0;
    double roofLoadKpa = 0.0;
    double driftLoadKpa = 0.0;
    double iceLoadKpa = 0.0;
    double totalLoadKpa = 0.0;      // drift + ice (drift includes roof)
    double utilisation01 = 0.0;     // total / rated
    double snowMassKgValue = 0.0;
    double iceMassKgValue = 0.0;
    double meltEnergyKwhValue = 0.0;  // ice only
    double requiredHeaterW = 0.0;
    std::optional<double> meltTimeHoursValue;
    double slidingForceN = 0.0;
    double guardLineLoadNPerM = 0.0;
    IssueList issues;
};

struct SnowPlan {
    bool ok = false;
    std::vector<SnowZonePlan> zones;  // input order, invalid excluded
    double worstUtilisation01 = 0.0;
    std::string worstZoneId;
    double totalSnowMassKg = 0.0;
    double totalIceMassKg = 0.0;
    double totalRequiredHeaterW = 0.0;
    double totalInstalledHeaterW = 0.0;
    IssueList issues;  // aggregated (zone issues + plan-level)
};
SnowPlan planSnow(const std::vector<SnowZone>& zones);

std::string snowCsv(const SnowPlan& plan);
std::string snowJson(const SnowPlan& plan);
std::string snowReportText(const SnowPlan& plan);
std::string explainSnowAI(const SnowPlan& plan);

}  // namespace lumen::led15
