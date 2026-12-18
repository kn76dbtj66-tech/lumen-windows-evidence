// LUMEN media15 — vector rasterization. See raster.hpp.
#include "lumen/media15/raster.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::media15 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite(Vec2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0)));
}
// Source-over blend of `color` at coverage*opacity onto frame pixel.
void blend(ledvideo::Frame& f, int x, int y, ledvideo::Pixel color,
           double coverage) {
    if (coverage <= 0) return;
    auto dst = f.at(x, y);
    if (!dst) return;
    double a = std::clamp(coverage, 0.0, 1.0) * (color.a / 255.0);
    if (a <= 0) return;
    double da = dst->a / 255.0;
    double outA = a + da * (1 - a);
    auto mix = [&](double s, double d) {
        return outA > 0 ? (s * a + d * da * (1 - a)) / outA : 0;
    };
    f.set(x, y, {clampByte(mix(color.r, dst->r)), clampByte(mix(color.g, dst->g)),
                 clampByte(mix(color.b, dst->b)), clampByte(outA * 255)});
}
bool dashOn(const StrokeStyle& st, double arcPos) {
    if (st.dash.empty()) return true;
    double period = 0;
    for (double d : st.dash) period += std::max(0.0, d);
    if (period <= 0) return true;
    double pos = std::fmod(arcPos + st.dashOffset, period);
    if (pos < 0) pos += period;
    for (std::size_t i = 0; i < st.dash.size(); ++i) {
        double len = std::max(0.0, st.dash[i]);
        if (pos < len) return i % 2 == 0;
        pos -= len;
    }
    return true;
}
void flattenCubicRec(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double tol, int depth,
                     std::vector<Vec2>& out) {
    double d = std::max(pointSegmentDistance(p1, p0, p3),
                        pointSegmentDistance(p2, p0, p3));
    if (d <= tol || depth >= 24) {
        out.push_back(p3);
        return;
    }
    Vec2 m01 = (p0 + p1) * 0.5, m12 = (p1 + p2) * 0.5, m23 = (p2 + p3) * 0.5;
    Vec2 m012 = (m01 + m12) * 0.5, m123 = (m12 + m23) * 0.5;
    Vec2 mid = (m012 + m123) * 0.5;
    flattenCubicRec(p0, m01, m012, mid, tol, depth + 1, out);
    flattenCubicRec(mid, m123, m23, p3, tol, depth + 1, out);
}
}  // namespace

std::string toString(FillRule r) { return r == FillRule::EvenOdd ? "even-odd" : "nonzero"; }
std::string toString(LineCap c) {
    return c == LineCap::Butt ? "butt" : c == LineCap::Round ? "round" : "square";
}
std::string toString(LineJoin j) {
    return j == LineJoin::Miter ? "miter" : j == LineJoin::Bevel ? "bevel" : "round";
}
std::optional<FillRule> fillRuleFromString(const std::string& s) {
    if (s == "even-odd") return FillRule::EvenOdd;
    if (s == "nonzero") return FillRule::NonZero;
    return std::nullopt;
}
std::optional<LineCap> lineCapFromString(const std::string& s) {
    if (s == "butt") return LineCap::Butt;
    if (s == "round") return LineCap::Round;
    if (s == "square") return LineCap::Square;
    return std::nullopt;
}
std::optional<LineJoin> lineJoinFromString(const std::string& s) {
    if (s == "miter") return LineJoin::Miter;
    if (s == "bevel") return LineJoin::Bevel;
    if (s == "round") return LineJoin::Round;
    return std::nullopt;
}

std::vector<std::string> StrokeStyle::validate() const {
    std::vector<std::string> errs;
    if (!std::isfinite(width) || width <= 0) errs.push_back("width must be positive");
    if (width > 512) errs.push_back("width clamped to 512");
    if (miterLimit < 1) errs.push_back("miterLimit must be >= 1");
    if (!std::isfinite(opacity) || opacity < 0 || opacity > 1)
        errs.push_back("opacity outside 0..1");
    for (double d : dash)
        if (!std::isfinite(d) || d < 0) errs.push_back("dash lengths must be >= 0");
    return errs;
}

// ---- flattening ------------------------------------------------------------------
std::vector<Vec2> flattenQuadratic(Vec2 p0, Vec2 p1, Vec2 p2, double tol) {
    // Elevate to cubic: c1 = p0 + 2/3(p1-p0), c2 = p2 + 2/3(p1-p2).
    return flattenCubic(p0, p0 + (p1 - p0) * (2.0 / 3),
                        p2 + (p1 - p2) * (2.0 / 3), p2, tol);
}
std::vector<Vec2> flattenCubic(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double tol) {
    if (!finite(p0) || !finite(p1) || !finite(p2) || !finite(p3)) return {};
    tol = std::clamp(std::isfinite(tol) ? tol : 0.25, 1e-4, 100.0);
    std::vector<Vec2> out{p0};
    flattenCubicRec(p0, p1, p2, p3, tol, 0, out);
    return out;
}
std::vector<Vec2> flattenArc(Vec2 center, double rx, double ry, double startDeg,
                             double endDeg, double tol) {
    if (!finite(center) || rx <= 0 || ry <= 0 ||
        !std::isfinite(startDeg) || !std::isfinite(endDeg))
        return {};
    tol = std::clamp(std::isfinite(tol) ? tol : 0.25, 1e-4, 100.0);
    double sweep = (endDeg - startDeg) * kPi / 180;
    double rMax = std::max(rx, ry);
    // Chord error ~ r*(1-cos(step/2)) <= tol.
    double step = 2 * std::acos(std::clamp(1 - tol / rMax, -1.0, 1.0));
    int n = std::clamp(int(std::ceil(std::abs(sweep) / std::max(step, 1e-6))),
                       1, 8192);
    std::vector<Vec2> out;
    for (int i = 0; i <= n; ++i) {
        double a = (startDeg + (endDeg - startDeg) * i / n) * kPi / 180;
        out.push_back({center.x + rx * std::cos(a), center.y + ry * std::sin(a)});
    }
    return out;
}
Vec2 cubicBezierPoint(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t) {
    t = std::clamp(std::isfinite(t) ? t : 0, 0.0, 1.0);
    double u = 1 - t;
    return p0 * (u * u * u) + p1 * (3 * u * u * t) + p2 * (3 * u * t * t) +
           p3 * (t * t * t);
}
Vec2 cubicBezierTangent(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t) {
    t = std::clamp(std::isfinite(t) ? t : 0, 0.0, 1.0);
    double u = 1 - t;
    return (p1 - p0) * (3 * u * u) + (p2 - p1) * (6 * u * t) +
           (p3 - p2) * (3 * t * t);
}
double polylineLength(const std::vector<Vec2>& pts, bool closed) {
    if (pts.size() < 2) return 0;
    double s = 0;
    std::size_t n = closed ? pts.size() : pts.size() - 1;
    for (std::size_t i = 0; i < n; ++i)
        s += pts[i].distanceTo(pts[(i + 1) % pts.size()]);
    return s;
}
std::optional<Vec2> pointAtArcLength(const std::vector<Vec2>& pts, double s,
                                     bool closed) {
    if (pts.size() < 2 || !std::isfinite(s)) return std::nullopt;
    double total = polylineLength(pts, closed);
    if (total <= 0) return pts[0];
    if (closed) {
        s = std::fmod(s, total);
        if (s < 0) s += total;
    } else {
        s = std::clamp(s, 0.0, total);
    }
    std::size_t n = closed ? pts.size() : pts.size() - 1;
    for (std::size_t i = 0; i < n; ++i) {
        Vec2 a = pts[i], b = pts[(i + 1) % pts.size()];
        double len = a.distanceTo(b);
        if (s <= len || i == n - 1) {
            double t = len > 0 ? std::clamp(s / len, 0.0, 1.0) : 0;
            return a + (b - a) * t;
        }
        s -= len;
    }
    return pts.back();
}

// ---- stroking ------------------------------------------------------------------------
std::size_t strokePolyline(ledvideo::Frame& f, const std::vector<Vec2>& pts,
                           bool closed, const StrokeStyle& style) {
    if (!f.valid() || pts.size() < 2) return 0;
    for (auto p : pts) if (!finite(p)) return 0;
    double width = std::clamp(std::isfinite(style.width) ? style.width : 2.0,
                              0.1, 512.0);
    double half = width / 2;
    double opacity = std::clamp(std::isfinite(style.opacity) ? style.opacity : 1.0,
                                0.0, 1.0);
    if (opacity <= 0) return 0;
    struct Seg { Vec2 a, b; double start; double len; bool first, last; };
    std::vector<Seg> segs;
    std::size_t nSeg = closed ? pts.size() : pts.size() - 1;
    double arc = 0;
    double minX = pts[0].x, maxX = pts[0].x, minY = pts[0].y, maxY = pts[0].y;
    for (auto p : pts) {
        minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
    }
    for (std::size_t i = 0; i < nSeg; ++i) {
        Vec2 a = pts[i], b = pts[(i + 1) % pts.size()];
        double len = a.distanceTo(b);
        segs.push_back({a, b, arc, len, i == 0, i == nSeg - 1});
        arc += len;
    }
    // Join filler triangles for miter/bevel (round joins come free from
    // the capsule distance field).
    struct Tri { Vec2 a, b, c; double arcPos; };
    std::vector<Tri> joinTris;
    if (style.join != LineJoin::Round && pts.size() >= 3) {
        std::size_t nv = closed ? pts.size() : pts.size() - 2;
        for (std::size_t k = 0; k < nv; ++k) {
            std::size_t vi = closed ? k : k + 1;
            Vec2 v = pts[vi];
            Vec2 prev = pts[(vi + pts.size() - 1) % pts.size()];
            Vec2 next = pts[(vi + 1) % pts.size()];
            Vec2 d1 = v - prev, d2 = next - v;
            if (d1.length() < 1e-12 || d2.length() < 1e-12) continue;
            d1 = d1 * (1 / d1.length());
            d2 = d2 * (1 / d2.length());
            double turn = d1.cross(d2);
            if (std::abs(turn) < 1e-9) continue;
            double side = turn > 0 ? 1 : -1;  // outer side normal sign
            Vec2 n1{-d1.y * side, d1.x * side}, n2{-d2.y * side, d2.x * side};
            Vec2 o1 = v + n1 * half, o2 = v + n2 * half;
            double arcPos = 0;
            for (auto& s : segs) if (s.b == v) arcPos = s.start + s.len;
            if (style.join == LineJoin::Bevel) {
                joinTris.push_back({v, o1, o2, arcPos});
            } else {
                Vec2 bis = n1 + n2;
                double bl = bis.length();
                if (bl < 1e-9) continue;
                bis = bis * (1 / bl);
                double cosHalf = std::max(0.05, bis.dot(n1));
                double miterLen = std::min(half / cosHalf,
                                           half * std::max(1.0, style.miterLimit));
                Vec2 tip = v + bis * miterLen;
                joinTris.push_back({v, o1, tip, arcPos});
                joinTris.push_back({v, tip, o2, arcPos});
                minX = std::min(minX, tip.x); maxX = std::max(maxX, tip.x);
                minY = std::min(minY, tip.y); maxY = std::max(maxY, tip.y);
            }
        }
    }
    double pad = half + 2;
    int x0 = std::max(0, int(std::floor(minX - pad)));
    int x1 = std::min(f.width() - 1, int(std::ceil(maxX + pad)));
    int y0 = std::max(0, int(std::floor(minY - pad)));
    int y1 = std::min(f.height() - 1, int(std::ceil(maxY + pad)));
    std::size_t touched = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            Vec2 pt{x + 0.5, y + 0.5};
            double bestDist = 1e18, bestArc = 0;
            for (auto& s : segs) {
                Vec2 ab = s.b - s.a;
                double len2 = ab.dot(ab);
                double tRaw = len2 > 0 ? (pt - s.a).dot(ab) / len2 : 0;
                double t = std::clamp(tRaw, 0.0, 1.0);
                // Caps: butt rejects beyond terminal ends; square extends
                // the end by half width; round is the capsule itself.
                if (!closed && style.cap == LineCap::Butt) {
                    if (s.first && tRaw < 0) continue;
                    if (s.last && tRaw > 1) continue;
                }
                double ext = 0;
                if (!closed && style.cap == LineCap::Square && s.len > 0)
                    ext = half / s.len;
                double tExt = std::clamp(tRaw, s.first && !closed ? -ext : 0.0,
                                         s.last && !closed ? 1 + ext : 1.0);
                (void)t;
                Vec2 closest = s.a + ab * tExt;
                double dist = pt.distanceTo(closest);
                if (dist < bestDist) {
                    bestDist = dist;
                    bestArc = s.start + std::clamp(tRaw, 0.0, 1.0) * s.len;
                }
            }
            double coverage = std::clamp(half + 0.5 - bestDist, 0.0, 1.0);
            if (coverage > 0 && !dashOn(style, bestArc)) coverage = 0;
            for (auto& tr : joinTris) {
                if (coverage >= 1) break;
                if (!dashOn(style, tr.arcPos)) continue;
                std::vector<Vec2> tri{tr.a, tr.b, tr.c};
                if (pointInPolygon(pt, tri)) coverage = 1;
            }
            if (coverage > 0) {
                blend(f, x, y, style.color, coverage * opacity);
                ++touched;
            }
        }
    return touched;
}
std::size_t strokeCubic(ledvideo::Frame& f, Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3,
                        const StrokeStyle& style) {
    auto pts = flattenCubic(p0, p1, p2, p3, 0.25);
    return strokePolyline(f, pts, false, style);
}
std::size_t strokeArc(ledvideo::Frame& f, Vec2 center, double rx, double ry,
                      double startDeg, double endDeg, const StrokeStyle& style) {
    auto pts = flattenArc(center, rx, ry, startDeg, endDeg, 0.25);
    bool full = std::abs(std::abs(endDeg - startDeg) - 360) < 1e-9;
    return strokePolyline(f, pts, full, style);
}

// ---- gradients ---------------------------------------------------------------------------
std::string toString(GradientKind k) {
    return k == GradientKind::Linear ? "linear"
           : k == GradientKind::Radial ? "radial" : "conic";
}
std::optional<GradientKind> gradientKindFromString(const std::string& s) {
    if (s == "linear") return GradientKind::Linear;
    if (s == "radial") return GradientKind::Radial;
    if (s == "conic") return GradientKind::Conic;
    return std::nullopt;
}
std::vector<std::string> Gradient::validate() const {
    std::vector<std::string> errs;
    if (stops.empty()) errs.push_back("gradient needs at least one stop");
    for (auto& s : stops)
        if (!std::isfinite(s.pos) || s.pos < 0 || s.pos > 1)
            errs.push_back("stop pos outside 0..1");
    if (kind == GradientKind::Linear && from.distanceTo(to) < 1e-12)
        errs.push_back("linear gradient axis is degenerate");
    if (kind == GradientKind::Radial && radius <= innerRadius)
        errs.push_back("radial radius must exceed innerRadius");
    return errs;
}
ledvideo::Pixel Gradient::sample(Vec2 pt) const {
    if (stops.empty()) return {255, 0, 255, 255};
    double t = 0;
    if (kind == GradientKind::Linear) {
        Vec2 axis = to - from;
        double len2 = axis.dot(axis);
        t = len2 > 0 ? (pt - from).dot(axis) / len2 : 0;
    } else if (kind == GradientKind::Radial) {
        double r = pt.distanceTo(center);
        double span = std::max(1e-12, radius - innerRadius);
        t = (r - innerRadius) / span;
    } else {
        double ang = std::atan2(pt.y - center.y, pt.x - center.x) * 180 / kPi;
        double rel = std::fmod(ang - startAngleDeg, 360.0);
        if (rel < 0) rel += 360;
        t = rel / 360;
    }
    t = std::clamp(t, 0.0, 1.0);
    std::vector<GradientStop> sorted = stops;
    std::sort(sorted.begin(), sorted.end(),
              [](const GradientStop& a, const GradientStop& b) {
                  return a.pos < b.pos;
              });
    if (t <= sorted.front().pos) return sorted.front().color;
    if (t >= sorted.back().pos) return sorted.back().color;
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (t <= sorted[i].pos) {
            double span = sorted[i].pos - sorted[i - 1].pos;
            double u = span > 0 ? (t - sorted[i - 1].pos) / span : 0;
            auto mix = [&](double a, double b) { return clampByte(a + (b - a) * u); };
            return {mix(sorted[i - 1].color.r, sorted[i].color.r),
                    mix(sorted[i - 1].color.g, sorted[i].color.g),
                    mix(sorted[i - 1].color.b, sorted[i].color.b),
                    mix(sorted[i - 1].color.a, sorted[i].color.a)};
        }
    }
    return sorted.back().color;
}

// ---- filling --------------------------------------------------------------------------------
namespace {
double polygonCoverage(Vec2 center, const std::vector<Vec2>& pts, FillRule rule) {
    constexpr int SS = 4;
    int inside = 0;
    for (int sy = 0; sy < SS; ++sy)
        for (int sx = 0; sx < SS; ++sx) {
            Vec2 pt{center.x - 0.5 + (sx + 0.5) / SS,
                    center.y - 0.5 + (sy + 0.5) / SS};
            bool in = rule == FillRule::EvenOdd
                          ? pointInPolygon(pt, pts)
                          : polygonWindingNumber(pt, pts) != 0;
            if (in) ++inside;
        }
    return double(inside) / (SS * SS);
}
template <typename ColorFn>
std::size_t fillPolygonImpl(ledvideo::Frame& f, const std::vector<Vec2>& pts,
                            FillRule rule, double opacity, ColorFn&& colorAt) {
    if (!f.valid() || pts.size() < 3) return 0;
    for (auto p : pts) if (!finite(p)) return 0;
    opacity = std::clamp(std::isfinite(opacity) ? opacity : 1.0, 0.0, 1.0);
    if (opacity <= 0) return 0;
    double minX = pts[0].x, maxX = pts[0].x, minY = pts[0].y, maxY = pts[0].y;
    for (auto p : pts) {
        minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
    }
    int x0 = std::max(0, int(std::floor(minX - 1)));
    int x1 = std::min(f.width() - 1, int(std::ceil(maxX + 1)));
    int y0 = std::max(0, int(std::floor(minY - 1)));
    int y1 = std::min(f.height() - 1, int(std::ceil(maxY + 1)));
    std::size_t touched = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            double cov = polygonCoverage({x + 0.5, y + 0.5}, pts, rule);
            if (cov > 0) {
                blend(f, x, y, colorAt(Vec2{x + 0.5, y + 0.5}), cov * opacity);
                ++touched;
            }
        }
    return touched;
}
}  // namespace

std::size_t fillPolygon(ledvideo::Frame& f, const std::vector<Vec2>& pts,
                        ledvideo::Pixel color, FillRule rule, double opacity) {
    return fillPolygonImpl(f, pts, rule, opacity,
                           [&](Vec2) { return color; });
}
std::size_t fillPolygonGradient(ledvideo::Frame& f, const std::vector<Vec2>& pts,
                                const Gradient& gradient, FillRule rule,
                                double opacity) {
    return fillPolygonImpl(f, pts, rule, opacity,
                           [&](Vec2 pt) { return gradient.sample(pt); });
}
std::size_t fillGradient(ledvideo::Frame& f, const Gradient& gradient,
                         double opacity) {
    if (!f.valid()) return 0;
    opacity = std::clamp(std::isfinite(opacity) ? opacity : 1.0, 0.0, 1.0);
    std::size_t touched = 0;
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            blend(f, x, y, gradient.sample({x + 0.5, y + 0.5}), opacity);
            ++touched;
        }
    return touched;
}
std::size_t fillEllipse(ledvideo::Frame& f, Vec2 center, double rx, double ry,
                        ledvideo::Pixel color, double opacity) {
    if (!f.valid() || !finite(center) || rx <= 0 || ry <= 0) return 0;
    opacity = std::clamp(std::isfinite(opacity) ? opacity : 1.0, 0.0, 1.0);
    int x0 = std::max(0, int(std::floor(center.x - rx - 1)));
    int x1 = std::min(f.width() - 1, int(std::ceil(center.x + rx + 1)));
    int y0 = std::max(0, int(std::floor(center.y - ry - 1)));
    int y1 = std::min(f.height() - 1, int(std::ceil(center.y + ry + 1)));
    std::size_t touched = 0;
    double rMin = std::min(rx, ry);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            double nx = (x + 0.5 - center.x) / rx;
            double ny = (y + 0.5 - center.y) / ry;
            double q = std::sqrt(nx * nx + ny * ny);  // 1 on boundary
            double cov = std::clamp((1 - q) * rMin + 0.5, 0.0, 1.0);
            if (cov > 0) {
                blend(f, x, y, color, cov * opacity);
                ++touched;
            }
        }
    return touched;
}
std::size_t fillRing(ledvideo::Frame& f, Vec2 center, double rOuter, double rInner,
                     ledvideo::Pixel color, double opacity) {
    if (!f.valid() || !finite(center) || rOuter <= 0 || rInner < 0 ||
        rInner >= rOuter)
        return 0;
    opacity = std::clamp(std::isfinite(opacity) ? opacity : 1.0, 0.0, 1.0);
    int x0 = std::max(0, int(std::floor(center.x - rOuter - 1)));
    int x1 = std::min(f.width() - 1, int(std::ceil(center.x + rOuter + 1)));
    int y0 = std::max(0, int(std::floor(center.y - rOuter - 1)));
    int y1 = std::min(f.height() - 1, int(std::ceil(center.y + rOuter + 1)));
    std::size_t touched = 0;
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            double r = Vec2{x + 0.5, y + 0.5}.distanceTo(center);
            double cov = std::clamp(std::min(rOuter - r, r - rInner) + 0.5,
                                    0.0, 1.0);
            if (cov > 0) {
                blend(f, x, y, color, cov * opacity);
                ++touched;
            }
        }
    return touched;
}

}  // namespace lumen::media15
