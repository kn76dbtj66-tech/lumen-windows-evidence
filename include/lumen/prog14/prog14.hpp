#pragma once
// LUMEN prog14 — console programmer depth layer (depth 14).
//
// Five axes, deepened on top of prog13 (relative offsets / cue
// parts / fixture aliases / programmer checks / mirror pairs),
// prog12 (selection expressions / value shaping / timing
// distribution / statistics / fixture tags), prog11 (home values /
// operator value entry / snapshots+diff / clone-move-swap-shift /
// query), prog10 (channel functions / HTP-LTP merge / recents /
// timing palettes / operator profiles), prog9 (clipboard /
// filters / fixture sheet / preset links / locks), prog8
// (chasers / dependencies / reference index / fade planner /
// generative tools), prog7 (timecode / macros / interlocks /
// recorder / merge), prog6 (cue sheet / remap / calibration /
// audit / looks), prog5 (worlds / transforms / knockout / morph /
// history), prog4 (preset pools / groups / selection grid), prog3
// (encoder banks / presets / blind / fan-align) and prog2
// (programmer desk / park / highlight / store modes):
//
//  1. 16-bit coarse/fine pairs: pan/pan-fine style attribute
//     pairs combined to a 0..65535 count, split back, set or
//     nudged by counts on the selection, with orphan-fine /
//     missing-fine reporting. Prog11 value entry types one
//     attribute at a time; a pair is one logical parameter whose
//     two bytes must move together (optionally inverted).
//  2. Tracking preview: an ordered cue list whose state at any
//     cue is inherited from earlier cues (tracking), with block
//     cues that stop inheritance, disabled cues, per-value
//     provenance (which cue a tracked value came from) and
//     diffs between cue states. Prog6's cue sheet lists cues;
//     this computes what each cue actually looks like tracked.
//  3. Selection step-through: a cursor walking an ordered
//     fixture list (next/previous, step size, wrap or clamp,
//     visited marks, progress, batches, deterministic shuffle)
//     for focusing/checking fixtures one by one. Distinct from
//     prog2 highlight stepping (output) and prog12 expressions
//     (building a selection): this walks a selection over time.
//  4. Sub-fixture cells: a fixture split into cells (pixel bars,
//     multi-cell fixtures) with per-cell attribute values,
//     patterns (odd/even/checker/halves), gradients, and
//     collapse-to-parent / expand-from-parent aggregation.
//     Led modules model pixel output; this is the programmer
//     side — cells are edited, then collapsed to the parent
//     attribute through the normal guarded write path.
//  5. Value provenance: per fixture/attribute, which source
//     last wrote the value (manual, preset, effect, mirror,
//     tracked recall, ...), with a logical clock, bounded
//     history, per-source counts and staleness queries. Prog5's
//     journal records events; this indexes the last writer of
//     every key so "where did this value come from?" is one
//     lookup. Facade writes record only keys that pass the
//     park/lock/profile guards, so provenance never claims a
//     write that was refused.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing
// here transmits anywhere. Desk edits are blind-aware, park-aware,
// lock-aware, profile-aware and one undo step where they touch
// programmer values. Resolution delegates to prog13 unchanged (the
// prog7 safety interlocks still run last).
#include "lumen/prog13/prog13.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace lumen::prog14 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::FeatureGroup;

// Guarded-edit outcome for this layer: prog13's report unchanged.
struct EditReport14 {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t skippedDenied = 0;  // active operator profile refused
    std::size_t skippedOther = 0;   // no entry / invalid input / ...
    std::size_t removed = 0;
    std::size_t shaped = 0;  // values moved by a prog12 shaping rule
    bool blind = false;
    [[nodiscard]] std::size_t skipped() const {
        return skippedParked + skippedLocked + skippedDenied + skippedOther;
    }
};

// ==================================================== coarse/fine pairs
// One logical 16-bit parameter: coarse byte + fine byte, each a
// normal 0..1 attribute. Count = coarseByte*256 + fineByte where
// byte = round(clamp01(value)*255); inverted pairs count down
// from 65535 (count = 65535 - raw).
struct AttributePair {
    std::string coarse;  // normalised
    std::string fine;    // normalised, != coarse
    bool inverted = false;
    bool operator==(const AttributePair&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class PairBook {
public:
    // Register a pair. An attribute already used (as coarse or
    // fine) by another pair is refused unless replace, which
    // dissolves the conflicting pair(s) first.
    bool add(const std::string& coarse, const std::string& fine,
             bool inverted = false, bool replace = false);
    bool add(AttributePair pair, bool replace = false);
    bool removeByCoarse(const std::string& coarse);
    bool removeByFine(const std::string& fine);
    void clear() { pairs_.clear(); }
    [[nodiscard]] const AttributePair* findByCoarse(
        const std::string& coarse) const;
    [[nodiscard]] const AttributePair* findByFine(
        const std::string& fine) const;
    [[nodiscard]] bool isCoarse(const std::string& attribute) const {
        return findByCoarse(attribute) != nullptr;
    }
    [[nodiscard]] bool isFine(const std::string& attribute) const {
        return findByFine(attribute) != nullptr;
    }
    [[nodiscard]] std::vector<AttributePair> list() const;  // by coarse
    [[nodiscard]] std::vector<AttributePair> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return pairs_.size(); }
    // pan/pan-fine and tilt/tilt-fine. Returns pairs added.
    std::size_t useConventionPairs();

    // Pure count maths. Non-finite values read as 0; counts clamp
    // to 0..65535.
    [[nodiscard]] static int combine(const AttributePair& pair,
                                     double coarseValue, double fineValue);
    [[nodiscard]] static std::pair<double, double> split(
        const AttributePair& pair, int count);
    // Count for one fixture in a value map. Needs the coarse key;
    // a missing fine key reads as byte 0.
    [[nodiscard]] std::optional<int> combinedFor(
        const ValueMap& values, FixtureId fixture,
        const std::string& coarse) const;
    // Value map writing `count` to one fixture's pair, or nudging
    // every listed fixture by deltaCounts from its current count
    // in `values` (fixtures with no coarse key are skipped).
    [[nodiscard]] ValueMap planSet(FixtureId fixture,
                                   const std::string& coarse,
                                   int count) const;
    [[nodiscard]] ValueMap planAdjust(const ValueMap& values,
                                      const std::vector<FixtureId>& fixtures,
                                      const std::string& coarse,
                                      int deltaCounts) const;
    // Keys in `values` that are a fine attribute with no coarse
    // sibling, and coarse keys with no fine sibling. Sorted.
    [[nodiscard]] std::vector<std::pair<FixtureId, std::string>> orphanFine(
        const ValueMap& values) const;
    [[nodiscard]] std::vector<std::pair<FixtureId, std::string>> missingFine(
        const ValueMap& values) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::string, AttributePair>& all() const {
        return pairs_;  // coarse -> pair
    }
    void setAll(std::map<std::string, AttributePair> all);
private:
    std::map<std::string, AttributePair> pairs_;
};

// ====================================================== tracking preview
struct TrackedCue {
    int id = 0;              // > 0
    std::string name;        // unique, case-insensitive
    ValueMap values;         // what this cue itself sets
    bool block = false;      // stop tracking: state restarts here
    bool enabled = true;     // disabled cues contribute nothing
    bool locked = false;
    std::string notes;
    bool operator==(const TrackedCue&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

// One value in a tracked state, with where it came from.
struct TrackedValue {
    double value = 0.0;
    int sourceCueId = 0;  // cue that set it
    bool tracked = false; // source is an earlier cue, not this one
    bool operator==(const TrackedValue&) const = default;
};
using TrackedMap =
    std::map<FixtureId, std::map<std::string, TrackedValue>>;

struct TrackingDiff {
    ValueMap changed;  // keys whose value differs (or is new) in b
    std::vector<std::pair<FixtureId, std::string>> removed;  // only in a
};

class TrackingBook {
public:
    bool add(TrackedCue cue, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);
    bool rename(int id, std::string name);
    bool setBlock(int id, bool block);
    bool setEnabled(int id, bool enabled);
    bool setLocked(int id, bool locked);
    bool duplicate(int id, int newId, std::string name);
    // Move a cue to a new position in the order (0-based, clamped).
    bool move(int id, std::size_t newIndex);
    [[nodiscard]] const TrackedCue* find(int id) const;
    [[nodiscard]] const TrackedCue* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<TrackedCue> list() const;  // cue order
    [[nodiscard]] std::vector<TrackedCue> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return order_.size(); }
    void clear() {
        cues_.clear();
        order_.clear();
    }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    [[nodiscard]] std::optional<std::size_t> indexOf(int id) const;

    // Tracked state at a cue: every enabled cue up to and
    // including it applied in order; a block cue first clears
    // everything tracked from before. Unknown id -> empty. A
    // disabled cue contributes nothing (state as before it).
    [[nodiscard]] TrackedMap stateAt(int id) const;
    [[nodiscard]] ValueMap valuesAt(int id) const;
    // What the cue itself sets (empty when disabled/unknown).
    [[nodiscard]] ValueMap changesAt(int id) const;
    // Keys that would change going from state a to state b.
    // Removed keys happen when a block cue drops tracked values.
    [[nodiscard]] TrackingDiff diffBetween(int a, int b) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::vector<int>& order() const { return order_; }
    [[nodiscard]] const std::map<int, TrackedCue>& cues() const {
        return cues_;
    }
    void setAll(std::vector<TrackedCue> cues);  // in cue order
private:
    std::map<int, TrackedCue> cues_;
    std::vector<int> order_;
    TrackedCue* findMut(int id);
};

// ================================================= selection step-through
class StepBook {
public:
    bool wrap = true;    // walk past the end back to the start
    int stepSize = 1;    // fixtures per next/previous, >= 1

    // Load an ordered list (invalid/duplicate ids dropped).
    // Cursor and visited marks reset.
    void setOrder(std::vector<FixtureId> order);
    [[nodiscard]] const std::vector<FixtureId>& order() const {
        return order_;
    }
    [[nodiscard]] std::size_t size() const { return order_.size(); }
    [[nodiscard]] bool empty() const { return order_.empty(); }
    void clear();

    // Land on the first fixture (or `index`, clamped), marking it
    // visited. Returns the fixture, or nullopt when empty.
    std::optional<FixtureId> start(std::size_t index = 0);
    // Move by stepSize. From no cursor, next() starts at the
    // first fixture and previous() at the last. With wrap off,
    // moving past an end returns nullopt and the cursor stays.
    std::optional<FixtureId> next();
    std::optional<FixtureId> previous();
    std::optional<FixtureId> jumpTo(FixtureId fixture);
    std::optional<FixtureId> jumpToIndex(std::size_t index);
    [[nodiscard]] std::optional<FixtureId> current() const;
    [[nodiscard]] std::optional<std::size_t> cursorIndex() const {
        return cursor_;
    }
    bool setStepSize(int step);  // finite range 1..1000, clamped

    [[nodiscard]] const std::set<FixtureId>& visited() const {
        return visited_;
    }
    [[nodiscard]] bool isVisited(FixtureId fixture) const {
        return visited_.count(fixture) > 0;
    }
    [[nodiscard]] std::vector<FixtureId> unvisited() const;  // in order
    [[nodiscard]] double progress() const;  // visited / size, 0..1
    void resetVisited(bool keepCursor = true);
    // First unvisited fixture in order, landed on; nullopt if all
    // visited (or empty).
    std::optional<FixtureId> nextUnvisited();

    void reverse();              // cursor follows its fixture
    void rotate(int steps);      // order rotates, cursor follows
    void shuffle(unsigned seed); // deterministic; cursor follows
    // Consecutive chunks of `size` (last may be short).
    [[nodiscard]] std::vector<std::vector<FixtureId>> batches(
        std::size_t size) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    void setAll(std::vector<FixtureId> order,
                std::optional<std::size_t> cursor, bool wrap, int stepSize,
                std::set<FixtureId> visited);
private:
    std::vector<FixtureId> order_;
    std::optional<std::size_t> cursor_;
    std::set<FixtureId> visited_;
    std::optional<FixtureId> land(std::size_t index);
};

// ==================================================== sub-fixture cells
struct CellLayout {
    FixtureId fixture = 0;
    int cells = 1;     // 1..1024
    int columns = 0;   // 0 = single row; else 1..cells
    bool operator==(const CellLayout&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

enum class CellPattern { All, Odd, Even, Checker, FirstHalf, SecondHalf };
std::string cellPatternName(CellPattern p);
std::optional<CellPattern> cellPatternFromName(const std::string& name);

enum class CellAggregate { Average, Max, Min, First };
std::string cellAggregateName(CellAggregate a);
std::optional<CellAggregate> cellAggregateFromName(const std::string& name);

class CellBook {
public:
    // Define (or resize) a fixture's cells. Values on cells that
    // no longer exist are dropped. False for invalid input.
    bool setLayout(FixtureId fixture, int cells, int columns = 0);
    bool removeLayout(FixtureId fixture);  // drops its cell values
    [[nodiscard]] const CellLayout* layoutOf(FixtureId fixture) const;
    [[nodiscard]] std::vector<CellLayout> layouts() const;  // by fixture
    [[nodiscard]] std::size_t layoutCount() const { return layouts_.size(); }
    void clear() {
        layouts_.clear();
        values_.clear();
    }

    bool setCell(FixtureId fixture, int cell, const std::string& attribute,
                 double value);
    [[nodiscard]] std::optional<double> cellValue(
        FixtureId fixture, int cell, const std::string& attribute) const;
    bool clearCell(FixtureId fixture, int cell,
                   const std::string& attribute);
    std::size_t clearFixture(FixtureId fixture);
    std::size_t clearAttribute(const std::string& attribute);
    [[nodiscard]] std::size_t valueCount() const { return values_.size(); }
    // Per-cell values for one attribute, nullopt where unset.
    [[nodiscard]] std::vector<std::optional<double>> cellValues(
        FixtureId fixture, const std::string& attribute) const;
    [[nodiscard]] std::set<std::string> attributesOf(
        FixtureId fixture) const;

    // Cell indices a pattern selects (odd/even are 1-based cell
    // numbers; checker alternates by row+column; halves split at
    // cells/2, first half takes the extra cell when odd).
    [[nodiscard]] std::vector<int> cellsMatching(FixtureId fixture,
                                                 CellPattern pattern) const;
    // Write a value to every pattern cell / a linear gradient
    // across all cells. Returns cells written.
    std::size_t applyPattern(FixtureId fixture, const std::string& attribute,
                             double value, CellPattern pattern);
    std::size_t applyGradient(FixtureId fixture,
                              const std::string& attribute, double from,
                              double to);

    // Aggregate present cells of one attribute; nullopt when no
    // cell holds it. First = lowest-numbered present cell.
    [[nodiscard]] std::optional<double> aggregate(
        FixtureId fixture, const std::string& attribute,
        CellAggregate mode = CellAggregate::Average) const;
    // Parent values for every layout fixture holding the
    // attribute in any cell.
    [[nodiscard]] ValueMap planCollapse(
        const std::string& attribute,
        CellAggregate mode = CellAggregate::Average) const;
    // Push parent values from `values` out to every cell of the
    // matching layout fixtures. Returns cells written.
    std::size_t expandFrom(const ValueMap& values,
                           const std::string& attribute);
    [[nodiscard]] std::vector<std::string> validate() const;

    using CellKey = std::tuple<FixtureId, int, std::string>;
    [[nodiscard]] const std::map<FixtureId, CellLayout>& layoutMap() const {
        return layouts_;
    }
    [[nodiscard]] const std::map<CellKey, double>& values() const {
        return values_;
    }
    void setAll(std::map<FixtureId, CellLayout> layouts,
                std::map<CellKey, double> values);
private:
    std::map<FixtureId, CellLayout> layouts_;
    std::map<CellKey, double> values_;
};

// ===================================================== value provenance
enum class ProvenanceSource {
    Manual,
    Preset,
    Effect,
    Clone,
    Mirror,
    Relative,
    Pair,
    Cell,
    Tracked,
    Imported,
    Unknown
};
std::string provenanceSourceName(ProvenanceSource s);
std::optional<ProvenanceSource> provenanceSourceFromName(
    const std::string& name);

struct ProvenanceRecord {
    FixtureId fixture = 0;
    std::string attribute;  // normalised
    ProvenanceSource source = ProvenanceSource::Unknown;
    std::string label;      // preset name, cue name, free text
    long long tick = 0;     // logical clock, strictly increasing
    double value = 0.0;     // value as written (pre-shaping intent)
    bool operator==(const ProvenanceRecord&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class ProvenanceBook {
public:
    std::size_t historyLimit = 1000;  // oldest history drops past this

    // Record one write; tick = ++clock. False for invalid
    // fixture/attribute or a non-finite value.
    bool record(FixtureId fixture, const std::string& attribute,
                ProvenanceSource source, const std::string& label,
                double value);
    std::size_t recordMap(const ValueMap& values, ProvenanceSource source,
                          const std::string& label);
    [[nodiscard]] std::optional<ProvenanceRecord> latestFor(
        FixtureId fixture, const std::string& attribute) const;
    [[nodiscard]] std::optional<ProvenanceSource> sourceOf(
        FixtureId fixture, const std::string& attribute) const;
    // Full history for one key, oldest first.
    [[nodiscard]] std::vector<ProvenanceRecord> historyFor(
        FixtureId fixture, const std::string& attribute) const;
    [[nodiscard]] std::vector<ProvenanceRecord> latestBySource(
        ProvenanceSource source) const;  // by fixture, then attribute
    [[nodiscard]] std::map<std::string, std::size_t> countsBySource() const;
    [[nodiscard]] std::set<FixtureId> fixturesFrom(
        ProvenanceSource source) const;
    // Latest records at or before `tick` (stale writers), oldest
    // first.
    [[nodiscard]] std::vector<ProvenanceRecord> staleBefore(
        long long tick) const;
    [[nodiscard]] long long clock() const { return clock_; }
    [[nodiscard]] std::size_t size() const { return latest_.size(); }
    [[nodiscard]] std::size_t historySize() const { return history_.size(); }
    std::size_t clearFixture(FixtureId fixture);  // latest + history
    void clear() {
        latest_.clear();
        history_.clear();
    }
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::pair<FixtureId, std::string>,
                                 ProvenanceRecord>&
    latest() const {
        return latest_;
    }
    [[nodiscard]] const std::vector<ProvenanceRecord>& history() const {
        return history_;
    }
    void setAll(long long clock,
                std::map<std::pair<FixtureId, std::string>, ProvenanceRecord>
                    latest,
                std::vector<ProvenanceRecord> history);
private:
    long long clock_ = 0;
    std::map<std::pair<FixtureId, std::string>, ProvenanceRecord> latest_;
    std::vector<ProvenanceRecord> history_;
};

// ----------------------------------------------------------------- facade
// Owns the prog13 desk plus pairs, tracking, stepper, cells and
// provenance. Guarded edits honour park, prog9 locks and the
// prog10 operator profile (via prog13), are blind-aware, journal
// into the prog5 journal and are one undo step where they touch
// programmer values. Writes record provenance for guard-passing
// keys only. Resolution delegates to prog13.
class Prog14Desk {
public:
    prog13::Prog13Desk prog13;
    PairBook pairs;
    TrackingBook tracking;
    StepBook stepper;
    CellBook cells;
    ProvenanceBook provenance;

    Prog14Desk() = default;

    EditReport14 setAttribute(const std::string& attribute, double value,
                              double fade = 0.0, double delay = 0.0);
    EditReport14 applyValues(const ValueMap& values, bool merge = true,
                             ProvenanceSource source =
                                 ProvenanceSource::Manual,
                             const std::string& label = "");

    // 16-bit pairs against the selection / programmer. Setting a
    // count writes coarse+fine; adjusting nudges from each
    // fixture's current count (missing coarse counts skippedOther).
    EditReport14 setPairSelection(const std::string& coarse, int count);
    EditReport14 adjustPairSelection(const std::string& coarse,
                                     int deltaCounts);
    [[nodiscard]] std::vector<std::optional<int>> combinedSelection(
        const std::string& coarse) const;

    // Tracking against the programmer: capture active values as a
    // cue; recall a cue's tracked state through the guarded path.
    bool captureProgrammerAsCue(int id, const std::string& name,
                                bool block = false, bool replace = false);
    EditReport14 recallTracked(int cueId, bool merge = true);

    // Step-through against the selection. stepNext/stepPrevious
    // land and (by default) select just that fixture, ready to
    // focus. selectBatch/selectUnvisited select those fixtures.
    std::size_t loadSelectionIntoStepper();
    std::optional<FixtureId> stepNext(bool selectCurrent = true);
    std::optional<FixtureId> stepPrevious(bool selectCurrent = true);
    std::optional<FixtureId> stepStart(bool selectCurrent = true);
    std::size_t selectBatch(std::size_t batchIndex, std::size_t batchSize);
    std::size_t selectUnvisited();

    // Cells against the programmer: collapse aggregates into the
    // parent attribute (guarded); expand pushes current parent
    // values out to cells of layout fixtures.
    EditReport14 collapseCells(
        const std::string& attribute,
        CellAggregate mode = CellAggregate::Average);
    std::size_t expandProgrammerToCells(const std::string& attribute);

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const {
        return prog13.resolve(base, previewBlind);
    }
    ResolvedMap resolveRate(const ValueMap& base, double dtSeconds,
                            bool previewBlind = false) {
        return prog13.resolveRate(base, dtSeconds, previewBlind);
    }
    void resetRateMemory() { prog13.resetRateMemory(); }
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog13.outputValues(base, previewBlind);
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    prog2::ProgrammerDesk& desk();
    [[nodiscard]] const prog2::ProgrammerDesk& desk() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
    // True when a write of this (shaped) value would pass park /
    // lock / profile guards — the provenance honesty check.
    [[nodiscard]] bool passesGuards(FixtureId fixture,
                                    const std::string& attribute,
                                    double value) const;
    EditReport14 writeValues(const ValueMap& values, bool merge,
                             ProvenanceSource source,
                             const std::string& label);
};

} // namespace lumen::prog14
