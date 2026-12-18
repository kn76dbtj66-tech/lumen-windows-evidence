// LUMEN color science — CCT / Planckian locus implementation.
#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lumen::color {
namespace {
// Standard Planckian locus chromaticities (published CIE values, rounded).
struct LocusPoint { double kelvin, x, y; };
constexpr std::array<LocusPoint, 21> kLocus{{
    {1000, 0.6528, 0.3444}, {1500, 0.5857, 0.3931}, {2000, 0.5267, 0.4133},
    {2500, 0.4770, 0.4137}, {2700, 0.4578, 0.4101}, {3000, 0.4369, 0.4041},
    {3200, 0.4234, 0.3990}, {3500, 0.4053, 0.3907}, {4000, 0.3805, 0.3768},
    {4500, 0.3608, 0.3636}, {5000, 0.3451, 0.3516}, {5500, 0.3324, 0.3411},
    {6000, 0.3221, 0.3318}, {6500, 0.3135, 0.3237}, {7000, 0.3064, 0.3166},
    {8000, 0.2952, 0.3048}, {9000, 0.2869, 0.2956}, {10000, 0.2787, 0.2884},
    {12000, 0.2669, 0.2759}, {16000, 0.2516, 0.2565}, {25000, 0.2346, 0.2342},
}};
} // namespace

bool kelvinInRange(double kelvin) {
    return finite(kelvin) && kelvin >= kMinKelvin && kelvin <= kMaxKelvin;
}

Xy planckianXy(double kelvin) {
    const double k = clampd(finite(kelvin) ? kelvin : 6500.0, kMinKelvin, kMaxKelvin);
    if (k <= kLocus.front().kelvin) return {kLocus.front().x, kLocus.front().y};
    if (k >= kLocus.back().kelvin) return {kLocus.back().x, kLocus.back().y};
    // Interpolate in reciprocal temperature: locus is near-linear in mired.
    const double mired = 1e6 / k;
    for (size_t i = 1; i < kLocus.size(); ++i) {
        if (k <= kLocus[i].kelvin) {
            const auto& a = kLocus[i - 1];
            const auto& b = kLocus[i];
            const double ma = 1e6 / a.kelvin, mb = 1e6 / b.kelvin;
            const double t = (mired - ma) / (mb - ma);
            return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        }
    }
    return {kLocus.back().x, kLocus.back().y};
}

Xyz kelvinToXyz(double kelvin, double luminanceY) {
    const Xy xy = planckianXy(kelvin);
    return XyY{xy.x, xy.y, luminanceY}.toXyz();
}

LinearRgb kelvinToLinearRgb(double kelvin) {
    LinearRgb lin = xyzToLinearRgb(kelvinToXyz(kelvin), srgbSpace());
    const double mx = lin.maxChannel();
    if (mx > 0) lin = lin * (1.0 / mx);
    return lin;
}
Srgb kelvinToSrgb(double kelvin) { return Srgb::fromLinear(kelvinToLinearRgb(kelvin)); }

CctDuv cctDuvFromXy(Xy xy) {
    const auto uv = xyToUv1960(xy);
    if (!uv) return {};
    // Golden-section search over log-K for closest locus point in uv space.
    auto dist2 = [&](double logK) {
        const auto luv = xyToUv1960(planckianXy(std::exp(logK)));
        const double du = luv->u - uv->u, dv = luv->v - uv->v;
        return du * du + dv * dv;
    };
    double lo = std::log(kMinKelvin), hi = std::log(kMaxKelvin);
    constexpr double kGr = 0.6180339887498949;
    double c = hi - kGr * (hi - lo), d = lo + kGr * (hi - lo);
    for (int i = 0; i < 80; ++i) {
        if (dist2(c) < dist2(d)) { hi = d; d = c; c = hi - kGr * (hi - lo); }
        else { lo = c; c = d; d = lo + kGr * (hi - lo); }
    }
    const double kelvin = std::exp((lo + hi) / 2.0);
    const auto locusUv = xyToUv1960(planckianXy(kelvin));
    // Sign: above the locus (toward green, +v side of locus tangent) is +Duv.
    const auto ahead = xyToUv1960(planckianXy(std::min(kMaxKelvin, kelvin * 1.02)));
    const double tu = ahead->u - locusUv->u, tv = ahead->v - locusUv->v;
    const double pu = uv->u - locusUv->u, pv = uv->v - locusUv->v;
    const double cross = tu * pv - tv * pu; // tangent points to cooler->hotter
    const double dist = std::sqrt(pu * pu + pv * pv);
    // Moving hotter, locus heads down-left; green side is left of travel
    // direction in uv when walking hot->cold, i.e. cross>0 here = below locus.
    const double sign = cross > 0 ? -1.0 : 1.0;
    return {kelvin, sign * dist};
}
double cctFromXy(Xy xy) { return cctDuvFromXy(xy).kelvin; }
double duvFromXy(Xy xy) { return cctDuvFromXy(xy).duv; }
CctDuv cctDuvFromXyz(const Xyz& xyz) {
    const auto xy = xyzToXy(xyz);
    return xy ? cctDuvFromXy(*xy) : CctDuv{};
}

double cctMcCamy(Xy xy) {
    const double n = (xy.x - 0.3320) / (0.1858 - xy.y);
    return 449.0 * n * n * n + 3525.0 * n * n + 6823.3 * n + 5520.33;
}

double kelvinToMired(double kelvin) { return kelvin > 0 ? 1e6 / kelvin : 0.0; }
double miredToKelvin(double mired) { return mired > 0 ? 1e6 / mired : 0.0; }
double shiftKelvinByMired(double kelvin, double deltaMired) {
    return miredToKelvin(kelvinToMired(kelvin) + deltaMired);
}

LinearRgb correctTemperature(const LinearRgb& lin, double fromKelvin, double toKelvin) {
    const LinearRgb src = kelvinToLinearRgb(fromKelvin);
    const LinearRgb dst = kelvinToLinearRgb(toKelvin);
    auto ratio = [](double d, double s) { return std::abs(s) < 1e-6 ? 1.0 : d / s; };
    return {lin.r * ratio(dst.r, src.r), lin.g * ratio(dst.g, src.g),
            lin.b * ratio(dst.b, src.b)};
}
double ctoMiredForStrength(double strength01) { return 159.0 * clamp01(strength01); }
double ctbMiredForStrength(double strength01) { return -137.0 * clamp01(strength01); }

} // namespace lumen::color
