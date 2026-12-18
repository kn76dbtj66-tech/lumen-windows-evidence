// LUMEN led21 cable installation planning. Demo only.
#include "lumen/led21/cable_installation.hpp"

namespace lumen::led21 {

const char* toString(CableKind k) {
    switch (k) {
        case CableKind::Power: return "power";
        case CableKind::DataCat: return "data-cat";
        case CableKind::Fibre: return "fibre";
        case CableKind::Coax: return "coax";
        case CableKind::Control: return "control";
    }
    return "power";
}
std::optional<CableKind> parseCableKind(const std::string& s) {
    if (s == "power") return CableKind::Power;
    if (s == "data-cat" || s == "cat" || s == "ethernet")
        return CableKind::DataCat;
    if (s == "fibre" || s == "fiber" || s == "optical") return CableKind::Fibre;
    if (s == "coax") return CableKind::Coax;
    if (s == "control" || s == "dmx") return CableKind::Control;
    return std::nullopt;  // unknown kind never mapped to a default
}
double minBendRadiusFactor(CableKind k) {
    switch (k) {
        case CableKind::Power: return 8.0;
        case CableKind::DataCat: return 4.0;
        case CableKind::Fibre: return 10.0;
        case CableKind::Coax: return 6.0;
        case CableKind::Control: return 6.0;
    }
    return 0.0;
}
double minBendRadiusMm(CableKind k, double odMm) {
    if (!positiveFinite(odMm)) return 0.0;
    return minBendRadiusFactor(k) * odMm;
}
double bendMarginRatio(double actualMm, CableKind k, double odMm) {
    const double minR = minBendRadiusMm(k, odMm);
    if (!positiveFinite(actualMm) || minR <= 0.0) return 0.0;
    return actualMm / minR;
}
double maxOuterDiameterForBendMm(CableKind k, double actualMm) {
    if (!positiveFinite(actualMm)) return 0.0;
    return actualMm / minBendRadiusFactor(k);
}

double circleAreaMm2(double diameterMm) {
    if (!positiveFinite(diameterMm)) return 0.0;
    const double r = diameterMm / 2.0;
    return kPi * r * r;
}
static bool allValidOd(const std::vector<double>& ods) {
    if (ods.empty()) return false;
    for (double od : ods)
        if (!positiveFinite(od)) return false;
    return true;
}
double conduitFillPercent(const std::vector<double>& ods, double conduitIdMm) {
    if (!allValidOd(ods) || !positiveFinite(conduitIdMm)) return 0.0;
    double cableArea = 0.0;
    for (double od : ods) cableArea += circleAreaMm2(od);
    return 100.0 * cableArea / circleAreaMm2(conduitIdMm);
}
double maxFillPercentForCount(std::size_t n) {
    if (n == 0) return 0.0;
    if (n == 1) return 53.0;
    if (n == 2) return 31.0;
    return 40.0;
}
std::optional<double> fillHeadroomPercent(const std::vector<double>& ods,
                                          double conduitIdMm) {
    if (!allValidOd(ods) || !positiveFinite(conduitIdMm)) return std::nullopt;
    return maxFillPercentForCount(ods.size()) -
           conduitFillPercent(ods, conduitIdMm);
}
std::optional<std::size_t> maxAdditionalCables(
    const std::vector<double>& ods, double conduitIdMm, double addedOdMm) {
    if (!allValidOd(ods) || !positiveFinite(conduitIdMm) ||
        !positiveFinite(addedOdMm))
        return std::nullopt;
    double cableArea = 0.0;
    for (double od : ods) cableArea += circleAreaMm2(od);
    const double conduitArea = circleAreaMm2(conduitIdMm);
    const double addedArea = circleAreaMm2(addedOdMm);
    if (!std::isfinite(cableArea) || !std::isfinite(conduitArea) ||
        !std::isfinite(addedArea) || conduitArea <= 0.0)
        return std::nullopt;
    // Cap depends on final count, so test counts directly (bounded).
    std::size_t best = 0;
    for (std::size_t extra = 1; extra <= 10000; ++extra) {
        const std::size_t total = ods.size() + extra;
        const double fill =
            100.0 * (cableArea + static_cast<double>(extra) * addedArea) /
            conduitArea;
        if (fill <= maxFillPercentForCount(total))
            best = extra;
        else if (total >= 3)
            break;  // cap is flat from 3 on: further only fills more
    }
    return best;
}
double requiredConduitIdMm(const std::vector<double>& ods,
                           double targetFillPercent) {
    if (!allValidOd(ods) || !finiteIn(targetFillPercent, 0.001, 100.0))
        return 0.0;
    double cableArea = 0.0;
    for (double od : ods) cableArea += circleAreaMm2(od);
    const double conduitArea = cableArea * 100.0 / targetFillPercent;
    return 2.0 * std::sqrt(conduitArea / kPi);
}

double jamRatio(double conduitIdMm, double odMm) {
    if (!positiveFinite(conduitIdMm) || !positiveFinite(odMm)) return 0.0;
    return conduitIdMm / odMm;
}
std::optional<bool> jamRiskThreeEqual(std::size_t count, double conduitIdMm,
                                      double odMm) {
    if (count != 3) return std::nullopt;  // model only covers 3 equal
    const double ratio = jamRatio(conduitIdMm, odMm);
    if (ratio <= 0.0) return std::nullopt;
    return ratio >= 2.8 && ratio <= 3.2;
}

double capstanMultiplier(double mu, double bendAngleDeg) {
    if (!nonNegativeFinite(mu) || !nonNegativeFinite(bendAngleDeg)) return 0.0;
    return std::exp(mu * degToRad(bendAngleDeg));
}
double bendAngleForMultiplierDeg(double mu, double multiplier) {
    if (!positiveFinite(mu) || !positiveFinite(multiplier) || multiplier < 1.0)
        return 0.0;
    return radToDeg(std::log(multiplier) / mu);
}
PullResult pullingTension(const std::vector<PullSegment>& segments,
                          double weightNPerM, double mu,
                          double initialTensionN) {
    PullResult r;
    if (segments.empty()) {
        addIssue(r.issues, Severity::Error, "cable.no-segments",
                 "no pull segments supplied; tension unknown");
        return r;
    }
    if (!positiveFinite(weightNPerM) || !nonNegativeFinite(mu) ||
        !nonNegativeFinite(initialTensionN)) {
        addIssue(r.issues, Severity::Error, "cable.unknown-pull-input",
                 "bundle weight, friction or initial tension unknown");
        return r;
    }
    double tension = initialTensionN;
    r.maxTensionN = tension;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const PullSegment& s = segments[i];
        const std::string id = "segment-" + std::to_string(i);
        if (!nonNegativeFinite(s.lengthM) ||
            !nonNegativeFinite(s.bendAngleDeg)) {
            addIssue(r.issues, Severity::Error, "cable.invalid-segment",
                     "segment length/bend unknown or invalid", id);
            return r;
        }
        tension += mu * weightNPerM * s.lengthM;
        if (!std::isfinite(tension)) {
            addIssue(r.issues, Severity::Error, "cable.tension-overflow",
                     "pulling tension overflowed; result unknown", id);
            return r;
        }
        r.maxTensionN = std::max(r.maxTensionN, tension);
        if (s.bendAngleDeg > 0.0) {
            if (!positiveFinite(s.bendRadiusM)) {
                addIssue(r.issues, Severity::Error,
                         "cable.unknown-bend-radius",
                         "bend radius unknown; sidewall pressure unknown",
                         id);
                return r;
            }
            tension *= capstanMultiplier(mu, s.bendAngleDeg);
            if (!std::isfinite(tension)) {
                addIssue(r.issues, Severity::Error,
                         "cable.tension-overflow",
                         "capstan tension overflowed; result unknown", id);
                return r;
            }
            r.maxTensionN = std::max(r.maxTensionN, tension);
            r.maxSidewallNPerM =
                std::max(r.maxSidewallNPerM, tension / s.bendRadiusM);
        }
    }
    r.finalTensionN = tension;
    r.complete = true;
    return r;
}
double maxStraightPullLengthM(double limitN, double weightNPerM, double mu,
                              double initialTensionN) {
    if (!positiveFinite(limitN) || !positiveFinite(weightNPerM) ||
        !positiveFinite(mu) || !nonNegativeFinite(initialTensionN) ||
        initialTensionN >= limitN)
        return 0.0;
    return (limitN - initialTensionN) / (mu * weightNPerM);
}
double sidewallPressureNPerM(double tensionN, double bendRadiusM) {
    if (!nonNegativeFinite(tensionN) || !positiveFinite(bendRadiusM))
        return 0.0;
    return tensionN / bendRadiusM;
}
double requiredBendRadiusM(double tensionN, double sidewallLimitNPerM) {
    if (!positiveFinite(tensionN) || !positiveFinite(sidewallLimitNPerM))
        return 0.0;
    return tensionN / sidewallLimitNPerM;
}

double sagM(double w, double span, double h) {
    if (!positiveFinite(w) || !positiveFinite(span) || !positiveFinite(h))
        return 0.0;
    return w * span * span / (8.0 * h);
}
double horizontalTensionForSagN(double w, double span, double sag) {
    if (!positiveFinite(w) || !positiveFinite(span) || !positiveFinite(sag))
        return 0.0;
    return w * span * span / (8.0 * sag);
}
double catenaryLengthApproxM(double span, double sag) {
    if (!positiveFinite(span) || !nonNegativeFinite(sag)) return 0.0;
    const double ratio = sag / span;
    return span * (1.0 + (8.0 / 3.0) * ratio * ratio);
}
double trayUtilisation(const std::vector<double>& kgPerM, double rated) {
    if (kgPerM.empty() || !positiveFinite(rated)) return 0.0;
    double total = 0.0;
    for (double v : kgPerM) {
        if (!nonNegativeFinite(v)) return 0.0;
        total += v;
    }
    return total / rated;
}

const char* toString(CableVerdict v) {
    switch (v) {
        case CableVerdict::Indeterminate: return "indeterminate";
        case CableVerdict::WithinPlanningLimits: return "within-planning-limits";
        case CableVerdict::JamRisk: return "jam-risk";
        case CableVerdict::BendTooTight: return "bend-too-tight";
        case CableVerdict::Overfilled: return "overfilled";
        case CableVerdict::SidewallExceeded: return "sidewall-exceeded";
        case CableVerdict::TensionExceeded: return "tension-exceeded";
    }
    return "indeterminate";
}
int cableVerdictRank(CableVerdict v) {
    switch (v) {
        case CableVerdict::WithinPlanningLimits: return 0;
        case CableVerdict::JamRisk: return 1;
        case CableVerdict::BendTooTight: return 2;
        case CableVerdict::Overfilled: return 3;
        case CableVerdict::SidewallExceeded: return 4;
        case CableVerdict::TensionExceeded: return 5;
        case CableVerdict::Indeterminate: return 6;  // unknown is worst
    }
    return 6;
}

CablePlanReport assessCablePlan(const CablePlanInput& in) {
    CablePlanReport r;
    r.id = in.id;
    auto missing = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
    };
    if (!in.kind ||
        static_cast<int>(*in.kind) < static_cast<int>(CableKind::Power) ||
        static_cast<int>(*in.kind) > static_cast<int>(CableKind::Control))
        missing("cable.unknown-kind", "cable kind unknown");
    if (!allValidOd(in.cableOdMm))
        missing("cable.unknown-cables", "cable outer diameters unknown");
    if (!in.conduitInnerDiameterMm ||
        !positiveFinite(*in.conduitInnerDiameterMm))
        missing("cable.unknown-conduit", "conduit inner diameter unknown");
    if (!in.tightestBendRadiusMm || !positiveFinite(*in.tightestBendRadiusMm))
        missing("cable.unknown-bend", "tightest bend radius unknown");
    const bool hasPull = !in.segments.empty();
    if (hasPull) {
        if (!in.weightNPerM || !positiveFinite(*in.weightNPerM))
            missing("cable.unknown-weight", "bundle weight unknown");
        if (!in.frictionMu || !nonNegativeFinite(*in.frictionMu))
            missing("cable.unknown-friction", "friction coefficient unknown");
        if (!in.tensionLimitN || !positiveFinite(*in.tensionLimitN))
            missing("cable.unknown-tension-limit",
                    "tension limit unknown; pull cannot be judged fit");
        if (!in.sidewallLimitNPerM || !positiveFinite(*in.sidewallLimitNPerM))
            missing("cable.unknown-sidewall-limit",
                    "sidewall limit unknown; pull cannot be judged fit");
    }
    if (hasErrors(r.issues)) return r;  // Indeterminate, never fit

    r.fillPercent = conduitFillPercent(in.cableOdMm,
                                       *in.conduitInnerDiameterMm);
    r.fillHeadroomPercent = fillHeadroomPercent(
        in.cableOdMm, *in.conduitInnerDiameterMm);
    const double largestOd =
        *std::max_element(in.cableOdMm.begin(), in.cableOdMm.end());
    r.bendMargin = bendMarginRatio(*in.tightestBendRadiusMm, *in.kind,
                                   largestOd);
    bool allEqual = true;
    for (double od : in.cableOdMm)
        if (std::abs(od - in.cableOdMm.front()) > 1e-9) allEqual = false;
    if (in.cableOdMm.size() == 3 && allEqual)
        r.jamRisk = jamRiskThreeEqual(3, *in.conduitInnerDiameterMm,
                                      in.cableOdMm.front());

    if (!std::isfinite(*r.fillPercent) ||
        !r.fillHeadroomPercent || !std::isfinite(*r.fillHeadroomPercent) ||
        !std::isfinite(*r.bendMargin)) {
        addIssue(r.issues, Severity::Error, "cable.nonfinite-result",
                 "computed fill/bend values non-finite; indeterminate",
                 in.id);
        return r;  // Indeterminate, never fit
    }
    CableVerdict verdict = CableVerdict::WithinPlanningLimits;
    auto raise = [&](CableVerdict v, const char* code, const char* msg) {
        if (cableVerdictRank(v) > cableVerdictRank(verdict)) verdict = v;
        addIssue(r.issues, Severity::Warning, code, msg, in.id);
    };
    if (r.jamRisk && *r.jamRisk)
        raise(CableVerdict::JamRisk, "cable.jam-risk",
              "jam ratio in 2.8..3.2 planning risk band");
    if (*r.bendMargin < 1.0)
        raise(CableVerdict::BendTooTight, "cable.bend-too-tight",
              "tightest bend below planning minimum radius");
    if (r.fillHeadroomPercent && *r.fillHeadroomPercent < 0.0)
        raise(CableVerdict::Overfilled, "cable.overfilled",
              "conduit fill above planning cap for cable count");
    if (hasPull) {
        PullResult pull = pullingTension(in.segments, *in.weightNPerM,
                                         *in.frictionMu);
        r.pull = pull;
        if (!pull.complete) {
            for (const auto& i : pull.issues) r.issues.push_back(i);
            return r;  // stays Indeterminate
        }
        if (pull.maxSidewallNPerM > *in.sidewallLimitNPerM)
            raise(CableVerdict::SidewallExceeded, "cable.sidewall-exceeded",
                  "sidewall pressure above planning limit");
        if (pull.maxTensionN > *in.tensionLimitN)
            raise(CableVerdict::TensionExceeded, "cable.tension-exceeded",
                  "pulling tension above planning limit");
    }
    r.verdict = verdict;
    return r;
}
std::vector<CablePlanReport> assessCablePlanBatch(
    const std::vector<CablePlanInput>& ins) {
    std::vector<CablePlanReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessCablePlan(in));
    return out;
}
std::optional<CableVerdict> worstCableVerdict(
    const std::vector<CablePlanReport>& rs) {
    if (rs.empty()) return std::nullopt;
    CableVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (cableVerdictRank(r.verdict) > cableVerdictRank(worst))
            worst = r.verdict;
    return worst;
}
static std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
std::string cableReportJson(const CablePlanReport& r) {
    std::string s = "{\"id\":\"" + jsonEscape(r.id) + "\",\"verdict\":\"" +
                    toString(r.verdict) + "\"";
    s += ",\"fillPercent\":" + optNum(r.fillPercent);
    s += ",\"bendMargin\":" + optNum(r.bendMargin);
    s += ",\"maxTensionN\":" +
         (r.pull ? num(r.pull->maxTensionN) : std::string("null"));
    s += ",\"maxSidewallNPerM\":" +
         (r.pull ? num(r.pull->maxSidewallNPerM) : std::string("null"));
    s += ",\"issues\":" + std::to_string(r.issues.size()) + "}";
    return s;
}
std::string cableReportsCsv(const std::vector<CablePlanReport>& rs) {
    std::string s = "id,verdict,fillPercent,bendMargin,maxTensionN,issues\n";
    for (const auto& r : rs) {
        s += csvField(r.id) + "," + toString(r.verdict) + "," +
             (r.fillPercent ? num(*r.fillPercent) : "") + "," +
             (r.bendMargin ? num(*r.bendMargin) : "") + "," +
             (r.pull ? num(r.pull->maxTensionN) : "") + "," +
             std::to_string(r.issues.size()) + "\n";
    }
    return s;
}

}  // namespace lumen::led21
