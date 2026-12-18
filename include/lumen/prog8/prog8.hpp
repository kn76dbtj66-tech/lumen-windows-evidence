#pragma once
// LUMEN prog8 — console programmer depth layer (depth 8).
//
// Five axes, deepened on top of prog7 (timecode triggers / macros /
// safety interlocks / session recorder / 3-way merge), prog6 (cue
// sheet / remap / calibration / audit / looks), prog5 (worlds /
// transforms / knockout / morph / branching history), prog4 (preset
// pools / groups / selection grid), prog3 (encoder banks / presets /
// blind / fan-align) and prog2 (programmer desk / park / highlight):
//
//  1. Chasers: named step sequences (per-step values, fade + hold,
//     enabled flags) played forward / reverse / bounce, timed in
//     seconds or beats at a BPM, finite or infinite loops with an
//     end behaviour (hold last / blackout / release). Sampling is a
//     pure function of time; a runner adds play/pause/seek/speed on
//     a simulated clock (nothing sleeps, nothing transmits).
//  2. Attribute dependency rules ("virtual parameters"): a target
//     attribute derived from source attribute(s) — scale+offset,
//     invert, gamma, copy from another fixture, conditional gate,
//     min/max/average of two sources. Rules chain in priority order,
//     cycles are reported by validation, and every derived write
//     carries provenance for explain(). In facade resolution the
//     dependency overlay runs after prog6 (calibration + park) but
//     BEFORE the prog7 interlocks, and it never overwrites a parked
//     key: park still wins over dependencies, safety interlocks
//     still win over everything (the prog7 exception, unchanged).
//  3. Reference index: a read-only usage graph over the whole desk —
//     where each fixture / attribute / cue / look / macro is used
//     (cues, looks, macros, triggers, recorder, chasers,
//     dependencies, interlocks, programmer, park), unused objects,
//     dangling references and delete-impact for cues/looks/macros.
//  4. Fade transition simulator: a plan between two value maps with
//     per-key delay/fade (global timing, per-attribute scaling,
//     per-fixture stagger, per-key overrides from programmer entry
//     timing), easing, pure sampling at any time, in-flight counts,
//     frame export and mid-fade retargeting from the sampled state.
//  5. Seeded generative tools: reproducible randomise (uniform /
//     gaussian / binary), shuffle of existing values across the
//     selection and palette distribution (cycle / ping-pong / seeded
//     random), plus quantisation and percent / DMX 8-bit / DMX
//     16-bit coarse+fine conversions. Same seed = same result, on
//     every platform (own splitmix64 stream, no std:: distributions
//     whose output is implementation-defined).
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits are blind-aware, park-aware and one
// undo step where they touch programmer values.
#include "lumen/prog7/prog7.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog8 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::Selection;
using prog2::EditReport;
using prog4::BatchReport;
using prog5::Easing;

// ================================================================ chasers
enum class ChaseDirection { Forward, Reverse, Bounce };
std::string chaseDirectionName(ChaseDirection d);
std::optional<ChaseDirection> chaseDirectionFromName(const std::string& name);
enum class ChaseEnd { HoldLast, Blackout, Release };
std::string chaseEndName(ChaseEnd e);
std::optional<ChaseEnd> chaseEndFromName(const std::string& name);
enum class ChasePhase { Fade, Hold, Finished, Empty };

struct ChaseStep {
    std::string label;
    ValueMap values;      // partial picture for this step
    double fade = 0.0;    // seconds (or beats when beatTimed)
    double hold = 1.0;    // seconds (or beats when beatTimed)
    bool enabled = true;
    bool operator==(const ChaseStep&) const = default;
    [[nodiscard]] std::size_t valueCount() const;
};

struct ChaseSample {
    ValueMap values;
    int stepIndex = -1;        // index into Chaser::steps, -1 = none
    std::size_t cycle = 0;     // 0-based completed-cycle count
    ChasePhase phase = ChasePhase::Empty;
    double stepProgress = 0.0; // 0..1 through fade+hold of the step
    bool finished = false;
};

struct Chaser {
    int id = 0;
    std::string name;  // unique, case-insensitive
    std::string description;
    bool locked = false;
    std::vector<ChaseStep> steps;
    ChaseDirection direction = ChaseDirection::Forward;
    bool beatTimed = false;   // fade/hold read as beats at `bpm`
    double bpm = 120.0;
    int loops = 0;            // 0 = infinite; else cycles before end
    ChaseEnd endBehavior = ChaseEnd::HoldLast;
    Easing easing = Easing::Linear;
    std::uint64_t revision = 0;
    bool operator==(const Chaser&) const = default;

    // Enabled step indices in play order for one cycle (bounce:
    // 0..n-1 then n-2..1; a single step plays once per cycle).
    [[nodiscard]] std::vector<std::size_t> playOrder() const;
    [[nodiscard]] double stepSeconds(const ChaseStep& step) const;
    [[nodiscard]] double fadeSeconds(const ChaseStep& step) const;
    [[nodiscard]] double cycleDuration() const;  // 0 when no enabled step
    // Pure sampling. During a step's fade the picture crossfades
    // from the previous played step (empty before the very first,
    // last-of-cycle when wrapping); keys on one side only fade
    // from/to 0 and vanish once their fade completes. Negative or
    // NaN time reads as 0. Finite loops: past the end the sample is
    // finished and holds the last step / zeroes its dimmers
    // (Blackout) / is empty (Release).
    [[nodiscard]] ChaseSample sampleAt(double timeSeconds) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class ChaserBook {
public:
    bool add(Chaser chaser, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);  // locked guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool appendStep(int id, ChaseStep step);          // locked refuses
    bool removeStep(int id, std::size_t index);
    bool setStepEnabled(int id, std::size_t index, bool enabled);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const Chaser* find(int id) const;
    [[nodiscard]] const Chaser* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<Chaser> list() const;  // by id
    [[nodiscard]] std::vector<Chaser> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return chasers_.size(); }
    void clear() { chasers_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    // Capture the desk's active values as a new step (blind-aware).
    bool captureStepFrom(const prog2::ProgrammerDesk& desk, int id,
                         std::string label, double fade, double hold);
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, Chaser>& chasers() const {
        return chasers_;
    }
    void setChasers(std::map<int, Chaser> c) { chasers_ = std::move(c); }
private:
    std::map<int, Chaser> chasers_;
    Chaser* findMut(int id);
};

// Stateful player over a simulated clock. Holds its own copy of the
// chaser, so editing the book never disturbs a running chase.
class ChaseRunner {
public:
    bool load(Chaser chaser);       // resets clock, paused
    void unload();
    [[nodiscard]] bool loaded() const { return chaser_.has_value(); }
    [[nodiscard]] const Chaser* chaser() const {
        return chaser_ ? &*chaser_ : nullptr;
    }
    void play() { playing_ = loaded(); }
    void pause() { playing_ = false; }
    void stop();                    // pause + rewind to 0
    [[nodiscard]] bool playing() const { return playing_; }
    bool setSpeed(double speed);    // 0.05..20, else refused
    [[nodiscard]] double speed() const { return speed_; }
    [[nodiscard]] double elapsed() const { return elapsed_; }
    bool seek(double timeSeconds);  // >= 0, finite
    // Advance the simulated clock (only while playing; dt < 0 or
    // NaN is ignored) and return the sample at the new time.
    // Reaching the end of a finite chaser pauses the runner.
    ChaseSample advance(double dtSeconds);
    [[nodiscard]] ChaseSample current() const;
    [[nodiscard]] bool finished() const { return current().finished; }
private:
    std::optional<Chaser> chaser_;
    bool playing_ = false;
    double elapsed_ = 0.0;
    double speed_ = 1.0;
};

// ============================================================ dependencies
enum class DepKind {
    Scale,    // target = clamp01(source * a + b)
    Invert,   // target = 1 - source
    Gamma,    // target = source ^ a        (a > 0)
    Copy,     // target = source (usually another fixture / attribute)
    Gate,     // condition > threshold ? source : b
    Min,      // target = min(source, second)
    Max,      // target = max(source, second)
    Average   // target = (source + second) / 2
};
std::string depKindName(DepKind k);
std::optional<DepKind> depKindFromName(const std::string& name);

struct DependencyRule {
    int id = 0;
    std::string name;  // unique, case-insensitive
    bool enabled = true;
    DepKind kind = DepKind::Scale;
    int priority = 0;  // lower runs first; ties by id (chaining)
    std::vector<FixtureId> fixtures;  // targets; empty = every fixture
                                      // that has the source value
    std::string targetAttribute;
    std::string sourceAttribute;
    FixtureId sourceFixture = 0;  // 0 = same fixture as the target
    std::string secondAttribute;  // Min/Max/Average (same fixture rule)
    std::string conditionAttribute;  // Gate (same fixture rule)
    double a = 1.0;         // Scale factor / Gamma exponent
    double b = 0.0;         // Scale offset / Gate closed value
    double threshold = 0.0; // Gate
    std::string notes;
    bool operator==(const DependencyRule&) const = default;
};

struct DepWrite {
    int ruleId = 0;
    std::string ruleName;
    double sourceValue = 0.0;
    double result = 0.0;
};
struct DepResult {
    ValueMap values;  // input with derived writes applied
    std::map<std::pair<FixtureId, std::string>, DepWrite> writes;
};

class DependencyBook {
public:
    bool add(DependencyRule rule, bool replace = false);
    bool remove(int id);
    bool rename(int id, std::string name);
    bool setEnabled(int id, bool enabled);
    bool setPriority(int id, int priority);
    [[nodiscard]] const DependencyRule* find(int id) const;
    [[nodiscard]] const DependencyRule* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<DependencyRule> list() const;  // run order
    [[nodiscard]] std::size_t size() const { return rules_.size(); }
    void clear() { rules_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Apply enabled rules in run order over a copy of `values`.
    // A rule writes only where its source value exists (Gate also
    // needs the condition, Min/Max/Average the second source);
    // later rules read earlier rules' writes (chaining).
    [[nodiscard]] DepResult evaluateDetailed(const ValueMap& values) const;
    [[nodiscard]] ValueMap evaluate(const ValueMap& values) const {
        return evaluateDetailed(values).values;
    }
    // Overlay derived writes onto a resolved map with provenance
    // (source layer Extra, layer name "dependency:<rule>"). Keys in
    // `parked` are never overwritten — park wins over dependencies.
    void applyToResolved(ResolvedMap& resolved,
                         const ValueMap& parked = {}) const;
    // Human-readable derivation of one key, when a rule wrote it.
    [[nodiscard]] std::optional<std::string> explain(
        const ValueMap& values, FixtureId fixture,
        const std::string& attribute) const;
    // Problems: missing attributes, gamma <= 0, self-copy, and
    // dependency cycles over the attribute graph (source -> target,
    // fixture-agnostic and therefore conservative). Empty = healthy.
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] bool hasCycle() const;

    [[nodiscard]] const std::map<int, DependencyRule>& rules() const {
        return rules_;
    }
    void setRules(std::map<int, DependencyRule> r) { rules_ = std::move(r); }
private:
    std::map<int, DependencyRule> rules_;
    DependencyRule* findMut(int id);
};

// ============================================================== references
struct RefSite {
    std::string container;  // cue/look/macro/trigger/recorder/chaser/
                            // dependency/interlock/programmer/park
    std::string object;     // "cue 2.5", look/macro/chaser name, ...
    std::string detail;     // what exactly is referenced
    bool operator==(const RefSite&) const = default;
};

// Read-only usage graph built from a snapshot of the desk + books.
// Rebuild after edits; queries never mutate anything.
class ReferenceIndex {
public:
    static ReferenceIndex build(const prog7::Prog7Desk& desk,
                                const ChaserBook* chasers = nullptr,
                                const DependencyBook* dependencies = nullptr);

    [[nodiscard]] std::vector<RefSite> fixtureUses(FixtureId id) const;
    [[nodiscard]] std::vector<RefSite> attributeUses(
        const std::string& attribute) const;
    // Incoming references that would dangle if the object went away.
    [[nodiscard]] std::vector<RefSite> cueUses(double number) const;
    [[nodiscard]] std::vector<RefSite> lookUses(int id) const;
    [[nodiscard]] std::vector<RefSite> macroUses(int id) const;
    [[nodiscard]] std::vector<double> unusedCues() const;
    [[nodiscard]] std::vector<int> unusedLooks() const;
    [[nodiscard]] std::vector<int> unusedMacros() const;
    // References to objects that do not exist (trigger/macro targets).
    [[nodiscard]] std::vector<std::string> danglingReferences() const;
    // Stored-value count per fixture across every container.
    [[nodiscard]] std::map<FixtureId, std::size_t> fixtureValueCounts() const;
    [[nodiscard]] std::map<std::string, std::size_t> containerCounts() const;
    [[nodiscard]] std::size_t totalSites() const { return sites_.size(); }
private:
    struct Site {
        RefSite ref;
        std::set<FixtureId> fixtures;
        std::set<std::string> attributes;
        std::optional<double> cue;
        std::optional<int> look, macro;
        std::size_t valueCount = 0;
        std::map<FixtureId, std::size_t> perFixture;
    };
    std::vector<Site> sites_;
    std::vector<double> allCues_;
    std::vector<int> allLooks_, allMacros_;
    std::vector<std::string> dangling_;
};

// ============================================================ fade planner
struct FadeTiming {
    double fade = 2.0;    // seconds, >= 0
    double delay = 0.0;   // seconds, >= 0
    Easing easing = Easing::Linear;
    double staggerPerFixture = 0.0;  // extra delay per order position
    bool staggerReverse = false;
    // Per-attribute adjustments (normalised attribute names).
    std::map<std::string, double> attributeFadeScale;  // multiply fade
    std::map<std::string, double> attributeDelayAdd;   // add to delay
    bool operator==(const FadeTiming&) const = default;
};

struct KeyTiming {
    double start = 0.0, end = 0.0;  // delay..delay+fade window
    bool operator==(const KeyTiming&) const = default;
};

class FadePlan {
public:
    FadePlan() = default;
    // `order` drives stagger positions; fixtures missing from it
    // follow in ascending id order. Values are sanitised 0..1.
    FadePlan(ValueMap from, ValueMap to, FadeTiming timing = {},
             std::vector<FixtureId> order = {});
    // Per-key fade/delay taken from programmer entries (the timing
    // layers of `entries`) wherever present, timing otherwise.
    static FadePlan fromEntries(const ValueMap& from,
                                const EntryMap& entries,
                                FadeTiming timing = {},
                                std::vector<FixtureId> order = {});

    [[nodiscard]] const ValueMap& from() const { return from_; }
    [[nodiscard]] const ValueMap& to() const { return to_; }
    [[nodiscard]] const FadeTiming& timing() const { return timing_; }
    [[nodiscard]] double duration() const;  // last key end, 0 if empty
    [[nodiscard]] std::optional<KeyTiming> keyTiming(
        FixtureId fixture, const std::string& attribute) const;
    // Picture at time t. Keys only in `from` fade to 0 and are
    // dropped once their window ends; keys only in `to` fade in
    // from 0. Before a key's delay it holds its `from` value.
    [[nodiscard]] ValueMap sample(double timeSeconds) const;
    [[nodiscard]] double progress(double timeSeconds) const;  // 0..1
    [[nodiscard]] std::size_t inFlight(double timeSeconds) const;
    [[nodiscard]] bool complete(double timeSeconds) const {
        return timeSeconds >= duration();
    }
    // Evenly spaced preview frames including both ends; count is
    // clamped to 2..1000. Zero-duration plans yield one frame.
    [[nodiscard]] std::vector<std::pair<double, ValueMap>> frames(
        std::size_t count) const;
    // New plan starting from this plan's sampled picture at `atTime`
    // (interrupting a fade never jumps).
    [[nodiscard]] FadePlan retarget(ValueMap newTo, double atTime,
                                    std::optional<FadeTiming> timing =
                                        std::nullopt) const;
private:
    ValueMap from_, to_;
    FadeTiming timing_;
    std::vector<FixtureId> order_;
    std::map<std::pair<FixtureId, std::string>, KeyTiming> windows_;
};

// ============================================================== generative
enum class RandomDistribution { Uniform, Gaussian, Binary };
std::string randomDistributionName(RandomDistribution d);
std::optional<RandomDistribution> randomDistributionFromName(
    const std::string& name);
enum class PaletteMode { Cycle, PingPong, SeededRandom };
std::string paletteModeName(PaletteMode m);
std::optional<PaletteMode> paletteModeFromName(const std::string& name);

struct RandomSpec {
    std::uint64_t seed = 1;
    double min = 0.0, max = 1.0;      // sanitised, min <= max, 0..1
    RandomDistribution distribution = RandomDistribution::Uniform;
    double binaryProbability = 0.5;   // Binary: P(value == max)
    double quantizeStep = 0.0;        // > 0: snap to multiples
    bool operator==(const RandomSpec&) const = default;
};

// Deterministic value stream: fixture order is the caller's order
// (duplicates dropped, invalid ids dropped).
ValueMap randomValues(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute, const RandomSpec& spec);
// Permute the existing values of `attribute` among the fixtures that
// have it (multiset preserved exactly). Other attributes untouched.
ValueMap shuffleValues(const ValueMap& values, const std::string& attribute,
                       std::uint64_t seed);
// Assign palette entries across fixtures in order.
ValueMap distributeValues(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const std::vector<double>& palette,
                          PaletteMode mode = PaletteMode::Cycle,
                          std::uint64_t seed = 1);
// Snap values to multiples of `step` (step <= 0 = unchanged copy).
// `attributes` empty = every attribute.
ValueMap quantizeValues(const ValueMap& values, double step,
                        const std::set<std::string>& attributes = {});

// Conversions (all inputs sanitised; NaN reads 0).
double toPercent(double value);              // 0..100, 1 decimal
double fromPercent(double percent);          // 0..1
int toDmx8(double value);                    // 0..255, rounded
double fromDmx8(int dmx);                    // 0..1
std::pair<int, int> toDmx16(double value);   // {coarse, fine} 0..255
double fromDmx16(int coarse, int fine);      // 0..1

// ----------------------------------------------------------------- facade
// Owns the prog7 desk plus chasers, dependencies and a chase runner.
// Resolution: prog6 (calibration, park raw) -> dependency overlay
// (parked keys protected) -> prog7 interlock clamp LAST (safety
// overrides park, the prog7 exception). Generative and chase-apply
// edits are blind-aware, park-aware, one undo step, and journal into
// the prog5 journal.
class Prog8Desk {
public:
    prog7::Prog7Desk prog7;
    ChaserBook chasers;
    DependencyBook dependencies;
    ChaseRunner runner;

    Prog8Desk() = default;

    // Load a chaser into the runner and play it. False when missing.
    bool startChaser(int id);
    // Advance the runner; with apply=true the sampled picture is
    // merged into the active programmer (park-aware, one undo step
    // per applied tick — callers ticking fast should apply on step
    // change or use the returned sample as a preview instead).
    ChaseSample tickChaser(double dtSeconds, bool apply = false,
                           EditReport* reportOut = nullptr);
    // Merge values into the active programmer (park-aware).
    EditReport applyValues(const ValueMap& values, bool merge = true);

    // Generative edits over the active selection.
    EditReport randomizeSelection(const std::string& attribute,
                                  const RandomSpec& spec);
    EditReport shuffleSelection(const std::string& attribute,
                                std::uint64_t seed);
    EditReport distributeSelection(const std::string& attribute,
                                   const std::vector<double>& palette,
                                   PaletteMode mode = PaletteMode::Cycle,
                                   std::uint64_t seed = 1);

    // Fade plan from the active programmer's values to `target`,
    // staggered over the current selection order.
    [[nodiscard]] FadePlan fadePlanTo(const ValueMap& target,
                                      const FadeTiming& timing = {}) const;
    [[nodiscard]] ReferenceIndex references() const {
        return ReferenceIndex::build(prog7, &chasers, &dependencies);
    }
    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const;
    // Like resolve(), plus rate-limit interlocks against the output
    // of the previous resolveRate call (first call: rates don't bind).
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false);
    void resetRateMemory() { lastOutput_.reset(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog2::flatten(resolve(base, previewBlind));
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    std::optional<ValueMap> lastOutput_;
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
};

} // namespace lumen::prog8
