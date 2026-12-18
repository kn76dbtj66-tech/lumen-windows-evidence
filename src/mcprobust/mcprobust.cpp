#include "lumen/mcprobust/mcprobust.hpp"

#include <array>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace lumen::mcprobust {
namespace {

constexpr std::array<std::uint8_t, 4U> kMagic{0x4dU, 0x43U, 0x50U, 0x31U};
constexpr std::uint8_t kFormatVersion = 1U;
constexpr std::size_t kHeaderSize = 9U;
constexpr std::size_t kChecksumSize = 4U;
constexpr std::size_t kMinimumEncodedSize = kHeaderSize + 1U + kChecksumSize;

[[nodiscard]] bool valid_label(std::string_view label) noexcept {
    if (label.empty() || label.size() > max_profile_label_size) {
        return false;
    }

    for (const char character : label) {
        const auto byte = static_cast<unsigned char>(character);
        const bool valid =
            (byte >= static_cast<unsigned char>('a') &&
             byte <= static_cast<unsigned char>('z')) ||
            (byte >= static_cast<unsigned char>('A') &&
             byte <= static_cast<unsigned char>('Z')) ||
            (byte >= static_cast<unsigned char>('0') &&
             byte <= static_cast<unsigned char>('9')) ||
            byte == static_cast<unsigned char>('.') ||
            byte == static_cast<unsigned char>('_') ||
            byte == static_cast<unsigned char>('-');
        if (!valid) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool valid_profile(const Profile& profile) noexcept {
    return valid_label(profile.model_label) &&
           profile.confidence_floor <= 1000U;
}

[[nodiscard]] std::uint32_t crc32(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t crc = 0xffffffffU;
    for (const std::uint8_t byte : bytes) {
        crc ^= static_cast<std::uint32_t>(byte);
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            const std::uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1U) ^ (0xedb88320U & mask);
        }
    }
    return crc ^ 0xffffffffU;
}

void append_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xffU));
}

[[nodiscard]] std::uint32_t read_u32(
    std::span<const std::uint8_t> bytes,
    std::size_t offset) noexcept {
    return (static_cast<std::uint32_t>(bytes[offset]) << 24U) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 8U) |
           static_cast<std::uint32_t>(bytes[offset + 3U]);
}

}  // namespace

Profile default_profile() {
    return Profile{};
}

std::vector<std::uint8_t> encode_profile(const Profile& profile) {
    if (!valid_profile(profile)) {
        throw std::invalid_argument("invalid MCP profile");
    }

    std::vector<std::uint8_t> encoded;
    encoded.reserve(kHeaderSize + profile.model_label.size() + kChecksumSize);
    encoded.insert(encoded.end(), kMagic.begin(), kMagic.end());
    encoded.push_back(kFormatVersion);
    encoded.push_back(profile.suggestions_enabled ? 1U : 0U);
    encoded.push_back(
        static_cast<std::uint8_t>((profile.confidence_floor >> 8U) & 0xffU));
    encoded.push_back(static_cast<std::uint8_t>(profile.confidence_floor & 0xffU));
    encoded.push_back(static_cast<std::uint8_t>(profile.model_label.size()));

    for (const char character : profile.model_label) {
        encoded.push_back(
            static_cast<std::uint8_t>(static_cast<unsigned char>(character)));
    }

    append_u32(encoded, crc32(encoded));
    return encoded;
}

DecodeResult decode_profile(std::span<const std::uint8_t> encoded) {
    if (encoded.size() < kMinimumEncodedSize) {
        return {ProfileError::truncated, std::nullopt};
    }
    if (encoded.size() > max_encoded_profile_size) {
        return {ProfileError::too_large, std::nullopt};
    }

    for (std::size_t index = 0U; index < kMagic.size(); ++index) {
        if (encoded[index] != kMagic[index]) {
            return {ProfileError::bad_magic, std::nullopt};
        }
    }
    if (encoded[4U] != kFormatVersion) {
        return {ProfileError::unsupported_version, std::nullopt};
    }
    if ((encoded[5U] & 0xfeU) != 0U) {
        return {ProfileError::invalid_flags, std::nullopt};
    }

    const std::size_t label_size = encoded[8U];
    if (label_size == 0U || label_size > max_profile_label_size) {
        return {ProfileError::invalid_length, std::nullopt};
    }

    const std::size_t expected_size = kHeaderSize + label_size + kChecksumSize;
    if (encoded.size() < expected_size) {
        return {ProfileError::truncated, std::nullopt};
    }
    if (encoded.size() > expected_size) {
        return {ProfileError::trailing_data, std::nullopt};
    }

    const std::size_t checksum_offset = encoded.size() - kChecksumSize;
    const std::uint32_t stored_checksum = read_u32(encoded, checksum_offset);
    if (stored_checksum != crc32(encoded.first(checksum_offset))) {
        return {ProfileError::checksum_mismatch, std::nullopt};
    }

    const std::uint16_t confidence = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(encoded[6U]) << 8U) |
        static_cast<std::uint16_t>(encoded[7U]));
    if (confidence > 1000U) {
        return {ProfileError::invalid_confidence, std::nullopt};
    }

    std::string label;
    label.reserve(label_size);
    for (std::size_t index = 0U; index < label_size; ++index) {
        label.push_back(static_cast<char>(encoded[kHeaderSize + index]));
    }
    if (!valid_label(label)) {
        return {ProfileError::invalid_label, std::nullopt};
    }

    Profile profile{
        std::move(label),
        confidence,
        (encoded[5U] & 1U) != 0U
    };
    return {ProfileError::none, std::optional<Profile>{std::move(profile)}};
}

RecoveryResult recover_profile(
    std::span<const std::uint8_t> encoded,
    const Profile& fallback) {
    DecodeResult decoded = decode_profile(encoded);
    if (decoded) {
        return {std::move(*decoded.profile), false, ProfileError::none};
    }

    Profile safe_fallback = valid_profile(fallback) ? fallback : default_profile();
    return {std::move(safe_fallback), true, decoded.error};
}

CapabilityDecision evaluate_capability(std::uint8_t raw) noexcept {
    switch (raw) {
        case 1U:
        case 2U:
        case 3U:
        case 4U:
            return CapabilityDecision::deny_protected;
        case 5U:
        case 6U:
            return CapabilityDecision::allow_local;
        default:
            return CapabilityDecision::deny_unknown;
    }
}

MutationSweepResult mutation_sweep(std::span<const std::uint8_t> encoded) {
    MutationSweepResult result;
    if (!decode_profile(encoded)) {
        return result;
    }
    result.seed_valid = true;

    const auto record = [&result](std::span<const std::uint8_t> candidate) {
        ++result.cases;
        if (decode_profile(candidate)) {
            ++result.accepted;
        } else {
            ++result.rejected;
        }
    };

    for (std::size_t index = 0U; index < encoded.size(); ++index) {
        for (unsigned bit = 0U; bit < 8U; ++bit) {
            std::vector<std::uint8_t> mutated(encoded.begin(), encoded.end());
            mutated[index] ^= static_cast<std::uint8_t>(1U << bit);
            record(std::span<const std::uint8_t>{mutated});
        }
    }

    for (std::size_t length = 0U; length < encoded.size(); ++length) {
        record(encoded.first(length));
    }

    for (const std::uint8_t suffix : {std::uint8_t{0U}, std::uint8_t{0xffU}}) {
        std::vector<std::uint8_t> mutated(encoded.begin(), encoded.end());
        mutated.push_back(suffix);
        record(std::span<const std::uint8_t>{mutated});
    }

    return result;
}

}  // namespace lumen::mcprobust
