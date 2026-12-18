#pragma once
// Value scaling: every conversion between the representations a lighting
// value lives in -- normalized 0..1 (programmer), percent (UI), physical
// units (degrees/Hz/K, from the attribute registry or fixture channel),
// DMX integers at 8/16/24/32-bit resolution, and coarse/fine byte pairs.
//
// Rules that hold everywhere here:
//  * NaN never propagates: it sanitizes to 0 (or the caller's fallback).
//  * Infinities clamp to the range ends instead of overflowing casts.
//  * Rounding is explicit; the default is round-to-nearest, so 0.5 at
//    8 bit is 128 and a normalized->DMX->normalized round trip is stable.
//  * Invert/limit/curve pipelines are reversible (see ValueScale).
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core2/attribute_registry.hpp" // MergeMode

namespace lumen::core2::scaling {

enum class Rounding { Floor, Round, Ceil };
enum class Curve { Linear, Square, Sqrt, Gamma, SCurve, Exponential };

struct CurveSpec {
    Curve kind = Curve::Linear;
    double gamma = 2.2; // only for Curve::Gamma; must be > 0
    bool operator==(const CurveSpec&) const = default;
};

// --- sanitizing / clamping -------------------------------------------------
double sanitize(double v, double fallback = 0.0); // NaN -> fallback, inf -> +-1e308-ish clamp handled by clamp*
double clampNormalized(double v);                 // -> 0..1 (NaN -> 0)
double clampRange(double v, double lo, double hi); // lo/hi order-insensitive
double wrapNormalized(double v);                  // rotating attrs: 1.25 -> 0.25, -0.1 -> 0.9, 1.0 -> 0

// --- percent ---------------------------------------------------------------
double percentToNormalized(double percent);
double normalizedToPercent(double v);
std::string formatPercent(double normalized, int decimals = 0); // "50%", "50.0%"
// Accepts "50%", "50", "0.5", "128/255" (DMX fraction). A bare number > 1 is
// read as percent, <= 1 as normalized -- the convention encoder readouts use.
// nullopt on garbage; result is clamped to 0..1.
std::optional<double> parseValue(const std::string& text);

// --- DMX integers ----------------------------------------------------------
bool isValidBits(int bits);              // 8/16/24/32
std::uint32_t maxForBits(int bits);      // 0 for invalid bits
std::uint32_t normalizedToDmx(double v, int bits, Rounding rounding = Rounding::Round);
double dmxToNormalized(std::uint32_t value, int bits); // clamps above max
// Big-endian coarse-first bytes; empty vector for invalid bits.
std::vector<std::uint8_t> normalizedToBytes(double v, int bits,
                                            Rounding rounding = Rounding::Round);
std::vector<std::uint8_t> dmxToBytes(std::uint32_t value, int bits);
std::optional<std::uint32_t> bytesToDmx(const std::uint8_t* data, std::size_t count, int bits);
std::optional<double> bytesToNormalized(const std::uint8_t* data, std::size_t count, int bits);

// 16-bit coarse/fine convenience (the common pan/tilt/dimmer case).
struct CoarseFine { std::uint8_t coarse = 0; std::uint8_t fine = 0; };
CoarseFine normalizedToCoarseFine(double v);
double coarseFineToNormalized(std::uint8_t coarse, std::uint8_t fine);

// --- physical units --------------------------------------------------------
// Linear map normalized <-> [physicalMin, physicalMax]; invert flips the
// direction (a fixture whose pan runs the other way). Degenerate range
// (min == max) maps everything to min / 0 respectively, never NaN.
double normalizedToPhysical(double v, double physicalMin, double physicalMax, bool invert = false);
double physicalToNormalized(double physical, double physicalMin, double physicalMax, bool invert = false);
std::uint32_t physicalToDmx(double physical, double physicalMin, double physicalMax, int bits,
                            bool invert = false, Rounding rounding = Rounding::Round);
double dmxToPhysical(std::uint32_t value, int bits, double physicalMin, double physicalMax,
                     bool invert = false);
// Generic range map with optional clamping of the input span.
double mapRange(double v, double inMin, double inMax, double outMin, double outMax,
                bool clampInput = true);
std::string formatPhysical(double physical, AttributeUnit unit, int decimals = 1);

// --- curves ----------------------------------------------------------------
// All curves fix 0 and 1 and are monotonic, so apply/inverse round-trip.
double applyCurve(double v, const CurveSpec& curve);
double inverseCurve(double v, const CurveSpec& curve);

// --- limits, snapping, encoders --------------------------------------------
double applyLimit(double v, double limitMin, double limitMax); // squeeze 0..1 into [min,max]
double removeLimit(double v, double limitMin, double limitMax); // inverse (degenerate -> 0)
double snap(double v, double step);          // nearest multiple of step, clamped; step<=0 = identity
double quantizeLevels(double v, int levels); // e.g. 11 levels = 0,10,...,100%
// Encoder turns -> normalized delta. Coarse: one detent = 1/255 (one DMX
// step at 8 bit); fine divides by 10. multiplier scales both (shift key).
double encoderDelta(int steps, bool fine = false, double multiplier = 1.0);
double applyDelta(double v, double delta, bool wrap); // clamp, or wrap for rotating attrs

// --- merging / fading ------------------------------------------------------
double mergeValues(double existing, double incoming, MergeMode mode); // HTP max, LTP incoming
double lerp(double a, double b, double t);                            // t clamped
double crossfade(double a, double b, double t, const CurveSpec& curve = {}); // curve on t

// --- bundled per-channel scale ---------------------------------------------
// One fixture channel's full pipeline. Forward (programmer -> wire):
//   clamp -> curve -> invert -> limit -> quantize to bits
// Inverse runs the exact reverse, so reading back a value we wrote returns
// the original within one quantization step.
struct ValueScale {
    int bits = 8;
    bool invert = false;
    double limitMin = 0.0;
    double limitMax = 1.0;
    CurveSpec curve{};
    Rounding rounding = Rounding::Round;
    bool hasPhysicalRange = false;
    double physicalMin = 0.0;
    double physicalMax = 1.0;

    [[nodiscard]] std::vector<std::string> validate() const; // empty = usable
    [[nodiscard]] bool valid() const { return validate().empty(); }

    [[nodiscard]] double applyNormalized(double v) const;   // pipeline, stays normalized
    [[nodiscard]] double removeNormalized(double v) const;  // inverse pipeline
    [[nodiscard]] std::uint32_t toDmx(double normalized) const;
    [[nodiscard]] double fromDmx(std::uint32_t value) const;
    [[nodiscard]] std::vector<std::uint8_t> toBytes(double normalized) const;
    [[nodiscard]] std::optional<double> fromBytes(const std::uint8_t* data, std::size_t count) const;
    // Physical helpers; without a physical range they treat physical ==
    // normalized (documented, so callers can check hasPhysicalRange first).
    [[nodiscard]] double physicalToNormalized(double physical) const;
    [[nodiscard]] double normalizedToPhysical(double normalized) const;
    [[nodiscard]] std::uint32_t physicalToDmx(double physical) const;
    [[nodiscard]] double dmxToPhysical(std::uint32_t value) const;
};

} // namespace lumen::core2::scaling
