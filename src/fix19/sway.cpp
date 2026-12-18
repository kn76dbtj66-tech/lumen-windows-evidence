#include "lumen/fix19/sway.hpp"

#include <cmath>
#include <cstdio>

namespace lumen::fix19 {
namespace {

bool finite(double v) { return std::isfinite(v); }
constexpr double kPi = 3.14159265358979323846;
double rad(double deg) { return deg * kPi / 180.0; }
double deg(double radv) { return radv * 180.0 / kPi; }

std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

bool validAngle(double a) { return finite(a) && a >= 0.0 && a <= 90.0; }
bool validRetention(double r) { return finite(r) && r > 0.0 && r <= 1.0; }

} // namespace

std::vector<SwayIssue> validateSwayCase(const SwayCase& c) {
    std::vector<SwayIssue> issues;
    if (!finite(c.lengthM) || c.lengthM <= 0.0)
        issues.push_back({"length-not-positive", "lengthM must be > 0, got " + num(c.lengthM)});
    if (!validAngle(c.angleDeg))
        issues.push_back(
            {"angle-out-of-domain", "angleDeg must be in [0, 90], got " + num(c.angleDeg)});
    if (!finite(c.massKg) || c.massKg <= 0.0)
        issues.push_back({"mass-not-positive", "massKg must be > 0, got " + num(c.massKg)});
    if (!finite(c.gravityMps2) || c.gravityMps2 <= 0.0)
        issues.push_back(
            {"gravity-not-positive", "gravityMps2 must be > 0, got " + num(c.gravityMps2)});
    return issues;
}

bool isValidSwayCase(const SwayCase& c) { return validateSwayCase(c).empty(); }

std::optional<double> swayPeriodS(const SwayCase& c) {
    if (!isValidSwayCase(c)) return std::nullopt;
    return 2.0 * kPi * std::sqrt(c.lengthM / c.gravityMps2);
}

std::optional<double> swayFrequencyHz(const SwayCase& c) {
    const auto period = swayPeriodS(c);
    if (!period) return std::nullopt;
    return 1.0 / *period;
}

std::optional<double> horizontalDisplacementM(const SwayCase& c) {
    if (!isValidSwayCase(c)) return std::nullopt;
    return c.lengthM * std::sin(rad(c.angleDeg));
}

std::optional<double> riseM(const SwayCase& c) {
    if (!isValidSwayCase(c)) return std::nullopt;
    return c.lengthM * (1.0 - std::cos(rad(c.angleDeg)));
}

std::optional<double> bottomSpeedMps(const SwayCase& c) {
    if (!isValidSwayCase(c)) return std::nullopt;
    return std::sqrt(2.0 * c.gravityMps2 * c.lengthM * (1.0 - std::cos(rad(c.angleDeg))));
}

std::optional<double> bottomTensionFactor(const SwayCase& c) {
    if (!isValidSwayCase(c)) return std::nullopt;
    return 3.0 - 2.0 * std::cos(rad(c.angleDeg));
}

std::optional<double> bottomTensionN(const SwayCase& c) {
    const auto factor = bottomTensionFactor(c);
    if (!factor) return std::nullopt;
    return *factor * c.massKg * c.gravityMps2;
}

std::optional<double> clearanceMarginM(const SwayCase& c, double gapM) {
    const auto disp = horizontalDisplacementM(c);
    if (!disp || !finite(gapM) || gapM < 0.0) return std::nullopt;
    return gapM - *disp;
}

std::optional<double> lengthForPeriodM(double periodS, double gravityMps2) {
    if (!finite(periodS) || periodS <= 0.0 || !finite(gravityMps2) || gravityMps2 <= 0.0)
        return std::nullopt;
    const double t = periodS / (2.0 * kPi);
    return gravityMps2 * t * t;
}

std::optional<double> maxAngleForGapDeg(double lengthM, double gapM) {
    if (!finite(lengthM) || lengthM <= 0.0 || !finite(gapM) || gapM < 0.0) return std::nullopt;
    if (gapM >= lengthM) return 90.0; // whole declared domain fits
    return deg(std::asin(gapM / lengthM));
}

std::optional<double> amplitudeAfterCyclesDeg(double angleDeg, double retention, double cycles) {
    if (!validAngle(angleDeg) || !validRetention(retention) || !finite(cycles) || cycles < 0.0)
        return std::nullopt;
    return angleDeg * std::pow(retention, cycles);
}

std::optional<double> cyclesToSettle(double angleDeg, double retention, double targetDeg) {
    if (!validAngle(angleDeg) || !validRetention(retention) || !validAngle(targetDeg))
        return std::nullopt;
    if (angleDeg <= targetDeg) return 0.0;
    if (retention == 1.0 || targetDeg == 0.0) return std::nullopt; // never gets there
    return std::log(targetDeg / angleDeg) / std::log(retention);
}

std::optional<double> settleTimeS(const SwayCase& c, double retention, double targetDeg) {
    const auto period = swayPeriodS(c);
    const auto cycles = cyclesToSettle(c.angleDeg, retention, targetDeg);
    if (!period || !cycles) return std::nullopt;
    return *cycles * *period;
}

const char* toString(SwayVerdict v) {
    switch (v) {
        case SwayVerdict::ClearsGap: return "ClearsGap";
        case SwayVerdict::ExceedsGap: return "ExceedsGap";
        case SwayVerdict::Unknown: return "Unknown";
        case SwayVerdict::Invalid: return "Invalid";
    }
    return "Unknown";
}

SwayFleetReport swayFleetReport(const std::vector<SwayEntry>& entries) {
    SwayFleetReport report;
    bool anyInvalid = false;
    for (const auto& e : entries) {
        bool entryInvalid = false;
        if (e.sway) {
            for (auto issue : validateSwayCase(*e.sway)) {
                issue.detail = e.name + ": " + issue.detail;
                report.issues.push_back(issue);
                entryInvalid = true;
            }
        }
        if (e.gapM && (!finite(*e.gapM) || *e.gapM < 0.0)) {
            report.issues.push_back(
                {"gap-negative", e.name + ": gapM must be >= 0, got " + num(*e.gapM)});
            entryInvalid = true;
        }
        if (entryInvalid) {
            anyInvalid = true;
            continue;
        }
        if (!e.sway || !e.gapM) {
            report.unknownNames.push_back(e.name);
            continue;
        }
        ++report.knownCount;
        const double margin = *clearanceMarginM(*e.sway, *e.gapM);
        if (margin < 0.0) report.exceedsNames.push_back(e.name);
        if (!report.worstMarginM || margin < *report.worstMarginM) {
            report.worstMarginM = margin;
            report.worstName = e.name;
        }
    }
    if (anyInvalid)
        report.verdict = SwayVerdict::Invalid;
    else if (!report.exceedsNames.empty())
        report.verdict = SwayVerdict::ExceedsGap;
    else if (!report.unknownNames.empty() || report.knownCount == 0)
        report.verdict = SwayVerdict::Unknown;
    else
        report.verdict = SwayVerdict::ClearsGap;
    return report;
}

} // namespace lumen::fix19
