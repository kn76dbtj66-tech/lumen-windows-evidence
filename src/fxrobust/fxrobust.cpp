#include "lumen/fxrobust/fxrobust.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <unordered_set>

namespace lumen::fxrobust {
namespace {

constexpr std::array<std::uint8_t, 4> magic{'L', 'F', 'X', 'R'};
constexpr std::size_t header_size = 12;
constexpr std::size_t entry_size = 29;
constexpr std::size_t trailer_size = 4;

Diagnostic make_diagnostic(ErrorCode code, std::size_t index = global_index,
                           bool recoverable = true) {
    return Diagnostic{code, index, recoverable};
}

bool in_range(double value, double upper) {
    return std::isfinite(value) && value >= 0.0 && value <= upper;
}

void inspect_value(double value, double upper, ErrorCode non_finite,
                   ErrorCode out_of_range, std::size_t index,
                   std::vector<Diagnostic>& diagnostics) {
    if (!std::isfinite(value)) {
        diagnostics.push_back(make_diagnostic(non_finite, index));
    } else if (value < 0.0 || value > upper) {
        diagnostics.push_back(make_diagnostic(out_of_range, index));
    }
}

double sanitized_value(double value, double upper) {
    if (!std::isfinite(value)) {
        return 0.0;
    }
    return std::clamp(value, 0.0, upper);
}

std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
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

void append_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_u64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

std::uint16_t read_u16(std::span<const std::uint8_t> bytes, std::size_t& offset) {
    const auto low = static_cast<std::uint32_t>(bytes[offset]);
    const auto high = static_cast<std::uint32_t>(bytes[offset + 1]);
    offset += 2;
    return static_cast<std::uint16_t>(low | (high << 8U));
}

std::uint32_t read_u32(std::span<const std::uint8_t> bytes, std::size_t& offset) {
    std::uint32_t value = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        value |= static_cast<std::uint32_t>(bytes[offset++]) << shift;
    }
    return value;
}

std::uint64_t read_u64(std::span<const std::uint8_t> bytes, std::size_t& offset) {
    std::uint64_t value = 0;
    for (unsigned shift = 0; shift < 64; shift += 8) {
        value |= static_cast<std::uint64_t>(bytes[offset++]) << shift;
    }
    return value;
}

DecodeResult decode_error(ErrorCode code, std::size_t index = global_index) {
    DecodeResult result;
    result.diagnostics.push_back(make_diagnostic(code, index, false));
    return result;
}

}  // namespace

std::vector<Diagnostic> validate(const EffectState& state) {
    std::vector<Diagnostic> diagnostics;
    if (state.effects.size() > max_effects) {
        diagnostics.push_back(make_diagnostic(ErrorCode::TooManyEffects));
    }

    const std::size_t limit = std::min(state.effects.size(), max_effects);
    std::unordered_set<std::uint32_t> seen_ids;
    seen_ids.reserve(limit);

    for (std::size_t index = 0; index < limit; ++index) {
        const Effect& effect = state.effects[index];

        if (effect.id == 0) {
            diagnostics.push_back(make_diagnostic(ErrorCode::InvalidEffectId, index));
        } else if (!seen_ids.insert(effect.id).second) {
            diagnostics.push_back(make_diagnostic(ErrorCode::DuplicateEffectId, index));
        }

        inspect_value(effect.intensity, 1.0, ErrorCode::NonFiniteIntensity,
                      ErrorCode::IntensityOutOfRange, index, diagnostics);
        inspect_value(effect.speed, 10.0, ErrorCode::NonFiniteSpeed,
                      ErrorCode::SpeedOutOfRange, index, diagnostics);
        inspect_value(effect.phase, 1.0, ErrorCode::NonFinitePhase,
                      ErrorCode::PhaseOutOfRange, index, diagnostics);
    }

    return diagnostics;
}

RecoveryResult recover(const EffectState& state, RecoveryPolicy policy) {
    RecoveryResult result;
    result.diagnostics = validate(state);

    if (policy == RecoveryPolicy::Reject) {
        result.state = state;
        result.accepted = result.diagnostics.empty();
        return result;
    }

    result.state.generation = state.generation;
    const std::size_t limit = std::min(state.effects.size(), max_effects);
    result.state.effects.reserve(limit);

    std::unordered_set<std::uint32_t> seen_ids;
    seen_ids.reserve(limit);

    for (std::size_t index = 0; index < limit; ++index) {
        Effect effect = state.effects[index];
        bool valid_id = effect.id != 0;
        if (valid_id) {
            valid_id = seen_ids.insert(effect.id).second;
        }

        if (!valid_id) {
            continue;
        }

        if (policy == RecoveryPolicy::DropInvalidEffects) {
            if (in_range(effect.intensity, 1.0) &&
                in_range(effect.speed, 10.0) &&
                in_range(effect.phase, 1.0)) {
                result.state.effects.push_back(effect);
            }
            continue;
        }

        effect.intensity = sanitized_value(effect.intensity, 1.0);
        effect.speed = sanitized_value(effect.speed, 10.0);
        effect.phase = sanitized_value(effect.phase, 1.0);
        result.state.effects.push_back(effect);
    }

    result.accepted = validate(result.state).empty();
    return result;
}

EncodeResult encode(const Profile& profile) {
    EncodeResult result;

    if (profile.version != profile_version) {
        result.diagnostics.push_back(
            make_diagnostic(ErrorCode::UnsupportedVersion, global_index, false));
        return result;
    }

    result.diagnostics = validate(profile.state);
    if (!result.diagnostics.empty()) {
        return result;
    }

    result.bytes.insert(result.bytes.end(), magic.begin(), magic.end());
    append_u16(result.bytes, profile.version);
    append_u32(result.bytes, profile.state.generation);
    append_u16(result.bytes,
               static_cast<std::uint16_t>(profile.state.effects.size()));

    for (const Effect& effect : profile.state.effects) {
        append_u32(result.bytes, effect.id);
        result.bytes.push_back(effect.enabled ? 1U : 0U);
        append_u64(result.bytes, std::bit_cast<std::uint64_t>(effect.intensity));
        append_u64(result.bytes, std::bit_cast<std::uint64_t>(effect.speed));
        append_u64(result.bytes, std::bit_cast<std::uint64_t>(effect.phase));
    }

    append_u32(result.bytes, crc32(result.bytes));
    result.ok = true;
    return result;
}

DecodeResult decode(std::span<const std::uint8_t> bytes, RecoveryPolicy policy) {
    if (bytes.size() < magic.size()) {
        return decode_error(ErrorCode::TruncatedInput);
    }
    if (!std::equal(magic.begin(), magic.end(), bytes.begin())) {
        return decode_error(ErrorCode::BadMagic);
    }
    if (bytes.size() < header_size + trailer_size) {
        return decode_error(ErrorCode::TruncatedInput);
    }

    std::size_t offset = magic.size();
    const std::uint16_t version = read_u16(bytes, offset);
    const std::uint32_t generation = read_u32(bytes, offset);
    const std::uint16_t count = read_u16(bytes, offset);

    if (version != profile_version) {
        return decode_error(ErrorCode::UnsupportedVersion);
    }
    if (count > max_effects) {
        return decode_error(ErrorCode::TooManyEffects);
    }

    const std::size_t expected_size =
        header_size + static_cast<std::size_t>(count) * entry_size + trailer_size;
    if (bytes.size() < expected_size) {
        return decode_error(ErrorCode::TruncatedInput);
    }
    if (bytes.size() > expected_size) {
        return decode_error(ErrorCode::TrailingData);
    }

    std::size_t checksum_offset = bytes.size() - trailer_size;
    const std::uint32_t stored_checksum = read_u32(bytes, checksum_offset);
    if (stored_checksum != crc32(bytes.first(bytes.size() - trailer_size))) {
        return decode_error(ErrorCode::ChecksumMismatch);
    }

    EffectState state;
    state.generation = generation;
    state.effects.reserve(count);

    for (std::size_t index = 0; index < count; ++index) {
        Effect effect;
        effect.id = read_u32(bytes, offset);
        const std::uint8_t flags = bytes[offset++];
        if (flags > 1U) {
            return decode_error(ErrorCode::InvalidFlags, index);
        }
        effect.enabled = flags == 1U;
        effect.intensity = std::bit_cast<double>(read_u64(bytes, offset));
        effect.speed = std::bit_cast<double>(read_u64(bytes, offset));
        effect.phase = std::bit_cast<double>(read_u64(bytes, offset));
        state.effects.push_back(effect);
    }

    RecoveryResult recovered = recover(state, policy);
    DecodeResult result;
    result.profile.version = version;
    result.profile.state = std::move(recovered.state);
    result.diagnostics = std::move(recovered.diagnostics);
    result.ok = recovered.accepted;
    return result;
}

}  // namespace lumen::fxrobust
