// LUMEN led16 fasteners, anchors & fatigue (demo, no output paths).
#include "lumen/led16/fastener_fatigue.hpp"

#include <sstream>

namespace lumen::led16 {

double boltStressAreaMm2(double diameterMm, double pitchMm) {
    if (!positiveFinite(diameterMm) || !positiveFinite(pitchMm) ||
        pitchMm >= diameterMm)
        return 0.0;
    const double dEff = diameterMm - 0.9382 * pitchMm;
    return kPi / 4.0 * dEff * dEff;
}
const char* toString(BoltClass c) {
    switch (c) {
        case BoltClass::Class48: return "4.8";
        case BoltClass::Class88: return "8.8";
        case BoltClass::Class109: return "10.9";
        case BoltClass::StainlessA270: return "A2-70";
    }
    return "8.8";
}
double proofStrengthMpa(BoltClass c) {
    switch (c) {
        case BoltClass::Class48: return 310.0;
        case BoltClass::Class88: return 640.0;
        case BoltClass::Class109: return 830.0;
        case BoltClass::StainlessA270: return 450.0;
    }
    return 640.0;
}
double ultimateStrengthMpa(BoltClass c) {
    switch (c) {
        case BoltClass::Class48: return 400.0;
        case BoltClass::Class88: return 800.0;
        case BoltClass::Class109: return 1000.0;
        case BoltClass::StainlessA270: return 700.0;
    }
    return 800.0;
}
double preloadFromTorqueN(double torqueNm, double nutFactorK,
                          double diameterMm) {
    if (!positiveFinite(torqueNm) || !positiveFinite(nutFactorK) ||
        !positiveFinite(diameterMm))
        return 0.0;
    return torqueNm / (nutFactorK * diameterMm / 1000.0);
}
std::optional<double> torqueForPreloadNm(double preloadN, double nutFactorK,
                                         double diameterMm) {
    if (!positiveFinite(preloadN) || !positiveFinite(nutFactorK) ||
        !positiveFinite(diameterMm))
        return std::nullopt;
    return nutFactorK * preloadN * diameterMm / 1000.0;
}
double preloadStressMpa(double preloadN, double stressAreaMm2) {
    if (!nonNegativeFinite(preloadN) || !positiveFinite(stressAreaMm2))
        return 0.0;
    return preloadN / stressAreaMm2;
}
double proofUtilisation01(double preloadN, double stressAreaMm2,
                          BoltClass c) {
    if (!positiveFinite(stressAreaMm2)) return 0.0;
    return preloadStressMpa(preloadN, stressAreaMm2) / proofStrengthMpa(c);
}
double maxPreloadN(double utilisation01, double stressAreaMm2, BoltClass c) {
    if (!positiveFinite(utilisation01) || !positiveFinite(stressAreaMm2))
        return 0.0;
    return utilisation01 * proofStrengthMpa(c) * stressAreaMm2;
}
double clampAfterRelaxationN(double preloadN, double relaxation01) {
    if (!nonNegativeFinite(preloadN) || !finiteIn(relaxation01, 0.0, 1.0))
        return 0.0;
    return preloadN * (1.0 - relaxation01);
}
double slipCapacityN(double frictionMu, double totalClampN, int interfaces) {
    if (!nonNegativeFinite(frictionMu) || !nonNegativeFinite(totalClampN) ||
        interfaces <= 0)
        return 0.0;
    return frictionMu * totalClampN * static_cast<double>(interfaces);
}
std::optional<double> requiredClampN(double shearLoadN, double frictionMu,
                                     int interfaces, double safetyFactor) {
    if (!positiveFinite(shearLoadN) || !positiveFinite(frictionMu) ||
        interfaces <= 0 || !positiveFinite(safetyFactor))
        return std::nullopt;
    return shearLoadN * safetyFactor /
           (frictionMu * static_cast<double>(interfaces));
}
double boltShearCapacityN(double stressAreaMm2, BoltClass c, int shearPlanes) {
    if (!positiveFinite(stressAreaMm2) || shearPlanes <= 0) return 0.0;
    return 0.6 * ultimateStrengthMpa(c) * stressAreaMm2 *
           static_cast<double>(shearPlanes);
}
double minEngagementMm(double diameterMm, double materialFactor) {
    if (!positiveFinite(diameterMm) || !positiveFinite(materialFactor))
        return 0.0;
    return diameterMm * materialFactor;
}
double anchorBreakoutKn(double fckMpa, double embedmentMm,
                        bool crackedConcrete) {
    if (!positiveFinite(fckMpa) || !positiveFinite(embedmentMm)) return 0.0;
    const double k = crackedConcrete ? 7.2 : 10.1;
    return k * std::sqrt(fckMpa) * std::pow(embedmentMm, 1.5) / 1000.0;
}
std::optional<double> requiredEmbedmentMm(double targetKn, double fckMpa,
                                          bool crackedConcrete) {
    if (!positiveFinite(targetKn) || !positiveFinite(fckMpa))
        return std::nullopt;
    const double k = crackedConcrete ? 7.2 : 10.1;
    return std::pow(targetKn * 1000.0 / (k * std::sqrt(fckMpa)), 2.0 / 3.0);
}
double pryingTensionN(double appliedTensionN, double leverRatio) {
    if (!nonNegativeFinite(appliedTensionN) ||
        !nonNegativeFinite(leverRatio))
        return 0.0;
    return appliedTensionN * (1.0 + leverRatio);
}
double fatigueLifeCycles(double stressRangeMpa, double refStressMpa,
                         double refCycles, double slopeM) {
    if (!positiveFinite(stressRangeMpa) || !positiveFinite(refStressMpa) ||
        !positiveFinite(refCycles) || !positiveFinite(slopeM))
        return 0.0;
    return refCycles * std::pow(refStressMpa / stressRangeMpa, slopeM);
}
std::optional<double> allowableStressRangeMpa(double targetCycles,
                                              double refStressMpa,
                                              double refCycles,
                                              double slopeM) {
    if (!positiveFinite(targetCycles) || !positiveFinite(refStressMpa) ||
        !positiveFinite(refCycles) || !positiveFinite(slopeM))
        return std::nullopt;
    return refStressMpa * std::pow(refCycles / targetCycles, 1.0 / slopeM);
}
std::optional<double> minerDamage(const std::vector<FatigueBlock>& spectrum,
                                  double refStressMpa, double refCycles,
                                  double slopeM) {
    if (!positiveFinite(refStressMpa) || !positiveFinite(refCycles) ||
        !positiveFinite(slopeM))
        return std::nullopt;
    double damage = 0.0;
    bool any = false;
    for (const FatigueBlock& b : spectrum) {
        if (!nonNegativeFinite(b.cycles) ||
            !positiveFinite(b.stressRangeMpa))
            continue;
        const double life = fatigueLifeCycles(b.stressRangeMpa, refStressMpa,
                                              refCycles, slopeM);
        if (!(life > 0.0)) continue;
        damage += b.cycles / life;
        any = true;
    }
    if (!any) return std::nullopt;
    return damage;
}
std::optional<double> remainingLifeFactor(double damage) {
    if (!positiveFinite(damage)) return std::nullopt;
    return 1.0 / damage;
}

IssueList validateJointSpec(const JointSpec& j) {
    IssueList issues;
    auto bad = [&](bool cond, const char* code, const char* msg) {
        if (cond) addIssue(issues, Severity::Error, code, msg, j.id);
    };
    bad(j.id.empty(), "fast.id", "joint id is empty");
    bad(j.boltCount <= 0, "fast.bolts", "bolt count must be > 0");
    bad(boltStressAreaMm2(j.diameterMm, j.pitchMm) <= 0.0, "fast.thread",
        "bolt diameter/pitch invalid");
    bad(!positiveFinite(j.torqueNm) || !positiveFinite(j.nutFactorK),
        "fast.torque", "torque/nut factor must be > 0");
    bad(!finiteIn(j.relaxation01, 0.0, 1.0), "fast.relaxation",
        "relaxation must be 0..1");
    bad(!nonNegativeFinite(j.frictionMu) || j.interfaces <= 0,
        "fast.friction", "friction/interfaces invalid");
    bad(!nonNegativeFinite(j.shearLoadN) ||
            !nonNegativeFinite(j.tensileLoadN) ||
            !nonNegativeFinite(j.pryingLeverRatio),
        "fast.loads", "shear/tensile/prying invalid");
    bad(!nonNegativeFinite(j.engagementMm) ||
            !positiveFinite(j.engagementFactor),
        "fast.engagement", "engagement inputs invalid");
    bad(!positiveFinite(j.anchorFckMpa) ||
            !positiveFinite(j.anchorEmbedmentMm) ||
            !nonNegativeFinite(j.anchorTensileN),
        "fast.anchor", "anchor inputs invalid");
    bad(!positiveFinite(j.snRefStressMpa) ||
            !positiveFinite(j.snRefCycles) || !positiveFinite(j.snSlopeM),
        "fast.sn", "S-N parameters must be > 0");
    return issues;
}

FastenerPlan planFasteners(const std::vector<JointSpec>& joints) {
    FastenerPlan plan;
    if (joints.empty()) {
        addIssue(plan.issues, Severity::Error, "fast.empty",
                 "no joints supplied");
        return plan;
    }
    bool first = true;
    for (const JointSpec& j : joints) {
        IssueList validation = validateJointSpec(j);
        if (hasErrors(validation)) {
            plan.issues.insert(plan.issues.end(), validation.begin(),
                               validation.end());
            continue;
        }
        JointPlan jp;
        jp.id = j.id;
        jp.ok = true;
        jp.stressAreaMm2 = boltStressAreaMm2(j.diameterMm, j.pitchMm);
        jp.preloadPerBoltN =
            preloadFromTorqueN(j.torqueNm, j.nutFactorK, j.diameterMm);
        jp.proofUtilisation =
            proofUtilisation01(jp.preloadPerBoltN, jp.stressAreaMm2,
                               j.boltClass);
        jp.clampPerBoltN =
            clampAfterRelaxationN(jp.preloadPerBoltN, j.relaxation01);
        const double totalClamp = jp.clampPerBoltN * j.boltCount;
        jp.slipCapacityNValue =
            slipCapacityN(j.frictionMu, totalClamp, j.interfaces);
        jp.slipUtilisation01 =
            jp.slipCapacityNValue > 0.0
                ? j.shearLoadN / jp.slipCapacityNValue
                : (j.shearLoadN > 0.0 ? 1e9 : 0.0);
        jp.shearCapacityNValue =
            boltShearCapacityN(jp.stressAreaMm2, j.boltClass, 1) *
            j.boltCount;
        jp.boltTensionN =
            pryingTensionN(j.tensileLoadN / j.boltCount, j.pryingLeverRatio);
        jp.minEngagementMmValue =
            minEngagementMm(j.diameterMm, j.engagementFactor);
        jp.anchorBreakoutKnValue = anchorBreakoutKn(
            j.anchorFckMpa, j.anchorEmbedmentMm, j.crackedConcrete);
        jp.anchorUtilisation01 =
            jp.anchorBreakoutKnValue > 0.0
                ? (j.anchorTensileN / 1000.0) / jp.anchorBreakoutKnValue
                : 0.0;
        jp.fatigueDamage = minerDamage(j.spectrum, j.snRefStressMpa,
                                       j.snRefCycles, j.snSlopeM);
        if (jp.fatigueDamage)
            jp.remainingLife = remainingLifeFactor(*jp.fatigueDamage);

        if (jp.proofUtilisation > 1.0)
            addIssue(jp.issues, Severity::Error, "fast.overProof",
                     "torque preloads the bolt beyond proof strength; "
                     "it will yield on tightening", j.id);
        else if (jp.proofUtilisation > 0.85)
            addIssue(jp.issues, Severity::Warning, "fast.nearProof",
                     "preload above 85% of proof leaves little scatter "
                     "margin for the nut factor", j.id);
        else if (jp.proofUtilisation < 0.3)
            addIssue(jp.issues, Severity::Warning, "fast.underPreload",
                     "preload under 30% of proof; joint may gap or "
                     "self-loosen under vibration", j.id);
        if (jp.slipUtilisation01 > 1.0)
            addIssue(jp.issues, Severity::Error, "fast.slip",
                     "shear exceeds friction-grip capacity; joint "
                     "slips into bearing", j.id);
        else if (jp.slipUtilisation01 > 0.8)
            addIssue(jp.issues, Severity::Warning, "fast.slipThin",
                     "slip utilisation above 80%", j.id);
        if (j.shearLoadN > jp.shearCapacityNValue)
            addIssue(jp.issues, Severity::Error, "fast.shear",
                     "shear exceeds total bolt shear capacity", j.id);
        if (jp.boltTensionN + jp.clampPerBoltN >
            maxPreloadN(1.0, jp.stressAreaMm2, j.boltClass))
            addIssue(jp.issues, Severity::Warning, "fast.tensionHigh",
                     "clamp plus prying tension approaches proof load",
                     j.id);
        if (j.engagementMm < jp.minEngagementMmValue)
            addIssue(jp.issues, Severity::Error, "fast.engagementShort",
                     "thread engagement below the planning minimum; "
                     "stripping risk", j.id);
        if (jp.anchorUtilisation01 > 1.0)
            addIssue(jp.issues, Severity::Error, "fast.anchorBreakout",
                     "anchor tension exceeds concrete breakout "
                     "capacity", j.id);
        else if (jp.anchorUtilisation01 > 0.7)
            addIssue(jp.issues, Severity::Warning, "fast.anchorThin",
                     "anchor breakout utilisation above 70%", j.id);
        if (!jp.fatigueDamage)
            addIssue(jp.issues, Severity::Warning, "fast.noSpectrum",
                     "no valid fatigue spectrum blocks supplied", j.id);
        else if (*jp.fatigueDamage >= 1.0)
            addIssue(jp.issues, Severity::Error, "fast.fatigue",
                     "Miner damage at or above 1: spectrum predicts "
                     "fatigue failure within one repetition", j.id);
        else if (*jp.fatigueDamage > 0.5)
            addIssue(jp.issues, Severity::Warning, "fast.fatigueThin",
                     "Miner damage above 0.5 per spectrum repetition",
                     j.id);
        if (j.relaxation01 > 0.25)
            addIssue(jp.issues, Severity::Warning, "fast.relaxHigh",
                     "relaxation above 25%: re-torque plan advised",
                     j.id);

        double worst = std::max({jp.proofUtilisation, jp.slipUtilisation01,
                                 jp.anchorUtilisation01,
                                 jp.fatigueDamage.value_or(0.0)});
        if (first || worst > plan.worstUtilisation01) {
            plan.worstUtilisation01 = worst;
            plan.worstJointId = jp.id;
            first = false;
        }
        plan.issues.insert(plan.issues.end(), jp.issues.begin(),
                           jp.issues.end());
        plan.joints.push_back(std::move(jp));
    }
    plan.ok = !plan.joints.empty() && !hasErrors(plan.issues);
    return plan;
}

std::string fastenerCsv(const FastenerPlan& plan) {
    std::ostringstream out;
    out << "joint,ok,stressAreaMm2,preloadPerBoltN,proofUtilisation,"
           "clampPerBoltN,slipCapacityN,slipUtilisation,shearCapacityN,"
           "boltTensionN,minEngagementMm,anchorBreakoutKn,"
           "anchorUtilisation,fatigueDamage,remainingLife\n";
    for (const auto& j : plan.joints) {
        out << csvField(j.id) << ',' << (j.ok ? 1 : 0) << ','
            << num(j.stressAreaMm2) << ',' << num(j.preloadPerBoltN) << ','
            << num(j.proofUtilisation) << ',' << num(j.clampPerBoltN) << ','
            << num(j.slipCapacityNValue) << ',' << num(j.slipUtilisation01)
            << ',' << num(j.shearCapacityNValue) << ','
            << num(j.boltTensionN) << ',' << num(j.minEngagementMmValue)
            << ',' << num(j.anchorBreakoutKnValue) << ','
            << num(j.anchorUtilisation01) << ','
            << (j.fatigueDamage ? num(*j.fatigueDamage) : "") << ','
            << (j.remainingLife ? num(*j.remainingLife) : "") << '\n';
    }
    return out.str();
}
std::string fastenerJson(const FastenerPlan& plan) {
    std::ostringstream out;
    out << "{\"ok\":" << (plan.ok ? "true" : "false")
        << ",\"worstJointId\":\"" << jsonEscape(plan.worstJointId)
        << "\",\"worstUtilisation01\":" << num(plan.worstUtilisation01)
        << ",\"joints\":[";
    bool first = true;
    for (const auto& j : plan.joints) {
        if (!first) out << ',';
        first = false;
        out << "{\"id\":\"" << jsonEscape(j.id)
            << "\",\"preloadPerBoltN\":" << num(j.preloadPerBoltN)
            << ",\"proofUtilisation\":" << num(j.proofUtilisation)
            << ",\"slipUtilisation\":" << num(j.slipUtilisation01)
            << ",\"fatigueDamage\":"
            << (j.fatigueDamage ? num(*j.fatigueDamage) : "null") << '}';
    }
    out << "],\"issues\":[";
    first = true;
    for (const auto& i : plan.issues) {
        if (!first) out << ',';
        first = false;
        out << "{\"severity\":\"" << toString(i.severity) << "\",\"code\":\""
            << jsonEscape(i.code) << "\",\"subject\":\""
            << jsonEscape(i.subjectId) << "\"}";
    }
    out << "]}";
    return out.str();
}
std::string fastenerReportText(const FastenerPlan& plan) {
    std::ostringstream out;
    out << "LUMEN led16 fastener & fatigue plan (demo, planning only -- "
           "not a structural certification)\n";
    for (const auto& j : plan.joints) {
        out << j.id << ": preload " << num(j.preloadPerBoltN)
            << " N/bolt (" << num(j.proofUtilisation * 100.0)
            << "% proof), slip util " << num(j.slipUtilisation01)
            << ", anchor util " << num(j.anchorUtilisation01)
            << ", Miner damage "
            << (j.fatigueDamage ? num(*j.fatigueDamage)
                                : std::string("n/a"))
            << '\n';
    }
    out << "worst utilisation " << num(plan.worstUtilisation01) << " in "
        << plan.worstJointId << "; " << plan.issues.size() << " issue(s)\n";
    return out.str();
}
std::string explainFastenerAI(const FastenerPlan& plan) {
    std::ostringstream out;
    out << "Fastener plan: " << plan.joints.size()
        << " joint(s), worst utilisation " << num(plan.worstUtilisation01)
        << " (" << plan.worstJointId << "), "
        << countSeverity(plan.issues, Severity::Error) << " error(s), "
        << countSeverity(plan.issues, Severity::Warning)
        << " warning(s). Planning estimate only -- not a structural "
           "certification; a qualified structural engineer decides.";
    return out.str();
}

}  // namespace lumen::led16
