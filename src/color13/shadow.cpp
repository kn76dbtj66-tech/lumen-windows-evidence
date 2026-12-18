// LUMEN color13 — coloured shadows & penumbra geometry. Virtual only.
#include "lumen/color13/shadow.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color13 {
namespace {
double nonNeg(double v) { return std::isfinite(v) ? std::max(0.0, v) : 0.0; }
} // namespace

LinearRgb totalLight(const std::vector<ShadowSource>& sources,
                     const LinearRgb& ambient) {
    LinearRgb sum = ambient;
    for (const auto& s : sources) sum = sum + s.color * nonNeg(s.intensity);
    return sum;
}

LinearRgb shadowLight(const std::vector<ShadowSource>& sources,
                      std::size_t blockedIndex, double occlusion,
                      const LinearRgb& ambient) {
    LinearRgb sum = ambient;
    const double occ = color::clamp01(occlusion);
    for (std::size_t i = 0; i < sources.size(); ++i) {
        const double scale = (i == blockedIndex) ? (1.0 - occ) : 1.0;
        sum = sum + sources[i].color * (nonNeg(sources[i].intensity) * scale);
    }
    return sum;
}

Srgb shadowPreview(const std::vector<ShadowSource>& sources,
                   std::size_t blockedIndex, double occlusion,
                   const LinearRgb& ambient) {
    return Srgb::fromLinear(shadowLight(sources, blockedIndex, occlusion, ambient));
}

double lightLuminance(const LinearRgb& light) {
    return 0.2126 * light.r + 0.7152 * light.g + 0.0722 * light.b;
}

double shadowContrastRatio(const std::vector<ShadowSource>& sources,
                           std::size_t blockedIndex, const LinearRgb& ambient) {
    const double lit = lightLuminance(totalLight(sources, ambient));
    const double sh = lightLuminance(shadowLight(sources, blockedIndex, 1.0, ambient));
    if (sh <= 0.0) return lit > 0.0 ? std::numeric_limits<double>::infinity() : 1.0;
    return lit / sh;
}

double shadowStops(const std::vector<ShadowSource>& sources,
                   std::size_t blockedIndex, const LinearRgb& ambient) {
    const double ratio = shadowContrastRatio(sources, blockedIndex, ambient);
    if (std::isinf(ratio)) return std::numeric_limits<double>::infinity();
    return std::log2(std::max(ratio, 1e-12));
}

double fillForShadowStops(const std::vector<ShadowSource>& sources,
                          std::size_t blockedIndex, double targetStops,
                          const LinearRgb& ambient) {
    if (!(targetStops > 0.0)) return std::numeric_limits<double>::infinity();
    const double lit = lightLuminance(totalLight(sources, ambient));
    const double sh = lightLuminance(shadowLight(sources, blockedIndex, 1.0, ambient));
    const double ratio = std::pow(2.0, targetStops);
    // (lit + x) / (sh + x) = ratio  =>  x = (lit - ratio*sh) / (ratio - 1)
    const double x = (lit - ratio * sh) / (ratio - 1.0);
    return std::max(0.0, x);
}

double penumbraWidthM(double sourceDiameterM, double sourceToOccluderM,
                      double occluderToScreenM) {
    if (sourceToOccluderM <= 0.0 || occluderToScreenM < 0.0) return 0.0;
    return nonNeg(sourceDiameterM) * occluderToScreenM / sourceToOccluderM;
}

double umbraWidthM(double occluderWidthM, double sourceDiameterM,
                   double sourceToOccluderM, double occluderToScreenM) {
    if (sourceToOccluderM <= 0.0 || occluderToScreenM < 0.0) return 0.0;
    const double w = nonNeg(occluderWidthM);
    const double u = w + (w - nonNeg(sourceDiameterM)) *
                             occluderToScreenM / sourceToOccluderM;
    return std::max(0.0, u);
}

double projectedWidthM(double occluderWidthM, double sourceToOccluderM,
                       double occluderToScreenM) {
    if (sourceToOccluderM <= 0.0 || occluderToScreenM < 0.0) return 0.0;
    return nonNeg(occluderWidthM) *
           (sourceToOccluderM + occluderToScreenM) / sourceToOccluderM;
}

double edgeSoftness(double occluderWidthM, double sourceDiameterM,
                    double sourceToOccluderM, double occluderToScreenM) {
    const double pen = penumbraWidthM(sourceDiameterM, sourceToOccluderM,
                                      occluderToScreenM);
    const double umb = umbraWidthM(occluderWidthM, sourceDiameterM,
                                   sourceToOccluderM, occluderToScreenM);
    const double footprint = umb + 2.0 * pen;
    if (footprint <= 0.0) return 0.0;
    return color::clamp01(2.0 * pen / footprint);
}

double occlusionAtOffset(double offsetM, double penumbraWidthM) {
    if (penumbraWidthM <= 0.0) return offsetM >= 0.0 ? 1.0 : 0.0;
    const double t = color::clamp01(offsetM / penumbraWidthM + 0.5);
    return t * t * (3.0 - 2.0 * t); // smoothstep
}

LinearRgb shadowLightAtOffset(const std::vector<ShadowSource>& sources,
                              std::size_t blockedIndex, double offsetM,
                              double penumbraWidthM, const LinearRgb& ambient) {
    return shadowLight(sources, blockedIndex,
                       occlusionAtOffset(offsetM, penumbraWidthM), ambient);
}

double throwForPenumbraM(double desiredPenumbraM, double sourceDiameterM,
                         double sourceToOccluderM) {
    if (sourceDiameterM <= 0.0)
        return std::numeric_limits<double>::infinity();
    if (sourceToOccluderM <= 0.0 || desiredPenumbraM < 0.0) return 0.0;
    return desiredPenumbraM * sourceToOccluderM / sourceDiameterM;
}

std::string explainShadow(const std::vector<ShadowSource>& sources,
                          std::size_t blockedIndex, const LinearRgb& ambient) {
    std::ostringstream os;
    const Srgb sh = shadowPreview(sources, blockedIndex, 1.0, ambient);
    os << "shadow of source " << blockedIndex << " of " << sources.size()
       << ": residual colour " << sh.toHex() << " (lit by the unblocked "
       << "sources + ambient), contrast "
       << shadowContrastRatio(sources, blockedIndex, ambient) << ":1 = "
       << shadowStops(sources, blockedIndex, ambient)
       << " stops below the lit area; fill to reach 2 stops: "
       << fillForShadowStops(sources, blockedIndex, 2.0, ambient)
       << " (neutral, relative). Virtual light only.";
    return os.str();
}

} // namespace lumen::color13
