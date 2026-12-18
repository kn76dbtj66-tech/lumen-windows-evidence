// LUMEN led22 indoor-air planning. Demo only; not certification.
#include "lumen/led22/indoor_air.hpp"

namespace lumen::led22 {

std::optional<double> airChangesPerHour(double airflowM3H, double volumeM3) {
    if (!nonNegativeFinite(airflowM3H) || !positiveFinite(volumeM3))
        return std::nullopt;
    return airflowM3H / volumeM3;
}
std::optional<double> airflowForAchM3H(double ach, double volumeM3) {
    if (!nonNegativeFinite(ach) || !positiveFinite(volumeM3))
        return std::nullopt;
    return ach * volumeM3;
}
std::optional<double> effectiveAirflowM3H(double airflowM3H,
                                          double mixingFactor) {
    if (!nonNegativeFinite(airflowM3H) ||
        !finiteIn(mixingFactor, 0.0, 1.0) || mixingFactor <= 0.0)
        return std::nullopt;
    return airflowM3H * mixingFactor;
}

static bool validZone(double emissionMgH, double airflowM3H, double decayPerH,
                      double volumeM3) {
    return nonNegativeFinite(emissionMgH) && nonNegativeFinite(airflowM3H) &&
           nonNegativeFinite(decayPerH) && positiveFinite(volumeM3);
}
std::optional<double> steadyStateMgM3(double emissionMgH, double airflowM3H,
                                      double decayPerH, double volumeM3) {
    if (!validZone(emissionMgH, airflowM3H, decayPerH, volumeM3))
        return std::nullopt;
    const double sink = airflowM3H + decayPerH * volumeM3;
    if (sink <= 0.0) return std::nullopt;  // accumulates without bound
    return emissionMgH / sink;
}
std::optional<double> emissionForConcentrationMgH(double concMgM3,
                                                  double airflowM3H,
                                                  double decayPerH,
                                                  double volumeM3) {
    if (!nonNegativeFinite(concMgM3) ||
        !validZone(0.0, airflowM3H, decayPerH, volumeM3))
        return std::nullopt;
    return concMgM3 * (airflowM3H + decayPerH * volumeM3);
}
std::optional<double> airflowForConcentrationM3H(double emissionMgH,
                                                 double targetMgM3,
                                                 double decayPerH,
                                                 double volumeM3) {
    if (!validZone(emissionMgH, 0.0, decayPerH, volumeM3) ||
        !positiveFinite(targetMgM3))
        return std::nullopt;
    const double need = emissionMgH / targetMgM3 - decayPerH * volumeM3;
    return std::max(0.0, need);  // decay alone may already suffice
}
std::optional<double> concentrationAtTimeMgM3(double c0MgM3,
                                              double emissionMgH,
                                              double airflowM3H,
                                              double decayPerH,
                                              double volumeM3,
                                              double elapsedH) {
    if (!nonNegativeFinite(c0MgM3) || !nonNegativeFinite(elapsedH))
        return std::nullopt;
    const auto css =
        steadyStateMgM3(emissionMgH, airflowM3H, decayPerH, volumeM3);
    if (!css) return std::nullopt;
    const double rate = airflowM3H / volumeM3 + decayPerH;
    return *css + (c0MgM3 - *css) * std::exp(-rate * elapsedH);
}
std::optional<double> purgeTimeH(double c0MgM3, double targetMgM3, double ach,
                                 double decayPerH) {
    if (!nonNegativeFinite(c0MgM3) || !positiveFinite(targetMgM3) ||
        !nonNegativeFinite(ach) || !nonNegativeFinite(decayPerH))
        return std::nullopt;
    if (c0MgM3 <= targetMgM3) return 0.0;
    const double rate = ach + decayPerH;
    if (rate <= 0.0) return std::nullopt;  // never purges
    return std::log(c0MgM3 / targetMgM3) / rate;
}

std::optional<double> emissionAtDayMgH(double e0MgH, double decayPerDay,
                                       double day) {
    if (!nonNegativeFinite(e0MgH) || !nonNegativeFinite(decayPerDay) ||
        !nonNegativeFinite(day))
        return std::nullopt;
    return e0MgH * std::exp(-decayPerDay * day);
}
std::optional<double> emissionHalfLifeDays(double decayPerDay) {
    if (!positiveFinite(decayPerDay)) return std::nullopt;
    return std::log(2.0) / decayPerDay;
}
std::optional<double> daysToEmissionFraction(double fraction,
                                             double decayPerDay) {
    if (!finiteIn(fraction, 0.0, 1.0) || fraction <= 0.0 ||
        fraction >= 1.0 || !positiveFinite(decayPerDay))
        return std::nullopt;
    return -std::log(fraction) / decayPerDay;
}
std::optional<double> totalEmissionMgH(
    const std::vector<double>& sourcesMgH) {
    double sum = 0.0;
    for (double e : sourcesMgH) {
        if (!nonNegativeFinite(e)) return std::nullopt;
        sum += e;
    }
    return sum;
}

std::optional<double> steadyCo2Ppm(double outdoorPpm, double generationLs,
                                   double airflowLs) {
    if (!positiveFinite(outdoorPpm) || !nonNegativeFinite(generationLs) ||
        !positiveFinite(airflowLs))
        return std::nullopt;
    return outdoorPpm + generationLs / airflowLs * 1e6;
}
std::optional<double> airflowForCo2Ls(double outdoorPpm, double targetPpm,
                                      double generationLs) {
    if (!positiveFinite(outdoorPpm) || !positiveFinite(targetPpm) ||
        !nonNegativeFinite(generationLs) || targetPpm <= outdoorPpm)
        return std::nullopt;  // unreachable target
    return generationLs / (targetPpm - outdoorPpm) * 1e6;
}
std::optional<int> maxOccupantsForCo2(double outdoorPpm, double targetPpm,
                                     double perPersonLs, double airflowLs) {
    if (!positiveFinite(outdoorPpm) || !positiveFinite(targetPpm) ||
        !positiveFinite(perPersonLs) || !positiveFinite(airflowLs) ||
        targetPpm <= outdoorPpm)
        return std::nullopt;
    const double gen = (targetPpm - outdoorPpm) / 1e6 * airflowLs;
    return static_cast<int>(std::floor(gen / perPersonLs));
}

double molarVolumeL(double tempC, double pressureKpa) {
    if (!finiteIn(tempC, -50.0, 80.0) || !positiveFinite(pressureKpa))
        return 0.0;
    return 8.314462618 * (tempC + 273.15) / pressureKpa;  // L/mol
}
double ppmToMgM3(double ppm, double molarMassG, double tempC,
                 double pressureKpa) {
    const double vm = molarVolumeL(tempC, pressureKpa);
    if (!nonNegativeFinite(ppm) || !positiveFinite(molarMassG) || vm <= 0.0)
        return 0.0;
    return ppm * molarMassG / vm;
}
double mgM3ToPpm(double mgM3, double molarMassG, double tempC,
                 double pressureKpa) {
    const double vm = molarVolumeL(tempC, pressureKpa);
    if (!nonNegativeFinite(mgM3) || !positiveFinite(molarMassG) || vm <= 0.0)
        return 0.0;
    return mgM3 * vm / molarMassG;
}

const char* toString(Pollutant p) {
    switch (p) {
        case Pollutant::Formaldehyde: return "formaldehyde";
        case Pollutant::Tvoc: return "tvoc";
        case Pollutant::CarbonDioxide: return "carbon-dioxide";
    }
    return "tvoc";
}
std::optional<Pollutant> parsePollutant(const std::string& s) {
    if (s == "formaldehyde") return Pollutant::Formaldehyde;
    if (s == "tvoc") return Pollutant::Tvoc;
    if (s == "carbon-dioxide" || s == "co2") return Pollutant::CarbonDioxide;
    return std::nullopt;
}
double illustrativeLimit(Pollutant p) {
    switch (p) {
        case Pollutant::Formaldehyde: return 0.1;    // mg/m3 planning
        case Pollutant::Tvoc: return 0.5;            // mg/m3 planning
        case Pollutant::CarbonDioxide: return 1000.0;  // ppm planning
    }
    return 0.0;
}

const char* toString(AirVerdict v) {
    switch (v) {
        case AirVerdict::Indeterminate: return "indeterminate";
        case AirVerdict::WithinPlanningLimits: return "within-planning-limits";
        case AirVerdict::VentilationRequired: return "ventilation-required";
        case AirVerdict::ExceedsPlanningLimits: return "exceeds-planning-limits";
    }
    return "indeterminate";
}
int airVerdictRank(AirVerdict v) {
    switch (v) {
        case AirVerdict::WithinPlanningLimits: return 0;
        case AirVerdict::VentilationRequired: return 1;
        case AirVerdict::ExceedsPlanningLimits: return 2;
        case AirVerdict::Indeterminate: return 3;  // unknown is worst
    }
    return 3;
}

AirReport assessIndoorAir(const AirInput& in) {
    AirReport r;
    r.id = in.id;
    auto missing = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
    };
    if (!in.volumeM3 || !positiveFinite(*in.volumeM3))
        missing("air.unknown-volume", "room volume unknown");
    if (!in.airflowM3H || !nonNegativeFinite(*in.airflowM3H))
        missing("air.unknown-airflow", "ventilation airflow unknown");
    if (in.mixingFactor &&
        (!finiteIn(*in.mixingFactor, 0.0, 1.0) || *in.mixingFactor <= 0.0))
        missing("air.invalid-mixing", "mixing factor invalid");
    if (!in.emissionMgH || !nonNegativeFinite(*in.emissionMgH))
        missing("air.unknown-emission", "VOC emission rate unknown");
    if (!in.decayPerH || !nonNegativeFinite(*in.decayPerH))
        missing("air.unknown-decay", "decay/deposition rate unknown");
    if (!in.vocLimitMgM3 || !positiveFinite(*in.vocLimitMgM3))
        missing("air.unknown-voc-limit", "VOC planning limit unknown");
    if (!in.outdoorCo2Ppm || !positiveFinite(*in.outdoorCo2Ppm))
        missing("air.unknown-outdoor-co2", "outdoor CO2 unknown");
    if (!in.occupants || *in.occupants < 0)
        missing("air.unknown-occupants", "occupant count unknown");
    if (!in.co2PerPersonLs || !positiveFinite(*in.co2PerPersonLs))
        missing("air.unknown-co2-generation", "CO2 generation unknown");
    if (!in.co2LimitPpm || !positiveFinite(*in.co2LimitPpm) ||
        (in.outdoorCo2Ppm && *in.co2LimitPpm <= *in.outdoorCo2Ppm))
        missing("air.unknown-co2-limit", "CO2 limit unknown/unreachable");
    if (hasErrors(r.issues)) return r;  // Indeterminate, never clean

    const double qEff = *in.airflowM3H * in.mixingFactor.value_or(1.0);
    r.ach = airChangesPerHour(qEff, *in.volumeM3);
    r.vocMgM3 =
        steadyStateMgM3(*in.emissionMgH, qEff, *in.decayPerH, *in.volumeM3);
    const double genLs = *in.occupants * *in.co2PerPersonLs;
    // Zero airflow with occupants: CO2 unbounded, not "fine".
    r.co2Ppm = qEff > 0.0
                   ? steadyCo2Ppm(*in.outdoorCo2Ppm, genLs, qEff / 3.6)
                   : std::nullopt;
    const auto needVoc = airflowForConcentrationM3H(
        *in.emissionMgH, *in.vocLimitMgM3, *in.decayPerH, *in.volumeM3);
    const auto needCo2Ls =
        airflowForCo2Ls(*in.outdoorCo2Ppm, *in.co2LimitPpm, genLs);
    if (needVoc && needCo2Ls)
        r.requiredAirflowM3H =
            std::max(*needVoc, *needCo2Ls * 3.6) /
            in.mixingFactor.value_or(1.0);

    if (!r.vocMgM3 || (genLs > 0.0 && !r.co2Ppm)) {
        addIssue(r.issues, Severity::Warning, "air.unbounded",
                 "no ventilation/decay sink: concentration unbounded",
                 in.id);
        r.verdict = AirVerdict::ExceedsPlanningLimits;
        return r;
    }
    const double vocRatio = *r.vocMgM3 / *in.vocLimitMgM3;
    const double co2Ratio =
        r.co2Ppm ? *r.co2Ppm / *in.co2LimitPpm : 0.0;
    const double worst = std::max(vocRatio, co2Ratio);
    if (worst >= 2.0) {
        r.verdict = AirVerdict::ExceedsPlanningLimits;
        addIssue(r.issues, Severity::Warning, "air.far-over-limit",
                 "concentration at least twice a planning limit", in.id);
    } else if (worst > 1.0) {
        r.verdict = AirVerdict::VentilationRequired;
        addIssue(r.issues, Severity::Warning, "air.over-limit",
                 "more ventilation required by planning model", in.id);
    } else {
        r.verdict = AirVerdict::WithinPlanningLimits;
    }
    return r;
}
std::vector<AirReport> assessIndoorAirBatch(
    const std::vector<AirInput>& ins) {
    std::vector<AirReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessIndoorAir(in));
    return out;
}
std::optional<AirVerdict> worstAirVerdict(const std::vector<AirReport>& rs) {
    if (rs.empty()) return std::nullopt;
    AirVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (airVerdictRank(r.verdict) > airVerdictRank(worst))
            worst = r.verdict;
    return worst;
}
static std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
std::string airReportJson(const AirReport& r) {
    std::string s = "{\"id\":\"" + jsonEscape(r.id) + "\",\"verdict\":\"" +
                    toString(r.verdict) + "\"";
    s += ",\"ach\":" + optNum(r.ach);
    s += ",\"vocMgM3\":" + optNum(r.vocMgM3);
    s += ",\"co2Ppm\":" + optNum(r.co2Ppm);
    s += ",\"requiredAirflowM3H\":" + optNum(r.requiredAirflowM3H);
    s += ",\"issues\":" + std::to_string(r.issues.size()) + "}";
    return s;
}
std::string airReportsCsv(const std::vector<AirReport>& rs) {
    std::string s =
        "id,verdict,ach,vocMgM3,co2Ppm,requiredAirflowM3H,issues\n";
    for (const auto& r : rs) {
        s += csvField(r.id) + "," + toString(r.verdict) + "," +
             (r.ach ? num(*r.ach) : "") + "," +
             (r.vocMgM3 ? num(*r.vocMgM3) : "") + "," +
             (r.co2Ppm ? num(*r.co2Ppm) : "") + "," +
             (r.requiredAirflowM3H ? num(*r.requiredAirflowM3H) : "") + "," +
             std::to_string(r.issues.size()) + "\n";
    }
    return s;
}

}  // namespace lumen::led22
