#pragma once
// LUMEN color5 — emitter-drive optimisation depth: power budgets, thermal
// derating, efficacy proxy, temporal (sigma-delta) dithering of virtual
// 8-bit drives, PWM pulse quantisation, low-end dimmer laws with
// floor/deadband, slew limiting and drive smoothing.
// Demo mode only: every drive here is virtual; nothing is transmitted.
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color5 {

using color::EmitterSet;

// ------------------------------------------------------- power / thermal
struct PowerBudgetResult {
    std::vector<double> drives;
    double scale = 1.0;        // factor applied (1 = within budget)
    double wattsBefore = 0;
    double wattsAfter = 0;
    bool limited = false;
};
// Proportionally scale drives down to fit a watt budget (colour preserved,
// intensity reduced). Non-positive budget = unlimited.
PowerBudgetResult applyPowerBudget(const EmitterSet& set,
                                   const std::vector<double>& drives,
                                   double maxWatts);

// Thermal derating of a drive cap: full cap up to startC, linearly down to
// minFraction*cap at fullC and beyond.
double thermalDerate(double maxDrive, double tempC, double startC = 60.0,
                     double fullC = 90.0, double minFraction = 0.3);
std::vector<double> deratedMaxDrives(const EmitterSet& set, double tempC,
                                     double startC = 60.0, double fullC = 90.0,
                                     double minFraction = 0.3);
// Clamp drives to (derated) caps, optionally rescaling the whole mix
// instead of clipping individual channels (preserves chromaticity).
std::vector<double> clampDrivesToCaps(const std::vector<double>& drives,
                                      const std::vector<double>& caps,
                                      bool rescaleWholeMix = true);

// Relative efficacy proxy: combined Y per watt (Y is relative in LUMEN, so
// this compares mixes/fixtures, it is not absolute lm/W). 0 if no power.
double efficacyProxy(const EmitterSet& set, const std::vector<double>& drives);
// Scale factor that brings a mix to a target combined Y (0 if impossible).
double scaleForTargetY(const EmitterSet& set,
                       const std::vector<double>& drives, double targetY);

// ------------------------------------------------------ temporal dither
// First-order error-diffusion (sigma-delta) dithering: a stream of integer
// codes whose running average tracks a fractional drive, emulating finer
// than `bits` resolution over time on virtual 8-bit channels.
class TemporalDitherer {
  public:
    explicit TemporalDitherer(int bits = 8, double phase = 0.0);
    void reset(double phase = 0.0);
    [[nodiscard]] int bits() const { return bits_; }
    [[nodiscard]] int maxCode() const { return (1 << bits_) - 1; }
    // Next code for a target drive 0..1.
    int next(double drive01);
    // Achieved average drive of the codes emitted since reset.
    [[nodiscard]] double achievedAverage() const;

  private:
    int bits_;
    double error_ = 0;
    double sumCodes_ = 0;
    std::size_t frames_ = 0;
};
std::vector<int> temporalDitherSequence(double drive01, std::size_t frames,
                                        int bits = 8, double phase = 0.0);
// Deterministic per-fixture phase in [0,1) (golden-ratio spread) so a rig
// does not dither in lock-step.
double ditherPhaseForFixture(std::size_t index);

// ------------------------------------------------------------------- PWM
enum class MinPulsePolicy { DropToZero, BumpToMin };
// Quantise a drive to PWM duty steps; pulses shorter than minPulseFraction
// are dropped or bumped per policy.
double pwmDuty(double drive01, int pwmBits = 12,
               double minPulseFraction = 0.0,
               MinPulsePolicy policy = MinPulsePolicy::BumpToMin);

// ------------------------------------------------------------ dimmer laws
enum class DimmerLaw { Linear, Square, Cube, Logarithmic, SCurve, Exponential };
const char* dimmerLawName(DimmerLaw law);
std::optional<DimmerLaw> dimmerLawFromName(const std::string& name);
// Map a console level 0..1 to drive: below deadband -> 0, otherwise the law
// is remapped onto [floorLevel, 1] (floor = lowest visible glow).
double dimmerLawDrive(double level01, DimmerLaw law,
                      double floorLevel = 0.0, double deadband = 0.0);
// Inverse (drive -> level) by bisection; 0 for drive <= floor/deadband off.
double inverseDimmerLawDrive(double drive, DimmerLaw law,
                             double floorLevel = 0.0, double deadband = 0.0);

// ------------------------------------------------------- slew / smoothing
double slewLimit(double current, double target, double maxRatePerSec,
                 double dtSec);
// One-pole exponential smoother with a time constant (seconds).
class DriveSmoother {
  public:
    explicit DriveSmoother(double tauSec = 0.1, double initial = 0.0);
    void reset(double value = 0.0);
    void setTau(double tauSec);
    double update(double target, double dtSec);
    [[nodiscard]] double value() const { return value_; }
    [[nodiscard]] bool settled(double target, double eps = 1e-4) const;

  private:
    double tau_;
    double value_;
};
class MultiDriveSmoother {
  public:
    MultiDriveSmoother(std::size_t channels, double tauSec = 0.1);
    void reset(double value = 0.0);
    std::vector<double> update(const std::vector<double>& targets, double dtSec);
    [[nodiscard]] const std::vector<double>& values() const { return values_; }

  private:
    double tau_;
    std::vector<double> values_;
};

// ------------------------------------------------------------ quantisation
struct QuantizationReport {
    double maxAbsError = 0, meanAbsError = 0, rmsError = 0;
    std::size_t clipped = 0; // drives outside 0..1
};
QuantizationReport quantizationReport(const std::vector<double>& drives,
                                      int bits = 8);

} // namespace lumen::color5
