#pragma once
// LUMEN prog9 — console programmer depth layer (depth 9).
//
// Five axes, deepened on top of prog8 (chasers / dependencies /
// reference index / fade planner / generative tools), prog7 (timecode
// triggers / macros / safety interlocks / recorder / merge), prog6
// (cue sheet / remap / calibration / audit / looks), prog5 (worlds /
// transforms / knockout / morph / branching history), prog4 (preset
// pools / groups / selection grid), prog3 (encoder banks / presets /
// blind / fan-align) and prog2 (programmer desk / park / highlight):
//
//  1. Clipboard + paste-special: a bounded multi-clip history of
//     programmer entries (value + fade/delay + active flag) copied
//     from the desk or a value map. Pasting is a pure transform
//     first (fixture offset / explicit remap / map onto the
//     selection order, attribute rename + filter, value
//     scale/offset/invert, timing scale) and only then a guarded
//     merge (merge / replace-fixtures / add / max / min) that
//     honours park and parameter locks. Preview mutates nothing.
//  2. Content filters: named, reusable store/extract/knockout
//     filters (fixture + attribute + feature-group include/exclude,
//     value range, active-only, timed-only) with preview counts,
//     exact AND-composition and inversion where it is representable.
//  3. Fixture sheet: the programmer/output sheet as data — rows per
//     fixture, ordered attribute columns, per-cell value / percent /
//     provenance / parked / selected / locked / delta-vs-reference,
//     sorting, paging, per-attribute + per-source statistics, CSV
//     and fixed-width text export.
//  4. Preset-linked values: a link binds fixtures to a preset pool
//     slot so the values follow the preset (edit the preset, every
//     linked picture updates) instead of being baked copies.
//     Selective presets drive their stored fixtures (or an
//     intersection), global presets broadcast to the link's
//     fixtures; scale/offset, attribute filter and priority order
//     apply, dangling links and conflicts are reported, and a link
//     can be baked into the programmer or removed. In facade
//     resolution links overlay after prog8 dependencies, never
//     overwrite a parked key, and the prog7 safety interlocks
//     still run last (the prog7 exception, unchanged).
//  5. Parameter edit locks: lock one parameter, a whole fixture or
//     an attribute everywhere, with owner + reason. A lock is NOT
//     park: it does not freeze output (playback, links and
//     dependencies still move the value), it refuses programmer
//     edits through this facade and reports them as skipped.
//     Unlocking someone else's lock needs force.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits are blind-aware, park-aware,
// lock-aware and one undo step where they touch programmer values.
#include "lumen/prog8/prog8.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog9 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::EntryMap;
using prog2::ResolvedMap;
using prog2::EditReport;
using prog2::FeatureGroup;

// ============================================================ param locks
// fixture == 0 means "this attribute on every fixture";
// attribute == "" means "every attribute of this fixture".
// (0, "") is invalid and never stored.
struct ParameterLock {
    FixtureId fixture = 0;
    std::string attribute;  // normalised; "" = whole fixture
    std::string owner;
    std::string reason;
    std::uint64_t seq = 0;  // insertion order, assigned by the registry
    bool operator==(const ParameterLock&) const = default;
    [[nodiscard]] bool isFixtureWide() const {
        return fixture > 0 && attribute.empty();
    }
    [[nodiscard]] bool isAttributeWide() const {
        return fixture == 0 && !attribute.empty();
    }
};

class ParameterLocks {
public:
    // False when that exact lock already exists or the key is invalid.
    bool lock(FixtureId fixture, const std::string& attribute,
              std::string owner = "", std::string reason = "");
    bool lockFixture(FixtureId fixture, std::string owner = "",
                     std::string reason = "");
    bool lockAttribute(const std::string& attribute,
                       std::string owner = "", std::string reason = "");
    // Owner guard: a lock with a non-empty owner only unlocks for the
    // same owner unless force. False when no such exact lock exists.
    bool unlock(FixtureId fixture, const std::string& attribute,
                const std::string& owner = "", bool force = false);
    bool unlockFixture(FixtureId fixture, const std::string& owner = "",
                       bool force = false);
    bool unlockAttribute(const std::string& attribute,
                         const std::string& owner = "", bool force = false);
    void clear() { locks_.clear(); }

    [[nodiscard]] bool isLocked(FixtureId fixture,
                                const std::string& attribute) const;
    [[nodiscard]] bool isFixtureLocked(FixtureId fixture) const;
    // Most specific lock covering the key: exact > fixture-wide >
    // attribute-wide.
    [[nodiscard]] std::optional<ParameterLock> lockFor(
        FixtureId fixture, const std::string& attribute) const;
    [[nodiscard]] std::vector<ParameterLock> list() const;  // seq order
    [[nodiscard]] std::vector<ParameterLock> forFixture(
        FixtureId fixture) const;
    [[nodiscard]] std::vector<ParameterLock> forOwner(
        const std::string& owner) const;
    [[nodiscard]] std::size_t size() const { return locks_.size(); }
    [[nodiscard]] bool empty() const { return locks_.empty(); }
    // Keys of `values` a programmer edit would be refused on.
    [[nodiscard]] std::size_t countLockedIn(const ValueMap& values) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<std::pair<FixtureId, std::string>,
                                 ParameterLock>&
    locks() const {
        return locks_;
    }
    void setLocks(std::map<std::pair<FixtureId, std::string>,
                           ParameterLock> locks);
private:
    std::map<std::pair<FixtureId, std::string>, ParameterLock> locks_;
    std::uint64_t nextSeq_ = 1;
};

// =============================================================== clipboard
struct Clip {
    std::string name;
    std::string source;  // where it was copied from (free-form label)
    EntryMap entries;    // value + fade/delay + active, sanitised
    bool operator==(const Clip&) const = default;
    [[nodiscard]] std::size_t valueCount() const;
    [[nodiscard]] std::size_t activeCount() const;
    [[nodiscard]] std::vector<FixtureId> fixtures() const;
    [[nodiscard]] std::set<std::string> attributes() const;
    [[nodiscard]] ValueMap values(bool activeOnly = true) const;
};

// Copy helpers (pure). `attributes` empty = every attribute.
Clip clipFromValues(const ValueMap& values, std::string name = "",
                    std::string source = "");
Clip clipFromEntries(const EntryMap& entries, std::string name = "",
                     std::string source = "",
                     const std::set<std::string>& attributes = {},
                     const std::set<FixtureId>& fixtures = {});

// Bounded history, newest first. Selecting an older clip makes it
// current without reordering; pushing resets the selection to newest.
class Clipboard {
public:
    explicit Clipboard(std::size_t capacity = 20);
    void setCapacity(std::size_t capacity);  // 1..1000, trims oldest
    [[nodiscard]] std::size_t capacity() const { return capacity_; }
    // False for an empty clip. Identical consecutive clips collapse
    // into one history entry (the newer name/source wins).
    bool push(Clip clip);
    [[nodiscard]] const Clip* current() const;
    [[nodiscard]] const Clip* at(std::size_t index) const;
    bool select(std::size_t index);
    [[nodiscard]] std::size_t currentIndex() const { return current_; }
    bool remove(std::size_t index);
    bool rename(std::size_t index, std::string name);
    void clear();
    [[nodiscard]] std::size_t size() const { return clips_.size(); }
    [[nodiscard]] bool empty() const { return clips_.empty(); }
    [[nodiscard]] std::vector<Clip> list() const { return clips_; }
    [[nodiscard]] std::vector<Clip> search(const std::string& needle) const;
    void setClips(std::vector<Clip> clips, std::size_t current = 0);
private:
    std::vector<Clip> clips_;
    std::size_t current_ = 0;
    std::size_t capacity_ = 20;
};

enum class PasteMode {
    Merge,            // pasted keys overwrite, others stay
    ReplaceFixtures,  // fixtures in the plan lose their other keys
                      // first (parked/locked keys survive)
    Add,              // value = clamp(old + pasted); absent = pasted
    Max,              // value = max(old, pasted); absent = pasted
    Min               // value = min(old, pasted); absent = pasted
};
std::string pasteModeName(PasteMode m);
std::optional<PasteMode> pasteModeFromName(const std::string& name);

struct PasteOptions {
    PasteMode mode = PasteMode::Merge;
    int fixtureOffset = 0;  // added to every fixture id
    // Explicit remap wins over the offset; fixtures absent from a
    // non-empty map keep offset behaviour.
    std::map<FixtureId, FixtureId> fixtureMap;
    // Map the clip's fixtures (ascending) onto this order instead:
    // clip fixture i lands on selectionOrder[i]; clip fixtures past
    // the end of the order are dropped (counted). Overrides offset
    // and fixtureMap.
    bool mapToSelection = false;
    std::vector<FixtureId> selectionOrder;
    std::map<std::string, std::string> attributeRename;  // normalised
    std::set<std::string> attributes;  // empty = all (pre-rename names)
    double valueScale = 1.0;           // value*scale+offset, clamped
    double valueOffset = 0.0;
    bool invert = false;               // value = 1 - value, after scale
    double fadeScale = 1.0;
    double delayAdd = 0.0;
    bool activeOnly = true;  // skip inactive clip entries
    bool operator==(const PasteOptions&) const = default;
};

struct PastePlan {
    EntryMap entries;  // transformed, ready to merge
    std::size_t sourceKeys = 0;
    std::size_t droppedFilter = 0;   // attribute filter / inactive
    std::size_t droppedInvalid = 0;  // bad target fixture / no slot
    [[nodiscard]] std::size_t valueCount() const;
};

// Pure transform; mutates nothing. NaN scale reads as 1, NaN offset
// as 0. Two clip keys landing on one target: the later (higher
// source fixture, then attribute order) wins.
PastePlan planPaste(const Clip& clip, const PasteOptions& options = {});

struct PasteReport {
    std::size_t applied = 0;
    std::size_t skippedParked = 0;
    std::size_t skippedLocked = 0;
    std::size_t removed = 0;  // ReplaceFixtures deletions
    bool blind = false;
};

// Merge a plan into programmer entries, honouring park + locks.
// Timing layers come from the plan; Add/Max/Min keep the existing
// entry's timing when the key already exists.
PasteReport mergePaste(EntryMap& target, const PastePlan& plan,
                       PasteMode mode = PasteMode::Merge,
                       const ValueMap& parked = {},
                       const ParameterLocks* locks = nullptr);

// ========================================================== content filters
struct ContentFilter {
    int id = 0;
    std::string name;  // unique, case-insensitive
    bool locked = false;
    std::set<FixtureId> fixtures;         // empty = all
    std::set<FixtureId> excludeFixtures;
    std::set<std::string> attributes;     // empty = all, normalised
    std::set<std::string> excludeAttributes;
    std::set<FeatureGroup> features;      // empty = all
    std::set<FeatureGroup> excludeFeatures;
    std::optional<double> minValue;       // inclusive, 0..1
    std::optional<double> maxValue;
    bool activeOnly = false;  // entry filters only
    bool timedOnly = false;   // entry filters only: fade or delay > 0
    std::string notes;
    bool operator==(const ContentFilter&) const = default;

    [[nodiscard]] bool matches(FixtureId fixture,
                               const std::string& attribute,
                               double value) const;
    [[nodiscard]] bool matchesEntry(FixtureId fixture,
                                    const std::string& attribute,
                                    const prog2::AttrEntry& entry) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct FilterStats {
    std::size_t kept = 0, dropped = 0;
    std::set<FixtureId> fixtures;
    std::set<std::string> attributes;
};
ValueMap applyFilter(const ValueMap& values, const ContentFilter& filter,
                     FilterStats* stats = nullptr);
EntryMap applyFilter(const EntryMap& entries, const ContentFilter& filter,
                     FilterStats* stats = nullptr);
// Exact AND of two filters (include sets intersect with empty = all,
// excludes union, ranges intersect, flags OR). The result is unnamed
// (id 0) unless the caller names it.
ContentFilter andFilter(const ContentFilter& a, const ContentFilter& b);
// Swap include/exclude. Only representable without a value range or
// entry flags; nullopt then (never a silently wrong filter).
std::optional<ContentFilter> invertFilter(const ContentFilter& filter);

class FilterBook {
public:
    bool add(ContentFilter filter, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);  // locked guard
    bool rename(int id, std::string name);
    bool setLocked(int id, bool locked);
    bool duplicate(int id, int newId, std::string name);
    [[nodiscard]] const ContentFilter* find(int id) const;
    [[nodiscard]] const ContentFilter* findByName(
        const std::string& name) const;
    [[nodiscard]] std::vector<ContentFilter> list() const;  // by id
    [[nodiscard]] std::vector<ContentFilter> search(
        const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return filters_.size(); }
    void clear() { filters_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;
    [[nodiscard]] std::vector<std::string> validate() const;

    [[nodiscard]] const std::map<int, ContentFilter>& filters() const {
        return filters_;
    }
    void setFilters(std::map<int, ContentFilter> f) {
        filters_ = std::move(f);
    }
private:
    std::map<int, ContentFilter> filters_;
    ContentFilter* findMut(int id);
};

// ============================================================ fixture sheet
enum class SheetSort { FixtureAsc, DimmerDesc, DimmerAsc, SelectionOrder };
std::string sheetSortName(SheetSort s);
std::optional<SheetSort> sheetSortFromName(const std::string& name);

struct SheetOptions {
    // Explicit columns (normalised, duplicates dropped). Empty =
    // attribute union ordered by feature group, then name.
    std::vector<std::string> columns;
    bool onlySelected = false;
    std::string attributeNeedle;  // keep columns containing this text
    std::optional<double> minDimmer;  // rows below this dimmer drop
    SheetSort sort = SheetSort::FixtureAsc;
    std::vector<FixtureId> selectionOrder;  // for SelectionOrder sort
    std::size_t page = 0;
    std::size_t pageSize = 0;  // 0 = every row on one page
    bool operator==(const SheetOptions&) const = default;
};

struct SheetCell {
    std::string attribute;
    double value = 0.0;
    int percent = 0;         // rounded 0..100
    std::string source;      // provenance layer name / value layer
    bool parked = false;
    bool selected = false;
    bool locked = false;
    std::optional<double> delta;  // value - reference, when given
    bool operator==(const SheetCell&) const = default;
};
struct SheetRow {
    FixtureId fixture = 0;
    bool selected = false;
    std::vector<SheetCell> cells;  // column order, present keys only
    std::optional<double> dimmer;
    bool operator==(const SheetRow&) const = default;
    [[nodiscard]] const SheetCell* cell(const std::string& attribute) const;
};
struct AttributeStats {
    std::size_t count = 0;
    double min = 0.0, max = 0.0, mean = 0.0;
    bool operator==(const AttributeStats&) const = default;
};

class FixtureSheet {
public:
    // `reference` (optional) fills cell deltas; a key absent from the
    // reference reads as 0 there. Statistics cover every row before
    // paging, so a page never changes the summary.
    static FixtureSheet build(const ResolvedMap& resolved,
                              const std::set<FixtureId>& selection = {},
                              const ValueMap& parked = {},
                              const ParameterLocks* locks = nullptr,
                              const ValueMap* reference = nullptr,
                              const SheetOptions& options = {});

    [[nodiscard]] const std::vector<std::string>& columns() const {
        return columns_;
    }
    [[nodiscard]] const std::vector<SheetRow>& rows() const { return rows_; }
    [[nodiscard]] std::size_t totalRows() const { return totalRows_; }
    [[nodiscard]] std::size_t pageCount() const;
    [[nodiscard]] std::size_t cellCount() const { return cellCount_; }
    [[nodiscard]] std::map<std::string, AttributeStats> attributeStats()
        const {
        return stats_;
    }
    [[nodiscard]] std::map<std::string, std::size_t> sourceCounts() const {
        return sourceCounts_;
    }
    [[nodiscard]] std::optional<double> meanDimmer() const;
    [[nodiscard]] const SheetRow* row(FixtureId fixture) const;
    // CSV: fixture,selected,<columns...>; values as percent ints,
    // empty field = absent. Text: fixed-width percent table.
    [[nodiscard]] std::string toCsv() const;
    [[nodiscard]] std::string toText() const;
private:
    std::vector<std::string> columns_;
    std::vector<SheetRow> rows_;       // current page
    std::vector<SheetRow> allRows_;    // before paging (for stats)
    std::size_t totalRows_ = 0;
    std::size_t cellCount_ = 0;
    std::size_t pageSize_ = 0;
    std::map<std::string, AttributeStats> stats_;
    std::map<std::string, std::size_t> sourceCounts_;
};

// ========================================================= preset links
struct PresetLink {
    int id = 0;
    std::string name;  // unique, case-insensitive
    bool enabled = true;
    bool locked = false;
    std::string pool;  // preset pool name (prog3)
    int slot = 0;      // preset slot inside the pool
    // Selective preset: empty = the preset's own fixtures, else the
    // intersection. Global preset: the broadcast targets (required).
    std::vector<FixtureId> fixtures;
    std::set<std::string> attributes;  // empty = all preset attributes
    double scale = 1.0;                // value*scale+offset, clamped
    double offset = 0.0;
    int priority = 0;  // higher wins a contested key; ties by id
    std::string notes;
    bool operator==(const PresetLink&) const = default;
};

struct LinkResolution {
    ValueMap values;
    // Which link wrote each key (the winner on a contested key).
    std::map<std::pair<FixtureId, std::string>, int> provenance;
    std::vector<std::string> problems;   // dangling preset/fixture/attr
    std::size_t dangling = 0;            // keys that could not resolve
    std::size_t conflicts = 0;           // contested keys, differing values
};

class LinkBook {
public:
    bool add(PresetLink link, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);  // locked guard
    bool rename(int id, std::string name);
    bool setEnabled(int id, bool enabled);
    bool setLocked(int id, bool locked);
    bool setPriority(int id, int priority);
    bool retarget(int id, std::string pool, int slot);  // locked refuses
    [[nodiscard]] const PresetLink* find(int id) const;
    [[nodiscard]] const PresetLink* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<PresetLink> list() const;  // priority order
    [[nodiscard]] std::vector<PresetLink> search(
        const std::string& needle) const;
    // Links pointing at one preset (delete-impact for that preset).
    [[nodiscard]] std::vector<PresetLink> linksForPreset(
        const std::string& pool, int slot) const;
    [[nodiscard]] std::size_t size() const { return links_.size(); }
    void clear() { links_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Resolve every enabled link against the pools. Pure.
    [[nodiscard]] LinkResolution resolve(
        const prog3::PresetPools& pools) const;
    // Overlay onto a resolved map with provenance (layer name
    // "presetlink:<name>"). Parked keys are never overwritten.
    void applyToResolved(ResolvedMap& resolved,
                         const prog3::PresetPools& pools,
                         const ValueMap& parked = {}) const;
    // Problems: missing preset, global link without fixtures,
    // selective link whose fixtures share nothing with the preset,
    // attribute filter naming attributes the preset does not carry.
    [[nodiscard]] std::vector<std::string> validate(
        const prog3::PresetPools& pools) const;

    [[nodiscard]] const std::map<int, PresetLink>& links() const {
        return links_;
    }
    void setLinks(std::map<int, PresetLink> l) { links_ = std::move(l); }
private:
    std::map<int, PresetLink> links_;
    PresetLink* findMut(int id);
};

// ----------------------------------------------------------------- facade
// Owns the prog8 desk plus clipboard, content filters, preset links
// and parameter locks. Resolution: prog6 (calibration, park raw) ->
// prog8 dependencies (parked keys protected) -> preset links (parked
// keys protected) -> prog7 interlock clamp LAST (safety overrides
// park, the prog7 exception). Locks never change resolution; they
// refuse facade programmer edits.
class Prog9Desk {
public:
    prog8::Prog8Desk prog8;
    Clipboard clipboard;
    FilterBook filters;
    LinkBook links;
    ParameterLocks locks;

    Prog9Desk() = default;

    // Clipboard against the active programmer (blind-aware capture).
    // copySelection: selected fixtures only; copyAll: every entry.
    // cutSelection also removes the copied keys (parked/locked keys
    // stay and are counted in the report). Empty copy pushes nothing.
    bool copySelection(std::string name = "");
    bool copyAll(std::string name = "");
    PasteReport cutSelection(std::string name = "");
    // Paste the current clip (mapToSelection uses the live selection
    // order when options.selectionOrder is empty). One undo step.
    PasteReport paste(const PasteOptions& options = {});
    [[nodiscard]] std::optional<PastePlan> previewPaste(
        const PasteOptions& options = {}) const;

    // Guarded single-attribute edit over the selection (park- and
    // lock-aware, blind-aware, one undo step).
    PasteReport setAttribute(const std::string& attribute, double value,
                             double fade = 0.0, double delay = 0.0);
    // Merge values into the active programmer (park/lock-aware).
    PasteReport applyValues(const ValueMap& values, bool merge = true);

    // Content filters against the desk. knockoutFiltered removes (or
    // deactivates) matching active-programmer entries; parked/locked
    // keys are skipped and counted. selectFiltered replaces the
    // selection with fixtures having at least one matching value in
    // the resolved output. copyFiltered clips matching entries.
    PasteReport knockoutFiltered(int filterId, bool deactivate = false);
    std::vector<FixtureId> selectFiltered(int filterId);
    bool copyFiltered(int filterId, std::string name = "");

    // Preset links: bake writes the resolved link values into the
    // programmer (one undo step; the link stays unless removeAfter).
    PasteReport bakeLink(int linkId, bool removeAfter = false);
    PasteReport bakeAllLinks(bool removeAfter = false);
    [[nodiscard]] LinkResolution linkValues() const;

    // Lock helpers over the current selection.
    std::size_t lockSelection(const std::string& attribute = "",
                              std::string owner = "",
                              std::string reason = "");
    std::size_t unlockSelection(const std::string& attribute = "",
                                const std::string& owner = "",
                                bool force = false);

    // Fixture sheet over the resolved output (selection, park and
    // locks marked; reference defaults to the active programmer).
    [[nodiscard]] FixtureSheet sheet(const SheetOptions& options = {},
                                     bool previewBlind = false) const;

    [[nodiscard]] std::vector<std::string> validateAll(
        double loopDuration = 0.0) const;

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const;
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
    [[nodiscard]] const prog3::PresetPools& pools() const;
    void journal(const std::string& kind, const std::string& label,
                 std::size_t applied, std::size_t skipped, bool ok = true);
};

} // namespace lumen::prog9
