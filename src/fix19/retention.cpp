#include "lumen/fix19/retention.hpp"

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

} // namespace

std::vector<RetentionIssue> validateRetentionCase(const RetentionCase& c) {
    std::vector<RetentionIssue> issues;
    if (!finite(c.massKg) || c.massKg <= 0.0)
        issues.push_back({"mass-not-positive", "massKg must be > 0, got " + num(c.massKg)});
    if (!finite(c.dropHeightM) || c.dropHeightM < 0.0)
        issues.push_back(
            {"drop-height-negative", "dropHeightM must be >= 0, got " + num(c.dropHeightM)});
    if (!finite(c.arrestDistanceM) || c.arrestDistanceM <= 0.0)
        issues.push_back({"arrest-distance-not-positive",
                          "arrestDistanceM must be > 0, got " + num(c.arrestDistanceM)});
    if (!finite(c.gravityMps2) || c.gravityMps2 <= 0.0)
        issues.push_back(
            {"gravity-not-positive", "gravityMps2 must be > 0, got " + num(c.gravityMps2)});
    return issues;
}

bool isValidRetentionCase(const RetentionCase& c) { return validateRetentionCase(c).empty(); }

std::optional<double> weightN(const RetentionCase& c) {
    if (!isValidRetentionCase(c)) return std::nullopt;
    return c.massKg * c.gravityMps2;
}

std::optional<double> dropEnergyJ(const RetentionCase& c) {
    if (!isValidRetentionCase(c)) return std::nullopt;
    return c.massKg * c.gravityMps2 * c.dropHeightM;
}

std::optional<double> speedAtEngagementMps(const RetentionCase& c) {
    if (!isValidRetentionCase(c)) return std::nullopt;
    return std::sqrt(2.0 * c.gravityMps2 * c.dropHeightM);
}

std::optional<double> averageArrestForceN(const RetentionCase& c) {
    if (!isValidRetentionCase(c)) return std::nullopt;
    return c.massKg * c.gravityMps2 * (c.dropHeightM + c.arrestDistanceM) / c.arrestDistanceM;
}

std::optional<double> linearSpringPeakForceN(const RetentionCase& c) {
    const auto avg = averageArrestForceN(c);
    if (!avg) return std::nullopt;
    return 2.0 * *avg;
}

std::optional<double> averageDynamicFactor(const RetentionCase& c) {
    if (!isValidRetentionCase(c)) return std::nullopt;
    return (c.dropHeightM + c.arrestDistanceM) / c.arrestDistanceM;
}

std::optional<double> peakDynamicFactor(const RetentionCase& c) {
    const auto avg = averageDynamicFactor(c);
    if (!avg) return std::nullopt;
    return 2.0 * *avg;
}

std::optional<double> requiredArrestDistanceM(const RetentionCase& c, double forceLimitN) {
    if (!isValidRetentionCase(c) || !finite(forceLimitN)) return std::nullopt;
    const double w = c.massKg * c.gravityMps2;
    if (c.dropHeightM == 0.0) {
        // Average force is exactly weight at any distance.
        if (forceLimitN < w) return std::nullopt;
        return 0.0;
    }
    if (forceLimitN <= w) return std::nullopt; // asymptote, never reached
    return w * c.dropHeightM / (forceLimitN - w);
}

std::optional<double> maxDropHeightM(const RetentionCase& c, double forceLimitN) {
    if (!isValidRetentionCase(c) || !finite(forceLimitN)) return std::nullopt;
    const double w = c.massKg * c.gravityMps2;
    if (forceLimitN < w) return std::nullopt;
    return c.arrestDistanceM * (forceLimitN / w - 1.0);
}

std::optional<double> maxMassKg(const RetentionCase& c, double forceLimitN) {
    // Entered mass is the unknown; validate the rest by substitution.
    RetentionCase probe = c;
    probe.massKg = 1.0;
    if (!isValidRetentionCase(probe) || !finite(forceLimitN) || forceLimitN <= 0.0)
        return std::nullopt;
    return forceLimitN * c.arrestDistanceM /
           (c.gravityMps2 * (c.dropHeightM + c.arrestDistanceM));
}

const char* toString(RetentionVerdict v) {
    switch (v) {
        case RetentionVerdict::WithinLimit: return "WithinLimit";
        case RetentionVerdict::ExceedsLimit: return "ExceedsLimit";
        case RetentionVerdict::Unknown: return "Unknown";
        case RetentionVerdict::Invalid: return "Invalid";
    }
    return "Unknown";
}

RetentionFleetReport retentionFleetReport(const std::vector<RetentionEntry>& entries) {
    RetentionFleetReport report;
    bool anyInvalid = false;
    for (const auto& e : entries) {
        bool entryInvalid = false;
        if (e.drop) {
            for (auto issue : validateRetentionCase(*e.drop)) {
                issue.detail = e.name + ": " + issue.detail;
                report.issues.push_back(issue);
                entryInvalid = true;
            }
        }
        if (e.forceLimitN && (!finite(*e.forceLimitN) || *e.forceLimitN <= 0.0)) {
            report.issues.push_back({"force-limit-not-positive",
                                     e.name + ": forceLimitN must be > 0, got " +
                                         num(*e.forceLimitN)});
            entryInvalid = true;
        }
        if (entryInvalid) {
            anyInvalid = true;
            continue;
        }
        if (!e.drop || !e.forceLimitN) {
            report.unknownNames.push_back(e.name);
            continue;
        }
        ++report.knownCount;
        const double avg = *averageArrestForceN(*e.drop);
        const double util = avg / *e.forceLimitN;
        if (avg > *e.forceLimitN) report.exceedsNames.push_back(e.name);
        if (!report.worstUtilisation || util > *report.worstUtilisation) {
            report.worstUtilisation = util;
            report.worstName = e.name;
        }
    }
    if (anyInvalid)
        report.verdict = RetentionVerdict::Invalid;
    else if (!report.exceedsNames.empty())
        report.verdict = RetentionVerdict::ExceedsLimit;
    else if (!report.unknownNames.empty() || report.knownCount == 0)
        report.verdict = RetentionVerdict::Unknown;
    else
        report.verdict = RetentionVerdict::WithinLimit;
    return report;
}

} // namespace lumen::fix19
