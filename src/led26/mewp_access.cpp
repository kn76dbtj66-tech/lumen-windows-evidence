// LUMEN led26 powered-access (MEWP) planning implementation.
// Demo/planning only: load/ground/wind arithmetic, no machine is
// driven or lifted, no authorisation (see mewp_access.hpp).
#include "lumen/led26/mewp_access.hpp"

namespace lumen::led26 {
namespace {
std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
}  // namespace

std::optional<double> platformLoadKg(std::int64_t crewCount, double massPerCrewKg,
                                     double toolsKg, double materialsKg) {
    if (crewCount < 0 || !nonNegativeFinite(massPerCrewKg) ||
        !nonNegativeFinite(toolsKg) || !nonNegativeFinite(materialsKg) ||
        (crewCount > 0 && massPerCrewKg == 0.0))
        return std::nullopt;
    return static_cast<double>(crewCount) * massPerCrewKg + toolsKg + materialsKg;
}
std::optional<double> loadFractionOfRated(double loadKg, double ratedKg) {
    if (!nonNegativeFinite(loadKg) || !positiveFinite(ratedKg)) return std::nullopt;
    return loadKg / ratedKg;
}
std::optional<double> groundPressureKPa(double totalMassKg, std::int64_t padCount,
                                        double padAreaM2) {
    if (!positiveFinite(totalMassKg) || padCount <= 0 || !positiveFinite(padAreaM2))
        return std::nullopt;
    return totalMassKg * kGravity /
           (static_cast<double>(padCount) * padAreaM2) / 1000.0;
}
std::optional<double> requiredPadAreaM2(double totalMassKg, std::int64_t padCount,
                                        double groundLimitKPa) {
    if (!positiveFinite(totalMassKg) || padCount <= 0 || !positiveFinite(groundLimitKPa))
        return std::nullopt;
    return totalMassKg * kGravity /
           (static_cast<double>(padCount) * groundLimitKPa * 1000.0);
}
std::optional<double> windSailForceN(double windMps, double sailAreaM2,
                                     double dragCoefficient, double airDensityKgM3) {
    if (!nonNegativeFinite(windMps) || !nonNegativeFinite(sailAreaM2) ||
        !nonNegativeFinite(dragCoefficient) || !positiveFinite(airDensityKgM3))
        return std::nullopt;
    return 0.5 * airDensityKgM3 * windMps * windMps * sailAreaM2 * dragCoefficient;
}
std::optional<double> overturningMomentNm(double forceN, double heightM) {
    if (!nonNegativeFinite(forceN) || !nonNegativeFinite(heightM))
        return std::nullopt;
    return forceN * heightM;
}
std::optional<double> restoringMomentNm(double massKg, double halfBaseM) {
    if (!positiveFinite(massKg) || !positiveFinite(halfBaseM)) return std::nullopt;
    return massKg * kGravity * halfBaseM;
}
std::optional<double> stabilityRatio(double restoringNm, double overturningNm) {
    if (!nonNegativeFinite(restoringNm) || !nonNegativeFinite(overturningNm) ||
        overturningNm == 0.0)
        return std::nullopt;  // unbounded, never a finite invented ratio
    return restoringNm / overturningNm;
}
std::optional<double> boomHeightM(double boomLengthM, double angleDeg) {
    if (!positiveFinite(boomLengthM) || !finiteIn(angleDeg, 0.0, 90.0))
        return std::nullopt;
    return boomLengthM * std::sin(degToRad(angleDeg));
}
std::optional<double> boomOutreachM(double boomLengthM, double angleDeg) {
    if (!positiveFinite(boomLengthM) || !finiteIn(angleDeg, 0.0, 90.0))
        return std::nullopt;
    return boomLengthM * std::cos(degToRad(angleDeg));
}
std::optional<double> workingHeightM(double platformHeightM, double reachAllowanceM) {
    if (!nonNegativeFinite(platformHeightM) || !nonNegativeFinite(reachAllowanceM))
        return std::nullopt;
    return platformHeightM + reachAllowanceM;
}
std::optional<double> slopePercent(double riseM, double runM) {
    if (!nonNegativeFinite(riseM) || !positiveFinite(runM)) return std::nullopt;
    return 100.0 * riseM / runM;
}
std::optional<double> batteryRuntimeHours(double capacityWh, double usableFraction,
                                          double averagePowerW) {
    if (!positiveFinite(capacityWh) || !finiteIn(usableFraction, 0.0, 1.0) ||
        usableFraction == 0.0 || !positiveFinite(averagePowerW))
        return std::nullopt;
    return capacityWh * usableFraction / averagePowerW;
}

const char* toString(MewpVerdict v) {
    switch (v) {
        case MewpVerdict::Indeterminate: return "indeterminate";
        case MewpVerdict::ExceedsCallerLimitsPlanning:
            return "exceeds-caller-limits-planning";
        case MewpVerdict::AssessmentIncompletePlanning:
            return "assessment-incomplete-planning";
        case MewpVerdict::ConditionalStraddle: return "conditional-straddle";
        case MewpVerdict::WithinCallerLimitsPlanning:
            return "within-caller-limits-planning";
    }
    return "indeterminate";
}
int mewpVerdictRank(MewpVerdict v) {
    switch (v) {
        case MewpVerdict::Indeterminate: return 0;
        case MewpVerdict::ExceedsCallerLimitsPlanning: return 1;
        case MewpVerdict::AssessmentIncompletePlanning: return 2;
        case MewpVerdict::ConditionalStraddle: return 3;
        case MewpVerdict::WithinCallerLimitsPlanning: return 4;
    }
    return 0;
}

MewpReport assessMewp(const MewpInput& in) {
    MewpReport r;
    r.id = in.id;
    bool unknown = false, exceeds = false, incomplete = false, straddle = false;
    auto err = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
        unknown = true;
    };
    const double u = in.uncertaintyFraction.value_or(0.0);
    if (!finiteIn(u, 0.0, 1.0) || u >= 1.0)
        err("mewp.uncertainty-invalid", "uncertainty fraction must be in [0,1)");

    auto needNonNeg = [&](const std::optional<double>& v, const char* code,
                          const char* msg) {
        if (!v || !nonNegativeFinite(*v)) err(code, msg);
    };
    auto needPos = [&](const std::optional<double>& v, const char* code,
                       const char* msg) {
        if (!v || !positiveFinite(*v)) err(code, msg);
    };
    needNonNeg(in.platformLoadKg, "mewp.load-unknown", "platform load unknown/invalid");
    needPos(in.totalMassKg, "mewp.mass-unknown", "total mass unknown/invalid");
    if (!in.padCount || *in.padCount <= 0)
        err("mewp.pads-unknown", "pad count unknown/invalid");
    needPos(in.padAreaM2, "mewp.pad-area-unknown", "pad area unknown/invalid");
    needNonNeg(in.windMps, "mewp.wind-unknown", "wind speed unknown/invalid");
    needNonNeg(in.slopePercent, "mewp.slope-unknown", "ground slope unknown/invalid");
    needNonNeg(in.overheadClearanceM, "mewp.clearance-unknown",
               "overhead clearance unknown/invalid");
    if (!in.groundAssessed)
        err("mewp.ground-unknown", "ground assessment unknown; never assumed done");
    if (!in.operatorAuthorised)
        err("mewp.operator-unknown", "operator authorisation unknown");
    needPos(in.ratedCapacityKg, "mewp.rated-missing",
            "caller rated capacity required");
    needPos(in.groundLimitKPa, "mewp.ground-limit-missing",
            "caller ground-bearing limit required");
    needPos(in.maxWindMps, "mewp.wind-limit-missing", "caller maximum wind required");
    needPos(in.maxSlopePercent, "mewp.slope-limit-missing",
            "caller maximum slope required");
    needPos(in.minOverheadClearanceM, "mewp.clearance-limit-missing",
            "caller minimum overhead clearance required");

    // Sail context is reported only; partial context is a warning,
    // never silently completed and never credited in the verdict.
    const bool anySail = in.sailAreaM2 || in.dragCoefficient || in.airDensityKgM3 ||
                         in.sailHeightM || in.halfBaseM;
    const bool allSail = in.sailAreaM2 && in.dragCoefficient && in.airDensityKgM3 &&
                         in.sailHeightM && in.halfBaseM && in.windMps && in.totalMassKg;
    if (anySail && !allSail)
        addIssue(r.issues, Severity::Warning, "mewp.sail-context-partial",
                 "partial sail context; force/stability not reported", in.id);
    if (allSail) {
        r.windSailForceN = windSailForceN(*in.windMps, *in.sailAreaM2,
                                          *in.dragCoefficient, *in.airDensityKgM3);
        if (r.windSailForceN) {
            const auto over = overturningMomentNm(*r.windSailForceN, *in.sailHeightM);
            const auto rest = restoringMomentNm(*in.totalMassKg, *in.halfBaseM);
            if (over && rest) {
                r.stabilityRatio = stabilityRatio(*rest, *over);
                if (!r.stabilityRatio)
                    addIssue(r.issues, Severity::Warning, "mewp.stability-unbounded",
                             "zero overturning moment; ratio unbounded, not invented",
                             in.id);
            }
        }
    }

    if (!unknown) {
        r.loadFractionOfRated = loadFractionOfRated(*in.platformLoadKg, *in.ratedCapacityKg);
        r.groundPressureKPa =
            groundPressureKPa(*in.totalMassKg, *in.padCount, *in.padAreaM2);
        r.groundFractionOfLimit = *r.groundPressureKPa / *in.groundLimitKPa;
        r.windFractionOfLimit = *in.windMps / *in.maxWindMps;
        r.slopeFractionOfLimit = *in.slopePercent / *in.maxSlopePercent;
        r.clearanceFractionOfMinimum =
            *in.overheadClearanceM / *in.minOverheadClearanceM;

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
        overCheck(*r.loadFractionOfRated, "mewp.load-over-rated", "mewp.load-straddle",
                  "platform load vs caller rated capacity");
        overCheck(*r.groundFractionOfLimit, "mewp.ground-over-limit",
                  "mewp.ground-straddle", "ground pressure vs caller limit");
        overCheck(*r.windFractionOfLimit, "mewp.wind-over-limit", "mewp.wind-straddle",
                  "wind vs caller maximum");
        overCheck(*r.slopeFractionOfLimit, "mewp.slope-over-limit",
                  "mewp.slope-straddle", "slope vs caller maximum");
        const double cf = *r.clearanceFractionOfMinimum;
        if (cf * (1.0 + u) < 1.0) {
            exceeds = true;
            addIssue(r.issues, Severity::Warning, "mewp.clearance-short",
                     "overhead clearance below caller minimum", in.id);
        } else if (cf * (1.0 - u) < 1.0) {
            straddle = true;
            addIssue(r.issues, Severity::Warning, "mewp.clearance-straddle",
                     "clearance interval crosses caller minimum", in.id);
        }
        if (!*in.groundAssessed) {
            incomplete = true;
            addIssue(r.issues, Severity::Warning, "mewp.ground-unassessed",
                     "ground known-unassessed; assessment incomplete", in.id);
        }
        if (!*in.operatorAuthorised) {
            incomplete = true;
            addIssue(r.issues, Severity::Warning, "mewp.operator-unauthorised",
                     "operator known-unauthorised; assessment incomplete", in.id);
        }
    }
    r.verdict = unknown    ? MewpVerdict::Indeterminate
                : exceeds  ? MewpVerdict::ExceedsCallerLimitsPlanning
                : incomplete ? MewpVerdict::AssessmentIncompletePlanning
                : straddle ? MewpVerdict::ConditionalStraddle
                           : MewpVerdict::WithinCallerLimitsPlanning;
    return r;
}
std::vector<MewpReport> assessMewpBatch(const std::vector<MewpInput>& ins) {
    std::vector<MewpReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessMewp(in));
    return out;
}
std::optional<MewpVerdict> worstMewpVerdict(const std::vector<MewpReport>& rs) {
    if (rs.empty()) return std::nullopt;
    MewpVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (mewpVerdictRank(r.verdict) < mewpVerdictRank(worst)) worst = r.verdict;
    return worst;
}
std::string mewpReportJson(const MewpReport& r) {
    return std::string("{\"id\":\"") + jsonEscape(r.id) + "\",\"verdict\":\"" +
           toString(r.verdict) + "\",\"loadFractionOfRated\":" +
           optNum(r.loadFractionOfRated) + ",\"groundPressureKPa\":" +
           optNum(r.groundPressureKPa) + ",\"groundFractionOfLimit\":" +
           optNum(r.groundFractionOfLimit) + ",\"windFractionOfLimit\":" +
           optNum(r.windFractionOfLimit) + ",\"slopeFractionOfLimit\":" +
           optNum(r.slopeFractionOfLimit) + ",\"clearanceFractionOfMinimum\":" +
           optNum(r.clearanceFractionOfMinimum) + ",\"windSailForceN\":" +
           optNum(r.windSailForceN) + ",\"stabilityRatio\":" +
           optNum(r.stabilityRatio) + "}";
}
std::string mewpReportsCsv(const std::vector<MewpReport>& rs) {
    std::string out =
        "id,verdict,loadFractionOfRated,groundPressureKPa,groundFractionOfLimit,"
        "windFractionOfLimit,slopeFractionOfLimit,clearanceFractionOfMinimum,"
        "windSailForceN,stabilityRatio\n";
    for (const auto& r : rs)
        out += csvField(r.id) + "," + toString(r.verdict) + "," +
               optNum(r.loadFractionOfRated) + "," + optNum(r.groundPressureKPa) +
               "," + optNum(r.groundFractionOfLimit) + "," +
               optNum(r.windFractionOfLimit) + "," + optNum(r.slopeFractionOfLimit) +
               "," + optNum(r.clearanceFractionOfMinimum) + "," +
               optNum(r.windSailForceN) + "," + optNum(r.stabilityRatio) + "\n";
    return out;
}

}  // namespace lumen::led26
