#pragma once
// LUMEN prog7 — console programmer depth layer (depth 7).
//
// Five axes, deepened on top of prog6 (cue sheet / remap / calibration /
// audit / looks), prog5 (worlds / transforms / knockout / morph /
// branching history), prog4 (preset pools / groups / grid), prog3
// (encoders / presets / blind / fan-align) and prog2 (programmer desk /
// layers / park / highlight):
//
//  1. Timecode trigger list: SMPTE-style timecode parse/format, events
//     bound to a cue / look / macro / blackout, chase semantics
//     (crossed-interval firing incl. loop wrap), next/previous lookup,
//     shift/scale and reference validation. Model only: firing applies
//     to the virtual desk, nothing is transmitted.
//  2. Macro book: named step lists (select / set / adjust / clear /
//     apply cue / apply look / call macro / wait / comment) with
//     variables, nested-call expansion with cycle + depth guards,
//     dependency listing, dry validation against cue/look books and
//     atomic execution (a failed step rolls the whole desk back).
//     Waits are simulated (summed, never slept).
//  3. Safety interlocks: value caps/floors, per-second rate limits,
//     conditional caps ("if shutter open then dimmer <= x") and
//     sum budgets (e.g. total dimmer load). Evaluate to violations or
//     clamp a value map into compliance. In the facade resolution the
//     interlock overlay runs LAST, after calibration and park: a
//     safety cap deliberately overrides even a parked value (the one
//     documented exception to "park always wins").
//  4. Session recorder: timestamped programmer snapshots with
//     interpolated replay sampling (incl. loop wrap), trim/rebase,
//     time scaling, edit statistics (per-attribute change counts,
//     total value travel) and export to a prog6 cue sheet.
//  5. Three-way merge: base/ours/theirs programmer states merged
//     entry-by-entry with explicit conflict reporting and resolution
//     strategies (ours / theirs / max / min / average / manual
//     per-key), three-way selection merge, park-aware application as
//     one undo step. For two operators editing the same picture.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits are blind-aware and park-aware (the
// interlock overlay excepted, see above).
#include "lumen/prog6/prog6.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog7 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::Selection;
using prog2::EditReport;
using prog4::BatchReport;

// ============================================================ timecode
// Non-drop-frame timecode HH:MM:SS:FF at a fixed frame rate.
struct Timecode {
    int hours = 0, minutes = 0, seconds = 0, frames = 0;
    int fps = 25;
    [[nodiscard]] bool valid() const;
    [[nodiscard]] double toSeconds() const;  // 0 when invalid
    [[nodiscard]] std::string format() const;  // "01:02:03:04"
    bool operator==(const Timecode&) const = default;
    auto operator<=>(const Timecode&) const = default;
};
// fps must be 1..120; time wraps modulo 24h. Negative/NaN -> nullopt.
std::optional<Timecode> timecodeFromSeconds(double seconds, int fps = 25);
// Accepts "HH:MM:SS:FF", "MM:SS:FF", "SS:FF" (frames < fps enforced)
// and plain decimal seconds ("83.5"). Anything else -> nullopt.
std::optional<Timecode> parseTimecode(const std::string& text, int fps = 25);

enum class TriggerAction { Cue, Look, Macro, Blackout };
std::string triggerActionName(TriggerAction a);
std::optional<TriggerAction> triggerActionFromName(const std::string& name);

struct TriggerEvent {
    int id = 0;
    std::string name;
    double atSeconds = 0.0;          // on the chase clock, >= 0
    TriggerAction action = TriggerAction::Cue;
    double cueNumber = 0.0;          // action == Cue
    int targetId = 0;                // action == Look / Macro
    bool enabled = true;
    std::string notes;
    bool operator==(const TriggerEvent&) const = default;
};

class TriggerList {
public:
    int fps = 25;  // display/parse rate for timecode helpers

    // Sanitised on add (time clamped >= 0, cue number quantised).
    // Invalid id / duplicate id or name (case-insensitive) rejected.
    bool add(TriggerEvent event, bool replace = false);
    bool remove(int id);
    bool rename(int id, std::string name);
    bool setEnabled(int id, bool enabled);
    bool setTime(int id, double atSeconds);
    [[nodiscard]] const TriggerEvent* find(int id) const;
    [[nodiscard]] const TriggerEvent* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<TriggerEvent> list() const;  // time, then id
    [[nodiscard]] std::vector<TriggerEvent> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return events_.size(); }
    void clear() { events_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    [[nodiscard]] std::optional<Timecode> timecodeOf(int id) const;

    // Chase lookups (enabled events only unless includeDisabled).
    [[nodiscard]] std::optional<TriggerEvent> nextAfter(
        double time, bool includeDisabled = false) const;
    [[nodiscard]] std::optional<TriggerEvent> previousBefore(
        double time, bool includeDisabled = false) const;
    // Events in (from, to] — the half-open interval a chase clock
    // crosses moving from `from` to `to` (from < to).
    [[nodiscard]] std::vector<TriggerEvent> between(
        double from, double to, bool includeDisabled = false) const;
    // Crossing semantics for a moving clock: now >= prev fires
    // (prev, now]; now < prev with loopDuration > 0 is a loop wrap
    // and fires (prev, loopDuration) then [0, now] in that order;
    // now < prev without a loop is a seek back and fires nothing.
    [[nodiscard]] std::vector<TriggerEvent> crossed(
        double prev, double now, double loopDuration = 0.0,
        bool includeDisabled = false) const;

    // Move every event; refused (no mutation) if any would go < 0.
    bool shiftAll(double deltaSeconds);
    bool scaleAll(double factor);  // factor > 0
    // Problems: duplicate times with conflicting actions, references
    // to missing cues/looks/macros (when books supplied), events past
    // `loopDuration` (when > 0). Empty = healthy.
    [[nodiscard]] std::vector<std::string> validate(
        const prog6::CueSheet* cues = nullptr,
        const prog6::LookBook* looks = nullptr,
        const class MacroBook* macros = nullptr,
        double loopDuration = 0.0) const;

    [[nodiscard]] const std::map<int, TriggerEvent>& events() const {
        return events_;
    }
    void setEvents(std::map<int, TriggerEvent> e) { events_ = std::move(e); }
private:
    std::map<int, TriggerEvent> events_;
    TriggerEvent* findMut(int id);
};

// ================================================================ macros
enum class MacroStepKind {
    Select,         // fixtures -> selection (empty clears)
    SetAttribute,   // attribute = value (fixtures, empty = selection)
    AdjustAttribute,// attribute += value (missing reads 0)
    ClearValues,    // drop entries (fixtures, empty = all)
    ClearSelection,
    ApplyCue,       // cueNumber (merge flag honoured)
    ApplyLook,      // targetId (merge flag honoured)
    CallMacro,      // targetId, nested
    Wait,           // waitSeconds, simulated only
    ParkSelection,  // park selection at resolved values
    UnparkSelection,
    Comment         // text only, no-op
};
std::string macroStepKindName(MacroStepKind k);
std::optional<MacroStepKind> macroStepKindFromName(const std::string& name);

struct MacroStep {
    MacroStepKind kind = MacroStepKind::Comment;
    std::vector<FixtureId> fixtures;
    std::string attribute;
    double value = 0.0;
    std::string variable;  // when set, value comes from this variable
    double fade = 0.0, delay = 0.0;
    double cueNumber = 0.0;
    int targetId = 0;
    double waitSeconds = 0.0;
    bool merge = false;
    std::string text;
    bool operator==(const MacroStep&) const = default;

    static MacroStep select(std::vector<FixtureId> fixtures);
    static MacroStep set(std::string attribute, double value,
                         std::vector<FixtureId> fixtures = {});
    static MacroStep setVar(std::string attribute, std::string variable,
                            std::vector<FixtureId> fixtures = {});
    static MacroStep adjust(std::string attribute, double delta,
                            std::vector<FixtureId> fixtures = {});
    static MacroStep clearValues(std::vector<FixtureId> fixtures = {});
    static MacroStep applyCue(double cueNumber, bool merge = false);
    static MacroStep applyLook(int lookId, bool merge = false);
    static MacroStep call(int macroId);
    static MacroStep wait(double seconds);
    static MacroStep comment(std::string text);
};

struct Macro {
    int id = 0;
    std::string name;  // unique, case-insensitive
    std::string description;
    bool locked = false;
    std::vector<MacroStep> steps;
    std::map<std::string, double> variables;  // defaults
    std::uint64_t revision = 0;
    bool operator==(const Macro&) const = default;
};

struct MacroRunReport {
    bool ok = false;
    std::string message;
    std::size_t stepsRun = 0;       // flattened steps executed
    std::size_t valuesApplied = 0;
    std::size_t skippedParked = 0;
    double waitSeconds = 0.0;       // simulated total
    std::vector<std::string> log;   // one line per executed step
};

class MacroBook {
public:
    bool add(Macro macro, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);  // locked guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool appendStep(int id, MacroStep step);          // locked refuses
    bool removeStep(int id, std::size_t index);
    bool setVariable(int id, std::string name, double value);
    [[nodiscard]] const Macro* find(int id) const;
    [[nodiscard]] const Macro* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<Macro> list() const;  // by id
    [[nodiscard]] std::vector<Macro> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return macros_.size(); }
    void clear() { macros_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Macros this one calls, directly or transitively (excluding
    // itself unless a cycle leads back to it).
    [[nodiscard]] std::set<int> dependencies(int id) const;
    // Flatten nested calls. nullopt on unknown macro, call cycle or
    // nesting deeper than maxDepth.
    [[nodiscard]] std::optional<std::vector<MacroStep>> expand(
        int id, std::size_t maxDepth = 8) const;
    // Problems: empty macro, unknown call/cue/look references (books
    // optional), call cycles, steps with no attribute/fixtures where
    // required, variables used but never defaulted. Empty = healthy
    // (an empty macro is reported, not an error to store).
    [[nodiscard]] std::vector<std::string> validate(
        const prog6::CueSheet* cues = nullptr,
        const prog6::LookBook* looks = nullptr) const;

    // Execute against a prog6 desk. Variables: run-time values win,
    // then the called macro's defaults, then the top macro's.
    // Atomic (default): any failing step restores the desk exactly
    // as before the run. Parked parameters are skipped + counted.
    MacroRunReport execute(prog6::Prog6Desk& desk, int id,
                           const std::map<std::string, double>& variables = {},
                           bool atomic = true) const;

    [[nodiscard]] const std::map<int, Macro>& macros() const { return macros_; }
    void setMacros(std::map<int, Macro> m) { macros_ = std::move(m); }
private:
    std::map<int, Macro> macros_;
    Macro* findMut(int id);
};

// ============================================================ interlocks
enum class InterlockKind {
    ValueCap,       // attribute <= limit
    ValueFloor,     // attribute >= limit (only where present)
    RateLimit,      // |value - previous| <= limit * dtSeconds
    ConditionalCap,  // conditionAttribute > threshold => attribute <= limit
    SumBudget       // sum of attribute over fixtures <= limit
};
std::string interlockKindName(InterlockKind k);
std::optional<InterlockKind> interlockKindFromName(const std::string& name);

struct InterlockRule {
    int id = 0;
    std::string name;
    InterlockKind kind = InterlockKind::ValueCap;
    bool enabled = true;
    std::vector<FixtureId> fixtures;  // empty = every fixture present
    std::string attribute;
    double limit = 1.0;
    std::string conditionAttribute;   // ConditionalCap only
    double conditionThreshold = 0.0;
    std::string notes;
    bool operator==(const InterlockRule&) const = default;
};

struct InterlockViolation {
    int ruleId = 0;
    FixtureId fixture = 0;  // 0 = aggregate (sum budget)
    std::string attribute;
    double actual = 0.0;
    double limit = 0.0;
    std::string message;
};

class InterlockBook {
public:
    bool add(InterlockRule rule, bool replace = false);
    bool remove(int id);
    bool setEnabled(int id, bool enabled);
    bool setLimit(int id, double limit);
    [[nodiscard]] const InterlockRule* find(int id) const;
    [[nodiscard]] std::vector<InterlockRule> list() const;  // by id
    [[nodiscard]] std::size_t size() const { return rules_.size(); }
    void clear() { rules_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // RateLimit rules are evaluated only when dtSeconds > 0 and a
    // previous value exists for the key.
    [[nodiscard]] std::vector<InterlockViolation> evaluate(
        const ValueMap& values, const ValueMap& previous = {},
        double dtSeconds = 0.0) const;
    [[nodiscard]] bool compliant(const ValueMap& values,
                                 const ValueMap& previous = {},
                                 double dtSeconds = 0.0) const {
        return evaluate(values, previous, dtSeconds).empty();
    }
    // Nearest compliant map: caps/conditional caps cut, floors lift,
    // rate limits move at most limit*dt from previous, sum budgets
    // scale their fixtures proportionally. When a floor and a cap
    // conflict the cap wins (safety first). Keys are never added or
    // removed.
    [[nodiscard]] ValueMap clamp(const ValueMap& values,
                                 const ValueMap& previous = {},
                                 double dtSeconds = 0.0) const;
    // Clamp a resolved map in place (provenance kept).
    void applyToResolved(ResolvedMap& resolved,
                         const ValueMap& previous = {},
                         double dtSeconds = 0.0) const;
    // Remaining budget/cap headroom for one rule (negative = over).
    // nullopt for unknown/disabled rule or a kind with no headroom
    // notion (floor/rate).
    [[nodiscard]] std::optional<double> headroom(const ValueMap& values,
                                                 int ruleId) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, InterlockRule>& rules() const {
        return rules_;
    }
    void setRules(std::map<int, InterlockRule> r) { rules_ = std::move(r); }
private:
    std::map<int, InterlockRule> rules_;
    InterlockRule* findMut(int id);
};

// ============================================================== recorder
struct RecordedSnapshot {
    double atSeconds = 0.0;
    std::string label;
    prog2::ProgrammerState state;
    bool operator==(const RecordedSnapshot&) const = default;
    [[nodiscard]] std::size_t activeValueCount() const;
};

struct RecorderStats {
    std::size_t snapshots = 0;
    double duration = 0.0;
    std::size_t fixturesTouched = 0;
    std::size_t peakValues = 0;      // max active values in a snapshot
    double totalTravel = 0.0;        // sum of |delta| between snapshots
    std::map<std::string, std::size_t> attributeChanges;
};

class SessionRecorder {
public:
    // Recording at an existing time replaces that snapshot.
    bool record(double atSeconds, std::string label,
                prog2::ProgrammerState state);
    bool captureFrom(const prog2::ProgrammerDesk& desk, double atSeconds,
                     std::string label = "");
    bool removeAt(double atSeconds);
    void clear() { snapshots_.clear(); }
    [[nodiscard]] std::size_t size() const { return snapshots_.size(); }
    [[nodiscard]] std::vector<RecordedSnapshot> list() const;  // time order
    [[nodiscard]] std::optional<double> firstTime() const;
    [[nodiscard]] std::optional<double> lastTime() const;
    [[nodiscard]] double duration() const;  // last - first, 0 if < 2

    // Interpolated active values at a time: linear between the
    // surrounding snapshots (a key on one side only fades from/to
    // 0), clamped to the ends. With loop, time wraps over
    // [first, last] and the last snapshot fades back to the first
    // across the wrap segment of length `wrapSeconds` (default: the
    // mean snapshot gap, or 1s). Empty recorder -> {}.
    [[nodiscard]] ValueMap sample(double atSeconds, bool loop = false,
                                  double wrapSeconds = 0.0) const;
    // Selection of the latest snapshot at/before the time (first
    // snapshot's selection before it). Empty recorder -> {}.
    [[nodiscard]] std::vector<FixtureId> selectionAt(double atSeconds) const;
    [[nodiscard]] std::optional<RecordedSnapshot> nearest(
        double atSeconds) const;

    // Keep snapshots inside [from, to]; optionally rebase so `from`
    // becomes 0. Returns how many were dropped.
    std::size_t trim(double from, double to, bool rebase = true);
    bool shiftTimes(double deltaSeconds);  // refused if any goes < 0
    bool scaleTimes(double factor);        // factor > 0, around first
    [[nodiscard]] RecorderStats stats() const;
    // Gaps longer than maxGapSeconds, empty snapshots, duplicate
    // labels. Empty = healthy.
    [[nodiscard]] std::vector<std::string> validate(
        double maxGapSeconds = 300.0) const;
    // One block cue per snapshot (tracked state == snapshot), labels
    // carried over, numbers startNumber, +step each.
    [[nodiscard]] prog6::CueSheet toCueSheet(double startNumber = 1.0,
                                             double step = 1.0) const;

    [[nodiscard]] const std::map<double, RecordedSnapshot>& snapshots() const {
        return snapshots_;
    }
    void setSnapshots(std::map<double, RecordedSnapshot> s) {
        snapshots_ = std::move(s);
    }
private:
    std::map<double, RecordedSnapshot> snapshots_;  // key: atSeconds
};

// ============================================================ 3-way merge
enum class MergeStrategy { Ours, Theirs, Max, Min, Average, Manual };
std::string mergeStrategyName(MergeStrategy s);
std::optional<MergeStrategy> mergeStrategyFromName(const std::string& name);
enum class MergeSide { Base, Ours, Theirs };

struct MergeConflict {
    FixtureId fixture = 0;
    std::string attribute;
    std::optional<double> base, ours, theirs;  // active values
    bool operator==(const MergeConflict&) const = default;
};

struct MergeOptions {
    MergeStrategy strategy = MergeStrategy::Ours;
    // Manual (and override for any strategy): per-key side choice.
    std::map<std::pair<FixtureId, std::string>, MergeSide> resolutions;
    bool mergeSelection = true;  // false keeps ours' selection
};

struct MergeResult {
    prog2::ProgrammerState state;
    std::vector<MergeConflict> conflicts;
    std::size_t autoMerged = 0;  // keys changed on exactly one side
    std::size_t unchanged = 0;
    [[nodiscard]] bool clean() const { return conflicts.empty(); }
};

// Entry-level merge: a key changed on one side only takes that side
// (including deletion); changed on both sides to the same entry is
// clean; changed differently is a conflict resolved by the strategy
// (Max/Min/Average act on the value, timing from ours; Manual with
// no per-key resolution keeps ours and still reports the conflict).
// Selection: (ours n theirs) u (ours - base) u (theirs - base),
// ours order first, then theirs-only additions in theirs order.
MergeResult mergeStates(const prog2::ProgrammerState& base,
                        const prog2::ProgrammerState& ours,
                        const prog2::ProgrammerState& theirs,
                        const MergeOptions& options = {});

// Write a merge result into the desk's active programmer (blind-
// aware, park-aware: parked keys keep their current entry and are
// counted skipped; selection replaced). One undo step.
EditReport applyMerge(prog2::ProgrammerDesk& desk, const MergeResult& result);

// ---------------------------------------------------------------- facade
struct TriggerFireReport {
    std::vector<int> fired;        // event ids, firing order
    std::size_t applied = 0;       // values written by fired actions
    std::vector<std::string> failures;
    [[nodiscard]] bool ok() const { return failures.empty(); }
};

// Owns the prog6 desk plus triggers, macros, interlocks, recorder.
// Resolution: prog6 (calibration overlay, park raw) then interlock
// clamp LAST (safety overrides park, see header note).
class Prog7Desk {
public:
    prog6::Prog6Desk prog6;
    TriggerList triggers;
    MacroBook macros;
    InterlockBook interlocks;
    SessionRecorder recorder;

    Prog7Desk() = default;

    MacroRunReport runMacro(
        int id, const std::map<std::string, double>& variables = {},
        bool atomic = true);
    // Fire every trigger the chase clock crosses prev -> now (loop
    // wrap when loopDuration > 0). Cue/look/macro/blackout actions
    // apply to the desk in firing order; a missing target is a
    // recorded failure, later triggers still fire. Blackout zeroes
    // every active dimmer entry (selection dimmers when none).
    TriggerFireReport fireTriggers(double prev, double now,
                                   double loopDuration = 0.0);
    bool recordSnapshot(double atSeconds, std::string label = "");
    // Merge three states and apply the result to the desk.
    EditReport mergeInto(const prog2::ProgrammerState& base,
                         const prog2::ProgrammerState& ours,
                         const prog2::ProgrammerState& theirs,
                         const MergeOptions& options = {},
                         MergeResult* resultOut = nullptr);
    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const;
    // Like resolve(), plus rate-limit interlocks against the output
    // of the previous resolveRate call (dtSeconds since then). The
    // first call has no previous output, so rates do not bind.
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
};

} // namespace lumen::prog7
