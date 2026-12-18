#include "lumen/themes/themes.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace lumen::themes {
namespace {

constexpr Color kBackground{0x11, 0x13, 0x18};
constexpr Color kSurface{0x1a, 0x1d, 0x26};
constexpr Color kText{0xf4, 0xf5, 0xf7};
constexpr Color kMutedText{0xcb, 0xd0, 0xda};
constexpr Color kAccent{0x63, 0x66, 0xf1};
constexpr Color kSecondary{0x22, 0xd3, 0xee};

struct Matrix {
    double values[3][3];
};

constexpr Matrix kProtanopia{{
    {0.152286, 1.052583, -0.204868},
    {0.114503, 0.786281, 0.099216},
    {-0.003882, -0.048116, 1.051998}
}};

constexpr Matrix kDeuteranopia{{
    {0.367322, 0.860646, -0.227968},
    {0.280085, 0.672501, 0.047413},
    {-0.011820, 0.042940, 0.968881}
}};

constexpr Matrix kTritanopia{{
    {1.255528, -0.076749, -0.178779},
    {-0.078411, 0.930809, 0.147602},
    {0.004733, 0.691367, 0.303600}
}};

double to_linear(std::uint8_t channel) {
    const double value = static_cast<double>(channel) / 255.0;
    if (value <= 0.04045) {
        return value / 12.92;
    }
    return std::pow((value + 0.055) / 1.055, 2.4);
}

std::uint8_t to_srgb(double value) {
    const double clamped = std::clamp(value, 0.0, 1.0);
    const double encoded = clamped <= 0.0031308
        ? clamped * 12.92
        : 1.055 * std::pow(clamped, 1.0 / 2.4) - 0.055;
    return static_cast<std::uint8_t>(
        std::lround(std::clamp(encoded, 0.0, 1.0) * 255.0));
}

Color apply_matrix(Color color, const Matrix& matrix) {
    const double input[3]{
        to_linear(color.r),
        to_linear(color.g),
        to_linear(color.b)
    };
    double output[3]{};

    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            output[row] += matrix.values[row][column] * input[column];
        }
    }

    return {to_srgb(output[0]), to_srgb(output[1]), to_srgb(output[2])};
}

Color grayscale(Color color) {
    const double luminance =
        0.2126 * to_linear(color.r) +
        0.7152 * to_linear(color.g) +
        0.0722 * to_linear(color.b);
    const auto channel = to_srgb(luminance);
    return {channel, channel, channel};
}

Palette normal_palette() {
    Palette palette;
    palette.background = kBackground;
    palette.surface = kSurface;
    palette.text = kText;
    palette.muted_text = kMutedText;
    palette.accent = kAccent;
    palette.secondary = kSecondary;
    palette.statuses = {{
        {StatusKind::Success, {0x4a, 0xde, 0x80}, Shape::Check, "Success"},
        {StatusKind::Warning, {0xfa, 0xcc, 0x15}, Shape::Triangle, "Warning"},
        {StatusKind::Error, {0xfb, 0x71, 0x85}, Shape::Octagon, "Error"},
        {StatusKind::Info, {0x38, 0xbd, 0xf8}, Shape::Diamond, "Info"}
    }};
    return palette;
}

Palette high_contrast_palette() {
    Palette palette;
    palette.background = {0x00, 0x00, 0x00};
    palette.surface = {0x08, 0x08, 0x08};
    palette.text = {0xff, 0xff, 0xff};
    palette.muted_text = {0xf3, 0xf4, 0xf6};
    palette.accent = {0xa5, 0xb4, 0xfc};
    palette.secondary = {0x67, 0xe8, 0xf9};
    palette.statuses = {{
        {StatusKind::Success, {0x86, 0xef, 0xac}, Shape::Check, "Success"},
        {StatusKind::Warning, {0xfd, 0xe0, 0x47}, Shape::Triangle, "Warning"},
        {StatusKind::Error, {0xfd, 0xa4, 0xaf}, Shape::Octagon, "Error"},
        {StatusKind::Info, {0x7d, 0xd3, 0xfc}, Shape::Diamond, "Info"}
    }};
    return palette;
}

void transform_palette(Palette& palette, Variant variant) {
    const auto transform = [variant](Color color) {
        return simulate_color_vision(color, variant);
    };

    palette.background = transform(palette.background);
    palette.surface = transform(palette.surface);
    palette.text = transform(palette.text);
    palette.muted_text = transform(palette.muted_text);
    palette.accent = transform(palette.accent);
    palette.secondary = transform(palette.secondary);
    for (auto& status : palette.statuses) {
        status.color = transform(status.color);
    }
}

std::string number_text(double value) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(6) << value;
    return stream.str();
}

void append_json_string(std::string& output, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    output.push_back('"');

    for (const unsigned char ch : value) {
        switch (ch) {
        case '"': output += "\\\""; break;
        case '\\': output += "\\\\"; break;
        case '\b': output += "\\b"; break;
        case '\f': output += "\\f"; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default:
            if (ch < 0x20) {
                output += "\\u00";
                output.push_back(hex[(ch >> 4U) & 0x0fU]);
                output.push_back(hex[ch & 0x0fU]);
            } else {
                output.push_back(static_cast<char>(ch));
            }
        }
    }

    output.push_back('"');
}

void append_json_color(std::string& output, Color color) {
    append_json_string(output, to_hex(color));
}

double luminance(Color color) {
    return 0.2126 * to_linear(color.r) +
           0.7152 * to_linear(color.g) +
           0.0722 * to_linear(color.b);
}

} // namespace

std::string_view variant_name(Variant variant) {
    switch (variant) {
    case Variant::Normal: return "normal";
    case Variant::HighContrast: return "high-contrast";
    case Variant::Protanopia: return "protanopia";
    case Variant::Deuteranopia: return "deuteranopia";
    case Variant::Tritanopia: return "tritanopia";
    case Variant::Monochrome: return "monochrome";
    }
    return "unknown";
}

std::string_view status_name(StatusKind kind) {
    switch (kind) {
    case StatusKind::Success: return "success";
    case StatusKind::Warning: return "warning";
    case StatusKind::Error: return "error";
    case StatusKind::Info: return "info";
    }
    return "unknown";
}

std::string_view shape_name(Shape shape) {
    switch (shape) {
    case Shape::Check: return "check";
    case Shape::Triangle: return "triangle";
    case Shape::Octagon: return "octagon";
    case Shape::Diamond: return "diamond";
    }
    return "unknown";
}

std::string to_hex(Color color) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result(7, '0');
    result[0] = '#';

    const auto write_byte = [&result](std::size_t offset, std::uint8_t value) {
        constexpr char digits[] = "0123456789ABCDEF";
        result[offset] = digits[(value >> 4U) & 0x0fU];
        result[offset + 1] = digits[value & 0x0fU];
    };
    (void)hex;

    write_byte(1, color.r);
    write_byte(3, color.g);
    write_byte(5, color.b);
    return result;
}

Color simulate_color_vision(Color color, Variant variant) {
    switch (variant) {
    case Variant::Protanopia:
        return apply_matrix(color, kProtanopia);
    case Variant::Deuteranopia:
        return apply_matrix(color, kDeuteranopia);
    case Variant::Tritanopia:
        return apply_matrix(color, kTritanopia);
    case Variant::Monochrome:
        return grayscale(color);
    case Variant::Normal:
    case Variant::HighContrast:
        return color;
    }
    return color;
}

Theme create_theme(Variant variant) {
    Theme theme;
    theme.variant = variant;
    theme.name = "LUMEN ";
    theme.name += variant_name(variant);

    if (variant == Variant::HighContrast) {
        theme.tokens = high_contrast_palette();
        theme.text_contrast_gate = 7.0;
        theme.ui_contrast_gate = 4.5;
    } else {
        theme.tokens = normal_palette();
        if (variant != Variant::Normal) {
            transform_palette(theme.tokens, variant);
        }
    }
    return theme;
}

double contrast_ratio(Color foreground, Color background) {
    const double foreground_luminance = luminance(foreground);
    const double background_luminance = luminance(background);
    const double lighter = std::max(foreground_luminance, background_luminance);
    const double darker = std::min(foreground_luminance, background_luminance);
    return (lighter + 0.05) / (darker + 0.05);
}

Validation validate_theme(const Theme& theme) {
    Validation result;
    result.valid = std::isfinite(theme.text_contrast_gate) &&
                   std::isfinite(theme.ui_contrast_gate) &&
                   theme.text_contrast_gate >= 1.0 &&
                   theme.ui_contrast_gate >= 1.0;

    const auto add_check = [&result](
        std::string foreground_name,
        Color foreground,
        std::string background_name,
        Color background,
        double required) {
        const double ratio = contrast_ratio(foreground, background);
        const bool passes = ratio >= required;
        result.checks.push_back({
            std::move(foreground_name),
            std::move(background_name),
            ratio,
            required,
            passes
        });
        result.valid = result.valid && passes;
    };

    add_check("text", theme.tokens.text, "background", theme.tokens.background,
              theme.text_contrast_gate);
    add_check("text", theme.tokens.text, "surface", theme.tokens.surface,
              theme.text_contrast_gate);
    add_check("muted_text", theme.tokens.muted_text, "background",
              theme.tokens.background, theme.text_contrast_gate);
    add_check("muted_text", theme.tokens.muted_text, "surface",
              theme.tokens.surface, theme.text_contrast_gate);

    add_check("accent", theme.tokens.accent, "background", theme.tokens.background,
              theme.ui_contrast_gate);
    add_check("accent", theme.tokens.accent, "surface", theme.tokens.surface,
              theme.ui_contrast_gate);
    add_check("secondary", theme.tokens.secondary, "background",
              theme.tokens.background, theme.ui_contrast_gate);
    add_check("secondary", theme.tokens.secondary, "surface", theme.tokens.surface,
              theme.ui_contrast_gate);

    for (const auto& status : theme.tokens.statuses) {
        const std::string name = "status." + std::string(status_name(status.kind));
        add_check(name, status.color, "background", theme.tokens.background,
                  theme.ui_contrast_gate);
        add_check(name, status.color, "surface", theme.tokens.surface,
                  theme.ui_contrast_gate);
    }

    return result;
}

std::vector<DiffEntry> diff_themes(const Theme& before, const Theme& after) {
    std::vector<DiffEntry> changes;
    const auto add = [&changes](
        std::string path, std::string old_value, std::string new_value) {
        if (old_value != new_value) {
            changes.push_back({
                std::move(path),
                std::move(old_value),
                std::move(new_value)
            });
        }
    };
    const auto add_color = [&add](
        std::string path, Color old_color, Color new_color) {
        add(std::move(path), to_hex(old_color), to_hex(new_color));
    };

    add("name", before.name, after.name);
    add("variant", std::string(variant_name(before.variant)),
        std::string(variant_name(after.variant)));
    add("text_contrast_gate", number_text(before.text_contrast_gate),
        number_text(after.text_contrast_gate));
    add("ui_contrast_gate", number_text(before.ui_contrast_gate),
        number_text(after.ui_contrast_gate));

    add_color("tokens.background", before.tokens.background,
              after.tokens.background);
    add_color("tokens.surface", before.tokens.surface, after.tokens.surface);
    add_color("tokens.text", before.tokens.text, after.tokens.text);
    add_color("tokens.muted_text", before.tokens.muted_text,
              after.tokens.muted_text);
    add_color("tokens.accent", before.tokens.accent, after.tokens.accent);
    add_color("tokens.secondary", before.tokens.secondary,
              after.tokens.secondary);

    for (std::size_t index = 0; index < before.tokens.statuses.size(); ++index) {
        const auto& old_status = before.tokens.statuses[index];
        const auto& new_status = after.tokens.statuses[index];
        const std::string prefix = "tokens.statuses[" + std::to_string(index) + "]";
        add(prefix + ".kind", std::string(status_name(old_status.kind)),
            std::string(status_name(new_status.kind)));
        add_color(prefix + ".color", old_status.color, new_status.color);
        add(prefix + ".shape", std::string(shape_name(old_status.shape)),
            std::string(shape_name(new_status.shape)));
        add(prefix + ".label", old_status.label, new_status.label);
    }

    return changes;
}

std::string export_theme(const Theme& theme) {
    std::string output;
    output.reserve(768);
    output += "{\n  \"schema\": \"lumen-theme-v1\",\n  \"name\": ";
    append_json_string(output, theme.name);
    output += ",\n  \"variant\": ";
    append_json_string(output, variant_name(theme.variant));
    output += ",\n  \"contrastGate\": {\"text\": ";
    output += number_text(theme.text_contrast_gate);
    output += ", \"ui\": ";
    output += number_text(theme.ui_contrast_gate);
    output += "},\n  \"tokens\": {\n";
    output += "    \"background\": ";
    append_json_color(output, theme.tokens.background);
    output += ",\n    \"surface\": ";
    append_json_color(output, theme.tokens.surface);
    output += ",\n    \"text\": ";
    append_json_color(output, theme.tokens.text);
    output += ",\n    \"mutedText\": ";
    append_json_color(output, theme.tokens.muted_text);
    output += ",\n    \"accent\": ";
    append_json_color(output, theme.tokens.accent);
    output += ",\n    \"secondary\": ";
    append_json_color(output, theme.tokens.secondary);
    output += ",\n    \"statuses\": [";

    for (std::size_t index = 0; index < theme.tokens.statuses.size(); ++index) {
        const auto& status = theme.tokens.statuses[index];
        output += index == 0 ? "\n      {" : ",\n      {";
        output += "\"kind\": ";
        append_json_string(output, status_name(status.kind));
        output += ", \"color\": ";
        append_json_color(output, status.color);
        output += ", \"shape\": ";
        append_json_string(output, shape_name(status.shape));
        output += ", \"label\": ";
        append_json_string(output, status.label);
        output += "}";
    }

    output += "\n    ]\n  }\n}\n";
    return output;
}

} // namespace lumen::themes
