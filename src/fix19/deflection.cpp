#include "lumen/fix19/deflection.hpp"

#include <cmath>
#include <cstdio>

namespace lumen::fix19 {
namespace {

bool finite(double v) { return std::isfinite(v); }

std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

// Numerator shared by centre deflection and its EI inverse:
// deflection = this / EI.
double centreNumerator(const BeamCase& c) {
    const double l = c.spanM;
    return c.centralPointLoadN * l * l * l / 48.0 +
           5.0 * c.uniformLoadNPerM * l * l * l * l / 384.0;
}

} // namespace

std::vector<DeflectionIssue> validateBeamCase(const BeamCase& c) {
    std::vector<DeflectionIssue> issues;
    if (!finite(c.spanM) || c.spanM <= 0.0)
        issues.push_back({"span-not-positive", "spanM must be > 0, got " + num(c.spanM)});
    if (!finite(c.flexuralRigidityNm2) || c.flexuralRigidityNm2 <= 0.0)
        issues.push_back({"rigidity-not-positive", "flexuralRigidityNm2 must be > 0, got " +
                                                       num(c.flexuralRigidityNm2)});
    if (!finite(c.centralPointLoadN) || c.centralPointLoadN < 0.0)
        issues.push_back({"point-load-negative",
                          "centralPointLoadN must be >= 0, got " + num(c.centralPointLoadN)});
    if (!finite(c.uniformLoadNPerM) || c.uniformLoadNPerM < 0.0)
        issues.push_back({"uniform-load-negative",
                          "uniformLoadNPerM must be >= 0, got " + num(c.uniformLoadNPerM)});
    return issues;
}

bool isValidBeamCase(const BeamCase& c) { return validateBeamCase(c).empty(); }

std::optional<double> centreDeflectionM(const BeamCase& c) {
    if (!isValidBeamCase(c)) return std::nullopt;
    return centreNumerator(c) / c.flexuralRigidityNm2;
}

std::optional<double> endSlopeRad(const BeamCase& c) {
    if (!isValidBeamCase(c)) return std::nullopt;
    const double l = c.spanM;
    return (c.centralPointLoadN * l * l / 16.0 + c.uniformLoadNPerM * l * l * l / 24.0) /
           c.flexuralRigidityNm2;
}

std::optional<double> centreStiffnessNPerM(const BeamCase& c) {
    if (!isValidBeamCase(c)) return std::nullopt;
    return 48.0 * c.flexuralRigidityNm2 / (c.spanM * c.spanM * c.spanM);
}

std::optional<double> deflectionSpanFraction(const BeamCase& c) {
    const auto d = centreDeflectionM(c);
    if (!d) return std::nullopt;
    return *d / c.spanM;
}

std::optional<double> spanDeflectionRatio(const BeamCase& c) {
    const auto d = centreDeflectionM(c);
    if (!d || *d == 0.0) return std::nullopt; // unbounded, never faked
    return c.spanM / *d;
}

std::optional<double> pointLoadDeflectionAtM(const BeamCase& c, double loadN, double aM,
                                             double xM) {
    if (!isValidBeamCase(c) || !finite(loadN) || loadN < 0.0 || !finite(aM) || aM < 0.0 ||
        aM > c.spanM || !finite(xM) || xM < 0.0 || xM > c.spanM)
        return std::nullopt;
    const double l = c.spanM;
    // Mirror so the formula's x is on the load's left segment.
    double a = aM, x = xM;
    if (x > a) {
        a = l - aM;
        x = l - xM;
    }
    const double b = l - a;
    return loadN * b * x / (6.0 * c.flexuralRigidityNm2 * l) * (l * l - x * x - b * b);
}

std::optional<double> pointLoadDeflectionUnderLoadM(const BeamCase& c, double loadN, double aM) {
    if (!isValidBeamCase(c) || !finite(loadN) || loadN < 0.0 || !finite(aM) || aM < 0.0 ||
        aM > c.spanM)
        return std::nullopt;
    const double b = c.spanM - aM;
    return loadN * aM * aM * b * b / (3.0 * c.flexuralRigidityNm2 * c.spanM);
}

std::optional<double> uniformDeflectionAtM(const BeamCase& c, double xM) {
    if (!isValidBeamCase(c) || !finite(xM) || xM < 0.0 || xM > c.spanM) return std::nullopt;
    const double l = c.spanM;
    return c.uniformLoadNPerM * xM / (24.0 * c.flexuralRigidityNm2) *
           (l * l * l - 2.0 * l * xM * xM + xM * xM * xM);
}

std::optional<double> requiredFlexuralRigidityNm2(const BeamCase& c, double limitM) {
    // Entered EI is the unknown; validate the rest by substitution.
    BeamCase probe = c;
    probe.flexuralRigidityNm2 = 1.0;
    if (!isValidBeamCase(probe) || !finite(limitM) || limitM <= 0.0) return std::nullopt;
    return centreNumerator(c) / limitM;
}

std::optional<double> maxCentralPointLoadN(const BeamCase& c, double limitM) {
    if (!isValidBeamCase(c) || !finite(limitM) || limitM <= 0.0) return std::nullopt;
    const double l = c.spanM;
    const double uniformNumerator = 5.0 * c.uniformLoadNPerM * l * l * l * l / 384.0;
    const double room = limitM * c.flexuralRigidityNm2 - uniformNumerator;
    if (room < 0.0) return std::nullopt; // uniform load alone busts it
    return 48.0 * room / (l * l * l);
}

const char* toString(DeflectionVerdict v) {
    switch (v) {
        case DeflectionVerdict::WithinLimit: return "WithinLimit";
        case DeflectionVerdict::ExceedsLimit: return "ExceedsLimit";
        case DeflectionVerdict::Unknown: return "Unknown";
        case DeflectionVerdict::Invalid: return "Invalid";
    }
    return "Unknown";
}

DeflectionFleetReport deflectionFleetReport(const std::vector<DeflectionEntry>& entries) {
    DeflectionFleetReport report;
    bool anyInvalid = false;
    for (const auto& e : entries) {
        bool entryInvalid = false;
        if (e.beam) {
            for (auto issue : validateBeamCase(*e.beam)) {
                issue.detail = e.name + ": " + issue.detail;
                report.issues.push_back(issue);
                entryInvalid = true;
            }
        }
        if (e.limitM && (!finite(*e.limitM) || *e.limitM <= 0.0)) {
            report.issues.push_back({"limit-not-positive",
                                     e.name + ": limitM must be > 0, got " + num(*e.limitM)});
            entryInvalid = true;
        }
        if (entryInvalid) {
            anyInvalid = true;
            continue;
        }
        if (!e.beam || !e.limitM) {
            report.unknownNames.push_back(e.name);
            continue;
        }
        ++report.knownCount;
        const double d = *centreDeflectionM(*e.beam);
        const double util = d / *e.limitM;
        if (d > *e.limitM) report.exceedsNames.push_back(e.name);
        if (!report.worstUtilisation || util > *report.worstUtilisation) {
            report.worstUtilisation = util;
            report.worstName = e.name;
        }
    }
    if (anyInvalid)
        report.verdict = DeflectionVerdict::Invalid;
    else if (!report.exceedsNames.empty())
        report.verdict = DeflectionVerdict::ExceedsLimit;
    else if (!report.unknownNames.empty() || report.knownCount == 0)
        report.verdict = DeflectionVerdict::Unknown;
    else
        report.verdict = DeflectionVerdict::WithinLimit;
    return report;
}

} // namespace lumen::fix19
