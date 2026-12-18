#include "lumen/patchrobust/patchrobust.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

std::size_t checks_total = 0;
std::size_t checks_passed = 0;

void check(bool condition, const char* expression) {
    ++checks_total;
    if (condition) {
        ++checks_passed;
    } else {
        std::cout << "CHECK FAIL " << expression << '\n';
    }
}

#define CHECK(expression) check((expression), #expression)

lumen::patchrobust::Profile sample_profile() {
    using lumen::patchrobust::Patch;
    return lumen::patchrobust::Profile{{
        Patch{1, "Key", 1, 1, 8},
        Patch{2, "Wash", 1, 9, 16}
    }};
}

bool has_error(const std::vector<lumen::patchrobust::Error>& errors,
               lumen::patchrobust::ErrorCode code) {
    for (const auto& error : errors) {
        if (error.code == code) {
            return true;
        }
    }
    return false;
}

}  // namespace

int main() {
    using namespace lumen::patchrobust;

    const Profile profile = sample_profile();
    CHECK(validate_profile(profile).ok());

    const EncodeResult encoded = encode_profile(profile);
    CHECK(encoded.ok());
    CHECK(encode_profile(profile).bytes == encoded.bytes);

    const DecodeResult decoded = decode_profile(encoded.bytes);
    CHECK(decoded.ok());
    CHECK(decoded.profile == profile);
    CHECK(encode_profile(decoded.profile).bytes == encoded.bytes);

    CHECK(has_error(decode_profile({}).errors, ErrorCode::EmptyInput));

    auto truncated = encoded.bytes;
    truncated.resize(truncated.size() - 1);
    CHECK(has_error(decode_profile(truncated).errors, ErrorCode::Truncated));

    auto bad_magic = encoded.bytes;
    bad_magic[0] = static_cast<std::uint8_t>('X');
    CHECK(has_error(decode_profile(bad_magic).errors, ErrorCode::BadMagic));

    auto unsupported = encoded.bytes;
    unsupported[4] = 2;
    CHECK(has_error(decode_profile(unsupported).errors,
                    ErrorCode::UnsupportedVersion));

    auto bad_checksum = encoded.bytes;
    bad_checksum.back() ^= 0x80U;
    const DecodeResult checksum_result = decode_profile(bad_checksum);
    CHECK(has_error(checksum_result.errors, ErrorCode::ChecksumMismatch));
    CHECK(recovery_for(checksum_result.errors).action ==
          RecoveryAction::Quarantine);

    auto trailing = encoded.bytes;
    trailing.insert(trailing.end() - 4, 0xeeU);
    CHECK(has_error(decode_profile(trailing).errors, ErrorCode::TrailingData));

    const std::vector<std::uint8_t> oversized(MaxProfileBytes + 1, 0);
    CHECK(has_error(decode_profile(oversized).errors, ErrorCode::InputTooLarge));

    auto excessive_count = encoded.bytes;
    excessive_count[5] = 0xffU;
    excessive_count[6] = 0xffU;
    CHECK(has_error(decode_profile(excessive_count).errors, ErrorCode::CountLimit));

    Profile overlap = profile;
    overlap.patches[1].address = 8;
    const ValidationReport overlap_report = validate_profile(overlap);
    CHECK(has_error(overlap_report.errors, ErrorCode::Overlap));
    CHECK(recovery_for(overlap_report.errors).action ==
          RecoveryAction::ManualRepair);
    CHECK(!encode_profile(overlap).ok());

    Profile overflow{{Patch{3, "Edge", 1, 510, 4}}};
    CHECK(has_error(validate_profile(overflow).errors,
                    ErrorCode::AddressRangeOverflow));

    Profile duplicate = profile;
    duplicate.patches[1].fixture_id = duplicate.patches[0].fixture_id;
    CHECK(has_error(validate_profile(duplicate).errors,
                    ErrorCode::DuplicateFixtureId));

    Profile invalid_utf8{{Patch{4, std::string("\xc0", 1), 1, 1, 1}}};
    CHECK(has_error(validate_profile(invalid_utf8).errors, ErrorCode::InvalidUtf8));

    Profile control_name{{Patch{5, "bad\nname", 1, 1, 1}}};
    CHECK(has_error(validate_profile(control_name).errors,
                    ErrorCode::ControlCharacter));

    const EncodeResult empty_encoded = encode_profile(Profile{});
    CHECK(empty_encoded.ok());
    CHECK(decode_profile(empty_encoded.bytes).ok());

    CHECK(recovery_for(std::vector<Error>{}).action == RecoveryAction::Accept);
    CHECK(recovery_for(ErrorCode::BadMagic).action == RecoveryAction::Reject);

    if (checks_passed != checks_total) {
        return 1;
    }
    std::cout << "CHECK PASS " << checks_passed << '/' << checks_total << '\n';
    return 0;
}

#undef CHECK
