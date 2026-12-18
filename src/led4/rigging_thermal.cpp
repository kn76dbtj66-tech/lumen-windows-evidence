// led4 rigging_thermal implementation. Advisory estimates only; demo mode,
// no output paths. Not a substitute for qualified sign-off.
#include "lumen/led4/rigging_thermal.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::led4 {

namespace {
constexpr double kGravity = 9.80665;
}

// ------------------------------------------------------------------- rigging
RiggingReport analyseRigging(const WallStructure& wall) {
    RiggingReport r;
    if (wall.cols <= 0 || wall.rows <= 0 || !positiveFinite(wall.panelWidthM) ||
        !positiveFinite(wall.panelHeightM) || !nonNegativeFinite(wall.panelMassKg)) {
        addIssue(r.issues, Severity::Error, "rigging.bad-wall",
                 "wall dimensions/mass must be positive");
        return r;
    }
    r.widthM = wall.cols * wall.panelWidthM;
    r.heightM = wall.rows * wall.panelHeightM;
    r.areaM2 = r.widthM * r.heightM;
    const double panelMassTotal =
        static_cast<double>(wall.cols) * wall.rows * wall.panelMassKg;
    const double extra = nonNegativeFinite(wall.extraMassKg) ? wall.extraMassKg : 0.0;
    r.totalMassKg = panelMassTotal + extra;
    r.massPerM2 = r.areaM2 > 0 ? r.totalMassKg / r.areaM2 : 0.0;
    const double extraX = wall.extraMassXM >= 0 ? wall.extraMassXM : r.widthM / 2.0;
    r.centreOfMassXM = r.totalMassKg > 0
                           ? (panelMassTotal * r.widthM / 2.0 + extra * extraX) /
                                 r.totalMassKg
                           : r.widthM / 2.0;

    std::vector<double> points = wall.hangingPointXM;
    std::sort(points.begin(), points.end());
    points.erase(std::remove_if(points.begin(), points.end(),
                                [](double x) { return !std::isfinite(x); }),
                 points.end());
    if (points.empty()) {
        addIssue(r.issues, Severity::Error, "rigging.no-points",
                 "no hanging points defined");
        return r;
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (points[i] < 0 || points[i] > r.widthM)
            addIssue(r.issues, Severity::Error, "rigging.point-outside-wall",
                     "hanging point at x=" + num(points[i]) + " m is outside the wall");
        if (i > 0 && points[i] - points[i - 1] < 1e-9)
            addIssue(r.issues, Severity::Warning, "rigging.duplicate-point",
                     "duplicate hanging point at x=" + num(points[i]) + " m");
    }
    // Tributary strips: boundaries midway between neighbouring points.
    const double uniformKgPerM = r.widthM > 0 ? panelMassTotal / r.widthM : 0.0;
    const double sf = positiveFinite(wall.safetyFactor) ? wall.safetyFactor : 1.0;
    double minLoad = 0, maxLoad = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const double left = i == 0 ? 0.0 : (points[i - 1] + points[i]) / 2.0;
        const double right = i + 1 == points.size()
                                 ? r.widthM
                                 : (points[i] + points[i + 1]) / 2.0;
        double load = uniformKgPerM * std::max(0.0, right - left);
        // Extra mass lands on the point whose strip contains its centre
        // (nearest point when it sits outside the wall span).
        const bool extraHere =
            (extraX >= left && extraX < right) ||
            (i == 0 && extraX < left) ||
            (i + 1 == points.size() && extraX >= right);
        if (extraHere) load += extra;
        PointLoad pl;
        pl.xM = points[i];
        pl.loadKg = load;
        pl.designLoadKg = load * sf;
        pl.utilisation = positiveFinite(wall.pointCapacityKg)
                             ? pl.designLoadKg / wall.pointCapacityKg
                             : 0.0;
        pl.overloaded = pl.utilisation > 1.0;
        if (pl.overloaded)
            addIssue(r.issues, Severity::Error, "rigging.point-overloaded",
                     "point at x=" + num(pl.xM) + " m design load " +
                         num(pl.designLoadKg) + " kg exceeds capacity " +
                         num(wall.pointCapacityKg) + " kg");
        else if (pl.utilisation > 0.85)
            addIssue(r.issues, Severity::Warning, "rigging.point-near-capacity",
                     "point at x=" + num(pl.xM) + " m above 85% utilisation");
        r.maxUtilisation = std::max(r.maxUtilisation, pl.utilisation);
        minLoad = i == 0 ? load : std::min(minLoad, load);
        maxLoad = std::max(maxLoad, load);
        r.points.push_back(pl);
    }
    r.imbalanceRatio = minLoad > 0 ? maxLoad / minLoad : 1.0;
    if (points.size() > 1 && r.imbalanceRatio > 2.0)
        addIssue(r.issues, Severity::Warning, "rigging.imbalanced",
                 "point loads differ by more than 2:1; move points or add one");
    if (r.centreOfMassXM < points.front() || r.centreOfMassXM > points.back())
        addIssue(r.issues, Severity::Error, "rigging.com-outside-span",
                 "centre of mass is outside the hanging-point span");
    return r;
}

// ---------------------------------------------------------------------- wind
double windPressurePa(double speedMs, double gustFactor) {
    if (!nonNegativeFinite(speedMs) || !positiveFinite(gustFactor)) return 0.0;
    const double v = speedMs * gustFactor;
    return 0.5 * 1.225 * v * v;
}
double windForceN(double speedMs, double areaM2, double dragCoeff,
                  double solidFraction, double gustFactor) {
    if (!nonNegativeFinite(areaM2) || !positiveFinite(dragCoeff)) return 0.0;
    return windPressurePa(speedMs, gustFactor) * areaM2 * dragCoeff *
           clamp01(solidFraction);
}
int beaufortScale(double speedMs) {
    if (!nonNegativeFinite(speedMs)) return 0;
    static constexpr double kLimits[] = {0.5, 1.5, 3.3, 5.5, 8.0, 10.8, 13.9,
                                         17.2, 20.8, 24.5, 28.5, 32.7};
    int b = 0;
    for (double limit : kLimits)
        if (speedMs >= limit) ++b;
    return b;
}
WindReport analyseWind(double speedMs, double areaM2, double centroidHeightM,
                       double baseDepthM, double dragCoeff, double solidFraction,
                       double gustFactor, double safetyFactor) {
    WindReport r;
    r.pressurePa = windPressurePa(speedMs, gustFactor);
    r.forceN = windForceN(speedMs, areaM2, dragCoeff, solidFraction, gustFactor);
    r.forceKgf = r.forceN / kGravity;
    r.beaufort = beaufortScale(speedMs * (positiveFinite(gustFactor) ? gustFactor : 1.0));
    if (!nonNegativeFinite(centroidHeightM) || !positiveFinite(baseDepthM)) {
        addIssue(r.issues, Severity::Error, "wind.bad-geometry",
                 "centroid height / base depth invalid; ballast not computed");
        return r;
    }
    r.overturningMomentNm = r.forceN * centroidHeightM;
    const double sf = positiveFinite(safetyFactor) ? safetyFactor : 1.5;
    // Ballast weight acting at baseDepth behind the tipping edge.
    r.requiredBallastKg = r.overturningMomentNm * sf / (kGravity * baseDepthM);
    if (r.beaufort >= 8)
        addIssue(r.issues, Severity::Warning, "wind.gale",
                 "gale-force wind (Beaufort " + std::to_string(r.beaufort) +
                     "): consider lowering/striking the wall per site plan");
    return r;
}

// ------------------------------------------------------------------- thermal
double heatWatts(double electricalW, double lightEscapeFraction) {
    if (!nonNegativeFinite(electricalW)) return 0.0;
    return electricalW * (1.0 - clamp01(lightEscapeFraction));
}
double btuPerHour(double watts) {
    return nonNegativeFinite(watts) ? watts * 3.412141633 : 0.0;
}
std::optional<double> requiredAirflowCfm(double heatW, double deltaTC) {
    if (!nonNegativeFinite(heatW) || !positiveFinite(deltaTC)) return std::nullopt;
    return 3.16 * heatW / (deltaTC * 1.8);  // deltaT_F = deltaT_C * 1.8
}
std::optional<double> roomTempRiseC(double heatW, double volumeM3, double hours,
                                    double airChangesPerHour) {
    if (!nonNegativeFinite(heatW) || !positiveFinite(volumeM3) ||
        !nonNegativeFinite(hours) || !nonNegativeFinite(airChangesPerHour))
        return std::nullopt;
    // Air: rho 1.2 kg/m3, cp 1005 J/kgK. dT/dt = Q/(m cp) - ACH * dT.
    const double heatCapacity = volumeM3 * 1.2 * 1005.0;  // J/K
    const double achPerSec = airChangesPerHour / 3600.0;
    if (achPerSec <= 0) return heatW * hours * 3600.0 / heatCapacity;
    const double steady = heatW / (heatCapacity * achPerSec);
    return steady * (1.0 - std::exp(-achPerSec * hours * 3600.0));
}
double panelTempEstimateC(double ambientC, double powerDensityWPerM2,
                          double coeffCPerWPerM2) {
    if (!std::isfinite(ambientC)) return 0.0;
    const double pd = nonNegativeFinite(powerDensityWPerM2) ? powerDensityWPerM2 : 0.0;
    const double coeff = nonNegativeFinite(coeffCPerWPerM2) ? coeffCPerWPerM2 : 0.0;
    return ambientC + pd * coeff;
}
double thermalDerateFactor(double panelTempC, double kneeC, double maxC,
                           double floorFactor) {
    if (!std::isfinite(panelTempC)) return clamp01(floorFactor);
    const double floorF = clamp01(floorFactor);
    if (panelTempC <= kneeC) return 1.0;
    if (maxC <= kneeC || panelTempC >= maxC) return floorF;
    const double t = (panelTempC - kneeC) / (maxC - kneeC);
    return 1.0 - t * (1.0 - floorF);
}

// --------------------------------------------------------------- environment
std::optional<double> dewPointC(double tempC, double rhPct) {
    if (!std::isfinite(tempC) || !finiteIn(rhPct, 0.01, 100.0)) return std::nullopt;
    constexpr double a = 17.625, b = 243.04;  // Magnus coefficients
    const double alpha = std::log(rhPct / 100.0) + a * tempC / (b + tempC);
    return b * alpha / (a - alpha);
}
double absoluteHumidityGM3(double tempC, double rhPct) {
    if (!std::isfinite(tempC) || !finiteIn(rhPct, 0.0, 100.0)) return 0.0;
    // Saturation vapour pressure (hPa, Magnus over water) -> g/m3.
    const double es = 6.112 * std::exp(17.67 * tempC / (tempC + 243.5));
    return 216.7 * (rhPct / 100.0 * es) / (273.15 + tempC);
}
CondensationCheck checkCondensation(double airTempC, double rhPct,
                                    double surfaceTempC, double safetyMarginC) {
    CondensationCheck check;
    const auto dew = dewPointC(airTempC, rhPct);
    if (!dew || !std::isfinite(surfaceTempC)) {
        addIssue(check.issues, Severity::Error, "condensation.bad-input",
                 "temperature/humidity input invalid");
        check.risk = true;
        return check;
    }
    check.dewPoint = *dew;
    check.marginC = surfaceTempC - *dew;
    check.risk = check.marginC < safetyMarginC;
    if (check.marginC < 0)
        addIssue(check.issues, Severity::Error, "condensation.active",
                 "surface is below dew point: condensation will form");
    else if (check.risk)
        addIssue(check.issues, Severity::Warning, "condensation.risk",
                 "surface within " + num(safetyMarginC) + " C of dew point");
    return check;
}

IpRating parseIpRating(const std::string& text) {
    IpRating ip;
    if (text.size() != 4 || (text[0] != 'I' && text[0] != 'i') ||
        (text[1] != 'P' && text[1] != 'p'))
        return ip;
    auto digit = [](char c, int max) -> std::optional<int> {
        if (c == 'X' || c == 'x') return -1;
        if (c >= '0' && c <= '0' + max) return c - '0';
        return std::nullopt;
    };
    const auto solids = digit(text[2], 6);
    const auto water = digit(text[3], 9);
    if (!solids || !water) return ip;
    ip.valid = true;
    ip.solids = *solids;
    ip.water = *water;
    return ip;
}

IssueList checkEnvironment(const IpRating& ip, double panelMinTempC,
                           double panelMaxTempC, double panelMaxHumidityPct,
                           const EnvironmentSpec& site, double forecastMinC,
                           double forecastMaxC, double forecastMaxHumidityPct) {
    IssueList issues;
    if (!ip.valid)
        addIssue(issues, Severity::Warning, "env.ip-unknown",
                 "panel IP rating missing/unparseable");
    if ((site.outdoor || site.rainExposed) && ip.valid && ip.water >= 0 && ip.water < 5)
        addIssue(issues, Severity::Error, "env.water-rating",
                 "outdoor/rain site needs at least IPx5 (water jets) planning rating");
    if ((site.outdoor || site.rainExposed) && ip.valid && ip.water < 0)
        addIssue(issues, Severity::Warning, "env.water-unspecified",
                 "water rating unspecified for an outdoor/rain site");
    if (site.dusty && ip.valid && ip.solids >= 0 && ip.solids < 5)
        addIssue(issues, Severity::Warning, "env.dust-rating",
                 "dusty site: solids rating below 5 lets dust in");
    if (forecastMinC < panelMinTempC)
        addIssue(issues, Severity::Warning, "env.too-cold",
                 "forecast below panel minimum operating temperature");
    if (forecastMaxC > panelMaxTempC)
        addIssue(issues, Severity::Error, "env.too-hot",
                 "forecast above panel maximum operating temperature");
    if (forecastMaxHumidityPct > panelMaxHumidityPct)
        addIssue(issues, Severity::Warning, "env.too-humid",
                 "forecast humidity above panel maximum");
    (void)site.minTempC; (void)site.maxTempC; (void)site.maxHumidityPct;
    return issues;
}

// ------------------------------------------------------------------ exports
std::string riggingCsv(const RiggingReport& r) {
    std::ostringstream out;
    out << "x_m,load_kg,design_load_kg,utilisation,overloaded\n";
    for (const auto& p : r.points)
        out << num(p.xM) << ',' << num(p.loadKg) << ',' << num(p.designLoadKg)
            << ',' << num(p.utilisation) << ',' << (p.overloaded ? "yes" : "no")
            << '\n';
    return out.str();
}
std::string riggingThermalJson(const RiggingReport& r, const WindReport& w) {
    std::ostringstream out;
    out << "{\"rigging\":{\"totalMassKg\":" << num(r.totalMassKg)
        << ",\"areaM2\":" << num(r.areaM2) << ",\"massPerM2\":" << num(r.massPerM2)
        << ",\"maxUtilisation\":" << num(r.maxUtilisation)
        << ",\"imbalanceRatio\":" << num(r.imbalanceRatio) << ",\"points\":[";
    bool first = true;
    for (const auto& p : r.points) {
        out << (first ? "" : ",") << "{\"xM\":" << num(p.xM)
            << ",\"loadKg\":" << num(p.loadKg)
            << ",\"utilisation\":" << num(p.utilisation) << '}';
        first = false;
    }
    out << "]},\"wind\":{\"pressurePa\":" << num(w.pressurePa)
        << ",\"forceN\":" << num(w.forceN) << ",\"beaufort\":" << w.beaufort
        << ",\"requiredBallastKg\":" << num(w.requiredBallastKg) << "}}";
    return out.str();
}
std::string riggingThermalReport(const RiggingReport& r, const WindReport& w) {
    std::ostringstream out;
    out << "Wall " << num(r.widthM) << " x " << num(r.heightM) << " m, "
        << num(r.totalMassKg) << " kg (" << num(r.massPerM2) << " kg/m2), "
        << r.points.size() << " hanging point(s), max utilisation "
        << num(r.maxUtilisation * 100.0) << "%\n"
        << "Wind: " << num(w.pressurePa) << " Pa, " << num(w.forceN)
        << " N (Beaufort " << w.beaufort << "), ballast ~"
        << num(w.requiredBallastKg) << " kg\n"
        << "Advisory only -- qualified rigger/structural sign-off required.\n";
    return out.str();
}
std::string explainRiggingThermal(const RiggingReport& r, const WindReport& w) {
    std::ostringstream out;
    out << riggingThermalReport(r, w);
    if (r.maxUtilisation > 1.0)
        out << "Action: a point is overloaded -- add points or uprate hardware.\n";
    else if (r.imbalanceRatio > 2.0)
        out << "Action: loads are imbalanced >2:1 -- respacing points evens them.\n";
    if (w.beaufort >= 8)
        out << "Action: gale conditions -- follow the site wind plan.\n";
    return out.str();
}

}  // namespace lumen::led4
