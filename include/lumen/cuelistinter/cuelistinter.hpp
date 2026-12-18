#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::cuelistinter {

struct Cue {
    std::string id;
    std::string label;
    std::uint64_t duration_ms{};
    std::uint64_t wait_ms{};
    bool enabled{true};
};

struct CueList {
    std::string id;
    std::string name;
    std::vector<Cue> cues;
};

struct CuePatch {
    std::optional<std::string> label;
    std::optional<std::uint64_t> duration_ms;
    std::optional<std::uint64_t> wait_ms;
    std::optional<bool> enabled;
};

struct ListInteractionState {
    std::vector<std::string> selected_cue_ids;
    std::optional<std::string> focused_cue_id;
    std::string search_query;
    bool enabled_only{};
};

struct ListInteractionProfile {
    std::string list_id;
    ListInteractionState state;
};

struct InteractionProfile {
    std::optional<std::string> active_list_id;
    bool accessibility_enabled{true};
    std::vector<ListInteractionProfile> lists;
};

struct DecodeResult {
    std::optional<InteractionProfile> profile;
    std::string error;

    explicit operator bool() const noexcept {
        return profile.has_value();
    }
};

enum class InputSource {
    programmatic,
    keyboard,
    mouse,
    touch,
    accessibility
};

enum class InteractionAction {
    activate_cue,
    toggle_selection,
    select_all_visible,
    clear_selection,
    focus_previous,
    focus_next,
    delete_selected
};

struct InteractionInput {
    InputSource source{InputSource::programmatic};
    InteractionAction action{InteractionAction::activate_cue};
    std::string cue_id;
    bool extend_selection{};
};

struct AccessibilityEvent {
    std::string list_id;
    std::string action;
    std::string message;
    std::optional<std::string> cue_id;
    std::size_t selected_count{};
    InputSource source{InputSource::programmatic};
};

struct AccessibilityListInfo {
    std::string role{"list"};
    std::string name;
    std::size_t item_count{};
    std::size_t visible_item_count{};
    std::size_t selected_count{};
    std::optional<std::string> focused_cue_id;
};

struct AccessibilityCueInfo {
    std::string role{"listitem"};
    std::string id;
    std::string label;
    std::size_t position{};
    std::size_t set_size{};
    bool selected{};
    bool focused{};
    bool enabled{};
};

using AccessibilityHook = std::function<void(const AccessibilityEvent&)>;

class InteractionModel {
public:
    bool registerList(CueList list);
    bool removeList(std::string_view list_id);

    const CueList* findList(std::string_view list_id) const;
    const ListInteractionState* state(std::string_view list_id) const;
    std::vector<std::string> listIds() const;

    bool setActiveList(std::string_view list_id);
    const std::optional<std::string>& activeListId() const noexcept;

    bool setSelection(std::string_view list_id,
                      std::vector<std::string> cue_ids,
                      std::optional<std::string> focused_cue_id = std::nullopt);
    bool toggleSelection(std::string_view list_id, std::string_view cue_id);
    bool selectAllVisible(std::string_view list_id);
    bool clearSelection(std::string_view list_id);
    bool focusCue(std::string_view list_id, std::string_view cue_id);
    bool deleteSelected(std::string_view list_id);
    bool applyToSelection(std::string_view list_id, const CuePatch& patch);

    bool setSearch(std::string_view list_id, std::string query);
    bool setEnabledOnly(std::string_view list_id, bool enabled_only);
    std::vector<std::string> visibleCueIds(std::string_view list_id) const;

    bool handleInput(std::string_view list_id, const InteractionInput& input);
    bool handleKey(std::string_view list_id,
                   std::string_view key,
                   bool control = false,
                   bool shift = false);
    bool handlePointer(std::string_view list_id,
                       std::string_view cue_id,
                       bool toggle = false,
                       bool extend = false,
                       InputSource source = InputSource::mouse);
    bool performAccessibleAction(std::string_view list_id,
                                 InteractionAction action,
                                 std::string_view cue_id = {});

    void setAccessibilityHook(AccessibilityHook hook);
    void setAccessibilityEnabled(bool enabled) noexcept;
    bool accessibilityEnabled() const noexcept;
    std::optional<AccessibilityListInfo> accessibilityListInfo(
        std::string_view list_id) const;
    std::optional<AccessibilityCueInfo> accessibilityCueInfo(
        std::string_view list_id,
        std::string_view cue_id) const;

    InteractionProfile profile() const;
    bool restoreProfile(const InteractionProfile& profile);

private:
    bool setSelectionImpl(std::string_view list_id,
                          const std::vector<std::string>& cue_ids,
                          std::optional<std::string> focused_cue_id,
                          InputSource source);
    bool toggleSelectionImpl(std::string_view list_id,
                             std::string_view cue_id,
                             InputSource source);
    bool focusCueImpl(std::string_view list_id,
                      std::string_view cue_id,
                      InputSource source);
    bool moveFocusImpl(std::string_view list_id,
                       int direction,
                       bool extend,
                       InputSource source);
    bool selectRangeImpl(std::string_view list_id,
                         std::string_view from_cue_id,
                         std::string_view to_cue_id,
                         InputSource source);
    bool clearSelectionImpl(std::string_view list_id, InputSource source);
    bool deleteSelectedImpl(std::string_view list_id, InputSource source);
    void announce(std::string_view list_id,
                  std::string action,
                  std::optional<std::string> cue_id,
                  InputSource source);

    std::map<std::string, CueList, std::less<>> lists_;
    std::map<std::string, ListInteractionState, std::less<>> states_;
    std::optional<std::string> active_list_id_;
    bool accessibility_enabled_{true};
    AccessibilityHook accessibility_hook_;
};

std::string encodeProfile(const InteractionProfile& profile);
DecodeResult decodeProfile(std::string_view encoded);

} // namespace lumen::cuelistinter
