#include "lumen/audio22/geom22.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <sstream>

namespace lumen::audio22 {
namespace {
bool finitePt(const Point22& p) { return std::isfinite(p.x) && std::isfinite(p.y); }
double dist2(const Point22& a, const Point22& b) {
    double dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}
}  // namespace

double dist22(const Point22& a, const Point22& b) { return std::sqrt(dist2(a, b)); }
double cross22(const Point22& o, const Point22& a, const Point22& b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

std::vector<Point22> convexHull22(std::vector<Point22> pts) {
    std::vector<Point22> clean;
    for (auto& p : pts) if (finitePt(p)) clean.push_back(p);
    std::sort(clean.begin(), clean.end(), [](const Point22& a, const Point22& b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    clean.erase(std::unique(clean.begin(), clean.end()), clean.end());
    if (clean.size() < 3) return clean;
    std::vector<Point22> lower, upper;
    for (auto& p : clean) {
        while (lower.size() >= 2 &&
               cross22(lower[lower.size() - 2], lower.back(), p) <= 0)
            lower.pop_back();
        lower.push_back(p);
    }
    for (auto it = clean.rbegin(); it != clean.rend(); ++it) {
        while (upper.size() >= 2 &&
               cross22(upper[upper.size() - 2], upper.back(), *it) <= 0)
            upper.pop_back();
        upper.push_back(*it);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    return lower;
}

double polygonSignedArea22(const std::vector<Point22>& poly) {
    if (poly.size() < 3) return 0.0;
    double s = 0;
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const Point22& a = poly[i];
        const Point22& b = poly[(i + 1) % poly.size()];
        s += a.x * b.y - b.x * a.y;
    }
    return 0.5 * s;
}
Point22 polygonCentroid22(const std::vector<Point22>& poly) {
    double nan = std::numeric_limits<double>::quiet_NaN();
    if (poly.size() < 3) return {nan, nan};
    double cx = 0, cy = 0, crossSum = 0;
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const Point22& a = poly[i];
        const Point22& b = poly[(i + 1) % poly.size()];
        double cr = a.x * b.y - b.x * a.y;
        crossSum += cr;
        cx += (a.x + b.x) * cr;
        cy += (a.y + b.y) * cr;
    }
    if (std::abs(crossSum) < 1e-300) return {nan, nan};
    return {cx / (3 * crossSum), cy / (3 * crossSum)};
}
bool pointInPolygon22(const Point22& p, const std::vector<Point22>& poly) {
    if (poly.size() < 3 || !finitePt(p)) return false;
    bool inside = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const Point22& a = poly[i];
        const Point22& b = poly[j];
        // Boundary counts as inside.
        if (std::abs(cross22(a, b, p)) < 1e-12 &&
            p.x >= std::min(a.x, b.x) - 1e-12 && p.x <= std::max(a.x, b.x) + 1e-12 &&
            p.y >= std::min(a.y, b.y) - 1e-12 && p.y <= std::max(a.y, b.y) + 1e-12)
            return true;
        if ((a.y > p.y) != (b.y > p.y)) {
            double xint = a.x + (p.y - a.y) / (b.y - a.y) * (b.x - a.x);
            if (p.x < xint) inside = !inside;
        }
    }
    return inside;
}
namespace {
int orientSign(const Point22& a, const Point22& b, const Point22& c) {
    double v = cross22(a, b, c);
    if (std::abs(v) < 1e-12) return 0;
    return v > 0 ? 1 : -1;
}
bool onSegment(const Point22& a, const Point22& p, const Point22& b) {
    return p.x >= std::min(a.x, b.x) - 1e-12 && p.x <= std::max(a.x, b.x) + 1e-12 &&
           p.y >= std::min(a.y, b.y) - 1e-12 && p.y <= std::max(a.y, b.y) + 1e-12;
}
}  // namespace
bool segmentsIntersect22(const Point22& a, const Point22& b,
                         const Point22& c, const Point22& d) {
    int o1 = orientSign(a, b, c), o2 = orientSign(a, b, d);
    int o3 = orientSign(c, d, a), o4 = orientSign(c, d, b);
    if (o1 != o2 && o3 != o4) return true;
    if (o1 == 0 && onSegment(a, c, b)) return true;
    if (o2 == 0 && onSegment(a, d, b)) return true;
    if (o3 == 0 && onSegment(c, a, d)) return true;
    if (o4 == 0 && onSegment(c, b, d)) return true;
    return false;
}

namespace {
struct IdxPt { Point22 p; int idx; };
void closestRec(std::vector<IdxPt>& byX, std::vector<IdxPt>& tmp, int lo, int hi,
                ClosestPair22& best) {
    int n = hi - lo;
    if (n <= 3) {
        for (int i = lo; i < hi; ++i)
            for (int j = i + 1; j < hi; ++j) {
                double d = dist22(byX[i].p, byX[j].p);
                if (!best.valid || d < best.distance)
                    best = {byX[i].idx, byX[j].idx, d, true};
            }
        std::sort(byX.begin() + lo, byX.begin() + hi,
                  [](const IdxPt& a, const IdxPt& b) { return a.p.y < b.p.y; });
        return;
    }
    int mid = lo + n / 2;
    double midX = byX[mid].p.x;
    closestRec(byX, tmp, lo, mid, best);
    closestRec(byX, tmp, mid, hi, best);
    std::merge(byX.begin() + lo, byX.begin() + mid, byX.begin() + mid,
               byX.begin() + hi, tmp.begin(),
               [](const IdxPt& a, const IdxPt& b) { return a.p.y < b.p.y; });
    std::copy(tmp.begin(), tmp.begin() + n, byX.begin() + lo);
    std::vector<IdxPt> strip;
    for (int i = lo; i < hi; ++i)
        if (std::abs(byX[i].p.x - midX) < best.distance) strip.push_back(byX[i]);
    for (std::size_t i = 0; i < strip.size(); ++i)
        for (std::size_t j = i + 1; j < strip.size() &&
             strip[j].p.y - strip[i].p.y < best.distance; ++j) {
            double d = dist22(strip[i].p, strip[j].p);
            if (d < best.distance) best = {strip[i].idx, strip[j].idx, d, true};
        }
}
}  // namespace
ClosestPair22 closestPair22(const std::vector<Point22>& pts) {
    std::vector<IdxPt> byX;
    for (int i = 0; i < int(pts.size()); ++i)
        if (finitePt(pts[i])) byX.push_back({pts[i], i});
    ClosestPair22 best;
    if (byX.size() < 2) return best;
    std::sort(byX.begin(), byX.end(),
              [](const IdxPt& a, const IdxPt& b) { return a.p.x < b.p.x; });
    std::vector<IdxPt> tmp(byX.size());
    closestRec(byX, tmp, 0, int(byX.size()), best);
    if (best.i > best.j) std::swap(best.i, best.j);
    return best;
}

Circle22 circumcircle22(const Point22& a, const Point22& b, const Point22& c) {
    double d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    if (std::abs(d) < 1e-300) return {};
    double a2 = a.x * a.x + a.y * a.y, b2 = b.x * b.x + b.y * b.y,
           c2 = c.x * c.x + c.y * c.y;
    Point22 centre{(a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d,
                   (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d};
    return {centre, dist22(centre, a), true};
}
namespace {
Circle22 circleFrom2(const Point22& a, const Point22& b) {
    return {{0.5 * (a.x + b.x), 0.5 * (a.y + b.y)}, 0.5 * dist22(a, b), true};
}
bool insideCircle(const Circle22& c, const Point22& p) {
    return c.valid && dist22(c.centre, p) <= c.radius * (1 + 1e-9) + 1e-12;
}
}  // namespace
Circle22 minEnclosingCircle22(const std::vector<Point22>& pts) {
    std::vector<Point22> clean;
    for (auto& p : pts) if (finitePt(p)) clean.push_back(p);
    if (clean.empty()) return {};
    Circle22 c{clean[0], 0.0, true};
    for (std::size_t i = 1; i < clean.size(); ++i) {
        if (insideCircle(c, clean[i])) continue;
        c = {clean[i], 0.0, true};
        for (std::size_t j = 0; j < i; ++j) {
            if (insideCircle(c, clean[j])) continue;
            c = circleFrom2(clean[i], clean[j]);
            for (std::size_t k = 0; k < j; ++k) {
                if (insideCircle(c, clean[k])) continue;
                Circle22 cc = circumcircle22(clean[i], clean[j], clean[k]);
                if (cc.valid) c = cc;
                else {  // collinear fallback: widest pair circle
                    c = circleFrom2(clean[i], clean[j]);
                    Circle22 c2 = circleFrom2(clean[i], clean[k]);
                    Circle22 c3 = circleFrom2(clean[j], clean[k]);
                    if (c2.radius > c.radius) c = c2;
                    if (c3.radius > c.radius) c = c3;
                }
            }
        }
    }
    return c;
}

// ---- kd-tree -------------------------------------------------------------------
KdTree22::KdTree22(const Matrix22& points) : points_(points) {
    if (points_.empty() || points_[0].empty()) return;
    dim_ = points_[0].size();
    for (auto& row : points_) {
        if (row.size() != dim_) return;
        for (double v : row) if (!std::isfinite(v)) return;
    }
    std::vector<int> idx(points_.size());
    for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = int(i);
    root_ = build(idx, 0, int(idx.size()), 0);
    valid_ = true;
}
int KdTree22::build(std::vector<int>& idx, int lo, int hi, int depth) {
    if (lo >= hi) return -1;
    int axis = int(depth % int(dim_));
    int mid = lo + (hi - lo) / 2;
    std::nth_element(idx.begin() + lo, idx.begin() + mid, idx.begin() + hi,
                     [&](int a, int b) { return points_[a][axis] < points_[b][axis]; });
    int nodeIdx = int(nodes_.size());
    nodes_.push_back({idx[mid], axis, -1, -1});
    int left = build(idx, lo, mid, depth + 1);
    int right = build(idx, mid + 1, hi, depth + 1);
    nodes_[nodeIdx].left = left;
    nodes_[nodeIdx].right = right;
    return nodeIdx;
}
namespace {
double euclid(const Vec22& a, const Vec22& b) {
    double s = 0;
    for (std::size_t i = 0; i < a.size(); ++i) { double d = a[i] - b[i]; s += d * d; }
    return std::sqrt(s);
}
bool neighbourLess(const Neighbour22& a, const Neighbour22& b) {
    return a.distance < b.distance ||
           (a.distance == b.distance && a.index < b.index);
}
}  // namespace
std::vector<Neighbour22> KdTree22::knn(const Vec22& query, int k) const {
    std::vector<Neighbour22> out;
    if (!valid_ || query.size() != dim_ || k <= 0) return out;
    for (double v : query) if (!std::isfinite(v)) return out;
    k = std::min(k, int(points_.size()));
    // Max-heap by (distance, index) of the current k best.
    auto cmp = [](const Neighbour22& a, const Neighbour22& b) {
        return a.distance < b.distance ||
               (a.distance == b.distance && a.index < b.index);
    };
    std::priority_queue<Neighbour22, std::vector<Neighbour22>, decltype(cmp)> heap(cmp);
    std::vector<int> stack{root_};
    // Iterative DFS with plane pruning needs ordered descent; use recursion
    // via explicit function on node index.
    std::function<void(int)> visit = [&](int nodeIdx) {
        if (nodeIdx < 0) return;
        const Node& node = nodes_[nodeIdx];
        double d = euclid(query, points_[node.index]);
        Neighbour22 cand{node.index, d};
        if (int(heap.size()) < k) heap.push(cand);
        else if (neighbourLess(cand, heap.top())) { heap.pop(); heap.push(cand); }
        double diff = query[node.axis] - points_[node.index][node.axis];
        int nearChild = diff <= 0 ? node.left : node.right;
        int farChild = diff <= 0 ? node.right : node.left;
        visit(nearChild);
        if (int(heap.size()) < k || std::abs(diff) <= heap.top().distance)
            visit(farChild);
    };
    (void)stack;
    visit(root_);
    while (!heap.empty()) { out.push_back(heap.top()); heap.pop(); }
    std::sort(out.begin(), out.end(), neighbourLess);
    return out;
}
std::vector<Neighbour22> KdTree22::radius(const Vec22& query, double r) const {
    std::vector<Neighbour22> out;
    if (!valid_ || query.size() != dim_ || !(r >= 0)) return out;
    for (double v : query) if (!std::isfinite(v)) return out;
    std::function<void(int)> visit = [&](int nodeIdx) {
        if (nodeIdx < 0) return;
        const Node& node = nodes_[nodeIdx];
        double d = euclid(query, points_[node.index]);
        if (d <= r) out.push_back({node.index, d});
        double diff = query[node.axis] - points_[node.index][node.axis];
        int nearChild = diff <= 0 ? node.left : node.right;
        int farChild = diff <= 0 ? node.right : node.left;
        visit(nearChild);
        if (std::abs(diff) <= r) visit(farChild);
    };
    visit(root_);
    std::sort(out.begin(), out.end(), neighbourLess);
    return out;
}

int voronoiSite22(const std::vector<Point22>& sites, const Point22& p,
                  double* margin) {
    int best = -1;
    double d1 = std::numeric_limits<double>::infinity();
    double d2 = std::numeric_limits<double>::infinity();
    for (int i = 0; i < int(sites.size()); ++i) {
        if (!finitePt(sites[i])) continue;
        double d = dist22(sites[i], p);
        if (d < d1) { d2 = d1; d1 = d; best = i; }
        else if (d < d2) d2 = d;
    }
    if (margin) *margin = (best < 0 || !std::isfinite(d2)) ? 0.0 : d2 - d1;
    return best;
}
std::vector<Point22> voronoiCell22(const std::vector<Point22>& sites, int i,
                                   Point22 boxLo, Point22 boxHi) {
    if (i < 0 || i >= int(sites.size()) || !finitePt(sites[i]) ||
        !(boxLo.x < boxHi.x) || !(boxLo.y < boxHi.y))
        return {};
    std::vector<Point22> poly{{boxLo.x, boxLo.y}, {boxHi.x, boxLo.y},
                              {boxHi.x, boxHi.y}, {boxLo.x, boxHi.y}};
    const Point22& s = sites[i];
    for (int j = 0; j < int(sites.size()) && !poly.empty(); ++j) {
        if (j == i || !finitePt(sites[j])) continue;
        // Keep points with |p-s| <= |p-sites[j]|: (sites[j]-s).p <= (|sj|^2-|s|^2)/2
        double ax = sites[j].x - s.x, ay = sites[j].y - s.y;
        double rhs = 0.5 * (sites[j].x * sites[j].x + sites[j].y * sites[j].y -
                            s.x * s.x - s.y * s.y);
        auto value = [&](const Point22& p) { return ax * p.x + ay * p.y - rhs; };
        std::vector<Point22> clipped;
        for (std::size_t e = 0; e < poly.size(); ++e) {
            Point22 cur = poly[e];
            Point22 prev = poly[(e + poly.size() - 1) % poly.size()];
            double vc = value(cur), vp = value(prev);
            bool curIn = vc <= 1e-12, prevIn = vp <= 1e-12;
            if (curIn != prevIn) {
                double t = vp / (vp - vc);
                clipped.push_back({prev.x + t * (cur.x - prev.x),
                                   prev.y + t * (cur.y - prev.y)});
            }
            if (curIn) clipped.push_back(cur);
        }
        poly = std::move(clipped);
    }
    return poly;
}

std::vector<Triangle22> delaunay22(const std::vector<Point22>& pts) {
    std::vector<Triangle22> out;
    int n = int(pts.size());
    if (n < 3) return out;
    for (auto& p : pts) if (!finitePt(p)) return out;
    // Supertriangle large enough to contain all points.
    double minX = pts[0].x, maxX = pts[0].x, minY = pts[0].y, maxY = pts[0].y;
    for (auto& p : pts) {
        minX = std::min(minX, p.x); maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
    }
    double d = std::max(maxX - minX, maxY - minY);
    if (!(d > 0)) return out;
    double mx = 0.5 * (minX + maxX), my = 0.5 * (minY + maxY);
    std::vector<Point22> all = pts;
    all.push_back({mx - 20 * d, my - d});
    all.push_back({mx, my + 20 * d});
    all.push_back({mx + 20 * d, my - d});
    struct Tri { int a, b, c; };
    std::vector<Tri> tris{{n, n + 1, n + 2}};
    auto inCircum = [&](const Tri& t, const Point22& p) {
        Circle22 cc = circumcircle22(all[t.a], all[t.b], all[t.c]);
        return cc.valid && dist22(cc.centre, p) < cc.radius - 1e-10;
    };
    for (int pi = 0; pi < n; ++pi) {
        std::vector<Tri> bad, keep;
        for (auto& t : tris) (inCircum(t, all[pi]) ? bad : keep).push_back(t);
        // Boundary edges of the polygonal hole: edges used once among bad.
        struct Edge { int u, v; };
        std::vector<Edge> edges;
        for (auto& t : bad) {
            Edge es[3] = {{t.a, t.b}, {t.b, t.c}, {t.c, t.a}};
            for (auto& e : es) {
                auto it = std::find_if(edges.begin(), edges.end(), [&](const Edge& o) {
                    return (o.u == e.v && o.v == e.u);
                });
                if (it != edges.end()) edges.erase(it);
                else edges.push_back(e);
            }
        }
        tris = keep;
        for (auto& e : edges) tris.push_back({e.u, e.v, pi});
    }
    for (auto& t : tris) {
        if (t.a >= n || t.b >= n || t.c >= n) continue;
        if (std::abs(cross22(pts[t.a], pts[t.b], pts[t.c])) < 1e-14) continue;
        out.push_back({t.a, t.b, t.c});
    }
    return out;
}

std::string geomJson22(const std::vector<Point22>& hull, const Circle22& mec) {
    std::ostringstream os;
    os << "{\"hullPoints\":" << hull.size()
       << ",\"hullArea\":" << std::abs(polygonSignedArea22(hull))
       << ",\"mecValid\":" << (mec.valid ? "true" : "false")
       << ",\"mecRadius\":" << mec.radius << "}";
    return os.str();
}
std::string geomExplain22() {
    return "Geometry preview: exact kd-tree neighbours, convex hull / "
           "minimum enclosing circle spread, Voronoi cells clipped to a "
           "box and Bowyer-Watson Delaunay triangles over caller points. "
           "Degenerate/collinear inputs yield empty or boundary results "
           "as documented; no spatial claim about a real rig is made.";
}

}  // namespace lumen::audio22
