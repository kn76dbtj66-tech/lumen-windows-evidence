// LUMEN color5 — emitter-drive optimisation. Demo mode only (virtual drives).
#include "lumen/color5/emitter_opt.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::color5 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char ch) { return std::tolower(ch); });
    return s;
}
double clamp01(double v) { return color::clamp01(v); }
int clampBits(int bits) { return std::clamp(bits, 1, 16); }

double lawRaw(double level, DimmerLaw law) {
    const double t = clamp01(level);
    switch (law) {
        case DimmerLaw::Linear: return t;
        case DimmerLaw::Square: return t * t;
        case DimmerLaw::Cube: return t * t * t;
        case DimmerLaw::Logarithmic:
            // Perceptual-ish: steep at the bottom, gentle at the top.
            return std::log10(1.0 + 9.0 * t);
        case DimmerLaw::SCurve: return t * t * (3.0 - 2.0 * t);
        case DimmerLaw::Exponential:
            // Inverse of logarithmic: fine low-end control.
            return (std::pow(10.0, t) - 1.0) / 9.0;
    }
    return t;
}

} // namespace

PowerBudgetResult applyPowerBudget(const EmitterSet& set,
                                   const std::vector<double>& drives,
                                   double maxWatts) {
    PowerBudgetResult r;
    r.drives = drives;
    r.wattsBefore = set.totalPowerWatts(drives);
    r.wattsAfter = r.wattsBefore;
    if (maxWatts <= 0 || r.wattsBefore <= maxWatts || r.wattsBefore <= 0)
        return r;
    r.scale = maxWatts / r.wattsBefore;
    for (double& d : r.drives) d *= r.scale;
    r.wattsAfter = set.totalPowerWatts(r.drives);
    r.limited = true;
    return r;
}

double thermalDerate(double maxDrive, double tempC, double startC, double fullC,
                     double minFraction) {
    const double cap = std::max(0.0, maxDrive);
    const double frac = clamp01(minFraction);
    if (tempC <= startC) return cap;
    if (fullC <= startC || tempC >= fullC) return cap * frac;
    const double t = (tempC - startC) / (fullC - startC);
    return cap * (1.0 - t * (1.0 - frac));
}

std::vector<double> deratedMaxDrives(const EmitterSet& set, double tempC,
                                     double startC, double fullC,
                                     double minFraction) {
    std::vector<double> caps;
    caps.reserve(set.emitters.size());
    for (const auto& e : set.emitters)
        caps.push_back(thermalDerate(e.maxDrive, tempC, startC, fullC, minFraction));
    return caps;
}

std::vector<double> clampDrivesToCaps(const std::vector<double>& drives,
                                      const std::vector<double>& caps,
                                      bool rescaleWholeMix) {
    std::vector<double> out = drives;
    const std::size_t n = std::min(out.size(), caps.size());
    if (rescaleWholeMix) {
        double scale = 1.0;
        for (std::size_t i = 0; i < n; ++i)
            if (out[i] > caps[i] && out[i] > 0)
                scale = std::min(scale, std::max(0.0, caps[i]) / out[i]);
        for (double& d : out) d = std::max(0.0, d * scale);
    } else {
        for (std::size_t i = 0; i < n; ++i)
            out[i] = std::clamp(out[i], 0.0, std::max(0.0, caps[i]));
        for (std::size_t i = n; i < out.size(); ++i) out[i] = std::max(0.0, out[i]);
    }
    return out;
}

double efficacyProxy(const EmitterSet& set, const std::vector<double>& drives) {
    const double watts = set.totalPowerWatts(drives);
    if (watts <= 0) return 0;
    return set.combined(drives).y / watts;
}

double scaleForTargetY(const EmitterSet& set, const std::vector<double>& drives,
                       double targetY) {
    const double y = set.combined(drives).y;
    if (y <= 0 || targetY < 0) return 0;
    return targetY / y;
}

// ---------------------------------------------------------- temporal dither
TemporalDitherer::TemporalDitherer(int bits, double phase)
    : bits_(clampBits(bits)) {
    reset(phase);
}

void TemporalDitherer::reset(double phase) {
    // Phase seeds the error accumulator so fixtures desynchronise.
    error_ = phase - std::floor(phase);
    sumCodes_ = 0;
    frames_ = 0;
}

int TemporalDitherer::next(double drive01) {
    const double target = clamp01(drive01) * maxCode();
    const double v = target + error_;
    const int code = std::clamp(static_cast<int>(std::floor(v + 0.5)), 0, maxCode());
    error_ = std::clamp(v - code, -1.0, 1.0);
    sumCodes_ += code;
    ++frames_;
    return code;
}

double TemporalDitherer::achievedAverage() const {
    if (frames_ == 0 || maxCode() == 0) return 0;
    return sumCodes_ / (static_cast<double>(frames_) * maxCode());
}

std::vector<int> temporalDitherSequence(double drive01, std::size_t frames,
                                        int bits, double phase) {
    TemporalDitherer d(bits, phase);
    std::vector<int> out;
    out.reserve(frames);
    for (std::size_t i = 0; i < frames; ++i) out.push_back(d.next(drive01));
    return out;
}

double ditherPhaseForFixture(std::size_t index) {
    const double golden = 0.6180339887498949;
    const double v = static_cast<double>(index) * golden;
    return v - std::floor(v);
}

// --------------------------------------------------------------------- PWM
double pwmDuty(double drive01, int pwmBits, double minPulseFraction,
               MinPulsePolicy policy) {
    const double steps = static_cast<double>((1 << clampBits(pwmBits)) - 1);
    double duty = std::round(clamp01(drive01) * steps) / steps;
    const double minPulse = clamp01(minPulseFraction);
    if (duty > 0 && duty < minPulse)
        duty = policy == MinPulsePolicy::BumpToMin ? minPulse : 0.0;
    return duty;
}

// -------------------------------------------------------------- dimmer laws
const char* dimmerLawName(DimmerLaw law) {
    switch (law) {
        case DimmerLaw::Linear: return "linear";
        case DimmerLaw::Square: return "square";
        case DimmerLaw::Cube: return "cube";
        case DimmerLaw::Logarithmic: return "logarithmic";
        case DimmerLaw::SCurve: return "s-curve";
        case DimmerLaw::Exponential: return "exponential";
    }
    return "unknown";
}

std::optional<DimmerLaw> dimmerLawFromName(const std::string& name) {
    const std::string n = lower(name);
    if (n.find("square") != std::string::npos) return DimmerLaw::Square;
    if (n.find("cube") != std::string::npos) return DimmerLaw::Cube;
    if (n.find("s-curve") != std::string::npos || n.find("scurve") != std::string::npos ||
        n.find("s curve") != std::string::npos)
        return DimmerLaw::SCurve;
    if (n.find("exp") != std::string::npos) return DimmerLaw::Exponential;
    if (n.find("log") != std::string::npos) return DimmerLaw::Logarithmic;
    if (n.find("linear") != std::string::npos) return DimmerLaw::Linear;
    return std::nullopt;
}

double dimmerLawDrive(double level01, DimmerLaw law, double floorLevel,
                      double deadband) {
    const double level = clamp01(level01);
    const double floor = clamp01(floorLevel);
    const double dead = clamp01(deadband);
    if (level <= dead) return 0.0;
    const double t = dead >= 1.0 ? 1.0 : (level - dead) / (1.0 - dead);
    return floor + (1.0 - floor) * lawRaw(t, law);
}

double inverseDimmerLawDrive(double drive, DimmerLaw law, double floorLevel,
                             double deadband) {
    if (drive <= 0) return 0.0;
    if (drive >= 1.0) return 1.0;
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = (lo + hi) / 2.0;
        if (dimmerLawDrive(mid, law, floorLevel, deadband) < drive)
            lo = mid;
        else
            hi = mid;
    }
    return (lo + hi) / 2.0;
}

// --------------------------------------------------------- slew / smoothing
double slewLimit(double current, double target, double maxRatePerSec,
                 double dtSec) {
    if (maxRatePerSec <= 0 || dtSec <= 0) return current;
    const double maxStep = maxRatePerSec * dtSec;
    return current + std::clamp(target - current, -maxStep, maxStep);
}

DriveSmoother::DriveSmoother(double tauSec, double initial)
    : tau_(std::max(0.0, tauSec)), value_(initial) {}

void DriveSmoother::reset(double value) { value_ = value; }
void DriveSmoother::setTau(double tauSec) { tau_ = std::max(0.0, tauSec); }

double DriveSmoother::update(double target, double dtSec) {
    if (dtSec <= 0) return value_;
    if (tau_ <= 0) {
        value_ = target;
        return value_;
    }
    const double alpha = 1.0 - std::exp(-dtSec / tau_);
    value_ += (target - value_) * alpha;
    return value_;
}

bool DriveSmoother::settled(double target, double eps) const {
    return std::abs(value_ - target) <= eps;
}

MultiDriveSmoother::MultiDriveSmoother(std::size_t channels, double tauSec)
    : tau_(std::max(0.0, tauSec)), values_(channels, 0.0) {}

void MultiDriveSmoother::reset(double value) {
    std::fill(values_.begin(), values_.end(), value);
}

std::vector<double> MultiDriveSmoother::update(
    const std::vector<double>& targets, double dtSec) {
    if (targets.size() != values_.size()) values_.assign(targets.size(), 0.0);
    if (dtSec > 0) {
        const double alpha = tau_ <= 0 ? 1.0 : 1.0 - std::exp(-dtSec / tau_);
        for (std::size_t i = 0; i < values_.size(); ++i)
            values_[i] += (targets[i] - values_[i]) * alpha;
    }
    return values_;
}

// -------------------------------------------------------------- quantisation
QuantizationReport quantizationReport(const std::vector<double>& drives, int bits) {
    QuantizationReport r;
    if (drives.empty()) return r;
    const double steps = static_cast<double>((1 << clampBits(bits)) - 1);
    double sumAbs = 0, sumSq = 0;
    for (double d : drives) {
        if (d < 0 || d > 1) ++r.clipped;
        const double q = std::round(clamp01(d) * steps) / steps;
        const double err = std::abs(q - clamp01(d));
        r.maxAbsError = std::max(r.maxAbsError, err);
        sumAbs += err;
        sumSq += err * err;
    }
    const double n = static_cast<double>(drives.size());
    r.meanAbsError = sumAbs / n;
    r.rmsError = std::sqrt(sumSq / n);
    return r;
}

} // namespace lumen::color5
