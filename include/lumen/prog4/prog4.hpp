#pragma once
// LUMEN prog4 — console programmer depth layer (depth 4).
//
// Three axes, deepened on top of prog3 (which already has basic preset
// pools, prog2 fixture groups and an ordered selection):
//
//  1. Preset pools: paged grid layout + cursor view over a pool, sidecar
//     metadata (colour / pin / notes / usage / MRU), preset references
//     (who uses a preset, dangling detection, delete guard, remapping),
//     filtering, statistics, diff, validation, scope conversion
//     (selective <-> global), blending two presets, and atomic batch
//     operations (rename-by-pattern, tag/lock/delete/duplicate ranges,
//     swap, compact, sort-by-name) that keep references and metadata
//     pointing at the right preset.
//  2. Fixture groups: nested groups (cycle-safe flattening), smart /
//     rule-based groups over a fixture catalogue, group-algebra
//     expressions, split / merge / reorder / interleave, group masters
//     (scale / inhibit / additive + flash) applied as an output overlay,
//     and import/export with the prog2 GroupStore.
//  3. Selection grid: fixtures placed on a 2D grid (manual, auto-layout,
//     or snapped from stage positions), spatial selection (rectangle /
//     row / column / diagonal / ring / neighbours / checkerboard),
//     traversal orders (serpentine, spiral, radial, angle sweep, ...),
//     grid transforms, a keyboard cursor with anchor-extend, block /
//     wing subselection, and selection undo/redo history.
//
// Self-contained C++20, no AI, demo/virtual values only: nothing here
// transmits anywhere. Desk edits route through prog3/prog2, so they stay
// blind-aware, park-aware and one undo step where they touch values.
#include "lumen/prog3/prog3.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace lumen::prog4 {

using prog2::FixtureId;
using prog2::ValueMap;
using prog2::ResolvedMap;
using prog2::Selection;
using prog2::StoreMode;
using prog2::RecallMode;
using prog3::Preset;
using prog3::PresetScope;

// --------------------------------------------------------------- common
// Result of a batch / guarded operation. `remap` is filled by operations
// that renumber slots (compact / sort): old slot -> new slot.
struct BatchReport {
    bool ok = false;
    std::string message;
    std::size_t affected = 0;
    std::size_t skipped = 0;
    std::map<int, int> remap;
};

// Inclusive slot range; first/last are normalised on construction use.
struct SlotRange {
    int first = 1;
    int last = 1;
    [[nodiscard]] int lo() const { return first <= last ? first : last; }
    [[nodiscard]] int hi() const { return first <= last ? last : first; }
    [[nodiscard]] bool contains(int slot) const {
        return slot >= lo() && slot <= hi();
    }
    [[nodiscard]] std::size_t size() const {
        return static_cast<std::size_t>(hi() - lo() + 1);
    }
    bool operator==(const SlotRange&) const = default;
};

// ============================================================ preset pools
// ---------------------------------------------------------- pool layout
// How a pool's slots map onto a paged grid of cells (slot 1 = page 0,
// row 0, col 0; numbering runs left-to-right, top-to-bottom).
struct PoolLayout {
    int columns = 10;
    int rowsPerPage = 10;
    bool wrapCursor = true;   // cursor movement wraps at grid edges
    [[nodiscard]] int slotsPerPage() const;
    [[nodiscard]] PoolLayout sanitised() const;  // columns/rows >= 1
    bool operator==(const PoolLayout&) const = default;
};
struct PoolPosition {
    int slot = 0;
    int page = 0, row = 0, col = 0;   // row is within the page
    bool operator==(const PoolPosition&) const = default;
};
// nullopt for slot < 1. Inverse of slotAtPosition.
std::optional<PoolPosition> poolPosition(const PoolLayout& layout, int slot);
std::optional<int> slotAtPosition(const PoolLayout& layout, int page,
                                  int row, int col);

// One rendered cell of a pool page.
struct PresetCell {
    int slot = 0;
    int page = 0, row = 0, col = 0;
    bool occupied = false;
    bool locked = false;
    bool pinned = false;
    bool referenced = false;
    int referenceCount = 0;
    bool isCursor = false;
    bool isLastRecalled = false;
    PresetScope scope = PresetScope::Selective;
    std::string name, tag, color;
    std::size_t valueCount = 0;
    std::size_t fixtureCount = 0;
};

// Stateful view over one pool: layout, cursor, current page, last
// recalled slot. Holds no preset data itself; every query takes the
// pools (plus optional metadata / references for cell decoration).
class PresetMetaStore;
class PresetReferences;
class PresetPoolView {
public:
    std::string pool;
    PoolLayout layout;

    PresetPoolView() = default;
    PresetPoolView(std::string poolName, PoolLayout poolLayout)
        : pool(std::move(poolName)), layout(poolLayout.sanitised()) {}

    [[nodiscard]] int cursorSlot() const { return cursor_; }
    [[nodiscard]] int page() const { return page_; }
    [[nodiscard]] std::optional<int> lastRecalled() const { return last_; }
    void noteRecalled(int slot) { if (slot > 0) last_ = slot; }
    void clearLastRecalled() { last_.reset(); }

    // Pages needed to show every occupied slot (at least 1).
    [[nodiscard]] int pageCount(const prog3::PresetPools& pools) const;
    // Cells of the current page, row-major, empty cells included.
    [[nodiscard]] std::vector<PresetCell> cells(
        const prog3::PresetPools& pools,
        const PresetMetaStore* meta = nullptr,
        const PresetReferences* refs = nullptr) const;
    [[nodiscard]] PresetCell cellForSlot(
        const prog3::PresetPools& pools, int slot,
        const PresetMetaStore* meta = nullptr,
        const PresetReferences* refs = nullptr) const;

    bool goToSlot(int slot);                    // cursor + page follow
    bool goToPage(const prog3::PresetPools& pools, int page);
    bool nextPage(const prog3::PresetPools& pools, bool wrap = true);
    bool previousPage(const prog3::PresetPools& pools, bool wrap = true);
    // Move the cursor by grid steps; clamps or wraps per layout.
    // The page follows the cursor. Returns the new cursor slot.
    int moveCursor(int dRow, int dCol);
    // Jump to the next/previous occupied (or empty) slot, wrapping.
    std::optional<int> nextOccupied(const prog3::PresetPools& pools,
                                    bool forward = true);
    std::optional<int> nextEmpty(const prog3::PresetPools& pools,
                                 bool forward = true);
private:
    int cursor_ = 1;
    int page_ = 0;
    std::optional<int> last_;
};

// ------------------------------------------------------- preset metadata
// Sidecar data prog3's Preset does not carry. Keyed by (pool, slot);
// pool names match case-insensitively.
struct PresetMeta {
    std::string color;        // free-form colour label, e.g. "#22d3ee"
    std::string notes;
    bool pinned = false;      // favourite: survives filters, listed first
    std::uint64_t useCount = 0;
    std::uint64_t lastUsedTick = 0;  // logical clock, caller supplied
    bool operator==(const PresetMeta&) const = default;
};
class PresetMetaStore {
public:
    [[nodiscard]] const PresetMeta* find(const std::string& pool, int slot) const;
    [[nodiscard]] PresetMeta get(const std::string& pool, int slot) const;
    void set(const std::string& pool, int slot, PresetMeta meta);
    void setColor(const std::string& pool, int slot, std::string color);
    void setPinned(const std::string& pool, int slot, bool pinned);
    void setNotes(const std::string& pool, int slot, std::string notes);
    void recordUse(const std::string& pool, int slot, std::uint64_t tick);
    bool erase(const std::string& pool, int slot);
    void clearPool(const std::string& pool);
    void clear() { meta_.clear(); }
    [[nodiscard]] std::size_t size() const { return meta_.size(); }
    // Slots of a pool, most recently used first (unused presets excluded).
    [[nodiscard]] std::vector<int> mru(const std::string& pool,
                                       std::size_t limit = 0) const;
    [[nodiscard]] std::vector<int> pinned(const std::string& pool) const;
    // Follow a slot move/copy/renumbering so metadata stays attached.
    void onMoved(const std::string& fromPool, int fromSlot,
                 const std::string& toPool, int toSlot);
    void onCopied(const std::string& fromPool, int fromSlot,
                  const std::string& toPool, int toSlot);
    void applyRemap(const std::string& pool, const std::map<int, int>& remap);
    // Drop entries whose preset no longer exists; returns how many.
    std::size_t prune(const prog3::PresetPools& pools);
    [[nodiscard]] const std::map<std::pair<std::string, int>, PresetMeta>&
    entries() const { return meta_; }
    void setEntries(std::map<std::pair<std::string, int>, PresetMeta> e) {
        meta_ = std::move(e);
    }
private:
    std::map<std::pair<std::string, int>, PresetMeta> meta_;
};

// ------------------------------------------------------ preset references
// Who points at a preset (a cue, an executor, a macro, ...). References
// guard deletion and follow moves/renumbering; a reference whose preset
// is gone is "dangling" and reported, never silently dropped.
struct PresetRef {
    std::string ownerKind;    // e.g. "cue", "executor", "macro"
    std::string ownerId;      // e.g. "12.5", "exec-3"
    std::string pool;
    int slot = 0;
    std::string label;
    bool operator==(const PresetRef&) const = default;
};
class PresetReferences {
public:
    bool add(PresetRef ref);              // exact duplicates rejected
    bool remove(const std::string& ownerKind, const std::string& ownerId,
                const std::string& pool, int slot);
    std::size_t removeOwner(const std::string& ownerKind,
                            const std::string& ownerId);
    std::size_t removeForPreset(const std::string& pool, int slot);
    void clear() { refs_.clear(); }
    [[nodiscard]] std::vector<PresetRef> list() const { return refs_; }
    [[nodiscard]] std::vector<PresetRef> forPreset(const std::string& pool,
                                                   int slot) const;
    [[nodiscard]] std::vector<PresetRef> forOwner(
        const std::string& ownerKind, const std::string& ownerId) const;
    [[nodiscard]] std::size_t countFor(const std::string& pool, int slot) const;
    [[nodiscard]] bool isReferenced(const std::string& pool, int slot) const {
        return countFor(pool, slot) > 0;
    }
    [[nodiscard]] std::size_t size() const { return refs_.size(); }
    // References pointing at presets that do not exist.
    [[nodiscard]] std::vector<PresetRef> dangling(
        const prog3::PresetPools& pools) const;
    void onMoved(const std::string& fromPool, int fromSlot,
                 const std::string& toPool, int toSlot);
    void applyRemap(const std::string& pool, const std::map<int, int>& remap);
    void setRefs(std::vector<PresetRef> refs) { refs_ = std::move(refs); }
private:
    std::vector<PresetRef> refs_;
};

// ------------------------------------------------- preset query / inspect
struct PresetFilter {
    std::string needle;                    // name/tag/notes substring
    std::string tag;                       // exact tag, case-insensitive
    std::optional<PresetScope> scope;
    std::optional<bool> locked;
    bool pinnedOnly = false;
    bool referencedOnly = false;
    std::size_t minValues = 0;
};
// Presets of one pool passing the filter, pinned first then by slot.
std::vector<Preset> filterPresets(const prog3::PresetPools& pools,
                                  const std::string& pool,
                                  const PresetFilter& filter,
                                  const PresetMetaStore* meta = nullptr,
                                  const PresetReferences* refs = nullptr);

struct PresetStats {
    std::size_t values = 0;
    std::size_t fixtures = 0;       // selective fixtures (global: 0)
    std::size_t attributes = 0;     // distinct attributes
    bool uniform = true;            // every fixture shares one value set
    double minValue = 0.0, maxValue = 0.0, meanValue = 0.0;
    std::vector<std::string> attributeNames;  // sorted
};
PresetStats presetStats(const Preset& preset);
struct PoolStats {
    std::size_t presets = 0, locked = 0, global = 0, selective = 0;
    std::size_t values = 0;
    std::optional<int> firstSlot, lastSlot;
    std::size_t gaps = 0;           // empty slots between first and last
};
PoolStats poolStats(const prog3::PresetPools& pools, const std::string& pool);

struct PresetDiffEntry {
    FixtureId fixture = 0;
    std::string attribute;
    std::optional<double> a, b;
    enum class Kind { OnlyA, OnlyB, Changed } kind = Kind::Changed;
};
struct PresetDiff {
    std::vector<PresetDiffEntry> entries;
    [[nodiscard]] std::size_t onlyA() const;
    [[nodiscard]] std::size_t onlyB() const;
    [[nodiscard]] std::size_t changed() const;
    [[nodiscard]] bool identical() const { return entries.empty(); }
};
// Value-level diff. A global preset is compared under fixture key 0.
PresetDiff diffPresets(const Preset& a, const Preset& b);

// Problems with a preset in a pool (empty list = valid): attributes
// outside the pool's group, invalid fixture ids, empty values, timing
// out of range, global preset without its key-0 value set, ...
std::vector<std::string> validatePreset(const Preset& preset,
                                        const std::string& pool,
                                        const prog3::AttributeGroupRegistry& reg);
std::vector<std::string> validatePool(const prog3::PresetPools& pools,
                                      const std::string& pool,
                                      const prog3::AttributeGroupRegistry& reg);

// ------------------------------------------------- preset transformations
// Selective -> global: collapse per-fixture values (average, or the
// first fixture's set). Global -> selective: stamp the global set onto
// the given fixtures. nullopt when the conversion makes no sense
// (already that scope / empty / no fixtures).
std::optional<Preset> makeGlobalPreset(const Preset& preset, bool average);
std::optional<Preset> makeSelectivePreset(const Preset& preset,
                                          const std::vector<FixtureId>& fixtures);
// Morph between two presets at t=0..1 (values and timing). Same scope
// blends directly; global+selective expands the global side onto the
// selective fixtures. Result carries a's name/tag unless renamed.
std::optional<Preset> blendPresets(const Preset& a, const Preset& b, double t,
                                   int newId, std::string newName = "");
// Store a transformed preset into a pool (validates via prog3 rules).
BatchReport storeTransformed(prog3::PresetPools& pools, const std::string& pool,
                             const Preset& preset,
                             const prog3::AttributeGroupRegistry& reg,
                             bool overwrite = false);
// Update an existing preset from the desk, preserving name/tag/lock
// state and scope. Locked presets refuse.
BatchReport updatePresetFromDesk(prog3::PresetPools& pools,
                                 const std::string& pool, int slot,
                                 const prog3::Prog3Desk& desk,
                                 const prog3::AttributeGroupRegistry& reg);

// ------------------------------------------------------ preset batch ops
// All batch ops are atomic: they work on a copy of the pool map and
// commit only on success. Locked presets are skipped (counted), never
// silently overwritten, unless an op says otherwise.
BatchReport deletePresetGuarded(prog3::PresetPools& pools,
                                const std::string& pool, int slot,
                                PresetReferences* refs = nullptr,
                                PresetMetaStore* meta = nullptr,
                                bool force = false);
BatchReport movePresetTracked(prog3::PresetPools& pools,
                              const std::string& fromPool, int fromSlot,
                              const std::string& toPool, int toSlot,
                              PresetReferences* refs = nullptr,
                              PresetMetaStore* meta = nullptr,
                              bool overwrite = false);
BatchReport copyPresetTracked(prog3::PresetPools& pools,
                              const std::string& fromPool, int fromSlot,
                              const std::string& toPool, int toSlot,
                              PresetMetaStore* meta = nullptr,
                              bool overwrite = false);
BatchReport swapPresets(prog3::PresetPools& pools, const std::string& pool,
                        int slotA, int slotB,
                        PresetReferences* refs = nullptr,
                        PresetMetaStore* meta = nullptr);
// Pattern tokens: {n} = 1-based index in range, {slot}, {name} = old name.
BatchReport renameRange(prog3::PresetPools& pools, const std::string& pool,
                        SlotRange range, const std::string& pattern);
BatchReport setTagRange(prog3::PresetPools& pools, const std::string& pool,
                        SlotRange range, const std::string& tag);
BatchReport setLockedRange(prog3::PresetPools& pools, const std::string& pool,
                           SlotRange range, bool locked);
BatchReport deleteRange(prog3::PresetPools& pools, const std::string& pool,
                        SlotRange range, PresetReferences* refs = nullptr,
                        PresetMetaStore* meta = nullptr, bool force = false);
// Copy every occupied slot in range to slot+offset (must land free,
// unless overwrite). Sources are snapshotted first, so overlapping
// ranges behave predictably.
BatchReport duplicateRange(prog3::PresetPools& pools, const std::string& pool,
                           SlotRange range, int offset,
                           PresetMetaStore* meta = nullptr,
                           bool overwrite = false);
// Renumber occupied slots densely from `startSlot`, preserving order.
// References/metadata follow when supplied. Report carries the remap.
BatchReport compactPool(prog3::PresetPools& pools, const std::string& pool,
                        int startSlot = 1, PresetReferences* refs = nullptr,
                        PresetMetaStore* meta = nullptr);
// Renumber densely from `startSlot` sorted by name (case-insensitive,
// ties by old slot). References/metadata follow when supplied.
BatchReport sortPoolByName(prog3::PresetPools& pools, const std::string& pool,
                           int startSlot = 1, PresetReferences* refs = nullptr,
                           PresetMetaStore* meta = nullptr);

// =========================================================== fixture groups
// -------------------------------------------------------- fixture catalogue
struct FixtureInfo {
    FixtureId id = 0;
    std::string name;
    std::string type;                 // e.g. "wash", "spot", "beam"
    std::set<std::string> tags;
    int universe = 1;
    int address = 1;                  // DMX start address (informational)
    double x = 0.0, y = 0.0, z = 0.0; // stage position, metres
    bool operator==(const FixtureInfo&) const = default;
};

// ------------------------------------------------------------ smart groups
// Rule tree for rule-based ("smart") groups, evaluated over a catalogue.
// Leaf kinds read their fields; And/Or/Not combine children (Not uses
// the first child). Matching is case-insensitive for text.
struct SmartRule {
    enum class Kind {
        All, None, TypeIs, TagHas, NameContains, IdRange,
        UniverseIs, AddressRange, Zone, And, Or, Not
    };
    Kind kind = Kind::All;
    std::string text;                 // TypeIs / TagHas / NameContains
    int lo = 0, hi = 0;               // IdRange / AddressRange (inclusive)
    int universe = 1;                 // UniverseIs
    double xMin = 0, xMax = 0, yMin = 0, yMax = 0;  // Zone (inclusive)
    std::vector<SmartRule> children;  // And / Or / Not
    bool operator==(const SmartRule&) const = default;

    static SmartRule all();
    static SmartRule none();
    static SmartRule typeIs(std::string type);
    static SmartRule tagHas(std::string tag);
    static SmartRule nameContains(std::string needle);
    static SmartRule idRange(int lo, int hi);
    static SmartRule universeIs(int universe);
    static SmartRule addressRange(int lo, int hi);
    static SmartRule zone(double xMin, double xMax, double yMin, double yMax);
    static SmartRule allOf(std::vector<SmartRule> children);   // And
    static SmartRule anyOf(std::vector<SmartRule> children);   // Or
    static SmartRule negate(SmartRule child);                  // Not
};
bool smartMatches(const SmartRule& rule, const FixtureInfo& info);
// Matching fixture ids in catalogue order, duplicate-free.
std::vector<FixtureId> evaluateSmart(const SmartRule& rule,
                                     const std::vector<FixtureInfo>& catalog);

// ------------------------------------------------------------ group masters
enum class MasterMode {
    Scale,      // dimmer *= level
    Inhibit,    // dimmer  = min(dimmer, level)  (a cap)
    Additive    // dimmer  = clamp01(dimmer + level), creates if absent
};
std::string masterModeName(MasterMode m);
std::optional<MasterMode> masterModeFromName(const std::string& name);

// -------------------------------------------------------------- ext groups
// Extended fixture group: ordered fixtures and/or child groups (nested),
// or a smart rule. Flattening is ordered, duplicate-free and cycle-safe.
struct ExtGroup {
    int id = 0;
    std::string name;
    std::vector<FixtureId> fixtures;   // direct members, ordered
    std::vector<int> childGroups;      // nested group ids, ordered
    std::optional<SmartRule> smart;    // rule-based membership
    std::string tag, color, icon, notes;
    int order = 0;                     // display / master-apply order
    bool frozen = false;               // refuses store/remove/flatten-edit
    bool hidden = false;
    // Group master (output overlay; see applyGroupMasters).
    bool masterEnabled = false;
    MasterMode masterMode = MasterMode::Scale;
    double masterLevel = 1.0;          // 0..1
    bool flash = false;                // momentary: effective level 1
    [[nodiscard]] double effectiveMasterLevel() const {
        return flash ? 1.0 : masterLevel;
    }
    bool operator==(const ExtGroup&) const = default;
};

enum class SplitMode { OddEven, Wings, Blocks, Halves };
enum class GroupReorder {
    IdAsc, IdDesc, Name, Address, PositionX, PositionY, Reverse, Shuffle
};

class GroupBook {
public:
    // Catalogue smart groups evaluate against (and reorder keys use).
    void setCatalog(std::vector<FixtureInfo> catalog);
    [[nodiscard]] const std::vector<FixtureInfo>& catalog() const {
        return catalog_;
    }
    [[nodiscard]] const FixtureInfo* fixtureInfo(FixtureId id) const;

    // Add or (replace=true) overwrite. Frozen groups refuse overwrite
    // unless force. Invalid fixture ids / duplicate names rejected.
    bool add(ExtGroup group, bool replace = false, bool force = false);
    bool remove(int id, bool force = false);   // frozen guard
    bool rename(int id, std::string name);
    bool setFrozen(int id, bool frozen);
    bool setHidden(int id, bool hidden);
    [[nodiscard]] const ExtGroup* find(int id) const;
    [[nodiscard]] const ExtGroup* findByName(const std::string& name) const;
    [[nodiscard]] std::vector<ExtGroup> list(bool includeHidden = true) const;
    [[nodiscard]] std::vector<ExtGroup> search(const std::string& needle) const;
    [[nodiscard]] std::size_t size() const { return groups_.size(); }
    void clear() { groups_.clear(); }
    [[nodiscard]] std::optional<int> nextFreeId(int from = 1) const;

    // Ordered, duplicate-free membership: direct fixtures, then each
    // child group's flattening, then smart matches. Cycles contribute
    // nothing beyond their first visit. Missing group -> {}.
    [[nodiscard]] std::vector<FixtureId> flatten(int id) const;
    [[nodiscard]] bool containsFixture(int id, FixtureId fixture) const;
    [[nodiscard]] std::vector<int> groupsForFixture(FixtureId fixture) const;
    // Depth of nesting (0 = flat / smart / missing), cycle-safe.
    [[nodiscard]] int depthOf(int id) const;
    // Structural problems: cycles, missing children, duplicate names,
    // empty groups. Empty list = healthy.
    [[nodiscard]] std::vector<std::string> validate() const;

    // Derive a flat group from two groups (prog2 GroupOp), stored at newId.
    BatchReport derive(int newId, std::string name, int a, int b,
                       prog2::GroupOp op);
    // Split a group's flattened membership into new flat groups starting
    // at baseId (skipping taken ids), named "<prefix> 1", "<prefix> 2", ...
    // Blocks uses blockSize fixtures per part; Wings splits into
    // left/right halves interleaved by symmetry (outer pairs first).
    BatchReport split(int id, SplitMode mode, int baseId,
                      const std::string& namePrefix, std::size_t blockSize = 2);
    // Merge several groups into one flat group (ordered union).
    BatchReport merge(const std::vector<int>& ids, int newId, std::string name);
    // Reorder a flat group's direct fixtures. Name/Address/Position use
    // the catalogue (unknown fixtures sort last, by id). Shuffle is
    // deterministic for a given seed.
    bool reorderFixtures(int id, GroupReorder mode, std::uint32_t seed = 1);
    // Interleave two groups' membership (a1,b1,a2,b2,...) into a new group.
    BatchReport interleave(int a, int b, int newId, std::string name);

    // Group masters.
    bool setMaster(int id, bool enabled, MasterMode mode, double level);
    bool setMasterLevel(int id, double level);
    bool setFlash(int id, bool flash);
    // Apply every enabled master, in (order, id) sequence, onto the
    // dimmer of its flattened members. Pure overlay on the resolved map.
    void applyMasters(ResolvedMap& dst) const;

    // Recall flattened membership into a selection (prog2 recall modes).
    bool recall(int id, Selection& selection,
                RecallMode mode = RecallMode::Replace) const;

    // prog2 interop: import keeps id/name/fixtures/tag/frozen; export
    // writes flattened membership as flat prog2 groups.
    void importFrom(const prog2::GroupStore& store, bool replace = true);
    void exportTo(prog2::GroupStore& store) const;

    [[nodiscard]] const std::map<int, ExtGroup>& groups() const { return groups_; }
    void setGroups(std::map<int, ExtGroup> g) { groups_ = std::move(g); }
private:
    std::map<int, ExtGroup> groups_;
    std::vector<FixtureInfo> catalog_;
    ExtGroup* findMut(int id);
    void flattenInto(int id, std::vector<FixtureId>& out,
                     std::set<FixtureId>& seen, std::set<int>& visiting) const;
    int depthOf(int id, std::set<int>& visiting) const;
};

// Group-algebra expression over a GroupBook:
//   expr := term (('+' | '-') term)*        union / difference
//   term := factor ('&' factor)*            intersection (binds tighter)
//   factor := NUMBER | '[' name ']' | '(' expr ')'
// Result order follows the left operand, then new items from the right.
// nullopt + *error on parse failure / unknown group.
std::optional<std::vector<FixtureId>> evaluateGroupExpression(
    const GroupBook& book, const std::string& expression,
    std::string* error = nullptr);

// ============================================================ selection grid
struct GridCell {
    int row = 0, col = 0;
    bool operator==(const GridCell&) const = default;
    bool operator<(const GridCell& o) const {
        return row != o.row ? row < o.row : col < o.col;
    }
};
struct GridPlacement {
    FixtureId id = 0;
    GridCell cell;
    bool operator==(const GridPlacement&) const = default;
};
enum class Traversal {
    RowMajor, ColumnMajor, SerpentineRows, SerpentineColumns,
    ReverseRowMajor, Diagonal, Spiral, RadialIn, RadialOut,
    AngleSweep, Checkerboard
};
std::string traversalName(Traversal t);
std::optional<Traversal> traversalFromName(const std::string& name);

// Fixtures on a 2D grid plus the working selection over them: spatial
// selection, traversal ordering, cursor + anchor, block subselection
// and selection history. Selection order is significant (fan/align and
// highlight stepping follow it) and is preserved by every operation.
class SelectionGrid {
public:
    // ---- placement
    // Place a fixture; fails on an occupied cell unless swap (the two
    // fixtures trade cells) or the occupant is the fixture itself.
    bool place(FixtureId id, GridCell cell, bool swap = false);
    bool remove(FixtureId id);
    void clearPlacements();
    [[nodiscard]] std::optional<GridCell> cellOf(FixtureId id) const;
    [[nodiscard]] std::optional<FixtureId> fixtureAt(GridCell cell) const;
    [[nodiscard]] std::vector<GridPlacement> placements() const;  // row-major
    [[nodiscard]] std::size_t placedCount() const { return cells_.size(); }
    [[nodiscard]] int rows() const;     // extent, 0 when empty
    [[nodiscard]] int columns() const;
    // Lay ids out row-major with `columns` per row (serpentine reverses
    // alternate rows). Replaces all placements.
    void autoLayout(const std::vector<FixtureId>& ids, int columns,
                    bool serpentine = false);
    // Snap stage positions to a grid: distinct x (within epsilon) become
    // columns left-to-right, distinct y become rows top (max y) first.
    void layoutFromPositions(const std::vector<FixtureInfo>& infos,
                             double epsilon = 0.05);
    // Move a fixture by a delta; occupied target swaps when swap=true,
    // otherwise the move fails. Negative results fail unless wrap
    // (wraps within the current extent).
    bool moveFixture(FixtureId id, int dRow, int dCol,
                     bool swap = false, bool wrap = false);
    // Whole-grid transforms (placements move; selection order kept).
    void flipHorizontal();
    void flipVertical();
    void rotate90(bool clockwise = true);
    void transpose();
    void shift(int dRow, int dCol, bool wrap = false);

    // ---- traversal & spatial queries (placed fixtures only)
    [[nodiscard]] std::vector<FixtureId> order(Traversal mode) const;
    [[nodiscard]] std::vector<FixtureId> rectangle(GridCell a, GridCell b,
                                                   Traversal mode = Traversal::RowMajor) const;
    [[nodiscard]] std::vector<FixtureId> rowFixtures(int row) const;
    [[nodiscard]] std::vector<FixtureId> columnFixtures(int col) const;
    [[nodiscard]] std::vector<FixtureId> diagonalFixtures(bool antiDiagonal = false) const;
    // Chebyshev ring: cells with max(|dr|,|dc|) == radius around centre.
    [[nodiscard]] std::vector<FixtureId> ring(GridCell centre, int radius) const;
    [[nodiscard]] std::vector<FixtureId> neighbours(FixtureId id,
                                                    bool diagonals = true) const;
    [[nodiscard]] std::vector<FixtureId> checkerboard(int parity = 0) const;

    // ---- selection state
    void select(const std::vector<FixtureId>& ids,
                RecallMode mode = RecallMode::Replace);
    void selectRectangle(GridCell a, GridCell b,
                         RecallMode mode = RecallMode::Replace,
                         Traversal mode2 = Traversal::RowMajor);
    void selectRow(int row, RecallMode mode = RecallMode::Replace);
    void selectColumn(int col, RecallMode mode = RecallMode::Replace);
    void selectAll(Traversal mode = Traversal::RowMajor);
    void clearSelection();
    void invertSelection();              // within placed fixtures
    void reorderSelection(Traversal mode);  // same set, traversal order
    [[nodiscard]] const std::vector<FixtureId>& selection() const {
        return selection_;
    }
    [[nodiscard]] bool isSelected(FixtureId id) const;
    [[nodiscard]] std::size_t selectionSize() const { return selection_.size(); }
    // Selection undo/redo (every selection mutator records one step).
    bool undoSelection();
    bool redoSelection();
    [[nodiscard]] bool canUndoSelection() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedoSelection() const { return !redo_.empty(); }
    void setHistoryLimit(std::size_t n) { historyLimit_ = n; }

    // ---- cursor & anchor (keyboard navigation)
    [[nodiscard]] GridCell cursor() const { return cursor_; }
    [[nodiscard]] std::optional<GridCell> anchor() const { return anchor_; }
    void setCursor(GridCell cell, bool setAnchor = false);
    // Move cursor; skipEmpty hops to the next occupied cell in that
    // direction (row/column scan). Clamps at the extent unless wrap.
    GridCell moveCursor(int dRow, int dCol, bool skipEmpty = false,
                        bool wrap = false);
    void setAnchorToCursor() { anchor_ = cursor_; }
    void clearAnchor() { anchor_.reset(); }
    // Select the rectangle anchor..cursor (anchor defaults to cursor).
    void extendSelectionToCursor(RecallMode mode = RecallMode::Replace);
    // Toggle the fixture under the cursor in the selection.
    bool toggleCursorFixture();

    // ---- subselection (blocks / wings over the selection order)
    enum class Partition { Blocks, Wings, OddEven, Halves };
    // Partition the current selection; active block starts at 0.
    // Blocks: consecutive groups of `size`. Wings: symmetric pairs.
    void setPartition(Partition mode, std::size_t size = 2);
    void clearPartition();
    [[nodiscard]] std::vector<std::vector<FixtureId>> blocks() const {
        return blocks_;
    }
    [[nodiscard]] std::optional<std::size_t> activeBlock() const {
        return activeBlock_;
    }
    [[nodiscard]] std::vector<FixtureId> activeBlockIds() const;
    // Step the active block (wrapping); returns its fixtures.
    std::vector<FixtureId> nextBlock(bool forward = true);
    bool setActiveBlock(std::size_t index);
    // Make the active block the whole selection (history-recorded).
    bool commitActiveBlock();

    // ---- desk interop
    void applyTo(Selection& selection) const;
    // Set the desk's active-programmer selection (blind-aware, one
    // undo step on that programmer).
    void applyToDesk(prog2::ProgrammerDesk& desk) const;
    // Adopt the desk's active selection as the grid selection.
    void captureFromDesk(const prog2::ProgrammerDesk& desk);

    // Raw state for persistence.
    [[nodiscard]] const std::map<FixtureId, GridCell>& cells() const {
        return cells_;
    }
    void setState(std::map<FixtureId, GridCell> cells,
                  std::vector<FixtureId> selection, GridCell cursor);
private:
    std::map<FixtureId, GridCell> cells_;
    std::vector<FixtureId> selection_;
    GridCell cursor_{0, 0};
    std::optional<GridCell> anchor_;
    std::vector<std::vector<FixtureId>> undo_, redo_;
    std::size_t historyLimit_ = 100;
    std::vector<std::vector<FixtureId>> blocks_;
    std::optional<std::size_t> activeBlock_;
    void recordHistory();
    void setSelectionRaw(std::vector<FixtureId> ids);  // dedupe + record
};

// ------------------------------------------------------------------ facade
// Owns the prog3 desk plus all prog4 state. Resolution order:
//   prog3 desk (incl. solo/highlight) -> group masters -> park re-applied
// so park always wins and masters never override a parked parameter.
// Persistence is one JSON document (prog3 nested via its own shape);
// malformed input mutates nothing.
class Prog4Desk {
public:
    prog3::Prog3Desk prog3;
    GroupBook groups;
    SelectionGrid grid;
    PresetMetaStore presetMeta;
    PresetReferences presetRefs;

    Prog4Desk() = default;

    // Pool views are created on demand and kept per pool name.
    PresetPoolView& poolView(const std::string& pool);
    [[nodiscard]] const PresetPoolView* findPoolView(const std::string& pool) const;
    [[nodiscard]] std::map<std::string, PresetPoolView> poolViews() const {
        return views_;
    }

    // Presets with usage tracking + view bookkeeping.
    BatchReport storePreset(const std::string& pool, int slot,
                            const prog3::PresetStoreOptions& options = {});
    prog3::PresetRecallReport recallPreset(
        const std::string& pool, int slot,
        const prog3::PresetRecallOptions& options = {});
    BatchReport deletePreset(const std::string& pool, int slot,
                             bool force = false);
    BatchReport movePreset(const std::string& fromPool, int fromSlot,
                           const std::string& toPool, int toSlot,
                           bool overwrite = false);
    BatchReport copyPreset(const std::string& fromPool, int fromSlot,
                           const std::string& toPool, int toSlot,
                           bool overwrite = false);
    BatchReport compactPool(const std::string& pool, int startSlot = 1);
    BatchReport sortPoolByName(const std::string& pool, int startSlot = 1);
    [[nodiscard]] std::uint64_t tick() const { return tick_; }

    // Groups / grid against the desk's active programmer.
    bool recallGroup(int id, RecallMode mode = RecallMode::Replace);
    bool recallGroupExpression(const std::string& expression,
                               RecallMode mode = RecallMode::Replace,
                               std::string* error = nullptr);
    void applyGridSelection();   // grid selection -> active programmer
    void captureGridSelection(); // active programmer -> grid selection

    [[nodiscard]] ResolvedMap resolve(const ValueMap& base = {},
                                      bool previewBlind = false) const;
    [[nodiscard]] ValueMap outputValues(const ValueMap& base = {},
                                        bool previewBlind = false) const {
        return prog2::flatten(resolve(base, previewBlind));
    }

    [[nodiscard]] std::string toJson() const;
    bool fromJson(const std::string& json, std::string* error = nullptr);
private:
    std::map<std::string, PresetPoolView> views_;  // key: lower-cased pool
    std::uint64_t tick_ = 0;
};

} // namespace lumen::prog4
