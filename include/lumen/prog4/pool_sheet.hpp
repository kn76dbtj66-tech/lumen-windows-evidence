#pragma once
// LUMEN prog4 pool/sheet models — the core model API the QML preset-pool
// page (S11.01) and fixture sheet (S08.04) bind to. QML lives elsewhere;
// everything here is plain C++20 over the real programmer/presets
// (Prog4Desk -> prog3 pools -> prog2 programmer), the real patch
// (core::PatchManager) and the real virtual DMX engine snapshot
// (core::FrameSnapshot). Demo/virtual only: rendering writes into the
// in-memory DmxEngine, nothing transmits.
//
// PresetPoolModel: paged cells, store/recall/update/delete/rename/lock/
// duplicate over the desk, ranked cross-pool search with result paging,
// pool-mutation undo/redo (recall undo is the programmer's own step),
// apply-to-DMX end to end, and ai_hooks (read/suggest-preview/apply as
// validated undoable intents/teach/explain).
//
// FixtureSheetModel: rows built from the patch, live attribute values
// decoded from an engine FrameSnapshot plus programmer provenance from
// the desk resolution, changed-cell tracking between refreshes,
// search/filter/sort/paging, and two-way selection sync with the desk's
// active programmer (blind-aware).
#include "lumen/core/dmx_engine.hpp"
#include "lumen/core/fixture.hpp"
#include "lumen/prog4/prog4.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::prog4 {

// ------------------------------------------------------------- ai_hooks
// Shared teach/explain log: every AI intent preview/apply/feedback is
// recorded with its rationale and confidence. AI never mutates directly:
// apply routes through the same validated, undoable model operations a
// human tap would use.
struct AiLogEntry {
    std::string action;      // preview / apply / reject / teach-accept / teach-reject
    std::string summary;
    double confidence = 0.0; // 0..1, as supplied by the proposer
    bool applied = false;
    bool operator==(const AiLogEntry&) const = default;
};
struct AiIntent {
    enum class Kind { Store, Recall, Update, Delete, Rename, SelectFixtures };
    Kind kind = Kind::Recall;
    std::string pool;                 // preset intents
    int slot = 0;
    std::string name;                 // store/rename target name
    std::string needle;               // SelectFixtures: sheet search needle
    double confidence = 0.0;
    std::string rationale;
};
struct AiPreview {
    bool valid = false;
    std::string message;              // why invalid, or what would happen
    std::size_t affectedValues = 0;   // preset values / fixtures touched
    std::vector<std::string> warnings; // locked, referenced, empty selection...
};

// ------------------------------------------------------- DMX rendering
struct DmxRenderReport {
    bool ok = false;
    std::string message;
    std::size_t fixturesWritten = 0;
    std::size_t channelsWritten = 0;  // attribute writes (16-bit = 1)
    std::size_t unmappedValues = 0;   // programmer values with no channel
    std::size_t unpatchedFixtures = 0;
};
// Render the desk's resolved output values into a virtual engine layer
// through the patch (profile mode channel map, per-attribute bit depth,
// LTP). Creates the layer if missing; clears it first when asked so a
// released value does not linger. Park/group-master resolution is the
// desk's, so what renders is exactly what outputValues() reports.
DmxRenderReport renderDeskToEngine(const Prog4Desk& desk,
                                   const core::PatchManager& patch,
                                   core::DmxEngine& engine,
                                   const std::string& layer = "programmer",
                                   bool clearLayerFirst = true);

// ----------------------------------------------------- preset pool model
struct PresetSearchHit {
    std::string pool;
    int slot = 0;
    std::string name, tag;
    PresetScope scope = PresetScope::Selective;
    bool locked = false, pinned = false, referenced = false;
    std::size_t valueCount = 0, fixtureCount = 0;
    int score = 0;  // exact 100, prefix 80, word-prefix 60, substring 40,
                    // tag/notes 20; +5 pinned. Higher first.
    bool operator==(const PresetSearchHit&) const = default;
};
struct PresetSearchPage {
    std::vector<PresetSearchHit> hits;
    std::size_t total = 0;
    int page = 0, pageCount = 0;
};

class PresetPoolModel {
public:
    explicit PresetPoolModel(Prog4Desk& desk) : desk_(desk) {}
    [[nodiscard]] Prog4Desk& desk() { return desk_; }

    // Current pool + paging (delegates to the desk's per-pool view).
    void setPool(std::string pool);
    [[nodiscard]] const std::string& pool() const { return pool_; }
    [[nodiscard]] std::vector<std::string> pools() const;  // known + groups
    void setLayout(PoolLayout layout);
    [[nodiscard]] int page() const;
    [[nodiscard]] int pageCount() const;
    bool goToPage(int page);
    bool nextPage(bool wrap = true);
    bool previousPage(bool wrap = true);
    [[nodiscard]] int cursorSlot() const;
    int moveCursor(int dRow, int dCol);
    bool goToSlot(int slot);
    [[nodiscard]] std::vector<PresetCell> cells() const;       // current page
    [[nodiscard]] std::optional<PresetCell> cell(int slot) const;
    [[nodiscard]] std::optional<int> lastRecalled() const;
    [[nodiscard]] PoolStats stats() const;

    // Mutations. Store/update/delete/rename/lock/duplicate are one
    // pool-undo step each; recall is one programmer-undo step (the
    // desk's) and is not on the pool stack. Locked/referenced guards
    // come from prog4/prog3 and are never bypassed silently.
    BatchReport store(int slot, const prog3::PresetStoreOptions& options = {});
    BatchReport storeAtCursor(const prog3::PresetStoreOptions& options = {});
    BatchReport update(int slot);  // from desk, keeps name/tag/scope
    prog3::PresetRecallReport recall(
        int slot, const prog3::PresetRecallOptions& options = {});
    BatchReport remove(int slot, bool force = false);
    BatchReport rename(int slot, std::string name);
    BatchReport setLocked(int slot, bool locked);
    BatchReport setPinned(int slot, bool pinned);
    // Copy to the next free slot in the same pool; report.affected=1 and
    // message carries the new slot, or ok=false when the pool is full.
    BatchReport duplicate(int slot);
    [[nodiscard]] std::optional<int> nextFreeSlot(int from = 1) const;

    // Pool-mutation undo/redo (bounded). Restores presets + metadata +
    // references atomically; the programmer is untouched.
    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    void setHistoryLimit(std::size_t n) { historyLimit_ = n; }

    // Search/filter. Empty needle + default filter lists the pool
    // (pinned first). searchAll ranks across every pool; both page.
    [[nodiscard]] std::vector<PresetSearchHit> search(
        const std::string& needle, const PresetFilter& filter = {}) const;
    [[nodiscard]] std::vector<PresetSearchHit> searchAll(
        const std::string& needle, const PresetFilter& filter = {}) const;
    [[nodiscard]] PresetSearchPage searchPage(const std::string& needle,
                                              int page, int pageSize,
                                              bool allPools = false,
                                              const PresetFilter& filter = {}) const;

    // Recall then render: the apply path a pool tap takes to DMX.
    struct ApplyReport {
        prog3::PresetRecallReport recall;
        DmxRenderReport render;
        [[nodiscard]] bool ok() const { return recall.ok && render.ok; }
    };
    ApplyReport applyToDmx(int slot, const core::PatchManager& patch,
                           core::DmxEngine& engine,
                           const prog3::PresetRecallOptions& options = {});

    // ai_hooks
    [[nodiscard]] std::string aiRead() const;  // compact state summary
    [[nodiscard]] AiPreview aiPreview(const AiIntent& intent) const;
    // Validates (confidence in 0..1, slot/pool real, guards honoured)
    // then applies through the undoable ops above. Logs either way.
    BatchReport aiApply(const AiIntent& intent);
    void aiTeach(const AiIntent& intent, bool accepted);
    [[nodiscard]] const std::vector<AiLogEntry>& aiLog() const { return aiLog_; }

private:
    struct Snapshot {
        std::map<std::string, std::map<int, Preset>> pools;
        std::map<std::pair<std::string, int>, PresetMeta> meta;
        std::vector<PresetRef> refs;
    };
    [[nodiscard]] Snapshot snapshot() const;
    void restore(const Snapshot& snap);
    // Run a pool mutation as one undo step: snapshot first, keep it
    // only when the op succeeded and actually changed pool state.
    template <typename Fn>
    BatchReport undoable(Fn&& fn) {
        Snapshot before = snapshot();
        BatchReport r = fn();
        if (r.ok && !(snapshot().pools == before.pools &&
                      snapshot().meta == before.meta &&
                      snapshot().refs == before.refs)) {
            undo_.push_back(std::move(before));
            if (undo_.size() > historyLimit_)
                undo_.erase(undo_.begin(),
                            undo_.begin() + static_cast<long>(
                                                undo_.size() - historyLimit_));
            redo_.clear();
        }
        return r;
    }
    Prog4Desk& desk_;
    std::string pool_ = "All";
    std::vector<Snapshot> undo_, redo_;
    std::size_t historyLimit_ = 100;
    std::vector<AiLogEntry> aiLog_;
};

// ---------------------------------------------------- fixture sheet model
struct SheetCell {
    std::string attribute;                 // normalised, e.g. "dimmer"
    double live = 0.0;                     // decoded from engine snapshot
    std::uint32_t liveRaw = 0;             // raw DMX value at bit depth
    int bits = 8;
    std::optional<double> programmer;      // desk-resolved value, if any
    std::string source;                    // provenance layer name
    bool parked = false;
    bool changed = false;                  // live moved since last refresh
    [[nodiscard]] std::string percentText() const;  // "75%"
    bool operator==(const SheetCell&) const = default;
};
struct SheetRow {
    FixtureId id = 0;
    std::string name, profileId, profileName, modeName;
    int universe = 1, address = 1, footprint = 0;
    bool selected = false;
    bool parked = false;        // any attribute parked
    bool active = false;        // any live value > 0
    std::vector<SheetCell> cells;  // profile channel order
    [[nodiscard]] const SheetCell* cell(const std::string& attr) const;
    [[nodiscard]] double dimmer() const;  // live dimmer, 0 if none
    bool operator==(const SheetRow&) const = default;
};
struct SheetFilter {
    std::string needle;  // id/name/profile/mode/attribute/universe.address
    bool selectedOnly = false;
    bool parkedOnly = false;
    bool activeOnly = false;
    std::optional<int> universe;
};
enum class SheetSort { Id, Name, Patch, DimmerDesc };
struct SheetPage {
    std::vector<SheetRow> rows;
    std::size_t total = 0;
    int page = 0, pageCount = 0;
};
struct SheetStats {
    std::size_t fixtures = 0, selected = 0, active = 0, parked = 0;
    std::size_t changedCells = 0;  // in the last refresh
    std::uint64_t frame = 0;       // engine frame of the last snapshot
};

class FixtureSheetModel {
public:
    FixtureSheetModel(Prog4Desk& desk, const core::PatchManager& patch)
        : desk_(desk), patch_(patch) {}

    // Rebuild the row catalogue from the patch (call after patch edits).
    // Live values reset; selection is kept for fixtures still patched.
    void rebuild();
    // Live refresh: decode every patched channel from the snapshot and
    // overlay programmer provenance from the desk resolution. Cells
    // whose live value moved since the previous refresh are flagged.
    void refresh(const core::FrameSnapshot& snapshot);
    // Convenience: snapshot the engine + refresh (one virtual frame).
    void refreshFromEngine(core::DmxEngine& engine);
    [[nodiscard]] SheetStats stats() const;
    [[nodiscard]] std::vector<std::string> columns() const;  // union, canonical

    // Query: filter + sort + page over the refreshed rows.
    [[nodiscard]] std::vector<SheetRow> rows(
        const SheetFilter& filter = {},
        SheetSort sort = SheetSort::Id) const;
    [[nodiscard]] SheetPage page(const SheetFilter& filter, SheetSort sort,
                                 int page, int pageSize) const;
    [[nodiscard]] const SheetRow* row(FixtureId id) const;
    [[nodiscard]] std::size_t size() const { return rows_.size(); }

    // Selection sync with the desk's active programmer (blind-aware).
    void syncFromDesk();
    // Push the sheet selection into the programmer (one undo step).
    void applyToDesk(RecallMode mode = RecallMode::Replace);
    [[nodiscard]] std::vector<FixtureId> selection() const;
    [[nodiscard]] bool isSelected(FixtureId id) const;
    // Row tap: additive=false replaces, true toggles (ctrl/cmd-click).
    // Also pushes to the desk when syncToDesk is set (default on).
    bool tapRow(FixtureId id, bool additive = false);
    // Shift-click: select the filtered-order range anchor..id.
    bool selectRange(FixtureId anchor, FixtureId id,
                     const SheetFilter& filter = {},
                     SheetSort sort = SheetSort::Id);
    void selectAllFiltered(const SheetFilter& filter = {},
                           SheetSort sort = SheetSort::Id);
    void clearSelection();
    bool syncToDesk = true;

    // ai_hooks
    [[nodiscard]] std::string aiRead() const;
    [[nodiscard]] AiPreview aiPreview(const AiIntent& intent) const;
    BatchReport aiApply(const AiIntent& intent);  // SelectFixtures only
    void aiTeach(const AiIntent& intent, bool accepted);
    [[nodiscard]] const std::vector<AiLogEntry>& aiLog() const { return aiLog_; }

private:
    void pushSelection();
    Prog4Desk& desk_;
    const core::PatchManager& patch_;
    std::vector<SheetRow> rows_;  // catalogue order = patch order (by id)
    std::vector<FixtureId> selection_;  // ordered, duplicate-free
    std::size_t changedCells_ = 0;
    std::uint64_t frame_ = 0;
    bool hasRefreshed_ = false;
    std::vector<AiLogEntry> aiLog_;
};

} // namespace lumen::prog4
