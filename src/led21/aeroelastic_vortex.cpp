// LUMEN led21 aeroelastic vortex/galloping planning. Demo only.
#include "lumen/led21/aeroelastic_vortex.hpp"

namespace lumen::led21 {

const char* toString(SectionShape s) {
    switch (s) {
        case SectionShape::Circular: return "circular";
        case SectionShape::Square: return "square";
        case SectionShape::Rectangular: return "rectangular";
        case SectionShape::FlatPlate: return "flat-plate";
    }
    return "circular";
}
std::optional<SectionShape> parseSectionShape(const std::string& s) {
    if (s == "circular" || s == "round") return SectionShape::Circular;
    if (s == "square") return SectionShape::Square;
    if (s == "rectangular" || s == "rectangle") return SectionShape::Rectangular;
    if (s == "flat-plate" || s == "plate") return SectionShape::FlatPlate;
    return std::nullopt;  // unknown shape is never mapped to a default
}
double strouhalFor(SectionShape s) {
    switch (s) {
        case SectionShape::Circular: return 0.20;
        case SectionShape::Square: return 0.13;
        case SectionShape::Rectangular: return 0.15;
        case SectionShape::FlatPlate: return 0.14;
    }
    return 0.0;
}

double sheddingFrequencyHz(double st, double u, double d) {
    if (!positiveFinite(st) || !nonNegativeFinite(u) || !positiveFinite(d))
        return 0.0;
    return st * u / d;
}
double windSpeedForSheddingMs(double st, double f, double d) {
    if (!positiveFinite(st) || !nonNegativeFinite(f) || !positiveFinite(d))
        return 0.0;
    return f * d / st;
}
double diameterForSheddingM(double st, double u, double f) {
    if (!positiveFinite(st) || !nonNegativeFinite(u) || !positiveFinite(f))
        return 0.0;
    return st * u / f;
}
double naturalFrequencyHz(double k, double m) {
    if (!positiveFinite(k) || !positiveFinite(m)) return 0.0;
    return std::sqrt(k / m) / (2.0 * kPi);
}
double periodS(double f) { return positiveFinite(f) ? 1.0 / f : 0.0; }

double reducedVelocity(double u, double fn, double d) {
    if (!nonNegativeFinite(u) || !positiveFinite(fn) || !positiveFinite(d))
        return 0.0;
    return u / (fn * d);
}
double criticalWindSpeedMs(double fn, double d, double st) {
    if (!positiveFinite(fn) || !positiveFinite(d) || !positiveFinite(st))
        return 0.0;
    return fn * d / st;
}
SpeedBand lockInBandMs(double fn, double d, double st, double halfWidth) {
    const double uc = criticalWindSpeedMs(fn, d, st);
    if (uc <= 0.0 || !finiteIn(halfWidth, 0.0, 0.9)) return {};
    return {uc * (1.0 - halfWidth), uc * (1.0 + halfWidth)};
}
std::optional<bool> inLockInBand(double u, double fn, double d, double st,
                                 double halfWidth) {
    if (!nonNegativeFinite(u)) return std::nullopt;
    const SpeedBand band = lockInBandMs(fn, d, st, halfWidth);
    if (band.highMs <= 0.0) return std::nullopt;
    return u >= band.lowMs && u <= band.highMs;
}

double reynoldsNumber(double u, double d, double nu) {
    if (!nonNegativeFinite(u) || !positiveFinite(d) || !positiveFinite(nu))
        return 0.0;
    return u * d / nu;
}
const char* toString(FlowRegime r) {
    switch (r) {
        case FlowRegime::Subcritical: return "subcritical";
        case FlowRegime::Critical: return "critical";
        case FlowRegime::Supercritical: return "supercritical";
    }
    return "subcritical";
}
std::optional<FlowRegime> classifyFlowRegime(double re) {
    if (!positiveFinite(re)) return std::nullopt;
    if (re < 2.0e5) return FlowRegime::Subcritical;
    if (re < 5.0e5) return FlowRegime::Critical;
    return FlowRegime::Supercritical;
}

double logDecrementFromDampingRatio(double zeta) {
    if (!nonNegativeFinite(zeta) || zeta >= 1.0) return 0.0;
    return 2.0 * kPi * zeta / std::sqrt(1.0 - zeta * zeta);
}
double dampingRatioFromLogDecrement(double delta) {
    if (!nonNegativeFinite(delta)) return 0.0;
    return delta / std::sqrt(4.0 * kPi * kPi + delta * delta);
}
double scrutonNumber(double m, double delta, double d, double rho) {
    if (!positiveFinite(m) || !nonNegativeFinite(delta) ||
        !positiveFinite(d) || !positiveFinite(rho))
        return 0.0;
    return 2.0 * kPi * m * delta / (rho * d * d);
}
double logDecrementForScruton(double sc, double m, double d, double rho) {
    if (!nonNegativeFinite(sc) || !positiveFinite(m) ||
        !positiveFinite(d) || !positiveFinite(rho))
        return 0.0;
    return sc * rho * d * d / (2.0 * kPi * m);
}
double dampingRatioForScruton(double sc, double m, double d, double rho) {
    const double delta = logDecrementForScruton(sc, m, d, rho);
    if (delta <= 0.0 && sc > 0.0) return 0.0;
    return dampingRatioFromLogDecrement(delta);
}
double vivAmplitudeRatio(double sc) {
    if (!nonNegativeFinite(sc)) return 0.0;
    return 1.0 / (1.0 + sc / 8.0);
}
double vivAmplitudeM(double sc, double d) {
    if (!positiveFinite(d) || !nonNegativeFinite(sc)) return 0.0;
    return vivAmplitudeRatio(sc) * d;
}
double scrutonForAmplitudeRatio(double target) {
    if (!positiveFinite(target) || target > 1.0) return 0.0;
    return 8.0 * (1.0 / target - 1.0);
}

double dynamicPressurePa(double u, double rho) {
    if (!nonNegativeFinite(u) || !positiveFinite(rho)) return 0.0;
    return 0.5 * rho * u * u;
}
double liftPerLengthN(double u, double d, double cl, double rho) {
    if (!positiveFinite(d) || !std::isfinite(cl)) return 0.0;
    return dynamicPressurePa(u, rho) * d * cl;
}
double totalLiftN(double u, double d, double cl, double len, double rho) {
    if (!positiveFinite(len)) return 0.0;
    return liftPerLengthN(u, d, cl, rho) * len;
}

std::optional<double> denHartogCriterion(double dCl, double cd) {
    if (!std::isfinite(dCl) || !std::isfinite(cd)) return std::nullopt;
    return dCl + cd;
}
std::optional<bool> gallopingProne(double dCl, double cd) {
    const auto h = denHartogCriterion(dCl, cd);
    if (!h) return std::nullopt;
    return *h < 0.0;
}
double gallopingOnsetMs(double m, double fn, double delta, double d,
                        double h, double rho) {
    if (!positiveFinite(m) || !positiveFinite(fn) ||
        !positiveFinite(delta) || !positiveFinite(d) ||
        !std::isfinite(h) || h >= 0.0 || !positiveFinite(rho))
        return 0.0;  // not prone / unknown: no onset speed claimed
    return 4.0 * kPi * m * fn * delta / (rho * d * std::abs(h));
}

double sheddingCycles(double f, double hours) {
    if (!nonNegativeFinite(f) || !nonNegativeFinite(hours)) return 0.0;
    return f * hours * 3600.0;
}
MinerReport assessMiner(const std::vector<CycleBin>& bins) {
    MinerReport r;
    if (bins.empty()) {
        addIssue(r.issues, Severity::Error, "miner.no-bins",
                 "no cycle bins supplied; damage unknown");
        return r;
    }
    r.complete = true;
    for (std::size_t i = 0; i < bins.size(); ++i) {
        const CycleBin& b = bins[i];
        const std::string id = "bin-" + std::to_string(i);
        if (!nonNegativeFinite(b.freqHz) || !nonNegativeFinite(b.hours)) {
            addIssue(r.issues, Severity::Error, "miner.invalid-bin",
                     "bin frequency/hours unknown or invalid", id);
            r.complete = false;
            continue;
        }
        const double n = sheddingCycles(b.freqHz, b.hours);
        r.totalCycles += n;
        if (!b.allowableCycles || !positiveFinite(*b.allowableCycles)) {
            addIssue(r.issues, Severity::Error, "miner.unknown-allowable",
                     "allowable cycles unknown; damage not assumed zero", id);
            r.complete = false;
            continue;
        }
        r.damage += n / *b.allowableCycles;
    }
    if (r.complete && r.damage >= 1.0)
        addIssue(r.issues, Severity::Warning, "miner.damage-exceeded",
                 "Miner sum at or above 1 in planning model");
    return r;
}

const char* toString(AeroVerdict v) {
    switch (v) {
        case AeroVerdict::Indeterminate: return "indeterminate";
        case AeroVerdict::WithinPlanningLimits: return "within-planning-limits";
        case AeroVerdict::LockInRisk: return "lock-in-risk";
        case AeroVerdict::HighAmplitudeRisk: return "high-amplitude-risk";
        case AeroVerdict::GallopingRisk: return "galloping-risk";
    }
    return "indeterminate";
}
int aeroVerdictRank(AeroVerdict v) {
    switch (v) {
        case AeroVerdict::WithinPlanningLimits: return 0;
        case AeroVerdict::LockInRisk: return 1;
        case AeroVerdict::HighAmplitudeRisk: return 2;
        case AeroVerdict::GallopingRisk: return 3;
        case AeroVerdict::Indeterminate: return 4;  // unknown is worst
    }
    return 4;
}

AeroReport assessAeroelastic(const AeroInput& in) {
    AeroReport r;
    r.id = in.id;
    auto missing = [&](const char* code, const char* msg) {
        addIssue(r.issues, Severity::Error, code, msg, in.id);
    };
    std::optional<double> st = in.strouhal;
    if (!st && in.shape) st = strouhalFor(*in.shape);
    if (!st || !positiveFinite(*st))
        missing("aero.unknown-strouhal", "section shape / Strouhal unknown");
    if (!in.windMs || !nonNegativeFinite(*in.windMs))
        missing("aero.unknown-wind", "wind speed unknown");
    if (!in.diameterM || !positiveFinite(*in.diameterM))
        missing("aero.unknown-diameter", "member diameter unknown");
    if (!in.naturalHz || !positiveFinite(*in.naturalHz))
        missing("aero.unknown-natural-frequency", "natural frequency unknown");
    if (!in.massPerLengthKgM || !positiveFinite(*in.massPerLengthKgM))
        missing("aero.unknown-mass", "mass per length unknown");
    if (!in.dampingRatio || !nonNegativeFinite(*in.dampingRatio) ||
        *in.dampingRatio >= 1.0)
        missing("aero.unknown-damping", "damping ratio unknown");
    if (!in.airDensityKgM3 || !positiveFinite(*in.airDensityKgM3))
        missing("aero.unknown-density", "air density unknown");
    if (!positiveFinite(in.amplitudeRatioLimit))
        missing("aero.invalid-amplitude-limit", "amplitude limit invalid");
    // Galloping inputs are a pair: one without the other is unknown,
    // and a present-but-non-finite pair is unknown too, never safe.
    if (in.dClDalphaPerRad.has_value() != in.dragCoeff.has_value())
        missing("aero.partial-galloping-input",
                "galloping check needs both dCl/dalpha and Cd");
    else if (in.dClDalphaPerRad &&
             (!std::isfinite(*in.dClDalphaPerRad) ||
              !std::isfinite(*in.dragCoeff)))
        missing("aero.unknown-galloping-input",
                "galloping coefficients unknown or non-finite");
    if (hasErrors(r.issues)) return r;  // Indeterminate, never fit

    const double u = *in.windMs, d = *in.diameterM, fn = *in.naturalHz;
    const double delta = logDecrementFromDampingRatio(*in.dampingRatio);
    r.sheddingHz = sheddingFrequencyHz(*st, u, d);
    r.reducedVelocity = reducedVelocity(u, fn, d);
    r.criticalWindMs = criticalWindSpeedMs(fn, d, *st);
    r.inLockIn = inLockInBand(u, fn, d, *st);
    r.scruton = scrutonNumber(*in.massPerLengthKgM, delta, d,
                              *in.airDensityKgM3);
    r.amplitudeRatio = vivAmplitudeRatio(*r.scruton);

    AeroVerdict verdict = AeroVerdict::WithinPlanningLimits;
    if (r.inLockIn && *r.inLockIn) {
        verdict = AeroVerdict::LockInRisk;
        addIssue(r.issues, Severity::Warning, "aero.lock-in",
                 "wind inside planning lock-in band", in.id);
    }
    if (*r.amplitudeRatio > in.amplitudeRatioLimit) {
        if (aeroVerdictRank(AeroVerdict::HighAmplitudeRisk) >
            aeroVerdictRank(verdict))
            verdict = AeroVerdict::HighAmplitudeRisk;
        addIssue(r.issues, Severity::Warning, "aero.high-amplitude",
                 "model VIV amplitude ratio above planning limit", in.id);
    }
    if (in.dClDalphaPerRad && in.dragCoeff) {
        const auto h = denHartogCriterion(*in.dClDalphaPerRad, *in.dragCoeff);
        if (h && *h < 0.0) {
            const double onset = gallopingOnsetMs(
                *in.massPerLengthKgM, fn, delta, d, *h, *in.airDensityKgM3);
            r.gallopingOnsetMs = onset;
            // Zero damping => onset is truly 0 (gallopingOnsetMs
            // returns 0 for delta=0): any wind is at/above onset.
            if ((onset > 0.0 && u >= onset) || delta <= 0.0) {
                verdict = AeroVerdict::GallopingRisk;
                addIssue(r.issues, Severity::Warning, "aero.galloping",
                         "wind at/above planning galloping onset", in.id);
            } else {
                addIssue(r.issues, Severity::Info, "aero.galloping-prone",
                         "section galloping-prone; onset above this wind",
                         in.id);
            }
        }
    }
    if (!std::isfinite(*r.sheddingHz) || !std::isfinite(*r.scruton) ||
        !std::isfinite(*r.amplitudeRatio)) {
        addIssue(r.issues, Severity::Error, "aero.nonfinite-result",
                 "computed aeroelastic values non-finite; indeterminate",
                 in.id);
        return r;  // Indeterminate, never fit
    }
    r.verdict = verdict;
    return r;
}
std::vector<AeroReport> assessAeroelasticBatch(
    const std::vector<AeroInput>& ins) {
    std::vector<AeroReport> out;
    out.reserve(ins.size());
    for (const auto& in : ins) out.push_back(assessAeroelastic(in));
    return out;
}
std::optional<AeroVerdict> worstAeroVerdict(const std::vector<AeroReport>& rs) {
    if (rs.empty()) return std::nullopt;
    AeroVerdict worst = rs.front().verdict;
    for (const auto& r : rs)
        if (aeroVerdictRank(r.verdict) > aeroVerdictRank(worst))
            worst = r.verdict;
    return worst;
}
static std::string optNum(const std::optional<double>& v) {
    return v ? num(*v) : std::string("null");
}
std::string aeroReportJson(const AeroReport& r) {
    std::string s = "{\"id\":\"" + jsonEscape(r.id) + "\",\"verdict\":\"" +
                    toString(r.verdict) + "\"";
    s += ",\"sheddingHz\":" + optNum(r.sheddingHz);
    s += ",\"reducedVelocity\":" + optNum(r.reducedVelocity);
    s += ",\"criticalWindMs\":" + optNum(r.criticalWindMs);
    s += ",\"scruton\":" + optNum(r.scruton);
    s += ",\"amplitudeRatio\":" + optNum(r.amplitudeRatio);
    s += ",\"gallopingOnsetMs\":" + optNum(r.gallopingOnsetMs);
    s += ",\"issues\":" + std::to_string(r.issues.size()) + "}";
    return s;
}
std::string aeroReportsCsv(const std::vector<AeroReport>& rs) {
    std::string s = "id,verdict,sheddingHz,criticalWindMs,scruton,"
                    "amplitudeRatio,issues\n";
    for (const auto& r : rs) {
        s += csvField(r.id) + "," + toString(r.verdict) + "," +
             (r.sheddingHz ? num(*r.sheddingHz) : "") + "," +
             (r.criticalWindMs ? num(*r.criticalWindMs) : "") + "," +
             (r.scruton ? num(*r.scruton) : "") + "," +
             (r.amplitudeRatio ? num(*r.amplitudeRatio) : "") + "," +
             std::to_string(r.issues.size()) + "\n";
    }
    return s;
}

}  // namespace lumen::led21
