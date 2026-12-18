#include "lumen/convmem/convmem.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

namespace lumen::convmem {
namespace {

bool valid_tier(Tier tier) noexcept {
    return tier == Tier::Session || tier == Tier::LongTerm;
}

bool valid_category(Category category) noexcept {
    switch (category) {
    case Category::Venue:
    case Category::Profile:
    case Category::Language:
    case Category::SafetyCap:
    case Category::Custom:
        return true;
    }
    return false;
}

std::string lowercase(std::string_view input) {
    std::string result;
    result.reserve(input.size());
    for (const unsigned char ch : input) {
        if (ch >= 'A' && ch <= 'Z') {
            result.push_back(static_cast<char>(ch - 'A' + 'a'));
        } else {
            result.push_back(static_cast<char>(ch));
        }
    }
    return result;
}

bool contains_sensitive_marker(std::string_view input) {
    const std::string lowered = lowercase(input);
    constexpr std::array<std::string_view, 18> markers{
        "password", "passwd", "secret", "token", "credential",
        "api_key", "api-key", "api key", "apikey", "access_key",
        "access-key", "access key", "private_key", "private-key",
        "private key", "authorization", "bearer", "client_secret"
    };

    for (const std::string_view marker : markers) {
        if (lowered.find(marker) != std::string::npos) {
            return true;
        }
    }

    constexpr std::array<std::string_view, 5> extra_markers{
        "refresh_token", "refresh token", "ssh_key", "ssh key",
        "-----begin"
    };
    for (const std::string_view marker : extra_markers) {
        if (lowered.find(marker) != std::string::npos) {
            return true;
        }
    }

    return false;
}

bool valid_text(std::string_view value, std::size_t max_size) {
    if (value.empty() || value.size() > max_size) {
        return false;
    }
    for (const unsigned char ch : value) {
        if (ch == 0) {
            return false;
        }
    }
    return true;
}

bool valid_fields(const Preference& preference) {
    return valid_tier(preference.tier) &&
           valid_category(preference.category) &&
           valid_text(preference.key, 128) &&
           valid_text(preference.value, 4096) &&
           valid_text(preference.provenance, 256) &&
           std::isfinite(preference.confidence) &&
           preference.confidence >= 0.0 &&
           preference.confidence <= 1.0;
}

bool secret_like(const Preference& preference) {
    return contains_sensitive_marker(preference.key) ||
           contains_sensitive_marker(preference.value) ||
           contains_sensitive_marker(preference.provenance);
}

std::string hex_encode(std::string_view input) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(input.size() * 2);
    for (const unsigned char ch : input) {
        result.push_back(digits[ch >> 4]);
        result.push_back(digits[ch & 0x0f]);
    }
    return result;
}

int hex_value(char ch) noexcept {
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

std::optional<std::string> hex_decode(
    std::string_view input,
    std::size_t max_decoded_size) {
    if ((input.size() % 2) != 0 ||
        input.size() / 2 > max_decoded_size) {
        return std::nullopt;
    }

    std::string result;
    result.reserve(input.size() / 2);
    for (std::size_t i = 0; i < input.size(); i += 2) {
        const int high = hex_value(input[i]);
        const int low = hex_value(input[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return result;
}

std::optional<std::int64_t> parse_int64(std::string_view input) {
    if (input.empty()) {
        return std::nullopt;
    }
    std::int64_t value = 0;
    const char* const begin = input.data();
    const char* const end = begin + input.size();
    const auto parsed = std::from_chars(begin, end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        return std::nullopt;
    }
    return value;
}

std::optional<double> parse_double(std::string_view input) {
    if (input.empty()) {
        return std::nullopt;
    }
    double value = 0.0;
    const char* const begin = input.data();
    const char* const end = begin + input.size();
    const auto parsed = std::from_chars(
        begin, end, value, std::chars_format::general);
    if (parsed.ec != std::errc{} || parsed.ptr != end ||
        !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::string> format_double(double value) {
    std::array<char, 64> buffer{};
    const auto formatted = std::to_chars(
        buffer.data(),
        buffer.data() + buffer.size(),
        value,
        std::chars_format::general,
        std::numeric_limits<double>::max_digits10);
    if (formatted.ec != std::errc{}) {
        return std::nullopt;
    }
    return std::string(buffer.data(), formatted.ptr);
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t separator = line.find('|', start);
        if (separator == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, separator - start));
        start = separator + 1;
    }
    return fields;
}

} // namespace

ConversationMemory::ConversationMemory(std::int64_t now) noexcept
    : now_(now) {}

std::int64_t ConversationMemory::now() const noexcept {
    return now_;
}

void ConversationMemory::set_time(std::int64_t now) noexcept {
    now_ = now;
}

bool ConversationMemory::advance(std::int64_t seconds) noexcept {
    constexpr std::int64_t min_value =
        std::numeric_limits<std::int64_t>::min();
    constexpr std::int64_t max_value =
        std::numeric_limits<std::int64_t>::max();

    if ((seconds > 0 && now_ > max_value - seconds) ||
        (seconds < 0 && now_ < min_value - seconds)) {
        return false;
    }
    now_ += seconds;
    return true;
}

StoreResult ConversationMemory::remember(Preference preference) {
    if (!valid_fields(preference)) {
        return StoreResult::Invalid;
    }
    if (secret_like(preference)) {
        return StoreResult::SecretRejected;
    }
    if (preference.expires_at && *preference.expires_at <= now_) {
        return StoreResult::Invalid;
    }

    const RecordKey key{preference.tier, preference.key};
    const auto existing = records_.find(key);
    if (existing != records_.end()) {
        const Preference& prior = existing->second;
        const bool prior_expired =
            prior.expires_at && *prior.expires_at <= now_;
        if (!prior_expired) {
            if (preference.explicit_choice && !prior.explicit_choice) {
                // An explicit choice supersedes an inferred preference.
            } else if (preference.explicit_choice != prior.explicit_choice ||
                       now_ <= prior.updated_at) {
                return StoreResult::IgnoredConflict;
            }
        }
    }

    preference.updated_at = now_;
    records_.insert_or_assign(key, std::move(preference));
    return StoreResult::Stored;
}

std::optional<Preference> ConversationMemory::find(
    std::string_view key,
    Tier tier) const {
    if (!valid_tier(tier)) {
        return std::nullopt;
    }

    for (const auto& [record_key, preference] : records_) {
        if (record_key.first == tier && record_key.second == key &&
            (!preference.expires_at || *preference.expires_at > now_)) {
            return preference;
        }
    }
    return std::nullopt;
}

std::optional<Preference> ConversationMemory::effective(
    std::string_view key) const {
    if (auto session = find(key, Tier::Session)) {
        return session;
    }
    return find(key, Tier::LongTerm);
}

bool ConversationMemory::forget_item(
    std::string_view key,
    std::optional<Tier> tier) {
    bool erased = false;
    for (auto it = records_.begin(); it != records_.end();) {
        const bool tier_matches = !tier || it->first.first == *tier;
        if (tier_matches && it->first.second == key) {
            it = records_.erase(it);
            erased = true;
        } else {
            ++it;
        }
    }
    return erased;
}

void ConversationMemory::forget_all() noexcept {
    records_.clear();
}

bool ConversationMemory::erase_item(
    std::string_view key,
    std::optional<Tier> tier) {
    return forget_item(key, tier);
}

void ConversationMemory::erase_all() noexcept {
    forget_all();
}

std::size_t ConversationMemory::size() const noexcept {
    std::size_t count = 0;
    for (const auto& [key, preference] : records_) {
        static_cast<void>(key);
        if (!preference.expires_at || *preference.expires_at > now_) {
            ++count;
        }
    }
    return count;
}

std::string ConversationMemory::serialize() const {
    std::string result = "LUMEN_CONVMEM/1\nN|";
    result += std::to_string(now_);
    result.push_back('\n');

    for (const auto& [key, preference] : records_) {
        static_cast<void>(key);
        const auto confidence = format_double(preference.confidence);
        if (!confidence) {
            continue;
        }

        result += "P|";
        result += std::to_string(static_cast<unsigned>(preference.tier));
        result.push_back('|');
        result += std::to_string(static_cast<unsigned>(preference.category));
        result.push_back('|');
        result += hex_encode(preference.key);
        result.push_back('|');
        result += hex_encode(preference.value);
        result.push_back('|');
        result += hex_encode(preference.provenance);
        result.push_back('|');
        result += *confidence;
        result.push_back('|');
        result += preference.expires_at ? "1|" : "0|";
        result += preference.expires_at
                      ? std::to_string(*preference.expires_at)
                      : "0";
        result.push_back('|');
        result += preference.explicit_choice ? "1|" : "0|";
        result += std::to_string(preference.updated_at);
        result.push_back('\n');
    }
    return result;
}

std::optional<ConversationMemory> ConversationMemory::deserialize(
    std::string_view data) {
    constexpr std::string_view header = "LUMEN_CONVMEM/1";
    const std::size_t first_end = data.find('\n');
    if (first_end == std::string_view::npos ||
        data.substr(0, first_end) != header) {
        return std::nullopt;
    }

    std::size_t line_start = first_end + 1;
    const std::size_t clock_end = data.find('\n', line_start);
    if (clock_end == std::string_view::npos) {
        return std::nullopt;
    }

    const auto clock_fields =
        split_fields(data.substr(line_start, clock_end - line_start));
    if (clock_fields.size() != 2 || clock_fields[0] != "N") {
        return std::nullopt;
    }
    const auto parsed_now = parse_int64(clock_fields[1]);
    if (!parsed_now) {
        return std::nullopt;
    }

    ConversationMemory memory(*parsed_now);
    line_start = clock_end + 1;

    while (line_start < data.size()) {
        const std::size_t line_end = data.find('\n', line_start);
        const std::size_t end =
            line_end == std::string_view::npos ? data.size() : line_end;
        const std::string_view line = data.substr(line_start, end - line_start);
        const auto fields = split_fields(line);
        if (fields.size() != 11 || fields[0] != "P") {
            return std::nullopt;
        }

        const auto tier_number = parse_int64(fields[1]);
        const auto category_number = parse_int64(fields[2]);
        const auto key = hex_decode(fields[3], 128);
        const auto value = hex_decode(fields[4], 4096);
        const auto provenance = hex_decode(fields[5], 256);
        const auto confidence = parse_double(fields[6]);
        const auto has_expiry = parse_int64(fields[7]);
        const auto expiry = parse_int64(fields[8]);
        const auto is_explicit = parse_int64(fields[9]);
        const auto updated_at = parse_int64(fields[10]);

        if (!tier_number || !category_number || !key || !value ||
            !provenance || !confidence || !has_expiry || !expiry ||
            !is_explicit || !updated_at ||
            (*tier_number != static_cast<std::int64_t>(Tier::Session) &&
             *tier_number != static_cast<std::int64_t>(Tier::LongTerm)) ||
            *category_number < static_cast<std::int64_t>(Category::Venue) ||
            *category_number > static_cast<std::int64_t>(Category::Custom) ||
            (*has_expiry != 0 && *has_expiry != 1) ||
            (*is_explicit != 0 && *is_explicit != 1) ||
            (*has_expiry == 0 && *expiry != 0)) {
            return std::nullopt;
        }

        Preference preference;
        preference.tier = static_cast<Tier>(*tier_number);
        preference.category = static_cast<Category>(*category_number);
        preference.key = *key;
        preference.value = *value;
        preference.provenance = *provenance;
        preference.confidence = *confidence;
        if (*has_expiry == 1) {
            preference.expires_at = *expiry;
        }
        preference.explicit_choice = *is_explicit == 1;
        preference.updated_at = *updated_at;

        if (!valid_fields(preference) || secret_like(preference)) {
            return std::nullopt;
        }
        const RecordKey record_key{preference.tier, preference.key};
        if (memory.records_.contains(record_key)) {
            return std::nullopt;
        }
        memory.records_.emplace(record_key, std::move(preference));

        if (line_end == std::string_view::npos) {
            break;
        }
        line_start = line_end + 1;
    }

    return memory;
}

} // namespace lumen::convmem
