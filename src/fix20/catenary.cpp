#include "lumen/fix20/catenary.hpp"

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

// (cosh u - 1)/u, stably for small u via 2*sinh(u/2)^2/u. Strictly
// increasing for u > 0, from 0 upward: sag/half-span as a function
// of u = half-span/a.
double sagRatio(double u) {
    const double s = std::sinh(u / 2.0);
    return 2.0 * s * s / u;
}
// sinh(u)/u, likewise increasing: half-length/half-span.
double lengthRatio(double u) { return std::sinh(u) / u; }

// Bisection for a strictly increasing f with f(0+)=limit0 < target.
template <typename F>
std::optional<double> solveIncreasing(F f, double target) {
    double lo = 0.0, hi = 1.0;
    while (f(hi) < target) {
        lo = hi;
        hi *= 2.0;
        if (hi > 64.0) return std::nullopt; // outside any declared domain
    }
    for (int i = 0; i < 200; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (f(mid) < target)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

// u = half-span/a for a valid case.
std::optional<double> solveU(const CatenaryCase& c) {
    return solveIncreasing(sagRatio, c.sagM / (c.spanM / 2.0));
}

} // namespace

std::vector<CatenaryIssue> validateCatenaryCase(const CatenaryCase& c) {
    std::vector<CatenaryIssue> issues;
    if (!finite(c.spanM) || c.spanM <= 0.0)
        issues.push_back({"span-not-positive", "spanM must be > 0, got " + num(c.spanM)});
    if (!finite(c.sagM) || c.sagM <= 0.0)
        issues.push_back({"sag-not-positive",
                          "sagM must be > 0 (taut cable refused: unbounded tension), got " +
                              num(c.sagM)});
    else if (finite(c.spanM) && c.spanM > 0.0 && c.sagM > 2.0 * c.spanM)
        issues.push_back({"sag-out-of-domain",
                          "sagM must be <= 2*spanM (declared domain), got sag " +
                              num(c.sagM) + " over span " + num(c.spanM)});
    if (c.linearMassKgPerM && (!finite(*c.linearMassKgPerM) || *c.linearMassKgPerM <= 0.0))
        issues.push_back({"linear-mass-not-positive",
                          "linearMassKgPerM must be > 0, got " + num(*c.linearMassKgPerM)});
    if (!finite(c.gravityMps2) || c.gravityMps2 <= 0.0)
        issues.push_back({"gravity-not-positive",
                          "gravityMps2 must be > 0, got " + num(c.gravityMps2)});
    return issues;
}

bool isValidCatenaryCase(const CatenaryCase& c) { return validateCatenaryCase(c).empty(); }

std::optional<double> catenaryParameterM(const CatenaryCase& c) {
    if (!isValidCatenaryCase(c)) return std::nullopt;
    const auto u = solveU(c);
    if (!u) return std::nullopt;
    return (c.spanM / 2.0) / *u;
}

std::optional<double> cableLengthM(const CatenaryCase& c) {
    const auto a = catenaryParameterM(c);
    if (!a) return std::nullopt;
    return 2.0 * *a * std::sinh((c.spanM / 2.0) / *a);
}

std::optional<double> extraLengthM(const CatenaryCase& c) {
    const auto len = cableLengthM(c);
    if (!len) return std::nullopt;
    return *len - c.spanM;
}

std::optional<double> extraLengthPercent(const CatenaryCase& c) {
    const auto extra = extraLengthM(c);
    if (!extra) return std::nullopt;
    return 100.0 * *extra / c.spanM;
}

std::optional<double> supportAngleDeg(const CatenaryCase& c) {
    if (!isValidCatenaryCase(c)) return std::nullopt;
    const auto u = solveU(c);
    if (!u) return std::nullopt;
    return std::atan(std::sinh(*u)) * 180.0 / kPi;
}

std::optional<double> horizontalTensionN(const CatenaryCase& c) {
    const auto a = catenaryParameterM(c);
    if (!a || !c.linearMassKgPerM) return std::nullopt; // unknown stays unknown
    return *c.linearMassKgPerM * c.gravityMps2 * *a;
}

std::optional<double> maxTensionN(const CatenaryCase& c) {
    const auto a = catenaryParameterM(c);
    if (!a || !c.linearMassKgPerM) return std::nullopt;
    return *c.linearMassKgPerM * c.gravityMps2 * (*a + c.sagM);
}

std::optional<double> lowestPointHeightM(const CatenaryCase& c, double supportHeightM) {
    if (!isValidCatenaryCase(c) || !finite(supportHeightM) || supportHeightM < 0.0)
        return std::nullopt;
    return supportHeightM - c.sagM;
}

std::optional<double> clearanceMarginM(const CatenaryCase& c, double supportHeightM,
                                       double minClearanceM) {
    const auto low = lowestPointHeightM(c, supportHeightM);
    if (!low || !finite(minClearanceM) || minClearanceM < 0.0) return std::nullopt;
    return *low - minClearanceM;
}

std::optional<double> supportHeightForClearanceM(const CatenaryCase& c,
                                                 double minClearanceM) {
    if (!isValidCatenaryCase(c) || !finite(minClearanceM) || minClearanceM < 0.0)
        return std::nullopt;
    return minClearanceM + c.sagM;
}

std::optional<double> sagForLengthM(double spanM, double cableLengthM) {
    if (!finite(spanM) || spanM <= 0.0 || !finite(cableLengthM) || cableLengthM <= spanM)
        return std::nullopt; // impossible, or the refused taut case
    const auto u = solveIncreasing(lengthRatio, cableLengthM / spanM);
    if (!u) return std::nullopt;
    const double sag = (spanM / 2.0) * sagRatio(*u);
    if (sag > 2.0 * spanM) return std::nullopt; // leaves declared domain
    return sag;
}

std::optional<double> sagForHorizontalTensionM(const CatenaryCase& c,
                                               double horizontalTensionN) {
    if (!isValidCatenaryCase(c) || !c.linearMassKgPerM || !finite(horizontalTensionN) ||
        horizontalTensionN <= 0.0)
        return std::nullopt;
    const double a = horizontalTensionN / (*c.linearMassKgPerM * c.gravityMps2);
    const double sag = a * (std::cosh((c.spanM / 2.0) / a) - 1.0);
    if (!finite(sag) || sag > 2.0 * c.spanM) return std::nullopt;
    return sag;
}

std::optional<double> parabolicLengthApproxM(const CatenaryCase& c) {
    if (!isValidCatenaryCase(c)) return std::nullopt;
    const double r = c.sagM / c.spanM;
    if (r > 0.25) return std::nullopt; // declared domain of the series
    const double r2 = r * r;
    return c.spanM * (1.0 + (8.0 / 3.0) * r2 - (32.0 / 5.0) * r2 * r2);
}

std::optional<double> parabolicLengthErrorM(const CatenaryCase& c) {
    const auto approx = parabolicLengthApproxM(c);
    const auto exact = cableLengthM(c);
    if (!approx || !exact) return std::nullopt;
    return *approx - *exact;
}

const char* toString(CatenaryVerdict v) {
    switch (v) {
        case CatenaryVerdict::MeetsClearance: return "MeetsClearance";
        case CatenaryVerdict::BelowClearance: return "BelowClearance";
        case CatenaryVerdict::Unknown: return "Unknown";
        case CatenaryVerdict::Invalid: return "Invalid";
    }
    return "Unknown";
}

CatenaryFleetReport catenaryFleetReport(const std::vector<CatenaryEntry>& entries) {
    CatenaryFleetReport report;
    bool anyInvalid = false;
    for (const auto& e : entries) {
        bool entryInvalid = false;
        if (e.cable) {
            for (auto issue : validateCatenaryCase(*e.cable)) {
                issue.detail = e.name + ": " + issue.detail;
                report.issues.push_back(issue);
                entryInvalid = true;
            }
        }
        if (e.supportHeightM && (!finite(*e.supportHeightM) || *e.supportHeightM < 0.0)) {
            report.issues.push_back({"support-height-negative",
                                     e.name + ": supportHeightM must be >= 0, got " +
                                         num(*e.supportHeightM)});
            entryInvalid = true;
        }
        if (e.minClearanceM && (!finite(*e.minClearanceM) || *e.minClearanceM < 0.0)) {
            report.issues.push_back({"clearance-negative",
                                     e.name + ": minClearanceM must be >= 0, got " +
                                         num(*e.minClearanceM)});
            entryInvalid = true;
        }
        if (entryInvalid) {
            anyInvalid = true;
            continue;
        }
        if (!e.cable || !e.supportHeightM || !e.minClearanceM) {
            report.unknownNames.push_back(e.name);
            continue;
        }
        ++report.knownCount;
        const double margin = *clearanceMarginM(*e.cable, *e.supportHeightM, *e.minClearanceM);
        if (margin < 0.0) report.belowNames.push_back(e.name);
        if (!report.worstMarginM || margin < *report.worstMarginM) {
            report.worstMarginM = margin;
            report.worstName = e.name;
        }
    }
    if (anyInvalid)
        report.verdict = CatenaryVerdict::Invalid;
    else if (!report.belowNames.empty())
        report.verdict = CatenaryVerdict::BelowClearance;
    else if (!report.unknownNames.empty() || report.knownCount == 0)
        report.verdict = CatenaryVerdict::Unknown;
    else
        report.verdict = CatenaryVerdict::MeetsClearance;
    return report;
}

} // namespace lumen::fix20
