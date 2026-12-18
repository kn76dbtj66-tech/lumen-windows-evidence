// LUMEN color2 — gamut geometry + mapping implementation.
#include "lumen/color2/gamut.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lumen::color2 {
namespace {
using namespace lumen::color;

double cross(Xy o, Xy a, Xy b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}
double dist2(Xy a, Xy b) {
    const double dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}
Xy closestOnSegment(Xy p, Xy a, Xy b) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 0) return a;
    const double t = clamp01(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2);
    return {a.x + dx * t, a.y + dy * t};
}
double chromaOf(const Xyz& xyz) { return labToLch(xyzToLab(xyz)).c; }

MapResult finish(const Xyz& orig, const Xyz& mapped, const RgbSpace& space,
                 bool wasOut) {
    MapResult r;
    r.xyz = mapped;
    r.linear = xyzToLinearRgb(mapped, space).clamped();
    r.wasOutOfGamut = wasOut;
    const double c0 = chromaOf(orig);
    r.chromaScale = c0 > 1e-9 ? chromaOf(mapped) / c0 : 1.0;
    r.deltaE = deltaE2000(xyzToLab(orig), xyzToLab(mapped));
    return r;
}

// Largest t in [0,1] with xy(t) = white + t*(xy-white) inside the space at
// luminance Y (channel <= 1 may still fail at high Y; caller scales Y).
Xyz compressXy(const Xyz& xyz, const RgbSpace& space, Xy white) {
    const auto xy = xyzToXy(xyz);
    if (!xy || xyz.y <= 0) return xyz;
    auto inside = [&](double t) {
        const Xy p{white.x + t * (xy->x - white.x),
                   white.y + t * (xy->y - white.y)};
        const LinearRgb lin = xyzToLinearRgb(XyY{p.x, p.y, xyz.y}.toXyz(), space);
        return lin.r >= -1e-9 && lin.g >= -1e-9 && lin.b >= -1e-9;
    };
    if (inside(1.0)) return xyz;
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 48; ++i) {
        const double mid = (lo + hi) / 2.0;
        if (inside(mid)) lo = mid; else hi = mid;
    }
    const Xy p{white.x + lo * (xy->x - white.x), white.y + lo * (xy->y - white.y)};
    return XyY{p.x, p.y, xyz.y}.toXyz();
}

Xyz scaleDownIfBright(Xyz xyz, const RgbSpace& space) {
    const LinearRgb lin = xyzToLinearRgb(xyz, space);
    const double mx = lin.maxChannel();
    if (mx > 1.0) xyz = xyz * (1.0 / mx);
    return xyz;
}

Xyz huePreserve(const Xyz& xyz, double targetChroma) {
    Lch lch = labToLch(xyzToLab(xyz));
    lch.l = clampd(lch.l, 0.0, 100.0);
    lch.c = std::min(lch.c, targetChroma);
    return labToXyz(lchToLab(lch));
}
} // namespace

// ---------------------------------------------------------- polygon
double GamutPolygon::area() const {
    if (!valid()) return 0.0;
    double s = 0;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const Xy a = vertices[i], b = vertices[(i + 1) % vertices.size()];
        s += a.x * b.y - b.x * a.y;
    }
    return std::abs(s) / 2.0;
}
Xy GamutPolygon::centroid() const {
    if (vertices.empty()) return {};
    Xy c{};
    for (const Xy& v : vertices) { c.x += v.x; c.y += v.y; }
    const double n = static_cast<double>(vertices.size());
    return {c.x / n, c.y / n};
}
bool GamutPolygon::contains(Xy p, double eps) const {
    if (!valid() || !p.isFinite()) return false;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const Xy a = vertices[i], b = vertices[(i + 1) % vertices.size()];
        if (cross(a, b, p) < -eps) return false; // CCW: inside is left
    }
    return true;
}
Xy GamutPolygon::closestPoint(Xy p) const {
    if (vertices.empty()) return p;
    if (contains(p)) return p;
    Xy best = vertices[0];
    double bestD = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const Xy q = closestOnSegment(p, vertices[i],
                                      vertices[(i + 1) % vertices.size()]);
        if (dist2(p, q) < bestD) { bestD = dist2(p, q); best = q; }
    }
    return best;
}
double GamutPolygon::distanceOutside(Xy p) const {
    if (contains(p)) return 0.0;
    return std::sqrt(dist2(p, closestPoint(p)));
}

GamutPolygon convexHullXy(std::vector<Xy> points) {
    std::vector<Xy> pts;
    for (const Xy& p : points) if (p.isFinite()) pts.push_back(p);
    std::sort(pts.begin(), pts.end(), [](Xy a, Xy b) {
        return a.x != b.x ? a.x < b.x : a.y < b.y;
    });
    pts.erase(std::unique(pts.begin(), pts.end(),
                          [](Xy a, Xy b) { return a == b; }), pts.end());
    if (pts.size() < 3) return GamutPolygon{pts};
    std::vector<Xy> lower, upper;
    for (const Xy& p : pts) {
        while (lower.size() >= 2 &&
               cross(lower[lower.size() - 2], lower.back(), p) <= 1e-15)
            lower.pop_back();
        lower.push_back(p);
    }
    for (auto it = pts.rbegin(); it != pts.rend(); ++it) {
        while (upper.size() >= 2 &&
               cross(upper[upper.size() - 2], upper.back(), *it) <= 1e-15)
            upper.pop_back();
        upper.push_back(*it);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    return GamutPolygon{lower}; // CCW
}
GamutPolygon gamutPolygonForSpace(const RgbSpace& space) {
    return convexHullXy({space.red, space.green, space.blue});
}
GamutPolygon gamutPolygonForEmitters(const EmitterSet& set) {
    std::vector<Xy> pts;
    for (const auto& e : set.emitters) {
        if (const auto xy = xyzToXy(e.xyzPerUnit)) pts.push_back(*xy);
    }
    return convexHullXy(pts);
}

GamutPolygon polygonIntersection(const GamutPolygon& a, const GamutPolygon& b) {
    if (!a.valid() || !b.valid()) return {};
    std::vector<Xy> poly = a.vertices;
    for (std::size_t e = 0; e < b.vertices.size() && !poly.empty(); ++e) {
        const Xy p0 = b.vertices[e], p1 = b.vertices[(e + 1) % b.vertices.size()];
        std::vector<Xy> out;
        auto inside = [&](Xy p) { return cross(p0, p1, p) >= -1e-12; };
        for (std::size_t i = 0; i < poly.size(); ++i) {
            const Xy cur = poly[i], prev = poly[(i + poly.size() - 1) % poly.size()];
            const bool curIn = inside(cur), prevIn = inside(prev);
            auto intersect = [&]() {
                const double dPrev = cross(p0, p1, prev), dCur = cross(p0, p1, cur);
                const double t = dPrev / (dPrev - dCur);
                return Xy{prev.x + (cur.x - prev.x) * t,
                          prev.y + (cur.y - prev.y) * t};
            };
            if (curIn) {
                if (!prevIn) out.push_back(intersect());
                out.push_back(cur);
            } else if (prevIn) {
                out.push_back(intersect());
            }
        }
        poly = std::move(out);
    }
    if (poly.size() < 3) return {};
    return convexHullXy(poly); // re-normalize orientation/order
}
double polygonIntersectionArea(const GamutPolygon& a, const GamutPolygon& b) {
    return polygonIntersection(a, b).area();
}
double gamutCoverage(const GamutPolygon& reference, const GamutPolygon& candidate) {
    const double ref = reference.area();
    if (ref <= 0) return 0.0;
    return clamp01(polygonIntersectionArea(reference, candidate) / ref);
}
double gamutOverlapJaccard(const GamutPolygon& a, const GamutPolygon& b) {
    const double inter = polygonIntersectionArea(a, b);
    const double uni = a.area() + b.area() - inter;
    return uni > 0 ? clamp01(inter / uni) : 0.0;
}

// ---------------------------------------------------------- mapping
const char* mapStrategyName(MapStrategy s) {
    switch (s) {
        case MapStrategy::Clip: return "Clip";
        case MapStrategy::ChromaCompress: return "Chroma Compress";
        case MapStrategy::HuePreserve: return "Hue Preserve";
        case MapStrategy::SoftKnee: return "Soft Knee";
        case MapStrategy::LuminanceScale: return "Luminance Scale";
        case MapStrategy::MinDeltaE: return "Min DeltaE";
    }
    return "Clip";
}

bool xyzInSpaceGamut(const Xyz& xyz, const RgbSpace& space, double eps) {
    return xyz.isFinite() && xyzToLinearRgb(xyz, space).inGamut(eps);
}

double maxChromaAt(double lightness, double hueDeg, const RgbSpace& space) {
    if (!finite(lightness) || lightness <= 0.0 || lightness >= 100.0) return 0.0;
    auto inside = [&](double c) {
        return xyzInSpaceGamut(labToXyz(lchToLab({lightness, c, hueDeg})),
                               space, 1e-7);
    };
    if (!inside(0.0)) return 0.0;
    double lo = 0.0, hi = 200.0;
    for (int i = 0; i < 48; ++i) {
        const double mid = (lo + hi) / 2.0;
        if (inside(mid)) lo = mid; else hi = mid;
    }
    return lo;
}
std::vector<std::pair<double, double>> gamutBoundarySlice(
    double lightness, const RgbSpace& space, std::size_t steps) {
    std::vector<std::pair<double, double>> out;
    if (steps == 0) return out;
    for (std::size_t i = 0; i < steps; ++i) {
        const double h = 360.0 * static_cast<double>(i) / static_cast<double>(steps);
        out.emplace_back(h, maxChromaAt(lightness, h, space));
    }
    return out;
}

MapResult mapXyzToSpace(const Xyz& xyz, const RgbSpace& space,
                        const MapOptions& opts) {
    if (!xyz.isFinite()) {
        MapResult r; r.wasOutOfGamut = true; r.chromaScale = 0;
        r.deltaE = std::numeric_limits<double>::quiet_NaN();
        return r;
    }
    const bool out = !xyzInSpaceGamut(xyz, space);
    if (!out && opts.strategy != MapStrategy::SoftKnee)
        return finish(xyz, xyz, space, false);

    Xyz mapped = xyz;
    switch (opts.strategy) {
        case MapStrategy::Clip: {
            mapped = linearRgbToXyz(xyzToLinearRgb(xyz, space).clamped(), space);
            break;
        }
        case MapStrategy::ChromaCompress: {
            mapped = scaleDownIfBright(compressXy(xyz, space, opts.white), space);
            break;
        }
        case MapStrategy::HuePreserve: {
            const Lch lch = labToLch(xyzToLab(xyz));
            const double cmax = maxChromaAt(clampd(lch.l, 0.5, 99.5),
                                            lch.hDeg, space);
            mapped = huePreserve(xyz, cmax);
            mapped = scaleDownIfBright(compressXy(mapped, space, opts.white), space);
            break;
        }
        case MapStrategy::SoftKnee: {
            const Lch lch = labToLch(xyzToLab(xyz));
            const double cmax = maxChromaAt(clampd(lch.l, 0.5, 99.5),
                                            lch.hDeg, space);
            const double knee = clampd(opts.knee, 0.05, 0.99);
            double c = lch.c;
            if (cmax > 0 && c > knee * cmax) {
                const double x = (c / cmax - knee) / (1.0 - knee);
                c = cmax * (knee + (1.0 - knee) * std::tanh(x));
                c = std::min(c, cmax * 0.999);
            }
            mapped = huePreserve(xyz, c);
            mapped = scaleDownIfBright(compressXy(mapped, space, opts.white), space);
            break;
        }
        case MapStrategy::LuminanceScale: {
            mapped = compressXy(xyz, space, opts.white); // fix negatives first
            mapped = scaleDownIfBright(mapped, space);
            break;
        }
        case MapStrategy::MinDeltaE: {
            const Lab lab = xyzToLab(xyz);
            const Lch lch = labToLch(lab);
            double bestDe = std::numeric_limits<double>::max();
            Xyz best = linearRgbToXyz(xyzToLinearRgb(xyz, space).clamped(), space);
            bestDe = deltaE2000(lab, xyzToLab(best));
            for (double ls : {1.0, 0.97, 0.94, 0.90, 0.85, 0.80}) {
                for (int i = 0; i <= 50; ++i) {
                    const double s = i / 50.0;
                    const Xyz cand = labToXyz(lchToLab(
                        {clampd(lch.l * ls, 0.0, 100.0), lch.c * s, lch.hDeg}));
                    if (!xyzInSpaceGamut(cand, space, 1e-7)) continue;
                    const double de = deltaE2000(lab, xyzToLab(cand));
                    if (de < bestDe) { bestDe = de; best = cand; }
                }
            }
            mapped = best;
            break;
        }
    }
    // Final safety: never return a color outside the destination cube.
    if (!xyzInSpaceGamut(mapped, space, 1e-6))
        mapped = linearRgbToXyz(xyzToLinearRgb(mapped, space).clamped(), space);
    return finish(xyz, mapped, space, out);
}

Srgb mapXyzToSrgb(const Xyz& xyz, const MapOptions& opts) {
    return Srgb::fromLinear(mapXyzToSpace(xyz, srgbSpace(), opts).linear);
}

LinearRgb convertSpace(const LinearRgb& from, const RgbSpace& fromSpace,
                       const RgbSpace& toSpace, const MapOptions& opts,
                       MapResult* report) {
    const MapResult r = mapXyzToSpace(linearRgbToXyz(from, fromSpace),
                                      toSpace, opts);
    if (report) *report = r;
    return r.linear;
}

std::vector<MapResult> mapBatch(const std::vector<Xyz>& colors,
                                const RgbSpace& space, const MapOptions& opts,
                                BatchMapStats* stats) {
    std::vector<MapResult> out;
    out.reserve(colors.size());
    BatchMapStats s;
    s.total = colors.size();
    double deSum = 0, csSum = 0;
    for (const Xyz& c : colors) {
        MapResult r = mapXyzToSpace(c, space, opts);
        if (r.wasOutOfGamut) ++s.outOfGamut;
        if (std::isfinite(r.deltaE)) {
            deSum += r.deltaE;
            s.maxDeltaE = std::max(s.maxDeltaE, r.deltaE);
        }
        csSum += r.chromaScale;
        out.push_back(r);
    }
    if (s.total) {
        s.meanDeltaE = deSum / static_cast<double>(s.total);
        s.meanChromaScale = csSum / static_cast<double>(s.total);
    }
    if (stats) *stats = s;
    return out;
}

// ---------------------------------------------------------- intents
const char* renderingIntentName(RenderingIntent i) {
    switch (i) {
        case RenderingIntent::Perceptual: return "Perceptual";
        case RenderingIntent::RelativeColorimetric: return "Relative Colorimetric";
        case RenderingIntent::Saturation: return "Saturation";
        case RenderingIntent::AbsoluteColorimetric: return "Absolute Colorimetric";
    }
    return "Perceptual";
}
MapResult mapWithIntent(const Xyz& xyz, Xy sourceWhite, const RgbSpace& dest,
                        RenderingIntent intent) {
    MapOptions opts;
    opts.white = dest.white;
    Xyz adapted = xyz;
    switch (intent) {
        case RenderingIntent::Perceptual:
            opts.strategy = MapStrategy::SoftKnee; opts.knee = 0.75; break;
        case RenderingIntent::RelativeColorimetric:
            opts.strategy = MapStrategy::HuePreserve; break;
        case RenderingIntent::Saturation:
            opts.strategy = MapStrategy::ChromaCompress; break;
        case RenderingIntent::AbsoluteColorimetric:
            opts.strategy = MapStrategy::Clip; break;
    }
    if (intent != RenderingIntent::AbsoluteColorimetric &&
        sourceWhite.isFinite() && dest.white.isFinite())
        adapted = adaptBradfordXy(xyz, sourceWhite, dest.white);
    MapResult r = mapXyzToSpace(adapted, dest, opts);
    // Report error against the caller's original color, not the adapted one.
    if (xyz.isFinite() && r.xyz.isFinite())
        r.deltaE = deltaE2000(xyzToLab(xyz), xyzToLab(r.xyz));
    return r;
}

// ---------------------------------------------------------- emitters
EmitterMapResult mapXyzToEmitters(const EmitterSet& set, const Xyz& target,
                                  const MapOptions& opts) {
    EmitterMapResult r;
    r.drives.assign(set.emitters.size(), 0.0);
    r.mappedTarget = target;
    if (!target.isFinite() || target.isBlack() || set.emitters.empty()) {
        r.wasOutOfGamut = !target.isFinite();
        return r;
    }
    const GamutPolygon hull = gamutPolygonForEmitters(set);
    const auto xy = xyzToXy(target);
    Xyz mapped = target;
    if (xy && hull.valid() && !hull.contains(*xy)) {
        r.wasOutOfGamut = true;
        // Binary-search the xy scale toward white that lands on the hull.
        double lo = 0.0, hi = 1.0;
        for (int i = 0; i < 48; ++i) {
            const double mid = (lo + hi) / 2.0;
            const Xy p{opts.white.x + mid * (xy->x - opts.white.x),
                       opts.white.y + mid * (xy->y - opts.white.y)};
            if (hull.contains(p, 1e-9)) lo = mid; else hi = mid;
        }
        r.chromaScale = lo;
        const Xy p{opts.white.x + lo * (xy->x - opts.white.x),
                   opts.white.y + lo * (xy->y - opts.white.y)};
        mapped = XyY{p.x, p.y, target.y}.toXyz();
    }
    const MixResult mix = solveMix(set, mapped);
    r.drives = mix.drives;
    r.achieved = mix.achieved;
    r.mappedTarget = mapped;
    r.rescaled = mix.rescaled;
    if (mix.rescaled) r.wasOutOfGamut = true;
    r.deltaE = deltaE2000(xyzToLab(target), xyzToLab(mix.achieved));
    return r;
}

} // namespace lumen::color2
