#pragma once
// LUMEN fixture depth-13: outdoor / environmental planning for fixtures
// (lumen::fix13).
//
// Declared models only, from caller-entered wind speed, projected area,
// drag coefficient, height, mass/base and entered IP / temperature
// ratings: Beaufort band, dynamic pressure q = 0.5*rho*v^2, drag force
// F = q*Cd*A, overturning vs restoring moment and their ratio against a
// caller-declared required factor, gust scaling (force with v^2), IP
// code parsing/comparison, and operating-temperature margin.
//
// This is NOT structural engineering, a rigging sign-off or a weather
// forecast (see kOutdoorDisclaimer); real installations need qualified
// assessment. Unknown area/mass/rating stays unknown and is never
// counted as safe. Demo mode only: figures are data; nothing is
// anchored, powered, emitted over DMX or physically output.
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::fix13 {

inline constexpr const char* kOutdoorDisclaimer =
    "Planning estimate from entered figures under the declared models; "
    "not structural engineering, a rigging sign-off or a forecast.";
inline constexpr double kStandardAirDensityKgM3 = 1.225; // sea level, 15 C
inline constexpr double kGravityMs2 = 9.80665;

// ------------------------------------------------------------ wind speed
[[nodiscard]] std::optional<double> kmhToMs(double kmh);
[[nodiscard]] std::optional<double> msToKmh(double ms);
[[nodiscard]] std::optional<double> mphToMs(double mph);   // 1 mph = 0.44704 m/s exact
[[nodiscard]] std::optional<double> knotsToMs(double knots); // 1852 m / 3600 s exact
// Beaufort number 0..12 for a wind speed (standard m/s thresholds).
// Nullopt for negative / non-finite speed.
[[nodiscard]] std::optional<int> beaufort(double ms);
// Gust speed from a mean speed and a declared gust factor >= 1.
[[nodiscard]] std::optional<double> gustMs(double meanMs, double gustFactor);

// ------------------------------------------------------------ wind load
// Dynamic pressure q = 0.5 * rho * v^2 (Pa). rho defaults to standard.
[[nodiscard]] std::optional<double> dynamicPressurePa(double windMs,
                                                      double rhoKgM3 = kStandardAirDensityKgM3);
// Drag force F = q * Cd * A (newtons).
[[nodiscard]] std::optional<double> dragForceN(double windMs, double areaM2, double dragCoeff,
                                               double rhoKgM3 = kStandardAirDensityKgM3);
// Force multiplier when speed scales by `factor`: factor^2.
[[nodiscard]] std::optional<double> forceScaleForSpeedFactor(double factor);
// Wind speed at which drag reaches forceN (inverse of dragForceN).
[[nodiscard]] std::optional<double> windMsForForceN(double forceN, double areaM2,
                                                    double dragCoeff,
                                                    double rhoKgM3 = kStandardAirDensityKgM3);
// Overturning moment about the base edge: force * centre height.
[[nodiscard]] std::optional<double> overturningMomentNm(double forceN, double centreHeightM);
// Restoring moment of a freestanding base: mass*g*halfBaseWidth.
[[nodiscard]] std::optional<double> restoringMomentNm(double massKg, double halfBaseWidthM);

enum class StabilityVerdict { Stable, Marginal, Unstable, Unknown, Invalid };
struct Stability {
    StabilityVerdict verdict = StabilityVerdict::Unknown;
    std::optional<double> forceN;
    std::optional<double> overturningNm;
    std::optional<double> restoringNm;
    std::optional<double> safetyFactor; // restoring / overturning
};
// Judge a freestanding fixture at a wind speed against a caller-declared
// required safety factor (> 0; no factor is built in). Stable: SF >=
// required. Marginal: 1 <= SF < required (stands, below declared
// margin). Unstable: SF < 1. Any missing input or missing required
// factor: Unknown (never Stable). Entered-but-impossible values
// (negative area/mass, ...) are Invalid. Zero wind: force 0, SF is
// unbounded and reported as nullopt, verdict Stable when the rest of
// the data is valid and a required factor was declared.
struct OutdoorFixture {
    std::string id;
    std::optional<double> areaM2;
    std::optional<double> dragCoeff;
    std::optional<double> centreHeightM;
    std::optional<double> massKg;
    std::optional<double> halfBaseWidthM;
};
[[nodiscard]] Stability assessStability(const OutdoorFixture& fixture, double windMs,
                                        std::optional<double> requiredFactor,
                                        double rhoKgM3 = kStandardAirDensityKgM3);

struct OutdoorReport {
    std::vector<std::pair<std::string, Stability>> fixtures; // input order
    std::size_t stable = 0, marginal = 0, unstable = 0, unknown = 0, invalid = 0;
    double knownForceTotalN = 0.0; // sum over fixtures with known force only
    std::size_t forceUnknownCount = 0; // total is a lower bound when > 0
    std::optional<std::string> lowestSafetyId; // smallest known SF
    std::vector<std::string> issues;           // duplicates etc. (codes in text)
};
[[nodiscard]] OutdoorReport evaluateOutdoor(const std::vector<OutdoorFixture>& fixtures,
                                            double windMs,
                                            std::optional<double> requiredFactor,
                                            double rhoKgM3 = kStandardAirDensityKgM3);

// ------------------------------------------------------------ IP rating
struct IpRating {
    std::optional<int> solids;  // 0..6, nullopt = X / not stated
    std::optional<int> liquids; // 0..9, nullopt = X / not stated
    bool kSuffix = false;       // e.g. IP69K
};
// Parse "IP65", "IPX5", "IP6X", "IP69K" (case-insensitive, surrounding
// whitespace tolerated). Nullopt on anything else: a malformed rating
// is not guessed at.
[[nodiscard]] std::optional<IpRating> parseIpRating(const std::string& text);
enum class IpVerdict { Meets, Below, Unknown, Invalid };
// Does `actual` meet `required`? An X (unstated) digit on either side
// that matters is Unknown, never Meets. Declared-model caveat: liquid
// levels are not a simple ladder -- immersion levels 7/8 do not by
// themselves prove the water-jet levels 5/6, so that combination is
// Unknown rather than Meets (dual-marked ratings must be entered as
// the level actually needed). Solids compare numerically.
[[nodiscard]] IpVerdict ipMeets(const IpRating& actual, const IpRating& required);

// ------------------------------------------------------------ temperature
enum class TemperatureVerdict { Within, BelowMin, AboveMax, Unknown, Invalid };
struct TemperatureCheck {
    TemperatureVerdict verdict = TemperatureVerdict::Unknown;
    std::optional<double> marginK; // distance to nearest limit; negative outside
};
// Ambient against an entered operating range [minC, maxC] (either bound
// may be unstated; both unstated or ambient unknown -> Unknown).
// min > max is Invalid. Bounds are inclusive.
[[nodiscard]] TemperatureCheck checkTemperature(std::optional<double> ambientC,
                                                std::optional<double> minC,
                                                std::optional<double> maxC);

} // namespace lumen::fix13
