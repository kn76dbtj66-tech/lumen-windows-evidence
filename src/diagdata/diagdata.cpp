#include "lumen/diagdata/diagdata.hpp"

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::diagdata {
namespace {

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool normalize_snapshot(Snapshot& snapshot, std::string* error) {
    if (snapshot.id.empty()) {
        set_error(error, "snapshot id is empty");
        return false;
    }

    for (const auto& metric : snapshot.metrics) {
        if (metric.name.empty()) {
            set_error(error, "metric name is empty");
            return false;
        }
    }

    std::sort(snapshot.metrics.begin(), snapshot.metrics.end(),
              [](const Metric& left, const Metric& right) {
                  return left.name < right.name;
              });
    for (std::size_t i = 1; i < snapshot.metrics.size(); ++i) {
        if (snapshot.metrics[i - 1].name == snapshot.metrics[i].name) {
            set_error(error, "duplicate metric name");
            return false;
        }
    }

    for (const auto& tag : snapshot.tags) {
        if (tag.empty()) {
            set_error(error, "tag is empty");
            return false;
        }
    }
    std::sort(snapshot.tags.begin(), snapshot.tags.end());
    snapshot.tags.erase(
        std::unique(snapshot.tags.begin(), snapshot.tags.end()),
        snapshot.tags.end());
    return true;
}

bool valid_sort_key(SortKey key) {
    return key == SortKey::id || key == SortKey::captured_at;
}

bool valid_filter(const Filter& filter, std::string* error) {
    if (filter.since_ms && filter.until_ms &&
        *filter.since_ms > *filter.until_ms) {
        set_error(error, "filter time range is reversed");
        return false;
    }
    if (!valid_sort_key(filter.sort_by)) {
        set_error(error, "unknown sort key");
        return false;
    }
    return true;
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (unsigned char byte : value) {
        if (byte >= 'A' && byte <= 'Z') {
            byte = static_cast<unsigned char>(byte - 'A' + 'a');
        }
        result.push_back(static_cast<char>(byte));
    }
    return result;
}

bool matches(const Snapshot& snapshot, const Filter& filter,
             std::string_view lowered_query) {
    if (filter.since_ms && snapshot.captured_at_ms < *filter.since_ms) {
        return false;
    }
    if (filter.until_ms && snapshot.captured_at_ms > *filter.until_ms) {
        return false;
    }
    if (!filter.tag.empty() &&
        !std::binary_search(snapshot.tags.begin(), snapshot.tags.end(),
                            filter.tag)) {
        return false;
    }
    if (lowered_query.empty()) {
        return true;
    }

    if (lower_ascii(snapshot.id).find(lowered_query) != std::string::npos) {
        return true;
    }
    for (const auto& tag : snapshot.tags) {
        if (lower_ascii(tag).find(lowered_query) != std::string::npos) {
            return true;
        }
    }
    for (const auto& metric : snapshot.metrics) {
        if (lower_ascii(metric.name).find(lowered_query) != std::string::npos ||
            lower_ascii(metric.unit).find(lowered_query) != std::string::npos) {
            return true;
        }
    }
    return false;
}

int hex_value(char value) {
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

std::string escape_text(std::string_view value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    result.reserve(value.size());
    for (unsigned char byte : value) {
        const bool safe =
            (byte >= 'a' && byte <= 'z') ||
            (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') ||
            byte == ' ' || byte == '-' || byte == '_' ||
            byte == '.' || byte == '~';
        if (safe) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(hex[byte >> 4]);
            result.push_back(hex[byte & 0x0F]);
        }
    }
    return result;
}

bool unescape_text(std::string_view value, std::string& output) {
    output.clear();
    output.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            output.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) {
            return false;
        }
        const int high = hex_value(value[i + 1]);
        const int low = hex_value(value[i + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        output.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return true;
}

bool parse_uint(std::string_view value, std::uint64_t& output) {
    if (value.empty()) {
        return false;
    }
    std::uint64_t parsed = 0;
    const auto result =
        std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
        return false;
    }
    output = parsed;
    return true;
}

bool parse_optional_uint(std::string_view value,
                         std::optional<std::uint64_t>& output) {
    if (value == "-") {
        output.reset();
        return true;
    }
    std::uint64_t parsed = 0;
    if (!parse_uint(value, parsed)) {
        return false;
    }
    output = parsed;
    return true;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

const char* sort_name(SortKey key) {
    return key == SortKey::captured_at ? "time" : "id";
}

std::string optional_uint_text(
    const std::optional<std::uint64_t>& value) {
    return value ? std::to_string(*value) : "-";
}

struct PendingMetric {
    std::string snapshot_id;
    Metric metric;
};

struct PendingTag {
    std::string snapshot_id;
    std::string tag;
};

}  // namespace

bool normalize(Profile& profile, std::string* error) {
    if (profile.name.empty()) {
        set_error(error, "profile name is empty");
        return false;
    }

    for (auto& snapshot : profile.snapshots) {
        if (!normalize_snapshot(snapshot, error)) {
            return false;
        }
    }
    std::sort(profile.snapshots.begin(), profile.snapshots.end(),
              [](const Snapshot& left, const Snapshot& right) {
                  return left.id < right.id;
              });
    for (std::size_t i = 1; i < profile.snapshots.size(); ++i) {
        if (profile.snapshots[i - 1].id == profile.snapshots[i].id) {
            set_error(error, "duplicate snapshot id");
            return false;
        }
    }

    for (const auto& preset : profile.presets) {
        if (preset.name.empty()) {
            set_error(error, "preset name is empty");
            return false;
        }
        if (!valid_filter(preset.filter, error)) {
            return false;
        }
    }
    std::sort(profile.presets.begin(), profile.presets.end(),
              [](const Preset& left, const Preset& right) {
                  return left.name < right.name;
              });
    for (std::size_t i = 1; i < profile.presets.size(); ++i) {
        if (profile.presets[i - 1].name == profile.presets[i].name) {
            set_error(error, "duplicate preset name");
            return false;
        }
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool SnapshotRegistry::upsert(Snapshot snapshot, std::string* error) {
    if (!normalize_snapshot(snapshot, error)) {
        return false;
    }
    std::string key = snapshot.id;
    snapshots_.insert_or_assign(std::move(key), std::move(snapshot));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool SnapshotRegistry::erase(std::string_view id) {
    return snapshots_.erase(std::string(id)) != 0;
}

const Snapshot* SnapshotRegistry::find(std::string_view id) const {
    const auto found = snapshots_.find(id);
    return found == snapshots_.end() ? nullptr : &found->second;
}

std::size_t SnapshotRegistry::size() const noexcept {
    return snapshots_.size();
}

void SnapshotRegistry::clear() noexcept {
    snapshots_.clear();
}

std::vector<Snapshot> SnapshotRegistry::query(const Filter& filter) const {
    if (!valid_filter(filter, nullptr)) {
        return {};
    }

    const std::string needle = lower_ascii(filter.query);
    std::vector<Snapshot> result;
    for (const auto& entry : snapshots_) {
        if (matches(entry.second, filter, needle)) {
            result.push_back(entry.second);
        }
    }

    const auto ascending = [&filter](const Snapshot& left,
                                     const Snapshot& right) {
        if (filter.sort_by == SortKey::id) {
            return left.id < right.id;
        }
        if (left.captured_at_ms != right.captured_at_ms) {
            return left.captured_at_ms < right.captured_at_ms;
        }
        return left.id < right.id;
    };
    std::sort(result.begin(), result.end(),
              [&filter, &ascending](const Snapshot& left,
                                    const Snapshot& right) {
                  return filter.descending ? ascending(right, left)
                                            : ascending(left, right);
              });
    return result;
}

bool upsert_preset(Profile& profile, Preset preset, std::string* error) {
    if (preset.name.empty()) {
        set_error(error, "preset name is empty");
        return false;
    }
    if (!valid_filter(preset.filter, error)) {
        return false;
    }

    const auto found = std::find_if(
        profile.presets.begin(), profile.presets.end(),
        [&preset](const Preset& item) { return item.name == preset.name; });
    if (found == profile.presets.end()) {
        profile.presets.push_back(std::move(preset));
    } else {
        *found = std::move(preset);
    }
    std::sort(profile.presets.begin(), profile.presets.end(),
              [](const Preset& left, const Preset& right) {
                  return left.name < right.name;
              });
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

const Preset* find_preset(const Profile& profile, std::string_view name) {
    const auto found = std::find_if(
        profile.presets.begin(), profile.presets.end(),
        [name](const Preset& preset) { return preset.name == name; });
    return found == profile.presets.end() ? nullptr : &*found;
}

std::vector<Snapshot> apply_preset(const SnapshotRegistry& registry,
                                   const Preset& preset) {
    return registry.query(preset.filter);
}

std::string encode_profile(const Profile& profile, std::string* error) {
    Profile canonical = profile;
    if (!normalize(canonical, error)) {
        return {};
    }

    std::string output = "LUMEN-DIAGDATA\t1\n";
    output += "PROFILE\t" + escape_text(canonical.name) + "\n";

    for (const auto& snapshot : canonical.snapshots) {
        output += "SNAPSHOT\t" + escape_text(snapshot.id) + "\t" +
                  std::to_string(snapshot.captured_at_ms) + "\n";
        for (const auto& metric : snapshot.metrics) {
            output += "METRIC\t" + escape_text(snapshot.id) + "\t" +
                      escape_text(metric.name) + "\t" +
                      std::to_string(metric.value) + "\t" +
                      escape_text(metric.unit) + "\n";
        }
        for (const auto& tag : snapshot.tags) {
            output += "TAG\t" + escape_text(snapshot.id) + "\t" +
                      escape_text(tag) + "\n";
        }
    }

    for (const auto& preset : canonical.presets) {
        output += "PRESET\t" + escape_text(preset.name) + "\t" +
                  escape_text(preset.filter.query) + "\t" +
                  escape_text(preset.filter.tag) + "\t" +
                  optional_uint_text(preset.filter.since_ms) + "\t" +
                  optional_uint_text(preset.filter.until_ms) + "\t" +
                  sort_name(preset.filter.sort_by) + "\t" +
                  (preset.filter.descending ? "1\n" : "0\n");
    }
    return output;
}

bool decode_profile(std::string_view encoded, Profile& output,
                    std::string* error) {
    std::map<std::string, Snapshot, std::less<>> snapshots;
    std::vector<PendingMetric> pending_metrics;
    std::vector<PendingTag> pending_tags;
    std::vector<Preset> presets;
    std::string profile_name;
    bool have_profile = false;
    bool have_header = false;
    std::size_t line_number = 0;
    std::size_t position = 0;

    while (position <= encoded.size()) {
        const std::size_t newline = encoded.find('\n', position);
        const std::size_t end =
            newline == std::string_view::npos ? encoded.size() : newline;
        std::string_view line = encoded.substr(position, end - position);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        ++line_number;

        if (!have_header) {
            if (line != "LUMEN-DIAGDATA\t1") {
                set_error(error, "invalid profile header");
                return false;
            }
            have_header = true;
        } else if (!line.empty()) {
            const auto fields = split_tabs(line);
            if (fields[0] == "PROFILE") {
                if (fields.size() != 2 || have_profile ||
                    !unescape_text(fields[1], profile_name)) {
                    set_error(error, "invalid profile record");
                    return false;
                }
                have_profile = true;
            } else if (fields[0] == "SNAPSHOT") {
                std::string id;
                std::uint64_t timestamp = 0;
                if (fields.size() != 3 || !unescape_text(fields[1], id) ||
                    !parse_uint(fields[2], timestamp) || id.empty() ||
                    snapshots.find(id) != snapshots.end()) {
                    set_error(error, "invalid snapshot record");
                    return false;
                }
                Snapshot snapshot;
                snapshot.id = std::move(id);
                snapshot.captured_at_ms = timestamp;
                snapshots.emplace(snapshot.id, std::move(snapshot));
            } else if (fields[0] == "METRIC") {
                PendingMetric pending;
                if (fields.size() != 5 ||
                    !unescape_text(fields[1], pending.snapshot_id) ||
                    !unescape_text(fields[2], pending.metric.name) ||
                    !parse_uint(fields[3], pending.metric.value) ||
                    !unescape_text(fields[4], pending.metric.unit)) {
                    set_error(error, "invalid metric record");
                    return false;
                }
                pending_metrics.push_back(std::move(pending));
            } else if (fields[0] == "TAG") {
                PendingTag pending;
                if (fields.size() != 3 ||
                    !unescape_text(fields[1], pending.snapshot_id) ||
                    !unescape_text(fields[2], pending.tag)) {
                    set_error(error, "invalid tag record");
                    return false;
                }
                pending_tags.push_back(std::move(pending));
            } else if (fields[0] == "PRESET") {
                if (fields.size() != 8) {
                    set_error(error, "invalid preset record");
                    return false;
                }
                Preset preset;
                std::string sort;
                if (!unescape_text(fields[1], preset.name) ||
                    !unescape_text(fields[2], preset.filter.query) ||
                    !unescape_text(fields[3], preset.filter.tag) ||
                    !parse_optional_uint(fields[4], preset.filter.since_ms) ||
                    !parse_optional_uint(fields[5], preset.filter.until_ms) ||
                    (fields[6] != "id" && fields[6] != "time") ||
                    (fields[7] != "0" && fields[7] != "1")) {
                    set_error(error, "invalid preset record");
                    return false;
                }
                sort.assign(fields[6]);
                preset.filter.sort_by =
                    sort == "time" ? SortKey::captured_at : SortKey::id;
                preset.filter.descending = fields[7] == "1";
                presets.push_back(std::move(preset));
            } else {
                set_error(error, "unknown profile record");
                return false;
            }
        }

        if (newline == std::string_view::npos) {
            break;
        }
        position = newline + 1;
    }

    if (!have_header || !have_profile) {
        set_error(error, "profile record is missing");
        return false;
    }

    for (auto& pending : pending_metrics) {
        const auto found = snapshots.find(pending.snapshot_id);
        if (found == snapshots.end()) {
            set_error(error, "metric refers to an unknown snapshot");
            return false;
        }
        found->second.metrics.push_back(std::move(pending.metric));
    }
    for (auto& pending : pending_tags) {
        const auto found = snapshots.find(pending.snapshot_id);
        if (found == snapshots.end()) {
            set_error(error, "tag refers to an unknown snapshot");
            return false;
        }
        found->second.tags.push_back(std::move(pending.tag));
    }

    Profile candidate;
    candidate.name = std::move(profile_name);
    candidate.presets = std::move(presets);
    for (auto& entry : snapshots) {
        candidate.snapshots.push_back(std::move(entry.second));
    }
    if (!normalize(candidate, error)) {
        return false;
    }

    output = std::move(candidate);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

}  // namespace lumen::diagdata
