#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::cueinter {

enum class Error {
    none,
    invalid_argument,
    duplicate_id,
    duplicate_selection,
    not_found,
    invalid_profile
};

struct Result {
    Error error{Error::none};
    std::size_t changed{};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == Error::none;
    }
};

struct Cue {
    std::string id;
    std::string label;
    bool enabled{true};
    std::vector<std::string> tags;

    friend bool operator==(const Cue&, const Cue&) = default;
};

struct CueFilter {
    std::string query;
    std::string tag;
    std::optional<bool> enabled;

    friend bool operator==(const CueFilter&, const CueFilter&) = default;
};

struct CuePatch {
    std::optional<std::string> label;
    std::optional<bool> enabled;
    std::optional<std::vector<std::string>> tags;
};

enum class SelectionMode {
    replace,
    add,
    toggle
};

enum class AccessibilityAction {
    select,
    add_to_selection,
    toggle_selection,
    enable,
    disable
};

struct AccessibilityItem {
    std::string role{"listitem"};
    std::string id;
    std::string label;
    bool selected{};
    bool enabled{};
    std::size_t position{};
    std::size_t set_size{};

    friend bool operator==(const AccessibilityItem&,
                           const AccessibilityItem&) = default;
};

enum class AccessibilityEventKind {
    cue_added,
    cue_removed,
    cue_changed,
    selection_changed,
    order_changed,
    filter_changed
};

struct AccessibilityEvent {
    AccessibilityEventKind kind{AccessibilityEventKind::filter_changed};
    AccessibilityItem item;
};

using AccessibilityHook = std::function<void(const AccessibilityEvent&)>;

struct InteractionProfile {
    CueFilter filter;
    std::vector<std::string> selected_ids;

    friend bool operator==(const InteractionProfile&,
                           const InteractionProfile&) = default;
};

class CueInteractionRegistry {
public:
    [[nodiscard]] const std::vector<Cue>& cues() const noexcept;
    [[nodiscard]] std::vector<std::string> selected_ids() const;
    [[nodiscard]] const CueFilter& filter() const noexcept;

    [[nodiscard]] Result add(Cue cue);
    [[nodiscard]] Result erase(std::string_view id);
    [[nodiscard]] Result rename(std::string_view id, std::string label);
    [[nodiscard]] Result set_enabled(std::string_view id, bool enabled);
    [[nodiscard]] Result move(std::string_view id, std::size_t target_index);

    [[nodiscard]] Result batch_update(const std::vector<std::string>& ids,
                                      const CuePatch& patch);
    [[nodiscard]] Result batch_erase(const std::vector<std::string>& ids);
    [[nodiscard]] Result erase_selected();

    [[nodiscard]] Result select(std::string_view id, SelectionMode mode);
    [[nodiscard]] Result replace_selection(std::vector<std::string> ids);
    [[nodiscard]] Result select_range(std::string_view anchor_id,
                                      std::string_view target_id,
                                      bool additive = false);
    [[nodiscard]] Result select_all_visible();
    [[nodiscard]] Result clear_selection();

    void set_filter(CueFilter filter);
    [[nodiscard]] std::vector<std::string> search(const CueFilter& filter) const;
    [[nodiscard]] std::vector<std::string> visible_ids() const;
    [[nodiscard]] std::vector<AccessibilityItem>
    accessibility_items(const CueFilter& filter) const;
    [[nodiscard]] Result perform_accessible_action(
        std::string_view id, AccessibilityAction action);

    void set_accessibility_hook(AccessibilityHook hook);
    [[nodiscard]] InteractionProfile profile() const;
    [[nodiscard]] Result apply_profile(const InteractionProfile& profile);

private:
    [[nodiscard]] Cue* find_cue(std::string_view id) noexcept;
    [[nodiscard]] const Cue* find_cue(std::string_view id) const noexcept;
    [[nodiscard]] Error validate_ids(const std::vector<std::string>& ids) const;
    [[nodiscard]] Result replace_selection_internal(
        std::vector<std::string> ids);
    [[nodiscard]] bool selected(std::string_view id) const noexcept;
    [[nodiscard]] AccessibilityItem make_item(const Cue& cue,
                                               std::size_t position,
                                               std::size_t set_size,
                                               bool is_selected) const;
    void emit_events(const std::vector<AccessibilityEvent>& events) const;

    std::vector<Cue> cues_;
    std::vector<std::string> selected_ids_;
    CueFilter filter_;
    AccessibilityHook accessibility_hook_;
};

using CueListInteractionRegistry = CueInteractionRegistry;

[[nodiscard]] std::string encode_profile(const InteractionProfile& profile);
[[nodiscard]] std::optional<InteractionProfile>
decode_profile(std::string_view encoded);

}  // namespace lumen::cueinter
