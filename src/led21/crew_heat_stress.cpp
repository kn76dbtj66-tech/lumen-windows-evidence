// LUMEN led21 crew heat-stress planning. Demo only; not health advice.
#include "lumen/led21/crew_heat_stress.hpp"

namespace lumen::led21 {

static bool plausibleTemp(double t) { return finiteIn(t, -60.0, 80.0); }
// Effective WBGT adds a clothing adjustment (up to +11C) on top of a
// plausible WBGT, so it legitimately exceeds 80C; downstream models
// must accept that range (and answer stop-work), not nullopt.
static bool plausibleEffectiveTemp(double t) {
    return finiteIn(t, -60.0, 120.0);
}

std::optional<double> wbgtOutdoorC(double tnwb, double tg, double tdb) {
    if (!plausibleTemp(tnwb) || !plausibleTemp(tg) || !plausibleTemp(tdb))
        return std::nullopt;
    return 0.7 * tnwb + 0.2 * tg + 0.1 * tdb;
}
std::optional<double> wbgtIndoorC(double tnwb, double tg) {
    if (!plausibleTemp(tnwb) || !plausibleTemp(tg)) return std::nullopt;
    return 0.7 * tnwb + 0.3 * tg;
}
std::optional<double> dryBulbForWbgtOutdoorC(double target, double tnwb,
                                             double tg) {
    if (!plausibleTemp(target) || !plausibleTemp(tnwb) || !plausibleTemp(tg))
        return std::nullopt;
    const double dry = (target - 0.7 * tnwb - 0.2 * tg) / 0.1;
    if (!plausibleTemp(dry)) return std::nullopt;  // no physical solution
    return dry;
}
std::optional<double> wetBulbStullC(double t, double rh) {
    if (!plausibleTemp(t) || !finiteIn(rh, 5.0, 99.0)) return std::nullopt;
    // Stull 2011, angles in radians as published.
    return t * std::atan(0.151977 * std::sqrt(rh + 8.313659)) +
           std::atan(t + rh) - std::atan(rh - 1.676331) +
           0.00391838 * std::pow(rh, 1.5) * std::atan(0.023101 * rh) -
           4.686035;
}

std::optional<double> heatIndexC(double tC, double rh) {
    if (!plausibleTemp(tC) || !finiteIn(rh, 0.0, 100.0)) return std::nullopt;
    const double t = tC * 9.0 / 5.0 + 32.0;  // Rothfusz works in degF
    if (t < 80.0) return std::nullopt;       // regression not valid
    double hi = -42.379 + 2.04901523 * t + 10.14333127 * rh -
                0.22475541 * t * rh - 0.00683783 * t * t -
                0.05481717 * rh * rh + 0.00122874 * t * t * rh +
                0.00085282 * t * rh * rh - 0.00000199 * t * t * rh * rh;
    if (rh < 13.0 && t >= 80.0 && t <= 112.0)
        hi -= ((13.0 - rh) / 4.0) *
              std::sqrt((17.0 - std::abs(t - 95.0)) / 17.0);
    else if (rh > 85.0 && t >= 80.0 && t <= 87.0)
        hi += ((rh - 85.0) / 10.0) * ((87.0 - t) / 5.0);
    return (hi - 32.0) * 5.0 / 9.0;
}
double vapourPressureHpa(double tC, double rh) {
    if (!plausibleTemp(tC) || !finiteIn(rh, 0.0, 100.0)) return 0.0;
    return rh / 100.0 * 6.105 * std::exp(17.27 * tC / (237.7 + tC));
}
std::optional<double> apparentTemperatureC(double tC, double rh, double wind) {
    if (!plausibleTemp(tC) || !finiteIn(rh, 0.0, 100.0) ||
        !nonNegativeFinite(wind))
        return std::nullopt;
    return tC + 0.33 * vapourPressureHpa(tC, rh) - 0.70 * wind - 4.0;
}

const char* toString(MetabolicClass m) {
    switch (m) {
        case MetabolicClass::Rest: return "rest";
        case MetabolicClass::Light: return "light";
        case MetabolicClass::Moderate: return "moderate";
        case MetabolicClass::Heavy: return "heavy";
        case MetabolicClass::VeryHeavy: return "very-heavy";
    }
    return "rest";
}
std::optional<MetabolicClass> parseMetabolicClass(const std::string& s) {
    if (s == "rest") return MetabolicClass::Rest;
    if (s == "light") return MetabolicClass::Light;
    if (s == "moderate") return MetabolicClass::Moderate;
    if (s == "heavy") return MetabolicClass::Heavy;
    if (s == "very-heavy" || s == "veryheavy") return MetabolicClass::VeryHeavy;
    return std::nullopt;  // unknown workload never assumed light
}
double metabolicRateW(MetabolicClass m) {
    switch (m) {
        case MetabolicClass::Rest: return 115.0;
        case MetabolicClass::Light: return 180.0;
        case MetabolicClass::Moderate: return 300.0;
        case MetabolicClass::Heavy: return 415.0;
        case MetabolicClass::VeryHeavy: return 520.0;
    }
    return 0.0;
}
double continuousWbgtLimitC(MetabolicClass m) {
    switch (m) {
        case MetabolicClass::Rest: return 33.0;
        case MetabolicClass::Light: return 30.0;
        case MetabolicClass::Moderate: return 28.0;
        case MetabolicClass::Heavy: return 26.0;
        case MetabolicClass::VeryHeavy: return 25.0;
    }
    return 0.0;
}

const char* toString(Clothing c) {
    switch (c) {
        case Clothing::Normal: return "normal";
        case Clothing::DoubleLayer: return "double-layer";
        case Clothing::Coveralls: return "coveralls";
        case Clothing::ImpermeableSuit: return "impermeable-suit";
    }
    return "normal";
}
std::optional<Clothing> parseClothing(const std::string& s) {
    if (s == "normal") return Clothing::Normal;
    if (s == "double-layer") return Clothing::DoubleLayer;
    if (s == "coveralls") return Clothing::Coveralls;
    if (s == "impermeable-suit" || s == "impermeable")
        return Clothing::ImpermeableSuit;
    return std::nullopt;  // unknown clothing never assumed normal
}
double clothingAdjustmentC(Clothing c) {
    switch (c) {
        case Clothing::Normal: return 0.0;
        case Clothing::DoubleLayer: return 3.0;
        case Clothing::Coveralls: return 3.5;
        case Clothing::ImpermeableSuit: return 11.0;
    }
    return 0.0;
}
double effectiveWbgtC(double wbgt, Clothing c) {
    if (!plausibleTemp(wbgt)) return 0.0;
    return wbgt + clothingAdjustmentC(c);
}

std::optional<double> workFraction(double effWbgt, MetabolicClass m) {
    if (!plausibleEffectiveTemp(effWbgt)) return std::nullopt;
    const double limit = continuousWbgtLimitC(m);
    if (effWbgt <= limit) return 1.0;
    return clamp01(1.0 - (effWbgt - limit) / 6.0);
}
std::optional<double> restMinutesPerHour(double effWbgt, MetabolicClass m) {
    const auto f = workFraction(effWbgt, m);
    if (!f) return std::nullopt;
    return (1.0 - *f) * 60.0;
}
std::optional<double> maxEffectiveWbgtForWorkFraction(double fraction,
                                                      MetabolicClass m) {
    if (!finiteIn(fraction, 0.0, 1.0)) return std::nullopt;
    return continuousWbgtLimitC(m) + 6.0 * (1.0 - fraction);
}
std::optional<double> productiveMinutes(double effWbgt, MetabolicClass m,
                                        double shiftHours) {
    const auto f = workFraction(effWbgt, m);
    if (!f || !positiveFinite(shiftHours) || shiftHours > 24.0)
        return std::nullopt;
    return *f * shiftHours * 60.0;
}

std::optional<double> sweatRateLPerH(double effWbgt, MetabolicClass m) {
    if (!plausibleEffectiveTemp(effWbgt)) return std::nullopt;
    const double rate = 0.15 + metabolicRateW(m) / 600.0 +
                        0.03 * std::max(0.0, effWbgt - 25.0);
    return clampd(rate, 0.2, 1.8);
}
std::optional<double> plannedIntakeLPerH(double effWbgt, MetabolicClass m) {
    const auto s = sweatRateLPerH(effWbgt, m);
    if (!s) return std::nullopt;
    return std::min(*s, 1.0);
}
std::optional<double> fluidDeficitL(double effWbgt, MetabolicClass m,
                                    double shiftHours) {
    const auto s = sweatRateLPerH(effWbgt, m);
    const auto intake = plannedIntakeLPerH(effWbgt, m);
    if (!s || !intake || !positiveFinite(shiftHours) || shiftHours > 24.0)
        return std::nullopt;
    return std::max(0.0, *s - *intake) * shiftHours;
}
double sodiumLossMg(double sweatLitres, double mgPerLitre) {
    if (!nonNegativeFinite(sweatLitres) || !positiveFinite(mgPerLitre))
        return 0.0;
    return sweatLitres * mgPerLitre;
}

std::optional<double> acclimatisationExposurePercent(int day,
                                                     bool returningCrew) {
    if (day < 1) return std::nullopt;
    if (returningCrew) {
        if (day == 1) return 50.0;
        if (day == 2) return 60.0;
        if (day == 3) return 80.0;
        return 100.0;
    }
    return std::min(100.0, 20.0 * day);
}
int daysToFullExposure(bool returningCrew) { return returningCrew ? 4 : 5; }

const char* toString(HeatVerdict v) {
    switch (v) {
        case HeatVerdict::Indeterminate: return "indeterminate";
        case HeatVerdict::WithinPlanningLimits: return "within-planning-limits";
        case HeatVerdict::WorkRestRequired: return "work-rest-required";
        case HeatVerdict::StopWorkPlanning: return "stop-work-planning";
    }
    return "indeterminate";
}
int heatVerdictRank(HeatVerdict v) {
    switch (v) {
        case HeatVerdict::WithinPlanningLimits: return 0;
        case HeatVerdict::WorkRestRequired: return 1;
        case HeatVerdict::StopWorkPlanning: return 2;
        case HeatVerdict::Indeterminate: return 3;  // unknown is worst
    }
    return 3;
}

HeatReport assessHeatStress(const HeatInput& in) {
    HeatReport r;
    r.id = in.id;
    auto missing = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
    };
    if (!in.naturalWetBulbC || !plausibleTemp(*in.naturalWetBulbC))
        missing("heat.unknown-wet-bulb", "natural wet-bulb unknown");
    if (!in.globeC || !plausibleTemp(*in.globeC))
        missing("heat.unknown-globe", "globe temperature unknown");
    if (in.outdoor && (!in.dryBulbC || !plausibleTemp(*in.dryBulbC)))
        missing("heat.unknown-dry-bulb",
                "dry-bulb unknown for outdoor WBGT");
    if (!in.metabolic ||
        static_cast<int>(*in.metabolic) <
            static_cast<int>(MetabolicClass::Rest) ||
        static_cast<int>(*in.metabolic) >
            static_cast<int>(MetabolicClass::VeryHeavy))
        missing("heat.unknown-workload", "metabolic class unknown");
    if (!in.clothing ||
        static_cast<int>(*in.clothing) < static_cast<int>(Clothing::Normal) ||
        static_cast<int>(*in.clothing) >
            static_cast<int>(Clothing::ImpermeableSuit))
        missing("heat.unknown-clothing", "clothing unknown");
    if (in.shiftHours && (!positiveFinite(*in.shiftHours) ||
                          *in.shiftHours > 24.0))
        missing("heat.invalid-shift", "shift length invalid");
    if (hasErrors(r.issues)) return r;  // Indeterminate, never safe

    r.wbgtC = in.outdoor
                  ? wbgtOutdoorC(*in.naturalWetBulbC, *in.globeC, *in.dryBulbC)
                  : wbgtIndoorC(*in.naturalWetBulbC, *in.globeC);
    r.effectiveWbgtC = effectiveWbgtC(*r.wbgtC, *in.clothing);
    r.workFraction = workFraction(*r.effectiveWbgtC, *in.metabolic);
    r.restMinutesPerHour = restMinutesPerHour(*r.effectiveWbgtC, *in.metabolic);
    r.sweatRateLPerH = sweatRateLPerH(*r.effectiveWbgtC, *in.metabolic);
    if (in.shiftHours)
        r.fluidDeficitL =
            fluidDeficitL(*r.effectiveWbgtC, *in.metabolic, *in.shiftHours);
    if (!r.wbgtC || !r.effectiveWbgtC || !r.workFraction ||
        !r.restMinutesPerHour || !r.sweatRateLPerH) {
        addIssue(r.issues, Severity::Error, "heat.nonfinite-result",
                 "computed heat values unknown; indeterminate", in.id);
        return r;  // Indeterminate, never safe
    }

    if (*r.workFraction <= 0.0) {
        r.verdict = HeatVerdict::StopWorkPlanning;
        addIssue(r.issues, Severity::Warning, "heat.stop-work",
                 "effective WBGT at/above planning stop-work point", in.id);
    } else if (*r.workFraction < 1.0) {
        r.verdict = HeatVerdict::WorkRestRequired;
        addIssue(r.issues, Severity::Warning, "heat.work-rest",
                 "work/rest allocation required by planning model", in.id);
    } else {
        r.verdict = HeatVerdict::WithinPlanningLimits;
    }
    return r;
}
std::vector<HeatReport> assessHeatStressBatch(
    const std::vector<HeatInput>& ins) {
    std::vector<HeatReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessHeatStress(in));
    return out;
}
std::optional<HeatVerdict> worstHeatVerdict(const std::vector<HeatReport>& rs) {
    if (rs.empty()) return std::nullopt;
    HeatVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (heatVerdictRank(r.verdict) > heatVerdictRank(worst))
            worst = r.verdict;
    return worst;
}
static std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
std::string heatReportJson(const HeatReport& r) {
    std::string s = "{\"id\":\"" + jsonEscape(r.id) + "\",\"verdict\":\"" +
                    toString(r.verdict) + "\"";
    s += ",\"wbgtC\":" + optNum(r.wbgtC);
    s += ",\"effectiveWbgtC\":" + optNum(r.effectiveWbgtC);
    s += ",\"workFraction\":" + optNum(r.workFraction);
    s += ",\"restMinutesPerHour\":" + optNum(r.restMinutesPerHour);
    s += ",\"fluidDeficitL\":" + optNum(r.fluidDeficitL);
    s += ",\"issues\":" + std::to_string(r.issues.size()) + "}";
    return s;
}
std::string heatReportsCsv(const std::vector<HeatReport>& rs) {
    std::string s = "id,verdict,wbgtC,effectiveWbgtC,workFraction,"
                    "restMinutesPerHour,issues\n";
    for (const auto& r : rs) {
        s += csvField(r.id) + "," + toString(r.verdict) + "," +
             (r.wbgtC ? num(*r.wbgtC) : "") + "," +
             (r.effectiveWbgtC ? num(*r.effectiveWbgtC) : "") + "," +
             (r.workFraction ? num(*r.workFraction) : "") + "," +
             (r.restMinutesPerHour ? num(*r.restMinutesPerHour) : "") + "," +
             std::to_string(r.issues.size()) + "\n";
    }
    return s;
}

}  // namespace lumen::led21
