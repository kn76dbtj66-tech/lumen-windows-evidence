#include "lumen/progdata/progdata.hpp"

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace lumen::progdata {
namespace {

Status failure(std::string message) {
    return {false, std::move(message)};
}

std::string folded(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const unsigned char ch : text) {
        result.push_back(ch >= 'A' && ch <= 'Z'
            ? static_cast<char>(ch - 'A' + 'a')
            : static_cast<char>(ch));
    }
    return result;
}

template <typename Item>
bool matches(const Item& item, const SearchFilter& filter, std::string_view query) {
    const auto id = folded(item.id);
    const auto name = folded(item.name);
    if (!query.empty() && id.find(query) == std::string::npos &&
        name.find(query) == std::string::npos) {
        return false;
    }
    if (filter.fixture &&
        !std::binary_search(item.fixtures.begin(), item.fixtures.end(), *filter.fixture)) {
        return false;
    }
    if (filter.min_fixtures && item.fixtures.size() < *filter.min_fixtures) {
        return false;
    }
    if (filter.max_fixtures && item.fixtures.size() > *filter.max_fixtures) {
        return false;
    }
    return true;
}

template <typename Item>
int compare_primary(const Item& left, const Item& right, SortField field) {
    if (field == SortField::fixture_count) {
        if (left.fixtures.size() < right.fixtures.size()) return -1;
        if (left.fixtures.size() > right.fixtures.size()) return 1;
        return 0;
    }
    if (field == SortField::name) {
        const auto lhs = folded(left.name);
        const auto rhs = folded(right.name);
        if (lhs < rhs) return -1;
        if (lhs > rhs) return 1;
        return 0;
    }
    if (left.id < right.id) return -1;
    if (left.id > right.id) return 1;
    return 0;
}

template <typename Map, typename Item>
std::vector<Item> search_items(
    const Map& source,
    const SearchFilter& filter,
    SortField field,
    SortDirection direction) {
    std::vector<Item> result;
    if (filter.min_fixtures && filter.max_fixtures &&
        *filter.min_fixtures > *filter.max_fixtures) {
        return result;
    }

    const auto query = folded(filter.text);
    for (const auto& [id, item] : source) {
        (void)id;
        if (matches(item, filter, query)) result.push_back(item);
    }

    std::sort(result.begin(), result.end(), [field, direction](const Item& left, const Item& right) {
        const int order = compare_primary(left, right, field);
        if (order == 0) return left.id < right.id;
        return direction == SortDirection::ascending ? order < 0 : order > 0;
    });
    return result;
}

std::string hex_encode(std::string_view value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (const unsigned char ch : value) {
        result.push_back(digits[ch >> 4]);
        result.push_back(digits[ch & 0x0f]);
    }
    return result;
}

int hex_digit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

bool hex_decode(std::string_view value, std::string& result) {
    if (value.size() % 2 != 0) return false;
    result.clear();
    result.reserve(value.size() / 2);
    for (std::size_t i = 0; i < value.size(); i += 2) {
        const int high = hex_digit(value[i]);
        const int low = hex_digit(value[i + 1]);
        if (high < 0 || low < 0) return false;
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

std::string encode_fixtures(const std::vector<FixtureId>& fixtures) {
    std::string result;
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        if (i != 0) result.push_back(',');
        result += std::to_string(fixtures[i]);
    }
    return result;
}

bool parse_integer(std::string_view text, FixtureId& value) {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

bool parse_integer(std::string_view text, std::int32_t& value) {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

bool parse_fixtures(std::string_view text, std::vector<FixtureId>& result) {
    result.clear();
    if (text.empty()) return true;

    std::size_t start = 0;
    while (start < text.size()) {
        const auto comma = text.find(',', start);
        const auto end = comma == std::string_view::npos ? text.size() : comma;
        FixtureId fixture{};
        if (!parse_integer(text.substr(start, end - start), fixture)) return false;
        result.push_back(fixture);
        if (comma == std::string_view::npos) break;
        start = comma + 1;
        if (start == text.size()) return false;
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return true;
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const auto tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

void write_row(std::string& output, std::initializer_list<std::string> fields) {
    bool first = true;
    for (const auto& field : fields) {
        if (!first) output.push_back('\t');
        output += field;
        first = false;
    }
    output.push_back('\n');
}

bool valid_profile(const Profile& profile, std::string& error) {
    if (profile.name.empty()) {
        error = "profile name is empty";
        return false;
    }
    for (const auto& [id, item] : profile.templates) {
        if (id.empty() || item.id != id || item.name.empty()) {
            error = "invalid template identity or name";
            return false;
        }
        for (const auto& [attribute, value] : item.values) {
            (void)value;
            if (attribute.empty()) {
                error = "template attribute is empty";
                return false;
            }
        }
    }
    for (const auto& [key, value] : profile.programmer) {
        (void)value;
        if (key.second.empty()) {
            error = "programmer attribute is empty";
            return false;
        }
    }
    return true;
}

struct PendingAttribute {
    std::string template_id;
    std::string attribute;
    std::int32_t value{};
};

DecodeResult decode_error(std::string message) {
    return {false, Profile{}, std::move(message)};
}

} // namespace

Status Registry::register_group(Group group) {
    if (group.id.empty() || group.name.empty()) return failure("group id and name are required");
    std::sort(group.fixtures.begin(), group.fixtures.end());
    group.fixtures.erase(std::unique(group.fixtures.begin(), group.fixtures.end()),
                         group.fixtures.end());
    const auto [it, inserted] = groups_.emplace(group.id, std::move(group));
    (void)it;
    return inserted ? Status{true, {}} : failure("group id already exists");
}

Status Registry::register_selection(Selection selection) {
    if (selection.id.empty() || selection.name.empty()) {
        return failure("selection id and name are required");
    }
    std::sort(selection.fixtures.begin(), selection.fixtures.end());
    selection.fixtures.erase(
        std::unique(selection.fixtures.begin(), selection.fixtures.end()),
        selection.fixtures.end());
    const auto [it, inserted] = selections_.emplace(selection.id, std::move(selection));
    (void)it;
    return inserted ? Status{true, {}} : failure("selection id already exists");
}

bool Registry::erase_group(std::string_view id) {
    return groups_.erase(std::string(id)) != 0;
}

bool Registry::erase_selection(std::string_view id) {
    return selections_.erase(std::string(id)) != 0;
}

const Group* Registry::find_group(std::string_view id) const {
    const auto found = groups_.find(id);
    return found == groups_.end() ? nullptr : &found->second;
}

const Selection* Registry::find_selection(std::string_view id) const {
    const auto found = selections_.find(id);
    return found == selections_.end() ? nullptr : &found->second;
}

const Registry::GroupMap& Registry::groups() const noexcept {
    return groups_;
}

const Registry::SelectionMap& Registry::selections() const noexcept {
    return selections_;
}

std::vector<Group> Registry::search_groups(
    const SearchFilter& filter, SortField sort, SortDirection direction) const {
    return search_items<GroupMap, Group>(groups_, filter, sort, direction);
}

std::vector<Selection> Registry::search_selections(
    const SearchFilter& filter, SortField sort, SortDirection direction) const {
    return search_items<SelectionMap, Selection>(selections_, filter, sort, direction);
}

Status register_template(Profile& profile, Preset item) {
    if (item.id.empty() || item.name.empty()) return failure("template id and name are required");
    for (const auto& [attribute, value] : item.values) {
        (void)value;
        if (attribute.empty()) return failure("template attribute is empty");
    }
    const auto [it, inserted] = profile.templates.emplace(item.id, std::move(item));
    (void)it;
    return inserted ? Status{true, {}} : failure("template id already exists");
}

bool erase_template(Profile& profile, std::string_view id) {
    return profile.templates.erase(std::string(id)) != 0;
}

const Preset* find_template(const Profile& profile, std::string_view id) {
    const auto found = profile.templates.find(id);
    return found == profile.templates.end() ? nullptr : &found->second;
}

Status set_programmer_value(
    Profile& profile, FixtureId fixture, std::string attribute, std::int32_t value) {
    if (attribute.empty()) return failure("programmer attribute is empty");
    profile.programmer[{fixture, std::move(attribute)}] = value;
    return {true, {}};
}

Status apply_template(
    Profile& profile, std::string_view template_id, const std::vector<FixtureId>& fixtures) {
    const auto* item = find_template(profile, template_id);
    if (item == nullptr) return failure("template does not exist");

    std::vector<FixtureId> unique_fixtures = fixtures;
    std::sort(unique_fixtures.begin(), unique_fixtures.end());
    unique_fixtures.erase(
        std::unique(unique_fixtures.begin(), unique_fixtures.end()),
        unique_fixtures.end());

    for (const auto fixture : unique_fixtures) {
        for (const auto& [attribute, value] : item->values) {
            profile.programmer[{fixture, attribute}] = value;
        }
    }
    return {true, {}};
}

void clear_programmer(Profile& profile) {
    profile.programmer.clear();
}

EncodedProfile encode_profile(const Profile& profile) {
    std::string error;
    if (!valid_profile(profile, error)) return {false, {}, std::move(error)};

    std::string output{"LUMEN-PROGDATA\t1\n"};
    write_row(output, {"P", hex_encode(profile.name)});

    for (const auto& [id, group] : profile.registry.groups()) {
        write_row(output, {"G", hex_encode(id), hex_encode(group.name),
                           encode_fixtures(group.fixtures)});
    }
    for (const auto& [id, selection] : profile.registry.selections()) {
        write_row(output, {"S", hex_encode(id), hex_encode(selection.name),
                           encode_fixtures(selection.fixtures)});
    }
    for (const auto& [id, item] : profile.templates) {
        write_row(output, {"T", hex_encode(id), hex_encode(item.name)});
        for (const auto& [attribute, value] : item.values) {
            write_row(output, {"A", hex_encode(id), hex_encode(attribute),
                               std::to_string(value)});
        }
    }
    for (const auto& [key, value] : profile.programmer) {
        write_row(output, {"V", std::to_string(key.first), hex_encode(key.second),
                           std::to_string(value)});
    }
    return {true, std::move(output), {}};
}

DecodeResult decode_profile(std::string_view data) {
    constexpr std::string_view header = "LUMEN-PROGDATA\t1\n";
    if (!data.starts_with(header)) return decode_error("unsupported or missing profile header");
    if (data.empty() || data.back() != '\n') return decode_error("profile data is truncated");
    if (data.find('\r') != std::string_view::npos) {
        return decode_error("carriage returns are not valid in profile data");
    }

    Profile profile;
    bool found_profile = false;
    std::vector<PendingAttribute> pending_attributes;
    std::size_t position = header.size();

    while (position < data.size()) {
        const auto newline = data.find('\n', position);
        if (newline == std::string_view::npos) return decode_error("profile data is truncated");
        const auto line = data.substr(position, newline - position);
        position = newline + 1;
        if (line.empty()) return decode_error("empty profile record");

        const auto fields = split_fields(line);
        std::string first;
        std::string second;
        std::string third;
        if (!hex_decode(fields.size() > 1 ? fields[1] : std::string_view{}, first)) {
            if (fields[0] == "P" || fields[0] == "G" || fields[0] == "S" ||
                fields[0] == "T" || fields[0] == "A") {
                return decode_error("invalid hexadecimal field");
            }
        }

        if (fields[0] == "P") {
            if (fields.size() != 2 || found_profile || first.empty()) {
                return decode_error("invalid or duplicate profile record");
            }
            profile.name = std::move(first);
            found_profile = true;
        } else if (fields[0] == "G" || fields[0] == "S") {
            if (fields.size() != 4 ||
                !hex_decode(fields[1], first) ||
                !hex_decode(fields[2], second)) {
                return decode_error("invalid group or selection record");
            }
            std::vector<FixtureId> fixtures;
            if (!parse_fixtures(fields[3], fixtures)) {
                return decode_error("invalid fixture list");
            }
            if (fields[0] == "G") {
                const auto status = profile.registry.register_group(
                    Group{std::move(first), std::move(second), std::move(fixtures)});
                if (!status.ok) return decode_error(status.error);
            } else {
                const auto status = profile.registry.register_selection(
                    Selection{std::move(first), std::move(second), std::move(fixtures)});
                if (!status.ok) return decode_error(status.error);
            }
        } else if (fields[0] == "T") {
            if (fields.size() != 3 ||
                !hex_decode(fields[1], first) ||
                !hex_decode(fields[2], second) ||
                first.empty() || second.empty()) {
                return decode_error("invalid template record");
            }
            const auto status = register_template(
                profile, Preset{std::move(first), std::move(second), {}});
            if (!status.ok) return decode_error(status.error);
        } else if (fields[0] == "A") {
            if (fields.size() != 4 ||
                !hex_decode(fields[1], first) ||
                !hex_decode(fields[2], second) ||
                first.empty() || second.empty()) {
                return decode_error("invalid template attribute record");
            }
            std::int32_t value{};
            if (!parse_integer(fields[3], value)) {
                return decode_error("invalid template value");
            }
            pending_attributes.push_back(
                PendingAttribute{std::move(first), std::move(second), value});
        } else if (fields[0] == "V") {
            if (fields.size() != 4) return decode_error("invalid programmer record");
            FixtureId fixture{};
            std::int32_t value{};
            if (!parse_integer(fields[1], fixture) ||
                !hex_decode(fields[2], second) || second.empty() ||
                !parse_integer(fields[3], value)) {
                return decode_error("invalid programmer value");
            }
            const auto key = std::make_pair(fixture, std::move(second));
            if (!profile.programmer.emplace(key, value).second) {
                return decode_error("duplicate programmer value");
            }
        } else {
            return decode_error("unknown profile record");
        }
    }

    if (!found_profile) return decode_error("profile record is missing");
    for (const auto& pending : pending_attributes) {
        auto item = profile.templates.find(pending.template_id);
        if (item == profile.templates.end()) {
            return decode_error("template attribute references an unknown template");
        }
        if (!item->second.values.emplace(pending.attribute, pending.value).second) {
            return decode_error("duplicate template attribute");
        }
    }
    return {true, std::move(profile), {}};
}

} // namespace lumen::progdata
