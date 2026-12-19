#pragma once
// LUMEN fx4 — phaser forms, MATricks selection transforms, recipe lines,
// effect rate/size masters. Model layer only (demo-safe: pure computation,
// no output of any kind). Builds on fx2 (Phaser / CompiledPhaser /
// PresetPool); fx4 never duplicates fx2 evaluation.
//
//  * Forms — parametric movement / dimmer / colour shapes (circle,
//    figure-eight, lissajous, polygon, spiral, chase, rainbow, ...)
//    sampled to points or instantiated as an fx2::Phaser, plus custom
//    point forms with arc-length resampling, morphing and transforms.
//  * MATricks — grid selection transforms (blocks / groups / wings /
//    interleave / shuffle / invert / shift / transpose per axis) that
//    assign each fixture a phase + delay, reorder selections, and feed
//    fx2 explicit-phase distribution.
//  * Recipe lines — cue recipes: ordered lines referencing a phaser
//    preset, a form, or static values, targeted at a group / fixture
//    list, shaped by MATricks, fade/delay, blend, priority, opacity and
//    rate/size masters. cook() resolves references once; the cooked
//    recipe then evaluates allocation-free.
//  * Rate/size masters — assignable fader masters (curves, smoothing,
//    tap tempo, half/double, pause, BPM link, global masters, snapshots)
//    resolved live at evaluation time so faders never re-cook.
//
// Performance contract: CookedRecipe::evaluate()/evaluateAtPhase() perform
// ZERO heap allocations. Budget: 1000 fixtures x 4 attributes x 4 recipe
// lines < 4 ms/frame (kPerfBudgetMs1000, benchmarked in tests/fx4).
#include "lumen/fx2/phaser.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::fx4 {

using fx2::AttributeId;
using fx2::BlendMode;
using fx2::Issue;
namespace attr = fx2::attr;

// ------------------------------------------------------------------- forms
enum class FormKind {
    // 2D movement forms (attributeX / attributeY, default Pan/Tilt)
    Circle, FigureEight, Lissajous, Triangle, Square, Diamond, Polygon,
    LineSweep, Diagonal, Spiral, Bounce, Arc, Star, RandomWalk,
    // 1D attribute forms (attributeX, low..high)
    SineWave, Chase, StrobePulse, Twinkle, Bump,
    // Colour forms (Red/Green/Blue tracks or steps)
    Rainbow, TwoColor, ColorChase,
    Custom // points supplied by the caller (see CustomForm)
};
[[nodiscard]] std::string_view formName(FormKind k) noexcept;
[[nodiscard]] bool formFromName(std::string_view name, FormKind& out) noexcept;
[[nodiscard]] bool isMovementForm(FormKind k) noexcept;
[[nodiscard]] bool isColorForm(FormKind k) noexcept;

struct FormParams {
    double centerX = 0.5, centerY = 0.5; // 0..1 attribute space
    double sizeX = 0.3, sizeY = 0.3;     // half-extent 0..0.5 (movement)
    double low = 0.0, high = 1.0;        // 1D / colour range
    double rotationDeg = 0.0;            // movement forms, around centre
    int direction = 1;                   // +1 / -1 traversal
    double phaseY = 0.25;                // Lissajous Y phase (cycles)
    double ratioY = 2.0;                 // Lissajous Y cycles per X cycle
    int sides = 5;                       // Polygon / Star points
    double innerRatio = 0.45;            // Star inner radius fraction
    double width = 0.25;                 // Chase/Strobe/Bump duty 0..1
    std::uint32_t seed = 1;              // RandomWalk / Twinkle
    int points = 32;                     // steps when instantiating movement
    AttributeId attributeX = attr::Pan;
    AttributeId attributeY = attr::Tilt;
    std::array<double, 3> colorA{1.0, 0.0, 0.0}; // TwoColor / ColorChase
    std::array<double, 3> colorB{0.0, 0.0, 1.0};
    std::array<double, 3> colorC{0.0, 1.0, 0.0};
};
[[nodiscard]] std::vector<Issue> validate(const FormParams& p, FormKind k);

// Sample a movement form at cycle phase (wraps). Returns attribute-space
// (x,y) in 0..1 (clamped). Non-movement kinds return (1D value, centerY).
[[nodiscard]] std::pair<double, double> sampleForm(FormKind k, const FormParams& p,
                                                   double phase01) noexcept;
// Sample a 1D form (low..high). Movement kinds return the X component.
[[nodiscard]] double sampleForm1D(FormKind k, const FormParams& p, double phase01) noexcept;
// Sample a colour form as RGB in low..high. Non-colour kinds: grey = 1D.
[[nodiscard]] std::array<double, 3> sampleFormColor(FormKind k, const FormParams& p,
                                                    double phase01) noexcept;

// Instantiate as an fx2 phaser: movement -> steps (transition 1, smooth
// polyline), 1D/colour -> waveform tracks (ColorChase -> steps).
// Distribution/mask/blend/speed stay at fx2 defaults for the caller.
[[nodiscard]] fx2::Phaser instantiateForm(FormKind k, const FormParams& p,
                                          std::string name = {});

// User-drawn form: ordered points in attribute space, open or closed.
struct CustomForm {
    std::string name = "Custom";
    std::vector<std::pair<double, double>> points; // 0..1
    bool closed = true;
    [[nodiscard]] bool valid() const noexcept { return points.size() >= 2; }
    [[nodiscard]] double length() const noexcept; // polyline arc length
    // Even arc-length resampling (closed forms wrap, open forms pin ends).
    [[nodiscard]] CustomForm resampled(int count) const;
    [[nodiscard]] std::pair<double, double> sample(double phase01) const noexcept;
    [[nodiscard]] fx2::Phaser instantiate(const FormParams& p) const;
};
// Morph two custom forms (both resampled to `points`, then lerped).
[[nodiscard]] CustomForm morphForms(const CustomForm& a, const CustomForm& b,
                                    double t, int points = 32);
// Rotate/scale/translate/mirror a custom form around its centroid.
[[nodiscard]] CustomForm transformForm(const CustomForm& f, double rotationDeg,
                                       double scaleX, double scaleY,
                                       double dx, double dy, bool mirrorX, bool mirrorY);

struct FormEntry {
    FormKind kind = FormKind::Circle;
    std::string name;
    std::string category; // "Movement" / "Dimmer" / "Colour"
    std::vector<std::string> tags;
    FormParams defaults;
};
class FormLibrary {
public:
    static FormLibrary factory(); // original starter catalogue
    void add(FormEntry e) { entries_.push_back(std::move(e)); }
    [[nodiscard]] std::span<const FormEntry> all() const noexcept { return entries_; }
    [[nodiscard]] const FormEntry* find(std::string_view name) const noexcept;
    [[nodiscard]] std::vector<const FormEntry*> search(std::string_view query) const;
    [[nodiscard]] std::vector<const FormEntry*> byCategory(std::string_view cat) const;
private:
    std::vector<FormEntry> entries_;
};

// ---------------------------------------------------------------- MATricks
// Per-axis selection transform. Pipeline (documented, deterministic):
//   selection index -> grid (x,y,z) -> interleave stride -> shuffle ->
//   transpose XY -> invert -> shift (wrap) -> blocks (fixtures in a block
//   share phase) -> groups (phase pattern repeats every `group` blocks)
//   -> wings (fold around centre) -> phase/delay window per axis.
enum class AxisCombine { Sum, Max, Average };
struct Matricks {
    std::string name = "MATricks";
    std::array<int, 3> block{1, 1, 1};   // fixtures per block, per axis (>=1)
    std::array<int, 3> group{0, 0, 0};   // blocks per repeating group (0 = off)
    std::array<int, 3> wings{0, 0, 0};   // 0 off, 1 fold once, n fold n times
    std::array<bool, 3> invert{false, false, false};
    std::array<int, 3> shift{0, 0, 0};   // grid shift, wraps
    bool transposeXY = false;
    int interleave = 0;                  // stride in selection order (0/1 off)
    bool shuffle = false;
    std::uint32_t shuffleSeed = 1;
    double innerSpread = 0.0;            // phase spread inside a block 0..1
    std::array<double, 3> phaseFrom{0.0, 0.0, 0.0}; // cycles per axis
    std::array<double, 3> phaseTo{1.0, 0.0, 0.0};
    std::array<double, 3> delayFrom{0.0, 0.0, 0.0}; // seconds per axis
    std::array<double, 3> delayTo{0.0, 0.0, 0.0};
    AxisCombine combine = AxisCombine::Sum;
    [[nodiscard]] bool isIdentity() const noexcept;
};
[[nodiscard]] std::vector<Issue> validate(const Matricks& m);

struct GridLayout {
    int columns = 0; // 0 = single row (all fixtures along X)
    // Explicit grid coordinates per fixture (x,y,z); overrides columns.
    std::vector<std::array<int, 3>> coords;
    [[nodiscard]] std::array<int, 3> dims(std::size_t count) const noexcept;
};

struct Assignment {
    std::size_t fixtureIndex = 0; // index into the selection
    double phase = 0.0;           // cycles (may exceed 1; wrap at use)
    double delaySec = 0.0;
    std::array<int, 3> grid{0, 0, 0};  // transformed grid position
    std::array<int, 3> blockId{0, 0, 0};
    std::array<int, 3> groupId{0, 0, 0};
    int wing = 0;                      // -1 left / 0 centre / +1 right (X)
};
[[nodiscard]] std::vector<Assignment> computeAssignments(std::size_t count,
                                                         const GridLayout& layout,
                                                         const Matricks& m);
// Fixture ids sorted by (phase, delay, selection order) — programmer order.
[[nodiscard]] std::vector<int> phaseOrder(std::span<const int> fixtureIds,
                                          const GridLayout& layout, const Matricks& m);
// Stamp assignments onto fx2 contexts (explicitPhase) and return the
// matching explicit distribution. Contexts keep id/index/count/coords.
fx2::Distribution applyToContexts(std::span<fx2::FixtureCtx> ctx,
                                  const GridLayout& layout, const Matricks& m);

[[nodiscard]] std::string toText(const Matricks& m);
[[nodiscard]] bool fromText(std::string_view text, Matricks& out, std::string* error = nullptr);

class MatricksPool {
public:
    int store(Matricks m, bool overwriteSameName = true);
    [[nodiscard]] const Matricks* recall(int id) const noexcept;
    [[nodiscard]] const Matricks* recallByName(std::string_view name) const noexcept;
    bool remove(int id);
    [[nodiscard]] std::size_t size() const noexcept { return items_.size(); }
    [[nodiscard]] std::vector<const Matricks*> search(std::string_view query) const;
    static MatricksPool factory();
private:
    std::vector<std::pair<int, Matricks>> items_;
    int nextId_ = 1;
};

// ------------------------------------------------------------ rate/size masters
enum class FaderCurve { Linear, Square, Log, SCurve };
// Fader position 0..1 -> multiplier 0..2 (centre 0.5 == 1.0), curved.
[[nodiscard]] double faderToMultiplier(double pos01, FaderCurve curve) noexcept;
[[nodiscard]] double multiplierToFader(double mult, FaderCurve curve) noexcept;

struct RateMaster {
    int id = 0;
    std::string name;
    double value = 1.0;       // current multiplier (smoothed)
    double target = 1.0;      // fader target multiplier 0..4
    bool paused = false;
    double bpm = 0.0;         // >0: rate = bpm / referenceBpm
    double referenceBpm = 120.0;
    FaderCurve curve = FaderCurve::Linear;
    double smoothingSec = 0.0; // 0 = instant
    fx2::TapTempo tap;
    void applyTap(double nowSec) noexcept; // tap -> bpm link
    [[nodiscard]] double effective() const noexcept; // paused -> 0
};
struct SizeMaster {
    int id = 0;
    std::string name;
    double value = 1.0;  // current size multiplier (smoothed)
    double target = 1.0; // 0..2
    bool paused = false; // paused size master holds swing at 0
    FaderCurve curve = FaderCurve::Linear;
    double smoothingSec = 0.0;
    [[nodiscard]] double effective() const noexcept { return paused ? 0.0 : value; }
};

struct MasterSnapshot {
    std::vector<std::pair<int, double>> rateTargets;
    std::vector<std::pair<int, double>> sizeTargets;
    double globalRate = 1.0, globalSize = 1.0;
};

class MasterBank {
public:
    int addRate(std::string name);   // returns id
    int addSize(std::string name);
    bool removeRate(int id);
    bool removeSize(int id);
    [[nodiscard]] RateMaster* rate(int id) noexcept;
    [[nodiscard]] const RateMaster* rate(int id) const noexcept;
    [[nodiscard]] SizeMaster* size(int id) noexcept;
    [[nodiscard]] const SizeMaster* size(int id) const noexcept;
    [[nodiscard]] std::span<const RateMaster> rates() const noexcept { return rates_; }
    [[nodiscard]] std::span<const SizeMaster> sizes() const noexcept { return sizes_; }

    void setRateTarget(int id, double mult, bool instant = false) noexcept;
    void setSizeTarget(int id, double mult, bool instant = false) noexcept;
    void setRateFader(int id, double pos01, bool instant = false) noexcept;
    void setSizeFader(int id, double pos01, bool instant = false) noexcept;
    bool halfRate(int id) noexcept;   // target /= 2
    bool doubleRate(int id) noexcept; // target *= 2 (clamped)
    bool togglePauseRate(int id) noexcept;
    bool togglePauseSize(int id) noexcept;
    bool tapRate(int id, double nowSec) noexcept;
    void resetAll(bool instant = false) noexcept; // every master + globals -> 1

    double globalRate = 1.0, globalRateTarget = 1.0;
    double globalSize = 1.0, globalSizeTarget = 1.0;
    double globalSmoothingSec = 0.0;
    bool globalPaused = false; // freezes every rate

    void tick(double dtSec) noexcept; // smoothing toward targets
    // Resolve an assignment: line value x master (id<0 = none) x global.
    [[nodiscard]] double effectiveRate(double lineRate, int masterId) const noexcept;
    [[nodiscard]] double effectiveSize(double lineSize, int masterId) const noexcept;

    [[nodiscard]] MasterSnapshot snapshot() const;
    void applySnapshot(const MasterSnapshot& s, bool instant = false) noexcept;
    [[nodiscard]] std::vector<Issue> validate() const;
    [[nodiscard]] std::string toText() const;
    bool fromText(std::string_view text, std::string* error = nullptr); // untouched on error
private:
    std::vector<RateMaster> rates_;
    std::vector<SizeMaster> sizes_;
    int nextRateId_ = 1, nextSizeId_ = 1;
};

// ------------------------------------------------------------------- recipes
enum class LineKind { PhaserPreset, Form, StaticValues };
struct RecipeLine {
    int id = 0;
    std::string name;
    LineKind kind = LineKind::Form;
    std::string refName;              // preset name (PhaserPreset) / form name (Form)
    FormKind form = FormKind::Circle; // Form lines (refName empty = use this)
    FormParams formParams;
    std::vector<fx2::StepValue> values; // StaticValues lines
    std::vector<int> fixtureIds;        // explicit target (wins over group)
    std::string groupName;              // resolved via CookContext::groups
    GridLayout layout;
    Matricks matricks;
    bool useMatricks = false;
    double fadeSec = 0.0, delaySec = 0.0;   // line gain envelope on activate
    double fadeOutSec = 0.0;                // on deactivate (0 = fadeSec)
    double rate = 1.0, size = 1.0;          // per-line multipliers
    int rateMasterId = -1, sizeMasterId = -1;
    BlendMode blend = BlendMode::Replace;
    int priority = 0;                       // higher cooks/evaluates later
    double opacity = 1.0;                   // 0..1 mix toward line result
    bool enabled = true;
    bool solo = false;                      // any solo -> only solo lines run
};

struct Recipe {
    std::string name = "Recipe";
    std::vector<RecipeLine> lines;
    int addLine(RecipeLine line);           // assigns id if 0, returns id
    bool removeLine(int id);
    bool moveLine(int id, int delta);       // reorder within stack order
    int duplicateLine(int id);              // new id, -1 if missing
    [[nodiscard]] RecipeLine* find(int id) noexcept;
    [[nodiscard]] const RecipeLine* find(int id) const noexcept;
    void setAllEnabled(bool on) noexcept;
    void clearSolo() noexcept;
};
[[nodiscard]] std::vector<Issue> validate(const Recipe& r);

class RecipeHistory {
public:
    void push(Recipe state);
    [[nodiscard]] bool undo(Recipe& current);
    [[nodiscard]] bool redo(Recipe& current);
    [[nodiscard]] bool canUndo() const noexcept { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return !redo_.empty(); }
    std::size_t capacity = 64;
private:
    std::vector<Recipe> undo_, redo_;
};

[[nodiscard]] std::string toText(const Recipe& r);
[[nodiscard]] bool fromText(std::string_view text, Recipe& out, std::string* error = nullptr);

struct CookContext {
    const fx2::PresetPool* presets = nullptr;      // PhaserPreset refs
    const FormLibrary* forms = nullptr;            // Form refs by name
    std::map<std::string, std::vector<int>> groups; // group name -> fixture ids
    std::vector<int> universe; // global fixture order; empty = union of lines
    bool strict = false;       // strict: any error fails the whole cook
};
struct CookResult; // below (owns the cooked recipe)

inline constexpr double kPerfBudgetMs1000 = 4.0; // 1000 fx x 4 attrs x 4 lines

// A cooked recipe: references resolved, phasers compiled, scatter maps and
// scratch buffers preallocated. evaluate*() is allocation-free.
class CookedRecipe {
public:
    CookedRecipe() = default;
    [[nodiscard]] bool valid() const noexcept { return !lines_.empty() || !attrs_.empty(); }
    [[nodiscard]] std::span<const int> fixtureIds() const noexcept { return fixtureIds_; }
    [[nodiscard]] std::span<const AttributeId> attributes() const noexcept { return attrs_; }
    [[nodiscard]] std::size_t lineCount() const noexcept { return lines_.size(); }
    [[nodiscard]] double lineGain(std::size_t i) const noexcept; // fade envelope 0..1
    [[nodiscard]] double linePhase(std::size_t i) const noexcept;

    void activate() noexcept;   // start fade/delay envelopes, keep phases
    void deactivate() noexcept; // fade out
    void restartPhases() noexcept;
    void syncPhases(double phase = 0.0) noexcept;

    // Stateful playback: advance line clocks by dtSec * hz * effectiveRate,
    // envelopes by dtSec, masters ticked by the caller. base/out are
    // row-major [fixtureIds x attributes]. Zero allocations.
    void evaluate(std::span<const double> base, std::span<double> out,
                  double dtSec, double hz, const MasterBank* masters = nullptr) noexcept;
    // Deterministic preview: line phase = cyclePhase * effectiveRate,
    // envelopes fully open. Zero allocations, no state change.
    void evaluateAtPhase(std::span<const double> base, std::span<double> out,
                         double cyclePhase, const MasterBank* masters = nullptr) const noexcept;
private:
    friend CookResult cook(const Recipe& r, const CookContext& ctx);
    struct CookedLine {
        fx2::CompiledPhaser compiled;
        std::vector<fx2::FixtureCtx> ctx;      // line-local selection
        fx2::SelectionBounds bounds;
        std::vector<std::size_t> scatter;      // global fixture row per ctx
        std::vector<std::size_t> attrMap;      // global attr col per line attr
        std::vector<double> delays;            // per-fixture MATricks delay (s)
        double rate = 1.0, size = 1.0, opacity = 1.0;
        double fadeSec = 0.0, delaySec = 0.0, fadeOutSec = 0.0;
        int rateMasterId = -1, sizeMasterId = -1;
        double phase = 0.0, gain = 0.0, releaseFactor = 1.0;
    };
    std::vector<int> fixtureIds_;
    std::vector<AttributeId> attrs_;
    std::vector<CookedLine> lines_;
    mutable std::vector<double> scratchBase_, scratchOut_; // max line rows x attrs
    double elapsed_ = 0.0;
    bool active_ = false, releasing_ = false;
    double releaseFrom_ = 1.0, releaseElapsed_ = 0.0;
    void render(std::span<const double> base, std::span<double> out,
                const MasterBank* masters, bool preview, double cyclePhase) const noexcept;
};
struct CookResult {
    bool ok = false;
    std::vector<Issue> issues; // errors = skipped lines (or failed strict cook)
    CookedRecipe cooked;
};
// Resolve + compile. Non-strict: bad lines are skipped with an error issue,
// good lines still cook. Solo lines suppress non-solo lines at cook time.
[[nodiscard]] CookResult cook(const Recipe& r, const CookContext& ctx);

// ------------------------------------------------------------------ AI hooks
// Deterministic, offline, rule-based. Suggestions are candidates only;
// applying one is the caller's validated, undoable edit.
struct FormSuggestion {
    FormKind kind = FormKind::Circle;
    FormParams params;
    Matricks matricks;
    double confidence = 0.0;
    std::string rationale;
};
[[nodiscard]] FormSuggestion suggestForm(std::string_view intent, double energy01,
                                         double bpm, std::size_t fixtureCount,
                                         const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explain(const Recipe& r);
[[nodiscard]] std::string explain(const Matricks& m);
// Render `samples` phases of a cooked recipe; per-attribute stats (+ raw
// frames if sized samples*fixtures*attrs). False if not cooked / bad sizes.
bool preview(const CookedRecipe& cooked, std::span<const double> base, int samples,
             std::vector<fx2::AttrStats>& stats, std::span<double> frames = {});

} // namespace lumen::fx4
