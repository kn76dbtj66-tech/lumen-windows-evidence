#pragma once
// LUMEN fx12 — signal-processing & resynthesis layer (depth 12).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx2..fx7 GENERATE, fx8 PERFORMS, fx9 PROVES, fx10 MOVES/FIXES,
// fx11 COMPOSES/UNDERSTANDS. fx12 treats a proven bake as a multichannel
// signal and PROCESSES / RESYNTHESISES it:
//   * Temporal filters — moving-average, EMA, median, one-pole and RBJ
//     biquad (low/high/notch), asymmetric attack/release envelope and
//     slew limiting, as a cooked stateful streaming processor (live,
//     allocation-free per frame) and as an offline bake filter with an
//     optional zero-phase (forward-backward) pass.
//   * Dynamics processing — gate / expander / compressor / limiter with
//     soft knee and attack/release gain smoothing, peak/RMS normalise,
//     per-attribute gain+offset, DC removal and linear detrending.
//   * Cleanup — NaN-gap filling (hold / linear / Catmull-Rom cubic /
//     zero, bounded gap length, edge policy), median despiking and
//     stuck-cell detection, all with exact change accounting.
//   * Spectral analysis & resynthesis — Hann-windowed DFT of an
//     attribute's mean series, Goertzel single-bin probe, dominant
//     frequency, spectral centroid, band energies, autocorrelation
//     tempo estimation, and per-cell harmonic resynthesis (DC + top-K
//     sinusoids) with measured reconstruction error.
//   * Alignment & similarity — normalised cross-correlation lag search,
//     lag alignment of two bakes, and band-constrained DTW distance/path
//     between attribute series (shows at different tempi still compare).
//   * Envelope & texture — envelope extraction, envelope transfer /
//     sidechain ducking between bakes, deterministic seeded humanise
//     (per-fixture gain + integer time shift) and TPDF dither, fixture
//     downmix (block average/max/min/median) and spatial upmix.
// Everything is deterministic and NaN-aware: NaN means "not driven".
// Filters pass NaN through and freeze their state on undriven cells, so
// a sparse layer is never smeared into driven values; the first driven
// sample primes filter state (no startup ramp from zero). Discrete
// attributes (gobo / colour wheel / strobe, fx10 classification) bypass
// filtering unless explicitly included — a gobo slot is never averaged.
//
// Performance contract: StreamingFilter12::processFrame() performs ZERO
// heap allocations. Budgets: 1000 fixtures x 8 attributes < 1 ms/frame
// (kPerfBudgetFilterMs1000); DFT + tempo of an 1800-frame series
// < 100 ms (kPerfBudgetSpectrumMs). Both benchmarked in tests/fx12.
#include "lumen/fx11/fx11.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx12 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx10 = lumen::fx10;
namespace fx11 = lumen::fx11;

inline constexpr double kPerfBudgetFilterMs1000 = 1.0;   // 1000 fx x 8 attrs
inline constexpr double kPerfBudgetSpectrumMs = 100.0;   // 1800-frame series
inline constexpr int kMaxFilterWindow = 1024;
inline constexpr int kMaxResynthFrames = 8192;
inline constexpr int kMaxDtwCells = 4000000;  // series-length product cap

// ---------------------------------------------------------- temporal filters
enum class FilterKind12 { None, MovingAverage, Ema, Median, OnePoleLow,
                          OnePoleHigh, BiquadLow, BiquadHigh, BiquadNotch,
                          AttackRelease, SlewLimit };
[[nodiscard]] std::string_view filterKindName(FilterKind12 k) noexcept;
[[nodiscard]] bool filterKindFromName(std::string_view name,
                                      FilterKind12& out) noexcept;

struct FilterConfig12 {
    FilterKind12 kind = FilterKind12::Ema;
    double fps = 30.0;            // sample rate the coefficients assume
    int window = 5;               // MovingAverage / Median length (frames)
    double alpha = 0.25;          // EMA coefficient 0..1 (1 = passthrough)
    double cutoffHz = 2.0;        // one-pole / biquad cutoff (or notch centre)
    double q = 0.7071;            // biquad Q
    double attackSec = 0.02;      // AttackRelease: rise time constant
    double releaseSec = 0.25;     // AttackRelease: fall time constant
    double maxRisePerSec = 4.0;   // SlewLimit upward slope cap
    double maxFallPerSec = 4.0;   // SlewLimit downward slope cap
    bool clamp01 = true;          // clamp filtered cells into [0,1]
    bool includeDiscrete = false; // filter gobo/wheel/strobe too (rare)
    // Attributes to filter; empty = every (non-discrete) attribute.
    std::vector<AttributeId> attributes;
    bool operator==(const FilterConfig12&) const = default;
};
[[nodiscard]] std::vector<Issue> validateFilterConfig(
    const FilterConfig12& cfg);
// One-pole coefficient for a cutoff: alpha = 1 - exp(-2*pi*fc/fps),
// clamped to [0,1]; fc<=0 -> 0, fc>=fps/2 -> 1.
[[nodiscard]] double alphaForCutoff12(double cutoffHz, double fps) noexcept;
// Nominal group delay of the config, in frames (0 for None / passthrough
// kinds; (window-1)/2 for symmetric FIR kinds; (1-alpha)/alpha for EMA).
[[nodiscard]] double filterLatencyFrames(const FilterConfig12& cfg) noexcept;

// Cooked stateful filter bank: one independent filter per cell
// (fixtures x attributes). processFrame() is allocation-free; `out` may
// alias `in`. NaN input -> NaN output, state frozen. reset() re-primes
// on the next driven sample of each cell.
struct FilterResult12;
class StreamingFilter12 {
public:
    StreamingFilter12() = default;
    [[nodiscard]] bool valid() const noexcept { return !attrs_.empty(); }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept {
        return attrs_;
    }
    [[nodiscard]] const FilterConfig12& config() const noexcept { return cfg_; }
    [[nodiscard]] int fixtureCount() const noexcept { return fixtures_; }
    [[nodiscard]] long long framesProcessed() const noexcept { return frames_; }
    void reset() noexcept;
    void processFrame(std::span<const double> in,
                      std::span<double> out) noexcept;
private:
    friend FilterResult12 cookFilter(int fixtureCount,
                                     std::span<const AttributeId> attributes,
                                     const FilterConfig12& cfg);
    FilterConfig12 cfg_;
    std::vector<AttributeId> attrs_;
    std::vector<char> active_;       // per column: filter or passthrough
    int fixtures_ = 0;
    long long frames_ = 0;
    // Per-cell state (fixtures x attrs). Meaning depends on kind:
    //  EMA/one-pole/attack-release/slew: s0 = last output.
    //  Biquad: s0,s1 = x[n-1],x[n-2]; s2,s3 = y[n-1],y[n-2].
    //  MovingAverage/Median: ring_ holds window samples per cell.
    std::vector<double> s0_, s1_, s2_, s3_;
    std::vector<char> primed_;
    std::vector<double> ring_;       // cells x window (FIR kinds only)
    std::vector<int> ringPos_, ringCount_;
    std::vector<double> scratch_;    // median sort buffer (window)
    // Cooked coefficients.
    double alpha_ = 1, alphaAtk_ = 1, alphaRel_ = 1;
    double b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0;
};
struct FilterResult12 {
    bool ok = false;
    std::vector<Issue> issues;
    StreamingFilter12 filter;
};
[[nodiscard]] FilterResult12 cookFilter(
    int fixtureCount, std::span<const AttributeId> attributes,
    const FilterConfig12& cfg);

// Offline whole-bake filtering. The bake's fps wins over cfg.fps.
// zeroPhase runs forward then backward (fresh state each way), cancelling
// group delay for the symmetric/IIR kinds; it doubles the effective
// order. Invalid config / empty bake -> empty bake.
[[nodiscard]] fx9::BakedShow9 filterBake(const fx9::BakedShow9& baked,
                                         const FilterConfig12& cfg,
                                         bool zeroPhase = false);
// Original filter presets (generic console practice, no copied data).
[[nodiscard]] std::vector<std::pair<std::string, FilterConfig12>>
factoryFilterPresets();
[[nodiscard]] bool filterPresetByName(std::string_view name,
                                      FilterConfig12& out);

// ------------------------------------------------------- dynamics processing
enum class DynamicsKind12 { Gate, Expander, Compressor, Limiter };
[[nodiscard]] std::string_view dynamicsKindName(DynamicsKind12 k) noexcept;
[[nodiscard]] bool dynamicsKindFromName(std::string_view name,
                                        DynamicsKind12& out) noexcept;
struct DynamicsConfig12 {
    DynamicsKind12 kind = DynamicsKind12::Compressor;
    AttributeId attribute = attr::Dimmer;  // channel the gain applies to
    double threshold = 0.7;    // level where processing starts, 0..1
    double ratio = 4.0;        // comp/limiter >1; expander/gate slope >1
    double knee = 0.1;         // soft-knee width around threshold (0=hard)
    double attackSec = 0.01;   // gain-reduction attack time constant
    double releaseSec = 0.2;   // gain-reduction release time constant
    double makeup = 1.0;       // post gain (linear)
    double ceiling = 1.0;      // limiter hard ceiling, 0..1
    double floorGain = 0.0;    // gate/expander minimum gain, 0..1
    bool linkFixtures = true;  // one detector (frame max) vs per-fixture
    bool operator==(const DynamicsConfig12&) const = default;
};
[[nodiscard]] std::vector<Issue> validateDynamicsConfig(
    const DynamicsConfig12& cfg);
// Static gain curve: output level for a steady input level (no ballistics,
// no makeup). Monotonic non-decreasing; identity below a compressor's
// knee, slope 1/ratio above it; gate reaches floorGain far below.
[[nodiscard]] double dynamicsCurve12(const DynamicsConfig12& cfg,
                                     double level) noexcept;
struct DynamicsResult12 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
    double maxGainReductionDb = 0;   // deepest reduction applied (>=0)
    double meanGainReductionDb = 0;  // over frames with any reduction
    double peakBefore = 0, peakAfter = 0;
    long long cellsChanged = 0;
};
// Apply dynamics to one attribute of a bake. The detector follows the
// (linked: frame-max / unlinked: per-fixture) level with attack/release
// ballistics on the gain; NaN cells stay NaN and never feed the detector.
[[nodiscard]] DynamicsResult12 processDynamics(
    const fx9::BakedShow9& baked, const DynamicsConfig12& cfg);
[[nodiscard]] std::vector<std::pair<std::string, DynamicsConfig12>>
factoryDynamicsPresets();
[[nodiscard]] bool dynamicsPresetByName(std::string_view name,
                                        DynamicsConfig12& out);

enum class NormaliseMode12 { Peak, Rms };
struct NormaliseResult12 {
    fx9::BakedShow9 baked;
    double gainApplied = 1.0;
    double levelBefore = 0;   // peak or RMS that was normalised
};
// Scale one attribute so its peak (or RMS over driven cells) hits
// `target`. Silent / absent attribute -> unchanged, gain 1. Values are
// NOT clamped (normalising up may exceed 1; clamp downstream if wanted).
[[nodiscard]] NormaliseResult12 normaliseBake(const fx9::BakedShow9& baked,
                                              AttributeId attribute,
                                              double target,
                                              NormaliseMode12 mode);
// Per-attribute affine map value*gain+offset (clamped to [0,1] when
// clamp01); attributes not listed pass through, NaN preserved.
[[nodiscard]] fx9::BakedShow9 gainOffsetBake(
    const fx9::BakedShow9& baked,
    std::span<const std::pair<AttributeId, std::pair<double, double>>> maps,
    bool clamp01 = true);
// Subtract each cell's temporal mean (over driven frames); NaN preserved.
// A constant cell becomes exactly 0 where driven.
[[nodiscard]] fx9::BakedShow9 removeDcBake(const fx9::BakedShow9& baked);
// Subtract each cell's least-squares linear trend; NaN preserved.
[[nodiscard]] fx9::BakedShow9 detrendBake(const fx9::BakedShow9& baked);

// ------------------------------------------------------------------- cleanup
enum class GapFill12 { Hold, Linear, Cubic, Zero };
[[nodiscard]] std::string_view gapFillName(GapFill12 m) noexcept;
[[nodiscard]] bool gapFillFromName(std::string_view name, GapFill12& out) noexcept;
struct GapFillConfig12 {
    GapFill12 mode = GapFill12::Linear;
    int maxGapFrames = 0;    // 0 = fill gaps of any length
    bool fillEdges = true;   // leading/trailing gaps hold nearest driven
    bool operator==(const GapFillConfig12&) const = default;
};
struct CleanupResult12 {
    fx9::BakedShow9 baked;
    long long cellsChanged = 0, totalCells = 0;
    long long gapsFilled = 0, gapsSkipped = 0;  // fillGaps accounting
    double maxChange = 0;
};
// Fill NaN runs per cell. Linear/Catmull-Rom interpolate between the
// driven neighbours (cubic uses the next driven sample each side for
// tangents, clamped to the neighbours' range — no overshoot past them
// by more than the tangent allows, then clamped to [0,1]... see README);
// Hold repeats the previous driven value; Zero writes 0. Gaps longer
// than maxGapFrames (when >0) are left NaN and counted as skipped.
[[nodiscard]] CleanupResult12 fillGaps(const fx9::BakedShow9& baked,
                                       const GapFillConfig12& cfg = {});
// Replace samples that deviate from their centred median (window frames,
// odd, >=3) by more than `threshold` with that median. NaN samples are
// ignored by the median and never replaced. Discrete attributes skipped.
[[nodiscard]] CleanupResult12 despikeBake(const fx9::BakedShow9& baked,
                                          int window = 5,
                                          double threshold = 0.35);
struct StuckCell12 {
    int fixture = 0;
    AttributeId attribute = 0;
    int startFrame = 0, lengthFrames = 0;
    double value = 0;
};
// Runs of >= minFrames identical driven values (a frozen channel — often
// a dead fixture or a held look; reported, never auto-fixed).
[[nodiscard]] std::vector<StuckCell12> findStuckCells(
    const fx9::BakedShow9& baked, int minFrames = 90, int maxResults = 256);

// ------------------------------------------------------------------ spectral
// Mean of one attribute across fixtures per frame; frames where no
// fixture drives it yield NaN. Empty when the attribute is absent.
[[nodiscard]] std::vector<double> meanAttrSeries(const fx9::BakedShow9& baked,
                                                 AttributeId attribute);
struct Spectrum12 {
    double fps = 30.0;
    int frames = 0;                    // series length analysed
    std::vector<double> magnitudes;    // bins 0..frames/2, amplitude scale
    double dc = 0;                     // mean level (bin 0 / frames)
    double dominantHz = 0, dominantAmp = 0;  // strongest non-DC bin
    double centroidHz = 0;             // magnitude-weighted mean frequency
    double totalEnergy = 0;            // sum of squared non-DC magnitudes
    [[nodiscard]] double binHz(int bin) const noexcept {
        return frames > 0 ? bin * fps / frames : 0;
    }
    // Fraction of non-DC energy inside [loHz, hiHz); 0 when silent.
    [[nodiscard]] double bandFraction(double loHz, double hiHz) const noexcept;
};
// Hann-windowed DFT (NaN samples treated as the series mean, i.e. no
// contribution after DC removal). Magnitudes are amplitude-scaled: a
// pure sine of amplitude A on a bin centre reads ~A at that bin.
[[nodiscard]] Spectrum12 analyseSpectrum(std::span<const double> series,
                                         double fps);
[[nodiscard]] Spectrum12 analyseBakeSpectrum(const fx9::BakedShow9& baked,
                                             AttributeId attribute);
// Goertzel probe: amplitude/phase of one frequency in a series
// (mean removed, no window). Phase is for cos(w t + phase) at t=0.
struct ToneProbe12 { double amplitude = 0, phaseRad = 0; };
[[nodiscard]] ToneProbe12 probeTone(std::span<const double> series,
                                    double fps, double hz) noexcept;
struct TempoEstimate12 {
    double bpm = 0;          // 0 = no periodicity found
    double periodSec = 0;
    double confidence = 0;   // normalised autocorrelation at the peak 0..1
    double beatPhaseSec = 0; // offset of the first beat peak, [0, period)
};
// Autocorrelation tempo of a series over [minBpm, maxBpm]; the strongest
// normalised autocorrelation lag wins, with parabolic refinement.
// Octave guard: a lag at half the winner with >= 90% of its correlation
// is preferred (double-time shows read at the musical tempo... see
// README for the exact rule). Flat/silent series -> bpm 0.
[[nodiscard]] TempoEstimate12 estimateTempo(std::span<const double> series,
                                            double fps, double minBpm = 40,
                                            double maxBpm = 240);
[[nodiscard]] TempoEstimate12 estimateBakeTempo(const fx9::BakedShow9& baked,
                                                AttributeId attribute = attr::Dimmer,
                                                double minBpm = 40,
                                                double maxBpm = 240);

struct ResynthResult12 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
    double maxError = 0, meanError = 0;  // vs original driven cells
    int harmonicsUsed = 0;               // max tones kept for any cell
};
// Harmonic resynthesis: each cell is rebuilt from its DC term plus its
// `harmonics` strongest DFT sinusoids (full-length DFT, no window, so a
// periodic cell reconstructs near-exactly). NaN pattern is preserved
// exactly (undriven stays undriven; driven values come from the model
// fitted on driven samples with gaps mean-filled). Discrete attributes
// pass through untouched. Bakes over kMaxResynthFrames are refused.
[[nodiscard]] ResynthResult12 resynthesizeBake(const fx9::BakedShow9& baked,
                                               int harmonics);

// ------------------------------------------------------- alignment/similarity
struct LagResult12 {
    int lagFrames = 0;      // b delayed by this many frames vs a
    double correlation = 0; // normalised cross-correlation at that lag
    bool found = false;
};
// Normalised cross-correlation lag search between two series (mean
// removed, NaN treated as mean). Positive lag = b happens later.
[[nodiscard]] LagResult12 findLag(std::span<const double> a,
                                  std::span<const double> b,
                                  int maxLagFrames);
// Shift a bake by `lagFrames` (positive = later; vacated frames NaN,
// overflow trimmed; length unchanged). Negative shifts earlier.
[[nodiscard]] fx9::BakedShow9 shiftBake12(const fx9::BakedShow9& baked,
                                          int lagFrames);
// Align b onto a by their mean-attribute lag (same shape required for
// the attribute series; bakes may differ in fixtures/attributes).
struct AlignResult12 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 aligned;  // b shifted by -lag
    LagResult12 lag;
};
[[nodiscard]] AlignResult12 alignBakes(const fx9::BakedShow9& a,
                                       const fx9::BakedShow9& b,
                                       AttributeId attribute = attr::Dimmer,
                                       int maxLagFrames = 300);

struct DtwResult12 {
    bool ok = false;
    double distance = 0;                 // mean per-step |a-b| along path
    double similarity = 0;               // 1/(1+distance), 0..1
    std::vector<std::pair<int, int>> path;  // (indexA, indexB) monotone
};
// Band-constrained DTW (Sakoe-Chiba radius = bandFrames; <0 = full).
// Cost is |a-b| with NaN treated as 0 after mean removal of each series.
// Refused (ok=false) when the DP table would exceed kMaxDtwCells.
[[nodiscard]] DtwResult12 dtwSeries(std::span<const double> a,
                                    std::span<const double> b,
                                    int bandFrames = -1);

// ---------------------------------------------------------- envelope/texture
// Attack/release envelope of an attribute's per-frame max (peak) or mean.
[[nodiscard]] std::vector<double> extractEnvelope(
    const fx9::BakedShow9& baked, AttributeId attribute = attr::Dimmer,
    double attackSec = 0.01, double releaseSec = 0.25, bool usePeak = true);
enum class EnvelopeMode12 { Multiply, Duck, Additive };
[[nodiscard]] std::string_view envelopeModeName(EnvelopeMode12 m) noexcept;
[[nodiscard]] bool envelopeModeFromName(std::string_view name,
                                        EnvelopeMode12& out) noexcept;
// Impose an envelope (one value per frame, resampled by hold if shorter,
// truncated if longer) on an attribute: Multiply scales by
// (1-depth)+depth*env; Duck scales by 1-depth*env (sidechain);
// Additive adds depth*(env-0.5). Result clamped to [0,1], NaN preserved.
[[nodiscard]] fx9::BakedShow9 applyEnvelope(const fx9::BakedShow9& baked,
                                            std::span<const double> envelope,
                                            AttributeId attribute,
                                            EnvelopeMode12 mode,
                                            double depth = 1.0);
// Sidechain: duck `target` wherever `source`'s envelope exceeds
// threshold (gain = 1 - depth * smoothstep above threshold).
[[nodiscard]] fx9::BakedShow9 sidechainDuck(const fx9::BakedShow9& target,
                                            const fx9::BakedShow9& source,
                                            double threshold = 0.6,
                                            double depth = 0.8,
                                            AttributeId attribute = attr::Dimmer);

struct HumanizeConfig12 {
    std::uint64_t seed = 1;
    double gainJitter = 0.05;   // per-fixture gain 1 +/- this (uniform)
    int maxShiftFrames = 2;     // per-fixture integer shift in [-n, +n]
    double noiseAmount = 0.0;   // per-cell uniform noise +/- this
    bool operator==(const HumanizeConfig12&) const = default;
};
// Deterministic seeded humanise (splitmix64): same seed + same bake =
// same result. Shifts hold edge frames; discrete attributes get the
// shift but no gain/noise. Result clamped to [0,1], NaN preserved
// (shifted NaN pattern moves with the fixture).
[[nodiscard]] fx9::BakedShow9 humanizeBake(const fx9::BakedShow9& baked,
                                           const HumanizeConfig12& cfg = {});
// TPDF-dithered quantisation to `bits`: adds triangular noise of one
// LSB peak-to-peak before snapping, breaking up banding in slow fades.
// Seeded and deterministic; NaN preserved; discrete attributes snapped
// without dither.
[[nodiscard]] fx9::BakedShow9 ditherQuantizeBake(const fx9::BakedShow9& baked,
                                                 int bits = 8,
                                                 std::uint64_t seed = 1);

enum class DownmixMode12 { Average, Max, Min, Median };
[[nodiscard]] std::string_view downmixModeName(DownmixMode12 m) noexcept;
[[nodiscard]] bool downmixModeFromName(std::string_view name,
                                       DownmixMode12& out) noexcept;
// Combine consecutive fixture blocks into one fixture each (last block
// may be short). NaN cells are skipped; an all-NaN block stays NaN.
// Discrete attributes always take the block's first driven value.
[[nodiscard]] fx9::BakedShow9 downmixFixtures(const fx9::BakedShow9& baked,
                                              int blockSize,
                                              DownmixMode12 mode);
// Expand to `targetFixtures` by linear interpolation across the fixture
// axis (ends anchored); discrete attributes take the nearest source.
// NaN neighbours fall back to the driven side.
[[nodiscard]] fx9::BakedShow9 upmixFixtures(const fx9::BakedShow9& baked,
                                            int targetFixtures);

// -------------------------------------------------------------- text / AI
// Stable line-based interchange; parsers are atomic (output untouched on
// error) and report the first problem in `error` when given.
[[nodiscard]] std::string filterConfigToText(const FilterConfig12& cfg);
[[nodiscard]] bool filterConfigFromText(std::string_view text,
                                        FilterConfig12& out,
                                        std::string* error = nullptr);
[[nodiscard]] std::string dynamicsConfigToText(const DynamicsConfig12& cfg);
[[nodiscard]] bool dynamicsConfigFromText(std::string_view text,
                                          DynamicsConfig12& out,
                                          std::string* error = nullptr);
[[nodiscard]] std::string humanizeConfigToText(const HumanizeConfig12& cfg);
[[nodiscard]] bool humanizeConfigFromText(std::string_view text,
                                          HumanizeConfig12& out,
                                          std::string* error = nullptr);

// Deterministic, offline AI hooks. Suggestions are candidates; applying
// one is the caller's validated, undoable edit.
struct FilterSuggestion12 {
    FilterConfig12 config;
    std::string presetName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] FilterSuggestion12 suggestFilter(
    std::string_view intent, double bpm, double energy,
    const fx2::TeachLog* teach = nullptr);
struct DynamicsSuggestion12 {
    DynamicsConfig12 config;
    std::string presetName;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] DynamicsSuggestion12 suggestDynamics(
    std::string_view intent, double bpm, double energy,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainFilter(const FilterConfig12& cfg);
[[nodiscard]] std::string explainDynamics12(const DynamicsConfig12& cfg);
[[nodiscard]] std::string explainSpectrum(const Spectrum12& s);
[[nodiscard]] std::string explainTempo(const TempoEstimate12& t);

} // namespace lumen::fx12
