#include "lumen/led10/solar_outdoor.hpp"

#include <set>

namespace lumen::led10 {
namespace {
bool wallValid(const OutdoorWall& w) {
    return positiveFinite(w.widthM) && positiveFinite(w.heightM) &&
           std::isfinite(w.facingAzimuthDeg) &&
           finiteIn(w.reflectance01, 0.0, 1.0) &&
           positiveFinite(w.peakNits) && nonNegativeFinite(w.blackNits) &&
           w.blackNits < w.peakNits;
}
double normAzimuth(double deg) {
    double a = std::fmod(deg, 360.0);
    return a < 0.0 ? a + 360.0 : a;
}
}  // namespace

SolarPosition solarPosition(double latitudeDeg, int dayOfYear,
                            double solarTimeHours) {
    SolarPosition p;
    if (!finiteIn(latitudeDeg, -90.0, 90.0) || dayOfYear < 1 ||
        dayOfYear > 366 || !finiteIn(solarTimeHours, 0.0, 24.0)) {
        addIssue(p.issues, Severity::Error, "solar.position_input",
                 "require latitude -90..90, dayOfYear 1..366, "
                 "solarTimeHours 0..24");
        return p;
    }
    p.ok = true;
    p.declinationDeg = -23.44 * std::cos(degToRad(
        360.0 / 365.0 * static_cast<double>(dayOfYear + 10)));
    p.hourAngleDeg = 15.0 * (solarTimeHours - 12.0);
    const double phi = degToRad(latitudeDeg);
    const double delta = degToRad(p.declinationDeg);
    const double h = degToRad(p.hourAngleDeg);
    const double sinEl = std::sin(phi) * std::sin(delta) +
                         std::cos(phi) * std::cos(delta) * std::cos(h);
    p.elevationDeg = radToDeg(std::asin(clampd(sinEl, -1.0, 1.0)));
    // Azimuth from north, clockwise. At the exact zenith/nadir the
    // denominator vanishes; atan2(0,0)=0 keeps the result finite.
    const double az = std::atan2(std::sin(h),
                                 std::cos(h) * std::sin(phi) -
                                     std::tan(delta) * std::cos(phi));
    p.azimuthDeg = normAzimuth(radToDeg(az) + 180.0);
    p.isDay = p.elevationDeg > 0.0;
    return p;
}
double clearSkyLux(double elevationDeg, double turbidityFactor) {
    if (!std::isfinite(elevationDeg) || elevationDeg <= 0.0 ||
        !std::isfinite(turbidityFactor))
        return 0.0;
    const double sinEl = std::sin(degToRad(std::min(elevationDeg, 90.0)));
    return 110000.0 * std::pow(sinEl, 1.15) *
           clampd(turbidityFactor, 0.0, 1.5);
}

IssueList validateOutdoorWall(const OutdoorWall& w) {
    IssueList issues;
    if (!positiveFinite(w.widthM) || !positiveFinite(w.heightM))
        addIssue(issues, Severity::Error, "solar.wall_size",
                 "wall width/height must be positive finite metres");
    if (!std::isfinite(w.facingAzimuthDeg))
        addIssue(issues, Severity::Error, "solar.wall_facing",
                 "facing azimuth must be finite degrees");
    if (!finiteIn(w.reflectance01, 0.0, 1.0))
        addIssue(issues, Severity::Error, "solar.wall_reflectance",
                 "reflectance must be 0..1");
    if (!positiveFinite(w.peakNits) || !nonNegativeFinite(w.blackNits) ||
        w.blackNits >= w.peakNits)
        addIssue(issues, Severity::Error, "solar.wall_luminance",
                 "require peakNits > blackNits >= 0");
    return issues;
}
double wallAreaM2(const OutdoorWall& w) {
    return (positiveFinite(w.widthM) && positiveFinite(w.heightM))
               ? w.widthM * w.heightM
               : 0.0;
}
double incidentLuxOnWall(const SolarPosition& sun, const OutdoorWall& w,
                         double turbidityFactor, double diffuseFraction) {
    if (!sun.ok || !wallValid(w) || !finiteIn(diffuseFraction, 0.0, 1.0))
        return 0.0;
    if (!sun.isDay) return 0.0;
    const double sky = clearSkyLux(sun.elevationDeg, turbidityFactor);
    const double cosIncidence =
        std::cos(degToRad(sun.elevationDeg)) *
        std::cos(degToRad(sun.azimuthDeg - normAzimuth(w.facingAzimuthDeg)));
    // The horizontal clear-sky figure already carries sin(elevation);
    // rescale the direct part to beam-normal before projecting on the
    // vertical face, so a low sun square-on to the wall counts fully.
    const double sinEl = std::max(std::sin(degToRad(sun.elevationDeg)), 1e-6);
    const double direct = sky * (1.0 - diffuseFraction) / sinEl *
                          std::max(0.0, cosIncidence);
    const double diffuse = sky * diffuseFraction;
    return direct + diffuse;
}
double reflectedNits(double incidentLux, double reflectance01) {
    if (!nonNegativeFinite(incidentLux) ||
        !finiteIn(reflectance01, 0.0, 1.0))
        return 0.0;
    return incidentLux * reflectance01 / kPi;
}
double contrastInSun(const OutdoorWall& w, double incidentLux) {
    if (!wallValid(w) || !nonNegativeFinite(incidentLux)) return 0.0;
    const double refl = reflectedNits(incidentLux, w.reflectance01);
    return (w.peakNits + refl) / (w.blackNits + refl);
}
std::optional<double> requiredPeakForContrast(const OutdoorWall& w,
                                              double incidentLux,
                                              double targetContrast) {
    if (!wallValid(w) || !nonNegativeFinite(incidentLux) ||
        !std::isfinite(targetContrast) || targetContrast < 1.0)
        return std::nullopt;
    const double refl = reflectedNits(incidentLux, w.reflectance01);
    return std::max(0.0, targetContrast * (w.blackNits + refl) - refl);
}

DaylightProfile daylightProfile(double latitudeDeg, int dayOfYear,
                                const OutdoorWall& w, double targetContrast,
                                double stepHours, double turbidityFactor,
                                double minDimFraction) {
    DaylightProfile profile;
    profile.issues = validateOutdoorWall(w);
    if (!finiteIn(stepHours, 0.05, 6.0) ||
        !finiteIn(minDimFraction, 0.0, 1.0) ||
        !std::isfinite(targetContrast) || targetContrast < 1.0)
        addIssue(profile.issues, Severity::Error, "solar.profile_spec",
                 "require stepHours 0.05..6, minDimFraction 0..1, "
                 "targetContrast >= 1");
    const auto probe = solarPosition(latitudeDeg, dayOfYear, 12.0);
    if (!probe.ok)
        profile.issues.insert(profile.issues.end(), probe.issues.begin(),
                              probe.issues.end());
    if (hasErrors(profile.issues)) return profile;

    double dimSum = 0.0;
    std::size_t daylightSamples = 0;
    const int steps = static_cast<int>(std::floor(24.0 / stepHours + 1e-9));
    for (int i = 0; i <= steps; ++i) {
        const double hour = std::min(24.0, i * stepHours);
        const auto sun = solarPosition(latitudeDeg, dayOfYear, hour);
        DaylightPoint pt;
        pt.solarTimeHours = hour;
        pt.elevationDeg = sun.elevationDeg;
        pt.incidentLux = incidentLuxOnWall(sun, w, turbidityFactor);
        const auto required =
            requiredPeakForContrast(w, pt.incidentLux, targetContrast);
        pt.requiredPeakNits = required ? *required : 0.0;
        pt.achievable = pt.requiredPeakNits <= w.peakNits;
        pt.dimmingFraction =
            clampd(pt.requiredPeakNits / w.peakNits, minDimFraction, 1.0);
        if (!pt.achievable) ++profile.unachievableSamples;
        if (pt.requiredPeakNits > profile.maxRequiredPeakNits) {
            profile.maxRequiredPeakNits = pt.requiredPeakNits;
            profile.worstHour = hour;
        }
        if (sun.isDay) {
            ++daylightSamples;
            dimSum += pt.dimmingFraction;
        }
        profile.points.push_back(pt);
        if (hour >= 24.0) break;
    }
    profile.ok = true;
    profile.daylightHours =
        static_cast<double>(daylightSamples) * stepHours;
    profile.energySavingFraction =
        daylightSamples ? 1.0 - dimSum / static_cast<double>(daylightSamples)
                        : 0.0;
    if (profile.unachievableSamples > 0)
        addIssue(profile.issues, Severity::Warning, "solar.profile_shortfall",
                 "target contrast is unreachable at " +
                     std::to_string(profile.unachievableSamples) +
                     " sampled hour(s); worst at " +
                     num(profile.worstHour) + "h solar time");
    if (daylightSamples == 0)
        addIssue(profile.issues, Severity::Warning, "solar.profile_polar_night",
                 "sun never rises on this date/latitude: no daylight demand");
    return profile;
}

double illuminanceAtReceptor(const OutdoorWall& w, double luminanceNits,
                             const Receptor& r) {
    if (!wallValid(w) || !nonNegativeFinite(luminanceNits) ||
        !positiveFinite(r.distanceM) ||
        !finiteIn(r.angleOffNormalDeg, -180.0, 180.0))
        return 0.0;
    const double cosOff = std::cos(degToRad(r.angleOffNormalDeg));
    if (cosOff <= 0.0) return 0.0;
    const double intensity = luminanceNits * wallAreaM2(w) * cosOff;
    return intensity / (r.distanceM * r.distanceM);
}
std::optional<double> maxLuminanceForReceptor(const OutdoorWall& w,
                                              const Receptor& r) {
    if (!wallValid(w) || !positiveFinite(r.distanceM) ||
        !finiteIn(r.angleOffNormalDeg, -180.0, 180.0) ||
        !nonNegativeFinite(r.luxLimit))
        return std::nullopt;
    const double cosOff = std::cos(degToRad(r.angleOffNormalDeg));
    if (cosOff <= 0.0) return std::nullopt;  // no direct light: unconstrained
    return r.luxLimit * r.distanceM * r.distanceM /
           (wallAreaM2(w) * cosOff);
}
TrespassReport analyzeTrespass(const OutdoorWall& w,
                               const std::vector<Receptor>& receptors) {
    TrespassReport report;
    report.issues = validateOutdoorWall(w);
    if (hasErrors(report.issues)) return report;
    std::set<std::string> seen;
    for (const auto& r : receptors) {
        if (r.id.empty() || !positiveFinite(r.distanceM) ||
            !finiteIn(r.angleOffNormalDeg, -180.0, 180.0) ||
            !nonNegativeFinite(r.luxLimit)) {
            addIssue(report.issues, Severity::Error, "solar.receptor_invalid",
                     "receptor excluded: invalid distance/angle/limit", r.id);
            continue;
        }
        if (!seen.insert(r.id).second) {
            addIssue(report.issues, Severity::Error,
                     "solar.receptor_duplicate",
                     "duplicate receptor id excluded", r.id);
            continue;
        }
        TrespassEntry e;
        e.receptorId = r.id;
        e.luxAtPeak = illuminanceAtReceptor(w, w.peakNits, r);
        e.luxLimit = r.luxLimit;
        e.compliantAtPeak = e.luxAtPeak <= r.luxLimit;
        const auto maxLum = maxLuminanceForReceptor(w, r);
        e.curfewDimmingFraction =
            maxLum ? clamp01(*maxLum / w.peakNits) : 1.0;
        if (e.curfewDimmingFraction < report.governingDimmingFraction) {
            report.governingDimmingFraction = e.curfewDimmingFraction;
            report.governingReceptorId = r.id;
        }
        if (!e.compliantAtPeak)
            addIssue(report.issues, Severity::Warning,
                     "solar.trespass_over",
                     "receptor over its lux limit at full peak; curfew "
                     "dimming required", r.id);
        report.entries.push_back(e);
    }
    report.ok = !report.entries.empty();
    if (!report.ok)
        addIssue(report.issues, Severity::Error, "solar.trespass_empty",
                 "no valid receptors to analyse");
    return report;
}

std::string daylightCsv(const DaylightProfile& profile) {
    std::string out =
        "solar_time_h,elevation_deg,incident_lux,required_peak_nits,"
        "dimming_fraction,achievable\n";
    for (const auto& p : profile.points)
        out += num(p.solarTimeHours) + "," + num(p.elevationDeg) + "," +
               num(p.incidentLux) + "," + num(p.requiredPeakNits) + "," +
               num(p.dimmingFraction) + "," + (p.achievable ? "1" : "0") +
               "\n";
    return out;
}
std::string solarJson(const DaylightProfile& profile,
                      const TrespassReport& t) {
    return "{\"maxRequiredPeakNits\":" + num(profile.maxRequiredPeakNits) +
           ",\"worstHour\":" + num(profile.worstHour) +
           ",\"unachievableSamples\":" +
           std::to_string(profile.unachievableSamples) +
           ",\"daylightHours\":" + num(profile.daylightHours) +
           ",\"energySavingFraction\":" + num(profile.energySavingFraction) +
           ",\"governingDimmingFraction\":" +
           num(t.governingDimmingFraction) +
           ",\"governingReceptor\":\"" + jsonEscape(t.governingReceptorId) +
           "\"}";
}
std::string solarReport(const DaylightProfile& profile,
                        const TrespassReport& t) {
    std::string out = "Outdoor solar/trespass report (demo planning)\n";
    out += "Peak daylight demand " + num(profile.maxRequiredPeakNits) +
           " nits at " + num(profile.worstHour) + "h solar time, " +
           std::to_string(profile.unachievableSamples) +
           " unachievable sample(s)\n";
    out += "Sun-following dimming saves " +
           num(profile.energySavingFraction * 100.0) +
           "% vs full peak across " + num(profile.daylightHours) +
           " daylight hours\n";
    out += "Curfew governing dimming " +
           num(t.governingDimmingFraction * 100.0) + "%" +
           (t.governingReceptorId.empty()
                ? " (all receptors comply at peak)\n"
                : " set by receptor " + t.governingReceptorId + "\n");
    for (const auto& i : profile.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    return out;
}
std::string explainSolarAI(const DaylightProfile& profile,
                           const TrespassReport& t) {
    if (!profile.ok)
        return "Solar analysis unavailable: fix latitude/date/wall inputs.";
    std::string out = "Daylight demand peaks at " +
        num(profile.maxRequiredPeakNits) + " nits around " +
        num(profile.worstHour) + "h solar time";
    if (profile.unachievableSamples > 0)
        out += ", beyond this wall's peak at " +
               std::to_string(profile.unachievableSamples) + " sampled hour(s)";
    out += ". Following the sun instead of running full peak saves about " +
           num(profile.energySavingFraction * 100.0) + "% of daylight energy.";
    if (!t.governingReceptorId.empty())
        out += " At night, receptor " + t.governingReceptorId +
               " caps the wall at " +
               num(t.governingDimmingFraction * 100.0) + "% for curfew.";
    return out;
}

}  // namespace lumen::led10
