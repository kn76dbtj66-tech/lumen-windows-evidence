// LUMEN led15 lightning/surge/earthing implementation. Demo only.
#include "lumen/led15/lightning_surge.hpp"

#include <cmath>
#include <sstream>

namespace lumen::led15 {

const char* toString(LpsClass c) {
    switch (c) {
        case LpsClass::None: return "none";
        case LpsClass::IV: return "IV";
        case LpsClass::III: return "III";
        case LpsClass::II: return "II";
        case LpsClass::I: return "I";
    }
    return "none";
}
double rollingSphereRadiusM(LpsClass c) {
    switch (c) {
        case LpsClass::I: return 20.0;
        case LpsClass::II: return 30.0;
        case LpsClass::III: return 45.0;
        case LpsClass::IV: return 60.0;
        case LpsClass::None: return 0.0;
    }
    return 0.0;
}
double separationKi(LpsClass c) {
    switch (c) {
        case LpsClass::I: return 0.08;
        case LpsClass::II: return 0.06;
        case LpsClass::III: return 0.04;
        case LpsClass::IV: return 0.04;
        case LpsClass::None: return 0.0;
    }
    return 0.0;
}
LpsClass lpsClassForEfficiency(double e) {
    if (!std::isfinite(e) || e <= 0.0) return LpsClass::None;
    if (e >= 0.98) return LpsClass::I;
    if (e >= 0.95) return LpsClass::II;
    if (e >= 0.90) return LpsClass::III;
    if (e >= 0.80) return LpsClass::IV;
    return LpsClass::None;
}
double groundFlashDensity(double td) {
    if (!nonNegativeFinite(td)) return 0.0;
    return 0.04 * std::pow(td, 1.25);
}
double collectionAreaM2(double l, double w, double h) {
    if (!positiveFinite(l) || !positiveFinite(w) || !nonNegativeFinite(h))
        return 0.0;
    return l * w + 6.0 * h * (l + w) + 9.0 * kPi * h * h;
}
double expectedStrikesPerYear(double ng, double area) {
    if (!nonNegativeFinite(ng) || !nonNegativeFinite(area)) return 0.0;
    return ng * area * 1e-6;
}
std::optional<double> requiredEfficiency01(double risk, double tolerable) {
    if (!nonNegativeFinite(risk) || !positiveFinite(tolerable))
        return std::nullopt;
    if (risk <= tolerable) return 0.0;
    return 1.0 - tolerable / risk;
}
std::optional<double> meanYearsBetweenStrikes(double rate) {
    if (!positiveFinite(rate)) return std::nullopt;
    return 1.0 / rate;
}
double protectedRadiusM(double mastH, LpsClass c) {
    const double r = rollingSphereRadiusM(c);
    if (!nonNegativeFinite(mastH) || r <= 0.0) return 0.0;
    if (mastH >= r) return r;
    return std::sqrt(std::max(0.0, 2.0 * r * mastH - mastH * mastH));
}
double protectedRadiusAtHeightM(double mastH, double h, LpsClass c) {
    if (!nonNegativeFinite(mastH) || !nonNegativeFinite(h) || h > mastH)
        return 0.0;
    return std::max(0.0, protectedRadiusM(mastH, c) - protectedRadiusM(h, c));
}
double separationDistanceM(LpsClass c, double lengthM, double kc, double km) {
    const double ki = separationKi(c);
    if (ki <= 0.0 || !nonNegativeFinite(lengthM) || !positiveFinite(kc) ||
        !positiveFinite(km))
        return 0.0;
    return ki * kc / km * lengthM;
}
double earthRodResistanceOhm(double rho, double lengthM, double diameterM) {
    if (!positiveFinite(rho) || !positiveFinite(lengthM) ||
        !positiveFinite(diameterM) || 8.0 * lengthM / diameterM <= std::exp(1.0))
        return 0.0;
    return rho / (2.0 * kPi * lengthM) *
           (std::log(8.0 * lengthM / diameterM) - 1.0);
}
double parallelRodsResistanceOhm(double single, int rods, double util) {
    if (!positiveFinite(single) || rods < 1 || !finiteIn(util, 0.0, 1.0) ||
        util == 0.0)
        return 0.0;
    return single / (static_cast<double>(rods) * util);
}
int requiredEarthRods(double single, double target, double util) {
    if (!positiveFinite(single) || !positiveFinite(target) ||
        !finiteIn(util, 0.0, 1.0) || util == 0.0)
        return -1;
    const double n = single / (target * util);
    return std::max(1, static_cast<int>(std::ceil(n - 1e-12)));
}
double ringEarthResistanceOhm(double rho, double areaM2) {
    if (!positiveFinite(rho) || !positiveFinite(areaM2)) return 0.0;
    const double rEq = std::sqrt(areaM2 / kPi);
    return rho / (2.0 * kPi * rEq);
}
double earthPotentialRiseV(double currentA, double ohm) {
    if (!nonNegativeFinite(currentA) || !nonNegativeFinite(ohm)) return 0.0;
    return currentA * ohm;
}
double spdLetThroughV(double clampV, double leadM, double didt) {
    if (!nonNegativeFinite(clampV) || !nonNegativeFinite(leadM) ||
        !nonNegativeFinite(didt))
        return 0.0;
    return clampV + 1000.0 * leadM * didt;  // ~1 uH/m planning value
}
double surgeChargeC(double peakKa) {
    if (!nonNegativeFinite(peakKa)) return 0.0;
    return peakKa * 1000.0 * 10e-6;  // triangular 8/20 approximation
}
double surgeEnergyJ(double clampV, double peakKa) {
    if (!nonNegativeFinite(clampV) || !nonNegativeFinite(peakKa)) return 0.0;
    return clampV * surgeChargeC(peakKa);
}
double protectionMarginRatio(double withstandV, double letThroughV) {
    if (!positiveFinite(withstandV) || !positiveFinite(letThroughV)) return 0.0;
    return withstandV / letThroughV;
}
std::optional<double> maxSpdLeadLengthM(double clampV, double withstandV,
                                        double didt, double fraction) {
    if (!nonNegativeFinite(clampV) || !positiveFinite(withstandV) ||
        !positiveFinite(didt) || !finiteIn(fraction, 0.0, 1.0) ||
        fraction == 0.0)
        return std::nullopt;
    const double budget = fraction * withstandV - clampV;
    if (budget < 0.0) return std::nullopt;  // clamp alone too high
    return budget / (1000.0 * didt);
}

IssueList validateSurgeCircuit(const SurgeCircuit& c) {
    IssueList issues;
    auto err = [&](const char* code, const char* msg) {
        addIssue(issues, Severity::Error, code, msg, c.id);
    };
    if (c.id.empty()) err("surge.id", "circuit id must not be empty");
    if (!positiveFinite(c.clampV)) err("surge.clamp", "clampV must be > 0");
    if (!positiveFinite(c.withstandV))
        err("surge.withstand", "withstandV must be > 0");
    if (!nonNegativeFinite(c.peakCurrentKa))
        err("surge.peak", "peakCurrentKa must be >= 0");
    if (!positiveFinite(c.spdRatedKa))
        err("surge.rated", "spdRatedKa must be > 0");
    if (!nonNegativeFinite(c.leadLengthM))
        err("surge.lead", "leadLengthM must be >= 0");
    if (!nonNegativeFinite(c.didtKaPerUs))
        err("surge.didt", "didtKaPerUs must be >= 0");
    if (!positiveFinite(c.spdEnergyRatingJ))
        err("surge.energyRating", "spdEnergyRatingJ must be > 0");
    return issues;
}
IssueList validateLightningInputs(const LightningInputs& in) {
    IssueList issues;
    auto err = [&](const char* code, const char* msg) {
        addIssue(issues, Severity::Error, code, msg, in.id);
    };
    if (in.id.empty()) err("lps.id", "id must not be empty");
    if (!positiveFinite(in.lengthM)) err("lps.length", "lengthM must be > 0");
    if (!positiveFinite(in.widthM)) err("lps.width", "widthM must be > 0");
    if (!nonNegativeFinite(in.heightM)) err("lps.height", "heightM >= 0");
    if (!nonNegativeFinite(in.thunderstormDaysPerYear))
        err("lps.td", "thunderstormDaysPerYear must be >= 0");
    if (!positiveFinite(in.tolerableRiskPerYear))
        err("lps.tolerable", "tolerableRiskPerYear must be > 0");
    if (!finiteIn(in.lossFactor01, 0.0, 1.0))
        err("lps.loss", "lossFactor01 must be in [0,1]");
    if (!nonNegativeFinite(in.mastHeightM))
        err("lps.mast", "mastHeightM must be >= 0");
    if (!nonNegativeFinite(in.conductorLengthM))
        err("lps.conductor", "conductorLengthM must be >= 0");
    if (!positiveFinite(in.kc)) err("lps.kc", "kc must be > 0");
    if (!positiveFinite(in.km)) err("lps.km", "km must be > 0");
    if (!positiveFinite(in.soilResistivityOhmM))
        err("lps.soil", "soilResistivityOhmM must be > 0");
    if (!positiveFinite(in.rodLengthM)) err("lps.rodLen", "rodLengthM > 0");
    if (!positiveFinite(in.rodDiameterM))
        err("lps.rodDia", "rodDiameterM must be > 0");
    if (in.installedRods < 1) err("lps.rods", "installedRods must be >= 1");
    if (!finiteIn(in.rodUtilisation01, 0.0, 1.0) ||
        in.rodUtilisation01 == 0.0)
        err("lps.rodUtil", "rodUtilisation01 must be in (0,1]");
    if (!positiveFinite(in.targetEarthOhm))
        err("lps.targetEarth", "targetEarthOhm must be > 0");
    if (!nonNegativeFinite(in.designStrikeKa))
        err("lps.strike", "designStrikeKa must be >= 0");
    return issues;
}

LightningPlan planLightning(const LightningInputs& in) {
    LightningPlan plan;
    IssueList v = validateLightningInputs(in);
    if (hasErrors(v)) {
        plan.ok = false;
        plan.issues = v;
        return plan;
    }
    plan.ok = true;
    plan.flashDensity = groundFlashDensity(in.thunderstormDaysPerYear);
    plan.collectionAreaM2Value =
        collectionAreaM2(in.lengthM, in.widthM, in.heightM);
    plan.strikesPerYear =
        expectedStrikesPerYear(plan.flashDensity, plan.collectionAreaM2Value);
    plan.meanYearsBetween = meanYearsBetweenStrikes(plan.strikesPerYear);
    plan.riskPerYear = plan.strikesPerYear * in.lossFactor01;
    plan.requiredEfficiency =
        requiredEfficiency01(plan.riskPerYear, in.tolerableRiskPerYear);
    plan.requiredClass = plan.requiredEfficiency
                             ? lpsClassForEfficiency(*plan.requiredEfficiency)
                             : LpsClass::None;
    // Efficiency above 0 but below class IV threshold still needs a
    // class in practice: flag it rather than silently saying none.
    if (plan.requiredEfficiency && *plan.requiredEfficiency > 0.0 &&
        plan.requiredClass == LpsClass::None)
        addIssue(plan.issues, Severity::Warning, "lps.belowClassIV",
                 "required efficiency is below LPS class IV; class IV is "
                 "the practical minimum if protection is fitted",
                 in.id);
    if (plan.requiredClass != LpsClass::None) {
        plan.protectedRadiusMValue = protectedRadiusAtHeightM(
            in.mastHeightM, in.heightM, plan.requiredClass);
        plan.wallTopProtected =
            in.mastHeightM > in.heightM &&
            plan.protectedRadiusMValue >= in.lengthM / 2.0;
        if (!plan.wallTopProtected)
            addIssue(plan.issues, Severity::Warning, "lps.mastCoverage",
                     "mast rolling-sphere radius at wall-top height does "
                     "not cover half the wall length",
                     in.id);
        plan.separationM = separationDistanceM(plan.requiredClass,
                                               in.conductorLengthM, in.kc,
                                               in.km);
    }
    plan.singleRodOhm = earthRodResistanceOhm(in.soilResistivityOhmM,
                                              in.rodLengthM, in.rodDiameterM);
    plan.earthOhm = parallelRodsResistanceOhm(plan.singleRodOhm,
                                              in.installedRods,
                                              in.rodUtilisation01);
    plan.requiredRods = requiredEarthRods(plan.singleRodOhm,
                                          in.targetEarthOhm,
                                          in.rodUtilisation01);
    plan.earthPotentialRiseVValue =
        earthPotentialRiseV(in.designStrikeKa * 1000.0, plan.earthOhm);
    if (plan.earthOhm > in.targetEarthOhm)
        addIssue(plan.issues, Severity::Warning, "lps.earthHigh",
                 "earth resistance above target: add rods / ring earth",
                 in.id);
    if (plan.earthPotentialRiseVValue > 1000.0)
        addIssue(plan.issues, Severity::Info, "lps.earthPotentialRise",
                 "large earth potential rise at design strike current: "
                 "equipotential bonding is essential",
                 in.id);
    bool firstCircuit = true;
    for (const auto& c : in.circuits) {
        IssueList cv = validateSurgeCircuit(c);
        if (hasErrors(cv)) {
            plan.ok = false;
            plan.issues.insert(plan.issues.end(), cv.begin(), cv.end());
            continue;
        }
        SurgeCircuitPlan cp;
        cp.id = c.id;
        cp.ok = true;
        cp.letThroughV =
            spdLetThroughV(c.clampV, c.leadLengthM, c.didtKaPerUs);
        cp.marginRatio = protectionMarginRatio(c.withstandV, cp.letThroughV);
        cp.energyJ = surgeEnergyJ(c.clampV, c.peakCurrentKa);
        cp.chargeC = surgeChargeC(c.peakCurrentKa);
        cp.maxLeadLengthM =
            maxSpdLeadLengthM(c.clampV, c.withstandV, c.didtKaPerUs);
        if (cp.marginRatio < 1.0)
            addIssue(cp.issues, Severity::Error, "surge.letThrough",
                     "SPD let-through exceeds equipment withstand", c.id);
        else if (cp.marginRatio < 1.25)
            addIssue(cp.issues, Severity::Warning, "surge.thinMargin",
                     "protection margin below 1.25 (Up > 0.8*Uw): shorten "
                     "leads or lower clamp voltage",
                     c.id);
        if (c.peakCurrentKa > c.spdRatedKa)
            addIssue(cp.issues, Severity::Error, "surge.underRated",
                     "design surge exceeds SPD nominal discharge rating",
                     c.id);
        if (cp.energyJ > c.spdEnergyRatingJ)
            addIssue(cp.issues, Severity::Warning, "surge.energy",
                     "estimated surge energy exceeds SPD energy rating",
                     c.id);
        if (!cp.maxLeadLengthM)
            addIssue(cp.issues, Severity::Warning, "surge.clampTooHigh",
                     "clamp voltage alone exceeds 80% of withstand", c.id);
        if (firstCircuit || cp.marginRatio < plan.worstMarginRatio) {
            plan.worstMarginRatio = cp.marginRatio;
            plan.worstCircuitId = c.id;
            firstCircuit = false;
        }
        plan.issues.insert(plan.issues.end(), cp.issues.begin(),
                           cp.issues.end());
        plan.circuits.push_back(std::move(cp));
    }
    if (hasErrors(plan.issues)) plan.ok = false;
    return plan;
}

std::string lightningCsv(const LightningPlan& plan) {
    std::ostringstream o;
    o << "circuit,ok,letThroughV,marginRatio,energyJ,chargeC,maxLeadM\n";
    for (const auto& c : plan.circuits)
        o << csvField(c.id) << ',' << (c.ok ? 1 : 0) << ','
          << num(c.letThroughV) << ',' << num(c.marginRatio) << ','
          << num(c.energyJ) << ',' << num(c.chargeC) << ','
          << (c.maxLeadLengthM ? num(*c.maxLeadLengthM) : std::string())
          << '\n';
    return o.str();
}
std::string lightningJson(const LightningPlan& plan) {
    std::ostringstream o;
    o << "{\"ok\":" << (plan.ok ? "true" : "false")
      << ",\"flashDensity\":" << num(plan.flashDensity)
      << ",\"collectionAreaM2\":" << num(plan.collectionAreaM2Value)
      << ",\"strikesPerYear\":" << num(plan.strikesPerYear)
      << ",\"riskPerYear\":" << num(plan.riskPerYear)
      << ",\"requiredClass\":\"" << toString(plan.requiredClass)
      << "\",\"separationM\":" << num(plan.separationM)
      << ",\"earthOhm\":" << num(plan.earthOhm)
      << ",\"requiredRods\":" << plan.requiredRods
      << ",\"earthPotentialRiseV\":" << num(plan.earthPotentialRiseVValue)
      << ",\"worstMarginRatio\":" << num(plan.worstMarginRatio)
      << ",\"worstCircuitId\":\"" << jsonEscape(plan.worstCircuitId)
      << "\",\"circuits\":[";
    bool first = true;
    for (const auto& c : plan.circuits) {
        if (!first) o << ',';
        first = false;
        o << "{\"id\":\"" << jsonEscape(c.id)
          << "\",\"letThroughV\":" << num(c.letThroughV)
          << ",\"marginRatio\":" << num(c.marginRatio)
          << ",\"energyJ\":" << num(c.energyJ) << '}';
    }
    o << "]}";
    return o.str();
}
std::string lightningReportText(const LightningInputs& in,
                                const LightningPlan& plan) {
    std::ostringstream o;
    o << "LUMEN LED lightning/surge/earth plan (demo, planning only)\n";
    o << in.id << ": Ng=" << num(plan.flashDensity)
      << "/km2/yr, collection area " << num(plan.collectionAreaM2Value)
      << " m2, strikes/yr " << num(plan.strikesPerYear)
      << ", required LPS class " << toString(plan.requiredClass)
      << ", separation " << num(plan.separationM) << " m, earth "
      << num(plan.earthOhm) << " ohm (" << plan.requiredRods
      << " rods for target)\n";
    for (const auto& c : plan.circuits)
        o << "- " << c.id << ": let-through " << num(c.letThroughV)
          << " V, margin " << num(c.marginRatio) << ", energy "
          << num(c.energyJ) << " J\n";
    for (const auto& i : plan.issues)
        o << "[" << toString(i.severity) << "] " << i.code << " "
          << i.subjectId << ": " << i.message << "\n";
    o << "Not an LPS certification / IEC 62305 risk assessment; qualified "
         "LPS designer required.\n";
    return o.str();
}
std::string explainLightningAI(const LightningPlan& plan) {
    std::ostringstream o;
    o << "Lightning: about " << num(plan.strikesPerYear)
      << " direct strikes/yr expected on the collection area";
    if (plan.meanYearsBetween)
        o << " (one per " << num(*plan.meanYearsBetween) << " years)";
    o << "; required LPS class " << toString(plan.requiredClass)
      << ", earth " << num(plan.earthOhm) << " ohm, worst SPD margin "
      << num(plan.worstMarginRatio) << " on "
      << (plan.worstCircuitId.empty() ? "-" : plan.worstCircuitId)
      << ". Suggestion (preview only): shorten SPD leads first -- lead "
         "inductance often dominates let-through. Planning estimate "
         "only, not an LPS certification; a qualified LPS designer "
         "governs. No output is enabled in demo mode.";
    return o.str();
}

}  // namespace lumen::led15
