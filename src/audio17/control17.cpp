// LUMEN audio17 — control preview implementation.
#include "lumen/audio17/control17.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>

namespace lumen::audio17 {

void PidController17::reset() {
    integral_ = 0.0;
    prevMeasurement_ = 0.0;
    derivFiltered_ = 0.0;
    first_ = true;
    saturated_ = false;
}

double PidController17::step(double setpoint, double measurement) {
    const double dt = spec_.dt > 0 ? spec_.dt : 0.01;
    const double err = setpoint - measurement;
    double deriv = 0.0;
    if (!first_) {
        double raw = -(measurement - prevMeasurement_) / dt;  // on measurement
        double a = std::clamp(spec_.derivativeFilter01, 0.0, 0.999);
        derivFiltered_ = a * derivFiltered_ + (1.0 - a) * raw;
        deriv = derivFiltered_;
    }
    first_ = false;
    prevMeasurement_ = measurement;
    // Tentative integral; conditional integration anti-windup below.
    double trialIntegral = integral_ + err * dt;
    double out = spec_.kp * err + spec_.ki * trialIntegral + spec_.kd * deriv;
    double clamped = std::clamp(out, spec_.outMin, spec_.outMax);
    saturated_ = clamped != out;
    // Accept integral only if not saturating further in the error direction.
    if (!saturated_ || (out > spec_.outMax && err < 0) ||
        (out < spec_.outMin && err > 0))
        integral_ = trialIntegral;
    else
        out = spec_.kp * err + spec_.ki * integral_ + spec_.kd * deriv;
    return std::clamp(out, spec_.outMin, spec_.outMax);
}

PidResult17 simulatePid17(const PidSpec17& spec,
                          std::span<const double> setpoint,
                          std::span<const double> measurement) {
    PidResult17 r;
    if (setpoint.empty() || setpoint.size() != measurement.size() ||
        spec.dt <= 0 || spec.outMax < spec.outMin)
        return r;
    PidController17 pid(spec);
    r.output.reserve(setpoint.size());
    r.error.reserve(setpoint.size());
    for (std::size_t i = 0; i < setpoint.size(); ++i) {
        double out = pid.step(setpoint[i], measurement[i]);
        r.output.push_back(out);
        r.error.push_back(setpoint[i] - measurement[i]);
        r.maxAbsOutput = std::max(r.maxAbsOutput, std::abs(out));
        if (pid.saturated()) ++r.saturatedSteps;
    }
    r.integral = pid.integral();
    r.finalError = r.error.back();
    r.valid = true;
    return r;
}

std::string pidJson17(const PidResult17& r) {
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"steps\":%zu,\"finalError\":%.4f,"
                  "\"maxAbsOutput\":%.4f,\"saturatedSteps\":%d}",
                  r.valid ? "true" : "false", r.output.size(), r.finalError,
                  r.maxAbsOutput, r.saturatedSteps);
    return buf;
}
std::string pidExplain17(const PidResult17& r) {
    if (!r.valid) return "PID preview: invalid input.";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "PID preview over %zu steps, final error %.3f, saturated "
                  "%d steps (simulation only).",
                  r.output.size(), r.finalError, r.saturatedSteps);
    return buf;
}

StepMetrics17 stepMetrics17(std::span<const double> tSec,
                            std::span<const double> y, double setpoint) {
    StepMetrics17 r;
    if (tSec.size() != y.size() || y.size() < 4) return r;
    const double y0 = y.front();
    const double step = setpoint - y0;
    if (std::abs(step) < 1e-12) return r;
    const double dir = step > 0 ? 1.0 : -1.0;
    auto frac = [&](double v) { return (v - y0) / step; };
    double t10 = -1, t90 = -1;
    r.peakValue = y[0];
    for (std::size_t i = 0; i < y.size(); ++i) {
        if (dir > 0) r.peakValue = std::max(r.peakValue, y[i]);
        else r.peakValue = std::min(r.peakValue, y[i]);
        if (t10 < 0 && frac(y[i]) >= 0.1) t10 = tSec[i];
        if (t90 < 0 && frac(y[i]) >= 0.9) t90 = tSec[i];
        if (i > 0)
            r.iae += std::abs(setpoint - y[i]) * (tSec[i] - tSec[i - 1]);
    }
    r.riseTimeSec = (t10 >= 0 && t90 >= 0) ? t90 - t10 : 0.0;
    const double band = 0.02 * std::abs(step);
    r.settlingTimeSec = tSec.back();
    for (std::size_t i = y.size(); i-- > 0;) {
        if (std::abs(y[i] - setpoint) > band) {
            r.settlingTimeSec = tSec[std::min(i + 1, y.size() - 1)];
            break;
        }
        if (i == 0) r.settlingTimeSec = tSec[0];
    }
    r.overshoot01 = std::max(0.0, dir * (r.peakValue - setpoint) / std::abs(step));
    r.steadyStateError = setpoint - y.back();
    r.valid = true;
    return r;
}

std::string stepMetricsJson17(const StepMetrics17& r) {
    char buf[448];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"riseTimeSec\":%.4f,\"settlingTimeSec\":%.4f,"
                  "\"overshoot01\":%.4f,\"steadyStateError\":%.4f,\"iae\":%.4f}",
                  r.valid ? "true" : "false", r.riseTimeSec, r.settlingTimeSec,
                  r.overshoot01, r.steadyStateError, r.iae);
    return buf;
}
std::string stepMetricsExplain17(const StepMetrics17& r) {
    if (!r.valid) return "Step metrics: invalid input.";
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "Rise %.3fs, settling %.3fs, overshoot %.1f%%, SSE %.3f.",
                  r.riseTimeSec, r.settlingTimeSec, 100.0 * r.overshoot01,
                  r.steadyStateError);
    return buf;
}

ZnResult17 zieglerNichols17(double ku, double tu, ZnKind17 kind) {
    ZnResult17 r;
    if (ku <= 0 || tu <= 0) return r;
    r.ku = ku;
    r.tu = tu;
    double ti = 0.0, td = 0.0;
    switch (kind) {
        case ZnKind17::P: r.kp = 0.5 * ku; break;
        case ZnKind17::PI: r.kp = 0.45 * ku; ti = tu / 1.2; break;
        case ZnKind17::PID:
            r.kp = 0.6 * ku; ti = tu / 2.0; td = tu / 8.0; break;
    }
    r.ki = ti > 0 ? r.kp / ti : 0.0;
    r.kd = r.kp * td;
    r.valid = true;
    return r;
}

std::string znJson17(const ZnResult17& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"kp\":%.4f,\"ki\":%.4f,\"kd\":%.4f}",
                  r.valid ? "true" : "false", r.kp, r.ki, r.kd);
    return buf;
}
std::string znExplain17(const ZnResult17& r) {
    if (!r.valid) return "Ziegler-Nichols: invalid input.";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "ZN preview gains kp=%.3f ki=%.3f kd=%.3f (aggressive; "
                  "detune before any real use).",
                  r.kp, r.ki, r.kd);
    return buf;
}

StabilityResult17 discreteStability17(std::span<const double> denomDesc) {
    StabilityResult17 r;
    // Strip leading zeros.
    std::size_t first = 0;
    while (first < denomDesc.size() && denomDesc[first] == 0.0) ++first;
    if (denomDesc.size() - first < 1) return r;
    const int n = int(denomDesc.size() - first) - 1;  // degree
    r.roots = n;
    if (n == 0) {
        r.valid = true;
        r.stable = true;
        r.maxRootMagnitude = 0.0;
        return r;
    }
    if (n > 32) return r;
    std::vector<double> c((std::size_t(n + 1)));
    for (int i = 0; i <= n; ++i)
        c[std::size_t(i)] = denomDesc[first + std::size_t(i)] / denomDesc[first];
    // Durand-Kerner.
    std::vector<std::complex<double>> roots((std::size_t(n)));
    for (int i = 0; i < n; ++i)
        roots[std::size_t(i)] =
            std::polar(0.9 + 0.1 * i, 2.399963 * i + 0.3);  // spread seeds
    auto evalPoly = [&](std::complex<double> z) {
        std::complex<double> v = c[0];
        for (int i = 1; i <= n; ++i) v = v * z + c[std::size_t(i)];
        return v;
    };
    for (int iter = 0; iter < 500; ++iter) {
        double maxDelta = 0.0;
        for (int i = 0; i < n; ++i) {
            std::complex<double> denom(1.0, 0.0);
            for (int j = 0; j < n; ++j)
                if (j != i) denom *= (roots[std::size_t(i)] - roots[std::size_t(j)]);
            if (std::abs(denom) < 1e-300) continue;
            auto delta = evalPoly(roots[std::size_t(i)]) / denom;
            roots[std::size_t(i)] -= delta;
            maxDelta = std::max(maxDelta, std::abs(delta));
        }
        if (maxDelta < 1e-13) break;
    }
    r.maxRootMagnitude = 0.0;
    for (auto z : roots)
        r.maxRootMagnitude = std::max(r.maxRootMagnitude, std::abs(z));
    r.stable = r.maxRootMagnitude < 1.0 - 1e-9;
    r.valid = true;
    return r;
}

std::string stabilityJson17(const StabilityResult17& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"stable\":%s,\"maxRootMagnitude\":%.6f,"
                  "\"roots\":%d}",
                  r.valid ? "true" : "false", r.stable ? "true" : "false",
                  r.maxRootMagnitude, r.roots);
    return buf;
}
std::string stabilityExplain17(const StabilityResult17& r) {
    if (!r.valid) return "Stability: invalid input.";
    char buf[256];
    std::snprintf(buf, sizeof buf, "Largest pole magnitude %.4f: %s.",
                  r.maxRootMagnitude,
                  r.stable ? "stable" : "not strictly stable");
    return buf;
}

std::vector<double> discreteTfStep17(std::span<const double> numDesc,
                                     std::span<const double> denDesc, int steps) {
    if (numDesc.empty() || denDesc.empty() || denDesc[0] == 0.0 || steps < 1)
        return {};
    const std::size_t m = std::max(numDesc.size(), denDesc.size());
    std::vector<double> b(m, 0.0), a(m, 0.0);
    for (std::size_t i = 0; i < numDesc.size(); ++i)
        b[m - numDesc.size() + i] = numDesc[i] / denDesc[0];
    for (std::size_t i = 0; i < denDesc.size(); ++i)
        a[m - denDesc.size() + i] = denDesc[i] / denDesc[0];
    // b[0],a[0] correspond to highest power; convert to delay form.
    std::vector<double> y(std::size_t(steps), 0.0);
    for (int t = 0; t < steps; ++t) {
        double v = 0.0;
        for (std::size_t k = 0; k < m; ++k) {
            if (t - int(k) >= 0) v += b[k] * 1.0;  // unit step input
            if (k > 0 && t - int(k) >= 0) v -= a[k] * y[std::size_t(t - int(k))];
        }
        y[std::size_t(t)] = v / a[0];
    }
    return y;
}

BodeMargins17 bodeMargins17(std::span<const double> numDesc,
                            std::span<const double> denDesc) {
    BodeMargins17 r;
    if (numDesc.empty() || denDesc.empty()) return r;
    auto eval = [](std::span<const double> c, std::complex<double> s) {
        std::complex<double> v = c[0];
        for (std::size_t i = 1; i < c.size(); ++i) v = v * s + c[i];
        return v;
    };
    const double inf = std::numeric_limits<double>::infinity();
    r.gainMarginDb = inf;
    r.phaseMarginDeg = inf;
    const int points = 20000;
    const double logLo = -4.0, logHi = 5.0;
    double prevW = 0, prevMagDb = 0, prevPhase = 0;
    bool havePrev = false, foundGain = false, foundPhase = false;
    double unwrapped = 0.0, prevRawPhase = 0.0;
    for (int i = 0; i <= points; ++i) {
        double w = std::pow(10.0, logLo + (logHi - logLo) * i / points);
        auto h = eval(numDesc, {0.0, w}) / eval(denDesc, {0.0, w});
        double magDb = 20.0 * std::log10(std::max(std::abs(h), 1e-300));
        double raw = std::arg(h) * 180.0 / 3.141592653589793;
        if (havePrev) {
            double d = raw - prevRawPhase;
            while (d > 180.0) d -= 360.0;
            while (d < -180.0) d += 360.0;
            unwrapped += d;
        } else {
            unwrapped = raw;
        }
        prevRawPhase = raw;
        if (havePrev) {
            // Gain crossover: magnitude crosses 0 dB downward.
            if (!foundPhase && prevMagDb > 0.0 && magDb <= 0.0) {
                double f = prevMagDb / (prevMagDb - magDb);
                double phase = prevPhase + f * (unwrapped - prevPhase);
                r.phaseMarginDeg = 180.0 + phase;
                r.gainCrossoverRadSec = prevW * std::pow(w / prevW, f);
                foundPhase = true;
            }
            // Phase crossover: phase crosses -180 downward.
            if (!foundGain && prevPhase > -180.0 && unwrapped <= -180.0) {
                double f = (prevPhase + 180.0) / (prevPhase - unwrapped);
                double mag = prevMagDb + f * (magDb - prevMagDb);
                r.gainMarginDb = -mag;
                r.phaseCrossoverRadSec = prevW * std::pow(w / prevW, f);
                foundGain = true;
            }
        }
        prevW = w;
        prevMagDb = magDb;
        prevPhase = unwrapped;
        havePrev = true;
        if (foundGain && foundPhase) break;
    }
    r.valid = true;
    return r;
}

std::string bodeJson17(const BodeMargins17& r) {
    char buf[448];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"gainMarginDb\":%.3f,\"phaseMarginDeg\":%.3f,"
                  "\"gainCrossoverRadSec\":%.4f,\"phaseCrossoverRadSec\":%.4f}",
                  r.valid ? "true" : "false", r.gainMarginDb, r.phaseMarginDeg,
                  r.gainCrossoverRadSec, r.phaseCrossoverRadSec);
    return buf;
}
std::string bodeExplain17(const BodeMargins17& r) {
    if (!r.valid) return "Bode margins: invalid input.";
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "Gain margin %.2f dB, phase margin %.2f deg (preview).",
                  r.gainMarginDb, r.phaseMarginDeg);
    return buf;
}

}  // namespace lumen::audio17
