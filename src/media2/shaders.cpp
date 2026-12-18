// LUMEN media2 CPU generative shaders. Deterministic; see header.
#include "lumen/media2/shaders.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::media2 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double fract(double v) { return v - std::floor(v); }
double smooth(double a, double b, double x) {
    double t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
ledvideo::Pixel scalePixel(ledvideo::Pixel p, double k) {
    auto ch = [&](std::uint8_t c) { return std::uint8_t(std::clamp(c * k, 0.0, 255.0)); };
    return {ch(p.r), ch(p.g), ch(p.b), p.a};
}
std::uint64_t hash64(std::uint64_t x) {
    x ^= x >> 33; x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ull;
    x ^= x >> 33; return x;
}
} // namespace

std::string toString(ShaderKind k) {
    switch (k) {
    case ShaderKind::Plasma: return "plasma";
    case ShaderKind::GradientFlow: return "gradient-flow";
    case ShaderKind::NoiseFbm: return "noise-fbm";
    case ShaderKind::Voronoi: return "voronoi";
    case ShaderKind::Kaleidoscope: return "kaleidoscope";
    case ShaderKind::Rings: return "rings";
    case ShaderKind::Waves: return "waves";
    case ShaderKind::Starfield: return "starfield";
    case ShaderKind::Tunnel: return "tunnel";
    case ShaderKind::Aurora: return "aurora";
    case ShaderKind::Metaballs: return "metaballs";
    case ShaderKind::GridWarp: return "grid-warp";
    case ShaderKind::SpectrumBars: return "spectrum-bars";
    case ShaderKind::CheckerPulse: return "checker-pulse";
    case ShaderKind::Spiral: return "spiral";
    case ShaderKind::Liquid: return "liquid";
    }
    return "plasma";
}
std::vector<ShaderKind> allShaders() {
    return {ShaderKind::Plasma, ShaderKind::GradientFlow, ShaderKind::NoiseFbm,
            ShaderKind::Voronoi, ShaderKind::Kaleidoscope, ShaderKind::Rings,
            ShaderKind::Waves, ShaderKind::Starfield, ShaderKind::Tunnel,
            ShaderKind::Aurora, ShaderKind::Metaballs, ShaderKind::GridWarp,
            ShaderKind::SpectrumBars, ShaderKind::CheckerPulse, ShaderKind::Spiral,
            ShaderKind::Liquid};
}
std::optional<ShaderKind> shaderFromString(const std::string& s) {
    for (auto k : allShaders()) if (toString(k) == s) return k;
    return std::nullopt;
}
bool isAudioReactive(ShaderKind k) {
    return k == ShaderKind::SpectrumBars || k == ShaderKind::CheckerPulse ||
           k == ShaderKind::Rings || k == ShaderKind::Metaballs;
}

Palette paletteByName(const std::string& name) {
    using P = ledvideo::Pixel;
    if (name == "Sunset") return {"Sunset", {{0, P{24,8,48,255}}, {0.35, P{180,40,90,255}},
        {0.65, P{245,120,40,255}}, {0.85, P{255,200,90,255}}, {1, P{255,245,200,255}}}};
    if (name == "Ocean") return {"Ocean", {{0, P{2,16,48,255}}, {0.4, P{0,90,160,255}},
        {0.75, P{0,190,200,255}}, {1, P{210,250,255,255}}}};
    if (name == "Fire") return {"Fire", {{0, P{0,0,0,255}}, {0.3, P{140,10,0,255}},
        {0.6, P{235,90,0,255}}, {0.85, P{255,190,40,255}}, {1, P{255,255,230,255}}}};
    if (name == "Ice") return {"Ice", {{0, P{8,16,40,255}}, {0.45, P{60,120,220,255}},
        {0.8, P{160,220,255,255}}, {1, P{255,255,255,255}}}};
    if (name == "Mono") return {"Mono", {{0, P{0,0,0,255}}, {1, P{255,255,255,255}}}};
    if (name == "Rainbow") return {"Rainbow", {{0, P{255,0,0,255}}, {0.2, P{255,160,0,255}},
        {0.4, P{240,240,0,255}}, {0.6, P{0,210,80,255}}, {0.8, P{0,120,255,255}},
        {1, P{160,0,255,255}}}};
    if (name == "Magenta") return {"Magenta", {{0, P{16,0,32,255}}, {0.5, P{200,0,180,255}},
        {1, P{255,200,245,255}}}};
    // Photon (house palette: graphite -> indigo -> cyan -> white)
    return {"Photon", {{0, P{17,19,24,255}}, {0.35, P{60,55,180,255}},
        {0.65, P{99,102,241,255}}, {0.85, P{34,211,238,255}}, {1, P{240,253,255,255}}}};
}
std::vector<std::string> paletteNames() {
    return {"Photon", "Sunset", "Ocean", "Fire", "Ice", "Mono", "Rainbow", "Magenta"};
}
ledvideo::Pixel Palette::sample(double t) const {
    if (stops.empty()) return {0, 0, 0, 255};
    if (stops.size() == 1) return stops[0].color;
    double x = fract(t);
    auto s = stops;
    std::sort(s.begin(), s.end(), [](auto& a, auto& b) { return a.pos < b.pos; });
    if (x <= s.front().pos) return s.front().color;
    for (size_t i = 1; i < s.size(); ++i) if (x <= s[i].pos) {
        double span = std::max(1e-9, s[i].pos - s[i - 1].pos);
        double k = (x - s[i - 1].pos) / span;
        auto mix = [&](std::uint8_t a, std::uint8_t b) {
            return std::uint8_t(std::lround(a + (b - a) * k)); };
        return {mix(s[i-1].color.r, s[i].color.r), mix(s[i-1].color.g, s[i].color.g),
                mix(s[i-1].color.b, s[i].color.b), mix(s[i-1].color.a, s[i].color.a)};
    }
    return s.back().color;
}

ShaderParams ShaderParams::clamped() const {
    ShaderParams p = *this;
    p.speed = std::clamp(p.speed, 0.0, 4.0);
    p.scale = std::clamp(p.scale, 0.1, 8.0);
    p.intensity = std::clamp(p.intensity, 0.0, 2.0);
    p.hueShift = fract(p.hueShift);
    p.complexity = clamp01(p.complexity);
    p.centerX = clamp01(p.centerX); p.centerY = clamp01(p.centerY);
    p.rotationDeg = std::clamp(p.rotationDeg, -180.0, 180.0);
    p.audioLevel = clamp01(p.audioLevel);
    for (auto& b : p.bands) b = clamp01(b);
    p.beatPhase = fract(p.beatPhase);
    return p;
}
std::string ShaderParams::serialize() const {
    std::ostringstream o;
    o << "speed=" << speed << ";scale=" << scale << ";intensity=" << intensity
      << ";hue=" << hueShift << ";complexity=" << complexity
      << ";cx=" << centerX << ";cy=" << centerY << ";rot=" << rotationDeg
      << ";audio=" << audioLevel << ";beat=" << beatPhase << ";seed=" << seed
      << ";palette=" << palette << ";bands=";
    for (size_t i = 0; i < bands.size(); ++i) { if (i) o << ','; o << bands[i]; }
    return o.str();
}
ShaderParams ShaderParams::deserialize(const std::string& s) {
    ShaderParams p;
    std::istringstream in(s); std::string kv;
    auto num = [](const std::string& v, double d) {
        try { return std::stod(v); } catch (...) { return d; } };
    while (std::getline(in, kv, ';')) {
        auto eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string k = kv.substr(0, eq), v = kv.substr(eq + 1);
        if (k == "speed") p.speed = num(v, p.speed);
        else if (k == "scale") p.scale = num(v, p.scale);
        else if (k == "intensity") p.intensity = num(v, p.intensity);
        else if (k == "hue") p.hueShift = num(v, p.hueShift);
        else if (k == "complexity") p.complexity = num(v, p.complexity);
        else if (k == "cx") p.centerX = num(v, p.centerX);
        else if (k == "cy") p.centerY = num(v, p.centerY);
        else if (k == "rot") p.rotationDeg = num(v, p.rotationDeg);
        else if (k == "audio") p.audioLevel = num(v, p.audioLevel);
        else if (k == "beat") p.beatPhase = num(v, p.beatPhase);
        else if (k == "seed") { try { p.seed = std::stoull(v); } catch (...) {} }
        else if (k == "palette") p.palette = v;
        else if (k == "bands") {
            std::istringstream bs(v); std::string b; size_t i = 0;
            while (std::getline(bs, b, ',') && i < p.bands.size()) p.bands[i++] = num(b, 0);
        }
    }
    return p.clamped();
}

std::vector<UniformDesc> uniformsFor(ShaderKind k) {
    std::vector<UniformDesc> u = {
        {"speed", "Speed", "x", 0, 4, 1}, {"scale", "Scale", "x", 0.1, 8, 1},
        {"intensity", "Intensity", "", 0, 2, 1}, {"hueShift", "Hue shift", "", 0, 1, 0},
        {"complexity", "Complexity", "", 0, 1, 0.5},
        {"centerX", "Center X", "", 0, 1, 0.5}, {"centerY", "Center Y", "", 0, 1, 0.5},
        {"rotationDeg", "Rotation", "deg", -180, 180, 0}};
    if (isAudioReactive(k)) {
        u.push_back({"audioLevel", "Audio level", "", 0, 1, 0});
        u.push_back({"beatPhase", "Beat phase", "", 0, 1, 0});
    }
    return u;
}
bool setUniform(ShaderParams& p, const std::string& name, double v) {
    if (name == "speed") p.speed = v;
    else if (name == "scale") p.scale = v;
    else if (name == "intensity") p.intensity = v;
    else if (name == "hueShift") p.hueShift = v;
    else if (name == "complexity") p.complexity = v;
    else if (name == "centerX") p.centerX = v;
    else if (name == "centerY") p.centerY = v;
    else if (name == "rotationDeg") p.rotationDeg = v;
    else if (name == "audioLevel") p.audioLevel = v;
    else if (name == "beatPhase") p.beatPhase = v;
    else return false;
    p = p.clamped();
    return true;
}
std::optional<double> getUniform(const ShaderParams& p, const std::string& name) {
    if (name == "speed") return p.speed;
    if (name == "scale") return p.scale;
    if (name == "intensity") return p.intensity;
    if (name == "hueShift") return p.hueShift;
    if (name == "complexity") return p.complexity;
    if (name == "centerX") return p.centerX;
    if (name == "centerY") return p.centerY;
    if (name == "rotationDeg") return p.rotationDeg;
    if (name == "audioLevel") return p.audioLevel;
    if (name == "beatPhase") return p.beatPhase;
    return std::nullopt;
}

double hashNoise2(double x, double y, std::uint64_t seed) {
    auto ix = std::int64_t(std::floor(x)), iy = std::int64_t(std::floor(y));
    std::uint64_t h = hash64(seed ^ (std::uint64_t(ix) * 0x9E3779B97F4A7C15ull) ^
                             (std::uint64_t(iy) * 0xC2B2AE3D27D4EB4Full));
    return double(h >> 11) / double(1ull << 53);
}
double valueNoise(double x, double y, std::uint64_t seed) {
    double ix = std::floor(x), iy = std::floor(y);
    double fx = x - ix, fy = y - iy;
    double ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
    double a = hashNoise2(ix, iy, seed), b = hashNoise2(ix + 1, iy, seed);
    double c = hashNoise2(ix, iy + 1, seed), d = hashNoise2(ix + 1, iy + 1, seed);
    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
}
double fbm(double x, double y, int octaves, std::uint64_t seed) {
    octaves = std::clamp(octaves, 1, 8);
    double sum = 0, amp = 0.5, norm = 0;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * valueNoise(x, y, seed + std::uint64_t(i) * 101);
        norm += amp; amp *= 0.5; x = x * 2.03 + 11.3; y = y * 2.03 + 7.7;
    }
    return norm > 0 ? sum / norm : 0;
}

namespace {
// Field value 0..1 (palette coordinate) + brightness multiplier.
struct Field { double t = 0, bright = 1; };
Field evalShader(ShaderKind kind, double u, double v, double aspect,
                 double time, const ShaderParams& p) {
    double x = (u - p.centerX) * aspect, y = v - p.centerY;
    double rot = p.rotationDeg * kPi / 180.0;
    double rx = x * std::cos(rot) - y * std::sin(rot);
    double ry = x * std::sin(rot) + y * std::cos(rot);
    x = rx; y = ry;
    double r = std::sqrt(x * x + y * y);
    double ang = std::atan2(y, x);
    double s = p.scale, t = time;
    int oct = 2 + int(std::lround(p.complexity * 5));
    switch (kind) {
    case ShaderKind::Plasma: {
        double val = std::sin(x * 6 * s + t) + std::sin(y * 5 * s - t * 0.8) +
                     std::sin((x + y) * 4 * s + t * 0.6) +
                     std::sin(r * 9 * s - t * 1.4);
        return {val / 8 + 0.5, 1};
    }
    case ShaderKind::GradientFlow:
        return {fract(u * s + 0.25 * std::sin(v * 4 + t) + t * 0.05), 1};
    case ShaderKind::NoiseFbm: {
        double n = fbm(u * 4 * s + t * 0.15, v * 4 * s - t * 0.1, oct, p.seed);
        return {n, 0.35 + n};
    }
    case ShaderKind::Liquid: {
        double qx = fbm(u * 3 * s + t * 0.2, v * 3 * s, oct, p.seed);
        double qy = fbm(u * 3 * s + 5.2, v * 3 * s + t * 0.17, oct, p.seed + 7);
        double n = fbm((u + qx) * 3 * s, (v + qy) * 3 * s + t * 0.1, oct, p.seed + 13);
        return {n, 0.3 + n * 1.1};
    }
    case ShaderKind::Voronoi: {
        double cells = 3 + p.complexity * 9;
        double px = u * cells * s + t * 0.2, py = v * cells * s;
        double ix = std::floor(px), iy = std::floor(py);
        double f1 = 1e9, f2 = 1e9, id = 0;
        for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
            double cx = ix + i, cy = iy + j;
            double ox = hashNoise2(cx, cy, p.seed), oy = hashNoise2(cx, cy, p.seed + 31);
            double dx = cx + 0.5 + 0.35 * std::sin(t + ox * 6.28) - px;
            double dy = cy + 0.5 + 0.35 * std::cos(t * 0.9 + oy * 6.28) - py;
            double d = dx * dx + dy * dy;
            if (d < f1) { f2 = f1; f1 = d; id = hashNoise2(cx, cy, p.seed + 57); }
            else if (d < f2) f2 = d;
        }
        double edge = smooth(0.0, 0.12, std::sqrt(f2) - std::sqrt(f1));
        return {id, 0.25 + 0.75 * edge};
    }
    case ShaderKind::Kaleidoscope: {
        double seg = 4 + std::floor(p.complexity * 8);
        double a = std::fmod(std::abs(ang) + t * 0.15, 2 * kPi / seg);
        a = std::abs(a - kPi / seg);
        double kx = std::cos(a) * r, ky = std::sin(a) * r;
        double n = fbm(kx * 6 * s + t * 0.2, ky * 6 * s, oct, p.seed);
        return {n, 0.4 + n};
    }
    case ShaderKind::Rings: {
        double pulse = 1 + p.audioLevel * 0.8 * std::exp(-p.beatPhase * 4);
        double val = 0.5 + 0.5 * std::sin(r * 28 * s * pulse - t * 3);
        return {val, 0.25 + val};
    }
    case ShaderKind::Waves: {
        double val = 0.5 + 0.5 * std::sin((x * 3 + std::sin(y * 6 * s + t) * 0.6) * 4 * s + t * 2);
        return {val, 0.3 + val * 0.9};
    }
    case ShaderKind::Starfield: {
        double bright = 0.03, tt = 0.85;
        for (int layer = 0; layer < 3; ++layer) {
            double depth = 1.0 + layer;
            double px = (x / (0.25 + r) * 0.5 + 0.5) * 6 * s * depth + t * (0.4 + layer * 0.3);
            double py = (y / (0.25 + r) * 0.5 + 0.5) * 6 * s * depth;
            double h = hashNoise2(std::floor(px), std::floor(py), p.seed + layer * 17);
            double fx = fract(px) - 0.5, fy = fract(py) - 0.5;
            double d = std::sqrt(fx * fx + fy * fy);
            if (h > 0.82) bright += smooth(0.18, 0.0, d) * (h - 0.8) * 4 / depth;
        }
        return {tt, std::min(1.5, bright)};
    }
    case ShaderKind::Tunnel: {
        double depth = 0.35 / (r + 0.05);
        double val = fract(depth * s - t * 0.7);
        double spokes = 0.5 + 0.5 * std::sin(ang * (6 + std::floor(p.complexity * 10)));
        return {val, (0.25 + 0.75 * val) * (0.6 + 0.4 * spokes) * smooth(0.0, 0.12, r)};
    }
    case ShaderKind::Aurora: {
        double band = std::exp(-std::pow((v - 0.45 - 0.18 * std::sin(u * 5 * s + t * 0.7)
                        - 0.1 * fbm(u * 4 * s, t * 0.2, 3, p.seed)) * 4.5, 2));
        double rays = 0.6 + 0.4 * std::sin(u * 60 * s + fbm(u * 8, v * 2, 3, p.seed + 3) * 9);
        return {0.55 + 0.4 * v, band * rays * 1.4 + 0.02};
    }
    case ShaderKind::Metaballs: {
        double field = 0;
        int balls = 3 + int(p.complexity * 5);
        double grow = 1 + p.audioLevel * 0.6;
        for (int i = 0; i < balls; ++i) {
            double ph = i * 2.39996; // golden angle spread
            double bx = 0.32 * std::sin(t * (0.5 + i * 0.13) + ph);
            double by = 0.28 * std::cos(t * (0.43 + i * 0.11) + ph * 1.7);
            double dx = x - bx, dy = y - by;
            field += (0.018 * grow) / (dx * dx + dy * dy + 0.004);
        }
        double m = smooth(0.7, 1.6, field);
        return {0.25 + 0.6 * m, 0.05 + m * 1.2};
    }
    case ShaderKind::GridWarp: {
        double wx = x + 0.08 * std::sin(y * 8 * s + t * 1.5);
        double wy = y + 0.08 * std::cos(x * 8 * s - t * 1.2);
        double gx = std::abs(fract(wx * 8 * s) - 0.5), gy = std::abs(fract(wy * 8 * s) - 0.5);
        double line = smooth(0.46, 0.5, std::max(gx, gy));
        return {0.75, 0.06 + line * 1.2};
    }
    case ShaderKind::SpectrumBars: {
        int band = std::clamp(int(u * 8), 0, 7);
        double idle = 0.08 + 0.05 * (0.5 + 0.5 * std::sin(t * 2.2 + band * 1.3));
        double level = std::max({p.bands[size_t(band)], p.audioLevel * (0.4 + 0.6 * hashNoise2(band, 0, p.seed)), idle});
        double on = (1 - v) <= level ? 1.0 : 0.06;
        double gap = fract(u * 8) < 0.12 ? 0.25 : 1.0;
        double seg = fract(v * 24) < 0.18 ? 0.55 : 1.0;
        return {double(band) / 8 + (1 - v) * 0.25, on * gap * seg};
    }
    case ShaderKind::CheckerPulse: {
        double cells = 4 + std::floor(p.complexity * 8);
        double pulse = 1 + p.audioLevel * 0.35 * std::exp(-p.beatPhase * 5);
        int cx = int(std::floor((u - 0.5) * cells * s * pulse + cells / 2 + t * 0.5));
        int cy = int(std::floor((v - 0.5) * cells * s * pulse + cells / 2));
        bool on = ((cx + cy) & 1) == 0;
        return {on ? 0.85 : 0.08, on ? 1.0 : 0.35};
    }
    case ShaderKind::Spiral: {
        double arms = 2 + std::floor(p.complexity * 5);
        double val = 0.5 + 0.5 * std::sin(ang * arms + r * 22 * s - t * 3);
        return {val, (0.2 + val) * smooth(0.75, 0.1, r)};
    }
    }
    return {};
}
} // namespace

ledvideo::Frame renderShader(ShaderKind kind, int width, int height,
                             double timeSec, const ShaderParams& params) {
    if (width <= 0 || height <= 0) return {};
    ShaderParams p = params.clamped();
    Palette pal = paletteByName(p.palette);
    ledvideo::Frame frame(width, height);
    double aspect = double(width) / height;
    double t = timeSec * p.speed;
    for (int yy = 0; yy < height; ++yy) {
        double v = (yy + 0.5) / height;
        for (int xx = 0; xx < width; ++xx) {
            double u = (xx + 0.5) / width;
            Field f = evalShader(kind, u, v, aspect, t, p);
            auto px = pal.sample(f.t + p.hueShift);
            frame.set(xx, yy, scalePixel(px, f.bright * p.intensity));
        }
    }
    frame.sourceId = "shader:" + toString(kind);
    frame.timestampUs = std::int64_t(timeSec * 1e6);
    return frame;
}

ledvideo::Frame crossfadeFrames(const ledvideo::Frame& a, const ledvideo::Frame& b, double t) {
    if (!a.valid()) return b;
    if (!b.valid() || a.width() != b.width() || a.height() != b.height()) return a;
    double k = clamp01(t);
    ledvideo::Frame out(a.width(), a.height());
    for (size_t i = 0; i < a.pixels().size(); ++i) {
        auto pa = a.pixels()[i], pb = b.pixels()[i];
        auto mix = [&](std::uint8_t x, std::uint8_t y) {
            return std::uint8_t(std::lround(x + (y - x) * k)); };
        out.pixels()[i] = {mix(pa.r, pb.r), mix(pa.g, pb.g), mix(pa.b, pb.b), mix(pa.a, pb.a)};
    }
    return out;
}

ledvideo::Frame renderShaderStack(const std::vector<ShaderLayer>& layers,
                                  int width, int height, double timeSec) {
    ledvideo::Frame out(width, height, {0, 0, 0, 255});
    if (!out.valid()) return out;
    for (auto& layer : layers) {
        if (!layer.enabled || layer.opacity <= 0) continue;
        auto f = renderShader(layer.kind, width, height, timeSec, layer.params);
        out.blit(f, {0, 0, width, height}, {}, ledvideo::FitMode::Stretch,
                 clamp01(layer.opacity), layer.blend, ledvideo::SampleMode::Nearest);
    }
    return out;
}

ShaderSuggestion suggestShader(const std::string& mood, double energy01, double bpm) {
    std::string m = mood;
    for (auto& c : m) c = char(std::tolower((unsigned char)c));
    double e = clamp01(energy01);
    ShaderSuggestion s;
    s.params.speed = bpm > 0 ? std::clamp(bpm / 120.0, 0.4, 2.5) : 0.6 + e;
    s.params.audioLevel = e;
    auto has = [&](const char* w) { return m.find(w) != std::string::npos; };
    if (has("calm") || has("ambient") || has("chill") || has("dream")) {
        s.kind = ShaderKind::Aurora; s.params.palette = "Ocean";
        s.rationale = "slow aurora bands for a calm/ambient moment"; s.confidence = 0.8;
    } else if (has("drop") || has("rave") || has("club") || has("hard")) {
        s.kind = ShaderKind::CheckerPulse; s.params.palette = "Rainbow";
        s.rationale = "beat-pulsing checker for high-energy sections"; s.confidence = 0.85;
    } else if (has("retro") || has("synth") || has("80")) {
        s.kind = ShaderKind::GridWarp; s.params.palette = "Magenta";
        s.rationale = "warped neon grid reads retro/synth"; s.confidence = 0.75;
    } else if (has("space") || has("cosmic") || has("star")) {
        s.kind = ShaderKind::Starfield; s.params.palette = "Ice";
        s.rationale = "starfield for a cosmic theme"; s.confidence = 0.8;
    } else if (has("fire") || has("hot") || has("warm")) {
        s.kind = ShaderKind::Liquid; s.params.palette = "Fire";
        s.rationale = "liquid noise in a fire palette"; s.confidence = 0.75;
    } else if (e > 0.75) {
        s.kind = ShaderKind::SpectrumBars; s.params.palette = "Photon";
        s.rationale = "high energy: audio-reactive spectrum bars"; s.confidence = 0.65;
    } else if (e < 0.3) {
        s.kind = ShaderKind::NoiseFbm; s.params.palette = "Photon";
        s.rationale = "low energy: slow drifting noise"; s.confidence = 0.6;
    } else {
        s.kind = ShaderKind::Plasma; s.params.palette = "Photon";
        s.rationale = "mid energy default: classic plasma"; s.confidence = 0.5;
    }
    s.params = s.params.clamped();
    return s;
}

} // namespace lumen::media2
