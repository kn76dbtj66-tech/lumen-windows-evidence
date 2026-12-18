// LUMEN led17 whole-life carbon implementation. Planning only, demo
// mode: illustrative factors, not EPD/LCA data, no reporting output.
#include "lumen/led17/carbon_lifecycle.hpp"

#include <cmath>

namespace lumen::led17 {
namespace {
const char* kCaveat =
    "Illustrative planning factors only, not EPD/LCA database values; "
    "not an LCA, EPD or regulatory carbon disclosure.";
}  // namespace

const char* toString(CarbonMaterial m) {
    switch (m) {
        case CarbonMaterial::AluminiumPrimary: return "aluminium-primary";
        case CarbonMaterial::AluminiumRecycled: return "aluminium-recycled";
        case CarbonMaterial::Steel: return "steel";
        case CarbonMaterial::Copper: return "copper";
        case CarbonMaterial::PcbFr4: return "pcb-fr4";
        case CarbonMaterial::PlasticAbs: return "plastic-abs";
        case CarbonMaterial::Glass: return "glass";
        case CarbonMaterial::LedPackage: return "led-package";
    }
    return "steel";
}
std::optional<CarbonMaterial> parseCarbonMaterial(const std::string& s) {
    for (auto m : {CarbonMaterial::AluminiumPrimary,
                   CarbonMaterial::AluminiumRecycled, CarbonMaterial::Steel,
                   CarbonMaterial::Copper, CarbonMaterial::PcbFr4,
                   CarbonMaterial::PlasticAbs, CarbonMaterial::Glass,
                   CarbonMaterial::LedPackage})
        if (s == toString(m)) return m;
    return std::nullopt;
}
double embodiedFactorKgPerKg(CarbonMaterial m) {
    switch (m) {
        case CarbonMaterial::AluminiumPrimary: return 8.5;
        case CarbonMaterial::AluminiumRecycled: return 0.6;
        case CarbonMaterial::Steel: return 1.8;
        case CarbonMaterial::Copper: return 4.0;
        case CarbonMaterial::PcbFr4: return 12.0;
        case CarbonMaterial::PlasticAbs: return 3.5;
        case CarbonMaterial::Glass: return 1.2;
        case CarbonMaterial::LedPackage: return 25.0;
    }
    return 1.8;
}
double embodiedKg(double massKg, CarbonMaterial m, double factorOverride) {
    if (!nonNegativeFinite(massKg)) return 0.0;
    const double f =
        factorOverride >= 0.0 && std::isfinite(factorOverride)
            ? factorOverride
            : embodiedFactorKgPerKg(m);
    return massKg * f;
}

const char* toString(TransportMode m) {
    switch (m) {
        case TransportMode::Van: return "van";
        case TransportMode::Truck: return "truck";
        case TransportMode::Rail: return "rail";
        case TransportMode::SeaFreight: return "sea-freight";
        case TransportMode::AirFreight: return "air-freight";
    }
    return "truck";
}
std::optional<TransportMode> parseTransportMode(const std::string& s) {
    for (auto m : {TransportMode::Van, TransportMode::Truck,
                   TransportMode::Rail, TransportMode::SeaFreight,
                   TransportMode::AirFreight})
        if (s == toString(m)) return m;
    return std::nullopt;
}
double transportFactorKgPerTonneKm(TransportMode m) {
    switch (m) {
        case TransportMode::Van: return 0.25;
        case TransportMode::Truck: return 0.09;
        case TransportMode::Rail: return 0.028;
        case TransportMode::SeaFreight: return 0.016;
        case TransportMode::AirFreight: return 0.60;
    }
    return 0.09;
}
double transportKg(double massKg, double distanceKm, TransportMode mode,
                   double factorOverride) {
    if (!nonNegativeFinite(massKg) || !nonNegativeFinite(distanceKm))
        return 0.0;
    const double f =
        factorOverride >= 0.0 && std::isfinite(factorOverride)
            ? factorOverride
            : transportFactorKgPerTonneKm(mode);
    return massKg / 1000.0 * distanceKm * f;
}
std::optional<double> maxDistanceKm(double massKg, double budgetKg,
                                    TransportMode mode) {
    if (!positiveFinite(massKg) || !nonNegativeFinite(budgetKg))
        return std::nullopt;
    return budgetKg / (massKg / 1000.0 * transportFactorKgPerTonneKm(mode));
}

double annualEnergyKwh(double avgPowerKw, double hoursPerDay,
                       double daysPerYear) {
    if (!nonNegativeFinite(avgPowerKw) ||
        !finiteIn(hoursPerDay, 0.0, 24.0) ||
        !finiteIn(daysPerYear, 0.0, 366.0))
        return 0.0;
    return avgPowerKw * hoursPerDay * daysPerYear;
}
double operationalKg(double energyKwh, double gridKgPerKwh) {
    if (!nonNegativeFinite(energyKwh) || !nonNegativeFinite(gridKgPerKwh))
        return 0.0;
    return energyKwh * gridKgPerKwh;
}
double lifetimeOperationalKg(double annualKwh, double grid0,
                             double decarb01, double years) {
    if (!nonNegativeFinite(annualKwh) || !nonNegativeFinite(grid0) ||
        !finiteIn(decarb01, 0.0, 1.0) || !nonNegativeFinite(years))
        return 0.0;
    if (decarb01 == 0.0) return annualKwh * grid0 * years;
    const double q = 1.0 - decarb01;
    return annualKwh * grid0 * (1.0 - std::pow(q, years)) / decarb01;
}
std::optional<double> yearsToCarbonBudget(double annualKwh, double grid0,
                                          double decarb01, double budgetKg) {
    if (!positiveFinite(annualKwh) || !positiveFinite(grid0) ||
        !finiteIn(decarb01, 0.0, 1.0) || !positiveFinite(budgetKg))
        return std::nullopt;
    if (decarb01 == 0.0) return budgetKg / (annualKwh * grid0);
    const double asymptote = annualKwh * grid0 / decarb01;
    if (budgetKg >= asymptote) return std::nullopt;
    return std::log(1.0 - budgetKg / asymptote) / std::log(1.0 - decarb01);
}

const char* toString(EolFate f) {
    switch (f) {
        case EolFate::Reuse: return "reuse";
        case EolFate::Recycle: return "recycle";
        case EolFate::Incinerate: return "incinerate";
        case EolFate::Landfill: return "landfill";
    }
    return "landfill";
}
double eolFactorKgPerKg(EolFate f) {
    switch (f) {
        case EolFate::Reuse: return -1.5;
        case EolFate::Recycle: return -0.8;
        case EolFate::Incinerate: return 1.2;
        case EolFate::Landfill: return 0.05;
    }
    return 0.05;
}
double eolKg(double massKg, EolFate fate) {
    if (!nonNegativeFinite(massKg)) return 0.0;
    return massKg * eolFactorKgPerKg(fate);
}
double eolWeightedKg(double massKg, double reuse01, double recycle01,
                     double incinerate01, double landfill01) {
    if (!nonNegativeFinite(massKg) || !finiteIn(reuse01, 0.0, 1.0) ||
        !finiteIn(recycle01, 0.0, 1.0) || !finiteIn(incinerate01, 0.0, 1.0) ||
        !finiteIn(landfill01, 0.0, 1.0))
        return 0.0;
    const double sum = reuse01 + recycle01 + incinerate01 + landfill01;
    if (sum > 1.0 + 1e-9) return 0.0;
    const double rest = std::max(0.0, 1.0 - sum);  // remainder: landfill
    return massKg * (reuse01 * eolFactorKgPerKg(EolFate::Reuse) +
                     recycle01 * eolFactorKgPerKg(EolFate::Recycle) +
                     incinerate01 * eolFactorKgPerKg(EolFate::Incinerate) +
                     (landfill01 + rest) * eolFactorKgPerKg(EolFate::Landfill));
}

double intensityKgPerM2Year(double totalKg, double areaM2, double years) {
    if (!std::isfinite(totalKg) || !positiveFinite(areaM2) ||
        !positiveFinite(years))
        return 0.0;
    return totalKg / (areaM2 * years);
}
double intensityGramsPerViewerHour(double totalKg, double viewersPerHour,
                                   double operatingHoursTotal) {
    if (!std::isfinite(totalKg) || !positiveFinite(viewersPerHour) ||
        !positiveFinite(operatingHoursTotal))
        return 0.0;
    return totalKg * 1000.0 / (viewersPerHour * operatingHoursTotal);
}
std::optional<double> carbonPaybackYears(double upfrontKg,
                                         double annualSavingKg) {
    if (!std::isfinite(upfrontKg) || !positiveFinite(annualSavingKg))
        return std::nullopt;
    if (upfrontKg <= 0.0) return 0.0;
    return upfrontKg / annualSavingKg;
}
std::optional<double> requiredAnnualSavingKg(double upfrontKg,
                                             double targetYears) {
    if (!std::isfinite(upfrontKg) || !positiveFinite(targetYears))
        return std::nullopt;
    return std::max(0.0, upfrontKg) / targetYears;
}
std::optional<double> abatementCostPerTonne(double extraCost, double savedKg) {
    if (!std::isfinite(extraCost) || !positiveFinite(savedKg))
        return std::nullopt;
    return extraCost / (savedKg / 1000.0);
}
double offsetCost(double kg, double pricePerTonne) {
    if (!nonNegativeFinite(kg) || !nonNegativeFinite(pricePerTonne)) return 0.0;
    return kg / 1000.0 * pricePerTonne;
}

IssueList validateCarbonAsset(const CarbonAsset& a) {
    IssueList issues;
    auto err = [&](const char* code, const char* msg) {
        addIssue(issues, Severity::Error, code, msg, a.id);
    };
    if (a.id.empty()) err("carbon.id", "asset id is empty");
    if (!positiveFinite(a.areaM2) || !positiveFinite(a.lifeYears))
        err("carbon.size", "area and life must be positive");
    const double masses[] = {a.aluminiumKg, a.steelKg, a.copperKg, a.pcbKg,
                             a.plasticKg, a.glassKg, a.ledPackageKg};
    for (double m : masses)
        if (!nonNegativeFinite(m)) {
            err("carbon.mass", "material masses must be non-negative");
            break;
        }
    if (!finiteIn(a.aluminiumRecycledShare01, 0.0, 1.0))
        err("carbon.recycledShare", "recycled share must be a fraction");
    if (!nonNegativeFinite(a.transportDistanceKm))
        err("carbon.transport", "transport distance must be non-negative");
    if (!nonNegativeFinite(a.avgPowerKw) ||
        !finiteIn(a.hoursPerDay, 0.0, 24.0) ||
        !nonNegativeFinite(a.gridKgPerKwh) ||
        !finiteIn(a.gridDecarbonisation01PerYear, 0.0, 1.0))
        err("carbon.operation", "power/hours/grid inputs out of range");
    const double eolSum = a.eolReuse01 + a.eolRecycle01 + a.eolIncinerate01;
    if (!finiteIn(a.eolReuse01, 0.0, 1.0) ||
        !finiteIn(a.eolRecycle01, 0.0, 1.0) ||
        !finiteIn(a.eolIncinerate01, 0.0, 1.0) || eolSum > 1.0 + 1e-9)
        err("carbon.eol", "end-of-life shares must be fractions summing <= 1");
    if (!nonNegativeFinite(a.baselineAnnualKg) ||
        !nonNegativeFinite(a.viewersPerHour) ||
        !nonNegativeFinite(a.carbonBudgetKgPerM2Year))
        err("carbon.baseline", "baseline/viewers/budget must be non-negative");
    return issues;
}

CarbonPlan planCarbon(const std::vector<CarbonAsset>& assets) {
    CarbonPlan plan;
    if (assets.empty())
        addIssue(plan.issues, Severity::Error, "carbon.empty",
                 "no carbon assets supplied");
    double worstIntensity = -1e300;
    for (const auto& a : assets) {
        IssueList v = validateCarbonAsset(a);
        if (hasErrors(v)) {
            plan.issues.insert(plan.issues.end(), v.begin(), v.end());
            continue;
        }
        CarbonAssetPlan ap;
        ap.id = a.id;
        ap.totalMassKg = a.aluminiumKg + a.steelKg + a.copperKg + a.pcbKg +
                         a.plasticKg + a.glassKg + a.ledPackageKg;
        ap.embodiedKgValue =
            embodiedKg(a.aluminiumKg * (1.0 - a.aluminiumRecycledShare01),
                       CarbonMaterial::AluminiumPrimary) +
            embodiedKg(a.aluminiumKg * a.aluminiumRecycledShare01,
                       CarbonMaterial::AluminiumRecycled) +
            embodiedKg(a.steelKg, CarbonMaterial::Steel) +
            embodiedKg(a.copperKg, CarbonMaterial::Copper) +
            embodiedKg(a.pcbKg, CarbonMaterial::PcbFr4) +
            embodiedKg(a.plasticKg, CarbonMaterial::PlasticAbs) +
            embodiedKg(a.glassKg, CarbonMaterial::Glass) +
            embodiedKg(a.ledPackageKg, CarbonMaterial::LedPackage);
        ap.transportKgValue = transportKg(ap.totalMassKg,
                                          a.transportDistanceKm,
                                          a.transportMode);
        const double kwh = annualEnergyKwh(a.avgPowerKw, a.hoursPerDay);
        ap.operationalKgValue = lifetimeOperationalKg(
            kwh, a.gridKgPerKwh, a.gridDecarbonisation01PerYear, a.lifeYears);
        ap.eolKgValue = eolWeightedKg(ap.totalMassKg, a.eolReuse01,
                                      a.eolRecycle01, a.eolIncinerate01, 0.0);
        ap.totalKg = ap.embodiedKgValue + ap.transportKgValue +
                     ap.operationalKgValue + ap.eolKgValue;
        ap.operationalShare01 =
            ap.totalKg > 0.0 ? ap.operationalKgValue / ap.totalKg : 0.0;
        ap.intensityKgPerM2YearValue =
            intensityKgPerM2Year(ap.totalKg, a.areaM2, a.lifeYears);
        ap.gramsPerViewerHour = intensityGramsPerViewerHour(
            ap.totalKg, a.viewersPerHour,
            a.hoursPerDay * 365.0 * a.lifeYears);
        const double annualOps =
            a.lifeYears > 0.0 ? ap.operationalKgValue / a.lifeYears : 0.0;
        const double upfront = ap.embodiedKgValue + ap.transportKgValue +
                               ap.eolKgValue;
        ap.paybackYears =
            carbonPaybackYears(upfront, a.baselineAnnualKg - annualOps);

        ap.ok = true;
        if (a.transportMode == TransportMode::AirFreight)
            addIssue(plan.issues, Severity::Warning, "carbon.airFreight",
                     "air freight dominates transport carbon; sea/rail "
                     "usually cuts it by an order of magnitude",
                     a.id);
        if (1.0 - a.eolReuse01 - a.eolRecycle01 - a.eolIncinerate01 > 0.5)
            addIssue(plan.issues, Severity::Warning, "carbon.landfill",
                     "over half the mass ends in landfill by default; "
                     "plan reuse/recycling routes",
                     a.id);
        if (a.carbonBudgetKgPerM2Year > 0.0 &&
            ap.intensityKgPerM2YearValue > a.carbonBudgetKgPerM2Year) {
            ap.ok = false;
            addIssue(plan.issues, Severity::Error, "carbon.overBudget",
                     "whole-life intensity exceeds the carbon budget",
                     a.id);
        }
        if (ap.paybackYears && *ap.paybackYears > a.lifeYears)
            addIssue(plan.issues, Severity::Warning, "carbon.noPayback",
                     "carbon payback vs baseline exceeds asset life", a.id);
        if (!ap.paybackYears && a.baselineAnnualKg > 0.0)
            addIssue(plan.issues, Severity::Warning, "carbon.worseThanBaseline",
                     "operational carbon is not below the baseline, so "
                     "upfront carbon never pays back",
                     a.id);
        plan.totalKg += ap.totalKg;
        if (ap.intensityKgPerM2YearValue > worstIntensity) {
            worstIntensity = ap.intensityKgPerM2YearValue;
            plan.worstAssetId = a.id;
        }
        plan.assets.push_back(ap);
    }
    plan.ok = !plan.assets.empty() && !hasErrors(plan.issues);
    return plan;
}

std::string carbonCsv(const CarbonPlan& plan) {
    std::string out =
        "asset,ok,massKg,embodiedKg,transportKg,operationalKg,eolKg,"
        "totalKg,intensityKgPerM2Year,paybackYears\n";
    for (const auto& a : plan.assets)
        out += csvField(a.id) + "," + (a.ok ? "1" : "0") + "," +
               num(a.totalMassKg) + "," + num(a.embodiedKgValue) + "," +
               num(a.transportKgValue) + "," + num(a.operationalKgValue) +
               "," + num(a.eolKgValue) + "," + num(a.totalKg) + "," +
               num(a.intensityKgPerM2YearValue) + "," +
               (a.paybackYears ? num(*a.paybackYears) : std::string()) + "\n";
    return out;
}
std::string carbonJson(const CarbonPlan& plan) {
    std::string out = "{\"ok\":";
    out += plan.ok ? "true" : "false";
    out += ",\"worstAssetId\":\"" + jsonEscape(plan.worstAssetId) +
           "\",\"totalKg\":" + num(plan.totalKg) + ",\"assets\":[";
    bool first = true;
    for (const auto& a : plan.assets) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(a.id) + "\",\"ok\":" +
               (a.ok ? "true" : "false") + ",\"totalKg\":" + num(a.totalKg) +
               ",\"operationalShare01\":" + num(a.operationalShare01) + "}";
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
std::string carbonReportText(const CarbonPlan& plan) {
    std::string out = "LUMEN led17 whole-life carbon plan (demo)\n";
    for (const auto& a : plan.assets)
        out += a.id + ": total " + num(a.totalKg) + " kgCO2e (embodied " +
               num(a.embodiedKgValue) + ", transport " +
               num(a.transportKgValue) + ", operational " +
               num(a.operationalKgValue) + ", end-of-life " +
               num(a.eolKgValue) + "), intensity " +
               num(a.intensityKgPerM2YearValue) + " kgCO2e/m2/yr\n";
    out += std::string(kCaveat) + "\n";
    return out;
}
std::string explainCarbonAI(const CarbonPlan& plan) {
    std::string out =
        "Whole-life carbon splits into embodied, transport, operational "
        "(shrinking as the grid decarbonises) and end-of-life credits; "
        "for most walls operation dominates, so efficiency and hours "
        "matter more than freight unless it flies. ";
    if (!plan.worstAssetId.empty())
        out += "Asset " + plan.worstAssetId +
               " has the highest carbon intensity per m2-year. ";
    out += kCaveat;
    return out;
}

}  // namespace lumen::led17
