#include "lumen/led11/thermal_airflow.hpp"

namespace lumen::led11 {

double airDensityKgM3(double altitudeM) {
    if (!finiteIn(altitudeM, -500.0, 10000.0)) return 0.0;
    return kRhoSeaLevel * std::exp(-altitudeM / 8500.0);
}
double heatWatts(double electricalW, double heatFraction01) {
    if (!nonNegativeFinite(electricalW) || !finiteIn(heatFraction01, 0.0, 1.0))
        return 0.0;
    return electricalW * heatFraction01;
}
double requiredAirflowM3s(double heatW, double deltaTK, double altitudeM) {
    const double rho = airDensityKgM3(altitudeM);
    if (!nonNegativeFinite(heatW) || !positiveFinite(deltaTK) || rho <= 0.0)
        return 0.0;
    return heatW / (rho * kCpAir * deltaTK);
}
double airDeltaTK(double heatW, double airflowM3s, double altitudeM) {
    const double rho = airDensityKgM3(altitudeM);
    if (!nonNegativeFinite(heatW) || !positiveFinite(airflowM3s) || rho <= 0.0)
        return 0.0;
    return heatW / (rho * kCpAir * airflowM3s);
}
double m3sToCfm(double m3s) { return nonNegativeFinite(m3s) ? m3s * kCfmPerM3s : 0.0; }
double cfmToM3s(double cfm) { return nonNegativeFinite(cfm) ? cfm / kCfmPerM3s : 0.0; }
double coolingTons(double heatW) {
    return nonNegativeFinite(heatW) ? heatW / kWattsPerTonCooling : 0.0;
}
double btuPerHour(double heatW) {
    return nonNegativeFinite(heatW) ? heatW * kBtuPerHourPerWatt : 0.0;
}

IssueList validateFan(const FanSpec& fan) {
    IssueList issues;
    if (!positiveFinite(fan.freeAirM3s))
        addIssue(issues, Severity::Error, "thermal.fan_flow",
                 "fan free-air flow must be positive");
    if (!positiveFinite(fan.shutoffPa))
        addIssue(issues, Severity::Error, "thermal.fan_pressure",
                 "fan shutoff pressure must be positive");
    if (fan.count < 1 || fan.count > 1024)
        addIssue(issues, Severity::Error, "thermal.fan_count",
                 "fan count must be in 1..1024");
    return issues;
}
double fanFreeAirM3s(const FanSpec& fan) {
    if (hasErrors(validateFan(fan))) return 0.0;
    return fan.series ? fan.freeAirM3s : fan.freeAirM3s * fan.count;
}
double fanShutoffPa(const FanSpec& fan) {
    if (hasErrors(validateFan(fan))) return 0.0;
    return fan.series ? fan.shutoffPa * fan.count : fan.shutoffPa;
}
double fanPressurePa(const FanSpec& fan, double flowM3s) {
    const double qMax = fanFreeAirM3s(fan), p0 = fanShutoffPa(fan);
    if (qMax <= 0.0 || !nonNegativeFinite(flowM3s) || flowM3s >= qMax) return 0.0;
    const double r = flowM3s / qMax;
    return p0 * (1.0 - r * r);
}
double fanOperatingFlowM3s(const FanSpec& fan, double resistanceK_) {
    const double qMax = fanFreeAirM3s(fan), p0 = fanShutoffPa(fan);
    if (qMax <= 0.0 || !nonNegativeFinite(resistanceK_)) return 0.0;
    return std::sqrt(p0 / (resistanceK_ + p0 / (qMax * qMax)));
}
double resistanceK(double flowM3s, double pressurePa) {
    if (!positiveFinite(flowM3s) || !nonNegativeFinite(pressurePa)) return 0.0;
    return pressurePa / (flowM3s * flowM3s);
}
std::optional<double> cloggedResistanceK(double cleanK, double clog01) {
    if (!nonNegativeFinite(cleanK) || !finiteIn(clog01, 0.0, 1.0) || clog01 >= 1.0)
        return std::nullopt;
    const double open = 1.0 - clog01;
    return cleanK / (open * open);
}
std::optional<double> daysToClog(double clogNow01, double ratePerDay,
                                 double threshold01) {
    if (!finiteIn(clogNow01, 0.0, 1.0) || !finiteIn(threshold01, 0.0, 1.0) ||
        !std::isfinite(ratePerDay))
        return std::nullopt;
    if (clogNow01 >= threshold01) return 0.0;
    if (ratePerDay <= 0.0) return std::nullopt;
    return (threshold01 - clogNow01) / ratePerDay;
}

ThermalPlan planThermal(const ThermalSpec& spec) {
    ThermalPlan plan;
    if (spec.cabinets < 1)
        addIssue(plan.issues, Severity::Error, "thermal.cabinets",
                 "cabinet count must be positive");
    if (!nonNegativeFinite(spec.wattsPerCabinet))
        addIssue(plan.issues, Severity::Error, "thermal.watts",
                 "watts per cabinet must be non-negative");
    if (!finiteIn(spec.heatFraction01, 0.0, 1.0))
        addIssue(plan.issues, Severity::Error, "thermal.heat_fraction",
                 "heat fraction must be in [0,1]");
    if (!std::isfinite(spec.inletC))
        addIssue(plan.issues, Severity::Error, "thermal.inlet",
                 "inlet temperature must be finite");
    if (!positiveFinite(spec.maxDeltaTK))
        addIssue(plan.issues, Severity::Error, "thermal.delta_t",
                 "max delta-T must be positive");
    if (airDensityKgM3(spec.altitudeM) <= 0.0)
        addIssue(plan.issues, Severity::Error, "thermal.altitude",
                 "altitude must be in [-500,10000] m");
    if (!nonNegativeFinite(spec.resistanceK))
        addIssue(plan.issues, Severity::Error, "thermal.resistance",
                 "resistance must be non-negative");
    const auto clogged = cloggedResistanceK(spec.resistanceK, spec.clog01);
    if (!clogged)
        addIssue(plan.issues, Severity::Error, "thermal.clog",
                 "clogging must be in [0,1)");
    for (auto& i : validateFan(spec.fan)) plan.issues.push_back(std::move(i));
    if (hasErrors(plan.issues)) return plan;

    plan.ok = true;
    plan.totalHeatW = heatWatts(spec.cabinets * spec.wattsPerCabinet,
                                spec.heatFraction01);
    plan.requiredM3s = requiredAirflowM3s(plan.totalHeatW, spec.maxDeltaTK,
                                          spec.altitudeM);
    plan.requiredCfm = m3sToCfm(plan.requiredM3s);
    plan.fanFlowM3s = fanOperatingFlowM3s(spec.fan, *clogged);
    plan.actualDeltaTK = plan.fanFlowM3s > 0.0
        ? airDeltaTK(plan.totalHeatW, plan.fanFlowM3s, spec.altitudeM) : 0.0;
    plan.outletC = spec.inletC + plan.actualDeltaTK;
    plan.flowMargin01 = plan.requiredM3s > 0.0
        ? plan.fanFlowM3s / plan.requiredM3s - 1.0 : 0.0;
    plan.coolingTonsNeeded = coolingTons(plan.totalHeatW);
    plan.sufficient = plan.fanFlowM3s >= plan.requiredM3s;
    if (!plan.sufficient)
        addIssue(plan.issues, Severity::Warning, "thermal.insufficient_airflow",
                 "fan operating flow is below the required airflow");
    if (spec.clog01 >= 0.5)
        addIssue(plan.issues, Severity::Warning, "thermal.filter_clogged",
                 "filter clogging at or above 50%: service before the show");
    return plan;
}

std::optional<double> maxInletC(double limitC, double heatW, double airflowM3s,
                                double riseFactor, double altitudeM) {
    if (!std::isfinite(limitC) || !nonNegativeFinite(riseFactor) ||
        !positiveFinite(airflowM3s) || !nonNegativeFinite(heatW) ||
        airDensityKgM3(altitudeM) <= 0.0)
        return std::nullopt;
    return limitC - riseFactor * airDeltaTK(heatW, airflowM3s, altitudeM);
}

std::optional<int> minParallelFans(const FanSpec& single, double resistanceK_,
                                   double requiredM3s, int maxFans) {
    if (hasErrors(validateFan(single)) || !nonNegativeFinite(resistanceK_) ||
        !positiveFinite(requiredM3s) || maxFans < 1)
        return std::nullopt;
    for (int n = 1; n <= maxFans; ++n) {
        FanSpec fans = single;
        fans.count = n;
        fans.series = false;
        if (fanOperatingFlowM3s(fans, resistanceK_) >= requiredM3s) return n;
    }
    return std::nullopt;
}

std::string thermalCsv(const ThermalSpec& spec, const ThermalPlan& plan) {
    std::string out = "metric,value\n";
    auto row = [&](const char* k, double v) {
        out += k; out += ','; out += num(v); out += '\n';
    };
    row("cabinets", spec.cabinets);
    row("total_heat_w", plan.totalHeatW);
    row("required_m3s", plan.requiredM3s);
    row("required_cfm", plan.requiredCfm);
    row("fan_flow_m3s", plan.fanFlowM3s);
    row("actual_delta_t_k", plan.actualDeltaTK);
    row("outlet_c", plan.outletC);
    row("flow_margin", plan.flowMargin01);
    row("cooling_tons", plan.coolingTonsNeeded);
    out += "sufficient,"; out += plan.sufficient ? "true\n" : "false\n";
    return out;
}
std::string thermalJson(const ThermalSpec& spec, const ThermalPlan& plan) {
    return "{\"cabinets\":" + num(spec.cabinets) +
           ",\"totalHeatW\":" + num(plan.totalHeatW) +
           ",\"requiredM3s\":" + num(plan.requiredM3s) +
           ",\"requiredCfm\":" + num(plan.requiredCfm) +
           ",\"fanFlowM3s\":" + num(plan.fanFlowM3s) +
           ",\"actualDeltaTK\":" + num(plan.actualDeltaTK) +
           ",\"outletC\":" + num(plan.outletC) +
           ",\"flowMargin\":" + num(plan.flowMargin01) +
           ",\"coolingTons\":" + num(plan.coolingTonsNeeded) +
           ",\"sufficient\":" + (plan.sufficient ? "true" : "false") + "}";
}
std::string thermalReport(const ThermalSpec& spec, const ThermalPlan& plan) {
    std::string out = "Thermal airflow plan (demo, planning only)\n";
    out += "Cabinets: " + num(spec.cabinets) + "  heat: " +
           num(plan.totalHeatW) + " W (" + num(plan.coolingTonsNeeded) +
           " tons, " + num(btuPerHour(plan.totalHeatW)) + " BTU/h)\n";
    out += "Required airflow: " + num(plan.requiredM3s) + " m3/s (" +
           num(plan.requiredCfm) + " CFM) for dT <= " + num(spec.maxDeltaTK) +
           " K\n";
    out += "Fan operating flow: " + num(plan.fanFlowM3s) +
           " m3/s, actual dT " + num(plan.actualDeltaTK) + " K, outlet " +
           num(plan.outletC) + " C\n";
    out += plan.sufficient ? "Airflow sufficient.\n"
                           : "Airflow INSUFFICIENT.\n";
    for (const auto& i : plan.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    return out;
}
std::string explainThermalAI(const ThermalPlan& plan) {
    if (!plan.ok) return "Thermal plan is invalid; fix the reported issues first.";
    std::string out = "The wall dumps " + num(plan.totalHeatW) +
        " W of heat, needing " + num(plan.requiredCfm) +
        " CFM to hold the planned temperature rise; the fan set delivers " +
        num(m3sToCfm(plan.fanFlowM3s)) + " CFM at its operating point";
    out += plan.sufficient
        ? ", so airflow is sufficient with margin " +
              num(plan.flowMargin01 * 100.0) + "%."
        : ", which is short: add fans, clean filters or lower brightness.";
    out += " Suggestion only; applying it is an explicit operator action.";
    return out;
}

}  // namespace lumen::led11
