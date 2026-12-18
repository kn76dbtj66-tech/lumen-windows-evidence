#pragma once
// LUMEN hal20 -- vibration isolation (single-degree-of-freedom)
// planning.
//
// Earlier layers: hal13 connector "vibration" is a locking-type
// score, hal17 span is static sag, hal19 seismic is quasi-static
// base shear. None planned dynamic response. This module plans
// that arithmetic: isolator natural frequency from stiffness/mass
// (or static deflection), frequency ratio against an excitation,
// force/motion transmissibility with damping, isolation efficiency,
// resonance amplification, and velocity/acceleration amplitudes
// from a displacement amplitude.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here
// mounts, isolates, shakes or measures anything, opens a
// device/socket, transmits DMX/RF/network traffic, or enables
// output. The SDOF model is a labelled planning heuristic (one
// mass, one spring, viscous damping), not a vibration survey, a
// shock/drop qualification, or a substitute for manufacturer
// isolator curves and measured spectra. Unknown mass, stiffness,
// excitation or damping near resonance never passes silently.
// No wall clock.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal20 {

// Natural frequency sqrt(k/m)/(2*pi) (Hz). Invalid -> 0.
[[nodiscard]] double naturalFrequencyHz(double stiffnessNPerM, double massKg);
// Total stiffness that puts `massKg` at `frequencyHz` (N/m).
[[nodiscard]] double stiffnessForFrequencyNPerM(double frequencyHz,
                                                double massKg);
// Static deflection under weight m*g/k (mm). Invalid -> 0.
[[nodiscard]] double staticDeflectionMm(double massKg, double stiffnessNPerM);
// Natural frequency implied by a static deflection (Hz),
// 15.76/sqrt(delta_mm). Invalid -> 0.
[[nodiscard]] double frequencyFromDeflectionHz(double deflectionMm);
// Excitation / natural frequency ratio. Invalid -> 0.
[[nodiscard]] double frequencyRatio(double excitationHz, double naturalHz);
// SDOF transmissibility at ratio r with damping ratio zeta:
// sqrt((1+(2*zeta*r)^2) / ((1-r^2)^2+(2*zeta*r)^2)).
// Invalid (r<=0, zeta<0 or >=1) -> 0. Undamped r=1 -> 0 (singular,
// reported by callers as resonance, never as isolation).
[[nodiscard]] double transmissibility(double ratio, double dampingRatio);
// Isolation efficiency (1-T)*100 (%); negative when amplifying.
[[nodiscard]] double isolationEfficiencyPercent(double transmissibilityValue);
// Quality factor Q = 1/(2*zeta). Invalid -> 0.
[[nodiscard]] double qualityFactor(double dampingRatio);
// Critical damping 2*sqrt(k*m) (N*s/m). Invalid -> 0.
[[nodiscard]] double criticalDampingNsPerM(double stiffnessNPerM, double massKg);
// Damping ratio c/c_crit. Invalid -> 0.
[[nodiscard]] double dampingRatioFromCoefficient(double coefficientNsPerM,
                                                 double stiffnessNPerM,
                                                 double massKg);
// Velocity amplitude 2*pi*f*A (mm/s) from displacement amplitude.
[[nodiscard]] double velocityAmplitudeMmS(double displacementMm, double freqHz);
// Acceleration amplitude (2*pi*f)^2*A (m/s^2, A given in mm).
[[nodiscard]] double accelerationAmplitudeMS2(double displacementMm,
                                              double freqHz);
// Acceleration amplitude in g (9.80665 m/s^2).
[[nodiscard]] double accelerationAmplitudeG(double displacementMm, double freqHz);
// Highest natural frequency that still hits an undamped
// transmissibility target T<1 at an excitation: f/sqrt(1+1/T).
[[nodiscard]] double requiredNaturalFrequencyHz(double excitationHz,
                                                double targetTransmissibility);

struct VibrationItem {
    std::string id;
    double massKg = 0.0;                 // isolated mass, 0 = unknown
    double isolatorStiffnessNPerM = 0.0; // TOTAL for all mounts, 0 = unknown
    int isolatorCount = 0;               // 0 = unknown/not stated
    double dampingRatio = 0.0;           // 0 = unknown
    double excitationHz = 0.0;           // dominant forcing, 0 = unknown
    double excitationDisplacementMm = 0.0;  // amplitude, 0 = unknown
    double isolatorTravelMm = 0.0;       // usable travel, 0 = unknown
    bool sensitiveEquipment = false;     // projector, laser, console...
    bool rigidlyMounted = false;         // no isolators at all
};

struct VibrationSpec {
    std::string id;
    double maxTransmissibility = 0.20;  // isolation target (T ceiling)
    double maxAccelerationG = 0.50;     // planning ceiling at the mass
    bool publicArea = false;
};

enum class VibrationVerdict { Isolated, Tight, Amplified, Unsafe };
[[nodiscard]] const char* vibrationVerdictName(VibrationVerdict v);

struct VibrationEvaluation {
    int items = 0;
    double maxTransmissibility = 0.0;
    double minIsolationEfficiencyPercent = 0.0;
    double closestRatioToResonance = 0.0;  // ratio nearest 1, 0 = none
    double maxAccelerationG = 0.0;
    VibrationVerdict verdict = VibrationVerdict::Isolated;
    std::vector<hal2::Issue> issues;
};

class VibrationPlan {
public:
    void setSpec(const VibrationSpec& s) { spec_ = s; }
    [[nodiscard]] const VibrationSpec& spec() const { return spec_; }

    bool addItem(const VibrationItem& item, std::string* error = nullptr);
    bool removeItem(const std::string& id);
    [[nodiscard]] const std::vector<VibrationItem>& items() const {
        return items_;
    }
    [[nodiscard]] const VibrationItem* findItem(const std::string& id) const;

    [[nodiscard]] VibrationEvaluation evaluate() const;

    // What-ifs (copies): softer/stiffer mounts, assumed damping,
    // heavier mass, a different excitation frequency.
    [[nodiscard]] VibrationPlan withStiffnessScale(double factor) const;
    [[nodiscard]] VibrationPlan withDampingRatio(double zeta) const;
    [[nodiscard]] VibrationPlan withMassScale(double factor) const;
    [[nodiscard]] VibrationPlan withExcitationHz(double hz) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    VibrationSpec spec_;
    std::vector<VibrationItem> items_;
};

}  // namespace lumen::hal20
