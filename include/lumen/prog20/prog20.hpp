#pragma once
// LUMEN prog20 — console programmer depth layer (depth 20).
//
// Five axes, deepened on top of prog19 (gradient book / pattern
// masks / power budget / attribute combine / constraint solver)
// and everything below it (prog18 capability/distribution/
// smoothing/noise/routing, prog17 layers/XY/formula/aiming/
// falloff, prog16 bitmaps/masters/looks/watchdog/gangs, prog15
// wheel/inhibits/phase/A-B/freeze, prog14 16-bit/tracking/
// cells/provenance, prog13 offsets/cue parts/aliases/checks/
// mirrors, prog12 selection/shaping/timing/statistics/tags,
// prog11 home/entry/snapshots/clone/query, prog10 functions/
// merge/recents/timing/profiles, prog9 clipboard/filters/sheet/
// links/locks, prog8 chasers/deps/reference/fade/generative,
// prog7 timecode/macros/interlocks/recorder/merge, prog6 cue
// sheet/remap/calibration/audit/looks, prog5 worlds/transforms/
// knockout/morph/history, prog4 pools/groups/grid, prog3
// encoders/presets/blind/fan, prog2 desk/park/highlight):
//
//  1. Fixture weights: a persistent per-fixture weight book
//     (authored influence, not prog17's positional falloff),
//     weighted statistics, a weighted pull toward a target
//     (heavy fixtures travel furthest) and a weighted balance
//     that reaches a target weighted mean distributing the
//     move in proportion to weight, frozen at the 0..1 rails.
//     Prog19's constraint solver treats every fixture alike;
//     weights say which fixtures should do the work.
//  2. Hysteresis gate: a stateful Schmitt trigger per
//     fixture+attribute — separate on/off thresholds with a
//     dead zone where the previous state holds, so a value
//     hovering at one threshold cannot chatter. Prog5's
//     threshold transform and prog8's conditional gate are
//     stateless; this one remembers. Preview never mutates
//     state; applying advances it.
//  3. Error-diffusion dithering: quantise to N levels while
//     carrying each fixture's rounding error into its
//     neighbours (1-D carry, or Floyd–Steinberg over a column
//     grid, optionally serpentine), so the local average
//     survives at coarse level counts. Prog5/prog12 quantize
//     rounds every value alone and loses the average.
//  4. Anchor interpolation: pin values at chosen fixtures of
//     the ordered selection and interpolate the fixtures
//     between them (linear / smooth / step), holding or
//     slope-extending past the outer anchors. A fan (prog3)
//     knows only its two ends and a gradient (prog19) is a
//     normalised ramp; anchors are pinned to real fixtures
//     at their real positions in the selection.
//  5. Harmonic synthesis: a recipe book of sine partials
//     (order / amplitude / phase) summed over the selection,
//     with base, gain, phase, cycles and reverse. Prog15's
//     waveform is one fixed shape; a harmonic stack authors
//     square-ish, saw-ish or organ-like shapes from partials
//     and reports the raw (pre-clamp) peak so clipping is
//     visible before it is applied.
//
// Self-contained C++20, no AI, demo/virtual values only:
// nothing here transmits anywhere. Desk edits delegate to
// prog19/prog14, so they stay blind-aware, park-aware,
// lock-aware, profile-aware, shaped, provenance-recorded and
// one undo step where they touch programmer values.
// Resolution delegates to prog19 unchanged (the prog7 safety
// interlocks still run last).
#include "lumen/prog19/prog19.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog20 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog19's report unchanged.
struct EditReport20 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;
    std::size_t skippedOther = 0;
    std::size_t removed = 0;
    std::size_t shaped = 0;
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// =========================================================== fixture weights
// Authored per-fixture influence, 0..10. A fixture with no entry
// reads the caller's default weight (1 unless stated); an entry
// of 0 pins the fixture out of weighted moves entirely.
struct WeightEntry {
    FixtureId fixture = 0;
    double weight = 1.0;  // 0..10
    bool operator==(const WeightEntry&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class WeightBook {
public:
    bool set(WeightEntry entry, bool replace = true);
    bool remove(FixtureId fixture);
    std::size_t setRange(const std::vector<FixtureId>& fixtures,
                         double weight);
    void clear() { entries_.clear(); }
    [[nodiscard]] const WeightEntry* find(FixtureId fixture) const;
    [[nodiscard]] double weightOr(FixtureId fixture,
                                  double fallback = 1.0) const;
    [[nodiscard]] std::vector<WeightEntry> list() const;  // by fixture
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    // Sum of weights (default for unlisted) over a fixture list.
    [[nodiscard]] double totalWeight(
        const std::vector<FixtureId>& fixtures,
        double fallback = 1.0) const;
    // Multiply every stored weight by a factor, clamped to 0..10.
    // Returns entries changed. A non-positive/non-finite factor
    // changes nothing.
    std::size_t scaleAll(double factor);
    // Rescale so the heaviest stored weight is exactly 1
    // (no-op when empty or all zero). Returns entries changed.
    std::size_t normaliseToMax();
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<FixtureId, WeightEntry>& all() const {
        return entries_;
    }
    void setAll(std::map<FixtureId, WeightEntry> entries);
private:
    std::map<FixtureId, WeightEntry> entries_;
};

struct WeightedStats {
    std::size_t present = 0;        // fixtures with a value key
    double totalWeight = 0.0;       // weights of present fixtures
    double weightedMean = 0.0;
    double weightedVariance = 0.0;  // population variance
    double minValue = 0.0;
    double maxValue = 0.0;
    std::vector<FixtureId> missing;   // no value key
    std::vector<FixtureId> zeroWeight;  // present but weight 0
    [[nodiscard]] double weightedStdDev() const;
};
WeightedStats weightedStats(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current,
                            const WeightBook& book,
                            double defaultWeight = 1.0);

struct WeightPlan {
    ValueMap values;
    std::vector<FixtureId> missing;
    double beforeMean = 0.0;  // weighted mean before / after
    double afterMean = 0.0;
    bool feasible = false;    // balance: target mean reached
};
// Pull every present value toward `target`: fixture travel is
// amount * (weight / heaviest present weight), so the heaviest
// fixture moves the full amount and a zero-weight fixture does
// not move. amount/target clamped to 0..1.
WeightPlan planWeightedPull(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current,
                            const WeightBook& book, double target,
                            double amount, double defaultWeight = 1.0);
// Reach a target weighted mean, distributing each fixture's
// move in proportion to its weight (delta_i = k * w_i) and
// freezing fixtures at the 0/1 rails, then redistributing.
// Zero-weight fixtures never move; infeasible targets land as
// close as the rails allow and report feasible == false.
WeightPlan planWeightedBalance(const std::vector<FixtureId>& fixtures,
                               const std::string& attribute,
                               const ValueMap& current,
                               const WeightBook& book, double targetMean,
                               double defaultWeight = 1.0);

// ============================================================ hysteresis gate
struct GateSpec {
    double onThreshold = 0.7;   // input >= this turns the gate on
    double offThreshold = 0.3;  // input <= this turns it off
    double onLevel = 1.0;       // output while on
    double offLevel = 0.0;      // output while off
    bool invert = false;        // swap output levels (not state)
    bool operator==(const GateSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// One Schmitt step: between the thresholds the state holds.
bool nextGateState(const GateSpec& spec, bool wasOn, double input);
double gateOutput(const GateSpec& spec, bool on);

struct GateStateEntry {
    FixtureId fixture = 0;
    std::string attribute;
    bool on = false;
    bool operator==(const GateStateEntry&) const = default;
};
class GateStateBook {
public:
    [[nodiscard]] bool isOn(FixtureId fixture,
                            const std::string& attribute) const;
    void set(FixtureId fixture, const std::string& attribute, bool on);
    bool remove(FixtureId fixture, const std::string& attribute);
    std::size_t clearFixture(FixtureId fixture);
    void clear() { states_.clear(); }
    [[nodiscard]] std::vector<GateStateEntry> list() const;
    [[nodiscard]] std::size_t size() const { return states_.size(); }
    [[nodiscard]] std::size_t onCount() const;
    [[nodiscard]] const std::map<std::pair<FixtureId, std::string>, bool>&
    all() const {
        return states_;
    }
    void setAll(std::map<std::pair<FixtureId, std::string>, bool> states);
private:
    std::map<std::pair<FixtureId, std::string>, bool> states_;
};

struct GatePlan {
    ValueMap values;  // output level per present fixture
    std::map<std::pair<FixtureId, std::string>, bool> newStates;
    std::vector<FixtureId> missing;   // no input key: state untouched
    std::size_t turnedOn = 0;
    std::size_t turnedOff = 0;
    std::size_t held = 0;  // present fixtures whose state did not change
};
// Evaluate the gate over an attribute. Pure: `states` is read,
// never written; the caller commits plan.newStates on apply.
// `targetAttribute` empty writes back onto the input attribute.
GatePlan planGate(const std::vector<FixtureId>& fixtures,
                  const std::string& attribute, const ValueMap& current,
                  const GateSpec& spec, const GateStateBook& states,
                  const std::string& targetAttribute = "");

// ===================================================== error-diffusion dither
struct DitherSpec {
    int levels = 2;       // output levels, 2..256 (k/(levels-1))
    double strength = 1.0;  // 0..1 of each error carried onward
    int columns = 0;      // 0 = 1-D carry; >0 = Floyd–Steinberg grid
    bool serpentine = false;  // grid rows alternate direction
    bool operator==(const DitherSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Nearest output level for a value (clamped input).
double quantizeLevel(double value, int levels);

struct DitherPlan {
    ValueMap values;
    std::vector<FixtureId> missing;  // no key: error dropped there
    double meanBefore = 0.0;  // over present fixtures
    double meanAfter = 0.0;
    double maxError = 0.0;    // largest |input - output|
};
// Quantise with error diffusion in selection order. 1-D: the
// whole (strength-scaled) error carries to the next fixture.
// Grid: Floyd–Steinberg weights (7/16 right, 3/16 down-left,
// 5/16 down, 1/16 down-right), mirrored on serpentine rows.
// Error aimed outside the grid or at a missing fixture is lost.
DitherPlan planDither(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const ValueMap& current, const DitherSpec& spec);

// ======================================================= anchor interpolation
enum class AnchorInterp { Linear, Smooth, Step };
std::string anchorInterpName(AnchorInterp i);
std::optional<AnchorInterp> anchorInterpFromName(const std::string& name);
enum class AnchorExtrapolate { Hold, Extend };
std::string anchorExtrapolateName(AnchorExtrapolate e);
std::optional<AnchorExtrapolate> anchorExtrapolateFromName(
    const std::string& name);

struct Anchor {
    FixtureId fixture = 0;
    double value = 0.0;  // 0..1
    bool operator==(const Anchor&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct AnchorSpec {
    AnchorInterp interp = AnchorInterp::Linear;
    AnchorExtrapolate extrapolate = AnchorExtrapolate::Hold;
    bool operator==(const AnchorSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct AnchorPlan {
    ValueMap values;
    std::vector<FixtureId> unknownAnchors;  // anchors not in selection
    std::size_t anchorCount = 0;            // anchors that landed
    bool feasible = false;  // at least one anchor landed
};
// Interpolate over selection positions. Duplicate anchors on
// one fixture: the later wins. Step holds the left anchor's
// value up to the next anchor. Extend continues the edge
// segment's slope (a single anchor extends flat), clamped.
AnchorPlan planAnchors(const std::vector<FixtureId>& fixtures,
                       const std::string& attribute,
                       const std::vector<Anchor>& anchors,
                       const AnchorSpec& spec = {});

// ======================================================== harmonic synthesis
struct Harmonic {
    int order = 1;          // partial number, >= 1
    double amplitude = 0.0; // -4..4, sign flips the partial
    double phaseTurns = 0.0;  // phase offset in turns, wraps
    bool operator==(const Harmonic&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct HarmonicRecipe {
    int id = 0;                // > 0
    std::string name;          // unique, case-insensitive
    std::vector<Harmonic> partials;  // >= 1, sorted by order
    double base = 0.5;         // centre value 0..1
    double gain = 0.5;         // scales the summed partials, 0..4
    bool locked = false;
    std::string notes;
    bool operator==(const HarmonicRecipe&) const = default;
    // base + gain * sum(amp * sin(2pi*(order*u + phase))).
    [[nodiscard]] double sampleRaw(double u) const;
    [[nodiscard]] double sample(double u) const;  // clamped 0..1
    // Largest |sampleRaw - base| over a dense sweep: how far
    // the recipe swings before clamping (clip warning).
    [[nodiscard]] double peakSwing() const;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Sort partials by order, duplicate orders later-wins, clamp
// amplitudes/gain/base, wrap phases into [0,1).
HarmonicRecipe sanitiseRecipe(HarmonicRecipe recipe);

class HarmonicBook {
public:
    bool add(HarmonicRecipe recipe, bool replace = false,
             bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool duplicate(int id, int newId, std::string name);
    bool setLocked(int id, bool locked);
    bool addPartial(int id, Harmonic partial, bool force = false);
    // Refuses to drop the last partial.
    bool removePartial(int id, int order, bool force = false);
    void clear() { recipes_.clear(); }
    [[nodiscard]] const HarmonicRecipe* find(int id) const;
    [[nodiscard]] const HarmonicRecipe* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<HarmonicRecipe> list() const;  // by id
    [[nodiscard]] std::vector<HarmonicRecipe> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return recipes_.size(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // Seeded recipes (square-ish / saw-ish / organ / pulse).
    std::size_t useStarterRecipes(bool replace = false);
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<int, HarmonicRecipe>& all() const {
        return recipes_;
    }
    void setAll(std::map<int, HarmonicRecipe> recipes);
private:
    std::map<int, HarmonicRecipe> recipes_;
    HarmonicRecipe* findMut(int id);
    bool prepare(HarmonicRecipe& recipe, bool replace, bool force) const;
};

struct HarmonicSpec {
    double phase = 0.0;   // added to u before sampling, any finite
    double cycles = 1.0;  // recipe repeats across selection, > 0
    bool reverse = false;
    bool operator==(const HarmonicSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct HarmonicPlan {
    ValueMap values;
    double peakSwing = 0.0;   // recipe swing (pre-clamp warning)
    std::size_t clipped = 0;  // fixtures whose raw value clamped
};
// u for fixture i of n: n == 1 samples u = 0.5.
// u = phase + cycles * (reverse ? 1-v : v), v = i/(n-1).
HarmonicPlan planHarmonics(const std::vector<FixtureId>& fixtures,
                           const std::string& attribute,
                           const HarmonicRecipe& recipe,
                           const HarmonicSpec& spec = {});

// ----------------------------------------------------------------- facade
// Owns the prog19 desk plus the weight book, gate spec/state,
// dither spec, anchors and the harmonic book.
class Prog20Desk {
public:
    prog19::Prog19Desk prog19;
    WeightBook weights;
    double weightDefault = 1.0;   // weight of unlisted fixtures
    double pullTarget = 1.0;
    double pullAmount = 0.5;
    GateSpec gate;
    GateStateBook gateStates;
    std::string gateTarget;       // empty = write input attribute
    DitherSpec dither;
    std::vector<Anchor> anchors;
    AnchorSpec anchorSpec;
    HarmonicBook harmonics;
    HarmonicSpec harmonicSpec;

    Prog20Desk() = default;

    EditReport20 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport20 applyValues(const ValueMap& values, bool merge = true);

    // Weights over the selection (stored book/default).
    [[nodiscard]] WeightedStats selectionWeightedStats(
        const std::string& attribute) const;
    EditReport20 pullSelection(const std::string& attribute);
    EditReport20 balanceSelection(const std::string& attribute,
                                  double targetMean);

    // Gate over the selection. Preview is pure; applying
    // commits the new gate states (the gate has evaluated,
    // even for fixtures whose write is parked/locked).
    [[nodiscard]] GatePlan previewGate(const std::string& attribute) const;
    EditReport20 applyGateSelection(const std::string& attribute);
    void resetGateStates() { gateStates.clear(); }

    // Dither over the selection (stored spec).
    [[nodiscard]] DitherPlan previewDither(
        const std::string& attribute) const;
    EditReport20 applyDitherSelection(const std::string& attribute);

    // Anchors: capture current selection values every `stride`
    // fixtures (first and last always), then apply the stored
    // anchors back over the selection. Returns anchors captured.
    std::size_t captureAnchors(const std::string& attribute, int stride);
    [[nodiscard]] AnchorPlan previewAnchors(
        const std::string& attribute) const;
    EditReport20 applyAnchorsSelection(const std::string& attribute);

    // Harmonics over the selection (stored spec).
    [[nodiscard]] HarmonicPlan previewHarmonics(
        const std::string& attribute, int recipeId) const;
    EditReport20 applyHarmonicsSelection(const std::string& attribute,
                                         int recipeId);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog19.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog19.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog19.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog19.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport20 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
    [[nodiscard]] std::vector<FixtureId> selectionIds() const;
    [[nodiscard]] ValueMap activeValues() const;
};

} // namespace lumen::prog20
