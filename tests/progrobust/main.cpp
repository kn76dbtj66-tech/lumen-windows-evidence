#include "lumen/progrobust/progrobust.hpp"

#include <cstdint>
#include <algorithm>
#include <iostream>
#include <span>
#include <string>
#include <vector>

using namespace lumen::progrobust;

namespace {

std::size_t checks = 0U;
std::size_t passed = 0U;

#define CHECK(expression)                                                        \
    do {                                                                         \
        ++checks;                                                                \
        if (expression) {                                                        \
            ++passed;                                                            \
        } else {                                                                 \
            std::cerr << "FAIL line " << __LINE__ << ": " << #expression << '\n'; \
        }                                                                        \
    } while (false)

bool has_code(const std::vector<Issue>& issues, ErrorCode code) {
    for (const auto& issue : issues) {
        if (issue.code == code) {
            return true;
        }
    }
    return false;
}

std::uint32_t test_crc32(std::span<const std::uint8_t> bytes) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const auto byte : bytes) {
        crc ^= static_cast<std::uint32_t>(byte);
        for (unsigned int bit = 0; bit < 8U; ++bit) {
            const bool low_bit_set = (crc & 1U) != 0U;
            crc >>= 1U;
            if (low_bit_set) {
                crc ^= 0xEDB88320U;
            }
        }
    }
    return ~crc;
}

void rewrite_checksum(std::vector<std::uint8_t>& bytes) {
    const auto body_size = bytes.size() - 4U;
    const auto checksum = test_crc32(
        std::span<const std::uint8_t>(bytes.data(), body_size));
    for (unsigned int i = 0; i < 4U; ++i) {
        bytes[body_size + i] =
            static_cast<std::uint8_t>((checksum >> (i * 8U)) & 0xFFU);
    }
}

}  // namespace

int main() {
    const ProgrammerState valid{
        {"fixture_B", "fixture_A"},
        {{"fixture_B", "dimmer", 100U}, {"fixture_A", "red", 200U}}};

    CHECK(validate(valid).ok());
    CHECK(is_identifier("fixture_1"));
    CHECK(!is_identifier(""));
    CHECK(!is_identifier("bad/id"));
    CHECK(error_name(ErrorCode::ChecksumMismatch) == "checksum mismatch");
    CHECK(recovery_action_name(RecoveryAction::ResetState) == "reset state");

    const ProgrammerState corrupt{
        {"ok", "ok", "bad/id"},
        {{"ok", "level", 1U},
         {"ok", "level", 2U},
         {"", "color", 3U},
         {"ok", "wide", 70000U}}};
    const auto report = validate(corrupt);
    CHECK(!report.ok());
    CHECK(has_code(report.issues, ErrorCode::InvalidIdentifier));
    CHECK(has_code(report.issues, ErrorCode::DuplicateSelection));
    CHECK(has_code(report.issues, ErrorCode::DuplicateEntry));
    CHECK(has_code(report.issues, ErrorCode::ValueOutOfRange));

    const auto strict = recover(corrupt, RecoveryPolicy::Strict);
    CHECK(!strict.accepted);
    CHECK(!strict.changed);
    CHECK(strict.state == corrupt);

    const auto dropped = recover(corrupt, RecoveryPolicy::DropInvalid);
    CHECK(dropped.accepted);
    CHECK(dropped.changed);
    CHECK(validate(dropped.state).ok());
    CHECK(dropped.state.selected_fixtures.size() == 1U);
    CHECK(dropped.state.entries.size() == 1U);
    CHECK(dropped.state.entries[0].value == 1U);

    const auto clamped = recover(corrupt, RecoveryPolicy::ClampAndDrop);
    CHECK(clamped.accepted);
    CHECK(validate(clamped.state).ok());
    CHECK(clamped.state.entries.size() == 2U);
    CHECK(clamped.state.entries[0].value == 1U || clamped.state.entries[0].value == 65535U);  // order-independent
    CHECK(clamped.state.entries[1].value == 1U || clamped.state.entries[1].value == 65535U);
    CHECK(clamped.state.entries[0].value == 65535U ||
          clamped.state.entries[1].value == 65535U);

    const auto reset = recover(corrupt, RecoveryPolicy::ResetOnAnyError);
    CHECK(reset.accepted);
    CHECK(reset.changed);
    CHECK(reset.state == ProgrammerState{});
    CHECK(!reset.events.empty());

    const auto encoded = encode_profile(valid);
    CHECK(encoded.ok());
    CHECK(encoded.validation.ok());

    ProgrammerState reordered = valid;
    std::reverse(reordered.selected_fixtures.begin(), reordered.selected_fixtures.end());
    std::reverse(reordered.entries.begin(), reordered.entries.end());
    const auto encoded_reordered = encode_profile(reordered);
    CHECK(encoded_reordered.ok());
    CHECK(encoded.bytes == encoded_reordered.bytes);

    const auto decoded = decode_profile(*encoded.bytes);
    CHECK(decoded.ok());
    CHECK(decoded.state->selected_fixtures.size() == 2U);
    CHECK(decoded.state->selected_fixtures[0] == "fixture_A");
    CHECK(decoded.state->selected_fixtures[1] == "fixture_B");
    CHECK(decoded.state->entries.size() == 2U);
    CHECK(decoded.state->entries[0].fixture_id == "fixture_A");
    CHECK(decoded.state->entries[1].parameter_id == "dimmer");
    CHECK(encode_profile(*decoded.state).bytes == encoded.bytes);

    const auto empty_decode = decode_profile(std::span<const std::uint8_t>{});
    CHECK(!empty_decode.ok());
    CHECK(has_code(empty_decode.issues, ErrorCode::EmptyInput));

    auto bad_magic = *encoded.bytes;
    bad_magic[0] = static_cast<std::uint8_t>('X');
    const auto magic_result = decode_profile(bad_magic);
    CHECK(has_code(magic_result.issues, ErrorCode::BadMagic));

    auto bad_version = *encoded.bytes;
    bad_version[4] = 2U;
    const auto version_result = decode_profile(bad_version);
    CHECK(has_code(version_result.issues, ErrorCode::UnsupportedVersion));

    const std::vector<std::uint8_t> truncated(encoded.bytes->begin(),
                                               encoded.bytes->begin() + 10);
    const auto truncated_result = decode_profile(truncated);
    CHECK(has_code(truncated_result.issues, ErrorCode::TruncatedInput));

    auto bad_checksum = *encoded.bytes;
    bad_checksum.back() ^= 0x01U;
    const auto checksum_result = decode_profile(bad_checksum);
    CHECK(has_code(checksum_result.issues, ErrorCode::ChecksumMismatch));

    auto trailing = *encoded.bytes;
    trailing.insert(trailing.end() - 4, 0xA5U);
    rewrite_checksum(trailing);
    const auto trailing_result = decode_profile(trailing);
    CHECK(has_code(trailing_result.issues, ErrorCode::TrailingData));

    auto invalid_identifier = *encoded.bytes;
    invalid_identifier[13] = static_cast<std::uint8_t>('/');  // corrupt first fixture char, keep lengths
    rewrite_checksum(invalid_identifier);
    const auto invalid_result = decode_profile(invalid_identifier);
    CHECK(has_code(invalid_result.issues, ErrorCode::InvalidIdentifier));

    std::cout << "PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}
