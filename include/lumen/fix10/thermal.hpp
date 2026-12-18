#pragma once
// LUMEN fixture depth-10: thermal / heat-load planning (lumen::fix10).
//
// Planning arithmetic only: entered electrical watts become room heat
// (times a caller-declared heat fraction and duty), required ventilation
// airflow for a target temperature rise, temperature rise at a declared
// air-change rate, and linear output derating of a fixture between its
// declared derate-start and cut-off ambient temperatures. Air properties
// are the standard dry-air approximations (rho=1.2 kg/m3, cp=1005 J/kgK)
// and are named in every report; humidity, stratification, solar gain,
// audience heat (unless entered as a source) and HVAC behaviour are not
// modelled. Demo mode only: data, nothing switches or emits output.
//
// Unknown stays unknown: a source without entered watts contributes
// nothing to the known sum and is named; totals are "at least this".
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix10 {

inline constexpr double kAirDensityKgM3 = 1.2;
inline constexpr double kAirCpJPerKgK = 1005.0;
inline constexpr double kWattsToBtuPerHour = 3.412141633;

struct HeatSource {
    std::string id;
    std::string label;
    std::optional<double> watts;   // per unit electrical; absent = unknown
    double duty = 1.0;             // simultaneous fraction [0,1]
    double heatFraction = 1.0;     // share of watts becoming room heat [0,1]
    int quantity = 1;
};

struct ThermalIssue {
    std::string code;
    std::string detail;
};
[[nodiscard]] std::vector<ThermalIssue> validateThermal(const std::vector<HeatSource>& sources);

// Heat from one source in watts; nullopt when watts unknown/invalid.
[[nodiscard]] std::optional<double> sourceHeatW(const HeatSource& s);
[[nodiscard]] double wattsToBtuPerHour(double watts);
[[nodiscard]] std::optional<double> btuPerHourToWatts(double btuPerHour);
// Refrigeration tons (1 ton = 12000 BTU/h) for HVAC conversations.
[[nodiscard]] double wattsToTons(double watts);

struct HeatReport {
    double knownHeatW = 0.0;
    double knownHeatBtuPerHour = 0.0;
    double knownHeatTons = 0.0;
    int unknownSources = 0;
    std::vector<std::string> unknownIds;
    std::vector<ThermalIssue> issues;
    std::string modelNote =
        "dry-air rho=1.2 kg/m3 cp=1005 J/kgK; known sources only (lower bound)";
};
[[nodiscard]] HeatReport evaluateHeat(const std::vector<HeatSource>& sources);

// Airflow needed to hold temperature rise <= deltaTK at heatW.
// Q[m3/s] = P / (rho*cp*deltaT). nullopt on invalid (deltaT<=0, heat<0).
[[nodiscard]] std::optional<double> requiredAirflowM3PerHour(double heatW, double deltaTK);
[[nodiscard]] std::optional<double> requiredAirflowCfm(double heatW, double deltaTK);
// Air changes per hour that airflow means in a room, and vice versa.
[[nodiscard]] std::optional<double> airChangesPerHour(double airflowM3PerHour, double volumeM3);
// Temperature rise at a declared ACH; nullopt when ACH/volume invalid.
// Zero heat is a real 0 rise; zero ACH with heat is invalid (unbounded),
// reported as nullopt rather than infinity.
[[nodiscard]] std::optional<double> temperatureRiseK(double heatW, double volumeM3,
                                                     double airChangesPerHour);
// Time for a sealed room's air alone to rise deltaTK (thermal mass of
// walls/furniture ignored — labelled, so it reads as a fast lower bound).
[[nodiscard]] std::optional<double> sealedRoomRiseMinutes(double heatW, double volumeM3,
                                                          double deltaTK);

// ------------------------------------------------------------ fixture derate
struct DerateCurve {
    double fullOutputUpToC = 40.0;  // at/below: factor 1
    double cutoffC = 55.0;          // at/above: factor 0 (thermal shutdown)
    double minFactor = 0.0;         // floor between, if fixture holds a level
};
// Linear factor in [minFactor,1] between the declared points; clamped
// outside. nullopt when the curve itself is invalid (cutoff<=full, etc.).
[[nodiscard]] std::optional<double> derateFactor(const DerateCurve& curve, double ambientC);
// Effective lumens at ambient; unknown lumens stay unknown.
[[nodiscard]] std::optional<double> deratedLumens(const DerateCurve& curve, double ambientC,
                                                  std::optional<double> lumens);
// Highest ambient at which `factor` is still available (inverse of the
// linear segment); nullopt for factor outside (minFactor,1] or bad curve.
[[nodiscard]] std::optional<double> ambientForFactor(const DerateCurve& curve, double factor);

} // namespace lumen::fix10
