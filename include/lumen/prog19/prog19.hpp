#pragma once
// LUMEN prog19 — console programmer depth layer (depth 19).
//
// Five axes, deepened on top of prog18 (capability profiles /
// distribution tools / neighbour smoothing / noise fields /
// attribute routing) and everything below it (prog17 value
// layers/XY/formula/aiming/falloff, prog16 bitmaps/masters/
// looks/watchdog/gangs, prog15 wheel/inhibits/phase/A-B/freeze,
// prog14 16-bit/tracking/cells/provenance, prog13 offsets/cue
// parts/aliases/checks/mirrors, prog12 selection/shaping/
// timing/statistics/tags, prog11 home/entry/snapshots/clone/
// query, prog10 functions/merge/recents/timing/profiles, prog9
// clipboard/filters/sheet/links/locks, prog8 chasers/deps/
// reference/fade/generative, prog7 timecode/macros/interlocks/
// recorder/merge, prog6 cue sheet/remap/calibration/audit/
// looks, prog5 worlds/transforms/knockout/morph/history,
// prog4 pools/groups/grid, prog3 encoders/presets/blind/fan,
// prog2 desk/park/highlight):
//
//  1. Gradient book: named multi-stop ramps (scalar stops for
//     any attribute, RGB stops for colour), linear / smooth /
//     step interpolation, clamp / repeat / mirror wrap, phase,
//     cycles and reverse, sampled across an ordered selection.
//     A fan/spread (prog3/prog12) is one straight line between
//     two ends; a gradient is an arbitrary authored shape with
//     a midpoint that can dip, plateau or spike.
//  2. Pattern masks: spatial on/off/accent weights over an
//     ordered selection — Euclidean rhythm (pulses spread as
//     evenly as possible), every-N, blocks, checkerboard over
//     a column count — applied as multiply / set / add. A
//     chaser (prog8) moves in time; a mask is one static
//     spatial selection shape the operator inspects first.
//  3. Power budget: per-fixture rated/idle watts and priority,
//     a load estimate from current dimmer (or brightest colour
//     channel when no dimmer key exists), an audit against a
//     watt budget, and two fit plans — proportional dimmer
//     scaling, or shedding lowest-priority fixtures first.
//     Demo estimate only: nothing here meters or switches real
//     mains, and the plan is a virtual value write like any
//     other. Size masters (prog16) scale a group blindly; a
//     budget knows what the rig is estimated to draw.
//  4. Attribute combine: binary arithmetic between two
//     attributes per fixture (add / subtract / multiply /
//     screen / overlay / min / max / average / difference)
//     written to a target attribute with a mix amount and an
//     explicit missing-side policy. Routing (prog18) copies
//     one source; combine reads two. Effect blend modes (fx2)
//     mix layers at resolve time; this is a planned,
//     inspectable programmer write.
//  5. Constraint solver: water-filling plans that preserve or
//     reach a total — cap every value at a ceiling and
//     redistribute the excess to uncapped fixtures so the sum
//     survives, lift to a floor funded by the fixtures above
//     it, or scale toward a target sum/mean under a cap with
//     an honest achieved/infeasible report. Normalise/compress
//     (prog18) reshape a distribution; a constraint states an
//     invariant the result must satisfy.
//
// Self-contained C++20, no AI, demo/virtual values only:
// nothing here transmits anywhere. Desk edits delegate to
// prog18/prog14, so they stay blind-aware, park-aware,
// lock-aware, profile-aware, shaped, provenance-recorded and
// one undo step where they touch programmer values.
// Resolution delegates to prog18 unchanged (the prog7 safety
// interlocks still run last).
#include "lumen/prog18/prog18.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::prog19 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog18's report unchanged.
struct EditReport19 {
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

// ============================================================ gradient book
enum class GradientInterp { Linear, Smooth, Step };
std::string gradientInterpName(GradientInterp i);
std::optional<GradientInterp> gradientInterpFromName(const std::string& name);
enum class GradientWrap { Clamp, Repeat, Mirror };
std::string gradientWrapName(GradientWrap w);
std::optional<GradientWrap> gradientWrapFromName(const std::string& name);

struct GradientStop {
    double position = 0.0;  // 0..1 along the ramp
    double value = 0.0;     // scalar stop value 0..1
    double red = 0.0, green = 0.0, blue = 0.0;  // colour stop 0..1
    bool operator==(const GradientStop&) const = default;
};
struct Gradient {
    int id = 0;                // > 0
    std::string name;          // unique, case-insensitive
    std::vector<GradientStop> stops;  // >= 2, sorted by position
    GradientInterp interp = GradientInterp::Linear;
    GradientWrap wrap = GradientWrap::Clamp;
    bool locked = false;
    std::string notes;
    bool operator==(const Gradient&) const = default;
    // Sample at t (wrap applied to t first). Stops are assumed
    // sanitised; an empty stop list samples 0 / black.
    [[nodiscard]] double sample(double t) const;
    [[nodiscard]] GradientStop sampleColour(double t) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Sort stops by position, clamp every field, drop exact-position
// duplicates keeping the later stop.
Gradient sanitiseGradient(Gradient gradient);

class GradientBook {
public:
    bool add(Gradient gradient, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool duplicate(int id, int newId, std::string name);
    bool setLocked(int id, bool locked);
    bool addStop(int id, GradientStop stop, bool force = false);
    // Refuses to drop below two stops.
    bool removeStop(int id, std::size_t index, bool force = false);
    void clear() { gradients_.clear(); }
    [[nodiscard]] const Gradient* find(int id) const;
    [[nodiscard]] const Gradient* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<Gradient> list() const;  // by id
    [[nodiscard]] std::vector<Gradient> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return gradients_.size(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // Seeded ramps (sunset / ocean / ember dip / mono plateau).
    std::size_t useStarterGradients(bool replace = false);
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<int, Gradient>& all() const {
        return gradients_;
    }
    void setAll(std::map<int, Gradient> gradients);
private:
    std::map<int, Gradient> gradients_;
    Gradient* findMut(int id);
    bool prepare(Gradient& gradient, bool replace, bool force) const;
};

struct GradientSpec {
    double phase = 0.0;    // added to t before sampling, any finite
    double cycles = 1.0;   // ramp repeats across the selection, > 0
    bool reverse = false;  // sample t from the far end
    bool operator==(const GradientSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// t for fixture i of n: n == 1 samples the ramp midpoint.
// t = phase + cycles * (reverse ? 1-u : u), u = i/(n-1).
std::vector<double> gradientPositions(std::size_t count,
                                      const GradientSpec& spec);
struct GradientPlan {
    ValueMap values;
};
// Scalar ramp onto one attribute (absolute write, every fixture).
GradientPlan planGradient(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const Gradient& gradient,
                          const GradientSpec& spec = {});
// Colour ramp onto red/green/blue (attribute names overridable
// for nonstandard rigs).
GradientPlan planGradientColour(const std::vector<FixtureId>& fixtures,
                                const Gradient& gradient,
                                const GradientSpec& spec = {},
                                const std::string& redAttr = "red",
                                const std::string& greenAttr = "green",
                                const std::string& blueAttr = "blue");

// ============================================================ pattern masks
enum class PatternKind {
    Euclidean,    // pulses spread as evenly as possible over steps
    EveryN,       // every n-th fixture on, starting at offset
    Blocks,       // runs of `onRun` on, `offRun` off
    Checkerboard  // (row + col) parity over `columns`
};
std::string patternKindName(PatternKind k);
std::optional<PatternKind> patternKindFromName(const std::string& name);
enum class PatternApply {
    Multiply,  // current * weight (needs a current key)
    Set,       // weight itself (absolute)
    Add        // current + (weight - offLevel) (needs a key)
};
std::string patternApplyName(PatternApply a);
std::optional<PatternApply> patternApplyFromName(const std::string& name);

struct PatternSpec {
    PatternKind kind = PatternKind::Euclidean;
    int pulses = 3;      // Euclidean: on-steps per cycle, 0..steps
    int steps = 8;       // Euclidean cycle length, 1..1024
    int every = 2;       // EveryN period, >= 1
    int onRun = 2;       // Blocks on-run, >= 0
    int offRun = 2;      // Blocks off-run, >= 0 (not both 0)
    int columns = 4;     // Checkerboard columns, >= 1
    int offset = 0;      // rotation of the pattern, any integer
    bool invert = false; // swap on/off weights
    double onLevel = 1.0;
    double offLevel = 0.0;
    double accentLevel = 1.0;  // weight of accentEvery-th on-step
    int accentEvery = 0;       // 0 = no accents; else >= 1
    bool operator==(const PatternSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Deterministic mask weights in 0..1. Euclidean uses the
// Bresenham/Bjorklund even-spread rule: step i is on when
// floor((i+1)*pulses/steps) > floor(i*pulses/steps), rotated
// by offset. Accents replace the weight of every accentEvery-th
// on-step (counted in output order) with accentLevel.
std::vector<double> patternWeights(std::size_t count,
                                   const PatternSpec& spec);
struct PatternPlan {
    ValueMap values;
    std::vector<FixtureId> missing;  // Multiply/Add without a key
};
PatternPlan planPattern(const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const PatternSpec& spec, PatternApply apply,
                        const ValueMap& current = {});

// ============================================================= power budget
struct PowerEntry {
    FixtureId fixture = 0;
    double ratedWatts = 0.0;  // at full, > 0
    double idleWatts = 0.0;   // drawn even at zero, 0..rated
    int priority = 0;         // higher survives shedding longer
    bool operator==(const PowerEntry&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct PowerAudit {
    double estimatedWatts = 0.0;
    double idleWatts = 0.0;
    double ratedWatts = 0.0;   // sum of rated for known fixtures
    double budgetWatts = 0.0;
    std::size_t known = 0;     // fixtures with a power entry
    std::vector<FixtureId> unknown;  // in values, no entry
    [[nodiscard]] bool overBudget() const {
        return budgetWatts > 0.0 && estimatedWatts > budgetWatts;
    }
    [[nodiscard]] double headroomWatts() const {
        return budgetWatts - estimatedWatts;
    }
};
// Level driving a fixture's estimate: its dimmer key when
// present, else the brightest of red/green/blue/white, else 0.
double powerLevel(const ValueMap& values, FixtureId fixture);

class PowerBook {
public:
    bool set(PowerEntry entry, bool replace = true);
    bool remove(FixtureId fixture);
    // Same entry for a range (fixture field overwritten per id).
    std::size_t setRange(const std::vector<FixtureId>& fixtures,
                         double ratedWatts, double idleWatts = 0.0,
                         int priority = 0);
    void clear() { entries_.clear(); }
    [[nodiscard]] const PowerEntry* find(FixtureId fixture) const;
    [[nodiscard]] std::vector<PowerEntry> list() const;  // by fixture
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    // Estimate for one fixture at a level: idle + level*(rated-idle).
    [[nodiscard]] std::optional<double> estimate(FixtureId fixture,
                                                 double level) const;
    [[nodiscard]] PowerAudit audit(const ValueMap& values,
                                   double budgetWatts) const;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::map<FixtureId, PowerEntry>& all() const {
        return entries_;
    }
    void setAll(std::map<FixtureId, PowerEntry> entries);
private:
    std::map<FixtureId, PowerEntry> entries_;
};

enum class PowerFit { Proportional, ShedByPriority };
std::string powerFitName(PowerFit f);
std::optional<PowerFit> powerFitFromName(const std::string& name);
struct PowerPlan {
    ValueMap values;  // new dimmer values for changed fixtures
    double beforeWatts = 0.0;
    double afterWatts = 0.0;   // estimate if the plan lands
    bool feasible = false;     // afterWatts <= budget (or already was)
    std::vector<FixtureId> shed;     // driven to zero by shedding
    std::vector<FixtureId> unknown;  // no entry: left untouched
};
// Plan dimmer writes bringing the estimate within budget.
// Proportional scales every known fixture's level by one
// factor (idle draw is not scalable, so a budget under total
// idle is infeasible and reported as such). ShedByPriority
// zeroes lowest-priority fixtures first (ties: larger draw
// first) while still over budget afterwards or while a
// higher-priority fixture is lit, then proportionally trims
// the survivors to land on budget. Fixtures without a dimmer key get one written at
// their scaled colour level. Already within budget: empty
// plan, feasible.
PowerPlan planPowerFit(const ValueMap& current, const PowerBook& book,
                       double budgetWatts, PowerFit fit);

// ========================================================= attribute combine
enum class CombineOp {
    Add, Subtract, Multiply, Screen, Overlay,
    Min, Max, Average, Difference
};
std::string combineOpName(CombineOp op);
std::optional<CombineOp> combineOpFromName(const std::string& name);
// Pure op on clamped inputs; result clamped to 0..1.
double combineValues(CombineOp op, double a, double b);
enum class MissingSide {
    Skip,     // fixture needs both keys
    UseZero,  // missing side reads 0
    UseOne,   // missing side reads 1
    UseOther  // missing side copies the present side
};
std::string missingSideName(MissingSide m);
std::optional<MissingSide> missingSideFromName(const std::string& name);

struct CombineSpec {
    std::string attrA;
    std::string attrB;
    std::string target;  // may equal attrA or attrB
    CombineOp op = CombineOp::Multiply;
    double mix = 1.0;    // 0..1 blend from current target to result
    MissingSide missing = MissingSide::Skip;
    bool operator==(const CombineSpec&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
struct CombinePlan {
    ValueMap values;
    std::vector<FixtureId> skipped;  // missing side under Skip,
                                     // or mix needs a target key
};
// result = mix == 1 ? op(a,b) : currentTarget*(1-mix)+op(a,b)*mix.
// With mix < 1 a fixture without a target key is skipped
// (nothing to blend from) unless target is attrA/attrB and
// that side is present.
CombinePlan planCombine(const std::vector<FixtureId>& fixtures,
                        const ValueMap& current, const CombineSpec& spec);

// ======================================================== constraint solver
struct ConstraintPlan {
    ValueMap values;
    std::vector<FixtureId> missing;  // no current key: not planned
    double beforeSum = 0.0;
    double afterSum = 0.0;
    bool feasible = false;  // invariant actually achieved
};
// Cap at `ceiling`, redistribute the excess evenly (water-
// filling) over fixtures still below the cap, preserving the
// sum. Infeasible when n*ceiling < sum: everything lands on
// the cap and feasible is false.
ConstraintPlan planCapRedistribute(const std::vector<FixtureId>& fixtures,
                                   const std::string& attribute,
                                   const ValueMap& current,
                                   double ceiling);
// Lift to `floor`, funded by proportionally taking from the
// headroom above the floor, preserving the sum. Infeasible
// when n*floor > sum.
ConstraintPlan planFloorRedistribute(const std::vector<FixtureId>& fixtures,
                                     const std::string& attribute,
                                     const ValueMap& current,
                                     double floor);
// Scale toward a target sum under a per-fixture cap (default
// 1), iterating: fixtures that hit the cap freeze and the
// remainder rescales. Feasible when the achieved sum matches
// the target within 1e-9; a target above n*cap or below 0 is
// clamped and reported infeasible. A zero current sum with a
// positive target spreads evenly.
ConstraintPlan planTargetSum(const std::vector<FixtureId>& fixtures,
                             const std::string& attribute,
                             const ValueMap& current, double targetSum,
                             double cap = 1.0);
// Target mean = target sum / present count.
ConstraintPlan planTargetMean(const std::vector<FixtureId>& fixtures,
                              const std::string& attribute,
                              const ValueMap& current, double targetMean,
                              double cap = 1.0);

// ----------------------------------------------------------------- facade
// Owns the prog18 desk plus the gradient book, pattern spec,
// power book/budget, combine spec and constraint parameters.
class Prog19Desk {
public:
    prog18::Prog18Desk prog18;
    GradientBook gradients;
    GradientSpec gradientSpec;
    PatternSpec pattern;
    PowerBook power;
    double powerBudgetWatts = 0.0;  // 0 = no budget set
    CombineSpec combine;
    double constraintCeiling = 0.8;
    double constraintFloor = 0.2;

    Prog19Desk() = default;

    EditReport19 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport19 applyValues(const ValueMap& values, bool merge = true);

    // Gradients over the selection (stored spec).
    [[nodiscard]] GradientPlan previewGradient(
        const std::string& attribute, int gradientId) const;
    EditReport19 applyGradientSelection(const std::string& attribute,
                                        int gradientId);
    EditReport19 applyGradientColourSelection(int gradientId);

    // Pattern mask over the selection (stored spec).
    [[nodiscard]] std::vector<double> previewPattern() const;
    EditReport19 applyPatternSelection(const std::string& attribute,
                                       PatternApply apply);

    // Power: audit active values; fit writes dimmer values.
    [[nodiscard]] PowerAudit powerAudit() const;
    [[nodiscard]] PowerPlan previewPowerFit(PowerFit fit) const;
    EditReport19 fitPowerSelection(PowerFit fit);

    // Combine over the selection (stored or explicit spec).
    EditReport19 combineSelection();
    EditReport19 combineSelection(const CombineSpec& spec);

    // Constraints over the selection (stored ceiling/floor).
    EditReport19 capSelection(const std::string& attribute);
    EditReport19 floorSelection(const std::string& attribute);
    EditReport19 targetMeanSelection(const std::string& attribute,
                                     double targetMean, double cap = 1.0);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog18.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog18.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog18.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog18.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    EditReport19 writePlan(const ValueMap& plan,
                           prog14::ProvenanceSource source,
                           const std::string& label, bool merge = true);
    [[nodiscard]] std::vector<FixtureId> selectionIds() const;
    [[nodiscard]] ValueMap activeValues() const;
};

} // namespace lumen::prog19
