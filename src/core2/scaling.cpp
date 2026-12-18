#include "lumen/core2/scaling.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::core2::scaling {
double sanitize(double v, double fallback) {
    if (std::isnan(v)) return std::isnan(fallback) ? 0.0 : fallback;
    return v; // infinities survive here; clamping functions bound them
}

double clampRange(double v, double lo, double hi) {
    if (std::isnan(v)) v = 0.0;
    if (lo > hi) std::swap(lo, hi);
    return std::clamp(v, lo, hi);
}
double clampNormalized(double v) { return clampRange(v, 0.0, 1.0); }

double wrapNormalized(double v) {
    if (!std::isfinite(v)) return 0.0;
    double w = v - std::floor(v); // [0,1)
    // Exact integers land on 0: a rotating attribute at 1.0 is back at start.
    return w >= 1.0 ? 0.0 : w;
}

double percentToNormalized(double percent) { return clampNormalized(sanitize(percent) / 100.0); }
double normalizedToPercent(double v) { return clampNormalized(v) * 100.0; }

std::string formatPercent(double normalized, int decimals) {
    decimals = std::clamp(decimals, 0, 4);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.*f%%", decimals, normalizedToPercent(normalized));
    return buf;
}

std::optional<double> parseValue(const std::string& text) {
    const auto b = text.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return std::nullopt;
    const std::string s = text.substr(b, text.find_last_not_of(" \t\r\n") - b + 1);
    try {
        if (s.back() == '%') {
            std::size_t used = 0;
            const double n = std::stod(s.substr(0, s.size() - 1), &used);
            if (used != s.size() - 1 || !std::isfinite(n)) return std::nullopt;
            return percentToNormalized(n);
        }
        if (const auto slash = s.find('/'); slash != std::string::npos) {
            std::size_t u1 = 0, u2 = 0;
            const double num = std::stod(s.substr(0, slash), &u1);
            const double den = std::stod(s.substr(slash + 1), &u2);
            if (u1 != slash || u2 != s.size() - slash - 1 || den == 0.0 ||
                !std::isfinite(num) || !std::isfinite(den))
                return std::nullopt;
            return clampNormalized(num / den);
        }
        std::size_t used = 0;
        const double n = std::stod(s, &used);
        if (used != s.size() || !std::isfinite(n)) return std::nullopt;
        return n > 1.0 || n < -1.0 ? percentToNormalized(n) : clampNormalized(n);
    } catch (...) {
        return std::nullopt;
    }
}

bool isValidBits(int bits) { return bits == 8 || bits == 16 || bits == 24 || bits == 32; }

std::uint32_t maxForBits(int bits) {
    if (!isValidBits(bits)) return 0;
    return bits == 32 ? 0xFFFFFFFFu : ((1u << bits) - 1u);
}

std::uint32_t normalizedToDmx(double v, int bits, Rounding rounding) {
    if (!isValidBits(bits)) return 0;
    const double scaled = clampNormalized(v) * static_cast<double>(maxForBits(bits));
    double q = scaled;
    switch (rounding) {
        case Rounding::Floor: q = std::floor(scaled); break;
        case Rounding::Round: q = std::round(scaled); break;
        case Rounding::Ceil: q = std::ceil(scaled); break;
    }
    return static_cast<std::uint32_t>(std::clamp(q, 0.0, static_cast<double>(maxForBits(bits))));
}

double dmxToNormalized(std::uint32_t value, int bits) {
    if (!isValidBits(bits)) return 0.0;
    return static_cast<double>(std::min(value, maxForBits(bits))) /
           static_cast<double>(maxForBits(bits));
}

std::vector<std::uint8_t> dmxToBytes(std::uint32_t value, int bits) {
    if (!isValidBits(bits)) return {};
    value = std::min(value, maxForBits(bits));
    std::vector<std::uint8_t> out;
    for (int shift = bits - 8; shift >= 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFu));
    return out;
}

std::vector<std::uint8_t> normalizedToBytes(double v, int bits, Rounding rounding) {
    return dmxToBytes(normalizedToDmx(v, bits, rounding), bits);
}

std::optional<std::uint32_t> bytesToDmx(const std::uint8_t* data, std::size_t count, int bits) {
    if (!data || !isValidBits(bits) || count != static_cast<std::size_t>(bits / 8))
        return std::nullopt;
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < count; ++i) value = (value << 8) | data[i];
    return value;
}

std::optional<double> bytesToNormalized(const std::uint8_t* data, std::size_t count, int bits) {
    if (auto v = bytesToDmx(data, count, bits)) return dmxToNormalized(*v, bits);
    return std::nullopt;
}

CoarseFine normalizedToCoarseFine(double v) {
    const auto bytes = normalizedToBytes(v, 16);
    return {bytes[0], bytes[1]};
}
double coarseFineToNormalized(std::uint8_t coarse, std::uint8_t fine) {
    return dmxToNormalized((static_cast<std::uint32_t>(coarse) << 8) | fine, 16);
}

double mapRange(double v, double inMin, double inMax, double outMin, double outMax,
                bool clampInput) {
    if (!std::isfinite(inMin) || !std::isfinite(inMax) || inMin == inMax) return outMin;
    double t = (sanitize(v) - inMin) / (inMax - inMin);
    if (clampInput) t = clampNormalized(t);
    return outMin + t * (outMax - outMin);
}

double normalizedToPhysical(double v, double physicalMin, double physicalMax, bool invert) {
    const double n = invert ? 1.0 - clampNormalized(v) : clampNormalized(v);
    if (!std::isfinite(physicalMin) || !std::isfinite(physicalMax)) return 0.0;
    return physicalMin + n * (physicalMax - physicalMin);
}

double physicalToNormalized(double physical, double physicalMin, double physicalMax, bool invert) {
    if (!std::isfinite(physicalMin) || !std::isfinite(physicalMax) || physicalMin == physicalMax)
        return 0.0;
    const double n = clampNormalized((sanitize(physical) - physicalMin) / (physicalMax - physicalMin));
    return invert ? 1.0 - n : n;
}

std::uint32_t physicalToDmx(double physical, double physicalMin, double physicalMax, int bits,
                            bool invert, Rounding rounding) {
    return normalizedToDmx(physicalToNormalized(physical, physicalMin, physicalMax, invert), bits,
                           rounding);
}

double dmxToPhysical(std::uint32_t value, int bits, double physicalMin, double physicalMax,
                     bool invert) {
    return normalizedToPhysical(dmxToNormalized(value, bits), physicalMin, physicalMax, invert);
}

std::string formatPhysical(double physical, AttributeUnit unit, int decimals) {
    decimals = std::clamp(decimals, 0, 4);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, sanitize(physical));
    std::string out = buf;
    if (const std::string suffix = toString(unit); !suffix.empty())
        out += (unit == AttributeUnit::Percent ? "" : " ") + suffix;
    return out;
}

double applyCurve(double v, const CurveSpec& curve) {
    const double x = clampNormalized(v);
    switch (curve.kind) {
        case Curve::Linear: return x;
        case Curve::Square: return x * x;
        case Curve::Sqrt: return std::sqrt(x);
        case Curve::Gamma: {
            const double g = std::isfinite(curve.gamma) && curve.gamma > 0 ? curve.gamma : 1.0;
            return std::pow(x, g);
        }
        case Curve::SCurve: return x * x * (3.0 - 2.0 * x); // smoothstep
        case Curve::Exponential: // normalized exp, fixes 0 and 1
            return (std::exp(3.0 * x) - 1.0) / (std::exp(3.0) - 1.0);
    }
    return x;
}

double inverseCurve(double v, const CurveSpec& curve) {
    const double y = clampNormalized(v);
    switch (curve.kind) {
        case Curve::Linear: return y;
        case Curve::Square: return std::sqrt(y);
        case Curve::Sqrt: return y * y;
        case Curve::Gamma: {
            const double g = std::isfinite(curve.gamma) && curve.gamma > 0 ? curve.gamma : 1.0;
            return std::pow(y, 1.0 / g);
        }
        case Curve::SCurve: { // invert smoothstep: 0.5 - sin(asin(1-2y)/3)
            const double s = std::asin(clampRange(1.0 - 2.0 * y, -1.0, 1.0)) / 3.0;
            return clampNormalized(0.5 - std::sin(s));
        }
        case Curve::Exponential:
            return clampNormalized(std::log(1.0 + y * (std::exp(3.0) - 1.0)) / 3.0);
    }
    return y;
}

double applyLimit(double v, double limitMin, double limitMax) {
    const double lo = clampNormalized(limitMin), hi = clampNormalized(limitMax);
    return lo + clampNormalized(v) * (hi - lo); // hi<lo = reversed limit, still well-defined
}
double removeLimit(double v, double limitMin, double limitMax) {
    const double lo = clampNormalized(limitMin), hi = clampNormalized(limitMax);
    if (hi == lo) return 0.0;
    return clampNormalized((clampNormalized(v) - lo) / (hi - lo));
}

double snap(double v, double step) {
    if (!std::isfinite(step) || step <= 0.0) return clampNormalized(v);
    return clampNormalized(std::round(clampNormalized(v) / step) * step);
}
double quantizeLevels(double v, int levels) {
    if (levels < 2) return clampNormalized(v);
    return snap(v, 1.0 / static_cast<double>(levels - 1));
}

double encoderDelta(int steps, bool fine, double multiplier) {
    const double m = std::isfinite(multiplier) ? multiplier : 1.0;
    return steps * (fine ? 1.0 / 2550.0 : 1.0 / 255.0) * m;
}
double applyDelta(double v, double delta, bool wrap) {
    const double next = sanitize(v) + sanitize(delta);
    return wrap ? wrapNormalized(next) : clampNormalized(next);
}

double mergeValues(double existing, double incoming, MergeMode mode) {
    return mode == MergeMode::Htp
               ? std::max(clampNormalized(existing), clampNormalized(incoming))
               : clampNormalized(incoming);
}
double lerp(double a, double b, double t) {
    return clampNormalized(sanitize(a) + (sanitize(b) - sanitize(a)) * clampNormalized(t));
}
double crossfade(double a, double b, double t, const CurveSpec& curve) {
    return lerp(a, b, applyCurve(t, curve));
}

// --- ValueScale -------------------------------------------------------------
std::vector<std::string> ValueScale::validate() const {
    std::vector<std::string> errors;
    if (!isValidBits(bits)) errors.push_back("bits must be 8, 16, 24 or 32");
    if (!std::isfinite(limitMin) || !std::isfinite(limitMax) || limitMin < 0.0 || limitMin > 1.0 ||
        limitMax < 0.0 || limitMax > 1.0)
        errors.push_back("limits must be within 0..1");
    else if (limitMin == limitMax)
        errors.push_back("limit range is empty (min == max)");
    if (curve.kind == Curve::Gamma && (!std::isfinite(curve.gamma) || curve.gamma <= 0.0))
        errors.push_back("gamma must be positive");
    if (hasPhysicalRange &&
        (!std::isfinite(physicalMin) || !std::isfinite(physicalMax) || !(physicalMin < physicalMax)))
        errors.push_back("physical range must be finite with min < max");
    return errors;
}

double ValueScale::applyNormalized(double v) const {
    double x = applyCurve(v, curve);
    if (invert) x = 1.0 - x;
    return applyLimit(x, limitMin, limitMax);
}
double ValueScale::removeNormalized(double v) const {
    double x = removeLimit(v, limitMin, limitMax);
    if (invert) x = 1.0 - x;
    return inverseCurve(x, curve);
}
std::uint32_t ValueScale::toDmx(double normalized) const {
    return normalizedToDmx(applyNormalized(normalized), bits, rounding);
}
double ValueScale::fromDmx(std::uint32_t value) const {
    return removeNormalized(dmxToNormalized(value, bits));
}
std::vector<std::uint8_t> ValueScale::toBytes(double normalized) const {
    return dmxToBytes(toDmx(normalized), bits);
}
std::optional<double> ValueScale::fromBytes(const std::uint8_t* data, std::size_t count) const {
    if (auto v = bytesToDmx(data, count, bits)) return fromDmx(*v);
    return std::nullopt;
}
double ValueScale::physicalToNormalized(double physical) const {
    return hasPhysicalRange
               ? scaling::physicalToNormalized(physical, physicalMin, physicalMax, false)
               : clampNormalized(physical);
}
double ValueScale::normalizedToPhysical(double normalized) const {
    return hasPhysicalRange
               ? scaling::normalizedToPhysical(normalized, physicalMin, physicalMax, false)
               : clampNormalized(normalized);
}
std::uint32_t ValueScale::physicalToDmx(double physical) const {
    return toDmx(physicalToNormalized(physical));
}
double ValueScale::dmxToPhysical(std::uint32_t value) const {
    return normalizedToPhysical(fromDmx(value));
}

} // namespace lumen::core2::scaling
