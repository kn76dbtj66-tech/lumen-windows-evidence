// LUMEN media10 — deterministic procedural synthesis. Virtual frames only.
#include "lumen/media10/synthesis.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>

namespace lumen::media10 {
namespace {
int wrapCell(int v, int period) {
    if (period <= 0) return v;
    int r = v % period;
    return r < 0 ? r + period : r;
}
double smooth(double t) { return t * t * (3.0 - 2.0 * t); }
double lerp(double a, double b, double t) { return a + (b - a) * t; }
} // namespace

std::uint32_t latticeHash(std::uint32_t seed, int x, int y) {
    // Integer avalanche hash (splitmix-style finalizer): platform-stable.
    std::uint32_t h = seed + 0x9e3779b9u;
    h ^= std::uint32_t(x) * 0x85ebca6bu;
    h ^= std::uint32_t(y) * 0xc2b2ae35u;
    h ^= h >> 16; h *= 0x7feb352du;
    h ^= h >> 15; h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}
double hashUnit(std::uint32_t seed, int x, int y) {
    return double(latticeHash(seed, x, y) >> 8) / double(1u << 24);
}

double valueNoise(std::uint32_t seed, double x, double y, int period) {
    if (!std::isfinite(x) || !std::isfinite(y)) return 0;
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    double xf = x - xi, yf = y - yi;
    double u = smooth(xf), v = smooth(yf);
    auto at = [&](int cx, int cy) {
        return hashUnit(seed, wrapCell(cx, period), wrapCell(cy, period));
    };
    return lerp(lerp(at(xi, yi), at(xi + 1, yi), u),
                lerp(at(xi, yi + 1), at(xi + 1, yi + 1), u), v);
}

double gradientNoise(std::uint32_t seed, double x, double y, int period) {
    if (!std::isfinite(x) || !std::isfinite(y)) return 0;
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    double xf = x - xi, yf = y - yi;
    double u = smooth(xf), v = smooth(yf);
    auto corner = [&](int cx, int cy, double dx, double dy) {
        std::uint32_t h = latticeHash(seed, wrapCell(cx, period), wrapCell(cy, period));
        // 8 gradient directions from the hash.
        static const double grads[8][2] = {{1,0},{-1,0},{0,1},{0,-1},
                                           {0.7071,0.7071},{-0.7071,0.7071},
                                           {0.7071,-0.7071},{-0.7071,-0.7071}};
        const double* g = grads[h & 7u];
        return g[0] * dx + g[1] * dy;
    };
    double n00 = corner(xi, yi, xf, yf);
    double n10 = corner(xi + 1, yi, xf - 1, yf);
    double n01 = corner(xi, yi + 1, xf, yf - 1);
    double n11 = corner(xi + 1, yi + 1, xf - 1, yf - 1);
    return lerp(lerp(n00, n10, u), lerp(n01, n11, u), v) * 1.4142;
}

WorleyResult worleyNoise(std::uint32_t seed, double x, double y, int period) {
    WorleyResult out;
    if (!std::isfinite(x) || !std::isfinite(y)) return out;
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    double f1 = 1e30, f2 = 1e30;
    std::uint32_t bestId = 0;
    for (int cy = yi - 1; cy <= yi + 1; ++cy)
        for (int cx = xi - 1; cx <= xi + 1; ++cx) {
            int wx = wrapCell(cx, period), wy = wrapCell(cy, period);
            double px = cx + hashUnit(seed, wx, wy);
            double py = cy + hashUnit(seed ^ 0x51ed270bu, wx, wy);
            // With a period, feature points repeat every `period` cells;
            // distance must be measured to the nearest periodic copy.
            double dx = px - x, dy = py - y;
            if (period > 0) {
                dx -= period * std::round(dx / period);
                dy -= period * std::round(dy / period);
            }
            double d = std::hypot(dx, dy);
            if (d < f1) { f2 = f1; f1 = d; bestId = latticeHash(seed, wx, wy); }
            else if (d < f2) { f2 = d; }
        }
    out.f1 = f1; out.f2 = f2; out.edge = f2 - f1; out.cellId = bestId;
    return out;
}

double fbm(std::uint32_t seed, double x, double y, int octaves,
           double lacunarity, double gain, NoiseKind kind, int period) {
    if (!std::isfinite(x) || !std::isfinite(y)) return 0;
    octaves = std::clamp(octaves, 1, 12);
    if (!(lacunarity > 0)) lacunarity = 2.0;
    gain = std::clamp(gain, 0.0, 1.0);
    double sum = 0, amp = 1, norm = 0, freq = 1;
    int per = period;
    for (int o = 0; o < octaves; ++o) {
        double n = 0;
        std::uint32_t s = seed + std::uint32_t(o) * 1013904223u;
        switch (kind) {
            case NoiseKind::Value: n = valueNoise(s, x * freq, y * freq, per); break;
            case NoiseKind::Gradient: n = gradientNoise(s, x * freq, y * freq, per); break;
            case NoiseKind::Ridged: {
                double g = gradientNoise(s, x * freq, y * freq, per);
                n = 1.0 - std::abs(g);
                n *= n;
                break;
            }
            case NoiseKind::Cellular: {
                auto w = worleyNoise(s, x * freq, y * freq, per);
                n = std::clamp(w.f1, 0.0, 1.0);
                break;
            }
        }
        sum += amp * n;
        norm += amp;
        amp *= gain;
        freq *= lacunarity;
        if (per > 0) per = std::max(1, int(std::lround(per * lacunarity)));
    }
    return norm > 0 ? sum / norm : 0;
}

double domainWarpedFbm(std::uint32_t seed, double x, double y, double strength,
                       int octaves, int period) {
    if (!std::isfinite(strength)) strength = 0;
    double qx = fbm(seed ^ 0x9e3779b9u, x, y, octaves, 2.0, 0.5, NoiseKind::Value, period);
    double qy = fbm(seed ^ 0x85ebca6bu, x + 5.2, y + 1.3, octaves, 2.0, 0.5,
                    NoiseKind::Value, period);
    return fbm(seed, x + strength * (qx - 0.5) * 2.0,
               y + strength * (qy - 0.5) * 2.0, octaves, 2.0, 0.5,
               NoiseKind::Value, period);
}

double marblePattern(std::uint32_t seed, double x, double y, double turbulence) {
    double t = fbm(seed, x, y, 5);
    double v = std::sin((x + turbulence * t) * std::numbers::pi);
    return 0.5 + 0.5 * v;
}
double woodPattern(std::uint32_t seed, double x, double y, double rings) {
    double d = std::hypot(x, y) * rings +
               2.0 * fbm(seed, x * 2, y * 2, 4);
    double v = d - std::floor(d);
    return std::clamp(v < 0.5 ? v * 2 : (1 - v) * 2, 0.0, 1.0);
}
double plasmaPattern(double x, double y, double phase) {
    double v = std::sin(x * 3.1 + phase) + std::sin(y * 2.7 - phase) +
               std::sin((x + y) * 1.9 + phase * 0.5) +
               std::sin(std::hypot(x, y) * 4.3 - phase);
    return 0.5 + v / 8.0;
}

// ---- palettes / rendering -------------------------------------------------------
ledvideo::Pixel samplePalette(const std::vector<PaletteStop>& palette, double t) {
    if (palette.empty()) return {0, 0, 0, 0};
    std::vector<PaletteStop> stops = palette;
    std::sort(stops.begin(), stops.end(),
              [](const PaletteStop& a, const PaletteStop& b) { return a.at < b.at; });
    if (!std::isfinite(t)) t = 0;
    if (t <= stops.front().at) return stops.front().color;
    if (t >= stops.back().at) return stops.back().color;
    for (std::size_t i = 1; i < stops.size(); ++i) {
        if (t <= stops[i].at) {
            double span = stops[i].at - stops[i - 1].at;
            double f = span > 0 ? (t - stops[i - 1].at) / span : 0;
            auto mix = [&](std::uint8_t a, std::uint8_t b) {
                return std::uint8_t(std::clamp(std::lround(a + (b - a) * f), 0L, 255L));
            };
            const auto& A = stops[i - 1].color;
            const auto& B = stops[i].color;
            return {mix(A.r, B.r), mix(A.g, B.g), mix(A.b, B.b), mix(A.a, B.a)};
        }
    }
    return stops.back().color;
}

std::vector<std::string> builtinPaletteNames() { return {"mono", "ember", "ice", "spectrum"}; }
std::vector<PaletteStop> builtinPalette(const std::string& name) {
    if (name == "ember")
        return {{0, {10, 0, 20, 255}}, {0.35, {140, 20, 40, 255}},
                {0.65, {240, 110, 20, 255}}, {1, {255, 240, 200, 255}}};
    if (name == "ice")
        return {{0, {2, 8, 30, 255}}, {0.4, {10, 80, 160, 255}},
                {0.75, {60, 200, 230, 255}}, {1, {240, 255, 255, 255}}};
    if (name == "spectrum")
        return {{0, {40, 0, 90, 255}}, {0.3, {20, 90, 200, 255}},
                {0.55, {20, 190, 120, 255}}, {0.8, {240, 210, 40, 255}},
                {1, {230, 60, 40, 255}}};
    return {{0, {0, 0, 0, 255}}, {1, {255, 255, 255, 255}}}; // mono / unknown
}

ledvideo::Frame renderNoise(int w, int h, const NoiseRenderParams& params) {
    if (w <= 0 || h <= 0 || !(params.scale > 0) || !std::isfinite(params.scale))
        return {};
    auto palette = params.palette.empty() ? builtinPalette("mono") : params.palette;
    int period = params.tileable ? std::max(1, int(std::lround(params.scale))) : 0;
    double aspect = double(h) / double(w);
    ledvideo::Frame out(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double nx = (x + 0.5) / w * params.scale;
            double ny = (y + 0.5) / h * params.scale * aspect;
            double v;
            if (params.warpStrength != 0)
                v = domainWarpedFbm(params.seed, nx, ny, params.warpStrength,
                                    params.octaves, period);
            else
                v = fbm(params.seed, nx, ny, params.octaves, params.lacunarity,
                        params.gain, params.kind, period);
            if (params.kind == NoiseKind::Gradient && params.warpStrength == 0)
                v = 0.5 + 0.5 * v;
            out.set(x, y, samplePalette(palette, std::clamp(v, 0.0, 1.0)));
        }
    return out;
}

ledvideo::Frame renderPattern(int w, int h, PatternKind kind, std::uint32_t seed,
                              double scale, const std::vector<PaletteStop>& palette) {
    if (w <= 0 || h <= 0 || !(scale > 0) || !std::isfinite(scale)) return {};
    auto pal = palette.empty() ? builtinPalette("mono") : palette;
    ledvideo::Frame out(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double nx = ((x + 0.5) / w - 0.5) * 2 * scale;
            double ny = ((y + 0.5) / h - 0.5) * 2 * scale;
            double v = 0;
            switch (kind) {
                case PatternKind::Marble: v = marblePattern(seed, nx * 2, ny * 2); break;
                case PatternKind::Wood: v = woodPattern(seed, nx, ny); break;
                case PatternKind::Plasma: v = plasmaPattern(nx * 2, ny * 2); break;
            }
            out.set(x, y, samplePalette(pal, std::clamp(v, 0.0, 1.0)));
        }
    return out;
}

double tileSeamError(const ledvideo::Frame& tile) {
    if (!tile.valid() || tile.width() < 2 || tile.height() < 2) return -1;
    double sum = 0;
    std::size_t n = 0;
    auto diff = [&](ledvideo::Pixel a, ledvideo::Pixel b) {
        return (std::abs(int(a.r) - b.r) + std::abs(int(a.g) - b.g) +
                std::abs(int(a.b) - b.b)) / (3.0 * 255.0);
    };
    for (int y = 0; y < tile.height(); ++y) {
        sum += diff(*tile.at(0, y), *tile.at(tile.width() - 1, y));
        ++n;
    }
    for (int x = 0; x < tile.width(); ++x) {
        sum += diff(*tile.at(x, 0), *tile.at(x, tile.height() - 1));
        ++n;
    }
    return n ? sum / double(n) : -1;
}

std::string serializeNoiseParams(const NoiseRenderParams& p, const std::string& paletteName) {
    std::ostringstream os;
    os << "noise1 seed=" << p.seed << " scale=" << p.scale
       << " octaves=" << p.octaves << " lacunarity=" << p.lacunarity
       << " gain=" << p.gain << " kind=" << int(p.kind)
       << " warp=" << p.warpStrength << " tileable=" << (p.tileable ? 1 : 0)
       << " palette=" << paletteName;
    return os.str();
}

std::optional<NoiseRenderParams> parseNoiseParams(const std::string& text,
                                                  std::string* paletteNameOut) {
    std::istringstream is(text);
    std::string head;
    if (!(is >> head) || head != "noise1") return std::nullopt;
    NoiseRenderParams p;
    std::string token, palette = "mono";
    bool sawSeed = false;
    while (is >> token) {
        auto eq = token.find('=');
        if (eq == std::string::npos) return std::nullopt;
        std::string key = token.substr(0, eq), val = token.substr(eq + 1);
        try {
            if (key == "seed") { p.seed = std::uint32_t(std::stoul(val)); sawSeed = true; }
            else if (key == "scale") p.scale = std::stod(val);
            else if (key == "octaves") p.octaves = std::stoi(val);
            else if (key == "lacunarity") p.lacunarity = std::stod(val);
            else if (key == "gain") p.gain = std::stod(val);
            else if (key == "kind") {
                int k = std::stoi(val);
                if (k < 0 || k > 3) return std::nullopt;
                p.kind = NoiseKind(k);
            }
            else if (key == "warp") p.warpStrength = std::stod(val);
            else if (key == "tileable") p.tileable = val == "1";
            else if (key == "palette") palette = val;
            else return std::nullopt;
        } catch (...) { return std::nullopt; }
    }
    if (!sawSeed || !(p.scale > 0) || !std::isfinite(p.scale)) return std::nullopt;
    p.palette = builtinPalette(palette);
    if (paletteNameOut) *paletteNameOut = palette;
    return p;
}

} // namespace lumen::media10
