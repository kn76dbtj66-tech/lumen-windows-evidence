#include "lumen/themes/themes.hpp"

#include <array>
#include <iostream>
#include <string>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

} // namespace

int main() {
    using namespace lumen::themes;

    CHECK(contrast_ratio({0xff, 0xff, 0xff}, {0x00, 0x00, 0x00}) == 21.0);
    CHECK(to_hex({0x63, 0x66, 0xf1}) == "#6366F1");

    const Theme normal = create_theme(Variant::Normal);
    CHECK((normal.tokens.background == Color{0x11, 0x13, 0x18})); // coordinator fix: macro commas
    CHECK(validate_theme(normal).valid);
    CHECK(validate_theme(normal).checks.size() == 16U); // coordinator fix count

    const Theme high_contrast = create_theme(Variant::HighContrast);
    CHECK(high_contrast.text_contrast_gate == 7.0);
    CHECK(high_contrast.ui_contrast_gate == 4.5);
    CHECK(validate_theme(high_contrast).valid);

    constexpr std::array variants{
        Variant::Normal,
        Variant::HighContrast,
        Variant::Protanopia,
        Variant::Deuteranopia,
        Variant::Tritanopia,
        Variant::Monochrome
    };
    for (const Variant variant : variants) {
        CHECK(validate_theme(create_theme(variant)).valid);
    }

    const Color sample{100, 150, 200};
    CHECK(simulate_color_vision(sample, Variant::Normal) == sample);
    CHECK(simulate_color_vision(sample, Variant::HighContrast) == sample);
    CHECK(simulate_color_vision(sample, Variant::Protanopia) != sample);
    const Color gray = simulate_color_vision(sample, Variant::Monochrome);
    CHECK(gray.r == gray.g && gray.g == gray.b);

    const Theme protanopia = create_theme(Variant::Protanopia);
    CHECK(protanopia.tokens.accent ==
          simulate_color_vision(normal.tokens.accent, Variant::Protanopia));

    for (std::size_t index = 0; index < normal.tokens.statuses.size(); ++index) {
        CHECK(protanopia.tokens.statuses[index].shape ==
              normal.tokens.statuses[index].shape);
        CHECK(protanopia.tokens.statuses[index].label ==
              normal.tokens.statuses[index].label);
    }

    Theme low_contrast = normal;
    low_contrast.tokens.text = {0x00, 0x00, 0x00};
    CHECK(!validate_theme(low_contrast).valid);

    Theme edited = normal;
    edited.name = "LUMEN custom";
    edited.tokens.accent = {0x80, 0x90, 0xff};
    const auto changes = diff_themes(normal, edited);
    CHECK(changes.size() == 2U);
    CHECK(changes[0].path == "name");
    CHECK(changes[1].path == "tokens.accent");

    const std::string exported = export_theme(normal);
    CHECK(exported == export_theme(normal));
    CHECK(exported.find("\"schema\": \"lumen-theme-v1\"") != std::string::npos);
    CHECK(exported.find("\"shape\": \"triangle\"") != std::string::npos);

    Theme quoted = normal;
    quoted.name = "demo\"theme";
    CHECK(export_theme(quoted).find("demo\\\"theme") != std::string::npos);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << "\n";
    return 1;
}
