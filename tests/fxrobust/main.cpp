#include "lumen/fxrobust/fxrobust.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <vector>

namespace {

using namespace lumen::fxrobust;

bool contains(const std::vector<Diagnostic>& diagnostics, ErrorCode code) {
    for (const Diagnostic& diagnostic : diagnostics) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

std::uint32_t test_crc32(std::span<const std::uint8_t> bytes) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const std::uint8_t byte : bytes) {
        crc ^= byte;
        for (unsigned bit = 0; bit < 8; ++bit) {
            const std::uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1U) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

void refresh_checksum(std::vector<std::uint8_t>& bytes) {
    const std::size_t offset = bytes.size() - 4;
    const std::uint32_t checksum =
        test_crc32(std::span<const std::uint8_t>{bytes}.first(offset));
    for (unsigned shift = 0; shift < 32; shift += 8) {
        bytes[offset + (shift / 8U)] =
            static_cast<std::uint8_t>((checksum >> shift) & 0xFFU);
    }
}

}  // namespace

int main() {
    int checks = 0;
    int failures = 0;
    const auto check = [&checks, &failures](bool condition) {
        ++checks;
        if (!condition) {
            ++failures;
        }
    };

    Profile profile;
    profile.state.generation = 42;
    profile.state.effects = {
        Effect{1, true, 0.75, 4.0, 0.25},
        Effect{9, false, 0.0, 10.0, 1.0},
    };

    const EncodeResult encoded = encode(profile);
    check(encoded.ok);
    check(!encoded.bytes.empty());

    const DecodeResult decoded =
        decode(std::span<const std::uint8_t>{encoded.bytes});
    check(decoded.ok);
    check(decoded.profile.version == profile_version);
    check(decoded.profile.state == profile.state);

    EffectState invalid;
    invalid.effects = {
        Effect{0, true, std::numeric_limits<double>::quiet_NaN(), -1.0, 2.0},
        Effect{7, true, 1.25, std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::quiet_NaN()},
        Effect{7, false, 0.5, 2.0, 0.5},
        Effect{8, true, 0.5, 2.0, 0.5},
    };

    const std::vector<Diagnostic> diagnostics = validate(invalid);
    check(contains(diagnostics, ErrorCode::InvalidEffectId));
    check(contains(diagnostics, ErrorCode::DuplicateEffectId));
    check(contains(diagnostics, ErrorCode::NonFiniteIntensity));
    check(contains(diagnostics, ErrorCode::IntensityOutOfRange));
    check(contains(diagnostics, ErrorCode::NonFiniteSpeed));
    check(contains(diagnostics, ErrorCode::SpeedOutOfRange));
    check(contains(diagnostics, ErrorCode::NonFinitePhase));
    check(contains(diagnostics, ErrorCode::PhaseOutOfRange));

    const RecoveryResult rejected = recover(invalid, RecoveryPolicy::Reject);
    check(!rejected.accepted);
    check(rejected.state.effects.size() == invalid.effects.size());  // NaN fields make == false

    const RecoveryResult dropped =
        recover(invalid, RecoveryPolicy::DropInvalidEffects);
    check(dropped.accepted);
    check(dropped.state.effects.size() == 1);
    check(dropped.state.effects.front().id == 8);

    const RecoveryResult sanitized = recover(invalid, RecoveryPolicy::Sanitize);
    check(sanitized.accepted);
    check(sanitized.state.effects.size() == 2);
    check(sanitized.state.effects[0].id == 7);
    check(sanitized.state.effects[0].intensity == 1.0);
    check(sanitized.state.effects[0].speed == 0.0);
    check(sanitized.state.effects[0].phase == 0.0);

    EffectState oversized;
    for (std::uint32_t id = 1; id <= max_effects + 1; ++id) {
        oversized.effects.push_back(Effect{id, true, 0.5, 1.0, 0.5});
    }
    check(contains(validate(oversized), ErrorCode::TooManyEffects));
    const RecoveryResult bounded =
        recover(oversized, RecoveryPolicy::DropInvalidEffects);
    check(bounded.accepted);
    check(bounded.state.effects.size() == max_effects);

    Profile invalid_profile;
    invalid_profile.state = invalid;
    const EncodeResult rejected_encode = encode(invalid_profile);
    check(!rejected_encode.ok);
    check(contains(rejected_encode.diagnostics, ErrorCode::InvalidEffectId));

    Profile unsupported_profile = profile;
    unsupported_profile.version = 2;
    const EncodeResult unsupported_encode = encode(unsupported_profile);
    check(!unsupported_encode.ok);
    check(contains(unsupported_encode.diagnostics, ErrorCode::UnsupportedVersion));

    std::vector<std::uint8_t> bad_magic = encoded.bytes;
    bad_magic[0] ^= 1U;
    check(contains(decode(bad_magic).diagnostics, ErrorCode::BadMagic));

    const std::vector<std::uint8_t> truncated(encoded.bytes.begin(),
                                               encoded.bytes.begin() + 3);
    check(contains(decode(truncated).diagnostics, ErrorCode::TruncatedInput));

    std::vector<std::uint8_t> bad_checksum = encoded.bytes;
    bad_checksum[20] ^= 1U;
    check(contains(decode(bad_checksum).diagnostics,
                   ErrorCode::ChecksumMismatch));

    std::vector<std::uint8_t> unsupported_version = encoded.bytes;
    unsupported_version[4] = 2U;
    refresh_checksum(unsupported_version);
    check(contains(decode(unsupported_version).diagnostics,
                   ErrorCode::UnsupportedVersion));

    std::vector<std::uint8_t> bad_flags = encoded.bytes;
    bad_flags[16] = 2U;
    refresh_checksum(bad_flags);
    check(contains(decode(bad_flags).diagnostics, ErrorCode::InvalidFlags));

    std::vector<std::uint8_t> trailing = encoded.bytes;
    trailing.insert(trailing.end() - 4, 0xAAU);
    refresh_checksum(trailing);
    check(contains(decode(trailing).diagnostics, ErrorCode::TrailingData));

    const int passed = checks - failures;
    if (failures == 0) {
        std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    } else {
        std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
    }
    return failures == 0 ? 0 : 1;
}
