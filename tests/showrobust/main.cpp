#include "lumen/showrobust/showrobust.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

using lumen::showrobust::DecodeResult;
using lumen::showrobust::ErrorCode;
using lumen::showrobust::Issue;
using lumen::showrobust::Profile;
using lumen::showrobust::Severity;
using lumen::showrobust::Show;

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

bool has_issue(const std::vector<Issue>& issues, ErrorCode code) {
    for (const Issue& issue : issues) {
        if (issue.code == code) {
            return true;
        }
    }
    return false;
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes,
                       std::size_t offset) {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
}

void write_u16(std::vector<std::uint8_t>& bytes, std::size_t offset,
               std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFFU);
    bytes[offset + 1U] =
        static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
}

void write_u32(std::vector<std::uint8_t>& bytes, std::size_t offset,
               std::uint32_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xFFU);
    bytes[offset + 1U] =
        static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    bytes[offset + 2U] =
        static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    bytes[offset + 3U] =
        static_cast<std::uint8_t>((value >> 24U) & 0xFFU);
}

std::uint32_t test_crc32(const std::vector<std::uint8_t>& bytes,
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

void refresh_checksum(std::vector<std::uint8_t>& bytes) {
    const std::size_t payload_length =
        static_cast<std::size_t>(read_u32(bytes, 8U));
    write_u32(bytes, 12U,
              test_crc32(bytes, 16U, payload_length));
}

Show sample_show() {
    return Show{"Live Set",
                {{1U, "Cue A", 1000U}, {2U, "Cue B", 2500U}}};
}

std::size_t first_cue_start(const Show& show) {
    return 16U + 2U + show.title.size() + 4U;
}

std::size_t first_cue_name_start(const Show& show) {
    return first_cue_start(show) + 4U + 2U;
}

std::size_t first_cue_duration_start(const Show& show) {
    return first_cue_name_start(show) + show.cues.front().name.size();
}

void check_corruption_taxonomy(const std::vector<std::uint8_t>& encoded) {
    using namespace lumen::showrobust;

    CHECK(decode({}).issues.front().code == ErrorCode::empty_file);

    std::vector<std::uint8_t> short_header(encoded.begin(),
                                           encoded.begin() + 5);
    CHECK(decode(short_header).issues.front().code ==
          ErrorCode::truncated_header);

    std::vector<std::uint8_t> bad_magic = encoded;
    bad_magic[0] = 0U;
    CHECK(decode(bad_magic).issues.front().code == ErrorCode::bad_magic);

    std::vector<std::uint8_t> bad_version = encoded;
    write_u16(bad_version, 4U, 2U);
    CHECK(decode(bad_version).issues.front().code ==
          ErrorCode::unsupported_version);

    std::vector<std::uint8_t> bad_flags = encoded;
    write_u16(bad_flags, 6U, 1U);
    CHECK(decode(bad_flags).issues.front().code ==
          ErrorCode::unsupported_flags);

    std::vector<std::uint8_t> truncated = encoded;
    truncated.pop_back();
    CHECK(decode(truncated).issues.front().code ==
          ErrorCode::payload_truncated);

    std::vector<std::uint8_t> trailing = encoded;
    trailing.push_back(0U);
    CHECK(decode(trailing).issues.front().code == ErrorCode::trailing_data);

    std::vector<std::uint8_t> bad_checksum = encoded;
    bad_checksum[18U] ^= 1U;
    CHECK(decode(bad_checksum).issues.front().code ==
          ErrorCode::checksum_mismatch);

    Profile small_file;
    small_file.max_file_bytes = 16U;
    CHECK(decode(encoded, small_file).issues.front().code ==
          ErrorCode::file_too_large);
}

void check_recovery(const Show& show,
                    const std::vector<std::uint8_t>& encoded) {
    using namespace lumen::showrobust;

    std::vector<std::uint8_t> invalid_duration = encoded;
    write_u32(invalid_duration, first_cue_duration_start(show), 0U);
    refresh_checksum(invalid_duration);

    const DecodeResult recovered_duration = decode(invalid_duration);
    CHECK(recovered_duration.accepted());
    CHECK(recovered_duration.recovered);
    CHECK(recovered_duration.read_only);
    CHECK(recovered_duration.show->cues.size() == 1U);
    CHECK(has_issue(recovered_duration.issues, ErrorCode::invalid_duration));

    Profile strict;
    strict.recover_invalid_cues = false;
    const DecodeResult rejected_duration = decode(invalid_duration, strict);
    CHECK(!rejected_duration.accepted());
    CHECK(has_issue(rejected_duration.issues, ErrorCode::invalid_duration));

    std::vector<std::uint8_t> duplicate_id = encoded;
    const std::size_t second_cue_id =
        first_cue_start(show) + 4U + 2U + show.cues[0].name.size() + 4U;
    write_u32(duplicate_id, second_cue_id, show.cues[0].id);
    refresh_checksum(duplicate_id);
    const DecodeResult recovered_duplicate = decode(duplicate_id);
    CHECK(recovered_duplicate.accepted());
    CHECK(recovered_duplicate.show->cues.size() == 1U);
    CHECK(has_issue(recovered_duplicate.issues,
                    ErrorCode::duplicate_cue_id));

    std::vector<std::uint8_t> invalid_utf8 = encoded;
    invalid_utf8[first_cue_name_start(show)] = 0xFFU;
    refresh_checksum(invalid_utf8);
    const DecodeResult recovered_text = decode(invalid_utf8);
    CHECK(recovered_text.accepted());
    CHECK(recovered_text.show->cues.size() == 1U);
    CHECK(has_issue(recovered_text.issues, ErrorCode::invalid_utf8));

    std::vector<std::uint8_t> bad_title = encoded;
    bad_title[18U] = 0xFFU;
    refresh_checksum(bad_title);
    const DecodeResult rejected_title = decode(bad_title);
    CHECK(!rejected_title.accepted());
    CHECK(has_issue(rejected_title.issues, ErrorCode::invalid_utf8));

    Profile one_cue;
    one_cue.max_cues = 1U;
    std::vector<std::uint8_t> too_many = encoded;
    const std::size_t count_offset = 16U + 2U + show.title.size();
    write_u32(too_many, count_offset, 99U);
    refresh_checksum(too_many);
    CHECK(decode(too_many, one_cue).issues.front().code ==
          ErrorCode::cue_count_limit);

    std::vector<std::uint8_t> truncated_record = encoded;
    truncated_record.pop_back();
    write_u32(truncated_record, 8U,
              static_cast<std::uint32_t>(truncated_record.size() - 16U));
    refresh_checksum(truncated_record);
    const DecodeResult rejected_record = decode(truncated_record);
    CHECK(!rejected_record.accepted());
    CHECK(has_issue(rejected_record.issues, ErrorCode::truncated_record));

    Profile salvage;
    salvage.salvage_truncated_records = true;
    const DecodeResult partial = decode(truncated_record, salvage);
    CHECK(partial.accepted());
    CHECK(partial.recovered);
    CHECK(partial.read_only);
    CHECK(partial.show->cues.size() == 1U);
    CHECK(has_issue(partial.issues, ErrorCode::truncated_record));

    std::vector<std::uint8_t> extra_payload = encoded;
    extra_payload.push_back(0U);
    write_u32(extra_payload, 8U,
              static_cast<std::uint32_t>(extra_payload.size() - 16U));
    refresh_checksum(extra_payload);
    CHECK(decode(extra_payload).issues.front().code ==
          ErrorCode::trailing_payload);
}

}  // namespace

int main() {
    using namespace lumen::showrobust;

    const Show show = sample_show();
    const EncodeResult encoded = encode(show);
    CHECK(encoded.ok());

    const EncodeResult encoded_again = encode(show);
    CHECK(encoded_again.ok());
    CHECK(encoded.bytes == encoded_again.bytes);

    const DecodeResult decoded = decode(encoded.bytes);
    CHECK(decoded.accepted());
    CHECK(!decoded.recovered);
    CHECK(!decoded.read_only);
    CHECK(decoded.show.has_value());
    CHECK(*decoded.show == show);

    check_corruption_taxonomy(encoded.bytes);
    check_recovery(show, encoded.bytes);

    Show invalid_show{"", {}};
    const std::vector<Issue> invalid_issues = validate_show(invalid_show);
    CHECK(has_issue(invalid_issues, ErrorCode::invalid_title));
    CHECK(!encode(invalid_show).ok());

    Show duplicate_show{"Valid", {{7U, "A", 100U}, {7U, "B", 200U}}};
    CHECK(has_issue(validate_show(duplicate_show),
                    ErrorCode::duplicate_cue_id));

    std::vector<std::uint8_t> oversized = encoded.bytes;
    Profile tiny_profile;
    tiny_profile.max_file_bytes = 32U;
    CHECK(!encode(show, tiny_profile).ok());
    CHECK(decode(oversized, tiny_profile).issues.front().code ==
          ErrorCode::file_too_large);

    if (failures == 0) {
        std::cout << "PASS " << checks << "/" << checks << '\n';
        return 0;
    }

    std::cout << "FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
