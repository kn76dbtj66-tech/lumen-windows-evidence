#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace lumen::fxrobust {

inline constexpr std::uint16_t profile_version = 1;
inline constexpr std::size_t max_effects = 256;
inline constexpr std::size_t global_index = std::numeric_limits<std::size_t>::max();

enum class ErrorCode : std::uint8_t {
    TooManyEffects,
    InvalidEffectId,
    DuplicateEffectId,
    NonFiniteIntensity,
    IntensityOutOfRange,
    NonFiniteSpeed,
    SpeedOutOfRange,
    NonFinitePhase,
    PhaseOutOfRange,
    UnsupportedVersion,
    BadMagic,
    TruncatedInput,
    ChecksumMismatch,
    InvalidFlags,
    TrailingData
};

struct Diagnostic {
    ErrorCode code{};
    std::size_t effect_index{global_index};
    bool recoverable{};

    friend bool operator==(const Diagnostic&, const Diagnostic&) = default;
};

struct Effect {
    std::uint32_t id{};
    bool enabled{};
    double intensity{};
    double speed{};
    double phase{};

    friend bool operator==(const Effect&, const Effect&) = default;
};

struct EffectState {
    std::uint32_t generation{};
    std::vector<Effect> effects;

    friend bool operator==(const EffectState&, const EffectState&) = default;
};

struct Profile {
    std::uint16_t version{profile_version};
    EffectState state;
};

enum class RecoveryPolicy : std::uint8_t {
    Reject,
    DropInvalidEffects,
    Sanitize
};

struct RecoveryResult {
    EffectState state;
    std::vector<Diagnostic> diagnostics;
    bool accepted{};
};

struct EncodeResult {
    std::vector<std::uint8_t> bytes;
    std::vector<Diagnostic> diagnostics;
    bool ok{};
};

struct DecodeResult {
    Profile profile;
    std::vector<Diagnostic> diagnostics;
    bool ok{};
};

std::vector<Diagnostic> validate(const EffectState& state);
RecoveryResult recover(const EffectState& state, RecoveryPolicy policy);
EncodeResult encode(const Profile& profile);
DecodeResult decode(std::span<const std::uint8_t> bytes,
                    RecoveryPolicy policy = RecoveryPolicy::Reject);

}  // namespace lumen::fxrobust
