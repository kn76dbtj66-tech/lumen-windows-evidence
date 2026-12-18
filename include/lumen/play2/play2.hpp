#pragma once
// LUMEN play2: cue-list editing, timing defaults, executor pages.
//
// The *editing* layer above lumen::playback2 (the runtime engine). Where
// playback2 cues carry fully-resolved timing, play2 cue entries carry a
// sparse TimingPatch: every field may be left unset and is then inherited
//   builtin -> show defaults -> cue-list defaults -> cue patch
// (per-attribute-class overrides inherit the same way, field by field).
// resolveTiming() reports the provenance of every field, so a UI / AI
// explain hook can answer "why is this fade 3 s?".
//
// CueList editing ops are atomic (validate first, mutate after: a failed
// op changes nothing and does not touch undo history), keep entries sorted
// by fractional cue number, and are undoable (bounded snapshot history,
// transactions coalesce a batch into one undo step).
//
// PageBank is the editable executor-page layout: named/coloured pages of
// slots, executor defaults, copy/move/swap at slot and page level, batch
// assignment, layout templates, validation, and load/apply against a
// playback2::PlaybackEngine. It holds configuration only -- no playback
// state, no DMX, no physical output (demo-mode safe by construction).
//
// Everything is copyable and deterministic; no wall clock, no threads.
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play2 {

namespace pb = playback2;
using Status = pb::Status;
using ParamId = pb::ParamId;
using AttrClass = pb::AttrClass;
using ValueMap = pb::ValueMap;
using Curve = pb::Curve;
using CueTiming = pb::CueTiming;
using ClassTiming = pb::ClassTiming;
using TriggerMode = pb::TriggerMode;
using ExecId = pb::ExecId;
using ExecutorConfig = pb::ExecutorConfig;

inline constexpr double kMaxCueNumber = 100000.0;
inline constexpr double kMaxTimingSec = 3600.0;
inline constexpr std::size_t kMaxUndoDepth = 128;

enum class DuplicatePolicy { Reject, Replace };

// ------------------------------------------------------------ timing patch
// Sparse timing: unset fields inherit. followTime < 0 means "no follow"
// (an explicit value, distinct from unset). trigger/timecode likewise.
struct TimingPatch {
    std::optional<double> delayIn, fadeIn, delayOut, fadeOut;
    std::optional<Curve> curveIn, curveOut;
    std::map<AttrClass, ClassTiming> perClass;
    std::optional<double> followTime;
    std::optional<TriggerMode> trigger;
    std::optional<double> timecodeSec;

    [[nodiscard]] bool empty() const;
    // Overlay `other` on top of this (other's set fields win, perClass
    // merges field by field). Returns *this for chaining.
    TimingPatch& overlay(const TimingPatch& other);
    [[nodiscard]] Status validate() const;
    // Every field of `t` becomes explicit (used when importing a runtime
    // sequence and when baking defaults into a cue).
    static TimingPatch fromTiming(const CueTiming& t);
    bool operator==(const TimingPatch&) const;  // exact, incl. curves
};

struct TimingDefaults {
    std::string name = "Defaults";
    TimingPatch timing;
    [[nodiscard]] Status validate() const { return timing.validate(); }
    // Named starting points (original values, console-agnostic).
    static TimingDefaults builtin();    // all zero / linear (snap)
    static TimingDefaults snap();       // 0 s, snap curves
    static TimingDefaults theatrical(); // 3 s in / 3 s out, ease in-out
    static TimingDefaults concert();    // 0.5 s in / 1 s out, ease-out
    static TimingDefaults slowFade();   // 10 s in / 10 s out, sine
    static TimingDefaults followShow(); // theatrical + 2 s follow
};

enum class TimingSource { Builtin, Show, List, Cue };
const char* toString(TimingSource s);

struct ResolvedTiming {
    CueTiming timing;
    // Field name ("fadeIn", "curveOut", "perClass.color.fadeIn", ...) ->
    // which layer supplied it. Unset per-class fields are absent (they
    // fall back to the cue-level field at playback).
    std::map<std::string, TimingSource> provenance;
    [[nodiscard]] std::string explain() const;  // "fadeIn=3 (list), ..."
};

// Layered resolution. Any layer may be an empty patch.
[[nodiscard]] ResolvedTiming resolveTiming(const TimingPatch& show,
                                           const TimingPatch& list,
                                           const TimingPatch& cue);
[[nodiscard]] ResolvedTiming resolveTiming(const TimingDefaults& show,
                                           const TimingDefaults& list,
                                           const TimingPatch& cue);

struct EffectiveClassTiming {
    double delayIn = 0, fadeIn = 0, delayOut = 0, fadeOut = 0;
    Curve curveIn, curveOut;
};
// Cue-level timing with the per-class override applied (what playback
// actually uses for a parameter of class `cls`).
[[nodiscard]] EffectiveClassTiming effectiveFor(const CueTiming& t, AttrClass cls);

// ---------------------------------------------------------------- cue entry
struct CueEntry {
    double number = 1.0;  // fractional, > 0, unique within the list
    std::string name;
    std::string note;   // editor metadata (not exported to playback2::Cue)
    std::string color;  // editor metadata, free-form label colour
    ValueMap values;
    TimingPatch timing;  // sparse: unset inherits from defaults
    bool block = false;
    bool enabled = true;  // disabled cues are skipped on export by default
    [[nodiscard]] Status validate() const;
};

struct CueFilter {
    std::string nameContains;  // case-insensitive substring, "" = any
    std::optional<ParamId> hasParam;
    std::optional<bool> block;
    std::optional<bool> enabled;
    std::optional<TriggerMode> trigger;  // resolved trigger
};

struct CueListStats {
    std::size_t cues = 0, enabledCues = 0, blockCues = 0, followCues = 0;
    std::size_t distinctParams = 0;
    double firstNumber = -1, lastNumber = -1;
    // Sum over enabled cues of max(delayIn+fadeIn, delayOut+fadeOut) plus
    // follow waits: a rough "if played straight through" duration.
    double estimatedDurationSec = 0;
};

// ------------------------------------------------------------------ cue list
class CueList {
public:
    int id = 1;
    std::string name = "Cue List";
    bool tracking = true;
    bool loop = false;
    TimingDefaults defaults;  // list layer of timing inheritance

    CueList() = default;
    CueList(int listId, std::string listName) : id(listId), name(std::move(listName)) {}

    // ---- read ----
    [[nodiscard]] const std::vector<CueEntry>& entries() const { return entries_; }
    [[nodiscard]] std::size_t size() const { return entries_.size(); }
    [[nodiscard]] bool empty() const { return entries_.empty(); }
    [[nodiscard]] const CueEntry* find(double number) const;
    [[nodiscard]] std::optional<std::size_t> indexOf(double number) const;
    [[nodiscard]] std::optional<double> nextNumber(double after) const;
    [[nodiscard]] std::optional<double> prevNumber(double before) const;
    // Midpoint suggestion for an insert; fails when neighbours are too
    // close to split (renumber first) or at the number ceiling.
    [[nodiscard]] std::optional<double> suggestAfter(double number) const;
    [[nodiscard]] std::optional<double> suggestBefore(double number) const;
    [[nodiscard]] std::vector<double> numbers() const;
    [[nodiscard]] std::vector<double> search(const CueFilter& filter,
                                             const TimingDefaults& show = {}) const;
    [[nodiscard]] CueListStats stats(const TimingDefaults& show = {}) const;
    [[nodiscard]] std::vector<std::string> validate(const TimingDefaults& show = {}) const;
    [[nodiscard]] std::string describe(const TimingDefaults& show = {}) const;

    // ---- single-cue editing (all atomic, all undoable) ----
    Status add(CueEntry entry, DuplicatePolicy policy = DuplicatePolicy::Reject);
    // Insert with an auto-suggested number when entry.number <= 0.
    Status insertAfter(double after, CueEntry entry);
    Status insertBefore(double before, CueEntry entry);
    Status insertAt(std::size_t index, CueEntry entry);  // explicit number
    Status erase(double number);
    Status eraseRange(double from, double to);  // inclusive, by number
    Status clear();
    // Duplicate under newNumber, or an auto-suggested number after the
    // original when newNumber <= 0. Name gains " copy" unless renamed.
    Status duplicate(double number, double newNumber = -1);
    Status move(double number, double newNumber);  // renumber one cue
    // Reorder relative to a neighbour, auto-assigning a midpoint number.
    Status moveBefore(double number, double target);
    Status moveAfter(double number, double target);
    Status rename(double number, std::string newName);
    Status setNote(double number, std::string note);
    Status setColor(double number, std::string color);
    Status setBlock(double number, bool block);
    Status setEnabled(double number, bool enabled);
    Status setTiming(double number, TimingPatch patch);       // replace patch
    Status patchTiming(double number, const TimingPatch& p);  // overlay
    Status clearTiming(double number);                        // inherit all
    // Bake currently-resolved timing into the cue as explicit fields, so
    // later default changes no longer affect it.
    Status bakeTiming(double number, const TimingDefaults& show = {});
    Status setValue(double number, ParamId param, pb::ParamValue value);
    Status removeValue(double number, ParamId param);
    Status mergeValues(double number, const ValueMap& values);   // overlay
    Status replaceValues(double number, ValueMap values);
    Status clearValues(double number);

    // ---- batch editing (atomic: any bad number fails the whole batch) ----
    Status batchErase(const std::vector<double>& nums);
    Status batchPatchTiming(const std::vector<double>& nums, const TimingPatch& p);
    Status batchClearTiming(const std::vector<double>& nums);
    Status batchBakeTiming(const std::vector<double>& nums,
                           const TimingDefaults& show = {});
    // Multiply set fade/delay fields (and per-class) by `factor`; cues
    // inheriting a field keep inheriting unless bakeFirst.
    Status batchScaleTiming(const std::vector<double>& nums, double factor,
                            bool bakeFirst = false, const TimingDefaults& show = {});
    Status batchSetBlock(const std::vector<double>& nums, bool block);
    Status batchSetEnabled(const std::vector<double>& nums, bool enabled);
    // Pattern tokens: {n} cue number, {i} 1-based batch index, {name} old.
    Status batchRename(const std::vector<double>& nums, const std::string& pattern);
    // Shift numbers by delta; fails atomically on any collision/range.
    Status batchShift(const std::vector<double>& nums, double delta);
    // Renumber every cue start, start+step, ... preserving order.
    Status renumber(double start = 1.0, double step = 1.0);
    [[nodiscard]] std::vector<double> previewRenumber(double start = 1.0,
                                                      double step = 1.0) const;

    // ---- whole-list composition ----
    // Merge `other` in at number+offset. Reject: any collision fails all.
    // Replace: colliding cues are overwritten. Other's defaults are NOT
    // adopted; its cue patches travel with the cues.
    Status merge(const CueList& other, double offset = 0.0,
                 DuplicatePolicy policy = DuplicatePolicy::Reject);
    // Copy of cues in [from,to] as a new list (this list unchanged).
    [[nodiscard]] CueList extractRange(double from, double to, int newId,
                                       std::string newName) const;
    // Move cues >= atNumber into a new list (this list keeps the rest).
    Status splitAt(double atNumber, int newId, std::string newName, CueList& tailOut);
    Status setDefaults(TimingDefaults d);
    Status setTracking(bool t);
    Status setLoop(bool l);

    // ---- playback2 interop ----
    // Resolve timing against show defaults and export. Disabled cues are
    // skipped unless includeDisabled. Note/color/enabled have no runtime
    // counterpart and stay in the editor model.
    [[nodiscard]] pb::Sequence toSequence(const TimingDefaults& show = {},
                                          bool includeDisabled = false) const;
    // Import: runtime timing becomes fully explicit patches.
    static CueList fromSequence(const pb::Sequence& seq);
    // Convenience: export + hand to an engine (replaces same sequence id).
    Status applyToEngine(pb::PlaybackEngine& engine, const TimingDefaults& show = {},
                         bool includeDisabled = false) const;

    // ---- undo / transactions ----
    void beginTransaction();
    void endTransaction();
    Status undo();
    Status redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    void clearHistory();

    // ---- persistence (own versioned text format, strict, atomic) ----
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);  // replaces, undoable

private:
    struct Snapshot {
        int id; std::string name; bool tracking, loop;
        TimingDefaults defaults; std::vector<CueEntry> entries;
    };
    std::vector<CueEntry> entries_;  // invariant: sorted, unique numbers
    std::vector<Snapshot> undo_, redo_;
    int txnDepth_ = 0;
    bool txnCheckpointed_ = false;

    [[nodiscard]] Snapshot snapshot() const;
    void restore(const Snapshot& s);
    void checkpoint();  // call after validation, before mutating
    CueEntry* findMut(double number);
    Status requireCues(const std::vector<double>& nums) const;
};

// ---------------------------------------------------------- executor defaults
struct ExecutorDefaults {
    int priority = pb::kPriorityNormal;
    pb::FaderMode faderMode = pb::FaderMode::Master;
    pb::ButtonMode buttonMode = pb::ButtonMode::Go;
    pb::ReleaseMode releaseMode = pb::ReleaseMode::Fade;
    double releaseFade = 1.0;
    bool autoStart = true, autoStop = true;
    pb::PickupMode pickup = pb::PickupMode::Jump;
    std::optional<double> defaultFade;  // unset = use cue timing
    [[nodiscard]] Status validate() const;
    [[nodiscard]] ExecutorConfig makeConfig(ExecId id, int sequenceId,
                                            std::string name) const;
    void applyTo(ExecutorConfig& cfg) const;  // overwrites the fields above
    static ExecutorDefaults theatrical();  // cue-timing release, pickup
    static ExecutorDefaults busking();     // flash buttons, fast release
};

struct ExecutorSlot {
    std::optional<ExecutorConfig> exec;  // nullopt = empty slot
    std::string label;                   // slot label (falls back to exec name)
    std::string color;
    bool locked = false;  // locked slots refuse edit ops (incl. batch)
    [[nodiscard]] bool empty() const { return !exec.has_value(); }
    [[nodiscard]] std::string displayLabel() const;
};

struct ExecutorPage {
    int number = 1;
    std::string name = "Page 1";
    std::string color;
    std::map<int, ExecutorSlot> slots;  // sparse, slot 1..bank max
    [[nodiscard]] std::size_t occupied() const;
};

// Layout templates: labelled slots with sensible modes, sequenceId 0
// (assign sequences afterwards). Original layouts, no console copying.
[[nodiscard]] ExecutorPage theatricalPageTemplate(int number);
[[nodiscard]] ExecutorPage concertPageTemplate(int number);
[[nodiscard]] ExecutorPage buskingPageTemplate(int number);

// ----------------------------------------------------------------- page bank
class PageBank {
public:
    explicit PageBank(int maxSlotsPerPage = 30, int maxPages = 99);
    ExecutorDefaults defaults;

    [[nodiscard]] int maxSlotsPerPage() const { return maxSlots_; }
    [[nodiscard]] int maxPages() const { return maxPages_; }
    [[nodiscard]] std::vector<ExecutorPage> pages() const;  // sorted
    [[nodiscard]] const ExecutorPage* page(int number) const;
    [[nodiscard]] int currentPage() const { return current_; }
    [[nodiscard]] std::size_t pageCount() const { return pages_.size(); }
    [[nodiscard]] const ExecutorSlot* slot(ExecId id) const;
    [[nodiscard]] std::vector<ExecId> occupiedSlots(int pageNumber) const;
    [[nodiscard]] std::vector<ExecId> emptySlots(int pageNumber) const;
    [[nodiscard]] std::vector<ExecId> findBySequence(int sequenceId) const;
    [[nodiscard]] std::vector<ExecId> findByName(const std::string& contains) const;
    [[nodiscard]] std::vector<ExecId> fixedExecutors() const;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string describe() const;

    // ---- pages ----
    Status addPage(int number, std::string name = "", std::string color = "");
    Status renamePage(int number, std::string name);
    Status setPageColor(int number, std::string color);
    // Refuses a non-empty page unless force; refuses the last page.
    Status removePage(int number, bool force = false);
    Status duplicatePage(int from, int to, bool overwrite = false);
    Status movePage(int from, int to);   // renumber; target must be free
    Status swapPages(int a, int b);
    Status clearPage(int number);        // unassign all (locked refuse)
    Status applyTemplate(const ExecutorPage& tmpl, bool overwrite = false);
    // Navigation is view state: not undoable, never touches executors.
    Status setCurrentPage(int number);
    Status nextPage(bool wrap = true);
    Status prevPage(bool wrap = true);

    // ---- slots ----
    Status assign(ExecId id, ExecutorConfig cfg, bool overwrite = false);
    // Assign using bank defaults.
    Status assignSequence(ExecId id, int sequenceId, std::string name,
                          bool overwrite = false);
    Status unassign(ExecId id);
    Status setSlotLabel(ExecId id, std::string label);
    Status setSlotColor(ExecId id, std::string color);
    Status setSlotLocked(ExecId id, bool locked);
    Status updateConfig(ExecId id, ExecutorConfig cfg);  // occupied only
    // Move refuses an occupied target unless overwrite; swap exchanges
    // (either side may be empty). Locked slots refuse both.
    Status moveExecutor(ExecId from, ExecId to, bool overwrite = false);
    Status swapExecutors(ExecId a, ExecId b);
    Status copyExecutor(ExecId from, ExecId to, bool overwrite = false);

    // ---- batch (atomic, locked slots fail the batch) ----
    // Assign one sequence across a slot range on a page, names "name 1..".
    Status batchAssignSequence(int pageNumber, int firstSlot, int count,
                               int sequenceId, const std::string& baseName,
                               bool overwrite = false);
    Status batchClear(const std::vector<ExecId>& ids);
    Status batchSetPriority(const std::vector<ExecId>& ids, int priority);
    Status batchSetFaderMode(const std::vector<ExecId>& ids, pb::FaderMode m);
    Status batchSetButtonMode(const std::vector<ExecId>& ids, pb::ButtonMode m);
    Status batchSetFixed(const std::vector<ExecId>& ids, bool fixed);
    Status setDefaults(ExecutorDefaults d);

    // ---- playback2 interop ----
    // Pre-validates, then adds pages + assigns every occupied slot.
    // Additive: executors already in the engine elsewhere are untouched.
    Status applyToEngine(pb::PlaybackEngine& engine) const;
    // Replace bank contents from an engine's pages/configs (undoable).
    Status loadFromEngine(const pb::PlaybackEngine& engine, double now);

    // ---- undo / transactions ----
    void beginTransaction();
    void endTransaction();
    Status undo();
    Status redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    void clearHistory();

    // ---- persistence (own versioned text format, strict, atomic) ----
    [[nodiscard]] std::string serialize() const;
    Status deserialize(const std::string& text);

private:
    struct Snapshot {
        std::map<int, ExecutorPage> pages;
        int maxSlots, maxPages;
        ExecutorDefaults defaults;
    };
    std::map<int, ExecutorPage> pages_;
    int current_ = 1;
    int maxSlots_ = 30, maxPages_ = 99;
    std::vector<Snapshot> undo_, redo_;
    int txnDepth_ = 0;
    bool txnCheckpointed_ = false;

    [[nodiscard]] Snapshot snapshot() const;
    void restore(const Snapshot& s);
    void checkpoint();
    Status checkSlotId(ExecId id) const;      // page exists, slot in range
    Status checkEditable(ExecId id) const;    // + not locked
    ExecutorSlot& slotRef(ExecId id);         // creates sparse slot entry
    Status requireOccupied(const std::vector<ExecId>& ids) const;
};

}  // namespace lumen::play2
