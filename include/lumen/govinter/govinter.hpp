#pragma once
// S01.90 govinter: governance/docs/ledger interaction depth. Model only,
// deterministic, no dependencies. Demo only: no TX/RDM/laser, no dataset,
// nothing here grants VERIFIED status (see batch guard below).
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::govinter {

enum class Status { Planned, Partial, Implemented, Verified, Blocked, Missing };
[[nodiscard]] std::string_view status_name(Status s) noexcept;
[[nodiscard]] std::optional<Status> status_from_name(std::string_view name) noexcept;
// Ledger credit: Verified=1, Implemented=0.5, Partial=0.25, else 0.
[[nodiscard]] double status_credit(Status s) noexcept;

struct Entry {
    std::string id;       // e.g. "S01.90"
    std::string title;
    std::string section;  // e.g. "S01"
    Status status{Status::Planned};
    int weight{1};        // 1..10
    std::string owner;    // empty = unassigned
    std::vector<std::string> tags;
    bool reviewed{false};
    bool pinned{false};
};

struct SearchFilter {
    std::string text;     // case-insensitive substring: id/title/section/owner/tags
    std::string section;
    std::string owner;
    std::string tag;
    std::optional<Status> status;
    int min_weight{1};
    bool only_selected{false};
    bool only_unreviewed{false};
};

struct EntryPatch {
    std::optional<Status> status;
    std::optional<std::string> owner;
    std::optional<bool> reviewed;
    std::optional<bool> pinned;
    std::string add_tag;    // empty = none
    std::string evidence;   // required to set Status::Verified
};

struct BatchResult {
    std::vector<std::string> changed;
    std::vector<std::string> missing;
    std::string error;
    [[nodiscard]] bool ok() const noexcept { return error.empty(); }
};

struct EntryState {
    std::string id;
    Status status{Status::Planned};
    std::string owner;
    bool reviewed{false};
    bool pinned{false};
    bool selected{false};
};

struct Profile {
    std::string name;
    std::vector<EntryState> entries;
};

enum class AccessibleAction { ToggleSelect, MarkReviewed, TogglePin };
enum class ActionResult { Applied, NoChange, NotFound };

struct AccessibilityNode {
    std::string id;
    std::string label;  // "S01.90 Governance interaction depth"
    std::string role;   // "checkbox"
    bool checked{false};  // selected
    std::string value_text;  // "PLANNED · w4 · Nova"
    std::vector<AccessibleAction> actions;
};

class GovernanceRegistry {
public:
    // Rejects empty id/title/section, weight outside 1..10, duplicate ids,
    // empty/duplicate tags. Tags are stored sorted for determinism.
    [[nodiscard]] bool add(Entry entry);
    [[nodiscard]] bool remove(std::string_view id);  // also deselects
    [[nodiscard]] const Entry* find(std::string_view id) const;
    [[nodiscard]] std::vector<Entry> snapshot() const;  // sorted by id
    [[nodiscard]] std::vector<Entry> search(const SearchFilter& filter = {}) const;
    [[nodiscard]] std::size_t size() const noexcept;

    // Multi-select. Unknown ids are ignored; returns selection size.
    std::size_t select(const std::vector<std::string_view>& ids);
    std::size_t deselect(const std::vector<std::string_view>& ids);
    [[nodiscard]] bool toggle_select(std::string_view id);
    std::size_t select_filtered(const SearchFilter& filter);
    void clear_selection() noexcept;
    [[nodiscard]] bool is_selected(std::string_view id) const;
    [[nodiscard]] std::vector<std::string> selection() const;  // sorted

    // Batch ops. Duplicate ids collapse; known entries update even when
    // others are missing; an invalid patch updates nothing. Setting
    // Verified without evidence is invalid (honest-status guard).
    [[nodiscard]] BatchResult apply_batch(const std::vector<std::string_view>& ids,
                                          const EntryPatch& patch);
    [[nodiscard]] BatchResult apply_to_selection(const EntryPatch& patch);
    [[nodiscard]] BatchResult apply_profile(const Profile& profile);

    [[nodiscard]] std::size_t count_by_status(Status s) const;
    [[nodiscard]] double weighted_credit() const;  // 0..1, 0 when empty
    [[nodiscard]] Profile capture_profile(std::string name) const;
    [[nodiscard]] std::vector<AccessibilityNode> accessibility_nodes() const;
    [[nodiscard]] ActionResult perform_accessible_action(std::string_view id,
                                                         AccessibleAction action);

private:
    std::map<std::string, Entry> entries_;
    std::set<std::string> selection_;
};

// Versioned percent-escaped LGOV1 codec; entries sorted by id.
// Invalid profiles encode/decode to nullopt.
[[nodiscard]] std::optional<std::string> encode_profile(const Profile& profile);
[[nodiscard]] std::optional<Profile> decode_profile(std::string_view encoded);

} // namespace lumen::govinter
