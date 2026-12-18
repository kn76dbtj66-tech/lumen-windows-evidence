#include "lumen/led10/aging_lifetime.hpp"

#include <set>

namespace lumen::led10 {
namespace {
bool thermalValid(const ThermalSpec& s) {
    return std::isfinite(s.ambientC) && positiveFinite(s.electricalWatts) &&
           finiteIn(s.opticalEfficiency01, 0.0, 1.0) &&
           positiveFinite(s.thermalResistanceCperW) &&
           std::isfinite(s.junctionLimitC);
}
}  // namespace

double alphaFromL70(double l70Hours) {
    return positiveFinite(l70Hours) ? -std::log(0.70) / l70Hours : 0.0;
}
double maintenanceAt(double hours, double l70Hours) {
    if (!nonNegativeFinite(hours) || !positiveFinite(l70Hours)) return 0.0;
    return std::exp(-alphaFromL70(l70Hours) * hours);
}
std::optional<double> hoursToMaintenance(double fraction, double l70Hours) {
    if (!finiteIn(fraction, 0.0, 1.0) || fraction == 0.0 ||
        !positiveFinite(l70Hours))
        return std::nullopt;
    if (fraction == 1.0) return 0.0;
    return -std::log(fraction) / alphaFromL70(l70Hours);
}

double arrheniusFactor(double eaEv, double useC, double stressC) {
    if (!positiveFinite(eaEv) || !std::isfinite(useC) ||
        !std::isfinite(stressC) || useC <= -273.15 || stressC <= -273.15)
        return 0.0;
    constexpr double kEvPerK = 8.617333262e-5;
    return std::exp(eaEv / kEvPerK *
                    (1.0 / (useC + 273.15) - 1.0 / (stressC + 273.15)));
}
double equivalentHours(double hoursAtStress, double eaEv, double referenceC,
                       double stressC) {
    if (!nonNegativeFinite(hoursAtStress)) return 0.0;
    return hoursAtStress * arrheniusFactor(eaEv, referenceC, stressC);
}

IssueList validateThermal(const ThermalSpec& s) {
    IssueList issues;
    if (!std::isfinite(s.ambientC) || !std::isfinite(s.junctionLimitC))
        addIssue(issues, Severity::Error, "aging.thermal_temp",
                 "ambient/limit temperatures must be finite");
    else if (s.ambientC >= s.junctionLimitC)
        addIssue(issues, Severity::Error, "aging.thermal_ambient_over",
                 "ambient is at/above the junction limit: no drive level "
                 "can comply");
    if (!positiveFinite(s.electricalWatts))
        addIssue(issues, Severity::Error, "aging.thermal_power",
                 "electrical watts must be positive finite");
    if (!finiteIn(s.opticalEfficiency01, 0.0, 1.0))
        addIssue(issues, Severity::Error, "aging.thermal_efficiency",
                 "optical efficiency must be 0..1");
    if (!positiveFinite(s.thermalResistanceCperW))
        addIssue(issues, Severity::Error, "aging.thermal_resistance",
                 "thermal resistance must be positive finite C/W");
    return issues;
}
double junctionTempC(const ThermalSpec& s) {
    if (!thermalValid(s)) return 0.0;
    return s.ambientC + s.electricalWatts * (1.0 - s.opticalEfficiency01) *
                            s.thermalResistanceCperW;
}
std::optional<double> maxElectricalWatts(const ThermalSpec& s) {
    if (!thermalValid(s) || s.ambientC >= s.junctionLimitC)
        return std::nullopt;
    const double heatFraction = 1.0 - s.opticalEfficiency01;
    if (heatFraction <= 0.0) return s.electricalWatts;  // no heat, no cap
    return (s.junctionLimitC - s.ambientC) /
           (heatFraction * s.thermalResistanceCperW);
}
DerateReport deratingFor(const ThermalSpec& s) {
    DerateReport r;
    r.issues = validateThermal(s);
    if (hasErrors(r.issues)) return r;
    const auto cap = maxElectricalWatts(s);
    if (!cap) return r;
    r.ok = true;
    r.junctionAtFullC = junctionTempC(s);
    r.headroomC = s.junctionLimitC - r.junctionAtFullC;
    r.allowedWatts = std::min(s.electricalWatts, *cap);
    r.driveFraction = clamp01(r.allowedWatts / s.electricalWatts);
    r.derated = r.driveFraction < 1.0;
    if (r.derated)
        addIssue(r.issues, Severity::Warning, "aging.thermal_derated",
                 "full drive exceeds the junction limit; drive capped at " +
                     num(r.driveFraction * 100.0) + "%");
    if (r.driveFraction < 0.5)
        addIssue(r.issues, Severity::Warning, "aging.thermal_severe",
                 "derating below 50%: cooling/ambient must improve, not "
                 "just drive level");
    return r;
}

CompensationPlan planCompensation(const std::vector<CabinetAge>& cabinets,
                                  double defaultL70Hours, double maxBoost,
                                  double minGainWarn) {
    CompensationPlan plan;
    if (!positiveFinite(defaultL70Hours) ||
        !std::isfinite(maxBoost) || maxBoost < 1.0 ||
        !finiteIn(minGainWarn, 0.0, 1.0)) {
        addIssue(plan.issues, Severity::Error, "aging.comp_spec",
                 "require defaultL70 > 0, maxBoost >= 1, minGainWarn 0..1");
        return plan;
    }
    std::set<std::string> seen;
    struct Row { std::string id; double maintenance; };
    std::vector<Row> rows;
    for (const auto& c : cabinets) {
        const double l70 = c.l70Hours > 0.0 ? c.l70Hours : defaultL70Hours;
        if (c.id.empty() || !nonNegativeFinite(c.usageHours) ||
            !positiveFinite(l70)) {
            addIssue(plan.issues, Severity::Error, "aging.comp_invalid",
                     "cabinet excluded: empty id or invalid hours/L70", c.id);
            continue;
        }
        if (!seen.insert(c.id).second) {
            addIssue(plan.issues, Severity::Error, "aging.comp_duplicate",
                     "duplicate cabinet id excluded", c.id);
            continue;
        }
        rows.push_back({c.id, maintenanceAt(c.usageHours, l70)});
    }
    if (rows.empty()) {
        addIssue(plan.issues, Severity::Error, "aging.comp_empty",
                 "no valid cabinets to compensate");
        return plan;
    }
    double minMaint = rows.front().maintenance;
    for (const auto& row : rows) minMaint = std::min(minMaint, row.maintenance);
    plan.targetMaintenance = std::min(1.0, minMaint * maxBoost);
    plan.headroomLoss = 1.0 - plan.targetMaintenance;
    double lo = 1e300, hi = -1e300;
    for (const auto& row : rows) {
        CompensationEntry e;
        e.id = row.id;
        e.maintenance = row.maintenance;
        e.gain = std::min(maxBoost, plan.targetMaintenance / row.maintenance);
        e.achieved = row.maintenance * e.gain;
        lo = std::min(lo, e.achieved);
        hi = std::max(hi, e.achieved);
        if (e.gain > 1.0) ++plan.boosted;
        if (e.gain < minGainWarn)
            addIssue(plan.issues, Severity::Warning, "aging.comp_dim_hard",
                     "cabinet must dim below the warn gain to match the "
                     "oldest unit", e.id);
        plan.entries.push_back(e);
    }
    plan.residualSpread = hi - lo;
    plan.ok = true;
    if (plan.boosted > 0)
        addIssue(plan.issues, Severity::Warning, "aging.comp_boost",
                 std::to_string(plan.boosted) +
                     " cabinet(s) boosted above nominal drive: recovers "
                     "headroom but accelerates their aging");
    if (plan.headroomLoss > 0.30)
        addIssue(plan.issues, Severity::Warning, "aging.comp_headroom",
                 "matching the oldest cabinet gives up over 30% of new "
                 "brightness: plan replacement, not just compensation");
    return plan;
}

const char* toString(ShiftModel m) {
    return m == ShiftModel::Sqrt ? "sqrt" : "linear";
}
double colourShiftAt(double hours, double ratePer1000h, ShiftModel model) {
    if (!nonNegativeFinite(hours) || !positiveFinite(ratePer1000h)) return 0.0;
    const double kh = hours / 1000.0;
    return ratePer1000h * (model == ShiftModel::Sqrt ? std::sqrt(kh) : kh);
}
std::optional<double> hoursToColourShift(double threshold, double rate,
                                         ShiftModel model) {
    if (!positiveFinite(threshold) || !positiveFinite(rate))
        return std::nullopt;
    const double ratio = threshold / rate;
    return 1000.0 * (model == ShiftModel::Sqrt ? ratio * ratio : ratio);
}

ReplacementForecast forecastReplacements(
    const std::vector<LifetimeUnit>& units, double targetMaintenance,
    double nowDay, double horizonDays) {
    ReplacementForecast f;
    if (!finiteIn(targetMaintenance, 0.0, 1.0) || targetMaintenance == 0.0 ||
        !std::isfinite(nowDay) || !nonNegativeFinite(horizonDays)) {
        addIssue(f.issues, Severity::Error, "aging.forecast_spec",
                 "require target in (0,1], finite nowDay, horizon >= 0");
        return f;
    }
    std::set<std::string> seen;
    for (const auto& u : units) {
        if (u.id.empty() || !std::isfinite(u.installDay) ||
            !positiveFinite(u.hoursPerDay) || u.hoursPerDay > 24.0 ||
            !nonNegativeFinite(u.alreadyHours) ||
            !positiveFinite(u.l70Hours) || !positiveFinite(u.equivFactor)) {
            addIssue(f.issues, Severity::Error, "aging.forecast_invalid",
                     "unit excluded: invalid lifetime fields", u.id);
            continue;
        }
        if (!seen.insert(u.id).second) {
            addIssue(f.issues, Severity::Error, "aging.forecast_duplicate",
                     "duplicate unit id excluded", u.id);
            continue;
        }
        const auto budget = hoursToMaintenance(targetMaintenance, u.l70Hours);
        if (!budget) continue;  // unreachable after validation
        const double remainingEquiv = *budget - u.alreadyHours;
        ReplacementEntry e;
        e.id = u.id;
        e.daysFromNow = remainingEquiv / (u.hoursPerDay * u.equivFactor);
        e.replacementDay = nowDay + e.daysFromNow;
        e.overdue = e.daysFromNow < 0.0;
        e.dueWithinHorizon = !e.overdue && e.daysFromNow <= horizonDays;
        if (e.overdue) ++f.overdue;
        if (e.dueWithinHorizon) ++f.dueWithinHorizon;
        f.entries.push_back(e);
    }
    std::sort(f.entries.begin(), f.entries.end(),
              [](const ReplacementEntry& a, const ReplacementEntry& b) {
                  if (a.replacementDay != b.replacementDay)
                      return a.replacementDay < b.replacementDay;
                  return a.id < b.id;
              });
    f.ok = !f.entries.empty();
    if (!f.ok)
        addIssue(f.issues, Severity::Error, "aging.forecast_empty",
                 "no valid units to forecast");
    if (f.overdue > 0)
        addIssue(f.issues, Severity::Warning, "aging.forecast_overdue",
                 std::to_string(f.overdue) +
                     " unit(s) already past the maintenance target");
    return f;
}

std::string compensationCsv(const CompensationPlan& plan) {
    std::string out = "cabinet,maintenance,gain,achieved\n";
    for (const auto& e : plan.entries)
        out += csvField(e.id) + "," + num(e.maintenance) + "," + num(e.gain) +
               "," + num(e.achieved) + "\n";
    return out;
}
std::string agingJson(const CompensationPlan& plan,
                      const ReplacementForecast& f, const DerateReport& d) {
    std::string out = "{\"targetMaintenance\":" + num(plan.targetMaintenance) +
        ",\"headroomLoss\":" + num(plan.headroomLoss) +
        ",\"residualSpread\":" + num(plan.residualSpread) +
        ",\"boosted\":" + std::to_string(plan.boosted) +
        ",\"driveFraction\":" + num(d.driveFraction) +
        ",\"overdue\":" + std::to_string(f.overdue) +
        ",\"dueWithinHorizon\":" + std::to_string(f.dueWithinHorizon) +
        ",\"replacements\":[";
    bool first = true;
    for (const auto& e : f.entries) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(e.id) + "\",\"replacementDay\":" +
               num(e.replacementDay) + ",\"overdue\":" +
               (e.overdue ? "true" : "false") + "}";
    }
    return out + "]}";
}
std::string agingReport(const CompensationPlan& plan,
                        const ReplacementForecast& f, const DerateReport& d) {
    std::string out = "Aging/lifetime report (demo planning)\n";
    out += "Compensation target " + num(plan.targetMaintenance * 100.0) +
           "% of new, headroom loss " + num(plan.headroomLoss * 100.0) +
           "%, residual spread " + num(plan.residualSpread * 100.0) + "%\n";
    out += "Thermal: Tj at full drive " + num(d.junctionAtFullC) +
           " C, drive fraction " + num(d.driveFraction * 100.0) + "%\n";
    out += "Replacements: " + std::to_string(f.overdue) + " overdue, " +
           std::to_string(f.dueWithinHorizon) + " due within horizon\n";
    for (const auto& i : plan.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    return out;
}
std::string explainAgingAI(const CompensationPlan& plan,
                           const ReplacementForecast& f,
                           const DerateReport& d) {
    if (!plan.ok && !f.ok)
        return "Aging analysis unavailable: no valid cabinets or units.";
    std::string out = "Matching the oldest cabinet puts the wall at " +
        num(plan.targetMaintenance * 100.0) + "% of new brightness";
    if (plan.boosted > 0)
        out += ", boosting " + std::to_string(plan.boosted) +
               " cabinet(s) above nominal (faster aging there)";
    out += ". Thermal drive fraction is " + num(d.driveFraction * 100.0) +
           "%. " + std::to_string(f.overdue) + " unit(s) overdue, " +
           std::to_string(f.dueWithinHorizon) + " due within the horizon.";
    return out;
}

}  // namespace lumen::led10
