// LUMEN hal20 vibration planning -- see vibrationplan.hpp.
// Arithmetic only: nothing is mounted, isolated, shaken or measured
// here. Undamped exact resonance is singular and is reported as an
// issue, never as a transmissibility of zero in disguise: evaluate()
// treats a computed T of 0 at ratio ~1 as resonance.
#include "lumen/hal20/vibrationplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::hal20 {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kG = 9.80665;
bool finite(double v) { return std::isfinite(v); }
bool positive(double v) { return finite(v) && v > 0.0; }
bool nonNegative(double v) { return finite(v) && v >= 0.0; }

void addIssue(std::vector<hal2::Issue>& issues, hal2::Severity sev,
              const char* code, const std::string& message,
              const std::string& context = {}) {
    issues.push_back(hal2::Issue{sev, code, message, context});
}

}  // namespace

double naturalFrequencyHz(double stiffnessNPerM, double massKg) {
    if (!positive(stiffnessNPerM) || !positive(massKg)) return 0.0;
    return std::sqrt(stiffnessNPerM / massKg) / (2.0 * kPi);
}

double stiffnessForFrequencyNPerM(double frequencyHz, double massKg) {
    if (!positive(frequencyHz) || !positive(massKg)) return 0.0;
    const double omega = 2.0 * kPi * frequencyHz;
    return omega * omega * massKg;
}

double staticDeflectionMm(double massKg, double stiffnessNPerM) {
    if (!positive(massKg) || !positive(stiffnessNPerM)) return 0.0;
    return massKg * kG / stiffnessNPerM * 1000.0;
}

double frequencyFromDeflectionHz(double deflectionMm) {
    if (!positive(deflectionMm)) return 0.0;
    return 15.76 / std::sqrt(deflectionMm);
}

double frequencyRatio(double excitationHz, double naturalHz) {
    if (!positive(excitationHz) || !positive(naturalHz)) return 0.0;
    return excitationHz / naturalHz;
}

double transmissibility(double ratio, double dampingRatio) {
    if (!positive(ratio) || !finite(dampingRatio) || dampingRatio < 0.0 ||
        dampingRatio >= 1.0)
        return 0.0;
    const double twoZetaR = 2.0 * dampingRatio * ratio;
    const double denom =
        (1.0 - ratio * ratio) * (1.0 - ratio * ratio) + twoZetaR * twoZetaR;
    if (!positive(denom)) return 0.0;  // undamped resonance singularity
    return std::sqrt((1.0 + twoZetaR * twoZetaR) / denom);
}

double isolationEfficiencyPercent(double transmissibilityValue) {
    if (!nonNegative(transmissibilityValue)) return 0.0;
    return (1.0 - transmissibilityValue) * 100.0;
}

double qualityFactor(double dampingRatio) {
    if (!positive(dampingRatio) || dampingRatio >= 1.0) return 0.0;
    return 1.0 / (2.0 * dampingRatio);
}

double criticalDampingNsPerM(double stiffnessNPerM, double massKg) {
    if (!positive(stiffnessNPerM) || !positive(massKg)) return 0.0;
    return 2.0 * std::sqrt(stiffnessNPerM * massKg);
}

double dampingRatioFromCoefficient(double coefficientNsPerM,
                                   double stiffnessNPerM, double massKg) {
    const double crit = criticalDampingNsPerM(stiffnessNPerM, massKg);
    if (!nonNegative(coefficientNsPerM) || !positive(crit)) return 0.0;
    return coefficientNsPerM / crit;
}

double velocityAmplitudeMmS(double displacementMm, double freqHz) {
    if (!nonNegative(displacementMm) || !positive(freqHz)) return 0.0;
    return 2.0 * kPi * freqHz * displacementMm;
}

double accelerationAmplitudeMS2(double displacementMm, double freqHz) {
    if (!nonNegative(displacementMm) || !positive(freqHz)) return 0.0;
    const double omega = 2.0 * kPi * freqHz;
    return omega * omega * displacementMm / 1000.0;
}

double accelerationAmplitudeG(double displacementMm, double freqHz) {
    return accelerationAmplitudeMS2(displacementMm, freqHz) / kG;
}

double requiredNaturalFrequencyHz(double excitationHz,
                                  double targetTransmissibility) {
    if (!positive(excitationHz) || !positive(targetTransmissibility) ||
        targetTransmissibility >= 1.0)
        return 0.0;
    return excitationHz / std::sqrt(1.0 + 1.0 / targetTransmissibility);
}

const char* vibrationVerdictName(VibrationVerdict v) {
    switch (v) {
        case VibrationVerdict::Isolated: return "isolated";
        case VibrationVerdict::Tight: return "tight";
        case VibrationVerdict::Amplified: return "amplified";
        case VibrationVerdict::Unsafe: return "unsafe";
    }
    return "unknown";
}

bool VibrationPlan::addItem(const VibrationItem& item, std::string* error) {
    auto fail = [&](const char* msg) {
        if (error) *error = msg;
        return false;
    };
    if (!hal2::isValidId(item.id)) return fail("invalid vibration item id");
    if (findItem(item.id)) return fail("duplicate vibration item id");
    if (!nonNegative(item.massKg) ||
        !nonNegative(item.isolatorStiffnessNPerM) || item.isolatorCount < 0 ||
        !finite(item.dampingRatio) || item.dampingRatio < 0.0 ||
        item.dampingRatio >= 1.0 || !nonNegative(item.excitationHz) ||
        !nonNegative(item.excitationDisplacementMm) ||
        !nonNegative(item.isolatorTravelMm))
        return fail("invalid vibration item figures");
    items_.push_back(item);
    return true;
}

bool VibrationPlan::removeItem(const std::string& id) {
    const auto it = std::remove_if(items_.begin(), items_.end(),
                                   [&](const VibrationItem& i) {
                                       return i.id == id;
                                   });
    if (it == items_.end()) return false;
    items_.erase(it, items_.end());
    return true;
}

const VibrationItem* VibrationPlan::findItem(const std::string& id) const {
    for (const auto& i : items_)
        if (i.id == id) return &i;
    return nullptr;
}

VibrationEvaluation VibrationPlan::evaluate() const {
    VibrationEvaluation ev;
    ev.items = static_cast<int>(items_.size());
    bool unsafe = false;
    bool amplified = false;
    bool haveRatio = false;
    bool haveEfficiency = false;
    auto& issues = ev.issues;

    if (!hal2::isValidId(spec_.id)) {
        addIssue(issues, hal2::Severity::Error, "invalid-vibration-id",
                 "vibration plan id is missing or invalid");
        unsafe = true;
    }
    if (!positive(spec_.maxTransmissibility) ||
        spec_.maxTransmissibility >= 1.0 ||
        !positive(spec_.maxAccelerationG)) {
        addIssue(issues, hal2::Severity::Error, "invalid-vibration-spec",
                 "transmissibility/acceleration figures are invalid",
                 spec_.id);
        unsafe = true;
    }
    if (items_.empty()) {
        addIssue(issues, hal2::Severity::Error, "no-vibration-items",
                 "no vibration items are planned", spec_.id);
        unsafe = true;
    }

    for (const auto& item : items_) {
        if (item.rigidlyMounted) {
            addIssue(issues, hal2::Severity::Warning, "rigidly-mounted",
                     "item is rigidly mounted: excitation passes through "
                     "unattenuated (T = 1)",
                     item.id);
            ev.maxTransmissibility = std::max(ev.maxTransmissibility, 1.0);
            if (!haveEfficiency ||
                isolationEfficiencyPercent(1.0) <
                    ev.minIsolationEfficiencyPercent)
                ev.minIsolationEfficiencyPercent =
                    isolationEfficiencyPercent(1.0);
            haveEfficiency = true;
            if (item.sensitiveEquipment) amplified = true;
            continue;
        }
        if (!positive(item.massKg) ||
            !positive(item.isolatorStiffnessNPerM) ||
            !positive(item.excitationHz)) {
            addIssue(issues, hal2::Severity::Error, "unknown-vibration-input",
                     "mass/isolator stiffness/excitation frequency is "
                     "unknown",
                     item.id);
            unsafe = true;
            continue;
        }
        const double fn =
            naturalFrequencyHz(item.isolatorStiffnessNPerM, item.massKg);
        const double ratio = frequencyRatio(item.excitationHz, fn);
        if (!haveRatio ||
            std::fabs(ratio - 1.0) <
                std::fabs(ev.closestRatioToResonance - 1.0))
            ev.closestRatioToResonance = ratio;
        haveRatio = true;

        const bool nearResonance = ratio >= 0.8 && ratio <= 1.25;
        if (!positive(item.dampingRatio)) {
            if (nearResonance) {
                addIssue(issues, hal2::Severity::Error,
                         "unknown-damping-at-resonance",
                         "damping is unknown inside the resonance band; "
                         "amplification cannot be bounded",
                         item.id);
                unsafe = true;
            } else {
                addIssue(issues, hal2::Severity::Warning, "unknown-damping",
                         "damping ratio is unknown; undamped "
                         "transmissibility assumed",
                         item.id);
            }
        }
        const double t = transmissibility(ratio, item.dampingRatio);
        if (nearResonance) {
            addIssue(issues, hal2::Severity::Error, "resonance-band",
                     "frequency ratio is inside the 0.8-1.25 resonance "
                     "band",
                     item.id);
            if (item.sensitiveEquipment || spec_.publicArea)
                unsafe = true;
            else
                amplified = true;
        }
        if (positive(t)) {
            ev.maxTransmissibility = std::max(ev.maxTransmissibility, t);
            const double eff = isolationEfficiencyPercent(t);
            if (!haveEfficiency || eff < ev.minIsolationEfficiencyPercent)
                ev.minIsolationEfficiencyPercent = eff;
            haveEfficiency = true;
            if (t > 1.0 && !nearResonance) {
                addIssue(issues, hal2::Severity::Error, "amplification",
                         "transmissibility above 1: isolators amplify "
                         "the excitation",
                         item.id);
                amplified = true;
            } else if (t > spec_.maxTransmissibility && !nearResonance) {
                addIssue(issues, hal2::Severity::Warning,
                         "isolation-target-missed",
                         "transmissibility exceeds the isolation target",
                         item.id);
            }
        }
        if (ratio <= std::sqrt(2.0) && !nearResonance)
            addIssue(issues, hal2::Severity::Warning, "below-isolation-onset",
                     "frequency ratio at or below sqrt(2): no isolation "
                     "is possible yet",
                     item.id);

        const double deflection =
            staticDeflectionMm(item.massKg, item.isolatorStiffnessNPerM);
        if (positive(item.isolatorTravelMm) &&
            deflection > item.isolatorTravelMm) {
            addIssue(issues, hal2::Severity::Error, "isolator-bottoming",
                     "static deflection exceeds usable isolator travel",
                     item.id);
            amplified = true;
        }
        if (item.isolatorCount == 1)
            addIssue(issues, hal2::Severity::Warning, "single-isolator",
                     "single isolator: rocking modes are not modelled",
                     item.id);

        if (positive(item.excitationDisplacementMm)) {
            // Transmitted amplitude scales by T (T=0 only at the
            // undamped singularity, already flagged above).
            const double transmittedMm = item.excitationDisplacementMm * t;
            const double accelG =
                accelerationAmplitudeG(transmittedMm, item.excitationHz);
            ev.maxAccelerationG = std::max(ev.maxAccelerationG, accelG);
            if (accelG > spec_.maxAccelerationG) {
                addIssue(issues, hal2::Severity::Error,
                         "acceleration-above-ceiling",
                         "transmitted acceleration exceeds the planning "
                         "ceiling",
                         item.id);
                if (item.sensitiveEquipment)
                    unsafe = true;
                else
                    amplified = true;
            } else if (accelG > 0.85 * spec_.maxAccelerationG) {
                addIssue(issues, hal2::Severity::Warning,
                         "acceleration-tight",
                         "transmitted acceleration is within 15% of "
                         "the ceiling",
                         item.id);
            }
        }
    }

    const bool anyWarning =
        std::any_of(issues.begin(), issues.end(), [](const hal2::Issue& i) {
            return i.severity == hal2::Severity::Warning;
        });
    if (unsafe)
        ev.verdict = VibrationVerdict::Unsafe;
    else if (amplified)
        ev.verdict = VibrationVerdict::Amplified;
    else if (anyWarning)
        ev.verdict = VibrationVerdict::Tight;
    else
        ev.verdict = VibrationVerdict::Isolated;
    return ev;
}

VibrationPlan VibrationPlan::withStiffnessScale(double factor) const {
    VibrationPlan copy = *this;
    if (positive(factor))
        for (auto& i : copy.items_) i.isolatorStiffnessNPerM *= factor;
    return copy;
}
VibrationPlan VibrationPlan::withDampingRatio(double zeta) const {
    VibrationPlan copy = *this;
    if (finite(zeta) && zeta >= 0.0 && zeta < 1.0)
        for (auto& i : copy.items_) i.dampingRatio = zeta;
    return copy;
}
VibrationPlan VibrationPlan::withMassScale(double factor) const {
    VibrationPlan copy = *this;
    if (positive(factor))
        for (auto& i : copy.items_) i.massKg *= factor;
    return copy;
}
VibrationPlan VibrationPlan::withExcitationHz(double hz) const {
    VibrationPlan copy = *this;
    for (auto& i : copy.items_) i.excitationHz = hz;
    return copy;
}

std::vector<hal2::Issue> VibrationPlan::validate() const {
    return evaluate().issues;
}

std::string VibrationPlan::summary() const {
    const VibrationEvaluation ev = evaluate();
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "vibration %s: %s, %d items, max transmissibility %.3f, "
                  "min isolation %.1f%%, closest ratio %.2f, max accel "
                  "%.2f g, %zu issues",
                  spec_.id.c_str(), vibrationVerdictName(ev.verdict),
                  ev.items, ev.maxTransmissibility,
                  ev.minIsolationEfficiencyPercent,
                  ev.closestRatioToResonance, ev.maxAccelerationG,
                  ev.issues.size());
    return buf;
}

std::string VibrationPlan::toCsv() const {
    std::string out =
        "item,mass_kg,stiffness_n_per_m,isolators,damping,excitation_hz,"
        "displacement_mm,travel_mm,sensitive,rigid\n";
    char buf[384];
    for (const auto& i : items_) {
        std::snprintf(buf, sizeof(buf),
                      "%s,%.1f,%.0f,%d,%.3f,%.2f,%.3f,%.1f,%d,%d\n",
                      i.id.c_str(), i.massKg, i.isolatorStiffnessNPerM,
                      i.isolatorCount, i.dampingRatio, i.excitationHz,
                      i.excitationDisplacementMm, i.isolatorTravelMm,
                      i.sensitiveEquipment ? 1 : 0,
                      i.rigidlyMounted ? 1 : 0);
        out += buf;
    }
    return out;
}

}  // namespace lumen::hal20
