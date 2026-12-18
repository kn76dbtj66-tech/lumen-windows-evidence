// LUMEN media15 — computational geometry. See geometry.hpp.
#include "lumen/media15/geometry.hpp"
#include <algorithm>
#include <iterator>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>

namespace lumen::media15 {
namespace {
constexpr double kEps = 1e-12;
bool finite(Vec2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }
double cross(Vec2 o, Vec2 a, Vec2 b) { return (a - o).cross(b - o); }

// Andrew monotone chain; returns hull indices CCW (math), no repeated
// endpoint. Collinear points on hull edges are kept when keepCollinear.
std::vector<std::size_t> hullIndices(const std::vector<Vec2>& pts,
                                     const std::vector<std::size_t>& idx,
                                     bool keepCollinear) {
    if (idx.size() <= 1) return idx;
    std::vector<std::size_t> s = idx;
    std::sort(s.begin(), s.end(), [&](std::size_t a, std::size_t b) {
        if (pts[a].x != pts[b].x) return pts[a].x < pts[b].x;
        if (pts[a].y != pts[b].y) return pts[a].y < pts[b].y;
        return a < b;
    });
    auto bad = [&](Vec2 o, Vec2 a, Vec2 b) {
        double c = cross(o, a, b);
        return keepCollinear ? c < -kEps : c <= kEps;
    };
    std::vector<std::size_t> lower, upper;
    for (std::size_t i : s) {
        while (lower.size() >= 2 &&
               bad(pts[lower[lower.size() - 2]], pts[lower.back()], pts[i]))
            lower.pop_back();
        lower.push_back(i);
    }
    for (auto it = s.rbegin(); it != s.rend(); ++it) {
        while (upper.size() >= 2 &&
               bad(pts[upper[upper.size() - 2]], pts[upper.back()], pts[*it]))
            upper.pop_back();
        upper.push_back(*it);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    return lower;
}

void drawLinePx(ledvideo::Frame& f, Vec2 a, Vec2 b, ledvideo::Pixel color) {
    double len = a.distanceTo(b);
    int steps = std::max(1, int(std::ceil(len * 2)));
    for (int i = 0; i <= steps; ++i) {
        double t = double(i) / steps;
        int x = int(std::lround(a.x + (b.x - a.x) * t));
        int y = int(std::lround(a.y + (b.y - a.y) * t));
        f.set(x, y, color);
    }
}
}  // namespace

double Vec2::length() const { return std::hypot(x, y); }

double polygonSignedArea(const std::vector<Vec2>& p) {
    double a = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        Vec2 u = p[i], v = p[(i + 1) % p.size()];
        a += u.x * v.y - v.x * u.y;
    }
    return 0.5 * a;
}
double polygonArea(const std::vector<Vec2>& p) {
    return std::abs(polygonSignedArea(p));
}
double polygonPerimeter(const std::vector<Vec2>& p) {
    if (p.size() < 2) return 0;
    double s = 0;
    for (std::size_t i = 0; i < p.size(); ++i)
        s += p[i].distanceTo(p[(i + 1) % p.size()]);
    return s;
}
std::optional<Vec2> polygonCentroid(const std::vector<Vec2>& p) {
    if (p.size() < 3) return std::nullopt;
    double a2 = 0, cx = 0, cy = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        Vec2 u = p[i], v = p[(i + 1) % p.size()];
        double cr = u.x * v.y - v.x * u.y;
        a2 += cr;
        cx += (u.x + v.x) * cr;
        cy += (u.y + v.y) * cr;
    }
    if (std::abs(a2) < kEps) return std::nullopt;
    return Vec2{cx / (3 * a2), cy / (3 * a2)};
}
bool polygonIsConvex(const std::vector<Vec2>& p) {
    if (p.size() < 3) return false;
    int sign = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        double c = cross(p[i], p[(i + 1) % p.size()], p[(i + 2) % p.size()]);
        if (std::abs(c) <= kEps) continue;
        int s = c > 0 ? 1 : -1;
        if (sign == 0) sign = s;
        else if (s != sign) return false;
    }
    return sign != 0;
}
double pointSegmentDistance(Vec2 pt, Vec2 a, Vec2 b) {
    Vec2 ab = b - a;
    double len2 = ab.dot(ab);
    if (len2 < kEps) return pt.distanceTo(a);
    double t = std::clamp((pt - a).dot(ab) / len2, 0.0, 1.0);
    return pt.distanceTo(a + ab * t);
}
bool pointInPolygon(Vec2 pt, const std::vector<Vec2>& p) {
    if (p.size() < 3 || !finite(pt)) return false;
    for (std::size_t i = 0; i < p.size(); ++i)
        if (pointSegmentDistance(pt, p[i], p[(i + 1) % p.size()]) <= 1e-9)
            return true;
    bool inside = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        Vec2 a = p[i], b = p[j];
        if ((a.y > pt.y) != (b.y > pt.y)) {
            double xInt = a.x + (pt.y - a.y) / (b.y - a.y) * (b.x - a.x);
            if (pt.x < xInt) inside = !inside;
        }
    }
    return inside;
}
int polygonWindingNumber(Vec2 pt, const std::vector<Vec2>& p) {
    int wn = 0;
    if (p.size() < 3) return 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        Vec2 a = p[i], b = p[(i + 1) % p.size()];
        if (a.y <= pt.y) {
            if (b.y > pt.y && cross(a, b, pt) > 0) ++wn;
        } else {
            if (b.y <= pt.y && cross(a, b, pt) < 0) --wn;
        }
    }
    return wn;
}
std::optional<Vec2> segmentIntersection(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    Vec2 r = b - a, s = d - c;
    double denom = r.cross(s);
    if (std::abs(denom) < kEps) return std::nullopt;
    double t = (c - a).cross(s) / denom;
    double u = (c - a).cross(r) / denom;
    if (t < -1e-12 || t > 1 + 1e-12 || u < -1e-12 || u > 1 + 1e-12)
        return std::nullopt;
    return a + r * std::clamp(t, 0.0, 1.0);
}

// ---- closest pair (divide & conquer) ------------------------------------------
namespace {
struct CpRec {
    const std::vector<Vec2>* pts;
    std::optional<ClosestPair> best;
    void consider(std::size_t i, std::size_t j) {
        if (i == j) return;
        if (i > j) std::swap(i, j);
        double d = (*pts)[i].distanceTo((*pts)[j]);
        if (!best || d < best->distance - 1e-15 ||
            (std::abs(d - best->distance) <= 1e-15 &&
             (i < best->i || (i == best->i && j < best->j))))
            best = ClosestPair{i, j, d};
    }
    // idx sorted by x on entry; returns same set sorted by y.
    std::vector<std::size_t> solve(std::vector<std::size_t> idx) {
        std::size_t n = idx.size();
        if (n <= 3) {
            for (std::size_t a = 0; a < n; ++a)
                for (std::size_t b = a + 1; b < n; ++b) consider(idx[a], idx[b]);
            std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
                return (*pts)[a].y < (*pts)[b].y;
            });
            return idx;
        }
        std::size_t mid = n / 2;
        double midX = (*pts)[idx[mid]].x;
        std::vector<std::size_t> left(idx.begin(), idx.begin() + mid);
        std::vector<std::size_t> right(idx.begin() + mid, idx.end());
        auto ly = solve(left), ry = solve(right);
        std::vector<std::size_t> merged;
        std::merge(ly.begin(), ly.end(), ry.begin(), ry.end(),
                   std::back_inserter(merged),
                   [&](std::size_t a, std::size_t b) {
                       return (*pts)[a].y < (*pts)[b].y;
                   });
        double d = best ? best->distance : std::numeric_limits<double>::max();
        std::vector<std::size_t> strip;
        for (std::size_t i : merged)
            if (std::abs((*pts)[i].x - midX) < d) strip.push_back(i);
        for (std::size_t a = 0; a < strip.size(); ++a)
            for (std::size_t b = a + 1; b < strip.size() &&
                 (*pts)[strip[b]].y - (*pts)[strip[a]].y < d; ++b)
                consider(strip[a], strip[b]);
        return merged;
    }
};
}  // namespace

std::optional<ClosestPair> closestPair(const std::vector<Vec2>& pts) {
    if (pts.size() < 2) return std::nullopt;
    for (auto p : pts) if (!finite(p)) return std::nullopt;
    std::vector<std::size_t> idx(pts.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
        if (pts[a].x != pts[b].x) return pts[a].x < pts[b].x;
        return pts[a].y < pts[b].y;
    });
    CpRec rec{&pts, std::nullopt};
    rec.solve(idx);
    return rec.best;
}

// ---- minimum enclosing circle ---------------------------------------------------
namespace {
Circle circleFrom2(Vec2 a, Vec2 b) {
    return {(a + b) * 0.5, a.distanceTo(b) / 2, true};
}
Circle circleFrom3(Vec2 a, Vec2 b, Vec2 c) {
    auto cc = circumcircle(a, b, c);
    if (cc) return *cc;
    // Collinear: diameter of the widest pair.
    Circle best = circleFrom2(a, b);
    for (auto pr : {std::pair{a, c}, std::pair{b, c}}) {
        Circle cand = circleFrom2(pr.first, pr.second);
        if (cand.radius > best.radius) best = cand;
    }
    return best;
}
bool contains(const Circle& c, Vec2 p) {
    return c.valid && p.distanceTo(c.center) <= c.radius + 1e-9;
}
}  // namespace

std::optional<Circle> circumcircle(Vec2 a, Vec2 b, Vec2 c) {
    double d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    if (std::abs(d) < kEps) return std::nullopt;
    double a2 = a.dot(a), b2 = b.dot(b), c2 = c.dot(c);
    Vec2 center{(a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d,
                (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d};
    return Circle{center, center.distanceTo(a), true};
}

Circle minimumEnclosingCircle(const std::vector<Vec2>& pts) {
    std::vector<Vec2> p;
    for (auto q : pts) if (finite(q)) p.push_back(q);
    if (p.empty()) return {};
    Circle c{p[0], 0, true};
    for (std::size_t i = 1; i < p.size(); ++i) {
        if (contains(c, p[i])) continue;
        c = {p[i], 0, true};
        for (std::size_t j = 0; j < i; ++j) {
            if (contains(c, p[j])) continue;
            c = circleFrom2(p[i], p[j]);
            for (std::size_t k = 0; k < j; ++k) {
                if (contains(c, p[k])) continue;
                c = circleFrom3(p[i], p[j], p[k]);
            }
        }
    }
    return c;
}

std::vector<std::vector<std::size_t>> convexLayers(
    const std::vector<Vec2>& pts) {
    std::vector<std::size_t> remaining;
    for (std::size_t i = 0; i < pts.size(); ++i)
        if (finite(pts[i])) remaining.push_back(i);
    std::vector<std::vector<std::size_t>> layers;
    while (!remaining.empty()) {
        if (remaining.size() <= 2) {
            layers.push_back(remaining);
            break;
        }
        auto hull = hullIndices(pts, remaining, true);
        if (hull.size() < 3) {  // all collinear
            layers.push_back(remaining);
            break;
        }
        std::set<std::size_t> inHull(hull.begin(), hull.end());
        layers.push_back(hull);
        std::vector<std::size_t> next;
        for (auto i : remaining) if (!inHull.count(i)) next.push_back(i);
        remaining = next;
    }
    return layers;
}

std::vector<std::size_t> kNearestNeighbours(const std::vector<Vec2>& pts,
                                            std::size_t idx, std::size_t k) {
    if (idx >= pts.size() || k == 0) return {};
    std::vector<std::pair<double, std::size_t>> d;
    for (std::size_t i = 0; i < pts.size(); ++i)
        if (i != idx && finite(pts[i]))
            d.push_back({pts[idx].distanceTo(pts[i]), i});
    std::sort(d.begin(), d.end());
    if (d.size() > k) d.resize(k);
    std::vector<std::size_t> out;
    for (auto& e : d) out.push_back(e.second);
    return out;
}

// ---- ear clipping -----------------------------------------------------------------
std::vector<TriangleIdx> triangulatePolygon(const std::vector<Vec2>& p) {
    std::size_t n = p.size();
    if (n < 3) return {};
    for (auto q : p) if (!finite(q)) return {};
    double area = polygonSignedArea(p);
    if (std::abs(area) < kEps) return {};
    std::vector<std::size_t> idx(n);
    std::iota(idx.begin(), idx.end(), 0);
    if (area < 0) std::reverse(idx.begin(), idx.end());  // make CCW
    std::vector<TriangleIdx> tris;
    auto pointInTri = [&](Vec2 pt, Vec2 a, Vec2 b, Vec2 c) {
        double d1 = cross(a, b, pt), d2 = cross(b, c, pt), d3 = cross(c, a, pt);
        return d1 > kEps && d2 > kEps && d3 > kEps;  // strictly inside
    };
    std::size_t guard = 0, guardMax = n * n * 4 + 16;
    while (idx.size() > 3) {
        bool clipped = false;
        for (std::size_t i = 0; i < idx.size(); ++i) {
            std::size_t ia = idx[(i + idx.size() - 1) % idx.size()];
            std::size_t ib = idx[i];
            std::size_t ic = idx[(i + 1) % idx.size()];
            if (cross(p[ia], p[ib], p[ic]) <= kEps) continue;  // reflex/degenerate
            bool ear = true;
            for (std::size_t j : idx) {
                if (j == ia || j == ib || j == ic) continue;
                if (pointInTri(p[j], p[ia], p[ib], p[ic])) { ear = false; break; }
            }
            if (!ear) continue;
            tris.push_back({ia, ib, ic});
            idx.erase(idx.begin() + std::ptrdiff_t(i));
            clipped = true;
            break;
        }
        if (!clipped || ++guard > guardMax) return {};
    }
    tris.push_back({idx[0], idx[1], idx[2]});
    return tris;
}

// ---- Delaunay (Bowyer-Watson) --------------------------------------------------------
std::vector<DelaunayTriangle> delaunay(const std::vector<Vec2>& pts) {
    // Distinct points, remembering original indices.
    std::vector<Vec2> p;
    std::vector<std::size_t> orig;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        if (!finite(pts[i])) continue;
        bool dup = false;
        for (auto q : p) if (q.distanceTo(pts[i]) < 1e-12) { dup = true; break; }
        if (!dup) { p.push_back(pts[i]); orig.push_back(i); }
    }
    if (p.size() < 3) return {};
    double minX = p[0].x, maxX = p[0].x, minY = p[0].y, maxY = p[0].y;
    for (auto q : p) {
        minX = std::min(minX, q.x); maxX = std::max(maxX, q.x);
        minY = std::min(minY, q.y); maxY = std::max(maxY, q.y);
    }
    double d = std::max({maxX - minX, maxY - minY, 1.0}) * 100;
    Vec2 mid{(minX + maxX) / 2, (minY + maxY) / 2};
    std::size_t n = p.size();
    p.push_back({mid.x - d, mid.y - d});
    p.push_back({mid.x, mid.y + d});
    p.push_back({mid.x + d, mid.y - d});
    struct Tri { std::size_t a, b, c; };
    std::vector<Tri> tris{{n, n + 1, n + 2}};
    for (std::size_t i = 0; i < n; ++i) {
        std::vector<Tri> bad, keep;
        for (auto t : tris) {
            auto cc = circumcircle(p[t.a], p[t.b], p[t.c]);
            bool inside = cc && p[i].distanceTo(cc->center) < cc->radius - 1e-12;
            (inside ? bad : keep).push_back(t);
        }
        // Boundary edges of the polygonal hole (edges used once).
        std::map<std::pair<std::size_t, std::size_t>, int> edgeCount;
        std::vector<std::pair<std::size_t, std::size_t>> edges;
        for (auto t : bad) {
            for (auto e : {std::pair{t.a, t.b}, std::pair{t.b, t.c},
                           std::pair{t.c, t.a}}) {
                auto key = std::minmax(e.first, e.second);
                if (++edgeCount[key] == 1) edges.push_back(e);
            }
        }
        tris = keep;
        for (auto e : edges)
            if (edgeCount[std::minmax(e.first, e.second)] == 1)
                tris.push_back({e.first, e.second, i});
    }
    std::vector<DelaunayTriangle> out;
    for (auto t : tris) {
        if (t.a >= n || t.b >= n || t.c >= n) continue;
        if (std::abs(cross(p[t.a], p[t.b], p[t.c])) < kEps) continue;
        auto cc = circumcircle(p[t.a], p[t.b], p[t.c]);
        if (!cc) continue;
        out.push_back({orig[t.a], orig[t.b], orig[t.c], cc->center, cc->radius});
    }
    return out;
}

// ---- Voronoi ---------------------------------------------------------------------------
std::vector<VoronoiCell> voronoiCells(const std::vector<Vec2>& pts, RectD bounds) {
    std::vector<VoronoiCell> cells;
    if (!bounds.valid()) return cells;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        VoronoiCell cell;
        cell.site = i;
        if (!finite(pts[i])) { cells.push_back(cell); continue; }
        bool dup = false;
        for (std::size_t j = 0; j < i; ++j)
            if (finite(pts[j]) && pts[j].distanceTo(pts[i]) < 1e-12) dup = true;
        if (dup) { cells.push_back(cell); continue; }
        std::vector<Vec2> poly{{bounds.x0, bounds.y0}, {bounds.x1, bounds.y0},
                               {bounds.x1, bounds.y1}, {bounds.x0, bounds.y1}};
        for (std::size_t j = 0; j < pts.size() && !poly.empty(); ++j) {
            if (j == i || !finite(pts[j])) continue;
            // Keep the half-plane closer to pts[i]: (x - mid) . (pj-pi) <= 0.
            Vec2 mid = (pts[i] + pts[j]) * 0.5;
            Vec2 dir = pts[j] - pts[i];
            if (dir.length() < 1e-12) continue;
            std::vector<Vec2> clipped;
            for (std::size_t e = 0; e < poly.size(); ++e) {
                Vec2 cur = poly[e], nxt = poly[(e + 1) % poly.size()];
                double dc = (cur - mid).dot(dir), dn = (nxt - mid).dot(dir);
                if (dc <= 1e-12) clipped.push_back(cur);
                if ((dc < 0) != (dn < 0)) {
                    double t = dc / (dc - dn);
                    clipped.push_back(cur + (nxt - cur) * t);
                }
            }
            poly = clipped;
        }
        cell.polygon = poly;
        cell.area = polygonArea(poly);
        cells.push_back(cell);
    }
    return cells;
}

// ---- renderers ----------------------------------------------------------------------------
ledvideo::Frame renderVoronoi(int w, int h, const std::vector<Vec2>& pts,
                              ledvideo::Pixel background) {
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return {};
    ledvideo::Frame f(w, h, background);
    static const ledvideo::Pixel palette[12] = {
        {99, 102, 241, 255}, {34, 211, 238, 255}, {244, 114, 182, 255},
        {52, 211, 153, 255}, {251, 191, 36, 255}, {248, 113, 113, 255},
        {167, 139, 250, 255}, {45, 212, 191, 255}, {251, 146, 60, 255},
        {96, 165, 250, 255}, {163, 230, 53, 255}, {232, 121, 249, 255}};
    std::vector<Vec2> sites;
    for (auto q : pts) if (finite(q)) sites.push_back(q);
    if (sites.empty()) return f;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t best = 0;
            double bd = std::numeric_limits<double>::max();
            for (std::size_t i = 0; i < sites.size(); ++i) {
                double d = sites[i].distanceTo({x + 0.5, y + 0.5});
                if (d < bd) { bd = d; best = i; }
            }
            f.set(x, y, palette[best % 12]);
        }
    for (auto q : sites)
        f.set(int(std::lround(q.x)), int(std::lround(q.y)), {255, 255, 255, 255});
    return f;
}

ledvideo::Frame renderDelaunay(int w, int h, const std::vector<Vec2>& pts,
                               ledvideo::Pixel background, ledvideo::Pixel edge,
                               ledvideo::Pixel site) {
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return {};
    ledvideo::Frame f(w, h, background);
    for (auto t : delaunay(pts)) {
        drawLinePx(f, pts[t.a], pts[t.b], edge);
        drawLinePx(f, pts[t.b], pts[t.c], edge);
        drawLinePx(f, pts[t.c], pts[t.a], edge);
    }
    for (auto q : pts) {
        if (!finite(q)) continue;
        int cx = int(std::lround(q.x)), cy = int(std::lround(q.y));
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) f.set(cx + dx, cy + dy, site);
    }
    return f;
}

}  // namespace lumen::media15
