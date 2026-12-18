#pragma once
// Channel-function semantics (lumen::fix3): what each function type means,
// which fields it requires/forbids, plausible physical endpoints, and
// forward/inverse physical interpolation. Builds on fix2 coverage/validation
// (range shape) with meaning-level checks fix2 does not do.
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/fix2/common.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix3 {

using fixtures::Channel;
using fixtures::ChannelFunction;

enum class FunctionKind {
    Continuous, Discrete, Angle, Speed, Colour, Wheel, Shutter,
    Maintenance, NoFunction, Unknown
};

struct FunctionTypeInfo {
    std::string type;
    FunctionKind kind = FunctionKind::Unknown;
    bool requiresColor = false;
    bool requiresWheel = false;
    bool requiresSlot = false;
    bool expectsAngle = false;       // angleStart/EndDeg meaningful
    bool expectsSpeed = false;
    bool expectsBrightness = false;
    bool expectsColorTemperature = false;
    bool expectsDistance = false;
    bool safetyCritical = false;     // shutter/maintenance: defaults matter
    std::string description;
};

[[nodiscard]] const std::vector<FunctionTypeInfo>& functionTypeCatalog();
[[nodiscard]] std::optional<FunctionTypeInfo> findFunctionType(const std::string& type);
[[nodiscard]] bool isKnownFunctionType(const std::string& type);
[[nodiscard]] std::string functionKindName(FunctionKind k);
[[nodiscard]] bool isKnownColorName(const std::string& color);

// Meaning-level validation of one function (unknown type, missing required
// fields, half-declared endpoint pairs, implausible endpoint values,
// irrelevant fields that suggest a copy/paste error).
[[nodiscard]] fix2::Issues validateFunctionSemantics(const ChannelFunction& fn,
                                                     const std::string& path = "function");
// Whole-channel meaning: duplicate wheel slots, default/highlight landing in
// a closed-shutter / strobe / NoFunction range, attribute vs. primary
// function mismatch, resolution vs. fine-alias count, constant+invert.
[[nodiscard]] fix2::Issues validateChannelSemantics(const Channel& channel);

enum class PhysicalQuantity { Angle, Speed, Brightness, ColorTemperature, Distance };
[[nodiscard]] std::string physicalQuantityName(PhysicalQuantity q);
[[nodiscard]] std::string physicalQuantityUnit(PhysicalQuantity q); // deg/Hz/%/K/m
// Declared endpoint pair for a quantity, nullopt unless BOTH ends declared.
[[nodiscard]] std::optional<std::pair<double, double>> endpoints(
    const ChannelFunction& fn, PhysicalQuantity q);
// Forward: physical value at a DMX value (clamped into the range).
[[nodiscard]] std::optional<double> interpolate(const ChannelFunction& fn,
                                                PhysicalQuantity q, int dmx);
// Inverse: DMX value producing `target`. nullopt when the quantity is not
// declared, the span is flat, or target is outside the span and clamp=false.
[[nodiscard]] std::optional<int> dmxForPhysical(const ChannelFunction& fn,
                                                PhysicalQuantity q, double target,
                                                bool clampToSpan = false);
// Which function of a channel is active at dmx (first match), if any.
[[nodiscard]] const ChannelFunction* functionAt(const Channel& channel, int dmx);

// Unit conversions used by the editor's physical readouts.
[[nodiscard]] std::optional<double> kelvinToMired(double kelvin);
[[nodiscard]] std::optional<double> miredToKelvin(double mired);
[[nodiscard]] std::optional<double> hzToPeriodMs(double hz);
[[nodiscard]] double rpmToHz(double rpm);
[[nodiscard]] double hzToRpm(double hz);
[[nodiscard]] double degToRad(double deg);
[[nodiscard]] double radToDeg(double rad);

} // namespace lumen::fix3
