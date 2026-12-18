// LUMEN color9 — temporal colour (see temporal.hpp).
#include "lumen/color9/temporal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::color9 {
namespace {

double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
double clamp(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }

} // namespace

double talbotPlateauLevel(const std::vector<double>& waveform) {
    if (waveform.empty()) return 0.0;
    double sum = 0.0;
    for (double v : waveform) sum += sane(v);
    return sum / static_cast<double>(waveform.size());
}

Srgb talbotPlateauColor(const std::vector<Srgb>& frames) {
    if (frames.empty()) return {};
    color::LinearRgb acc{};
    for (const auto& f : frames) acc = acc + f.clamped().toLinear();
    const double n = static_cast<double>(frames.size());
    return Srgb::fromLinear({acc.r / n, acc.g / n, acc.b / n});
}

double modulationDepth(const std::vector<double>& waveform) {
    if (waveform.empty()) return 0.0;
    double lo = sane(waveform[0]), hi = lo;
    for (double v : waveform) {
        lo = std::min(lo, sane(v));
        hi = std::max(hi, sane(v));
    }
    if (hi + lo <= 1e-15) return 0.0;
    return clamp((hi - lo) / (hi + lo), 0.0, 1.0);
}

double waveformDuty(const std::vector<double>& waveform, double thresholdFrac) {
    if (waveform.empty()) return 0.0;
    double hi = 0.0;
    for (double v : waveform) hi = std::max(hi, sane(v));
    if (hi <= 1e-15) return 0.0;
    const double thr = hi * clamp(sane(thresholdFrac, 0.5), 0.0, 1.0);
    std::size_t on = 0;
    for (double v : waveform) if (sane(v) > thr) ++on;
    return static_cast<double>(on) / static_cast<double>(waveform.size());
}

std::vector<double> pwmWaveform(double duty01, double frequencyHz,
                                double sampleRateHz, double durationSec) {
    const double duty = clamp(sane(duty01), 0.0, 1.0);
    const double freq = std::max(0.0, sane(frequencyHz));
    const double rate = std::max(1.0, sane(sampleRateHz, 48000.0));
    const std::size_t count = static_cast<std::size_t>(
        clamp(std::round(rate * std::max(0.0, sane(durationSec))), 0.0, 4e6));
    std::vector<double> out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const double phase = std::fmod(static_cast<double>(i) / rate * freq, 1.0);
        out.push_back(phase < duty ? 1.0 : 0.0);
    }
    return out;
}

double pwmPerceivedLevel(double duty01) { return clamp(sane(duty01), 0.0, 1.0); }

Xy pwmChromaticity(Xy fullDrive, Xy lowDrive, double duty01) {
    const double duty = clamp(sane(duty01), 0.0, 1.0);
    // Shift concentrated at the bottom decade of duty.
    const double k = clamp(1.0 - std::sqrt(duty), 0.0, 1.0);
    return {fullDrive.x + k * (lowDrive.x - fullDrive.x),
            fullDrive.y + k * (lowDrive.y - fullDrive.y)};
}

double pwmMaxFrequencyForSteps(int steps, double tickNs) {
    const double tick = std::max(1e-3, sane(tickNs, 10.0));
    return 1e9 / (tick * std::max(1, steps));
}

int pwmStepsAtFrequency(double frequencyHz, double tickNs) {
    const double freq = std::max(1e-9, sane(frequencyHz, 1.0));
    const double tick = std::max(1e-3, sane(tickNs, 10.0));
    return std::max(0, static_cast<int>(1e9 / (freq * tick)));
}

std::vector<int> frcFrameValues(double level01, int bits, std::size_t frames) {
    std::vector<int> out;
    if (frames == 0) return out;
    const int b = std::clamp(bits, 1, 16);
    const int maxCode = (1 << b) - 1;
    const double exact = clamp(sane(level01), 0.0, 1.0) * maxCode;
    const int base = static_cast<int>(std::floor(exact));
    const double frac = exact - base;
    // Bresenham: distribute round(frac*frames) raised frames evenly.
    const long raised = std::lround(frac * static_cast<double>(frames));
    double acc = 0.0;
    for (std::size_t i = 0; i < frames; ++i) {
        acc += static_cast<double>(raised) / static_cast<double>(frames);
        int v = base;
        if (acc >= 1.0 - 1e-12) {
            v = std::min(maxCode, base + 1);
            acc -= 1.0;
        }
        out.push_back(v);
    }
    return out;
}

double frcPerceivedLevel(const std::vector<int>& values, int bits) {
    if (values.empty()) return 0.0;
    const int maxCode = (1 << std::clamp(bits, 1, 16)) - 1;
    double sum = 0.0;
    for (int v : values) sum += std::clamp(v, 0, maxCode);
    return sum / static_cast<double>(values.size()) / maxCode;
}

double frcEffectiveBits(int bits, std::size_t frames) {
    if (frames <= 1) return std::clamp(bits, 1, 16);
    return std::clamp(bits, 1, 16) + std::log2(static_cast<double>(frames));
}

const char* wheelPresetName(WheelPreset p) {
    switch (p) {
        case WheelPreset::Rgb: return "RGB";
        case WheelPreset::Rgbw: return "RGBW";
        case WheelPreset::Rgbrgb: return "RGBRGB";
        case WheelPreset::Rgbcyw: return "RGBCYW";
    }
    return "RGB";
}

std::vector<WheelSegment> colorWheel(WheelPreset preset) {
    const Srgb red{1, 0, 0}, green{0, 1, 0}, blue{0, 0, 1};
    const Srgb white{1, 1, 1}, cyan{0, 1, 1}, yellow{1, 1, 0};
    switch (preset) {
        case WheelPreset::Rgb:
            return {{"red", red, 120}, {"green", green, 120}, {"blue", blue, 120}};
        case WheelPreset::Rgbw:
            return {{"red", red, 90}, {"green", green, 90},
                    {"blue", blue, 90}, {"white", white, 90}};
        case WheelPreset::Rgbrgb:
            return {{"red", red, 60}, {"green", green, 60}, {"blue", blue, 60},
                    {"red", red, 60}, {"green", green, 60}, {"blue", blue, 60}};
        case WheelPreset::Rgbcyw:
            return {{"red", red, 60}, {"green", green, 60}, {"blue", blue, 60},
                    {"cyan", cyan, 60}, {"yellow", yellow, 60}, {"white", white, 60}};
    }
    return {};
}

double wheelSegmentDuty(const std::vector<WheelSegment>& wheel,
                        const std::string& name) {
    double total = 0.0, mine = 0.0;
    for (const auto& s : wheel) {
        total += std::max(0.0, sane(s.angleDeg));
        if (s.name == name) mine += std::max(0.0, sane(s.angleDeg));
    }
    return total > 1e-12 ? mine / total : 0.0;
}

double wheelBrightnessGain(const std::vector<WheelSegment>& wheel) {
    // Colour segments pass ~1/3 of white light; secondary/white segments
    // pass more. Gain vs an all-colour wheel of the same total angle.
    double total = 0.0, passed = 0.0;
    for (const auto& s : wheel) {
        const double a = std::max(0.0, sane(s.angleDeg));
        total += a;
        const double frac = (s.color.r + s.color.g + s.color.b) / 3.0;
        passed += a * clamp(frac, 0.0, 1.0);
    }
    if (total <= 1e-12) return 1.0;
    return (passed / total) / (1.0 / 3.0);
}

double sequentialFieldRateHz(const std::vector<WheelSegment>& wheel,
                             double wheelHz) {
    return static_cast<double>(wheel.size()) * std::max(0.0, sane(wheelHz));
}

double colorBreakupArcmin(double eyeVelocityDegPerSec, double fieldRateHz) {
    const double rate = std::max(1e-9, sane(fieldRateHz, 1.0));
    return std::abs(sane(eyeVelocityDegPerSec)) / rate * 60.0;
}

const char* colorBreakupBand(double separationArcmin) {
    const double s = std::max(0.0, sane(separationArcmin));
    if (s < 2.0) return "invisible";
    if (s < 6.0) return "slight";
    if (s < 15.0) return "visible";
    return "severe";
}

double persistenceLevel(double seconds, double tauSec) {
    const double tau = std::max(1e-9, sane(tauSec, 0.001));
    return std::exp(-std::max(0.0, sane(seconds)) / tau);
}

double mprtMs(double tauSec) {
    // 10%-90% transition span of an exponential decay, in ms.
    return std::max(0.0, sane(tauSec)) * std::log(9.0) * 1000.0;
}

double motionBlurPx(double velocityPxPerSec, double frameRateHz, double tauSec) {
    const double hold = 1.0 / std::max(1e-9, sane(frameRateHz, 60.0));
    const double effective = hold + std::max(0.0, sane(tauSec));
    return std::abs(sane(velocityPxPerSec)) * effective;
}

double strobeFreezeBlurMm(double velocityMPerSec, double flashDurationSec) {
    return std::abs(sane(velocityMPerSec)) *
           std::max(0.0, sane(flashDurationSec)) * 1000.0;
}

double beatFrequencyHz(double signalHz, double sampleHz) {
    const double fs = std::max(1e-9, sane(sampleHz, 1.0));
    const double f = std::abs(sane(signalHz));
    return std::abs(f - std::round(f / fs) * fs);
}

bool shutterIntegratesPwm(double shutterSec, double pwmHz, double toleranceFrac) {
    const double period = 1.0 / std::max(1e-9, sane(pwmHz, 1.0));
    const double cycles = std::max(0.0, sane(shutterSec)) / period;
    const double err = std::abs(cycles - std::round(cycles));
    return cycles >= 0.5 && err <= std::max(0.0, sane(toleranceFrac, 0.01));
}

std::vector<double> bandingFreeShutters(double pwmHz, double targetSec,
                                        std::size_t count) {
    std::vector<double> out;
    const double period = 1.0 / std::max(1e-9, sane(pwmHz, 1.0));
    long cycles = std::max(1L, std::lround(std::max(0.0, sane(targetSec)) / period));
    for (std::size_t i = 0; i < count && cycles >= 1; ++i, --cycles)
        out.push_back(static_cast<double>(cycles) * period);
    return out;
}

double rollingShutterBands(double pwmHz, double readoutSec) {
    return std::max(0.0, sane(pwmHz)) * std::max(0.0, sane(readoutSec));
}

std::string explainTemporal(double pwmHz, double duty01) {
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "PWM %.4g Hz at %.1f%% duty: perceived level %.3f "
                  "(Talbot-Plateau); a 1/60 s shutter integrates %.2f "
                  "periods (%s).",
                  sane(pwmHz), clamp(sane(duty01), 0.0, 1.0) * 100.0,
                  pwmPerceivedLevel(duty01),
                  (1.0 / 60.0) * std::max(0.0, sane(pwmHz)),
                  shutterIntegratesPwm(1.0 / 60.0, pwmHz) ? "banding-free"
                                                           : "banding risk");
    return buf;
}

} // namespace lumen::color9
