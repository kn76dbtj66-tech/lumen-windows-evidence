#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::showrobust {

inline constexpr std::uint16_t kFormatVersion = 1;
inline constexpr std::size_t kHeaderSize = 16;
inline constexpr std::string_view kMagic = "LUMN";
inline constexpr std::string_view kChecksumName = "CRC-32/ISO-HDLC";

// V1 stores a UTF-8 title and ordered cue records in a little-endian payload.
struct Cue {
    std::uint32_t id{};
    std::string name;
    std::uint32_t duration_ms{};

    bool operator==(const Cue&) const = default;
};

struct Show {
    std::string title;
    std::vector<Cue> cues;

    bool operator==(const Show&) const = default;
};

struct Profile {
    std::size_t max_file_bytes{4U * 1024U * 1024U};
    std::size_t max_title_bytes{256U};
    std::uint32_t max_cues{100'000U};
    std::size_t max_cue_name_bytes{256U};
    std::uint32_t max_duration_ms{86'400'000U};

    bool recover_invalid_cues{true};
    bool salvage_truncated_records{false};
};

enum class Severity {
    warning,
    error,
    fatal
};

enum class Field {
    file,
    header,
    title,
    cue_count,
    cue_id,
    cue_name,
    cue_duration,
    payload,
    profile
};

enum class ErrorCode {
    invalid_profile,
    empty_file,
    file_too_large,
    truncated_header,
    bad_magic,
    unsupported_version,
    unsupported_flags,
    payload_truncated,
    trailing_data,
    checksum_mismatch,
    truncated_payload,
    trailing_payload,
    invalid_title,
    invalid_utf8,
    text_too_long,
    cue_count_limit,
    invalid_cue_id,
    duplicate_cue_id,
    invalid_cue_name,
    invalid_duration,
    truncated_record
};

enum class RecoveryAction {
    reject,
    drop_record,
    accept_read_only_partial
};

struct Issue {
    ErrorCode code{};
    Severity severity{};
    Field field{};
    std::size_t offset{};
    std::optional<std::size_t> record_index;
    RecoveryAction recovery{};
};

struct EncodeResult {
    std::vector<std::uint8_t> bytes;
    std::vector<Issue> issues;

    bool ok() const noexcept;
};

struct DecodeResult {
    std::optional<Show> show;
    std::vector<Issue> issues;
    bool recovered{};
    bool read_only{};

    bool accepted() const noexcept;
};

std::vector<Issue> validate_show(const Show& show, const Profile& profile = {});
EncodeResult encode(const Show& show, const Profile& profile = {});
DecodeResult decode(const std::vector<std::uint8_t>& bytes,
                   const Profile& profile = {});

std::string_view code_name(ErrorCode code) noexcept;

}  // namespace lumen::showrobust
