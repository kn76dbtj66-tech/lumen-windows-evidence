#pragma once
// LUMEN fx2 — deep phaser / effects engine (model layer, demo-safe: pure
// computation, no output of any kind).
//
// Two authoring models, one evaluation path:
//  * Steps mode   — multi-step attribute phaser: each step holds target
//                   values for any attributes; entering a step interpolates
//                   from the previous step over `transition` (fraction of
//                   the step) shaped by accel/decel or a custom curve.
//  * Waveform mode— classic tracks: per attribute low..high driven by a
//                   waveform (built-in or user-edited curve).
//
// Around that: phase distribution (selection / wings / blocks / groups /
// shuffle / stage coordinates / pixel grid), masks (fixture, attribute,
// base-value gate, phase window), blend modes, relative vs absolute
// values, speed masters + tap tempo, a preset pool with text
// import/export, undo history, validation, and AI hooks
// (suggest / preview / apply-as-undoable-intent / teach / explain).
//
// Performance contract: compile() flattens a Phaser into SoA arrays;
// CompiledPhaser::evaluateBatch() then performs ZERO heap allocations and
// no string/map work. Budget: 1000 fixtures x 4 attributes < 2 ms/frame
// (see kPerfBudgetMs1000; benchmarked in tests/fx2).
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fx2 {

// ---------------------------------------------------------------- attributes
using AttributeId = std::uint16_t;
namespace attr {
inline constexpr AttributeId Dimmer = 0, Pan = 1, Tilt = 2, Red = 3, Green = 4,
                             Blue = 5, White = 6, Amber = 7, Uv = 8, Zoom = 9,
                             Focus = 10, Iris = 11, Frost = 12, Strobe = 13,
                             Gobo = 14, ColorWheel = 15, Cto = 16, CustomBase = 1000;
} // namespace attr
[[nodiscard]] std::string_view attributeName(AttributeId id) noexcept;

// ------------------------------------------------------------------ waveform
enum class WaveKind { Sine, Triangle, SawUp, SawDown, Square, Pulse, Noise, Custom };
enum class Interp { Linear, Smooth, Step, Bezier };

struct CurvePoint {
    double x = 0.0;           // phase 0..1
    double y = 0.0;           // value 0..1
    Interp interp = Interp::Linear; // segment from this point to the next
    double cx1 = 0.33, cy1 = 0.0, cx2 = 0.66, cy2 = 1.0; // Bezier handles (segment-local 0..1)
};

// Waveform-editor model: ordered control points with per-segment
// interpolation. Editing operations keep points sorted and clamped.
class WaveformCurve {
public:
    [[nodiscard]] const std::vector<CurvePoint>& points() const noexcept { return points_; }
    void setPoints(std::vector<CurvePoint> pts);            // sorts + clamps
    std::size_t addPoint(double x, double y, Interp interp = Interp::Linear);
    bool movePoint(std::size_t i, double x, double y);      // re-sorts, returns false if OOB
    bool removePoint(std::size_t i);                        // keeps at least 2 points
    bool setInterp(std::size_t i, Interp interp);
    bool setHandles(std::size_t i, double cx1, double cy1, double cx2, double cy2);
    void clear() { points_.clear(); }
    [[nodiscard]] bool valid() const noexcept { return points_.size() >= 2; }
    [[nodiscard]] double sample(double phase01) const noexcept; // wraps, 0..1
    static WaveformCurve preset(WaveKind kind, int resolution = 17);

private:
    std::vector<CurvePoint> points_;
};

struct Waveform {
    WaveKind kind = WaveKind::Sine;
    double width = 0.5;    // Pulse/Square duty; others: active fraction of cycle
    double attack = 0.0;   // 0..1 shaping exponent on the rising half
    double decay = 0.0;    // 0..1 shaping exponent on the falling half
    bool invert = false;
    bool mirror = false;   // play second half backwards
    std::uint32_t seed = 1; // Noise determinism
    WaveformCurve curve;    // used when kind == Custom
    [[nodiscard]] double sample(double phase01) const noexcept; // 0..1
};

// Accel/decel transition shaping: t in 0..1 -> shaped 0..1 (monotonic).
[[nodiscard]] double shapeTransition(double t, double accel, double decel) noexcept;
[[nodiscard]] double wrapPhase(double p) noexcept;

// ------------------------------------------------------------- distribution
enum class DistributionMode {
    Selection,   // index / (count-1)
    Wings,       // mirrored around centre (0 at edges -> 1 centre -> 0)
    Blocks,      // phase per block of `blockSize` fixtures
    Groups,      // phase per group of `groupSize`, spread inside group scaled
    Shuffle,     // deterministic pseudo-random per index (seeded)
    CoordinateX, CoordinateY, CoordinateZ,
    Radial,      // distance from stage centre
    Angular,     // angle around stage centre
    PixelRow, PixelColumn, PixelDiagonal,
    Explicit     // FixtureCtx::explicitPhase
};

struct FixtureCtx {
    int fixtureId = 0;
    std::size_t index = 0;   // position in selection
    std::size_t count = 1;   // selection size
    double x = 0, y = 0, z = 0; // stage metres
    int pixelRow = 0, pixelCol = 0, pixelRows = 1, pixelCols = 1;
    double explicitPhase = 0.0;
};

// Precomputed selection bounds (compute once, reuse every frame).
struct SelectionBounds {
    double minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;
    double centreX = 0, centreY = 0, maxRadius = 0;
    static SelectionBounds compute(std::span<const FixtureCtx> fixtures) noexcept;
};

struct Distribution {
    DistributionMode mode = DistributionMode::Selection;
    double spread = 1.0;    // cycles spread across the selection (may be >1, <0)
    double offset = 0.0;    // cycles
    double from = 0.0, to = 1.0; // normalized window the spread maps through
    bool reverse = false;
    int blockSize = 2;
    int groupSize = 4;
    double groupInnerSpread = 0.0; // Groups: extra spread inside a group
    std::uint32_t seed = 1;        // Shuffle
    [[nodiscard]] double normalizedFor(const FixtureCtx& c, const SelectionBounds& b) const noexcept;
    [[nodiscard]] double phaseFor(const FixtureCtx& c, const SelectionBounds& b) const noexcept;
};

// --------------------------------------------------------------------- masks
enum class FixtureMaskMode { All, Odd, Even, EveryN, FirstN, LastN, Range, ExplicitIds };
struct Mask {
    FixtureMaskMode fixtures = FixtureMaskMode::All;
    int everyN = 2, everyOffset = 0;
    int rangeBegin = 0, rangeEnd = -1;      // Range: selection indices [begin,end]
    std::vector<int> explicitIds;           // ExplicitIds: fixture ids (sorted on compile)
    bool allAttributes = true;
    std::vector<AttributeId> attributes;    // when !allAttributes: allow-list
    bool valueGate = false;                 // apply only if base in [gateMin,gateMax]
    double gateMin = 0.0, gateMax = 1.0;
    bool phaseWindow = false;               // apply only inside phase window (wraps)
    double phaseBegin = 0.0, phaseEnd = 1.0;
    [[nodiscard]] bool fixturePasses(const FixtureCtx& c) const noexcept;
    [[nodiscard]] bool attributePasses(AttributeId a) const noexcept;
    [[nodiscard]] bool phasePasses(double phase01) const noexcept;
};

// -------------------------------------------------------------------- phaser
enum class PhaserMode { Steps, Waveform };
enum class BlendMode { Replace, Add, Multiply, Htp, Ltp, Min, Subtract, Screen };
enum class ValueMode { Absolute, Relative, RelativePercent };

struct StepValue { AttributeId attribute = attr::Dimmer; double value = 0.0; };
struct PhaserStep {
    double width = 1.0;       // relative weight within the cycle (>0)
    double transition = 0.5;  // fraction of this step spent fading in (0..1)
    double accel = 0.0, decel = 0.0; // 0..1 transition shaping
    bool useCurve = false;    // shape transition with `curve` instead
    WaveformCurve curve;
    std::vector<StepValue> values; // attributes absent here hold previous value
    [[nodiscard]] const StepValue* find(AttributeId a) const noexcept;
};
struct AttributeTrack {
    AttributeId attribute = attr::Dimmer;
    double low = 0.0, high = 1.0;
    Waveform wave;
    double phaseShift = 0.0; // cycles, relative to fixture phase
};

struct Phaser {
    std::string name = "Phaser";
    PhaserMode mode = PhaserMode::Steps;
    std::vector<PhaserStep> steps;
    std::vector<AttributeTrack> tracks;
    Distribution distribution;
    Mask mask;
    BlendMode blend = BlendMode::Replace;
    ValueMode valueMode = ValueMode::Absolute;
    double speedHz = 1.0;        // used when speedMasterId < 0 and beatsPerCycle <= 0
    double beatsPerCycle = 0.0;  // >0: speed follows BPM (master or fallbackBpm)
    double fallbackBpm = 120.0;
    int speedMasterId = -1;
    double rate = 1.0;           // multiplier on resolved speed (may be negative)
    bool reverse = false;
    double size = 1.0;           // amplitude/size master 0.. (scales swing)
    double phaseOffset = 0.0;    // cycles
    bool running = true;
    [[nodiscard]] std::vector<AttributeId> attributeList() const; // union, sorted
};

// ---------------------------------------------------------------- validation
struct Issue { bool error = false; std::string message; };
[[nodiscard]] std::vector<Issue> validate(const Phaser& p);
[[nodiscard]] bool hasErrors(const std::vector<Issue>& issues) noexcept;

// ------------------------------------------------------------- speed / clock
class TapTempo {
public:
    void tap(double nowSec) noexcept;
    void reset() noexcept { taps_ = 0; }
    [[nodiscard]] double bpm() const noexcept;      // 0 until >=2 taps
    [[nodiscard]] std::size_t tapCount() const noexcept { return taps_; }
    double timeoutSec = 2.0;                        // gap that restarts tapping
private:
    std::array<double, 9> times_{};
    std::size_t taps_ = 0;
};

struct SpeedMaster {
    int id = 0;
    std::string name;
    double bpm = 120.0;
    double multiplier = 1.0;  // fader: 0..2 typical
    bool paused = false;
    TapTempo tap;
    void applyTap(double nowSec) noexcept; // tap -> bpm (if enough taps)
    [[nodiscard]] double effectiveBpm() const noexcept { return paused ? 0.0 : bpm * multiplier; }
};

// Resolve a phaser's cycle frequency. masters may be empty.
[[nodiscard]] double resolveHz(const Phaser& p, std::span<const SpeedMaster> masters) noexcept;

class PhaserClock {
public:
    double phase = 0.0; // cycles, wrapped 0..1
    void advance(double dtSec, double hz) noexcept;
    void restart(double atPhase = 0.0) noexcept { phase = wrapPhase(atPhase); }
    void syncTo(const PhaserClock& other) noexcept { phase = other.phase; }
    [[nodiscard]] static double phaseAtTime(double tSec, double hz, double offset = 0.0) noexcept;
};

// --------------------------------------------------------- compiled evaluate
inline constexpr double kPerfBudgetMs1000 = 2.0; // 1000 fixtures x 4 attrs / frame

class CompiledPhaser {
public:
    CompiledPhaser() = default;
    static CompiledPhaser compile(const Phaser& p); // allocation happens here, once
    [[nodiscard]] bool valid() const noexcept { return !attrs_.empty(); }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept { return attrs_; }
    [[nodiscard]] std::size_t attributeCount() const noexcept { return attrs_.size(); }

    // base/out are row-major [fixtures x attributes()]. Masked fixtures /
    // attributes copy base through. cyclePhase in cycles (any real).
    // sizeScale multiplies the phaser size (size master fader).
    // ZERO heap allocations.
    void evaluateBatch(std::span<const FixtureCtx> fixtures, const SelectionBounds& bounds,
                       std::span<const double> base, std::span<double> out,
                       double cyclePhase, double sizeScale = 1.0) const noexcept;
    // Single fixture; base/out sized attributeCount().
    void evaluateOne(const FixtureCtx& c, const SelectionBounds& bounds,
                     std::span<const double> base, std::span<double> out,
                     double cyclePhase, double sizeScale = 1.0) const noexcept;

private:
    PhaserMode mode_ = PhaserMode::Steps;
    BlendMode blend_ = BlendMode::Replace;
    ValueMode valueMode_ = ValueMode::Absolute;
    Distribution dist_{};
    Mask mask_{};               // explicitIds sorted at compile
    double size_ = 1.0, phaseOffset_ = 0.0;
    bool running_ = true;
    std::vector<AttributeId> attrs_;
    std::vector<double> mid_;   // per-attr swing centre (size scaling pivot)
    std::vector<char> attrPass_; // per-attr mask result
    // Steps SoA
    std::vector<double> stepStart_;  // cumulative normalized start, size steps+1
    std::vector<double> stepValues_; // [steps x attrs], hold-filled
    std::vector<double> stepTrans_, stepAccel_, stepDecel_;
    std::vector<WaveformCurve> stepCurves_;
    std::vector<char> stepUseCurve_;
    // Waveform SoA
    std::vector<AttributeTrack> tracks_; // one per attr (missing -> low==high==mid)
    std::vector<char> trackPresent_;
};

// Convenience one-shot (compiles each call; hot paths use CompiledPhaser).
[[nodiscard]] std::vector<double> evaluate(const Phaser& p, std::span<const FixtureCtx> fixtures,
                                           std::span<const double> base, double cyclePhase);

// ------------------------------------------------------------- serialization
// Stable line-based text format (import/export, preset files, clipboard).
[[nodiscard]] std::string toText(const Phaser& p);
[[nodiscard]] bool fromText(std::string_view text, Phaser& out, std::string* error = nullptr);

// --------------------------------------------------------------- preset pool
struct Preset {
    int id = 0;
    std::string name;
    std::vector<std::string> tags;
    Phaser phaser;
};
class PresetPool {
public:
    int store(Preset preset, bool overwriteSameName = true); // returns id
    [[nodiscard]] const Preset* recall(int id) const noexcept;
    [[nodiscard]] const Preset* recallByName(std::string_view name) const noexcept;
    bool remove(int id);
    void clear() { presets_.clear(); }
    [[nodiscard]] std::size_t size() const noexcept { return presets_.size(); }
    [[nodiscard]] std::span<const Preset> all() const noexcept { return presets_; }
    [[nodiscard]] std::vector<const Preset*> search(std::string_view query) const; // name+tags, case-insens.
    [[nodiscard]] std::vector<const Preset*> byTag(std::string_view tag) const;
    [[nodiscard]] std::string exportText() const;
    int importText(std::string_view text, std::string* error = nullptr); // count imported, -1 on error
    static PresetPool factory(); // built-in starter presets (original designs)
private:
    std::vector<Preset> presets_;
    int nextId_ = 1;
};

// ---------------------------------------------------------------- undo stack
class PhaserHistory {
public:
    void push(Phaser state);                    // call before mutating
    [[nodiscard]] bool undo(Phaser& current);
    [[nodiscard]] bool redo(Phaser& current);
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    void clear() { undo_.clear(); redo_.clear(); }
    std::size_t capacity = 64;
private:
    std::vector<Phaser> undo_, redo_;
};

// ------------------------------------------------------------------ AI hooks
// Deterministic, offline, rule-based. AI never mutates directly: suggest()
// returns a candidate, preview() renders stats/frames, applySuggestion()
// validates and swaps through the undo history. Teach feedback biases
// future confidence.
struct AiContext {
    std::string intent;                 // free text, e.g. "slow rainbow wave"
    double bpm = 120.0;
    double energy = 0.5;                // 0..1 musical energy
    std::size_t fixtureCount = 8;
    bool hasCoordinates = false;
    bool hasPixelGrid = false;
    std::vector<AttributeId> attributes; // empty = infer from intent
};
struct Suggestion {
    Phaser phaser;
    double confidence = 0.0; // 0..1
    std::string rationale;
};
class TeachLog {
public:
    void record(bool accepted, bool edited = false) noexcept;
    [[nodiscard]] double bias() const noexcept; // -0.3..+0.3 confidence bias
    [[nodiscard]] int accepted() const noexcept { return accepted_; }
    [[nodiscard]] int rejected() const noexcept { return rejected_; }
private:
    int accepted_ = 0, rejected_ = 0, edited_ = 0;
};
[[nodiscard]] Suggestion suggest(const AiContext& ctx, const TeachLog* teach = nullptr);
[[nodiscard]] std::string explain(const Phaser& p);

struct AttrStats { AttributeId attribute = 0; double min = 0, max = 0, mean = 0; };
// Render `samples` cycle phases over the fixtures; fills stats and, if
// frames is sized samples*fixtures*attrs, the raw frames. False if invalid.
bool preview(const Phaser& p, std::span<const FixtureCtx> fixtures, std::span<const double> base,
             int samples, std::vector<AttrStats>& stats, std::span<double> frames = {});

struct ApplyResult { bool ok = false; std::vector<Issue> issues; };
// Validated, undoable apply. On error `current` is untouched.
ApplyResult applySuggestion(Phaser& current, const Suggestion& s, PhaserHistory& history);

} // namespace lumen::fx2
