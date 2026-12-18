#include "lumen/cuelistinter/cuelistinter.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <utility>

namespace lumen::cuelistinter {
namespace {

std::string lowerAscii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(ch >= 'A' && ch <= 'Z'
                             ? static_cast<char>(ch - 'A' + 'a')
                             : static_cast<char>(ch));
    }
    return result;
}

bool hasCue(const CueList& list, std::string_view cue_id) {
    return std::any_of(list.cues.begin(), list.cues.end(),
                       [cue_id](const Cue& cue) { return cue.id == cue_id; });
}

std::vector<std::string> canonicalSelection(
    const CueList& list, const std::vector<std::string>& requested) {
    std::vector<std::string> result;
    for (const auto& cue : list.cues) {
        if (std::find(requested.begin(), requested.end(), cue.id) != requested.end()) {
            result.push_back(cue.id);
        }
    }
    return result;
}

std::string hexEncode(std::string_view value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (const unsigned char ch : value) {
        result.push_back(digits[ch >> 4]);
        result.push_back(digits[ch & 0x0f]);
    }
    return result;
}

int hexValue(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

bool hexDecode(std::string_view value, std::string& result) {
    if (value.size() % 2 != 0) {
        return false;
    }
    result.clear();
    result.reserve(value.size() / 2);
    for (std::size_t i = 0; i < value.size(); i += 2) {
        const int high = hexValue(value[i]);
        const int low = hexValue(value[i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

std::vector<std::string_view> split(std::string_view value, char delimiter) {
    std::vector<std::string_view> result;
    std::size_t start = 0;
    while (true) {
        const auto end = value.find(delimiter, start);
        if (end == std::string_view::npos) {
            result.push_back(value.substr(start));
            break;
        }
        result.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return result;
}

bool parseSize(std::string_view value, std::size_t& result) {
    if (value.empty()) {
        return false;
    }
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
}

bool decodeOptionalId(std::string_view field,
                      std::optional<std::string>& result) {
    if (field == "-") {
        result.reset();
        return true;
    }
    std::string decoded;
    if (!hexDecode(field, decoded) || decoded.empty()) {
        return false;
    }
    result = std::move(decoded);
    return true;
}

bool validProfile(const InteractionProfile& profile) {
    if (profile.active_list_id && profile.active_list_id->empty()) {
        return false;
    }
    std::vector<std::string> seen_lists;
    for (const auto& entry : profile.lists) {
        if (entry.list_id.empty() ||
            std::find(seen_lists.begin(), seen_lists.end(), entry.list_id) !=
                seen_lists.end()) {
            return false;
        }
        seen_lists.push_back(entry.list_id);
        if (entry.state.focused_cue_id && entry.state.focused_cue_id->empty()) {
            return false;
        }
        std::vector<std::string> seen_cues;
        for (const auto& cue_id : entry.state.selected_cue_ids) {
            if (cue_id.empty() ||
                std::find(seen_cues.begin(), seen_cues.end(), cue_id) !=
                    seen_cues.end()) {
                return false;
            }
            seen_cues.push_back(cue_id);
        }
    }
    return true;
}

} // namespace

bool InteractionModel::registerList(CueList list) {
    if (list.id.empty() || lists_.find(list.id) != lists_.end()) {
        return false;
    }
    std::vector<std::string> seen;
    for (const auto& cue : list.cues) {
        if (cue.id.empty() ||
            std::find(seen.begin(), seen.end(), cue.id) != seen.end()) {
            return false;
        }
        seen.push_back(cue.id);
    }

    const std::string id = list.id;
    lists_.emplace(id, std::move(list));
    states_.emplace(id, ListInteractionState{});
    if (!active_list_id_) {
        active_list_id_ = id;
    }
    return true;
}

bool InteractionModel::removeList(std::string_view list_id) {
    const auto found = lists_.find(list_id);
    if (found == lists_.end()) {
        return false;
    }
    const std::string removed_id = found->first;
    lists_.erase(found);
    states_.erase(removed_id);
    if (active_list_id_ && *active_list_id_ == removed_id) {
        active_list_id_.reset();
        if (!lists_.empty()) {
            active_list_id_ = lists_.begin()->first;
        }
    }
    return true;
}

const CueList* InteractionModel::findList(std::string_view list_id) const {
    const auto found = lists_.find(list_id);
    return found == lists_.end() ? nullptr : &found->second;
}

const ListInteractionState* InteractionModel::state(
    std::string_view list_id) const {
    const auto found = states_.find(list_id);
    return found == states_.end() ? nullptr : &found->second;
}

std::vector<std::string> InteractionModel::listIds() const {
    std::vector<std::string> result;
    result.reserve(lists_.size());
    for (const auto& [id, list] : lists_) {
        (void)list;
        result.push_back(id);
    }
    return result;
}

bool InteractionModel::setActiveList(std::string_view list_id) {
    if (lists_.find(list_id) == lists_.end()) {
        return false;
    }
    active_list_id_ = std::string(list_id);
    return true;
}

const std::optional<std::string>& InteractionModel::activeListId() const noexcept {
    return active_list_id_;
}

bool InteractionModel::setSelection(
    std::string_view list_id,
    std::vector<std::string> cue_ids,
    std::optional<std::string> focused_cue_id) {
    return setSelectionImpl(list_id, cue_ids, std::move(focused_cue_id),
                            InputSource::programmatic);
}

bool InteractionModel::setSelectionImpl(
    std::string_view list_id,
    const std::vector<std::string>& cue_ids,
    std::optional<std::string> focused_cue_id,
    InputSource source) {
    const auto list_it = lists_.find(list_id);
    const auto state_it = states_.find(list_id);
    if (list_it == lists_.end() || state_it == states_.end()) {
        return false;
    }

    auto& current = state_it->second;
    current.selected_cue_ids = canonicalSelection(list_it->second, cue_ids);
    if (focused_cue_id && hasCue(list_it->second, *focused_cue_id)) {
        current.focused_cue_id = std::move(focused_cue_id);
    } else if (!current.selected_cue_ids.empty()) {
        current.focused_cue_id = current.selected_cue_ids.back();
    } else {
        current.focused_cue_id.reset();
    }
    announce(list_id, "selection_changed", current.focused_cue_id, source);
    return true;
}

bool InteractionModel::toggleSelection(std::string_view list_id,
                                       std::string_view cue_id) {
    return toggleSelectionImpl(list_id, cue_id, InputSource::programmatic);
}

bool InteractionModel::toggleSelectionImpl(std::string_view list_id,
                                           std::string_view cue_id,
                                           InputSource source) {
    const auto list_it = lists_.find(list_id);
    const auto state_it = states_.find(list_id);
    if (list_it == lists_.end() || state_it == states_.end() ||
        !hasCue(list_it->second, cue_id)) {
        return false;
    }

    auto selected = state_it->second.selected_cue_ids;
    const auto found = std::find(selected.begin(), selected.end(), cue_id);
    if (found == selected.end()) {
        selected.emplace_back(cue_id);
    } else {
        selected.erase(found);
    }
    return setSelectionImpl(list_id, selected, std::string(cue_id), source);
}

bool InteractionModel::selectAllVisible(std::string_view list_id) {
    return handleInput(list_id, {InputSource::programmatic,
                                 InteractionAction::select_all_visible, {}, false});
}

bool InteractionModel::clearSelection(std::string_view list_id) {
    return clearSelectionImpl(list_id, InputSource::programmatic);
}

bool InteractionModel::clearSelectionImpl(std::string_view list_id,
                                          InputSource source) {
    const auto found = states_.find(list_id);
    if (found == states_.end()) {
        return false;
    }
    found->second.selected_cue_ids.clear();
    announce(list_id, "selection_cleared", found->second.focused_cue_id, source);
    return true;
}

bool InteractionModel::focusCue(std::string_view list_id,
                                std::string_view cue_id) {
    return focusCueImpl(list_id, cue_id, InputSource::programmatic);
}

bool InteractionModel::focusCueImpl(std::string_view list_id,
                                    std::string_view cue_id,
                                    InputSource source) {
    const auto visible = visibleCueIds(list_id);
    if (std::find(visible.begin(), visible.end(), cue_id) == visible.end()) {
        return false;
    }
    const auto found = states_.find(list_id);
    if (found == states_.end()) {
        return false;
    }
    found->second.focused_cue_id = std::string(cue_id);
    announce(list_id, "focus_changed", std::string(cue_id), source);
    return true;
}

bool InteractionModel::selectRangeImpl(std::string_view list_id,
                                       std::string_view from_cue_id,
                                       std::string_view to_cue_id,
                                       InputSource source) {
    const auto visible = visibleCueIds(list_id);
    const auto from = std::find(visible.begin(), visible.end(), from_cue_id);
    const auto to = std::find(visible.begin(), visible.end(), to_cue_id);
    if (from == visible.end() || to == visible.end()) {
        return false;
    }
    const auto first = std::min(from, to);
    const auto last = std::max(from, to);
    std::vector<std::string> range(first, last + 1);
    return setSelectionImpl(list_id, range, std::string(to_cue_id), source);
}

bool InteractionModel::moveFocusImpl(std::string_view list_id,
                                     int direction,
                                     bool extend,
                                     InputSource source) {
    const auto visible = visibleCueIds(list_id);
    const auto state_it = states_.find(list_id);
    if (visible.empty() || state_it == states_.end()) {
        return false;
    }

    const auto old_focus = state_it->second.focused_cue_id;
    const auto current = old_focus
                             ? std::find(visible.begin(), visible.end(), *old_focus)
                             : visible.end();
    std::size_t target_index = 0;
    if (current == visible.end()) {
        target_index = direction < 0 ? visible.size() - 1 : 0;
    } else {
        target_index = static_cast<std::size_t>(current - visible.begin());
        if (direction < 0 && target_index > 0) {
            --target_index;
        } else if (direction > 0 && target_index + 1 < visible.size()) {
            ++target_index;
        }
    }

    const auto& target = visible[target_index];
    if (extend && old_focus && current != visible.end()) {
        return selectRangeImpl(list_id, *old_focus, target, source);
    }
    return focusCueImpl(list_id, target, source);
}

bool InteractionModel::deleteSelected(std::string_view list_id) {
    return deleteSelectedImpl(list_id, InputSource::programmatic);
}

bool InteractionModel::deleteSelectedImpl(std::string_view list_id,
                                          InputSource source) {
    const auto list_it = lists_.find(list_id);
    const auto state_it = states_.find(list_id);
    if (list_it == lists_.end() || state_it == states_.end() ||
        state_it->second.selected_cue_ids.empty()) {
        return false;
    }

    auto& cues = list_it->second.cues;
    const auto& selected = state_it->second.selected_cue_ids;
    std::size_t first_removed = cues.size();
    for (std::size_t i = 0; i < cues.size(); ++i) {
        if (std::find(selected.begin(), selected.end(), cues[i].id) != selected.end()) {
            first_removed = std::min(first_removed, i);
        }
    }
    cues.erase(std::remove_if(cues.begin(), cues.end(),
                              [&selected](const Cue& cue) {
                                  return std::find(selected.begin(), selected.end(),
                                                   cue.id) != selected.end();
                              }),
               cues.end());
    state_it->second.selected_cue_ids.clear();
    if (cues.empty()) {
        state_it->second.focused_cue_id.reset();
    } else {
        const auto focus_index = std::min(first_removed, cues.size() - 1);
        state_it->second.focused_cue_id = cues[focus_index].id;
    }
    announce(list_id, "cues_deleted", state_it->second.focused_cue_id, source);
    return true;
}

bool InteractionModel::applyToSelection(std::string_view list_id,
                                        const CuePatch& patch) {
    if (!patch.label && !patch.duration_ms && !patch.wait_ms && !patch.enabled) {
        return false;
    }
    const auto list_it = lists_.find(list_id);
    const auto state_it = states_.find(list_id);
    if (list_it == lists_.end() || state_it == states_.end() ||
        state_it->second.selected_cue_ids.empty()) {
        return false;
    }

    for (auto& cue : list_it->second.cues) {
        if (std::find(state_it->second.selected_cue_ids.begin(),
                      state_it->second.selected_cue_ids.end(), cue.id) ==
            state_it->second.selected_cue_ids.end()) {
            continue;
        }
        if (patch.label) {
            cue.label = *patch.label;
        }
        if (patch.duration_ms) {
            cue.duration_ms = *patch.duration_ms;
        }
        if (patch.wait_ms) {
            cue.wait_ms = *patch.wait_ms;
        }
        if (patch.enabled) {
            cue.enabled = *patch.enabled;
        }
    }
    announce(list_id, "batch_updated", std::nullopt, InputSource::programmatic);
    return true;
}

bool InteractionModel::setSearch(std::string_view list_id, std::string query) {
    const auto found = states_.find(list_id);
    if (found == states_.end()) {
        return false;
    }
    found->second.search_query = std::move(query);
    announce(list_id, "filter_changed", std::nullopt, InputSource::programmatic);
    return true;
}

bool InteractionModel::setEnabledOnly(std::string_view list_id,
                                      bool enabled_only) {
    const auto found = states_.find(list_id);
    if (found == states_.end()) {
        return false;
    }
    found->second.enabled_only = enabled_only;
    announce(list_id, "filter_changed", std::nullopt, InputSource::programmatic);
    return true;
}

std::vector<std::string> InteractionModel::visibleCueIds(
    std::string_view list_id) const {
    std::vector<std::string> result;
    const auto list_it = lists_.find(list_id);
    const auto state_it = states_.find(list_id);
    if (list_it == lists_.end() || state_it == states_.end()) {
        return result;
    }

    const auto query = lowerAscii(state_it->second.search_query);
    for (const auto& cue : list_it->second.cues) {
        if (state_it->second.enabled_only && !cue.enabled) {
            continue;
        }
        if (!query.empty()) {
            const auto id = lowerAscii(cue.id);
            const auto label = lowerAscii(cue.label);
            if (id.find(query) == std::string::npos &&
                label.find(query) == std::string::npos) {
                continue;
            }
        }
        result.push_back(cue.id);
    }
    return result;
}

bool InteractionModel::handleInput(std::string_view list_id,
                                   const InteractionInput& input) {
    switch (input.action) {
    case InteractionAction::select_all_visible:
        return setSelectionImpl(list_id, visibleCueIds(list_id), std::nullopt,
                                input.source);
    case InteractionAction::clear_selection:
        return clearSelectionImpl(list_id, input.source);
    case InteractionAction::focus_previous:
        return moveFocusImpl(list_id, -1, input.extend_selection, input.source);
    case InteractionAction::focus_next:
        return moveFocusImpl(list_id, 1, input.extend_selection, input.source);
    case InteractionAction::delete_selected:
        return deleteSelectedImpl(list_id, input.source);
    case InteractionAction::activate_cue:
    case InteractionAction::toggle_selection: {
        const auto visible = visibleCueIds(list_id);
        if (std::find(visible.begin(), visible.end(), input.cue_id) == visible.end()) {
            return false;
        }
        const auto* current = state(list_id);
        if (input.extend_selection && current && current->focused_cue_id) {
            const auto focus = std::find(visible.begin(), visible.end(),
                                         *current->focused_cue_id);
            if (focus != visible.end()) {
                return selectRangeImpl(list_id, *current->focused_cue_id,
                                       input.cue_id, input.source);
            }
        }
        if (input.action == InteractionAction::activate_cue) {
            return setSelectionImpl(list_id, {input.cue_id}, input.cue_id,
                                    input.source);
        }
        return toggleSelectionImpl(list_id, input.cue_id, input.source);
    }
    }
    return false;
}

bool InteractionModel::handleKey(std::string_view list_id,
                                 std::string_view key,
                                 bool control,
                                 bool shift) {
    const auto normalized = lowerAscii(key);
    if ((control && normalized == "a") || normalized == "ctrl+a") {
        return handleInput(list_id, {InputSource::keyboard,
                                     InteractionAction::select_all_visible, {}, false});
    }
    if (normalized == "arrowdown" || normalized == "down") {
        return handleInput(list_id, {InputSource::keyboard,
                                     InteractionAction::focus_next, {}, shift});
    }
    if (normalized == "arrowup" || normalized == "up") {
        return handleInput(list_id, {InputSource::keyboard,
                                     InteractionAction::focus_previous, {}, shift});
    }
    if (normalized == "delete" || normalized == "backspace") {
        return handleInput(list_id, {InputSource::keyboard,
                                     InteractionAction::delete_selected, {}, false});
    }
    if (normalized == "escape") {
        return handleInput(list_id, {InputSource::keyboard,
                                     InteractionAction::clear_selection, {}, false});
    }

    const auto* current = state(list_id);
    if (normalized == " " || normalized == "space") {
        if (!current || !current->focused_cue_id) {
            return false;
        }
        return handleInput(list_id, {InputSource::keyboard,
                                     InteractionAction::toggle_selection,
                                     *current->focused_cue_id, false});
    }
    if (normalized == "enter" || normalized == "return") {
        if (!current || !current->focused_cue_id) {
            return false;
        }
        return handleInput(list_id, {InputSource::keyboard,
                                     InteractionAction::activate_cue,
                                     *current->focused_cue_id, false});
    }
    return false;
}

bool InteractionModel::handlePointer(std::string_view list_id,
                                     std::string_view cue_id,
                                     bool toggle,
                                     bool extend,
                                     InputSource source) {
    return handleInput(list_id,
                       {source,
                        toggle ? InteractionAction::toggle_selection
                               : InteractionAction::activate_cue,
                        std::string(cue_id),
                        extend});
}

bool InteractionModel::performAccessibleAction(std::string_view list_id,
                                               InteractionAction action,
                                               std::string_view cue_id) {
    return handleInput(list_id,
                       {InputSource::accessibility, action, std::string(cue_id), false});
}

void InteractionModel::setAccessibilityHook(AccessibilityHook hook) {
    accessibility_hook_ = std::move(hook);
}

void InteractionModel::setAccessibilityEnabled(bool enabled) noexcept {
    accessibility_enabled_ = enabled;
}

bool InteractionModel::accessibilityEnabled() const noexcept {
    return accessibility_enabled_;
}

std::optional<AccessibilityListInfo> InteractionModel::accessibilityListInfo(
    std::string_view list_id) const {
    const auto list_it = lists_.find(list_id);
    const auto state_it = states_.find(list_id);
    if (list_it == lists_.end() || state_it == states_.end()) {
        return std::nullopt;
    }

    AccessibilityListInfo result;
    result.name = list_it->second.name.empty() ? list_it->second.id
                                                : list_it->second.name;
    result.item_count = list_it->second.cues.size();
    result.visible_item_count = visibleCueIds(list_id).size();
    result.selected_count = state_it->second.selected_cue_ids.size();
    result.focused_cue_id = state_it->second.focused_cue_id;
    return result;
}

std::optional<AccessibilityCueInfo> InteractionModel::accessibilityCueInfo(
    std::string_view list_id, std::string_view cue_id) const {
    const auto list_it = lists_.find(list_id);
    const auto state_it = states_.find(list_id);
    if (list_it == lists_.end() || state_it == states_.end()) {
        return std::nullopt;
    }
    const auto cue_it = std::find_if(
        list_it->second.cues.begin(), list_it->second.cues.end(),
        [cue_id](const Cue& cue) { return cue.id == cue_id; });
    if (cue_it == list_it->second.cues.end()) {
        return std::nullopt;
    }

    const auto visible = visibleCueIds(list_id);
    const auto position = std::find(visible.begin(), visible.end(), cue_id);
    AccessibilityCueInfo result;
    result.id = cue_it->id;
    result.label = cue_it->label.empty() ? cue_it->id : cue_it->label;
    result.set_size = visible.size();
    result.position = position == visible.end()
                          ? 0
                          : static_cast<std::size_t>(position - visible.begin()) + 1;
    result.selected =
        std::find(state_it->second.selected_cue_ids.begin(),
                  state_it->second.selected_cue_ids.end(), cue_id) !=
        state_it->second.selected_cue_ids.end();
    result.focused = state_it->second.focused_cue_id &&
                     *state_it->second.focused_cue_id == cue_id;
    result.enabled = cue_it->enabled;
    return result;
}

void InteractionModel::announce(std::string_view list_id,
                                std::string action,
                                std::optional<std::string> cue_id,
                                InputSource source) {
    if (!accessibility_enabled_ || !accessibility_hook_) {
        return;
    }
    const auto* current = state(list_id);
    const std::size_t selected_count =
        current ? current->selected_cue_ids.size() : 0;
    std::string message = std::to_string(selected_count);
    message += selected_count == 1 ? " cue selected" : " cues selected";
    accessibility_hook_({std::string(list_id), std::move(action),
                          std::move(message), std::move(cue_id),
                          selected_count, source});
}

InteractionProfile InteractionModel::profile() const {
    InteractionProfile result;
    result.active_list_id = active_list_id_;
    result.accessibility_enabled = accessibility_enabled_;
    result.lists.reserve(states_.size());
    for (const auto& [id, current] : states_) {
        result.lists.push_back({id, current});
    }
    return result;
}

bool InteractionModel::restoreProfile(const InteractionProfile& profile_value) {
    if (!validProfile(profile_value)) {
        return false;
    }

    for (auto& [id, current] : states_) {
        (void)id;
        current = ListInteractionState{};
    }
    for (const auto& entry : profile_value.lists) {
        const auto list_it = lists_.find(entry.list_id);
        const auto state_it = states_.find(entry.list_id);
        if (list_it == lists_.end() || state_it == states_.end()) {
            continue;
        }
        auto& current = state_it->second;
        current.search_query = entry.state.search_query;
        current.enabled_only = entry.state.enabled_only;
        current.selected_cue_ids =
            canonicalSelection(list_it->second, entry.state.selected_cue_ids);
        if (entry.state.focused_cue_id &&
            hasCue(list_it->second, *entry.state.focused_cue_id)) {
            current.focused_cue_id = entry.state.focused_cue_id;
        } else if (!current.selected_cue_ids.empty()) {
            current.focused_cue_id = current.selected_cue_ids.back();
        }
    }

    active_list_id_.reset();
    if (profile_value.active_list_id &&
        lists_.find(*profile_value.active_list_id) != lists_.end()) {
        active_list_id_ = profile_value.active_list_id;
    }
    accessibility_enabled_ = profile_value.accessibility_enabled;
    return true;
}

std::string encodeProfile(const InteractionProfile& profile_value) {
    constexpr std::string_view header = "LUMEN-CUELISTINTER-PROFILE\t1";
    auto entries = profile_value.lists;
    std::sort(entries.begin(), entries.end(),
              [](const ListInteractionProfile& left,
                 const ListInteractionProfile& right) {
                  return left.list_id < right.list_id;
              });

    std::string result(header);
    result += "\nA\t";
    result += profile_value.active_list_id
                  ? hexEncode(*profile_value.active_list_id)
                  : "-";
    result += "\nX\t";
    result += profile_value.accessibility_enabled ? "1" : "0";
    result += "\nN\t";
    result += std::to_string(entries.size());
    result += '\n';

    for (auto& entry : entries) {
        auto selected = entry.state.selected_cue_ids;
        std::sort(selected.begin(), selected.end());
        result += "S\t";
        result += hexEncode(entry.list_id);
        result += '\t';
        result += entry.state.focused_cue_id
                      ? hexEncode(*entry.state.focused_cue_id)
                      : "-";
        result += '\t';
        result += hexEncode(entry.state.search_query);
        result += '\t';
        result += entry.state.enabled_only ? "1" : "0";
        result += '\t';
        result += std::to_string(selected.size());
        for (const auto& cue_id : selected) {
            result += '\t';
            result += hexEncode(cue_id);
        }
        result += '\n';
    }
    return result;
}

DecodeResult decodeProfile(std::string_view encoded) {
    const auto fail = [](std::string message) {
        return DecodeResult{std::nullopt, std::move(message)};
    };
    auto lines = split(encoded, '\n');
    if (!lines.empty() && lines.back().empty()) lines.pop_back();
    if (lines.size() < 4 ||
        lines[0] != "LUMEN-CUELISTINTER-PROFILE\t1") {
        return fail("invalid profile header");
    }

    const auto active_fields = split(lines[1], '\t');
    const auto accessibility_fields = split(lines[2], '\t');
    const auto count_fields = split(lines[3], '\t');
    if (active_fields.size() != 2 || active_fields[0] != "A" ||
        accessibility_fields.size() != 2 || accessibility_fields[0] != "X" ||
        count_fields.size() != 2 || count_fields[0] != "N") {
        return fail("invalid profile metadata");
    }

    InteractionProfile profile_value;
    if (!decodeOptionalId(active_fields[1], profile_value.active_list_id)) {
        return fail("invalid active list id");
    }
    if (accessibility_fields[1] != "0" && accessibility_fields[1] != "1") {
        return fail("invalid accessibility flag");
    }
    profile_value.accessibility_enabled = accessibility_fields[1] == "1";

    std::size_t entry_count = 0;
    if (!parseSize(count_fields[1], entry_count) ||
        entry_count != lines.size() - 4) {
        return fail("invalid profile entry count");
    }

    for (std::size_t i = 0; i < entry_count; ++i) {
        const auto fields = split(lines[i + 4], '\t');
        if (fields.size() < 6 || fields[0] != "S") {
            return fail("invalid list state");
        }

        ListInteractionProfile entry;
        if (!hexDecode(fields[1], entry.list_id) || entry.list_id.empty() ||
            !decodeOptionalId(fields[2], entry.state.focused_cue_id) ||
            !hexDecode(fields[3], entry.state.search_query)) {
            return fail("invalid list state field");
        }
        if (fields[4] != "0" && fields[4] != "1") {
            return fail("invalid enabled filter");
        }
        entry.state.enabled_only = fields[4] == "1";

        std::size_t selected_count = 0;
        if (!parseSize(fields[5], selected_count) ||
            selected_count != fields.size() - 6) {
            return fail("invalid selected cue count");
        }
        for (std::size_t j = 0; j < selected_count; ++j) {
            std::string cue_id;
            if (!hexDecode(fields[j + 6], cue_id) || cue_id.empty() ||
                std::find(entry.state.selected_cue_ids.begin(),
                          entry.state.selected_cue_ids.end(), cue_id) !=
                    entry.state.selected_cue_ids.end()) {
                return fail("invalid selected cue id");
            }
            entry.state.selected_cue_ids.push_back(std::move(cue_id));
        }
        if (std::any_of(profile_value.lists.begin(), profile_value.lists.end(),
                        [&entry](const ListInteractionProfile& prior) {
                            return prior.list_id == entry.list_id;
                        })) {
            return fail("duplicate list state");
        }
        profile_value.lists.push_back(std::move(entry));
    }

    if (!validProfile(profile_value)) {
        return fail("invalid profile values");
    }
    return {std::move(profile_value), {}};
}

} // namespace lumen::cuelistinter
