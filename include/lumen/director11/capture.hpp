#pragma once
// Camera capture guard: director9's Broadcast venue profile is a
// static cap set; a real capture chain has a frame rate. A strobe
// whose rate sits on a subharmonic of the frame rate aliases to a
// slow beat or a frozen flash on camera, and a 25 fps chain on
// 60 Hz mains (or 30 fps on 50 Hz) flickers against the supply.
// CaptureGuard is parametric house policy over caller-reported
// capture facts (no camera is read): strobe is capped to a
// fraction of fps and snapped *down* out of alias bands (never
// up), mains/fps mismatch halves the cap, SDR chains get
// saturation/contrast ceilings so colour does not clip, an LED
// wall tightens contrast further (moiré), rolling shutter caps
// movement speed (skew), and Speech/Solo keep a skin-tone
// saturation ceiling on the whole look. Unknown capture facts
// are labelled and tighten nothing.
#include "lumen/director11/weather.hpp"
#include <optional>

namespace lumen::director11 {

struct CaptureConfig {
    double strobeFractionOfFps = 0.25;  // strobe cap = fps * this
    double aliasToleranceHz = 0.5;       // snap-down band half-width
    double mismatchFactor = 0.5;         // cap multiplier, fps/mains clash
    double sdrSaturationCap = 0.75;
    double sdrContrastCap = 0.70;
    double ledWallContrastCap = 0.55;
    double skinSaturationCap = 0.60;     // Speech/Solo
    double rollingMovementSpeedCap = 0.60;
    bool valid(std::string* err = nullptr) const;
};

// Caller-reported capture chain. known=false (or an fps outside
// [12,240]) means no capture facts: labelled, nothing tightened.
struct CaptureInput {
    bool known = false;
    double fps = 25.0;
    int mainsHz = 50;          // 50 or 60; anything else = clash
    bool hdr = false;
    bool ledWall = false;
    bool rollingShutter = false;
};

// Standard capture rates (23.976 .. 60), tolerance 0.01.
bool isStandardFps(double fps);

struct CaptureVerdict {
    bool known = false;
    bool standardFps = false;
    bool mainsMismatch = false;  // fps family vs mains family clash
    double strobeCapHz = -1.0;   // -1 = no capture strobe cap
};

// Pure capture arithmetic for one report (no state).
CaptureVerdict captureVerdict(const CaptureInput& in,
                              const CaptureConfig& cfg = {});

// Tighten-only alias-safe strobe rate: capped to the verdict cap,
// then snapped down out of any fps/k alias band (k = 2..8) it
// sits in. Never above the requested rate; <= 0 stays 0.
double aliasSafeStrobeHz(double requestedHz, const CaptureInput& in,
                         const CaptureConfig& cfg = {});

struct GuardedCapture {
    d2::Intent intent;
    CaptureVerdict verdict;
    std::vector<std::string> codes;
};

// Emergency: exact passthrough. House: never dimmed, strobe
// cap/snap still binds. Blackout: held exactly (strobe rules
// still bind). Unknown capture: labelled, untouched.
GuardedCapture applyCapture(const d2::Intent& granted,
                            d3::Situation19 kind,
                            const CaptureInput& in,
                            const CaptureConfig& cfg = {});

} // namespace lumen::director11
