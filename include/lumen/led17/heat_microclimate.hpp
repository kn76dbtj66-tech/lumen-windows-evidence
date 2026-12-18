#pragma once
// LUMEN led17 -- LED-wall waste-heat microclimate planning (demo).
// Models: electrical-to-heat split (front/rear), surface temperature
// from heat flux + absorbed solar, Stefan-Boltzmann longwave exchange,
// view-factor mean radiant temperature at a pedestrian receptor,
// operative temperature, Steadman apparent temperature, stack-effect
// exhaust velocity/flow, box-model heat-island delta-T and its
// airflow inverse, and mitigation (albedo/shading/green) factors.
// Distinct from led11 thermal-airflow (inside the cabinet): this is
// the street/venue around the wall. Simplified planning arithmetic,
// NOT a CFD study or thermal-comfort certification.
#include "lumen/led17/common.hpp"

namespace lumen::led17 {

// Waste heat (kW): electrical power not leaving as useful light.
// opticalEfficiency01 in [0,1]. 0 on invalid input.
double wasteHeatKw(double electricalKw, double opticalEfficiency01);
// Heat flux (W/m2) over an area. 0 invalid.
double heatFluxWPerM2(double heatKw, double areaM2);
// Surface temperature (C): ambient + flux / convective coefficient
// (W/m2K, still air ~5, breezy ~15). nullopt on invalid input.
std::optional<double> surfaceTempC(double ambientC, double fluxWPerM2,
                                   double hConvWPerM2K);
// Absorbed solar flux (W/m2): irradiance * (1-albedo).
double absorbedSolarWPerM2(double irradianceWPerM2, double albedo01);
// Net longwave radiative flux (W/m2) surface -> sky:
// eps*sigma*(Tsurf^4 - Tsky^4), Kelvin internally. 0 invalid
// (emissivity in [0,1], temps > -273.15).
double netRadiativeFluxWPerM2(double emissivity01, double surfaceC,
                              double skyC);

// Approximate view factor from a receptor to a rectangular wall:
// F = A / (A + pi*d^2) (documented approximation, ->1 at the wall,
// ~A/(pi d^2) far away). 0 invalid.
double wallViewFactor(double wallAreaM2, double distanceM);
// Mean radiant temperature (C): fourth-power mix of wall and
// background by view factor. nullopt on invalid input.
std::optional<double> meanRadiantTempC(double wallSurfaceC,
                                       double backgroundC,
                                       double viewFactor01);
// Operative temperature (C): (hc*Tair + hr*Tmrt)/(hc+hr) with
// hr = 4.7 W/m2K and hc = 8.3*wind^0.6 (floor wind 0.1 m/s).
// nullopt on invalid input.
std::optional<double> operativeTempC(double airC, double meanRadiantC,
                                     double windMps);
// Steadman apparent temperature (C): T + 0.33*e - 0.70*wind - 4.0,
// e = vapour pressure (hPa) from Magnus saturation * RH.
// nullopt on invalid input (RH in [0,1]).
std::optional<double> apparentTempC(double airC, double rh01,
                                    double windMps);

enum class HeatRisk { Comfortable, Warm, Hot, Dangerous };
const char* toString(HeatRisk r);
// Bands on operative/apparent temperature (planning advisory):
// <27 comfortable, <32 warm, <38 hot, else dangerous.
HeatRisk classifyHeatRisk(double operativeOrApparentC);

// Stack-effect exhaust velocity (m/s): sqrt(2*g*H*dT/Tkelvin).
double stackVelocityMps(double heightM, double deltaTC, double ambientC);
// Volume flow (m3/s) through an opening at that velocity with a
// discharge coefficient (default 0.65). 0 invalid.
double stackFlowM3s(double openingAreaM2, double heightM, double deltaTC,
                    double ambientC, double dischargeCoeff01 = 0.65);
// Airflow (m3/s) to carry heat away with an allowed temperature
// rise: Q*1000/(rho*cp*dT), rho*cp ~ 1200 J/m3K. nullopt invalid.
std::optional<double> requiredAirflowM3s(double heatKw, double allowedDeltaTC);
// Exact inverse: heat (kW) a given airflow can carry at a delta-T.
double maxHeatKw(double airflowM3s, double allowedDeltaTC);
// Box-model heat-island delta-T (C): Q*1000/(1200*wind*height*width)
// for air advecting through a street canyon cross-section.
// nullopt on invalid input.
std::optional<double> heatIslandDeltaC(double heatKw, double windMps,
                                       double canyonHeightM,
                                       double canyonWidthM);
// Mitigation: heat reaching surroundings after shading/green/albedo
// measures remove a fraction. 0 invalid.
double mitigatedHeatKw(double heatKw, double reduction01);
// Reduction fraction needed to bring heat down to a target (inverse).
// nullopt invalid; 0 when already at/below target.
std::optional<double> requiredReduction01(double heatKw, double targetKw);

struct HeatReceptor {
    std::string id = "PAVEMENT1";
    double distanceM = 10.0;
    double ambientC = 30.0;
    double backgroundRadiantC = 32.0;
    double rh01 = 0.5;
    double windMps = 1.5;
    double comfortLimitC = 32.0;  // operative-temp planning limit
};
struct HeatWall {
    std::string id = "WALL1";
    double areaM2 = 40.0;
    double electricalKw = 8.0;
    double opticalEfficiency01 = 0.30;
    double frontHeatShare01 = 0.6;  // rest rejected at rear
    double solarIrradianceWPerM2 = 300.0;
    double albedo01 = 0.15;
    double emissivity01 = 0.9;
    double skyTempC = 10.0;
    double hConvWPerM2K = 12.0;
    double mitigationReduction01 = 0.0;
    std::vector<HeatReceptor> receptors = {HeatReceptor{}};
};
IssueList validateHeatWall(const HeatWall& w);

struct HeatReceptorPlan {
    std::string id;
    double viewFactor01 = 0.0;
    double meanRadiantC = 0.0;
    double operativeC = 0.0;
    double apparentC = 0.0;
    HeatRisk risk = HeatRisk::Comfortable;
};
struct HeatWallPlan {
    std::string id;
    bool ok = false;
    double wasteHeatKwValue = 0.0;
    double frontHeatKw = 0.0;
    double rearHeatKw = 0.0;
    double mitigatedHeatKwValue = 0.0;
    double surfaceTempCValue = 0.0;   // at first receptor ambient
    double radiativeFluxWPerM2 = 0.0;
    std::vector<HeatReceptorPlan> receptors;
    std::string hottestReceptorId;
    double hottestOperativeC = 0.0;
};
struct HeatPlan {
    bool ok = false;
    std::vector<HeatWallPlan> walls;  // valid walls, input order
    std::string worstWallId;          // hottest receptor operative temp
    double totalWasteHeatKw = 0.0;
    IssueList issues;
};
HeatPlan planHeat(const std::vector<HeatWall>& walls);
std::string heatCsv(const HeatPlan& plan);
std::string heatJson(const HeatPlan& plan);
std::string heatReportText(const HeatPlan& plan);
std::string explainHeatAI(const HeatPlan& plan);

}  // namespace lumen::led17
