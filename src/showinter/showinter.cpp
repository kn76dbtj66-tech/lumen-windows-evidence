#include "lumen/showinter/showinter.hpp"

#include <iterator>
#include <algorithm>
#include <utility>

namespace lumen::showinter {
namespace {

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char byte : value) {
        if (byte >= static_cast<unsigned char>('A') &&
            byte <= static_cast<unsigned char>('Z')) {
            result.push_back(static_cast<char>(byte + ('a' - 'A')));
        } else {
            result.push_back(static_cast<char>(byte));
        }
    }
    return result;
}

bool equal_folded(std::string_view left, std::string_view right) {
    return lower_ascii(left) == lower_ascii(right);
}

bool contains_folded(std::string_view text, std::string_view query) {
    return lower_ascii(text).find(lower_ascii(query)) != std::string::npos;
}

bool is_unreserved(unsigned char byte) {
    return (byte >= static_cast<unsigned char>('a') &&
            byte <= static_cast<unsigned char>('z')) ||
           (byte >= static_cast<unsigned char>('A') &&
            byte <= static_cast<unsigned char>('Z')) ||
           (byte >= static_cast<unsigned char>('0') &&
            byte <= static_cast<unsigned char>('9')) ||
           byte == '-' || byte == '_' || byte == '.' || byte == '~';
}

char hex_digit(unsigned char value) {
    return value < 10
        ? static_cast<char>('0' + value)
        : static_cast<char>('A' + (value - 10));
}

int hex_value(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

std::string encode_component(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char byte : value) {
        if (is_unreserved(byte)) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(hex_digit(static_cast<unsigned char>(byte >> 4)));
            result.push_back(hex_digit(static_cast<unsigned char>(byte & 0x0F)));
        }
    }
    return result;
}

std::optional<std::string> decode_component(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t index = 0; index < value.size(); ++index) {
        const char byte = value[index];
        if (byte == '%') {
            if (index + 2 >= value.size()) {
                return std::nullopt;
            }
            const int high = hex_value(value[index + 1]);
            const int low = hex_value(value[index + 2]);
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            result.push_back(static_cast<char>((high << 4) | low));
            index += 2;
        } else {
            if (!is_unreserved(static_cast<unsigned char>(byte))) {
                return std::nullopt;
            }
            result.push_back(byte);
        }
    }
    return result;
}

void normalize_tags(std::vector<std::string>& tags) {
    std::vector<std::string> normalized;
    normalized.reserve(tags.size());
    for (std::string& tag : tags) {
        if (tag.empty()) {
            continue;
        }
        const bool duplicate = std::any_of(
            normalized.begin(), normalized.end(),
            [&tag](const std::string& existing) {
                return equal_folded(existing, tag);
            });
        if (!duplicate) {
            normalized.push_back(std::move(tag));
        }
    }
    tags = std::move(normalized);
}

bool same_show(const Show& left, const Show& right) {
    return left.id == right.id &&
           left.title == right.title &&
           left.description == right.description &&
           left.tags == right.tags &&
           left.favorite == right.favorite;
}

std::string selection_announcement(std::size_t count) {
    if (count == 0) {
        return "Selection cleared.";
    }
    return std::to_string(count) +
           (count == 1 ? " show selected." : " shows selected.");
}

std::string focus_announcement(
    const std::optional<std::string>& focused,
    const std::optional<std::string>& label) {
    if (!focused || !label) {
        return "No show focused.";
    }
    return "Focused " + *label + ".";
}

}  // namespace

std::string encode_profile(const BrowserProfile& profile) {
    std::string result = "LUMEN_SHOW_BROWSER_PROFILE\t1\n";
    result += "q=" + encode_component(profile.filter.search_text) + "\n";
    if (profile.filter.tag) {
        result += "tag=1:" + encode_component(*profile.filter.tag) + "\n";
    } else {
        result += "tag=0\n";
    }
    result += std::string("fav=") +
              (profile.filter.favorites_only ? "1\n" : "0\n");
    switch (profile.filter.sort) {
        case SortField::Id:
            result += "sort=id\n";
            break;
        case SortField::Title:
            result += "sort=title\n";
            break;
        default:
            result += "sort=invalid\n";
            break;
    }
    result += std::string("desc=") +
              (profile.filter.descending ? "1\n" : "0\n");
    if (profile.focused_show_id) {
        result += "focus=1:" + encode_component(*profile.focused_show_id) +
                  "\n";
    } else {
        result += "focus=0\n";
    }
    for (const std::string& id : profile.selected_show_ids) {
        result += "sel=" + encode_component(id) + "\n";
    }
    return result;
}

std::optional<BrowserProfile> decode_profile(std::string_view encoded) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start < encoded.size()) {
        const std::size_t end = encoded.find('\n', start);
        if (end == std::string_view::npos) {
            lines.push_back(encoded.substr(start));
            break;
        }
        lines.push_back(encoded.substr(start, end - start));
        start = end + 1;
    }

    if (lines.size() < 7 ||
        lines[0] != "LUMEN_SHOW_BROWSER_PROFILE\t1" ||
        !lines[1].starts_with("q=")) {
        return std::nullopt;
    }

    BrowserProfile profile;
    const auto search = decode_component(lines[1].substr(2));
    if (!search) {
        return std::nullopt;
    }
    profile.filter.search_text = *search;

    if (lines[2] == "tag=0") {
        profile.filter.tag.reset();
    } else if (lines[2].starts_with("tag=1:")) {
        const auto tag = decode_component(lines[2].substr(6));
        if (!tag) {
            return std::nullopt;
        }
        profile.filter.tag = *tag;
    } else {
        return std::nullopt;
    }

    if (lines[3] == "fav=0") {
        profile.filter.favorites_only = false;
    } else if (lines[3] == "fav=1") {
        profile.filter.favorites_only = true;
    } else {
        return std::nullopt;
    }

    if (lines[4] == "sort=id") {
        profile.filter.sort = SortField::Id;
    } else if (lines[4] == "sort=title") {
        profile.filter.sort = SortField::Title;
    } else {
        return std::nullopt;
    }

    if (lines[5] == "desc=0") {
        profile.filter.descending = false;
    } else if (lines[5] == "desc=1") {
        profile.filter.descending = true;
    } else {
        return std::nullopt;
    }

    if (lines[6] == "focus=0") {
        profile.focused_show_id.reset();
    } else if (lines[6].starts_with("focus=1:")) {
        const auto id = decode_component(lines[6].substr(8));
        if (!id || id->empty()) {
            return std::nullopt;
        }
        profile.focused_show_id = *id;
    } else {
        return std::nullopt;
    }

    for (std::size_t index = 7; index < lines.size(); ++index) {
        if (!lines[index].starts_with("sel=")) {
            return std::nullopt;
        }
        const auto id = decode_component(lines[index].substr(4));
        if (!id || id->empty() ||
            std::find(profile.selected_show_ids.begin(),
                      profile.selected_show_ids.end(), *id) !=
                profile.selected_show_ids.end()) {
            return std::nullopt;
        }
        profile.selected_show_ids.push_back(*id);
    }
    return profile;
}

bool ShowInteractionRegistry::add_or_update_show(Show show) {
    if (show.id.empty() || show.title.empty()) {
        emit_event(AccessibilityEventKind::Error,
                   "A show needs an ID and title.");
        return false;
    }
    normalize_tags(show.tags);

    const auto found = std::find_if(
        shows_.begin(), shows_.end(),
        [&show](const Show& existing) { return existing.id == show.id; });
    if (found == shows_.end()) {
        shows_.push_back(std::move(show));
        emit_event(AccessibilityEventKind::ShowListChanged,
                   "Show added. " +
                       std::to_string(visible_shows().size()) +
                       " shows available.",
                   1);
        return true;
    }

    if (same_show(*found, show)) {
        return true;
    }

    const bool was_focused = focused_show_id_ &&
                             *focused_show_id_ == show.id;
    *found = std::move(show);
    emit_event(AccessibilityEventKind::ShowListChanged,
               "Show updated. " + std::to_string(visible_shows().size()) +
                   " shows available.",
               1);
    if (was_focused) {
        emit_focus_changed();
    }
    return true;
}

bool ShowInteractionRegistry::remove_show(std::string_view id) {
    const auto found = std::find_if(
        shows_.begin(), shows_.end(),
        [id](const Show& show) { return show.id == id; });
    if (found == shows_.end()) {
        return false;
    }

    const std::string removed_id = found->id;
    const bool was_selected = is_selected(removed_id);
    const bool was_focused = focused_show_id_ &&
                             *focused_show_id_ == removed_id;
    shows_.erase(found);

    if (was_selected) {
        selected_show_ids_.erase(
            std::remove(selected_show_ids_.begin(),
                        selected_show_ids_.end(), removed_id),
            selected_show_ids_.end());
    }
    if (was_focused) {
        focused_show_id_.reset();
        const std::vector<Show> visible = visible_shows();
        if (!visible.empty()) {
            focused_show_id_ = visible.front().id;
        }
    }

    emit_event(AccessibilityEventKind::ShowListChanged,
               "Show removed. " + std::to_string(visible_shows().size()) +
                   " shows available.",
               1);
    if (was_selected) {
        emit_selection_changed(1);
    }
    if (was_focused) {
        emit_focus_changed();
    }
    return true;
}

const std::vector<Show>& ShowInteractionRegistry::shows() const noexcept {
    return shows_;
}

const Show* ShowInteractionRegistry::find_show(
    std::string_view id) const noexcept {
    const auto found = std::find_if(
        shows_.begin(), shows_.end(),
        [id](const Show& show) { return show.id == id; });
    return found == shows_.end() ? nullptr : &*found;
}

const ShowFilter& ShowInteractionRegistry::filter() const noexcept {
    return filter_;
}

void ShowInteractionRegistry::set_filter(ShowFilter filter) {
    if (filter.tag && filter.tag->empty()) {
        filter.tag.reset();
    }
    if (filter.sort != SortField::Id && filter.sort != SortField::Title) {
        emit_event(AccessibilityEventKind::Error, "Invalid show sort field.");
        return;
    }
    if (filter.search_text == filter_.search_text &&
        filter.tag == filter_.tag &&
        filter.favorites_only == filter_.favorites_only &&
        filter.sort == filter_.sort &&
        filter.descending == filter_.descending) {
        return;
    }

    const std::optional<std::string> old_focus = focused_show_id_;
    filter_ = std::move(filter);
    if (focused_show_id_) {
        const Show* focused = find_show(*focused_show_id_);
        if (focused == nullptr || !matches_filter(*focused)) {
            focused_show_id_.reset();
            const std::vector<Show> visible = visible_shows();
            if (!visible.empty()) {
                focused_show_id_ = visible.front().id;
            }
        }
    }

    const std::size_t count = visible_shows().size();
    emit_event(AccessibilityEventKind::FilterChanged,
               "Show filters updated. " + std::to_string(count) +
                   (count == 1 ? " show available." : " shows available."));
    if (old_focus != focused_show_id_) {
        emit_focus_changed();
    }
}

void ShowInteractionRegistry::set_search(std::string search_text) {
    ShowFilter updated = filter_;
    updated.search_text = std::move(search_text);
    set_filter(std::move(updated));
}

void ShowInteractionRegistry::set_tag_filter(
    std::optional<std::string> tag) {
    ShowFilter updated = filter_;
    updated.tag = std::move(tag);
    set_filter(std::move(updated));
}

void ShowInteractionRegistry::set_favorites_only(bool enabled) {
    ShowFilter updated = filter_;
    updated.favorites_only = enabled;
    set_filter(std::move(updated));
}

void ShowInteractionRegistry::set_sort(SortField field, bool descending) {
    ShowFilter updated = filter_;
    updated.sort = field;
    updated.descending = descending;
    set_filter(std::move(updated));
}

std::vector<Show> ShowInteractionRegistry::visible_shows() const {
    std::vector<Show> result;
    for (const Show& show : shows_) {
        if (matches_filter(show)) {
            result.push_back(show);
        }
    }

    const auto less = [this](const Show& left, const Show& right) {
        if (filter_.sort == SortField::Id) {
            return left.id < right.id;
        }
        const std::string left_title = lower_ascii(left.title);
        const std::string right_title = lower_ascii(right.title);
        if (left_title == right_title) {
            return left.id < right.id;
        }
        return left_title < right_title;
    };
    std::sort(result.begin(), result.end(),
              [this, &less](const Show& left, const Show& right) {
                  return filter_.descending ? less(right, left)
                                            : less(left, right);
              });
    return result;
}

bool ShowInteractionRegistry::select_show(std::string_view id,
                                          bool selected) {
    const Show* show = find_show(id);
    if (show == nullptr || !matches_filter(*show)) {
        emit_event(AccessibilityEventKind::Error,
                   "Only a visible show can be selected.");
        return false;
    }

    const bool currently_selected = is_selected(id);
    if (currently_selected == selected) {
        return true;
    }
    if (selected) {
        selected_show_ids_.emplace_back(id);
    } else {
        selected_show_ids_.erase(
            std::remove(selected_show_ids_.begin(),
                        selected_show_ids_.end(), id),
            selected_show_ids_.end());
    }
    emit_selection_changed(1);
    return true;
}

bool ShowInteractionRegistry::toggle_selection(std::string_view id) {
    const Show* show = find_show(id);
    if (show == nullptr || !matches_filter(*show)) {
        emit_event(AccessibilityEventKind::Error,
                   "Only a visible show can be selected.");
        return false;
    }
    return select_show(id, !is_selected(id));
}

bool ShowInteractionRegistry::select_all_visible() {
    return select_visible(true);
}

bool ShowInteractionRegistry::select_visible(bool selected) {
    const std::vector<Show> visible = visible_shows();
    std::size_t changed = 0;
    if (selected) {
        for (const Show& show : visible) {
            if (!is_selected(show.id)) {
                selected_show_ids_.push_back(show.id);
                ++changed;
            }
        }
    } else {
        for (const Show& show : visible) {
            if (is_selected(show.id)) {
                selected_show_ids_.erase(
                    std::remove(selected_show_ids_.begin(),
                                selected_show_ids_.end(), show.id),
                    selected_show_ids_.end());
                ++changed;
            }
        }
    }

    if (changed != 0) {
        emit_selection_changed(changed);
    }
    return changed != 0;
}

void ShowInteractionRegistry::clear_selection() {
    if (selected_show_ids_.empty()) {
        return;
    }
    const std::size_t changed = selected_show_ids_.size();
    selected_show_ids_.clear();
    emit_selection_changed(changed);
}

const std::vector<std::string>&
ShowInteractionRegistry::selected_show_ids() const noexcept {
    return selected_show_ids_;
}

std::size_t ShowInteractionRegistry::selected_count() const noexcept {
    return selected_show_ids_.size();
}

std::size_t ShowInteractionRegistry::set_favorite_for_selected(
    bool favorite) {
    std::size_t changed = 0;
    for (const std::string& id : selected_show_ids_) {
        Show* show = const_cast<Show*>(find_show(id));
        if (show != nullptr && show->favorite != favorite) {
            show->favorite = favorite;
            ++changed;
        }
    }
    if (changed != 0) {
        emit_event(AccessibilityEventKind::OperationCompleted,
                   "Favorite status updated for " +
                       std::to_string(changed) + " shows.",
                   changed);
    }
    return changed;
}

std::size_t ShowInteractionRegistry::add_tag_to_selected(std::string tag) {
    if (tag.empty()) {
        emit_event(AccessibilityEventKind::Error,
                   "A show tag cannot be empty.");
        return 0;
    }

    std::size_t changed = 0;
    for (const std::string& id : selected_show_ids_) {
        Show* show = const_cast<Show*>(find_show(id));
        if (show == nullptr) {
            continue;
        }
        const bool exists = std::any_of(
            show->tags.begin(), show->tags.end(),
            [&tag](const std::string& current) {
                return equal_folded(current, tag);
            });
        if (!exists) {
            show->tags.push_back(tag);
            ++changed;
        }
    }
    if (changed != 0) {
        emit_event(AccessibilityEventKind::OperationCompleted,
                   "Tag added to " + std::to_string(changed) + " shows.",
                   changed);
    }
    return changed;
}

std::size_t ShowInteractionRegistry::remove_tag_from_selected(
    std::string_view tag) {
    if (tag.empty()) {
        emit_event(AccessibilityEventKind::Error,
                   "A show tag cannot be empty.");
        return 0;
    }

    std::size_t changed = 0;
    for (const std::string& id : selected_show_ids_) {
        Show* show = const_cast<Show*>(find_show(id));
        if (show == nullptr) {
            continue;
        }
        const std::size_t old_size = show->tags.size();
        show->tags.erase(
            std::remove_if(
                show->tags.begin(), show->tags.end(),
                [tag](const std::string& current) {
                    return equal_folded(current, tag);
                }),
            show->tags.end());
        if (show->tags.size() != old_size) {
            ++changed;
        }
    }
    if (changed != 0) {
        emit_event(AccessibilityEventKind::OperationCompleted,
                   "Tag removed from " + std::to_string(changed) + " shows.",
                   changed);
    }
    return changed;
}

std::size_t ShowInteractionRegistry::remove_selected_shows() {
    if (selected_show_ids_.empty()) {
        return 0;
    }

    const std::vector<std::string> removed_ids = selected_show_ids_;
    const std::optional<std::string> old_focus = focused_show_id_;
    shows_.erase(
        std::remove_if(
            shows_.begin(), shows_.end(),
            [&removed_ids](const Show& show) {
                return std::find(removed_ids.begin(), removed_ids.end(),
                                 show.id) != removed_ids.end();
            }),
        shows_.end());
    const std::size_t changed = removed_ids.size();
    selected_show_ids_.clear();

    if (focused_show_id_ &&
        std::find(removed_ids.begin(), removed_ids.end(),
                  *focused_show_id_) != removed_ids.end()) {
        focused_show_id_.reset();
        const std::vector<Show> visible = visible_shows();
        if (!visible.empty()) {
            focused_show_id_ = visible.front().id;
        }
    }

    emit_event(AccessibilityEventKind::ShowListChanged,
               std::to_string(changed) +
                   (changed == 1 ? " show removed." : " shows removed."),
               changed);
    emit_selection_changed(changed);
    if (old_focus != focused_show_id_) {
        emit_focus_changed();
    }
    return changed;
}

bool ShowInteractionRegistry::focus_show(std::string_view id) {
    const Show* show = find_show(id);
    if (show == nullptr || !matches_filter(*show)) {
        emit_event(AccessibilityEventKind::Error,
                   "Only a visible show can receive focus.");
        return false;
    }
    if (focused_show_id_ && *focused_show_id_ == id) {
        return true;
    }
    focused_show_id_ = show->id;
    emit_focus_changed();
    return true;
}

bool ShowInteractionRegistry::focus_next() {
    const std::vector<Show> visible = visible_shows();
    if (visible.empty()) {
        if (focused_show_id_) {
            focused_show_id_.reset();
            emit_focus_changed();
        }
        return false;
    }
    if (!focused_show_id_) {
        return focus_show(visible.front().id);
    }

    const auto found = std::find_if(
        visible.begin(), visible.end(),
        [this](const Show& show) { return show.id == *focused_show_id_; });
    if (found == visible.end()) {
        return focus_show(visible.front().id);
    }
    const std::size_t index =
        static_cast<std::size_t>(std::distance(visible.begin(), found));
    return focus_show(visible[(index + 1) % visible.size()].id);
}

bool ShowInteractionRegistry::focus_previous() {
    const std::vector<Show> visible = visible_shows();
    if (visible.empty()) {
        if (focused_show_id_) {
            focused_show_id_.reset();
            emit_focus_changed();
        }
        return false;
    }
    if (!focused_show_id_) {
        return focus_show(visible.back().id);
    }

    const auto found = std::find_if(
        visible.begin(), visible.end(),
        [this](const Show& show) { return show.id == *focused_show_id_; });
    if (found == visible.end()) {
        return focus_show(visible.back().id);
    }
    const std::size_t index =
        static_cast<std::size_t>(std::distance(visible.begin(), found));
    return focus_show(visible[(index + visible.size() - 1) % visible.size()].id);
}

const std::optional<std::string>&
ShowInteractionRegistry::focused_show_id() const noexcept {
    return focused_show_id_;
}

std::optional<std::string> ShowInteractionRegistry::accessible_label(
    std::string_view id) const {
    const Show* show = find_show(id);
    if (show == nullptr) {
        return std::nullopt;
    }

    std::string label = show->title;
    if (show->favorite) {
        label += ", favorite";
    }
    if (is_selected(id)) {
        label += ", selected";
    }
    return label;
}

void ShowInteractionRegistry::set_accessibility_hook(
    AccessibilityHook hook) {
    accessibility_hook_ = std::move(hook);
}

BrowserProfile ShowInteractionRegistry::profile() const {
    return BrowserProfile{filter_, selected_show_ids_, focused_show_id_};
}

bool ShowInteractionRegistry::apply_profile(const BrowserProfile& profile) {
    if (profile.filter.sort != SortField::Id &&
        profile.filter.sort != SortField::Title) {
        emit_event(AccessibilityEventKind::Error,
                   "Invalid show sort field in profile.");
        return false;
    }

    std::vector<std::string> unique_ids;
    unique_ids.reserve(profile.selected_show_ids.size());
    for (const std::string& id : profile.selected_show_ids) {
        if (id.empty() ||
            std::find(unique_ids.begin(), unique_ids.end(), id) !=
                unique_ids.end()) {
            emit_event(AccessibilityEventKind::Error,
                       "Invalid selection in profile.");
            return false;
        }
        unique_ids.push_back(id);
    }
    if (profile.focused_show_id && profile.focused_show_id->empty()) {
        emit_event(AccessibilityEventKind::Error,
                   "Invalid focus target in profile.");
        return false;
    }

    set_filter(profile.filter);

    std::vector<std::string> next_selection;
    next_selection.reserve(unique_ids.size());
    for (const std::string& id : unique_ids) {
        if (find_show(id) != nullptr) {
            next_selection.push_back(id);
        }
    }
    const std::size_t selection_changes =
        selected_show_ids_.size() > next_selection.size()
            ? selected_show_ids_.size() - next_selection.size()
            : next_selection.size() - selected_show_ids_.size();
    const bool selection_differs = selected_show_ids_ != next_selection;
    selected_show_ids_ = std::move(next_selection);
    if (selection_differs) {
        emit_selection_changed(selection_changes);
    }

    std::optional<std::string> next_focus;
    if (profile.focused_show_id) {
        const Show* candidate = find_show(*profile.focused_show_id);
        if (candidate != nullptr && matches_filter(*candidate)) {
            next_focus = candidate->id;
        }
    }
    if (!next_focus) {
        const std::vector<Show> visible = visible_shows();
        if (!visible.empty()) {
            next_focus = visible.front().id;
        }
    }
    if (focused_show_id_ != next_focus) {
        focused_show_id_ = std::move(next_focus);
        emit_focus_changed();
    }
    return true;
}

bool ShowInteractionRegistry::matches_filter(const Show& show) const {
    if (filter_.favorites_only && !show.favorite) {
        return false;
    }
    if (filter_.tag) {
        const bool has_tag = std::any_of(
            show.tags.begin(), show.tags.end(),
            [this](const std::string& tag) {
                return equal_folded(tag, *filter_.tag);
            });
        if (!has_tag) {
            return false;
        }
    }
    if (filter_.search_text.empty()) {
        return true;
    }

    std::string searchable = show.id + "\n" + show.title + "\n" +
                             show.description;
    for (const std::string& tag : show.tags) {
        searchable += "\n";
        searchable += tag;
    }
    return contains_folded(searchable, filter_.search_text);
}

bool ShowInteractionRegistry::is_selected(std::string_view id) const noexcept {
    return std::find(selected_show_ids_.begin(), selected_show_ids_.end(), id) !=
           selected_show_ids_.end();
}

void ShowInteractionRegistry::emit_event(
    AccessibilityEventKind kind,
    std::string announcement,
    std::size_t affected_count) const {
    if (!accessibility_hook_) {
        return;
    }

    AccessibilityEvent event;
    event.kind = kind;
    event.announcement = std::move(announcement);
    event.affected_count = affected_count;
    event.result_count = visible_shows().size();
    event.selected_count = selected_show_ids_.size();
    if (focused_show_id_) {
        event.focused_show_id = *focused_show_id_;
    }
    try {
        accessibility_hook_(event);
    } catch (...) {
        // Accessibility observers cannot interrupt model state changes.
    }
}

void ShowInteractionRegistry::emit_selection_changed(
    std::size_t affected_count) {
    emit_event(AccessibilityEventKind::SelectionChanged,
               selection_announcement(selected_show_ids_.size()),
               affected_count);
}

void ShowInteractionRegistry::emit_focus_changed() {
    const std::optional<std::string> label =
        focused_show_id_ ? accessible_label(*focused_show_id_) : std::nullopt;
    emit_event(AccessibilityEventKind::FocusChanged,
               focus_announcement(focused_show_id_, label));
}

}  // namespace lumen::showinter
