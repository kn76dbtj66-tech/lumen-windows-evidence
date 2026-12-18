#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::mcprobust {

inline constexpr std::size_t max_profile_label_size = 48U;
inline constexpr std::size_t max_encoded_profile_size = 61U;

struct Profile {
    std::string model_label{"local-model"};
    std::uint16_t confidence_floor{700U};
    bool suggestions_enabled{true};

    friend bool operator==(const Profile&, const Profile&) = default;
};

enum class ProfileError : std::uint8_t {
    none,
    truncated,
    too_large,
    bad_magic,
    unsupported_version,
    invalid_flags,
    invalid_length,
    invalid_confidence,
    invalid_label,
    checksum_mismatch,
    trailing_data
};

struct DecodeResult {
    ProfileError error{ProfileError::none};
    std::optional<Profile> profile{};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == ProfileError::none && profile.has_value();
    }
};

struct RecoveryResult {
    Profile profile{};
    bool used_fallback{false};
    ProfileError source_error{ProfileError::none};
};

[[nodiscard]] Profile default_profile();
[[nodiscard]] std::vector<std::uint8_t> encode_profile(const Profile& profile);
[[nodiscard]] DecodeResult decode_profile(std::span<const std::uint8_t> encoded);
[[nodiscard]] RecoveryResult recover_profile(
    std::span<const std::uint8_t> encoded,
    const Profile& fallback);

enum class CapabilityDecision : std::uint8_t {
    deny_protected,
    allow_local,
    deny_unknown
};

// Values 1–4 are always denied. Only local preview and explanation are allowed.
[[nodiscard]] CapabilityDecision evaluate_capability(std::uint8_t raw) noexcept;

struct MutationSweepResult {
    bool seed_valid{false};
    std::size_t cases{0U};
    std::size_t rejected{0U};
    std::size_t accepted{0U};
};

// Applies deterministic single-bit, truncation, and append mutations to a valid
// encoded profile. Oversized or invalid seeds produce seed_valid == false.
[[nodiscard]] MutationSweepResult mutation_sweep(
    std::span<const std::uint8_t> encoded);

}  // namespace lumen::mcprobust
