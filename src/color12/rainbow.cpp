#include "lumen/color12/rainbow.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::color12 {
namespace {
double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
constexpr double kRad2Deg = 180.0 / M_PI;
} // namespace

double waterRefractiveIndex(double wavelengthNm) {
    const double um = color::clampd(sane(wavelengthNm, 550), 380, 780) / 1000.0;
    return 1.324 + 0.00311 / (um * um);
}
double bowAngleDeg(int order, double wavelengthNm) {
    if (order != 1 && order != 2) return 0;
    const double n = waterRefractiveIndex(wavelengthNm);
    const double k = static_cast<double>(order);
    // Descartes minimum-deviation ray: cos(i) = sqrt((n^2-1)/(k(k+2))).
    const double cosI = std::sqrt((n * n - 1) / (k * (k + 2)));
    const double i = std::acos(color::clampd(cosI, -1, 1));
    const double r = std::asin(std::sin(i) / n);
    const double deviation = (order == 1)
                                 ? M_PI + 2 * i - 4 * r
                                 : 2 * M_PI + 2 * i - 6 * r;
    const double angle = (order == 1) ? (M_PI - deviation)
                                      : (deviation - M_PI);
    return angle * kRad2Deg;
}
double bowWidthDeg(int order) {
    if (order != 1 && order != 2) return 0;
    return std::abs(bowAngleDeg(order, 700) - bowAngleDeg(order, 400));
}
double alexanderDarkBandDeg() {
    return bowAngleDeg(2, 700) - bowAngleDeg(1, 700);
}

Srgb spectralPreviewColor(double wavelengthNm) {
    static constexpr std::array<std::pair<double, double>, 7> kHue{{
        {400, 270}, {450, 240}, {500, 160}, {530, 120},
        {580, 55}, {620, 25}, {700, 0}}};
    const double lambda = color::clampd(sane(wavelengthNm, 550), 400, 700);
    double hue = 0;
    for (std::size_t i = 1; i < kHue.size(); ++i)
        if (lambda <= kHue[i].first) {
            const auto [x0, y0] = kHue[i - 1];
            const auto [x1, y1] = kHue[i];
            hue = y0 + (y1 - y0) * (lambda - x0) / (x1 - x0);
            break;
        }
    return color::hsvToSrgb({hue, 1.0, 1.0});
}
std::vector<BowStop> bowSpectrumStops(int order, int stops) {
    stops = std::max(2, std::min(stops, 256));
    std::vector<BowStop> out;
    out.reserve(static_cast<std::size_t>(stops));
    for (int i = 0; i < stops; ++i) {
        const double lambda = 400.0 + 300.0 * i / (stops - 1);
        out.push_back({lambda, bowAngleDeg(order, lambda),
                       spectralPreviewColor(lambda)});
    }
    return out;
}

double bowArcHeightDeg(int order, double sunElevationDeg) {
    if (order != 1 && order != 2) return -90;
    return bowAngleDeg(order, 550) - sane(sunElevationDeg);
}
bool bowVisible(int order, double sunElevationDeg) {
    return bowArcHeightDeg(order, sunElevationDeg) > 0;
}
double bowVisibleFraction(int order, double sunElevationDeg) {
    if (order != 1 && order != 2) return 0;
    const double radius = bowAngleDeg(order, 550);
    const double ratio =
        color::clampd(sane(sunElevationDeg) / radius, -1, 1);
    return std::acos(ratio) / M_PI;
}

double bowSaturation(double dropDiameterMm) {
    const double d = std::max(0.0, sane(dropDiameterMm));
    return 1.0 - std::exp(-d / 0.5);
}
double bowIntensityRelative(int order, double dropDiameterMm) {
    if (order != 1 && order != 2) return 0;
    const double base = (order == 1) ? 1.0 : 0.18;
    return base * (0.25 + 0.75 * bowSaturation(dropDiameterMm));
}
double supernumerarySpacingDeg(double dropDiameterMm, double wavelengthNm) {
    const double d = std::max(0.02, sane(dropDiameterMm, 0.5));
    const double lambda = color::clampd(sane(wavelengthNm, 550), 380, 780);
    return std::min(5.0, 0.45 * (lambda / 550.0) / d);
}

std::string explainRainbow(double sunElevationDeg, double dropDiameterMm) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(2)
       << "Sun at " << sane(sunElevationDeg) << " deg, drops "
       << sane(dropDiameterMm) << " mm: primary bow "
       << bowAngleDeg(1, 400) << ".." << bowAngleDeg(1, 700)
       << " deg (arc height " << bowArcHeightDeg(1, sunElevationDeg)
       << " deg, " << (bowVisible(1, sunElevationDeg) ? "visible" : "below horizon")
       << "), secondary reversed at " << bowAngleDeg(2, 700) << ".."
       << bowAngleDeg(2, 400) << " deg, Alexander dark band "
       << alexanderDarkBandDeg() << " deg wide, saturation "
       << bowSaturation(dropDiameterMm) << ".";
    return os.str();
}
} // namespace lumen::color12
