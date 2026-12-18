// LUMEN led17 waste-heat microclimate implementation. Planning only,
// demo mode: no output paths, simplified models, not CFD.
#include "lumen/led17/heat_microclimate.hpp"

#include <cmath>

namespace lumen::led17 {
namespace {
constexpr double kSigma = 5.670374419e-8;  // W/m2K4
constexpr double kRhoCp = 1200.0;          // J/m3K, air approx
bool validTemp(double c) { return std::isfinite(c) && c > -273.15; }
const char* kCaveat =
    "Simplified planning arithmetic only, not a CFD study or "
    "thermal-comfort certification; verify with site measurement.";
}  // namespace

double wasteHeatKw(double electricalKw, double opticalEfficiency01) {
    if (!nonNegativeFinite(electricalKw) ||
        !finiteIn(opticalEfficiency01, 0.0, 1.0))
        return 0.0;
    return electricalKw * (1.0 - opticalEfficiency01);
}
double heatFluxWPerM2(double heatKw, double areaM2) {
    if (!nonNegativeFinite(heatKw) || !positiveFinite(areaM2)) return 0.0;
    return heatKw * 1000.0 / areaM2;
}
std::optional<double> surfaceTempC(double ambientC, double fluxWPerM2,
                                   double hConv) {
    if (!validTemp(ambientC) || !std::isfinite(fluxWPerM2) ||
        !positiveFinite(hConv))
        return std::nullopt;
    return ambientC + fluxWPerM2 / hConv;
}
double absorbedSolarWPerM2(double irradiance, double albedo01) {
    if (!nonNegativeFinite(irradiance) || !finiteIn(albedo01, 0.0, 1.0))
        return 0.0;
    return irradiance * (1.0 - albedo01);
}
double netRadiativeFluxWPerM2(double emissivity01, double surfaceC,
                              double skyC) {
    if (!finiteIn(emissivity01, 0.0, 1.0) || !validTemp(surfaceC) ||
        !validTemp(skyC))
        return 0.0;
    const double ts = surfaceC + 273.15, tk = skyC + 273.15;
    return emissivity01 * kSigma * (ts * ts * ts * ts - tk * tk * tk * tk);
}

double wallViewFactor(double wallAreaM2, double distanceM) {
    if (!positiveFinite(wallAreaM2) || !nonNegativeFinite(distanceM))
        return 0.0;
    return wallAreaM2 / (wallAreaM2 + kPi * distanceM * distanceM);
}
std::optional<double> meanRadiantTempC(double wallSurfaceC,
                                       double backgroundC,
                                       double viewFactor01) {
    if (!validTemp(wallSurfaceC) || !validTemp(backgroundC) ||
        !finiteIn(viewFactor01, 0.0, 1.0))
        return std::nullopt;
    const double tw = wallSurfaceC + 273.15, tb = backgroundC + 273.15;
    const double t4 = viewFactor01 * tw * tw * tw * tw +
                      (1.0 - viewFactor01) * tb * tb * tb * tb;
    return std::pow(t4, 0.25) - 273.15;
}
std::optional<double> operativeTempC(double airC, double meanRadiantC,
                                     double windMps) {
    if (!validTemp(airC) || !validTemp(meanRadiantC) ||
        !nonNegativeFinite(windMps))
        return std::nullopt;
    const double hc = 8.3 * std::pow(std::max(windMps, 0.1), 0.6);
    const double hr = 4.7;
    return (hc * airC + hr * meanRadiantC) / (hc + hr);
}
std::optional<double> apparentTempC(double airC, double rh01,
                                    double windMps) {
    if (!validTemp(airC) || !finiteIn(rh01, 0.0, 1.0) ||
        !nonNegativeFinite(windMps))
        return std::nullopt;
    // Magnus saturation vapour pressure (hPa).
    const double es = 6.112 * std::exp(17.67 * airC / (airC + 243.5));
    const double e = rh01 * es;
    return airC + 0.33 * e - 0.70 * windMps - 4.0;
}

const char* toString(HeatRisk r) {
    switch (r) {
        case HeatRisk::Comfortable: return "comfortable";
        case HeatRisk::Warm: return "warm";
        case HeatRisk::Hot: return "hot";
        case HeatRisk::Dangerous: return "dangerous";
    }
    return "warm";
}
HeatRisk classifyHeatRisk(double t) {
    if (!std::isfinite(t) || t < 27.0) return HeatRisk::Comfortable;
    if (t < 32.0) return HeatRisk::Warm;
    if (t < 38.0) return HeatRisk::Hot;
    return HeatRisk::Dangerous;
}

double stackVelocityMps(double heightM, double deltaTC, double ambientC) {
    if (!positiveFinite(heightM) || !positiveFinite(deltaTC) ||
        !validTemp(ambientC))
        return 0.0;
    return std::sqrt(2.0 * 9.80665 * heightM * deltaTC /
                     (ambientC + 273.15));
}
double stackFlowM3s(double openingAreaM2, double heightM, double deltaTC,
                    double ambientC, double dischargeCoeff01) {
    if (!nonNegativeFinite(openingAreaM2) ||
        !finiteIn(dischargeCoeff01, 0.0, 1.0))
        return 0.0;
    return dischargeCoeff01 * openingAreaM2 *
           stackVelocityMps(heightM, deltaTC, ambientC);
}
std::optional<double> requiredAirflowM3s(double heatKw,
                                         double allowedDeltaTC) {
    if (!nonNegativeFinite(heatKw) || !positiveFinite(allowedDeltaTC))
        return std::nullopt;
    return heatKw * 1000.0 / (kRhoCp * allowedDeltaTC);
}
double maxHeatKw(double airflowM3s, double allowedDeltaTC) {
    if (!nonNegativeFinite(airflowM3s) || !positiveFinite(allowedDeltaTC))
        return 0.0;
    return airflowM3s * kRhoCp * allowedDeltaTC / 1000.0;
}
std::optional<double> heatIslandDeltaC(double heatKw, double windMps,
                                       double canyonHeightM,
                                       double canyonWidthM) {
    if (!nonNegativeFinite(heatKw) || !positiveFinite(windMps) ||
        !positiveFinite(canyonHeightM) || !positiveFinite(canyonWidthM))
        return std::nullopt;
    return heatKw * 1000.0 /
           (kRhoCp * windMps * canyonHeightM * canyonWidthM);
}
double mitigatedHeatKw(double heatKw, double reduction01) {
    if (!nonNegativeFinite(heatKw) || !finiteIn(reduction01, 0.0, 1.0))
        return 0.0;
    return heatKw * (1.0 - reduction01);
}
std::optional<double> requiredReduction01(double heatKw, double targetKw) {
    if (!positiveFinite(heatKw) || !nonNegativeFinite(targetKw))
        return std::nullopt;
    if (targetKw >= heatKw) return 0.0;
    return 1.0 - targetKw / heatKw;
}

IssueList validateHeatWall(const HeatWall& w) {
    IssueList issues;
    auto err = [&](const char* code, const char* msg,
                   const std::string& subject) {
        addIssue(issues, Severity::Error, code, msg, subject);
    };
    if (w.id.empty()) err("heat.id", "wall id is empty", w.id);
    if (!positiveFinite(w.areaM2) || !nonNegativeFinite(w.electricalKw))
        err("heat.size", "area positive and power non-negative required", w.id);
    if (!finiteIn(w.opticalEfficiency01, 0.0, 1.0) ||
        !finiteIn(w.frontHeatShare01, 0.0, 1.0) ||
        !finiteIn(w.albedo01, 0.0, 1.0) ||
        !finiteIn(w.emissivity01, 0.0, 1.0) ||
        !finiteIn(w.mitigationReduction01, 0.0, 1.0))
        err("heat.fraction", "efficiency/share/albedo/emissivity/mitigation "
                             "must be fractions",
            w.id);
    if (!nonNegativeFinite(w.solarIrradianceWPerM2) || !validTemp(w.skyTempC) ||
        !positiveFinite(w.hConvWPerM2K))
        err("heat.environment", "solar/sky/hConv inputs out of range", w.id);
    if (w.receptors.empty())
        err("heat.noReceptors", "at least one receptor required", w.id);
    for (const auto& r : w.receptors) {
        if (r.id.empty() || !nonNegativeFinite(r.distanceM) ||
            !validTemp(r.ambientC) || !validTemp(r.backgroundRadiantC) ||
            !finiteIn(r.rh01, 0.0, 1.0) || !nonNegativeFinite(r.windMps) ||
            !validTemp(r.comfortLimitC))
            err("heat.receptor", "receptor inputs out of range", r.id);
    }
    return issues;
}

HeatPlan planHeat(const std::vector<HeatWall>& walls) {
    HeatPlan plan;
    if (walls.empty())
        addIssue(plan.issues, Severity::Error, "heat.empty",
                 "no heat walls supplied");
    double worstOperative = -1e300;
    for (const auto& w : walls) {
        IssueList v = validateHeatWall(w);
        if (hasErrors(v)) {
            plan.issues.insert(plan.issues.end(), v.begin(), v.end());
            continue;
        }
        HeatWallPlan wp;
        wp.id = w.id;
        wp.wasteHeatKwValue = wasteHeatKw(w.electricalKw,
                                          w.opticalEfficiency01);
        wp.frontHeatKw = wp.wasteHeatKwValue * w.frontHeatShare01;
        wp.rearHeatKw = wp.wasteHeatKwValue - wp.frontHeatKw;
        wp.mitigatedHeatKwValue =
            mitigatedHeatKw(wp.wasteHeatKwValue, w.mitigationReduction01);
        const double frontFlux =
            heatFluxWPerM2(wp.frontHeatKw * (1.0 - w.mitigationReduction01),
                           w.areaM2) +
            absorbedSolarWPerM2(w.solarIrradianceWPerM2, w.albedo01);
        const double ambient0 = w.receptors.front().ambientC;
        wp.surfaceTempCValue =
            surfaceTempC(ambient0, frontFlux, w.hConvWPerM2K).value_or(ambient0);
        wp.radiativeFluxWPerM2 = netRadiativeFluxWPerM2(
            w.emissivity01, wp.surfaceTempCValue, w.skyTempC);

        wp.ok = true;
        if (wp.surfaceTempCValue >= 60.0)
            addIssue(plan.issues, Severity::Warning, "heat.surfaceHot",
                     "wall surface at/above 60 C planning threshold; "
                     "touch/burn and material-aging review advised",
                     w.id);
        for (const auto& r : w.receptors) {
            HeatReceptorPlan rp;
            rp.id = r.id;
            rp.viewFactor01 = wallViewFactor(w.areaM2, r.distanceM);
            // Surface temperature at this receptor's ambient.
            const double surf =
                surfaceTempC(r.ambientC, frontFlux, w.hConvWPerM2K)
                    .value_or(r.ambientC);
            rp.meanRadiantC =
                meanRadiantTempC(surf, r.backgroundRadiantC, rp.viewFactor01)
                    .value_or(r.backgroundRadiantC);
            rp.operativeC =
                operativeTempC(r.ambientC, rp.meanRadiantC, r.windMps)
                    .value_or(r.ambientC);
            rp.apparentC = apparentTempC(r.ambientC, r.rh01, r.windMps)
                               .value_or(r.ambientC);
            rp.risk = classifyHeatRisk(rp.operativeC);
            if (rp.operativeC > r.comfortLimitC) {
                wp.ok = false;
                addIssue(plan.issues, Severity::Error, "heat.comfortExceeded",
                         "operative temperature at receptor exceeds the "
                         "comfort limit; add distance, shading or airflow",
                         r.id);
            }
            if (rp.risk == HeatRisk::Dangerous)
                addIssue(plan.issues, Severity::Warning, "heat.dangerous",
                         "receptor in the dangerous heat band", r.id);
            if (rp.operativeC > wp.hottestOperativeC ||
                wp.hottestReceptorId.empty()) {
                wp.hottestOperativeC = rp.operativeC;
                wp.hottestReceptorId = r.id;
            }
            wp.receptors.push_back(rp);
        }
        plan.totalWasteHeatKw += wp.wasteHeatKwValue;
        if (wp.hottestOperativeC > worstOperative) {
            worstOperative = wp.hottestOperativeC;
            plan.worstWallId = w.id;
        }
        plan.walls.push_back(wp);
    }
    plan.ok = !plan.walls.empty() && !hasErrors(plan.issues);
    return plan;
}

std::string heatCsv(const HeatPlan& plan) {
    std::string out =
        "wall,ok,wasteHeatKw,frontHeatKw,surfaceTempC,radiativeFluxWPerM2,"
        "hottestReceptor,hottestOperativeC\n";
    for (const auto& w : plan.walls)
        out += csvField(w.id) + "," + (w.ok ? "1" : "0") + "," +
               num(w.wasteHeatKwValue) + "," + num(w.frontHeatKw) + "," +
               num(w.surfaceTempCValue) + "," + num(w.radiativeFluxWPerM2) +
               "," + csvField(w.hottestReceptorId) + "," +
               num(w.hottestOperativeC) + "\n";
    return out;
}
std::string heatJson(const HeatPlan& plan) {
    std::string out = "{\"ok\":";
    out += plan.ok ? "true" : "false";
    out += ",\"worstWallId\":\"" + jsonEscape(plan.worstWallId) +
           "\",\"totalWasteHeatKw\":" + num(plan.totalWasteHeatKw) +
           ",\"walls\":[";
    bool first = true;
    for (const auto& w : plan.walls) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(w.id) + "\",\"ok\":" +
               (w.ok ? "true" : "false") +
               ",\"surfaceTempC\":" + num(w.surfaceTempCValue) +
               ",\"hottestOperativeC\":" + num(w.hottestOperativeC) + "}";
    }
    out += "],\"issues\":[";
    first = true;
    for (const auto& i : plan.issues) {
        if (!first) out += ",";
        first = false;
        out += "{\"severity\":\"" + std::string(toString(i.severity)) +
               "\",\"code\":\"" + jsonEscape(i.code) + "\",\"subject\":\"" +
               jsonEscape(i.subjectId) + "\"}";
    }
    out += "]}";
    return out;
}
std::string heatReportText(const HeatPlan& plan) {
    std::string out = "LUMEN led17 waste-heat microclimate plan (demo)\n";
    for (const auto& w : plan.walls)
        out += w.id + ": waste heat " + num(w.wasteHeatKwValue) +
               " kW, surface " + num(w.surfaceTempCValue) +
               " C, hottest receptor " + w.hottestReceptorId + " operative " +
               num(w.hottestOperativeC) + " C\n";
    out += std::string(kCaveat) + "\n";
    return out;
}
std::string explainHeatAI(const HeatPlan& plan) {
    std::string out =
        "Most electrical power becomes heat; the hot face raises mean "
        "radiant temperature for nearby people even when air temperature "
        "is unchanged, and the effect falls with distance through the "
        "view factor. ";
    if (!plan.worstWallId.empty())
        out += "Wall " + plan.worstWallId +
               " produces the hottest receptor conditions. ";
    out += kCaveat;
    return out;
}

}  // namespace lumen::led17
