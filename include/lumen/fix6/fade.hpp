#pragma once
// Fade planning depth (lumen::fix6): how a personality's slot values move
// from one look to another -- per-channel fade behaviour (continuous /
// stepped / snap / never-fade), easing curves, snap timing, 16-bit
// coarse+fine interpolation as one value, an optional dip-to-black on the
// dimmer, and detection of hazardous intermediate values (a fade that
// passes through a maintenance or strobe range the endpoints never asked
// for). Plans are data for preview/validation; demo mode only, nothing
// here emits DMX. A maintenance value is never produced or carried by a
// fade: never-fade slots hold their start value and the plan says so.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix6 {

using fixtures::FixtureDefinition;

enum class FadeBehavior {
    Continuous, // interpolate (dimmer, pan/tilt, colour, zoom, ...)
    Stepped,    // interpolate, then hold the centre of the active function
                // range (shutter/strobe bands, effects)
    Snap,       // jump at the snap point (wheel/gobo slot selection, ...)
    NeverFade,  // hold the start value; a fade must not move it
                // (maintenance / control)
};
[[nodiscard]] const char* toString(FadeBehavior behavior);

// Behaviour of one channel, from its attribute and function types.
// Maintenance/NoFunction-only and control channels never fade; wheel-slot
// selection snaps; shutter/strobe/effect bands step; fine channels are
// continuous (they ride their coarse channel). Unknown attributes are
// treated as Snap -- the conservative choice, never a silent sweep through
// unmodelled meanings.
[[nodiscard]] FadeBehavior classifyFade(const fixtures::Channel& channel);

struct ChannelFadeAdvice {
    int slot = 0; // 1-based
    std::string channelKey;
    std::string attribute;
    FadeBehavior behavior = FadeBehavior::Snap;
    std::string reason;
};
// Advice for every non-empty slot of a personality; empty for a bad index.
[[nodiscard]] std::vector<ChannelFadeAdvice> fadeAdvice(const FixtureDefinition& def,
                                                        std::size_t modeIndex);

enum class Easing { Linear, EaseIn, EaseOut, EaseInOut, SCurve };
[[nodiscard]] const char* toString(Easing easing);
// Eased progress for t in [0,1] (clamped); exactly 0 at t=0, 1 at t=1.
[[nodiscard]] double easingValue(Easing easing, double t);
// One interpolated 8-bit value (inputs clamped, nearest rounding).
[[nodiscard]] int interpolateValue(int from, int to, double t, Easing easing);

enum class SnapTiming { AtStart, AtMiddle, AtEnd };
[[nodiscard]] const char* toString(SnapTiming timing);

struct FadeOptions {
    int durationMs = 1000;
    int fps = 25; // frame rate of the plan, 1..120
    Easing easing = Easing::Linear;
    SnapTiming snapTiming = SnapTiming::AtMiddle;
    // Dimmer dips to zero at the midpoint and back (colour/gobo changes
    // hidden in black). Applies to Continuous Dimmer slots only.
    bool dipToBlack = false;
};

struct FadeFrame {
    int timeMs = 0;
    double t = 0.0;            // 0..1 progress
    std::vector<int> values;   // per slot; -1 = empty/unknown slot
};

struct FadePlan {
    std::string modeName;
    int footprint = 0;
    int durationMs = 0;
    std::vector<FadeFrame> frames; // includes t=0 and t=1 exactly
    std::vector<FadeBehavior> behaviors; // per slot (empty slot: Snap)
    std::vector<int> hazardousSlots;     // 1-based, see planFade
    std::vector<int> heldSlots;          // never-fade slots whose target
                                         // differed and was not applied
    int maxStepPerFrame = 0; // largest single-slot jump between frames
    std::vector<std::string> warnings;
    [[nodiscard]] std::vector<std::string> summaryLines() const;
};

// Plan a fade between two slot-value snapshots of one personality.
// `from`/`to` must have exactly footprint entries (values clamped 0..255).
// Coarse+fine pairs interpolate as one 16-bit value. Stepped slots land on
// function-range centres (endpoints keep their exact given values).
// Hazardous: an intermediate frame value falls in a Maintenance or
// strobe-effect function range that neither endpoint occupies.
// nullopt for a bad mode index, wrong snapshot size, or invalid options
// (duration < 0, fps outside 1..120). Duration 0 = one frame at the target
// (never-fade slots still held).
[[nodiscard]] std::optional<FadePlan> planFade(const FixtureDefinition& def,
                                               std::size_t modeIndex,
                                               const std::vector<int>& from,
                                               const std::vector<int>& to,
                                               const FadeOptions& options = {});

} // namespace lumen::fix6
