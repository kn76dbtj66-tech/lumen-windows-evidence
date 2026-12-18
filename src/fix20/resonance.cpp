#include "lumen/fix20/resonance.hpp"

#include <cmath>
#include <cstdio>

namespace lumen::fix20 {
namespace {

bool finite(double v) { return std::isfinite(v); }
constexpr double kPi = 3.14159265358979323846;

std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

bool validForcing(double forcingHz) { return finite(forcingHz) && forcingHz >= 0.0; }

// Denominator sqrt((1-r^2)^2 + (2*zeta*r)^2); 0 only at r=1, zeta=0.
std::optional<double> responseDenominator(const ResonanceCase& c, double forcingHz) {
    const auto r = frequencyRatio(c, forcingHz);
    if (!r || !c.dampingRatio) return std::nullopt; // unknown damping stays unknown
    const double a = 1.0 - *r * *r;
    const double b = 2.0 * *c.dampingRatio * *r;
    const double denom = std::sqrt(a * a + b * b);
    if (denom == 0.0) return std::nullopt; // unbounded resonance, never faked
    return denom;
}

} // namespace

std::vector<ResonanceIssue> validateResonanceCase(const ResonanceCase& c) {
    std::vector<ResonanceIssue> issues;
    if (!finite(c.massKg) || c.massKg <= 0.0)
        issues.push_back({"mass-not-positive", "massKg must be > 0, got " + num(c.massKg)});
    if (c.stiffnessNPerM && (!finite(*c.stiffnessNPerM) || *c.stiffnessNPerM <= 0.0))
        issues.push_back({"stiffness-not-positive",
                          "stiffnessNPerM must be > 0, got " + num(*c.stiffnessNPerM)});
    if (c.staticDeflectionM &&
        (!finite(*c.staticDeflectionM) || *c.staticDeflectionM <= 0.0))
        issues.push_back({"deflection-not-positive",
                          "staticDeflectionM must be > 0, got " + num(*c.staticDeflectionM)});
    if (c.dampingRatio && (!finite(*c.dampingRatio) || *c.dampingRatio < 0.0))
        issues.push_back({"damping-negative",
                          "dampingRatio must be >= 0, got " + num(*c.dampingRatio)});
    if (!finite(c.gravityMps2) || c.gravityMps2 <= 0.0)
        issues.push_back({"gravity-not-positive",
                          "gravityMps2 must be > 0, got " + num(c.gravityMps2)});
    return issues;
}

bool isValidResonanceCase(const ResonanceCase& c) {
    return validateResonanceCase(c).empty();
}

std::optional<double> effectiveStiffnessNPerM(const ResonanceCase& c) {
    if (!isValidResonanceCase(c)) return std::nullopt;
    if (c.stiffnessNPerM) return *c.stiffnessNPerM; // declared precedence
    if (c.staticDeflectionM) return c.massKg * c.gravityMps2 / *c.staticDeflectionM;
    return std::nullopt; // both unknown
}

std::optional<double> effectiveStaticDeflectionM(const ResonanceCase& c) {
    if (!isValidResonanceCase(c)) return std::nullopt;
    if (c.staticDeflectionM) return *c.staticDeflectionM;
    if (c.stiffnessNPerM) return c.massKg * c.gravityMps2 / *c.stiffnessNPerM;
    return std::nullopt;
}

std::optional<double> stiffnessConsistencyRelDiff(const ResonanceCase& c) {
    if (!isValidResonanceCase(c) || !c.stiffnessNPerM || !c.staticDeflectionM)
        return std::nullopt;
    const double implied = c.massKg * c.gravityMps2 / *c.staticDeflectionM;
    return std::abs(*c.stiffnessNPerM - implied) / implied;
}

std::optional<double> naturalFrequencyHz(const ResonanceCase& c) {
    const auto k = effectiveStiffnessNPerM(c);
    if (!k) return std::nullopt;
    return std::sqrt(*k / c.massKg) / (2.0 * kPi);
}

std::optional<double> naturalPeriodS(const ResonanceCase& c) {
    const auto f = naturalFrequencyHz(c);
    if (!f) return std::nullopt;
    return 1.0 / *f;
}

std::optional<double> dampedFrequencyHz(const ResonanceCase& c) {
    const auto f = naturalFrequencyHz(c);
    if (!f || !c.dampingRatio || *c.dampingRatio >= 1.0) return std::nullopt;
    const double z = *c.dampingRatio;
    return *f * std::sqrt(1.0 - z * z);
}

std::optional<double> criticalDampingCoeffNsPerM(const ResonanceCase& c) {
    const auto k = effectiveStiffnessNPerM(c);
    if (!k) return std::nullopt;
    return 2.0 * std::sqrt(*k * c.massKg);
}

std::optional<double> dampingCoeffNsPerM(const ResonanceCase& c) {
    const auto cc = criticalDampingCoeffNsPerM(c);
    if (!cc || !c.dampingRatio) return std::nullopt;
    return *c.dampingRatio * *cc;
}

std::optional<double> logDecrement(double peak1, double peak2) {
    if (!finite(peak1) || !finite(peak2) || peak2 <= 0.0 || peak1 < peak2)
        return std::nullopt; // growing peaks are not a decay measurement
    return std::log(peak1 / peak2); // equal peaks honestly 0
}

std::optional<double> dampingRatioFromLogDecrement(double delta) {
    if (!finite(delta) || delta < 0.0) return std::nullopt;
    return delta / std::sqrt(4.0 * kPi * kPi + delta * delta);
}

std::optional<double> logDecrementFromDampingRatio(double zeta) {
    if (!finite(zeta) || zeta < 0.0 || zeta >= 1.0) return std::nullopt;
    return 2.0 * kPi * zeta / std::sqrt(1.0 - zeta * zeta);
}

std::optional<double> frequencyRatio(const ResonanceCase& c, double forcingHz) {
    const auto f = naturalFrequencyHz(c);
    if (!f || !validForcing(forcingHz)) return std::nullopt;
    return forcingHz / *f;
}

std::optional<double> transmissibility(const ResonanceCase& c, double forcingHz) {
    const auto denom = responseDenominator(c, forcingHz);
    const auto r = frequencyRatio(c, forcingHz);
    if (!denom || !r) return std::nullopt;
    const double b = 2.0 * *c.dampingRatio * *r;
    return std::sqrt(1.0 + b * b) / *denom;
}

std::optional<double> dynamicAmplification(const ResonanceCase& c, double forcingHz) {
    const auto denom = responseDenominator(c, forcingHz);
    if (!denom) return std::nullopt;
    return 1.0 / *denom;
}

std::optional<bool> isIsolating(const ResonanceCase& c, double forcingHz) {
    const auto r = frequencyRatio(c, forcingHz);
    if (!r) return std::nullopt;
    return *r > std::sqrt(2.0);
}

std::optional<double> separationRatio(const ResonanceCase& c, double forcingHz) {
    const auto r = frequencyRatio(c, forcingHz);
    if (!r) return std::nullopt;
    return std::abs(*r - 1.0);
}

std::optional<double> stiffnessForFrequencyNPerM(double massKg, double targetHz) {
    if (!finite(massKg) || massKg <= 0.0 || !finite(targetHz) || targetHz <= 0.0)
        return std::nullopt;
    const double w = 2.0 * kPi * targetHz;
    return massKg * w * w;
}

std::optional<double> staticDeflectionForFrequencyM(double targetHz, double gravityMps2) {
    if (!finite(targetHz) || targetHz <= 0.0 || !finite(gravityMps2) || gravityMps2 <= 0.0)
        return std::nullopt;
    const double w = 2.0 * kPi * targetHz;
    return gravityMps2 / (w * w);
}

std::optional<double> massForFrequencyKg(double stiffnessNPerM, double targetHz) {
    if (!finite(stiffnessNPerM) || stiffnessNPerM <= 0.0 || !finite(targetHz) ||
        targetHz <= 0.0)
        return std::nullopt;
    const double w = 2.0 * kPi * targetHz;
    return stiffnessNPerM / (w * w);
}

const char* toString(ResonanceVerdict v) {
    switch (v) {
        case ResonanceVerdict::Separated: return "Separated";
        case ResonanceVerdict::TooClose: return "TooClose";
        case ResonanceVerdict::Unknown: return "Unknown";
        case ResonanceVerdict::Invalid: return "Invalid";
    }
    return "Unknown";
}

ResonanceFleetReport resonanceFleetReport(const std::vector<ResonanceEntry>& entries) {
    ResonanceFleetReport report;
    bool anyInvalid = false;
    for (const auto& e : entries) {
        bool entryInvalid = false;
        if (e.mount) {
            for (auto issue : validateResonanceCase(*e.mount)) {
                issue.detail = e.name + ": " + issue.detail;
                report.issues.push_back(issue);
                entryInvalid = true;
            }
        }
        if (e.forcingHz && !validForcing(*e.forcingHz)) {
            report.issues.push_back({"forcing-negative",
                                     e.name + ": forcingHz must be >= 0, got " +
                                         num(*e.forcingHz)});
            entryInvalid = true;
        }
        if (e.minSeparationRatio &&
            (!finite(*e.minSeparationRatio) || *e.minSeparationRatio < 0.0)) {
            report.issues.push_back({"separation-negative",
                                     e.name + ": minSeparationRatio must be >= 0, got " +
                                         num(*e.minSeparationRatio)});
            entryInvalid = true;
        }
        if (entryInvalid) {
            anyInvalid = true;
            continue;
        }
        // No stiffness and no deflection: frequency unknown, never
        // counted as separated.
        std::optional<double> separation;
        if (e.mount && e.forcingHz) separation = separationRatio(*e.mount, *e.forcingHz);
        if (!separation || !e.minSeparationRatio) {
            report.unknownNames.push_back(e.name);
            continue;
        }
        ++report.knownCount;
        if (*separation < *e.minSeparationRatio) report.tooCloseNames.push_back(e.name);
        if (!report.worstSeparationRatio || *separation < *report.worstSeparationRatio) {
            report.worstSeparationRatio = *separation;
            report.worstName = e.name;
        }
    }
    if (anyInvalid)
        report.verdict = ResonanceVerdict::Invalid;
    else if (!report.tooCloseNames.empty())
        report.verdict = ResonanceVerdict::TooClose;
    else if (!report.unknownNames.empty() || report.knownCount == 0)
        report.verdict = ResonanceVerdict::Unknown;
    else
        report.verdict = ResonanceVerdict::Separated;
    return report;
}

} // namespace lumen::fix20
