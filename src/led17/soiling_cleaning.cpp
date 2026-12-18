// LUMEN led17 soiling/cleaning implementation. Planning only, demo
// mode: no output paths, no crew scheduling, no brightness control.
#include "lumen/led17/soiling_cleaning.hpp"

#include <cmath>

namespace lumen::led17 {
namespace {
bool validCurve(double maxLoss01, double massScale) {
    return finiteIn(maxLoss01, 1e-12, 1.0) && positiveFinite(massScale);
}
const char* kCaveat =
    "Planning estimate only: deposition rates are illustrative and "
    "site-specific (measure before committing a cleaning contract); "
    "not a maintenance certification.";
}  // namespace

const char* toString(SoilingEnvironment e) {
    switch (e) {
        case SoilingEnvironment::IndoorClean: return "indoor-clean";
        case SoilingEnvironment::IndoorPublic: return "indoor-public";
        case SoilingEnvironment::Urban: return "urban";
        case SoilingEnvironment::Industrial: return "industrial";
        case SoilingEnvironment::CoastalSalt: return "coastal-salt";
        case SoilingEnvironment::DesertDust: return "desert-dust";
    }
    return "urban";
}
std::optional<SoilingEnvironment> parseSoilingEnvironment(const std::string& s) {
    for (auto e : {SoilingEnvironment::IndoorClean,
                   SoilingEnvironment::IndoorPublic, SoilingEnvironment::Urban,
                   SoilingEnvironment::Industrial,
                   SoilingEnvironment::CoastalSalt,
                   SoilingEnvironment::DesertDust})
        if (s == toString(e)) return e;
    return std::nullopt;
}
double depositionRateGPerM2Day(SoilingEnvironment e) {
    switch (e) {
        case SoilingEnvironment::IndoorClean: return 0.002;
        case SoilingEnvironment::IndoorPublic: return 0.010;
        case SoilingEnvironment::Urban: return 0.050;
        case SoilingEnvironment::Industrial: return 0.200;
        case SoilingEnvironment::CoastalSalt: return 0.080;
        case SoilingEnvironment::DesertDust: return 0.500;
    }
    return 0.050;
}

double depositedMassGPerM2(double rate, double days) {
    if (!nonNegativeFinite(rate) || !nonNegativeFinite(days)) return 0.0;
    return rate * days;
}
double soilingLoss01(double mass, double maxLoss01, double massScale) {
    if (!nonNegativeFinite(mass) || !validCurve(maxLoss01, massScale))
        return 0.0;
    return maxLoss01 * (1.0 - std::exp(-mass / massScale));
}
double soilingLossAfterDays01(double rate, double days, double maxLoss01,
                              double massScale) {
    if (!nonNegativeFinite(rate) || !nonNegativeFinite(days)) return 0.0;
    return soilingLoss01(rate * days, maxLoss01, massScale);
}
std::optional<double> daysToLoss01(double rate, double targetLoss01,
                                   double maxLoss01, double massScale) {
    if (!positiveFinite(rate) || !validCurve(maxLoss01, massScale) ||
        !positiveFinite(targetLoss01) || targetLoss01 >= maxLoss01)
        return std::nullopt;
    return -massScale * std::log(1.0 - targetLoss01 / maxLoss01) / rate;
}
double meanLoss01(double rate, double intervalDays, double maxLoss01,
                  double massScale) {
    if (!nonNegativeFinite(rate) || !positiveFinite(intervalDays) ||
        !validCurve(maxLoss01, massScale))
        return 0.0;
    if (rate == 0.0) return 0.0;
    // Integral of maxLoss*(1-exp(-r t/s)) dt over [0,T], divided by T.
    const double x = rate * intervalDays / massScale;
    return maxLoss01 * (1.0 - (1.0 - std::exp(-x)) / x);
}

double retainedLuminanceCdM2(double clean, double loss01) {
    if (!nonNegativeFinite(clean) || !finiteIn(loss01, 0.0, 1.0)) return 0.0;
    return clean * (1.0 - loss01);
}
std::optional<double> requiredCleanLuminanceCdM2(double target, double loss01) {
    if (!nonNegativeFinite(target) || !finiteIn(loss01, 0.0, 1.0) ||
        loss01 >= 1.0)
        return std::nullopt;
    return target / (1.0 - loss01);
}
std::optional<double> compensationPowerFraction(double loss01) {
    if (!finiteIn(loss01, 0.0, 1.0) || loss01 >= 1.0) return std::nullopt;
    return loss01 / (1.0 - loss01);
}

double rainWashFraction01(double rainMm, double tiltFromVerticalDeg) {
    if (!nonNegativeFinite(rainMm) ||
        !finiteIn(tiltFromVerticalDeg, 0.0, 90.0))
        return 0.0;
    const double exposure =
        0.3 + 0.7 * std::sin(degToRad(tiltFromVerticalDeg));
    return clamp01((1.0 - std::exp(-rainMm / 8.0)) * exposure);
}
double massAfterRainGPerM2(double mass, double rainMm, double tiltDeg) {
    if (!nonNegativeFinite(mass) || !nonNegativeFinite(rainMm) ||
        !finiteIn(tiltDeg, 0.0, 90.0))
        return 0.0;
    return mass * (1.0 - rainWashFraction01(rainMm, tiltDeg));
}

double cleaningWaterLitres(double areaM2, double litresPerM2) {
    if (!nonNegativeFinite(areaM2) || !nonNegativeFinite(litresPerM2))
        return 0.0;
    return areaM2 * litresPerM2;
}
double cleaningTimeHours(double areaM2, double ratePerPerson, int crewSize) {
    if (!nonNegativeFinite(areaM2) || !positiveFinite(ratePerPerson) ||
        crewSize <= 0)
        return 0.0;
    return areaM2 / (ratePerPerson * static_cast<double>(crewSize));
}
double cleaningCost(double fixed, double areaM2, double costPerM2,
                    double crewHours, double hourlyRate) {
    if (!nonNegativeFinite(fixed) || !nonNegativeFinite(areaM2) ||
        !nonNegativeFinite(costPerM2) || !nonNegativeFinite(crewHours) ||
        !nonNegativeFinite(hourlyRate))
        return 0.0;
    return fixed + areaM2 * costPerM2 + crewHours * hourlyRate;
}

std::optional<double> optimalIntervalDays(double cleanCostValue,
                                          double penaltyPerDayFullLoss,
                                          double lossRatePerDay) {
    if (!positiveFinite(cleanCostValue) ||
        !positiveFinite(penaltyPerDayFullLoss) ||
        !positiveFinite(lossRatePerDay))
        return std::nullopt;
    return std::sqrt(2.0 * cleanCostValue /
                     (penaltyPerDayFullLoss * lossRatePerDay));
}
double earlyLossRatePerDay(double rate, double maxLoss01, double massScale) {
    if (!nonNegativeFinite(rate) || !validCurve(maxLoss01, massScale))
        return 0.0;
    return maxLoss01 * rate / massScale;
}
double annualCostAtInterval(double cleanCostValue, double penalty,
                            double lossRatePerDay, double intervalDays) {
    if (!nonNegativeFinite(cleanCostValue) || !nonNegativeFinite(penalty) ||
        !nonNegativeFinite(lossRatePerDay) || !positiveFinite(intervalDays))
        return 0.0;
    return 365.0 * (cleanCostValue / intervalDays +
                    penalty * lossRatePerDay * intervalDays / 2.0);
}
double cleansPerYear(double intervalDays) {
    if (!positiveFinite(intervalDays)) return 0.0;
    return 365.0 / intervalDays;
}

double coatingWear01(int cleans, double wearPerClean01) {
    if (cleans < 0 || !finiteIn(wearPerClean01, 0.0, 1.0)) return 0.0;
    return 1.0 - std::pow(1.0 - wearPerClean01, static_cast<double>(cleans));
}
std::optional<int> cleansToWearLimit(double wearPerClean01, double limit01) {
    if (!finiteIn(wearPerClean01, 0.0, 1.0) || wearPerClean01 <= 0.0 ||
        !finiteIn(limit01, 0.0, 1.0) || limit01 <= 0.0 || limit01 >= 1.0)
        return std::nullopt;
    if (wearPerClean01 >= 1.0) return 1;
    const double n = std::log(1.0 - limit01) / std::log(1.0 - wearPerClean01);
    return static_cast<int>(std::ceil(n - 1e-12));
}

IssueList validateSoilingZone(const SoilingZone& z) {
    IssueList issues;
    auto err = [&](const char* code, const char* msg) {
        addIssue(issues, Severity::Error, code, msg, z.id);
    };
    if (z.id.empty()) err("soil.id", "zone id is empty");
    if (!positiveFinite(z.areaM2)) err("soil.area", "area must be positive");
    if (std::isfinite(z.customRateGPerM2Day) && z.customRateGPerM2Day < -1.0)
        err("soil.rate", "custom rate must be -1 (use environment) or >= 0");
    if (!validCurve(z.maxLoss01, z.massScaleGPerM2))
        err("soil.curve", "maxLoss in (0,1] and massScale > 0 required");
    if (!positiveFinite(z.cleanLuminanceCdM2) ||
        !nonNegativeFinite(z.minLuminanceCdM2) ||
        z.minLuminanceCdM2 >= z.cleanLuminanceCdM2)
        err("soil.luminance", "need 0 <= min luminance < clean luminance");
    if (!positiveFinite(z.plannedIntervalDays))
        err("soil.interval", "planned interval must be positive");
    if (!nonNegativeFinite(z.cleanFixedCost) ||
        !nonNegativeFinite(z.cleanCostPerM2) ||
        !nonNegativeFinite(z.waterLitresPerM2) ||
        !nonNegativeFinite(z.penaltyPerDayFullLoss))
        err("soil.cost", "costs/water/penalty must be non-negative");
    if (!finiteIn(z.wearPerClean01, 0.0, 1.0) ||
        !finiteIn(z.wearLimit01, 0.0, 1.0) || z.wearLimit01 <= 0.0)
        err("soil.wear", "wear values must be fractions, limit > 0");
    if (!positiveFinite(z.horizonYears))
        err("soil.horizon", "horizon must be positive");
    return issues;
}

SoilingPlan planSoiling(const std::vector<SoilingZone>& zones) {
    SoilingPlan plan;
    if (zones.empty())
        addIssue(plan.issues, Severity::Error, "soil.empty",
                 "no soiling zones supplied");
    double worstDays = 1e300;
    for (const auto& z : zones) {
        IssueList v = validateSoilingZone(z);
        if (hasErrors(v)) {
            plan.issues.insert(plan.issues.end(), v.begin(), v.end());
            continue;
        }
        SoilingZonePlan zp;
        zp.id = z.id;
        zp.rateGPerM2Day = z.customRateGPerM2Day >= 0.0
                               ? z.customRateGPerM2Day
                               : depositionRateGPerM2Day(z.environment);
        zp.lossAtPlanned01 = soilingLossAfterDays01(
            zp.rateGPerM2Day, z.plannedIntervalDays, z.maxLoss01,
            z.massScaleGPerM2);
        zp.meanLossPlanned01 = meanLoss01(zp.rateGPerM2Day,
                                          z.plannedIntervalDays, z.maxLoss01,
                                          z.massScaleGPerM2);
        zp.retainedAtPlannedCdM2 =
            retainedLuminanceCdM2(z.cleanLuminanceCdM2, zp.lossAtPlanned01);
        const double lossBudget =
            1.0 - z.minLuminanceCdM2 / z.cleanLuminanceCdM2;
        zp.daysToMinLuminance = daysToLoss01(zp.rateGPerM2Day, lossBudget,
                                             z.maxLoss01, z.massScaleGPerM2);
        zp.costPerClean = cleaningCost(z.cleanFixedCost, z.areaM2,
                                       z.cleanCostPerM2, 0.0, 0.0);
        const double a = earlyLossRatePerDay(zp.rateGPerM2Day, z.maxLoss01,
                                             z.massScaleGPerM2);
        zp.optimalIntervalDaysValue =
            optimalIntervalDays(zp.costPerClean, z.penaltyPerDayFullLoss, a);
        double recommended = z.plannedIntervalDays;
        if (zp.optimalIntervalDaysValue)
            recommended = *zp.optimalIntervalDaysValue;
        if (zp.daysToMinLuminance)
            recommended = std::min(recommended, *zp.daysToMinLuminance);
        zp.recommendedIntervalDays = recommended;
        zp.annualCostPlanned = annualCostAtInterval(
            zp.costPerClean, z.penaltyPerDayFullLoss, a,
            z.plannedIntervalDays);
        zp.annualCostRecommended = annualCostAtInterval(
            zp.costPerClean, z.penaltyPerDayFullLoss, a, recommended);
        zp.annualWaterLitres =
            cleaningWaterLitres(z.areaM2, z.waterLitresPerM2) *
            cleansPerYear(recommended);
        zp.cleansToWearLimitValue =
            cleansToWearLimit(z.wearPerClean01, z.wearLimit01);
        const int horizonCleans = static_cast<int>(
            std::round(cleansPerYear(recommended) * z.horizonYears));
        zp.wearOverHorizon01 = coatingWear01(horizonCleans, z.wearPerClean01);

        zp.ok = true;
        if (zp.retainedAtPlannedCdM2 < z.minLuminanceCdM2) {
            zp.ok = false;
            addIssue(plan.issues, Severity::Error, "soil.belowMin",
                     "retained luminance at planned interval is below the "
                     "minimum; shorten the interval",
                     z.id);
        }
        if (recommended < 14.0)
            addIssue(plan.issues, Severity::Warning, "soil.frequent",
                     "recommended cleaning interval under two weeks; "
                     "consider anti-soiling coating or relocation",
                     z.id);
        if (zp.wearOverHorizon01 > z.wearLimit01)
            addIssue(plan.issues, Severity::Warning, "soil.wearHigh",
                     "coating wear over the horizon exceeds the limit at "
                     "the recommended interval",
                     z.id);
        if (z.environment == SoilingEnvironment::CoastalSalt &&
            z.customRateGPerM2Day < 0.0)
            addIssue(plan.issues, Severity::Info, "soil.salt",
                     "coastal salt film is hygroscopic; pair cleaning with "
                     "corrosion inspection (led15)",
                     z.id);
        plan.totalAnnualCostRecommended += zp.annualCostRecommended;
        plan.totalAnnualWaterLitres += zp.annualWaterLitres;
        const double daysKey = zp.daysToMinLuminance.value_or(1e299);
        if (daysKey < worstDays) {
            worstDays = daysKey;
            plan.worstZoneId = z.id;
        }
        plan.zones.push_back(zp);
    }
    plan.ok = !plan.zones.empty() && !hasErrors(plan.issues);
    return plan;
}

std::string soilingCsv(const SoilingPlan& plan) {
    std::string out =
        "zone,ok,rateGPerM2Day,lossAtPlanned01,retainedCdM2,"
        "daysToMin,optimalDays,recommendedDays,annualCost,annualWaterL\n";
    for (const auto& z : plan.zones) {
        out += csvField(z.id) + "," + (z.ok ? "1" : "0") + "," +
               num(z.rateGPerM2Day) + "," + num(z.lossAtPlanned01) + "," +
               num(z.retainedAtPlannedCdM2) + "," +
               (z.daysToMinLuminance ? num(*z.daysToMinLuminance)
                                     : std::string()) +
               "," +
               (z.optimalIntervalDaysValue
                    ? num(*z.optimalIntervalDaysValue)
                    : std::string()) +
               "," + num(z.recommendedIntervalDays) + "," +
               num(z.annualCostRecommended) + "," +
               num(z.annualWaterLitres) + "\n";
    }
    return out;
}
std::string soilingJson(const SoilingPlan& plan) {
    std::string out = "{\"ok\":";
    out += plan.ok ? "true" : "false";
    out += ",\"worstZoneId\":\"" + jsonEscape(plan.worstZoneId) +
           "\",\"totalAnnualCostRecommended\":" +
           num(plan.totalAnnualCostRecommended) +
           ",\"totalAnnualWaterLitres\":" + num(plan.totalAnnualWaterLitres) +
           ",\"zones\":[";
    bool first = true;
    for (const auto& z : plan.zones) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(z.id) + "\",\"ok\":" +
               (z.ok ? "true" : "false") +
               ",\"lossAtPlanned01\":" + num(z.lossAtPlanned01) +
               ",\"recommendedIntervalDays\":" +
               num(z.recommendedIntervalDays) + "}";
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
std::string soilingReportText(const SoilingPlan& plan) {
    std::string out = "LUMEN led17 soiling/cleaning plan (demo)\n";
    for (const auto& z : plan.zones)
        out += z.id + ": loss at planned interval " +
               num(z.lossAtPlanned01 * 100.0) + "%, recommended every " +
               num(z.recommendedIntervalDays) + " days, annual cost " +
               num(z.annualCostRecommended) + ", water " +
               num(z.annualWaterLitres) + " L/yr\n";
    out += std::string(kCaveat) + "\n";
    return out;
}
std::string explainSoilingAI(const SoilingPlan& plan) {
    std::string out =
        "Soiling dims the wall along a saturating curve; the recommended "
        "interval balances cleaning cost against the value of lost "
        "brightness and never lets luminance fall below the minimum. ";
    if (!plan.worstZoneId.empty())
        out += "Zone " + plan.worstZoneId +
               " reaches its luminance floor soonest, so it drives the "
               "cleaning schedule. ";
    out += kCaveat;
    return out;
}

}  // namespace lumen::led17
