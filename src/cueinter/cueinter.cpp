#include "lumen/cueinter/cueinter.hpp"

#include <iterator>
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::cueinter {
namespace {

bool contains_id(const std::vector<std::string>& ids, std::string_view id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

bool valid_tags(const std::vector<std::string>& tags) {
    return std::all_of(tags.begin(), tags.end(),
                       [](const std::string& tag) { return !tag.empty(); });
}

std::string ascii_fold(std::string_view value) {
    std::string folded(value);
    for (char& c : folded) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte >= static_cast<unsigned char>('A') &&
            byte <= static_cast<unsigned char>('Z')) {
            c = static_cast<char>(byte +
                                  static_cast<unsigned char>('a' - 'A'));
        }
    }
    return folded;
}

bool contains_text(std::string_view text, std::string_view folded_query) {
    return ascii_fold(text).find(folded_query) != std::string::npos;
}

bool matches(const Cue& cue, const CueFilter& filter) {
    if (filter.enabled && cue.enabled != *filter.enabled) {
        return false;
    }
    if (!filter.tag.empty() &&
        std::find(cue.tags.begin(), cue.tags.end(), filter.tag) ==
            cue.tags.end()) {
        return false;
    }
    if (filter.query.empty()) {
        return true;
    }

    const auto query = ascii_fold(filter.query);
    if (contains_text(cue.id, query) || contains_text(cue.label, query)) {
        return true;
    }
    return std::any_of(cue.tags.begin(), cue.tags.end(),
                       [&query](const std::string& tag) {
                           return contains_text(tag, query);
                       });
}

bool unreserved(unsigned char c) {
    return (c >= static_cast<unsigned char>('A') &&
            c <= static_cast<unsigned char>('Z')) ||
           (c >= static_cast<unsigned char>('a') &&
            c <= static_cast<unsigned char>('z')) ||
           (c >= static_cast<unsigned char>('0') &&
            c <= static_cast<unsigned char>('9')) ||
           c == static_cast<unsigned char>('-') ||
           c == static_cast<unsigned char>('_') ||
           c == static_cast<unsigned char>('.') ||
           c == static_cast<unsigned char>('~');
}

char hex_digit(unsigned char value) {
    constexpr char digits[] = "0123456789ABCDEF";
    return digits[value & 0x0FU];
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

std::string encode_component(std::string_view value) {
    std::string encoded;
    for (const char c : value) {
        const auto byte = static_cast<unsigned char>(c);
        if (unreserved(byte)) {
            encoded.push_back(c);
        } else {
            encoded.push_back('%');
            encoded.push_back(hex_digit(static_cast<unsigned char>(byte >> 4U)));
            encoded.push_back(hex_digit(byte));
        }
    }
    return encoded;
}

std::optional<std::string> decode_component(std::string_view value) {
    std::string decoded;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto c = static_cast<unsigned char>(value[i]);
        if (unreserved(c)) {
            decoded.push_back(static_cast<char>(c));
            continue;
        }
        if (value[i] != '%' || i + 2U >= value.size()) {
            return std::nullopt;
        }
        const int high = hex_value(value[i + 1U]);
        const int low = hex_value(value[i + 2U]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        decoded.push_back(static_cast<char>((high << 4) | low));
        i += 2U;
    }
    return decoded;
}

bool read_line(std::string_view input, std::size_t& offset,
               std::string_view& line) {
    const auto end = input.find('\n', offset);
    if (end == std::string_view::npos) {
        return false;
    }
    line = input.substr(offset, end - offset);
    offset = end + 1U;
    return true;
}

bool read_value(std::string_view line, std::string_view prefix,
                std::string_view& value) {
    if (!line.starts_with(prefix)) {
        return false;
    }
    value = line.substr(prefix.size());
    return true;
}

bool parse_size(std::string_view text, std::size_t& value) {
    if (text.empty()) {
        return false;
    }
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} &&
           result.ptr == text.data() + text.size();
}

}  // namespace

const std::vector<Cue>& CueInteractionRegistry::cues() const noexcept {
    return cues_;
}

std::vector<std::string> CueInteractionRegistry::selected_ids() const {
    return selected_ids_;
}

const CueFilter& CueInteractionRegistry::filter() const noexcept {
    return filter_;
}

Cue* CueInteractionRegistry::find_cue(std::string_view id) noexcept {
    const auto it = std::find_if(cues_.begin(), cues_.end(),
                                 [id](const Cue& cue) { return cue.id == id; });
    return it == cues_.end() ? nullptr : &*it;
}

const Cue* CueInteractionRegistry::find_cue(std::string_view id) const noexcept {
    const auto it = std::find_if(cues_.begin(), cues_.end(),
                                 [id](const Cue& cue) { return cue.id == id; });
    return it == cues_.end() ? nullptr : &*it;
}

Error CueInteractionRegistry::validate_ids(
    const std::vector<std::string>& ids) const {
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (ids[i].empty()) {
            return Error::invalid_argument;
        }
        if (std::find(ids.begin(), ids.begin() + static_cast<std::ptrdiff_t>(i),
                      ids[i]) !=
            ids.begin() + static_cast<std::ptrdiff_t>(i)) {
            return Error::duplicate_selection;
        }
        if (find_cue(ids[i]) == nullptr) {
            return Error::not_found;
        }
    }
    return Error::none;
}

bool CueInteractionRegistry::selected(std::string_view id) const noexcept {
    return contains_id(selected_ids_, id);
}

AccessibilityItem CueInteractionRegistry::make_item(
    const Cue& cue, std::size_t position, std::size_t set_size,
    bool is_selected) const {
    return AccessibilityItem{"listitem", cue.id, cue.label, is_selected,
                              cue.enabled, position, set_size};
}

void CueInteractionRegistry::emit_events(
    const std::vector<AccessibilityEvent>& events) const {
    const auto hook = accessibility_hook_;
    if (!hook) {
        return;
    }
    for (const auto& event : events) {
        hook(event);
    }
}

Result CueInteractionRegistry::add(Cue cue) {
    if (cue.id.empty() || cue.label.empty() || !valid_tags(cue.tags)) {
        return {Error::invalid_argument, 0U};
    }
    if (find_cue(cue.id) != nullptr) {
        return {Error::duplicate_id, 0U};
    }

    cues_.push_back(std::move(cue));
    const auto index = cues_.size() - 1U;
    const AccessibilityEvent event{
        AccessibilityEventKind::cue_added,
        make_item(cues_[index], index + 1U, cues_.size(), false)};
    emit_events({event});
    return {Error::none, 1U};
}

Result CueInteractionRegistry::erase(std::string_view id) {
    return batch_erase({std::string(id)});
}

Result CueInteractionRegistry::rename(std::string_view id, std::string label) {
    if (label.empty()) {
        return {Error::invalid_argument, 0U};
    }
    auto* cue = find_cue(id);
    if (cue == nullptr) {
        return {Error::not_found, 0U};
    }
    if (cue->label == label) {
        return {Error::none, 0U};
    }

    cue->label = std::move(label);
    const auto index = static_cast<std::size_t>(
        std::distance(cues_.data(), cue));
    const AccessibilityEvent event{
        AccessibilityEventKind::cue_changed,
        make_item(*cue, index + 1U, cues_.size(), selected(cue->id))};
    emit_events({event});
    return {Error::none, 1U};
}

Result CueInteractionRegistry::set_enabled(std::string_view id, bool enabled) {
    auto* cue = find_cue(id);
    if (cue == nullptr) {
        return {Error::not_found, 0U};
    }
    if (cue->enabled == enabled) {
        return {Error::none, 0U};
    }

    cue->enabled = enabled;
    const auto index = static_cast<std::size_t>(
        std::distance(cues_.data(), cue));
    const AccessibilityEvent event{
        AccessibilityEventKind::cue_changed,
        make_item(*cue, index + 1U, cues_.size(), selected(cue->id))};
    emit_events({event});
    return {Error::none, 1U};
}

Result CueInteractionRegistry::move(std::string_view id,
                                    std::size_t target_index) {
    auto* cue = find_cue(id);
    if (cue == nullptr) {
        return {Error::not_found, 0U};
    }
    if (target_index >= cues_.size()) {
        return {Error::invalid_argument, 0U};
    }

    const auto from = static_cast<std::size_t>(
        std::distance(cues_.data(), cue));
    if (from == target_index) {
        return {Error::none, 0U};
    }
    if (from < target_index) {
        std::rotate(cues_.begin() + static_cast<std::ptrdiff_t>(from),
                    cues_.begin() + static_cast<std::ptrdiff_t>(from + 1U),
                    cues_.begin() + static_cast<std::ptrdiff_t>(target_index + 1U));
    } else {
        std::rotate(cues_.begin() + static_cast<std::ptrdiff_t>(target_index),
                    cues_.begin() + static_cast<std::ptrdiff_t>(from),
                    cues_.begin() + static_cast<std::ptrdiff_t>(from + 1U));
    }

    std::vector<std::string> ordered_selection;
    for (const auto& item : cues_) {
        if (selected(item.id)) {
            ordered_selection.push_back(item.id);
        }
    }
    selected_ids_ = std::move(ordered_selection);

    const auto new_index = target_index;
    const AccessibilityEvent event{
        AccessibilityEventKind::order_changed,
        make_item(cues_[new_index], new_index + 1U, cues_.size(),
                  selected(cues_[new_index].id))};
    emit_events({event});
    return {Error::none, 1U};
}

Result CueInteractionRegistry::batch_update(const std::vector<std::string>& ids,
                                            const CuePatch& patch) {
    if (patch.label && patch.label->empty()) {
        return {Error::invalid_argument, 0U};
    }
    if (patch.tags && !valid_tags(*patch.tags)) {
        return {Error::invalid_argument, 0U};
    }
    const auto validation = validate_ids(ids);
    if (validation != Error::none) {
        return {validation, 0U};
    }

    std::vector<AccessibilityEvent> events;
    std::size_t changed = 0U;
    for (std::size_t i = 0; i < cues_.size(); ++i) {
        auto& cue = cues_[i];
        if (!contains_id(ids, cue.id)) {
            continue;
        }
        bool cue_changed = false;
        if (patch.label && cue.label != *patch.label) {
            cue.label = *patch.label;
            cue_changed = true;
        }
        if (patch.enabled && cue.enabled != *patch.enabled) {
            cue.enabled = *patch.enabled;
            cue_changed = true;
        }
        if (patch.tags && cue.tags != *patch.tags) {
            cue.tags = *patch.tags;
            cue_changed = true;
        }
        if (cue_changed) {
            ++changed;
            events.push_back(
                {AccessibilityEventKind::cue_changed,
                 make_item(cue, i + 1U, cues_.size(), selected(cue.id))});
        }
    }
    emit_events(events);
    return {Error::none, changed};
}

Result CueInteractionRegistry::batch_erase(
    const std::vector<std::string>& ids) {
    const auto validation = validate_ids(ids);
    if (validation != Error::none) {
        return {validation, 0U};
    }
    if (ids.empty()) {
        return {Error::none, 0U};
    }

    std::vector<AccessibilityEvent> events;
    for (std::size_t i = 0; i < cues_.size(); ++i) {
        const auto& cue = cues_[i];
        if (contains_id(ids, cue.id)) {
            events.push_back(
                {AccessibilityEventKind::cue_removed,
                 make_item(cue, i + 1U, cues_.size(), selected(cue.id))});
        }
    }

    std::erase_if(cues_, [&ids](const Cue& cue) {
        return contains_id(ids, cue.id);
    });
    std::erase_if(selected_ids_, [&ids](const std::string& id) {
        return contains_id(ids, id);
    });
    emit_events(events);
    return {Error::none, ids.size()};
}

Result CueInteractionRegistry::erase_selected() {
    return batch_erase(selected_ids_);
}

Result CueInteractionRegistry::replace_selection_internal(
    std::vector<std::string> ids) {
    const auto validation = validate_ids(ids);
    if (validation != Error::none) {
        return {validation, 0U};
    }

    std::vector<std::string> ordered;
    ordered.reserve(ids.size());
    for (const auto& cue : cues_) {
        if (contains_id(ids, cue.id)) {
            ordered.push_back(cue.id);
        }
    }

    std::vector<AccessibilityEvent> events;
    for (std::size_t i = 0; i < cues_.size(); ++i) {
        const auto& cue = cues_[i];
        const bool was_selected = selected(cue.id);
        const bool now_selected = contains_id(ordered, cue.id);
        if (was_selected != now_selected) {
            events.push_back(
                {AccessibilityEventKind::selection_changed,
                 make_item(cue, i + 1U, cues_.size(), now_selected)});
        }
    }

    const auto changed = events.size();
    selected_ids_ = std::move(ordered);
    emit_events(events);
    return {Error::none, changed};
}

Result CueInteractionRegistry::select(std::string_view id,
                                      SelectionMode mode) {
    if (find_cue(id) == nullptr) {
        return {Error::not_found, 0U};
    }
    std::vector<std::string> next = selected_ids_;
    const auto it = std::find(next.begin(), next.end(), id);

    switch (mode) {
        case SelectionMode::replace:
            next = {std::string(id)};
            break;
        case SelectionMode::add:
            if (it == next.end()) {
                next.emplace_back(id);
            }
            break;
        case SelectionMode::toggle:
            if (it == next.end()) {
                next.emplace_back(id);
            } else {
                next.erase(it);
            }
            break;
    }
    return replace_selection_internal(std::move(next));
}

Result CueInteractionRegistry::replace_selection(
    std::vector<std::string> ids) {
    return replace_selection_internal(std::move(ids));
}

Result CueInteractionRegistry::select_range(std::string_view anchor_id,
                                            std::string_view target_id,
                                            bool additive) {
    const auto* anchor = find_cue(anchor_id);
    const auto* target = find_cue(target_id);
    if (anchor == nullptr || target == nullptr) {
        return {Error::not_found, 0U};
    }

    const auto anchor_index = static_cast<std::size_t>(
        std::distance<const Cue*>(cues_.data(), anchor));
    const auto target_index = static_cast<std::size_t>(
        std::distance<const Cue*>(cues_.data(), target));
    const auto first = std::min(anchor_index, target_index);
    const auto last = std::max(anchor_index, target_index);

    std::vector<std::string> next;
    if (additive) {
        next = selected_ids_;
    }
    for (auto i = first; i <= last; ++i) {
        if (!contains_id(next, cues_[i].id)) {
            next.push_back(cues_[i].id);
        }
    }
    return replace_selection_internal(std::move(next));
}

Result CueInteractionRegistry::select_all_visible() {
    return replace_selection_internal(visible_ids());
}

Result CueInteractionRegistry::clear_selection() {
    return replace_selection_internal({});
}

void CueInteractionRegistry::set_filter(CueFilter filter) {
    if (filter_ == filter) {
        return;
    }
    filter_ = std::move(filter);
    emit_events({AccessibilityEvent{AccessibilityEventKind::filter_changed, {}}});
}

std::vector<std::string> CueInteractionRegistry::search(
    const CueFilter& filter) const {
    std::vector<std::string> result;
    for (const auto& cue : cues_) {
        if (matches(cue, filter)) {
            result.push_back(cue.id);
        }
    }
    return result;
}

std::vector<std::string> CueInteractionRegistry::visible_ids() const {
    return search(filter_);
}

std::vector<AccessibilityItem> CueInteractionRegistry::accessibility_items(
    const CueFilter& filter) const {
    const auto ids = search(filter);
    std::vector<AccessibilityItem> items;
    items.reserve(ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto* cue = find_cue(ids[i]);
        if (cue != nullptr) {
            items.push_back(make_item(*cue, i + 1U, ids.size(), selected(cue->id)));
        }
    }
    return items;
}

Result CueInteractionRegistry::perform_accessible_action(
    std::string_view id, AccessibilityAction action) {
    switch (action) {
        case AccessibilityAction::select:
            return select(id, SelectionMode::replace);
        case AccessibilityAction::add_to_selection:
            return select(id, SelectionMode::add);
        case AccessibilityAction::toggle_selection:
            return select(id, SelectionMode::toggle);
        case AccessibilityAction::enable:
            return set_enabled(id, true);
        case AccessibilityAction::disable:
            return set_enabled(id, false);
    }
    return {Error::invalid_argument, 0U};
}

void CueInteractionRegistry::set_accessibility_hook(AccessibilityHook hook) {
    accessibility_hook_ = std::move(hook);
}

InteractionProfile CueInteractionRegistry::profile() const {
    return {filter_, selected_ids_};
}

Result CueInteractionRegistry::apply_profile(
    const InteractionProfile& profile_value) {
    const auto validation = validate_ids(profile_value.selected_ids);
    if (validation != Error::none) {
        return {validation, 0U};
    }
    const bool filter_changed = filter_ != profile_value.filter;
    filter_ = profile_value.filter;
    auto result = replace_selection_internal(profile_value.selected_ids);
    if (filter_changed) {
        emit_events(
            {AccessibilityEvent{AccessibilityEventKind::filter_changed, {}}});
    }
    return result;
}

std::string encode_profile(const InteractionProfile& profile_value) {
    std::string encoded =
        "LUMEN-CUEINTER/1\nquery=" +
        encode_component(profile_value.filter.query) +
        "\ntag=" + encode_component(profile_value.filter.tag) + "\nenabled=";
    if (!profile_value.filter.enabled) {
        encoded += "any";
    } else {
        encoded += *profile_value.filter.enabled ? "on" : "off";
    }
    encoded += "\nselected_count=" +
               std::to_string(profile_value.selected_ids.size()) + "\n";
    for (const auto& id : profile_value.selected_ids) {
        encoded += "selected=" + encode_component(id) + "\n";
    }
    return encoded;
}

std::optional<InteractionProfile> decode_profile(std::string_view encoded) {
    std::size_t offset = 0U;
    std::string_view line;
    if (!read_line(encoded, offset, line) || line != "LUMEN-CUEINTER/1") {
        return std::nullopt;
    }

    InteractionProfile result;
    std::string_view value;
    if (!read_line(encoded, offset, line) || !read_value(line, "query=", value)) {
        return std::nullopt;
    }
    auto decoded = decode_component(value);
    if (!decoded) {
        return std::nullopt;
    }
    result.filter.query = std::move(*decoded);

    if (!read_line(encoded, offset, line) || !read_value(line, "tag=", value)) {
        return std::nullopt;
    }
    decoded = decode_component(value);
    if (!decoded) {
        return std::nullopt;
    }
    result.filter.tag = std::move(*decoded);

    if (!read_line(encoded, offset, line) ||
        !read_value(line, "enabled=", value)) {
        return std::nullopt;
    }
    if (value == "any") {
        result.filter.enabled.reset();
    } else if (value == "on") {
        result.filter.enabled = true;
    } else if (value == "off") {
        result.filter.enabled = false;
    } else {
        return std::nullopt;
    }

    if (!read_line(encoded, offset, line) ||
        !read_value(line, "selected_count=", value)) {
        return std::nullopt;
    }
    std::size_t count = 0U;
    if (!parse_size(value, count)) {
        return std::nullopt;
    }

    result.selected_ids.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        if (!read_line(encoded, offset, line) ||
            !read_value(line, "selected=", value)) {
            return std::nullopt;
        }
        decoded = decode_component(value);
        if (!decoded || decoded->empty() ||
            contains_id(result.selected_ids, *decoded)) {
            return std::nullopt;
        }
        result.selected_ids.push_back(std::move(*decoded));
    }
    if (offset != encoded.size()) {
        return std::nullopt;
    }
    return result;
}

}  // namespace lumen::cueinter
