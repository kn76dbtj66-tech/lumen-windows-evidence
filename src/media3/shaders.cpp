// LUMEN media3 — generative shaders depth (CPU). See shaders.hpp.
#include "lumen/media3/shaders.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <sstream>

namespace lumen::media3 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double fract(double v) { return v - std::floor(v); }
double smoothstep(double a, double b, double x) {
    double t = clamp01((x - a) / std::max(1e-12, b - a));
    return t * t * (3 - 2 * t);
}
std::uint64_t hash64(std::uint64_t x) {
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}
double hashCell(long long ix, long long iy, std::uint64_t seed) {
    std::uint64_t h = hash64(seed ^ hash64(std::uint64_t(ix * 0x9e3779b97f4a7c15ull) ^
                                           std::uint64_t(iy + 0x1234567ll)));
    return double(h >> 11) / double(1ull << 53);
}
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string esc(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '%' || c == '|' || c == ',' || c == '\n') {
            char buf[4]; std::snprintf(buf, sizeof buf, "%%%02X", c); out += buf;
        } else out += char(c);
    }
    return out;
}
std::string unesc(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            try { out += char(std::stoi(s.substr(i + 1, 2), nullptr, 16)); i += 2; continue; }
            catch (...) {}
        }
        out += s[i];
    }
    return out;
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur += c; }
    out.push_back(cur);
    return out;
}
ledvideo::Pixel scalePixel(ledvideo::Pixel p, double k) {
    auto ch = [&](std::uint8_t c) {
        return std::uint8_t(std::clamp(std::lround(c * k), 0L, 255L));
    };
    return {ch(p.r), ch(p.g), ch(p.b), p.a};
}
} // namespace

// ---- generators ---------------------------------------------------------------
std::string toString(GenKind k) {
    switch (k) {
    case GenKind::JuliaFractal: return "julia";
    case GenKind::TruchetTiles: return "truchet";
    case GenKind::TopoContours: return "topo";
    case GenKind::CircuitTraces: return "circuit";
    case GenKind::HalftoneField: return "halftone";
    case GenKind::Interference: return "interference";
    case GenKind::MoireGrid: return "moire";
    case GenKind::FlowField: return "flowfield";
    case GenKind::CrystalCells: return "crystal";
    case GenKind::PulseMatrix: return "pulse-matrix";
    }
    return "julia";
}
std::optional<GenKind> genFromString(const std::string& s) {
    std::string v = lower(s);
    for (auto k : allGenKinds()) if (toString(k) == v) return k;
    if (v == "fractal") return GenKind::JuliaFractal;
    if (v == "pulse") return GenKind::PulseMatrix;
    return std::nullopt;
}
std::vector<GenKind> allGenKinds() {
    return {GenKind::JuliaFractal, GenKind::TruchetTiles, GenKind::TopoContours,
            GenKind::CircuitTraces, GenKind::HalftoneField, GenKind::Interference,
            GenKind::MoireGrid, GenKind::FlowField, GenKind::CrystalCells,
            GenKind::PulseMatrix};
}
bool genIsAudioReactive(GenKind k) {
    return k == GenKind::HalftoneField || k == GenKind::PulseMatrix ||
           k == GenKind::Interference;
}

GenParams GenParams::clamped() const {
    GenParams p = *this;
    p.base = base.clamped();
    p.detail = clamp01(detail);
    p.contrast = std::clamp(contrast, 0.0, 3.0);
    p.warp = clamp01(warp);
    p.symmetry = std::clamp(symmetry, 1, 12);
    return p;
}
std::string GenParams::serialize() const {
    std::ostringstream o;
    o << base.serialize() << ";detail=" << detail << ";contrast=" << contrast
      << ";warp=" << warp << ";symmetry=" << symmetry << ";invert=" << (invert ? 1 : 0);
    return o.str();
}
GenParams GenParams::deserialize(const std::string& s) {
    GenParams p;
    p.base = ShaderParams::deserialize(s); // tolerant: ignores our extra keys
    for (auto& kv : split(s, ';')) {
        auto eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
        auto num = [&](double d) { try { return std::stod(v); } catch (...) { return d; } };
        if (k == "detail") p.detail = num(p.detail);
        else if (k == "contrast") p.contrast = num(p.contrast);
        else if (k == "warp") p.warp = num(p.warp);
        else if (k == "symmetry") p.symmetry = int(num(p.symmetry));
        else if (k == "invert") p.invert = num(0) != 0;
    }
    return p.clamped();
}

namespace {
// Palette coordinate + brightness for one pixel. p is aspect-corrected,
// centred, rotated, symmetry-folded, warped coordinates (~ -1..1).
struct Shade { double t = 0, bright = 1; };
Shade shadeGen(GenKind kind, double px, double py, double u, double v,
               double time, const GenParams& P) {
    const auto& B = P.base;
    double t = time * B.speed;
    double scale = B.scale;
    int octaves = 2 + int(std::lround(P.detail * 5));
    switch (kind) {
    case GenKind::JuliaFractal: {
        double zx = px * 1.5 / scale, zy = py * 1.5 / scale;
        double ang = t * 0.25 + double(B.seed % 628) / 100.0;
        double cx = 0.7885 * std::cos(ang) * (0.55 + 0.45 * B.complexity);
        double cy = 0.7885 * std::sin(ang) * (0.55 + 0.45 * B.complexity);
        int maxIter = 40 + int(P.detail * 80);
        double iter = maxIter;
        for (int i = 0; i < maxIter; ++i) {
            double x2 = zx * zx, y2 = zy * zy;
            if (x2 + y2 > 4) { iter = i + 1 - std::log2(std::log2(x2 + y2)); break; }
            zy = 2 * zx * zy + cy; zx = x2 - y2 + cx;
        }
        double k = clamp01(iter / maxIter);
        return {fract(k * 2.5 + t * 0.02), 0.25 + 0.75 * std::pow(k, 0.6)};
    }
    case GenKind::TruchetTiles: {
        double g = 6 * scale;
        double gx = (u + t * 0.02) * g, gy = v * g;
        long long ix = (long long)std::floor(gx), iy = (long long)std::floor(gy);
        double fx = fract(gx), fy = fract(gy);
        if (hashCell(ix, iy, B.seed) < 0.5) fx = 1 - fx; // tile rotation
        double d1 = std::abs(std::hypot(fx, fy) - 0.5);
        double d2 = std::abs(std::hypot(fx - 1, fy - 1) - 0.5);
        double d = std::min(d1, d2);
        double line = 1 - smoothstep(0.06, 0.14 + 0.1 * B.complexity, d);
        double cell = hashCell(ix, iy, B.seed + 7);
        return {fract(cell * 0.6 + line * 0.35 + t * 0.01), 0.3 + 0.7 * line};
    }
    case GenKind::TopoContours: {
        double h = media2::fbm(px * 2.2 * scale + t * 0.05,
                               py * 2.2 * scale - t * 0.03, octaves, B.seed);
        double levels = 8 + B.complexity * 24;
        double f = fract(h * levels);
        double line = 1 - smoothstep(0.0, 0.12, std::min(f, 1 - f));
        double major = 1 - smoothstep(0.0, 0.05, std::min(fract(h * levels / 5),
                                                          1 - fract(h * levels / 5)));
        return {h, 0.35 + 0.45 * line + 0.35 * major};
    }
    case GenKind::CircuitTraces: {
        double g = 10 * scale;
        double gx = u * g, gy = v * g;
        long long ix = (long long)std::floor(gx), iy = (long long)std::floor(gy);
        double fx = fract(gx), fy = fract(gy);
        double hCell = hashCell(ix, iy, B.seed);
        double trace = 0;
        if (hCell < 0.45) trace = 1 - smoothstep(0.03, 0.09, std::abs(fy - 0.5));
        else if (hCell < 0.9) trace = 1 - smoothstep(0.03, 0.09, std::abs(fx - 0.5));
        double node = 1 - smoothstep(0.08, 0.16, std::hypot(fx - 0.5, fy - 0.5));
        if (hCell >= 0.9) trace = std::max(trace, node);
        double pulse = 0.5 + 0.5 * std::sin((gx + gy) * 1.5 - t * 6);
        return {fract(0.55 + 0.3 * pulse * trace), 0.12 + trace * (0.45 + 0.55 * pulse)};
    }
    case GenKind::HalftoneField: {
        double g = (14 + B.complexity * 26) * scale;
        double gx = u * g, gy = v * g;
        double cx = std::floor(gx) + 0.5, cy = std::floor(gy) + 0.5;
        double field = media2::fbm(cx / g * 4 + t * 0.1, cy / g * 4, octaves, B.seed);
        field = clamp01(field * (0.7 + 0.8 * B.audioLevel) +
                        0.25 * (1 - std::hypot(u - B.centerX, v - B.centerY)));
        double radius = 0.48 * field;
        double d = std::hypot(gx - cx, gy - cy);
        double dot = 1 - smoothstep(radius - 0.04, radius + 0.04, d);
        return {fract(field + t * 0.02), 0.08 + 0.92 * dot};
    }
    case GenKind::Interference: {
        double sum = 0;
        for (int i = 0; i < 3; ++i) {
            double a = t * (0.3 + 0.17 * i) + i * 2.094;
            double sx = 0.7 * std::cos(a), sy = 0.7 * std::sin(a);
            double d = std::hypot(px - sx, py - sy);
            sum += std::sin(d * (18 + 22 * B.complexity) * scale - t * 4 *
                            (1 + B.audioLevel));
        }
        double k = sum / 3 * 0.5 + 0.5;
        return {k, 0.3 + 0.7 * std::pow(k, 1.5)};
    }
    case GenKind::MoireGrid: {
        double f = (30 + 60 * B.complexity) * scale;
        double a1 = t * 0.05, a2 = -t * 0.04 + 0.35;
        double g1 = 0.5 + 0.5 * std::sin((px * std::cos(a1) + py * std::sin(a1)) * f);
        double g2 = 0.5 + 0.5 * std::sin((px * std::cos(a2) + py * std::sin(a2)) * f * 1.03);
        double k = g1 * g2;
        return {fract(k + t * 0.01), 0.2 + 0.8 * k};
    }
    case GenKind::FlowField: {
        double ang = media2::fbm(px * 1.8 * scale + t * 0.04,
                                 py * 1.8 * scale, octaves, B.seed) * kPi * 4;
        double along = px * std::cos(ang) + py * std::sin(ang);
        double across = -px * std::sin(ang) + py * std::cos(ang);
        double streak = 0.5 + 0.5 * std::sin(across * (40 + 60 * B.complexity) * scale +
                                             std::sin(along * 6 - t * 2) * 2);
        double glow = std::pow(streak, 3);
        return {fract(ang / (kPi * 4) + t * 0.01), 0.25 + 0.75 * glow};
    }
    case GenKind::CrystalCells: {
        double g = (5 + B.complexity * 9) * scale;
        double gx = u * g + t * 0.03, gy = v * g;
        long long ix = (long long)std::floor(gx), iy = (long long)std::floor(gy);
        double f1 = 1e9, f2 = 1e9, cellId = 0;
        for (long long dy = -1; dy <= 1; ++dy)
            for (long long dx = -1; dx <= 1; ++dx) {
                double hx = hashCell(ix + dx, iy + dy, B.seed);
                double hy = hashCell(ix + dx, iy + dy, B.seed + 99);
                double d = std::hypot(ix + dx + hx - gx, iy + dy + hy - gy);
                if (d < f1) { f2 = f1; f1 = d; cellId = hx; }
                else if (d < f2) f2 = d;
            }
        double edge = 1 - smoothstep(0.0, 0.12, f2 - f1);
        return {fract(cellId * 0.8 + f1 * 0.25), 0.3 + 0.55 * (1 - clamp01(f1)) + 0.45 * edge};
    }
    case GenKind::PulseMatrix: {
        double g = (8 + B.complexity * 16) * scale;
        double gx = u * g, gy = v * g;
        long long ix = (long long)std::floor(gx), iy = (long long)std::floor(gy);
        double fx = fract(gx) - 0.5, fy = fract(gy) - 0.5;
        double distC = std::hypot((ix + 0.5) / g - B.centerX, (iy + 0.5) / g - B.centerY);
        double phase = fract(t * 0.5 - distC * 2.2 - B.beatPhase);
        double pulse = std::pow(1 - phase, 3) * (0.45 + 0.85 * B.audioLevel);
        int band = int(std::clamp((ix + 0.5) / g, 0.0, 0.999) * 8);
        pulse *= 0.55 + 0.9 * B.bands[size_t(band)];
        double box = 1 - smoothstep(0.32, 0.46, std::max(std::abs(fx), std::abs(fy)));
        double cell = hashCell(ix, iy, B.seed);
        return {fract(distC * 1.6 + cell * 0.15), 0.06 + box * clamp01(pulse)};
    }
    }
    return {};
}
ledvideo::Pixel genPixel(GenKind kind, int x, int y, int w, int h, double time,
                         const GenParams& P, const Palette& palette) {
    double u = (x + 0.5) / w, v = (y + 0.5) / h;
    double aspect = double(w) / h;
    double px = (u - P.base.centerX) * 2 * aspect;
    double py = (v - P.base.centerY) * 2;
    double rot = P.base.rotationDeg * kPi / 180;
    if (rot != 0) {
        double c = std::cos(rot), s = std::sin(rot);
        double nx = px * c - py * s, ny = px * s + py * c;
        px = nx; py = ny;
    }
    if (P.symmetry > 1) {
        double r = std::hypot(px, py), a = std::atan2(py, px);
        double sector = 2 * kPi / P.symmetry;
        a = std::abs(fract(a / sector + 0.5) - 0.5) * sector;
        px = r * std::cos(a); py = r * std::sin(a);
    }
    if (P.warp > 0) {
        double wx = media2::fbm(px * 1.5 + 5.2, py * 1.5 + 1.3, 3, P.base.seed + 3) - 0.5;
        double wy = media2::fbm(px * 1.5 - 2.7, py * 1.5 + 8.1, 3, P.base.seed + 5) - 0.5;
        px += wx * P.warp * 1.2; py += wy * P.warp * 1.2;
    }
    Shade sh = shadeGen(kind, px, py, u, v, time, P);
    double tc = fract(sh.t + P.base.hueShift);
    if (P.invert) tc = 1 - tc;
    double bright = clamp01((sh.bright - 0.5) * P.contrast + 0.5) * P.base.intensity;
    return scalePixel(palette.sample(tc), bright);
}
} // namespace

ledvideo::Frame renderGen(GenKind kind, int width, int height, double timeSec,
                          const GenParams& params) {
    return renderGenTiled(kind, width, height, timeSec, params, 0);
}
ledvideo::Frame renderGenTiled(GenKind kind, int width, int height, double timeSec,
                               const GenParams& params, int tile) {
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) return {};
    GenParams P = params.clamped();
    Palette palette = media2::paletteByName(P.base.palette);
    ledvideo::Frame frame(width, height);
    int step = tile > 0 ? tile : std::max(width, height);
    for (int ty = 0; ty < height; ty += step)
        for (int tx = 0; tx < width; tx += step)
            for (int y = ty; y < std::min(height, ty + step); ++y)
                for (int x = tx; x < std::min(width, tx + step); ++x)
                    frame.set(x, y, genPixel(kind, x, y, width, height, timeSec, P, palette));
    frame.sourceId = "gen:" + toString(kind);
    return frame;
}
ledvideo::Frame renderGenPreview(GenKind kind, int width, int height, double timeSec,
                                 const GenParams& params, int maxDim) {
    if (width <= 0 || height <= 0 || maxDim <= 0) return {};
    double k = std::min(1.0, double(maxDim) / std::max(width, height));
    return renderGen(kind, std::max(1, int(std::lround(width * k))),
                     std::max(1, int(std::lround(height * k))), timeSec, params);
}

// ---- simulations -----------------------------------------------------------------
ReactionDiffusion::ReactionDiffusion(int width, int height, std::uint64_t seed)
    : w_(std::clamp(width, 8, 512)), h_(std::clamp(height, 8, 512)) {
    reset(seed);
}
void ReactionDiffusion::reset(std::uint64_t seed) {
    u_.assign(size_t(w_ * h_), 1.0);
    v_.assign(size_t(w_ * h_), 0.0);
    gen_ = 0;
    for (int i = 0; i < 14; ++i) {
        int cx = int(hashCell(i, 1, seed) * w_), cy = int(hashCell(i, 2, seed) * h_);
        seedBlob(cx, cy, 2 + int(hashCell(i, 3, seed) * 4));
    }
}
void ReactionDiffusion::seedBlob(int cx, int cy, int radius) {
    for (int y = cy - radius; y <= cy + radius; ++y)
        for (int x = cx - radius; x <= cx + radius; ++x) {
            if (std::hypot(x - cx, y - cy) > radius) continue;
            int wx = ((x % w_) + w_) % w_, wy = ((y % h_) + h_) % h_;
            v_[size_t(wy * w_ + wx)] = 0.9;
            u_[size_t(wy * w_ + wx)] = 0.1;
        }
}
void ReactionDiffusion::step(int steps) {
    std::vector<double> nu(u_.size()), nv(v_.size());
    for (int s = 0; s < steps; ++s) {
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                auto idx = [&](int dx, int dy) {
                    return size_t(((y + dy + h_) % h_) * w_ + ((x + dx + w_) % w_));
                };
                size_t i = idx(0, 0);
                double lapU = u_[idx(-1, 0)] + u_[idx(1, 0)] + u_[idx(0, -1)] +
                              u_[idx(0, 1)] - 4 * u_[i];
                double lapV = v_[idx(-1, 0)] + v_[idx(1, 0)] + v_[idx(0, -1)] +
                              v_[idx(0, 1)] - 4 * v_[i];
                double uvv = u_[i] * v_[i] * v_[i];
                nu[i] = std::clamp(u_[i] + 0.16 * lapU - uvv + feed_ * (1 - u_[i]), 0.0, 1.0);
                nv[i] = std::clamp(v_[i] + 0.08 * lapV + uvv - (feed_ + kill_) * v_[i], 0.0, 1.0);
            }
        u_.swap(nu); v_.swap(nv);
        ++gen_;
    }
}
double ReactionDiffusion::coverage() const {
    size_t n = 0;
    for (double v : v_) if (v > 0.2) ++n;
    return v_.empty() ? 0 : double(n) / v_.size();
}
ledvideo::Frame ReactionDiffusion::render(int outW, int outH,
                                          const std::string& palette) const {
    if (outW <= 0 || outH <= 0) return {};
    Palette pal = media2::paletteByName(palette);
    ledvideo::Frame frame(outW, outH);
    for (int y = 0; y < outH; ++y)
        for (int x = 0; x < outW; ++x) {
            int sx = x * w_ / outW, sy = y * h_ / outH;
            double v = v_[size_t(sy * w_ + sx)];
            frame.set(x, y, pal.sample(clamp01(v * 1.6)));
        }
    frame.sourceId = "sim:reaction-diffusion";
    return frame;
}

CellularSim::CellularSim(int width, int height, CellRule rule, std::uint64_t seed,
                         double density)
    : w_(std::clamp(width, 4, 1024)), h_(std::clamp(height, 4, 1024)), rule_(rule) {
    reset(seed, density);
}
void CellularSim::reset(std::uint64_t seed, double density) {
    cells_.assign(size_t(w_ * h_), 0);
    gen_ = 0;
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_; ++x)
            if (hashCell(x, y, seed) < density) cells_[size_t(y * w_ + x)] = 1;
}
void CellularSim::setCell(int x, int y, int state) {
    int wx = ((x % w_) + w_) % w_, wy = ((y % h_) + h_) % h_;
    cells_[size_t(wy * w_ + wx)] = std::uint8_t(std::clamp(state, 0, 2));
}
int CellularSim::cell(int x, int y) const {
    int wx = ((x % w_) + w_) % w_, wy = ((y % h_) + h_) % h_;
    return cells_[size_t(wy * w_ + wx)];
}
void CellularSim::step(int steps) {
    std::vector<std::uint8_t> next(cells_.size());
    for (int s = 0; s < steps; ++s) {
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                int alive = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if ((dx || dy) && cell(x + dx, y + dy) == 1) ++alive;
                int cur = cell(x, y);
                int out = 0;
                switch (rule_) {
                case CellRule::Life:
                    out = (cur == 1 && (alive == 2 || alive == 3)) ||
                          (cur == 0 && alive == 3) ? 1 : 0; break;
                case CellRule::BriansBrain: // 3-state: on -> dying -> off; birth on 2
                    out = cur == 1 ? 2 : cur == 2 ? 0 : (alive == 2 ? 1 : 0); break;
                case CellRule::Seeds:
                    out = cur == 0 && alive == 2 ? 1 : 0; break;
                case CellRule::Maze: // B3/S12345
                    out = (cur == 1 && alive >= 1 && alive <= 5) ||
                          (cur == 0 && alive == 3) ? 1 : 0; break;
                }
                next[size_t(y * w_ + x)] = std::uint8_t(out);
            }
        cells_.swap(next);
        ++gen_;
    }
}
std::size_t CellularSim::population() const {
    return size_t(std::count(cells_.begin(), cells_.end(), std::uint8_t(1)));
}
ledvideo::Frame CellularSim::render(int outW, int outH, const std::string& palette,
                                    bool gridLines) const {
    if (outW <= 0 || outH <= 0) return {};
    Palette pal = media2::paletteByName(palette);
    ledvideo::Frame frame(outW, outH, pal.sample(0));
    for (int y = 0; y < outH; ++y)
        for (int x = 0; x < outW; ++x) {
            int sx = x * w_ / outW, sy = y * h_ / outH;
            int state = cells_[size_t(sy * w_ + sx)];
            ledvideo::Pixel p = state == 1 ? pal.sample(0.9)
                                : state == 2 ? pal.sample(0.45) : pal.sample(0.02);
            if (gridLines && outW >= w_ * 2 &&
                (x % std::max(1, outW / w_) == 0 || y % std::max(1, outH / h_) == 0))
                p = scalePixel(p, 0.5);
            frame.set(x, y, p);
        }
    frame.sourceId = "sim:cellular";
    return frame;
}

ParticleField::ParticleField(int width, int height, int count, std::uint64_t seed)
    : w_(std::clamp(width, 16, 1920)), h_(std::clamp(height, 16, 1080)),
      trail_(w_, h_, {0, 0, 0, 255}) {
    parts_.resize(size_t(std::clamp(count, 1, 20000)));
    reset(seed);
}
void ParticleField::reset(std::uint64_t seed) {
    rng_ = seed ? seed : 1;
    time_ = 0;
    trail_.fill({0, 0, 0, 255});
    for (size_t i = 0; i < parts_.size(); ++i) {
        parts_[i] = {hashCell(int(i), 11, seed) * w_, hashCell(int(i), 12, seed) * h_,
                     0, 0, hashCell(int(i), 13, seed), 0.5 + hashCell(int(i), 14, seed)};
    }
}
void ParticleField::step(double dt, double audioLevel) {
    dt = std::clamp(dt, 0.0, 0.1);
    time_ += dt;
    // Fade trails toward black.
    for (auto& p : trail_.pixels()) p = scalePixel(p, std::pow(0.92, dt * 60));
    Palette pal = media2::paletteByName("Photon");
    double boost = 1 + 2.5 * clamp01(audioLevel);
    for (auto& pt : parts_) {
        double ang = media2::fbm(pt.x / w_ * 3 + time_ * 0.05,
                                 pt.y / h_ * 3, 3, 42) * kPi * 4;
        double speed = 60 * boost;
        pt.vx = pt.vx * 0.9 + std::cos(ang) * speed * 0.1;
        pt.vy = pt.vy * 0.9 + std::sin(ang) * speed * 0.1;
        pt.x += pt.vx * dt; pt.y += pt.vy * dt;
        pt.life -= dt * 0.15;
        if (pt.x < 0 || pt.x >= w_ || pt.y < 0 || pt.y >= h_ || pt.life <= 0) {
            rng_ = hash64(rng_);
            pt.x = double(rng_ % 10000) / 10000 * w_;
            pt.y = double(hash64(rng_) % 10000) / 10000 * h_;
            pt.vx = pt.vy = 0;
            pt.life = 0.5 + double(hash64(rng_ + 1) % 1000) / 1000;
            pt.hue = double(hash64(rng_ + 2) % 1000) / 1000;
        }
        int ix = int(pt.x), iy = int(pt.y);
        ledvideo::Pixel c = pal.sample(pt.hue);
        int r = audioLevel > 0.6 ? 1 : 0;
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx) {
                auto cur = trail_.at(ix + dx, iy + dy);
                if (!cur) continue;
                trail_.set(ix + dx, iy + dy,
                           {std::uint8_t(std::min(255, cur->r + c.r / 2)),
                            std::uint8_t(std::min(255, cur->g + c.g / 2)),
                            std::uint8_t(std::min(255, cur->b + c.b / 2)), 255});
            }
    }
}
double ParticleField::meanSpeed() const {
    if (parts_.empty()) return 0;
    double sum = 0;
    for (auto& p : parts_) sum += std::hypot(p.vx, p.vy);
    return sum / parts_.size();
}
ledvideo::Frame ParticleField::render(const std::string& palette) const {
    if (palette == "Photon") return trail_;
    return gradientMap(trail_, media2::paletteByName(palette));
}

// ---- colour tools ---------------------------------------------------------------------
Hsv rgbToHsv(ledvideo::Pixel p) {
    double r = p.r / 255.0, g = p.g / 255.0, b = p.b / 255.0;
    double mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
    Hsv out; out.v = mx; out.s = mx > 0 ? d / mx : 0;
    if (d < 1e-9) out.h = 0;
    else if (mx == r) out.h = fract((g - b) / d / 6);
    else if (mx == g) out.h = fract((b - r) / d / 6 + 1.0 / 3);
    else out.h = fract((r - g) / d / 6 + 2.0 / 3);
    return out;
}
ledvideo::Pixel hsvToRgb(Hsv hsv, std::uint8_t alpha) {
    double h = fract(hsv.h) * 6, s = clamp01(hsv.s), v = clamp01(hsv.v);
    int i = int(std::floor(h)) % 6;
    double f = h - std::floor(h);
    double p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    double r = 0, g = 0, b = 0;
    switch (i) {
    case 0: r = v; g = t; b = p; break; case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break; case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break; default: r = v; g = p; b = q; break;
    }
    return {std::uint8_t(std::lround(r * 255)), std::uint8_t(std::lround(g * 255)),
            std::uint8_t(std::lround(b * 255)), alpha};
}
Palette harmonyPalette(ledvideo::Pixel base, Harmony kind, const std::string& name) {
    Hsv b = rgbToHsv(base);
    if (b.s < 0.15) b.s = 0.7;
    if (b.v < 0.2) b.v = 0.85;
    std::vector<double> offsets;
    switch (kind) {
    case Harmony::Complementary: offsets = {0, 0.5}; break;
    case Harmony::Analogous: offsets = {-1.0 / 12, 0, 1.0 / 12}; break;
    case Harmony::Triadic: offsets = {0, 1.0 / 3, 2.0 / 3}; break;
    case Harmony::SplitComplementary: offsets = {0, 0.5 - 1.0 / 12, 0.5 + 1.0 / 12}; break;
    case Harmony::Monochrome: offsets = {0, 0, 0}; break;
    case Harmony::Tetradic: offsets = {0, 0.25, 0.5, 0.75}; break;
    }
    Palette pal;
    pal.name = name.empty() ? "Harmony" : name;
    pal.stops.push_back({0, hsvToRgb({b.h, b.s * 0.9, 0.08})});
    for (size_t i = 0; i < offsets.size(); ++i) {
        double pos = 0.2 + 0.65 * (offsets.size() == 1 ? 0.5
                                   : double(i) / (offsets.size() - 1));
        double val = kind == Harmony::Monochrome
                         ? 0.3 + 0.55 * double(i) / std::max<size_t>(1, offsets.size() - 1)
                         : std::max(0.45, b.v);
        pal.stops.push_back({pos, hsvToRgb({b.h + offsets[i], b.s, val})});
    }
    pal.stops.push_back({1, hsvToRgb({b.h + offsets.back(), b.s * 0.35, 1.0})});
    return pal;
}
Palette reversePalette(const Palette& p) {
    Palette out; out.name = p.name + " reversed";
    for (auto& s : p.stops) out.stops.push_back({1 - s.pos, s.color});
    std::sort(out.stops.begin(), out.stops.end(),
              [](const auto& a, const auto& b) { return a.pos < b.pos; });
    return out;
}
Palette rotatePalette(const Palette& p, double amount01) {
    Palette out; out.name = p.name;
    for (auto& s : p.stops) {
        Hsv hsv = rgbToHsv(s.color);
        hsv.h = fract(hsv.h + amount01);
        out.stops.push_back({s.pos, hsvToRgb(hsv, s.color.a)});
    }
    return out;
}
Palette blendPalettes(const Palette& a, const Palette& b, double t) {
    Palette out; out.name = a.name + "/" + b.name;
    for (int i = 0; i <= 8; ++i) {
        double pos = i / 8.0;
        auto ca = a.sample(pos), cb = b.sample(pos);
        auto mix = [&](std::uint8_t x, std::uint8_t y) {
            return std::uint8_t(std::lround(x + (y - x) * clamp01(t)));
        };
        out.stops.push_back({pos, {mix(ca.r, cb.r), mix(ca.g, cb.g),
                                   mix(ca.b, cb.b), 255}});
    }
    return out;
}
Palette extractPalette(const ledvideo::Frame& frame, int colors, const std::string& name) {
    Palette pal; pal.name = name;
    if (!frame.valid() || colors < 1) { pal.stops = {{0, {0, 0, 0, 255}}, {1, {255, 255, 255, 255}}}; return pal; }
    colors = std::min(colors, 16);
    std::vector<std::array<double, 3>> samples;
    size_t stride = std::max<size_t>(1, frame.pixelCount() / 4096);
    for (size_t i = 0; i < frame.pixelCount(); i += stride) {
        auto p = frame.pixels()[i];
        samples.push_back({double(p.r), double(p.g), double(p.b)});
    }
    std::vector<std::array<double, 3>> centers;
    for (int i = 0; i < colors; ++i)
        centers.push_back(samples[size_t((i + 0.5) / colors * (samples.size() - 1))]);
    for (int iter = 0; iter < 24; ++iter) {
        std::vector<std::array<double, 4>> acc(size_t(colors), {0, 0, 0, 0});
        for (auto& s : samples) {
            int best = 0; double bestD = 1e18;
            for (int c = 0; c < colors; ++c) {
                double d = std::pow(s[0] - centers[size_t(c)][0], 2) +
                           std::pow(s[1] - centers[size_t(c)][1], 2) +
                           std::pow(s[2] - centers[size_t(c)][2], 2);
                if (d < bestD) { bestD = d; best = c; }
            }
            acc[size_t(best)][0] += s[0]; acc[size_t(best)][1] += s[1];
            acc[size_t(best)][2] += s[2]; acc[size_t(best)][3] += 1;
        }
        for (int c = 0; c < colors; ++c)
            if (acc[size_t(c)][3] > 0)
                centers[size_t(c)] = {acc[size_t(c)][0] / acc[size_t(c)][3],
                                      acc[size_t(c)][1] / acc[size_t(c)][3],
                                      acc[size_t(c)][2] / acc[size_t(c)][3]};
    }
    std::vector<ledvideo::Pixel> cols;
    for (auto& c : centers)
        cols.push_back({std::uint8_t(std::lround(c[0])), std::uint8_t(std::lround(c[1])),
                        std::uint8_t(std::lround(c[2])), 255});
    std::sort(cols.begin(), cols.end(),
              [](ledvideo::Pixel a, ledvideo::Pixel b) { return a.luminance() < b.luminance(); });
    cols.erase(std::unique(cols.begin(), cols.end()), cols.end());
    for (size_t i = 0; i < cols.size(); ++i)
        pal.stops.push_back({cols.size() == 1 ? 0.0 : double(i) / (cols.size() - 1), cols[i]});
    return pal;
}
ledvideo::Frame gradientMap(const ledvideo::Frame& frame, const Palette& palette) {
    if (!frame.valid()) return {};
    ledvideo::Frame out = frame;
    for (auto& p : out.pixels()) {
        ledvideo::Pixel mapped = palette.sample(p.luminance());
        mapped.a = p.a;
        p = mapped;
    }
    return out;
}

// ---- post-FX ---------------------------------------------------------------------------
bool PostFx::isIdentity() const {
    PostFx d;
    return vignette == d.vignette && scanlines == d.scanlines && grain == d.grain &&
           chromaticPx == 0 && posterizeLevels == 0 && threshold < 0 && !invert &&
           hueRotateDeg == 0 && saturation == 1 && pixelate <= 1 && blurRadius == 0 &&
           bloom == 0 && !dither && edgeAmount == 0 && !mirrorX && !mirrorY &&
           kaleidoSegments <= 1 && swirl == 0 && tileX <= 1 && tileY <= 1;
}
PostFx PostFx::clamped() const {
    PostFx f = *this;
    f.vignette = clamp01(vignette); f.scanlines = clamp01(scanlines);
    f.grain = clamp01(grain);
    f.chromaticPx = std::clamp(chromaticPx, -16, 16);
    f.posterizeLevels = posterizeLevels == 0 ? 0 : std::clamp(posterizeLevels, 2, 32);
    f.threshold = threshold < 0 ? -1 : clamp01(threshold);
    f.hueRotateDeg = std::clamp(hueRotateDeg, -360.0, 360.0);
    f.saturation = std::clamp(saturation, 0.0, 3.0);
    f.pixelate = std::clamp(pixelate, 1, 128);
    f.blurRadius = std::clamp(blurRadius, 0, 16);
    f.bloom = std::clamp(bloom, 0.0, 2.0);
    f.edgeAmount = std::clamp(edgeAmount, 0.0, 2.0);
    f.kaleidoSegments = std::clamp(kaleidoSegments, 1, 24);
    f.swirl = std::clamp(swirl, -6.3, 6.3);
    f.tileX = std::clamp(tileX, 1, 16); f.tileY = std::clamp(tileY, 1, 16);
    return f;
}
std::string PostFx::serialize() const {
    std::ostringstream o;
    o << "vignette=" << vignette << ";scanlines=" << scanlines << ";grain=" << grain
      << ";chromatic=" << chromaticPx << ";posterize=" << posterizeLevels
      << ";threshold=" << threshold << ";invert=" << (invert ? 1 : 0)
      << ";hue=" << hueRotateDeg << ";saturation=" << saturation
      << ";pixelate=" << pixelate << ";blur=" << blurRadius << ";bloom=" << bloom
      << ";dither=" << (dither ? 1 : 0) << ";edge=" << edgeAmount
      << ";mirrorX=" << (mirrorX ? 1 : 0) << ";mirrorY=" << (mirrorY ? 1 : 0)
      << ";kaleido=" << kaleidoSegments << ";swirl=" << swirl
      << ";tileX=" << tileX << ";tileY=" << tileY;
    return o.str();
}
PostFx PostFx::deserialize(const std::string& s) {
    PostFx f;
    for (auto& kv : split(s, ';')) {
        auto eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
        auto num = [&](double d) { try { return std::stod(v); } catch (...) { return d; } };
        if (k == "vignette") f.vignette = num(0);
        else if (k == "scanlines") f.scanlines = num(0);
        else if (k == "grain") f.grain = num(0);
        else if (k == "chromatic") f.chromaticPx = int(num(0));
        else if (k == "posterize") f.posterizeLevels = int(num(0));
        else if (k == "threshold") f.threshold = num(-1);
        else if (k == "invert") f.invert = num(0) != 0;
        else if (k == "hue") f.hueRotateDeg = num(0);
        else if (k == "saturation") f.saturation = num(1);
        else if (k == "pixelate") f.pixelate = int(num(1));
        else if (k == "blur") f.blurRadius = int(num(0));
        else if (k == "bloom") f.bloom = num(0);
        else if (k == "dither") f.dither = num(0) != 0;
        else if (k == "edge") f.edgeAmount = num(0);
        else if (k == "mirrorX") f.mirrorX = num(0) != 0;
        else if (k == "mirrorY") f.mirrorY = num(0) != 0;
        else if (k == "kaleido") f.kaleidoSegments = int(num(1));
        else if (k == "swirl") f.swirl = num(0);
        else if (k == "tileX") f.tileX = int(num(1));
        else if (k == "tileY") f.tileY = int(num(1));
    }
    return f.clamped();
}

ledvideo::Frame boxBlur(const ledvideo::Frame& frame, int radius) {
    if (!frame.valid() || radius <= 0) return frame;
    radius = std::min(radius, 32);
    int w = frame.width(), h = frame.height();
    ledvideo::Frame tmp(w, h), out(w, h);
    auto blurPass = [&](const ledvideo::Frame& src, ledvideo::Frame& dst, bool horizontal) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double r = 0, g = 0, b = 0, a = 0; int n = 0;
                for (int k = -radius; k <= radius; ++k) {
                    int sx = horizontal ? std::clamp(x + k, 0, w - 1) : x;
                    int sy = horizontal ? y : std::clamp(y + k, 0, h - 1);
                    auto p = src.at(sx, sy).value_or(ledvideo::Pixel{});
                    r += p.r; g += p.g; b += p.b; a += p.a; ++n;
                }
                dst.set(x, y, {std::uint8_t(std::lround(r / n)),
                               std::uint8_t(std::lround(g / n)),
                               std::uint8_t(std::lround(b / n)),
                               std::uint8_t(std::lround(a / n))});
            }
    };
    blurPass(frame, tmp, true);
    blurPass(tmp, out, false);
    out.sourceId = frame.sourceId;
    return out;
}
ledvideo::Frame sobelEdges(const ledvideo::Frame& frame) {
    if (!frame.valid()) return {};
    int w = frame.width(), h = frame.height();
    ledvideo::Frame out(w, h, {0, 0, 0, 255});
    auto lum = [&](int x, int y) {
        x = std::clamp(x, 0, w - 1); y = std::clamp(y, 0, h - 1);
        return frame.at(x, y)->luminance();
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double gx = -lum(x - 1, y - 1) - 2 * lum(x - 1, y) - lum(x - 1, y + 1)
                        + lum(x + 1, y - 1) + 2 * lum(x + 1, y) + lum(x + 1, y + 1);
            double gy = -lum(x - 1, y - 1) - 2 * lum(x, y - 1) - lum(x + 1, y - 1)
                        + lum(x - 1, y + 1) + 2 * lum(x, y + 1) + lum(x + 1, y + 1);
            double mag = clamp01(std::hypot(gx, gy));
            auto v = std::uint8_t(std::lround(mag * 255));
            out.set(x, y, {v, v, v, 255});
        }
    return out;
}

ledvideo::Frame applyPostFx(const ledvideo::Frame& frame, const PostFx& fxIn,
                            std::uint64_t frameSeed) {
    if (!frame.valid()) return {};
    PostFx fx = fxIn.clamped();
    if (fx.isIdentity()) return frame;
    int w = frame.width(), h = frame.height();
    // 1) spatial remap
    ledvideo::Frame cur(w, h);
    bool spatial = fx.tileX > 1 || fx.tileY > 1 || fx.mirrorX || fx.mirrorY ||
                   fx.kaleidoSegments > 1 || fx.swirl != 0 || fx.pixelate > 1;
    if (spatial) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double u = (x + 0.5) / w, v = (y + 0.5) / h;
                if (fx.pixelate > 1) {
                    u = (std::floor(x / double(fx.pixelate)) * fx.pixelate +
                         fx.pixelate / 2.0) / w;
                    v = (std::floor(y / double(fx.pixelate)) * fx.pixelate +
                         fx.pixelate / 2.0) / h;
                }
                u = fract(u * fx.tileX); v = fract(v * fx.tileY);
                if (fx.mirrorX && u > 0.5) u = 1 - u;
                if (fx.mirrorY && v > 0.5) v = 1 - v;
                double px = (u - 0.5) * 2, py = (v - 0.5) * 2;
                if (fx.kaleidoSegments > 1) {
                    double r = std::hypot(px, py), a = std::atan2(py, px);
                    double sector = 2 * kPi / fx.kaleidoSegments;
                    a = std::abs(fract(a / sector + 0.5) - 0.5) * sector;
                    px = r * std::cos(a); py = r * std::sin(a);
                }
                if (fx.swirl != 0) {
                    double r = std::hypot(px, py);
                    double a = std::atan2(py, px) + fx.swirl * std::exp(-r * r * 2);
                    px = r * std::cos(a); py = r * std::sin(a);
                }
                cur.set(x, y, frame.sampleUv(clamp01(px / 2 + 0.5),
                                             clamp01(py / 2 + 0.5)));
            }
    } else cur = frame;
    // 2) blur
    if (fx.blurRadius > 0) cur = boxBlur(cur, fx.blurRadius);
    // 3) chromatic aberration
    if (fx.chromaticPx != 0) {
        ledvideo::Frame src = cur;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                auto base = src.at(x, y).value_or(ledvideo::Pixel{});
                auto pr = src.at(std::clamp(x + fx.chromaticPx, 0, w - 1), y)
                              .value_or(base);
                auto pb = src.at(std::clamp(x - fx.chromaticPx, 0, w - 1), y)
                              .value_or(base);
                cur.set(x, y, {pr.r, base.g, pb.b, base.a});
            }
    }
    // 4) per-pixel colour ops
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6},
                                    {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto p = cur.at(x, y).value_or(ledvideo::Pixel{});
            if (fx.hueRotateDeg != 0 || fx.saturation != 1) {
                Hsv hsv = rgbToHsv(p);
                hsv.h = fract(hsv.h + fx.hueRotateDeg / 360);
                hsv.s = clamp01(hsv.s * fx.saturation);
                p = hsvToRgb(hsv, p.a);
            }
            if (fx.invert) p = {std::uint8_t(255 - p.r), std::uint8_t(255 - p.g),
                                std::uint8_t(255 - p.b), p.a};
            if (fx.posterizeLevels > 0) {
                auto post = [&](std::uint8_t c) {
                    double lv = fx.posterizeLevels - 1;
                    return std::uint8_t(std::lround(
                        std::round(c / 255.0 * lv) / lv * 255));
                };
                p = {post(p.r), post(p.g), post(p.b), p.a};
            }
            if (fx.threshold >= 0) {
                auto v = std::uint8_t(p.luminance() >= fx.threshold ? 255 : 0);
                p = {v, v, v, p.a};
            }
            if (fx.dither) {
                double bias = (bayer[y % 4][x % 4] / 16.0 - 0.5) / 15.0;
                auto dit = [&](std::uint8_t c) {
                    double v = clamp01(c / 255.0 + bias);
                    return std::uint8_t(std::lround(std::round(v * 15) / 15 * 255));
                };
                p = {dit(p.r), dit(p.g), dit(p.b), p.a};
            }
            cur.set(x, y, p);
        }
    // 5) edges + bloom (additive)
    if (fx.edgeAmount > 0) {
        auto edges = sobelEdges(cur);
        for (size_t i = 0; i < cur.pixelCount(); ++i) {
            auto p = cur.pixels()[i]; double e = edges.pixels()[i].r / 255.0 * fx.edgeAmount;
            cur.pixels()[i] = {std::uint8_t(std::min(255.0, p.r + e * 255)),
                               std::uint8_t(std::min(255.0, p.g + e * 255)),
                               std::uint8_t(std::min(255.0, p.b + e * 255)), p.a};
        }
    }
    if (fx.bloom > 0) {
        auto blurred = boxBlur(cur, 4);
        for (size_t i = 0; i < cur.pixelCount(); ++i) {
            auto p = cur.pixels()[i], b = blurred.pixels()[i];
            double gate = smoothstep(0.45, 1.0, b.luminance());
            auto add = [&](std::uint8_t c, std::uint8_t bc) {
                return std::uint8_t(std::min(255.0, c + bc * fx.bloom * gate));
            };
            cur.pixels()[i] = {add(p.r, b.r), add(p.g, b.g), add(p.b, b.b), p.a};
        }
    }
    // 6) scanlines / vignette / grain
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double k = 1;
            if (fx.scanlines > 0 && y % 2 == 1) k *= 1 - 0.55 * fx.scanlines;
            if (fx.vignette > 0) {
                double dx = (x + 0.5) / w - 0.5, dy = (y + 0.5) / h - 0.5;
                double d = std::hypot(dx, dy) * 2;
                k *= 1 - fx.vignette * smoothstep(0.45, 1.35, d);
            }
            auto p = cur.at(x, y).value_or(ledvideo::Pixel{});
            p = scalePixel(p, k);
            if (fx.grain > 0) {
                double n = hashCell(x, y, frameSeed + 777) - 0.5;
                auto add = [&](std::uint8_t c) {
                    return std::uint8_t(std::clamp(
                        std::lround(c + n * fx.grain * 90), 0L, 255L));
                };
                p = {add(p.r), add(p.g), add(p.b), p.a};
            }
            cur.set(x, y, p);
        }
    cur.sourceId = frame.sourceId;
    return cur;
}

// ---- node graph ---------------------------------------------------------------------------------
std::string toString(NodeKind k) {
    switch (k) {
    case NodeKind::GenSource: return "gen";
    case NodeKind::Media2Source: return "shader";
    case NodeKind::Solid: return "solid";
    case NodeKind::Gradient: return "gradient";
    case NodeKind::PostFxNode: return "postfx";
    case NodeKind::Blend: return "blend";
    case NodeKind::MaskLuminance: return "mask-luminance";
    case NodeKind::Transform: return "transform";
    }
    return "gen";
}
namespace {
int arity(NodeKind k) {
    switch (k) {
    case NodeKind::GenSource: case NodeKind::Media2Source:
    case NodeKind::Solid: case NodeKind::Gradient: return 0;
    case NodeKind::PostFxNode: case NodeKind::Transform: return 1;
    case NodeKind::Blend: case NodeKind::MaskLuminance: return 2;
    }
    return 0;
}
std::optional<NodeKind> nodeKindFromString(const std::string& s) {
    for (auto k : {NodeKind::GenSource, NodeKind::Media2Source, NodeKind::Solid,
                   NodeKind::Gradient, NodeKind::PostFxNode, NodeKind::Blend,
                   NodeKind::MaskLuminance, NodeKind::Transform})
        if (toString(k) == s) return k;
    return std::nullopt;
}
} // namespace

bool ShaderGraph::addNode(GraphNode node, std::string* error) {
    if (node.id.empty()) { if (error) *error = "empty node id"; return false; }
    if (nodes_.count(node.id)) { if (error) *error = "duplicate node: " + node.id; return false; }
    nodes_[node.id] = std::move(node);
    return true;
}
bool ShaderGraph::removeNode(const std::string& id) {
    if (!nodes_.erase(id)) return false;
    for (auto& [nid, n] : nodes_)
        n.inputs.erase(std::remove(n.inputs.begin(), n.inputs.end(), id),
                       n.inputs.end());
    return true;
}
const GraphNode* ShaderGraph::node(const std::string& id) const {
    auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second;
}
GraphNode* ShaderGraph::node(const std::string& id) {
    auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second;
}
std::vector<std::string> ShaderGraph::validate(const std::string& outputId) const {
    std::vector<std::string> errors;
    if (!nodes_.count(outputId)) errors.push_back("unknown output node: " + outputId);
    for (auto& [id, n] : nodes_) {
        if (int(n.inputs.size()) != arity(n.kind))
            errors.push_back("node " + id + " (" + toString(n.kind) + ") expects " +
                             std::to_string(arity(n.kind)) + " inputs, has " +
                             std::to_string(n.inputs.size()));
        for (auto& in : n.inputs)
            if (!nodes_.count(in))
                errors.push_back("node " + id + " input missing: " + in);
    }
    // Cycle detection (DFS colours) over the whole graph.
    std::map<std::string, int> colour; // 0 white 1 grey 2 black
    std::function<void(const std::string&)> dfs = [&](const std::string& id) {
        colour[id] = 1;
        auto it = nodes_.find(id);
        if (it != nodes_.end())
            for (auto& in : it->second.inputs) {
                if (!nodes_.count(in)) continue;
                if (colour[in] == 1) errors.push_back("cycle through node: " + in);
                else if (colour[in] == 0) dfs(in);
            }
        colour[id] = 2;
    };
    for (auto& [id, n] : nodes_) if (colour[id] == 0) dfs(id);
    std::sort(errors.begin(), errors.end());
    errors.erase(std::unique(errors.begin(), errors.end()), errors.end());
    return errors;
}
std::vector<std::string> ShaderGraph::topoOrder(const std::string& outputId) const {
    std::vector<std::string> order;
    std::set<std::string> seen;
    std::function<void(const std::string&)> visit = [&](const std::string& id) {
        if (seen.count(id) || !nodes_.count(id)) return;
        seen.insert(id);
        for (auto& in : nodes_.at(id).inputs) visit(in);
        order.push_back(id);
    };
    visit(outputId);
    return order;
}
ledvideo::Frame ShaderGraph::render(const std::string& outputId, int width, int height,
                                    double timeSec) const {
    if (width <= 0 || height <= 0) return {};
    if (!validate(outputId).empty()) return {};
    std::map<std::string, ledvideo::Frame> cache;
    std::function<ledvideo::Frame(const std::string&)> eval =
        [&](const std::string& id) -> ledvideo::Frame {
        auto hit = cache.find(id);
        if (hit != cache.end()) return hit->second;
        const GraphNode& n = nodes_.at(id);
        ledvideo::Frame out;
        if (!n.enabled) {
            out = n.inputs.empty() ? ledvideo::Frame(width, height, {0, 0, 0, 255})
                                   : eval(n.inputs[0]);
            cache[id] = out;
            return out;
        }
        switch (n.kind) {
        case NodeKind::GenSource:
            out = renderGen(n.genKind, width, height, timeSec, n.genParams); break;
        case NodeKind::Media2Source:
            out = media2::renderShader(n.shaderKind, width, height, timeSec,
                                       n.shaderParams); break;
        case NodeKind::Solid:
            out = ledvideo::Frame(width, height, n.solid); break;
        case NodeKind::Gradient: {
            Palette pal = media2::paletteByName(n.palette);
            out = ledvideo::Frame(width, height);
            double a = n.gradientAngleDeg * kPi / 180;
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    double u = (x + 0.5) / width - 0.5, v = (y + 0.5) / height - 0.5;
                    out.set(x, y, pal.sample(clamp01(u * std::cos(a) +
                                                     v * std::sin(a) + 0.5)));
                }
            break;
        }
        case NodeKind::PostFxNode:
            out = applyPostFx(eval(n.inputs[0]), n.fx,
                              std::uint64_t(timeSec * 60)); break;
        case NodeKind::Blend: {
            out = eval(n.inputs[0]);
            auto top = eval(n.inputs[1]);
            out.blit(top, {0, 0, width, height}, {}, ledvideo::FitMode::Stretch,
                     clamp01(n.opacity), n.blend);
            break;
        }
        case NodeKind::MaskLuminance: {
            out = eval(n.inputs[0]);
            auto mask = eval(n.inputs[1]);
            for (size_t i = 0; i < out.pixelCount(); ++i) {
                double k = 1 - clamp01(n.opacity) +
                           clamp01(n.opacity) * mask.pixels()[i].luminance();
                out.pixels()[i] = scalePixel(out.pixels()[i], k);
            }
            break;
        }
        case NodeKind::Transform: {
            auto src = eval(n.inputs[0]);
            out = ledvideo::Frame(width, height);
            double a = n.rotationDeg * kPi / 180;
            double scale = std::max(0.05, n.scaleXY);
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    double u = (x + 0.5) / width - 0.5, v = (y + 0.5) / height - 0.5;
                    double ru = (u * std::cos(a) + v * std::sin(a)) / scale;
                    double rv = (-u * std::sin(a) + v * std::cos(a)) / scale;
                    out.set(x, y, src.sampleUv(fract(ru + 0.5 + n.offsetX),
                                               fract(rv + 0.5 + n.offsetY)));
                }
            break;
        }
        }
        cache[id] = out;
        return out;
    };
    auto frame = eval(outputId);
    frame.sourceId = "graph:" + outputId;
    return frame;
}
std::string ShaderGraph::serialize() const {
    std::string out = "lumen-media3-graph v1\n";
    for (auto& [id, n] : nodes_) {
        out += esc(n.id) + "|" + toString(n.kind) + "|";
        for (size_t i = 0; i < n.inputs.size(); ++i) {
            if (i) out += ",";
            out += esc(n.inputs[i]);
        }
        out += "|" + toString(n.genKind) + "|" + esc(n.genParams.serialize()) +
               "|" + media2::toString(n.shaderKind) + "|" +
               esc(n.shaderParams.serialize()) + "|" +
               std::to_string(n.solid.packedRgba()) + "|" + esc(n.palette) + "|" +
               std::to_string(n.gradientAngleDeg) + "|" + esc(n.fx.serialize()) +
               "|" + ledvideo::toString(n.blend) + "|" + std::to_string(n.opacity) +
               "|" + std::to_string(n.offsetX) + "|" + std::to_string(n.offsetY) +
               "|" + std::to_string(n.scaleXY) + "|" + std::to_string(n.rotationDeg) +
               "|" + (n.enabled ? "1" : "0") + "\n";
    }
    return out;
}
bool ShaderGraph::deserialize(const std::string& s, std::string* error) {
    auto lines = split(s, '\n');
    if (lines.empty() || lines[0] != "lumen-media3-graph v1") {
        { if (error) *error = "bad graph header"; return false; }
    }
    std::map<std::string, GraphNode> fresh;
    for (size_t i = 1; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        auto f = split(lines[i], '|');
        if (f.size() != 18) { if (error) *error = "bad graph line"; return false; }
        GraphNode n;
        n.id = unesc(f[0]);
        auto kind = nodeKindFromString(f[1]);
        if (!kind || n.id.empty() || fresh.count(n.id)) {
            { if (error) *error = "bad/duplicate node"; return false; }
        }
        n.kind = *kind;
        if (!f[2].empty()) for (auto& in : split(f[2], ',')) n.inputs.push_back(unesc(in));
        n.genKind = genFromString(f[3]).value_or(GenKind::JuliaFractal);
        n.genParams = GenParams::deserialize(unesc(f[4]));
        n.shaderKind = media2::shaderFromString(f[5]).value_or(media2::ShaderKind::Plasma);
        n.shaderParams = ShaderParams::deserialize(unesc(f[6]));
        try {
            n.solid = ledvideo::Pixel::fromPackedRgba(std::stoul(f[7]));
            n.palette = unesc(f[8]);
            n.gradientAngleDeg = std::stod(f[9]);
            n.fx = PostFx::deserialize(unesc(f[10]));
            n.opacity = std::stod(f[12]);
            n.offsetX = std::stod(f[13]); n.offsetY = std::stod(f[14]);
            n.scaleXY = std::stod(f[15]); n.rotationDeg = std::stod(f[16]);
        } catch (...) { if (error) *error = "bad numeric field"; return false; }
        n.enabled = f[17] != "0";
        if (f[11] == "add") n.blend = ledvideo::BlendMode::Add;
        else if (f[11] == "multiply") n.blend = ledvideo::BlendMode::Multiply;
        else if (f[11] == "screen") n.blend = ledvideo::BlendMode::Screen;
        else n.blend = ledvideo::BlendMode::Normal;
        fresh[n.id] = std::move(n);
    }
    nodes_ = std::move(fresh);
    return true;
}

// ---- automation -----------------------------------------------------------------------------------
double applyEase(Ease e, double t) {
    t = clamp01(t);
    switch (e) {
    case Ease::Linear: return t;
    case Ease::Smooth: return t * t * (3 - 2 * t);
    case Ease::EaseIn: return t * t;
    case Ease::EaseOut: return 1 - (1 - t) * (1 - t);
    case Ease::Hold: return t < 1 ? 0 : 1;
    }
    return t;
}
void ParamTrack::add(Keyframe key) {
    for (auto& k : keys_) if (std::abs(k.t - key.t) < 1e-9) { k = key; return; }
    keys_.push_back(key);
    std::sort(keys_.begin(), keys_.end(),
              [](const Keyframe& a, const Keyframe& b) { return a.t < b.t; });
}
double ParamTrack::sample(double t) const {
    if (keys_.empty()) return 0;
    if (t <= keys_.front().t) return keys_.front().value;
    if (t >= keys_.back().t) return keys_.back().value;
    for (size_t i = 1; i < keys_.size(); ++i) {
        if (t <= keys_[i].t) {
            double span = keys_[i].t - keys_[i - 1].t;
            double k = span > 0 ? (t - keys_[i - 1].t) / span : 0;
            k = applyEase(keys_[i - 1].easeToNext, k);
            return keys_[i - 1].value + (keys_[i].value - keys_[i - 1].value) * k;
        }
    }
    return keys_.back().value;
}
double ParamTrack::sampleLooped(double t, double loopDur) const {
    if (loopDur <= 0) return sample(t);
    double wrapped = std::fmod(t, loopDur);
    if (wrapped < 0) wrapped += loopDur;
    return sample(wrapped);
}
double Lfo::sample(double t) const {
    double ph = fract(t * rateHz + phase);
    double wave = 0;
    switch (shape) {
    case LfoShape::Sine: wave = std::sin(ph * 2 * kPi); break;
    case LfoShape::Triangle: wave = 1 - 4 * std::abs(std::round(ph - 0.25) - (ph - 0.25)); break;
    case LfoShape::Square: wave = ph < 0.5 ? 1 : -1; break;
    case LfoShape::Saw: wave = 2 * ph - 1; break;
    case LfoShape::RandomHold:
        wave = hashCell((long long)std::floor(t * rateHz + phase), 5, seed) * 2 - 1; break;
    }
    return offset + depth * wave;
}
std::vector<std::string> applyAutomation(
    ShaderParams& params, const std::map<std::string, ParamTrack>& tracks,
    const std::map<std::string, Lfo>& lfos, double t, double loopDur) {
    std::vector<std::string> unknown;
    for (auto& [name, track] : tracks) {
        double v = loopDur > 0 ? track.sampleLooped(t, loopDur) : track.sample(t);
        if (!media2::setUniform(params, name, v)) unknown.push_back(name);
    }
    for (auto& [name, lfo] : lfos)
        if (!media2::setUniform(params, name, lfo.sample(t))) unknown.push_back(name);
    params = params.clamped();
    return unknown;
}
double quantizeToBeat(double t, double bpm, int subdivision) {
    if (bpm <= 0 || subdivision < 1) return t;
    double step = 60.0 / bpm / subdivision;
    return std::round(t / step) * step;
}

// ---- presets -----------------------------------------------------------------------------------------
std::vector<GenPreset> builtinGenPresets() {
    auto make = [](const char* name, const char* cat, GenKind kind,
                   const char* palette, double speed, double scale, double complexity) {
        GenPreset p; p.name = name; p.category = cat; p.kind = kind;
        p.params.base.palette = palette; p.params.base.speed = speed;
        p.params.base.scale = scale; p.params.base.complexity = complexity;
        return p;
    };
    std::vector<GenPreset> out = {
        make("Deep Julia", "organic", GenKind::JuliaFractal, "Photon", 0.6, 1.0, 0.6),
        make("Sunset Truchet", "geometric", GenKind::TruchetTiles, "Sunset", 0.8, 1.2, 0.5),
        make("Ocean Topo", "ambient", GenKind::TopoContours, "Ocean", 0.4, 1.0, 0.7),
        make("Neon Circuit", "energy", GenKind::CircuitTraces, "Photon", 1.4, 1.0, 0.5),
        make("Magenta Halftone", "retro", GenKind::HalftoneField, "Magenta", 1.0, 1.0, 0.6),
        make("Ice Interference", "ambient", GenKind::Interference, "Ice", 0.7, 1.0, 0.5),
        make("Rainbow Moire", "energy", GenKind::MoireGrid, "Rainbow", 1.1, 1.0, 0.6),
        make("Aurora Flow", "organic", GenKind::FlowField, "Ocean", 0.5, 1.0, 0.7),
        make("Fire Crystal", "organic", GenKind::CrystalCells, "Fire", 0.6, 1.0, 0.55),
        make("Beat Matrix", "energy", GenKind::PulseMatrix, "Photon", 1.0, 1.0, 0.5),
        make("Mono Topo", "geometric", GenKind::TopoContours, "Mono", 0.35, 1.4, 0.8),
        make("Kaleido Julia", "geometric", GenKind::JuliaFractal, "Rainbow", 0.8, 1.1, 0.65),
    };
    out[3].fx.bloom = 0.7;
    out[4].fx.scanlines = 0.35;
    out[11].params.symmetry = 6;
    out[0].params.warp = 0.25;
    out[7].params.detail = 0.8;
    return out;
}
std::optional<GenPreset> genPresetByName(const std::string& name) {
    for (auto& p : builtinGenPresets())
        if (lower(p.name) == lower(name)) return p;
    return std::nullopt;
}
GenSuggestion suggestGen(const std::string& mood, double energy01, double bpm) {
    std::string m = lower(mood);
    double e = clamp01(energy01);
    auto has = [&](const char* word) { return m.find(word) != std::string::npos; };
    GenSuggestion s;
    if (has("calm") || has("ambient") || has("chill") || e < 0.3) {
        s.preset = *genPresetByName(has("ocean") || has("water") ? "Ocean Topo"
                                                                 : "Aurora Flow");
        s.rationale = "low energy: slow flowing field";
        s.confidence = 0.75;
    } else if (has("tech") || has("digital") || has("cyber")) {
        s.preset = *genPresetByName("Neon Circuit");
        s.rationale = "tech mood: circuit traces with bloom";
        s.confidence = 0.8;
    } else if (has("retro") || has("80") || has("vintage")) {
        s.preset = *genPresetByName("Magenta Halftone");
        s.rationale = "retro mood: halftone + scanlines";
        s.confidence = 0.8;
    } else if (e > 0.75 || has("party") || has("drop") || has("energy")) {
        s.preset = *genPresetByName("Beat Matrix");
        s.rationale = "high energy: beat-reactive pulse matrix";
        s.confidence = 0.85;
    } else {
        s.preset = *genPresetByName("Deep Julia");
        s.rationale = "balanced default: evolving fractal";
        s.confidence = 0.55;
    }
    if (bpm > 0) s.preset.params.base.speed =
        std::clamp(bpm / 120.0, 0.4, 2.2) * (0.6 + 0.7 * e);
    s.preset.params.base.audioLevel = e;
    return s;
}

} // namespace lumen::media3
