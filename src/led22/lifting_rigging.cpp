// LUMEN led22 lifting/rigging planning. Demo only; not certification.
#include "lumen/led22/lifting_rigging.hpp"

namespace lumen::led22 {

static bool validAngle(double deg) { return finiteIn(deg, 0.0, 90.0) && deg > 0.0; }

std::optional<double> slingAngleFactor(double angleDeg) {
    if (!validAngle(angleDeg)) return std::nullopt;
    return 1.0 / std::sin(degToRad(angleDeg));
}
std::optional<double> slingLegTensionKg(double loadKg, int legs,
                                        double angleDeg) {
    const auto f = slingAngleFactor(angleDeg);
    if (!f || !nonNegativeFinite(loadKg) || legs < 1) return std::nullopt;
    return loadKg / legs * *f;
}
std::optional<double> maxLoadForSlingsKg(double legWllKg, int legs,
                                         double angleDeg) {
    if (!positiveFinite(legWllKg) || legs < 1 || !validAngle(angleDeg))
        return std::nullopt;
    return legWllKg * legs * std::sin(degToRad(angleDeg));
}
std::optional<double> minSlingAngleDeg(double loadKg, int legs,
                                       double legWllKg) {
    if (!nonNegativeFinite(loadKg) || legs < 1 || !positiveFinite(legWllKg))
        return std::nullopt;
    const double s = loadKg / (legs * legWllKg);
    if (s > 1.0) return std::nullopt;  // overloaded even vertical
    return radToDeg(std::asin(s));
}
std::optional<std::pair<double, double>> twoLegTensionsKg(double loadKg,
                                                          double angleADeg,
                                                          double angleBDeg) {
    if (!nonNegativeFinite(loadKg) || !validAngle(angleADeg) ||
        !validAngle(angleBDeg))
        return std::nullopt;
    const double a = degToRad(angleADeg), b = degToRad(angleBDeg);
    const double denom = std::sin(a + b);
    if (denom <= 1e-12) return std::nullopt;
    return std::pair{loadKg * std::cos(b) / denom,
                     loadKg * std::cos(a) / denom};
}
std::optional<double> cogShareKg(double loadKg, double spanM,
                                 double cogFromAM) {
    if (!nonNegativeFinite(loadKg) || !positiveFinite(spanM) ||
        !finiteIn(cogFromAM, 0.0, spanM))
        return std::nullopt;
    return loadKg * (spanM - cogFromAM) / spanM;
}

const char* toString(Hitch h) {
    switch (h) {
        case Hitch::Vertical: return "vertical";
        case Hitch::Choker: return "choker";
        case Hitch::Basket: return "basket";
    }
    return "vertical";
}
std::optional<Hitch> parseHitch(const std::string& s) {
    if (s == "vertical") return Hitch::Vertical;
    if (s == "choker") return Hitch::Choker;
    if (s == "basket") return Hitch::Basket;
    return std::nullopt;
}
double hitchFactor(Hitch h) {
    switch (h) {
        case Hitch::Vertical: return 1.0;
        case Hitch::Choker: return 0.8;
        case Hitch::Basket: return 2.0;
    }
    return 0.0;
}

const char* toString(SlingMaterial m) {
    switch (m) {
        case SlingMaterial::WireRope: return "wire-rope";
        case SlingMaterial::Chain: return "chain";
        case SlingMaterial::SyntheticWeb: return "synthetic-web";
    }
    return "wire-rope";
}
std::optional<SlingMaterial> parseSlingMaterial(const std::string& s) {
    if (s == "wire-rope") return SlingMaterial::WireRope;
    if (s == "chain") return SlingMaterial::Chain;
    if (s == "synthetic-web") return SlingMaterial::SyntheticWeb;
    return std::nullopt;
}
std::optional<double> temperatureFactor(SlingMaterial m, double tempC) {
    if (!finiteIn(tempC, -60.0, 600.0)) return std::nullopt;
    // Illustrative breakpoints (tempC, factor) per material.
    static const double kWire[][2] = {{-40, 1.0}, {100, 1.0}, {200, 0.9},
                                      {300, 0.75}, {400, 0.5}};
    static const double kChain[][2] = {{-40, 1.0}, {200, 1.0}, {300, 0.9},
                                       {400, 0.75}, {500, 0.5}};
    static const double kWeb[][2] = {{-40, 1.0}, {60, 1.0}, {80, 0.8},
                                     {100, 0.5}, {120, 0.0}};
    const double (*t)[2] = m == SlingMaterial::WireRope ? kWire
                           : m == SlingMaterial::Chain  ? kChain
                                                        : kWeb;
    const int n = 5;
    if (tempC <= t[0][0]) return t[0][1];
    for (int i = 1; i < n; ++i) {
        if (tempC <= t[i][0]) {
            const double f = (tempC - t[i - 1][0]) / (t[i][0] - t[i - 1][0]);
            return lerp(t[i - 1][1], t[i][1], f);
        }
    }
    return t[n - 1][1];
}
std::optional<double> bendEfficiency(double diameterRatio) {
    if (!positiveFinite(diameterRatio)) return std::nullopt;
    static const double kTable[][2] = {{1, 0.50}, {2, 0.65}, {4, 0.80},
                                       {6, 0.88}, {10, 0.95}, {20, 1.00}};
    if (diameterRatio <= kTable[0][0]) return kTable[0][1];
    for (int i = 1; i < 6; ++i) {
        if (diameterRatio <= kTable[i][0]) {
            const double f = (diameterRatio - kTable[i - 1][0]) /
                             (kTable[i][0] - kTable[i - 1][0]);
            return lerp(kTable[i - 1][1], kTable[i][1], f);
        }
    }
    return 1.0;
}
std::optional<double> effectiveWllKg(double ratedWllKg, Hitch hitch,
                                     SlingMaterial material, double tempC,
                                     std::optional<double> diameterRatio) {
    const auto tf = temperatureFactor(material, tempC);
    if (!positiveFinite(ratedWllKg) || !tf) return std::nullopt;
    double wll = ratedWllKg * hitchFactor(hitch) * *tf;
    if (diameterRatio) {
        const auto be = bendEfficiency(*diameterRatio);
        if (!be) return std::nullopt;
        wll *= *be;
    }
    return wll;
}

bool chartValid(const std::vector<ChartPoint>& chart) {
    if (chart.size() < 2) return false;
    for (std::size_t i = 0; i < chart.size(); ++i) {
        if (!positiveFinite(chart[i].radiusM) ||
            !positiveFinite(chart[i].capacityKg))
            return false;
        if (i > 0 && chart[i].radiusM <= chart[i - 1].radiusM) return false;
    }
    return true;
}
std::optional<double> chartCapacityKg(const std::vector<ChartPoint>& chart,
                                      double radiusM) {
    if (!chartValid(chart) || !positiveFinite(radiusM)) return std::nullopt;
    if (radiusM < chart.front().radiusM || radiusM > chart.back().radiusM)
        return std::nullopt;  // never extrapolated
    for (std::size_t i = 1; i < chart.size(); ++i) {
        if (radiusM <= chart[i].radiusM) {
            const double f = (radiusM - chart[i - 1].radiusM) /
                             (chart[i].radiusM - chart[i - 1].radiusM);
            return lerp(chart[i - 1].capacityKg, chart[i].capacityKg, f);
        }
    }
    return chart.back().capacityKg;
}
std::optional<double> chartUtilisation(const std::vector<ChartPoint>& chart,
                                       double radiusM, double loadKg) {
    const auto cap = chartCapacityKg(chart, radiusM);
    if (!cap || !nonNegativeFinite(loadKg)) return std::nullopt;
    return loadKg / *cap;
}

std::optional<double> dynamicLoadKg(double loadKg, double accelMs2) {
    if (!nonNegativeFinite(loadKg) || !std::isfinite(accelMs2) ||
        accelMs2 <= -kGravity)
        return std::nullopt;
    return loadKg * (kGravity + accelMs2) / kGravity;
}
std::optional<double> windOnLoadN(double windMs, double areaM2,
                                  double dragCoeff, double airDensity) {
    if (!nonNegativeFinite(windMs) || !nonNegativeFinite(areaM2) ||
        !positiveFinite(dragCoeff) || !positiveFinite(airDensity))
        return std::nullopt;
    return 0.5 * airDensity * windMs * windMs * areaM2 * dragCoeff;
}
std::optional<double> hangAngleShiftDeg(double windForceN, double loadKg) {
    if (!nonNegativeFinite(windForceN) || !positiveFinite(loadKg))
        return std::nullopt;
    return radToDeg(std::atan(windForceN / (loadKg * kGravity)));
}

std::optional<double> bearingPressureKpa(double padLoadKg, double padAreaM2) {
    if (!nonNegativeFinite(padLoadKg) || !positiveFinite(padAreaM2))
        return std::nullopt;
    return padLoadKg * kGravity / padAreaM2 / 1000.0;
}
std::optional<double> requiredPadAreaM2(double padLoadKg,
                                        double allowableKpa) {
    if (!nonNegativeFinite(padLoadKg) || !positiveFinite(allowableKpa))
        return std::nullopt;
    return padLoadKg * kGravity / (allowableKpa * 1000.0);
}
std::optional<double> worstPadLoadKg(double totalKg, double momentKgM,
                                     double spreadM) {
    if (!nonNegativeFinite(totalKg) || !nonNegativeFinite(momentKgM) ||
        !positiveFinite(spreadM))
        return std::nullopt;
    return totalKg / 2.0 + momentKgM / spreadM;
}

const char* toString(LiftVerdict v) {
    switch (v) {
        case LiftVerdict::Indeterminate: return "indeterminate";
        case LiftVerdict::WithinPlanningLimits: return "within-planning-limits";
        case LiftVerdict::MarginLow: return "margin-low";
        case LiftVerdict::OverloadPlanning: return "overload-planning";
    }
    return "indeterminate";
}
int liftVerdictRank(LiftVerdict v) {
    switch (v) {
        case LiftVerdict::WithinPlanningLimits: return 0;
        case LiftVerdict::MarginLow: return 1;
        case LiftVerdict::OverloadPlanning: return 2;
        case LiftVerdict::Indeterminate: return 3;  // unknown is worst
    }
    return 3;
}

LiftReport assessLift(const LiftInput& in) {
    LiftReport r;
    r.id = in.id;
    auto missing = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
    };
    if (!in.loadKg || !positiveFinite(*in.loadKg))
        missing("lift.unknown-load", "load mass unknown");
    if (!in.legs || *in.legs < 1)
        missing("lift.unknown-legs", "sling leg count unknown");
    if (!in.slingAngleDeg || !validAngle(*in.slingAngleDeg))
        missing("lift.unknown-angle", "sling angle unknown/invalid");
    if (!in.legWllKg || !positiveFinite(*in.legWllKg))
        missing("lift.unknown-wll", "leg WLL unknown");
    if (!in.hitch) missing("lift.unknown-hitch", "hitch unknown");
    if (!in.material) missing("lift.unknown-material", "sling material unknown");
    if (!in.tempC || !finiteIn(*in.tempC, -60.0, 600.0))
        missing("lift.unknown-temperature", "temperature unknown");
    if (!chartValid(in.chart))
        missing("lift.unknown-chart", "load chart unknown/invalid");
    if (!in.radiusM || !positiveFinite(*in.radiusM))
        missing("lift.unknown-radius", "lift radius unknown");
    if (!in.padLoadKg || !nonNegativeFinite(*in.padLoadKg))
        missing("lift.unknown-pad-load", "outrigger pad load unknown");
    if (!in.padAreaM2 || !positiveFinite(*in.padAreaM2))
        missing("lift.unknown-pad-area", "pad area unknown");
    if (!in.groundAllowableKpa || !positiveFinite(*in.groundAllowableKpa))
        missing("lift.unknown-ground", "ground allowable pressure unknown");
    if (!finiteIn(in.marginThreshold, 0.0, 1.0) || in.marginThreshold <= 0.0)
        missing("lift.invalid-threshold", "margin threshold invalid");
    if (hasErrors(r.issues)) return r;  // Indeterminate, never safe

    r.legTensionKg =
        slingLegTensionKg(*in.loadKg, *in.legs, *in.slingAngleDeg);
    r.effectiveWllKg =
        effectiveWllKg(*in.legWllKg, *in.hitch, *in.material, *in.tempC);
    r.chartUtilisation = chartUtilisation(in.chart, *in.radiusM, *in.loadKg);
    r.bearingKpa = bearingPressureKpa(*in.padLoadKg, *in.padAreaM2);
    if (!r.legTensionKg || !r.effectiveWllKg || *r.effectiveWllKg <= 0.0 ||
        !r.bearingKpa) {
        addIssue(r.issues, Severity::Error, "lift.nonfinite-result",
                 "computed lift values unknown; indeterminate", in.id);
        return r;
    }
    r.slingUtilisation = *r.legTensionKg / *r.effectiveWllKg;
    if (!r.chartUtilisation) {
        // Radius outside the chart: capacity unknown, never assumed.
        addIssue(r.issues, Severity::Error, "lift.radius-outside-chart",
                 "radius outside load chart; capacity unknown", in.id);
        return r;  // Indeterminate
    }
    const double groundUtil = *r.bearingKpa / *in.groundAllowableKpa;
    const double worst = std::max(
        {*r.slingUtilisation, *r.chartUtilisation, groundUtil});
    if (worst > 1.0) {
        r.verdict = LiftVerdict::OverloadPlanning;
        addIssue(r.issues, Severity::Warning, "lift.overload",
                 "sling, chart or ground over its planning limit", in.id);
    } else if (worst > in.marginThreshold) {
        r.verdict = LiftVerdict::MarginLow;
        addIssue(r.issues, Severity::Warning, "lift.margin-low",
                 "utilisation above planning margin threshold", in.id);
    } else {
        r.verdict = LiftVerdict::WithinPlanningLimits;
    }
    return r;
}
std::vector<LiftReport> assessLiftBatch(const std::vector<LiftInput>& ins) {
    std::vector<LiftReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessLift(in));
    return out;
}
std::optional<LiftVerdict> worstLiftVerdict(
    const std::vector<LiftReport>& rs) {
    if (rs.empty()) return std::nullopt;
    LiftVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (liftVerdictRank(r.verdict) > liftVerdictRank(worst))
            worst = r.verdict;
    return worst;
}
static std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
std::string liftReportJson(const LiftReport& r) {
    std::string s = "{\"id\":\"" + jsonEscape(r.id) + "\",\"verdict\":\"" +
                    toString(r.verdict) + "\"";
    s += ",\"legTensionKg\":" + optNum(r.legTensionKg);
    s += ",\"effectiveWllKg\":" + optNum(r.effectiveWllKg);
    s += ",\"slingUtilisation\":" + optNum(r.slingUtilisation);
    s += ",\"chartUtilisation\":" + optNum(r.chartUtilisation);
    s += ",\"bearingKpa\":" + optNum(r.bearingKpa);
    s += ",\"issues\":" + std::to_string(r.issues.size()) + "}";
    return s;
}
std::string liftReportsCsv(const std::vector<LiftReport>& rs) {
    std::string s = "id,verdict,legTensionKg,effectiveWllKg,"
                    "slingUtilisation,chartUtilisation,bearingKpa,issues\n";
    for (const auto& r : rs) {
        s += csvField(r.id) + "," + toString(r.verdict) + "," +
             (r.legTensionKg ? num(*r.legTensionKg) : "") + "," +
             (r.effectiveWllKg ? num(*r.effectiveWllKg) : "") + "," +
             (r.slingUtilisation ? num(*r.slingUtilisation) : "") + "," +
             (r.chartUtilisation ? num(*r.chartUtilisation) : "") + "," +
             (r.bearingKpa ? num(*r.bearingKpa) : "") + "," +
             std::to_string(r.issues.size()) + "\n";
    }
    return s;
}

}  // namespace lumen::led22
