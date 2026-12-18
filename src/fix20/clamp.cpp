#include "lumen/fix20/clamp.hpp"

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

bool validLoad(double loadN, double safetyFactor) {
    return finite(loadN) && loadN >= 0.0 && finite(safetyFactor) && safetyFactor >= 1.0;
}

} // namespace

std::vector<ClampIssue> validateClampCase(const ClampCase& c) {
    std::vector<ClampIssue> issues;
    if (!finite(c.boltDiameterM) || c.boltDiameterM <= 0.0)
        issues.push_back({"diameter-not-positive",
                          "boltDiameterM must be > 0, got " + num(c.boltDiameterM)});
    if (!finite(c.torqueNm) || c.torqueNm < 0.0)
        issues.push_back({"torque-negative", "torqueNm must be >= 0, got " + num(c.torqueNm)});
    if (c.nutFactorK && (!finite(*c.nutFactorK) || *c.nutFactorK <= 0.0 || *c.nutFactorK > 2.0))
        issues.push_back({"nut-factor-out-of-domain",
                          "nutFactorK must be in (0, 2], got " + num(*c.nutFactorK)});
    if (c.frictionCoeff &&
        (!finite(*c.frictionCoeff) || *c.frictionCoeff < 0.0 || *c.frictionCoeff > 2.0))
        issues.push_back({"friction-out-of-domain",
                          "frictionCoeff must be in [0, 2], got " + num(*c.frictionCoeff)});
    if (c.boltCount < 1)
        issues.push_back({"bolt-count-invalid",
                          "boltCount must be >= 1, got " + num(c.boltCount)});
    if (c.frictionInterfaces < 1)
        issues.push_back({"interfaces-invalid",
                          "frictionInterfaces must be >= 1, got " + num(c.frictionInterfaces)});
    return issues;
}

bool isValidClampCase(const ClampCase& c) { return validateClampCase(c).empty(); }

std::optional<double> preloadPerBoltN(const ClampCase& c) {
    if (!isValidClampCase(c) || !c.nutFactorK) return std::nullopt; // unknown stays unknown
    return c.torqueNm / (*c.nutFactorK * c.boltDiameterM);
}

std::optional<double> totalNormalForceN(const ClampCase& c) {
    const auto preload = preloadPerBoltN(c);
    if (!preload) return std::nullopt;
    return *preload * c.boltCount;
}

std::optional<double> slipCapacityN(const ClampCase& c) {
    const auto normal = totalNormalForceN(c);
    if (!normal || !c.frictionCoeff) return std::nullopt;
    return *c.frictionCoeff * *normal * c.frictionInterfaces;
}

std::optional<double> nominalBoltStressPa(const ClampCase& c) {
    const auto preload = preloadPerBoltN(c);
    if (!preload) return std::nullopt;
    const double area = kPi * c.boltDiameterM * c.boltDiameterM / 4.0;
    return *preload / area;
}

std::optional<double> contactPressurePa(const ClampCase& c, double contactAreaM2) {
    const auto normal = totalNormalForceN(c);
    if (!normal || !finite(contactAreaM2) || contactAreaM2 <= 0.0) return std::nullopt;
    return *normal / contactAreaM2;
}

std::optional<double> requiredPreloadPerBoltN(const ClampCase& c, double loadN,
                                              double safetyFactor) {
    if (!isValidClampCase(c) || !validLoad(loadN, safetyFactor) || !c.frictionCoeff ||
        *c.frictionCoeff == 0.0)
        return std::nullopt; // unknown/zero friction cannot hold by friction
    return loadN * safetyFactor /
           (*c.frictionCoeff * c.frictionInterfaces * c.boltCount);
}

std::optional<double> requiredTorqueNm(const ClampCase& c, double loadN,
                                       double safetyFactor) {
    const auto preload = requiredPreloadPerBoltN(c, loadN, safetyFactor);
    if (!preload || !c.nutFactorK) return std::nullopt;
    return *c.nutFactorK * c.boltDiameterM * *preload;
}

std::optional<double> utilisation(const ClampCase& c, double loadN, double safetyFactor) {
    const auto capacity = slipCapacityN(c);
    if (!capacity || !validLoad(loadN, safetyFactor)) return std::nullopt;
    const double factored = loadN * safetyFactor;
    if (*capacity == 0.0) {
        if (factored == 0.0) return 0.0; // honestly nothing asked of nothing
        return std::nullopt;             // unbounded, never faked
    }
    return factored / *capacity;
}

std::optional<double> slipMarginN(const ClampCase& c, double loadN, double safetyFactor) {
    const auto capacity = slipCapacityN(c);
    if (!capacity || !validLoad(loadN, safetyFactor)) return std::nullopt;
    return *capacity - loadN * safetyFactor;
}

const char* toString(ClampVerdict v) {
    switch (v) {
        case ClampVerdict::WithinCapacity: return "WithinCapacity";
        case ClampVerdict::ExceedsCapacity: return "ExceedsCapacity";
        case ClampVerdict::Unknown: return "Unknown";
        case ClampVerdict::Invalid: return "Invalid";
    }
    return "Unknown";
}

ClampFleetReport clampFleetReport(const std::vector<ClampEntry>& entries) {
    ClampFleetReport report;
    bool anyInvalid = false;
    for (const auto& e : entries) {
        bool entryInvalid = false;
        if (e.clamp) {
            for (auto issue : validateClampCase(*e.clamp)) {
                issue.detail = e.name + ": " + issue.detail;
                report.issues.push_back(issue);
                entryInvalid = true;
            }
        }
        if (e.loadN && (!finite(*e.loadN) || *e.loadN < 0.0)) {
            report.issues.push_back(
                {"load-negative", e.name + ": loadN must be >= 0, got " + num(*e.loadN)});
            entryInvalid = true;
        }
        if (e.safetyFactor && (!finite(*e.safetyFactor) || *e.safetyFactor < 1.0)) {
            report.issues.push_back({"safety-factor-below-one",
                                     e.name + ": safetyFactor must be >= 1, got " +
                                         num(*e.safetyFactor)});
            entryInvalid = true;
        }
        if (entryInvalid) {
            anyInvalid = true;
            continue;
        }
        // Unknown K or mu is unknown capacity, never counted as holding.
        if (!e.clamp || !e.loadN || !e.safetyFactor || !e.clamp->nutFactorK ||
            !e.clamp->frictionCoeff) {
            report.unknownNames.push_back(e.name);
            continue;
        }
        ++report.knownCount;
        const double margin = *slipMarginN(*e.clamp, *e.loadN, *e.safetyFactor);
        if (margin < 0.0) report.exceedsNames.push_back(e.name);
        if (!report.worstMarginN || margin < *report.worstMarginN) {
            report.worstMarginN = margin;
            report.worstName = e.name;
        }
    }
    if (anyInvalid)
        report.verdict = ClampVerdict::Invalid;
    else if (!report.exceedsNames.empty())
        report.verdict = ClampVerdict::ExceedsCapacity;
    else if (!report.unknownNames.empty() || report.knownCount == 0)
        report.verdict = ClampVerdict::Unknown;
    else
        report.verdict = ClampVerdict::WithinCapacity;
    return report;
}

} // namespace lumen::fix20
