#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lumen::lightui {

enum class RendererQuality : std::uint8_t {
    low,
    medium,
    high,
    ultra
};

struct EffectToggles {
    bool antialiasing{true};
    bool bloom{true};
    bool motion_blur{false};
    bool particles{true};
    bool reflections{false};
    bool shadows{true};

    bool operator==(const EffectToggles&) const = default;
};

struct PerformanceProfile {
    // Target frame duration in milliseconds. Valid range: 1..1000.
    std::uint32_t frame_budget_ms{16};
    RendererQuality renderer_quality{RendererQuality::high};
    EffectToggles effects{};

    bool operator==(const PerformanceProfile&) const = default;
};

struct RuntimeSample {
    double fps{0.0};
    double temperature_c{0.0};
};

struct AdaptiveRules {
    // Ratios are relative to the profile's target FPS.
    double fps_warning_ratio{0.80};
    double fps_critical_ratio{0.50};
    double temperature_warning_c{85.0};
    double temperature_critical_c{95.0};
};

struct AutoDegradeResult {
    PerformanceProfile profile{};
    bool valid_input{false};
    bool fps_pressure{false};
    bool thermal_pressure{false};
    std::uint8_t requested_steps{0};
    std::uint8_t applied_steps{0};
    bool changed{false};
};

[[nodiscard]] bool is_valid_profile(const PerformanceProfile& profile) noexcept;
[[nodiscard]] bool is_valid_adaptive_rules(const AdaptiveRules& rules) noexcept;

// Each step disables the first enabled effect in this order:
// motion blur, reflections, bloom, shadows, particles, antialiasing.
// Once all effects are off, steps lower renderer quality:
// ultra -> high -> medium -> low. The function never restores settings.
[[nodiscard]] AutoDegradeResult auto_degrade(
    const PerformanceProfile& profile,
    const RuntimeSample& sample,
    const AdaptiveRules& rules = {}) noexcept;

// Encodes the versioned, line-based LUMEN_LIGHTUI_PROFILE format.
// Returns an empty string for an invalid profile.
[[nodiscard]] std::string encode_profile(const PerformanceProfile& profile);

// Accepts fields in any order and permits one trailing newline.
// Rejects unknown, duplicate, missing, malformed, or out-of-range fields.
[[nodiscard]] std::optional<PerformanceProfile> decode_profile(
    std::string_view encoded);

} // namespace lumen::lightui
