#include "lumen/windata/windata.hpp"

#include <algorithm>
#include <charconv>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::windata {
namespace {

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool valid_state(CheckState state) noexcept {
    switch (state) {
        case CheckState::pending:
        case CheckState::passed:
        case CheckState::failed:
            return true;
    }
    return false;
}

void canonicalize(Profile& profile) {
    std::sort(profile.artifacts.begin(), profile.artifacts.end(),
              [](const Artifact& left, const Artifact& right) {
                  return left.path < right.path;
              });
    std::sort(profile.checklist.begin(), profile.checklist.end(),
              [](const ChecklistItem& left, const ChecklistItem& right) {
                  return left.id < right.id;
              });
}

bool safe_byte(unsigned char value) noexcept {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') || value == ' ' ||
           value == '-' || value == '_' || value == '.' ||
           value == '/' || value == ':';
}

std::string encode_field(std::string_view value) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char byte : value) {
        if (safe_byte(byte)) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(digits[byte >> 4U]);
            result.push_back(digits[byte & 0x0FU]);
        }
    }
    return result;
}

int hex_value(char value) noexcept {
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

bool decode_field(std::string_view encoded, std::string& decoded) {
    decoded.clear();
    for (std::size_t index = 0; index < encoded.size(); ++index) {
        const char value = encoded[index];
        if (value == '%') {
            if (index + 2 >= encoded.size()) {
                return false;
            }
            const int high = hex_value(encoded[index + 1]);
            const int low = hex_value(encoded[index + 2]);
            if (high < 0 || low < 0) {
                return false;
            }
            decoded.push_back(static_cast<char>((high << 4) | low));
            index += 2;
        } else {
            const auto byte = static_cast<unsigned char>(value);
            if (byte < 0x20U || byte == 0x7FU) {
                return false;
            }
            decoded.push_back(value);
        }
    }
    return true;
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

bool parse_bool(std::string_view value, bool& result) noexcept {
    if (value == "0") {
        result = false;
        return true;
    }
    if (value == "1") {
        result = true;
        return true;
    }
    return false;
}

bool parse_size(std::string_view value, std::uint64_t& result) noexcept {
    if (value.empty()) {
        return false;
    }
    const char* begin = value.data();
    const char* end = begin + value.size();
    const auto parsed = std::from_chars(begin, end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

std::string_view state_name(CheckState state) noexcept {
    switch (state) {
        case CheckState::pending:
            return "PENDING";
        case CheckState::passed:
            return "PASSED";
        case CheckState::failed:
            return "FAILED";
    }
    return {};
}

bool parse_state(std::string_view value, CheckState& state) noexcept {
    if (value == "PENDING") {
        state = CheckState::pending;
        return true;
    }
    if (value == "PASSED") {
        state = CheckState::passed;
        return true;
    }
    if (value == "FAILED") {
        state = CheckState::failed;
        return true;
    }
    return false;
}

std::string ascii_lower(std::string_view value) {
    std::string result(value);
    for (char& character : result) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return result;
}

bool contains(std::string_view value, std::string_view query) {
    return ascii_lower(value).find(ascii_lower(query)) != std::string::npos;
}

bool matches_text(const Profile& profile, const SearchQuery& query) {
    if (query.text.empty()) {
        return true;
    }
    const std::string_view text(query.text);
    if (contains(profile.id, text) || contains(profile.name, text) ||
        contains(profile.version, text) || contains(profile.target, text) ||
        contains(profile.configuration, text)) {
        return true;
    }
    if (query.include_metadata) {
        for (const auto& [key, value] : profile.metadata) {
            if (contains(key, text) || contains(value, text)) {
                return true;
            }
        }
    }
    if (query.include_artifacts) {
        for (const Artifact& artifact : profile.artifacts) {
            if (contains(artifact.path, text) || contains(artifact.checksum, text)) {
                return true;
            }
        }
    }
    if (query.include_checklist) {
        for (const ChecklistItem& item : profile.checklist) {
            if (contains(item.id, text) || contains(item.title, text) ||
                contains(item.evidence, text)) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

bool valid_profile(const Profile& profile, std::string* error) {
    if (profile.id.empty() || profile.name.empty() || profile.version.empty() ||
        profile.target.empty() || profile.configuration.empty()) {
        set_error(error, "profile identity fields must be non-empty");
        return false;
    }
    for (const auto& [key, value] : profile.metadata) {
        (void)value;
        if (key.empty()) {
            set_error(error, "metadata keys must be non-empty");
            return false;
        }
    }

    std::map<std::string, bool, std::less<>> artifact_paths;
    for (const Artifact& artifact : profile.artifacts) {
        if (artifact.path.empty() ||
            !artifact_paths.emplace(artifact.path, true).second) {
            set_error(error, "artifact paths must be non-empty and unique");
            return false;
        }
    }

    std::map<std::string, bool, std::less<>> check_ids;
    for (const ChecklistItem& item : profile.checklist) {
        if (item.id.empty() || item.title.empty() || !valid_state(item.state) ||
            !check_ids.emplace(item.id, true).second) {
            set_error(error, "checklist items need unique ids, titles, and valid states");
            return false;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

QASummary summarize(const std::vector<ChecklistItem>& checklist) noexcept {
    QASummary result;
    for (const ChecklistItem& item : checklist) {
        if (!item.required) {
            continue;
        }
        ++result.required_checks;
        switch (item.state) {
            case CheckState::pending:
                ++result.missing_required;
                break;
            case CheckState::passed:
                ++result.passed_required;
                break;
            case CheckState::failed:
                ++result.failed_required;
                break;
        }
    }
    result.ready = result.missing_required == 0 && result.failed_required == 0;
    return result;
}

std::optional<std::string> encode_profile(const Profile& profile,
                                          std::string* error) {
    if (!valid_profile(profile, error)) {
        return std::nullopt;
    }

    Profile ordered = profile;
    canonicalize(ordered);
    std::string result = "LUMEN_WINDATA\t1\nP\t";
    result += encode_field(ordered.id);
    result += '\t';
    result += encode_field(ordered.name);
    result += '\t';
    result += encode_field(ordered.version);
    result += '\t';
    result += encode_field(ordered.target);
    result += '\t';
    result += encode_field(ordered.configuration);
    result += '\n';

    for (const auto& [key, value] : ordered.metadata) {
        result += "M\t" + encode_field(key) + '\t' + encode_field(value) + '\n';
    }
    for (const Artifact& artifact : ordered.artifacts) {
        result += "A\t" + encode_field(artifact.path) + '\t' +
                  std::to_string(artifact.bytes) + '\t' +
                  encode_field(artifact.checksum) + '\t' +
                  (artifact.required ? "1" : "0") + '\n';
    }
    for (const ChecklistItem& item : ordered.checklist) {
        result += "C\t" + encode_field(item.id) + '\t' +
                  encode_field(item.title) + '\t' +
                  (item.required ? "1" : "0") + '\t' +
                  std::string(state_name(item.state)) + '\t' +
                  encode_field(item.evidence) + '\n';
    }
    if (error != nullptr) {
        error->clear();
    }
    return result;
}

std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error) {
    const std::size_t header_end = encoded.find('\n');
    if (header_end == std::string_view::npos ||
        encoded.substr(0, header_end) != "LUMEN_WINDATA\t1") {
        set_error(error, "invalid profile header");
        return std::nullopt;
    }

    Profile profile;
    bool has_profile = false;
    std::string_view remaining = encoded.substr(header_end + 1);
    while (!remaining.empty()) {
        const std::size_t line_end = remaining.find('\n');
        if (line_end == std::string_view::npos || line_end == 0) {
            set_error(error, "profile records must be non-empty and newline-terminated");
            return std::nullopt;
        }
        const std::string_view line = remaining.substr(0, line_end);
        remaining.remove_prefix(line_end + 1);
        const std::vector<std::string_view> fields = split_fields(line);
        if (fields.empty()) {
            set_error(error, "empty profile record");
            return std::nullopt;
        }

        std::vector<std::string> decoded;
        decoded.reserve(fields.size());
        decoded.emplace_back(fields.front());
        bool fields_valid = true;
        for (std::size_t index = 1; index < fields.size(); ++index) {
            std::string value;
            if (!decode_field(fields[index], value)) {
                fields_valid = false;
                break;
            }
            decoded.push_back(std::move(value));
        }
        if (!fields_valid) {
            set_error(error, "invalid percent-encoded field");
            return std::nullopt;
        }

        if (decoded[0] == "P") {
            if (has_profile || decoded.size() != 6) {
                set_error(error, "profile record must appear once with six fields");
                return std::nullopt;
            }
            profile.id = decoded[1];
            profile.name = decoded[2];
            profile.version = decoded[3];
            profile.target = decoded[4];
            profile.configuration = decoded[5];
            has_profile = true;
        } else {
            if (!has_profile) {
                set_error(error, "profile record must precede data records");
                return std::nullopt;
            }
            if (decoded[0] == "M" && decoded.size() == 3) {
                if (!profile.metadata.emplace(decoded[1], decoded[2]).second) {
                    set_error(error, "duplicate metadata key");
                    return std::nullopt;
                }
            } else if (decoded[0] == "A" && decoded.size() == 5) {
                Artifact artifact;
                bool required = false;
                if (!parse_size(decoded[2], artifact.bytes) ||
                    !parse_bool(decoded[4], required)) {
                    set_error(error, "invalid artifact size or required flag");
                    return std::nullopt;
                }
                artifact.path = decoded[1];
                artifact.checksum = decoded[3];
                artifact.required = required;
                profile.artifacts.push_back(std::move(artifact));
            } else if (decoded[0] == "C" && decoded.size() == 6) {
                ChecklistItem item;
                bool required = false;
                if (!parse_bool(decoded[3], required) ||
                    !parse_state(decoded[4], item.state)) {
                    set_error(error, "invalid checklist flag or state");
                    return std::nullopt;
                }
                item.id = decoded[1];
                item.title = decoded[2];
                item.required = required;
                item.evidence = decoded[5];
                profile.checklist.push_back(std::move(item));
            } else {
                set_error(error, "unknown record or incorrect field count");
                return std::nullopt;
            }
        }
    }

    if (!has_profile || !valid_profile(profile, error)) {
        if (!has_profile) {
            set_error(error, "missing profile record");
        }
        return std::nullopt;
    }
    canonicalize(profile);
    if (error != nullptr) {
        error->clear();
    }
    return profile;
}

bool ChecklistRegistry::upsert(ChecklistItem item) {
    if (item.id.empty() || item.title.empty() || !valid_state(item.state)) {
        return false;
    }
    items_.insert_or_assign(item.id, std::move(item));
    return true;
}

bool ChecklistRegistry::erase(std::string_view id) {
    return items_.erase(std::string(id)) != 0;
}

const ChecklistItem* ChecklistRegistry::find(std::string_view id) const {
    const auto found = items_.find(id);
    return found == items_.end() ? nullptr : &found->second;
}

std::vector<ChecklistItem> ChecklistRegistry::items() const {
    std::vector<ChecklistItem> result;
    result.reserve(items_.size());
    for (const auto& [id, item] : items_) {
        (void)id;
        result.push_back(item);
    }
    return result;
}

std::vector<ChecklistItem> ChecklistRegistry::search(std::string_view query) const {
    std::vector<ChecklistItem> result;
    for (const auto& [id, item] : items_) {
        (void)id;
        if (query.empty() || contains(item.id, query) || contains(item.title, query) ||
            contains(item.evidence, query)) {
            result.push_back(item);
        }
    }
    return result;
}

QASummary ChecklistRegistry::summary() const noexcept {
    std::vector<ChecklistItem> values;
    values.reserve(items_.size());
    for (const auto& [id, item] : items_) {
        (void)id;
        values.push_back(item);
    }
    return summarize(values);
}

bool PackagingRegistry::upsert(Profile profile) {
    if (!valid_profile(profile)) {
        return false;
    }
    canonicalize(profile);
    profiles_.insert_or_assign(profile.id, std::move(profile));
    return true;
}

bool PackagingRegistry::erase(std::string_view id) {
    return profiles_.erase(std::string(id)) != 0;
}

const Profile* PackagingRegistry::find(std::string_view id) const {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}

std::vector<Profile> PackagingRegistry::search(const SearchQuery& query) const {
    std::vector<Profile> result;
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        if (query.target && profile.target != *query.target) {
            continue;
        }
        if (query.configuration && profile.configuration != *query.configuration) {
            continue;
        }
        if (matches_text(profile, query)) {
            result.push_back(profile);
        }
    }

    const auto less = [&query](const Profile& left, const Profile& right) {
        std::string_view left_key;
        std::string_view right_key;
        switch (query.sort_by) {
            case SortBy::name:
                left_key = left.name;
                right_key = right.name;
                break;
            case SortBy::target:
                left_key = left.target;
                right_key = right.target;
                break;
            case SortBy::id:
                left_key = left.id;
                right_key = right.id;
                break;
        }
        if (left_key != right_key) {
            return left_key < right_key;
        }
        return left.id < right.id;
    };
    std::sort(result.begin(), result.end(), [&less, &query](const Profile& left,
                                                            const Profile& right) {
        return query.descending ? less(right, left) : less(left, right);
    });
    return result;
}

bool PackagingRegistry::add_template(std::string name, Profile profile) {
    if (name.empty() || !valid_profile(profile)) {
        return false;
    }
    canonicalize(profile);
    return templates_.emplace(std::move(name), std::move(profile)).second;
}

bool PackagingRegistry::instantiate_template(std::string_view name,
                                             std::string new_id) {
    const auto found = templates_.find(name);
    if (found == templates_.end() || new_id.empty()) {
        return false;
    }
    Profile instance = found->second;
    instance.id = std::move(new_id);
    return upsert(std::move(instance));
}

std::vector<std::string> PackagingRegistry::template_names() const {
    std::vector<std::string> result;
    result.reserve(templates_.size());
    for (const auto& [name, profile] : templates_) {
        (void)profile;
        result.push_back(name);
    }
    return result;
}

std::optional<std::string> PackagingRegistry::export_profile(
    std::string_view id, std::string* error) const {
    const Profile* profile = find(id);
    if (profile == nullptr) {
        set_error(error, "profile not found");
        return std::nullopt;
    }
    return encode_profile(*profile, error);
}

bool PackagingRegistry::import_profile(std::string_view encoded,
                                        std::string* error) {
    std::optional<Profile> profile = decode_profile(encoded, error);
    if (!profile) {
        return false;
    }
    return upsert(std::move(*profile));
}

}  // namespace lumen::windata
