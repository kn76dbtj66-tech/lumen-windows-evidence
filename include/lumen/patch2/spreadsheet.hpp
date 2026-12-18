#pragma once
// LUMEN patch2 spreadsheet: patch grid/spreadsheet editor model (S07.01)
// with multi-break fixture patching (S07.05), wired to the real
// core::PatchManager -- the manager stays the single authority, every edit
// is validated against a trial copy first and applied through manager
// primitives only (patch/patchBatch/unpatch/move/rename/groups), so a
// refused edit never leaves a partial state behind.
//
// Multi-break representation (honest, documented): core::FixtureInstance
// carries one universe/address, so a fixture split into N breaks is stored
// as N manager instances: break 1 keeps the fixture id, breaks 2..N are
// companion instances with ids >= kCompanionIdBase. Each break gets a
// generated slice profile "<profile>#break<part>.<fixtureId>" (mode
// "<mode>#break<part>") whose channels are the exact channel slice of the
// original mode -- attribute names/bits/defaults preserved, a multi-byte
// attribute may never be split across breaks. Consequences, by design:
//   * occupancy/conflict validation is the manager's own, per break;
//   * other consumers of the manager see companions as extra fixtures
//     named "<name> [break N]" (visible, never hidden);
//   * refresh() re-derives rows (incl. breaks) from the manager alone via
//     the slice-profile encoding, so a reloaded patch keeps its breaks.
// Undo/redo: each sheet operation records the real number of manager undo
// steps it created plus before/after fingerprints of the manager fixture
// list; undo()/redo() refuse (by name) if the manager changed behind the
// sheet's back instead of undoing somebody else's edit. Generated slice
// profiles are library data and stay in the profile library after undo
// (same contract as PatchManager profiles).
// Demo mode: universes are virtual; writeAttribute() writes into the
// in-memory core::DmxEngine only, nothing outputs DMX/network.
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/dmx_engine.hpp"
#include "lumen/patch2/common.hpp"
#include "lumen/patch2/conflicts.hpp"

namespace lumen::patch2 {

// Companion (break >= 2) manager ids are allocated from this base upward;
// user fixture ids in this range are treated as reserved by the sheet.
inline constexpr int kCompanionIdBase = 900000;

struct BreakPart {
    int part = 1;        // 1-based, contiguous within the row
    int managerId = 0;   // PatchManager instance id (fixtureId for part 1)
    int universe = 1;
    int address = 1;     // 1-based start slot
    int footprint = 0;   // DMX slots of this break
    int slotOffset = 0;  // offset of this break inside the full mode footprint
    [[nodiscard]] SlotRange range() const {
        return {universe, address, footprint > 0 ? address + footprint - 1 : address - 1};
    }
};

struct SheetRow {
    int fixtureId = 0;
    std::string name;
    std::string profileId; // original profile (slice suffix stripped)
    std::string modeName;  // original mode
    std::string group;     // first manager group containing the fixture, "" if none
    std::vector<BreakPart> breaks; // sorted by part, never empty for a live row
    [[nodiscard]] bool multiBreak() const { return breaks.size() > 1; }
    [[nodiscard]] int totalFootprint() const {
        int n = 0;
        for (const auto& b : breaks) n += b.footprint;
        return n;
    }
};

enum class SheetColumn { Name, Universe, Address, Profile, Mode };

struct CellEdit {
    int fixtureId = 0;
    int part = 1; // break part for Universe/Address; ignored for Name/Profile/Mode
    SheetColumn column = SheetColumn::Address;
    std::string value; // raw cell text; ints parsed strictly, never clamped
};

struct AttributeAddress {
    int universe = 1;
    int channel = 1; // 1-based DMX channel of the attribute's coarse byte
    int bits = 8;
    int part = 1;    // break containing the attribute
};

class PatchSpreadsheet {
public:
    explicit PatchSpreadsheet(core::PatchManager& manager) : manager_(manager) { refresh(); }

    // Re-derive rows from the manager (after external manager edits).
    // Clears sheet undo/redo: history no longer describes this state.
    void refresh();
    [[nodiscard]] const std::vector<SheetRow>& rows() const { return rows_; }
    [[nodiscard]] const SheetRow* row(int fixtureId) const;

    // Live occupancy: channel -> parent fixture id (0 = free), breaks mapped
    // back to their fixture. Live conflicts over the expanded break list
    // (ids mapped to parents); clean for any state the manager accepted.
    [[nodiscard]] std::array<int, 512> occupancy(int universe) const;
    [[nodiscard]] ConflictReport conflicts() const;

    // Dry-run validation for live cell feedback: "" when the edit would
    // apply, else the refusal reason. Never mutates.
    [[nodiscard]] std::string validateCell(const CellEdit& edit) const;
    // Validated apply (trial copy first, atomic refusal). Universe/Address
    // edit one break; Name renames primary + companions; Profile/Mode only
    // on single-break rows (merge breaks first) and re-validate footprint.
    OpResult editCell(const CellEdit& edit);
    OpResult addFixture(core::FixtureInstance fixture);
    OpResult removeFixture(int fixtureId); // cascades to companions

    // Split a fixture's mode footprint into breaks. breakFootprints sum to
    // the mode footprint, boundaries on channel edges; placements[i] is the
    // (universe,address) of break i+1. Merge restores the original
    // profile/mode as one instance at (universe,address).
    OpResult splitBreaks(int fixtureId, std::vector<int> breakFootprints,
                         std::vector<std::pair<int, int>> placements);
    OpResult mergeBreaks(int fixtureId, int universe, int address);

    // Batch fill: place the listed rows sequentially from
    // (universe,address) with `gap` free slots between rows; each row's
    // other breaks shift by the same delta as break 1 (same-universe
    // breaks only -- a row whose breaks span universes is refused by name
    // rather than silently re-homed). wrap=true continues on universe+1
    // when a row no longer fits. Whole final state validated first.
    OpResult fillAddresses(const std::vector<int>& fixtureIds, int universe, int address,
                           int gap = 0, bool wrap = false);
    // Batch rename with pattern tokens {n} (1-based position) and {id}.
    OpResult fillNames(const std::vector<int>& fixtureIds, const std::string& pattern);

    // CSV round-trip, one line per break:
    // fixture_id,name,profile,mode,group,break,universe,address,footprint
    // Import replaces the sheet's fixtures atomically (validated on a trial
    // manager first; profiles must already exist in the manager library).
    [[nodiscard]] std::string exportCsv() const;
    OpResult importCsv(const std::string& csv);

    // Attribute -> DMX slot through the break layout; writeAttribute puts a
    // normalized value into the in-memory DMX engine at that slot
    // (patch -> footprint end-to-end proof; no physical output).
    [[nodiscard]] std::optional<AttributeAddress> attributeAddress(
        int fixtureId, const std::string& attribute) const;
    bool writeAttribute(core::DmxEngine& dmx, const std::string& layer, int fixtureId,
                        const std::string& attribute, double value01) const;

    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undoStack_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redoStack_.empty(); }
    [[nodiscard]] std::string lastUndoError() const { return lastUndoError_; }

private:
    struct HistoryEntry {
        std::vector<SheetRow> rowsBefore;
        std::vector<SheetRow> rowsAfter;
        int undoSteps = 0;
        std::string fingerprintBefore;
        std::string fingerprintAfter;
    };
    // Runs `apply` on a trial copy; only on success runs it on the real
    // manager, records history, refreshes rows. `apply` must be a pure
    // function of the manager it is given (deterministic id allocation).
    template <typename Apply>
    OpResult transact(Apply&& apply);
    [[nodiscard]] std::string fingerprint() const;

    core::PatchManager& manager_;
    std::vector<SheetRow> rows_;
    std::vector<HistoryEntry> undoStack_;
    std::vector<HistoryEntry> redoStack_;
    std::string lastUndoError_;
};

} // namespace lumen::patch2
