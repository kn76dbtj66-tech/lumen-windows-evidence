#pragma once
// led4 rigging_thermal: the physical environment of the wall -- hanging
// point loads, wind load and ballast (outdoor), heat/HVAC/airflow, panel
// temperature derating, dew-point/condensation and ingress-protection
// suitability. ADVISORY estimates only: never a substitute for qualified
// rigger / structural / electrical sign-off. Demo mode: no output paths.
#include "lumen/led4/common.hpp"

namespace lumen::led4 {

// ------------------------------------------------------------------- rigging
struct WallStructure {
    int cols = 0, rows = 0;
    double panelWidthM = 0.5, panelHeightM = 0.5;
    double panelMassKg = 8.0;
    double extraMassKg = 0.0;        // processors, cable, frames, motors share
    double extraMassXM = -1.0;       // centre of extra mass; <0 = wall centre
    std::vector<double> hangingPointXM;  // x positions from wall left edge
    double pointCapacityKg = 250.0;  // rated capacity per point
    double safetyFactor = 1.0;       // applied to loads for utilisation
};

struct PointLoad {
    double xM = 0.0;
    double loadKg = 0.0;             // static share
    double designLoadKg = 0.0;       // loadKg * safetyFactor
    double utilisation = 0.0;        // designLoad / capacity
    bool overloaded = false;
};
struct RiggingReport {
    double totalMassKg = 0.0, areaM2 = 0.0, massPerM2 = 0.0;
    double widthM = 0.0, heightM = 0.0;
    double centreOfMassXM = 0.0;
    std::vector<PointLoad> points;   // sorted by x
    double maxUtilisation = 0.0;
    double imbalanceRatio = 1.0;     // max point load / min point load
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
};
// Static load distribution by tributary width: each hanging point carries
// the wall strip closer to it than to its neighbours (extra mass follows
// the same rule at its centre). Flags overloads, severe imbalance, points
// outside the wall, duplicates, and a centre of mass outside the support
// span (the wall would tip/rotate toward the unsupported side).
RiggingReport analyseRigging(const WallStructure& wall);

// ---------------------------------------------------------------------- wind
// Dynamic pressure q = 0.5 * rho * v^2 (rho = 1.225 kg/m3), gust factor
// multiplies speed before squaring. Invalid input -> 0.
double windPressurePa(double speedMs, double gustFactor = 1.0);
// Force on the wall: q * area * drag * solidFraction (porosity of mesh /
// transparent LED reduces the solid fraction below 1).
double windForceN(double speedMs, double areaM2, double dragCoeff = 1.2,
                  double solidFraction = 1.0, double gustFactor = 1.0);
struct WindReport {
    double pressurePa = 0.0, forceN = 0.0, forceKgf = 0.0;
    double overturningMomentNm = 0.0;   // force * centroid height
    double requiredBallastKg = 0.0;     // to resist overturning, with SF
    int beaufort = 0;
    IssueList issues;
};
// Ground-supported wall: ballast whose weight, acting at `baseDepthM`
// behind the front edge, resists the overturning moment with
// `safetyFactor`. Advisory; ground, fixings and local code govern for real.
WindReport analyseWind(double speedMs, double areaM2, double centroidHeightM,
                       double baseDepthM, double dragCoeff = 1.2,
                       double solidFraction = 1.0, double gustFactor = 1.0,
                       double safetyFactor = 1.5);
int beaufortScale(double speedMs);

// ------------------------------------------------------------------- thermal
// Electrical power that stays in the room as heat (the rest leaves as light
// through windows / onto the audience -- `lightEscapeFraction` 0..1).
double heatWatts(double electricalW, double lightEscapeFraction = 0.1);
double btuPerHour(double watts);
// Airflow to remove heat with an allowed air temperature rise:
// CFM = 3.16 * W / deltaT_F  (standard sensible-heat relation).
std::optional<double> requiredAirflowCfm(double heatW, double deltaTC);
// Sealed/ventilated room warm-up: energy balance on room air mass with
// air changes per hour exchanging with outside at ambient. Simplified
// advisory model (ignores walls/furniture thermal mass -> pessimistic).
std::optional<double> roomTempRiseC(double heatW, double volumeM3, double hours,
                                    double airChangesPerHour = 0.0);
// Panel internal temperature estimate from ambient + power density.
double panelTempEstimateC(double ambientC, double powerDensityWPerM2,
                          double coeffCPerWPerM2 = 0.04);
// Brightness derating the wall should apply at a panel temperature: 1.0 up
// to `kneeC`, then linear down to `floorFactor` at `maxC`, floor beyond.
double thermalDerateFactor(double panelTempC, double kneeC = 60.0,
                           double maxC = 85.0, double floorFactor = 0.4);

// --------------------------------------------------------------- environment
// Magnus-formula dew point. Invalid RH (<=0 or >100) -> nullopt.
std::optional<double> dewPointC(double tempC, double relativeHumidityPct);
double absoluteHumidityGM3(double tempC, double relativeHumidityPct);
struct CondensationCheck {
    double dewPoint = 0.0;
    double marginC = 0.0;      // surface temp - dew point
    bool risk = false;         // margin < safetyMarginC
    IssueList issues;
};
CondensationCheck checkCondensation(double airTempC, double relativeHumidityPct,
                                    double surfaceTempC,
                                    double safetyMarginC = 2.0);

struct IpRating {
    bool valid = false;
    int solids = -1;   // 0..6, -1 = X / unspecified
    int water = -1;    // 0..9, -1 = X / unspecified
};
IpRating parseIpRating(const std::string& text);  // e.g. "IP65", "IPX4"
struct EnvironmentSpec {
    bool outdoor = false;
    bool rainExposed = false;
    bool dusty = false;
    double minTempC = -10.0, maxTempC = 45.0;
    double maxHumidityPct = 90.0;
};
// Suitability of a panel (IP rating + operating envelope) for a site:
// outdoor/rain needs water >= 5 (jets) as a planning rule, dusty needs
// solids >= 5, and forecast extremes must sit inside the envelope.
IssueList checkEnvironment(const IpRating& ip, double panelMinTempC,
                           double panelMaxTempC, double panelMaxHumidityPct,
                           const EnvironmentSpec& site, double forecastMinC,
                           double forecastMaxC, double forecastMaxHumidityPct);

// ------------------------------------------------------------------ exports
std::string riggingCsv(const RiggingReport& report);
std::string riggingThermalJson(const RiggingReport& rigging,
                               const WindReport& wind);
std::string riggingThermalReport(const RiggingReport& rigging,
                                 const WindReport& wind);
std::string explainRiggingThermal(const RiggingReport& rigging,
                                  const WindReport& wind);

}  // namespace lumen::led4
