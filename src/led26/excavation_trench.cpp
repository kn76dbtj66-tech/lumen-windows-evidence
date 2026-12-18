// LUMEN led26 excavation / trench planning implementation.
// Demo/planning only: cut/spoil arithmetic, no digging, no
// excavation design or certification (see excavation_trench.hpp).
#include "lumen/led26/excavation_trench.hpp"

namespace lumen::led26 {
namespace {
std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
std::string optInt(const std::optional<std::int64_t>& v) {
    return v ? std::to_string(*v) : std::string("null");
}
}  // namespace

std::optional<double> trenchTopWidthM(double bottomWidthM, double depthM,
                                      double sideSlopeHPerV) {
    if (!positiveFinite(bottomWidthM) || !positiveFinite(depthM) ||
        !nonNegativeFinite(sideSlopeHPerV))
        return std::nullopt;
    return bottomWidthM + 2.0 * sideSlopeHPerV * depthM;
}
std::optional<double> trenchCrossSectionM2(double bottomWidthM, double depthM,
                                           double sideSlopeHPerV) {
    const auto top = trenchTopWidthM(bottomWidthM, depthM, sideSlopeHPerV);
    if (!top) return std::nullopt;
    return (bottomWidthM + *top) / 2.0 * depthM;
}
std::optional<double> excavationBankVolumeM3(double lengthM, double bottomWidthM,
                                             double depthM, double sideSlopeHPerV) {
    const auto area = trenchCrossSectionM2(bottomWidthM, depthM, sideSlopeHPerV);
    if (!area || !positiveFinite(lengthM)) return std::nullopt;
    return *area * lengthM;
}
std::optional<double> spoilLooseVolumeM3(double bankVolumeM3, double bulkingFraction) {
    if (!nonNegativeFinite(bankVolumeM3) || !nonNegativeFinite(bulkingFraction))
        return std::nullopt;
    return bankVolumeM3 * (1.0 + bulkingFraction);
}
std::optional<double> spoilHeapHeightM(double looseVolumeM3, double heapLengthM,
                                       double heapBaseWidthM) {
    if (!nonNegativeFinite(looseVolumeM3) || !positiveFinite(heapLengthM) ||
        !positiveFinite(heapBaseWidthM))
        return std::nullopt;
    return 2.0 * looseVolumeM3 / (heapLengthM * heapBaseWidthM);
}
std::optional<double> batterRunM(double depthM, double sideSlopeHPerV) {
    if (!positiveFinite(depthM) || !nonNegativeFinite(sideSlopeHPerV))
        return std::nullopt;
    return depthM * sideSlopeHPerV;
}
std::optional<double> depthFractionOfLimit(double depthM, double limitM) {
    if (!positiveFinite(depthM) || !positiveFinite(limitM)) return std::nullopt;
    return depthM / limitM;
}
std::optional<double> setbackFractionOfMinimum(double setbackM, double minimumM) {
    if (!nonNegativeFinite(setbackM) || !positiveFinite(minimumM))
        return std::nullopt;
    return setbackM / minimumM;
}
std::optional<double> surchargePressureKPa(double massKg, double footprintM2) {
    if (!nonNegativeFinite(massKg) || !positiveFinite(footprintM2))
        return std::nullopt;
    return massKg * kGravity / footprintM2 / 1000.0;
}
std::optional<std::int64_t> dewateringPumpCount(double inflowM3H, double pumpRateM3H) {
    if (!nonNegativeFinite(inflowM3H) || !positiveFinite(pumpRateM3H))
        return std::nullopt;
    if (inflowM3H == 0.0) return std::int64_t{0};
    return static_cast<std::int64_t>(std::ceil(inflowM3H / pumpRateM3H));
}
std::optional<std::int64_t> trenchEgressCount(double lengthM, double maxSpacingM) {
    if (!positiveFinite(lengthM) || !positiveFinite(maxSpacingM))
        return std::nullopt;
    return std::max<std::int64_t>(1, static_cast<std::int64_t>(
                                         std::ceil(lengthM / maxSpacingM)));
}

const char* toString(TrenchVerdict v) {
    switch (v) {
        case TrenchVerdict::Indeterminate: return "indeterminate";
        case TrenchVerdict::ExceedsCallerLimitsPlanning:
            return "exceeds-caller-limits-planning";
        case TrenchVerdict::AssessmentIncompletePlanning:
            return "assessment-incomplete-planning";
        case TrenchVerdict::ConditionalStraddle: return "conditional-straddle";
        case TrenchVerdict::WithinCallerLimitsPlanning:
            return "within-caller-limits-planning";
    }
    return "indeterminate";
}
int trenchVerdictRank(TrenchVerdict v) {
    switch (v) {
        case TrenchVerdict::Indeterminate: return 0;
        case TrenchVerdict::ExceedsCallerLimitsPlanning: return 1;
        case TrenchVerdict::AssessmentIncompletePlanning: return 2;
        case TrenchVerdict::ConditionalStraddle: return 3;
        case TrenchVerdict::WithinCallerLimitsPlanning: return 4;
    }
    return 0;
}

TrenchReport assessTrench(const TrenchInput& in) {
    TrenchReport r;
    r.id = in.id;
    bool unknown = false, exceeds = false, incomplete = false, straddle = false;
    auto err = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
        unknown = true;
    };
    const double u = in.uncertaintyFraction.value_or(0.0);
    if (!finiteIn(u, 0.0, 1.0) || u >= 1.0)
        err("trench.uncertainty-invalid", "uncertainty fraction must be in [0,1)");

    auto needPos = [&](const std::optional<double>& v, const char* code,
                       const char* msg) {
        if (!v || !positiveFinite(*v)) err(code, msg);
    };
    needPos(in.lengthM, "trench.length-unknown", "trench length unknown/invalid");
    needPos(in.bottomWidthM, "trench.width-unknown", "bottom width unknown/invalid");
    needPos(in.depthM, "trench.depth-unknown", "depth unknown/invalid");
    if (!in.sideSlopeHPerV || !nonNegativeFinite(*in.sideSlopeHPerV))
        err("trench.slope-unknown", "side slope unknown/invalid");
    if (!in.spoilSetbackM || !nonNegativeFinite(*in.spoilSetbackM))
        err("trench.setback-unknown", "spoil setback unknown/invalid");
    if (!in.supportInstalled)
        err("trench.support-unknown", "support state unknown; never assumed installed");
    if (!in.soilAssessed)
        err("trench.soil-unknown", "soil assessment state unknown; never assumed done");
    needPos(in.maxUnsupportedDepthM, "trench.depth-limit-missing",
            "caller unsupported-depth limit required");
    if (!in.minBatterSlopeHPerV || !nonNegativeFinite(*in.minBatterSlopeHPerV))
        err("trench.batter-limit-missing", "caller minimum batter slope required");
    needPos(in.minSpoilSetbackM, "trench.setback-limit-missing",
            "caller minimum spoil setback required");

    if (in.lengthM && in.bottomWidthM && in.depthM && in.sideSlopeHPerV) {
        r.topWidthM = trenchTopWidthM(*in.bottomWidthM, *in.depthM, *in.sideSlopeHPerV);
        r.bankVolumeM3 = excavationBankVolumeM3(*in.lengthM, *in.bottomWidthM,
                                                *in.depthM, *in.sideSlopeHPerV);
    }
    if (r.bankVolumeM3 && in.bulkingFraction) {
        r.looseSpoilVolumeM3 = spoilLooseVolumeM3(*r.bankVolumeM3, *in.bulkingFraction);
        if (!r.looseSpoilVolumeM3)
            addIssue(r.issues, Severity::Warning, "trench.bulking-invalid",
                     "bulking fraction invalid; loose volume not reported", in.id);
    }
    if (in.inflowM3H && in.pumpRateM3H) {
        r.pumpCount = dewateringPumpCount(*in.inflowM3H, *in.pumpRateM3H);
        if (!r.pumpCount)
            addIssue(r.issues, Severity::Warning, "trench.pump-invalid",
                     "inflow/pump rate invalid; pump count not reported", in.id);
    }
    if (in.lengthM && in.egressMaxSpacingM)
        r.egressCount = trenchEgressCount(*in.lengthM, *in.egressMaxSpacingM);

    if (!unknown) {
        r.depthFractionOfLimit = depthFractionOfLimit(*in.depthM, *in.maxUnsupportedDepthM);
        r.setbackFractionOfMinimum =
            setbackFractionOfMinimum(*in.spoilSetbackM, *in.minSpoilSetbackM);
        const bool battered = *in.sideSlopeHPerV >= *in.minBatterSlopeHPerV;
        if (!*in.supportInstalled && !battered) {
            const double f = *r.depthFractionOfLimit;
            if (f * (1.0 - u) > 1.0) {
                exceeds = true;
                addIssue(r.issues, Severity::Warning, "trench.depth-over-limit",
                         "unsupported, unbattered depth over caller limit", in.id);
            } else if (f * (1.0 + u) > 1.0) {
                straddle = true;
                addIssue(r.issues, Severity::Warning, "trench.depth-straddle",
                         "depth uncertainty interval crosses caller limit", in.id);
            }
        }
        const double sf = *r.setbackFractionOfMinimum;
        if (sf * (1.0 + u) < 1.0) {
            exceeds = true;
            addIssue(r.issues, Severity::Warning, "trench.setback-short",
                     "spoil setback below caller minimum", in.id);
        } else if (sf * (1.0 - u) < 1.0) {
            straddle = true;
            addIssue(r.issues, Severity::Warning, "trench.setback-straddle",
                     "setback uncertainty interval crosses caller minimum", in.id);
        }
        if (!*in.soilAssessed) {
            incomplete = true;
            addIssue(r.issues, Severity::Warning, "trench.soil-unassessed",
                     "soil known-unassessed; assessment incomplete", in.id);
        }
    }
    r.verdict = unknown    ? TrenchVerdict::Indeterminate
                : exceeds  ? TrenchVerdict::ExceedsCallerLimitsPlanning
                : incomplete ? TrenchVerdict::AssessmentIncompletePlanning
                : straddle ? TrenchVerdict::ConditionalStraddle
                           : TrenchVerdict::WithinCallerLimitsPlanning;
    return r;
}
std::vector<TrenchReport> assessTrenchBatch(const std::vector<TrenchInput>& ins) {
    std::vector<TrenchReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessTrench(in));
    return out;
}
std::optional<TrenchVerdict> worstTrenchVerdict(const std::vector<TrenchReport>& rs) {
    if (rs.empty()) return std::nullopt;
    TrenchVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (trenchVerdictRank(r.verdict) < trenchVerdictRank(worst)) worst = r.verdict;
    return worst;
}
std::string trenchReportJson(const TrenchReport& r) {
    return std::string("{\"id\":\"") + jsonEscape(r.id) + "\",\"verdict\":\"" +
           toString(r.verdict) + "\",\"topWidthM\":" + optNum(r.topWidthM) +
           ",\"bankVolumeM3\":" + optNum(r.bankVolumeM3) +
           ",\"looseSpoilVolumeM3\":" + optNum(r.looseSpoilVolumeM3) +
           ",\"depthFractionOfLimit\":" + optNum(r.depthFractionOfLimit) +
           ",\"setbackFractionOfMinimum\":" + optNum(r.setbackFractionOfMinimum) +
           ",\"pumpCount\":" + optInt(r.pumpCount) +
           ",\"egressCount\":" + optInt(r.egressCount) + "}";
}
std::string trenchReportsCsv(const std::vector<TrenchReport>& rs) {
    std::string out =
        "id,verdict,topWidthM,bankVolumeM3,looseSpoilVolumeM3,"
        "depthFractionOfLimit,setbackFractionOfMinimum,pumpCount,egressCount\n";
    for (const auto& r : rs)
        out += csvField(r.id) + "," + toString(r.verdict) + "," + optNum(r.topWidthM) +
               "," + optNum(r.bankVolumeM3) + "," + optNum(r.looseSpoilVolumeM3) +
               "," + optNum(r.depthFractionOfLimit) + "," +
               optNum(r.setbackFractionOfMinimum) + "," + optInt(r.pumpCount) + "," +
               optInt(r.egressCount) + "\n";
    return out;
}

}  // namespace lumen::led26
