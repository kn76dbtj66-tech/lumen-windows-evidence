#pragma once
// Mode editor model: the ordered DMX slot list of one fixture mode.
// Slot CRUD / multi-select batch, duplicate & unknown-reference detection,
// fine-channel adjacency checks, patch-address preview (virtual only),
// mode comparison and derived-mode generators. Undo/redo included.
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/fix2/common.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix2 {

using fixtures::Channel;
using fixtures::FixtureDefinition;
using fixtures::Mode;

struct PatchSlot {
    std::size_t slot = 0;                    // 0-based slot index
    std::optional<std::string> channelKey;   // nullopt = empty slot
    int universe = 1;                        // 1-based, virtual preview only
    int address = 1;                         // 1..512 within universe
};
struct PatchPreview {
    std::vector<PatchSlot> slots;
    int startUniverse = 1, startAddress = 1;
    int endUniverse = 1, endAddress = 0; // address of last slot (0 = empty mode)
    int universesSpanned = 0;
    bool fitsOneUniverse = true;
};

struct ModeDiff {
    bool identical = false;
    int footprintDelta = 0;                       // other - this
    std::vector<std::string> added;               // in other, not in this (multiset)
    std::vector<std::string> removed;             // in this, not in other (multiset)
    std::vector<std::pair<std::string, std::pair<int, int>>> moved; // key, {from,to}
    std::size_t commonPrefix = 0;                 // leading identical slots
};

class ModeEditor {
public:
    explicit ModeEditor(Mode mode);
    ModeEditor(Mode mode, std::vector<std::string> knownChannelKeys);
    // Full channel info enables fine-adjacency / attribute checks.
    void setKnownChannels(const std::map<std::string, Channel>& channels);
    void setKnownChannelKeys(std::vector<std::string> keys);

    [[nodiscard]] const Mode& mode() const { return mode_; }
    [[nodiscard]] int footprint() const { return mode_.footprint(); }
    [[nodiscard]] bool dirty() const { return dirty_; }
    void markSaved() { dirty_ = false; }

    bool apply(const std::string& label, const std::function<void(Mode&)>& fn);
    bool rename(const std::string& name, const std::string& shortName,
                std::string* error = nullptr);

    // Slot CRUD. key == nullopt inserts/sets an empty (unused) slot.
    bool appendSlot(std::optional<std::string> key);
    bool insertSlot(std::size_t pos, std::optional<std::string> key);
    bool insertSlots(std::size_t pos, const std::vector<std::optional<std::string>>& keys);
    bool setSlot(std::size_t pos, std::optional<std::string> key);
    bool removeSlot(std::size_t pos);
    bool removeSlots(std::vector<std::size_t> positions); // batch, any order
    bool duplicateSlot(std::size_t pos);                  // copy inserted after
    bool moveSlot(std::size_t from, std::size_t to);
    bool swapSlots(std::size_t a, std::size_t b);
    void clearSlots();
    int trimTrailingNulls(); // returns slots removed
    int compactNulls();      // remove every empty slot, returns count

    [[nodiscard]] std::vector<std::string> usedKeys() const;      // in slot order, dups kept
    [[nodiscard]] std::vector<std::string> duplicateKeys() const; // keys used >1x, sorted
    [[nodiscard]] std::vector<std::string> unknownKeys() const;   // not in known set
    [[nodiscard]] std::vector<std::size_t> emptySlots() const;
    [[nodiscard]] std::optional<std::size_t> indexOf(const std::string& key) const;
    [[nodiscard]] std::vector<std::size_t> indicesOf(const std::string& key) const;
    [[nodiscard]] bool contains(const std::string& key) const { return indexOf(key).has_value(); }

    // allowDuplicates: pixel/matrix modes legitimately repeat a template key
    // pattern only via distinct expanded keys, so duplicates default to error.
    [[nodiscard]] Issues validate(bool allowDuplicates = false) const;
    // Virtual patch preview: where each slot would land. nullopt when
    // universe<1 or startAddress outside 1..512. Never drives output.
    [[nodiscard]] std::optional<PatchPreview> patchPreview(int universe, int startAddress) const;
    [[nodiscard]] ModeDiff compare(const Mode& other) const;

    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    [[nodiscard]] std::string lastLabel() const { return lastLabel_; }

private:
    void checkpoint(const std::string& label);
    Mode mode_;
    std::set<std::string> known_;
    std::map<std::string, Channel> knownChannels_;
    bool hasKnown_ = false;
    std::vector<Mode> undo_, redo_;
    std::string lastLabel_;
    bool dirty_ = false;
    static constexpr std::size_t kMaxUndo = 100;
};

// ---- derived-mode generators (pure functions over a definition) ----
// Canonical attribute ordering rank (Dimmer first ... Control last).
[[nodiscard]] int attributeRank(const std::string& attribute);
[[nodiscard]] Mode modeFromChannels(const std::string& name, const std::string& shortName,
                                    const std::vector<std::string>& keys);
// Same mode without fine channels ("basic" variant); empty slots kept.
[[nodiscard]] Mode coarseOnlyMode(const FixtureDefinition& def, const Mode& src,
                                  const std::string& name = "");
// Slots reordered by attributeRank (stable; empty slots move to the end).
[[nodiscard]] Mode canonicalOrderMode(const FixtureDefinition& def, const Mode& src,
                                      const std::string& name = "");
// Same mode without channels whose attribute is in `attributes`.
[[nodiscard]] Mode modeWithoutAttributes(const FixtureDefinition& def, const Mode& src,
                                         const std::set<std::string>& attributes,
                                         const std::string& name = "");

} // namespace lumen::fix2
