#include "lumen/playdata/playdata.hpp"

#include <algorithm>
#include <charconv>
#include <system_error>
#include <utility>

namespace lumen::playdata {
namespace {

constexpr std::size_t kMaxItems = 100000;

template <typename T>
Result<T> failure(std::string message) {
    return {std::nullopt, std::move(message)};
}

template <typename T>
Result<T> success(T value) {
    return {std::optional<T>{std::move(value)}, {}};
}

bool valid_fields(const Fields& fields) {
    return std::all_of(fields.begin(), fields.end(), [](const auto& entry) {
        return !entry.first.empty();
    });
}

bool valid_executor(const Executor& executor) {
    return !executor.id.empty() && !executor.name.empty() &&
           valid_fields(executor.values);
}

bool valid_preset(const Preset& preset) {
    return !preset.id.empty() && !preset.name.empty() &&
           valid_fields(preset.values);
}

char fold_ascii(char value) {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

bool contains_case_insensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > haystack.size()) {
        return false;
    }
    for (std::size_t start = 0; start <= haystack.size() - needle.size(); ++start) {
        std::size_t offset = 0;
        while (offset < needle.size() &&
               fold_ascii(haystack[start + offset]) == fold_ascii(needle[offset])) {
            ++offset;
        }
        if (offset == needle.size()) {
            return true;
        }
    }
    return false;
}

bool matches_text(const Executor& executor, std::string_view text) {
    if (contains_case_insensitive(executor.id, text) ||
        contains_case_insensitive(executor.name, text) ||
        contains_case_insensitive(executor.profile_id, text) ||
        contains_case_insensitive(executor.preset_id, text)) {
        return true;
    }
    for (const auto& [key, value] : executor.values) {
        if (contains_case_insensitive(key, text) ||
            contains_case_insensitive(value, text)) {
            return true;
        }
    }
    return false;
}

bool matches_text(const Preset& preset, std::string_view text) {
    if (contains_case_insensitive(preset.id, text) ||
        contains_case_insensitive(preset.name, text) ||
        contains_case_insensitive(preset.profile_id, text)) {
        return true;
    }
    for (const auto& [key, value] : preset.values) {
        if (contains_case_insensitive(key, text) ||
            contains_case_insensitive(value, text)) {
            return true;
        }
    }
    return false;
}

int compare_text(std::string_view left, std::string_view right) {
    const int result = left.compare(right);
    return result < 0 ? -1 : (result > 0 ? 1 : 0);
}

bool is_unescaped(unsigned char value) {
    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z') ||
           (value >= '0' && value <= '9') ||
           value == '-' || value == '_' || value == '.' || value == '~';
}

std::string percent_encode(std::string_view input) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string output;
    for (char raw : input) {
        const auto value = static_cast<unsigned char>(raw);
        if (is_unescaped(value)) {
            output.push_back(static_cast<char>(value));
        } else {
            output.push_back('%');
            output.push_back(hex[value >> 4U]);
            output.push_back(hex[value & 0x0FU]);
        }
    }
    return output;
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

bool percent_decode(std::string_view input, std::string& output) {
    output.clear();
    for (std::size_t index = 0; index < input.size(); ++index) {
        const auto value = static_cast<unsigned char>(input[index]);
        if (value != '%') {
            if (!is_unescaped(value)) {
                return false;
            }
            output.push_back(static_cast<char>(value));
            continue;
        }
        if (index + 2 >= input.size()) {
            return false;
        }
        const int high = hex_value(input[index + 1]);
        const int low = hex_value(input[index + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        output.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    return true;
}

void append_line(std::string& output, std::string_view line) {
    output.append(line);
    output.push_back('\n');
}

void append_encoded_line(std::string& output, std::string_view line) {
    append_line(output, percent_encode(line));
}

void append_fields(std::string& output, const Fields& fields) {
    for (const auto& [key, value] : fields) {
        output.append(percent_encode(key));
        output.push_back('=');
        output.append(percent_encode(value));
        output.push_back('\n');
    }
}

bool next_line(std::string_view input, std::size_t& position, std::string_view& line) {
    if (position >= input.size()) {
        return false;
    }
    const std::size_t end = input.find('\n', position);
    if (end == std::string_view::npos) {
        return false;
    }
    line = input.substr(position, end - position);
    position = end + 1;
    return true;
}

bool read_literal(
    std::string_view input,
    std::size_t& position,
    std::string_view expected) {
    std::string_view line;
    return next_line(input, position, line) && line == expected;
}

bool read_encoded_line(
    std::string_view input,
    std::size_t& position,
    std::string& output) {
    std::string_view line;
    return next_line(input, position, line) && percent_decode(line, output);
}

bool parse_size(std::string_view input, std::size_t& result) {
    if (input.empty()) {
        return false;
    }
    const auto parsed = std::from_chars(
        input.data(), input.data() + input.size(), result);
    return parsed.ec == std::errc{} &&
           parsed.ptr == input.data() + input.size() &&
           result <= kMaxItems;
}

bool read_count_line(
    std::string_view input,
    std::size_t& position,
    std::string_view prefix,
    std::size_t& count) {
    std::string_view line;
    return next_line(input, position, line) &&
           line.starts_with(prefix) &&
           parse_size(line.substr(prefix.size()), count);
}

bool read_fields(
    std::string_view input,
    std::size_t& position,
    std::size_t count,
    Fields& fields) {
    for (std::size_t index = 0; index < count; ++index) {
        std::string_view line;
        if (!next_line(input, position, line)) {
            return false;
        }
        const std::size_t separator = line.find('=');
        if (separator == std::string_view::npos) {
            return false;
        }
        std::string key;
        std::string value;
        if (!percent_decode(line.substr(0, separator), key) ||
            !percent_decode(line.substr(separator + 1), value) ||
            key.empty() ||
            !fields.emplace(std::move(key), std::move(value)).second) {
            return false;
        }
    }
    return true;
}

void append_count(std::string& output, std::string_view prefix, std::size_t count) {
    output.append(prefix);
    output.append(std::to_string(count));
    output.push_back('\n');
}

} // namespace

Status Registry::upsert(Executor executor) {
    if (!valid_executor(executor)) {
        return {false, "executor requires a non-empty id, name, and field keys"};
    }
    items_.insert_or_assign(executor.id, std::move(executor));
    return {};
}

bool Registry::erase(std::string_view id) {
    return items_.erase(std::string(id)) != 0;
}

Executor* Registry::find(std::string_view id) {
    const auto found = items_.find(id);
    return found == items_.end() ? nullptr : &found->second;
}

const Executor* Registry::find(std::string_view id) const {
    const auto found = items_.find(id);
    return found == items_.end() ? nullptr : &found->second;
}

std::vector<Executor> Registry::all() const {
    std::vector<Executor> result;
    result.reserve(items_.size());
    for (const auto& [id, executor] : items_) {
        static_cast<void>(id);
        result.push_back(executor);
    }
    return result;
}

std::size_t Registry::size() const noexcept {
    return items_.size();
}

Status PresetLibrary::upsert(Preset preset) {
    if (!valid_preset(preset)) {
        return {false, "preset requires a non-empty id, name, and field keys"};
    }
    items_.insert_or_assign(preset.id, std::move(preset));
    return {};
}

bool PresetLibrary::erase(std::string_view id) {
    return items_.erase(std::string(id)) != 0;
}

Preset* PresetLibrary::find(std::string_view id) {
    const auto found = items_.find(id);
    return found == items_.end() ? nullptr : &found->second;
}

const Preset* PresetLibrary::find(std::string_view id) const {
    const auto found = items_.find(id);
    return found == items_.end() ? nullptr : &found->second;
}

std::vector<Preset> PresetLibrary::all() const {
    std::vector<Preset> result;
    result.reserve(items_.size());
    for (const auto& [id, preset] : items_) {
        static_cast<void>(id);
        result.push_back(preset);
    }
    return result;
}

std::size_t PresetLibrary::size() const noexcept {
    return items_.size();
}

std::vector<Executor> search_executors(
    const Registry& registry,
    const ExecutorQuery& query,
    ExecutorSort sort,
    bool ascending) {
    std::vector<Executor> result;
    for (const Executor& executor : registry.all()) {
        if (!query.profile_id.empty() && executor.profile_id != query.profile_id) {
            continue;
        }
        if (!query.preset_id.empty() && executor.preset_id != query.preset_id) {
            continue;
        }
        if (query.enabled && executor.enabled != *query.enabled) {
            continue;
        }
        if (!matches_text(executor, query.text)) {
            continue;
        }
        result.push_back(executor);
    }

    std::sort(result.begin(), result.end(), [sort, ascending](
        const Executor& left, const Executor& right) {
        int comparison = 0;
        switch (sort) {
        case ExecutorSort::Id:
            comparison = compare_text(left.id, right.id);
            break;
        case ExecutorSort::Name:
            comparison = compare_text(left.name, right.name);
            break;
        case ExecutorSort::Profile:
            comparison = compare_text(left.profile_id, right.profile_id);
            break;
        case ExecutorSort::Preset:
            comparison = compare_text(left.preset_id, right.preset_id);
            break;
        case ExecutorSort::Enabled:
            comparison = left.enabled == right.enabled
                ? 0
                : (left.enabled ? 1 : -1);
            break;
        }
        if (comparison != 0) {
            return ascending ? comparison < 0 : comparison > 0;
        }
        return left.id < right.id;
    });
    return result;
}

std::vector<Preset> search_presets(
    const PresetLibrary& library,
    const PresetQuery& query,
    PresetSort sort,
    bool ascending) {
    std::vector<Preset> result;
    for (const Preset& preset : library.all()) {
        if (!query.profile_id.empty() && preset.profile_id != query.profile_id) {
            continue;
        }
        if (!matches_text(preset, query.text)) {
            continue;
        }
        result.push_back(preset);
    }

    std::sort(result.begin(), result.end(), [sort, ascending](
        const Preset& left, const Preset& right) {
        int comparison = 0;
        switch (sort) {
        case PresetSort::Id:
            comparison = compare_text(left.id, right.id);
            break;
        case PresetSort::Name:
            comparison = compare_text(left.name, right.name);
            break;
        case PresetSort::Profile:
            comparison = compare_text(left.profile_id, right.profile_id);
            break;
        }
        if (comparison != 0) {
            return ascending ? comparison < 0 : comparison > 0;
        }
        return left.id < right.id;
    });
    return result;
}

Status apply_preset(Executor& executor, const Preset& preset) {
    if (!valid_executor(executor)) {
        return {false, "executor is invalid"};
    }
    if (!valid_preset(preset)) {
        return {false, "preset is invalid"};
    }

    Executor updated = executor;
    updated.profile_id = preset.profile_id;
    updated.preset_id = preset.id;
    for (const auto& [key, value] : preset.values) {
        updated.values.insert_or_assign(key, value);
    }
    executor = std::move(updated);
    return {};
}

Preset capture_preset(std::string id, std::string name, const Executor& executor) {
    return {std::move(id), std::move(name), executor.profile_id, executor.values};
}

Result<std::string> encode_surface(const Surface& surface) {
    const auto executors = surface.executors.all();
    const auto presets = surface.presets.all();
    for (const Executor& executor : executors) {
        if (!valid_executor(executor)) {
            return failure<std::string>("surface contains an invalid executor");
        }
    }
    for (const Preset& preset : presets) {
        if (!valid_preset(preset)) {
            return failure<std::string>("surface contains an invalid preset");
        }
    }

    std::string output;
    append_line(output, "LUMEN_SURFACE 1");
    append_count(output, "EXECUTORS ", executors.size());
    for (const Executor& executor : executors) {
        append_line(output, "EXECUTOR");
        append_encoded_line(output, executor.id);
        append_encoded_line(output, executor.name);
        append_encoded_line(output, executor.profile_id);
        append_encoded_line(output, executor.preset_id);
        append_line(output, executor.enabled ? "1" : "0");
        append_count(output, "FIELDS ", executor.values.size());
        append_fields(output, executor.values);
    }

    append_count(output, "PRESETS ", presets.size());
    for (const Preset& preset : presets) {
        append_line(output, "PRESET");
        append_encoded_line(output, preset.id);
        append_encoded_line(output, preset.name);
        append_encoded_line(output, preset.profile_id);
        append_count(output, "FIELDS ", preset.values.size());
        append_fields(output, preset.values);
    }
    return success(std::move(output));
}

Result<Surface> decode_surface(std::string_view encoded) {
    std::size_t position = 0;
    std::size_t count = 0;
    if (!read_literal(encoded, position, "LUMEN_SURFACE 1") ||
        !read_count_line(encoded, position, "EXECUTORS ", count)) {
        return failure<Surface>("invalid surface header");
    }

    Surface surface;
    for (std::size_t index = 0; index < count; ++index) {
        Executor executor;
        std::string_view enabled;
        std::size_t field_count = 0;
        if (!read_literal(encoded, position, "EXECUTOR") ||
            !read_encoded_line(encoded, position, executor.id) ||
            !read_encoded_line(encoded, position, executor.name) ||
            !read_encoded_line(encoded, position, executor.profile_id) ||
            !read_encoded_line(encoded, position, executor.preset_id) ||
            !next_line(encoded, position, enabled)) {
            return failure<Surface>("invalid executor record");
        }
        // The enabled token is parsed separately to keep the serialized form strict.
        if (enabled != "0" && enabled != "1") {
            return failure<Surface>("invalid executor enabled flag");
        }
        executor.enabled = enabled == "1";
        if (!read_count_line(encoded, position, "FIELDS ", field_count) ||
            !read_fields(encoded, position, field_count, executor.values)) {
            return failure<Surface>("invalid executor fields");
        }
        if (surface.executors.find(executor.id) != nullptr) {
            return failure<Surface>("duplicate executor id");
        }
        const Status inserted = surface.executors.upsert(std::move(executor));
        if (!inserted) {
            return failure<Surface>(inserted.error);
        }
    }

    if (!read_count_line(encoded, position, "PRESETS ", count)) {
        return failure<Surface>("invalid preset section");
    }
    for (std::size_t index = 0; index < count; ++index) {
        Preset preset;
        std::size_t field_count = 0;
        if (!read_literal(encoded, position, "PRESET") ||
            !read_encoded_line(encoded, position, preset.id) ||
            !read_encoded_line(encoded, position, preset.name) ||
            !read_encoded_line(encoded, position, preset.profile_id) ||
            !read_count_line(encoded, position, "FIELDS ", field_count) ||
            !read_fields(encoded, position, field_count, preset.values)) {
            return failure<Surface>("invalid preset record");
        }
        if (surface.presets.find(preset.id) != nullptr) {
            return failure<Surface>("duplicate preset id");
        }
        const Status inserted = surface.presets.upsert(std::move(preset));
        if (!inserted) {
            return failure<Surface>(inserted.error);
        }
    }

    if (position != encoded.size()) {
        return failure<Surface>("trailing data after surface");
    }
    return success(std::move(surface));
}

Result<std::string> encode_profile(const Profile& profile) {
    if (profile.id.empty() || !valid_fields(profile.values)) {
        return failure<std::string>("profile requires a non-empty id and field keys");
    }
    std::string output;
    append_line(output, "LUMEN_PROFILE 1");
    append_encoded_line(output, profile.id);
    append_count(output, "FIELDS ", profile.values.size());
    append_fields(output, profile.values);
    return success(std::move(output));
}

Result<Profile> decode_profile(std::string_view encoded) {
    std::size_t position = 0;
    Profile profile;
    std::size_t field_count = 0;
    if (!read_literal(encoded, position, "LUMEN_PROFILE 1") ||
        !read_encoded_line(encoded, position, profile.id) ||
        profile.id.empty() ||
        !read_count_line(encoded, position, "FIELDS ", field_count) ||
        !read_fields(encoded, position, field_count, profile.values) ||
        position != encoded.size()) {
        return failure<Profile>("invalid profile encoding");
    }
    return success(std::move(profile));
}

} // namespace lumen::playdata
