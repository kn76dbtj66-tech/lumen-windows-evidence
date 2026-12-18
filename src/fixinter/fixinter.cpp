#include "lumen/fixinter/fixinter.hpp"

#include <algorithm>
#include <utility>

namespace lumen::fixinter {
namespace {

constexpr std::string_view kProfileMagic = "LFXP1\n";

std::string fold_ascii(std::string_view value) {
    std::string folded;
    folded.reserve(value.size());

    for (const unsigned char character : value) {
        if (character >= static_cast<unsigned char>('A') &&
            character <= static_cast<unsigned char>('Z')) {
            folded.push_back(static_cast<char>(
                character + static_cast<unsigned char>('a' - 'A')));
        } else {
            folded.push_back(static_cast<char>(character));
        }
    }

    return folded;
}

bool contains_ascii_case_insensitive(
    std::string_view text,
    std::string_view query) {
    if (query.empty()) {
        return true;
    }

    return fold_ascii(text).find(fold_ascii(query)) != std::string::npos;
}

bool equals_ascii_case_insensitive(
    std::string_view left,
    std::string_view right) {
    return fold_ascii(left) == fold_ascii(right);
}

void append_number(std::string& output, std::size_t value) {
    output += std::to_string(value);
    output.push_back(':');
}

void append_field(std::string& output, std::string_view value) {
    append_number(output, value.size());
    output.append(value.data(), value.size());
}

bool read_number(
    std::string_view input,
    std::size_t& position,
    std::size_t& value) {
    if (position >= input.size()) {
        return false;
    }

    const std::size_t first_digit = position;
    value = 0;

    while (position < input.size() && input[position] != ':') {
        const unsigned char character =
            static_cast<unsigned char>(input[position]);
        if (character < static_cast<unsigned char>('0') ||
            character > static_cast<unsigned char>('9')) {
            return false;
        }

        const std::size_t digit = static_cast<std::size_t>(
            character - static_cast<unsigned char>('0'));
        if (value > (static_cast<std::size_t>(-1) - digit) / 10U) {
            return false;
        }

        value = value * 10U + digit;
        ++position;
    }

    if (position == first_digit || position >= input.size()) {
        return false;
    }

    ++position;
    return true;
}

bool read_field(
    std::string_view input,
    std::size_t& position,
    std::string& value) {
    std::size_t length = 0;
    if (!read_number(input, position, length) ||
        length > input.size() - position) {
        return false;
    }

    value.assign(input.data() + position, length);
    position += length;
    return true;
}

bool valid_fixture(const Fixture& fixture) {
    if (fixture.id.empty() || fixture.name.empty() ||
        fixture.profile.id.empty() ||
        fixture.profile.channels.size() > Registry::kMaxProfileChannels ||
        fixture.universe < Registry::kMinUniverse ||
        fixture.universe > Registry::kMaxUniverse ||
        fixture.address < Registry::kMinAddress ||
        fixture.address > Registry::kMaxAddress) {
        return false;
    }

    if (!fixture.profile.channels.empty()) {
        const std::size_t last_address =
            static_cast<std::size_t>(fixture.address) +
            fixture.profile.channels.size() - 1U;
        if (last_address > Registry::kMaxAddress) {
            return false;
        }
    }

    return true;
}

bool matches_query(const Fixture& fixture, std::string_view query) {
    if (query.empty() ||
        contains_ascii_case_insensitive(fixture.id, query) ||
        contains_ascii_case_insensitive(fixture.name, query) ||
        contains_ascii_case_insensitive(fixture.profile.manufacturer, query) ||
        contains_ascii_case_insensitive(fixture.profile.model, query) ||
        contains_ascii_case_insensitive(fixture.profile.mode, query)) {
        return true;
    }

    return std::any_of(
        fixture.profile.channels.begin(),
        fixture.profile.channels.end(),
        [query](const std::string& channel) {
            return contains_ascii_case_insensitive(channel, query);
        });
}

bool matches_filter(const Fixture& fixture, const BrowserFilter& filter) {
    if (!matches_query(fixture, filter.query)) {
        return false;
    }

    if (!filter.manufacturer.empty() &&
        !equals_ascii_case_insensitive(
            fixture.profile.manufacturer, filter.manufacturer)) {
        return false;
    }

    if (!filter.mode.empty() &&
        !equals_ascii_case_insensitive(fixture.profile.mode, filter.mode)) {
        return false;
    }

    if (filter.enabled && fixture.enabled != *filter.enabled) {
        return false;
    }

    if (filter.universe && fixture.universe != *filter.universe) {
        return false;
    }

    return true;
}

std::string sort_value(const Fixture& fixture, SortKey sort) {
    switch (sort) {
    case SortKey::Id:
        return fold_ascii(fixture.id);
    case SortKey::Name:
        return fold_ascii(fixture.name);
    case SortKey::Manufacturer:
        return fold_ascii(fixture.profile.manufacturer);
    case SortKey::Model:
        return fold_ascii(fixture.profile.model);
    case SortKey::Mode:
        return fold_ascii(fixture.profile.mode);
    }

    return {};
}

std::string accessible_description(const Fixture& fixture) {
    std::string description = fixture.profile.manufacturer;
    if (!description.empty()) {
        description.push_back(' ');
    }

    description += fixture.profile.model;
    description += ", mode ";
    description += fixture.profile.mode;
    description += ", universe ";
    description += std::to_string(fixture.universe);
    description += ", address ";
    description += std::to_string(fixture.address);
    description += fixture.enabled ? ", enabled" : ", disabled";
    return description;
}

} // namespace

std::string encode_profile(const FixtureProfile& profile) {
    std::string encoded(kProfileMagic);
    append_field(encoded, profile.id);
    append_field(encoded, profile.manufacturer);
    append_field(encoded, profile.model);
    append_field(encoded, profile.mode);
    append_number(encoded, profile.channels.size());

    for (const std::string& channel : profile.channels) {
        append_field(encoded, channel);
    }

    return encoded;
}

std::optional<FixtureProfile> decode_profile(std::string_view encoded) {
    if (encoded.substr(0, kProfileMagic.size()) != kProfileMagic) {
        return std::nullopt;
    }

    std::size_t position = kProfileMagic.size();
    FixtureProfile profile;

    if (!read_field(encoded, position, profile.id) ||
        !read_field(encoded, position, profile.manufacturer) ||
        !read_field(encoded, position, profile.model) ||
        !read_field(encoded, position, profile.mode)) {
        return std::nullopt;
    }

    std::size_t channel_count = 0;
    if (!read_number(encoded, position, channel_count) ||
        channel_count > Registry::kMaxProfileChannels) {
        return std::nullopt;
    }

    profile.channels.reserve(channel_count);
    for (std::size_t index = 0; index < channel_count; ++index) {
        std::string channel;
        if (!read_field(encoded, position, channel)) {
            return std::nullopt;
        }
        profile.channels.push_back(std::move(channel));
    }

    if (position != encoded.size() || profile.id.empty()) {
        return std::nullopt;
    }

    return profile;
}

bool Registry::add(Fixture fixture) {
    if (!valid_fixture(fixture)) {
        return false;
    }

    std::string id = fixture.id;
    return fixtures_.emplace(std::move(id), std::move(fixture)).second;
}

bool Registry::remove(std::string_view id) {
    const auto found = fixtures_.find(id);
    if (found == fixtures_.end()) {
        return false;
    }

    selected_.erase(found->first);
    if (focused_id_ == found->first) {
        focused_id_.clear();
    }
    fixtures_.erase(found);
    return true;
}

const Fixture* Registry::find(std::string_view id) const {
    const auto found = fixtures_.find(id);
    return found == fixtures_.end() ? nullptr : &found->second;
}

std::vector<Fixture> Registry::browse(
    const BrowserFilter& filter,
    SortKey sort,
    bool descending) const {
    std::vector<Fixture> result;
    for (const auto& entry : fixtures_) {
        if (matches_filter(entry.second, filter)) {
            result.push_back(entry.second);
        }
    }

    std::sort(
        result.begin(),
        result.end(),
        [sort, descending](const Fixture& left, const Fixture& right) {
            const std::string left_value = sort_value(left, sort);
            const std::string right_value = sort_value(right, sort);
            if (left_value == right_value) {
                return left.id < right.id;
            }
            return descending ? left_value > right_value
                              : left_value < right_value;
        });

    return result;
}

bool Registry::select(std::string_view id, bool selected) {
    const auto found = fixtures_.find(id);
    if (found == fixtures_.end()) {
        return false;
    }

    if (selected) {
        selected_.insert(found->first);
    } else {
        selected_.erase(found->first);
    }
    return true;
}

bool Registry::toggle_selection(std::string_view id) {
    const auto found = fixtures_.find(id);
    if (found == fixtures_.end()) {
        return false;
    }

    const auto selected = selected_.find(found->first);
    if (selected == selected_.end()) {
        selected_.insert(found->first);
    } else {
        selected_.erase(selected);
    }
    return true;
}

bool Registry::is_selected(std::string_view id) const {
    return selected_.find(id) != selected_.end();
}

void Registry::clear_selection() {
    selected_.clear();
}

std::size_t Registry::select_all_visible(const BrowserFilter& filter) {
    std::size_t added = 0;
    for (const Fixture& fixture : browse(filter)) {
        if (selected_.insert(fixture.id).second) {
            ++added;
        }
    }
    return added;
}

std::vector<std::string> Registry::selected_ids() const {
    return {selected_.begin(), selected_.end()};
}

std::vector<AccessibilityItem> Registry::accessibility_items(
    const BrowserFilter& filter) const {
    std::vector<AccessibilityItem> result;
    for (const Fixture& fixture : browse(filter)) {
        result.push_back({
            fixture.id,
            fixture.name,
            accessible_description(fixture),
            is_selected(fixture.id),
            focused_id_ == fixture.id,
            fixture.enabled
        });
    }
    return result;
}

AccessibilityResult Registry::accessibility_action(
    AccessibilityAction action,
    const BrowserFilter& filter) {
    const std::vector<Fixture> visible = browse(filter);

    if (action == AccessibilityAction::ClearSelection) {
        clear_selection();
        return {true, focused_id_, "Selection cleared"};
    }

    if (action == AccessibilityAction::SelectAllVisible) {
        if (visible.empty()) {
            return {true, focused_id_, "No fixtures available"};
        }
        select_all_visible(filter);
        return {true, focused_id_, "Visible fixtures selected"};
    }

    if (visible.empty()) {
        return {false, focused_id_, "No fixtures available"};
    }

    if (action == AccessibilityAction::FocusNext ||
        action == AccessibilityAction::FocusPrevious) {
        std::size_t index = visible.size();
        for (std::size_t current = 0; current < visible.size(); ++current) {
            if (visible[current].id == focused_id_) {
                index = current;
                break;
            }
        }

        if (action == AccessibilityAction::FocusNext) {
            index = index == visible.size() ? 0U : (index + 1U) % visible.size();
        } else {
            index = index == visible.size()
                ? visible.size() - 1U
                : (index + visible.size() - 1U) % visible.size();
        }

        focused_id_ = visible[index].id;
        return {
            true,
            focused_id_,
            "Focused " + visible[index].name
        };
    }

    std::size_t index = visible.size();
    for (std::size_t current = 0; current < visible.size(); ++current) {
        if (visible[current].id == focused_id_) {
            index = current;
            break;
        }
    }
    if (index == visible.size()) {
        index = 0;
        focused_id_ = visible[index].id;
    }

    const Fixture& fixture = visible[index];
    if (action == AccessibilityAction::SelectFocused) {
        select(fixture.id, true);
        return {true, focused_id_, "Selected " + fixture.name};
    }

    if (action == AccessibilityAction::ToggleFocused) {
        const bool now_selected = !is_selected(fixture.id);
        select(fixture.id, now_selected);
        return {
            true,
            focused_id_,
            std::string(now_selected ? "Selected " : "Deselected ") +
                fixture.name
        };
    }

    return {false, focused_id_, "Unsupported action"};
}

const std::string& Registry::focused_id() const noexcept {
    return focused_id_;
}

BatchResult Registry::set_selected_enabled(bool enabled) {
    if (selected_.empty()) {
        return {false, 0, "No fixtures selected"};
    }

    std::size_t changed = 0;
    for (const std::string& id : selected_) {
        auto found = fixtures_.find(id);
        if (found != fixtures_.end() && found->second.enabled != enabled) {
            found->second.enabled = enabled;
            ++changed;
        }
    }

    return {true, changed, {}};
}

BatchResult Registry::move_selected_to_universe(std::uint32_t universe) {
    if (selected_.empty()) {
        return {false, 0, "No fixtures selected"};
    }
    if (universe < kMinUniverse || universe > kMaxUniverse) {
        return {false, 0, "Universe is out of range"};
    }

    std::size_t changed = 0;
    for (const std::string& id : selected_) {
        auto found = fixtures_.find(id);
        if (found != fixtures_.end() &&
            found->second.universe != universe) {
            found->second.universe = universe;
            ++changed;
        }
    }

    return {true, changed, {}};
}

BatchResult Registry::assign_selected_addresses(
    std::uint16_t first_address,
    std::uint16_t stride) {
    if (selected_.empty()) {
        return {false, 0, "No fixtures selected"};
    }
    if (first_address < kMinAddress || first_address > kMaxAddress ||
        stride == 0) {
        return {false, 0, "Address or stride is out of range"};
    }

    std::vector<std::pair<std::string, std::uint16_t>> assignments;
    assignments.reserve(selected_.size());
    std::uint32_t address = first_address;
    std::uint32_t previous_end = 0;

    for (const std::string& id : selected_) {
        const auto found = fixtures_.find(id);
        if (found == fixtures_.end()) {
            return {false, 0, "Selected fixture no longer exists"};
        }

        const std::size_t footprint =
            std::max<std::size_t>(1U, found->second.profile.channels.size());
        if (address > kMaxAddress ||
            address + footprint - 1U > kMaxAddress) {
            return {false, 0, "Address range exceeds 512 channels"};
        }
        if (address < previous_end) {
            return {false, 0, "Assigned address ranges overlap"};
        }

        assignments.emplace_back(
            id, static_cast<std::uint16_t>(address));
        previous_end = address + static_cast<std::uint32_t>(footprint);
        address += stride;
    }

    std::size_t changed = 0;
    for (const auto& assignment : assignments) {
        auto found = fixtures_.find(assignment.first);
        if (found->second.address != assignment.second) {
            found->second.address = assignment.second;
            ++changed;
        }
    }

    return {true, changed, {}};
}

BatchResult Registry::rename_selected(
    std::string prefix,
    std::string suffix) {
    if (selected_.empty()) {
        return {false, 0, "No fixtures selected"};
    }
    if (prefix.empty() && suffix.empty()) {
        return {false, 0, "Prefix and suffix are both empty"};
    }

    std::vector<std::pair<std::string, std::string>> names;
    names.reserve(selected_.size());
    for (const std::string& id : selected_) {
        const auto found = fixtures_.find(id);
        if (found == fixtures_.end()) {
            return {false, 0, "Selected fixture no longer exists"};
        }

        std::string name = prefix;
        name += found->second.name;
        name += suffix;
        names.emplace_back(id, std::move(name));
    }

    std::size_t changed = 0;
    for (auto& entry : names) {
        auto found = fixtures_.find(entry.first);
        if (found->second.name != entry.second) {
            found->second.name = std::move(entry.second);
            ++changed;
        }
    }

    return {true, changed, {}};
}

BatchResult Registry::remove_selected() {
    if (selected_.empty()) {
        return {false, 0, "No fixtures selected"};
    }

    const std::size_t removed = selected_.size();
    for (const std::string& id : selected_) {
        fixtures_.erase(id);
        if (focused_id_ == id) {
            focused_id_.clear();
        }
    }
    selected_.clear();
    return {true, removed, {}};
}

} // namespace lumen::fixinter
