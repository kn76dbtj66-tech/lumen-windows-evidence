// LUMEN color4 — picker geometry. See picker.hpp.
#include "lumen/color4/picker.hpp"

#include "lumen/color/temperature.hpp"
#include "lumen/color2/gamut.hpp"
#include "lumen/color3/spectral.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::color4 {
namespace {
using color::clamp01;
using color::clampd;
constexpr double kPi = 3.14159265358979323846;
double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
Point2 clampDisc(Point2 p) {
    p = {sane(p.x), sane(p.y)};
    const double r = std::hypot(p.x, p.y);
    if (r > 1.0) { p.x /= r; p.y /= r; }
    return p;
}
} // namespace

double pointDistance(Point2 a, Point2 b) {
    return std::hypot(sane(a.x) - sane(b.x), sane(a.y) - sane(b.y));
}
std::optional<std::size_t> nearestHandle(const std::vector<Point2>& points,
                                         Point2 p, double maxDist) {
    std::optional<std::size_t> best;
    double bestD = maxDist;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const double d = pointDistance(points[i], p);
        if (d <= bestD) { bestD = d; best = i; }
    }
    return best;
}

double wheelHueDeg(Point2 p) {
    p = {sane(p.x), sane(p.y)};
    if (std::hypot(p.x, p.y) < 1e-12) return 0.0;
    return color::normalizeHueDeg(std::atan2(p.y, p.x) * 180.0 / kPi);
}
Hsv hsvFromWheelPoint(Point2 p, double value) {
    const Point2 c = clampDisc(p);
    return {wheelHueDeg(c), clamp01(std::hypot(c.x, c.y)), clamp01(sane(value, 1.0))};
}
Point2 wheelPointFromHsv(const Hsv& hsv) {
    const double a = color::normalizeHueDeg(sane(hsv.hDeg)) * kPi / 180.0;
    const double r = clamp01(sane(hsv.s));
    return {r * std::cos(a), r * std::sin(a)};
}
Hsl hslFromWheelPoint(Point2 p, double lightness) {
    const Point2 c = clampDisc(p);
    return {wheelHueDeg(c), clamp01(std::hypot(c.x, c.y)), clamp01(sane(lightness, 0.5))};
}
Point2 wheelPointFromHsl(const Hsl& hsl) {
    return wheelPointFromHsv({hsl.hDeg, hsl.s, 1.0});
}
bool inWheel(Point2 p, double innerRadius) {
    const double r = std::hypot(sane(p.x), sane(p.y));
    return r <= 1.0 && r >= clamp01(sane(innerRadius));
}

Hsv hsvFromSvSquare(Point2 p, double hueDeg) {
    return {color::normalizeHueDeg(sane(hueDeg)), clamp01(sane(p.x)),
            1.0 - clamp01(sane(p.y))};
}
Point2 svSquarePoint(const Hsv& hsv) { return {clamp01(sane(hsv.s)), 1.0 - clamp01(sane(hsv.v))}; }
Hsl hslFromSlSquare(Point2 p, double hueDeg) {
    return {color::normalizeHueDeg(sane(hueDeg)), clamp01(sane(p.x)),
            1.0 - clamp01(sane(p.y))};
}
Point2 slSquarePoint(const Hsl& hsl) { return {clamp01(sane(hsl.s)), 1.0 - clamp01(sane(hsl.l))}; }

Point2 xyToDiagramPoint(Xy xy, const DiagramBounds& b) {
    const double sx = std::max(1e-12, b.maxX - b.minX), sy = std::max(1e-12, b.maxY - b.minY);
    return {clamp01((sane(xy.x) - b.minX) / sx), 1.0 - clamp01((sane(xy.y) - b.minY) / sy)};
}
Xy diagramPointToXy(Point2 p, const DiagramBounds& b) {
    return {b.minX + clamp01(sane(p.x)) * (b.maxX - b.minX),
            b.minY + (1.0 - clamp01(sane(p.y))) * (b.maxY - b.minY)};
}
std::vector<Xy> spectralLocusPolygon(std::size_t steps) {
    std::vector<Xy> out;
    steps = std::clamp<std::size_t>(steps, 8, 801);
    for (std::size_t i = 0; i < steps; ++i) {
        const double nm = 380.0 + 400.0 * static_cast<double>(i) / static_cast<double>(steps - 1);
        if (auto xy = color3::spectrumLocusXy(nm)) out.push_back(*xy);
    }
    return out;
}
bool pointInPolygon(Xy p, const std::vector<Xy>& polygon) {
    if (polygon.size() < 3 || !p.isFinite()) return false;
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Xy a = polygon[i], b = polygon[j];
        if ((a.y > p.y) != (b.y > p.y)) {
            const double xInt = a.x + (p.y - a.y) / (b.y - a.y) * (b.x - a.x);
            if (p.x < xInt) inside = !inside;
        }
    }
    return inside;
}
bool isInsideSpectralLocus(Xy xy) {
    static const std::vector<Xy> locus = spectralLocusPolygon(161);
    return pointInPolygon(xy, locus);
}
Xy clampToSpectralLocus(Xy xy) {
    if (!xy.isFinite()) return color::whiteXy(color::WhitePoint::D65);
    static const std::vector<Xy> locus = spectralLocusPolygon(161);
    if (pointInPolygon(xy, locus)) return xy;
    Xy best = locus.front();
    double bestD = 1e100;
    for (std::size_t i = 0; i < locus.size(); ++i) {
        const Xy a = locus[i], b = locus[(i + 1) % locus.size()];
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double len2 = dx * dx + dy * dy;
        double t = len2 > 0 ? ((xy.x - a.x) * dx + (xy.y - a.y) * dy) / len2 : 0.0;
        t = clamp01(t);
        const Xy q{a.x + dx * t, a.y + dy * t};
        const double d = std::hypot(xy.x - q.x, xy.y - q.y);
        if (d < bestD) { bestD = d; best = q; }
    }
    return best;
}
std::vector<Xy> planckianCurvePoints(double minKelvin, double maxKelvin, std::size_t steps) {
    std::vector<Xy> out;
    steps = std::clamp<std::size_t>(steps, 2, 1001);
    minKelvin = clampd(sane(minKelvin, 1000), color::kMinKelvin, color::kMaxKelvin);
    maxKelvin = clampd(sane(maxKelvin, 25000), minKelvin, color::kMaxKelvin);
    // Even in mired: denser where the locus moves fastest visually.
    const double m0 = color::kelvinToMired(minKelvin), m1 = color::kelvinToMired(maxKelvin);
    for (std::size_t i = 0; i < steps; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(steps - 1);
        out.push_back(color::planckianXy(color::miredToKelvin(m0 + (m1 - m0) * t)));
    }
    return out;
}
std::vector<Xy> gamutTrianglePoints(const RgbSpace& space) {
    return {space.red, space.green, space.blue};
}
std::vector<Xy> gamutTrianglePoints(const EmitterSet& set) {
    std::vector<Xy> out;
    for (const auto& e : set.emitters) out.push_back(e.chromaticity());
    return out;
}
bool xyInGamutTriangle(Xy xy, const RgbSpace& space) {
    return color::xyInTriangle(xy, space.red, space.green, space.blue, 1e-9);
}

Xy kelvinDuvToXy(double kelvin, double duv) {
    kelvin = clampd(sane(kelvin, 3200), color::kMinKelvin, color::kMaxKelvin);
    duv = clampd(sane(duv), -0.05, 0.05);
    const Xy base = color::planckianXy(kelvin);
    if (std::abs(duv) < 1e-12) return base;
    const auto uv = color::xyToUv1960(base);
    if (!uv) return base;
    // Tangent to the locus in uv (numeric, in kelvin), normal = rotate 90.
    const double dk = std::max(10.0, kelvin * 0.01);
    const auto uvA = color::xyToUv1960(color::planckianXy(kelvin - dk));
    const auto uvB = color::xyToUv1960(color::planckianXy(kelvin + dk));
    if (!uvA || !uvB) return base;
    double tx = uvB->u - uvA->u, ty = uvB->v - uvA->v;
    const double len = std::hypot(tx, ty);
    if (len < 1e-15) return base;
    tx /= len; ty /= len;
    // +Duv is above the locus (greenish, larger v): choose the normal whose
    // v component is positive.
    double nx = -ty, ny = tx;
    if (ny < 0) { nx = -nx; ny = -ny; }
    const color::Uv1960 shifted{uv->u + nx * duv, uv->v + ny * duv};
    return color::uv1960ToXy(shifted).value_or(base);
}
Srgb kelvinDuvToSrgb(double kelvin, double duv, double luminanceY) {
    const Xy xy = kelvinDuvToXy(kelvin, duv);
    const color::XyY xyy{xy.x, xy.y, clampd(sane(luminanceY, 1.0), 0.0, 4.0)};
    return color::xyzToSrgb(xyy.toXyz());
}

double kelvinFromSlider(double pos01, double minK, double maxK, KelvinScale scale) {
    const double t = clamp01(sane(pos01));
    minK = clampd(sane(minK, 1800), color::kMinKelvin, color::kMaxKelvin);
    maxK = clampd(sane(maxK, 10000), minK, color::kMaxKelvin);
    switch (scale) {
        case KelvinScale::Linear: return minK + (maxK - minK) * t;
        case KelvinScale::Logarithmic:
            return std::exp(std::log(minK) + (std::log(maxK) - std::log(minK)) * t);
        case KelvinScale::Mired: {
            const double m = color::kelvinToMired(minK) +
                             (color::kelvinToMired(maxK) - color::kelvinToMired(minK)) * t;
            return color::miredToKelvin(m);
        }
    }
    return minK;
}
double kelvinToSlider(double kelvin, double minK, double maxK, KelvinScale scale) {
    minK = clampd(sane(minK, 1800), color::kMinKelvin, color::kMaxKelvin);
    maxK = clampd(sane(maxK, 10000), minK, color::kMaxKelvin);
    kelvin = clampd(sane(kelvin, minK), minK, maxK);
    if (maxK <= minK) return 0.0;
    switch (scale) {
        case KelvinScale::Linear: return (kelvin - minK) / (maxK - minK);
        case KelvinScale::Logarithmic:
            return (std::log(kelvin) - std::log(minK)) / (std::log(maxK) - std::log(minK));
        case KelvinScale::Mired:
            return (color::kelvinToMired(kelvin) - color::kelvinToMired(minK)) /
                   (color::kelvinToMired(maxK) - color::kelvinToMired(minK));
    }
    return 0.0;
}
double duvFromSlider(double pos01, double range) {
    range = std::abs(sane(range, 0.02));
    return (clamp01(sane(pos01, 0.5)) * 2.0 - 1.0) * range;
}
double duvToSlider(double duv, double range) {
    range = std::abs(sane(range, 0.02));
    if (range < 1e-12) return 0.5;
    return clamp01((clampd(sane(duv), -range, range) / range + 1.0) / 2.0);
}
std::vector<double> standardKelvins() {
    return {1800, 2200, 2700, 3000, 3200, 3500, 4000, 4300, 5000, 5600, 6500, 8000, 10000};
}
std::optional<double> snapKelvin(double kelvin, double toleranceK) {
    if (!std::isfinite(kelvin)) return std::nullopt;
    std::optional<double> best;
    double bestD = std::abs(sane(toleranceK, 120));
    for (double k : standardKelvins()) {
        const double d = std::abs(kelvin - k);
        if (d <= bestD) { bestD = d; best = k; }
    }
    return best;
}

double lchSliceMaxChroma(double lightness, double hueDeg) {
    return color2::maxChromaAt(clampd(sane(lightness, 50), 0.5, 99.5),
                               color::normalizeHueDeg(sane(hueDeg)), color::srgbSpace());
}
Lch lchFromSlicePoint(Point2 p, double lightness) {
    const Point2 c = clampDisc(p);
    const double hue = wheelHueDeg(c);
    const double r = clamp01(std::hypot(c.x, c.y));
    return {clampd(sane(lightness, 50), 0, 100), r * lchSliceMaxChroma(lightness, hue), hue};
}
Point2 slicePointFromLch(const Lch& lch) {
    const double cmax = lchSliceMaxChroma(lch.l, lch.hDeg);
    const double r = cmax > 1e-9 ? clamp01(sane(lch.c) / cmax) : 0.0;
    const double a = color::normalizeHueDeg(sane(lch.hDeg)) * kPi / 180.0;
    return {r * std::cos(a), r * std::sin(a)};
}
Lch clampLchToSrgbGamut(const Lch& lch) {
    Lch out{clampd(sane(lch.l, 50), 0, 100), std::max(0.0, sane(lch.c)),
            color::normalizeHueDeg(sane(lch.hDeg))};
    out.c = std::min(out.c, lchSliceMaxChroma(out.l, out.hDeg));
    return out;
}

SnapResult snapColor(const Srgb& c, const std::vector<SnapTarget>& targets, double maxDeltaE) {
    SnapResult r;
    r.deltaE = 1e100;
    for (const SnapTarget& t : targets) {
        const double d = color::deltaE2000Srgb(c.clamped(), t.color.clamped());
        if (d < r.deltaE) { r.deltaE = d; r.target = t; }
    }
    if (targets.empty()) { r.deltaE = 0; return r; }
    r.snapped = r.deltaE <= std::abs(sane(maxDeltaE, 3.0));
    return r;
}
double snapHueDeg(double hueDeg, double stepDeg, double toleranceDeg) {
    const double h = color::normalizeHueDeg(sane(hueDeg));
    stepDeg = std::abs(sane(stepDeg, 30));
    if (stepDeg < 1e-9) return h;
    const double snapped = color::normalizeHueDeg(std::round(h / stepDeg) * stepDeg);
    return color::hueDistanceDeg(h, snapped) <= std::abs(sane(toleranceDeg, 4)) ? snapped : h;
}

Hsv nudgeHsv(Hsv hsv, NudgeField field, int direction, bool fine) {
    const double dir = direction < 0 ? -1.0 : (direction > 0 ? 1.0 : 0.0);
    const double f = fine ? 0.1 : 1.0;
    hsv.hDeg = color::normalizeHueDeg(sane(hsv.hDeg));
    hsv.s = clamp01(sane(hsv.s)); hsv.v = clamp01(sane(hsv.v));
    switch (field) {
        case NudgeField::Hue: hsv.hDeg = color::normalizeHueDeg(hsv.hDeg + dir * 5.0 * f); break;
        case NudgeField::Saturation: hsv.s = clamp01(hsv.s + dir * 0.05 * f); break;
        case NudgeField::Value: case NudgeField::Lightness:
            hsv.v = clamp01(hsv.v + dir * 0.05 * f); break;
        default: break;
    }
    return hsv;
}
Lch nudgeLch(Lch lch, NudgeField field, int direction, bool fine) {
    const double dir = direction < 0 ? -1.0 : (direction > 0 ? 1.0 : 0.0);
    const double f = fine ? 0.1 : 1.0;
    lch.l = clampd(sane(lch.l, 50), 0, 100);
    lch.c = clampd(sane(lch.c), 0, 200);
    lch.hDeg = color::normalizeHueDeg(sane(lch.hDeg));
    switch (field) {
        case NudgeField::Hue: lch.hDeg = color::normalizeHueDeg(lch.hDeg + dir * 5.0 * f); break;
        case NudgeField::Chroma: case NudgeField::Saturation:
            lch.c = clampd(lch.c + dir * 2.0 * f, 0, 200); break;
        case NudgeField::Lightness: case NudgeField::Value:
            lch.l = clampd(lch.l + dir * 2.0 * f, 0, 100); break;
        default: break;
    }
    return lch;
}
KelvinDuv nudgeKelvinDuv(KelvinDuv kd, NudgeField field, int direction, bool fine) {
    const double dir = direction < 0 ? -1.0 : (direction > 0 ? 1.0 : 0.0);
    const double f = fine ? 0.1 : 1.0;
    kd.kelvin = clampd(sane(kd.kelvin, 3200), color::kMinKelvin, color::kMaxKelvin);
    kd.duv = clampd(sane(kd.duv), -0.05, 0.05);
    if (field == NudgeField::Kelvin) {
        // Step in mired so the visual step is even across the range.
        const double m = color::kelvinToMired(kd.kelvin) - dir * 10.0 * f;
        kd.kelvin = clampd(color::miredToKelvin(m), color::kMinKelvin, color::kMaxKelvin);
    } else if (field == NudgeField::Duv) {
        kd.duv = clampd(kd.duv + dir * 0.001 * f, -0.05, 0.05);
    }
    return kd;
}

} // namespace lumen::color4
