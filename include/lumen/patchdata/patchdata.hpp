#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::patchdata {

template <typename T>
struct Result {
    bool ok{};
    T value{};
    std::string error;

    explicit operator bool() const noexcept { return ok; }

    static Result success(T result) {
        return {true, std::move(result), {}};
    }

    static Result failure(std::string message) {
        return {false, {}, std::move(message)};
    }
};

struct Channel {
    std::string name;
    std::uint16_t offset{};
    std::uint8_t default_value{};

    friend bool operator==(const Channel&, const Channel&) = default;
};

struct Profile {
    std::string name;
    std::vector<Channel> channels;

    std::uint16_t footprint() const noexcept;
    friend bool operator==(const Profile&, const Profile&) = default;
};

bool validate_profile(const Profile& profile, std::string* error = nullptr);
Result<std::string> encode_profile(const Profile& profile);
Result<Profile> decode_profile(std::string_view encoded);

struct PatchEntry {
    std::string id;
    std::string fixture;
    std::string profile;
    std::uint16_t universe{};
    std::uint16_t address{};
    std::uint16_t footprint{};
    std::vector<std::string> tags;
    // Depth (S07.91): locked entries refuse edit/remove/batch,
    // favorites filter/sort, note is operator annotation. Model
    // only: a patch entry never patches a real fixture, TX OFF.
    bool locked{};
    bool favorite{};
    std::string note{};

    friend bool operator==(const PatchEntry&, const PatchEntry&) = default;
};

struct PatchTemplate {
    std::string name;
    std::string fixture;
    std::string profile;
    std::uint16_t footprint{};
    std::vector<std::string> tags;
};

enum class SortKey { Id, Fixture, Profile, Address, Registry, Footprint };

struct SearchQuery {
    std::string text;
    std::optional<std::uint16_t> universe;
    std::optional<std::string> profile;
    std::optional<std::string> tag;
    std::optional<std::uint16_t> min_address;
    std::optional<std::uint16_t> max_address;
    SortKey sort{SortKey::Id};
    bool descending{};
    bool favorites_only{};
    bool locked_only{};
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };

struct ImportResult {
    std::size_t added{};
    std::size_t replaced{};
    std::size_t renamed{};
    std::size_t skipped{};
    bool valid{};
};

struct BatchResult {
    std::size_t changed{};
    std::size_t locked{};
    std::size_t missing{};
    std::size_t skipped{};
    bool valid{};
};

struct PatchStats {
    std::size_t entries{};
    std::size_t universes{};
    std::size_t used_slots{};
    std::size_t free_slots{};      // inside used universes only
    std::size_t locked{};
    std::size_t favorites{};
    std::size_t largest_gap{};
    std::size_t issue_count{};
    std::vector<std::string> diagnostics;
};

struct Gap {
    std::uint16_t universe{};
    std::uint16_t start{};
    std::uint16_t size{};
    friend bool operator==(const Gap&, const Gap&) = default;
};

class EntryRegistry {
public:
    bool add(const PatchEntry& entry, std::string* error = nullptr);
    bool replace(const PatchEntry& entry, std::string* error = nullptr);
    bool erase(std::string_view id);
    const PatchEntry* find(std::string_view id) const noexcept;
    std::size_t size() const noexcept;
    std::vector<PatchEntry> entries() const;
    std::vector<PatchEntry> search(const SearchQuery& query = {}) const;

    bool import_csv(std::string_view csv, std::string* error = nullptr);
    // Depth operations (all locked-safe, atomic where staged).
    bool import_csv_policy(std::string_view csv, ImportPolicy policy,
                           ImportResult* result = nullptr,
                           std::string* error = nullptr);
    bool set_locked(std::string_view id, bool value,
                    std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value,
                      std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note,
                  std::string* error = nullptr);
    bool move(std::string_view id, std::size_t new_index,
              std::string* error = nullptr);
    bool rename_id(std::string_view id, std::string new_id,
                   std::string* error = nullptr);
    // Copy to the first free slot of the same universe (unlocked).
    Result<PatchEntry> duplicate(std::string_view id, std::string new_id) const;
    // op: delete|add-tag|remove-tag|prefix-fixture|favorite|lock|
    // move-universe (value_int = universe). Locked/missing counted.
    BatchResult batch(const std::vector<std::string>& ids,
                      std::string_view op, std::string_view value_text,
                      int value_int, std::string* error = nullptr);
    std::vector<std::string> registry_order() const { return order_; }
    std::vector<Gap> gaps(std::uint16_t universe) const;
    std::optional<std::uint16_t> find_free(std::uint16_t universe,
                                           std::uint16_t footprint,
                                           std::uint16_t start = 1) const;
    PatchStats stats() const;
    // format: 0 text, 1 CSV, 2 Markdown. Print/report surface.
    Result<std::string> report(int format) const;

private:
    std::map<std::string, PatchEntry, std::less<>> entries_;
    std::vector<std::string> order_;  // registry (drag) order of ids
    // Per-universe occupied intervals [start,end] for O(log n)
    // overlap guard at large patch sizes (perf budget).
    std::map<std::uint16_t, std::map<unsigned, unsigned>> occupied_;
};

class TemplateRegistry {
public:
    bool add(const PatchTemplate& value, std::string* error = nullptr);
    const PatchTemplate* find(std::string_view name) const noexcept;
    std::vector<PatchTemplate> templates() const;
    Result<PatchEntry> instantiate(
        std::string_view name, std::string id, std::uint16_t universe,
        std::uint16_t address) const;
    bool erase(std::string_view name);
    bool rename(std::string_view name, std::string new_name,
                std::string* error = nullptr);

private:
    std::map<std::string, PatchTemplate, std::less<>> templates_;
};

Result<std::vector<PatchEntry>> import_csv(std::string_view csv);
Result<std::string> export_csv(const std::vector<PatchEntry>& entries);

// --- AI hooks (read/suggest/preview/apply/teach/explain) --------
// Suggest: first-fit placement scored by gap fit / preferred
// universe / same-profile neighbours; teach-rejected placements
// (universe:address keys) are excluded. Preview validates the
// placement against the overlap guard without mutating. Apply is
// EntryRegistry::add (validated, undoable at the bridge); the
// physical output envelope stays blocked, TX OFF.
struct PlacementRequest {
    std::string fixture;
    std::string profile;
    std::uint16_t footprint{};
    std::uint16_t preferred_universe{};  // 0 = any
    std::vector<std::string> tags;
};

struct PlacementProposal {
    bool valid{};
    PatchEntry entry;
    int score{};
    std::string rationale;
    std::string explain;
};

struct TeachFeedback {
    std::size_t accepted{};
    std::size_t rejected{};
    std::size_t edited{};
    std::vector<std::string> rejected_placements;  // "universe:address"
};

PlacementProposal propose_placement(const EntryRegistry& registry,
                                    const PlacementRequest& request,
                                    const TeachFeedback& teach = {});
// Preview text: valid placement or the named guard refusal.
std::string preview_placement(const EntryRegistry& registry,
                              const PatchEntry& entry);
std::string placement_key(std::uint16_t universe, std::uint16_t address);

} // namespace lumen::patchdata
