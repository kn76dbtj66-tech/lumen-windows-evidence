#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::showinter {

struct Show {
    std::string id;
    std::string title;
    std::string description;
    std::vector<std::string> tags;
    bool favorite = false;
};

enum class SortField {
    Id,
    Title,
};

struct ShowFilter {
    std::string search_text;
    std::optional<std::string> tag;
    bool favorites_only = false;
    SortField sort = SortField::Title;
    bool descending = false;
};

struct BrowserProfile {
    ShowFilter filter;
    std::vector<std::string> selected_show_ids;
    std::optional<std::string> focused_show_id;
};

enum class AccessibilityEventKind {
    ShowListChanged,
    FilterChanged,
    SelectionChanged,
    FocusChanged,
    OperationCompleted,
    Error,
};

struct AccessibilityEvent {
    AccessibilityEventKind kind = AccessibilityEventKind::ShowListChanged;
    std::string announcement;
    std::size_t affected_count = 0;
    std::size_t result_count = 0;
    std::size_t selected_count = 0;
    std::string focused_show_id;
};

using AccessibilityHook = std::function<void(const AccessibilityEvent&)>;

std::string encode_profile(const BrowserProfile& profile);
std::optional<BrowserProfile> decode_profile(std::string_view encoded);

class ShowInteractionRegistry final {
public:
    bool add_or_update_show(Show show);
    bool remove_show(std::string_view id);

    const std::vector<Show>& shows() const noexcept;
    const Show* find_show(std::string_view id) const noexcept;

    const ShowFilter& filter() const noexcept;
    void set_filter(ShowFilter filter);
    void set_search(std::string search_text);
    void set_tag_filter(std::optional<std::string> tag);
    void set_favorites_only(bool enabled);
    void set_sort(SortField field, bool descending = false);

    std::vector<Show> visible_shows() const;

    bool select_show(std::string_view id, bool selected = true);
    bool toggle_selection(std::string_view id);
    bool select_all_visible();
    bool select_visible(bool selected);
    void clear_selection();

    const std::vector<std::string>& selected_show_ids() const noexcept;
    std::size_t selected_count() const noexcept;

    std::size_t set_favorite_for_selected(bool favorite);
    std::size_t add_tag_to_selected(std::string tag);
    std::size_t remove_tag_from_selected(std::string_view tag);
    std::size_t remove_selected_shows();

    bool focus_show(std::string_view id);
    bool focus_next();
    bool focus_previous();
    const std::optional<std::string>& focused_show_id() const noexcept;
    std::optional<std::string> accessible_label(std::string_view id) const;

    void set_accessibility_hook(AccessibilityHook hook);

    BrowserProfile profile() const;
    bool apply_profile(const BrowserProfile& profile);

private:
    bool matches_filter(const Show& show) const;
    bool is_selected(std::string_view id) const noexcept;
    void emit_event(AccessibilityEventKind kind,
                    std::string announcement,
                    std::size_t affected_count = 0) const;
    void emit_selection_changed(std::size_t affected_count);
    void emit_focus_changed();

    std::vector<Show> shows_;
    ShowFilter filter_;
    std::vector<std::string> selected_show_ids_;
    std::optional<std::string> focused_show_id_;
    AccessibilityHook accessibility_hook_;
};

using ShowBrowserModel = ShowInteractionRegistry;

}  // namespace lumen::showinter
