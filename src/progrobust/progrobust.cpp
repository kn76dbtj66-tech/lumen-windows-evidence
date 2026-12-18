#include "lumen/progrobust/progrobust.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <string>
#include <utility>

namespace lumen::progrobust {
namespace {

constexpr std::uint32_t maximum_value = 65535U;
constexpr std::uint32_t crc_polynomial = 0xEDB88320U;

Issue make_issue(ErrorCode code, std::size_t index, std::string field) {
    return Issue{code, index, std::move(field)};
}

std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const auto byte : bytes) {
        crc ^= static_cast<std::uint32_t>(byte);
        for (unsigned int bit = 0; bit < 8U; ++bit) {
            const bool low_bit_set = (crc & 1U) != 0U;
            crc >>= 1U;
            if (low_bit_set) {
                crc ^= crc_polynomial;
            }
        }
    }
    return ~crc;
}

void append_u8(std::vector<std::uint8_t>& bytes, std::uint8_t value) {
    bytes.push_back(value);
}

void append_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (unsigned int shift = 0; shift < 32U; shift += 8U) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

bool read_u8(
    std::span<const std::uint8_t> bytes,
    std::size_t& position,
    std::size_t end,
    std::uint8_t& value) noexcept {
    if (position >= end) {
        return false;
    }
    value = bytes[position++];
    return true;
}

bool read_u32(
    std::span<const std::uint8_t> bytes,
    std::size_t& position,
    std::size_t end,
    std::uint32_t& value) noexcept {
    if (position > end || end - position < 4U) {
        return false;
    }
    value = static_cast<std::uint32_t>(bytes[position]) |
            (static_cast<std::uint32_t>(bytes[position + 1U]) << 8U) |
            (static_cast<std::uint32_t>(bytes[position + 2U]) << 16U) |
            (static_cast<std::uint32_t>(bytes[position + 3U]) << 24U);
    position += 4U;
    return true;
}

bool read_string(
    std::span<const std::uint8_t> bytes,
    std::size_t& position,
    std::size_t end,
    std::uint8_t length,
    std::string& value) {
    const auto count = static_cast<std::size_t>(length);
    if (position > end || count > end - position) {
        return false;
    }
    value.clear();
    value.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        value.push_back(static_cast<char>(bytes[position++]));
    }
    return true;
}

DecodeResult decode_failure(ErrorCode code, std::string field) {
    DecodeResult result;
    result.issues.push_back(make_issue(code, 0U, std::move(field)));
    return result;
}

bool has_identifier_pair(
    const std::set<std::pair<std::string, std::string>>& seen,
    const Entry& entry) {
    return seen.contains({entry.fixture_id, entry.parameter_id});
}

}  // namespace

std::string_view error_name(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::EmptyInput:
            return "empty input";
        case ErrorCode::ProfileTooLarge:
            return "profile too large";
        case ErrorCode::BadMagic:
            return "bad magic";
        case ErrorCode::UnsupportedVersion:
            return "unsupported version";
        case ErrorCode::TruncatedInput:
            return "truncated input";
        case ErrorCode::TrailingData:
            return "trailing data";
        case ErrorCode::ChecksumMismatch:
            return "checksum mismatch";
        case ErrorCode::TooManySelections:
            return "too many selections";
        case ErrorCode::TooManyEntries:
            return "too many entries";
        case ErrorCode::InvalidIdentifier:
            return "invalid identifier";
        case ErrorCode::DuplicateSelection:
            return "duplicate selection";
        case ErrorCode::DuplicateEntry:
            return "duplicate entry";
        case ErrorCode::ValueOutOfRange:
            return "value out of range";
    }
    return "unknown error";
}

bool is_identifier(std::string_view value) noexcept {
    if (value.empty() || value.size() > max_identifier_bytes) {
        return false;
    }
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        const bool allowed =
            (byte >= static_cast<unsigned char>('A') &&
             byte <= static_cast<unsigned char>('Z')) ||
            (byte >= static_cast<unsigned char>('a') &&
             byte <= static_cast<unsigned char>('z')) ||
            (byte >= static_cast<unsigned char>('0') &&
             byte <= static_cast<unsigned char>('9')) ||
            byte == static_cast<unsigned char>('_') ||
            byte == static_cast<unsigned char>('-') ||
            byte == static_cast<unsigned char>('.');
        if (!allowed) {
            return false;
        }
    }
    return true;
}

ValidationReport validate(const ProgrammerState& state) {
    ValidationReport report;

    if (state.selected_fixtures.size() > max_selections) {
        report.issues.push_back(
            make_issue(ErrorCode::TooManySelections, state.selected_fixtures.size(),
                       "selected_fixtures"));
    }
    if (state.entries.size() > max_entries) {
        report.issues.push_back(
            make_issue(ErrorCode::TooManyEntries, state.entries.size(), "entries"));
    }
    if (!report.ok()) {
        return report;
    }

    std::set<std::string> seen_selections;
    for (std::size_t i = 0; i < state.selected_fixtures.size(); ++i) {
        const auto& fixture = state.selected_fixtures[i];
        if (!is_identifier(fixture)) {
            report.issues.push_back(
                make_issue(ErrorCode::InvalidIdentifier, i, "selected_fixtures"));
            continue;
        }
        if (!seen_selections.insert(fixture).second) {
            report.issues.push_back(
                make_issue(ErrorCode::DuplicateSelection, i, "selected_fixtures"));
        }
    }

    std::set<std::pair<std::string, std::string>> seen_entries;
    for (std::size_t i = 0; i < state.entries.size(); ++i) {
        const auto& entry = state.entries[i];
        bool valid_identifiers = true;
        if (!is_identifier(entry.fixture_id)) {
            report.issues.push_back(make_issue(ErrorCode::InvalidIdentifier, i, "fixture_id"));
            valid_identifiers = false;
        }
        if (!is_identifier(entry.parameter_id)) {
            report.issues.push_back(make_issue(ErrorCode::InvalidIdentifier, i, "parameter_id"));
            valid_identifiers = false;
        }
        if (entry.value > maximum_value) {
            report.issues.push_back(make_issue(ErrorCode::ValueOutOfRange, i, "value"));
        }
        if (!valid_identifiers) {
            continue;
        }
        const auto key = std::make_pair(entry.fixture_id, entry.parameter_id);
        if (!seen_entries.insert(key).second) {
            report.issues.push_back(make_issue(ErrorCode::DuplicateEntry, i, "entries"));
        }
    }
    return report;
}

std::string_view recovery_action_name(RecoveryAction action) noexcept {
    switch (action) {
        case RecoveryAction::DroppedSelection:
            return "dropped selection";
        case RecoveryAction::DroppedEntry:
            return "dropped entry";
        case RecoveryAction::ClampedValue:
            return "clamped value";
        case RecoveryAction::ResetState:
            return "reset state";
    }
    return "unknown action";
}

RecoveryResult recover(const ProgrammerState& state, RecoveryPolicy policy) {
    RecoveryResult result;
    const auto report = validate(state);
    result.issues = report.issues;

    if (report.ok()) {
        result.state = state;
        result.accepted = true;
        return result;
    }

    if (policy == RecoveryPolicy::Strict) {
        result.state = state;
        return result;
    }

    result.changed = true;
    if (policy == RecoveryPolicy::ResetOnAnyError) {
        result.events.push_back(
            RecoveryEvent{RecoveryAction::ResetState, 0U, report.issues.front().code});
        result.accepted = true;
        return result;
    }

    if (state.selected_fixtures.size() > max_selections) {
        result.events.push_back(RecoveryEvent{
            RecoveryAction::DroppedSelection, max_selections, ErrorCode::TooManySelections});
    }
    if (state.entries.size() > max_entries) {
        result.events.push_back(
            RecoveryEvent{RecoveryAction::DroppedEntry, max_entries, ErrorCode::TooManyEntries});
    }

    std::set<std::string> seen_selections;
    const auto selection_count = std::min(state.selected_fixtures.size(), max_selections);
    for (std::size_t i = 0; i < static_cast<std::size_t>(selection_count); ++i) {
        const auto& fixture = state.selected_fixtures[i];
        if (!is_identifier(fixture)) {
            result.events.push_back(
                RecoveryEvent{RecoveryAction::DroppedSelection, i, ErrorCode::InvalidIdentifier});
            continue;
        }
        if (!seen_selections.insert(fixture).second) {
            result.events.push_back(
                RecoveryEvent{RecoveryAction::DroppedSelection, i, ErrorCode::DuplicateSelection});
            continue;
        }
        result.state.selected_fixtures.push_back(fixture);
    }

    std::set<std::pair<std::string, std::string>> seen_entries;
    const auto entry_count = std::min(state.entries.size(), max_entries);
    for (std::size_t i = 0; i < entry_count; ++i) {
        auto entry = state.entries[i];
        if (!is_identifier(entry.fixture_id) || !is_identifier(entry.parameter_id)) {
            result.events.push_back(
                RecoveryEvent{RecoveryAction::DroppedEntry, i, ErrorCode::InvalidIdentifier});
            continue;
        }
        if (entry.value > maximum_value) {
            if (policy == RecoveryPolicy::ClampAndDrop) {
                entry.value = maximum_value;
                result.events.push_back(
                    RecoveryEvent{RecoveryAction::ClampedValue, i, ErrorCode::ValueOutOfRange});
            } else {
                result.events.push_back(
                    RecoveryEvent{RecoveryAction::DroppedEntry, i, ErrorCode::ValueOutOfRange});
                continue;
            }
        }
        if (has_identifier_pair(seen_entries, entry)) {
            result.events.push_back(
                RecoveryEvent{RecoveryAction::DroppedEntry, i, ErrorCode::DuplicateEntry});
            continue;
        }
        seen_entries.emplace(entry.fixture_id, entry.parameter_id);
        result.state.entries.push_back(std::move(entry));
    }

    std::sort(result.state.selected_fixtures.begin(), result.state.selected_fixtures.end());
    std::sort(result.state.entries.begin(), result.state.entries.end(),
              [](const Entry& left, const Entry& right) {
                  if (left.fixture_id != right.fixture_id) {
                      return left.fixture_id < right.fixture_id;
                  }
                  return left.parameter_id < right.parameter_id;
              });

    result.accepted = validate(result.state).ok();
    if (!result.accepted) {
        result.state = ProgrammerState{};
    }
    return result;
}

EncodeResult encode_profile(const ProgrammerState& state) {
    EncodeResult result;
    result.validation = validate(state);
    if (!result.validation.ok()) {
        return result;
    }

    auto selections = state.selected_fixtures;
    auto entries = state.entries;
    std::sort(selections.begin(), selections.end());
    std::sort(entries.begin(), entries.end(), [](const Entry& left, const Entry& right) {
        if (left.fixture_id != right.fixture_id) {
            return left.fixture_id < right.fixture_id;
        }
        return left.parameter_id < right.parameter_id;
    });

    std::vector<std::uint8_t> bytes;
    bytes.reserve(16U + selections.size() * 16U + entries.size() * 32U);
    bytes.push_back(static_cast<std::uint8_t>('L'));
    bytes.push_back(static_cast<std::uint8_t>('P'));
    bytes.push_back(static_cast<std::uint8_t>('R'));
    bytes.push_back(static_cast<std::uint8_t>('B'));
    append_u16(bytes, profile_version);
    append_u16(bytes, static_cast<std::uint16_t>(selections.size()));
    append_u32(bytes, static_cast<std::uint32_t>(entries.size()));

    for (const auto& fixture : selections) {
        append_u8(bytes, static_cast<std::uint8_t>(fixture.size()));
        for (const char character : fixture) {
            bytes.push_back(static_cast<std::uint8_t>(
                static_cast<unsigned char>(character)));
        }
    }
    for (const auto& entry : entries) {
        append_u8(bytes, static_cast<std::uint8_t>(entry.fixture_id.size()));
        append_u8(bytes, static_cast<std::uint8_t>(entry.parameter_id.size()));
        append_u32(bytes, entry.value);
        for (const char character : entry.fixture_id) {
            bytes.push_back(static_cast<std::uint8_t>(
                static_cast<unsigned char>(character)));
        }
        for (const char character : entry.parameter_id) {
            bytes.push_back(static_cast<std::uint8_t>(
                static_cast<unsigned char>(character)));
        }
    }

    if (bytes.size() > max_profile_bytes - 4U) {
        result.validation.issues.push_back(
            make_issue(ErrorCode::ProfileTooLarge, bytes.size(), "profile"));
        return result;
    }
    append_u32(bytes, crc32(bytes));
    result.bytes = std::move(bytes);
    return result;
}

DecodeResult decode_profile(std::span<const std::uint8_t> bytes) {
    if (bytes.empty()) {
        return decode_failure(ErrorCode::EmptyInput, "profile");
    }
    if (bytes.size() > max_profile_bytes) {
        return decode_failure(ErrorCode::ProfileTooLarge, "profile");
    }
    if (bytes.size() < 4U) {
        return decode_failure(ErrorCode::TruncatedInput, "magic");
    }
    if (bytes[0] != static_cast<std::uint8_t>('L') ||
        bytes[1] != static_cast<std::uint8_t>('P') ||
        bytes[2] != static_cast<std::uint8_t>('R') ||
        bytes[3] != static_cast<std::uint8_t>('B')) {
        return decode_failure(ErrorCode::BadMagic, "magic");
    }
    if (bytes.size() < 6U) {
        return decode_failure(ErrorCode::TruncatedInput, "version");
    }

    const auto version = static_cast<std::uint16_t>(bytes[4]) |
                        static_cast<std::uint16_t>(
                            static_cast<std::uint16_t>(bytes[5]) << 8U);
    if (version != profile_version) {
        return decode_failure(ErrorCode::UnsupportedVersion, "version");
    }
    if (bytes.size() < 12U) {
        return decode_failure(ErrorCode::TruncatedInput, "header");
    }
    if (bytes.size() < 16U) {
        return decode_failure(ErrorCode::TruncatedInput, "checksum");
    }

    const std::size_t payload_end = bytes.size() - 4U;
    std::size_t checksum_position = payload_end;
    std::uint32_t stored_checksum = 0U;
    if (!read_u32(bytes, checksum_position, bytes.size(), stored_checksum)) {
        return decode_failure(ErrorCode::TruncatedInput, "checksum");
    }
    if (stored_checksum != crc32(bytes.first(payload_end))) {
        return decode_failure(ErrorCode::ChecksumMismatch, "checksum");
    }

    const auto selection_count = static_cast<std::uint16_t>(bytes[6]) |
                                 static_cast<std::uint16_t>(
                                     static_cast<std::uint16_t>(bytes[7]) << 8U);
    const auto entry_count = static_cast<std::uint32_t>(bytes[8]) |
                             (static_cast<std::uint32_t>(bytes[9]) << 8U) |
                             (static_cast<std::uint32_t>(bytes[10]) << 16U) |
                             (static_cast<std::uint32_t>(bytes[11]) << 24U);
    if (selection_count < 0 || static_cast<std::size_t>(selection_count) > max_selections) {
        return decode_failure(ErrorCode::TooManySelections, "selected_fixtures");
    }
    if (entry_count > max_entries) {
        return decode_failure(ErrorCode::TooManyEntries, "entries");
    }

    ProgrammerState state;
    state.selected_fixtures.reserve(selection_count);
    state.entries.reserve(entry_count);
    std::size_t position = 12U;

    for (std::size_t i = 0; i < static_cast<std::size_t>(selection_count); ++i) {
        std::uint8_t length = 0U;
        std::string fixture;
        if (!read_u8(bytes, position, payload_end, length) ||
            !read_string(bytes, position, payload_end, length, fixture)) {
            return decode_failure(ErrorCode::TruncatedInput, "selected_fixtures");
        }
        state.selected_fixtures.push_back(std::move(fixture));
    }

    for (std::size_t i = 0; i < entry_count; ++i) {
        std::uint8_t fixture_length = 0U;
        std::uint8_t parameter_length = 0U;
        std::uint32_t value = 0U;
        std::string fixture;
        std::string parameter;
        if (!read_u8(bytes, position, payload_end, fixture_length) ||
            !read_u8(bytes, position, payload_end, parameter_length) ||
            !read_u32(bytes, position, payload_end, value) ||
            !read_string(bytes, position, payload_end, fixture_length, fixture) ||
            !read_string(bytes, position, payload_end, parameter_length, parameter)) {
            return decode_failure(ErrorCode::TruncatedInput, "entries");
        }
        state.entries.push_back(
            Entry{std::move(fixture), std::move(parameter), value});
    }

    if (position != payload_end) {
        return decode_failure(ErrorCode::TrailingData, "profile");
    }

    const auto report = validate(state);
    if (!report.ok()) {
        DecodeResult result;
        result.issues = report.issues;
        return result;
    }

    DecodeResult result;
    result.state = std::move(state);
    return result;
}

}  // namespace lumen::progrobust
