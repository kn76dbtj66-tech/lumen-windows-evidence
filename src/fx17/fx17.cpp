// LUMEN fx17 — mathematical pattern & field topology (depth 17).
#include "lumen/fx17/fx17.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <queue>
#include <utility>

namespace lumen::fx17 {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTau = 2.0 * kPi;
constexpr double kGoldenDeg = 137.50776405003785;

bool finite(double v) noexcept { return std::isfinite(v); }
double clamp01(double v) noexcept {
    return finite(v) ? std::clamp(v, 0.0, 1.0) : 0.0;
}
double clampd(double v, double lo, double hi) noexcept {
    return finite(v) ? std::clamp(v, lo, hi) : lo;
}
void err(std::vector<Issue>& v, const char* m) { v.push_back({true, m}); }
bool hasErr(const std::vector<Issue>& v) noexcept {
    return std::any_of(v.begin(), v.end(),
                       [](const Issue& i) { return i.error; });
}
std::uint64_t splitmix64(std::uint64_t& s) noexcept {
    s += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = s;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
double unitRand(std::uint64_t& s) noexcept {
    return double(splitmix64(s) >> 11) * (1.0 / 9007199254740992.0);
}
std::uint64_t hash2(std::int64_t x, std::int64_t y,
                    std::uint64_t seed) noexcept {
    std::uint64_t s = seed + 0x9E3779B97F4A7C15ull;
    s ^= std::uint64_t(x) * 0xBF58476D1CE4E5B9ull;
    s = (s ^ (s >> 29)) * 0x94D049BB133111EBull;
    s ^= std::uint64_t(y) * 0x2545F4914F6CDD1Dull;
    return splitmix64(s);
}
double smoothstep(double lo, double hi, double v) noexcept {
    if (!(hi > lo)) return v >= hi ? 1.0 : 0.0;
    double t = clamp01((v - lo) / (hi - lo));
    return t * t * (3 - 2 * t);
}
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
bool parseDouble(std::string_view s, double& out) noexcept {
    if (s.empty()) return false;
    const char* b = s.data();
    const char* e = b + s.size();
    auto r = std::from_chars(b, e, out);
    return r.ec == std::errc() && r.ptr == e && finite(out);
}
bool parseInt(std::string_view s, long long& out) noexcept {
    if (s.empty()) return false;
    const char* b = s.data();
    const char* e = b + s.size();
    auto r = std::from_chars(b, e, out);
    return r.ec == std::errc() && r.ptr == e;
}
bool parseU64(std::string_view s, std::uint64_t& out) noexcept {
    if (s.empty()) return false;
    const char* b = s.data();
    const char* e = b + s.size();
    auto r = std::from_chars(b, e, out);
    return r.ec == std::errc() && r.ptr == e;
}
std::vector<std::string_view> splitLines(std::string_view t) {
    std::vector<std::string_view> out;
    while (!t.empty()) {
        std::size_t p = t.find('\n');
        if (p == std::string_view::npos) { out.push_back(t); break; }
        out.push_back(t.substr(0, p));
        t.remove_prefix(p + 1);
    }
    return out;
}
std::vector<std::string_view> splitWords(std::string_view t) {
    std::vector<std::string_view> out;
    while (!t.empty()) {
        while (!t.empty() && t.front() == ' ') t.remove_prefix(1);
        if (t.empty()) break;
        std::size_t p = t.find(' ');
        if (p == std::string_view::npos) { out.push_back(t); break; }
        out.push_back(t.substr(0, p));
        t.remove_prefix(p + 1);
    }
    return out;
}
bool containsCi(std::string_view hay, std::string_view needle) noexcept {
    if (needle.size() > hay.size()) return false;
    auto lower = [](char c) {
        return (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
    };
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (std::size_t j = 0; j < needle.size(); ++j)
            if (lower(hay[i + j]) != lower(needle[j])) { ok = false; break; }
        if (ok) return true;
    }
    return false;
}
bool paletteValid(const Palette13& p, std::vector<Issue>& v) {
    if (p.empty() || p.size() > 256) {
        err(v, "palette must have 1..256 stops");
        return false;
    }
    for (const auto& s : p)
        if (!finite(s.at) || !finite(s.r) || !finite(s.g) || !finite(s.b)) {
            err(v, "palette stop is not finite");
            return false;
        }
    return true;
}
} // namespace

double length17(Vec2 v) noexcept { return std::hypot(v.x, v.y); }
double distance17(Vec2 a, Vec2 b) noexcept {
    return std::hypot(a.x - b.x, a.y - b.y);
}

std::string_view fieldKindName(FieldKind17 k) noexcept {
    switch (k) {
        case FieldKind17::Interference: return "interference";
        case FieldKind17::StandingWave: return "standing-wave";
        case FieldKind17::Chladni: return "chladni";
        case FieldKind17::Moire: return "moire";
        case FieldKind17::Quasicrystal: return "quasicrystal";
        case FieldKind17::Metaballs: return "metaballs";
        case FieldKind17::Gyroid: return "gyroid";
        case FieldKind17::FractalJulia: return "julia";
        case FieldKind17::FractalMandelbrot: return "mandelbrot";
        case FieldKind17::Truchet: return "truchet";
    }
    return "interference";
}
bool fieldKindFromName(std::string_view name, FieldKind17& out) noexcept {
    for (int i = 0; i <= int(FieldKind17::Truchet); ++i) {
        auto k = FieldKind17(i);
        if (fieldKindName(k) == name) { out = k; return true; }
    }
    return false;
}
bool fieldIsUnit(FieldKind17 k) noexcept {
    return k == FieldKind17::Metaballs || k == FieldKind17::FractalJulia ||
           k == FieldKind17::FractalMandelbrot || k == FieldKind17::Truchet;
}
std::string_view planeName(Plane17 p) noexcept {
    switch (p) {
        case Plane17::XY: return "xy";
        case Plane17::XZ: return "xz";
        case Plane17::YZ: return "yz";
    }
    return "xy";
}
bool planeFromName(std::string_view name, Plane17& out) noexcept {
    if (name == "xy") { out = Plane17::XY; return true; }
    if (name == "xz") { out = Plane17::XZ; return true; }
    if (name == "yz") { out = Plane17::YZ; return true; }
    return false;
}

std::vector<Issue> validatePattern(const PatternConfig17& c) {
    std::vector<Issue> v;
    if (c.name.empty() || c.name.size() > 128)
        err(v, "name must be 1..128 chars");
    if (!finite(c.scale) || c.scale <= 0 || c.scale > 200)
        err(v, "scale must be in (0,200]");
    if (!finite(c.rotationDeg) || std::abs(c.rotationDeg) > 3600)
        err(v, "rotationDeg out of range");
    if (!finite(c.phase) || !finite(c.speedHz) || std::abs(c.speedHz) > 60)
        err(v, "phase/speedHz out of range");
    if (c.modeA < 1 || c.modeA > 64) err(v, "modeA must be in [1,64]");
    if (c.modeB < 1 || c.modeB > 64) err(v, "modeB must be in [1,64]");
    if (!finite(c.sourceSep) || c.sourceSep < 0 || c.sourceSep > 8)
        err(v, "sourceSep must be in [0,8]");
    if (!finite(c.juliaRe) || !finite(c.juliaIm) ||
        std::abs(c.juliaRe) > 4 || std::abs(c.juliaIm) > 4)
        err(v, "julia constant out of range");
    if (c.maxIter < 1 || c.maxIter > 10000)
        err(v, "maxIter must be in [1,10000]");
    if (!finite(c.threshold) || c.threshold < 0 || c.threshold > 1)
        err(v, "threshold must be in [0,1]");
    if (!finite(c.softness) || c.softness < 0 || c.softness > 0.5)
        err(v, "softness must be in [0,0.5]");
    if (!finite(c.gamma) || c.gamma <= 0 || c.gamma > 8)
        err(v, "gamma must be in (0,8]");
    if (c.contourCount < 0 || c.contourCount > 256)
        err(v, "contourCount must be in [0,256]");
    if (!finite(c.contourWidth) || c.contourWidth < 0 || c.contourWidth > 1)
        err(v, "contourWidth must be in [0,1]");
    if (!finite(c.extentScale) || c.extentScale <= 0 || c.extentScale > 16)
        err(v, "extentScale must be in (0,16]");
    if (!finite(c.fps) || c.fps <= 0 || c.fps > 240)
        err(v, "fps must be in (0,240]");
    if (!finite(c.aimTarget.x) || !finite(c.aimTarget.y) ||
        !finite(c.aimTarget.z))
        err(v, "aimTarget is not finite");
    if (!finite(c.aimOrbitM) || c.aimOrbitM < 0 || c.aimOrbitM > 100)
        err(v, "aimOrbitM must be in [0,100]");
    paletteValid(c.palette, v);
    return v;
}

// ------------------------------------------------------------ raw fields
double gyroidAt(double x, double y, double z) noexcept {
    if (!finite(x) || !finite(y) || !finite(z)) return 0;
    double v = std::sin(x) * std::cos(y) + std::sin(y) * std::cos(z) +
               std::sin(z) * std::cos(x);
    return clampd(v / 1.5, -1.0, 1.0);
}
namespace {
double escapeValue(double zx, double zy, double cx, double cy,
                   int maxIter) noexcept {
    if (maxIter < 1) maxIter = 1;
    for (int i = 0; i < maxIter; ++i) {
        double nx = zx * zx - zy * zy + cx;
        double ny = 2 * zx * zy + cy;
        zx = nx; zy = ny;
        double r2 = zx * zx + zy * zy;
        if (r2 > 256.0) {  // bailout radius 16 for a smooth count
            double nu = i + 1 - std::log2(std::log(std::sqrt(r2)) /
                                           std::log(16.0));
            return clamp01(nu / maxIter);
        }
    }
    return 1.0;  // interior
}
} // namespace
double juliaAt(double x, double y, double cRe, double cIm,
               int maxIter) noexcept {
    if (!finite(x) || !finite(y) || !finite(cRe) || !finite(cIm)) return 0;
    return escapeValue(x, y, cRe, cIm, maxIter);
}
double mandelbrotAt(double x, double y, int maxIter) noexcept {
    if (!finite(x) || !finite(y)) return 0;
    return escapeValue(0, 0, x, y, maxIter);
}

std::vector<Issue> validateSources(std::span<const WaveSource17> sources) {
    std::vector<Issue> v;
    if (sources.empty() || sources.size() > std::size_t(kMaxSources17))
        err(v, "sources must have 1..64 entries");
    for (const auto& s : sources) {
        if (!finite(s.pos.x) || !finite(s.pos.y))
            err(v, "source position is not finite");
        if (!finite(s.amplitude) || s.amplitude < 0)
            err(v, "source amplitude must be >= 0");
        if (!finite(s.wavelength) || s.wavelength <= 0)
            err(v, "source wavelength must be > 0");
        if (!finite(s.phase) || !finite(s.speedHz) || !finite(s.decay) ||
            s.decay < 0)
            err(v, "source phase/speed/decay out of range");
    }
    return v;
}
double interferenceAt(std::span<const WaveSource17> sources, Vec2 p,
                      double tSec) noexcept {
    if (sources.empty() || !finite(p.x) || !finite(p.y) || !finite(tSec))
        return 0;
    double sum = 0, norm = 0;
    for (const auto& s : sources) {
        if (!(s.wavelength > 0) || !finite(s.amplitude)) continue;
        double d = distance17(p, s.pos);
        double amp = s.amplitude / (1.0 + std::max(0.0, s.decay) * d);
        double ph = kTau * (d / s.wavelength - s.phase - s.speedHz * tSec);
        sum += amp * std::cos(ph);
        norm += amp;
    }
    return norm > 0 ? clampd(sum / norm, -1.0, 1.0) : 0.0;
}
double incoherentAt(std::span<const WaveSource17> sources, Vec2 p) noexcept {
    if (sources.empty() || !finite(p.x) || !finite(p.y)) return 0;
    double sum = 0, norm = 0;
    for (const auto& s : sources) {
        if (!finite(s.amplitude)) continue;
        double d = distance17(p, s.pos);
        double amp = s.amplitude / (1.0 + std::max(0.0, s.decay) * d);
        sum += amp * amp;
        norm += s.amplitude * s.amplitude;
    }
    return norm > 0 ? clamp01(sum / norm) : 0.0;
}

double fieldAt(const PatternConfig17& c, double x, double y,
               double tSec) noexcept {
    if (!finite(x) || !finite(y) || !finite(tSec)) return 0;
    double scale = finite(c.scale) && c.scale > 0 ? c.scale : 1.0;
    double rot = (finite(c.rotationDeg) ? c.rotationDeg : 0.0) * kPi / 180.0;
    // Moire keeps the first grating axis-aligned; rotation is the second
    // grating's angle, applied inside its branch.
    double px = x, py = y;
    if (c.kind != FieldKind17::Moire && rot != 0.0) {
        double cs = std::cos(rot), sn = std::sin(rot);
        px = x * cs - y * sn;
        py = x * sn + y * cs;
    }
    double phase = (finite(c.phase) ? c.phase : 0.0) +
                   (finite(c.speedHz) ? c.speedHz : 0.0) * tSec;
    switch (c.kind) {
        case FieldKind17::Interference: {
            int n = std::clamp(c.modeA, 1, 8);
            double sep = std::max(0.0, c.sourceSep);
            std::array<WaveSource17, 8> src{};
            for (int i = 0; i < n; ++i) {
                double a = n == 1 ? 0.0 : kTau * i / n;
                src[i].pos = n == 1 ? Vec2{0, 0}
                                    : Vec2{std::cos(a) * sep / 2,
                                           std::sin(a) * sep / 2};
                src[i].wavelength = 2.0 / scale;
                src[i].phase = phase;
                src[i].decay = 0.35;
            }
            return interferenceAt(
                std::span<const WaveSource17>(src.data(), std::size_t(n)),
                {px, py}, 0.0);
        }
        case FieldKind17::StandingWave: {
            double u = (px + 1) / 2, w = (py + 1) / 2;
            double v = std::sin(kPi * c.modeA * u) *
                       std::sin(kPi * c.modeB * w);
            return clampd(v * std::cos(kTau * phase), -1.0, 1.0);
        }
        case FieldKind17::Chladni: {
            // Square plate [-1,1]^2; nodal lines where this crosses zero.
            double n = c.modeA, m = c.modeB;
            double v = std::cos(n * kPi * px / 2) * std::cos(m * kPi * py / 2) -
                       std::cos(m * kPi * px / 2) * std::cos(n * kPi * py / 2);
            // Slow mode morph: blend toward the swapped mode over phase.
            double blend = 0.5 - 0.5 * std::cos(kTau * phase);
            double w = std::cos((n + 1) * kPi * px / 2) *
                           std::cos(m * kPi * py / 2) -
                       std::cos(m * kPi * px / 2) *
                           std::cos((n + 1) * kPi * py / 2);
            return clampd((v * (1 - blend) + w * blend) / 2, -1.0, 1.0);
        }
        case FieldKind17::Moire: {
            double g1 = std::cos(kTau * scale * px / 2 - kTau * phase);
            double cs = std::cos(rot), sn = std::sin(rot);
            double q = px * cs + py * sn;
            double g2 = std::cos(kTau * scale * q / 2 - kTau * phase);
            return clampd(g1 * g2, -1.0, 1.0);
        }
        case FieldKind17::Quasicrystal: {
            double sum = 0;
            for (int i = 0; i < 5; ++i) {
                double a = kPi * i / 5.0;
                double proj = px * std::cos(a) + py * std::sin(a);
                sum += std::cos(kTau * scale * proj / 2 - kTau * phase);
            }
            return clampd(sum / 5.0, -1.0, 1.0);
        }
        case FieldKind17::Metaballs: {
            int n = std::clamp(c.modeA, 1, 16);
            std::uint64_t s = c.seed;
            double field = 0;
            for (int i = 0; i < n; ++i) {
                double bx = unitRand(s) * 1.6 - 0.8;
                double by = unitRand(s) * 1.6 - 0.8;
                double fx = 0.3 + unitRand(s) * 0.7;
                double fy = 0.3 + unitRand(s) * 0.7;
                double r = 0.22 + unitRand(s) * 0.25;
                double cx = bx + 0.25 * std::sin(kTau * (fx * phase + i * 0.37));
                double cy = by + 0.25 * std::cos(kTau * (fy * phase + i * 0.61));
                double d2 = (px - cx) * (px - cx) + (py - cy) * (py - cy);
                field += (r * r) / (d2 + 1e-6);
            }
            // Implicit-surface style squash: iso 1 -> 0.5.
            return clamp01(field / (1.0 + field));
        }
        case FieldKind17::Gyroid: {
            double k = kTau * scale / 2;
            return gyroidAt(k * px, k * py, kTau * phase);
        }
        case FieldKind17::FractalJulia: {
            double z = 1.6 / scale;
            // Slow orbit of the constant when speed is set.
            double a = kTau * phase;
            double cr = c.juliaRe + 0.08 * std::sin(a);
            double ci = c.juliaIm + 0.08 * std::cos(a);
            return juliaAt(px * z, py * z, cr, ci, c.maxIter);
        }
        case FieldKind17::FractalMandelbrot: {
            double z = 1.6 / scale;
            return mandelbrotAt(px * z - 0.6, py * z, c.maxIter);
        }
        case FieldKind17::Truchet: {
            double cells = std::max(1.0, scale);
            double gx = (px + 1) / 2 * cells, gy = (py + 1) / 2 * cells;
            auto ix = std::int64_t(std::floor(gx));
            auto iy = std::int64_t(std::floor(gy));
            double fx = gx - double(ix), fy = gy - double(iy);
            bool flip = (hash2(ix, iy, c.seed) & 1ull) != 0;
            // Quarter arcs around opposite corners; value peaks on the arc.
            double d1 = flip ? std::hypot(fx, fy) : std::hypot(fx - 1, fy);
            double d2 = flip ? std::hypot(fx - 1, fy - 1)
                             : std::hypot(fx, fy - 1);
            double d = std::min(std::abs(d1 - 0.5), std::abs(d2 - 0.5));
            return clamp01(1.0 - d / 0.18);
        }
    }
    return 0;
}

double shaped01(const PatternConfig17& c, double raw) noexcept {
    if (!finite(raw)) return 0;
    double v = fieldIsUnit(c.kind) ? clamp01(raw)
                                   : clamp01(0.5 + 0.5 * raw);
    if (c.contourCount > 0) {
        double f = v * c.contourCount;
        double band = 1.0 - std::abs(f - std::floor(f) - 0.5) * 2.0;
        double sharp = 1.0 + 9.0 * clamp01(c.contourWidth);
        v = std::pow(clamp01(band), sharp);
    }
    if (c.threshold > 0)
        v = smoothstep(c.threshold - c.softness, c.threshold + c.softness, v);
    if (finite(c.gamma) && c.gamma > 0 && c.gamma != 1.0)
        v = std::pow(v, c.gamma);
    if (c.invert) v = 1.0 - v;
    return clamp01(v);
}
double patternValue01(const PatternConfig17& c, double x, double y,
                      double tSec) noexcept {
    return shaped01(c, fieldAt(c, x, y, tSec));
}

// -------------------------------------------------------------------- grid
double Grid17::at(int col, int row) const noexcept {
    if (col < 0 || row < 0 || col >= width || row >= height) return 0;
    return values[std::size_t(row) * width + col];
}
Vec2 Grid17::pointAt(int col, int row) const noexcept {
    double u = width > 1 ? double(col) / (width - 1) : 0.5;
    double w = height > 1 ? double(row) / (height - 1) : 0.5;
    return {x0 + (x1 - x0) * u, y0 + (y1 - y0) * w};
}
Grid17 sampleGrid(const PatternConfig17& c, int width, int height,
                  double tSec, bool shaped, double x0, double x1, double y0,
                  double y1) {
    Grid17 g;
    if (width < 1 || height < 1 || width > kMaxGridSide17 ||
        height > kMaxGridSide17 || !finite(x0) || !finite(x1) ||
        !finite(y0) || !finite(y1) || x1 <= x0 || y1 <= y0 ||
        hasErr(validatePattern(c)))
        return g;
    g.width = width; g.height = height;
    g.x0 = x0; g.x1 = x1; g.y0 = y0; g.y1 = y1;
    g.values.resize(std::size_t(width) * height);
    for (int r = 0; r < height; ++r)
        for (int col = 0; col < width; ++col) {
            Vec2 p = g.pointAt(col, r);
            double raw = fieldAt(c, p.x, p.y, tSec);
            g.values[std::size_t(r) * width + col] =
                shaped ? shaped01(c, raw) : raw;
        }
    return g;
}
Grid17 sampleSourcesGrid(std::span<const WaveSource17> sources, int width,
                         int height, double tSec) {
    Grid17 g;
    if (width < 1 || height < 1 || width > kMaxGridSide17 ||
        height > kMaxGridSide17 || hasErr(validateSources(sources)))
        return g;
    g.width = width; g.height = height;
    g.values.resize(std::size_t(width) * height);
    for (int r = 0; r < height; ++r)
        for (int col = 0; col < width; ++col) {
            Vec2 p = g.pointAt(col, r);
            g.values[std::size_t(r) * width + col] =
                clamp01(0.5 + 0.5 * interferenceAt(sources, p, tSec));
        }
    return g;
}

FieldStats17 fieldStats(const Grid17& g, double threshold,
                        int histogramBins) {
    FieldStats17 s;
    if (g.empty() || g.width < 1 || g.height < 1) return s;
    s.ok = true;
    s.min = s.max = g.values[0];
    double sum = 0, sum2 = 0;
    std::size_t above = 0;
    for (double v : g.values) {
        s.min = std::min(s.min, v);
        s.max = std::max(s.max, v);
        sum += v; sum2 += v * v;
        if (v >= threshold) ++above;
    }
    double n = double(g.values.size());
    s.mean = sum / n;
    s.rms = std::sqrt(sum2 / n);
    s.stddev = std::sqrt(std::max(0.0, sum2 / n - s.mean * s.mean));
    s.coverage = double(above) / n;
    double dx = g.width > 1 ? (g.x1 - g.x0) / (g.width - 1) : 1.0;
    double dy = g.height > 1 ? (g.y1 - g.y0) / (g.height - 1) : 1.0;
    double gradSum = 0, lapSum = 0;
    std::size_t interior = 0;
    for (int r = 1; r + 1 < g.height; ++r)
        for (int col = 1; col + 1 < g.width; ++col) {
            double gx = (g.at(col + 1, r) - g.at(col - 1, r)) / (2 * dx);
            double gy = (g.at(col, r + 1) - g.at(col, r - 1)) / (2 * dy);
            gradSum += gx * gx + gy * gy;
            double lap = (g.at(col + 1, r) - 2 * g.at(col, r) +
                          g.at(col - 1, r)) / (dx * dx) +
                         (g.at(col, r + 1) - 2 * g.at(col, r) +
                          g.at(col, r - 1)) / (dy * dy);
            lapSum += lap * lap;
            double v = g.at(col, r);
            if (v > g.at(col - 1, r) && v > g.at(col + 1, r) &&
                v > g.at(col, r - 1) && v > g.at(col, r + 1))
                ++s.localMaxima;
            if (v < g.at(col - 1, r) && v < g.at(col + 1, r) &&
                v < g.at(col, r - 1) && v < g.at(col, r + 1))
                ++s.localMinima;
            ++interior;
        }
    if (interior) {
        s.gradientEnergy = gradSum / double(interior);
        s.laplacianRms = std::sqrt(lapSum / double(interior));
    }
    int bins = std::clamp(histogramBins, 2, 1024);
    std::vector<std::size_t> hist(std::size_t(bins), 0);
    double range = s.max - s.min;
    for (double v : g.values) {
        int b = range > 0 ? int((v - s.min) / range * bins) : 0;
        hist[std::size_t(std::clamp(b, 0, bins - 1))]++;
    }
    for (std::size_t h : hist)
        if (h) {
            double p = double(h) / n;
            s.entropyBits -= p * std::log2(p);
        }
    double sx = 0, sy = 0;
    for (int r = 0; r < g.height; ++r)
        for (int col = 0; col < g.width; ++col) {
            sx += std::abs(g.at(col, r) - g.at(g.width - 1 - col, r));
            sy += std::abs(g.at(col, r) - g.at(col, g.height - 1 - r));
        }
    s.symmetryErrorX = sx / n;
    s.symmetryErrorY = sy / n;
    return s;
}
double sampleGridBilinear(const Grid17& g, Vec2 p) noexcept {
    if (g.empty() || !finite(p.x) || !finite(p.y)) return 0;
    double u = g.x1 > g.x0 ? (p.x - g.x0) / (g.x1 - g.x0) : 0.5;
    double w = g.y1 > g.y0 ? (p.y - g.y0) / (g.y1 - g.y0) : 0.5;
    double fx = clamp01(u) * (g.width - 1);
    double fy = clamp01(w) * (g.height - 1);
    int c0 = int(std::floor(fx)), r0 = int(std::floor(fy));
    int c1 = std::min(c0 + 1, g.width - 1);
    int r1 = std::min(r0 + 1, g.height - 1);
    double tx = fx - c0, ty = fy - r0;
    double v00 = g.at(c0, r0), v10 = g.at(c1, r0);
    double v01 = g.at(c0, r1), v11 = g.at(c1, r1);
    return (v00 * (1 - tx) + v10 * tx) * (1 - ty) +
           (v01 * (1 - tx) + v11 * tx) * ty;
}
Vec2 gridGradient(const Grid17& g, int col, int row) noexcept {
    if (g.empty()) return {};
    double dx = g.width > 1 ? (g.x1 - g.x0) / (g.width - 1) : 1.0;
    double dy = g.height > 1 ? (g.y1 - g.y0) / (g.height - 1) : 1.0;
    int cl = std::max(col - 1, 0), cr = std::min(col + 1, g.width - 1);
    int rd = std::max(row - 1, 0), ru = std::min(row + 1, g.height - 1);
    double gx = cr > cl ? (g.at(cr, row) - g.at(cl, row)) / ((cr - cl) * dx)
                        : 0.0;
    double gy = ru > rd ? (g.at(col, ru) - g.at(col, rd)) / ((ru - rd) * dy)
                        : 0.0;
    return {gx, gy};
}

Components17 componentsAbove(const Grid17& g, double threshold,
                             bool eightConnected) {
    Components17 out;
    if (g.empty()) return out;
    std::vector<char> seen(g.values.size(), 0);
    std::size_t above = 0;
    const int dirs4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    const int dirs8[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1},
                             {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    for (int r = 0; r < g.height; ++r)
        for (int col = 0; col < g.width; ++col) {
            std::size_t idx = std::size_t(r) * g.width + col;
            if (g.values[idx] < threshold || seen[idx]) continue;
            int size = 0;
            std::queue<std::pair<int, int>> q;
            q.emplace(col, r);
            seen[idx] = 1;
            while (!q.empty()) {
                auto [cx, cy] = q.front();
                q.pop();
                ++size;
                int nd = eightConnected ? 8 : 4;
                for (int d = 0; d < nd; ++d) {
                    int nx = cx + (eightConnected ? dirs8[d][0] : dirs4[d][0]);
                    int ny = cy + (eightConnected ? dirs8[d][1] : dirs4[d][1]);
                    if (nx < 0 || ny < 0 || nx >= g.width || ny >= g.height)
                        continue;
                    std::size_t ni = std::size_t(ny) * g.width + nx;
                    if (!seen[ni] && g.values[ni] >= threshold) {
                        seen[ni] = 1;
                        q.emplace(nx, ny);
                    }
                }
            }
            out.sizes.push_back(size);
            above += std::size_t(size);
        }
    std::sort(out.sizes.begin(), out.sizes.end(), std::greater<>());
    out.count = int(out.sizes.size());
    out.largestCells = out.sizes.empty() ? 0 : out.sizes[0];
    out.largestFraction =
        above ? double(out.largestCells) / double(above) : 0.0;
    return out;
}

Contour17 contourSegments(const Grid17& g, double isoLevel) {
    Contour17 out;
    if (g.width < 2 || g.height < 2) return out;
    auto interp = [&](Vec2 a, double va, Vec2 b, double vb) {
        double t = vb != va ? (isoLevel - va) / (vb - va) : 0.5;
        t = clamp01(t);
        return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
    };
    for (int r = 0; r + 1 < g.height; ++r)
        for (int col = 0; col + 1 < g.width; ++col) {
            // Corners: 0=BL 1=BR 2=TR 3=TL (row grows with +y).
            Vec2 p[4] = {g.pointAt(col, r), g.pointAt(col + 1, r),
                         g.pointAt(col + 1, r + 1), g.pointAt(col, r + 1)};
            double v[4] = {g.at(col, r), g.at(col + 1, r),
                           g.at(col + 1, r + 1), g.at(col, r + 1)};
            int code = 0;
            for (int i = 0; i < 4; ++i)
                if (v[i] >= isoLevel) code |= 1 << i;
            if (code == 0 || code == 15) continue;
            // Edge crossing points: 0=bottom 1=right 2=top 3=left.
            Vec2 e[4];
            e[0] = interp(p[0], v[0], p[1], v[1]);
            e[1] = interp(p[1], v[1], p[2], v[2]);
            e[2] = interp(p[3], v[3], p[2], v[2]);
            e[3] = interp(p[0], v[0], p[3], v[3]);
            auto seg = [&](int a, int b) {
                out.segments.push_back({e[a], e[b]});
                out.totalLength += distance17(e[a], e[b]);
            };
            switch (code) {
                case 1: case 14: seg(3, 0); break;
                case 2: case 13: seg(0, 1); break;
                case 3: case 12: seg(3, 1); break;
                case 4: case 11: seg(1, 2); break;
                case 6: case 9: seg(0, 2); break;
                case 7: case 8: seg(3, 2); break;
                case 5: {  // saddle: centre decides the pairing
                    double centre = (v[0] + v[1] + v[2] + v[3]) / 4;
                    if (centre >= isoLevel) { seg(3, 2); seg(0, 1); }
                    else { seg(3, 0); seg(1, 2); }
                    break;
                }
                case 10: {
                    double centre = (v[0] + v[1] + v[2] + v[3]) / 4;
                    if (centre >= isoLevel) { seg(3, 0); seg(1, 2); }
                    else { seg(3, 2); seg(0, 1); }
                    break;
                }
                default: break;
            }
        }
    return out;
}

Spectrum17 analyseSpectrum(const Grid17& g) {
    Spectrum17 s;
    if (g.empty() || g.width < 2 || g.height < 2) return s;
    int fx = 1, fy = 1;
    while (g.width / fx > 256) ++fx;
    while (g.height / fy > 256) ++fy;
    int w = g.width / fx, h = g.height / fy;
    if (w < 2 || h < 2) return s;
    // Box-downsample, then separable DFT: rows, then columns.
    std::vector<double> re(std::size_t(w) * h), im(std::size_t(w) * h, 0.0);
    for (int r = 0; r < h; ++r)
        for (int col = 0; col < w; ++col) {
            double sum = 0;
            for (int dr = 0; dr < fy; ++dr)
                for (int dc = 0; dc < fx; ++dc)
                    sum += g.at(col * fx + dc, r * fy + dr);
            re[std::size_t(r) * w + col] = sum / (fx * fy);
        }
    auto dft1d = [](std::vector<double>& aRe, std::vector<double>& aIm,
                    int n, int stride, int offset) {
        std::vector<double> oRe(n), oIm(n), cosT(n), sinT(n);
        for (int i = 0; i < n; ++i) {
            cosT[i] = std::cos(-kTau * i / n);
            sinT[i] = std::sin(-kTau * i / n);
        }
        for (int k = 0; k < n; ++k) {
            double sr = 0, si = 0;
            for (int t = 0; t < n; ++t) {
                int idx = (k * t) % n;
                double vr = aRe[offset + t * stride];
                double vi = aIm[offset + t * stride];
                double cs = cosT[idx], sn = sinT[idx];
                sr += vr * cs - vi * sn;
                si += vr * sn + vi * cs;
            }
            oRe[k] = sr; oIm[k] = si;
        }
        for (int k = 0; k < n; ++k) {
            aRe[offset + k * stride] = oRe[k];
            aIm[offset + k * stride] = oIm[k];
        }
    };
    for (int r = 0; r < h; ++r) dft1d(re, im, w, 1, r * w);
    for (int col = 0; col < w; ++col) dft1d(re, im, h, w, col);
    double norm = double(w) * h;
    double magSum = 0, peak = 0;
    int peakX = 0, peakY = 0;
    std::vector<double> mags(re.size());
    for (int r = 0; r < h; ++r)
        for (int col = 0; col < w; ++col) {
            double m = std::hypot(re[std::size_t(r) * w + col],
                                  im[std::size_t(r) * w + col]) / norm;
            mags[std::size_t(r) * w + col] = m;
            magSum += m;
            if ((col != 0 || r != 0) && m > peak) {
                peak = m; peakX = col; peakY = r;
            }
        }
    s.ok = true;
    s.width = w; s.height = h;
    s.peakBinX = peakX > w / 2 ? peakX - w : peakX;
    s.peakBinY = peakY > h / 2 ? peakY - h : peakY;
    double spanX = g.x1 - g.x0, spanY = g.y1 - g.y0;
    s.peakCyclesX = spanX > 0 ? s.peakBinX / spanX * 2.0 : 0;
    s.peakCyclesY = spanY > 0 ? s.peakBinY / spanY * 2.0 : 0;
    // peakCycles are per 2 domain units (the nominal domain width), so a
    // grating with `scale` cycles across [-1,1] reports ~scale.
    s.peakMagnitude = peak;
    s.dcFraction = magSum > 0 ? mags[0] / magSum : 0;
    if (magSum > 0)
        for (double m : mags)
            if (m > 0) {
                double p = m / magSum;
                s.spectralEntropyBits -= p * std::log2(p);
            }
    double kx = spanX > 0 ? s.peakBinX / spanX : 0;
    double ky = spanY > 0 ? s.peakBinY / spanY : 0;
    double kMag = std::hypot(kx, ky);
    s.dominantAngleDeg = kMag > 0 ? std::atan2(ky, kx) * 180.0 / kPi : 0;
    s.dominantWavelength = kMag > 0 ? 1.0 / kMag : 0;
    return s;
}

// ------------------------------------------------------------------ curves
Vec2 epicyclePoint(std::span<const Epicycle17> terms, double u) noexcept {
    if (!finite(u)) return {};
    Vec2 p;
    for (const auto& t : terms) {
        if (!finite(t.radius) || !finite(t.freq) || !finite(t.phaseDeg))
            continue;
        double a = kTau * t.freq * u + t.phaseDeg * kPi / 180.0;
        p.x += t.radius * std::cos(a);
        p.y += t.radius * std::sin(a);
    }
    return p;
}
Vec2 harmonographPoint(const Harmonograph17& h, double tSec) noexcept {
    if (!finite(tSec) || tSec < 0) return {};
    double decay = std::exp(-std::max(0.0, h.damping) * tSec);
    auto term = [&](double a, double f, double pDeg) {
        return a * std::sin(kTau * f * tSec + pDeg * kPi / 180.0);
    };
    return {decay * (term(h.a1, h.f1, h.p1Deg) + term(h.a2, h.f2, h.p2Deg)),
            decay * (term(h.a3, h.f3, h.p3Deg) + term(h.a4, h.f4, h.p4Deg))};
}
Vec2 spirographPoint(double ringR, double wheelR, double penD,
                     double u) noexcept {
    if (!finite(ringR) || !finite(wheelR) || !finite(penD) || !finite(u) ||
        wheelR == 0)
        return {};
    double a = kTau * u;
    double ratio = (ringR - wheelR) / wheelR;
    return {(ringR - wheelR) * std::cos(a) + penD * std::cos(ratio * a),
            (ringR - wheelR) * std::sin(a) - penD * std::sin(ratio * a)};
}
std::vector<Vec2> phyllotaxisPoints(int n, double divergenceDeg) {
    std::vector<Vec2> out;
    if (n < 1 || n > kMaxPoints17 || !finite(divergenceDeg)) return out;
    out.reserve(std::size_t(n));
    for (int i = 0; i < n; ++i) {
        double r = std::sqrt((i + 0.5) / n);
        double a = i * divergenceDeg * kPi / 180.0;
        out.push_back({r * std::cos(a), r * std::sin(a)});
    }
    return out;
}
std::vector<Vec2> ifsPoints(std::span<const Affine17> maps, int n,
                            std::uint64_t seed, int burnIn) {
    std::vector<Vec2> out;
    if (maps.empty() || maps.size() > 64 || n < 1 || n > kMaxPoints17)
        return out;
    double totalW = 0;
    for (const auto& m : maps) {
        if (!finite(m.a) || !finite(m.b) || !finite(m.c) || !finite(m.d) ||
            !finite(m.e) || !finite(m.f) || !finite(m.weight) ||
            m.weight < 0)
            return out;
        totalW += m.weight;
    }
    if (!(totalW > 0)) return out;
    std::uint64_t s = seed;
    Vec2 p{0, 0};
    int burn = std::clamp(burnIn, 0, 100000);
    out.reserve(std::size_t(n));
    for (int i = 0; i < burn + n; ++i) {
        double pick = unitRand(s) * totalW;
        const Affine17* chosen = &maps.back();
        for (const auto& m : maps) {
            pick -= m.weight;
            if (pick <= 0) { chosen = &m; break; }
        }
        p = {chosen->a * p.x + chosen->b * p.y + chosen->e,
             chosen->c * p.x + chosen->d * p.y + chosen->f};
        if (!finite(p.x) || !finite(p.y)) return {};
        if (i >= burn) out.push_back(p);
    }
    return out;
}
std::vector<Affine17> sierpinskiMaps() {
    return {{0.5, 0, 0, 0.5, -0.5, -0.5, 1},
            {0.5, 0, 0, 0.5, 0.5, -0.5, 1},
            {0.5, 0, 0, 0.5, 0.0, 0.5, 1}};
}
std::vector<Affine17> barnsleyMaps() {
    // Classic fern conjugated by X = x/5, Y = y/10 - 0.5 (exact affine
    // change of coordinates), landing in roughly [-0.55,0.55]^2.
    return {{0, 0, 0, 0.16, 0, -0.42, 0.01},
            {0.85, 0.08, -0.02, 0.85, 0.04, 0.085, 0.85},
            {0.2, -0.52, 0.115, 0.22, -0.26, -0.23, 0.07},
            {-0.15, 0.56, 0.13, 0.24, 0.28, -0.336, 0.07}};
}

double polylineLength(std::span<const Vec2> pts, bool closed) noexcept {
    if (pts.size() < 2) return 0;
    double len = 0;
    std::size_t segs = closed ? pts.size() : pts.size() - 1;
    for (std::size_t i = 0; i < segs; ++i)
        len += distance17(pts[i], pts[(i + 1) % pts.size()]);
    return len;
}
Vec2 polylinePointAt(std::span<const Vec2> pts, double frac01,
                     bool closed) noexcept {
    if (pts.empty()) return {};
    if (pts.size() == 1) return pts[0];
    double total = polylineLength(pts, closed);
    if (!(total > 0)) return pts[0];
    double target = clamp01(frac01) * total;
    std::size_t segs = closed ? pts.size() : pts.size() - 1;
    double walked = 0;
    for (std::size_t i = 0; i < segs; ++i) {
        Vec2 a = pts[i], b = pts[(i + 1) % pts.size()];
        double segLen = distance17(a, b);
        if (segLen > 0 && walked + segLen >= target) {
            double t = (target - walked) / segLen;
            return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        }
        walked += segLen;
    }
    return closed ? pts[0] : pts.back();
}
Closest17 closestOnPolyline(std::span<const Vec2> pts, Vec2 p,
                            bool closed) noexcept {
    Closest17 best;
    best.distance = std::numeric_limits<double>::infinity();
    if (pts.empty() || !finite(p.x) || !finite(p.y)) {
        best.distance = 0;
        return best;
    }
    if (pts.size() == 1) {
        best.distance = distance17(p, pts[0]);
        best.point = pts[0];
        return best;
    }
    double total = polylineLength(pts, closed);
    std::size_t segs = closed ? pts.size() : pts.size() - 1;
    double walked = 0;
    for (std::size_t i = 0; i < segs; ++i) {
        Vec2 a = pts[i], b = pts[(i + 1) % pts.size()];
        Vec2 ab = b - a;
        double len2 = ab.x * ab.x + ab.y * ab.y;
        double segLen = std::sqrt(len2);
        double t = len2 > 0
                       ? clamp01(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) /
                                 len2)
                       : 0.0;
        Vec2 q{a.x + ab.x * t, a.y + ab.y * t};
        double d = distance17(p, q);
        if (d < best.distance) {
            best.distance = d;
            best.point = q;
            best.segment = int(i);
            best.arcFrac = total > 0 ? (walked + t * segLen) / total : 0.0;
        }
        walked += segLen;
    }
    return best;
}
std::vector<Vec2> resamplePolyline(std::span<const Vec2> pts, int n,
                                   bool closed) {
    std::vector<Vec2> out;
    if (pts.empty() || n < 1 || n > kMaxPoints17) return out;
    out.reserve(std::size_t(n));
    for (int i = 0; i < n; ++i) {
        double f = n > 1 ? double(i) / (closed ? n : n - 1) : 0.0;
        out.push_back(polylinePointAt(pts, f, closed));
    }
    return out;
}

// --------------------------------------------------------------- L-systems
std::vector<Issue> validateLSystem(const LSystem17& ls) {
    std::vector<Issue> v;
    if (ls.axiom.empty() || ls.axiom.size() > 4096)
        err(v, "axiom must be 1..4096 chars");
    if (ls.rules.size() > 64) err(v, "at most 64 rules");
    for (const auto& [sym, body] : ls.rules) {
        (void)sym;
        if (body.size() > 4096) err(v, "rule body too long");
    }
    if (ls.iterations < 0 || ls.iterations > 24)
        err(v, "iterations must be in [0,24]");
    if (!finite(ls.angleDeg) || std::abs(ls.angleDeg) > 360)
        err(v, "angleDeg out of range");
    if (!finite(ls.step) || ls.step <= 0 || ls.step > 100)
        err(v, "step must be in (0,100]");
    if (ls.drawSymbols.empty() || ls.drawSymbols.size() > 64)
        err(v, "drawSymbols must be 1..64 chars");
    return v;
}
LSystemResult17 runLSystem(const LSystem17& ls) {
    LSystemResult17 r;
    r.issues = validateLSystem(ls);
    if (hasErr(r.issues)) return r;
    std::string cur = ls.axiom;
    for (int it = 0; it < ls.iterations; ++it) {
        std::string next;
        next.reserve(std::min<std::size_t>(cur.size() * 4, kMaxLSystemChars));
        for (char ch : cur) {
            const std::string* body = nullptr;
            for (const auto& [sym, b] : ls.rules)
                if (sym == ch) { body = &b; break; }
            if (body) next += *body;
            else next += ch;
            if (next.size() > kMaxLSystemChars) {
                next.resize(kMaxLSystemChars);
                r.truncated = true;
                break;
            }
        }
        cur = std::move(next);
        if (r.truncated) break;
    }
    r.expanded = cur;
    // Turtle: start at origin heading +y.
    struct State { Vec2 pos; double headingDeg; };
    std::vector<State> stack;
    State st{{0, 0}, 90.0};
    r.boundsMin = r.boundsMax = {0, 0};
    auto grow = [&](Vec2 p) {
        r.boundsMin.x = std::min(r.boundsMin.x, p.x);
        r.boundsMin.y = std::min(r.boundsMin.y, p.y);
        r.boundsMax.x = std::max(r.boundsMax.x, p.x);
        r.boundsMax.y = std::max(r.boundsMax.y, p.y);
    };
    for (char ch : cur) {
        switch (ch) {
            case 'f': default: {
                bool draws = ch != 'f' &&
                             ls.drawSymbols.find(ch) != std::string::npos;
                if (!draws && ch != 'f') break;
                double a = st.headingDeg * kPi / 180.0;
                Vec2 np{st.pos.x + ls.step * std::cos(a),
                        st.pos.y + ls.step * std::sin(a)};
                if (draws) {
                    r.segments.push_back({st.pos, np});
                    r.totalLength += ls.step;
                }
                st.pos = np;
                grow(np);
                break;
            }
            case '+': st.headingDeg += ls.angleDeg; break;
            case '-': st.headingDeg -= ls.angleDeg; break;
            case '|': st.headingDeg += 180.0; break;
            case '[':
                stack.push_back(st);
                ++r.branchCount;
                r.maxDepth = std::max(r.maxDepth, int(stack.size()));
                break;
            case ']':
                if (!stack.empty()) {
                    st = stack.back();
                    stack.pop_back();
                }
                break;
        }
    }
    r.ok = true;
    return r;
}
bool lsystemPreset(std::string_view name, LSystem17& out) {
    if (name == "koch") {
        out = {"F", {{'F', "F+F-F-F+F"}}, 4, 90.0, 0.02};
    } else if (name == "dragon") {
        out = {"FX", {{'X', "X+YF+"}, {'Y', "-FX-Y"}}, 10, 90.0, 0.03};
    } else if (name == "plant") {
        out = {"X",
               {{'X', "F+[[X]-X]-F[-FX]+X"}, {'F', "FF"}},
               5, 25.0, 0.02};
    } else if (name == "sierpinski-arrowhead") {
        out = {"A", {{'A', "B-A-B"}, {'B', "A+B+A"}}, 6, 60.0, 0.02, "AB"};
    } else {
        return false;
    }
    return true;
}

// ------------------------------------------------------------------- bakes
std::vector<Vec2> projectLayout(const Layout13& layout, Plane17 plane,
                                double extentScale) {
    std::vector<Vec2> out;
    out.reserve(layout.size());
    if (layout.empty()) return out;
    auto coord = [&](const Vec3& p) {
        switch (plane) {
            case Plane17::XY: return Vec2{p.x, p.y};
            case Plane17::XZ: return Vec2{p.x, p.z};
            case Plane17::YZ: return Vec2{p.y, p.z};
        }
        return Vec2{p.x, p.y};
    };
    Vec2 lo = coord(layout[0].pos), hi = lo;
    for (const auto& f : layout) {
        Vec2 q = coord(f.pos);
        lo.x = std::min(lo.x, q.x); lo.y = std::min(lo.y, q.y);
        hi.x = std::max(hi.x, q.x); hi.y = std::max(hi.y, q.y);
    }
    Vec2 centre{(lo.x + hi.x) / 2, (lo.y + hi.y) / 2};
    double span = std::max(hi.x - lo.x, hi.y - lo.y);
    double scale = span > 0 ? 2.0 / span : 0.0;
    double ext = finite(extentScale) && extentScale > 0 ? extentScale : 1.0;
    for (const auto& f : layout) {
        Vec2 q = coord(f.pos);
        out.push_back({(q.x - centre.x) * scale * ext,
                       (q.y - centre.y) * scale * ext});
    }
    return out;
}
namespace {
bool bakeShapeOk(const Layout13& layout, int frames,
                 std::vector<Issue>& issues) {
    if (layout.empty()) err(issues, "layout is empty");
    if (int(layout.size()) > kMaxFixtures17)
        err(issues, "layout exceeds 8192 fixtures");
    if (frames < 1 || frames > kMaxFrames17)
        err(issues, "frames must be in [1,36000]");
    for (const auto& f : layout)
        if (!finite(f.pos.x) || !finite(f.pos.y) || !finite(f.pos.z)) {
            err(issues, "fixture position is not finite");
            break;
        }
    return !hasErr(issues);
}
Vec3 aimPointAt(Vec3 target, double orbitM, double speedHz,
                double tSec) noexcept {
    if (!(orbitM > 0)) return target;
    double a = kTau * speedHz * tSec;
    return {target.x + orbitM * std::cos(a), target.y,
            target.z + orbitM * std::sin(a)};
}
// Palette with stops sorted once (fx13::samplePalette re-sorts per call,
// which dominates bake cost); sampling matches its linear-blend semantics.
struct PreparedPalette {
    Palette13 stops;
    explicit PreparedPalette(const Palette13& p) : stops(p) {
        std::sort(stops.begin(), stops.end(),
                  [](const auto& a, const auto& b) { return a.at < b.at; });
    }
    std::array<double, 3> sample(double t) const noexcept {
        if (stops.empty()) return {0, 0, 0};
        if (t <= stops.front().at)
            return {stops.front().r, stops.front().g, stops.front().b};
        if (t >= stops.back().at)
            return {stops.back().r, stops.back().g, stops.back().b};
        for (std::size_t i = 1; i < stops.size(); ++i)
            if (t <= stops[i].at) {
                double span = stops[i].at - stops[i - 1].at;
                double f = span > 0 ? (t - stops[i - 1].at) / span : 0.0;
                return {stops[i - 1].r + (stops[i].r - stops[i - 1].r) * f,
                        stops[i - 1].g + (stops[i].g - stops[i - 1].g) * f,
                        stops[i - 1].b + (stops[i].b - stops[i - 1].b) * f};
            }
        return {stops.back().r, stops.back().g, stops.back().b};
    }
};
void writeCell(double* c, double dim, const PreparedPalette& palette,
               const fx13::Aim13& aim) {
    auto col = palette.sample(dim);
    c[0] = dim; c[1] = aim.pan; c[2] = aim.tilt;
    c[3] = clamp01(col[0]) * dim;
    c[4] = clamp01(col[1]) * dim;
    c[5] = clamp01(col[2]) * dim;
}
const std::vector<AttributeId>& bakeAttrs() {
    static const std::vector<AttributeId> a = {
        attr::Dimmer, attr::Pan, attr::Tilt,
        attr::Red, attr::Green, attr::Blue};
    return a;
}
} // namespace

BakeResult17 renderPatternBake(const Layout13& layout, int frames,
                               const PatternConfig17& cfg) {
    BakeResult17 r;
    r.issues = validatePattern(cfg);
    if (!bakeShapeOk(layout, frames, r.issues)) return r;
    if (hasErr(r.issues)) return r;
    const int nf = int(layout.size());
    std::vector<Vec2> pts = projectLayout(layout, cfg.plane, cfg.extentScale);
    std::vector<double> cells(std::size_t(frames) * nf * 6, 0.0);
    PreparedPalette palette(cfg.palette);
    // Aim is frame-invariant unless the target orbits; cache it (atan2
    // per cell would dominate the bake).
    std::vector<fx13::Aim13> aims(nf);
    if (!(cfg.aimOrbitM > 0))
        for (int i = 0; i < nf; ++i) aims[i] = fx13::aimAt(layout[i], cfg.aimTarget);
    for (int f = 0; f < frames; ++f) {
        double t = f / cfg.fps;
        if (cfg.aimOrbitM > 0) {
            Vec3 target =
                aimPointAt(cfg.aimTarget, cfg.aimOrbitM, cfg.speedHz, t);
            for (int i = 0; i < nf; ++i) aims[i] = fx13::aimAt(layout[i], target);
        }
        for (int i = 0; i < nf; ++i) {
            double dim = patternValue01(cfg, pts[i].x, pts[i].y, t);
            const auto& aim = aims[i];
            writeCell(&cells[(std::size_t(f) * nf + i) * 6], dim,
                      palette, aim);
        }
    }
    r.baked = fx9::makeBake(nf, bakeAttrs(), cfg.fps, std::move(cells));
    r.ok = true;
    return r;
}

std::vector<Issue> validateCurveConfig(const CurveConfig17& c) {
    std::vector<Issue> v;
    if (!finite(c.width) || c.width <= 0 || c.width > 4)
        err(v, "width must be in (0,4]");
    if (!finite(c.pulseWidth) || c.pulseWidth < 0 || c.pulseWidth > 1)
        err(v, "pulseWidth must be in [0,1]");
    if (!finite(c.pulseSpeedHz) || std::abs(c.pulseSpeedHz) > 60)
        err(v, "pulseSpeedHz out of range");
    if (!finite(c.floor01) || c.floor01 < 0 || c.floor01 > 1)
        err(v, "floor01 must be in [0,1]");
    if (!finite(c.extentScale) || c.extentScale <= 0 || c.extentScale > 16)
        err(v, "extentScale must be in (0,16]");
    if (!finite(c.fps) || c.fps <= 0 || c.fps > 240)
        err(v, "fps must be in (0,240]");
    if (!finite(c.aimTarget.x) || !finite(c.aimTarget.y) ||
        !finite(c.aimTarget.z))
        err(v, "aimTarget is not finite");
    paletteValid(c.palette, v);
    return v;
}
BakeResult17 renderCurveBake(const Layout13& layout, int frames,
                             std::span<const Vec2> curve,
                             const CurveConfig17& cfg) {
    BakeResult17 r;
    r.issues = validateCurveConfig(cfg);
    if (curve.size() < 2) err(r.issues, "curve needs at least 2 points");
    if (curve.size() > std::size_t(kMaxPoints17))
        err(r.issues, "curve exceeds 200000 points");
    for (const auto& p : curve)
        if (!finite(p.x) || !finite(p.y)) {
            err(r.issues, "curve point is not finite");
            break;
        }
    if (!bakeShapeOk(layout, frames, r.issues)) return r;
    if (hasErr(r.issues)) return r;
    const int nf = int(layout.size());
    std::vector<Vec2> pts = projectLayout(layout, cfg.plane, cfg.extentScale);
    // Per-fixture proximity is time-invariant; only the pulse moves.
    std::vector<double> glow(nf), arc(nf);
    for (int i = 0; i < nf; ++i) {
        Closest17 cl = closestOnPolyline(curve, pts[i], cfg.closed);
        double d = cl.distance / cfg.width;
        glow[i] = std::exp(-d * d);
        arc[i] = cl.arcFrac;
    }
    std::vector<double> cells(std::size_t(frames) * nf * 6, 0.0);
    PreparedPalette palette(cfg.palette);
    std::vector<fx13::Aim13> aims(nf);
    for (int i = 0; i < nf; ++i) aims[i] = fx13::aimAt(layout[i], cfg.aimTarget);
    for (int f = 0; f < frames; ++f) {
        double t = f / cfg.fps;
        double head = t * cfg.pulseSpeedHz;
        head -= std::floor(head);
        for (int i = 0; i < nf; ++i) {
            double pulse = 1.0;
            if (cfg.pulseWidth > 0) {
                double dd = std::abs(arc[i] - head);
                dd = std::min(dd, 1.0 - dd);  // circular arc distance
                double z = dd / cfg.pulseWidth;
                pulse = 0.3 + 0.7 * std::exp(-0.5 * z * z);
            }
            double dim = clamp01(cfg.floor01 +
                                 (1 - cfg.floor01) * glow[i] * pulse);
            writeCell(&cells[(std::size_t(f) * nf + i) * 6], dim,
                      palette, aims[i]);
        }
    }
    r.baked = fx9::makeBake(nf, bakeAttrs(), cfg.fps, std::move(cells));
    r.ok = true;
    return r;
}

fx9::BakedShow9 applyPatternMask(const fx9::BakedShow9& baked,
                                 const Layout13& layout,
                                 const PatternConfig17& cfg,
                                 double strength01) {
    fx9::BakedShow9 out = baked;
    if (baked.fixtureCount != int(layout.size()) || baked.frameCount < 1 ||
        hasErr(validatePattern(cfg)))
        return out;
    double strength = clamp01(strength01);
    if (strength == 0) return out;
    std::vector<Vec2> pts = projectLayout(layout, cfg.plane, cfg.extentScale);
    int cols[4] = {baked.attrColumn(attr::Dimmer), baked.attrColumn(attr::Red),
                   baked.attrColumn(attr::Green),
                   baked.attrColumn(attr::Blue)};
    std::size_t stride = baked.attributes.size();
    double fps = baked.fps > 0 ? baked.fps : cfg.fps;
    for (int f = 0; f < baked.frameCount; ++f) {
        double t = f / fps;
        for (int i = 0; i < baked.fixtureCount; ++i) {
            double mask = patternValue01(cfg, pts[i].x, pts[i].y, t);
            double factor = 1.0 - strength + strength * mask;
            double* base =
                &out.frames[(std::size_t(f) * baked.fixtureCount + i) * stride];
            for (int col : cols)
                if (col >= 0 && finite(base[col])) base[col] *= factor;
        }
    }
    out.hash = fx9::hashFrames(out.frames);
    return out;
}

TemporalAudit17 auditTemporal(const fx9::BakedShow9& baked, double deltaLimit,
                              double swingThreshold) {
    TemporalAudit17 a;
    a.deltaLimit = deltaLimit;
    int col = baked.attrColumn(attr::Dimmer);
    if (col < 0 || baked.frameCount < 1 || baked.fixtureCount < 1) return a;
    a.ok = true;
    std::size_t stride = baked.attributes.size();
    auto cell = [&](int f, int i) {
        return baked.frames[(std::size_t(f) * baked.fixtureCount + i) * stride +
                            col];
    };
    double deltaSum = 0;
    long long deltaCount = 0;
    std::vector<double> mean(baked.frameCount, 0.0);
    for (int f = 0; f < baked.frameCount; ++f) {
        double sum = 0;
        int cnt = 0;
        bool over = false;
        for (int i = 0; i < baked.fixtureCount; ++i) {
            double v = cell(f, i);
            if (!finite(v)) { ++a.nanCells; continue; }
            sum += v; ++cnt;
            if (f > 0 && finite(cell(f - 1, i))) {
                double d = std::abs(v - cell(f - 1, i));
                a.maxDelta = std::max(a.maxDelta, d);
                deltaSum += d;
                ++deltaCount;
                if (d > deltaLimit) over = true;
            }
        }
        mean[f] = cnt ? sum / cnt : 0.0;
        if (over) ++a.framesOverDelta;
    }
    a.meanAbsDelta = deltaCount ? deltaSum / double(deltaCount) : 0.0;
    // Flash estimate: direction reversals of the mean with enough swing
    // between turning points (hysteresis walk).
    if (baked.frameCount >= 3 && baked.fps > 0) {
        int reversals = 0;
        double anchor = mean[0], extreme = mean[0];
        int dir = 0;
        for (int f = 1; f < baked.frameCount; ++f) {
            double v = mean[f];
            if (dir == 0) {
                if (v - anchor > swingThreshold) { dir = 1; extreme = v; }
                else if (anchor - v > swingThreshold) { dir = -1; extreme = v; }
            } else if (dir == 1) {
                extreme = std::max(extreme, v);
                if (extreme - v > swingThreshold) {
                    ++reversals; dir = -1; anchor = extreme; extreme = v;
                }
            } else {
                extreme = std::min(extreme, v);
                if (v - extreme > swingThreshold) {
                    ++reversals; dir = 1; anchor = extreme; extreme = v;
                }
            }
        }
        double duration = baked.frameCount / baked.fps;
        // Two reversals make one full flash cycle.
        a.flashEstimateHz = duration > 0 ? reversals / 2.0 / duration : 0.0;
    }
    return a;
}

// ------------------------------------------------------- presets/text/AI
std::vector<PatternConfig17> patternPresets() {
    std::vector<PatternConfig17> out;
    auto base = [](const char* name, FieldKind17 kind) {
        PatternConfig17 c;
        c.name = name;
        c.kind = kind;
        return c;
    };
    {
        auto c = base("Double Slit", FieldKind17::Interference);
        c.modeA = 2; c.scale = 4; c.sourceSep = 1.1; c.speedHz = 0.15;
        out.push_back(c);
    }
    {
        auto c = base("Chladni Plate", FieldKind17::Chladni);
        c.modeA = 4; c.modeB = 3; c.speedHz = 0.05;
        c.contourCount = 6; c.contourWidth = 0.55;
        c.palette = {{0, 0.01, 0.01, 0.03}, {0.6, 0.75, 0.65, 0.45},
                     {1, 1, 0.97, 0.88}};
        out.push_back(c);
    }
    {
        auto c = base("Moire Veil", FieldKind17::Moire);
        c.scale = 14; c.rotationDeg = 7; c.speedHz = 0.08;
        out.push_back(c);
    }
    {
        auto c = base("Quasicrystal", FieldKind17::Quasicrystal);
        c.scale = 5; c.speedHz = 0.06; c.threshold = 0.55; c.softness = 0.12;
        out.push_back(c);
    }
    {
        auto c = base("Lava Field", FieldKind17::Metaballs);
        c.modeA = 7; c.speedHz = 0.12; c.seed = 42;
        c.palette = {{0, 0.05, 0, 0}, {0.5, 0.85, 0.25, 0.02},
                     {1, 1, 0.8, 0.3}};
        out.push_back(c);
    }
    {
        auto c = base("Gyroid Bloom", FieldKind17::Gyroid);
        c.scale = 2.2; c.speedHz = 0.1; c.contourCount = 4;
        c.contourWidth = 0.4;
        out.push_back(c);
    }
    {
        auto c = base("Julia Drift", FieldKind17::FractalJulia);
        c.scale = 1.0; c.speedHz = 0.03; c.maxIter = 128;
        c.palette = {{0, 0.02, 0.02, 0.12}, {0.45, 0.35, 0.1, 0.75},
                     {0.8, 0.95, 0.45, 0.15}, {1, 1, 0.95, 0.8}};
        out.push_back(c);
    }
    {
        auto c = base("Truchet Maze", FieldKind17::Truchet);
        c.scale = 8; c.speedHz = 0; c.seed = 7;
        out.push_back(c);
    }
    {
        auto c = base("Membrane Modes", FieldKind17::StandingWave);
        c.modeA = 3; c.modeB = 2; c.speedHz = 0.25;
        out.push_back(c);
    }
    return out;
}
bool patternPresetByName(std::string_view name, PatternConfig17& out) {
    for (const auto& p : patternPresets())
        if (p.name == name) { out = p; return true; }
    return false;
}

std::string patternToText(const PatternConfig17& c) {
    std::string out = "lumen-fx17-pattern 1\n";
    out += "name " + c.name + "\n";
    out += "kind " + std::string(fieldKindName(c.kind)) + "\n";
    out += "scale " + num(c.scale) + "\n";
    out += "rotationDeg " + num(c.rotationDeg) + "\n";
    out += "phase " + num(c.phase) + "\n";
    out += "speedHz " + num(c.speedHz) + "\n";
    out += "seed " + std::to_string(c.seed) + "\n";
    out += "modeA " + std::to_string(c.modeA) + "\n";
    out += "modeB " + std::to_string(c.modeB) + "\n";
    out += "sourceSep " + num(c.sourceSep) + "\n";
    out += "julia " + num(c.juliaRe) + " " + num(c.juliaIm) + "\n";
    out += "maxIter " + std::to_string(c.maxIter) + "\n";
    out += "threshold " + num(c.threshold) + "\n";
    out += "softness " + num(c.softness) + "\n";
    out += "gamma " + num(c.gamma) + "\n";
    out += std::string("invert ") + (c.invert ? "1" : "0") + "\n";
    out += "contourCount " + std::to_string(c.contourCount) + "\n";
    out += "contourWidth " + num(c.contourWidth) + "\n";
    out += "plane " + std::string(planeName(c.plane)) + "\n";
    out += "extentScale " + num(c.extentScale) + "\n";
    out += "fps " + num(c.fps) + "\n";
    out += "aimTarget " + num(c.aimTarget.x) + " " + num(c.aimTarget.y) +
           " " + num(c.aimTarget.z) + "\n";
    out += "aimOrbitM " + num(c.aimOrbitM) + "\n";
    for (const auto& s : c.palette)
        out += "stop " + num(s.at) + " " + num(s.r) + " " + num(s.g) + " " +
               num(s.b) + "\n";
    return out;
}
bool patternFromText(std::string_view text, PatternConfig17& out,
                     std::vector<Issue>* issues) {
    PatternConfig17 tmp;
    tmp.palette.clear();
    bool header = false, haveName = false, haveKind = false;
    auto fail = [&](const char* m) {
        if (issues) err(*issues, m);
        return false;
    };
    for (std::string_view line : splitLines(text)) {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        if (!header) {
            if (line != "lumen-fx17-pattern 1")
                return fail("bad pattern header");
            header = true;
            continue;
        }
        std::size_t sp = line.find(' ');
        std::string_view key = line.substr(0, sp);
        std::string_view val =
            sp == std::string_view::npos ? "" : line.substr(sp + 1);
        double d;
        long long iv;
        if (key == "name") { tmp.name = std::string(val); haveName = true; }
        else if (key == "kind" && fieldKindFromName(val, tmp.kind))
            haveKind = true;
        else if (key == "scale" && parseDouble(val, d)) tmp.scale = d;
        else if (key == "rotationDeg" && parseDouble(val, d))
            tmp.rotationDeg = d;
        else if (key == "phase" && parseDouble(val, d)) tmp.phase = d;
        else if (key == "speedHz" && parseDouble(val, d)) tmp.speedHz = d;
        else if (key == "seed" && parseU64(val, tmp.seed)) {}
        else if (key == "modeA" && parseInt(val, iv)) tmp.modeA = int(iv);
        else if (key == "modeB" && parseInt(val, iv)) tmp.modeB = int(iv);
        else if (key == "sourceSep" && parseDouble(val, d)) tmp.sourceSep = d;
        else if (key == "julia") {
            auto w = splitWords(val);
            if (w.size() != 2 || !parseDouble(w[0], tmp.juliaRe) ||
                !parseDouble(w[1], tmp.juliaIm))
                return fail("malformed julia line");
        } else if (key == "maxIter" && parseInt(val, iv))
            tmp.maxIter = int(iv);
        else if (key == "threshold" && parseDouble(val, d)) tmp.threshold = d;
        else if (key == "softness" && parseDouble(val, d)) tmp.softness = d;
        else if (key == "gamma" && parseDouble(val, d)) tmp.gamma = d;
        else if (key == "invert" && (val == "0" || val == "1"))
            tmp.invert = val == "1";
        else if (key == "contourCount" && parseInt(val, iv))
            tmp.contourCount = int(iv);
        else if (key == "contourWidth" && parseDouble(val, d))
            tmp.contourWidth = d;
        else if (key == "plane" && planeFromName(val, tmp.plane)) {}
        else if (key == "extentScale" && parseDouble(val, d))
            tmp.extentScale = d;
        else if (key == "fps" && parseDouble(val, d)) tmp.fps = d;
        else if (key == "aimTarget") {
            auto w = splitWords(val);
            if (w.size() != 3 || !parseDouble(w[0], tmp.aimTarget.x) ||
                !parseDouble(w[1], tmp.aimTarget.y) ||
                !parseDouble(w[2], tmp.aimTarget.z))
                return fail("malformed aimTarget line");
        } else if (key == "aimOrbitM" && parseDouble(val, d))
            tmp.aimOrbitM = d;
        else if (key == "stop") {
            auto w = splitWords(val);
            fx13::PaletteStop13 s;
            if (w.size() != 4 || !parseDouble(w[0], s.at) ||
                !parseDouble(w[1], s.r) || !parseDouble(w[2], s.g) ||
                !parseDouble(w[3], s.b))
                return fail("malformed stop line");
            tmp.palette.push_back(s);
        } else
            return fail("unknown or malformed pattern line");
    }
    if (!header || !haveName || !haveKind)
        return fail("incomplete pattern text");
    auto v = validatePattern(tmp);
    if (hasErr(v)) {
        if (issues) issues->insert(issues->end(), v.begin(), v.end());
        return false;
    }
    out = tmp;
    return true;
}
std::string sourcesToText(std::span<const WaveSource17> sources) {
    std::string out = "lumen-fx17-sources 1\n";
    for (const auto& s : sources)
        out += "source " + num(s.pos.x) + " " + num(s.pos.y) + " " +
               num(s.amplitude) + " " + num(s.wavelength) + " " +
               num(s.phase) + " " + num(s.speedHz) + " " + num(s.decay) +
               "\n";
    return out;
}
bool sourcesFromText(std::string_view text, std::vector<WaveSource17>& out,
                     std::vector<Issue>* issues) {
    std::vector<WaveSource17> tmp;
    bool header = false;
    auto fail = [&](const char* m) {
        if (issues) err(*issues, m);
        return false;
    };
    for (std::string_view line : splitLines(text)) {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        if (!header) {
            if (line != "lumen-fx17-sources 1")
                return fail("bad sources header");
            header = true;
            continue;
        }
        auto w = splitWords(line);
        WaveSource17 s;
        if (w.size() != 8 || w[0] != "source" ||
            !parseDouble(w[1], s.pos.x) || !parseDouble(w[2], s.pos.y) ||
            !parseDouble(w[3], s.amplitude) ||
            !parseDouble(w[4], s.wavelength) || !parseDouble(w[5], s.phase) ||
            !parseDouble(w[6], s.speedHz) || !parseDouble(w[7], s.decay))
            return fail("malformed source line");
        tmp.push_back(s);
    }
    if (!header) return fail("incomplete sources text");
    auto v = validateSources(tmp);
    if (hasErr(v)) {
        if (issues) issues->insert(issues->end(), v.begin(), v.end());
        return false;
    }
    out = tmp;
    return true;
}

PatternSuggestion17 suggestPattern(std::string_view intent, double energy,
                                   const fx2::TeachLog* teach) {
    PatternSuggestion17 s;
    double e = clamp01(finite(energy) ? energy : 0.5);
    auto has = [&](std::string_view w) { return containsCi(intent, w); };
    const char* preset = "Double Slit";
    if (has("chladni") || has("sabbia") || has("sand") || has("plate") ||
        has("nodal")) {
        preset = "Chladni Plate";
        s.confidence = 0.88;
        s.rationale = "nodal sand figures read as structure, not noise: "
                      "contour bands trace the plate modes";
    } else if (has("frattale") || has("fractal") || has("julia") ||
               has("mandelbrot") || has("infinito") || has("infinite")) {
        preset = "Julia Drift";
        s.confidence = 0.87;
        s.rationale = "escape-time detail rewards a slow constant orbit; "
                      "fast motion would smear the filaments";
    } else if (has("moire") || has("velo") || has("veil") || has("griglia") ||
               has("grating")) {
        preset = "Moire Veil";
        s.confidence = 0.84;
        s.rationale = "two fine gratings beat into large slow waves — "
                      "check the rig pitch against the grating scale";
    } else if (has("cristallo") || has("crystal") || has("quasi") ||
               has("simmetria") || has("symmetry")) {
        preset = "Quasicrystal";
        s.confidence = 0.83;
        s.rationale = "five-axis order without a period: symmetric but "
                      "never exactly repeating across the rig";
    } else if (has("lava") || has("bolle") || has("blob") || has("liquido") ||
               has("liquid") || has("metaball")) {
        preset = "Lava Field";
        s.confidence = 0.85;
        s.rationale = "implicit blobs merge and split smoothly, which "
                      "suits slow liquid looks";
    } else if (has("labirinto") || has("maze") || has("truchet") ||
               has("piastrelle") || has("tiles")) {
        preset = "Truchet Maze";
        s.confidence = 0.84;
        s.rationale = "quarter-arc tiles make a maze from one seeded "
                      "coin flip per cell";
    } else if (has("giroide") || has("gyroid") || has("organico") ||
               has("organic") || has("corallo") || has("coral")) {
        preset = "Gyroid Bloom";
        s.confidence = 0.82;
        s.rationale = "a minimal-surface slice gives organic channels "
                      "that morph as the phase advances";
    } else if (has("membrana") || has("membrane") || has("tamburo") ||
               has("drum") || has("vibra")) {
        preset = "Membrane Modes";
        s.confidence = 0.82;
        s.rationale = "standing modes pulse in place — energy without "
                      "travel, good under a held chord";
    } else if (has("onda") || has("wave") || has("interferenz") ||
               has("acqua") || has("water") || has("ripple")) {
        preset = "Double Slit";
        s.confidence = 0.86;
        s.rationale = "coherent sources draw true interference fringes; "
                      "separation sets the fringe spacing";
    } else {
        preset = e > 0.65 ? "Quasicrystal" : "Double Slit";
        s.confidence = 0.6;
        s.rationale = "no pattern keyword matched; starting from a "
                      "readable interference field";
    }
    (void)patternPresetByName(preset, s.config);
    s.presetName = preset;
    s.kind = s.config.kind;
    // Energy nudges tempo and density, bounded so presets stay themselves.
    s.config.speedHz *= 0.5 + e;
    s.config.scale *= 0.85 + 0.3 * e;
    if (teach) s.confidence += teach->bias();
    s.confidence = clampd(s.confidence, 0.05, 0.98);
    return s;
}
std::string explainPattern(const PatternConfig17& c) {
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "%s: %s field, scale %.2f, rotation %.1f deg, speed "
                  "%.3f Hz, modes %d/%d, threshold %.2f, gamma %.2f, "
                  "%d contour bands, plane %s.",
                  c.name.c_str(), std::string(fieldKindName(c.kind)).c_str(),
                  c.scale, c.rotationDeg, c.speedHz, c.modeA, c.modeB,
                  c.threshold, c.gamma, c.contourCount,
                  std::string(planeName(c.plane)).c_str());
    return buf;
}
std::string explainStats(const FieldStats17& s) {
    if (!s.ok) return "field stats unavailable (empty grid)";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "field %.3f..%.3f mean %.3f rms %.3f coverage %.1f%%, "
                  "entropy %.2f bits, %d maxima / %d minima, symmetry "
                  "error x %.4f y %.4f.",
                  s.min, s.max, s.mean, s.rms, s.coverage * 100,
                  s.entropyBits, s.localMaxima, s.localMinima,
                  s.symmetryErrorX, s.symmetryErrorY);
    return buf;
}
std::string explainSpectrum(const Spectrum17& s) {
    if (!s.ok) return "spectrum unavailable (grid too small)";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "dominant wavevector bin (%d,%d), wavelength %.3f domain "
                  "units at %.1f deg, peak magnitude %.3f, DC fraction "
                  "%.2f, spectral entropy %.2f bits.",
                  s.peakBinX, s.peakBinY, s.dominantWavelength,
                  s.dominantAngleDeg, s.peakMagnitude, s.dcFraction,
                  s.spectralEntropyBits);
    return buf;
}
std::string explainAudit(const TemporalAudit17& a) {
    if (!a.ok) return "temporal audit unavailable (no dimmer column)";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "max frame jump %.3f, mean |delta| %.4f, %d frames over "
                  "%.2f, flash estimate %.2f Hz (model estimate, not a "
                  "photosafety claim), %d NaN cells.",
                  a.maxDelta, a.meanAbsDelta, a.framesOverDelta, a.deltaLimit,
                  a.flashEstimateHz, a.nanCells);
    return buf;
}

} // namespace lumen::fx17
