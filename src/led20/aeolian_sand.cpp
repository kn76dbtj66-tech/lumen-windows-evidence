// LUMEN led20 aeolian sand implementation. Planning/preview only:
// no output of any kind; unknown inputs are errors, never within
// limits; nothing here certifies a face, coating or site.
#include "lumen/led20/aeolian_sand.hpp"

namespace lumen::led20 {

double thresholdFrictionVelocityMs(double d, double rhoP, double rhoA,
                                   double a) {
    if (!positiveFinite(d) || !positiveFinite(rhoP) ||
        !positiveFinite(rhoA) || !positiveFinite(a) || rhoP <= rhoA)
        return 0.0;
    return a * std::sqrt(((rhoP - rhoA) / rhoA) * kGravity * d);
}
double frictionVelocityMs(double u, double z, double z0, double kappa) {
    if (!nonNegativeFinite(u) || !positiveFinite(z) ||
        !positiveFinite(z0) || !positiveFinite(kappa) || z <= z0)
        return 0.0;
    return kappa * u / std::log(z / z0);
}
double windSpeedForFrictionVelocityMs(double ustar, double z, double z0,
                                      double kappa) {
    if (!nonNegativeFinite(ustar) || !positiveFinite(z) ||
        !positiveFinite(z0) || !positiveFinite(kappa) || z <= z0)
        return 0.0;
    return ustar * std::log(z / z0) / kappa;
}
double windSpeedAtHeightMs(double u, double fromZ, double toZ, double z0) {
    if (!nonNegativeFinite(u) || !positiveFinite(fromZ) ||
        !positiveFinite(toZ) || !positiveFinite(z0) || fromZ <= z0 ||
        toZ <= z0)
        return 0.0;
    return u * std::log(toZ / z0) / std::log(fromZ / z0);
}
double mobilityRatio(double ustar, double threshold) {
    if (!nonNegativeFinite(ustar) || !positiveFinite(threshold)) return 0.0;
    return ustar / threshold;
}

const char* toString(GrainClass g) {
    switch (g) {
        case GrainClass::Dust: return "dust";
        case GrainClass::FineSand: return "fine-sand";
        case GrainClass::MediumSand: return "medium-sand";
        case GrainClass::CoarseSand: return "coarse-sand";
        case GrainClass::Granule: return "granule";
    }
    return "dust";
}
std::optional<GrainClass> parseGrainClass(const std::string& s) {
    if (s == "dust") return GrainClass::Dust;
    if (s == "fine-sand") return GrainClass::FineSand;
    if (s == "medium-sand") return GrainClass::MediumSand;
    if (s == "coarse-sand") return GrainClass::CoarseSand;
    if (s == "granule") return GrainClass::Granule;
    return std::nullopt;  // unknown: never mapped to a class
}
std::optional<GrainClass> classifyGrain(double mm) {
    if (!positiveFinite(mm)) return std::nullopt;
    if (mm < 0.0625) return GrainClass::Dust;
    if (mm < 0.25) return GrainClass::FineSand;
    if (mm < 0.5) return GrainClass::MediumSand;
    if (mm < 2.0) return GrainClass::CoarseSand;
    return GrainClass::Granule;
}

double saltationFluxKgPerMPerS(double ustar, double threshold, double rhoA,
                               double c) {
    if (!positiveFinite(ustar) || !positiveFinite(threshold) ||
        !positiveFinite(rhoA) || !positiveFinite(c) || ustar <= threshold)
        return 0.0;
    const double r = threshold / ustar;
    return c * (rhoA / kGravity) * ustar * ustar * ustar * (1.0 - r * r);
}
double grainMassKg(double d, double rhoP) {
    if (!positiveFinite(d) || !positiveFinite(rhoP)) return 0.0;
    return rhoP * kPi / 6.0 * d * d * d;
}
double grainKineticEnergyJ(double d, double v, double rhoP) {
    if (!nonNegativeFinite(v)) return 0.0;
    return 0.5 * grainMassKg(d, rhoP) * v * v;
}
double impactSpeedMs(double wind, double fraction) {
    if (!nonNegativeFinite(wind) || !finiteIn(fraction, 0.0, 1.0))
        return 0.0;
    return wind * fraction;
}
double kineticEnergyFluxWm2(double massFlux, double v) {
    if (!nonNegativeFinite(massFlux) || !nonNegativeFinite(v)) return 0.0;
    return 0.5 * massFlux * v * v;
}

double erosionRateUmPerHour(double massFlux, double v, double k,
                            double exponent) {
    if (!nonNegativeFinite(massFlux) || !nonNegativeFinite(v) ||
        !positiveFinite(k) || !finiteIn(exponent, 0.0, 5.0) || exponent == 0.0)
        return 0.0;
    return k * massFlux * std::pow(v, exponent);
}
double wearDepthUm(double rate, double hours) {
    if (!nonNegativeFinite(rate) || !nonNegativeFinite(hours)) return 0.0;
    return rate * hours;
}
std::optional<double> stormHoursForWearUm(double budget, double rate) {
    if (!positiveFinite(budget) || !positiveFinite(rate)) return std::nullopt;
    return budget / rate;
}
std::optional<double> massFluxForWearBudget(double budget, double hours,
                                            double v, double k,
                                            double exponent) {
    if (!positiveFinite(budget) || !positiveFinite(hours) ||
        !positiveFinite(v) || !positiveFinite(k) ||
        !finiteIn(exponent, 0.0, 5.0) || exponent == 0.0)
        return std::nullopt;
    return budget / (hours * k * std::pow(v, exponent));
}
double remainingCoatingUm(double coating, double wear) {
    if (!positiveFinite(coating) || !nonNegativeFinite(wear)) return 0.0;
    return std::max(0.0, coating - wear);
}
double coatingConsumed01(double coating, double wear) {
    if (!positiveFinite(coating) || !nonNegativeFinite(wear)) return 0.0;
    return clamp01(wear / coating);
}

double stokesSettlingVelocityMs(double d, double rhoP, double rhoA,
                                double mu) {
    if (!positiveFinite(d) || !positiveFinite(rhoP) ||
        !positiveFinite(rhoA) || !positiveFinite(mu) || rhoP <= rhoA)
        return 0.0;
    return (rhoP - rhoA) * kGravity * d * d / (18.0 * mu);
}
double particleReynolds(double d, double v, double rhoA, double mu) {
    if (!positiveFinite(d) || !nonNegativeFinite(v) ||
        !positiveFinite(rhoA) || !positiveFinite(mu))
        return 0.0;
    return rhoA * v * d / mu;
}
std::optional<double> fallTimeS(double height, double settling,
                                double downward) {
    if (!positiveFinite(height) || !std::isfinite(settling) ||
        !std::isfinite(downward) || settling + downward <= 0.0)
        return std::nullopt;
    return height / (settling + downward);
}
double driftDistanceM(double wind, double fallTime) {
    if (!nonNegativeFinite(wind) || !nonNegativeFinite(fallTime)) return 0.0;
    return wind * fallTime;
}

double visibilityM(double beta) {
    if (!positiveFinite(beta)) return 0.0;
    return 3.912 / beta;
}
std::optional<double> extinctionForVisibilityPerM(double vis) {
    if (!positiveFinite(vis)) return std::nullopt;
    return 3.912 / vis;
}
double extinctionFromPmPerM(double concUg, double eff) {
    if (!nonNegativeFinite(concUg) || !positiveFinite(eff)) return 0.0;
    return concUg * 1e-6 * eff;
}
double pathTransmittance01(double beta, double path) {
    if (!nonNegativeFinite(beta) || !nonNegativeFinite(path)) return 0.0;
    return std::exp(-beta * path);
}
std::optional<double> pathForContrastM(double beta, double contrast) {
    if (!positiveFinite(beta) || !finiteIn(contrast, 0.0, 1.0) ||
        contrast == 0.0 || contrast == 1.0)
        return std::nullopt;
    return -std::log(contrast) / beta;
}

IssueList validateSandExposure(const SandExposure& e) {
    IssueList issues;
    if (e.id.empty())
        addIssue(issues, Severity::Error, "sand.id", "exposure id is empty");
    if (!e.windSpeedMs || !e.grainDiameterMm || !e.faceMassFluxKgM2PerS)
        addIssue(issues, Severity::Error, "sand.unknown",
                 "wind, grain size or face mass flux unknown; entry "
                 "excluded, never treated as within limits", e.id);
    else if (!nonNegativeFinite(*e.windSpeedMs) ||
             !positiveFinite(*e.grainDiameterMm) ||
             !nonNegativeFinite(*e.faceMassFluxKgM2PerS))
        addIssue(issues, Severity::Error, "sand.storm",
                 "wind/grain/flux values invalid", e.id);
    if (!positiveFinite(e.referenceHeightM) ||
        !positiveFinite(e.roughnessLengthM) ||
        e.referenceHeightM <= e.roughnessLengthM ||
        !positiveFinite(e.particleDensityKgM3) ||
        !positiveFinite(e.airDensityKgM3) ||
        e.particleDensityKgM3 <= e.airDensityKgM3)
        addIssue(issues, Severity::Error, "sand.site",
                 "height/roughness/density values invalid", e.id);
    if (!finiteIn(e.impactSpeedFraction01, 0.0, 1.0) ||
        !positiveFinite(e.materialK) ||
        !finiteIn(e.velocityExponent, 0.0, 5.0) || e.velocityExponent == 0.0 ||
        !positiveFinite(e.coatingUm) ||
        !nonNegativeFinite(e.stormHoursPerYear) ||
        !positiveFinite(e.horizonYears) || !positiveFinite(e.wearLimitUm))
        addIssue(issues, Severity::Error, "sand.material",
                 "impact/material/coating/horizon values invalid", e.id);
    if (!nonNegativeFinite(e.pmConcentrationUgM3) ||
        !positiveFinite(e.massExtinctionEfficiencyM2PerG) ||
        !positiveFinite(e.visibilityLimitM))
        addIssue(issues, Severity::Error, "sand.visibility",
                 "PM/extinction/visibility-limit values invalid", e.id);
    return issues;
}

SandPlan planSand(const std::vector<SandExposure>& exposures) {
    SandPlan plan;
    if (exposures.empty())
        addIssue(plan.issues, Severity::Error, "sand.empty",
                 "no sand exposures supplied");
    for (const auto& e : exposures) {
        IssueList v = validateSandExposure(e);
        plan.issues.insert(plan.issues.end(), v.begin(), v.end());
        if (hasErrors(v)) continue;  // unknown/invalid: excluded
        SandExposurePlan p;
        p.id = e.id;
        const double dM = *e.grainDiameterMm / 1000.0;
        p.thresholdFrictionVelocityMs = thresholdFrictionVelocityMs(
            dM, e.particleDensityKgM3, e.airDensityKgM3);
        p.frictionVelocityMs = frictionVelocityMs(
            *e.windSpeedMs, e.referenceHeightM, e.roughnessLengthM);
        p.mobilityRatio =
            mobilityRatio(p.frictionVelocityMs, p.thresholdFrictionVelocityMs);
        p.saltating = p.mobilityRatio > 1.0;
        p.saltationFluxKgPerMPerS = saltationFluxKgPerMPerS(
            p.frictionVelocityMs, p.thresholdFrictionVelocityMs,
            e.airDensityKgM3);
        p.impactSpeedMs = impactSpeedMs(*e.windSpeedMs, e.impactSpeedFraction01);
        p.grainKineticEnergyJ =
            grainKineticEnergyJ(dM, p.impactSpeedMs, e.particleDensityKgM3);
        // No saltation in the model -> no impact erosion claimed.
        p.erosionRateUmPerHour =
            p.saltating ? erosionRateUmPerHour(*e.faceMassFluxKgM2PerS,
                                               p.impactSpeedMs, e.materialK,
                                               e.velocityExponent)
                        : 0.0;
        const double stormHours = e.stormHoursPerYear * e.horizonYears;
        p.wearOverHorizonUm = wearDepthUm(p.erosionRateUmPerHour, stormHours);
        p.remainingCoatingUm = remainingCoatingUm(e.coatingUm, p.wearOverHorizonUm);
        if (auto h = stormHoursForWearUm(e.wearLimitUm, p.erosionRateUmPerHour);
            h && e.stormHoursPerYear > 0.0)
            p.yearsToWearLimit = *h / e.stormHoursPerYear;
        if (p.wearOverHorizonUm > 0.0)
            p.requiredShelterFactor01 =
                clamp01(e.wearLimitUm / p.wearOverHorizonUm);
        else
            p.requiredShelterFactor01 = 1.0;
        p.visibilityM = visibilityM(extinctionFromPmPerM(
            e.pmConcentrationUgM3, e.massExtinctionEfficiencyM2PerG));
        p.ok = true;
        if (p.wearOverHorizonUm > e.wearLimitUm) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "sand.wearOverLimit",
                     "horizon wear exceeds caller wear limit", e.id);
        }
        if (p.remainingCoatingUm <= 0.0) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "sand.coatingConsumed",
                     "coating fully consumed within horizon", e.id);
        }
        if (p.visibilityM > 0.0 && p.visibilityM < e.visibilityLimitM) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "sand.lowVisibility",
                     "storm visibility below caller limit", e.id);
        }
        if (!p.saltating)
            addIssue(plan.issues, Severity::Info, "sand.noSaltation",
                     "wind below saltation threshold in this model", e.id);
        if (plan.worstExposureId.empty() ||
            p.wearOverHorizonUm > plan.maxWearOverHorizonUm) {
            plan.worstExposureId = p.id;
            plan.maxWearOverHorizonUm = p.wearOverHorizonUm;
        }
        plan.exposures.push_back(std::move(p));
    }
    plan.ok = !plan.exposures.empty() && !hasErrors(plan.issues);
    for (const auto& p : plan.exposures) plan.ok = plan.ok && p.ok;
    return plan;
}

std::string sandCsv(const SandPlan& plan) {
    std::string out =
        "exposure,ok,mobilityRatio,saltating,erosionRateUmPerHour,"
        "wearOverHorizonUm,remainingCoatingUm,yearsToWearLimit,"
        "requiredShelterFactor01,visibilityM\n";
    for (const auto& p : plan.exposures) {
        out += csvField(p.id) + "," + (p.ok ? "1" : "0") + "," +
               num(p.mobilityRatio) + "," + (p.saltating ? "1" : "0") + "," +
               num(p.erosionRateUmPerHour) + "," + num(p.wearOverHorizonUm) +
               "," + num(p.remainingCoatingUm) + "," +
               (p.yearsToWearLimit ? num(*p.yearsToWearLimit) : "") + "," +
               (p.requiredShelterFactor01 ? num(*p.requiredShelterFactor01)
                                           : "") +
               "," + num(p.visibilityM) + "\n";
    }
    return out;
}
std::string sandJson(const SandPlan& plan) {
    std::string out = "{\"ok\":" + std::string(plan.ok ? "true" : "false") +
                      ",\"worstExposureId\":\"" +
                      jsonEscape(plan.worstExposureId) +
                      "\",\"maxWearOverHorizonUm\":" +
                      num(plan.maxWearOverHorizonUm) + ",\"exposures\":[";
    bool first = true;
    for (const auto& p : plan.exposures) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(p.id) + "\",\"ok\":" +
               (p.ok ? "true" : "false") +
               ",\"mobilityRatio\":" + num(p.mobilityRatio) +
               ",\"wearOverHorizonUm\":" + num(p.wearOverHorizonUm) +
               ",\"visibilityM\":" + num(p.visibilityM) + "}";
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
std::string sandReportText(const SandPlan& plan) {
    std::string out = "LED sand/dust-storm plan (planning estimate only, "
                      "not a coating or site certification)\n";
    for (const auto& p : plan.exposures)
        out += p.id + ": mobility " + num(p.mobilityRatio) + ", wear " +
               num(p.wearOverHorizonUm) + " um over horizon, coating left " +
               num(p.remainingCoatingUm) + " um, visibility " +
               num(p.visibilityM) + " m" + (p.ok ? "" : " [over caller limit]") +
               "\n";
    if (plan.exposures.empty()) out += "no valid exposures\n";
    return out;
}
std::string explainSandAI(const SandPlan& plan) {
    return "Saltation starts when friction velocity passes the Bagnold "
           "threshold for the grain size; above it, Lettau flux and grain "
           "impact energy drive power-law erosion of the face, while PM "
           "extinction sets Koschmieder visibility. Worst exposure: " +
           (plan.worstExposureId.empty() ? std::string("none")
                                         : plan.worstExposureId) +
           ". Planning estimate only; unknown wind/grain/flux inputs are "
           "excluded and never treated as within limits.";
}

}  // namespace lumen::led20
