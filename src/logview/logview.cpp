#include "lumen/logview/logview.hpp"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

namespace lumen::logview {
namespace {

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        result.push_back(static_cast<char>(std::tolower(c)));
    }
    return result;
}

bool contains(std::string_view value, std::string_view needle) {
    return value.find(needle) != std::string_view::npos;
}

std::string normalized_key(std::string_view key) {
    std::string result;
    result.reserve(key.size());
    for (char raw : key) {
        const auto c = static_cast<unsigned char>(raw);
        if (std::isalnum(c) != 0) {
            result.push_back(static_cast<char>(std::tolower(c)));
        }
    }
    return result;
}

bool is_secret_key(std::string_view key) {
    const std::string normalized = normalized_key(key);
    constexpr std::string_view markers[] = {
        "password", "passwd", "pwd", "secret", "token", "apikey",
        "accesskey", "privatekey", "credential", "authorization", "auth"
    };
    for (const auto marker : markers) {
        if (contains(normalized, marker)) {
            return true;
        }
    }
    return false;
}

bool is_key_character(char raw) {
    const auto c = static_cast<unsigned char>(raw);
    return std::isalnum(c) != 0 || raw == '_' || raw == '-';
}

bool is_auth_key(std::string_view key) {
    const std::string normalized = normalized_key(key);
    return contains(normalized, "authorization") ||
           normalized == "auth" || normalized == "xauth";
}

bool level_matches(const Filter& filter, Level level) {
    if (!filter.levels.empty() &&
        std::find(filter.levels.begin(), filter.levels.end(), level) ==
            filter.levels.end()) {
        return false;
    }
    if (filter.at_least &&
        static_cast<int>(level) < static_cast<int>(*filter.at_least)) {
        return false;
    }
    return true;
}

bool entry_matches(const Filter& filter, const Entry& entry) {
    if (!level_matches(filter, entry.level)) {
        return false;
    }
    if (filter.since_ms && entry.timestamp_ms < *filter.since_ms) {
        return false;
    }
    if (filter.until_ms && entry.timestamp_ms > *filter.until_ms) {
        return false;
    }

    const std::string module = lower_ascii(entry.module);
    if (!filter.module_contains.empty() &&
        !contains(module, lower_ascii(filter.module_contains))) {
        return false;
    }

    if (!filter.search.empty()) {
        const std::string needle = lower_ascii(filter.search);
        std::string haystack = lower_ascii(entry.message);
        haystack += ' ';
        haystack += module;
        for (const auto& [key, value] : entry.fields) {
            haystack += ' ';
            haystack += lower_ascii(key);
            haystack += ' ';
            haystack += lower_ascii(value);
        }
        if (!contains(haystack, needle)) {
            return false;
        }
    }
    return true;
}

void increment_saturated(std::uint64_t& value) {
    if (value != std::numeric_limits<std::uint64_t>::max()) {
        ++value;
    }
}

std::string json_escape(std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() + 2);
    for (char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        switch (c) {
        case '"':
            result += "\\\"";
            break;
        case '\\':
            result += "\\\\";
            break;
        case '\b':
            result += "\\b";
            break;
        case '\f':
            result += "\\f";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (c < 0x20U) {
                result += "\\u00";
                result.push_back(hex[c >> 4U]);
                result.push_back(hex[c & 0x0fU]);
            } else {
                result.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return result;
}

std::string json_map(const StringMap& values) {
    std::string result = "{";
    bool first = true;
    for (const auto& [key, value] : values) {
        if (!first) {
            result += ',';
        }
        first = false;
        result += '"';
        result += json_escape(key);
        result += "\":\"";
        result += json_escape(value);
        result += '"';
    }
    result += '}';
    return result;
}

std::string entry_json(const Entry& entry) {
    std::string result = "{\"sequence\":";
    result += std::to_string(entry.sequence);
    result += ",\"timestamp_ms\":";
    result += std::to_string(entry.timestamp_ms);
    result += ",\"level\":\"";
    result += level_name(entry.level);
    result += "\",\"module\":\"";
    result += json_escape(entry.module);
    result += "\",\"message\":\"";
    result += json_escape(entry.message);
    result += "\",\"fields\":";
    result += json_map(entry.fields);
    result += '}';
    return result;
}

std::string entries_json(const std::vector<Entry>& entries) {
    std::string result = "[";
    bool first = true;
    for (const auto& entry : entries) {
        if (!first) {
            result += ',';
        }
        first = false;
        result += entry_json(entry);
    }
    result += ']';
    return result;
}

std::string checksum(std::string_view input) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (char raw : input) {
        const auto c = static_cast<unsigned char>(raw);
        hash ^= static_cast<std::uint64_t>(c);
        hash *= 1099511628211ULL;
    }
    std::ostringstream output;
    output << std::hex << std::setfill('0') << std::setw(16) << hash;
    return output.str();
}

std::string manifest_payload(const Manifest& manifest) {
    std::string result = "{\"generated_at_ms\":";
    result += std::to_string(manifest.generated_at_ms);
    result += ",\"versions\":";
    result += json_map(manifest.versions);
    result += ",\"config_summary\":";
    result += json_map(manifest.config_summary);
    result += ",\"logs_checksum\":\"";
    result += json_escape(manifest.logs_checksum);
    result += "\"}";
    return result;
}

} // namespace

Store::Store(std::size_t capacity) : capacity_(capacity) {}

void Store::set_clock(std::int64_t timestamp_ms) noexcept {
    clock_ms_ = timestamp_ms;
}

bool Store::advance_clock(std::int64_t delta_ms) noexcept {
    if (delta_ms < 0 ||
        clock_ms_ > std::numeric_limits<std::int64_t>::max() - delta_ms) {
        return false;
    }
    clock_ms_ += delta_ms;
    return true;
}

std::int64_t Store::now_ms() const noexcept {
    return clock_ms_;
}

std::uint64_t Store::log(Level level, std::string module,
                         std::string message, StringMap fields) {
    return log_at(clock_ms_, level, std::move(module), std::move(message),
                  std::move(fields));
}

std::uint64_t Store::log_at(std::int64_t timestamp_ms, Level level,
                            std::string module, std::string message,
                            StringMap fields) {
    Entry entry;
    entry.sequence = next_sequence_;
    if (next_sequence_ != std::numeric_limits<std::uint64_t>::max()) {
        ++next_sequence_;
    }
    entry.timestamp_ms = timestamp_ms;
    entry.level = level;
    entry.module = redact_text(module);
    entry.message = redact_text(message);
    for (auto& [key, value] : fields) {
        value = redact_field_value(key, value);
    }
    entry.fields = std::move(fields);

    const std::uint64_t sequence = entry.sequence;
    if (capacity_ == 0) {
        increment_saturated(dropped_count_);
        return sequence;
    }
    if (entries_.size() == capacity_) {
        entries_.pop_front();
        increment_saturated(dropped_count_);
    }
    entries_.push_back(std::move(entry));
    return sequence;
}

std::vector<Entry> Store::snapshot(const Filter& filter) const {
    std::vector<Entry> result;
    for (const auto& entry : entries_) {
        if (entry_matches(filter, entry)) {
            result.push_back(entry);
        }
    }
    return result;
}

std::size_t Store::size() const noexcept {
    return entries_.size();
}

std::size_t Store::capacity() const noexcept {
    return capacity_;
}

std::uint64_t Store::dropped_count() const noexcept {
    return dropped_count_;
}

std::string level_name(Level level) {
    switch (level) {
    case Level::Trace:
        return "TRACE";
    case Level::Debug:
        return "DEBUG";
    case Level::Info:
        return "INFO";
    case Level::Warning:
        return "WARNING";
    case Level::Error:
        return "ERROR";
    case Level::Critical:
        return "CRITICAL";
    }
    return "UNKNOWN";
}

std::string redact_text(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    std::size_t i = 0;

    while (i < text.size()) {
        if (!is_key_character(text[i])) {
            result.push_back(text[i]);
            ++i;
            continue;
        }

        const std::size_t key_start = i;
        while (i < text.size() && is_key_character(text[i])) {
            ++i;
        }
        const std::size_t key_end = i;
        const std::string_view key = text.substr(key_start, key_end - key_start);

        std::size_t delimiter = key_end;
        if (delimiter < text.size() &&
            (text[delimiter] == '"' || text[delimiter] == '\'')) {
            ++delimiter;
        }
        while (delimiter < text.size() &&
               std::isspace(static_cast<unsigned char>(text[delimiter])) != 0) {
            ++delimiter;
        }

        if (!is_secret_key(key) || delimiter >= text.size() ||
            (text[delimiter] != ':' && text[delimiter] != '=')) {
            result.append(text.substr(key_start, key_end - key_start));
            i = key_end;
            continue;
        }

        std::size_t value_start = delimiter + 1;
        while (value_start < text.size() &&
               std::isspace(static_cast<unsigned char>(text[value_start])) != 0) {
            ++value_start;
        }
        if (value_start >= text.size()) {
            result.append(text.substr(key_start));
            break;
        }

        result.append(text.substr(key_start, value_start - key_start));
        const char quote = text[value_start];
        if (quote == '"' || quote == '\'') {
            result.push_back(quote);
            result += "[REDACTED]";
            std::size_t end = value_start + 1;
            while (end < text.size() && text[end] != quote) {
                if (text[end] == '\\' && end + 1 < text.size()) {
                    end += 2;
                } else {
                    ++end;
                }
            }
            if (end < text.size()) {
                result.push_back(quote);
                i = end + 1;
            } else {
                i = end;
            }
            continue;
        }

        result += "[REDACTED]";
        std::size_t end = value_start;
        if (is_auth_key(key)) {
            while (end < text.size() && text[end] != ',' &&
                   text[end] != ';' && text[end] != '\r' &&
                   text[end] != '\n' && text[end] != '}' &&
                   text[end] != ']') {
                ++end;
            }
        } else {
            while (end < text.size() &&
                   std::isspace(static_cast<unsigned char>(text[end])) == 0 &&
                   text[end] != ',' && text[end] != ';' &&
                   text[end] != '}' && text[end] != ']') {
                ++end;
            }
        }
        i = end;
    }
    return result;
}

std::string redact_field_value(std::string_view key, std::string_view value) {
    if (is_secret_key(key)) {
        return "[REDACTED]";
    }
    return redact_text(value);
}

SupportBundle make_support_bundle(const Store& store, StringMap versions,
                                  StringMap config_summary,
                                  const Filter& filter) {
    SupportBundle bundle;
    bundle.logs = store.snapshot(filter);
    bundle.manifest.generated_at_ms = store.now_ms();

    for (auto& [key, value] : versions) {
        (void)key;
        value = redact_text(value);
    }
    for (auto& [key, value] : config_summary) {
        value = redact_field_value(key, value);
    }
    bundle.manifest.versions = std::move(versions);
    bundle.manifest.config_summary = std::move(config_summary);
    bundle.manifest.logs_checksum = checksum(entries_json(bundle.logs));
    bundle.manifest.manifest_checksum =
        checksum(manifest_payload(bundle.manifest));
    return bundle;
}

std::string export_json(const SupportBundle& bundle) {
    std::string result = "{\"manifest\":";
    result += manifest_payload(bundle.manifest);
    result.pop_back();
    result += ",\"manifest_checksum\":\"";
    result += json_escape(bundle.manifest.manifest_checksum);
    result += "\"},\"logs\":";
    result += entries_json(bundle.logs);
    result += '}';
    return result;
}

std::string export_text(const SupportBundle& bundle) {
    std::string result = "LUMEN SUPPORT BUNDLE\n";
    result += "generated_at_ms=";
    result += std::to_string(bundle.manifest.generated_at_ms);
    result += "\nlogs_checksum=" + bundle.manifest.logs_checksum;
    result += "\nmanifest_checksum=" + bundle.manifest.manifest_checksum;
    result += "\nversions:\n";
    for (const auto& [key, value] : bundle.manifest.versions) {
        result += "  " + key + "=" + value + "\n";
    }
    result += "config_summary:\n";
    for (const auto& [key, value] : bundle.manifest.config_summary) {
        result += "  " + key + "=" + value + "\n";
    }
    result += "logs:\n";
    for (const auto& entry : bundle.logs) {
        result += "  [" + std::to_string(entry.timestamp_ms) + "] ";
        result += level_name(entry.level);
        result += " " + entry.module + "#" + std::to_string(entry.sequence);
        result += ": " + entry.message;
        for (const auto& [key, value] : entry.fields) {
            result += " " + key + "=" + value;
        }
        result += '\n';
    }
    return result;
}

} // namespace lumen::logview
