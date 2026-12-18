// LUMEN color18 — flat scenic mirror model. Virtual, not calibrated.
#include "lumen/color18/mirror.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color18 {
namespace {
using color::clamp01;
using color::LinearRgb;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.14159265358979323846;
Srgb blend(const Srgb& a, const Srgb& b, double t) {
    t = clamp01(t);
    return Srgb::fromLinear(a.toLinear() * (1.0 - t) + b.toLinear() * t);
}
} // namespace

std::vector<MirrorPreset> mirrorPresets() {
    return {
        {"silver glass mirror", {0.92, 0.93, 0.94}, 0.95, 0.05},
        {"acrylic safety mirror", {0.88, 0.90, 0.92}, 0.88, 0.15},
        {"gold mirror", {0.85, 0.62, 0.25}, 0.90, 0.08},
        {"bronze mirror", {0.62, 0.42, 0.26}, 0.82, 0.12},
        {"smoked grey mirror", {0.38, 0.40, 0.44}, 0.55, 0.10},
        {"rose mirror", {0.88, 0.62, 0.64}, 0.85, 0.08},
        {"antique mirror", {0.72, 0.68, 0.60}, 0.70, 0.45},
        {"two-way half-silvered mirror", {0.80, 0.82, 0.84}, 0.45, 0.06},
    };
}
std::optional<MirrorPreset> mirrorByName(const std::string& name) {
    for (const auto& p : mirrorPresets())
        if (name == p.name) return p;
    return std::nullopt;
}
MirrorMatch nearestMirror(const Srgb& tintColor) {
    MirrorMatch best{mirrorPresets().front(), kInf, kInf};
    for (const auto& p : mirrorPresets()) {
        const double d = color::deltaE2000Srgb(tintColor, p.tint);
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.mirror = p;
            best.deltaE = d;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

Srgb reflectedMirrorColor(const MirrorPreset& mirror, const Srgb& scene) {
    const LinearRgb tint = mirror.tint.toLinear();
    const double peak = std::max({tint.r, tint.g, tint.b, 1e-6});
    const double refl = clamp01(mirror.reflectivity01);
    const LinearRgb s = scene.toLinear();
    return Srgb::fromLinear({s.r * refl * tint.r / peak,
                             s.g * refl * tint.g / peak,
                             s.b * refl * tint.b / peak});
}

double mirrorReflectivityAtAngle(const MirrorPreset& mirror,
                                 double angleDeg) {
    const double a = color::clampd(angleDeg, 0.0, 90.0) * kPi / 180.0;
    const double r0 = clamp01(mirror.reflectivity01);
    return r0 + (1.0 - r0) * std::pow(1.0 - std::cos(a), 5.0);
}
double angleForMirrorReflectivity(const MirrorPreset& mirror,
                                  double targetReflectivity01) {
    const double r0 = clamp01(mirror.reflectivity01);
    if (targetReflectivity01 <= r0) return 0.0;
    if (targetReflectivity01 >= 1.0) return 90.0; // grazing limit
    const double cosA =
        1.0 - std::pow((targetReflectivity01 - r0) / (1.0 - r0), 0.2);
    return std::acos(color::clampd(cosA, -1.0, 1.0)) * 180.0 / kPi;
}

double mirrorFoxingFraction(double years, double humidity01) {
    if (!(years > 0.0)) return 0.0;
    return 1.0 - std::exp(-0.05 * (0.2 + clamp01(humidity01)) * years);
}
double yearsForMirrorFoxing(double fraction01, double humidity01) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0) return kInf;
    return -std::log(1.0 - fraction01) /
           (0.05 * (0.2 + clamp01(humidity01)));
}
Srgb foxedMirrorColor(const MirrorPreset& mirror, const Srgb& scene,
                      double years, double humidity01) {
    return blend(reflectedMirrorColor(mirror, scene), {0.25, 0.20, 0.16},
                 0.85 * mirrorFoxingFraction(years, humidity01));
}

double twoWayVisibility(double frontLuminance, double backLuminance) {
    const double front = std::max(0.0, frontLuminance);
    const double back = std::max(0.0, backLuminance);
    if (front + back <= 0.0) return 0.0;
    return back / (front + back);
}
double backLuminanceForVisibility(double frontLuminance,
                                  double targetVisibility01) {
    if (targetVisibility01 <= 0.0) return 0.0;
    if (targetVisibility01 >= 1.0) return kInf;
    return std::max(0.0, frontLuminance) * targetVisibility01 /
           (1.0 - targetVisibility01);
}
Srgb twoWayMirrorColor(const MirrorPreset& mirror, const Srgb& frontScene,
                       const Srgb& backScene, double frontLuminance,
                       double backLuminance) {
    const double vis = twoWayVisibility(frontLuminance, backLuminance);
    return blend(reflectedMirrorColor(mirror, frontScene), backScene,
                 0.9 * vis);
}

double mirrorGlossWidthDeg(const MirrorPreset& mirror) {
    return 3.0 + clamp01(mirror.roughness01) * 40.0;
}
Srgb mirrorHighlightColor(const MirrorPreset& mirror, const Srgb& scene,
                          double angleFromSpecularDeg) {
    const double width = mirrorGlossWidthDeg(mirror);
    const double fall =
        std::exp(-std::pow(angleFromSpecularDeg / width, 2.0));
    const double amount = 0.6 * clamp01(mirror.reflectivity01) * fall;
    return Srgb::fromLinear(reflectedMirrorColor(mirror, scene).toLinear() +
                            LinearRgb{1, 1, 1} * amount);
}

std::string explainMirror(const MirrorPreset& mirror) {
    std::ostringstream os;
    os << mirror.name << ": scenic mirror, reflectivity "
       << static_cast<int>(
              std::lround(clamp01(mirror.reflectivity01) * 100.0))
       << "% at normal incidence, rising at grazing angles; silvering "
          "foxes with humidity. Virtual/parametric, not calibrated.";
    return os.str();
}

} // namespace lumen::color18
