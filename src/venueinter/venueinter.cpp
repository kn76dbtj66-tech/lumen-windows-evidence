#include "lumen/venueinter/venueinter.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>

namespace lumen::venueinter {
namespace {

bool valid_kind(ObjectKind kind) {
    switch (kind) {
    case ObjectKind::fixture:
    case ObjectKind::group:
    case ObjectKind::prop:
    case ObjectKind::camera:
    case ObjectKind::other:
        return true;
    }
    return false;
}

std::string kind_name(ObjectKind kind) {
    switch (kind) {
    case ObjectKind::fixture:
        return "fixture";
    case ObjectKind::group:
        return "group";
    case ObjectKind::prop:
        return "prop";
    case ObjectKind::camera:
        return "camera";
    case ObjectKind::other:
        return "other";
    }
    return "other";
}

bool finite_vec(Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
           std::isfinite(value.z);
}

char ascii_lower(char value) {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value + ('a' - 'A'));
    }
    return value;
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char byte : value) {
        result.push_back(ascii_lower(static_cast<char>(byte)));
    }
    return result;
}

bool equal_ascii_case_insensitive(
    std::string_view left, std::string_view right) {
    return lower_ascii(left) == lower_ascii(right);
}

bool contains_ascii_case_insensitive(
    std::string_view value, std::string_view query) {
    return lower_ascii(value).find(lower_ascii(query)) != std::string::npos;
}

std::vector<std::string> sorted_unique(
    const std::vector<std::string>& values) {
    auto result = values;
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

bool valid_filter(const Filter& filter) {
    if (filter.kind && !valid_kind(*filter.kind)) {
        return false;
    }
    return std::all_of(
        filter.tags_all.begin(), filter.tags_all.end(),
        [](const std::string& tag) { return !tag.empty(); });
}

Filter canonical_filter(Filter filter) {
    filter.tags_all = sorted_unique(filter.tags_all);
    return filter;
}

bool object_matches(const VenueObject& object, const Filter& filter) {
    if (filter.kind && object.kind != *filter.kind) {
        return false;
    }
    if (filter.visible && object.visible != *filter.visible) {
        return false;
    }
    if (filter.locked && object.locked != *filter.locked) {
        return false;
    }

    if (!filter.text.empty()) {
        bool text_match =
            contains_ascii_case_insensitive(object.id, filter.text) ||
            contains_ascii_case_insensitive(object.label, filter.text) ||
            contains_ascii_case_insensitive(kind_name(object.kind), filter.text);
        for (const auto& tag : object.tags) {
            text_match = text_match ||
                contains_ascii_case_insensitive(tag, filter.text);
        }
        if (!text_match) {
            return false;
        }
    }

    for (const auto& wanted : filter.tags_all) {
        const bool found = std::any_of(
            object.tags.begin(), object.tags.end(),
            [&wanted](const std::string& tag) {
                return equal_ascii_case_insensitive(tag, wanted);
            });
        if (!found) {
            return false;
        }
    }
    return true;
}

std::vector<std::string> canonical_targets(
    const std::vector<std::string>& ids) {
    return sorted_unique(ids);
}

std::string hex_encode(std::string_view value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (const unsigned char byte : value) {
        result.push_back(digits[byte >> 4U]);
        result.push_back(digits[byte & 0x0fU]);
    }
    return result;
}

int hex_digit(char value) {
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

bool hex_decode(std::string_view encoded, std::string& value) {
    if (encoded.size() % 2 != 0) {
        return false;
    }
    value.clear();
    value.reserve(encoded.size() / 2);
    for (std::size_t index = 0; index < encoded.size(); index += 2) {
        const int high = hex_digit(encoded[index]);
        const int low = hex_digit(encoded[index + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        value.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

std::string encode_list(const std::vector<std::string>& values) {
    std::string result;
    bool first = true;
    for (const auto& value : sorted_unique(values)) {
        if (!first) {
            result.push_back(',');
        }
        first = false;
        result += hex_encode(value);
    }
    return result;
}

bool decode_list(
    std::string_view encoded, std::vector<std::string>& values) {
    values.clear();
    if (encoded.empty()) {
        return true;
    }

    while (true) {
        const auto comma = encoded.find(',');
        const auto part = encoded.substr(0, comma);
        std::string value;
        if (part.empty() || !hex_decode(part, value) || value.empty()) {
            return false;
        }
        values.push_back(std::move(value));
        if (comma == std::string_view::npos) {
            break;
        }
        encoded.remove_prefix(comma + 1);
    }
    values = sorted_unique(values);
    return true;
}

std::string kind_token(const std::optional<ObjectKind>& kind) {
    return kind ? kind_name(*kind) : "none";
}

std::optional<ObjectKind> parse_kind(std::string_view token) {
    if (token == "none") {
        return std::nullopt;
    }
    if (token == "fixture") {
        return ObjectKind::fixture;
    }
    if (token == "group") {
        return ObjectKind::group;
    }
    if (token == "prop") {
        return ObjectKind::prop;
    }
    if (token == "camera") {
        return ObjectKind::camera;
    }
    if (token == "other") {
        return ObjectKind::other;
    }
    return std::nullopt;
}

std::string optional_bool_token(const std::optional<bool>& value) {
    if (!value) {
        return "*";
    }
    return *value ? "1" : "0";
}

bool parse_optional_bool(
    std::string_view token, std::optional<bool>& value) {
    if (token == "*") {
        value.reset();
        return true;
    }
    if (token == "0") {
        value = false;
        return true;
    }
    if (token == "1") {
        value = true;
        return true;
    }
    return false;
}

std::optional<std::string_view> field_value(
    std::string_view line, std::string_view key) {
    if (!line.starts_with(key)) {
        return std::nullopt;
    }
    return line.substr(key.size());
}

} // namespace

bool InteractionRegistry::upsert(VenueObject object) {
    if (object.id.empty() || !valid_kind(object.kind) ||
        !finite_vec(object.position)) {
        return false;
    }
    if (std::any_of(
            object.tags.begin(), object.tags.end(),
            [](const std::string& tag) { return tag.empty(); })) {
        return false;
    }
    object.tags = sorted_unique(object.tags);
    objects_.insert_or_assign(object.id, std::move(object));
    return true;
}

bool InteractionRegistry::erase(std::string_view id) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) {
        return false;
    }
    selected_.erase(found->first);
    objects_.erase(found);
    return true;
}

const VenueObject* InteractionRegistry::find(std::string_view id) const {
    const auto found = objects_.find(id);
    return found == objects_.end() ? nullptr : &found->second;
}

std::size_t InteractionRegistry::size() const noexcept {
    return objects_.size();
}

bool InteractionRegistry::select(
    std::string_view id, SelectionMode mode) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) {
        return false;
    }

    switch (mode) {
    case SelectionMode::replace:
        selected_.clear();
        selected_.insert(found->first);
        return true;
    case SelectionMode::add:
        selected_.insert(found->first);
        return true;
    case SelectionMode::toggle:
        if (selected_.contains(found->first)) {
            selected_.erase(found->first);
        } else {
            selected_.insert(found->first);
        }
        return true;
    case SelectionMode::remove:
        selected_.erase(found->first);
        return true;
    }
    return false;
}

void InteractionRegistry::clear_selection() noexcept {
    selected_.clear();
}

std::vector<std::string> InteractionRegistry::selected_ids() const {
    return {selected_.begin(), selected_.end()};
}

std::size_t InteractionRegistry::select_matching(
    const Filter& filter, bool additive) {
    if (!valid_filter(filter)) {
        return selected_.size();
    }
    if (!additive) {
        selected_.clear();
    }
    for (const auto& [id, object] : objects_) {
        if (object_matches(object, filter)) {
            selected_.insert(id);
        }
    }
    return selected_.size();
}

bool InteractionRegistry::set_filter(Filter filter) {
    if (!valid_filter(filter)) {
        return false;
    }
    active_filter_ = canonical_filter(std::move(filter));
    return true;
}

const Filter& InteractionRegistry::active_filter() const noexcept {
    return active_filter_;
}

std::vector<std::string> InteractionRegistry::search() const {
    return search(active_filter_);
}

std::vector<std::string> InteractionRegistry::search(
    const Filter& filter) const {
    std::vector<std::string> result;
    if (!valid_filter(filter)) {
        return result;
    }
    for (const auto& [id, object] : objects_) {
        if (object_matches(object, filter)) {
            result.push_back(id);
        }
    }
    return result;
}

BatchResult InteractionRegistry::batch_set_visible(
    const std::vector<std::string>& ids, bool visible) {
    BatchResult result;
    for (const auto& id : canonical_targets(ids)) {
        const auto found = objects_.find(id);
        if (found == objects_.end() || found->second.locked) {
            ++result.skipped;
            continue;
        }
        if (found->second.visible != visible) {
            found->second.visible = visible;
            ++result.changed;
        }
    }
    return result;
}

BatchResult InteractionRegistry::batch_set_locked(
    const std::vector<std::string>& ids, bool locked) {
    BatchResult result;
    for (const auto& id : canonical_targets(ids)) {
        const auto found = objects_.find(id);
        if (found == objects_.end()) {
            ++result.skipped;
            continue;
        }
        if (found->second.locked != locked) {
            found->second.locked = locked;
            ++result.changed;
        }
    }
    return result;
}

BatchResult InteractionRegistry::batch_translate(
    const std::vector<std::string>& ids, Vec3 delta) {
    BatchResult result;
    const auto targets = canonical_targets(ids);
    if (!finite_vec(delta)) {
        result.skipped = targets.size();
        return result;
    }

    for (const auto& id : targets) {
        const auto found = objects_.find(id);
        if (found == objects_.end() || found->second.locked) {
            ++result.skipped;
            continue;
        }

        const Vec3 next{
            found->second.position.x + delta.x,
            found->second.position.y + delta.y,
            found->second.position.z + delta.z
        };
        if (!finite_vec(next)) {
            ++result.skipped;
            continue;
        }
        found->second.position = next;
        ++result.changed;
    }
    return result;
}

BatchResult InteractionRegistry::batch_selected_set_visible(bool visible) {
    return batch_set_visible(selected_ids(), visible);
}

BatchResult InteractionRegistry::batch_selected_set_locked(bool locked) {
    return batch_set_locked(selected_ids(), locked);
}

BatchResult InteractionRegistry::batch_selected_translate(Vec3 delta) {
    return batch_translate(selected_ids(), delta);
}

std::optional<AccessibleObject> InteractionRegistry::accessible_info(
    std::string_view id) const {
    const auto* object = find(id);
    if (object == nullptr) {
        return std::nullopt;
    }

    const bool is_selected = selected_.contains(object->id);
    AccessibleObject result;
    result.id = object->id;
    result.name = object->label.empty() ? object->id : object->label;
    result.role = kind_name(object->kind);
    result.description = result.name + ", " + result.role + ", " +
        (object->visible ? "visible" : "hidden") + ", " +
        (object->locked ? "locked" : "unlocked") + ", " +
        (is_selected ? "selected" : "not selected");
    result.actions = {
        {"select", is_selected ? "Deselect" : "Select", "Space", true},
        {"toggle_visibility", object->visible ? "Hide" : "Show", "V",
         !object->locked},
        {"toggle_lock", object->locked ? "Unlock" : "Lock", "L", true}
    };
    return result;
}

bool InteractionRegistry::perform_accessible_action(
    std::string_view id, std::string_view action_id) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) {
        return false;
    }

    if (action_id == "select") {
        return select(id, SelectionMode::toggle);
    }
    if (action_id == "toggle_visibility") {
        if (found->second.locked) {
            return false;
        }
        found->second.visible = !found->second.visible;
        return true;
    }
    if (action_id == "toggle_lock") {
        found->second.locked = !found->second.locked;
        return true;
    }
    return false;
}

InteractionProfile InteractionRegistry::profile(std::string name) const {
    return {std::move(name), active_filter_, selected_ids()};
}

bool InteractionRegistry::apply_profile(const InteractionProfile& profile) {
    if (profile.name.empty() || !valid_filter(profile.filter)) {
        return false;
    }
    for (const auto& id : profile.selected_ids) {
        if (id.empty() || !objects_.contains(id)) {
            return false;
        }
    }

    auto next_selection = sorted_unique(profile.selected_ids);
    auto next_filter = canonical_filter(profile.filter);
    selected_.clear();
    selected_.insert(next_selection.begin(), next_selection.end());
    active_filter_ = std::move(next_filter);
    return true;
}

std::optional<std::string> encode_profile(
    const InteractionProfile& profile) {
    if (profile.name.empty() || !valid_filter(profile.filter) ||
        std::any_of(
            profile.selected_ids.begin(), profile.selected_ids.end(),
            [](const std::string& id) { return id.empty(); })) {
        return std::nullopt;
    }

    std::string result = "LVI1\n";
    result += "name=" + hex_encode(profile.name) + "\n";
    result += "text=" + hex_encode(profile.filter.text) + "\n";
    result += "kind=" + kind_token(profile.filter.kind) + "\n";
    result += "visible=" + optional_bool_token(profile.filter.visible) + "\n";
    result += "locked=" + optional_bool_token(profile.filter.locked) + "\n";
    result += "tags=" + encode_list(profile.filter.tags_all) + "\n";
    result += "selected=" + encode_list(profile.selected_ids) + "\n";
    return result;
}

std::optional<InteractionProfile> decode_profile(std::string_view encoded) {
    if (encoded.empty()) {
        return std::nullopt;
    }
    if (encoded.back() == '\n') {
        encoded.remove_suffix(1);
    }

    std::array<std::string_view, 8> lines{};
    std::size_t line_count = 0;
    while (true) {
        if (line_count == lines.size()) {
            return std::nullopt;
        }
        const auto newline = encoded.find('\n');
        lines[line_count++] = encoded.substr(0, newline);
        if (newline == std::string_view::npos) {
            break;
        }
        encoded.remove_prefix(newline + 1);
    }
    if (line_count != lines.size() || lines[0] != "LVI1") {
        return std::nullopt;
    }

    const auto name_field = field_value(lines[1], "name=");
    const auto text_field = field_value(lines[2], "text=");
    const auto kind_field = field_value(lines[3], "kind=");
    const auto visible_field = field_value(lines[4], "visible=");
    const auto locked_field = field_value(lines[5], "locked=");
    const auto tags_field = field_value(lines[6], "tags=");
    const auto selected_field = field_value(lines[7], "selected=");
    if (!name_field || !text_field || !kind_field || !visible_field ||
        !locked_field || !tags_field || !selected_field) {
        return std::nullopt;
    }

    InteractionProfile result;
    if (!hex_decode(*name_field, result.name) || result.name.empty() ||
        !hex_decode(*text_field, result.filter.text)) {
        return std::nullopt;
    }

    if (*kind_field != "none") {
        const auto kind = parse_kind(*kind_field);
        if (!kind) {
            return std::nullopt;
        }
        result.filter.kind = *kind;
    }

    if (!parse_optional_bool(*visible_field, result.filter.visible) ||
        !parse_optional_bool(*locked_field, result.filter.locked) ||
        !decode_list(*tags_field, result.filter.tags_all) ||
        !decode_list(*selected_field, result.selected_ids)) {
        return std::nullopt;
    }
    result.filter = canonical_filter(std::move(result.filter));
    return result;
}

} // namespace lumen::venueinter
