#include "lumen/wininter/wininter.hpp"

#include <iterator>
#include <algorithm>
#include <charconv>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace lumen::wininter {
namespace {

bool valid_state(QaState state) noexcept {
    switch (state) {
    case QaState::todo:
    case QaState::passed:
    case QaState::failed:
    case QaState::blocked:
        return true;
    }
    return false;
}

char ascii_lower(char value) noexcept {
    const auto c = static_cast<unsigned char>(value);
    if (c >= 'A' && c <= 'Z')
        return static_cast<char>(c + ('a' - 'A'));
    return value;
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (char c : value)
        result.push_back(ascii_lower(c));
    return result;
}

bool contains_ascii_insensitive(std::string_view value,
                                std::string_view query) {
    return lower_ascii(value).find(lower_ascii(query)) != std::string::npos;
}

std::string escape(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : value) {
        switch (c) {
        case '\\': result += "\\\\"; break;
        case '\t': result += "\\t"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        default:
            if (c < 0x20 || c == 0x7f) {
                result += "\\x";
                result.push_back(hex[c >> 4]);
                result.push_back(hex[c & 0x0f]);
            } else {
                result.push_back(static_cast<char>(c));
            }
        }
    }
    return result;
}

int hex_value(char c) noexcept {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

std::optional<std::string> unescape(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '\\') {
            result.push_back(value[i]);
            continue;
        }
        if (++i >= value.size())
            return std::nullopt;
        switch (value[i]) {
        case '\\': result.push_back('\\'); break;
        case 't': result.push_back('\t'); break;
        case 'n': result.push_back('\n'); break;
        case 'r': result.push_back('\r'); break;
        case 'x': {
            if (i + 2 >= value.size())
                return std::nullopt;
            const int high = hex_value(value[i + 1]);
            const int low = hex_value(value[i + 2]);
            if (high < 0 || low < 0)
                return std::nullopt;
            result.push_back(static_cast<char>((high << 4) | low));
            i += 2;
            break;
        }
        default:
            return std::nullopt;
        }
    }
    return result;
}

bool read_line(std::string_view input, std::size_t& position,
               std::string_view& line) {
    if (position >= input.size())
        return false;
    const std::size_t end = input.find('\n', position);
    if (end == std::string_view::npos)
        return false;
    line = input.substr(position, end - position);
    position = end + 1;
    return true;
}

} // namespace

std::string_view to_string(QaState state) noexcept {
    switch (state) {
    case QaState::todo: return "todo";
    case QaState::passed: return "passed";
    case QaState::failed: return "failed";
    case QaState::blocked: return "blocked";
    }
    return "invalid";
}

std::optional<QaState> parse_state(std::string_view value) noexcept {
    if (value == "todo") return QaState::todo;
    if (value == "passed") return QaState::passed;
    if (value == "failed") return QaState::failed;
    if (value == "blocked") return QaState::blocked;
    return std::nullopt;
}

bool InteractionRegistry::add(CheckItem item) {
    if (item.id.empty() || item.label.empty() || !valid_state(item.state) ||
        find(item.id))
        return false;
    item.selected = false;
    items_.push_back(std::move(item));
    return true;
}

const CheckItem* InteractionRegistry::find(std::string_view id) const noexcept {
    for (const auto& item : items_) {
        if (std::string_view(item.id) == id)
            return &item;
    }
    return nullptr;
}

CheckItem* InteractionRegistry::find_mutable(std::string_view id) noexcept {
    for (auto& item : items_) {
        if (std::string_view(item.id) == id)
            return &item;
    }
    return nullptr;
}

const std::vector<CheckItem>& InteractionRegistry::items() const noexcept {
    return items_;
}

void InteractionRegistry::set_filter(Filter filter) {
    filter_ = std::move(filter);
}

const Filter& InteractionRegistry::filter() const noexcept {
    return filter_;
}

std::vector<std::string> InteractionRegistry::search(const Filter& filter) const {
    std::vector<std::string> result;
    for (const auto& item : items_) {
        if (filter.state && item.state != *filter.state)
            continue;
        if (!filter.section.empty() && item.section != filter.section)
            continue;
        if (!filter.text.empty() &&
            !contains_ascii_insensitive(item.id, filter.text) &&
            !contains_ascii_insensitive(item.label, filter.text) &&
            !contains_ascii_insensitive(item.section, filter.text))
            continue;
        result.push_back(item.id);
    }
    return result;
}

std::vector<std::string> InteractionRegistry::visible_ids() const {
    return search(filter_);
}

bool InteractionRegistry::select(std::string_view id, bool selected) {
    CheckItem* item = find_mutable(id);
    if (!item)
        return false;
    item->selected = selected;
    return true;
}

std::vector<std::string> InteractionRegistry::selected_ids() const {
    std::vector<std::string> result;
    for (const auto& item : items_) {
        if (item.selected)
            result.push_back(item.id);
    }
    return result;
}

std::size_t InteractionRegistry::clear_selection() {
    std::size_t changed = 0;
    for (auto& item : items_) {
        if (item.selected) {
            item.selected = false;
            ++changed;
        }
    }
    return changed;
}

std::size_t InteractionRegistry::select_visible(bool selected) {
    std::size_t changed = 0;
    for (auto& item : items_) {
        const auto ids = visible_ids();
        if (std::find(ids.begin(), ids.end(), item.id) != ids.end() &&
            item.selected != selected) {
            item.selected = selected;
            ++changed;
        }
    }
    return changed;
}

std::size_t InteractionRegistry::apply_selected(QaState state) {
    if (!valid_state(state))
        return 0;
    std::size_t changed = 0;
    for (auto& item : items_) {
        if (item.selected && item.state != state) {
            item.state = state;
            ++changed;
        }
    }
    return changed;
}

bool InteractionRegistry::set_state(std::string_view id, QaState state) {
    CheckItem* item = find_mutable(id);
    if (!item || !valid_state(state))
        return false;
    item->state = state;
    return true;
}

bool InteractionRegistry::focus_item(std::string_view id,
                                     bool extend_selection) {
    const auto ids = visible_ids();
    const auto target = std::find(ids.begin(), ids.end(), id);
    if (target == ids.end())
        return false;

    if (extend_selection) {
        auto anchor = std::find(ids.begin(), ids.end(), anchor_id_);
        if (anchor == ids.end()) {
            const auto old_focus = std::find(ids.begin(), ids.end(), focus_id_);
            anchor_id_ = old_focus == ids.end() ? std::string(id) : *old_focus;
            anchor = std::find(ids.begin(), ids.end(), anchor_id_);
        }
        clear_selection();
        const auto first = static_cast<std::size_t>(
            std::distance(ids.begin(), std::min(anchor, target)));
        const auto last = static_cast<std::size_t>(
            std::distance(ids.begin(), std::max(anchor, target)));
        for (std::size_t i = first; i <= last; ++i)
            select(ids[i], true);
    } else {
        anchor_id_ = std::string(id);
    }
    focus_id_ = std::string(id);
    return true;
}

bool InteractionRegistry::move_focus(int delta, bool extend_selection) {
    const auto ids = visible_ids();
    if (ids.empty())
        return false;

    const auto current = std::find(ids.begin(), ids.end(), focus_id_);
    std::size_t index = 0;
    if (current == ids.end()) {
        index = delta < 0 ? ids.size() - 1 : 0;
    } else {
        index = static_cast<std::size_t>(std::distance(ids.begin(), current));
        if (delta > 0 && index + 1 < ids.size())
            ++index;
        else if (delta < 0 && index > 0)
            --index;
    }
    return focus_item(ids[index], extend_selection);
}

bool InteractionRegistry::handle(const InputEvent& event) {
    if (event.device == InputDevice::keyboard) {
        switch (event.key) {
        case Key::escape:
            clear_selection();
            return true;
        case Key::a:
            if (event.control) {
                select_visible(true);
                return true;
            }
            return false;
        case Key::up:
            return move_focus(-1, event.shift);
        case Key::down:
            return move_focus(1, event.shift);
        case Key::space: {
            auto ids = visible_ids();
            if (ids.empty())
                return false;
            if (std::find(ids.begin(), ids.end(), focus_id_) == ids.end())
                focus_item(ids.front(), false);
            const CheckItem* item = find(focus_id_);
            if (!item)
                return false;
            anchor_id_ = focus_id_;
            return select(focus_id_, !item->selected);
        }
        case Key::enter: {
            auto ids = visible_ids();
            if (ids.empty())
                return false;
            if (std::find(ids.begin(), ids.end(), focus_id_) == ids.end())
                focus_item(ids.front(), false);
            const CheckItem* item = find(focus_id_);
            if (!item)
                return false;
            return set_state(focus_id_,
                             item->state == QaState::todo
                                 ? QaState::passed
                                 : QaState::todo);
        }
        case Key::none:
            return false;
        }
    }

    switch (event.device) {
    case InputDevice::mouse:
    case InputDevice::touch:
    case InputDevice::accessibility:
        break;
    case InputDevice::keyboard:
        return false;
    default:
        return false;
    }

    if (event.action == InputAction::clear_selection) {
        clear_selection();
        return true;
    }
    const auto ids = visible_ids();
    if (std::find(ids.begin(), ids.end(), event.target_id) == ids.end())
        return false;

    switch (event.action) {
    case InputAction::activate:
        if (!focus_item(event.target_id, event.shift))
            return false;
        if (event.shift)
            return true;
        if (event.control) {
            const CheckItem* item = find(event.target_id);
            return item && select(event.target_id, !item->selected);
        }
        clear_selection();
        return select(event.target_id, true);
    case InputAction::toggle_selection: {
        if (!focus_item(event.target_id, event.shift))
            return false;
        if (event.shift)
            return true;
        const CheckItem* item = find(event.target_id);
        return item && select(event.target_id, !item->selected);
    }
    case InputAction::set_state:
        if (!event.state || !valid_state(*event.state))
            return false;
        return set_state(event.target_id, *event.state);
    case InputAction::clear_selection:
        clear_selection();
        return true;
    case InputAction::none:
        return false;
    }
    return false;
}

std::vector<AccessibilityNode>
InteractionRegistry::accessibility_snapshot() const {
    const auto ids = visible_ids();
    const auto selected = selected_ids();
    std::vector<AccessibilityNode> result;
    result.push_back({"list", "checklist", "Packaging and QA checklist",
                      std::to_string(ids.size()) + " visible, " +
                          std::to_string(selected.size()) + " selected",
                      false, false,
                      {"search", "filter", "select_visible",
                       "clear_selection", "batch_set_state"}});
    for (const auto& id : ids) {
        const CheckItem* item = find(id);
        if (item) {
            result.push_back({"listitem", item->id, item->label,
                              std::string(to_string(item->state)),
                              item->selected, focus_id_ == item->id,
                              {"activate", "toggle_selection", "set_state"}});
        }
    }
    return result;
}

Profile InteractionRegistry::make_profile(std::string name) const {
    Profile profile;
    profile.name = std::move(name);
    for (const auto& item : items_)
        profile.entries.push_back({item.id, item.state});
    return profile;
}

bool InteractionRegistry::apply_profile(const Profile& profile) {
    if (profile.name.empty())
        return false;
    std::unordered_set<std::string> seen;
    for (const auto& entry : profile.entries) {
        if (entry.id.empty() || !valid_state(entry.state) ||
            !find(entry.id) || !seen.insert(entry.id).second)
            return false;
    }
    for (const auto& entry : profile.entries)
        set_state(entry.id, entry.state);
    return true;
}

std::string encode_profile(const Profile& profile) {
    if (profile.name.empty())
        return {};
    std::vector<ProfileEntry> entries = profile.entries;
    std::sort(entries.begin(), entries.end(),
              [](const ProfileEntry& left, const ProfileEntry& right) {
                  return left.id < right.id;
              });
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].id.empty() || !valid_state(entries[i].state) ||
            (i > 0 && entries[i - 1].id == entries[i].id))
            return {};
    }

    std::string result = "LUMEN-WININTER/1\n";
    result += escape(profile.name) + "\n";
    result += std::to_string(entries.size()) + "\n";
    for (const auto& entry : entries) {
        result += escape(entry.id);
        result += '\t';
        result += to_string(entry.state);
        result += '\n';
    }
    return result;
}

std::optional<Profile> decode_profile(std::string_view encoded) {
    std::size_t position = 0;
    std::string_view line;
    if (!read_line(encoded, position, line) || line != "LUMEN-WININTER/1")
        return std::nullopt;
    if (!read_line(encoded, position, line))
        return std::nullopt;
    auto name = unescape(line);
    if (!name || name->empty())
        return std::nullopt;

    if (!read_line(encoded, position, line))
        return std::nullopt;
    std::size_t count = 0;
    const auto parsed = std::from_chars(line.data(), line.data() + line.size(),
                                        count);
    if (parsed.ec != std::errc{} ||
        parsed.ptr != line.data() + line.size() ||
        count > encoded.size() - position)
        return std::nullopt;

    Profile profile;
    profile.name = std::move(*name);
    profile.entries.reserve(count);
    std::unordered_set<std::string> seen;
    for (std::size_t i = 0; i < count; ++i) {
        if (!read_line(encoded, position, line))
            return std::nullopt;
        const std::size_t tab = line.find('\t');
        if (tab == std::string_view::npos)
            return std::nullopt;
        auto id = unescape(line.substr(0, tab));
        const auto state = parse_state(line.substr(tab + 1));
        if (!id || id->empty() || !state || !seen.insert(*id).second)
            return std::nullopt;
        profile.entries.push_back({std::move(*id), *state});
    }
    if (position != encoded.size())
        return std::nullopt;
    return profile;
}

} // namespace lumen::wininter
