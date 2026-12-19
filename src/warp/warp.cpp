// LUMEN warp implementation (S20.04) — see warp.hpp. Demo/virtual only.
#include "lumen/warp/warp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <utility>

namespace lumen::warp {
namespace {

constexpr double kEps = 1e-9;
bool finite(double v) { return std::isfinite(v); }
bool finite(Vec2 p) { return finite(p.x) && finite(p.y); }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
double dist(Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

bool fail(std::string* e, const char* msg) {
    if (e) *e = msg;
    return false;
}

double segDist(Vec2 p, Vec2 a, Vec2 b) {
    Vec2 ab = b - a;
    double len2 = ab.x * ab.x + ab.y * ab.y;
    double t = len2 > 0 ? std::clamp(((p - a).x * ab.x + (p - a).y * ab.y) / len2, 0.0, 1.0) : 0.0;
    return dist(p, a + ab * t);
}

bool segmentsCross(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    double d1 = cross(d - c, a - c), d2 = cross(d - c, b - c);
    double d3 = cross(b - a, c - a), d4 = cross(b - a, d - a);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}

std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.10g", v);
    return buf;
}
std::string esc(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out;
}

// Minimal JSON value + parser (objects/arrays/strings/numbers/bools/null)
// for atomic, validated persistence. No external dependency.
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Json> arr;
    std::map<std::string, Json> obj;
    const Json* find(const char* key) const {
        if (type != Obj) return nullptr;
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
    double numOr(double dflt) const { return type == Num ? number : dflt; }
    bool boolOr(bool dflt) const { return type == Bool ? boolean : dflt; }
};

struct JsonParser {
    const char* p;
    explicit JsonParser(const std::string& s) : p(s.c_str()) {}
    void ws() { while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') ++p; }
    bool parse(Json& out) {
        ws();
        if (!value(out)) return false;
        ws();
        return *p == '\0';
    }
    bool value(Json& out) {
        ws();
        if (*p == '{') {
            ++p; out.type = Json::Obj; ws();
            if (*p == '}') { ++p; return true; }
            while (true) {
                Json key;
                if (!value(key) || key.type != Json::Str) return false;
                ws(); if (*p != ':') return false; ++p;
                Json v; if (!value(v)) return false;
                out.obj[key.str] = std::move(v);
                ws();
                if (*p == ',') { ++p; continue; }
                if (*p == '}') { ++p; return true; }
                return false;
            }
        }
        if (*p == '[') {
            ++p; out.type = Json::Arr; ws();
            if (*p == ']') { ++p; return true; }
            while (true) {
                Json v; if (!value(v)) return false;
                out.arr.push_back(std::move(v));
                ws();
                if (*p == ',') { ++p; continue; }
                if (*p == ']') { ++p; return true; }
                return false;
            }
        }
        if (*p == '"') {
            ++p; out.type = Json::Str;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) ++p;
                out.str += *p++;
            }
            if (*p != '"') return false;
            ++p; return true;
        }
        if (std::strncmp(p, "true", 4) == 0) { p += 4; out.type = Json::Bool; out.boolean = true; return true; }
        if (std::strncmp(p, "false", 5) == 0) { p += 5; out.type = Json::Bool; return true; }
        if (std::strncmp(p, "null", 4) == 0) { p += 4; out.type = Json::Null; return true; }
        char* end = nullptr;
        double v = std::strtod(p, &end);
        if (end == p || !std::isfinite(v)) return false;
        p = end; out.type = Json::Num; out.number = v;
        return true;
    }
};

bool jsonVec2(const Json& j, Vec2& out) {
    if (j.type != Json::Arr || j.arr.size() != 2) return false;
    if (j.arr[0].type != Json::Num || j.arr[1].type != Json::Num) return false;
    out = {j.arr[0].number, j.arr[1].number};
    return finite(out);
}

}  // namespace

const char* patternName(Pattern p) {
    switch (p) {
        case Pattern::Grid: return "grid";
        case Pattern::Crosshatch: return "crosshatch";
        case Pattern::White: return "white";
        case Pattern::Gradient: return "gradient";
        case Pattern::Checker: return "checker";
    }
    return "grid";
}
std::optional<Pattern> patternFromName(const std::string& name) {
    for (int i = 0; i < 5; ++i)
        if (name == patternName(static_cast<Pattern>(i)))
            return static_cast<Pattern>(i);
    return std::nullopt;
}

// ------------------------------------------------------------------ raster
Color Raster::at(int x, int y) const {
    if (width <= 0 || height <= 0) return {};
    x = std::clamp(x, 0, width - 1);
    y = std::clamp(y, 0, height - 1);
    return pixels[static_cast<size_t>(y) * width + x];
}
Color Raster::sampleBilinear(double u, double v) const {
    if (width <= 0 || height <= 0 || !finite(u) || !finite(v)) return {};
    double fx = clamp01(u) * (width - 1), fy = clamp01(v) * (height - 1);
    int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
    int x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
    double tx = fx - x0, ty = fy - y0;
    Color top = at(x0, y0) * (1 - tx) + at(x1, y0) * tx;
    Color bot = at(x0, y1) * (1 - tx) + at(x1, y1) * tx;
    return top * (1 - ty) + bot * ty;
}
std::uint32_t Raster::checksum() const {
    std::uint32_t h = 2166136261u;
    for (Color c : pixels)
        for (double v : {c.r, c.g, c.b}) {
            auto q = static_cast<std::uint32_t>(std::lround(clamp01(v) * 255.0));
            h = (h ^ q) * 16777619u;
        }
    return h;
}

Raster makePattern(Pattern p, int width, int height) {
    Raster r;
    r.width = std::max(1, width);
    r.height = std::max(1, height);
    r.pixels.resize(static_cast<size_t>(r.width) * r.height);
    for (int y = 0; y < r.height; ++y)
        for (int x = 0; x < r.width; ++x) {
            double u = r.width > 1 ? double(x) / (r.width - 1) : 0.0;
            double v = r.height > 1 ? double(y) / (r.height - 1) : 0.0;
            Color c;
            switch (p) {
                case Pattern::White: c = {1, 1, 1}; break;
                case Pattern::Gradient: c = {u, v, 1.0 - u * 0.5}; break;
                case Pattern::Checker: {
                    bool on = (int(u * 8) + int(v * 8)) % 2 == 0;
                    c = on ? Color{0.95, 0.95, 0.95} : Color{0.08, 0.08, 0.12};
                    break;
                }
                case Pattern::Grid:
                case Pattern::Crosshatch: {
                    int cells = p == Pattern::Grid ? 8 : 16;
                    double gu = std::abs(u * cells - std::round(u * cells));
                    double gv = std::abs(v * cells - std::round(v * cells));
                    bool line = gu < 0.06 || gv < 0.06;
                    bool border = u < 0.012 || u > 0.988 || v < 0.012 || v > 0.988;
                    bool centre = std::abs(u - 0.5) < 0.008 || std::abs(v - 0.5) < 0.008;
                    if (border) c = {1.0, 0.25, 0.45};
                    else if (centre) c = {0.13, 0.83, 0.93};
                    else if (line) c = {0.92, 0.94, 1.0};
                    else c = {0.10 + 0.25 * u, 0.12 + 0.20 * v, 0.38};
                    // Corner markers make orientation/warp legible.
                    if (u < 0.09 && v < 0.09) c = {1.0, 0.2, 0.2};
                    if (u > 0.91 && v < 0.09) c = {0.2, 1.0, 0.35};
                    if (u > 0.91 && v > 0.91) c = {0.25, 0.45, 1.0};
                    if (u < 0.09 && v > 0.91) c = {1.0, 0.85, 0.2};
                    break;
                }
            }
            r.pixels[static_cast<size_t>(y) * r.width + x] = c;
        }
    return r;
}

// -------------------------------------------------------------- homography
std::optional<Vec2> Homography::apply(Vec2 p) const {
    double w = m[6] * p.x + m[7] * p.y + m[8];
    if (!finite(p) || std::abs(w) < 1e-12) return std::nullopt;
    return Vec2{(m[0] * p.x + m[1] * p.y + m[2]) / w,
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

std::optional<Homography> solveHomography(const std::array<Vec2, 4>& src,
                                          const std::array<Vec2, 4>& dst,
                                          std::string* error) {
    // 8x8 DLT system for h0..h7 with h8 = 1.
    double a[8][9] = {};
    for (int i = 0; i < 4; ++i) {
        if (!finite(src[i]) || !finite(dst[i])) {
            if (error) *error = "non-finite correspondence";
            return std::nullopt;
        }
        double x = src[i].x, y = src[i].y, X = dst[i].x, Y = dst[i].y;
        double r0[9] = {x, y, 1, 0, 0, 0, -X * x, -X * y, X};
        double r1[9] = {0, 0, 0, x, y, 1, -Y * x, -Y * y, Y};
        std::memcpy(a[2 * i], r0, sizeof r0);
        std::memcpy(a[2 * i + 1], r1, sizeof r1);
    }
    for (int col = 0; col < 8; ++col) {
        int piv = col;
        for (int r = col + 1; r < 8; ++r)
            if (std::abs(a[r][col]) > std::abs(a[piv][col])) piv = r;
        if (std::abs(a[piv][col]) < 1e-12) {
            if (error) *error = "degenerate correspondences (singular homography)";
            return std::nullopt;
        }
        if (piv != col)
            for (int c = 0; c < 9; ++c) std::swap(a[piv][c], a[col][c]);
        for (int r = 0; r < 8; ++r) {
            if (r == col) continue;
            double f = a[r][col] / a[col][col];
            for (int c = col; c < 9; ++c) a[r][c] -= f * a[col][c];
        }
    }
    Homography h;
    for (int i = 0; i < 8; ++i) h.m[i] = a[i][8] / a[i][i];
    h.m[8] = 1.0;
    for (int i = 0; i < 4; ++i) {
        auto mapped = h.apply(src[i]);
        if (!mapped || dist(*mapped, dst[i]) > 1e-6) {
            if (error) *error = "homography solve did not converge";
            return std::nullopt;
        }
    }
    return h;
}

double quadArea(const std::array<Vec2, 4>& q) {
    double s = 0.0;
    for (int i = 0; i < 4; ++i) {
        Vec2 a = q[i], b = q[(i + 1) % 4];
        s += a.x * b.y - b.x * a.y;
    }
    return s / 2.0;
}
bool validateQuad(const std::array<Vec2, 4>& q, std::string* error) {
    for (Vec2 p : q)
        if (!finite(p)) return fail(error, "quad corner not finite");
    if (segmentsCross(q[0], q[1], q[2], q[3]) ||
        segmentsCross(q[1], q[2], q[3], q[0]))
        return fail(error, "quad is self-intersecting (bow-tie)");
    if (std::abs(quadArea(q)) < 1e-4)
        return fail(error, "quad area too small (degenerate)");
    int sign = 0;
    for (int i = 0; i < 4; ++i) {
        Vec2 e1 = q[(i + 1) % 4] - q[i];
        Vec2 e2 = q[(i + 2) % 4] - q[(i + 1) % 4];
        double cr = cross(e1, e2);
        if (std::abs(cr) < 1e-5)
            return fail(error, "quad corner triangle degenerate (collinear corners)");
        int s = cr > 0 ? 1 : -1;
        if (sign == 0) sign = s;
        else if (s != sign) return fail(error, "quad is concave (corner-pin needs convex)");
    }
    return true;
}

// -------------------------------------------------------------------- mesh
MeshWarp MeshWarp::identity(int cols, int rows) {
    MeshWarp m;
    m.cols = std::clamp(cols, 2, 16);
    m.rows = std::clamp(rows, 2, 16);
    m.points.resize(static_cast<size_t>(m.cols) * m.rows);
    for (int j = 0; j < m.rows; ++j)
        for (int i = 0; i < m.cols; ++i)
            m.points[static_cast<size_t>(j) * m.cols + i] = {
                double(i) / (m.cols - 1), double(j) / (m.rows - 1)};
    return m;
}
bool MeshWarp::valid(std::string* error) const {
    if (cols < 2 || cols > 16 || rows < 2 || rows > 16)
        return fail(error, "mesh grid size out of range (2..16)");
    if (points.size() != static_cast<size_t>(cols) * rows)
        return fail(error, "mesh point count mismatch");
    for (Vec2 p : points)
        if (!finite(p) || p.x < -0.5 || p.x > 1.5 || p.y < -0.5 || p.y > 1.5)
            return fail(error, "mesh point out of bounds");
    return true;
}
Vec2 MeshWarp::point(int col, int row) const {
    col = std::clamp(col, 0, cols - 1);
    row = std::clamp(row, 0, rows - 1);
    return points[static_cast<size_t>(row) * cols + col];
}
bool MeshWarp::setPoint(int col, int row, Vec2 p, std::string* error) {
    if (col < 0 || col >= cols || row < 0 || row >= rows)
        return fail(error, "mesh point index out of range");
    if (!finite(p) || p.x < -0.5 || p.x > 1.5 || p.y < -0.5 || p.y > 1.5)
        return fail(error, "mesh point out of bounds");
    points[static_cast<size_t>(row) * cols + col] = p;
    return true;
}
Vec2 MeshWarp::forwardMap(double u, double v) const {
    double fx = clamp01(u) * (cols - 1), fy = clamp01(v) * (rows - 1);
    int i = std::min(static_cast<int>(std::floor(fx)), cols - 2);
    int j = std::min(static_cast<int>(std::floor(fy)), rows - 2);
    double tx = fx - i, ty = fy - j;
    Vec2 top = point(i, j) * (1 - tx) + point(i + 1, j) * tx;
    Vec2 bot = point(i, j + 1) * (1 - tx) + point(i + 1, j + 1) * tx;
    return top * (1 - ty) + bot * ty;
}
std::optional<Vec2> MeshWarp::inverseMap(Vec2 local) const {
    if (!finite(local)) return std::nullopt;
    // Locate the patch containing `local`, then Newton-solve the bilinear
    // patch equations. Deterministic: fixed patch order, fixed iterations.
    for (int j = 0; j < rows - 1; ++j)
        for (int i = 0; i < cols - 1; ++i) {
            Vec2 p00 = point(i, j), p10 = point(i + 1, j);
            Vec2 p01 = point(i, j + 1), p11 = point(i + 1, j + 1);
            double tx = 0.5, ty = 0.5;
            bool ok = true;
            for (int iter = 0; iter < 24; ++iter) {
                Vec2 top = p00 * (1 - tx) + p10 * tx;
                Vec2 bot = p01 * (1 - tx) + p11 * tx;
                Vec2 cur = top * (1 - ty) + bot * ty;
                Vec2 err = local - cur;
                if (std::hypot(err.x, err.y) < 1e-10) break;
                Vec2 dtx = (p10 - p00) * (1 - ty) + (p11 - p01) * ty;
                Vec2 dty = bot - top;
                double det = cross(dtx, dty);
                if (std::abs(det) < 1e-12) { ok = false; break; }
                tx += cross(err, dty) / det;
                ty += cross(dtx, err) / det;
                if (!finite(tx) || !finite(ty) || tx < -0.6 || tx > 1.6 ||
                    ty < -0.6 || ty > 1.6) { ok = false; break; }
            }
            if (!ok || tx < -1e-6 || tx > 1 + 1e-6 || ty < -1e-6 || ty > 1 + 1e-6)
                continue;
            Vec2 check = forwardMap((i + clamp01(tx)) / (cols - 1),
                                    (j + clamp01(ty)) / (rows - 1));
            if (dist(check, local) > 1e-6) continue;
            return Vec2{(i + clamp01(tx)) / (cols - 1),
                        (j + clamp01(ty)) / (rows - 1)};
        }
    return std::nullopt;
}

// ------------------------------------------------------------------- blend
double EdgeBlend::feather(double t, double gamma) {
    return std::pow(clamp01(t), std::max(0.05, gamma));
}
bool EdgeBlend::valid(std::string* error) const {
    for (double w : {left, right, top, bottom})
        if (!finite(w) || w < 0.0 || w > 0.5)
            return fail(error, "blend width out of range (0..0.5)");
    if (left + right > 1.0 || top + bottom > 1.0)
        return fail(error, "blend widths overlap the whole surface");
    if (!finite(gamma) || gamma < 0.2 || gamma > 5.0)
        return fail(error, "blend gamma out of range (0.2..5)");
    return true;
}
double EdgeBlend::weight(double u, double v) const {
    double w = 1.0;
    if (left > 0 && u < left) w *= feather(u / left, gamma);
    if (right > 0 && u > 1.0 - right) w *= 1.0 - feather((u - (1.0 - right)) / right, gamma);
    if (top > 0 && v < top) w *= feather(v / top, gamma);
    if (bottom > 0 && v > 1.0 - bottom) w *= 1.0 - feather((v - (1.0 - bottom)) / bottom, gamma);
    return clamp01(w);
}

// -------------------------------------------------------------------- mask
bool Mask::valid(std::string* error) const {
    if (polygon.size() < 3) return fail(error, "mask polygon needs >= 3 points");
    if (polygon.size() > 64) return fail(error, "mask polygon too large");
    for (Vec2 p : polygon)
        if (!finite(p)) return fail(error, "mask point not finite");
    if (!finite(feather) || feather < 0.0 || feather > 0.5)
        return fail(error, "mask feather out of range (0..0.5)");
    size_t n = polygon.size();
    double area = 0.0;
    for (size_t i = 0; i < n; ++i) {
        Vec2 a = polygon[i], b = polygon[(i + 1) % n];
        area += a.x * b.y - b.x * a.y;
        for (size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j == n - 1) continue;
            if (segmentsCross(a, b, polygon[j], polygon[(j + 1) % n]))
                return fail(error, "mask polygon is self-intersecting");
        }
    }
    if (std::abs(area) < 1e-6) return fail(error, "mask polygon area too small");
    return true;
}
bool Mask::contains(Vec2 p) const {
    bool inside = false;
    size_t n = polygon.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        Vec2 a = polygon[i], b = polygon[j];
        if ((a.y > p.y) != (b.y > p.y) &&
            p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}
double Mask::alpha(double u, double v) const {
    if (!enabled || polygon.size() < 3) return 1.0;
    Vec2 p{u, v};
    double d = 1e9;
    size_t n = polygon.size();
    for (size_t i = 0; i < n; ++i)
        d = std::min(d, segDist(p, polygon[i], polygon[(i + 1) % n]));
    double signedDist = contains(p) ? d : -d;
    double a = feather <= kEps ? (signedDist >= 0 ? 1.0 : 0.0)
                               : clamp01(0.5 + signedDist / feather);
    // Smooth the feather ramp (smoothstep) for a soft edge.
    a = a * a * (3.0 - 2.0 * a);
    return invert ? 1.0 - a : a;
}

// -------------------------------------------------------------- uniformity
bool Uniformity::valid(std::string* error) const {
    for (double g : {brightness, gainR, gainG, gainB})
        if (!finite(g) || g < 0.0 || g > 2.0)
            return fail(error, "uniformity gain out of range (0..2)");
    if (!finite(gamma) || gamma < 0.2 || gamma > 4.0)
        return fail(error, "uniformity gamma out of range (0.2..4)");
    return true;
}
Color Uniformity::apply(Color c) const {
    auto ch = [&](double v, double gain) {
        return clamp01(std::pow(clamp01(v), gamma) * brightness * gain);
    };
    return {ch(c.r, gainR), ch(c.g, gainG), ch(c.b, gainB)};
}

// ----------------------------------------------------------------- surface
bool Surface::valid(std::string* error) const {
    if (!validateQuad(quad, error)) return false;
    if (!mesh.valid(error)) return false;
    if (!blend.valid(error)) return false;
    for (const Mask& m : masks)
        if (!m.valid(error)) return false;
    if (!uniformity.valid(error)) return false;
    return true;
}
std::optional<Vec2> Surface::destToSource(Vec2 dest) const {
    static const std::array<Vec2, 4> unit{Vec2{0, 0}, Vec2{1, 0}, Vec2{1, 1}, Vec2{0, 1}};
    auto h = solveHomography(unit, quad);
    if (!h) return std::nullopt;
    auto inv = h->inverse();
    if (!inv) return std::nullopt;
    auto local = inv->apply(dest);
    if (!local) return std::nullopt;
    if (meshEnabled) {
        auto uv = mesh.inverseMap(*local);
        if (!uv) return std::nullopt;
        return uv;
    }
    if (local->x < 0.0 || local->x > 1.0 || local->y < 0.0 || local->y > 1.0)
        return std::nullopt;
    return local;
}

// ------------------------------------------------------------------ engine
WarpEngine WarpEngine::demo() {
    WarpEngine e;
    Surface a;
    a.name = "Proiettore A";
    a.quad = {Vec2{0.04, 0.10}, Vec2{0.58, 0.04}, Vec2{0.60, 0.92}, Vec2{0.06, 0.96}};
    a.pattern = Pattern::Grid;
    a.blend.right = 0.30;
    a.blend.gamma = 2.2;
    Surface b;
    b.name = "Proiettore B";
    b.quad = {Vec2{0.42, 0.04}, Vec2{0.96, 0.10}, Vec2{0.94, 0.96}, Vec2{0.40, 0.92}};
    b.pattern = Pattern::Crosshatch;
    b.blend.left = 0.30;
    b.blend.gamma = 2.2;
    b.uniformity.brightness = 0.92;
    b.uniformity.gainB = 0.95;
    e.surfaces = {a, b};
    e.active = 0;
    return e;
}
bool WarpEngine::valid(std::string* error) const {
    if (surfaces.empty() || surfaces.size() > 16)
        return fail(error, "surface count out of range (1..16)");
    if (active < 0 || active >= static_cast<int>(surfaces.size()))
        return fail(error, "active surface out of range");
    for (const Surface& s : surfaces)
        if (!s.valid(error)) return false;
    return true;
}

Raster WarpEngine::render(int width, int height) const {
    Raster out;
    out.width = std::clamp(width, 1, 1024);
    out.height = std::clamp(height, 1, 1024);
    out.pixels.assign(static_cast<size_t>(out.width) * out.height,
                      Color{0.03, 0.03, 0.05});
    // Cache per-surface source rasters + inverse homographies.
    struct Prepared {
        const Surface* s;
        Raster src;
        std::optional<Homography> inv;
    };
    std::vector<Prepared> prep;
    static const std::array<Vec2, 4> unit{Vec2{0, 0}, Vec2{1, 0}, Vec2{1, 1}, Vec2{0, 1}};
    for (const Surface& s : surfaces) {
        if (!s.enabled) continue;
        auto h = solveHomography(unit, s.quad);
        prep.push_back({&s, makePattern(s.pattern, 256, 256),
                        h ? h->inverse() : std::nullopt});
    }
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            Vec2 dest{(x + 0.5) / out.width, (y + 0.5) / out.height};
            Color acc{0.03, 0.03, 0.05};
            for (const Prepared& p : prep) {
                if (!p.inv) continue;
                auto local = p.inv->apply(dest);
                if (!local) continue;
                std::optional<Vec2> uv;
                if (p.s->meshEnabled) uv = p.s->mesh.inverseMap(*local);
                else if (local->x >= 0 && local->x <= 1 && local->y >= 0 && local->y <= 1)
                    uv = local;
                if (!uv) continue;
                double w = p.s->blend.weight(uv->x, uv->y);
                for (const Mask& m : p.s->masks) w *= m.alpha(uv->x, uv->y);
                if (w <= 0.0) continue;
                Color c = p.s->uniformity.apply(
                    p.src.sampleBilinear(uv->x, uv->y));
                acc = acc + c * w;
            }
            out.pixels[static_cast<size_t>(y) * out.width + x] = {
                clamp01(acc.r), clamp01(acc.g), clamp01(acc.b)};
        }
    return out;
}

void WarpEngine::snapshot() {
    undo_.push_back(toJson());
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}
bool WarpEngine::commit(Surface next, int surface) {
    std::string err;
    if (!next.valid(&err)) { lastError = err; return false; }
    snapshot();
    surfaces[static_cast<size_t>(surface)] = std::move(next);
    lastError.clear();
    return true;
}
static bool badIndex(WarpEngine& e, int surface) {
    if (surface < 0 || surface >= static_cast<int>(e.surfaces.size())) {
        e.lastError = "surface index out of range";
        return true;
    }
    return false;
}
bool WarpEngine::setCorner(int surface, int corner, Vec2 p) {
    if (badIndex(*this, surface) || corner < 0 || corner > 3) {
        if (corner < 0 || corner > 3) lastError = "corner index out of range";
        return false;
    }
    Surface next = surfaces[static_cast<size_t>(surface)];
    next.quad[static_cast<size_t>(corner)] = p;
    return commit(std::move(next), surface);
}
bool WarpEngine::resetCorners(int surface) {
    if (badIndex(*this, surface)) return false;
    Surface next = surfaces[static_cast<size_t>(surface)];
    next.quad = {Vec2{0.05, 0.05}, Vec2{0.95, 0.05}, Vec2{0.95, 0.95}, Vec2{0.05, 0.95}};
    next.mesh = MeshWarp::identity(next.mesh.cols, next.mesh.rows);
    return commit(std::move(next), surface);
}
bool WarpEngine::setPattern(int surface, Pattern p) {
    if (badIndex(*this, surface)) return false;
    Surface next = surfaces[static_cast<size_t>(surface)];
    next.pattern = p;
    return commit(std::move(next), surface);
}
bool WarpEngine::setMeshEnabled(int surface, bool enabled, int cols, int rows) {
    if (badIndex(*this, surface)) return false;
    Surface next = surfaces[static_cast<size_t>(surface)];
    if (cols != next.mesh.cols || rows != next.mesh.rows)
        next.mesh = MeshWarp::identity(cols, rows);
    next.meshEnabled = enabled;
    return commit(std::move(next), surface);
}
bool WarpEngine::setMeshPoint(int surface, int col, int row, Vec2 p) {
    if (badIndex(*this, surface)) return false;
    Surface next = surfaces[static_cast<size_t>(surface)];
    std::string err;
    if (!next.mesh.setPoint(col, row, p, &err)) { lastError = err; return false; }
    return commit(std::move(next), surface);
}
bool WarpEngine::setBlend(int surface, EdgeBlend blend) {
    if (badIndex(*this, surface)) return false;
    Surface next = surfaces[static_cast<size_t>(surface)];
    next.blend = blend;
    return commit(std::move(next), surface);
}
bool WarpEngine::setMask(int surface, bool enabled, bool invert, double feather) {
    if (badIndex(*this, surface)) return false;
    Surface next = surfaces[static_cast<size_t>(surface)];
    Mask m;
    // Demo mask: inset octagon-ish polygon (arch / shaped screen cut).
    m.polygon = {{0.18, 0.02}, {0.82, 0.02}, {0.98, 0.22}, {0.98, 0.98},
                 {0.02, 0.98}, {0.02, 0.22}};
    m.enabled = enabled;
    m.invert = invert;
    m.feather = feather;
    next.masks = {m};
    return commit(std::move(next), surface);
}
bool WarpEngine::setUniformity(int surface, Uniformity u) {
    if (badIndex(*this, surface)) return false;
    Surface next = surfaces[static_cast<size_t>(surface)];
    next.uniformity = u;
    return commit(std::move(next), surface);
}
bool WarpEngine::addSurface() {
    if (surfaces.size() >= 16) { lastError = "surface limit (16)"; return false; }
    snapshot();
    Surface s;
    s.name = "Superficie " + std::to_string(surfaces.size() + 1);
    double off = 0.03 * static_cast<double>(surfaces.size() % 5);
    s.quad = {Vec2{0.15 + off, 0.15 + off}, Vec2{0.85 - off, 0.15 + off},
              Vec2{0.85 - off, 0.85 - off}, Vec2{0.15 + off, 0.85 - off}};
    s.pattern = Pattern::Checker;
    surfaces.push_back(s);
    active = static_cast<int>(surfaces.size()) - 1;
    lastError.clear();
    return true;
}
bool WarpEngine::removeSurface(int surface) {
    if (badIndex(*this, surface)) return false;
    if (surfaces.size() <= 1) { lastError = "cannot remove the last surface"; return false; }
    snapshot();
    surfaces.erase(surfaces.begin() + surface);
    active = std::clamp(active, 0, static_cast<int>(surfaces.size()) - 1);
    lastError.clear();
    return true;
}
bool WarpEngine::selectSurface(int surface) {
    if (badIndex(*this, surface)) return false;
    active = surface;
    lastError.clear();
    return true;
}
bool WarpEngine::undo() {
    if (undo_.empty()) { lastError = "nothing to undo"; return false; }
    std::string cur = toJson(), prev = undo_.back();
    undo_.pop_back();
    if (!fromJson(prev)) return false;
    redo_.push_back(cur);
    return true;
}
bool WarpEngine::redo() {
    if (redo_.empty()) { lastError = "nothing to redo"; return false; }
    std::string cur = toJson(), next = redo_.back();
    redo_.pop_back();
    if (!fromJson(next)) return false;
    undo_.push_back(cur);
    return true;
}

// ------------------------------------------------------------- persistence
std::string WarpEngine::toJson() const {
    std::string s = "{\"version\":1,\"active\":" + std::to_string(active) +
                    ",\"surfaces\":[";
    bool firstS = true;
    for (const Surface& sf : surfaces) {
        if (!firstS) s += ",";
        firstS = false;
        s += "{\"name\":\"" + esc(sf.name) + "\",\"enabled\":" +
             (sf.enabled ? "true" : "false") + ",\"pattern\":\"" +
             patternName(sf.pattern) + "\",\"quad\":[";
        for (int i = 0; i < 4; ++i) {
            if (i) s += ",";
            s += "[" + num(sf.quad[i].x) + "," + num(sf.quad[i].y) + "]";
        }
        s += "],\"meshEnabled\":" + std::string(sf.meshEnabled ? "true" : "false") +
             ",\"mesh\":{\"cols\":" + std::to_string(sf.mesh.cols) +
             ",\"rows\":" + std::to_string(sf.mesh.rows) + ",\"points\":[";
        bool firstP = true;
        for (Vec2 p : sf.mesh.points) {
            if (!firstP) s += ",";
            firstP = false;
            s += "[" + num(p.x) + "," + num(p.y) + "]";
        }
        s += "]},\"blend\":{\"left\":" + num(sf.blend.left) +
             ",\"right\":" + num(sf.blend.right) +
             ",\"top\":" + num(sf.blend.top) +
             ",\"bottom\":" + num(sf.blend.bottom) +
             ",\"gamma\":" + num(sf.blend.gamma) + "},\"masks\":[";
        bool firstM = true;
        for (const Mask& m : sf.masks) {
            if (!firstM) s += ",";
            firstM = false;
            s += "{\"enabled\":" + std::string(m.enabled ? "true" : "false") +
                 ",\"invert\":" + (m.invert ? "true" : "false") +
                 ",\"feather\":" + num(m.feather) + ",\"polygon\":[";
            bool firstV = true;
            for (Vec2 p : m.polygon) {
                if (!firstV) s += ",";
                firstV = false;
                s += "[" + num(p.x) + "," + num(p.y) + "]";
            }
            s += "]}";
        }
        s += "],\"uniformity\":{\"brightness\":" + num(sf.uniformity.brightness) +
             ",\"gainR\":" + num(sf.uniformity.gainR) +
             ",\"gainG\":" + num(sf.uniformity.gainG) +
             ",\"gainB\":" + num(sf.uniformity.gainB) +
             ",\"gamma\":" + num(sf.uniformity.gamma) + "}}";
    }
    s += "]}";
    return s;
}

bool WarpEngine::fromJson(const std::string& json) {
    Json root;
    if (!JsonParser(json).parse(root) || root.type != Json::Obj) {
        lastError = "invalid JSON document";
        return false;
    }
    const Json* surfs = root.find("surfaces");
    if (!surfs || surfs->type != Json::Arr || surfs->arr.empty() ||
        surfs->arr.size() > 16) {
        lastError = "surfaces array missing or out of range";
        return false;
    }
    WarpEngine next;
    next.surfaces.clear();
    for (const Json& js : surfs->arr) {
        if (js.type != Json::Obj) { lastError = "surface is not an object"; return false; }
        Surface sf;
        if (const Json* n = js.find("name"); n && n->type == Json::Str) sf.name = n->str;
        if (const Json* e = js.find("enabled")) sf.enabled = e->boolOr(true);
        if (const Json* p = js.find("pattern")) {
            if (p->type != Json::Str || !patternFromName(p->str)) {
                lastError = "unknown test pattern";
                return false;
            }
            sf.pattern = *patternFromName(p->str);
        }
        const Json* quad = js.find("quad");
        if (!quad || quad->type != Json::Arr || quad->arr.size() != 4) {
            lastError = "quad must have 4 corners";
            return false;
        }
        for (int i = 0; i < 4; ++i)
            if (!jsonVec2(quad->arr[static_cast<size_t>(i)], sf.quad[static_cast<size_t>(i)])) {
                lastError = "quad corner is not [x,y]";
                return false;
            }
        if (const Json* me = js.find("meshEnabled")) sf.meshEnabled = me->boolOr(false);
        if (const Json* mesh = js.find("mesh")) {
            const Json* cols = mesh->find("cols");
            const Json* rows = mesh->find("rows");
            const Json* pts = mesh->find("points");
            if (!cols || !rows || !pts || pts->type != Json::Arr) {
                lastError = "mesh object incomplete";
                return false;
            }
            sf.mesh.cols = static_cast<int>(cols->numOr(0));
            sf.mesh.rows = static_cast<int>(rows->numOr(0));
            sf.mesh.points.clear();
            for (const Json& jp : pts->arr) {
                Vec2 p;
                if (!jsonVec2(jp, p)) { lastError = "mesh point is not [x,y]"; return false; }
                sf.mesh.points.push_back(p);
            }
        }
        if (const Json* b = js.find("blend")) {
            sf.blend.left = b->find("left") ? b->find("left")->numOr(0) : 0;
            sf.blend.right = b->find("right") ? b->find("right")->numOr(0) : 0;
            sf.blend.top = b->find("top") ? b->find("top")->numOr(0) : 0;
            sf.blend.bottom = b->find("bottom") ? b->find("bottom")->numOr(0) : 0;
            sf.blend.gamma = b->find("gamma") ? b->find("gamma")->numOr(2.2) : 2.2;
        }
        sf.masks.clear();
        if (const Json* masks = js.find("masks")) {
            if (masks->type != Json::Arr) { lastError = "masks is not an array"; return false; }
            for (const Json& jm : masks->arr) {
                Mask m;
                if (const Json* e = jm.find("enabled")) m.enabled = e->boolOr(true);
                if (const Json* e = jm.find("invert")) m.invert = e->boolOr(false);
                if (const Json* e = jm.find("feather")) m.feather = e->numOr(0.02);
                const Json* poly = jm.find("polygon");
                if (!poly || poly->type != Json::Arr) {
                    lastError = "mask polygon missing";
                    return false;
                }
                for (const Json& jp : poly->arr) {
                    Vec2 p;
                    if (!jsonVec2(jp, p)) { lastError = "mask point is not [x,y]"; return false; }
                    m.polygon.push_back(p);
                }
                sf.masks.push_back(std::move(m));
            }
        }
        if (const Json* u = js.find("uniformity")) {
            sf.uniformity.brightness = u->find("brightness") ? u->find("brightness")->numOr(1) : 1;
            sf.uniformity.gainR = u->find("gainR") ? u->find("gainR")->numOr(1) : 1;
            sf.uniformity.gainG = u->find("gainG") ? u->find("gainG")->numOr(1) : 1;
            sf.uniformity.gainB = u->find("gainB") ? u->find("gainB")->numOr(1) : 1;
            sf.uniformity.gamma = u->find("gamma") ? u->find("gamma")->numOr(1) : 1;
        }
        next.surfaces.push_back(std::move(sf));
    }
    next.active = 0;
    if (const Json* a = root.find("active"))
        next.active = static_cast<int>(a->numOr(0));
    std::string err;
    if (!next.valid(&err)) {  // atomic: *this untouched on any failure
        lastError = err;
        return false;
    }
    surfaces = std::move(next.surfaces);
    active = next.active;
    lastError.clear();
    return true;
}

std::string WarpEngine::stateJson(int previewW, int previewH) const {
    Raster preview = render(previewW, previewH);
    std::string s = "{\"active\":" + std::to_string(active) +
                    ",\"canUndo\":" + (canUndo() ? "true" : "false") +
                    ",\"canRedo\":" + (canRedo() ? "true" : "false") +
                    ",\"previewW\":" + std::to_string(preview.width) +
                    ",\"previewH\":" + std::to_string(preview.height) +
                    ",\"checksum\":" + std::to_string(preview.checksum()) +
                    ",\"surfaces\":[";
    bool firstS = true;
    for (const Surface& sf : surfaces) {
        if (!firstS) s += ",";
        firstS = false;
        s += "{\"name\":\"" + esc(sf.name) + "\",\"enabled\":" +
             (sf.enabled ? "true" : "false") + ",\"pattern\":\"" +
             patternName(sf.pattern) + "\",\"quad\":[";
        for (int i = 0; i < 4; ++i) {
            if (i) s += ",";
            s += "[" + num(sf.quad[i].x) + "," + num(sf.quad[i].y) + "]";
        }
        const Mask* m0 = sf.masks.empty() ? nullptr : &sf.masks[0];
        s += "],\"meshEnabled\":" + std::string(sf.meshEnabled ? "true" : "false") +
             ",\"meshCols\":" + std::to_string(sf.mesh.cols) +
             ",\"meshRows\":" + std::to_string(sf.mesh.rows) +
             ",\"meshPoints\":[";
        bool firstP = true;
        for (Vec2 p : sf.mesh.points) {
            if (!firstP) s += ",";
            firstP = false;
            s += "[" + num(p.x) + "," + num(p.y) + "]";
        }
        s += "],\"blend\":{\"left\":" + num(sf.blend.left) +
             ",\"right\":" + num(sf.blend.right) +
             ",\"top\":" + num(sf.blend.top) +
             ",\"bottom\":" + num(sf.blend.bottom) +
             ",\"gamma\":" + num(sf.blend.gamma) +
             "},\"maskEnabled\":" + (m0 && m0->enabled ? "true" : "false") +
             ",\"maskInvert\":" + (m0 && m0->invert ? "true" : "false") +
             ",\"maskFeather\":" + num(m0 ? m0->feather : 0.02) +
             ",\"uniformity\":{\"brightness\":" + num(sf.uniformity.brightness) +
             ",\"gainR\":" + num(sf.uniformity.gainR) +
             ",\"gainG\":" + num(sf.uniformity.gainG) +
             ",\"gainB\":" + num(sf.uniformity.gainB) +
             ",\"gamma\":" + num(sf.uniformity.gamma) + "}}";
    }
    s += "],\"pixels\":[";
    bool firstPx = true;
    char hex[16];
    for (Color c : preview.pixels) {
        if (!firstPx) s += ",";
        firstPx = false;
        std::snprintf(hex, sizeof hex, "\"#%02x%02x%02x\"",
                      static_cast<int>(std::lround(clamp01(c.r) * 255)),
                      static_cast<int>(std::lround(clamp01(c.g) * 255)),
                      static_cast<int>(std::lround(clamp01(c.b) * 255)));
        s += hex;
    }
    s += "]}";
    return s;
}

}  // namespace lumen::warp

// ------------------------------------------------------------------- C ABI
namespace {
using lumen::warp::WarpEngine;
WarpEngine* eng(void* p) { return static_cast<WarpEngine*>(p); }
thread_local std::string g_buf;
const char* keep(std::string s) { g_buf = std::move(s); return g_buf.c_str(); }
}  // namespace

extern "C" {
void* lumen_warp_create_demo() { return new WarpEngine(WarpEngine::demo()); }
void lumen_warp_destroy(void* e) { delete eng(e); }
const char* lumen_warp_state_json(void* e) { return e ? keep(eng(e)->stateJson()) : "{}"; }
const char* lumen_warp_last_error(void* e) { return e ? keep(eng(e)->lastError) : ""; }
const char* lumen_warp_save(void* e) { return e ? keep(eng(e)->toJson()) : ""; }
int lumen_warp_load(void* e, const char* json) {
    return e && json && eng(e)->fromJson(json) ? 1 : 0;
}
int lumen_warp_set_corner(void* e, int s, int c, double x, double y) {
    return e && eng(e)->setCorner(s, c, {x, y}) ? 1 : 0;
}
int lumen_warp_reset_corners(void* e, int s) {
    return e && eng(e)->resetCorners(s) ? 1 : 0;
}
int lumen_warp_set_pattern(void* e, int s, int p) {
    if (!e || p < 0 || p > 4) return 0;
    return eng(e)->setPattern(s, static_cast<lumen::warp::Pattern>(p)) ? 1 : 0;
}
int lumen_warp_set_mesh(void* e, int s, int en, int cols, int rows) {
    return e && eng(e)->setMeshEnabled(s, en != 0, cols, rows) ? 1 : 0;
}
int lumen_warp_set_mesh_point(void* e, int s, int col, int row, double x, double y) {
    return e && eng(e)->setMeshPoint(s, col, row, {x, y}) ? 1 : 0;
}
int lumen_warp_set_blend(void* e, int s, double l, double r, double t, double b, double g) {
    if (!e) return 0;
    lumen::warp::EdgeBlend blend;
    blend.left = l; blend.right = r; blend.top = t; blend.bottom = b; blend.gamma = g;
    return eng(e)->setBlend(s, blend) ? 1 : 0;
}
int lumen_warp_set_mask(void* e, int s, int en, int inv, double feather) {
    return e && eng(e)->setMask(s, en != 0, inv != 0, feather) ? 1 : 0;
}
int lumen_warp_set_uniformity(void* e, int s, double br, double gr, double gg,
                              double gb, double gamma) {
    if (!e) return 0;
    lumen::warp::Uniformity u;
    u.brightness = br; u.gainR = gr; u.gainG = gg; u.gainB = gb; u.gamma = gamma;
    return eng(e)->setUniformity(s, u) ? 1 : 0;
}
int lumen_warp_add_surface(void* e) { return e && eng(e)->addSurface() ? 1 : 0; }
int lumen_warp_remove_surface(void* e, int s) {
    return e && eng(e)->removeSurface(s) ? 1 : 0;
}
int lumen_warp_select_surface(void* e, int s) {
    return e && eng(e)->selectSurface(s) ? 1 : 0;
}
int lumen_warp_undo(void* e) { return e && eng(e)->undo() ? 1 : 0; }
int lumen_warp_redo(void* e) { return e && eng(e)->redo() ? 1 : 0; }
}  // extern "C"
