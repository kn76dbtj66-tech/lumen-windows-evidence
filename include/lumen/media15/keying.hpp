#pragma once
// LUMEN media15 — advanced keying & matting depth (beyond the basic
// chroma key in media5): border-median screen estimation, soft chroma /
// luma / difference keys with inner-outer ramps, spill suppression,
// alpha refinement (choke/spread, feather, gamma), garbage mattes,
// premultiplied compositing, key statistics and a suggest-only key
// plan. Virtual frames only: no camera/capture, display, projector,
// LED, DMX or network output; plans are never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include "lumen/media15/geometry.hpp"
#include <optional>
#include <string>
#include <vector>

namespace lumen::media15 {

enum class KeyMode { Chroma, Luma, Difference };
enum class SpillMode { None, Desaturate, ChannelClamp, Average };
std::string toString(KeyMode m);
std::string toString(SpillMode m);
std::optional<KeyMode> keyModeFromString(const std::string& s);
std::optional<SpillMode> spillModeFromString(const std::string& s);

struct KeySettings {
    KeyMode mode = KeyMode::Chroma;
    ledvideo::Pixel keyColor{0, 255, 0, 255};  // screen colour (chroma)
    double inner = 0.08;   // distance <= inner -> alpha 0 (fully keyed)
    double outer = 0.35;   // distance >= outer -> alpha 1 (fully kept)
    SpillMode spill = SpillMode::ChannelClamp;
    double spillStrength = 0.8;  // 0..1
    double alphaGamma = 1.0;     // applied to the ramp, 0.1..4
    int chokePx = 0;             // >0 shrink matte, <0 spread, -16..16
    double featherPx = 0.0;      // alpha blur radius, 0..32
    bool invert = false;         // keep the screen, key the subject
    bool operator==(const KeySettings&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] KeySettings clamped() const;
};

// Median colour of the frame border band (the screen usually touches
// the edges). Nullopt for invalid frames.
std::optional<ledvideo::Pixel> estimateScreenColor(const ledvideo::Frame& f,
                                                   int borderPx = 4);
// Normalized key distance 0..~1.4 for one pixel. Chroma uses weighted
// CbCr distance plus a luma term; Luma uses |luma - keyLuma|;
// Difference needs the clean-plate pixel (falls back to chroma without).
double keyDistance(ledvideo::Pixel px, const KeySettings& s,
                   std::optional<ledvideo::Pixel> cleanPlatePx = std::nullopt);

// Soft alpha matte 0..1 (row-major, w*h). Difference mode requires a
// same-size clean plate; without one it degrades to chroma distance.
// Choke/feather/gamma/invert from the settings are applied.
std::vector<double> keyAlpha(const ledvideo::Frame& f, const KeySettings& s,
                             const ledvideo::Frame* cleanPlate = nullptr);
// Alpha refinement on a raw matte: choke (min-filter) / spread
// (max-filter) by whole pixels, separable box feather, gamma.
std::vector<double> refineAlpha(std::vector<double> alpha, int w, int h,
                                int chokePx, double featherPx, double gamma);

// Keyed foreground: despilled RGB, alpha = matte * original alpha.
ledvideo::Frame applyKey(const ledvideo::Frame& f, const KeySettings& s,
                         const ledvideo::Frame* cleanPlate = nullptr);
// Spill suppression alone (alpha untouched). Only pixels whose dominant
// channel matches the key colour's dominant channel are corrected.
ledvideo::Frame suppressSpill(const ledvideo::Frame& f,
                              ledvideo::Pixel keyColor, SpillMode mode,
                              double strength = 0.8);
// Premultiplied "over": fg (with alpha) onto bg, same size required.
ledvideo::Frame compositeOver(const ledvideo::Frame& fg,
                              const ledvideo::Frame& bg, double opacity = 1.0);
// Multiply a matte by a garbage-matte polygon (inside kept). Optional
// feather softens the polygon edge by signed-distance ramp.
std::vector<double> applyGarbageMatte(std::vector<double> alpha, int w, int h,
                                      const std::vector<Vec2>& polygon,
                                      double featherPx = 0.0);

struct KeyStats {
    double coverage = 0;        // fraction alpha > 0.5 (subject)
    double keyedFraction = 0;   // fraction alpha < 0.05 (screen)
    double partialFraction = 0; // fraction in between (edge/fringe)
    double meanAlpha = 0;
    bool operator==(const KeyStats&) const = default;
};
KeyStats analyzeKey(const std::vector<double>& alpha);

// ---- suggest-only plan ------------------------------------------------------------------
struct KeyPlan {
    KeySettings settings;
    ledvideo::Pixel estimatedScreen{0, 255, 0, 255};
    double screenUniformity = 0;  // 0..1, border distance spread proxy
    KeyStats predicted;           // stats of the suggested matte
    std::string rationale;
    std::vector<std::string> warnings;
    bool operator==(const KeyPlan&) const = default;
};
// Estimates the screen from the border, derives inner/outer from the
// border distance distribution, predicts matte statistics. Suggestion
// only — never applied automatically.
KeyPlan suggestKeyPlan(const ledvideo::Frame& f);
std::string serializeKeyPlan(const KeyPlan& p);
std::optional<KeyPlan> parseKeyPlan(const std::string& s);

}  // namespace lumen::media15
