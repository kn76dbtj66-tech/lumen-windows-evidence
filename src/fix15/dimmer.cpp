#include "lumen/fix15/dimmer.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::fix15 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool unit(double v) { return fin(v) && v >= 0.0 && v <= 1.0; }
bool paramOk(CurveKind kind, double param) {
    switch (kind) {
    case CurveKind::Linear:
    case CurveKind::SCurve:
        return fin(param);
    case CurveKind::Power:
    case CurveKind::Exponential:
    case CurveKind::Logarithmic:
        return fin(param) && param > 0.0;
    }
    return false;
}
bool bitsOk(int bits) { return bits >= 1 && bits <= 16; }
long long maxCode(int bits) { return (1LL << bits) - 1; }
} // namespace

std::optional<double> curveOutput(CurveKind kind, double x, double param) {
    if (!unit(x) || !paramOk(kind, param)) return std::nullopt;
    if (x == 0.0) return 0.0;
    if (x == 1.0) return 1.0;
    switch (kind) {
    case CurveKind::Linear:
        return x;
    case CurveKind::Power:
        return std::pow(x, param);
    case CurveKind::Exponential:
        return std::expm1(param * x) / std::expm1(param);
    case CurveKind::Logarithmic:
        return std::log1p(param * x) / std::log1p(param);
    case CurveKind::SCurve:
        return x * x * (3.0 - 2.0 * x);
    }
    return std::nullopt;
}

std::optional<double> curveInput(CurveKind kind, double y, double param) {
    if (!unit(y) || !paramOk(kind, param)) return std::nullopt;
    if (y == 0.0) return 0.0;
    if (y == 1.0) return 1.0;
    switch (kind) {
    case CurveKind::Linear:
        return y;
    case CurveKind::Power:
        return std::pow(y, 1.0 / param);
    case CurveKind::Exponential:
        return std::log1p(y * std::expm1(param)) / param;
    case CurveKind::Logarithmic:
        return std::expm1(y * std::log1p(param)) / param;
    case CurveKind::SCurve: {
        // Monotone on [0,1]: bisect to full double precision.
        double lo = 0.0, hi = 1.0;
        for (int i = 0; i < 200; ++i) {
            const double mid = 0.5 * (lo + hi);
            if (mid * mid * (3.0 - 2.0 * mid) < y)
                lo = mid;
            else
                hi = mid;
        }
        return 0.5 * (lo + hi);
    }
    }
    return std::nullopt;
}

std::optional<long long> quantiseCode(double level, int bits) {
    if (!unit(level) || !bitsOk(bits)) return std::nullopt;
    return static_cast<long long>(std::llround(level * static_cast<double>(maxCode(bits))));
}

std::optional<double> codeLevel(long long code, int bits) {
    if (!bitsOk(bits) || code < 0 || code > maxCode(bits)) return std::nullopt;
    return static_cast<double>(code) / static_cast<double>(maxCode(bits));
}

std::optional<double> curveOutputAtCode(CurveKind kind, long long code, int bits, double param) {
    const auto level = codeLevel(code, bits);
    if (!level) return std::nullopt;
    return curveOutput(kind, *level, param);
}

std::optional<long long> codeForCurveOutput(CurveKind kind, double y, int bits, double param) {
    const auto x = curveInput(kind, y, param);
    if (!x) return std::nullopt;
    return quantiseCode(*x, bits);
}

std::optional<double> lowEndStepRatio(CurveKind kind, int bits, double param) {
    if (!bitsOk(bits) || bits < 2) return std::nullopt;
    const auto one = curveOutputAtCode(kind, 1, bits, param);
    const auto two = curveOutputAtCode(kind, 2, bits, param);
    if (!one || !two || *one <= 0.0) return std::nullopt;
    return *two / *one;
}

std::optional<long long> codesBelowOutput(CurveKind kind, int bits, double param,
                                          double threshold) {
    if (!bitsOk(bits) || !paramOk(kind, param) || !fin(threshold) || threshold <= 0.0 ||
        threshold > 1.0)
        return std::nullopt;
    long long count = 0;
    for (long long code = 1; code <= maxCode(bits); ++code) {
        const auto out = curveOutputAtCode(kind, code, bits, param);
        if (out && *out < threshold) ++count;
    }
    return count;
}

std::optional<double> fadeMaxOutputJump(CurveKind kind, double fromX, double toX,
                                        double durationSec, double updateHz, double param) {
    if (!unit(fromX) || !unit(toX) || !paramOk(kind, param) || !fin(durationSec) ||
        !fin(updateHz) || durationSec <= 0.0 || updateHz <= 0.0)
        return std::nullopt;
    const double intervals = durationSec * updateHz;
    if (intervals > 1.0e7) return std::nullopt; // declared sampling cap
    const long long steps = std::max(1LL, static_cast<long long>(std::llround(intervals)));
    double worst = 0.0;
    double prev = *curveOutput(kind, fromX, param);
    for (long long i = 1; i <= steps; ++i) {
        const double x = fromX + (toX - fromX) * static_cast<double>(i) / steps;
        const double out = *curveOutput(kind, x, param);
        worst = std::max(worst, std::abs(out - prev));
        prev = out;
    }
    return worst;
}

std::optional<double> pwmCyclesPerExposure(double pwmHz, double shutterSec) {
    if (!fin(pwmHz) || !fin(shutterSec) || pwmHz <= 0.0 || shutterSec <= 0.0)
        return std::nullopt;
    return pwmHz * shutterSec;
}

std::optional<double> pwmCyclesPerFrame(double pwmHz, double frameRateHz) {
    if (!fin(pwmHz) || !fin(frameRateHz) || pwmHz <= 0.0 || frameRateHz <= 0.0)
        return std::nullopt;
    return pwmHz / frameRateHz;
}

std::optional<double> pwmBeatHz(double pwmHz, double frameRateHz) {
    if (!fin(pwmHz) || !fin(frameRateHz) || pwmHz <= 0.0 || frameRateHz <= 0.0)
        return std::nullopt;
    return std::abs(pwmHz - std::round(pwmHz / frameRateHz) * frameRateHz);
}

PwmReport assessPwmForCameras(std::optional<double> pwmHz, double minCyclesPerExposure,
                              const std::vector<CameraSpec>& cameras) {
    PwmReport report;
    bool thresholdInvalid = false;
    if (!fin(minCyclesPerExposure) || minCyclesPerExposure <= 0.0) {
        report.issues.push_back({"invalid_threshold", "min cycles per exposure must be > 0"});
        thresholdInvalid = true;
    }
    const bool pwmInvalid = pwmHz && (!fin(*pwmHz) || *pwmHz <= 0.0);
    if (pwmInvalid) report.issues.push_back({"invalid_pwm_hz", "PWM frequency must be > 0"});
    std::set<std::string> seen;
    std::optional<double> fewest;
    for (const auto& cam : cameras) {
        PwmEntry entry;
        entry.id = cam.id;
        bool bad = thresholdInvalid || pwmInvalid;
        if (cam.id.empty()) {
            entry.issues.push_back({"empty_id", "camera with empty id"});
            bad = true;
        } else if (!seen.insert(cam.id).second) {
            entry.issues.push_back({"duplicate_id", "duplicate camera id: " + cam.id});
            report.issues.push_back({"duplicate_id", "duplicate camera id: " + cam.id});
            bad = true;
        }
        if (cam.frameRateHz && (!fin(*cam.frameRateHz) || *cam.frameRateHz <= 0.0)) {
            entry.issues.push_back({"invalid_frame_rate", cam.id + " frame rate <= 0"});
            bad = true;
        }
        if (cam.shutterSec && (!fin(*cam.shutterSec) || *cam.shutterSec <= 0.0)) {
            entry.issues.push_back({"invalid_shutter", cam.id + " shutter <= 0"});
            bad = true;
        }
        if (pwmHz && !pwmInvalid && cam.shutterSec && fin(*cam.shutterSec) &&
            *cam.shutterSec > 0.0)
            entry.cyclesPerExposure = pwmCyclesPerExposure(*pwmHz, *cam.shutterSec);
        if (pwmHz && !pwmInvalid && cam.frameRateHz && fin(*cam.frameRateHz) &&
            *cam.frameRateHz > 0.0)
            entry.beatHz = pwmBeatHz(*pwmHz, *cam.frameRateHz);
        if (bad) {
            entry.verdict = PwmVerdict::Invalid;
            ++report.invalid;
        } else if (!pwmHz || !cam.frameRateHz || !cam.shutterSec) {
            entry.verdict = PwmVerdict::Unknown;
            entry.issues.push_back({"unknown_pwm", cam.id + " PWM/camera figure missing"});
            ++report.unknown;
        } else if (*entry.cyclesPerExposure >= minCyclesPerExposure) {
            entry.verdict = PwmVerdict::MeetsDeclared;
            ++report.meets;
        } else {
            entry.verdict = PwmVerdict::BelowDeclared;
            ++report.below;
        }
        if (entry.cyclesPerExposure && entry.verdict != PwmVerdict::Invalid &&
            (!fewest || *entry.cyclesPerExposure < *fewest)) {
            fewest = entry.cyclesPerExposure;
            report.fewestCyclesId = cam.id;
        }
        report.entries.push_back(std::move(entry));
    }
    return report;
}

namespace {
bool kelvinOk(double warmK, double fullK, double exponent) {
    return fin(warmK) && fin(fullK) && fin(exponent) && warmK > 0.0 && fullK >= warmK &&
           exponent > 0.0;
}
} // namespace

std::optional<double> dimToWarmKelvin(double x, double warmK, double fullK, double exponent) {
    if (!unit(x) || !kelvinOk(warmK, fullK, exponent)) return std::nullopt;
    return warmK + (fullK - warmK) * std::pow(x, exponent);
}

std::optional<double> levelForKelvin(double kelvin, double warmK, double fullK, double exponent) {
    if (!fin(kelvin) || !kelvinOk(warmK, fullK, exponent) || kelvin < warmK || kelvin > fullK)
        return std::nullopt;
    if (fullK == warmK) return std::nullopt; // no unique level
    return std::pow((kelvin - warmK) / (fullK - warmK), 1.0 / exponent);
}

} // namespace lumen::fix15
