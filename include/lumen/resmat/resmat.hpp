#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lumen::resmat {

enum class DisplayProfile : std::uint8_t {
    p1080,
    p1440,
    p4k,
    ultrawide
};

enum class DpiScale : std::uint16_t {
    scale_100 = 100,
    scale_125 = 125,
    scale_150 = 150,
    scale_175 = 175,
    scale_200 = 200
};

enum class LayoutDensity : std::uint8_t {
    compact,
    comfortable,
    spacious
};

struct Size {
    std::uint32_t width{};
    std::uint32_t height{};

    friend constexpr bool operator==(const Size&, const Size&) = default;
};

struct DisplayProfileInfo {
    DisplayProfile id;
    std::string_view name;
    Size pixel_size;
};

struct WindowConstraints {
    // Minimum window size is expressed in logical pixels.
    Size minimum{800U, 500U};

    friend constexpr bool operator==(const WindowConstraints&,
                                     const WindowConstraints&) = default;
};

struct ResolutionProfile {
    DisplayProfile display{DisplayProfile::p1080};
    DpiScale dpi_scale{DpiScale::scale_100};
    LayoutDensity density{LayoutDensity::comfortable};
    WindowConstraints window{};

    friend constexpr bool operator==(const ResolutionProfile&,
                                     const ResolutionProfile&) = default;
};

struct LayoutMetrics {
    std::uint32_t spacing{};
    std::uint32_t control_height{};
    std::uint32_t font_size{};

    friend constexpr bool operator==(const LayoutMetrics&,
                                     const LayoutMetrics&) = default;
};

const std::array<DisplayProfileInfo, 4>& available_display_profiles() noexcept;
const std::array<DpiScale, 5>& available_dpi_scales() noexcept;

const DisplayProfileInfo* find_display_profile(DisplayProfile profile) noexcept;
std::optional<Size> logical_size(Size pixel_size, DpiScale scale) noexcept;
std::optional<Size> logical_display_size(DisplayProfile profile,
                                         DpiScale scale) noexcept;

std::optional<LayoutDensity> select_density(Size viewport_pixels,
                                            DpiScale scale) noexcept;
std::optional<LayoutDensity> select_density(DisplayProfile profile,
                                            DpiScale scale) noexcept;

bool is_valid(const ResolutionProfile& profile) noexcept;
bool window_meets_minimum(Size window_size,
                          const WindowConstraints& constraints) noexcept;
std::optional<LayoutMetrics> layout_metrics(
    const ResolutionProfile& profile) noexcept;

// Encoded profiles use the canonical form:
// resmat/1|display=1080p|scale=100|density=comfortable|min=800x500
std::optional<std::string> encode_profile(
    const ResolutionProfile& profile);
std::optional<ResolutionProfile> decode_profile(
    std::string_view encoded) noexcept;

} // namespace lumen::resmat
