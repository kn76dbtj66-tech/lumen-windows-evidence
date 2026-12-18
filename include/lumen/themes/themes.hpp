#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::themes {

enum class Variant {
    Normal,
    HighContrast,
    Protanopia,
    Deuteranopia,
    Tritanopia,
    Monochrome
};

enum class StatusKind {
    Success,
    Warning,
    Error,
    Info
};

enum class Shape {
    Check,
    Triangle,
    Octagon,
    Diamond
};

struct Color {
    std::uint8_t r{};
    std::uint8_t g{};
    std::uint8_t b{};

    bool operator==(const Color&) const = default;
};

struct StatusToken {
    StatusKind kind{};
    Color color{};
    Shape shape{};
    std::string label;

    bool operator==(const StatusToken&) const = default;
};

struct Palette {
    Color background{};
    Color surface{};
    Color text{};
    Color muted_text{};
    Color accent{};
    Color secondary{};
    std::array<StatusToken, 4> statuses{};

    bool operator==(const Palette&) const = default;
};

struct Theme {
    Variant variant{Variant::Normal};
    std::string name;
    Palette tokens;
    double text_contrast_gate{4.5};
    double ui_contrast_gate{3.0};
};

struct ContrastCheck {
    std::string foreground;
    std::string background;
    double ratio{};
    double required{};
    bool passes{};
};

struct Validation {
    bool valid{};
    std::vector<ContrastCheck> checks;
};

struct DiffEntry {
    std::string path;
    std::string before;
    std::string after;

    bool operator==(const DiffEntry&) const = default;
};

Theme create_theme(Variant variant);
Color simulate_color_vision(Color color, Variant variant);
double contrast_ratio(Color foreground, Color background);
Validation validate_theme(const Theme& theme);
std::vector<DiffEntry> diff_themes(const Theme& before, const Theme& after);
std::string export_theme(const Theme& theme);
std::string to_hex(Color color);

std::string_view variant_name(Variant variant);
std::string_view status_name(StatusKind kind);
std::string_view shape_name(Shape shape);

} // namespace lumen::themes
