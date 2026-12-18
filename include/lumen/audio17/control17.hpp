// LUMEN audio17 — control preview: PID with anti-windup and derivative on
// measurement, step-response metrics, Ziegler-Nichols tuning, discrete
// transfer-function step response, pole stability (Durand-Kerner roots),
// continuous Bode gain/phase margins. Simulation only: gains are preview
// suggestions, never applied to hardware or any physical output.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio17 {

struct PidSpec17 {
    double kp = 1.0;
    double ki = 0.0;  // per second
    double kd = 0.0;  // seconds
    double dt = 0.01;
    double outMin = -1e9;
    double outMax = 1e9;
    double derivativeFilter01 = 0.0;  // 0 = raw, ->1 heavy smoothing
};

struct PidResult17 {
    bool valid = false;
    std::vector<double> output;
    std::vector<double> error;
    double integral = 0.0;
    double finalError = 0.0;
    double maxAbsOutput = 0.0;
    int saturatedSteps = 0;
};

// Stateful PID: conditional-integration anti-windup, derivative on
// measurement (no setpoint kick), output clamping.
class PidController17 {
public:
    explicit PidController17(PidSpec17 spec) : spec_(spec) {}
    void reset();
    double step(double setpoint, double measurement);
    double integral() const { return integral_; }
    bool saturated() const { return saturated_; }

private:
    PidSpec17 spec_;
    double integral_ = 0.0;
    double prevMeasurement_ = 0.0;
    double derivFiltered_ = 0.0;
    bool first_ = true;
    bool saturated_ = false;
};

// Open-loop replay: controller output for given setpoint/measurement series.
PidResult17 simulatePid17(const PidSpec17& spec,
                          std::span<const double> setpoint,
                          std::span<const double> measurement);
std::string pidJson17(const PidResult17& r);
std::string pidExplain17(const PidResult17& r);

struct StepMetrics17 {
    bool valid = false;
    double riseTimeSec = 0.0;      // 10% -> 90% of setpoint step
    double settlingTimeSec = 0.0;  // last exit from +-2% band
    double overshoot01 = 0.0;      // (peak-setpoint)/step, >= 0
    double steadyStateError = 0.0;
    double peakValue = 0.0;
    double iae = 0.0;  // integral of |error| dt
};

StepMetrics17 stepMetrics17(std::span<const double> tSec,
                            std::span<const double> y, double setpoint);
std::string stepMetricsJson17(const StepMetrics17& r);
std::string stepMetricsExplain17(const StepMetrics17& r);

enum class ZnKind17 { P, PI, PID };
struct ZnResult17 {
    bool valid = false;
    double ku = 0.0, tu = 0.0;
    double kp = 0.0, ki = 0.0, kd = 0.0;  // ki per sec, kd sec (parallel form)
};

// Classic Ziegler-Nichols ultimate-gain rules.
ZnResult17 zieglerNichols17(double ultimateGain, double ultimatePeriodSec,
                            ZnKind17 kind = ZnKind17::PID);
std::string znJson17(const ZnResult17& r);
std::string znExplain17(const ZnResult17& r);

struct StabilityResult17 {
    bool valid = false;
    bool stable = false;  // all poles strictly inside unit circle
    double maxRootMagnitude = 0.0;
    int roots = 0;
};

// Poles of a discrete denominator a0 z^n + a1 z^(n-1) + ... + an
// (Durand-Kerner iteration; small orders).
StabilityResult17 discreteStability17(std::span<const double> denomDesc);
std::string stabilityJson17(const StabilityResult17& r);
std::string stabilityExplain17(const StabilityResult17& r);

// Unit-step response of discrete TF num/den (descending z powers, equal
// length after padding; den[0] != 0).
std::vector<double> discreteTfStep17(std::span<const double> numDesc,
                                     std::span<const double> denDesc, int steps);

struct BodeMargins17 {
    bool valid = false;
    double gainMarginDb = 0.0;        // +inf if phase never reaches -180
    double phaseMarginDeg = 0.0;      // +inf if |H| never crosses 1 downward
    double gainCrossoverRadSec = 0.0;
    double phaseCrossoverRadSec = 0.0;
};

// Continuous TF num/den in descending s powers; log-frequency sweep with
// linear interpolation of crossings (first downward crossings reported).
BodeMargins17 bodeMargins17(std::span<const double> numDesc,
                            std::span<const double> denDesc);
std::string bodeJson17(const BodeMargins17& r);
std::string bodeExplain17(const BodeMargins17& r);

}  // namespace lumen::audio17
