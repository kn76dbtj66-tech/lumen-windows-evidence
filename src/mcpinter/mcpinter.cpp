#include "lumen/mcpinter/mcpinter.hpp"

#include <iterator>
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <string_view>
#include <system_error>
#include <utility>

namespace lumen::mcpinter {
namespace {

bool valid_mask(CapabilityMask mask) {
    return (mask & ~known_capabilities) == 0;
}

bool valid_kind(Kind kind) {
    return kind == Kind::Tool || kind == Kind::Resource;
}

bool valid_id(std::string_view id) {
    if (id.empty() || id.size() > 128) {
        return false;
    }
    for (const char raw : id) {
        const auto c = static_cast<unsigned char>(raw);
        const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        const bool digit = c >= '0' && c <= '9';
        if (!alpha && !digit && c != '_' && c != '-' && c != '.' && c != ':') {
            return false;
        }
    }
    return true;
}

std::string lowercase_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        result.push_back(c >= 'A' && c <= 'Z'
                             ? static_cast<char>(c + ('a' - 'A'))
                             : static_cast<char>(c));
    }
    return result;
}

std::string display_name(const Entry& entry) {
    return entry.title.empty() ? entry.id : entry.title;
}

Result failure(std::string message) {
    return {false, std::move(message)};
}

InputResult input_failure(std::string message) {
    InputResult result;
    result.announcement = std::move(message);
    return result;
}

bool has_substring(std::string_view haystack, std::string_view needle) {
    return needle.empty() || haystack.find(needle) != std::string_view::npos;
}

char hex_digit(unsigned char value) {
    constexpr char digits[] = "0123456789abcdef";
    return digits[value & 0x0fu];
}

std::string to_hex(std::string_view value) {
    std::string result;
    result.reserve(value.size() * 2);
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        result.push_back(hex_digit(static_cast<unsigned char>(c >> 4u)));
        result.push_back(hex_digit(c));
    }
    return result;
}

int from_hex_digit(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

std::optional<std::string> from_hex(std::string_view value) {
    if ((value.size() % 2) != 0) {
        return std::nullopt;
    }
    std::string result;
    result.reserve(value.size() / 2);
    for (std::size_t i = 0; i < value.size(); i += 2) {
        const int high = from_hex_digit(value[i]);
        const int low = from_hex_digit(value[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return result;
}

bool next_line(const std::string& encoded, std::size_t& offset, std::string_view& line) {
    const auto end = encoded.find('\n', offset);
    if (end == std::string::npos) {
        return false;
    }
    line = std::string_view(encoded).substr(offset, end - offset);
    offset = end + 1;
    return true;
}

template <typename Integer>
bool parse_integer(std::string_view value, Integer& result) {
    if (value.empty()) {
        return false;
    }
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
}

}  // namespace

bool Policy::grant(Capability capability) noexcept {
    const auto value = bit(capability);
    if (!valid_mask(value) || (value & denied_capabilities) != 0) {
        return false;
    }
    granted_ |= value;
    return true;
}

void Policy::revoke(Capability capability) noexcept {
    granted_ &= ~bit(capability);
}

bool Policy::allows(CapabilityMask requested) const noexcept {
    return valid_mask(requested) && (requested & denied_capabilities) == 0 &&
           (granted_ & requested) == requested;
}

CapabilityMask Policy::granted() const noexcept {
    return granted_;
}

Result Registry::add(Entry entry) {
    if (!valid_id(entry.id)) {
        return failure("invalid interaction id");
    }
    if (!valid_kind(entry.kind) || !valid_mask(entry.required)) {
        return failure("invalid interaction metadata");
    }
    if (entries_.find(entry.id) != entries_.end()) {
        return failure("duplicate interaction id");
    }
    entries_.emplace(entry.id, std::move(entry));
    return {true, "added"};
}

const Entry* Registry::find(const std::string& id) const noexcept {
    const auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second;
}

std::vector<std::string> Registry::ids() const {
    std::vector<std::string> result;
    result.reserve(entries_.size());
    for (const auto& [id, entry] : entries_) {
        static_cast<void>(entry);
        result.push_back(id);
    }
    return result;
}

std::vector<Entry> Registry::search(const Filter& filter, const Policy& policy) const {
    std::vector<Entry> result;
    if (!valid_mask(filter.required_all)) {
        return result;
    }

    const auto query = lowercase_ascii(filter.query);
    for (const auto& [id, entry] : entries_) {
        if (filter.kind && entry.kind != *filter.kind) {
            continue;
        }
        if (filter.enabled_only && !entry.enabled) {
            continue;
        }
        if (filter.available_only && !can_interact(id, policy)) {
            continue;
        }
        if ((entry.required & filter.required_all) != filter.required_all) {
            continue;
        }

        std::string searchable = id + " " + entry.title + " " + entry.description;
        for (const auto& tag : entry.tags) {
            searchable += " ";
            searchable += tag;
        }
        if (!has_substring(lowercase_ascii(searchable), query)) {
            continue;
        }
        result.push_back(entry);
    }
    return result;
}

Result Registry::batch(const std::vector<std::string>& ids, BatchOperation operation) {
    if (ids.empty()) {
        return failure("empty batch");
    }
    switch (operation) {
        case BatchOperation::Enable:
        case BatchOperation::Disable:
        case BatchOperation::Remove:
            break;
        default:
            return failure("invalid batch operation");
    }

    std::set<std::string> unique;
    for (const auto& id : ids) {
        if (!unique.insert(id).second) {
            return failure("duplicate id in batch");
        }
        if (entries_.find(id) == entries_.end()) {
            return failure("unknown interaction id");
        }
    }

    for (const auto& id : ids) {
        if (operation == BatchOperation::Remove) {
            entries_.erase(id);
        } else {
            entries_.at(id).enabled = operation == BatchOperation::Enable;
        }
    }
    return {true, "batch applied"};
}

bool Registry::can_interact(const std::string& id, const Policy& policy) const noexcept {
    const auto* entry = find(id);
    return entry != nullptr && entry->enabled && policy.allows(entry->required);
}

InputResult InteractionModel::handle(const InputEvent& event, const Registry& registry,
                                     const Policy& policy) {
    switch (event.source) {
        case InputSource::Keyboard:
        case InputSource::Mouse:
        case InputSource::Touch:
            break;
        default:
            return input_failure("invalid input source");
    }
    switch (event.action) {
        case InputAction::Select:
        case InputAction::Toggle:
        case InputAction::Clear:
        case InputAction::Next:
        case InputAction::Previous:
        case InputAction::Activate:
            break;
        default:
            return input_failure("invalid input action");
    }
    if ((event.action == InputAction::Next || event.action == InputAction::Previous) &&
        event.source != InputSource::Keyboard) {
        return input_failure("focus navigation requires keyboard input");
    }

    InputResult result;
    result.ok = true;

    if (event.action == InputAction::Clear) {
        result.changed = !selected_.empty() || !focused_.empty();
        selected_.clear();
        focused_.clear();
        result.announcement = "Selection cleared";
        return result;
    }

    if (event.action == InputAction::Next || event.action == InputAction::Previous) {
        const auto all_ids = registry.ids();
        if (all_ids.empty()) {
            result.changed = !focused_.empty();
            focused_.clear();
            result.announcement = "No interactions";
            return result;
        }
        auto it = std::find(all_ids.begin(), all_ids.end(), focused_);
        std::size_t index = 0;
        if (it == all_ids.end()) {
            index = event.action == InputAction::Next ? 0 : all_ids.size() - 1;
        } else {
            index = static_cast<std::size_t>(std::distance(all_ids.begin(), it));
            if (event.action == InputAction::Next) {
                index = (index + 1) % all_ids.size();
            } else {
                index = (index + all_ids.size() - 1) % all_ids.size();
            }
        }
        result.changed = focused_ != all_ids[index];
        focused_ = all_ids[index];
        result.id = focused_;
        const auto* entry = registry.find(focused_);
        result.announcement = entry == nullptr ? "Focus changed"
                                               : "Focused " + display_name(*entry);
        return result;
    }

    if (event.action == InputAction::Select || event.action == InputAction::Toggle) {
        const auto* entry = registry.find(event.id);
        if (entry == nullptr) {
            return input_failure("unknown interaction id");
        }
        const auto old_selection = selected_;
        const auto old_focus = focused_;
        focused_ = event.id;
        if (event.action == InputAction::Select) {
            selected_.clear();
            selected_.insert(event.id);
        } else if (selected_.erase(event.id) == 0) {
            selected_.insert(event.id);
        }
        result.changed = old_selection != selected_ || old_focus != focused_;
        result.id = event.id;
        const bool selected = selected_.find(event.id) != selected_.end();
        result.announcement = std::string(selected ? "Selected " : "Deselected ") +
                              display_name(*entry);
        return result;
    }

    std::string target = event.id.empty() ? focused_ : event.id;
    const auto* entry = registry.find(target);
    if (entry == nullptr) {
        return input_failure("no focused interaction to activate");
    }
    result.changed = focused_ != target;
    focused_ = target;
    result.id = target;
    if (!registry.can_interact(target, policy)) {
        result.ok = false;
        result.announcement = "Unavailable " + display_name(*entry);
        return result;
    }
    result.activated = true;
    result.announcement = "Activated " + display_name(*entry);
    return result;
}

std::vector<std::string> InteractionModel::selected_ids() const {
    return {selected_.begin(), selected_.end()};
}

const std::string& InteractionModel::focused_id() const noexcept {
    return focused_;
}

Result InteractionModel::apply_selected(Registry& registry, BatchOperation operation) {
    const std::vector<std::string> ids(selected_.begin(), selected_.end());
    const auto result = registry.batch(ids, operation);
    if (result.ok && operation == BatchOperation::Remove) {
        selected_.clear();
        focused_.clear();
    }
    return result;
}

AccessibilityState InteractionModel::accessibility_state(const std::string& id,
                                                            const Registry& registry,
                                                            const Policy& policy) const {
    AccessibilityState state;
    const auto* entry = registry.find(id);
    if (entry == nullptr) {
        state.role = "none";
        state.disabled_reason = "missing";
        return state;
    }
    state.role = entry->kind == Kind::Tool ? "button" : "listitem";
    state.label = display_name(*entry);
    state.description = entry->description;
    state.selected = selected_.find(id) != selected_.end();
    state.focused = focused_ == id;
    state.enabled = entry->enabled;
    state.available = registry.can_interact(id, policy);
    if (!state.enabled) {
        state.disabled_reason = "disabled";
    } else if (!state.available) {
        state.disabled_reason = "capability denied";
    }
    return state;
}

std::optional<std::string> encode_profile(const Profile& profile) {
    if (!valid_mask(profile.granted) || (profile.granted & denied_capabilities) != 0 ||
        profile.selected_ids.size() > 4096 ||
        (!profile.focused_id.empty() && !valid_id(profile.focused_id))) {
        return std::nullopt;
    }

    std::set<std::string> ids;
    for (const auto& id : profile.selected_ids) {
        if (!valid_id(id) || !ids.insert(id).second) {
            return std::nullopt;
        }
    }

    std::string encoded = "MCPINTER1\n";
    encoded += std::to_string(profile.granted) + "\n";
    encoded += std::to_string(ids.size()) + "\n";
    encoded += to_hex(profile.focused_id) + "\n";
    for (const auto& id : ids) {
        encoded += to_hex(id) + "\n";
    }
    return encoded;
}

std::optional<Profile> decode_profile(const std::string& encoded) {
    if (encoded.size() > 1024 * 1024) {
        return std::nullopt;
    }

    std::size_t offset = 0;
    std::string_view version;
    std::string_view grants_line;
    std::string_view count_line;
    std::string_view focus_line;
    if (!next_line(encoded, offset, version) || version != "MCPINTER1" ||
        !next_line(encoded, offset, grants_line) ||
        !next_line(encoded, offset, count_line) ||
        !next_line(encoded, offset, focus_line)) {
        return std::nullopt;
    }

    CapabilityMask grants = 0;
    std::size_t count = 0;
    if (!parse_integer(grants_line, grants) || !valid_mask(grants) ||
        (grants & denied_capabilities) != 0 || !parse_integer(count_line, count) ||
        count > 4096) {
        return std::nullopt;
    }

    const auto decoded_focus = from_hex(focus_line);
    if (!decoded_focus ||
        (!decoded_focus->empty() && !valid_id(*decoded_focus))) {
        return std::nullopt;
    }

    std::set<std::string> ids;
    for (std::size_t i = 0; i < count; ++i) {
        std::string_view line;
        if (!next_line(encoded, offset, line)) {
            return std::nullopt;
        }
        const auto decoded_id = from_hex(line);
        if (!decoded_id || !valid_id(*decoded_id) || !ids.insert(*decoded_id).second) {
            return std::nullopt;
        }
    }
    if (offset != encoded.size()) {
        return std::nullopt;
    }

    Profile profile;
    profile.granted = grants;
    profile.focused_id = *decoded_focus;
    profile.selected_ids.assign(ids.begin(), ids.end());
    return profile;
}

}  // namespace lumen::mcpinter
