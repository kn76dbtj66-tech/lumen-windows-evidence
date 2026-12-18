#include "lumen/provgate/provgate.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace lumen::provgate {
namespace {

constexpr std::size_t kFieldCount = 16;

std::string_view license_token(LicenseKind value) {
    switch (value) {
    case LicenseKind::cc0:
        return "cc0";
    case LicenseKind::cc_by:
        return "cc_by";
    case LicenseKind::cc_by_sa:
        return "cc_by_sa";
    case LicenseKind::free_other:
        return "free_other";
    case LicenseKind::restricted:
        return "restricted";
    case LicenseKind::unknown:
        return "unknown";
    }
    return "unknown";
}

std::optional<LicenseKind> parse_license(std::string_view value) {
    if (value == "cc0") {
        return LicenseKind::cc0;
    }
    if (value == "cc_by") {
        return LicenseKind::cc_by;
    }
    if (value == "cc_by_sa") {
        return LicenseKind::cc_by_sa;
    }
    if (value == "free_other") {
        return LicenseKind::free_other;
    }
    if (value == "restricted") {
        return LicenseKind::restricted;
    }
    if (value == "unknown") {
        return LicenseKind::unknown;
    }
    return std::nullopt;
}

std::string_view status_token(IngestionStatus value) {
    switch (value) {
    case IngestionStatus::not_started:
        return "not_started";
    case IngestionStatus::downloaded:
        return "downloaded";
    case IngestionStatus::ingested:
        return "ingested";
    case IngestionStatus::failed:
        return "failed";
    }
    return "unknown";
}

std::optional<IngestionStatus> parse_status(std::string_view value) {
    if (value == "not_started") {
        return IngestionStatus::not_started;
    }
    if (value == "downloaded") {
        return IngestionStatus::downloaded;
    }
    if (value == "ingested") {
        return IngestionStatus::ingested;
    }
    if (value == "failed") {
        return IngestionStatus::failed;
    }
    return std::nullopt;
}

bool is_open_license(LicenseKind value) {
    return value == LicenseKind::cc0 || value == LicenseKind::cc_by ||
           value == LicenseKind::cc_by_sa ||
           value == LicenseKind::free_other;
}

bool valid_date(std::string_view value) {
    if (value.size() != 10 || value[4] != '-' || value[7] != '-') {
        return false;
    }

    const auto number = [value](std::size_t start,
                                std::size_t length) -> int {
        int result = 0;
        for (std::size_t i = start; i < start + length; ++i) {
            const char ch = value[i];
            if (ch < '0' || ch > '9') {
                return -1;
            }
            result = result * 10 + (ch - '0');
        }
        return result;
    };

    const int year_value = number(0, 4);
    const int month_value = number(5, 2);
    const int day_value = number(8, 2);
    if (year_value < 0 || month_value < 0 || day_value < 0) {
        return false;
    }

    const std::chrono::year_month_day date{
        std::chrono::year{year_value},
        std::chrono::month{static_cast<unsigned>(month_value)},
        std::chrono::day{static_cast<unsigned>(day_value)}};
    return date.ok();
}

bool valid_sha256(std::string_view value) {
    if (value.size() != 64) {
        return false;
    }
    for (const char ch : value) {
        const bool digit = ch >= '0' && ch <= '9';
        const bool lower = ch >= 'a' && ch <= 'f';
        const bool upper = ch >= 'A' && ch <= 'F';
        if (!digit && !lower && !upper) {
            return false;
        }
    }
    return true;
}

int hex_value(char ch) {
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

std::string percent_encode(std::string_view value) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const char raw : value) {
        const auto ch = static_cast<unsigned char>(raw);
        const bool safe = (ch >= 'a' && ch <= 'z') ||
                          (ch >= 'A' && ch <= 'Z') ||
                          (ch >= '0' && ch <= '9') || ch == '-' ||
                          ch == '_' || ch == '.' || ch == '~';
        if (safe) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(digits[ch >> 4U]);
            result.push_back(digits[ch & 0x0FU]);
        }
    }
    return result;
}

std::optional<std::string> percent_decode(std::string_view value) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) {
            return std::nullopt;
        }
        const int high = hex_value(value[i + 1]);
        const int low = hex_value(value[i + 2]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return result;
}

std::vector<std::string_view> split_fields(std::string_view value) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= value.size(); ++i) {
        if (i == value.size() || value[i] == '|') {
            fields.push_back(value.substr(start, i - start));
            start = i + 1;
        }
    }
    return fields;
}

std::vector<std::string> canonical_tags(
    const std::vector<std::string>& tags) {
    std::vector<std::string> result;
    for (const auto& tag : tags) {
        if (!tag.empty()) {
            result.push_back(tag);
        }
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

std::string pack_tags(const std::vector<std::string>& tags) {
    const auto sorted = canonical_tags(tags);
    std::string result = std::to_string(sorted.size()) + ":";
    for (const auto& tag : sorted) {
        result += std::to_string(tag.size());
        result.push_back(':');
        result += tag;
    }
    return result;
}

bool unpack_tags(std::string_view packed, std::vector<std::string>& tags) {
    std::size_t position = 0;
    const auto read_size = [&packed, &position](std::size_t& result) {
        const std::size_t separator = packed.find(':', position);
        if (separator == std::string_view::npos || separator == position) {
            return false;
        }
        const char* begin = packed.data() + position;
        const char* end = packed.data() + separator;
        const auto parsed = std::from_chars(begin, end, result);
        if (parsed.ec != std::errc{} || parsed.ptr != end) {
            return false;
        }
        position = separator + 1;
        return true;
    };

    std::size_t count = 0;
    if (!read_size(count) || count > packed.size()) {
        return false;
    }

    tags.clear();
    tags.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::size_t length = 0;
        if (!read_size(length) || length == 0 ||
            length > packed.size() - position) {
            return false;
        }
        tags.emplace_back(packed.substr(position, length));
        position += length;
    }
    if (position != packed.size()) {
        return false;
    }
    tags = canonical_tags(tags);
    return true;
}

bool parse_bool(std::string_view value, bool& result) {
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

std::optional<double> parse_double(std::string_view value) {
    double result = 0.0;
    const auto parsed = std::from_chars(
        value.data(), value.data() + value.size(), result,
        std::chars_format::general);
    if (parsed.ec != std::errc{} ||
        parsed.ptr != value.data() + value.size() ||
        !std::isfinite(result)) {
        return std::nullopt;
    }
    return result;
}

std::string format_double(double value) {
    std::array<char, 128> buffer{};
    const auto formatted = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(), value,
        std::chars_format::general,
        std::numeric_limits<double>::max_digits10);
    if (formatted.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer.data(), formatted.ptr);
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char raw : value) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ch >= 'A' && ch <= 'Z') {
            result.push_back(static_cast<char>(ch - 'A' + 'a'));
        } else {
            result.push_back(static_cast<char>(ch));
        }
    }
    return result;
}

bool text_matches(const Record& record, std::string_view text) {
    if (text.empty()) {
        return true;
    }
    const std::string needle = lower_ascii(text);
    const auto contains = [&needle](std::string_view value) {
        return lower_ascii(value).find(needle) != std::string::npos;
    };

    if (contains(record.id) || contains(record.source_url) ||
        contains(record.author) || contains(record.exact_license) ||
        contains(record.verification_date) || contains(record.category) ||
        contains(record.sha256) || contains(license_token(record.license_kind)) ||
        contains(status_token(record.ingestion_status))) {
        return true;
    }
    return std::any_of(record.tags.begin(), record.tags.end(), contains);
}

int compare_string(std::string_view left, std::string_view right) {
    if (left < right) {
        return -1;
    }
    if (right < left) {
        return 1;
    }
    return 0;
}

int compare_primary(const Record& left, const Record& right, SortField field) {
    switch (field) {
    case SortField::id:
        return compare_string(left.id, right.id);
    case SortField::category:
        return compare_string(left.category, right.category);
    case SortField::author:
        return compare_string(left.author, right.author);
    case SortField::duration_seconds:
        if (left.duration_seconds < right.duration_seconds) {
            return -1;
        }
        if (right.duration_seconds < left.duration_seconds) {
            return 1;
        }
        return 0;
    case SortField::verification_date:
        return compare_string(left.verification_date, right.verification_date);
    case SortField::ingestion_status:
        return compare_string(status_token(left.ingestion_status),
                              status_token(right.ingestion_status));
    }
    return 0;
}

void set_error(std::string* error, std::string value) {
    if (error != nullptr) {
        *error = std::move(value);
    }
}

} // namespace

GateResult evaluate(const Record& record) {
    if (record.id.empty()) {
        return {false, "missing record id"};
    }
    if (!record.source_url.starts_with("https://") &&
        !record.source_url.starts_with("http://")) {
        return {false, "missing or invalid source URL"};
    }
    if (record.author.empty()) {
        return {false, "missing author"};
    }
    if (record.exact_license.empty()) {
        return {false, "missing exact license"};
    }
    if (!record.license_verified || !valid_date(record.verification_date)) {
        return {false, "license verification is missing or invalid"};
    }
    if (!is_open_license(record.license_kind)) {
        return {false, "license is not verified CC or free"};
    }
    if (record.category.empty()) {
        return {false, "missing category"};
    }
    if (!std::isfinite(record.duration_seconds) ||
        record.duration_seconds <= 0.0) {
        return {false, "duration must be positive"};
    }
    if (!record.download_permission_verified) {
        return {false, "download permission is not verified"};
    }
    if (!record.download_permitted) {
        return {false, "download is not permitted"};
    }
    if ((record.ingestion_status == IngestionStatus::downloaded ||
         record.ingestion_status == IngestionStatus::ingested) &&
        !valid_sha256(record.sha256)) {
        return {false, "downloaded content needs a valid SHA-256"};
    }
    return {true, "eligible"};
}

std::string encode(const Record& record) {
    const std::array<std::string, kFieldCount> fields{
        "LPG1",
        record.id,
        record.source_url,
        record.author,
        record.exact_license,
        std::string(license_token(record.license_kind)),
        record.license_verified ? "1" : "0",
        record.verification_date,
        format_double(record.duration_seconds),
        record.category,
        std::string(status_token(record.ingestion_status)),
        record.sha256,
        record.download_permitted ? "1" : "0",
        record.download_permission_verified ? "1" : "0",
        record.authorization_claimed ? "1" : "0",
        pack_tags(record.tags)};

    std::string result;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) {
            result.push_back('|');
        }
        result += percent_encode(fields[i]);
    }
    return result;
}

std::optional<Record> decode(std::string_view encoded, std::string* error) {
    set_error(error, {});
    const auto encoded_fields = split_fields(encoded);
    if (encoded_fields.size() != kFieldCount) {
        set_error(error, "wrong field count");
        return std::nullopt;
    }

    std::vector<std::string> fields;
    fields.reserve(kFieldCount);
    for (const auto field : encoded_fields) {
        auto decoded = percent_decode(field);
        if (!decoded) {
            set_error(error, "invalid percent escape");
            return std::nullopt;
        }
        fields.push_back(std::move(*decoded));
    }

    if (fields[0] != "LPG1") {
        set_error(error, "unsupported record version");
        return std::nullopt;
    }

    const auto license = parse_license(fields[5]);
    const auto status = parse_status(fields[10]);
    const auto duration = parse_double(fields[8]);
    bool license_verified = false;
    bool download_permitted = false;
    bool permission_verified = false;
    bool authorization_claimed = false;
    if (!license || !status || !duration ||
        !parse_bool(fields[6], license_verified) ||
        !parse_bool(fields[12], download_permitted) ||
        !parse_bool(fields[13], permission_verified) ||
        !parse_bool(fields[14], authorization_claimed)) {
        set_error(error, "invalid enum, number, or boolean field");
        return std::nullopt;
    }

    Record record;
    record.id = fields[1];
    record.source_url = fields[2];
    record.author = fields[3];
    record.exact_license = fields[4];
    record.license_kind = *license;
    record.license_verified = license_verified;
    record.verification_date = fields[7];
    record.duration_seconds = *duration;
    record.category = fields[9];
    record.ingestion_status = *status;
    record.sha256 = fields[11];
    record.download_permitted = download_permitted;
    record.download_permission_verified = permission_verified;
    record.authorization_claimed = authorization_claimed;
    if (!unpack_tags(fields[15], record.tags)) {
        set_error(error, "invalid tag field");
        return std::nullopt;
    }
    return record;
}

bool Registry::insert(const Record& record) {
    if (record.id.empty() || !std::isfinite(record.duration_seconds)) {
        return false;
    }
    return records_.emplace(record.id, record).second;
}

bool Registry::upsert(const Record& record) {
    if (record.id.empty() || !std::isfinite(record.duration_seconds)) {
        return false;
    }
    records_[record.id] = record;
    return true;
}

bool Registry::erase(std::string_view id) {
    return records_.erase(std::string(id)) != 0;
}

const Record* Registry::find(std::string_view id) const {
    const auto found = records_.find(id);
    return found == records_.end() ? nullptr : &found->second;
}

std::size_t Registry::size() const {
    return records_.size();
}

std::vector<Record> Registry::all() const {
    std::vector<Record> result;
    result.reserve(records_.size());
    for (const auto& [id, record] : records_) {
        static_cast<void>(id);
        result.push_back(record);
    }
    return result;
}

std::size_t Registry::merge_from(const Registry& other) {
    if (this == &other) {
        return 0;
    }
    std::size_t merged = 0;
    for (const auto& [id, record] : other.records_) {
        static_cast<void>(id);
        if (upsert(record)) {
            ++merged;
        }
    }
    return merged;
}

Statistics Registry::statistics() const {
    Statistics result;
    for (const auto& [id, record] : records_) {
        static_cast<void>(id);
        if (!std::isfinite(record.duration_seconds) ||
            record.duration_seconds <= 0.0) {
            continue;
        }
        const double hours = record.duration_seconds / 3600.0;
        result.total_hours += hours;
        if (!record.category.empty()) {
            result.category_hours[record.category] += hours;
        }
    }
    return result;
}

std::vector<Record> Registry::search(const SearchQuery& query) const {
    std::vector<Record> result;
    for (const auto& [id, record] : records_) {
        static_cast<void>(id);
        if (!text_matches(record, query.text)) {
            continue;
        }
        if (query.category && record.category != *query.category) {
            continue;
        }
        if (query.license_kind &&
            record.license_kind != *query.license_kind) {
            continue;
        }
        if (query.ingestion_status &&
            record.ingestion_status != *query.ingestion_status) {
            continue;
        }
        if (query.ingestible &&
            evaluate(record).ingestible != *query.ingestible) {
            continue;
        }
        result.push_back(record);
    }

    std::sort(result.begin(), result.end(), [&query](const Record& left,
                                                     const Record& right) {
        const int order = compare_primary(left, right, query.sort_by);
        if (order == 0) {
            return left.id < right.id;
        }
        return query.descending ? order > 0 : order < 0;
    });
    return result;
}

bool Registry::save_preset(const Preset& preset) {
    if (preset.name.empty()) {
        return false;
    }
    presets_[preset.name] = preset;
    return true;
}

std::vector<Record> Registry::search_preset(std::string_view name) const {
    const auto found = presets_.find(name);
    if (found == presets_.end()) {
        return {};
    }
    return search(found->second.query);
}

bool Registry::save_template(const Template& value) {
    if (value.name.empty()) {
        return false;
    }
    Template normalized = value;
    normalized.default_tags = canonical_tags(value.default_tags);
    templates_[normalized.name] = std::move(normalized);
    return true;
}

std::optional<Record> Registry::apply_template(std::string_view name,
                                               Record record) const {
    const auto found = templates_.find(name);
    if (found == templates_.end()) {
        return std::nullopt;
    }
    const Template& value = found->second;
    if (record.category.empty()) {
        record.category = value.category;
    }
    if (record.license_kind == LicenseKind::unknown) {
        record.license_kind = value.license_kind;
    }
    record.tags.insert(record.tags.end(), value.default_tags.begin(),
                       value.default_tags.end());
    record.tags = canonical_tags(record.tags);
    return record;
}

std::string Registry::export_all() const {
    std::string result;
    for (const auto& [id, record] : records_) {
        static_cast<void>(id);
        if (!result.empty()) {
            result.push_back('\n');
        }
        result += encode(record);
    }
    return result;
}

bool Registry::import_all(std::string_view encoded, ImportMode mode,
                          std::string* error) {
    set_error(error, {});
    RecordMap parsed;
    std::size_t position = 0;
    while (position < encoded.size()) {
        const std::size_t newline = encoded.find('\n', position);
        const std::size_t end = newline == std::string_view::npos
                                    ? encoded.size()
                                    : newline;
        std::string_view line = encoded.substr(position, end - position);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty()) {
            set_error(error, "empty record line");
            return false;
        }

        auto record = decode(line, error);
        if (!record) {
            return false;
        }
        if (record->id.empty() || !std::isfinite(record->duration_seconds)) {
            set_error(error, "record has invalid registry key or duration");
            return false;
        }
        if (!parsed.emplace(record->id, std::move(*record)).second) {
            set_error(error, "duplicate id in import");
            return false;
        }

        if (newline == std::string_view::npos) {
            position = encoded.size();
        } else {
            position = newline + 1;
        }
    }

    if (mode == ImportMode::replace) {
        records_ = std::move(parsed);
        return true;
    }
    for (const auto& [id, record] : parsed) {
        static_cast<void>(id);
        if (!upsert(record)) {
            set_error(error, "record could not be added");
            return false;
        }
    }
    return true;
}

} // namespace lumen::provgate
