#include "lumen/showrobust/showrobust.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <string>
#include <utility>

namespace lumen::showrobust {
namespace {

constexpr std::size_t kHardMaxFileBytes = 64U * 1024U * 1024U;
constexpr std::size_t kHardMaxTextBytes = 4096U;
constexpr std::uint32_t kHardMaxCues = 1'000'000U;

Issue make_issue(ErrorCode code, Severity severity, Field field,
                 std::size_t offset, std::optional<std::size_t> record_index,
                 RecoveryAction recovery) {
    return Issue{code, severity, field, offset, record_index, recovery};
}

std::vector<Issue> profile_issues(const Profile& profile) {
    const bool invalid =
        profile.max_file_bytes < kHeaderSize ||
        profile.max_file_bytes > kHardMaxFileBytes ||
        profile.max_title_bytes == 0U ||
        profile.max_title_bytes > kHardMaxTextBytes ||
        profile.max_cues > kHardMaxCues ||
        profile.max_cue_name_bytes == 0U ||
        profile.max_cue_name_bytes > kHardMaxTextBytes ||
        profile.max_duration_ms == 0U;

    if (!invalid) {
        return {};
    }

    return {make_issue(ErrorCode::invalid_profile, Severity::fatal,
                       Field::profile, 0U, std::nullopt,
                       RecoveryAction::reject)};
}

bool valid_utf8(std::string_view text) {
    std::size_t index = 0U;

    while (index < text.size()) {
        const auto lead = static_cast<unsigned char>(text[index]);
        if (lead <= 0x7FU) {
            ++index;
            continue;
        }

        std::uint32_t code_point = 0U;
        std::uint32_t minimum = 0U;
        std::size_t continuation_count = 0U;

        if (lead >= 0xC2U && lead <= 0xDFU) {
            code_point = static_cast<std::uint32_t>(lead & 0x1FU);
            minimum = 0x80U;
            continuation_count = 1U;
        } else if (lead >= 0xE0U && lead <= 0xEFU) {
            code_point = static_cast<std::uint32_t>(lead & 0x0FU);
            minimum = 0x800U;
            continuation_count = 2U;
        } else if (lead >= 0xF0U && lead <= 0xF4U) {
            code_point = static_cast<std::uint32_t>(lead & 0x07U);
            minimum = 0x10000U;
            continuation_count = 3U;
        } else {
            return false;
        }

        if (continuation_count > text.size() - index - 1U) {
            return false;
        }

        for (std::size_t step = 1U; step <= continuation_count; ++step) {
            const auto byte = static_cast<unsigned char>(text[index + step]);
            if ((byte & 0xC0U) != 0x80U) {
                return false;
            }
            code_point = (code_point << 6U) |
                         static_cast<std::uint32_t>(byte & 0x3FU);
        }

        if (code_point < minimum ||
            (code_point >= 0xD800U && code_point <= 0xDFFFU) ||
            code_point > 0x10FFFFU) {
            return false;
        }

        index += continuation_count + 1U;
    }

    return true;
}

bool has_control_byte(std::string_view text) {
    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 0x20U || byte == 0x7FU) {
            return true;
        }
    }
    return false;
}

bool append_text_issues(std::string_view text, std::size_t max_bytes,
                        ErrorCode empty_or_control_code, Field field,
                        std::size_t offset,
                        std::optional<std::size_t> record_index,
                        Severity severity, RecoveryAction recovery,
                        std::vector<Issue>& issues) {
    if (!valid_utf8(text)) {
        issues.push_back(make_issue(ErrorCode::invalid_utf8, severity, field,
                                    offset, record_index, recovery));
        return false;
    }

    bool valid = true;
    if (text.size() > max_bytes) {
        issues.push_back(make_issue(ErrorCode::text_too_long, severity, field,
                                    offset, record_index, recovery));
        valid = false;
    }
    if (text.empty() || has_control_byte(text)) {
        issues.push_back(make_issue(empty_or_control_code, severity, field,
                                    offset, record_index, recovery));
        valid = false;
    }
    return valid;
}

std::uint32_t crc32(const std::vector<std::uint8_t>& bytes,
                    std::size_t start, std::size_t count) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (std::size_t index = start; index < start + count; ++index) {
        crc ^= static_cast<std::uint32_t>(bytes[index]);
        for (unsigned int bit = 0U; bit < 8U; ++bit) {
            const std::uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1U) ^ (0xEDB88320U & mask);
        }
    }
    return crc ^ 0xFFFFFFFFU;
}

void append_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void append_text(std::vector<std::uint8_t>& bytes, std::string_view text) {
    for (const char character : text) {
        bytes.push_back(
            static_cast<std::uint8_t>(static_cast<unsigned char>(character)));
    }
}

class Reader {
public:
    Reader(const std::vector<std::uint8_t>& bytes, std::size_t start,
           std::size_t end)
        : bytes_(bytes), position_(start), end_(end) {}

    std::size_t position() const noexcept {
        return position_;
    }

    std::size_t remaining() const noexcept {
        return end_ - position_;
    }

    bool read_u16(std::uint16_t& value) {
        if (remaining() < 2U) {
            return false;
        }

        const std::uint32_t low = bytes_[position_];
        const std::uint32_t high = bytes_[position_ + 1U];
        value = static_cast<std::uint16_t>(low | (high << 8U));
        position_ += 2U;
        return true;
    }

    bool read_u32(std::uint32_t& value) {
        if (remaining() < 4U) {
            return false;
        }

        value = static_cast<std::uint32_t>(bytes_[position_]) |
                (static_cast<std::uint32_t>(bytes_[position_ + 1U]) << 8U) |
                (static_cast<std::uint32_t>(bytes_[position_ + 2U]) << 16U) |
                (static_cast<std::uint32_t>(bytes_[position_ + 3U]) << 24U);
        position_ += 4U;
        return true;
    }

    bool read_bytes(std::size_t count, std::string& text) {
        if (count > remaining()) {
            return false;
        }

        text.assign(reinterpret_cast<const char*>(bytes_.data() + position_),
                    count);
        position_ += count;
        return true;
    }

private:
    const std::vector<std::uint8_t>& bytes_;
    std::size_t position_;
    std::size_t end_;
};

}  // namespace

bool EncodeResult::ok() const noexcept {
    return !bytes.empty() && issues.empty();
}

bool DecodeResult::accepted() const noexcept {
    return show.has_value();
}

std::vector<Issue> validate_show(const Show& show, const Profile& profile) {
    auto issues = profile_issues(profile);
    if (!issues.empty()) {
        return issues;
    }

    append_text_issues(show.title, profile.max_title_bytes,
                       ErrorCode::invalid_title, Field::title, 0U,
                       std::nullopt, Severity::error, RecoveryAction::reject,
                       issues);

    if (show.cues.size() > profile.max_cues) {
        issues.push_back(make_issue(ErrorCode::cue_count_limit,
                                    Severity::error, Field::cue_count, 0U,
                                    std::nullopt, RecoveryAction::reject));
    }

    std::set<std::uint32_t> seen_ids;
    for (std::size_t index = 0U; index < show.cues.size(); ++index) {
        const Cue& cue = show.cues[index];

        if (cue.id == 0U) {
            issues.push_back(make_issue(ErrorCode::invalid_cue_id,
                                        Severity::error, Field::cue_id, 0U,
                                        index, RecoveryAction::reject));
        } else if (!seen_ids.insert(cue.id).second) {
            issues.push_back(make_issue(ErrorCode::duplicate_cue_id,
                                        Severity::error, Field::cue_id, 0U,
                                        index, RecoveryAction::reject));
        }

        append_text_issues(cue.name, profile.max_cue_name_bytes,
                           ErrorCode::invalid_cue_name, Field::cue_name, 0U,
                           index, Severity::error, RecoveryAction::reject,
                           issues);

        if (cue.duration_ms == 0U ||
            cue.duration_ms > profile.max_duration_ms) {
            issues.push_back(make_issue(ErrorCode::invalid_duration,
                                        Severity::error, Field::cue_duration,
                                        0U, index, RecoveryAction::reject));
        }
    }

    return issues;
}

EncodeResult encode(const Show& show, const Profile& profile) {
    EncodeResult result;
    result.issues = validate_show(show, profile);
    if (!result.issues.empty()) {
        return result;
    }

    std::size_t total_size = kHeaderSize;
    const auto include_size = [&total_size, &profile](std::size_t amount) {
        if (amount > profile.max_file_bytes - total_size) {
            return false;
        }
        total_size += amount;
        return true;
    };

    if (!include_size(2U) || !include_size(show.title.size()) ||
        !include_size(4U)) {
        result.issues.push_back(make_issue(
            ErrorCode::file_too_large, Severity::error, Field::file, 0U,
            std::nullopt, RecoveryAction::reject));
        return result;
    }

    for (const Cue& cue : show.cues) {
        if (!include_size(4U) || !include_size(2U) ||
            !include_size(cue.name.size()) || !include_size(4U)) {
            result.issues.push_back(make_issue(
                ErrorCode::file_too_large, Severity::error, Field::file, 0U,
                std::nullopt, RecoveryAction::reject));
            return result;
        }
    }

    std::vector<std::uint8_t> payload;
    payload.reserve(total_size - kHeaderSize);
    append_u16(payload, static_cast<std::uint16_t>(show.title.size()));
    append_text(payload, show.title);
    append_u32(payload, static_cast<std::uint32_t>(show.cues.size()));

    for (const Cue& cue : show.cues) {
        append_u32(payload, cue.id);
        append_u16(payload, static_cast<std::uint16_t>(cue.name.size()));
        append_text(payload, cue.name);
        append_u32(payload, cue.duration_ms);
    }

    result.bytes.reserve(total_size);
    for (const char character : kMagic) {
        result.bytes.push_back(
            static_cast<std::uint8_t>(static_cast<unsigned char>(character)));
    }
    append_u16(result.bytes, kFormatVersion);
    append_u16(result.bytes, 0U);
    append_u32(result.bytes, static_cast<std::uint32_t>(payload.size()));
    append_u32(result.bytes, crc32(payload, 0U, payload.size()));
    result.bytes.insert(result.bytes.end(), payload.begin(), payload.end());
    return result;
}

DecodeResult decode(const std::vector<std::uint8_t>& bytes,
                   const Profile& profile) {
    DecodeResult result;
    result.issues = profile_issues(profile);
    if (!result.issues.empty()) {
        return result;
    }

    const auto reject = [&result](ErrorCode code, Field field,
                                  std::size_t offset) {
        result.issues.push_back(make_issue(code, Severity::fatal, field,
                                           offset, std::nullopt,
                                           RecoveryAction::reject));
    };

    if (bytes.empty()) {
        reject(ErrorCode::empty_file, Field::file, 0U);
        return result;
    }
    if (bytes.size() > profile.max_file_bytes) {
        reject(ErrorCode::file_too_large, Field::file, 0U);
        return result;
    }
    if (bytes.size() < kHeaderSize) {
        reject(ErrorCode::truncated_header, Field::header, bytes.size());
        return result;
    }

    Reader header(bytes, 0U, kHeaderSize);
    std::string magic;
    std::uint16_t version = 0U;
    std::uint16_t flags = 0U;
    std::uint32_t payload_length = 0U;
    std::uint32_t expected_checksum = 0U;
    const bool header_ok =
        header.read_bytes(4U, magic) && header.read_u16(version) &&
        header.read_u16(flags) && header.read_u32(payload_length) &&
        header.read_u32(expected_checksum);

    if (!header_ok) {
        reject(ErrorCode::truncated_header, Field::header, header.position());
        return result;
    }
    if (std::string_view(magic) != kMagic) {
        reject(ErrorCode::bad_magic, Field::header, 0U);
        return result;
    }
    if (version != kFormatVersion) {
        reject(ErrorCode::unsupported_version, Field::header, 4U);
        return result;
    }
    if (flags != 0U) {
        reject(ErrorCode::unsupported_flags, Field::header, 6U);
        return result;
    }

    const std::size_t available_payload = bytes.size() - kHeaderSize;
    if (static_cast<std::size_t>(payload_length) > available_payload) {
        reject(ErrorCode::payload_truncated, Field::payload, bytes.size());
        return result;
    }
    if (static_cast<std::size_t>(payload_length) < available_payload) {
        reject(ErrorCode::trailing_data,
               Field::file, kHeaderSize + static_cast<std::size_t>(payload_length));
        return result;
    }

    if (crc32(bytes, kHeaderSize, payload_length) != expected_checksum) {
        reject(ErrorCode::checksum_mismatch, Field::payload, 12U);
        return result;
    }

    const std::size_t payload_end =
        kHeaderSize + static_cast<std::size_t>(payload_length);
    Reader reader(bytes, kHeaderSize, payload_end);

    std::uint16_t title_length = 0U;
    if (!reader.read_u16(title_length)) {
        reject(ErrorCode::truncated_payload, Field::title, reader.position());
        return result;
    }

    const std::size_t title_offset = reader.position();
    std::string title;
    if (!reader.read_bytes(title_length, title)) {
        reject(ErrorCode::truncated_payload, Field::title, title_offset);
        return result;
    }
    if (!append_text_issues(title, profile.max_title_bytes,
                            ErrorCode::invalid_title, Field::title,
                            title_offset, std::nullopt, Severity::error,
                            RecoveryAction::reject, result.issues)) {
        return result;
    }

    std::uint32_t cue_count = 0U;
    if (!reader.read_u32(cue_count)) {
        reject(ErrorCode::truncated_payload, Field::cue_count,
               reader.position());
        return result;
    }
    if (cue_count > profile.max_cues) {
        reject(ErrorCode::cue_count_limit, Field::cue_count,
               reader.position() - 4U);
        return result;
    }

    Show decoded_show{std::move(title), {}};
    std::set<std::uint32_t> retained_ids;
    bool recovered = false;
    bool fatal_cue_error = false;

    const auto truncated_record = [&](std::size_t offset,
                                      std::size_t record_index) {
        const bool can_salvage =
            profile.salvage_truncated_records && !fatal_cue_error;
        result.issues.push_back(make_issue(
            ErrorCode::truncated_record,
            can_salvage ? Severity::warning : Severity::fatal,
            Field::payload, offset, record_index,
            can_salvage ? RecoveryAction::accept_read_only_partial
                        : RecoveryAction::reject));

        if (can_salvage) {
            result.show = std::move(decoded_show);
            result.recovered = true;
            result.read_only = true;
        }
    };

    for (std::uint32_t index = 0U; index < cue_count; ++index) {
        const std::size_t record_index = static_cast<std::size_t>(index);
        const std::size_t record_start = reader.position();

        const std::size_t id_offset = reader.position();
        std::uint32_t id = 0U;
        if (!reader.read_u32(id)) {
            truncated_record(reader.position(), record_index);
            return result;
        }

        std::uint16_t name_length = 0U;
        if (!reader.read_u16(name_length)) {
            truncated_record(reader.position(), record_index);
            return result;
        }

        const std::size_t name_offset = reader.position();
        std::string name;
        if (!reader.read_bytes(name_length, name)) {
            truncated_record(name_offset, record_index);
            return result;
        }

        const std::size_t duration_offset = reader.position();
        std::uint32_t duration_ms = 0U;
        if (!reader.read_u32(duration_ms)) {
            truncated_record(reader.position(), record_index);
            return result;
        }

        bool invalid = false;
        const Severity cue_severity = profile.recover_invalid_cues
                                          ? Severity::warning
                                          : Severity::error;
        const RecoveryAction cue_recovery =
            profile.recover_invalid_cues ? RecoveryAction::drop_record
                                         : RecoveryAction::reject;

        if (id == 0U) {
            result.issues.push_back(make_issue(
                ErrorCode::invalid_cue_id, cue_severity, Field::cue_id,
                id_offset, record_index, cue_recovery));
            invalid = true;
        } else if (retained_ids.find(id) != retained_ids.end()) {
            result.issues.push_back(make_issue(
                ErrorCode::duplicate_cue_id, cue_severity, Field::cue_id,
                id_offset, record_index, cue_recovery));
            invalid = true;
        }

        if (!append_text_issues(name, profile.max_cue_name_bytes,
                                ErrorCode::invalid_cue_name, Field::cue_name,
                                name_offset, record_index, cue_severity,
                                cue_recovery, result.issues)) {
            invalid = true;
        }

        if (duration_ms == 0U ||
            duration_ms > profile.max_duration_ms) {
            result.issues.push_back(make_issue(
                ErrorCode::invalid_duration, cue_severity,
                Field::cue_duration, duration_offset, record_index,
                cue_recovery));
            invalid = true;
        }

        if (invalid) {
            if (profile.recover_invalid_cues) {
                recovered = true;
            } else {
                fatal_cue_error = true;
            }
            continue;
        }

        retained_ids.insert(id);
        decoded_show.cues.push_back(
            Cue{id, std::move(name), duration_ms});

        (void)record_start;
    }

    if (reader.remaining() != 0U) {
        reject(ErrorCode::trailing_payload, Field::payload,
               reader.position());
        return result;
    }
    if (fatal_cue_error) {
        return result;
    }

    result.show = std::move(decoded_show);
    result.recovered = recovered;
    result.read_only = recovered;
    return result;
}

std::string_view code_name(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::invalid_profile: return "invalid_profile";
        case ErrorCode::empty_file: return "empty_file";
        case ErrorCode::file_too_large: return "file_too_large";
        case ErrorCode::truncated_header: return "truncated_header";
        case ErrorCode::bad_magic: return "bad_magic";
        case ErrorCode::unsupported_version: return "unsupported_version";
        case ErrorCode::unsupported_flags: return "unsupported_flags";
        case ErrorCode::payload_truncated: return "payload_truncated";
        case ErrorCode::trailing_data: return "trailing_data";
        case ErrorCode::checksum_mismatch: return "checksum_mismatch";
        case ErrorCode::truncated_payload: return "truncated_payload";
        case ErrorCode::trailing_payload: return "trailing_payload";
        case ErrorCode::invalid_title: return "invalid_title";
        case ErrorCode::invalid_utf8: return "invalid_utf8";
        case ErrorCode::text_too_long: return "text_too_long";
        case ErrorCode::cue_count_limit: return "cue_count_limit";
        case ErrorCode::invalid_cue_id: return "invalid_cue_id";
        case ErrorCode::duplicate_cue_id: return "duplicate_cue_id";
        case ErrorCode::invalid_cue_name: return "invalid_cue_name";
        case ErrorCode::invalid_duration: return "invalid_duration";
        case ErrorCode::truncated_record: return "truncated_record";
    }
    return "unknown_error";
}

}  // namespace lumen::showrobust
