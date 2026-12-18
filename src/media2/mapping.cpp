// LUMEN media2 mapping zones implementation. Virtual frames only.
#include "lumen/media2/mapping.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::media2 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double cross(Point2 a, Point2 b, Point2 c) { // (b-a) x (c-a)
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}
bool segmentsIntersect(Point2 a, Point2 b, Point2 c, Point2 d) {
    double d1 = cross(c, d, a), d2 = cross(c, d, b), d3 = cross(a, b, c), d4 = cross(a, b, d);
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) &&
           ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}
double distToSegment(Point2 p, Point2 a, Point2 b) {
    Point2 ab = b - a, ap = p - a;
    double len2 = ab.x * ab.x + ab.y * ab.y;
    double t = len2 > 0 ? clamp01((ap.x * ab.x + ap.y * ab.y) / len2) : 0;
    return distance(p, a + ab * t);
}
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) { if (c == '\\') o += "\\\\"; else if (c == '|') o += "\\|";
                       else if (c == '\n') o += "\\n"; else o += c; }
    return o;
}
std::vector<std::string> splitEscaped(const std::string& line, char delim) {
    std::vector<std::string> out; std::string cur;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (c == '\\' && i + 1 < line.size()) { char n = line[++i]; cur += n == 'n' ? '\n' : n; }
        else if (c == delim) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur); return out;
}
double toD(const std::string& s, double d = 0) { try { return std::stod(s); } catch (...) { return d; } }
} // namespace

Point2 operator+(Point2 a, Point2 b) { return {a.x + b.x, a.y + b.y}; }
Point2 operator-(Point2 a, Point2 b) { return {a.x - b.x, a.y - b.y}; }
Point2 operator*(Point2 a, double s) { return {a.x * s, a.y * s}; }
double distance(Point2 a, Point2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

double polygonArea(const Polygon& p) {
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        auto q = p[(i + 1) % p.size()];
        a += p[i].x * q.y - q.x * p[i].y;
    }
    return a / 2;
}
Point2 polygonCentroid(const Polygon& p) {
    if (p.empty()) return {};
    double a = polygonArea(p);
    if (std::abs(a) < 1e-12) {
        Point2 c{}; for (auto& pt : p) c = c + pt;
        return c * (1.0 / double(p.size()));
    }
    Point2 c{};
    for (size_t i = 0; i < p.size(); ++i) {
        auto q = p[(i + 1) % p.size()];
        double w = p[i].x * q.y - q.x * p[i].y;
        c.x += (p[i].x + q.x) * w; c.y += (p[i].y + q.y) * w;
    }
    return c * (1.0 / (6 * a));
}
Bounds polygonBounds(const Polygon& p) {
    if (p.empty()) return {};
    Bounds b{p[0].x, p[0].y, p[0].x, p[0].y, true};
    for (auto& pt : p) {
        b.x0 = std::min(b.x0, pt.x); b.y0 = std::min(b.y0, pt.y);
        b.x1 = std::max(b.x1, pt.x); b.y1 = std::max(b.y1, pt.y);
    }
    return b;
}
bool pointInPolygon(Point2 pt, const Polygon& p) {
    if (p.size() < 3) return false;
    if (distanceToPolygonEdge(pt, p) < 1e-9) return true;
    bool inside = false;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        if ((p[i].y > pt.y) != (p[j].y > pt.y)) {
            double x = p[i].x + (pt.y - p[i].y) / (p[j].y - p[i].y) * (p[j].x - p[i].x);
            if (pt.x < x) inside = !inside;
        }
    }
    return inside;
}
double distanceToPolygonEdge(Point2 pt, const Polygon& p) {
    if (p.empty()) return 1e9;
    double d = 1e9;
    for (size_t i = 0; i < p.size(); ++i)
        d = std::min(d, distToSegment(pt, p[i], p[(i + 1) % p.size()]));
    return d;
}
bool polygonSelfIntersects(const Polygon& p) {
    size_t n = p.size();
    if (n < 4) return false;
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j) {
            if (j == i + 1 || (i == 0 && j == n - 1)) continue; // adjacent edges
            if (segmentsIntersect(p[i], p[(i + 1) % n], p[j], p[(j + 1) % n])) return true;
        }
    return false;
}
Polygon clipPolygonToUnit(const Polygon& p) {
    Polygon poly = p;
    struct Edge { int axis; double value; bool keepBelow; };
    for (auto e : {Edge{0, 0, false}, Edge{0, 1, true}, Edge{1, 0, false}, Edge{1, 1, true}}) {
        if (poly.empty()) break;
        Polygon out;
        auto coord = [&](Point2 pt) { return e.axis == 0 ? pt.x : pt.y; };
        auto inside = [&](Point2 pt) { return e.keepBelow ? coord(pt) <= e.value : coord(pt) >= e.value; };
        for (size_t i = 0; i < poly.size(); ++i) {
            Point2 cur = poly[i], prev = poly[(i + poly.size() - 1) % poly.size()];
            if (inside(cur) != inside(prev)) {
                double t = (e.value - coord(prev)) / (coord(cur) - coord(prev));
                out.push_back(prev + (cur - prev) * t);
            }
            if (inside(cur)) out.push_back(cur);
        }
        poly = out;
    }
    return poly;
}
Polygon rectPolygon(double x, double y, double w, double h) {
    return {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
}
Polygon rotatedRectPolygon(Point2 center, double w, double h, double deg) {
    double a = deg * kPi / 180, ca = std::cos(a), sa = std::sin(a);
    Polygon out;
    for (auto [dx, dy] : {std::pair{-w/2,-h/2}, {w/2,-h/2}, {w/2,h/2}, {-w/2,h/2}})
        out.push_back({center.x + dx * ca - dy * sa, center.y + dx * sa + dy * ca});
    return out;
}

Point2 Quad::forward(double u, double v) const {
    Point2 top = c[0] + (c[1] - c[0]) * u;
    Point2 bot = c[3] + (c[2] - c[3]) * u;
    return top + (bot - top) * v;
}
std::optional<Point2> Quad::inverse(Point2 pt) const {
    // Newton iteration on the bilinear map.
    double u = 0.5, v = 0.5;
    for (int it = 0; it < 32; ++it) {
        Point2 f = forward(u, v) - pt;
        if (std::hypot(f.x, f.y) < 1e-10) break;
        Point2 du = (c[1] - c[0]) * (1 - v) + (c[2] - c[3]) * v;
        Point2 dv = (c[3] - c[0]) * (1 - u) + (c[2] - c[1]) * u;
        double det = du.x * dv.y - du.y * dv.x;
        if (std::abs(det) < 1e-12) return std::nullopt;
        u -= (f.x * dv.y - f.y * dv.x) / det;
        v -= (du.x * f.y - du.y * f.x) / det;
    }
    if (u < -1e-6 || u > 1 + 1e-6 || v < -1e-6 || v > 1 + 1e-6) return std::nullopt;
    return Point2{clamp01(u), clamp01(v)};
}
bool Quad::convex() const {
    double sign = 0;
    for (int i = 0; i < 4; ++i) {
        double cr = cross(c[i], c[(i + 1) % 4], c[(i + 2) % 4]);
        if (std::abs(cr) < 1e-12) return false;
        if (sign == 0) sign = cr;
        else if ((cr > 0) != (sign > 0)) return false;
    }
    return true;
}
Quad Quad::rect(double x, double y, double w, double h) {
    return {{{{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}}}};
}

WarpMesh::WarpMesh(int cols, int rows) : cols_(cols), rows_(rows) {
    if (cols >= 1 && rows >= 1) resetIdentity();
    else { cols_ = rows_ = 0; }
}
void WarpMesh::resetIdentity() {
    pts_.clear();
    for (int y = 0; y <= rows_; ++y)
        for (int x = 0; x <= cols_; ++x)
            pts_.push_back({double(x) / cols_, double(y) / rows_});
}
bool WarpMesh::setPoint(int cx, int cy, Point2 p) {
    if (!valid() || cx < 0 || cy < 0 || cx > cols_ || cy > rows_) return false;
    pts_[size_t(cy) * (cols_ + 1) + cx] = p;
    return true;
}
std::optional<Point2> WarpMesh::point(int cx, int cy) const {
    if (!valid() || cx < 0 || cy < 0 || cx > cols_ || cy > rows_) return std::nullopt;
    return pts_[size_t(cy) * (cols_ + 1) + cx];
}
Point2 WarpMesh::forward(double u, double v) const {
    if (!valid()) return {u, v};
    double gx = clamp01(u) * cols_, gy = clamp01(v) * rows_;
    int cx = std::min(cols_ - 1, int(std::floor(gx)));
    int cy = std::min(rows_ - 1, int(std::floor(gy)));
    double fx = gx - cx, fy = gy - cy;
    auto P = [&](int x, int y) { return pts_[size_t(y) * (cols_ + 1) + x]; };
    Point2 top = P(cx, cy) + (P(cx + 1, cy) - P(cx, cy)) * fx;
    Point2 bot = P(cx, cy + 1) + (P(cx + 1, cy + 1) - P(cx, cy + 1)) * fx;
    return top + (bot - top) * fy;
}
Point2 WarpMesh::inverse(Point2 pt, int iterations) const {
    Point2 uv = pt;
    for (int i = 0; i < iterations; ++i) {
        Point2 err = pt - forward(uv.x, uv.y);
        uv = uv + err;
        if (std::hypot(err.x, err.y) < 1e-9) break;
    }
    return {clamp01(uv.x), clamp01(uv.y)};
}
double WarpMesh::maxDisplacement() const {
    if (!valid()) return 0;
    double m = 0;
    for (int y = 0; y <= rows_; ++y)
        for (int x = 0; x <= cols_; ++x)
            m = std::max(m, distance(pts_[size_t(y) * (cols_ + 1) + x],
                                     {double(x) / cols_, double(y) / rows_}));
    return m;
}
std::string WarpMesh::serialize() const {
    std::ostringstream o; o << cols_ << 'x' << rows_;
    for (auto& p : pts_) o << ';' << p.x << ',' << p.y;
    return o.str();
}
std::optional<WarpMesh> WarpMesh::deserialize(const std::string& s) {
    auto x = s.find('x'); if (x == std::string::npos) return std::nullopt;
    int cols = int(toD(s.substr(0, x))), rows = 0;
    auto semi = s.find(';', x);
    rows = int(toD(s.substr(x + 1, semi == std::string::npos ? semi : semi - x - 1)));
    if (cols < 1 || rows < 1) return std::nullopt;
    WarpMesh m(cols, rows);
    std::istringstream in(s.substr(semi == std::string::npos ? s.size() : semi + 1));
    std::string tok; int idx = 0;
    while (std::getline(in, tok, ';')) {
        auto comma = tok.find(',');
        if (comma == std::string::npos) return std::nullopt;
        int cx = idx % (cols + 1), cy = idx / (cols + 1);
        if (!m.setPoint(cx, cy, {toD(tok.substr(0, comma)), toD(tok.substr(comma + 1))}))
            return std::nullopt;
        ++idx;
    }
    if (idx != (cols + 1) * (rows + 1)) return std::nullopt;
    return m;
}

double EdgeBlend::factor(double u, double v) const {
    auto ramp = [&](double dist, double width) {
        if (width <= 0) return 1.0;
        double t = clamp01(dist / width);
        return std::pow(t, std::max(0.1, gamma) / 2.2); // gamma-shaped feather
    };
    return ramp(u, left) * ramp(1 - u, right) * ramp(v, top) * ramp(1 - v, bottom);
}

std::optional<Point2> MappingZone::uvAt(Point2 out) const {
    if (!enabled || shape.size() < 3) return std::nullopt;
    bool inside = pointInPolygon(out, shape);
    if (invertMask) inside = !inside;
    if (!inside && feather <= 0) return std::nullopt;
    Point2 uv;
    if (quadWarp) {
        auto inv = quadWarp->inverse(out);
        if (!inv) {
            if (feather <= 0) return std::nullopt;
            // Feather spill outside quad: clamp to nearest edge uv approx.
            Bounds b = bounds();
            if (!b.valid || b.width() <= 0 || b.height() <= 0) return std::nullopt;
            uv = {clamp01((out.x - b.x0) / b.width()), clamp01((out.y - b.y0) / b.height())};
        } else uv = *inv;
    } else {
        Bounds b = bounds();
        if (!b.valid || b.width() <= 0 || b.height() <= 0) return std::nullopt;
        uv = {(out.x - b.x0) / b.width(), (out.y - b.y0) / b.height()};
        if (!invertMask && (uv.x < 0 || uv.x > 1 || uv.y < 0 || uv.y > 1) && feather <= 0)
            return std::nullopt;
        uv = {clamp01(uv.x), clamp01(uv.y)};
    }
    if (meshWarp && meshWarp->valid()) uv = meshWarp->inverse(uv);
    // Apply source crop.
    return Point2{srcRect.u0 + uv.x * (srcRect.u1 - srcRect.u0),
                  srcRect.v0 + uv.y * (srcRect.v1 - srcRect.v0)};
}
double MappingZone::maskAt(Point2 out) const {
    if (!enabled || shape.size() < 3) return 0;
    bool inside = pointInPolygon(out, shape);
    double alpha;
    if (feather <= 0) alpha = inside ? 1.0 : 0.0;
    else {
        double d = distanceToPolygonEdge(out, shape);
        alpha = inside ? clamp01(0.5 + d / (2 * feather))
                       : clamp01(0.5 - d / (2 * feather));
    }
    if (invertMask) alpha = 1 - alpha;
    auto uv = uvAt(out);
    if (uv) {
        // Edge blend in zone-local (pre-crop) coordinates: approximate by
        // un-cropping; if crop is degenerate skip.
        double spanU = srcRect.u1 - srcRect.u0, spanV = srcRect.v1 - srcRect.v0;
        if (std::abs(spanU) > 1e-9 && std::abs(spanV) > 1e-9)
            alpha *= edgeBlend.factor(clamp01((uv->x - srcRect.u0) / spanU),
                                      clamp01((uv->y - srcRect.v0) / spanV));
    }
    return clamp01(alpha * clamp01(opacity));
}
std::vector<std::string> MappingZone::validate() const {
    std::vector<std::string> problems;
    if (id.empty()) problems.push_back("empty id");
    if (shape.size() < 3) problems.push_back("shape needs >=3 points");
    if (std::abs(polygonArea(shape)) < 1e-6) problems.push_back("degenerate area");
    if (polygonSelfIntersects(shape)) problems.push_back("self-intersecting shape");
    if (quadWarp && !quadWarp->convex()) problems.push_back("quad warp not convex");
    if (meshWarp && !meshWarp->valid()) problems.push_back("invalid mesh warp");
    if (opacity < 0 || opacity > 1) problems.push_back("opacity out of range");
    if (feather < 0 || feather > 0.5) problems.push_back("feather out of range");
    for (auto& p : shape)
        if (p.x < -0.5 || p.x > 1.5 || p.y < -0.5 || p.y > 1.5) {
            problems.push_back("vertex far outside canvas"); break;
        }
    return problems;
}

bool MappingLayout::addZone(MappingZone z, std::string* error) {
    if (z.id.empty()) { if (error) *error = "empty zone id"; return false; }
    if (zone(z.id)) { if (error) *error = "duplicate zone: " + z.id; return false; }
    if (z.shape.size() < 3) { if (error) *error = "zone shape needs >=3 points"; return false; }
    zones_.push_back(std::move(z));
    return true;
}
bool MappingLayout::removeZone(const std::string& id) {
    auto it = std::remove_if(zones_.begin(), zones_.end(),
                             [&](const MappingZone& z) { return z.id == id && !z.locked; });
    bool removed = it != zones_.end();
    zones_.erase(it, zones_.end());
    return removed;
}
MappingZone* MappingLayout::zone(const std::string& id) {
    for (auto& z : zones_) if (z.id == id) return &z;
    return nullptr;
}
const MappingZone* MappingLayout::zone(const std::string& id) const {
    for (auto& z : zones_) if (z.id == id) return &z;
    return nullptr;
}
bool MappingLayout::moveZone(const std::string& id, double dx, double dy) {
    auto* z = zone(id); if (!z || z->locked) return false;
    for (auto& p : z->shape) { p.x += dx; p.y += dy; }
    if (z->quadWarp) for (auto& p : z->quadWarp->c) { p.x += dx; p.y += dy; }
    return true;
}
bool MappingLayout::scaleZone(const std::string& id, double factor) {
    auto* z = zone(id); if (!z || z->locked || factor <= 0) return false;
    Point2 c = polygonCentroid(z->shape);
    for (auto& p : z->shape) p = c + (p - c) * factor;
    if (z->quadWarp) for (auto& p : z->quadWarp->c) p = c + (p - c) * factor;
    return true;
}
bool MappingLayout::rotateZone(const std::string& id, double deg) {
    auto* z = zone(id); if (!z || z->locked) return false;
    Point2 c = polygonCentroid(z->shape);
    double a = deg * kPi / 180, ca = std::cos(a), sa = std::sin(a);
    auto rot = [&](Point2 p) {
        Point2 d = p - c;
        return Point2{c.x + d.x * ca - d.y * sa, c.y + d.x * sa + d.y * ca};
    };
    for (auto& p : z->shape) p = rot(p);
    if (z->quadWarp) for (auto& p : z->quadWarp->c) p = rot(p);
    return true;
}
std::size_t MappingLayout::snapToGrid(double step) {
    if (step <= 0) return 0;
    std::size_t moved = 0;
    auto snap = [&](double v) { return std::round(v / step) * step; };
    for (auto& z : zones_) {
        if (z.locked) continue;
        for (auto& p : z.shape) {
            Point2 n{snap(p.x), snap(p.y)};
            if (distance(n, p) > 1e-9) ++moved;
            p = n;
        }
    }
    return moved;
}
bool MappingLayout::alignZones(const std::vector<std::string>& ids, const std::string& mode) {
    std::vector<MappingZone*> zs;
    for (auto& id : ids) if (auto* z = zone(id)) if (!z->locked) zs.push_back(z);
    if (zs.size() < 2) return false;
    double target = 0;
    if (mode == "left") { target = 1e9; for (auto* z : zs) target = std::min(target, z->bounds().x0); }
    else if (mode == "right") { target = -1e9; for (auto* z : zs) target = std::max(target, z->bounds().x1); }
    else if (mode == "top") { target = 1e9; for (auto* z : zs) target = std::min(target, z->bounds().y0); }
    else if (mode == "bottom") { target = -1e9; for (auto* z : zs) target = std::max(target, z->bounds().y1); }
    else if (mode == "centerX" || mode == "centerY") {
        for (auto* z : zs) { auto b = z->bounds(); target += mode == "centerX" ? (b.x0 + b.x1) / 2 : (b.y0 + b.y1) / 2; }
        target /= double(zs.size());
    } else return false;
    for (auto* z : zs) {
        auto b = z->bounds();
        double dx = 0, dy = 0;
        if (mode == "left") dx = target - b.x0;
        else if (mode == "right") dx = target - b.x1;
        else if (mode == "top") dy = target - b.y0;
        else if (mode == "bottom") dy = target - b.y1;
        else if (mode == "centerX") dx = target - (b.x0 + b.x1) / 2;
        else dy = target - (b.y0 + b.y1) / 2;
        moveZone(z->id, dx, dy);
    }
    return true;
}
double MappingLayout::coverage(int samples) const {
    samples = std::clamp(samples, 4, 512);
    int covered = 0;
    for (int y = 0; y < samples; ++y) for (int x = 0; x < samples; ++x) {
        Point2 pt{(x + 0.5) / samples, (y + 0.5) / samples};
        for (auto& z : zones_) if (z.enabled && pointInPolygon(pt, z.shape) != z.invertMask) {
            ++covered; break;
        }
    }
    return double(covered) / (samples * samples);
}
double MappingLayout::overlapArea(int samples) const {
    samples = std::clamp(samples, 4, 512);
    int over = 0;
    for (int y = 0; y < samples; ++y) for (int x = 0; x < samples; ++x) {
        Point2 pt{(x + 0.5) / samples, (y + 0.5) / samples};
        int n = 0;
        for (auto& z : zones_) if (z.enabled && pointInPolygon(pt, z.shape)) ++n;
        if (n >= 2) ++over;
    }
    return double(over) / (samples * samples);
}
std::vector<std::pair<std::string, std::string>> MappingLayout::overlappingPairs() const {
    std::vector<std::pair<std::string, std::string>> out;
    for (size_t i = 0; i < zones_.size(); ++i)
        for (size_t j = i + 1; j < zones_.size(); ++j) {
            auto a = zones_[i].bounds(), b = zones_[j].bounds();
            bool overlap = a.valid && b.valid && a.x0 < b.x1 && b.x0 < a.x1 &&
                           a.y0 < b.y1 && b.y0 < a.y1;
            if (!overlap) continue;
            // Confirm with a vertex/centroid probe to avoid bbox false alarms
            // for diagonal shapes.
            bool probe = pointInPolygon(polygonCentroid(zones_[i].shape), zones_[j].shape) ||
                         pointInPolygon(polygonCentroid(zones_[j].shape), zones_[i].shape);
            for (auto& p : zones_[i].shape) probe = probe || pointInPolygon(p, zones_[j].shape);
            for (auto& p : zones_[j].shape) probe = probe || pointInPolygon(p, zones_[i].shape);
            if (probe) out.emplace_back(zones_[i].id, zones_[j].id);
        }
    return out;
}
ledvideo::Frame MappingLayout::render(int width, int height,
    const std::map<std::string, ledvideo::Frame>& zoneFrames,
    ledvideo::Pixel background, std::vector<std::string>* missing) const {
    ledvideo::Frame out(width, height, background);
    if (!out.valid()) return out;
    std::vector<const MappingZone*> ordered;
    for (auto& z : zones_) if (z.enabled) ordered.push_back(&z);
    std::sort(ordered.begin(), ordered.end(),
              [](const MappingZone* a, const MappingZone* b) { return a->zOrder < b->zOrder; });
    for (auto* z : ordered) {
        auto it = zoneFrames.find(z->id);
        if (it == zoneFrames.end() || !it->second.valid()) {
            if (missing) missing->push_back(z->id);
            continue;
        }
        ledvideo::Frame src = it->second;
        if (!z->adjust.isIdentity()) src.applyColor(z->adjust);
        Bounds b = z->bounds();
        // Only scan the zone bbox (+feather spill), clamped to canvas.
        double pad = z->feather;
        int x0 = std::clamp(int(std::floor((b.x0 - pad) * width)), 0, width);
        int x1 = std::clamp(int(std::ceil((b.x1 + pad) * width)), 0, width);
        int y0 = std::clamp(int(std::floor((b.y0 - pad) * height)), 0, height);
        int y1 = std::clamp(int(std::ceil((b.y1 + pad) * height)), 0, height);
        if (z->invertMask) { x0 = 0; y0 = 0; x1 = width; y1 = height; }
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            Point2 pt{(x + 0.5) / width, (y + 0.5) / height};
            double mask = z->maskAt(pt);
            if (mask <= 0.001) continue;
            auto uv = z->uvAt(pt);
            if (!uv) continue;
            auto px = src.sampleUv(uv->x, uv->y, ledvideo::SampleMode::Bilinear);
            auto dst = out.at(x, y).value_or(background);
            out.set(x, y, ledvideo::Frame::blendPixel(dst, px, mask, z->blend));
        }
    }
    return out;
}
std::string MappingLayout::serialize() const {
    std::ostringstream o; o << "LUMEN-MEDIA2-LAYOUT 1\n";
    for (auto& z : zones_) {
        o << "zone|" << esc(z.id) << '|' << esc(z.name) << '|' << z.zOrder << '|'
          << (z.enabled ? 1 : 0) << '|' << (z.locked ? 1 : 0) << '|' << (z.invertMask ? 1 : 0)
          << '|' << z.opacity << '|' << z.feather << '|' << int(z.blend) << '|'
          << z.srcRect.u0 << ',' << z.srcRect.v0 << ',' << z.srcRect.u1 << ',' << z.srcRect.v1
          << '|' << z.edgeBlend.left << ',' << z.edgeBlend.right << ',' << z.edgeBlend.top
          << ',' << z.edgeBlend.bottom << ',' << z.edgeBlend.gamma
          << '|' << esc(z.contentId) << '|';
        bool first = true;
        for (auto& p : z.shape) { if (!first) o << ';'; first = false; o << p.x << ',' << p.y; }
        o << '|';
        if (z.quadWarp) {
            bool f = true;
            for (auto& p : z.quadWarp->c) { if (!f) o << ';'; f = false; o << p.x << ',' << p.y; }
        }
        o << '|' << (z.meshWarp ? esc(z.meshWarp->serialize()) : "") << '\n';
    }
    return o.str();
}
std::optional<MappingLayout> MappingLayout::deserialize(const std::string& s, std::string* error) {
    std::istringstream in(s); std::string line;
    if (!std::getline(in, line) || line.rfind("LUMEN-MEDIA2-LAYOUT", 0) != 0) {
        if (error) *error = "bad layout header";
        return std::nullopt;
    }
    MappingLayout layout;
    auto parsePts = [](const std::string& v) {
        Polygon pts; std::istringstream ps(v); std::string tok;
        while (std::getline(ps, tok, ';')) {
            auto c = tok.find(',');
            if (c != std::string::npos) pts.push_back({toD(tok.substr(0, c)), toD(tok.substr(c + 1))});
        }
        return pts;
    };
    auto parseNums = [](const std::string& v) {
        std::vector<double> nums; std::istringstream ns(v); std::string tok;
        while (std::getline(ns, tok, ',')) nums.push_back(toD(tok));
        return nums;
    };
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto f = splitEscaped(line, '|');
        if (f.size() < 15 || f[0] != "zone") { if (error) *error = "bad zone line"; return std::nullopt; }
        MappingZone z;
        z.id = f[1]; z.name = f[2]; z.zOrder = int(toD(f[3]));
        z.enabled = f[4] == "1"; z.locked = f[5] == "1"; z.invertMask = f[6] == "1";
        z.opacity = toD(f[7], 1); z.feather = toD(f[8]);
        z.blend = ledvideo::BlendMode(std::clamp(int(toD(f[9])), 0, 3));
        auto src = parseNums(f[10]);
        if (src.size() == 4) z.srcRect = {src[0], src[1], src[2], src[3]};
        auto eb = parseNums(f[11]);
        if (eb.size() == 5) z.edgeBlend = {eb[0], eb[1], eb[2], eb[3], eb[4]};
        z.contentId = f[12];
        z.shape = parsePts(f[13]);
        if (!f[14].empty()) {
            auto pts = parsePts(f[14]);
            if (pts.size() == 4) z.quadWarp = Quad{{{pts[0], pts[1], pts[2], pts[3]}}};
        }
        if (f.size() > 15 && !f[15].empty()) z.meshWarp = WarpMesh::deserialize(f[15]);
        std::string err;
        if (!layout.addZone(z, &err)) { if (error) *error = err; return std::nullopt; }
    }
    return layout;
}

std::vector<std::string> presetLayoutNames() {
    return {"full", "split2h", "split2v", "grid4", "pip", "triptych"};
}
MappingLayout presetLayout(const std::string& name) {
    MappingLayout l;
    auto add = [&](const char* id, double x, double y, double w, double h, int z = 0) {
        MappingZone zone; zone.id = id; zone.name = id;
        zone.shape = rectPolygon(x, y, w, h);
        zone.quadWarp = Quad::rect(x, y, w, h);
        zone.zOrder = z;
        l.addZone(zone);
    };
    if (name == "split2h") { add("left", 0, 0, 0.5, 1); add("right", 0.5, 0, 0.5, 1); }
    else if (name == "split2v") { add("top", 0, 0, 1, 0.5); add("bottom", 0, 0.5, 1, 0.5); }
    else if (name == "grid4") {
        add("tl", 0, 0, 0.5, 0.5); add("tr", 0.5, 0, 0.5, 0.5);
        add("bl", 0, 0.5, 0.5, 0.5); add("br", 0.5, 0.5, 0.5, 0.5);
    } else if (name == "pip") { add("main", 0, 0, 1, 1, 0); add("pip", 0.68, 0.62, 0.3, 0.34, 1); }
    else if (name == "triptych") {
        add("left", 0, 0, 1.0 / 3, 1); add("center", 1.0 / 3, 0, 1.0 / 3, 1);
        add("right", 2.0 / 3, 0, 1.0 / 3, 1);
    } else add("main", 0, 0, 1, 1);
    return l;
}

} // namespace lumen::media2
