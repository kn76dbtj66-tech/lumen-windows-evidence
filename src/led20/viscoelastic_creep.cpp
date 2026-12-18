// LUMEN led20 viscoelastic creep implementation. Planning/preview
// only: no output; unknown material parameters are errors, never
// within limits; nothing here certifies a material or joint.
#include "lumen/led20/viscoelastic_creep.hpp"

namespace lumen::led20 {
namespace {
bool validProny(double equilibrium, const std::vector<PronyTerm>& terms) {
    if (!nonNegativeFinite(equilibrium)) return false;
    for (const auto& t : terms)
        if (!nonNegativeFinite(t.modulusMpa) || !positiveFinite(t.tauHours))
            return false;
    return true;
}
bool validBurgers(const BurgersModel& m) {
    return positiveFinite(m.springMpa) && positiveFinite(m.kelvinMpa) &&
           positiveFinite(m.kelvinViscosityMpaH) &&
           positiveFinite(m.flowViscosityMpaH);
}
}  // namespace

double instantaneousModulusMpa(double equilibrium,
                               const std::vector<PronyTerm>& terms) {
    if (!validProny(equilibrium, terms)) return 0.0;
    double e = equilibrium;
    for (const auto& t : terms) e += t.modulusMpa;
    return e;
}
double relaxationModulusMpa(double time, double equilibrium,
                            const std::vector<PronyTerm>& terms) {
    if (!nonNegativeFinite(time) || !validProny(equilibrium, terms))
        return 0.0;
    double e = equilibrium;
    for (const auto& t : terms)
        e += t.modulusMpa * std::exp(-time / t.tauHours);
    return e;
}
double relaxationRatio01(double time, double equilibrium,
                         const std::vector<PronyTerm>& terms) {
    const double e0 = instantaneousModulusMpa(equilibrium, terms);
    if (e0 <= 0.0 || !nonNegativeFinite(time)) return 0.0;
    return clamp01(relaxationModulusMpa(time, equilibrium, terms) / e0);
}
std::optional<double> timeForRelaxationRatioHours(double ratio,
                                                  double equilibrium,
                                                  double arm, double tau) {
    if (!finiteIn(ratio, 0.0, 1.0) || ratio == 0.0 || ratio == 1.0 ||
        !nonNegativeFinite(equilibrium) || !positiveFinite(arm) ||
        !positiveFinite(tau))
        return std::nullopt;
    const double e0 = equilibrium + arm;
    const double target = ratio * e0;
    if (target <= equilibrium) return std::nullopt;  // unreachable floor
    return -tau * std::log((target - equilibrium) / arm);
}
double relaxedStressMpa(double strain, double time, double equilibrium,
                        const std::vector<PronyTerm>& terms) {
    if (!nonNegativeFinite(strain)) return 0.0;
    return strain * relaxationModulusMpa(time, equilibrium, terms);
}

double findleyCompliancePerMpa(double time, double j0, double a, double n) {
    if (!nonNegativeFinite(time) || !positiveFinite(j0) ||
        !nonNegativeFinite(a) || !finiteIn(n, 0.0, 1.0) || n == 0.0)
        return 0.0;
    return j0 + a * std::pow(time, n);
}
double findleyStrain01(double stress, double time, double j0, double a,
                       double n) {
    if (!nonNegativeFinite(stress)) return 0.0;
    return stress * findleyCompliancePerMpa(time, j0, a, n);
}
std::optional<double> hoursForFindleyStrain(double strain, double stress,
                                            double j0, double a, double n) {
    if (!positiveFinite(strain) || !positiveFinite(stress) ||
        !positiveFinite(j0) || !positiveFinite(a) ||
        !finiteIn(n, 0.0, 1.0) || n == 0.0)
        return std::nullopt;
    const double excess = strain / stress - j0;
    if (excess <= 0.0) return std::nullopt;  // at/below instantaneous
    return std::pow(excess / a, 1.0 / n);
}
std::optional<double> findleyCreepRatePerHour(double stress, double time,
                                              double a, double n) {
    if (!nonNegativeFinite(stress) || !nonNegativeFinite(time) ||
        !nonNegativeFinite(a) || !finiteIn(n, 0.0, 1.0) || n == 0.0)
        return std::nullopt;
    if (time == 0.0 && n < 1.0) return std::nullopt;  // singular
    return stress * a * n * std::pow(time, n - 1.0);
}
double secantCreepModulusMpa(double time, double j0, double a, double n) {
    const double j = findleyCompliancePerMpa(time, j0, a, n);
    return j > 0.0 ? 1.0 / j : 0.0;
}

double burgersRetardationHours(const BurgersModel& m) {
    if (!validBurgers(m)) return 0.0;
    return m.kelvinViscosityMpaH / m.kelvinMpa;
}
double burgersStrain01(double stress, double time, const BurgersModel& m) {
    if (!nonNegativeFinite(stress) || !nonNegativeFinite(time) ||
        !validBurgers(m))
        return 0.0;
    const double tau = burgersRetardationHours(m);
    return stress * (1.0 / m.springMpa +
                     (1.0 / m.kelvinMpa) * (1.0 - std::exp(-time / tau)) +
                     time / m.flowViscosityMpaH);
}
double burgersPermanentStrain01(double stress, double loadHours,
                                const BurgersModel& m) {
    if (!nonNegativeFinite(stress) || !nonNegativeFinite(loadHours) ||
        !validBurgers(m))
        return 0.0;
    return stress * loadHours / m.flowViscosityMpaH;
}
double burgersResidualStrain01(double stress, double loadHours,
                               double recoveryHours, const BurgersModel& m) {
    if (!nonNegativeFinite(stress) || !nonNegativeFinite(loadHours) ||
        !nonNegativeFinite(recoveryHours) || !validBurgers(m))
        return 0.0;
    const double tau = burgersRetardationHours(m);
    const double kelvin = (stress / m.kelvinMpa) *
                          (1.0 - std::exp(-loadHours / tau)) *
                          std::exp(-recoveryHours / tau);
    return burgersPermanentStrain01(stress, loadHours, m) + kelvin;
}
double burgersRecovered01(double stress, double loadHours,
                          double recoveryHours, const BurgersModel& m) {
    const double atUnload = burgersStrain01(stress, loadHours, m);
    if (atUnload <= 0.0 || !nonNegativeFinite(recoveryHours)) return 0.0;
    // Instantaneous spring recovers at unload; residual is what is
    // left after the recovery period.
    const double residual =
        burgersResidualStrain01(stress, loadHours, recoveryHours, m);
    return clamp01(1.0 - residual / atUnload);
}

std::optional<double> wlfLog10Shift(double t, double ref, double c1,
                                    double c2) {
    if (!std::isfinite(t) || !std::isfinite(ref) || !positiveFinite(c1) ||
        !positiveFinite(c2))
        return std::nullopt;
    const double dt = t - ref;
    if (c2 + dt <= 0.0) return std::nullopt;  // Vogel point: unknown
    return -c1 * dt / (c2 + dt);
}
std::optional<double> wlfShiftFactor(double t, double ref, double c1,
                                     double c2) {
    auto logShift = wlfLog10Shift(t, ref, c1, c2);
    if (!logShift) return std::nullopt;
    return std::pow(10.0, *logShift);
}
std::optional<double> reducedTimeHours(double time, double t, double ref,
                                       double c1, double c2) {
    if (!nonNegativeFinite(time)) return std::nullopt;
    auto aT = wlfShiftFactor(t, ref, c1, c2);
    if (!aT || *aT <= 0.0) return std::nullopt;
    return time / *aT;
}
std::optional<double> clockHoursForReduced(double reduced, double t,
                                           double ref, double c1, double c2) {
    if (!nonNegativeFinite(reduced)) return std::nullopt;
    auto aT = wlfShiftFactor(t, ref, c1, c2);
    if (!aT) return std::nullopt;
    return reduced * *aT;
}
std::optional<double> temperatureForWlfShiftC(double logShift, double ref,
                                              double c1, double c2) {
    if (!std::isfinite(logShift) || !std::isfinite(ref) ||
        !positiveFinite(c1) || !positiveFinite(c2) || logShift >= c1)
        return std::nullopt;
    // logShift = -C1 dt/(C2+dt)  =>  dt = -logShift*C2/(C1+logShift)
    if (c1 + logShift == 0.0) return std::nullopt;
    return ref - logShift * c2 / (c1 + logShift);
}

double larsonMillerParameter(double tC, double lifeHours, double c) {
    if (!std::isfinite(tC) || tC <= -273.15 || !positiveFinite(lifeHours) ||
        !positiveFinite(c))
        return 0.0;
    return (tC + 273.15) * (c + std::log10(lifeHours)) / 1000.0;
}
std::optional<double> ruptureLifeHours(double p, double tC, double c) {
    if (!positiveFinite(p) || !std::isfinite(tC) || tC <= -273.15 ||
        !positiveFinite(c))
        return std::nullopt;
    return std::pow(10.0, p * 1000.0 / (tC + 273.15) - c);
}
std::optional<double> temperatureForLifeC(double p, double lifeHours,
                                          double c) {
    if (!positiveFinite(p) || !positiveFinite(lifeHours) ||
        !positiveFinite(c) || c + std::log10(lifeHours) <= 0.0)
        return std::nullopt;
    return p * 1000.0 / (c + std::log10(lifeHours)) - 273.15;
}
double lifeFraction01(double service, double rupture) {
    if (!nonNegativeFinite(service) || !positiveFinite(rupture)) return 0.0;
    return service / rupture;
}

double remainingPreloadN(double initial, double ratio) {
    if (!nonNegativeFinite(initial) || !finiteIn(ratio, 0.0, 1.0))
        return 0.0;
    return initial * ratio;
}
double preloadLoss01(double ratio) {
    if (!finiteIn(ratio, 0.0, 1.0)) return 0.0;
    return clamp01(1.0 - ratio);
}
std::optional<double> retorqueIntervalHours(double minFraction,
                                            double equilibrium, double arm,
                                            double tau) {
    return timeForRelaxationRatioHours(minFraction, equilibrium, arm, tau);
}
double compressionSet01(double permanent, double imposed) {
    if (!nonNegativeFinite(permanent) || !positiveFinite(imposed))
        return 0.0;
    return clamp01(permanent / imposed);
}
double creepSagMm(double strain, double spanMm, double factor) {
    if (!nonNegativeFinite(strain) || !positiveFinite(spanMm) ||
        !positiveFinite(factor))
        return 0.0;
    return strain * spanMm * factor;
}

IssueList validateCreepExposure(const CreepExposure& e) {
    IssueList issues;
    if (e.id.empty())
        addIssue(issues, Severity::Error, "creep.id", "exposure id is empty");
    if (!e.stressMpa || !e.temperatureC)
        addIssue(issues, Severity::Error, "creep.unknown",
                 "stress or temperature unknown; entry excluded, never "
                 "treated as within limits", e.id);
    else if (!nonNegativeFinite(*e.stressMpa) ||
             !std::isfinite(*e.temperatureC))
        addIssue(issues, Severity::Error, "creep.load",
                 "stress/temperature values invalid", e.id);
    if (!std::isfinite(e.referenceC) || !validProny(e.equilibriumMpa, e.prony) ||
        instantaneousModulusMpa(e.equilibriumMpa, e.prony) <= 0.0)
        addIssue(issues, Severity::Error, "creep.prony",
                 "reference temperature or Prony terms invalid/unknown",
                 e.id);
    if (!positiveFinite(e.findleyJ0PerMpa) ||
        !nonNegativeFinite(e.findleyAPerMpa) ||
        !finiteIn(e.findleyN, 0.0, 1.0) || e.findleyN == 0.0 ||
        !validBurgers(e.burgers))
        addIssue(issues, Severity::Error, "creep.model",
                 "Findley/Burgers parameters invalid", e.id);
    if (!positiveFinite(e.serviceYears) ||
        !positiveFinite(e.strainLimit01) ||
        !nonNegativeFinite(e.preloadInitialN) ||
        !finiteIn(e.preloadMinFraction01, 0.0, 1.0) ||
        e.preloadMinFraction01 == 0.0 || !positiveFinite(e.larsonMillerP) ||
        !positiveFinite(e.lifeFractionLimit01))
        addIssue(issues, Severity::Error, "creep.limits",
                 "service/limit values invalid", e.id);
    if (e.temperatureC && !wlfLog10Shift(*e.temperatureC, e.referenceC))
        addIssue(issues, Severity::Error, "creep.wlfUnknown",
                 "temperature at/below WLF Vogel point; shift unknown, "
                 "entry excluded", e.id);
    return issues;
}

CreepPlan planCreep(const std::vector<CreepExposure>& exposures) {
    CreepPlan plan;
    if (exposures.empty())
        addIssue(plan.issues, Severity::Error, "creep.empty",
                 "no creep exposures supplied");
    for (const auto& e : exposures) {
        IssueList v = validateCreepExposure(e);
        plan.issues.insert(plan.issues.end(), v.begin(), v.end());
        if (hasErrors(v)) continue;
        CreepExposurePlan p;
        p.id = e.id;
        p.serviceHours = e.serviceYears * 365.25 * 24.0;
        p.reducedTimeHours = reducedTimeHours(p.serviceHours, *e.temperatureC,
                                              e.referenceC);
        const double tEval = p.reducedTimeHours ? *p.reducedTimeHours
                                                : p.serviceHours;
        p.relaxationRatio01 =
            relaxationRatio01(tEval, e.equilibriumMpa, e.prony);
        p.remainingPreloadN =
            remainingPreloadN(e.preloadInitialN, p.relaxationRatio01);
        p.creepStrain01 = findleyStrain01(*e.stressMpa, tEval,
                                          e.findleyJ0PerMpa,
                                          e.findleyAPerMpa, e.findleyN);
        p.burgersStrain01 =
            burgersStrain01(*e.stressMpa, p.serviceHours, e.burgers);
        p.hoursToStrainLimit = hoursForFindleyStrain(
            e.strainLimit01, *e.stressMpa, e.findleyJ0PerMpa,
            e.findleyAPerMpa, e.findleyN);
        p.ruptureLifeHours =
            ruptureLifeHours(e.larsonMillerP, *e.temperatureC);
        if (p.ruptureLifeHours)
            p.lifeFraction01 =
                lifeFraction01(p.serviceHours, *p.ruptureLifeHours);
        p.ok = true;
        if (p.creepStrain01 > e.strainLimit01) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "creep.strainOverLimit",
                     "creep strain exceeds caller limit", e.id);
        }
        if (p.relaxationRatio01 < e.preloadMinFraction01) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "creep.preloadBelowMin",
                     "relaxed preload fraction below caller minimum", e.id);
        }
        if (p.lifeFraction01 > e.lifeFractionLimit01) {
            p.ok = false;
            addIssue(plan.issues, Severity::Warning, "creep.lifeOverLimit",
                     "Larson-Miller life fraction exceeds caller limit",
                     e.id);
        }
        if (plan.worstExposureId.empty() ||
            p.creepStrain01 > plan.maxCreepStrain01) {
            plan.worstExposureId = p.id;
            plan.maxCreepStrain01 = p.creepStrain01;
        }
        plan.exposures.push_back(std::move(p));
    }
    plan.ok = !plan.exposures.empty() && !hasErrors(plan.issues);
    for (const auto& p : plan.exposures) plan.ok = plan.ok && p.ok;
    return plan;
}

std::string creepCsv(const CreepPlan& plan) {
    std::string out =
        "exposure,ok,serviceHours,reducedTimeHours,relaxationRatio01,"
        "remainingPreloadN,creepStrain01,burgersStrain01,"
        "hoursToStrainLimit,ruptureLifeHours,lifeFraction01\n";
    for (const auto& p : plan.exposures)
        out += csvField(p.id) + "," + (p.ok ? "1" : "0") + "," +
               num(p.serviceHours) + "," +
               (p.reducedTimeHours ? num(*p.reducedTimeHours) : "") + "," +
               num(p.relaxationRatio01) + "," + num(p.remainingPreloadN) +
               "," + num(p.creepStrain01) + "," + num(p.burgersStrain01) +
               "," + (p.hoursToStrainLimit ? num(*p.hoursToStrainLimit) : "") +
               "," + (p.ruptureLifeHours ? num(*p.ruptureLifeHours) : "") +
               "," + num(p.lifeFraction01) + "\n";
    return out;
}
std::string creepJson(const CreepPlan& plan) {
    std::string out = "{\"ok\":" + std::string(plan.ok ? "true" : "false") +
                      ",\"worstExposureId\":\"" +
                      jsonEscape(plan.worstExposureId) +
                      "\",\"maxCreepStrain01\":" + num(plan.maxCreepStrain01) +
                      ",\"exposures\":[";
    bool first = true;
    for (const auto& p : plan.exposures) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":\"" + jsonEscape(p.id) + "\",\"ok\":" +
               (p.ok ? "true" : "false") +
               ",\"creepStrain01\":" + num(p.creepStrain01) +
               ",\"relaxationRatio01\":" + num(p.relaxationRatio01) + "}";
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
std::string creepReportText(const CreepPlan& plan) {
    std::string out = "LED viscoelastic creep plan (planning estimate only, "
                      "not a materials certification)\n";
    for (const auto& p : plan.exposures)
        out += p.id + ": creep strain " + num(p.creepStrain01) +
               ", relaxation ratio " + num(p.relaxationRatio01) +
               ", preload left " + num(p.remainingPreloadN) + " N" +
               (p.ok ? "" : " [over caller limit]") + "\n";
    if (plan.exposures.empty()) out += "no valid exposures\n";
    return out;
}
std::string explainCreepAI(const CreepPlan& plan) {
    return "Prony arms relax stress exponentially, Findley/Burgers models "
           "grow strain under sustained load, WLF shifting maps hot "
           "service to a longer reduced time at reference, and the "
           "Larson-Miller parameter trades temperature against rupture "
           "life. Worst exposure: " +
           (plan.worstExposureId.empty() ? std::string("none")
                                         : plan.worstExposureId) +
           ". Planning estimate only; unknown stress, temperature or "
           "material terms are excluded and never treated as within "
           "limits.";
}

}  // namespace lumen::led20
