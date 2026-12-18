#pragma once
// Output-state depth (lumen::fix6): given a personality and a slot-value
// snapshot, what is the fixture actually doing -- is it emitting, and if
// not, exactly why (dimmer at zero, shutter closed, additive colour black,
// maintenance command active, ...)? Relative brightness is the product of
// the factors the definition justifies; a factor it does not justify
// (colour-wheel transmission, iris semantics, an undeclared strobe) makes
// the brightness unknown and is named, never silently treated as 1 or 0.
// Demo mode only: an evaluation of data, nothing here emits DMX.
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix6 {

using fixtures::FixtureDefinition;

enum class Emitting { Yes, No, Unknown };
[[nodiscard]] const char* toString(Emitting emitting);

struct OutputState {
    Emitting emitting = Emitting::Unknown;
    // Product of justified factors (dimmer, shutter, additive colour).
    // nullopt when any present factor is unjustified -- see unknownFactors.
    std::optional<double> relativeBrightness; // 0..1
    double knownFactorProduct = 1.0;          // product of justified factors
    std::vector<std::string> unknownFactors;  // e.g. "color-wheel-transmission"
    // Stable codes, in diagnosis order: "maintenance-active",
    // "dimmer-zero", "shutter-closed", "color-black", "subtractive-black".
    std::vector<std::string> blockers;
    std::vector<std::string> warnings;
    bool strobing = false;
    std::optional<double> strobeHz; // only when the function declares speeds
    bool maintenanceActive = false;
    std::optional<double> panPercent, tiltPercent; // 0..100 of travel
    // Degrees only when the active function declares both angle endpoints;
    // percent alone is never dressed up as degrees.
    std::optional<double> panDegrees, tiltDegrees;
    // Additive-colour estimate (R,G,B,W,A,UV folded in, clamped). Present
    // only when the mode has additive colour channels; a colour wheel makes
    // the true colour unknown and is reported in warnings instead.
    std::optional<std::array<int, 3>> colorRgb;
    bool colorWheelPresent = false;
    bool hasDimmer = false, hasShutter = false;
    [[nodiscard]] std::vector<std::string> summaryLines() const;
};

// Evaluate one snapshot. `values` must have exactly footprint entries
// (clamped 0..255); nullopt for a bad mode index or wrong size. When a
// mode repeats an attribute (pixels), the brightest instance decides
// emission/colour and a blocker is only reported when every instance is
// blocked that way.
[[nodiscard]] std::optional<OutputState> evaluateOutput(
    const FixtureDefinition& def, std::size_t modeIndex,
    const std::vector<int>& values);

struct OutputDelta {
    std::optional<double> brightnessDelta; // after - before, when both known
    bool becameDark = false;               // emitting Yes -> No
    bool becameLit = false;                // emitting No -> Yes
    std::vector<std::string> newBlockers;
    std::vector<std::string> clearedBlockers;
};
[[nodiscard]] OutputDelta compareOutput(const OutputState& before,
                                        const OutputState& after);

} // namespace lumen::fix6
