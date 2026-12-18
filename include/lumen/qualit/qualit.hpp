#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lumen::qualit {

enum class quality_tier : std::uint8_t {
    low,
    medium,
    high,
    ultra
};

struct feature_profile {
    bool haze{false};
    bool shadows{false};
    std::uint16_t beam_segments{8};
    double resolution_scale{0.50};

    friend constexpr bool operator==(const feature_profile&,
                                     const feature_profile&) = default;
};

struct settings {
    quality_tier initial_tier{quality_tier::high};
    bool adaptive{true};
    bool low_power{false};
    std::optional<quality_tier> manual_override{};
    double target_frame_ms{16.6667};

    friend bool operator==(const settings&, const settings&) = default;
};

[[nodiscard]] std::string_view to_string(quality_tier tier) noexcept;
[[nodiscard]] bool parse_quality_tier(std::string_view text,
                                      quality_tier& result) noexcept;
[[nodiscard]] bool valid_settings(const settings& value) noexcept;

// Returns the selected tier's virtual feature profile. Low power disables
// haze and shadows, caps beam segments at 16, and caps resolution at 0.75.
[[nodiscard]] feature_profile profile_for(quality_tier tier,
                                          bool low_power = false) noexcept;

// Invalid settings encode as an empty string; malformed or unsupported input
// decodes to std::nullopt.
[[nodiscard]] std::string encode_settings(const settings& value);
[[nodiscard]] std::optional<settings> decode_settings(std::string_view text);

class model {
public:
    explicit model(settings initial = {});

    // Invalid settings are rejected without changing the current model.
    [[nodiscard]] bool configure(const settings& value) noexcept;
    [[nodiscard]] settings configuration() const noexcept;

    [[nodiscard]] quality_tier adaptive_tier() const noexcept;
    [[nodiscard]] quality_tier active_tier() const noexcept;
    [[nodiscard]] feature_profile active_profile() const noexcept;

    // Samples above 110% of the target step down after 3 consecutive frames.
    // Samples at or below 80% step up after 8 consecutive frames.
    // Invalid, neutral, disabled, or manually overridden samples do not adapt.
    void sample_frame_time(double frame_time_ms) noexcept;

    // Passing nullopt clears the override. Invalid tier values are ignored.
    void set_manual_override(
        std::optional<quality_tier> override_tier) noexcept;

private:
    void clear_hysteresis() noexcept;

    settings settings_{};
    quality_tier adaptive_tier_{quality_tier::high};
    std::uint8_t slow_samples_{0};
    std::uint8_t fast_samples_{0};
};

} // namespace lumen::qualit
