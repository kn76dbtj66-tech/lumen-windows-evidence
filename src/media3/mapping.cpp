// LUMEN media3 — mapping depth. See mapping.hpp.
#include "lumen/media3/mapping.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <functional>
#include <sstream>

namespace lumen::media3 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
// Solve A x = b (n x n) by Gaussian elimination with partial pivoting.
std::optional<std::vector<double>> solveLinear(std::vector<std::vector<double>> a,
                                               std::vector<double> b) {
    size_t n = b.size();
    for (size_t col = 0; col < n; ++col) {
        size_t pivot = col;
        for (size_t r = col + 1; r < n; ++r)
            if (std::abs(a[r][col]) > std::abs(a[pivot][col])) pivot = r;
        if (std::abs(a[pivot][col]) < 1e-12) return std::nullopt;
        std::swap(a[pivot], a[col]); std::swap(b[pivot], b[col]);
        for (size_t r = col + 1; r < n; ++r) {
            double f = a[r][col] / a[col][col];
            for (size_t c = col; c < n; ++c) a[r][c] -= f * a[col][c];
            b[r] -= f * b[col];
        }
    }
    std::vector<double> x(n, 0);
    for (size_t i = n; i-- > 0;) {
        double sum = b[i];
        for (size_t c = i + 1; c < n; ++c) sum -= a[i][c] * x[c];
        x[i] = sum / a[i][i];
    }
    return x;
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur += c; }
    out.push_back(cur);
    return out;
}
std::string num(double v) {
    char buf[40]; std::snprintf(buf, sizeof buf, "%.10g", v); return buf;
}
} // namespace

// ---- homography ------------------------------------------------------------------
Point2 Homography::apply(Point2 p) const {
    double w = m[6] * p.x + m[7] * p.y + m[8];
    if (std::abs(w) < 1e-15) return {1e9, 1e9};
    return {(m[0] * p.x + m[1] * p.y + m[2]) / w,
            (m[3] * p.x + m[4] * p.y + m[5]) / w};
}
double Homography::determinant() const {
    return m[0] * (m[4] * m[8] - m[5] * m[7]) -
           m[1] * (m[3] * m[8] - m[5] * m[6]) +
           m[2] * (m[3] * m[7] - m[4] * m[6]);
}
std::optional<Homography> Homography::inverse() const {
    double det = determinant();
    if (std::abs(det) < 1e-15) return std::nullopt;
    Homography inv;
    inv.m = {(m[4] * m[8] - m[5] * m[7]) / det,
             (m[2] * m[7] - m[1] * m[8]) / det,
             (m[1] * m[5] - m[2] * m[4]) / det,
             (m[5] * m[6] - m[3] * m[8]) / det,
             (m[0] * m[8] - m[2] * m[6]) / det,
             (m[2] * m[3] - m[0] * m[5]) / det,
             (m[3] * m[7] - m[4] * m[6]) / det,
             (m[1] * m[6] - m[0] * m[7]) / det,
             (m[0] * m[4] - m[1] * m[3]) / det};
    return inv;
}
bool Homography::isIdentity(double eps) const {
    Homography id;
    if (std::abs(m[8]) < 1e-15) return false;
    for (int i = 0; i < 9; ++i)
        if (std::abs(m[size_t(i)] / m[8] - id.m[size_t(i)]) > eps) return false;
    return true;
}
Homography Homography::operator*(const Homography& o) const {
    Homography r;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col) {
            double sum = 0;
            for (int k = 0; k < 3; ++k)
                sum += m[size_t(row * 3 + k)] * o.m[size_t(k * 3 + col)];
            r.m[size_t(row * 3 + col)] = sum;
        }
    return r;
}
std::optional<Homography> Homography::estimate(const std::vector<Point2>& src,
                                               const std::vector<Point2>& dst) {
    if (src.size() != dst.size() || src.size() < 4) return std::nullopt;
    // DLT rows for unknowns h0..h7 with h8 = 1; normal equations when > 4 pts.
    std::vector<std::vector<double>> rows;
    std::vector<double> rhs;
    for (size_t i = 0; i < src.size(); ++i) {
        double x = src[i].x, y = src[i].y, X = dst[i].x, Y = dst[i].y;
        rows.push_back({x, y, 1, 0, 0, 0, -X * x, -X * y}); rhs.push_back(X);
        rows.push_back({0, 0, 0, x, y, 1, -Y * x, -Y * y}); rhs.push_back(Y);
    }
    std::vector<std::vector<double>> ata(8, std::vector<double>(8, 0));
    std::vector<double> atb(8, 0);
    for (size_t r = 0; r < rows.size(); ++r)
        for (int i = 0; i < 8; ++i) {
            atb[size_t(i)] += rows[r][size_t(i)] * rhs[r];
            for (int j = 0; j < 8; ++j)
                ata[size_t(i)][size_t(j)] += rows[r][size_t(i)] * rows[r][size_t(j)];
        }
    auto sol = solveLinear(ata, atb);
    if (!sol) return std::nullopt;
    Homography h;
    for (int i = 0; i < 8; ++i) h.m[size_t(i)] = (*sol)[size_t(i)];
    h.m[8] = 1;
    return h;
}
std::optional<Homography> Homography::fromCorrespondences(
    const std::array<Point2, 4>& src, const std::array<Point2, 4>& dst) {
    return estimate({src.begin(), src.end()}, {dst.begin(), dst.end()});
}
std::optional<Homography> Homography::fromQuadToQuad(const Quad& src, const Quad& dst) {
    return fromCorrespondences(src.c, dst.c);
}
double Homography::reprojectionError(const std::vector<Point2>& src,
                                     const std::vector<Point2>& dst) const {
    if (src.empty() || src.size() != dst.size()) return 1e9;
    double sum = 0;
    for (size_t i = 0; i < src.size(); ++i)
        sum += media2::distance(apply(src[i]), dst[i]);
    return sum / src.size();
}
std::string Homography::serialize() const {
    std::string out;
    for (int i = 0; i < 9; ++i) { if (i) out += ","; out += num(m[size_t(i)]); }
    return out;
}
std::optional<Homography> Homography::deserialize(const std::string& s) {
    auto f = split(s, ',');
    if (f.size() != 9) return std::nullopt;
    Homography h;
    try { for (int i = 0; i < 9; ++i) h.m[size_t(i)] = std::stod(f[size_t(i)]); }
    catch (...) { return std::nullopt; }
    return h;
}
ledvideo::Frame warpFrame(const ledvideo::Frame& src, const Homography& srcToDst,
                          int outW, int outH, ledvideo::Pixel background) {
    if (!src.valid() || outW <= 0 || outH <= 0) return {};
    auto inv = srcToDst.inverse();
    if (!inv) return {};
    ledvideo::Frame out(outW, outH, background);
    for (int y = 0; y < outH; ++y)
        for (int x = 0; x < outW; ++x) {
            Point2 sp = inv->apply({(x + 0.5) / outW, (y + 0.5) / outH});
            if (sp.x < 0 || sp.x > 1 || sp.y < 0 || sp.y > 1) continue;
            out.set(x, y, src.sampleUv(sp.x, sp.y));
        }
    out.sourceId = src.sourceId;
    return out;
}

// ---- Bezier patch ---------------------------------------------------------------------
BezierPatch::BezierPatch() { resetIdentity(); }
void BezierPatch::resetIdentity() {
    for (int cy = 0; cy < 4; ++cy)
        for (int cx = 0; cx < 4; ++cx)
            pts_[size_t(cy * 4 + cx)] = {cx / 3.0, cy / 3.0};
}
Point2 BezierPatch::control(int cx, int cy) const {
    cx = std::clamp(cx, 0, 3); cy = std::clamp(cy, 0, 3);
    return pts_[size_t(cy * 4 + cx)];
}
bool BezierPatch::setControl(int cx, int cy, Point2 p) {
    if (cx < 0 || cx > 3 || cy < 0 || cy > 3) return false;
    pts_[size_t(cy * 4 + cx)] = p;
    return true;
}
namespace {
std::array<double, 4> bernstein(double t) {
    double s = 1 - t;
    return {s * s * s, 3 * s * s * t, 3 * s * t * t, t * t * t};
}
} // namespace
Point2 BezierPatch::forward(double u, double v) const {
    auto bu = bernstein(clamp01(u)), bv = bernstein(clamp01(v));
    Point2 out{0, 0};
    for (int cy = 0; cy < 4; ++cy)
        for (int cx = 0; cx < 4; ++cx) {
            double w = bu[size_t(cx)] * bv[size_t(cy)];
            out.x += pts_[size_t(cy * 4 + cx)].x * w;
            out.y += pts_[size_t(cy * 4 + cx)].y * w;
        }
    return out;
}
std::optional<Point2> BezierPatch::inverse(Point2 pt) const {
    // Coarse grid seed, then Gauss-Newton refinement.
    double bestU = 0.5, bestV = 0.5, bestD = 1e18;
    for (int j = 0; j <= 16; ++j)
        for (int i = 0; i <= 16; ++i) {
            double d = media2::distance(forward(i / 16.0, j / 16.0), pt);
            if (d < bestD) { bestD = d; bestU = i / 16.0; bestV = j / 16.0; }
        }
    double u = bestU, v = bestV;
    const double eps = 1e-4;
    for (int iter = 0; iter < 40; ++iter) {
        Point2 p = forward(u, v);
        double ex = pt.x - p.x, ey = pt.y - p.y;
        if (std::hypot(ex, ey) < 1e-9) break;
        Point2 pu = forward(std::min(1.0, u + eps), v);
        Point2 pv = forward(u, std::min(1.0, v + eps));
        double dux = (pu.x - p.x) / eps, duy = (pu.y - p.y) / eps;
        double dvx = (pv.x - p.x) / eps, dvy = (pv.y - p.y) / eps;
        double det = dux * dvy - duy * dvx;
        if (std::abs(det) < 1e-12) break;
        u += (ex * dvy - ey * dvx) / det;
        v += (ey * dux - ex * duy) / det;
        u = std::clamp(u, -0.25, 1.25); v = std::clamp(v, -0.25, 1.25);
    }
    if (media2::distance(forward(clamp01(u), clamp01(v)), pt) > 0.02)
        return std::nullopt;
    return Point2{clamp01(u), clamp01(v)};
}
double BezierPatch::maxDisplacement() const {
    double best = 0;
    for (int cy = 0; cy < 4; ++cy)
        for (int cx = 0; cx < 4; ++cx)
            best = std::max(best, media2::distance(
                pts_[size_t(cy * 4 + cx)], {cx / 3.0, cy / 3.0}));
    return best;
}
std::string BezierPatch::serialize() const {
    std::string out;
    for (size_t i = 0; i < pts_.size(); ++i) {
        if (i) out += ";";
        out += num(pts_[i].x) + "," + num(pts_[i].y);
    }
    return out;
}
std::optional<BezierPatch> BezierPatch::deserialize(const std::string& s) {
    auto parts = split(s, ';');
    if (parts.size() != 16) return std::nullopt;
    BezierPatch patch;
    try {
        for (int i = 0; i < 16; ++i) {
            auto xy = split(parts[size_t(i)], ',');
            if (xy.size() != 2) return std::nullopt;
            patch.setControl(i % 4, i / 4, {std::stod(xy[0]), std::stod(xy[1])});
        }
    } catch (...) { return std::nullopt; }
    return patch;
}

// ---- masks --------------------------------------------------------------------------------
namespace {
double polygonSdf(Point2 pt, const Polygon& poly) {
    if (poly.size() < 3) return 1e9;
    double d = media2::distanceToPolygonEdge(pt, poly);
    return media2::pointInPolygon(pt, poly) ? -d : d;
}
Point2 rotatePt(Point2 p, double deg) {
    double a = deg * kPi / 180, c = std::cos(a), s = std::sin(a);
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}
} // namespace
MaskShape MaskShape::ellipse(Point2 c, double rx, double ry, double feather) {
    MaskShape s; s.kind = MaskKind::Ellipse; s.center = c;
    s.radiusX = rx; s.radiusY = ry; s.feather = feather; return s;
}
MaskShape MaskShape::roundedRect(Point2 c, double hx, double hy, double corner,
                                 double feather) {
    MaskShape s; s.kind = MaskKind::RoundedRect; s.center = c;
    s.radiusX = hx; s.radiusY = hy; s.cornerRadius = corner; s.feather = feather;
    return s;
}
MaskShape MaskShape::fromPolygon(Polygon p, double feather) {
    MaskShape s; s.kind = MaskKind::PolygonShape; s.polygon = std::move(p);
    s.feather = feather; return s;
}
double MaskShape::signedDistance(Point2 pt) const {
    double d = 1e9;
    Point2 local = rotatePt({pt.x - center.x, pt.y - center.y}, -rotationDeg);
    switch (kind) {
    case MaskKind::PolygonShape: d = polygonSdf(pt, polygon); break;
    case MaskKind::Ellipse: {
        double rx = std::max(1e-6, radiusX), ry = std::max(1e-6, radiusY);
        double k = std::hypot(local.x / rx, local.y / ry);
        d = (k - 1) * std::min(rx, ry); // scaled approximation
        break;
    }
    case MaskKind::RectShape:
        d = std::max(std::abs(local.x) - radiusX, std::abs(local.y) - radiusY);
        if (d < 0) d = -std::min(radiusX - std::abs(local.x),
                                 radiusY - std::abs(local.y));
        break;
    case MaskKind::RoundedRect: {
        double cr = std::clamp(cornerRadius, 0.0, std::min(radiusX, radiusY));
        double qx = std::abs(local.x) - (radiusX - cr);
        double qy = std::abs(local.y) - (radiusY - cr);
        d = std::hypot(std::max(qx, 0.0), std::max(qy, 0.0)) +
            std::min(std::max(qx, qy), 0.0) - cr;
        break;
    }
    }
    for (auto& hole : holes) d = std::max(d, -polygonSdf(pt, hole));
    return d;
}
double MaskShape::alphaAt(Point2 pt) const {
    double d = signedDistance(pt);
    double a = feather > 1e-9 ? clamp01(0.5 - d / feather) : (d <= 0 ? 1 : 0);
    return invert ? 1 - a : a;
}
Bounds MaskShape::bounds() const {
    if (kind == MaskKind::PolygonShape) return media2::polygonBounds(polygon);
    double r = std::hypot(radiusX, radiusY);
    return {center.x - r, center.y - r, center.x + r, center.y + r, true};
}
std::vector<std::string> MaskShape::validate() const {
    std::vector<std::string> errors;
    if (kind == MaskKind::PolygonShape) {
        if (polygon.size() < 3) errors.push_back("polygon mask needs >= 3 points");
        else if (media2::polygonSelfIntersects(polygon))
            errors.push_back("polygon mask self-intersects");
    } else if (radiusX <= 0 || radiusY <= 0) {
        errors.push_back("mask radii must be positive");
    }
    if (feather < 0) errors.push_back("negative feather");
    for (auto& hole : holes)
        if (hole.size() < 3) errors.push_back("hole needs >= 3 points");
    return errors;
}

double MaskStack::alphaAt(Point2 pt) const {
    if (layers_.empty()) return 1;
    double a = 0;
    bool first = true;
    for (auto& layer : layers_) {
        double s = layer.shape.alphaAt(pt) * clamp01(layer.opacity);
        if (first) { a = s; first = false; continue; }
        switch (layer.op) {
        case MaskOp::Union: a = std::max(a, s); break;
        case MaskOp::Intersect: a = std::min(a, s); break;
        case MaskOp::Subtract: a = a * (1 - s); break;
        case MaskOp::Xor: a = std::abs(a - s); break;
        }
    }
    return clamp01(a);
}
double MaskStack::coverage(int samplesPerAxis) const {
    if (samplesPerAxis < 1) return 0;
    double sum = 0;
    for (int j = 0; j < samplesPerAxis; ++j)
        for (int i = 0; i < samplesPerAxis; ++i)
            sum += alphaAt({(i + 0.5) / samplesPerAxis, (j + 0.5) / samplesPerAxis});
    return sum / (double(samplesPerAxis) * samplesPerAxis);
}
ledvideo::Frame MaskStack::rasterize(int width, int height) const {
    if (width <= 0 || height <= 0) return {};
    ledvideo::Frame frame(width, height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            auto v = std::uint8_t(std::lround(
                alphaAt({(x + 0.5) / width, (y + 0.5) / height}) * 255));
            frame.set(x, y, {v, v, v, v});
        }
    return frame;
}
ledvideo::Frame MaskStack::applyTo(const ledvideo::Frame& frame) const {
    if (!frame.valid()) return {};
    ledvideo::Frame out = frame;
    for (int y = 0; y < frame.height(); ++y)
        for (int x = 0; x < frame.width(); ++x) {
            auto p = out.at(x, y).value_or(ledvideo::Pixel{});
            double a = alphaAt({(x + 0.5) / frame.width(),
                                (y + 0.5) / frame.height()});
            p.a = std::uint8_t(std::lround(p.a * a));
            out.set(x, y, p);
        }
    return out;
}
std::string MaskStack::serialize() const {
    std::string out = "lumen-media3-mask v1\n";
    for (auto& layer : layers_) {
        const auto& s = layer.shape;
        out += std::to_string(int(layer.op)) + "|" + num(layer.opacity) + "|" +
               std::to_string(int(s.kind)) + "|" + num(s.center.x) + "," +
               num(s.center.y) + "|" + num(s.radiusX) + "|" + num(s.radiusY) +
               "|" + num(s.cornerRadius) + "|" + num(s.rotationDeg) + "|" +
               num(s.feather) + "|" + (s.invert ? "1" : "0") + "|";
        for (size_t i = 0; i < s.polygon.size(); ++i) {
            if (i) out += ";";
            out += num(s.polygon[i].x) + "," + num(s.polygon[i].y);
        }
        out += "|";
        for (size_t hi = 0; hi < s.holes.size(); ++hi) {
            if (hi) out += ":";
            for (size_t i = 0; i < s.holes[hi].size(); ++i) {
                if (i) out += ";";
                out += num(s.holes[hi][i].x) + "," + num(s.holes[hi][i].y);
            }
        }
        out += "\n";
    }
    return out;
}
bool MaskStack::deserialize(const std::string& s, std::string* error) {
    auto lines = split(s, '\n');
    if (lines.empty() || lines[0] != "lumen-media3-mask v1") {
        { if (error) *error = "bad mask header"; return false; }
    }
    auto parsePoly = [](const std::string& text, Polygon& poly) {
        poly.clear();
        if (text.empty()) return true;
        for (auto& pt : split(text, ';')) {
            auto xy = split(pt, ',');
            if (xy.size() != 2) return false;
            try { poly.push_back({std::stod(xy[0]), std::stod(xy[1])}); }
            catch (...) { return false; }
        }
        return true;
    };
    std::vector<MaskLayer> fresh;
    for (size_t i = 1; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        auto f = split(lines[i], '|');
        if (f.size() != 12) { if (error) *error = "bad mask line"; return false; }
        MaskLayer layer;
        try {
            const int op = std::stoi(f[0]);
            const int kind = std::stoi(f[2]);
            auto c = split(f[3], ',');
            if (op < 0 || op > 3 || kind < 0 || kind > 3 || c.size() != 2)
                throw std::invalid_argument("mask enum/centre out of range");
            layer.op = MaskOp(op);
            layer.opacity = std::stod(f[1]);
            layer.shape.kind = MaskKind(kind);
            layer.shape.center = {std::stod(c[0]), std::stod(c[1])};
            layer.shape.radiusX = std::stod(f[4]);
            layer.shape.radiusY = std::stod(f[5]);
            layer.shape.cornerRadius = std::stod(f[6]);
            layer.shape.rotationDeg = std::stod(f[7]);
            layer.shape.feather = std::stod(f[8]);
            layer.shape.invert = f[9] == "1";
        } catch (...) { if (error) *error = "bad mask numbers"; return false; }
        if (!parsePoly(f[10], layer.shape.polygon)) {
            { if (error) *error = "bad mask polygon"; return false; }
        }
        if (!f[11].empty())
            for (auto& holeText : split(f[11], ':')) {
                Polygon hole;
                if (!parsePoly(holeText, hole)) {
                    { if (error) *error = "bad mask hole"; return false; }
                }
                layer.shape.holes.push_back(std::move(hole));
            }
        fresh.push_back(std::move(layer));
    }
    layers_ = std::move(fresh);
    return true;
}

namespace {
ledvideo::Frame alphaMorph(const ledvideo::Frame& frame, int radius, bool dilate) {
    if (!frame.valid() || radius <= 0) return frame;
    radius = std::min(radius, 16);
    ledvideo::Frame out = frame;
    for (int y = 0; y < frame.height(); ++y)
        for (int x = 0; x < frame.width(); ++x) {
            std::uint8_t best = dilate ? 0 : 255;
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) {
                    int sx = std::clamp(x + dx, 0, frame.width() - 1);
                    int sy = std::clamp(y + dy, 0, frame.height() - 1);
                    auto a = frame.at(sx, sy)->a;
                    best = dilate ? std::max(best, a) : std::min(best, a);
                }
            auto p = out.at(x, y).value_or(ledvideo::Pixel{});
            p.a = best;
            out.set(x, y, p);
        }
    return out;
}
} // namespace
ledvideo::Frame dilateAlpha(const ledvideo::Frame& frame, int radius) {
    return alphaMorph(frame, radius, true);
}
ledvideo::Frame erodeAlpha(const ledvideo::Frame& frame, int radius) {
    return alphaMorph(frame, radius, false);
}
ledvideo::Frame blurAlpha(const ledvideo::Frame& frame, int radius) {
    if (!frame.valid() || radius <= 0) return frame;
    radius = std::min(radius, 16);
    ledvideo::Frame out = frame;
    for (int y = 0; y < frame.height(); ++y)
        for (int x = 0; x < frame.width(); ++x) {
            double sum = 0; int n = 0;
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) {
                    int sx = std::clamp(x + dx, 0, frame.width() - 1);
                    int sy = std::clamp(y + dy, 0, frame.height() - 1);
                    sum += frame.at(sx, sy)->a; ++n;
                }
            auto p = out.at(x, y).value_or(ledvideo::Pixel{});
            p.a = std::uint8_t(std::lround(sum / n));
            out.set(x, y, p);
        }
    return out;
}
ledvideo::Frame thresholdAlpha(const ledvideo::Frame& frame, double level01) {
    if (!frame.valid()) return {};
    ledvideo::Frame out = frame;
    auto level = std::uint8_t(std::lround(clamp01(level01) * 255));
    for (auto& p : out.pixels()) p.a = p.a >= level ? 255 : 0;
    return out;
}

// ---- calibration patterns ---------------------------------------------------------------------
std::string toString(PatternKind k) {
    switch (k) {
    case PatternKind::Checker: return "checker";
    case PatternKind::Grid: return "grid";
    case PatternKind::Circles: return "circles";
    case PatternKind::CornerMarks: return "corners";
    case PatternKind::ColorBars: return "colorbars";
    case PatternKind::Crosshatch: return "crosshatch";
    case PatternKind::GrayRamp: return "grayramp";
    case PatternKind::PanelIds: return "panel-ids";
    }
    return "checker";
}
std::vector<PatternKind> allPatterns() {
    return {PatternKind::Checker, PatternKind::Grid, PatternKind::Circles,
            PatternKind::CornerMarks, PatternKind::ColorBars,
            PatternKind::Crosshatch, PatternKind::GrayRamp, PatternKind::PanelIds};
}
ledvideo::Frame renderPattern(PatternKind kind, int width, int height,
                              int cols, int rows,
                              ledvideo::Pixel fg, ledvideo::Pixel bg) {
    if (width <= 0 || height <= 0 || cols < 1 || rows < 1) return {};
    ledvideo::Frame frame(width, height, bg);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            double u = (x + 0.5) / width, v = (y + 0.5) / height;
            ledvideo::Pixel p = bg;
            switch (kind) {
            case PatternKind::Checker:
                p = (int(u * cols) + int(v * rows)) % 2 ? fg : bg; break;
            case PatternKind::Grid: {
                double fx = std::abs(u * cols - std::round(u * cols));
                double fy = std::abs(v * rows - std::round(v * rows));
                bool line = fx < 0.04 || fy < 0.04 || x == 0 || y == 0 ||
                            x == width - 1 || y == height - 1;
                bool centre = std::abs(u - 0.5) < 0.004 || std::abs(v - 0.5) < 0.004;
                p = centre ? ledvideo::Pixel{34, 211, 238, 255} : line ? fg : bg;
                break;
            }
            case PatternKind::Circles: {
                double aspect = double(width) / height;
                double d = std::hypot((u - 0.5) * aspect, v - 0.5);
                double ring = std::abs(d * rows - std::round(d * rows));
                p = ring < 0.06 || d < 0.012 ? fg : bg;
                break;
            }
            case PatternKind::CornerMarks: {
                double m = 0.08, len = 0.18, th = 0.012;
                auto near = [&](double a, double b) { return std::abs(a - b) < th; };
                bool mark =
                    ((near(u, m) || near(u, 1 - m)) && (v < m + len || v > 1 - m - len)) ||
                    ((near(v, m) || near(v, 1 - m)) && (u < m + len || u > 1 - m - len)) ||
                    (std::abs(u - 0.5) < th && std::abs(v - 0.5) < len / 2) ||
                    (std::abs(v - 0.5) < th && std::abs(u - 0.5) < len / 2);
                p = mark ? fg : bg;
                break;
            }
            case PatternKind::ColorBars: {
                static const ledvideo::Pixel bars[] = {
                    {192, 192, 192, 255}, {192, 192, 0, 255}, {0, 192, 192, 255},
                    {0, 192, 0, 255}, {192, 0, 192, 255}, {192, 0, 0, 255},
                    {0, 0, 192, 255}, {16, 16, 16, 255}};
                if (v < 0.75) p = bars[std::min(7, int(u * 8))];
                else {
                    double ramp = u;
                    auto g = std::uint8_t(std::lround(ramp * 255));
                    p = {g, g, g, 255};
                }
                break;
            }
            case PatternKind::Crosshatch: {
                double d1 = std::abs(std::fmod((u + v) * cols, 1.0) - 0.5);
                double d2 = std::abs(std::fmod((u - v + 1) * cols, 1.0) - 0.5);
                p = d1 > 0.44 || d2 > 0.44 ? fg : bg;
                break;
            }
            case PatternKind::GrayRamp: {
                int step = std::min(cols - 1, int(u * cols));
                auto g = std::uint8_t(std::lround(
                    (cols == 1 ? u : double(step) / (cols - 1)) * 255));
                p = {g, g, g, 255};
                break;
            }
            case PatternKind::PanelIds: {
                int panel = std::min(rows - 1, int(v * rows)) * cols +
                            std::min(cols - 1, int(u * cols));
                double lu = u * cols - std::floor(u * cols);
                double lv = v * rows - std::floor(v * rows);
                bool border = lu < 0.03 || lu > 0.97 || lv < 0.03 || lv > 0.97;
                // 4x3 binary block code of (panel+1) in the panel centre.
                int bx = int((lu - 0.2) / 0.6 * 4), by = int((lv - 0.25) / 0.5 * 3);
                bool bit = false;
                if (bx >= 0 && bx < 4 && by >= 0 && by < 3)
                    bit = ((panel + 1) >> (by * 4 + bx)) & 1;
                bool inCode = lu > 0.2 && lu < 0.8 && lv > 0.25 && lv < 0.75;
                p = border ? fg : inCode ? (bit ? fg : ledvideo::Pixel{40, 40, 48, 255})
                                         : bg;
                break;
            }
            }
            frame.set(x, y, p);
        }
    frame.sourceId = "pattern:" + toString(kind);
    return frame;
}

// ---- projector / surface ---------------------------------------------------------------------------
double Surface::throwRatio() const { return widthM > 0 ? distanceM / widthM : 0; }
bool Surface::lensFits() const {
    double tr = throwRatio();
    return tr >= projector.throwRatioMin && tr <= projector.throwRatioMax;
}
double Surface::illuminanceLux() const {
    return areaM2() > 0 ? projector.lumens / areaM2() : 0;
}
double Surface::luminanceNits(double gain) const {
    return illuminanceLux() * gain / kPi;
}
double Surface::pixelPitchMm() const {
    return resW > 0 ? widthM * 1000 / resW : 0;
}
double Surface::aspectMismatch() const {
    double projAspect = projector.nativeH > 0
        ? double(projector.nativeW) / projector.nativeH : 0;
    return projAspect > 0 ? std::abs(aspect() - projAspect) / projAspect : 0;
}
std::vector<std::string> Surface::validate() const {
    std::vector<std::string> errors;
    if (widthM <= 0 || heightM <= 0) errors.push_back("surface size must be positive");
    if (resW <= 0 || resH <= 0) errors.push_back("surface resolution must be positive");
    if (distanceM <= 0) errors.push_back("projector distance must be positive");
    if (!lensFits())
        errors.push_back("throw ratio " + num(throwRatio()) + " outside lens range " +
                         num(projector.throwRatioMin) + "-" +
                         num(projector.throwRatioMax));
    if (aspectMismatch() > 0.02)
        errors.push_back("surface aspect differs from projector native aspect");
    if (illuminanceLux() < 50)
        errors.push_back("very dim: under 50 lux on surface");
    if (!canvasQuad.convex()) errors.push_back("canvas quad is not convex");
    return errors;
}
std::pair<double, double> throwDistanceRange(const ProjectorSpec& p, double widthM) {
    return {p.throwRatioMin * widthM, p.throwRatioMax * widthM};
}
double lumensForLux(double lux, double areaM2) { return lux * areaM2; }

double rectOverlapArea(ledvideo::RectF a, ledvideo::RectF b) {
    double w = std::min(a.u1, b.u1) - std::max(a.u0, b.u0);
    double h = std::min(a.v1, b.v1) - std::max(a.v0, b.v0);
    return w > 0 && h > 0 ? w * h : 0;
}
EdgeBlend autoEdgeBlend(ledvideo::RectF a, ledvideo::RectF b, double gamma) {
    EdgeBlend blend; blend.gamma = gamma;
    double aw = std::max(1e-9, a.u1 - a.u0), ah = std::max(1e-9, a.v1 - a.v0);
    double overlapW = std::min(a.u1, b.u1) - std::max(a.u0, b.u0);
    double overlapH = std::min(a.v1, b.v1) - std::max(a.v0, b.v0);
    if (overlapW <= 0 || overlapH <= 0) return blend;
    // Only feather the side facing the other rect's centre.
    double aCx = (a.u0 + a.u1) / 2, bCx = (b.u0 + b.u1) / 2;
    double aCy = (a.v0 + a.v1) / 2, bCy = (b.v0 + b.v1) / 2;
    if (overlapW < aw * 0.9) { // partial horizontal overlap: side blend
        if (bCx > aCx) blend.right = overlapW / aw;
        else blend.left = overlapW / aw;
    }
    if (overlapH < ah * 0.9) {
        if (bCy > aCy) blend.bottom = overlapH / ah;
        else blend.top = overlapH / ah;
    }
    return blend;
}

// ---- LED panels ---------------------------------------------------------------------------------------
int PanelGrid::rotationOf(int panelIndex) const {
    if (panelIndex < 0 || panelIndex >= int(rotationsDeg.size())) return 0;
    int r = ((rotationsDeg[size_t(panelIndex)] % 360) + 360) % 360;
    return (r / 90) * 90;
}
bool PanelGrid::valid() const {
    return cols >= 1 && rows >= 1 && panelW >= 1 && panelH >= 1 &&
           gapX >= 0 && gapY >= 0 && cols <= 256 && rows <= 256;
}
std::vector<int> wiringOrder(const PanelGrid& grid) {
    std::vector<int> order;
    for (int row = 0; row < grid.rows; ++row) {
        if (grid.serpentine && row % 2 == 1)
            for (int col = grid.cols - 1; col >= 0; --col)
                order.push_back(row * grid.cols + col);
        else
            for (int col = 0; col < grid.cols; ++col)
                order.push_back(row * grid.cols + col);
    }
    return order;
}
std::optional<std::pair<int, int>> ledSourcePixel(const PanelGrid& grid,
                                                  int panelIndex, int lx, int ly) {
    if (!grid.valid() || panelIndex < 0 || panelIndex >= grid.panelCount())
        return std::nullopt;
    int rot = grid.rotationOf(panelIndex);
    int dispW = (rot == 90 || rot == 270) ? grid.panelH : grid.panelW;
    int dispH = (rot == 90 || rot == 270) ? grid.panelW : grid.panelH;
    if (lx < 0 || lx >= dispW || ly < 0 || ly >= dispH) return std::nullopt;
    // Undo rotation: display coords -> source panel coords.
    int sx = lx, sy = ly;
    if (rot == 90) { sx = ly; sy = grid.panelH - 1 - lx; }
    else if (rot == 180) { sx = grid.panelW - 1 - lx; sy = grid.panelH - 1 - ly; }
    else if (rot == 270) { sx = grid.panelW - 1 - ly; sy = lx; }
    int col = panelIndex % grid.cols, row = panelIndex / grid.cols;
    return std::pair{col * (grid.panelW + grid.gapX) + sx,
                     row * (grid.panelH + grid.gapY) + sy};
}
std::vector<ledvideo::Frame> sliceToPanels(const ledvideo::Frame& src,
                                           const PanelGrid& grid) {
    if (!src.valid() || !grid.valid()) return {};
    ledvideo::Frame scaled = (src.width() == grid.totalW() &&
                              src.height() == grid.totalH())
        ? src : src.scaled(grid.totalW(), grid.totalH());
    std::vector<ledvideo::Frame> panels;
    for (int panel = 0; panel < grid.panelCount(); ++panel) {
        int rot = grid.rotationOf(panel);
        int dispW = (rot == 90 || rot == 270) ? grid.panelH : grid.panelW;
        int dispH = (rot == 90 || rot == 270) ? grid.panelW : grid.panelH;
        ledvideo::Frame frame(dispW, dispH);
        for (int ly = 0; ly < dispH; ++ly)
            for (int lx = 0; lx < dispW; ++lx) {
                auto sp = ledSourcePixel(grid, panel, lx, ly);
                if (sp) frame.set(lx, ly,
                    scaled.at(sp->first, sp->second).value_or(ledvideo::Pixel{}));
            }
        frame.sourceId = "panel:" + std::to_string(panel);
        panels.push_back(std::move(frame));
    }
    return panels;
}
ledvideo::Frame assemblePanels(const std::vector<ledvideo::Frame>& panels,
                               const PanelGrid& grid, ledvideo::Pixel background) {
    if (!grid.valid() || int(panels.size()) != grid.panelCount()) return {};
    ledvideo::Frame out(grid.totalW(), grid.totalH(), background);
    for (int panel = 0; panel < grid.panelCount(); ++panel) {
        const auto& frame = panels[size_t(panel)];
        if (!frame.valid()) continue;
        for (int ly = 0; ly < frame.height(); ++ly)
            for (int lx = 0; lx < frame.width(); ++lx) {
                auto sp = ledSourcePixel(grid, panel, lx, ly);
                if (sp) out.set(sp->first, sp->second,
                                frame.at(lx, ly).value_or(background));
            }
    }
    return out;
}
std::string exportPixelMap(const PanelGrid& grid) {
    std::ostringstream o;
    o << "# lumen pixel map v1 cols=" << grid.cols << " rows=" << grid.rows
      << " panel=" << grid.panelW << "x" << grid.panelH
      << " gap=" << grid.gapX << "," << grid.gapY
      << " serpentine=" << (grid.serpentine ? 1 : 0) << "\n"
      << "wire,panel,lx,ly,srcX,srcY\n";
    auto order = wiringOrder(grid);
    for (size_t wire = 0; wire < order.size(); ++wire) {
        int panel = order[wire];
        int rot = grid.rotationOf(panel);
        int dispW = (rot == 90 || rot == 270) ? grid.panelH : grid.panelW;
        int dispH = (rot == 90 || rot == 270) ? grid.panelW : grid.panelH;
        for (int ly = 0; ly < dispH; ++ly)
            for (int lx = 0; lx < dispW; ++lx) {
                auto sp = ledSourcePixel(grid, panel, lx, ly);
                if (sp) o << wire << ',' << panel << ',' << lx << ',' << ly
                          << ',' << sp->first << ',' << sp->second << "\n";
            }
    }
    return o.str();
}

// ---- diagnostics -----------------------------------------------------------------------------------------
namespace {
DistortionStats distortionFromJacobian(
    const std::function<std::array<double, 4>(double, double)>& jac,
    int samples) {
    DistortionStats stats;
    stats.minAreaScale = 1e18; stats.maxAreaScale = 0;
    double sum = 0; int n = 0;
    for (int j = 0; j < samples; ++j)
        for (int i = 0; i < samples; ++i) {
            double u = (i + 0.5) / samples, v = (j + 0.5) / samples;
            auto [a, b, c, d] = jac(u, v); // dx/du dx/dv dy/du dy/dv
            double det = a * d - b * c;
            if (det < 0) stats.flips = true;
            double area = std::abs(det);
            stats.minAreaScale = std::min(stats.minAreaScale, area);
            stats.maxAreaScale = std::max(stats.maxAreaScale, area);
            sum += area; ++n;
            // Singular values of [[a,b],[c,d]] via J^T J eigenvalues.
            double e = a * a + c * c, f = a * b + c * d, g = b * b + d * d;
            double tr = e + g, disc = std::sqrt(std::max(0.0,
                (e - g) * (e - g) / 4 + f * f));
            double l1 = tr / 2 + disc, l2 = std::max(1e-18, tr / 2 - disc);
            stats.maxAnisotropy = std::max(stats.maxAnisotropy, std::sqrt(l1 / l2));
        }
    stats.meanAreaScale = n ? sum / n : 1;
    if (stats.minAreaScale > 1e17) stats.minAreaScale = 1;
    return stats;
}
} // namespace
DistortionStats distortionOf(const Homography& h, int samplesPerAxis) {
    const double eps = 1e-4;
    return distortionFromJacobian([&](double u, double v) {
        Point2 p = h.apply({u, v});
        Point2 pu = h.apply({u + eps, v});
        Point2 pv = h.apply({u, v + eps});
        return std::array{(pu.x - p.x) / eps, (pv.x - p.x) / eps,
                          (pu.y - p.y) / eps, (pv.y - p.y) / eps};
    }, std::max(2, samplesPerAxis));
}
DistortionStats distortionOf(const Quad& quad, int samplesPerAxis) {
    const double eps = 1e-4;
    return distortionFromJacobian([&](double u, double v) {
        Point2 p = quad.forward(u, v);
        Point2 pu = quad.forward(std::min(1.0, u + eps), v);
        Point2 pv = quad.forward(u, std::min(1.0, v + eps));
        return std::array{(pu.x - p.x) / eps, (pv.x - p.x) / eps,
                          (pu.y - p.y) / eps, (pv.y - p.y) / eps};
    }, std::max(2, samplesPerAxis));
}
double seamVisibility(double overlapWidth01, double gammaA, double gammaB,
                      double brightnessMismatch01) {
    double overlapScore = 1 - clamp01(overlapWidth01 / 0.25); // >=25% = invisible-ish
    double gammaScore = clamp01(std::abs(gammaA - gammaB) / 1.0);
    return clamp01(0.55 * overlapScore + 0.25 * gammaScore +
                   0.35 * clamp01(brightnessMismatch01));
}
Quad nudgeCorner(Quad q, int corner, double dx, double dy, double snapStep) {
    if (corner < 0 || corner > 3) return q;
    q.c[size_t(corner)].x += dx;
    q.c[size_t(corner)].y += dy;
    if (snapStep > 0) {
        q.c[size_t(corner)].x = std::round(q.c[size_t(corner)].x / snapStep) * snapStep;
        q.c[size_t(corner)].y = std::round(q.c[size_t(corner)].y / snapStep) * snapStep;
    }
    return q;
}

void SnapshotHistory::push(std::string label, std::string state) {
    if (index_ + 1 < int(entries_.size()))
        entries_.erase(entries_.begin() + index_ + 1, entries_.end());
    if (!entries_.empty() && entries_.back().second == state) {
        entries_.back().first = std::move(label);
        return;
    }
    entries_.push_back({std::move(label), std::move(state)});
    index_ = int(entries_.size()) - 1;
    trim();
}
void SnapshotHistory::trim() {
    while (entries_.size() > capacity_ && entries_.size() > 1) {
        entries_.erase(entries_.begin());
        --index_;
    }
    if (index_ < 0 && !entries_.empty()) index_ = 0;
}
std::optional<std::string> SnapshotHistory::undo() {
    if (!canUndo()) return std::nullopt;
    return entries_[size_t(--index_)].second;
}
std::optional<std::string> SnapshotHistory::redo() {
    if (!canRedo()) return std::nullopt;
    return entries_[size_t(++index_)].second;
}
std::optional<std::string> SnapshotHistory::current() const {
    if (index_ < 0 || index_ >= int(entries_.size())) return std::nullopt;
    return entries_[size_t(index_)].second;
}
std::string SnapshotHistory::currentLabel() const {
    if (index_ < 0 || index_ >= int(entries_.size())) return "";
    return entries_[size_t(index_)].first;
}

} // namespace lumen::media3
