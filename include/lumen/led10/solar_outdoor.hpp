#pragma once
// Outdoor solar geometry, daylight brightness demand and light trespass
// (demo-mode planning arithmetic). Solar position is the standard
// declination/hour-angle approximation (no equation-of-time or refraction
// correction -- caller passes local solar time); clear-sky illuminance is
// a documented simplified model, not a meteorological forecast. Nothing
// is measured, dimmed or transmitted. Complements led6 ambient contrast
// (a static lux figure) with where the sun actually is, hour by hour.
#include "lumen/led10/common.hpp"

namespace lumen::led10 {

struct SolarPosition {
    bool ok = false;
    double elevationDeg = 0.0;   // above horizon, negative at night
    double azimuthDeg = 0.0;     // from north, clockwise (E=90, S=180)
    double declinationDeg = 0.0;
    double hourAngleDeg = 0.0;   // 15 deg/hour from solar noon
    bool isDay = false;          // elevation > 0
    IssueList issues;
};
// declination = -23.44 * cos(360/365 * (dayOfYear + 10)) degrees.
// latitude -90..90, dayOfYear 1..366, solarTimeHours 0..24.
SolarPosition solarPosition(double latitudeDeg, int dayOfYear,
                            double solarTimeHours);
// Simplified clear-sky horizontal illuminance:
// 110000 * sin(elevation)^1.15 * turbidityFactor lux (0 at/below horizon).
// turbidityFactor ~1 clear, ~0.3 heavy overcast; clamped 0..1.5.
double clearSkyLux(double elevationDeg, double turbidityFactor = 1.0);

struct OutdoorWall {
    double widthM = 10.0, heightM = 5.0;
    double facingAzimuthDeg = 180.0;  // direction the face points (S=180)
    double reflectance01 = 0.10;      // diffuse reflectance of the face
    double peakNits = 6000.0;
    double blackNits = 1.0;           // native black luminance
};
IssueList validateOutdoorWall(const OutdoorWall& wall);
double wallAreaM2(const OutdoorWall& wall);  // 0 on invalid dimensions

// Lux landing on the vertical face: direct beam projected by
// cos(elevation)*cos(sunAzimuth - facingAzimuth) (clamped >= 0, the sun
// behind the wall contributes nothing) plus a diffuse sky term
// diffuseFraction * clearSkyLux. Invalid wall -> 0.
double incidentLuxOnWall(const SolarPosition& sun, const OutdoorWall& wall,
                         double turbidityFactor = 1.0,
                         double diffuseFraction = 0.15);
// Lambertian reflection off the face: lux * reflectance / pi (nits).
double reflectedNits(double incidentLux, double reflectance01);
// (peak + reflected) / (black + reflected); 0 on invalid input.
double contrastInSun(const OutdoorWall& wall, double incidentLux);
// Peak needed for a target contrast in this light:
// target*(black+reflected) - reflected, floored at 0. nullopt if the
// target is < 1 or inputs are invalid.
std::optional<double> requiredPeakForContrast(const OutdoorWall& wall,
                                              double incidentLux,
                                              double targetContrast);

struct DaylightPoint {
    double solarTimeHours = 0.0;
    double elevationDeg = 0.0;
    double incidentLux = 0.0;
    double requiredPeakNits = 0.0;  // for the target contrast
    double dimmingFraction = 0.0;   // required/peak clamped [minDim, 1]
    bool achievable = false;        // required <= wall peak
};
struct DaylightProfile {
    bool ok = false;
    std::vector<DaylightPoint> points;  // 0..24h at stepHours
    double maxRequiredPeakNits = 0.0;
    double worstHour = 0.0;             // hour of maxRequiredPeakNits
    std::size_t unachievableSamples = 0;
    double daylightHours = 0.0;         // sampled hours with sun up
    // 1 - mean(dimmingFraction over daylight samples): the energy saving
    // of following the sun instead of running full peak all day.
    double energySavingFraction = 0.0;
    IssueList issues;
};
// stepHours must divide the day sensibly (0.05..6). minDimFraction is the
// floor the wall never dims below in daylight (content legibility).
DaylightProfile daylightProfile(double latitudeDeg, int dayOfYear,
                                const OutdoorWall& wall,
                                double targetContrast,
                                double stepHours = 1.0,
                                double turbidityFactor = 1.0,
                                double minDimFraction = 0.05);

// ------------------------------------------------------- light trespass
struct Receptor {
    std::string id;
    double distanceM = 50.0;
    double angleOffNormalDeg = 0.0;  // from the wall's facing direction
    double luxLimit = 10.0;          // planning limit at this receptor
};
// Lambertian wall: intensity toward the receptor
// I = luminance * area * cos(angleOffNormal) candela; the receptor is
// assumed facing the wall, so E = I / distance^2 lux. Invalid -> 0.
double illuminanceAtReceptor(const OutdoorWall& wall, double luminanceNits,
                             const Receptor& receptor);
// Largest luminance meeting the receptor's lux limit; nullopt when the
// receptor is edge-on/behind the wall (cos <= 0: no direct light, any
// luminance complies) or inputs are invalid.
std::optional<double> maxLuminanceForReceptor(const OutdoorWall& wall,
                                              const Receptor& receptor);
struct TrespassEntry {
    std::string receptorId;
    double luxAtPeak = 0.0;
    double luxLimit = 0.0;
    bool compliantAtPeak = false;
    double curfewDimmingFraction = 1.0;  // dim to this to comply (<= 1)
};
struct TrespassReport {
    bool ok = false;
    std::vector<TrespassEntry> entries;  // input order
    double governingDimmingFraction = 1.0;  // min over receptors
    std::string governingReceptorId;        // empty if all comply at peak
    IssueList issues;
};
TrespassReport analyzeTrespass(const OutdoorWall& wall,
                               const std::vector<Receptor>& receptors);

std::string daylightCsv(const DaylightProfile& profile);
std::string solarJson(const DaylightProfile& profile,
                      const TrespassReport& trespass);
std::string solarReport(const DaylightProfile& profile,
                        const TrespassReport& trespass);
std::string explainSolarAI(const DaylightProfile& profile,
                           const TrespassReport& trespass);

}  // namespace lumen::led10
