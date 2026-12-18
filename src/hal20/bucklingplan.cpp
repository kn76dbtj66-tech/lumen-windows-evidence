// LUMEN hal20 buckling planning -- see bucklingplan.hpp.
// Arithmetic only: nothing is braced, propped, loaded or certified
// here. Johnson governs below the transition slenderness, Euler
// above it; the governing stress never exceeds yield.
#include "lumen/hal20/bucklingplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal20 {
namespace {

constexpr double kPi = 3.14159265358979323846;
bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }
bool nonNegative(double v) { return finite(v) && v >= 0.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

}  // namespace

double materialModulusGPa(BucklingMaterial m) {
    switch (m) {
        case BucklingMaterial::Steel: return 200.0;
        case BucklingMaterial::StainlessSteel: return 193.0;
        case BucklingMaterial::Aluminium: return 70.0;
        case BucklingMaterial::Timber: return 11.0;
        case BucklingMaterial::CarbonFibre: return 120.0;
    }
    return 0.0;
}

double materialYieldMPa(BucklingMaterial m) {
    switch (m) {
        case BucklingMaterial::Steel: return 355.0;
        case BucklingMaterial::StainlessSteel: return 220.0;
        case BucklingMaterial::Aluminium: return 240.0;
        case BucklingMaterial::Timber: return 24.0;
        case BucklingMaterial::CarbonFibre: return 600.0;
    }
    return 0.0;
}

const char* bucklingMaterialName(BucklingMaterial m) {
    switch (m) {
        case BucklingMaterial::Steel: return "steel";
        case BucklingMaterial::StainlessSteel: return "stainless-steel";
        case BucklingMaterial::Aluminium: return "aluminium";
        case BucklingMaterial::Timber: return "timber";
        case BucklingMaterial::CarbonFibre: return "carbon-fibre";
    }
    return "unknown";
}

double endConditionK(EndCondition e) {
    switch (e) {
        case EndCondition::PinnedPinned: return 1.0;
        case EndCondition::FixedPinned: return 0.7;
        case EndCondition::FixedFixed: return 0.5;
        case EndCondition::FixedFree: return 2.0;
    }
    return 0.0;
}

const char* endConditionName(EndCondition e) {
    switch (e) {
        case EndCondition::PinnedPinned: return "pinned-pinned";
        case EndCondition::FixedPinned: return "fixed-pinned";
        case EndCondition::FixedFixed: return "fixed-fixed";
        case EndCondition::FixedFree: return "fixed-free";
    }
    return "unknown";
}

double radiusOfGyrationM(double inertiaM4, double areaM2) {
    if (!positive(inertiaM4) || !positive(areaM2)) return 0.0;
    return std::sqrt(inertiaM4 / areaM2);
}

double effectiveLengthM(double k, double lengthM, bool bracedMidpoint) {
    if (!positive(k) || !positive(lengthM)) return 0.0;
    return k * lengthM * (bracedMidpoint ? 0.5 : 1.0);
}

double slendernessRatio(double effectiveLengthMValue, double radiusGyrationM) {
    if (!positive(effectiveLengthMValue) || !positive(radiusGyrationM))
        return 0.0;
    return effectiveLengthMValue / radiusGyrationM;
}

double eulerCriticalLoadN(double modulusGPa, double inertiaM4,
                          double effectiveLengthMValue) {
    if (!positive(modulusGPa) || !positive(inertiaM4) ||
        !positive(effectiveLengthMValue))
        return 0.0;
    return kPi * kPi * modulusGPa * 1e9 * inertiaM4 /
           (effectiveLengthMValue * effectiveLengthMValue);
}

double criticalStressMPa(double criticalLoadN, double areaM2) {
    if (!positive(criticalLoadN) || !positive(areaM2)) return 0.0;
    return criticalLoadN / areaM2 / 1e6;
}

double transitionSlenderness(double yieldMPa, double modulusGPa) {
    if (!positive(yieldMPa) || !positive(modulusGPa)) return 0.0;
    return std::sqrt(2.0 * kPi * kPi * modulusGPa * 1000.0 / yieldMPa);
}

double johnsonCriticalStressMPa(double yieldMPa, double slenderness,
                                double modulusGPa) {
    if (!positive(yieldMPa) || !nonNegative(slenderness) ||
        !positive(modulusGPa))
        return 0.0;
    const double stress =
        yieldMPa - (yieldMPa * yieldMPa /
                    (4.0 * kPi * kPi * modulusGPa * 1000.0)) *
                       slenderness * slenderness;
    return std::clamp(stress, 0.0, yieldMPa);
}

double governingCriticalStressMPa(double yieldMPa, double slenderness,
                                  double modulusGPa) {
    if (!positive(yieldMPa) || !positive(slenderness) ||
        !positive(modulusGPa))
        return 0.0;
    if (slenderness >= transitionSlenderness(yieldMPa, modulusGPa)) {
        const double euler = kPi * kPi * modulusGPa * 1000.0 /
                             (slenderness * slenderness);
        return std::min(euler, yieldMPa);
    }
    return johnsonCriticalStressMPa(yieldMPa, slenderness, modulusGPa);
}

double criticalLoadFromStressN(double stressMPa, double areaM2) {
    if (!positive(stressMPa) || !positive(areaM2)) return 0.0;
    return stressMPa * 1e6 * areaM2;
}

double allowableLoadN(double criticalLoadN, double safetyFactor) {
    if (!positive(criticalLoadN) || !positive(safetyFactor)) return 0.0;
    return criticalLoadN / safetyFactor;
}

double bucklingUtilisation(double appliedLoadN, double allowableLoadNValue) {
    if (!nonNegative(appliedLoadN) || !positive(allowableLoadNValue))
        return 0.0;
    return appliedLoadN / allowableLoadNValue;
}

double requiredInertiaM4(double appliedLoadN, double safetyFactor,
                         double modulusGPa, double effectiveLengthMValue) {
    if (!positive(appliedLoadN) || !positive(safetyFactor) ||
        !positive(modulusGPa) || !positive(effectiveLengthMValue))
        return 0.0;
    return appliedLoadN * safetyFactor * effectiveLengthMValue *
           effectiveLengthMValue / (kPi * kPi * modulusGPa * 1e9);
}

double maxEffectiveLengthM(double appliedLoadN, double safetyFactor,
                           double modulusGPa, double inertiaM4) {
    if (!positive(appliedLoadN) || !positive(safetyFactor) ||
        !positive(modulusGPa) || !positive(inertiaM4))
        return 0.0;
    return std::sqrt(kPi * kPi * modulusGPa * 1e9 * inertiaM4 /
                     (appliedLoadN * safetyFactor));
}

const char* bucklingVerdictName(BucklingVerdict v) {
    switch (v) {
        case BucklingVerdict::Stable: return "stable";
        case BucklingVerdict::Tight: return "tight";
        case BucklingVerdict::Buckling: return "buckling";
        case BucklingVerdict::Unsafe: return "unsafe";
    }
    return "unknown";
}

bool BucklingPlan::addMember(const BucklingMember& member,
                             std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(member.id)) return fail("invalid buckling member id");
    if (findMember(member.id)) return fail("duplicate buckling member id");
    if (!nonNegative(member.lengthM) || !nonNegative(member.areaM2) ||
        !nonNegative(member.inertiaM4) ||
        !nonNegative(member.radiusGyrationM) ||
        !nonNegative(member.kOverride) ||
        !nonNegative(member.appliedLoadN) ||
        !nonNegative(member.eccentricityMm) ||
        !nonNegative(member.modulusOverrideGPa) ||
        !nonNegative(member.yieldOverrideMPa))
        return fail("invalid buckling member figures");
    members_.push_back(member);
    return true;
}

bool BucklingPlan::removeMember(const std::string& id) {
    const auto it = std::remove_if(members_.begin(), members_.end(),
                                   [&](const BucklingMember& m) {
                                       return m.id == id;
                                   });
    if (it == members_.end()) return false;
    members_.erase(it, members_.end());
    return true;
}

const BucklingMember* BucklingPlan::findMember(const std::string& id) const {
    for (const auto& m : members_)
        if (m.id == id) return &m;
    return nullptr;
}

BucklingEvaluation BucklingPlan::evaluate() const {
    BucklingEvaluation ev;
    ev.members = static_cast<int>(members_.size());
    bool unsafe = false;
    bool buckling = false;
    bool haveCritical = false;
    auto& issues = ev.issues;

    if (!hal2::isValidId(spec_.id)) {
        addIssue(issues, hal2::Severity::Error, "invalid-buckling-id",
                 "buckling plan id is missing or invalid");
        unsafe = true;
    }
    if (!positive(spec_.safetyFactor) || !positive(spec_.maxSlenderness)) {
        addIssue(issues, hal2::Severity::Error, "invalid-buckling-spec",
                 "safety-factor/max-slenderness figures are invalid",
                 spec_.id);
        unsafe = true;
    }
    if (members_.empty()) {
        addIssue(issues, hal2::Severity::Error, "no-buckling-members",
                 "no buckling members are planned", spec_.id);
        unsafe = true;
    }

    for (const auto& member : members_) {
        const double modulus = positive(member.modulusOverrideGPa)
                                   ? member.modulusOverrideGPa
                                   : materialModulusGPa(member.material);
        const double yield = positive(member.yieldOverrideMPa)
                                 ? member.yieldOverrideMPa
                                 : materialYieldMPa(member.material);
        const double k = positive(member.kOverride)
                             ? member.kOverride
                             : endConditionK(member.endCondition);
        const double radius =
            positive(member.radiusGyrationM)
                ? member.radiusGyrationM
                : radiusOfGyrationM(member.inertiaM4, member.areaM2);
        if (!positive(member.lengthM) || !positive(member.areaM2) ||
            !positive(radius) || !positive(k) || !positive(modulus) ||
            !positive(yield)) {
            addIssue(issues, hal2::Severity::Error, "unknown-member-section",
                     "member length/area/section/material figures are "
                     "unknown",
                     member.id);
            unsafe = true;
            continue;
        }
        if (!positive(member.appliedLoadN)) {
            addIssue(issues, hal2::Severity::Error, "unknown-applied-load",
                     "axial applied load is unknown", member.id);
            unsafe = true;
            continue;
        }
        ev.totalAppliedLoadN += member.appliedLoadN;
        const double le =
            effectiveLengthM(k, member.lengthM, member.bracedMidpoint);
        const double lambda = slendernessRatio(le, radius);
        ev.maxSlenderness = std::max(ev.maxSlenderness, lambda);
        const double stress =
            governingCriticalStressMPa(yield, lambda, modulus);
        const double critical = criticalLoadFromStressN(stress, member.areaM2);
        if (!haveCritical || critical < ev.minCriticalLoadN)
            ev.minCriticalLoadN = critical;
        haveCritical = true;
        const double allowable = allowableLoadN(critical, spec_.safetyFactor);
        const double util = bucklingUtilisation(member.appliedLoadN, allowable);
        ev.maxUtilisation = std::max(ev.maxUtilisation, util);

        if (lambda > spec_.maxSlenderness) {
            addIssue(issues, hal2::Severity::Error, "slenderness-above-ceiling",
                     "slenderness exceeds the planning ceiling", member.id);
            buckling = true;
        } else if (lambda > 0.85 * spec_.maxSlenderness) {
            addIssue(issues, hal2::Severity::Warning, "slenderness-tight",
                     "slenderness is within 15% of the ceiling", member.id);
        }
        if (member.appliedLoadN >= critical) {
            addIssue(issues, hal2::Severity::Error, "load-above-critical",
                     "applied load reaches the critical buckling load",
                     member.id);
            if (member.overPublic || spec_.publicArea)
                unsafe = true;
            else
                buckling = true;
        } else if (util > 1.0) {
            addIssue(issues, hal2::Severity::Error, "utilisation-above-one",
                     "applied load exceeds the allowable load", member.id);
            buckling = true;
        } else if (util > 0.85) {
            addIssue(issues, hal2::Severity::Warning, "utilisation-tight",
                     "utilisation is above 85% of allowable", member.id);
        }
        if (lambda < transitionSlenderness(yield, modulus) &&
            stress > 0.9 * yield)
            addIssue(issues, hal2::Severity::Warning, "stocky-member-yielding",
                     "stocky member: governing stress is near yield, "
                     "squash/connection checks govern",
                     member.id);
        if (member.endCondition == EndCondition::FixedFree &&
            !positive(member.kOverride))
            addIssue(issues, hal2::Severity::Warning, "cantilever-member",
                     "fixed-free member: effective length is doubled, "
                     "check tip restraint",
                     member.id);
        if (member.eccentricityMm > member.lengthM * 10.0)
            addIssue(issues, hal2::Severity::Warning,
                     "eccentricity-not-modelled",
                     "load eccentricity over L/100: bending interaction "
                     "is not modelled here",
                     member.id);
    }

    const bool anyWarning =
        std::any_of(issues.begin(), issues.end(), [](const hal2::Issue& i) {
            return i.severity == hal2::Severity::Warning;
        });
    if (unsafe)
        ev.verdict = BucklingVerdict::Unsafe;
    else if (buckling)
        ev.verdict = BucklingVerdict::Buckling;
    else if (anyWarning || ev.maxUtilisation > 0.7)
        ev.verdict = BucklingVerdict::Tight;
    else
        ev.verdict = BucklingVerdict::Stable;
    return ev;
}

BucklingPlan BucklingPlan::withLoadScale(double factor) const {
    BucklingPlan copy = *this;
    if (positive(factor))
        for (auto& m : copy.members_) m.appliedLoadN *= factor;
    return copy;
}
BucklingPlan BucklingPlan::withBracing() const {
    BucklingPlan copy = *this;
    for (auto& m : copy.members_) m.bracedMidpoint = true;
    return copy;
}
BucklingPlan BucklingPlan::withLengthScale(double factor) const {
    BucklingPlan copy = *this;
    if (positive(factor))
        for (auto& m : copy.members_) m.lengthM *= factor;
    return copy;
}
BucklingPlan BucklingPlan::withSafetyFactor(double factor) const {
    BucklingPlan copy = *this;
    copy.spec_.safetyFactor = factor;
    return copy;
}

std::vector<hal2::Issue> BucklingPlan::validate() const {
    return evaluate().issues;
}

std::string BucklingPlan::summary() const {
    const BucklingEvaluation ev = evaluate();
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "buckling %s: %s, %d members, applied %.0f N, max "
                  "utilisation %.2f, max slenderness %.0f, min critical "
                  "%.0f N, %zu issues",
                  spec_.id.c_str(), bucklingVerdictName(ev.verdict),
                  ev.members, ev.totalAppliedLoadN, ev.maxUtilisation,
                  ev.maxSlenderness, ev.minCriticalLoadN, ev.issues.size());
    return buf;
}

std::string BucklingPlan::toCsv() const {
    std::string out =
        "member,material,length_m,area_m2,inertia_m4,end_condition,braced,"
        "applied_n,eccentricity_mm,over_public\n";
    char buf[384];
    for (const auto& m : members_) {
        std::snprintf(buf, sizeof(buf),
                      "%s,%s,%.2f,%.6f,%.3e,%s,%d,%.0f,%.1f,%d\n",
                      m.id.c_str(), bucklingMaterialName(m.material),
                      m.lengthM, m.areaM2, m.inertiaM4,
                      endConditionName(m.endCondition),
                      m.bracedMidpoint ? 1 : 0, m.appliedLoadN,
                      m.eccentricityMm, m.overPublic ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal20
