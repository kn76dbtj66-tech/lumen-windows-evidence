#pragma once
// LUMEN led12 -- outdoor wind-load & ballast planning (demo only).
// Models: dynamic pressure q = 0.5*rho*v^2 (rho = 1.225 kg/m3),
// gust-factored force on the solid fraction of the wall face,
// overturning moment about the base edge vs restoring moment from
// structure + ballast mass, sliding friction check, required ballast
// (governing of the two checks), Beaufort scale, and the exact
// max-wind inverse for a given ballast. This is a planning estimate,
// NOT a structural certification: real rigs need a qualified
// engineer's sign-off and local code wind maps.
#include "lumen/led12/common.hpp"

namespace lumen::led12 {

inline constexpr double kAirDensityKgM3 = 1.225;
inline constexpr double kGravityMs2 = 9.80665;

double windPressurePa(double speedMs);          // 0.6125 * v^2, 0 if invalid
double msToKmh(double ms);
double kmhToMs(double kmh);
int beaufort(double speedMs);                   // 0..12, -1 if invalid
double gustSpeedMs(double meanMs, double gustFactor);  // 0 if invalid

struct WindSpec {
    std::string id = "W1";
    double widthM = 6.0;
    double heightM = 3.5;
    double bottomHeightM = 0.5;    // bottom edge above ground
    double forceCoeff = 1.2;       // flat-plate-ish coefficient
    double solidity01 = 1.0;       // solid fraction of the face
    double windMs = 12.0;          // mean wind speed
    double gustFactor = 1.4;       // gust / mean, >= 1
    double safetyFactor = 1.5;     // applied to wind action, >= 1
    double structureMassKg = 800.0;
    double ballastLeverM = 0.8;    // CG distance behind tipping edge
    double frictionCoeff = 0.4;    // base/ground friction
};

IssueList validateWind(const WindSpec& spec);
double faceAreaM2(const WindSpec& spec);
double centreHeightM(const WindSpec& spec);     // bottom + height/2
// Gust wind force (N), without the safety factor.
double windForceN(const WindSpec& spec);

struct WindPlan {
    bool ok = false;
    double gustMs = 0.0;
    int beaufortScale = 0;
    double pressurePa = 0.0;          // at gust speed
    double forceN = 0.0;
    double overturningMomentNm = 0.0; // force * centre height
    double restoringMomentNm = 0.0;   // structure only, no ballast
    double ballastForOverturnKg = 0.0;
    double ballastForSlidingKg = 0.0;
    double requiredBallastKg = 0.0;   // max of the two checks
    bool slidingGoverns = false;
    bool stableWithoutBallast = false;
    IssueList issues;
};
WindPlan planWind(const WindSpec& spec);

// Exact inverse: highest mean wind (m/s) the given ballast holds
// (both checks, safety factor applied). nullopt on invalid input.
std::optional<double> maxWindMs(const WindSpec& spec, double ballastKg);
// Ballast blocks of blockKg needed, rounded up (0 if none required).
std::optional<int> ballastBlocks(double requiredKg, double blockKg);

std::string windCsv(const std::vector<WindSpec>& specs);
std::string windJson(const WindSpec& spec, const WindPlan& plan);
std::string windReportText(const WindSpec& spec, const WindPlan& plan);
std::string explainWindAI(const WindPlan& plan);

}  // namespace lumen::led12
