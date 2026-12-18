#include "lumen/phaserrobust/phaserrobust.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>

namespace lumen::phaserrobust {
namespace {

constexpr double kDefaultRateHz = 0.5;
constexpr double kDefaultPhase = 0.0;
constexpr double kDefaultDepth = 0.5;
constexpr double kMaxRateHz = 20.0;
constexpr double kMaxDeltaSeconds = 60.0;
constexpr std::uint32_t kMinStages = 2;
constexpr std::uint32_t kMaxStages = 12;
constexpr std::uint64_t kScale = 1'000'000;
constexpr double kTau = 6.283185307179586476925286766559;

bool same_profile(const Profile& left, const Profile& right) noexcept {
    return left.rate_hz == right.rate_hz &&
           left.phase == right.phase &&
           left.depth == right.depth &&
           left.stages == right.stages &&
           left.enabled == right.enabled;
}

std::uint32_t hash_payload(std::string_view payload) noexcept {
    std::uint32_t hash = 2166136261U;
    for (const char byte : payload) {
        hash ^= static_cast<unsigned char>(byte);
        hash *= 16777619U;
    }
    return hash;
}

void append_unsigned(std::string& output, std::uint64_t value) {
    char buffer[32]{};
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (result.ec == std::errc{}) {
        output.append(buffer, result.ptr);
    }
}

void append_hash(std::string& output, std::uint32_t hash) {
    char buffer[8]{};
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), hash, 16);
    if (result.ec != std::errc{}) {
        return;
    }

    const auto length = static_cast<std::size_t>(result.ptr - buffer);
    output.append(8U - length, '0');
    output.append(buffer, result.ptr);
}

bool parse_unsigned(std::string_view text, std::uint64_t& value, int base) noexcept {
    if (text.empty()) {
        return false;
    }
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value, base);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

DecodeResult corrupt_result() noexcept {
    return DecodeResult{};
}

}  // namespace

SanitizeResult sanitize(Profile input) noexcept {
    Profile clean = input;
    bool used_fallback = false;

    if (!std::isfinite(input.rate_hz)) {
        clean.rate_hz = kDefaultRateHz;
        used_fallback = true;
    } else if (input.rate_hz < 0.0) {
        clean.rate_hz = 0.0;
    } else if (input.rate_hz > kMaxRateHz) {
        clean.rate_hz = kMaxRateHz;
    }

    if (!std::isfinite(input.phase)) {
        clean.phase = kDefaultPhase;
        used_fallback = true;
    } else if (input.phase < 0.0 || input.phase >= 1.0) {
        double wrapped = std::fmod(input.phase, 1.0);
        if (wrapped < 0.0) {
            wrapped += 1.0;
        }
        if (wrapped >= 1.0) {
            wrapped = 0.0;
        }
        clean.phase = wrapped;
    }

    if (!std::isfinite(input.depth)) {
        clean.depth = kDefaultDepth;
        used_fallback = true;
    } else if (input.depth < 0.0) {
        clean.depth = 0.0;
    } else if (input.depth > 1.0) {
        clean.depth = 1.0;
    }

    if (input.stages < kMinStages) {
        clean.stages = kMinStages;
    } else if (input.stages > kMaxStages) {
        clean.stages = kMaxStages;
    }

    return SanitizeResult{clean, !same_profile(input, clean), used_fallback};
}

bool valid_profile(const Profile& profile) noexcept {
    return std::isfinite(profile.rate_hz) &&
           profile.rate_hz >= 0.0 &&
           profile.rate_hz <= kMaxRateHz &&
           std::isfinite(profile.phase) &&
           profile.phase >= 0.0 &&
           profile.phase < 1.0 &&
           std::isfinite(profile.depth) &&
           profile.depth >= 0.0 &&
           profile.depth <= 1.0 &&
           profile.stages >= kMinStages &&
           profile.stages <= kMaxStages;
}

std::string encode(Profile profile) {
    const Profile clean = sanitize(profile).value;
    std::string output{"PHR1,"};

    append_unsigned(
        output, static_cast<std::uint64_t>(std::llround(clean.rate_hz * kScale)));
    output.push_back(',');
    append_unsigned(
        output, static_cast<std::uint64_t>(std::llround(clean.phase * kScale)) %
                    kScale);
    output.push_back(',');
    append_unsigned(
        output, static_cast<std::uint64_t>(std::llround(clean.depth * kScale)));
    output.push_back(',');
    append_unsigned(output, clean.stages);
    output.push_back(',');
    append_unsigned(output, clean.enabled ? 1U : 0U);

    const std::uint32_t hash = hash_payload(output);
    output.push_back(',');
    append_hash(output, hash);
    return output;
}

DecodeResult decode(std::string_view text) noexcept {
    std::array<std::string_view, 7> fields{};
    std::size_t start = 0;
    std::size_t checksum_separator = 0;

    for (std::size_t index = 0; index < fields.size(); ++index) {
        const std::size_t comma = text.find(',', start);
        if (index < fields.size() - 1U) {
            if (comma == std::string_view::npos) {
                return corrupt_result();
            }
            fields[index] = text.substr(start, comma - start);
            if (index == fields.size() - 2U) {
                checksum_separator = comma;
            }
            start = comma + 1U;
        } else {
            if (comma != std::string_view::npos) {
                return corrupt_result();
            }
            fields[index] = text.substr(start);
        }
    }

    if (fields[0] != "PHR1") {
        return corrupt_result();
    }

    std::uint64_t rate_units = 0;
    std::uint64_t phase_units = 0;
    std::uint64_t depth_units = 0;
    std::uint64_t stages = 0;
    std::uint64_t enabled = 0;
    std::uint64_t supplied_hash = 0;

    if (!parse_unsigned(fields[1], rate_units, 10) ||
        !parse_unsigned(fields[2], phase_units, 10) ||
        !parse_unsigned(fields[3], depth_units, 10) ||
        !parse_unsigned(fields[4], stages, 10) ||
        !parse_unsigned(fields[5], enabled, 10) ||
        !parse_unsigned(fields[6], supplied_hash, 16)) {
        return corrupt_result();
    }

    if (rate_units > 20U * kScale ||
        phase_units >= kScale ||
        depth_units > kScale ||
        stages < kMinStages ||
        stages > kMaxStages ||
        enabled > 1U ||
        supplied_hash > std::numeric_limits<std::uint32_t>::max()) {
        return corrupt_result();
    }

    const std::string_view payload = text.substr(0, checksum_separator);
    if (hash_payload(payload) != static_cast<std::uint32_t>(supplied_hash)) {
        return corrupt_result();
    }

    const Profile profile{
        static_cast<double>(rate_units) / static_cast<double>(kScale),
        static_cast<double>(phase_units) / static_cast<double>(kScale),
        static_cast<double>(depth_units) / static_cast<double>(kScale),
        static_cast<std::uint32_t>(stages),
        enabled == 1U
    };
    return DecodeResult{profile, DecodeStatus::ok};
}

Engine::Engine(Profile profile) noexcept {
    set_profile(profile);
}

SanitizeResult Engine::set_profile(Profile profile) noexcept {
    const SanitizeResult result = sanitize(profile);
    profile_ = result.value;
    phase_ = profile_.phase;
    return result;
}

Profile Engine::profile() const noexcept {
    return profile_;
}

Frame Engine::advance(double seconds) noexcept {
    if (!std::isfinite(seconds) || seconds < 0.0) {
        if (rejected_updates_ != std::numeric_limits<std::uint64_t>::max()) {
            ++rejected_updates_;
        }
        return Frame{phase_, modulation(), false, false};
    }

    const bool clamped = seconds > kMaxDeltaSeconds;
    const double bounded_seconds = clamped ? kMaxDeltaSeconds : seconds;
    const double cycles = profile_.rate_hz * bounded_seconds;
    double next_phase = std::fmod(phase_ + cycles, 1.0);
    if (next_phase < 0.0) {
        next_phase += 1.0;
    }
    if (!std::isfinite(next_phase) || next_phase >= 1.0) {
        next_phase = 0.0;
    }
    phase_ = next_phase;
    return Frame{phase_, modulation(), true, clamped};
}

bool Engine::invariant() const noexcept {
    return valid_profile(profile_) &&
           std::isfinite(phase_) &&
           phase_ >= 0.0 &&
           phase_ < 1.0 &&
           std::isfinite(modulation()) &&
           std::abs(modulation()) <= 1.0;
}

std::uint64_t Engine::rejected_updates() const noexcept {
    return rejected_updates_;
}

double Engine::modulation() const noexcept {
    if (!profile_.enabled || profile_.depth == 0.0) {
        return 0.0;
    }
    const double value = profile_.depth * std::sin(kTau * phase_);
    return std::isfinite(value) ? value : 0.0;
}

}  // namespace lumen::phaserrobust
