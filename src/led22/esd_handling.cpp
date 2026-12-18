// LUMEN led22 ESD handling planning. Demo only; not certification.
#include "lumen/led22/esd_handling.hpp"

namespace lumen::led22 {

const char* toString(DischargeModel m) {
    switch (m) {
        case DischargeModel::HumanBody: return "human-body";
        case DischargeModel::Machine: return "machine";
        case DischargeModel::ChargedDevice: return "charged-device";
    }
    return "human-body";
}
std::optional<DischargeModel> parseDischargeModel(const std::string& s) {
    if (s == "human-body" || s == "hbm") return DischargeModel::HumanBody;
    if (s == "machine" || s == "mm") return DischargeModel::Machine;
    if (s == "charged-device" || s == "cdm")
        return DischargeModel::ChargedDevice;
    return std::nullopt;  // unknown never mapped to a model
}
double modelCapacitancePf(DischargeModel m) {
    switch (m) {
        case DischargeModel::HumanBody: return 100.0;
        case DischargeModel::Machine: return 200.0;
        case DischargeModel::ChargedDevice: return 10.0;
    }
    return 0.0;
}
double modelResistanceOhm(DischargeModel m) {
    switch (m) {
        case DischargeModel::HumanBody: return 1500.0;
        case DischargeModel::Machine: return 10.0;
        case DischargeModel::ChargedDevice: return 10.0;
    }
    return 0.0;
}

double chargeCoulomb(double capacitancePf, double voltageV) {
    if (!positiveFinite(capacitancePf) || !std::isfinite(voltageV)) return 0.0;
    return capacitancePf * 1e-12 * voltageV;
}
double dischargeEnergyJ(double capacitancePf, double voltageV) {
    if (!positiveFinite(capacitancePf) || !std::isfinite(voltageV)) return 0.0;
    return 0.5 * capacitancePf * 1e-12 * voltageV * voltageV;
}
double peakCurrentA(double voltageV, double resistanceOhm) {
    if (!std::isfinite(voltageV) || !positiveFinite(resistanceOhm)) return 0.0;
    return voltageV / resistanceOhm;
}
double timeConstantS(double resistanceOhm, double capacitancePf) {
    if (!positiveFinite(resistanceOhm) || !positiveFinite(capacitancePf))
        return 0.0;
    return resistanceOhm * capacitancePf * 1e-12;
}
std::optional<double> voltageAfterDecayV(double v0, double elapsedS,
                                         double tauS) {
    if (!std::isfinite(v0) || !nonNegativeFinite(elapsedS) ||
        !positiveFinite(tauS))
        return std::nullopt;
    return v0 * std::exp(-elapsedS / tauS);
}
std::optional<double> decayTimeS(double v0, double vTarget, double tauS) {
    if (!std::isfinite(v0) || !std::isfinite(vTarget) ||
        !positiveFinite(tauS))
        return std::nullopt;
    const double a = std::abs(v0), b = std::abs(vTarget);
    if (a <= b) return 0.0;
    if (b <= 0.0) return std::nullopt;  // exponential never reaches 0
    return tauS * std::log(a / b);
}
std::optional<double> maxResistanceForDecayOhm(double v0, double vTarget,
                                               double capacitancePf,
                                               double timeS) {
    if (!positiveFinite(capacitancePf) || !positiveFinite(timeS) ||
        !std::isfinite(v0) || !std::isfinite(vTarget))
        return std::nullopt;
    const double a = std::abs(v0), b = std::abs(vTarget);
    if (b <= 0.0 || a <= b) return std::nullopt;
    const double tau = timeS / std::log(a / b);
    return tau / (capacitancePf * 1e-12);
}
double relaxationTimeS(double relativePermittivity, double resistivityOhmM) {
    if (!positiveFinite(relativePermittivity) ||
        !positiveFinite(resistivityOhmM))
        return 0.0;
    return 8.8541878128e-12 * relativePermittivity * resistivityOhmM;
}

const char* toString(TriboMaterial m) {
    switch (m) {
        case TriboMaterial::Glass: return "glass";
        case TriboMaterial::Nylon: return "nylon";
        case TriboMaterial::Wool: return "wool";
        case TriboMaterial::HumanSkin: return "human-skin";
        case TriboMaterial::Cotton: return "cotton";
        case TriboMaterial::Polyester: return "polyester";
        case TriboMaterial::Pvc: return "pvc";
        case TriboMaterial::Ptfe: return "ptfe";
    }
    return "cotton";
}
std::optional<TriboMaterial> parseTriboMaterial(const std::string& s) {
    if (s == "glass") return TriboMaterial::Glass;
    if (s == "nylon") return TriboMaterial::Nylon;
    if (s == "wool") return TriboMaterial::Wool;
    if (s == "human-skin") return TriboMaterial::HumanSkin;
    if (s == "cotton") return TriboMaterial::Cotton;
    if (s == "polyester") return TriboMaterial::Polyester;
    if (s == "pvc") return TriboMaterial::Pvc;
    if (s == "ptfe") return TriboMaterial::Ptfe;
    return std::nullopt;
}
double triboRank(TriboMaterial m) {
    switch (m) {
        case TriboMaterial::Glass: return 4.0;
        case TriboMaterial::Nylon: return 3.0;
        case TriboMaterial::Wool: return 2.0;
        case TriboMaterial::HumanSkin: return 1.0;
        case TriboMaterial::Cotton: return 0.0;
        case TriboMaterial::Polyester: return -2.0;
        case TriboMaterial::Pvc: return -3.0;
        case TriboMaterial::Ptfe: return -4.0;
    }
    return 0.0;
}
double triboSeparationIndex(TriboMaterial a, TriboMaterial b) {
    return std::abs(triboRank(a) - triboRank(b)) / 8.0;
}
std::optional<double> triboVoltageV(double separationIndex, double rhPercent) {
    if (!finiteIn(separationIndex, 0.0, 1.0) ||
        !finiteIn(rhPercent, 0.0, 100.0))
        return std::nullopt;
    const double dry = std::max(0.0, rhPercent - 15.0);
    return 15000.0 * separationIndex * std::exp(-0.03 * dry);
}

const char* toString(ResistanceClass c) {
    switch (c) {
        case ResistanceClass::Conductive: return "conductive";
        case ResistanceClass::Dissipative: return "dissipative";
        case ResistanceClass::Insulative: return "insulative";
    }
    return "insulative";
}
std::optional<ResistanceClass> classifyResistance(double ohm) {
    if (!positiveFinite(ohm)) return std::nullopt;
    if (ohm < 1e4) return ResistanceClass::Conductive;
    if (ohm < 1e11) return ResistanceClass::Dissipative;
    return ResistanceClass::Insulative;
}
std::optional<bool> wristStrapInBand(double ohm, double lowOhm,
                                     double highOhm) {
    if (!positiveFinite(ohm) || !positiveFinite(lowOhm) ||
        !positiveFinite(highOhm) || lowOhm > highOhm)
        return std::nullopt;
    return ohm >= lowOhm && ohm <= highOhm;
}
std::optional<bool> ionizerBalanced(double offsetV, double limitV) {
    if (!std::isfinite(offsetV) || !nonNegativeFinite(limitV))
        return std::nullopt;
    return std::abs(offsetV) <= limitV;
}

const char* toString(EsdVerdict v) {
    switch (v) {
        case EsdVerdict::Indeterminate: return "indeterminate";
        case EsdVerdict::WithinPlanningLimits: return "within-planning-limits";
        case EsdVerdict::ControlsRequired: return "controls-required";
        case EsdVerdict::ExceedsWithstand: return "exceeds-withstand";
    }
    return "indeterminate";
}
int esdVerdictRank(EsdVerdict v) {
    switch (v) {
        case EsdVerdict::WithinPlanningLimits: return 0;
        case EsdVerdict::ControlsRequired: return 1;
        case EsdVerdict::ExceedsWithstand: return 2;
        case EsdVerdict::Indeterminate: return 3;  // unknown is worst
    }
    return 3;
}

EsdReport assessEsd(const EsdInput& in) {
    EsdReport r;
    r.id = in.id;
    auto missing = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
    };
    if (!in.bodyVoltageV || !std::isfinite(*in.bodyVoltageV))
        missing("esd.unknown-body-voltage", "body voltage unknown");
    if (!in.deviceWithstandV || !positiveFinite(*in.deviceWithstandV))
        missing("esd.unknown-withstand", "device withstand rating unknown");
    if (!in.model) missing("esd.unknown-model", "discharge model unknown");
    if (!in.worksurfaceOhm || !positiveFinite(*in.worksurfaceOhm))
        missing("esd.unknown-surface", "worksurface resistance unknown");
    if (!in.wristStrapOhm || !positiveFinite(*in.wristStrapOhm))
        missing("esd.unknown-strap", "wrist-strap resistance unknown");
    if (!in.rhPercent || !finiteIn(*in.rhPercent, 0.0, 100.0))
        missing("esd.unknown-humidity", "relative humidity unknown");
    if (in.ionizerFitted &&
        (!in.ionizerOffsetV || !std::isfinite(*in.ionizerOffsetV)))
        missing("esd.unknown-ionizer", "fitted ionizer offset unknown");
    if (hasErrors(r.issues)) return r;  // Indeterminate, never safe

    const double capPf = modelCapacitancePf(*in.model);
    r.chargeMicroCoulomb = chargeCoulomb(capPf, *in.bodyVoltageV) * 1e6;
    r.energyMilliJoule = dischargeEnergyJ(capPf, *in.bodyVoltageV) * 1e3;
    r.peakCurrentA =
        peakCurrentA(*in.bodyVoltageV, modelResistanceOhm(*in.model));
    r.withstandMarginV = *in.deviceWithstandV - std::abs(*in.bodyVoltageV);
    r.surfaceClass = classifyResistance(*in.worksurfaceOhm);

    bool controls = false;
    if (*r.surfaceClass == ResistanceClass::Insulative) {
        controls = true;
        addIssue(r.issues, Severity::Warning, "esd.insulative-surface",
                 "worksurface is insulative in planning bands", in.id);
    }
    if (wristStrapInBand(*in.wristStrapOhm) == false) {
        controls = true;
        addIssue(r.issues, Severity::Warning, "esd.strap-out-of-band",
                 "wrist-strap resistance outside planning band", in.id);
    }
    if (*in.rhPercent < 30.0) {
        controls = true;
        addIssue(r.issues, Severity::Warning, "esd.low-humidity",
                 "low humidity raises triboelectric charging", in.id);
    }
    if (in.ionizerFitted && ionizerBalanced(*in.ionizerOffsetV) == false) {
        controls = true;
        addIssue(r.issues, Severity::Warning, "esd.ionizer-offset",
                 "ionizer offset beyond planning limit", in.id);
    }
    if (*r.withstandMarginV < 0.0) {
        r.verdict = EsdVerdict::ExceedsWithstand;
        addIssue(r.issues, Severity::Warning, "esd.exceeds-withstand",
                 "body voltage above device withstand rating", in.id);
    } else if (controls) {
        r.verdict = EsdVerdict::ControlsRequired;
    } else {
        r.verdict = EsdVerdict::WithinPlanningLimits;
    }
    return r;
}
std::vector<EsdReport> assessEsdBatch(const std::vector<EsdInput>& ins) {
    std::vector<EsdReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessEsd(in));
    return out;
}
std::optional<EsdVerdict> worstEsdVerdict(const std::vector<EsdReport>& rs) {
    if (rs.empty()) return std::nullopt;
    EsdVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (esdVerdictRank(r.verdict) > esdVerdictRank(worst))
            worst = r.verdict;
    return worst;
}
static std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
std::string esdReportJson(const EsdReport& r) {
    std::string s = "{\"id\":\"" + jsonEscape(r.id) + "\",\"verdict\":\"" +
                    toString(r.verdict) + "\"";
    s += ",\"chargeMicroCoulomb\":" + optNum(r.chargeMicroCoulomb);
    s += ",\"energyMilliJoule\":" + optNum(r.energyMilliJoule);
    s += ",\"peakCurrentA\":" + optNum(r.peakCurrentA);
    s += ",\"withstandMarginV\":" + optNum(r.withstandMarginV);
    s += ",\"surfaceClass\":";
    s += r.surfaceClass ? "\"" + std::string(toString(*r.surfaceClass)) + "\""
                        : "null";
    s += ",\"issues\":" + std::to_string(r.issues.size()) + "}";
    return s;
}
std::string esdReportsCsv(const std::vector<EsdReport>& rs) {
    std::string s = "id,verdict,chargeMicroCoulomb,energyMilliJoule,"
                    "peakCurrentA,withstandMarginV,issues\n";
    for (const auto& r : rs) {
        s += csvField(r.id) + "," + toString(r.verdict) + "," +
             (r.chargeMicroCoulomb ? num(*r.chargeMicroCoulomb) : "") + "," +
             (r.energyMilliJoule ? num(*r.energyMilliJoule) : "") + "," +
             (r.peakCurrentA ? num(*r.peakCurrentA) : "") + "," +
             (r.withstandMarginV ? num(*r.withstandMarginV) : "") + "," +
             std::to_string(r.issues.size()) + "\n";
    }
    return s;
}

}  // namespace lumen::led22
