#pragma once
// LUMEN fx11 — composition, timeline-editing & analysis layer (depth 11).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx2..fx7 GENERATE, fx8 PERFORMS, fx9 PROVES, fx10 MOVES/FIXES.
// fx11 COMPOSES and UNDERSTANDS a proven show:
//   * Bake algebra — cooked, allocation-free blending of two frames/bakes
//     (HTP, LTP, add, subtract, multiply, screen, average, difference,
//     overlay, min) with per-attribute mode overrides, mix strength and
//     fade curves; layered compositing of a stack of bakes with offsets
//     and looping; overlap crossfades between two bakes.
//   * Timeline surgery — trim/slice, concat, insert (shift or overwrite),
//     split, loop (with seam crossfade), freeze-frame, piecewise-linear
//     time warp and fps resampling. Discrete attributes (gobo, colour
//     wheel, strobe) are held, never interpolated into meaningless values.
//   * Markers & segments — onset/scene-cut detection from frame deltas,
//     beat-grid generation and marker quantisation to a tempo grid,
//     segmentation at markers with per-segment energy/colour statistics
//     and an automatic classification (blackout/low/build/peak/...).
//   * Colour & dynamics analysis — RGB<->HSV, weighted palette extraction,
//     hue histogram, saturation/tint adjustment, per-frame energy and
//     whole-bake dynamics (RMS, crest factor, dynamic range, activity).
//   * Simplification & encoding — value quantisation (8/16-bit style),
//     deadband simplification with exact error accounting, keyframe
//     selection + linear reconstruction, and a lossless (at the chosen
//     quantisation) delta codec with a varint size estimate, for storing
//     or shipping a bake compactly.
// Everything is deterministic and NaN-aware: NaN means "not driven" and is
// never silently turned into a driven value except where documented
// (blending falls back to the driven side; see blendValue11).
//
// Performance contract: Blender11::apply() performs ZERO heap allocations.
// Budget: 1000 fixtures x 8 attributes < 1 ms/frame
// (kPerfBudgetBlendMs1000); full analysis (dynamics + palette + markers)
// of 60 s at 30 fps x 256 fixtures < 250 ms (kPerfBudgetAnalyseMs).
// Both are benchmarked in tests/fx11.
#include "lumen/fx10/fx10.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx11 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx10 = lumen::fx10;

inline constexpr double kPerfBudgetBlendMs1000 = 1.0;   // 1000 fx x 8 attrs
inline constexpr double kPerfBudgetAnalyseMs = 250.0;   // 1800 fr x 256 fx
inline constexpr std::size_t kMaxLayers = 64;
inline constexpr std::size_t kMaxMarkers = 100000;

// ---------------------------------------------------------------- blending
enum class BlendMode11 { Htp, Ltp, Add, Subtract, Multiply, Screen,
                         Average, Difference, Overlay, Min };
[[nodiscard]] std::string_view blendModeName(BlendMode11 m) noexcept;
[[nodiscard]] bool blendModeFromName(std::string_view name,
                                     BlendMode11& out) noexcept;
enum class FadeCurve11 { Linear, Smooth, EaseIn, EaseOut, Step };
[[nodiscard]] std::string_view fadeCurveName(FadeCurve11 c) noexcept;
[[nodiscard]] bool fadeCurveFromName(std::string_view name,
                                     FadeCurve11& out) noexcept;
// Shaped fade weight for t in [0,1] (clamped). Smooth = smootherstep,
// EaseIn = t^2, EaseOut = 1-(1-t)^2, Step = 0 below 0.5 else 1.
[[nodiscard]] double fadeWeight11(FadeCurve11 curve, double t) noexcept;

struct BlendConfig11 {
    BlendMode11 mode = BlendMode11::Htp;
    double mix = 1.0;                 // strength of b, 0..1
    FadeCurve11 curve = FadeCurve11::Smooth;  // shapes crossfade t
    bool clamp01 = true;              // clamp result into [0,1]
    // Per-attribute overrides (e.g. HTP dimmer but LTP pan/tilt/colour):
    std::vector<std::pair<AttributeId, BlendMode11>> perAttribute;
    bool operator==(const BlendConfig11&) const = default;
};
[[nodiscard]] std::vector<Issue> validateBlendConfig(const BlendConfig11& cfg);
[[nodiscard]] BlendMode11 blendModeFor(const BlendConfig11& cfg,
                                       AttributeId a) noexcept;
// Blend one cell. Endpoints are exact: mix<=0 returns a verbatim (even
// NaN); mix>=1 with Ltp/Average returns b verbatim. Otherwise a NaN side
// falls back to the driven side (both NaN -> NaN), so layering a sparse
// effect over a base never erases the base where the effect is undriven.
[[nodiscard]] double blendValue11(double a, double b, BlendMode11 mode,
                                  double mix, bool clamp01) noexcept;

// Cooked blender: per-column modes resolved once, then apply() is a tight
// allocation-free loop. in/out spans are [fixtures x attributes]; `out`
// may alias `a` (element-wise) but must not alias `b` partially.
struct BlenderResult11;
class Blender11 {
public:
    Blender11() = default;
    [[nodiscard]] bool valid() const noexcept { return !attrs_.empty(); }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept {
        return attrs_;
    }
    [[nodiscard]] const BlendConfig11& config() const noexcept { return cfg_; }
    void apply(std::span<const double> a, std::span<const double> b,
               std::span<double> out) const noexcept;  // uses cfg_.mix
    // Crossfade: mix = fadeWeight11(cfg_.curve, t). Zero allocations.
    void applyCrossfade(std::span<const double> a,
                        std::span<const double> b, double t,
                        std::span<double> out) const noexcept;
private:
    friend BlenderResult11 cookBlender(std::span<const AttributeId> attributes,
                                       const BlendConfig11& cfg);
    BlendConfig11 cfg_;
    std::vector<AttributeId> attrs_;
    std::vector<BlendMode11> modes_;  // per column
};
struct BlenderResult11 {
    bool ok = false;
    std::vector<Issue> issues;
    Blender11 blender;
};
[[nodiscard]] BlenderResult11 cookBlender(
    std::span<const AttributeId> attributes, const BlendConfig11& cfg);

struct BlendResult11 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};
// Blend bake b over bake a (same fixture count / attributes / fps required;
// mismatches are errors, never silently resampled). b may be time-shifted
// by offsetFrames (positive = b starts later; frames of a outside b's span
// pass through unchanged) and optionally looped to cover a's full length.
[[nodiscard]] BlendResult11 blendBakes(const fx9::BakedShow9& a,
                                       const fx9::BakedShow9& b,
                                       const BlendConfig11& cfg,
                                       int offsetFrames = 0,
                                       bool loopB = false);
// Overlap crossfade a -> b over fadeFrames (clamped to the shorter bake):
// output length = a.frames + b.frames - fadeFrames; during the overlap the
// weight follows cfg.curve and the mode is cfg.mode (per-attribute too).
[[nodiscard]] BlendResult11 crossfadeBakes(const fx9::BakedShow9& a,
                                           const fx9::BakedShow9& b,
                                           int fadeFrames,
                                           const BlendConfig11& cfg = {});

struct BakeLayer11 {
    std::string name = "Layer";
    fx9::BakedShow9 baked;
    BlendConfig11 blend;      // how this layer composites over those below
    int offsetFrames = 0;
    bool loop = false;
    bool enabled = true;
};
// Composite a layer stack bottom-first. The first enabled layer is the
// base (its shape defines the output); later layers blend over it. A layer
// whose shape mismatches the base is skipped with an issue (the rest of
// the stack still composites) — one bad layer must not black out the show.
[[nodiscard]] BlendResult11 compositeLayers(
    std::span<const BakeLayer11> layers);

// Original blend presets (generic console practice, no copied data).
[[nodiscard]] std::vector<std::pair<std::string, BlendConfig11>>
factoryBlendPresets();
[[nodiscard]] bool blendPresetByName(std::string_view name,
                                     BlendConfig11& out);

// ---------------------------------------------------------- timeline surgery
// All surgery returns an empty bake (fixtureCount 0) on invalid input and
// recomputes the content hash. Frame ranges are clamped, never wrapped,
// except loopBake which is explicitly cyclic.
[[nodiscard]] fx9::BakedShow9 trimBake(const fx9::BakedShow9& baked,
                                       int startFrame, int frameCount);
[[nodiscard]] fx9::BakedShow9 trimBakeSec(const fx9::BakedShow9& baked,
                                          double startSec, double durSec);
// Concatenate same-shape bakes end to end; empty/mismatched entries are
// skipped (result empty only if nothing usable was given).
[[nodiscard]] fx9::BakedShow9 concatBakes(
    std::span<const fx9::BakedShow9> bakes);
enum class InsertMode11 { InsertShift, Overwrite };
// InsertShift: base grows, tail moves later. Overwrite: insert replaces
// base frames from atFrame, extending (NaN-padded gap) past the end.
[[nodiscard]] fx9::BakedShow9 insertBake(const fx9::BakedShow9& base,
                                         const fx9::BakedShow9& insert,
                                         int atFrame, InsertMode11 mode);
// Split at a frame: { [0,at), [at,end) }; either side may be empty.
[[nodiscard]] std::pair<fx9::BakedShow9, fx9::BakedShow9> splitBake(
    const fx9::BakedShow9& baked, int atFrame);
// Repeat the bake `repeats` times in total (>=1). With seamCrossfadeFrames
// > 0 each join overlaps by that many frames (smooth LTP), shortening the
// result accordingly — a loop that does not visibly jump.
[[nodiscard]] fx9::BakedShow9 loopBake(const fx9::BakedShow9& baked,
                                       int repeats,
                                       int seamCrossfadeFrames = 0);
// Hold one frame for durationFrames (a freeze / still look).
[[nodiscard]] fx9::BakedShow9 freezeFrame(const fx9::BakedShow9& baked,
                                          int frame, int durationFrames);

struct TimeWarpPoint11 {
    double inSec = 0, outSec = 0;
    bool operator==(const TimeWarpPoint11&) const = default;
};
// Piecewise-linear time warp: output time maps back through the points
// (both axes must be strictly increasing; first point should be 0,0 —
// output before/after the point range holds the nearest edge frame).
// Continuous attributes interpolate linearly, discrete ones hold.
[[nodiscard]] std::vector<Issue> validateWarp(
    std::span<const TimeWarpPoint11> points);
[[nodiscard]] fx9::BakedShow9 warpBake(
    const fx9::BakedShow9& baked,
    std::span<const TimeWarpPoint11> points);
// Resample to a new frame rate (same duration, linear/hold as above).
[[nodiscard]] fx9::BakedShow9 resampleBake(const fx9::BakedShow9& baked,
                                           double newFps);

// --------------------------------------------------------- markers/segments
enum class MarkerKind11 { Onset, SceneCut, Peak, Valley, Beat, Manual };
[[nodiscard]] std::string_view markerKindName(MarkerKind11 k) noexcept;
[[nodiscard]] bool markerKindFromName(std::string_view name,
                                      MarkerKind11& out) noexcept;
struct Marker11 {
    double timeSec = 0;
    int frame = 0;
    MarkerKind11 kind = MarkerKind11::Manual;
    double strength = 0;      // 0..1 (delta magnitude / prominence)
    std::string label;
    bool operator==(const Marker11&) const = default;
};
struct MarkerConfig11 {
    double onsetThreshold = 0.12;    // mean |cell delta| to call an onset
    double sceneCutThreshold = 0.45; // >= this is a scene cut, not onset
    double minGapSec = 0.25;         // strongest marker wins inside a gap
    bool includePeaks = true;        // local maxima/minima of mean dimmer
    double peakProminence = 0.15;    // min rise/fall around a peak/valley
    int maxMarkers = 4096;
    bool operator==(const MarkerConfig11&) const = default;
};
// Detect onsets/scene cuts (frame-to-frame mean absolute delta over driven
// cells) and peaks/valleys of the mean-dimmer curve. Deterministic:
// onsets/scene cuts outrank peaks/valleys inside the min-gap
// window, strongest-first within each family, then
// returned in time order. Frame 0 is never an onset (nothing precedes it).
[[nodiscard]] std::vector<Marker11> detectMarkers(
    const fx9::BakedShow9& baked, const MarkerConfig11& cfg = {});
// Snap markers to a tempo grid (bpm, offsetSec, subdivisions per beat).
// Markers landing on the same grid step + kind merge (strongest kept,
// label of the strongest). bpm<=0 returns the input sorted, unchanged.
[[nodiscard]] std::vector<Marker11> quantizeMarkers(
    std::span<const Marker11> markers, double bpm, double offsetSec = 0,
    int subdiv = 1, double fps = 30.0);
// Beat/bar grid markers for a duration; labels "1.1", "1.2", ... "2.1".
[[nodiscard]] std::vector<Marker11> beatGridMarkers(
    double durationSec, double bpm, double offsetSec = 0,
    int beatsPerBar = 4, double fps = 30.0);

enum class SegmentKind11 { Blackout, Low, Static, Build, Peak, Drop, Dynamic };
[[nodiscard]] std::string_view segmentKindName(SegmentKind11 k) noexcept;
struct Segment11 {
    int startFrame = 0, endFrame = 0;  // [start, end)
    double startSec = 0, endSec = 0;
    double meanDimmer = 0, peakDimmer = 0;
    double meanDelta = 0;              // mean |cell delta| inside segment
    double trend = 0;                  // 2nd-half minus 1st-half mean dimmer
    double dominantHueDeg = -1;        // -1 = no colour driven
    double meanSaturation = 0;
    SegmentKind11 kind = SegmentKind11::Static;
    std::string label;
    [[nodiscard]] double durationSec() const noexcept {
        return endSec - startSec;
    }
};
// Segment a bake at marker frames (markers outside (0,frames) ignored,
// duplicates merged). With no usable markers the whole bake is one
// segment. Classification: Blackout (peak<0.02), Low (mean<0.15),
// Build/Drop (|trend|>=0.2), Peak (mean>=0.7), Dynamic (meanDelta>=0.08),
// else Static — checked in that order.
[[nodiscard]] std::vector<Segment11> segmentBake(
    const fx9::BakedShow9& baked, std::span<const Marker11> markers);
// Merge segments shorter than minDurSec into their predecessor (the first
// segment absorbs a short successor instead); statistics are recomputed
// only in the sense of frame-weighted means — call segmentBake again with
// the merged boundaries for exact colour stats.
[[nodiscard]] std::vector<Segment11> mergeShortSegments(
    std::span<const Segment11> segments, double minDurSec, double fps);

// ------------------------------------------------------------------- colour
struct Hsv11 { double h = 0, s = 0, v = 0; };  // h degrees [0,360)
[[nodiscard]] Hsv11 rgbToHsv11(double r, double g, double b) noexcept;
[[nodiscard]] std::array<double, 3> hsvToRgb11(double h, double s,
                                               double v) noexcept;
struct PaletteEntry11 {
    double r = 0, g = 0, b = 0;   // weighted centroid colour, 0..1
    double hueDeg = -1;
    double weight = 0;             // fraction of total colour weight
    long long cells = 0;           // driven RGB cells in this bucket
};
// Weighted palette: driven RGB cells (scaled by dimmer when a dimmer
// column exists, near-black cells skipped) are bucketed into a
// binsPerChannel^3 histogram; the top maxColors buckets by weight are
// returned with their true weighted centroids, heaviest first.
[[nodiscard]] std::vector<PaletteEntry11> extractPalette(
    const fx9::BakedShow9& baked, int maxColors = 8, int binsPerChannel = 4);
// Normalised hue histogram (bins over 360 deg), weighted by
// saturation*value*dimmer so greys/whites do not vote. All-zero when the
// bake drives no saturated colour.
[[nodiscard]] std::vector<double> hueHistogram(const fx9::BakedShow9& baked,
                                               int bins = 12);
struct ColourStats11 {
    bool hasColour = false;
    double meanSaturation = 0, meanValue = 0;
    double colourfulFraction = 0;  // cells with s>0.25 and v>0.1
    double dominantHueDeg = -1;
    double hueSpreadDeg = 0;       // circular std-dev of hue, degrees
    long long colourCells = 0;
};
[[nodiscard]] ColourStats11 colourStats(const fx9::BakedShow9& baked);
// Scale RGB saturation around each cell's luminance (factor 0 = grey,
// 1 = unchanged, >1 = punchier, clamped). NaN cells stay NaN; a cell
// with only some RGB channels driven is left untouched.
[[nodiscard]] fx9::BakedShow9 saturateBake(const fx9::BakedShow9& baked,
                                           double factor);
// Blend every driven RGB cell toward a tint colour by strength 0..1.
[[nodiscard]] fx9::BakedShow9 tintBake(const fx9::BakedShow9& baked,
                                       double r, double g, double b,
                                       double strength);

// ----------------------------------------------------------------- dynamics
struct FrameEnergy11 {
    double meanDimmer = 0, peakDimmer = 0, rms = 0;
    double activeFraction = 0;   // fixtures with dimmer > 0.05
    double deltaFromPrev = 0;    // mean |cell delta| vs previous frame
};
[[nodiscard]] std::vector<FrameEnergy11> frameEnergies(
    const fx9::BakedShow9& baked);
struct Dynamics11 {
    double meanDimmer = 0, peakDimmer = 0, rms = 0;
    double crestFactor = 0;      // peak / rms (0 when silent)
    double dynamicRangeDb = 0;   // 20*log10(p95/p05 of frame mean dimmer)
    double quietFraction = 0;    // frames with mean dimmer < 0.05
    double loudFraction = 0;     // frames with mean dimmer > 0.8
    double meanDelta = 0, maxDelta = 0;
    int busiestFrame = -1, quietestFrame = -1;  // by delta / mean dimmer
    [[nodiscard]] std::string summary() const;
};
[[nodiscard]] Dynamics11 analyseDynamics(const fx9::BakedShow9& baked);
// Linear-interpolated percentile of a copy-sorted sample; q in [0,1],
// empty input -> 0.
[[nodiscard]] double percentile11(std::span<const double> values,
                                  double q);

// ------------------------------------------------- simplify / encode / keys
// Quantise every driven cell to `bits` resolution (1..16): values snap to
// k/(2^bits-1). NaN preserved, out-of-range clamped first.
[[nodiscard]] fx9::BakedShow9 quantizeBake(const fx9::BakedShow9& baked,
                                           int bits);
struct SimplifyResult11 {
    fx9::BakedShow9 baked;
    long long cellsChanged = 0, totalCells = 0;
    double maxError = 0, meanError = 0;  // vs original, driven cells
    [[nodiscard]] double changedFraction() const noexcept {
        return totalCells ? double(cellsChanged) / double(totalCells) : 0;
    }
};
// Deadband simplification: per cell, hold the last kept value until the
// true value moves more than `deadband` away (NaN transitions always
// kept). The result is a staircase approximation with bounded error
// (maxError <= deadband for cells that stay driven) that delta-encodes
// far smaller. deadband<=0 returns the bake unchanged.
[[nodiscard]] SimplifyResult11 simplifyBake(const fx9::BakedShow9& baked,
                                            double deadband);
// Greedy keyframe selection: first and last frames always; a new key is
// taken when any cell has moved more than `tolerance` from the last key
// (NaN<->value counts as a full move).
[[nodiscard]] std::vector<int> selectKeyframes(const fx9::BakedShow9& baked,
                                               double tolerance);
// Rebuild a full bake from keyframes by linear interpolation between keys
// (discrete attributes hold the earlier key; NaN endpoints propagate as
// "not driven" only when both keys are NaN, else the driven value holds).
[[nodiscard]] fx9::BakedShow9 reconstructFromKeyframes(
    const fx9::BakedShow9& baked, std::span<const int> keyframes);

// Lossless-at-quantisation delta codec: cells are quantised to `bits`,
// the first frame stored as absolute codes, later frames as code deltas;
// kNaNCode marks not-driven. encodedSizeBytes() is the exact size of the
// zigzag-varint stream plus a fixed 32-byte header estimate.
inline constexpr std::int32_t kNaNCode11 = INT32_MIN;
struct EncodedBake11 {
    int fixtureCount = 0;
    std::vector<AttributeId> attributes;
    double fps = 30.0;
    int frameCount = 0;
    int bits = 8;
    std::vector<std::int32_t> codes;  // frameCount x fixtures x attrs
    [[nodiscard]] std::size_t encodedSizeBytes() const;
    [[nodiscard]] std::size_t rawSizeBytes() const noexcept {
        return codes.size() * sizeof(double) + 32;
    }
    [[nodiscard]] double compressionRatio() const {
        const auto e = encodedSizeBytes();
        return e ? double(rawSizeBytes()) / double(e) : 0;
    }
};
[[nodiscard]] EncodedBake11 encodeDelta(const fx9::BakedShow9& baked,
                                        int bits = 8);
// Decode back to a bake (values at quantisation resolution). Empty bake
// when the encoded form is inconsistent.
[[nodiscard]] fx9::BakedShow9 decodeDelta(const EncodedBake11& encoded);

// -------------------------------------------------------------- text / AI
// Stable line-based interchange; parsers are atomic (output untouched on
// error) and report the first problem in `error` when given.
[[nodiscard]] std::string blendConfigToText(const BlendConfig11& cfg);
[[nodiscard]] bool blendConfigFromText(std::string_view text,
                                       BlendConfig11& out,
                                       std::string* error = nullptr);
[[nodiscard]] std::string markersToText(std::span<const Marker11> markers);
[[nodiscard]] bool markersFromText(std::string_view text,
                                   std::vector<Marker11>& out,
                                   std::string* error = nullptr);
[[nodiscard]] std::string warpToText(
    std::span<const TimeWarpPoint11> points);
[[nodiscard]] bool warpFromText(std::string_view text,
                                std::vector<TimeWarpPoint11>& out,
                                std::string* error = nullptr);

// Deterministic, offline AI hooks. Suggestions are candidates; applying
// one is the caller's validated, undoable edit.
struct BlendSuggestion11 {
    BlendConfig11 config;
    std::string presetName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] BlendSuggestion11 suggestBlend(
    std::string_view intent, double bpm, double energy,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainBlend(const BlendConfig11& cfg);
[[nodiscard]] std::string explainDynamics(const Dynamics11& d);
[[nodiscard]] std::string explainSegments(
    std::span<const Segment11> segments);
[[nodiscard]] std::string explainPalette(
    std::span<const PaletteEntry11> palette);

} // namespace lumen::fx11
