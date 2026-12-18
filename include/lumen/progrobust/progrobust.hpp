#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::progrobust {

inline constexpr std::uint16_t profile_version = 1;
inline constexpr std::size_t max_identifier_bytes = 64;
inline constexpr std::size_t max_selections = 4096;
inline constexpr std::size_t max_entries = 4096;
inline constexpr std::size_t max_profile_bytes = 1'048'576;

struct Entry {
    std::string fixture_id;
    std::string parameter_id;
    std::uint32_t value{};

    friend bool operator==(const Entry&, const Entry&) = default;
};

struct ProgrammerState {
    std::vector<std::string> selected_fixtures;
    std::vector<Entry> entries;

    friend bool operator==(const ProgrammerState&, const ProgrammerState&) = default;
};

enum class ErrorCode {
    EmptyInput,
    ProfileTooLarge,
    BadMagic,
    UnsupportedVersion,
    TruncatedInput,
    TrailingData,
    ChecksumMismatch,
    TooManySelections,
    TooManyEntries,
    InvalidIdentifier,
    DuplicateSelection,
    DuplicateEntry,
    ValueOutOfRange
};

struct Issue {
    ErrorCode code{};
    std::size_t index{};
    std::string field;
};

struct ValidationReport {
    std::vector<Issue> issues;

    [[nodiscard]] bool ok() const noexcept { return issues.empty(); }
};

[[nodiscard]] std::string_view error_name(ErrorCode code) noexcept;
[[nodiscard]] bool is_identifier(std::string_view value) noexcept;
[[nodiscard]] ValidationReport validate(const ProgrammerState& state);

enum class RecoveryPolicy {
    Strict,
    DropInvalid,
    ClampAndDrop,
    ResetOnAnyError
};

enum class RecoveryAction {
    DroppedSelection,
    DroppedEntry,
    ClampedValue,
    ResetState
};

struct RecoveryEvent {
    RecoveryAction action{};
    std::size_t index{};
    ErrorCode cause{};
};

struct RecoveryResult {
    ProgrammerState state;
    std::vector<Issue> issues;  // Original validation issues.
    std::vector<RecoveryEvent> events;
    bool accepted{};
    bool changed{};
};

[[nodiscard]] std::string_view recovery_action_name(RecoveryAction action) noexcept;
[[nodiscard]] RecoveryResult recover(
    const ProgrammerState& state,
    RecoveryPolicy policy = RecoveryPolicy::Strict);

struct EncodeResult {
    std::optional<std::vector<std::uint8_t>> bytes;
    ValidationReport validation;

    [[nodiscard]] bool ok() const noexcept { return bytes.has_value(); }
};

struct DecodeResult {
    std::optional<ProgrammerState> state;
    std::vector<Issue> issues;

    [[nodiscard]] bool ok() const noexcept { return state.has_value(); }
};

// LPRB v1 is little-endian: magic, version, selection count, entry count,
// length-prefixed selections, length-prefixed entry identifiers and uint32
// values, followed by CRC-32/ISO-HDLC over all preceding bytes.
[[nodiscard]] EncodeResult encode_profile(const ProgrammerState& state);
[[nodiscard]] DecodeResult decode_profile(std::span<const std::uint8_t> bytes);

}  // namespace lumen::progrobust
