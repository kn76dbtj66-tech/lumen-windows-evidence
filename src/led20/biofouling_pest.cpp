// LUMEN led20 biofouling/pest implementation. Planning/preview
// only: no output; unknown species/conditions are errors, never
// within limits; nothing here certifies biological or pest state.
#include "lumen/led20/biofouling_pest.hpp"

namespace lumen::led20 {

double logisticCoverage01(double days, double rate, double midpoint,
                          double capacity) {
    if (!nonNegativeFinite(days) || !positiveFinite(rate) ||
        !std::isfinite(midpoint) || !finiteIn(capacity, 0.0, 1.0) ||
        capacity == 0.0)
        return 0.0;
    return capacity / (1.0 + std::exp(-rate * (days - midpoint)));
}
std::optional<double> daysForCoverage(double coverage, double rate,
                                      double midpoint, double capacity) {
    if (!positiveFinite(rate) || !std::isfinite(midpoint) ||
        !finiteIn(capacity, 0.0, 1.0) || capacity == 0.0 ||
        !finiteIn(coverage, 0.0, capacity) || coverage == 0.0 ||
        coverage == capacity)
        return std::nullopt;
    return midpoint + std::log(coverage / (capacity - coverage)) / rate;
}
double peakGrowthRatePerDay(double rate, double capacity) {
    if (!positiveFinite(rate) || !finiteIn(capacity, 0.0, 1.0) ||
        capacity == 0.0)
        return 0.0;
    return rate * capacity / 4.0;
}
std::optional<double> doublingTimeDays(double rate) {
    if (!positiveFinite(rate)) return std::nullopt;
    return std::log(2.0) / rate;
}
std::optional<double> equivalentAgeDays(double residual, double rate,
                                        double midpoint, double capacity) {
    return daysForCoverage(residual, rate, midpoint, capacity);
}

double mouldTemperatureFactor01(double t, double tMin, double tOpt,
                                double tMax) {
    if (!std::isfinite(t) || !std::isfinite(tMin) || !std::isfinite(tOpt) ||
        !std::isfinite(tMax) || !(tMin < tOpt && tOpt < tMax))
        return 0.0;
    if (t <= tMin || t >= tMax) return 0.0;
    if (t < tOpt) return (t - tMin) / (tOpt - tMin);
    return (tMax - t) / (tMax - tOpt);
}
double mouldRhFactor01(double rh, double critical, double power) {
    if (!finiteIn(rh, 0.0, 1.0) || !finiteIn(critical, 0.0, 1.0) ||
        critical == 1.0 || !positiveFinite(power) || rh <= critical)
        return 0.0;
    return std::pow((rh - critical) / (1.0 - critical), power);
}
double mouldGrowthMmPerDay(double t, double rh, double base, double tMin,
                           double tOpt, double tMax, double critical,
                           double power) {
    if (!positiveFinite(base)) return 0.0;
    return base * mouldTemperatureFactor01(t, tMin, tOpt, tMax) *
           mouldRhFactor01(rh, critical, power);
}
std::optional<double> daysForColonyMm(double size, double rate) {
    if (!positiveFinite(size) || !positiveFinite(rate)) return std::nullopt;
    return size / rate;
}
std::optional<double> rhForMouldRate01(double target, double t, double base,
                                       double tMin, double tOpt, double tMax,
                                       double critical, double power) {
    if (!nonNegativeFinite(target) || !positiveFinite(base) ||
        !finiteIn(critical, 0.0, 1.0) || critical == 1.0 ||
        !positiveFinite(power))
        return std::nullopt;
    const double tf = mouldTemperatureFactor01(t, tMin, tOpt, tMax);
    if (tf <= 0.0) return std::nullopt;  // no growth at any RH: unknown
    const double need = target / (base * tf);  // required RH factor
    if (need > 1.0) return std::nullopt;       // unreachable even saturated
    return critical + (1.0 - critical) * std::pow(need, 1.0 / power);
}

const char* toString(PestKind p) {
    switch (p) {
        case PestKind::Midge: return "midge";
        case PestKind::Mosquito: return "mosquito";
        case PestKind::Wasp: return "wasp";
        case PestKind::Rodent: return "rodent";
        case PestKind::Bird: return "bird";
        case PestKind::Unknown: return "unknown";
    }
    return "unknown";
}
std::optional<PestKind> parsePestKind(const std::string& s) {
    if (s == "midge") return PestKind::Midge;
    if (s == "mosquito") return PestKind::Mosquito;
    if (s == "wasp") return PestKind::Wasp;
    if (s == "rodent") return PestKind::Rodent;
    if (s == "bird") return PestKind::Bird;
    return std::nullopt;  // unknown never maps to an excludable kind
}
std::optional<double> pestBodyWidthMm(PestKind p) {
    switch (p) {
        case PestKind::Midge: return 0.8;
        case PestKind::Mosquito: return 1.2;
        case PestKind::Wasp: return 4.0;
        case PestKind::Rodent: return 12.0;
        case PestKind::Bird: return 25.0;
        case PestKind::Unknown: return std::nullopt;
    }
    return std::nullopt;
}

double meshApertureMm(double pitch, double wire) {
    if (!positiveFinite(pitch) || !nonNegativeFinite(wire) || wire >= pitch)
        return 0.0;
    return pitch - wire;
}
double meshOpenArea01(double pitch, double wire) {
    const double ap = meshApertureMm(pitch, wire);
    if (ap <= 0.0) return 0.0;
    const double r = ap / pitch;
    return r * r;
}
std::optional<double> exclusionMargin(double body, double aperture) {
    if (!positiveFinite(body) || !positiveFinite(aperture))
        return std::nullopt;
    return body / aperture;
}
std::optional<double> maxPitchForExclusionMm(double body, double wire) {
    if (!positiveFinite(body) || !nonNegativeFinite(wire))
        return std::nullopt;
    return body + wire;
}
double meshAirflowFactor01(double openArea) {
    if (!finiteIn(openArea, 0.0, 1.0)) return 0.0;
    return std::pow(openArea, 1.5);
}

double perchCoverage01(double width, double spacing) {
    if (!positiveFinite(width) || !positiveFinite(spacing)) return 0.0;
    return clamp01(width / spacing);
}
std::optional<std::int64_t> deterrentUnits(double length, double spacing) {
    if (!positiveFinite(length) || !positiveFinite(spacing))
        return std::nullopt;
    return static_cast<std::int64_t>(std::ceil(length / spacing));
}
std::optional<double> spacingForCoverageM(double width, double coverage) {
    if (!positiveFinite(width) || !finiteIn(coverage, 0.0, 1.0) ||
        coverage == 0.0)
        return std::nullopt;
    return width / coverage;
}
double guanoAcidLoadMolM2Yr(double deposition, double acidContent) {
    if (!nonNegativeFinite(deposition) || !nonNegativeFinite(acidContent))
        return 0.0;
    return deposition * acidContent;
}
std::optional<double> neutraliserDoseGM2(double acidLoad, double molarMass,
                                         double equivalents) {
    if (!nonNegativeFinite(acidLoad) || !positiveFinite(molarMass) ||
        !positiveFinite(equivalents))
        return std::nullopt;
    return acidLoad / equivalents * molarMass;
}
std::optional<double> runoffPh(double acidLoad, double rainMm) {
    // rainMm over 1 m2 = rainMm litres; concentration mol/L.
    if (!positiveFinite(acidLoad) || !positiveFinite(rainMm))
        return std::nullopt;
    return -std::log10(acidLoad / rainMm);
}

double vegetationHeightM(double initial, double growth, double years,
                         double maxH) {
    if (!nonNegativeFinite(initial) || !nonNegativeFinite(growth) ||
        !nonNegativeFinite(years) || !positiveFinite(maxH))
        return 0.0;
    return std::min(maxH, initial + growth * years);
}
std::optional<double> yearsToVegetationHeight(double target, double initial,
                                              double growth, double maxH) {
    if (!positiveFinite(target) || !nonNegativeFinite(initial) ||
        !nonNegativeFinite(growth) || !positiveFinite(maxH))
        return std::nullopt;
    if (initial >= target) return 0.0;
    if (growth <= 0.0 || maxH < target) return std::nullopt;  // never
    return (target - initial) / growth;
}
double shadowLengthM(double height, double elevationDeg) {
    if (!positiveFinite(height) || !finiteIn(elevationDeg, 0.0, 90.0) ||
        elevationDeg == 0.0 || elevationDeg == 90.0)
        return 0.0;  // sun down (undefined) or overhead (no shadow)
    return height / std::tan(degToRad(elevationDeg));
}
double wallShadedFraction01(double vegH, double distance, double elevDeg,
                            double bottom, double top) {
    if (!nonNegativeFinite(vegH) || !nonNegativeFinite(distance) ||
        !finiteIn(elevDeg, 0.0, 90.0) || elevDeg == 0.0 ||
        !std::isfinite(bottom) || !std::isfinite(top) || top <= bottom)
        return 0.0;
    const double shadowTop =
        vegH - distance * std::tan(degToRad(elevDeg));
    return clamp01((shadowTop - bottom) / (top - bottom));
}
std::optional<double> clearanceDistanceM(double vegH, double elevDeg,
                                         double bottom) {
    if (!nonNegativeFinite(vegH) || !finiteIn(elevDeg, 0.0, 90.0) ||
        elevDeg == 0.0 || elevDeg == 90.0 || !std::isfinite(bottom))
        return std::nullopt;
    if (vegH <= bottom) return 0.0;
    return (vegH - bottom) / std::tan(degToRad(elevDeg));
}
std::optional<double> trimIntervalYears(double limit, double postTrim,
                                        double growth) {
    if (!positiveFinite(limit) || !nonNegativeFinite(postTrim) ||
        postTrim >= limit || !positiveFinite(growth))
        return std::nullopt;
    return (limit - postTrim) / growth;
}

IssueList validateBioExposure(const BioExposure& e) {
    IssueList issues;
    if (e.id.empty())
        addIssue(issues, Severity::Error, "bio.id", "exposure id is empty");
    if (!e.algaeRatePerDay || !e.temperatureC || !e.relativeHumidity01 ||
        e.pest == PestKind::Unknown)
        addIssue(issues, Severity::Error, "bio.unknown",
                 "algae rate, temperature, RH or pest kind unknown; "
                 "entry excluded, never treated as within limits", e.id);
    else if (!positiveFinite(*e.algaeRatePerDay) ||
             !std::isfinite(*e.temperatureC) ||
             !finiteIn(*e.relativeHumidity01, 0.0, 1.0))
        addIssue(issues, Severity::Error, "bio.conditions",
                 "algae/temperature/RH values invalid", e.id);
    if (!std::isfinite(e.algaeMidpointDays) ||
        !finiteIn(e.algaeCarryingCapacity01, 0.0, 1.0) ||
        e.algaeCarryingCapacity01 == 0.0 ||
        !finiteIn(e.coverageLimit01, 0.0, 1.0) || e.coverageLimit01 == 0.0 ||
        !positiveFinite(e.mouldBaseRateMmPerDay) ||
        !nonNegativeFinite(e.mouldLimitMmPerDay))
        addIssue(issues, Severity::Error, "bio.growth",
                 "coverage/mould values invalid", e.id);
    if (meshApertureMm(e.meshPitchMm, e.meshWireMm) <= 0.0 ||
        !positiveFinite(e.perchLengthM) ||
        !positiveFinite(e.deterrentWidthM) ||
        !positiveFinite(e.deterrentSpacingM) ||
        !nonNegativeFinite(e.guanoDepositionKgM2Yr) ||
        !nonNegativeFinite(e.guanoAcidMolPerKg))
        addIssue(issues, Severity::Error, "bio.pest",
                 "mesh/perch/guano values invalid", e.id);
    if (!nonNegativeFinite(e.vegetationInitialM) ||
        !nonNegativeFinite(e.vegetationGrowthMPerYear) ||
        !positiveFinite(e.vegetationMaxM) ||
        !nonNegativeFinite(e.vegetationDistanceM) ||
        !finiteIn(e.sunElevationDeg, 0.0, 90.0) || e.sunElevationDeg == 0.0 ||
        !std::isfinite(e.wallBottomM) || !std::isfinite(e.wallTopM) ||
        e.wallTopM <= e.wallBottomM || !positiveFinite(e.horizonYears) ||
        !finiteIn(e.shadedLimit01, 0.0, 1.0))
        addIssue(issues, Severity::Error, "bio.vegetation",
                 "vegetation/wall/horizon values invalid", e.id);
    return issues;
}

BioPlan planBio(const std::vector<BioExposure>& exposures) {
    BioPlan plan;
    if (exposures.empty())
        addIssue(plan.issues, Severity::Error, "bio.empty",
                 "no bio exposures supplied");
    for (const auto& e : exposures) {
        IssueList v = validateBioExposure(e);
        plan.issues.insert(plan.issues.end(), v.begin(), v.end());
        if (hasErrors(v)) continue;
        BioExposurePlan p;
        p.id = e.id;
        p.daysToCoverageLimit = daysForCoverage(
            e.coverageLimit01, *e.algaeRatePerDay, e.algaeMidpointDays,
            e.algaeCarryingCapacity01);
        p.coverageAtHorizon01 = logisticCoverage01(
            e.horizonYears * 365.0, *e.algaeRatePerDay, e.algaeMidpointDays,
            e.algaeCarryingCapacity01);
        p.mouldRateMmPerDay = mouldGrowthMmPerDay(
            *e.temperatureC, *e.relativeHumidity01, e.mouldBaseRateMmPerDay);
        p.rhForMouldLimit01 = rhForMouldRate01(
            e.mouldLimitMmPerDay, *e.temperatureC, e.mouldBaseRateMmPerDay);
        p.meshApertureMm = meshApertureMm(e.meshPitchMm, e.meshWireMm);
        if (auto body = pestBodyWidthMm(e.pest))
            p.exclusionMargin = exclusionMargin(*body, p.meshApertureMm);
        p.meshOpenArea01 = meshOpenArea01(e.meshPitchMm, e.meshWireMm);
        p.perchCoverage01 =
            perchCoverage01(e.deterrentWidthM, e.deterrentSpacingM);
        p.guanoAcidLoadMolM2Yr = guanoAcidLoadMolM2Yr(
            e.guanoDepositionKgM2Yr, e.guanoAcidMolPerKg);
        p.vegetationHeightAtHorizonM = vegetationHeightM(
            e.vegetationInitialM, e.vegetationGrowthMPerYear, e.horizonYears,
            e.vegetationMaxM);
        p.shadedFractionAtHorizon01 = wallShadedFraction01(
            p.vegetationHeightAtHorizonM, e.vegetationDistanceM,
            e.sunElevationDeg, e.wallBottomM, e.wallTopM);
        // Height at which shaded fraction hits the caller limit:
        // shadowTop = bottom + limit*(top-bottom);
        // vegH = shadowTop + distance*tan(elev).
        const double vegForLimit =
            e.wallBottomM + e.shadedLimit01 * (e.wallTopM - e.wallBottomM) +
            e.vegetationDistanceM * std::tan(degToRad(e.sunElevationDeg));
        p.yearsToShadeLimit = yearsToVegetationHeight(
            vegForLimit, e.vegetationInitialM, e.vegetationGrowthMPerYear,
            e.vegetationMaxM);
        p.ok = true;
        if (p.coverageAtHorizon01 > e.coverageLimit01) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "bio.coverageOverLimit",
                     "algae coverage at horizon exceeds caller limit", e.id);
        }
        if (p.mouldRateMmPerDay > e.mouldLimitMmPerDay) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "bio.mouldOverLimit",
                     "mould growth rate exceeds caller limit", e.id);
        }
        if (!p.exclusionMargin || *p.exclusionMargin <= 1.0) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "bio.pestNotExcluded",
                     "mesh aperture does not exclude the named pest", e.id);
        }
        if (p.shadedFractionAtHorizon01 > e.shadedLimit01) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "bio.shadeOverLimit",
                     "vegetation shading at horizon exceeds caller limit",
                     e.id);
        }
        if (plan.worstExposureId.empty() ||
            p.coverageAtHorizon01 > plan.maxCoverageAtHorizon01) {
            plan.worstExposureId = p.id;
            plan.maxCoverageAtHorizon01 = p.coverageAtHorizon01;
        }
        plan.exposures.push_back(std::move(p));
    }
    plan.ok = !plan.exposures.empty() && !hasErrors(plan.issues);
    for (const auto& p : plan.exposures) plan.ok = plan.ok && p.ok;
    return plan;
}

std::string bioCsv(const BioPlan& plan) {
    std::string out =
        "exposure,ok,daysToCoverageLimit,coverageAtHorizon01,"
        "mouldRateMmPerDay,meshApertureMm,exclusionMargin,perchCoverage01,"
        "guanoAcidLoadMolM2Yr,shadedFractionAtHorizon01\n";
    for (const auto& p : plan.exposures)
        out += csvField(p.id) + "," + (p.ok ? "1" : "0") + "," +
               (p.daysToCoverageLimit ? num(*p.daysToCoverageLimit) : "") +
               "," + num(p.coverageAtHorizon01) + "," +
               num(p.mouldRateMmPerDay) + "," + num(p.meshApertureMm) + "," +
               (p.exclusionMargin ? num(*p.exclusionMargin) : "") + "," +
               num(p.perchCoverage01) + "," + num(p.guanoAcidLoadMolM2Yr) +
               "," + num(p.shadedFractionAtHorizon01) + "\n";
    return out;
}
std::string bioJson(const BioPlan& plan) {
    std::string out = "{\"ok\":" + std::string(plan.ok ? "true" : "false") +
                      ",\"worstExposureId\":\"" +
                      jsonEscape(plan.worstExposureId) +
                      "\",\"maxCoverageAtHorizon01\":" +
                      num(plan.maxCoverageAtHorizon01) + ",\"exposures\":[";
    bool first = true;
    for (const auto& p : plan.exposures) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(p.id) + "\",\"ok\":" +
               (p.ok ? "true" : "false") +
               ",\"coverageAtHorizon01\":" + num(p.coverageAtHorizon01) +
               ",\"mouldRateMmPerDay\":" + num(p.mouldRateMmPerDay) + "}";
    }
    out += "],\"issues\":[";
    first = true;
    for (const auto& i : plan.issues) {
        if (!first) out += ",";
        first = false;
        out += "{\"severity\":\"" + std::string(toString(i.severity)) +
               "\",\"code\":\"" + jsonEscape(i.code) + "\",\"subjectId\":\"" +
               jsonEscape(i.subjectId) + "\"}";
    }
    out += "]}\n";
    return out;
}
std::string bioReportText(const BioPlan& plan) {
    std::string out = "LED biofouling/pest plan (planning estimate only, "
                      "not a biological or pest-control certification)\n";
    for (const auto& p : plan.exposures)
        out += p.id + ": coverage at horizon " +
               num(p.coverageAtHorizon01) + ", mould " +
               num(p.mouldRateMmPerDay) + " mm/day, shaded " +
               num(p.shadedFractionAtHorizon01) +
               (p.ok ? "" : " [over caller limit]") + "\n";
    if (plan.exposures.empty()) out += "no valid exposures\n";
    return out;
}
std::string explainBioAI(const BioPlan& plan) {
    return "Algae coverage follows a logistic curve toward its carrying "
           "capacity, mould rate scales with a triangular temperature "
           "response and RH above a critical threshold, mesh exclusion "
           "compares aperture with body width, and vegetation shading is "
           "shadow geometry at the wall. Worst exposure: " +
           (plan.worstExposureId.empty() ? std::string("none")
                                         : plan.worstExposureId) +
           ". Planning estimate only; unknown species or conditions are "
           "excluded and never treated as within limits.";
}

}  // namespace lumen::led20
