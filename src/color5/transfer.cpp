// LUMEN color5 — transfer functions & exposure. Demo mode only.
#include "lumen/color5/transfer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace lumen::color5 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char ch) { return std::tolower(ch); });
    return s;
}
double signPow(double x, double p) {
    return x < 0 ? -std::pow(-x, p) : std::pow(x, p);
}
bool isLog(TransferCurve c) {
    return c == TransferCurve::LogGeneric || c == TransferCurve::LogC ||
           c == TransferCurve::SLog3 || c == TransferCurve::VLog;
}

} // namespace

const char* transferCurveName(TransferCurve c) {
    switch (c) {
        case TransferCurve::Linear: return "linear";
        case TransferCurve::Gamma18: return "gamma 1.8";
        case TransferCurve::Gamma22: return "gamma 2.2";
        case TransferCurve::Gamma24: return "gamma 2.4";
        case TransferCurve::Bt1886: return "BT.1886";
        case TransferCurve::Lstar: return "CIE L*";
        case TransferCurve::LogGeneric: return "log (generic)";
        case TransferCurve::LogC: return "LogC-style";
        case TransferCurve::SLog3: return "S-Log3-style";
        case TransferCurve::VLog: return "V-Log-style";
    }
    return "unknown";
}

std::optional<TransferCurve> transferCurveFromName(const std::string& name) {
    const std::string n = lower(name);
    if (n.find("1886") != std::string::npos) return TransferCurve::Bt1886;
    if (n.find("s-log") != std::string::npos || n.find("slog") != std::string::npos)
        return TransferCurve::SLog3;
    if (n.find("v-log") != std::string::npos || n.find("vlog") != std::string::npos)
        return TransferCurve::VLog;
    if (n.find("logc") != std::string::npos) return TransferCurve::LogC;
    if (n.find("log") != std::string::npos) return TransferCurve::LogGeneric;
    if (n.find("l*") != std::string::npos || n.find("lstar") != std::string::npos)
        return TransferCurve::Lstar;
    if (n.find("1.8") != std::string::npos) return TransferCurve::Gamma18;
    if (n.find("2.4") != std::string::npos) return TransferCurve::Gamma24;
    if (n.find("2.2") != std::string::npos || n.find("gamma") != std::string::npos)
        return TransferCurve::Gamma22;
    if (n.find("linear") != std::string::npos) return TransferCurve::Linear;
    return std::nullopt;
}

LogCurveParams logCurveParams(TransferCurve curve) {
    LogCurveParams p; // LogC3-style defaults
    switch (curve) {
        case TransferCurve::SLog3:
            // y = (420 + 261.5*log10((x+0.01)/0.19)) / 1023 above the cut,
            // linear toe below; rewritten in a/b/c/d/e/f form.
            p.a = 1.0 / 0.19;
            p.b = 0.01 / 0.19;
            p.c = 261.5 / 1023.0;
            p.d = 420.0 / 1023.0;
            p.cutLinear = 0.01125;
            p.e = (171.2102946929 - 95.0) / 1023.0 / 0.01125;
            p.f = 95.0 / 1023.0;
            break;
        case TransferCurve::VLog:
            // y = 0.241514*log10(x + 0.00873) + 0.598206 above x = 0.01,
            // y = 5.6x + 0.125 below.
            p.a = 1.0;
            p.b = 0.00873;
            p.c = 0.241514;
            p.d = 0.598206;
            p.e = 5.6;
            p.f = 0.125;
            p.cutLinear = 0.01;
            break;
        case TransferCurve::LogGeneric:
            // Neutral console log: 18% grey lands near 0.42 signal.
            p.a = 4.0; p.b = 0.02; p.c = 0.30; p.d = 0.42;
            p.cutLinear = 0.01;
            p.f = p.c * std::log10(p.a * p.cutLinear + p.b) + p.d -
                  2.0 * p.cutLinear;
            p.e = 2.0;
            break;
        default:
            break; // LogC-style constants in the struct defaults
    }
    return p;
}

double logEncode(const LogCurveParams& p, double linear) {
    if (linear > p.cutLinear)
        return p.c * std::log10(std::max(1e-12, p.a * linear + p.b)) + p.d;
    return p.e * linear + p.f;
}

double logDecode(const LogCurveParams& p, double encoded) {
    const double cutEncoded = p.e * p.cutLinear + p.f;
    if (encoded > cutEncoded)
        return (std::pow(10.0, (encoded - p.d) / p.c) - p.b) / p.a;
    return p.e != 0 ? (encoded - p.f) / p.e : 0.0;
}

double bt1886Decode(double signal, double lw, double lb) {
    lw = std::max(1e-9, lw);
    lb = std::clamp(lb, 0.0, lw * 0.999);
    const double lwG = std::pow(lw, 1.0 / 2.4);
    const double lbG = std::pow(lb, 1.0 / 2.4);
    const double a = std::pow(lwG - lbG, 2.4);
    const double b = lbG / (lwG - lbG);
    return a * std::pow(std::max(signal + b, 0.0), 2.4) / lw;
}

double bt1886Encode(double linear, double lw, double lb) {
    lw = std::max(1e-9, lw);
    lb = std::clamp(lb, 0.0, lw * 0.999);
    const double lwG = std::pow(lw, 1.0 / 2.4);
    const double lbG = std::pow(lb, 1.0 / 2.4);
    const double a = std::pow(lwG - lbG, 2.4);
    const double b = lbG / (lwG - lbG);
    const double l = std::max(linear, 0.0) * lw;
    return std::pow(l / a, 1.0 / 2.4) - b;
}

double transferEncode(TransferCurve curve, double linear) {
    if (isLog(curve)) return logEncode(logCurveParams(curve), linear);
    switch (curve) {
        case TransferCurve::Linear: return linear;
        case TransferCurve::Gamma18: return signPow(linear, 1.0 / 1.8);
        case TransferCurve::Gamma22: return signPow(linear, 1.0 / 2.2);
        case TransferCurve::Gamma24: return signPow(linear, 1.0 / 2.4);
        case TransferCurve::Bt1886: return bt1886Encode(linear);
        case TransferCurve::Lstar: {
            if (linear < 0) return -transferEncode(curve, -linear);
            // Standard CIE L*: 116*cbrt(t) - 16 above the toe, else 903.3*t.
            const double l = linear > 0.008856
                                 ? 116.0 * std::cbrt(linear) - 16.0
                                 : 903.3 * linear;
            return l / 100.0;
        }
        default: return linear;
    }
}

double transferDecode(TransferCurve curve, double encoded) {
    if (isLog(curve)) return logDecode(logCurveParams(curve), encoded);
    switch (curve) {
        case TransferCurve::Linear: return encoded;
        case TransferCurve::Gamma18: return signPow(encoded, 1.8);
        case TransferCurve::Gamma22: return signPow(encoded, 2.2);
        case TransferCurve::Gamma24: return signPow(encoded, 2.4);
        case TransferCurve::Bt1886: return bt1886Decode(encoded);
        case TransferCurve::Lstar: {
            if (encoded < 0) return -transferDecode(curve, -encoded);
            const double l = encoded * 100.0;
            if (l > 8.0) {
                const double fy = (l + 16.0) / 116.0;
                return fy * fy * fy;
            }
            return l / 903.3;
        }
        default: return encoded;
    }
}

LinearRgb transferEncodeColor(TransferCurve curve, const LinearRgb& lin) {
    return {transferEncode(curve, lin.r), transferEncode(curve, lin.g),
            transferEncode(curve, lin.b)};
}
LinearRgb transferDecodeColor(TransferCurve curve, const LinearRgb& enc) {
    return {transferDecode(curve, enc.r), transferDecode(curve, enc.g),
            transferDecode(curve, enc.b)};
}

double stopsToMultiplier(double stops) { return std::pow(2.0, stops); }
double multiplierToStops(double multiplier) {
    if (multiplier <= 0) return -std::numeric_limits<double>::infinity();
    return std::log2(multiplier);
}
LinearRgb applyExposureStops(const LinearRgb& lin, double stops) {
    return lin * stopsToMultiplier(stops);
}
double exposureValue(double apertureF, double shutterSec, double iso) {
    if (apertureF <= 0 || shutterSec <= 0 || iso <= 0)
        return std::numeric_limits<double>::quiet_NaN();
    return std::log2(apertureF * apertureF / shutterSec) -
           std::log2(iso / 100.0);
}
double ndStops(double transmittance) {
    if (transmittance <= 0) return std::numeric_limits<double>::infinity();
    if (transmittance >= 1) return 0;
    return -std::log2(transmittance);
}
double ndTransmittance(double stops) { return std::pow(2.0, -std::max(0.0, stops)); }
double dynamicRangeStops(double maxLevel, double minLevel) {
    if (maxLevel <= 0 || minLevel <= 0) return 0;
    return std::max(0.0, std::log2(maxLevel / minLevel));
}

double softClip(double x, double knee, double ceiling) {
    knee = std::clamp(knee, 0.0, ceiling);
    if (x <= knee) return x;
    const double span = ceiling - knee;
    if (span <= 0) return ceiling;
    // Exponential approach to the ceiling, C1 at the knee.
    return ceiling - span * std::exp(-(x - knee) / span);
}
LinearRgb softClipColor(const LinearRgb& lin, double knee, double ceiling) {
    return {softClip(lin.r, knee, ceiling), softClip(lin.g, knee, ceiling),
            softClip(lin.b, knee, ceiling)};
}

double ditherAmplitude(int bitsPerChannel) {
    const int bits = std::clamp(bitsPerChannel, 1, 16);
    return 0.5 / static_cast<double>((1 << bits) - 1);
}

double codeStepsPerStop(TransferCurve curve, double linearLevel,
                        int bitsPerChannel) {
    if (linearLevel <= 0) return 0;
    const int bits = std::clamp(bitsPerChannel, 1, 16);
    const double levels = static_cast<double>((1 << bits) - 1);
    const double here = transferEncode(curve, linearLevel);
    const double oneStopUp = transferEncode(curve, linearLevel * 2.0);
    return std::abs(oneStopUp - here) * levels;
}

const char* bandingRiskName(BandingRisk r) {
    switch (r) {
        case BandingRisk::Low: return "low";
        case BandingRisk::Medium: return "medium";
        case BandingRisk::High: return "high";
    }
    return "unknown";
}

BandingRisk bandingRisk(TransferCurve curve, double linearLevel,
                        int bitsPerChannel) {
    const double steps = codeStepsPerStop(curve, linearLevel, bitsPerChannel);
    if (steps >= 32.0) return BandingRisk::Low;
    if (steps >= 12.0) return BandingRisk::Medium;
    return BandingRisk::High;
}

} // namespace lumen::color5
