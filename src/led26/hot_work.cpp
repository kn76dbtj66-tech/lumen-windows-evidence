// LUMEN led26 hot-work planning implementation. Demo/planning
// only: clearance/flux/permit arithmetic, no ignition, no hot-work
// permit or certification (see hot_work.hpp).
#include "lumen/led26/hot_work.hpp"

namespace lumen::led26 {
namespace {
std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
}  // namespace

std::optional<double> clearanceFractionOfMinimum(double clearanceM, double minimumM) {
    if (!nonNegativeFinite(clearanceM) || !positiveFinite(minimumM))
        return std::nullopt;
    return clearanceM / minimumM;
}
std::optional<double> radiantHeatFluxKwM2(double powerKw, double distanceM,
                                          double radiantFraction) {
    if (!nonNegativeFinite(powerKw) || !positiveFinite(distanceM) ||
        !finiteIn(radiantFraction, 0.0, 1.0))
        return std::nullopt;
    return radiantFraction * powerKw / (4.0 * kPi * distanceM * distanceM);
}
std::optional<double> distanceForHeatFluxM(double powerKw, double targetKwM2,
                                           double radiantFraction) {
    if (!positiveFinite(powerKw) || !positiveFinite(targetKwM2) ||
        !finiteIn(radiantFraction, 0.0, 1.0) || radiantFraction == 0.0)
        return std::nullopt;
    return std::sqrt(radiantFraction * powerKw / (4.0 * kPi * targetKwM2));
}
std::optional<double> weldHeatInputKjMm(double voltageV, double currentA,
                                        double efficiency, double travelMmMin) {
    if (!positiveFinite(voltageV) || !positiveFinite(currentA) ||
        !finiteIn(efficiency, 0.0, 1.0) || efficiency == 0.0 ||
        !positiveFinite(travelMmMin))
        return std::nullopt;
    return voltageV * currentA * efficiency * 60.0 / (travelMmMin * 1000.0);
}
std::optional<double> fuelGasUsedLitres(double flowLitresMin, double minutes) {
    if (!nonNegativeFinite(flowLitresMin) || !nonNegativeFinite(minutes))
        return std::nullopt;
    return flowLitresMin * minutes;
}
std::optional<double> fuelGasMinutes(double cylinderLitres, double flowLitresMin) {
    if (!nonNegativeFinite(cylinderLitres) || !positiveFinite(flowLitresMin))
        return std::nullopt;
    return cylinderLitres / flowLitresMin;
}
std::optional<std::int64_t> extinguisherCount(double areaM2, double coverageM2Each) {
    if (!nonNegativeFinite(areaM2) || !positiveFinite(coverageM2Each))
        return std::nullopt;
    if (areaM2 == 0.0) return std::int64_t{0};
    return static_cast<std::int64_t>(std::ceil(areaM2 / coverageM2Each));
}
std::optional<double> fumeCaptureAirflowM3H(double captureVelocityMps,
                                            double hoodFaceAreaM2) {
    if (!nonNegativeFinite(captureVelocityMps) || !positiveFinite(hoodFaceAreaM2))
        return std::nullopt;
    return captureVelocityMps * hoodFaceAreaM2 * 3600.0;
}
std::optional<double> coolingTimeMinutes(double startC, double targetC,
                                         double ambientC, double tauMinutes) {
    if (!std::isfinite(startC) || !std::isfinite(targetC) ||
        !std::isfinite(ambientC) || !positiveFinite(tauMinutes) ||
        targetC <= ambientC || targetC > startC)
        return std::nullopt;
    if (targetC == startC) return 0.0;
    return tauMinutes * std::log((startC - ambientC) / (targetC - ambientC));
}
std::optional<double> fireWatchShortfallMinutes(double plannedMinutes,
                                                double minimumMinutes) {
    if (!nonNegativeFinite(plannedMinutes) || !nonNegativeFinite(minimumMinutes))
        return std::nullopt;
    return std::max(0.0, minimumMinutes - plannedMinutes);
}

const char* toString(HotWorkVerdict v) {
    switch (v) {
        case HotWorkVerdict::Indeterminate: return "indeterminate";
        case HotWorkVerdict::ExceedsCallerLimitsPlanning:
            return "exceeds-caller-limits-planning";
        case HotWorkVerdict::PermitIncompletePlanning:
            return "permit-incomplete-planning";
        case HotWorkVerdict::ConditionalStraddle: return "conditional-straddle";
        case HotWorkVerdict::WithinCallerLimitsPlanning:
            return "within-caller-limits-planning";
    }
    return "indeterminate";
}
int hotWorkVerdictRank(HotWorkVerdict v) {
    switch (v) {
        case HotWorkVerdict::Indeterminate: return 0;
        case HotWorkVerdict::ExceedsCallerLimitsPlanning: return 1;
        case HotWorkVerdict::PermitIncompletePlanning: return 2;
        case HotWorkVerdict::ConditionalStraddle: return 3;
        case HotWorkVerdict::WithinCallerLimitsPlanning: return 4;
    }
    return 0;
}

HotWorkReport assessHotWork(const HotWorkInput& in) {
    HotWorkReport r;
    r.id = in.id;
    bool unknown = false, exceeds = false, incomplete = false, straddle = false;
    auto err = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
        unknown = true;
    };
    const double u = in.uncertaintyFraction.value_or(0.0);
    if (!finiteIn(u, 0.0, 1.0) || u >= 1.0)
        err("hotwork.uncertainty-invalid", "uncertainty fraction must be in [0,1)");

    auto needNonNeg = [&](const std::optional<double>& v, const char* code,
                          const char* msg) {
        if (!v || !nonNegativeFinite(*v)) err(code, msg);
    };
    auto needPos = [&](const std::optional<double>& v, const char* code,
                       const char* msg) {
        if (!v || !positiveFinite(*v)) err(code, msg);
    };
    needNonNeg(in.clearanceM, "hotwork.clearance-unknown", "clearance unknown/invalid");
    needNonNeg(in.sourcePowerKw, "hotwork.power-unknown", "source power unknown/invalid");
    if (!in.radiantFraction || !finiteIn(*in.radiantFraction, 0.0, 1.0))
        err("hotwork.radiant-fraction-unknown", "caller radiant fraction unknown/invalid");
    needPos(in.combustibleDistanceM, "hotwork.distance-unknown",
            "combustible distance unknown/invalid");
    needNonNeg(in.windMps, "hotwork.wind-unknown", "wind speed unknown/invalid");
    needNonNeg(in.fireWatchPlannedMinutes, "hotwork.fire-watch-unknown",
               "planned fire-watch minutes unknown/invalid");
    if (!in.flammablesRemovedOrCovered)
        err("hotwork.flammables-unknown", "flammables state unknown; never assumed clear");
    if (!in.extinguisherPresent)
        err("hotwork.extinguisher-unknown", "extinguisher state unknown; never assumed present");
    if (!in.fireWatchAssigned)
        err("hotwork.fire-watch-assigned-unknown", "fire-watch assignment unknown");
    needPos(in.minClearanceM, "hotwork.clearance-limit-missing",
            "caller minimum clearance required");
    needPos(in.maxHeatFluxKwM2, "hotwork.flux-limit-missing",
            "caller maximum heat flux required");
    needPos(in.maxWindMps, "hotwork.wind-limit-missing", "caller maximum wind required");
    needNonNeg(in.minFireWatchMinutes, "hotwork.fire-watch-limit-missing",
               "caller minimum fire-watch minutes required");

    if (!unknown) {
        r.clearanceFractionOfMinimum =
            clearanceFractionOfMinimum(*in.clearanceM, *in.minClearanceM);
        r.heatFluxKwM2 = radiantHeatFluxKwM2(*in.sourcePowerKw, *in.combustibleDistanceM,
                                             *in.radiantFraction);
        r.heatFluxFractionOfLimit = *r.heatFluxKwM2 / *in.maxHeatFluxKwM2;
        r.windFractionOfLimit = *in.windMps / *in.maxWindMps;
        r.fireWatchShortfallMinutes =
            fireWatchShortfallMinutes(*in.fireWatchPlannedMinutes, *in.minFireWatchMinutes);

        const double cf = *r.clearanceFractionOfMinimum;
        if (cf * (1.0 + u) < 1.0) {
            exceeds = true;
            addIssue(r.issues, Severity::Warning, "hotwork.clearance-short",
                     "clearance below caller minimum", in.id);
        } else if (cf * (1.0 - u) < 1.0) {
            straddle = true;
            addIssue(r.issues, Severity::Warning, "hotwork.clearance-straddle",
                     "clearance interval crosses caller minimum", in.id);
        }
        auto overCheck = [&](double fraction, const char* over, const char* strad,
                             const char* msg) {
            if (fraction * (1.0 - u) > 1.0) {
                exceeds = true;
                addIssue(r.issues, Severity::Warning, over, msg, in.id);
            } else if (fraction * (1.0 + u) > 1.0) {
                straddle = true;
                addIssue(r.issues, Severity::Warning, strad, msg, in.id);
            }
        };
        overCheck(*r.heatFluxFractionOfLimit, "hotwork.flux-over-limit",
                  "hotwork.flux-straddle", "heat flux vs caller maximum");
        overCheck(*r.windFractionOfLimit, "hotwork.wind-over-limit",
                  "hotwork.wind-straddle", "wind vs caller maximum");

        auto permit = [&](bool present, const char* code, const char* msg) {
            if (!present) {
                incomplete = true;
                addIssue(r.issues, Severity::Warning, code, msg, in.id);
            }
        };
        permit(*in.flammablesRemovedOrCovered, "hotwork.flammables-present",
               "flammables known not removed/covered");
        permit(*in.extinguisherPresent, "hotwork.extinguisher-absent",
               "extinguisher known-absent");
        permit(*in.fireWatchAssigned, "hotwork.fire-watch-unassigned",
               "fire watch known-unassigned");
        if (*r.fireWatchShortfallMinutes > 0.0) {
            incomplete = true;
            addIssue(r.issues, Severity::Warning, "hotwork.fire-watch-short",
                     "planned fire watch below caller minimum", in.id);
        }
    }
    r.verdict = unknown    ? HotWorkVerdict::Indeterminate
                : exceeds  ? HotWorkVerdict::ExceedsCallerLimitsPlanning
                : incomplete ? HotWorkVerdict::PermitIncompletePlanning
                : straddle ? HotWorkVerdict::ConditionalStraddle
                           : HotWorkVerdict::WithinCallerLimitsPlanning;
    return r;
}
std::vector<HotWorkReport> assessHotWorkBatch(const std::vector<HotWorkInput>& ins) {
    std::vector<HotWorkReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessHotWork(in));
    return out;
}
std::optional<HotWorkVerdict> worstHotWorkVerdict(const std::vector<HotWorkReport>& rs) {
    if (rs.empty()) return std::nullopt;
    HotWorkVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (hotWorkVerdictRank(r.verdict) < hotWorkVerdictRank(worst)) worst = r.verdict;
    return worst;
}
std::string hotWorkReportJson(const HotWorkReport& r) {
    return std::string("{\"id\":\"") + jsonEscape(r.id) + "\",\"verdict\":\"" +
           toString(r.verdict) + "\",\"clearanceFractionOfMinimum\":" +
           optNum(r.clearanceFractionOfMinimum) + ",\"heatFluxKwM2\":" +
           optNum(r.heatFluxKwM2) + ",\"heatFluxFractionOfLimit\":" +
           optNum(r.heatFluxFractionOfLimit) + ",\"windFractionOfLimit\":" +
           optNum(r.windFractionOfLimit) + ",\"fireWatchShortfallMinutes\":" +
           optNum(r.fireWatchShortfallMinutes) + "}";
}
std::string hotWorkReportsCsv(const std::vector<HotWorkReport>& rs) {
    std::string out =
        "id,verdict,clearanceFractionOfMinimum,heatFluxKwM2,"
        "heatFluxFractionOfLimit,windFractionOfLimit,fireWatchShortfallMinutes\n";
    for (const auto& r : rs)
        out += csvField(r.id) + "," + toString(r.verdict) + "," +
               optNum(r.clearanceFractionOfMinimum) + "," + optNum(r.heatFluxKwM2) +
               "," + optNum(r.heatFluxFractionOfLimit) + "," +
               optNum(r.windFractionOfLimit) + "," +
               optNum(r.fireWatchShortfallMinutes) + "\n";
    return out;
}

}  // namespace lumen::led26
