#pragma once
// LUMEN color science — gel / filter library.
// All entries are ORIGINAL approximations authored for LUMEN (descriptive
// names, invented transmittance values in the spirit of common stage gels).
// No manufacturer names, numbers or measured data are reproduced.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color {

enum class GelCategory {
    Warm, Cool, Primary, Pastel, Correction, Diffusion, NeutralDensity, Effect
};
const char* gelCategoryName(GelCategory c);

struct Gel {
    std::string id;            // stable slug, e.g. "deep-amber"
    std::string name;          // descriptive display name
    GelCategory category = GelCategory::Effect;
    LinearRgb transmittance{1, 1, 1}; // per-channel (linear sRGB approx)
    double diffusion = 0.0;    // 0 = clear, 1 = full frost (beam softening)
    double miredShift = 0.0;   // correction gels: + warms, - cools
    std::string note;          // typical use, original wording

    // Luminous transmission vs a neutral source, 0..1 (approx).
    [[nodiscard]] double transmissionY() const;
    [[nodiscard]] Srgb previewSrgb(double sourceKelvin = 3200.0) const;
    [[nodiscard]] Xy chromaticity(double sourceKelvin = 3200.0) const;
};

const std::vector<Gel>& gelLibrary();
std::optional<Gel> findGel(const std::string& idOrName); // case-insensitive
std::vector<Gel> gelsInCategory(GelCategory c);
std::vector<Gel> searchGels(const std::string& query); // id/name/note substring

// Apply gel(s) to a source color (linear RGB multiplication model).
LinearRgb applyGel(const LinearRgb& source, const Gel& gel);
LinearRgb applyGels(const LinearRgb& source, const std::vector<Gel>& gels);
// Combined gel from a stack: transmittances multiply, diffusion combines
// as 1-(1-a)(1-b), mired shifts add.
Gel stackGels(const std::vector<Gel>& gels);
// Kelvin after a correction gel (uses miredShift; identity for color gels
// unless they carry a shift).
double kelvinThroughGel(double sourceKelvin, const Gel& gel);

// Nearest library gel whose preview (over sourceKelvin) matches target.
struct GelMatch { Gel gel; double deltaE = 0; };
std::optional<GelMatch> nearestGel(const Srgb& target, double sourceKelvin = 3200.0,
                                   std::optional<GelCategory> onlyCategory = std::nullopt);
std::vector<GelMatch> nearestGels(const Srgb& target, size_t count,
                                  double sourceKelvin = 3200.0);

} // namespace lumen::color
