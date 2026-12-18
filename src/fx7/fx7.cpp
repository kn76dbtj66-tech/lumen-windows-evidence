// LUMEN fx7 — generative spatial effects. See fx7.hpp for the model.
// Demo-safe: pure computation over caller-fed frames, no output paths.
#include "lumen/fx7/fx7.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <set>

namespace lumen::fx7 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }
double clampd(double v, double lo, double hi) noexcept { return std::clamp(v, lo, hi); }
double fract(double v) noexcept { return v - std::floor(v); }
bool finite(double v) noexcept { return std::isfinite(v); }
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool contains(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string quote(std::string_view s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') { out += "\\n"; continue; }
        out += c;
    }
    return out + "\"";
}
std::vector<std::string> tokenize(std::string_view line) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        std::string tok;
        if (line[i] == '"') {
            ++i;
            while (i < line.size() && line[i] != '"') {
                if (line[i] == '\\' && i + 1 < line.size()) {
                    ++i;
                    tok += (line[i] == 'n') ? '\n' : line[i];
                } else tok += line[i];
                ++i;
            }
            if (i < line.size()) ++i;
        } else {
            while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])))
                tok += line[i++];
        }
        out.push_back(std::move(tok));
    }
    return out;
}
std::vector<std::string> splitLines(std::string_view text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t nl = text.find('\n', start);
        if (nl == std::string_view::npos) { out.emplace_back(text.substr(start)); break; }
        out.emplace_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    return out;
}
bool parseDouble(const std::string& s, double& out) {
    try { std::size_t used = 0; out = std::stod(s, &used); return used == s.size() && finite(out); }
    catch (...) { return false; }
}
bool parseInt(const std::string& s, long long& out) {
    try { std::size_t used = 0; out = std::stoll(s, &used); return used == s.size(); }
    catch (...) { return false; }
}
Rgba lerpRgba(Rgba a, Rgba b, double t) noexcept {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
} // namespace

// ------------------------------------------------------------------ geometry
double dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double length(Vec3 a) noexcept { return std::sqrt(dot(a, a)); }
double distance(Vec3 a, Vec3 b) noexcept { return length(a - b); }
Vec3 normalize(Vec3 a) noexcept {
    const double l = length(a);
    return l > 1e-12 ? a * (1.0 / l) : Vec3{1, 0, 0};
}
RigBounds RigBounds::compute(std::span<const FixtureGeom> rig) noexcept {
    RigBounds b;
    if (rig.empty()) return b;
    b.min = b.max = rig[0].pos;
    for (const FixtureGeom& f : rig) {
        b.min.x = std::min(b.min.x, f.pos.x); b.max.x = std::max(b.max.x, f.pos.x);
        b.min.y = std::min(b.min.y, f.pos.y); b.max.y = std::max(b.max.y, f.pos.y);
        b.min.z = std::min(b.min.z, f.pos.z); b.max.z = std::max(b.max.z, f.pos.z);
    }
    b.centre = (b.min + b.max) * 0.5;
    b.size = b.max - b.min;
    b.diagonal = length(b.size);
    return b;
}

// ------------------------------------------------------------- pure helpers
void Rng::reseed(std::uint64_t seed) noexcept {
    state = seed ? seed : 0x9E3779B97F4A7C15ull;
    for (int i = 0; i < 4; ++i) (void)next(); // warm up weak seeds
}
std::uint64_t Rng::next() noexcept {
    std::uint64_t x = state;
    x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
    state = x;
    return x * 0x2545F4914F6CDD1Dull;
}
double Rng::uniform() noexcept {
    return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0);
}
double Rng::range(double lo, double hi) noexcept { return lo + (hi - lo) * uniform(); }
int Rng::below(int n) noexcept {
    return n <= 0 ? 0 : static_cast<int>(next() % static_cast<std::uint64_t>(n));
}

namespace {
double hashLattice(long long x, long long y, long long z, std::uint64_t seed) noexcept {
    std::uint64_t h = seed + 0x9E3779B97F4A7C15ull;
    h ^= static_cast<std::uint64_t>(x) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 30)) * 0x94D049BB133111EBull;
    h ^= static_cast<std::uint64_t>(y) * 0xBF58476D1CE4E5B9ull;
    h = (h ^ (h >> 27)) * 0x94D049BB133111EBull;
    h ^= static_cast<std::uint64_t>(z) * 0xBF58476D1CE4E5B9ull;
    h ^= h >> 31;
    return static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
}
double smoothstep(double t) noexcept { return t * t * (3.0 - 2.0 * t); }
} // namespace
double valueNoise3(Vec3 p, std::uint64_t seed) noexcept {
    const long long xi = static_cast<long long>(std::floor(p.x));
    const long long yi = static_cast<long long>(std::floor(p.y));
    const long long zi = static_cast<long long>(std::floor(p.z));
    const double xf = smoothstep(p.x - static_cast<double>(xi));
    const double yf = smoothstep(p.y - static_cast<double>(yi));
    const double zf = smoothstep(p.z - static_cast<double>(zi));
    auto L = [&](long long dx, long long dy, long long dz) {
        return hashLattice(xi + dx, yi + dy, zi + dz, seed);
    };
    const double x00 = L(0,0,0) + (L(1,0,0) - L(0,0,0)) * xf;
    const double x10 = L(0,1,0) + (L(1,1,0) - L(0,1,0)) * xf;
    const double x01 = L(0,0,1) + (L(1,0,1) - L(0,0,1)) * xf;
    const double x11 = L(0,1,1) + (L(1,1,1) - L(0,1,1)) * xf;
    const double y0 = x00 + (x10 - x00) * yf;
    const double y1 = x01 + (x11 - x01) * yf;
    return clamp01(y0 + (y1 - y0) * zf);
}
double fbm3(Vec3 p, int octaves, double lacunarity, double gain, std::uint64_t seed) noexcept {
    octaves = std::clamp(octaves, 1, 8);
    double sum = 0, amp = 1, norm = 0;
    Vec3 q = p;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * valueNoise3(q, seed + static_cast<std::uint64_t>(i) * 101ull);
        norm += amp;
        amp *= gain;
        q = q * lacunarity;
    }
    return norm > 0 ? clamp01(sum / norm) : 0.0;
}
double kernelValue(Kernel k, double dist, double radius) noexcept {
    if (radius <= 0 || dist >= radius) return dist <= 0 && radius > 0 ? 1.0 : 0.0;
    const double t = clamp01(dist / radius);
    switch (k) {
        case Kernel::Linear: return 1.0 - t;
        case Kernel::Smooth: return 1.0 - smoothstep(t);
        case Kernel::Gaussian: return std::exp(-4.0 * t * t);
        case Kernel::InverseSquare: {
            const double d = dist + 0.05 * radius;
            return clamp01((0.05 * radius) * (0.05 * radius) / (d * d) * 4.0) * (1.0 - t);
        }
    }
    return 0.0;
}
std::vector<bool> euclideanPattern(int steps, int pulses, int rotation) {
    std::vector<bool> out;
    if (steps <= 0) return out;
    pulses = std::clamp(pulses, 0, steps);
    out.assign(static_cast<std::size_t>(steps), false);
    // Bresenham form of Bjorklund: hit when the accumulator crosses.
    for (int i = 0; i < steps; ++i) {
        const int idx = ((i + rotation) % steps + steps) % steps;
        out[static_cast<std::size_t>(idx)] =
            (i * pulses) % steps < pulses && pulses > 0;
    }
    return out;
}
std::vector<std::uint8_t> wolframStep(std::span<const std::uint8_t> row, int rule, bool wrap) {
    std::vector<std::uint8_t> out(row.size(), 0);
    const int n = static_cast<int>(row.size());
    for (int i = 0; i < n; ++i) {
        auto at = [&](int j) -> int {
            if (wrap) return row[static_cast<std::size_t>(((j % n) + n) % n)] ? 1 : 0;
            return (j < 0 || j >= n) ? 0 : (row[static_cast<std::size_t>(j)] ? 1 : 0);
        };
        const int idx = (at(i - 1) << 2) | (at(i) << 1) | at(i + 1);
        out[static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((rule >> idx) & 1);
    }
    return out;
}
std::pair<unsigned, unsigned> lifeMasks(LifeRule r) noexcept {
    auto mask = [](std::initializer_list<int> counts) {
        unsigned m = 0;
        for (int c : counts) m |= 1u << c;
        return m;
    };
    switch (r) {
        case LifeRule::Life: return {mask({3}), mask({2, 3})};
        case LifeRule::HighLife: return {mask({3, 6}), mask({2, 3})};
        case LifeRule::DayNight: return {mask({3, 6, 7, 8}), mask({3, 4, 6, 7, 8})};
        case LifeRule::Seeds: return {mask({2}), mask({})};
        case LifeRule::Maze: return {mask({3}), mask({1, 2, 3, 4, 5})};
        case LifeRule::Coral: return {mask({3}), mask({4, 5, 6, 7, 8})};
        case LifeRule::BrianBrain: return {mask({2}), mask({})};
    }
    return {mask({3}), mask({2, 3})};
}
void lifeStep(std::span<const std::uint8_t> in, std::span<std::uint8_t> out,
              int w, int h, LifeRule rule, bool wrap) noexcept {
    if (w <= 0 || h <= 0 || in.size() < static_cast<std::size_t>(w * h) ||
        out.size() < static_cast<std::size_t>(w * h)) return;
    const auto [birth, survival] = lifeMasks(rule);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int neighbours = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    int nx = x + dx, ny = y + dy;
                    if (wrap) {
                        nx = ((nx % w) + w) % w;
                        ny = ((ny % h) + h) % h;
                    } else if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    if (in[static_cast<std::size_t>(ny * w + nx)] == 1) ++neighbours;
                }
            }
            const std::uint8_t cur = in[static_cast<std::size_t>(y * w + x)];
            std::uint8_t next = 0;
            if (rule == LifeRule::BrianBrain) {
                next = cur == 1 ? 2 : (cur == 2 ? 0 : (neighbours == 2 ? 1 : 0));
            } else if (cur == 1) {
                next = (survival >> neighbours) & 1u ? 1 : 0;
            } else {
                next = (birth >> neighbours) & 1u ? 1 : 0;
            }
            out[static_cast<std::size_t>(y * w + x)] = next;
        }
    }
}
void grayScottStep(std::span<const double> uIn, std::span<const double> vIn,
                   std::span<double> uOut, std::span<double> vOut, int w, int h,
                   double feed, double kill, double dU, double dV, double dt) noexcept {
    if (w <= 0 || h <= 0) return;
    const std::size_t need = static_cast<std::size_t>(w * h);
    if (uIn.size() < need || vIn.size() < need || uOut.size() < need || vOut.size() < need)
        return;
    auto lap = [&](std::span<const double> a, int x, int y) {
        auto at = [&](int nx, int ny) {
            nx = ((nx % w) + w) % w;
            ny = ((ny % h) + h) % h;
            return a[static_cast<std::size_t>(ny * w + nx)];
        };
        return 0.2 * (at(x - 1, y) + at(x + 1, y) + at(x, y - 1) + at(x, y + 1)) +
               0.05 * (at(x - 1, y - 1) + at(x + 1, y - 1) + at(x - 1, y + 1) + at(x + 1, y + 1)) -
               a[static_cast<std::size_t>(y * w + x)];
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * w + x);
            const double u = uIn[i], v = vIn[i];
            const double uvv = u * v * v;
            uOut[i] = clamp01(u + (dU * lap(uIn, x, y) - uvv + feed * (1.0 - u)) * dt);
            vOut[i] = clamp01(v + (dV * lap(vIn, x, y) + uvv - (feed + kill) * v) * dt);
        }
    }
}
bool grayScottPreset(std::string_view name, double& feed, double& kill) noexcept {
    const std::string n = lower(name);
    struct P { const char* name; double f, k; };
    static constexpr P kPresets[] = {
        {"spots", 0.030, 0.062}, {"stripes", 0.022, 0.051},
        {"mitosis", 0.0367, 0.0649}, {"coral", 0.0545, 0.062},
        {"waves", 0.014, 0.054}, {"maze", 0.029, 0.057},
        {"holes", 0.039, 0.058}, {"chaos", 0.026, 0.051},
    };
    for (const P& p : kPresets)
        if (n == p.name) { feed = p.f; kill = p.k; return true; }
    return false;
}
std::vector<double> markovRow(std::span<const double> weights, double temperature) {
    std::vector<double> out(weights.size(), 0.0);
    if (weights.empty()) return out;
    const double t = std::max(0.01, temperature);
    double sum = 0;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        out[i] = std::pow(std::max(0.0, weights[i]), 1.0 / t);
        sum += out[i];
    }
    if (sum <= 0) {
        for (double& v : out) v = 1.0 / static_cast<double>(out.size());
    } else {
        for (double& v : out) v /= sum;
    }
    return out;
}
Rgba sampleRamp(std::span<const RampStop> stops, double t) noexcept {
    if (stops.empty()) return {t, t, t, 1};
    if (stops.size() == 1 || t <= stops.front().pos) return stops.front().color;
    if (t >= stops.back().pos) return stops.back().color;
    for (std::size_t i = 1; i < stops.size(); ++i) {
        if (t <= stops[i].pos) {
            const double span = stops[i].pos - stops[i - 1].pos;
            const double f = span > 1e-12 ? (t - stops[i - 1].pos) / span : 0.0;
            return lerpRgba(stops[i - 1].color, stops[i].color, f);
        }
    }
    return stops.back().color;
}
std::vector<RampStop> rampPreset(std::string_view name) {
    const std::string n = lower(name);
    if (n == "ice") return {{0, {0.02, 0.05, 0.2, 1}}, {0.5, {0.1, 0.5, 1, 1}}, {1, {0.9, 1, 1, 1}}};
    if (n == "aurora") return {{0, {0.02, 0.1, 0.05, 1}}, {0.45, {0.1, 1, 0.5, 1}},
                               {0.75, {0.2, 0.4, 1, 1}}, {1, {0.8, 0.3, 1, 1}}};
    if (n == "mono") return {{0, {0, 0, 0, 1}}, {1, {1, 1, 1, 1}}};
    if (n == "rainbow") return {{0, {1, 0, 0, 1}}, {0.33, {1, 0.8, 0, 1}},
                                {0.55, {0, 1, 0.3, 1}}, {0.78, {0, 0.4, 1, 1}}, {1, {0.7, 0, 1, 1}}};
    return {{0, {0.05, 0, 0.02, 1}}, {0.4, {0.8, 0.15, 0, 1}},
            {0.75, {1, 0.55, 0.1, 1}}, {1, {1, 0.95, 0.8, 1}}}; // ember
}

// ------------------------------------------------------------------- names
std::string_view genKindName(GenKind k) noexcept {
    switch (k) {
        case GenKind::Field: return "field";
        case GenKind::Particles: return "particles";
        case GenKind::Cellular: return "cellular";
        case GenKind::Reaction: return "reaction";
        case GenKind::Flock: return "flock";
        case GenKind::Pendulum: return "pendulum";
        case GenKind::Euclidean: return "euclidean";
        case GenKind::Markov: return "markov";
        case GenKind::Spectrum: return "spectrum";
    }
    return "field";
}
bool genKindFromName(std::string_view name, GenKind& out) noexcept {
    for (int i = 0; i <= static_cast<int>(GenKind::Spectrum); ++i) {
        const auto k = static_cast<GenKind>(i);
        if (genKindName(k) == name) { out = k; return true; }
    }
    return false;
}
std::string_view fieldKindName(FieldKind k) noexcept {
    switch (k) {
        case FieldKind::PlaneWave: return "plane";
        case FieldKind::Spherical: return "spherical";
        case FieldKind::Cylindrical: return "cylindrical";
        case FieldKind::Interference: return "interference";
        case FieldKind::Vortex: return "vortex";
        case FieldKind::GravityWell: return "gravity";
        case FieldKind::Gradient: return "gradient";
        case FieldKind::Checker3D: return "checker";
        case FieldKind::Noise: return "noise";
        case FieldKind::Shockwave: return "shockwave";
    }
    return "plane";
}
bool fieldKindFromName(std::string_view name, FieldKind& out) noexcept {
    for (int i = 0; i <= static_cast<int>(FieldKind::Shockwave); ++i) {
        const auto k = static_cast<FieldKind>(i);
        if (fieldKindName(k) == name) { out = k; return true; }
    }
    return false;
}

// ------------------------------------------------------------ param registry
std::span<const ParamSpec> paramSpecs(GenKind k) noexcept {
    static const std::vector<ParamSpec> kCommon = {
        {"rate", 0.25, 0.0, 60.0, "cycles or steps per second (not beat-synced)"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
    };
    static const std::vector<ParamSpec> kField = {
        {"rate", 0.25, 0.0, 60.0, "field cycles per second"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"wavelength", 6.0, 0.1, 100.0, "spatial wavelength / cell size (m)"},
        {"falloff", 0.0, 0.0, 3.0, "distance attenuation strength"},
        {"arms", 3.0, 1.0, 16.0, "vortex arm count"},
        {"octaves", 4.0, 1.0, 8.0, "noise fBm octaves"},
        {"shockSpeed", 8.0, 0.1, 60.0, "shockwave ring speed (m/s)"},
    };
    static const std::vector<ParamSpec> kParticles = {
        {"rate", 1.0, 0.0, 8.0, "simulation speed factor"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"count", 128.0, 1.0, 4096.0, "particle count"},
        {"life", 3.0, 0.1, 30.0, "mean particle life (s)"},
        {"speed", 4.0, 0.0, 40.0, "emitter speed (m/s)"},
        {"spread", 0.35, 0.0, 1.0, "cone spread 0..1"},
        {"gravity", -3.0, -30.0, 30.0, "gravity on z (m/s^2)"},
        {"drag", 0.2, 0.0, 5.0, "velocity drag (1/s)"},
        {"radius", 2.5, 0.05, 50.0, "splat kernel radius (m)"},
        {"bounce", 0.6, 0.0, 1.0, "wall restitution"},
        {"emitterSize", 0.5, 0.0, 20.0, "emitter disc radius (m)"},
    };
    static const std::vector<ParamSpec> kCellular = {
        {"rate", 8.0, 0.0, 120.0, "automaton steps per second"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"gridW", 32.0, 2.0, 256.0, "grid width (cells)"},
        {"gridH", 18.0, 1.0, 256.0, "grid height (cells)"},
        {"density", 0.3, 0.0, 1.0, "initial live-cell density"},
        {"wolfram", 0.0, 0.0, 1.0, "1 = Wolfram 1D rule instead of Life"},
        {"ruleNumber", 30.0, 0.0, 255.0, "Wolfram rule 0..255"},
        {"wrap", 1.0, 0.0, 1.0, "wrap grid edges"},
        {"stepsPerBeat", 2.0, 0.25, 16.0, "steps per beat when beat-synced"},
        {"reseedSteps", 0.0, 0.0, 100000.0, "reseed every N steps (0 = never)"},
    };
    static const std::vector<ParamSpec> kReaction = {
        {"rate", 1.0, 0.0, 8.0, "simulation speed factor"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"gridW", 48.0, 4.0, 256.0, "grid width (cells)"},
        {"gridH", 27.0, 4.0, 256.0, "grid height (cells)"},
        {"iterations", 8.0, 1.0, 40.0, "solver iterations per 60fps frame"},
        {"feed", 0.037, 0.0, 0.12, "Gray-Scott feed rate"},
        {"kill", 0.060, 0.0, 0.12, "Gray-Scott kill rate"},
        {"seedSpots", 12.0, 1.0, 128.0, "initial chemical seed spots"},
        {"gain", 3.0, 0.1, 10.0, "v-chemical output gain"},
    };
    static const std::vector<ParamSpec> kFlock = {
        {"rate", 1.0, 0.0, 8.0, "simulation speed factor"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"count", 64.0, 1.0, 1024.0, "boid count"},
        {"speed", 3.0, 0.1, 30.0, "cruise speed (m/s)"},
        {"perception", 3.0, 0.1, 30.0, "neighbour perception radius (m)"},
        {"cohesion", 1.0, 0.0, 4.0, "cohesion weight"},
        {"alignment", 1.0, 0.0, 4.0, "alignment weight"},
        {"separation", 1.2, 0.0, 4.0, "separation weight"},
        {"attractor", 0.5, 0.0, 4.0, "centre attractor / orbit weight"},
        {"radius", 2.5, 0.05, 50.0, "splat kernel radius (m)"},
    };
    static const std::vector<ParamSpec> kPendulum = {
        {"rate", 0.5, 0.0, 10.0, "base frequency (Hz)"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"freqSpread", 0.5, 0.0, 3.0, "frequency spread across fixtures (ratio)"},
        {"phaseSpread", 0.0, 0.0, 4.0, "initial phase spread (cycles)"},
        {"damping", 0.0, 0.0, 1.0, "amplitude damping over time"},
        {"waveform", 0.0, 0.0, 2.0, "0 sine, 1 triangle, 2 pulse"},
    };
    static const std::vector<ParamSpec> kEuclidean = {
        {"rate", 4.0, 0.0, 60.0, "steps per second (not beat-synced)"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"steps", 16.0, 1.0, 64.0, "pattern length (steps)"},
        {"pulses", 5.0, 0.0, 64.0, "hits in the pattern"},
        {"rotation", 0.0, 0.0, 63.0, "pattern rotation (steps)"},
        {"offsetPerFixture", 1.0, -32.0, 32.0, "pattern offset per fixture"},
        {"decay", 0.25, 0.01, 8.0, "gate decay time constant (s)"},
        {"accentEvery", 4.0, 0.0, 64.0, "accent every N steps (0 = off)"},
        {"accentGain", 1.3, 0.0, 3.0, "accent velocity multiplier"},
        {"stepsPerBeat", 2.0, 0.25, 16.0, "steps per beat when beat-synced"},
    };
    static const std::vector<ParamSpec> kMarkov = {
        {"rate", 2.0, 0.0, 60.0, "transitions per second (not beat-synced)"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"temperature", 1.0, 0.05, 6.0, "transition temperature (<1 sharper)"},
        {"glide", 0.2, 0.0, 8.0, "value glide time constant (s)"},
        {"stepsPerBeat", 1.0, 0.25, 16.0, "transitions per beat when beat-synced"},
        {"syncFixtures", 0.0, 0.0, 1.0, "1 = one shared chain for all fixtures"},
    };
    static const std::vector<ParamSpec> kSpectrum = {
        {"rate", 1.0, 0.0, 8.0, "unused speed factor (kept for morphing)"},
        {"phase", 0.0, 0.0, 1.0, "phase offset in cycles"},
        {"size", 1.0, 0.0, 2.0, "output swing scale"},
        {"sharpness", 1.0, 0.1, 6.0, "peak shaping exponent"},
        {"energyScale", 0.0, 0.0, 1.0, "opacity follows audio energy"},
        {"smoothing", 0.5, 0.0, 0.99, "band smoothing 0..1"},
        {"peakDecay", 0.8, 0.0, 10.0, "peak-hold decay (units/s)"},
        {"mirror", 0.0, 0.0, 1.0, "mirror bands around centre"},
        {"tilt", 0.0, -3.0, 3.0, "spectral tilt (high-band emphasis)"},
        {"floor", 0.0, 0.0, 1.0, "noise floor subtracted from bands"},
        {"byIndex", 0.0, 0.0, 1.0, "map by fixture index instead of stage X"},
    };
    switch (k) {
        case GenKind::Field: return kField;
        case GenKind::Particles: return kParticles;
        case GenKind::Cellular: return kCellular;
        case GenKind::Reaction: return kReaction;
        case GenKind::Flock: return kFlock;
        case GenKind::Pendulum: return kPendulum;
        case GenKind::Euclidean: return kEuclidean;
        case GenKind::Markov: return kMarkov;
        case GenKind::Spectrum: return kSpectrum;
    }
    return kCommon;
}
const ParamSpec* findParamSpec(GenKind k, std::string_view name) noexcept {
    for (const ParamSpec& s : paramSpecs(k))
        if (s.name == name) return &s;
    return nullptr;
}

// ----------------------------------------------------------------- generator
double Generator::param(std::string_view name, double fallback) const noexcept {
    for (const auto& [key, v] : params)
        if (key == name) return v;
    if (const ParamSpec* s = findParamSpec(kind, name)) return s->def;
    return fallback;
}
void Generator::setParam(std::string name, double v) { params[std::move(name)] = v; }
void Generator::applyDefaults() {
    for (const ParamSpec& s : paramSpecs(kind))
        if (!params.count(s.name)) params[s.name] = s.def;
}
std::vector<Issue> Generator::validate() const {
    std::vector<Issue> issues;
    auto err = [&](std::string m) { issues.push_back({true, name + ": " + std::move(m)}); };
    auto warn = [&](std::string m) { issues.push_back({false, name + ": " + std::move(m)}); };
    if (name.empty()) warn("unnamed generator");
    if (!finite(opacity) || opacity < 0 || opacity > 1) err("opacity outside 0..1");
    if (beatSync && beatsPerCycle <= 0) err("beatsPerCycle must be > 0");
    for (const auto& [key, v] : params) {
        if (!finite(v)) { err("parameter '" + key + "' is not finite"); continue; }
        if (const ParamSpec* s = findParamSpec(kind, key)) {
            if (v < s->min || v > s->max)
                warn("parameter '" + key + "' outside registry range (clamped at cook)");
        } else warn("unknown parameter '" + key + "'");
    }
    if (length(direction) < 1e-9) warn("zero direction (treated as +x)");
    for (std::size_t i = 1; i < ramp.size(); ++i)
        if (ramp[i].pos < ramp[i - 1].pos) { err("ramp stops not sorted"); break; }
    if (mask == MaskMode::EveryN && maskEveryN <= 0) err("maskEveryN must be > 0");
    if (mask == MaskMode::ExplicitIds && explicitIds.empty()) warn("explicit mask is empty");
    switch (kind) {
        case GenKind::Field:
            if (param("wavelength") <= 0) err("wavelength must be > 0");
            if ((field == FieldKind::Interference || field == FieldKind::GravityWell) &&
                sources.empty()) warn("no sources (centre used as single source)");
            break;
        case GenKind::Particles:
        case GenKind::Flock: {
            const double c = param("count");
            if (c < 1 || c > kMaxParticles) err("count outside 1..4096");
            if (param("radius") <= 0) err("kernel radius must be > 0");
            break;
        }
        case GenKind::Cellular:
        case GenKind::Reaction: {
            const double w = param("gridW"), h = param("gridH");
            if (w < 1 || h < 1 || w * h > kMaxGridCells) err("grid size outside limits");
            break;
        }
        case GenKind::Euclidean:
            if (param("steps") < 1) err("steps must be >= 1");
            if (param("pulses") > param("steps")) warn("pulses > steps (clamped)");
            break;
        case GenKind::Markov: {
            const std::size_t states = stateValues.size();
            if (states < 2) err("markov needs at least 2 states");
            else if (matrix.size() != states * states)
                err("markov matrix is not states x states");
            if (!stateColors.empty() && stateColors.size() != states)
                warn("stateColors size != states (ignored)");
            break;
        }
        default: break;
    }
    if (map.low > map.high) warn("output low > high (inverted range)");
    if (map.gamma <= 0) err("output gamma must be > 0");
    return issues;
}
bool Generator::operator==(const Generator& o) const {
    return name == o.name && kind == o.kind && field == o.field && life == o.life &&
           gridMap == o.gridMap && kernel == o.kernel && enabled == o.enabled &&
           solo == o.solo && locked == o.locked && opacity == o.opacity &&
           blend == o.blend && seed == o.seed && beatSync == o.beatSync &&
           beatsPerCycle == o.beatsPerCycle && params == o.params &&
           centre == o.centre && direction == o.direction && colorA == o.colorA &&
           colorB == o.colorB && ramp == o.ramp && sources == o.sources &&
           mask == o.mask && maskEveryN == o.maskEveryN && maskOffset == o.maskOffset &&
           maskBegin == o.maskBegin && maskEnd == o.maskEnd && maskGroup == o.maskGroup &&
           explicitIds == o.explicitIds && matrix == o.matrix &&
           stateValues == o.stateValues && stateColors == o.stateColors && map == o.map;
}
Generator makeGenerator(GenKind kind, std::string name) {
    Generator g;
    g.kind = kind;
    g.name = name.empty() ? std::string(genKindName(kind)) : std::move(name);
    g.applyDefaults();
    switch (kind) {
        case GenKind::Field:
            g.ramp = rampPreset("aurora");
            g.sources = {{-4, 0, 3}, {4, 0, 3}, {0, 4, 4}};
            break;
        case GenKind::Particles:
            g.centre = {0, 0, 6};
            g.direction = {0, 0, -1};
            g.ramp = rampPreset("ember");
            g.map.panTilt = PanTiltMode::Velocity;
            break;
        case GenKind::Cellular:
            g.ramp = rampPreset("ice");
            break;
        case GenKind::Reaction: {
            double f = 0, kk = 0;
            if (grayScottPreset("mitosis", f, kk)) {
                g.setParam("feed", f);
                g.setParam("kill", kk);
            }
            g.ramp = rampPreset("aurora");
            break;
        }
        case GenKind::Flock:
            g.ramp = rampPreset("rainbow");
            g.map.panTilt = PanTiltMode::Velocity;
            break;
        case GenKind::Pendulum:
            g.ramp = rampPreset("ice");
            g.map.panTilt = PanTiltMode::Swing;
            break;
        case GenKind::Euclidean:
            g.beatSync = true;
            g.map.color = ColorMode::Fixed;
            break;
        case GenKind::Markov: {
            g.beatSync = true;
            g.stateValues = {0.1, 0.45, 0.8, 1.0};
            g.stateColors = {{0.1, 0.1, 0.6, 1}, {0, 0.7, 0.8, 1},
                             {1, 0.5, 0.1, 1}, {1, 0.95, 0.9, 1}};
            g.matrix = {6, 3, 1, 0.2,  2, 5, 3, 0.5,  0.5, 2, 5, 2,  1, 1, 3, 4};
            g.map.color = ColorMode::StateColor;
            break;
        }
        case GenKind::Spectrum:
            g.ramp = rampPreset("ember");
            break;
    }
    return g;
}

double fieldValue(const Generator& g, Vec3 p, double phase) noexcept {
    const double wavelength = std::max(0.05, g.param("wavelength", 6.0));
    const double k = 2.0 * kPi / wavelength;
    const double ph = 2.0 * kPi * phase;
    const Vec3 dir = normalize(g.direction);
    const Vec3 rel = p - g.centre;
    double v = 0.5;
    switch (g.field) {
        case FieldKind::PlaneWave:
            v = 0.5 + 0.5 * std::sin(k * dot(rel, dir) - ph);
            break;
        case FieldKind::Spherical: {
            const double d = length(rel);
            v = 0.5 + 0.5 * std::sin(k * d - ph);
            v *= std::exp(-g.param("falloff") * d / wavelength);
            break;
        }
        case FieldKind::Cylindrical: {
            const double along = dot(rel, dir);
            const double d = length(rel - dir * along);
            v = 0.5 + 0.5 * std::sin(k * d - ph);
            v *= std::exp(-g.param("falloff") * d / wavelength);
            break;
        }
        case FieldKind::Interference: {
            const std::size_t count = g.sources.empty() ? 1 : g.sources.size();
            double sum = 0;
            for (std::size_t i = 0; i < count; ++i)
                sum += std::sin(k * distance(p, g.sources.empty() ? g.centre
                                                                  : g.sources[i]) - ph);
            v = 0.5 + 0.5 * sum / static_cast<double>(count);
            break;
        }
        case FieldKind::Vortex: {
            const double angle = std::atan2(rel.y, rel.x);
            const double r = std::sqrt(rel.x * rel.x + rel.y * rel.y);
            v = 0.5 + 0.5 * std::sin(g.param("arms", 3) * angle + k * r - ph);
            v *= std::exp(-g.param("falloff") * r / wavelength);
            break;
        }
        case FieldKind::GravityWell: {
            const std::size_t count = g.sources.empty() ? 1 : g.sources.size();
            const double pulse = 0.75 + 0.25 * std::sin(ph);
            double sum = 0;
            for (std::size_t i = 0; i < count; ++i) {
                const Vec3 src = g.sources.empty() ? g.centre : g.sources[i];
                const double d = distance(p, src) / (wavelength * 0.5);
                sum += 1.0 / (1.0 + d * d);
            }
            v = clamp01(sum * pulse / (1.0 + 0.5 * (count - 1)));
            break;
        }
        case FieldKind::Gradient: {
            const double t = fract(dot(rel, dir) / wavelength + phase);
            v = 1.0 - std::abs(2.0 * t - 1.0); // triangle ramp
            break;
        }
        case FieldKind::Checker3D: {
            const Vec3 q = (rel - dir * (phase * wavelength)) * (1.0 / wavelength);
            const long long cx = static_cast<long long>(std::floor(q.x));
            const long long cy = static_cast<long long>(std::floor(q.y));
            const long long cz = static_cast<long long>(std::floor(q.z));
            v = ((cx + cy + cz) & 1LL) ? 1.0 : 0.0;
            break;
        }
        case FieldKind::Noise: {
            const Vec3 q = p * (4.0 / wavelength) + dir * (phase * 2.0);
            v = fbm3(q, static_cast<int>(std::lround(g.param("octaves", 4))),
                     2.0, 0.5, g.seed);
            break;
        }
        case FieldKind::Shockwave: {
            const double radius = fract(phase) * 30.0;
            const double d = length(rel);
            const double w = std::max(0.05, wavelength * 0.25);
            const double t = (d - radius) / w;
            v = std::exp(-t * t);
            break;
        }
    }
    const double sharp = g.param("sharpness", 1.0);
    if (sharp != 1.0) v = std::pow(clamp01(v), sharp);
    return clamp01(v);
}

// --------------------------------------------------------------------- scene
int Scene7::add(Generator g) {
    gens_.push_back(std::move(g));
    return static_cast<int>(gens_.size()) - 1;
}
bool Scene7::remove(std::size_t i) {
    if (i >= gens_.size() || gens_[i].locked) return false;
    gens_.erase(gens_.begin() + static_cast<std::ptrdiff_t>(i));
    return true;
}
int Scene7::duplicate(std::size_t i) {
    if (i >= gens_.size()) return -1;
    Generator copy = gens_[i];
    copy.name += " copy";
    copy.locked = false;
    copy.seed += 1;
    gens_.insert(gens_.begin() + static_cast<std::ptrdiff_t>(i) + 1, std::move(copy));
    return static_cast<int>(i) + 1;
}
bool Scene7::move(std::size_t from, std::size_t to) {
    if (from >= gens_.size() || to >= gens_.size() || from == to) return false;
    Generator g = std::move(gens_[from]);
    gens_.erase(gens_.begin() + static_cast<std::ptrdiff_t>(from));
    gens_.insert(gens_.begin() + static_cast<std::ptrdiff_t>(to), std::move(g));
    return true;
}
Generator* Scene7::at(std::size_t i) noexcept {
    return i < gens_.size() ? &gens_[i] : nullptr;
}
const Generator* Scene7::at(std::size_t i) const noexcept {
    return i < gens_.size() ? &gens_[i] : nullptr;
}
std::vector<std::size_t> Scene7::search(std::string_view query) const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < gens_.size(); ++i)
        if (contains(gens_[i].name, query) ||
            contains(genKindName(gens_[i].kind), query))
            out.push_back(i);
    return out;
}
std::size_t Scene7::setEnabledForKind(GenKind kind, bool on) {
    std::size_t n = 0;
    for (Generator& g : gens_)
        if (g.kind == kind && !g.locked) { g.enabled = on; ++n; }
    return n;
}
void Scene7::clearSolo() { for (Generator& g : gens_) g.solo = false; }
std::vector<Issue> Scene7::validate() const {
    std::vector<Issue> issues;
    if (gens_.empty()) issues.push_back({false, name + ": scene has no generators"});
    if (!finite(masterOpacity) || masterOpacity < 0 || masterOpacity > 1)
        issues.push_back({true, name + ": masterOpacity outside 0..1"});
    std::set<std::string> names;
    int solos = 0, enabled = 0;
    for (const Generator& g : gens_) {
        std::vector<Issue> gi = g.validate();
        issues.insert(issues.end(), gi.begin(), gi.end());
        if (!names.insert(g.name).second)
            issues.push_back({false, name + ": duplicate generator name '" + g.name + "'"});
        if (g.solo) ++solos;
        if (g.enabled) ++enabled;
    }
    if (solos > 1) issues.push_back({false, name + ": multiple solo generators"});
    if (!gens_.empty() && enabled == 0)
        issues.push_back({false, name + ": no enabled generators"});
    return issues;
}
bool Scene7::operator==(const Scene7& o) const {
    return name == o.name && category == o.category && tags == o.tags &&
           masterOpacity == o.masterOpacity && blackout == o.blackout && gens_ == o.gens_;
}

void SceneHistory7::push(Scene7 state) {
    undo_.push_back(std::move(state));
    if (undo_.size() > capacity) undo_.erase(undo_.begin());
    redo_.clear();
}
bool SceneHistory7::undo(Scene7& current) {
    if (undo_.empty()) return false;
    redo_.push_back(std::move(current));
    current = std::move(undo_.back());
    undo_.pop_back();
    return true;
}
bool SceneHistory7::redo(Scene7& current) {
    if (redo_.empty()) return false;
    undo_.push_back(std::move(current));
    current = std::move(redo_.back());
    redo_.pop_back();
    return true;
}

// --------------------------------------------------------------- text format
namespace {
std::string vecText(Vec3 v) { return fmt(v.x) + " " + fmt(v.y) + " " + fmt(v.z); }
std::string rgbaText(Rgba c) {
    return fmt(c.r) + " " + fmt(c.g) + " " + fmt(c.b) + " " + fmt(c.a);
}
bool readVec(const std::vector<std::string>& t, std::size_t at, Vec3& out) {
    return t.size() >= at + 3 && parseDouble(t[at], out.x) &&
           parseDouble(t[at + 1], out.y) && parseDouble(t[at + 2], out.z);
}
bool readRgba(const std::vector<std::string>& t, std::size_t at, Rgba& out) {
    return t.size() >= at + 4 && parseDouble(t[at], out.r) &&
           parseDouble(t[at + 1], out.g) && parseDouble(t[at + 2], out.b) &&
           parseDouble(t[at + 3], out.a);
}
} // namespace

std::string sceneToText(const Scene7& s) {
    std::string out = "FX7SCENE 1\n";
    out += "name " + quote(s.name) + " category " + quote(s.category) +
           " master " + fmt(s.masterOpacity) + " blackout " + (s.blackout ? "1" : "0") + "\n";
    out += "tags";
    for (const std::string& t : s.tags) out += " " + quote(t);
    out += "\n";
    const auto& gens = s.generators();
    for (std::size_t i = 0; i < gens.size(); ++i) {
        const Generator& g = gens[i];
        const std::string idx = std::to_string(i);
        out += "gen " + idx + " " + std::string(genKindName(g.kind)) + " " + quote(g.name) +
               " " + (g.enabled ? "1" : "0") + " " + (g.solo ? "1" : "0") + " " +
               (g.locked ? "1" : "0") + " " + fmt(g.opacity) + " " +
               std::to_string(static_cast<int>(g.blend)) + " " + std::to_string(g.seed) +
               " " + (g.beatSync ? "1" : "0") + " " + fmt(g.beatsPerCycle) + " " +
               std::string(fieldKindName(g.field)) + " " +
               std::to_string(static_cast<int>(g.life)) + " " +
               std::to_string(static_cast<int>(g.gridMap)) + " " +
               std::to_string(static_cast<int>(g.kernel)) + " " +
               std::to_string(static_cast<int>(g.mask)) + " " +
               std::to_string(g.maskEveryN) + " " + std::to_string(g.maskOffset) + " " +
               std::to_string(g.maskBegin) + " " + std::to_string(g.maskEnd) + " " +
               std::to_string(g.maskGroup) + "\n";
        for (const auto& [k, v] : g.params)
            out += "param " + idx + " " + k + " " + fmt(v) + "\n";
        out += "centre " + idx + " " + vecText(g.centre) + "\n";
        out += "direction " + idx + " " + vecText(g.direction) + "\n";
        out += "colorA " + idx + " " + rgbaText(g.colorA) + "\n";
        out += "colorB " + idx + " " + rgbaText(g.colorB) + "\n";
        for (const RampStop& st : g.ramp)
            out += "ramp " + idx + " " + fmt(st.pos) + " " + rgbaText(st.color) + "\n";
        for (Vec3 src : g.sources) out += "source " + idx + " " + vecText(src) + "\n";
        if (!g.explicitIds.empty()) {
            out += "explicit " + idx;
            for (int id : g.explicitIds) out += " " + std::to_string(id);
            out += "\n";
        }
        if (!g.matrix.empty()) {
            out += "matrix " + idx;
            for (double v : g.matrix) out += " " + fmt(v);
            out += "\n";
        }
        if (!g.stateValues.empty()) {
            out += "stateValues " + idx;
            for (double v : g.stateValues) out += " " + fmt(v);
            out += "\n";
        }
        for (Rgba c : g.stateColors)
            out += "stateColor " + idx + " " + rgbaText(c) + "\n";
        const OutputMap& m = g.map;
        out += "map " + idx + " " + std::to_string(m.dimmerAttr) + " " +
               (m.driveDimmer ? "1" : "0") + " " + std::to_string(static_cast<int>(m.color)) +
               " " + (m.colorScaleByValue ? "1" : "0") + " " + (m.driveWhite ? "1" : "0") +
               " " + std::to_string(static_cast<int>(m.panTilt)) + " " + fmt(m.panCentre) +
               " " + fmt(m.tiltCentre) + " " + fmt(m.panSize) + " " + fmt(m.tiltSize) +
               " " + fmt(m.low) + " " + fmt(m.high) + " " + fmt(m.gamma) + " " +
               fmt(m.threshold) + " " + (m.invert ? "1" : "0") + "\n";
    }
    out += "end\n";
    return out;
}

bool sceneFromText(std::string_view text, Scene7& out, std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return false;
    };
    const std::vector<std::string> lines = splitLines(text);
    if (lines.empty() || tokenize(lines[0]) != std::vector<std::string>{"FX7SCENE", "1"})
        return fail("missing FX7SCENE 1 header");
    Scene7 tmp;
    bool sawEnd = false;
    auto genAt = [&](const std::vector<std::string>& t, Generator*& g) {
        long long idx = -1;
        if (t.size() < 2 || !parseInt(t[1], idx) || idx < 0 ||
            static_cast<std::size_t>(idx) >= tmp.size())
            return false;
        g = tmp.at(static_cast<std::size_t>(idx));
        return g != nullptr;
    };
    for (std::size_t li = 1; li < lines.size(); ++li) {
        const std::vector<std::string> t = tokenize(lines[li]);
        if (t.empty()) continue;
        const std::string& head = t[0];
        if (head == "end") { sawEnd = true; break; }
        if (head == "name") {
            if (t.size() != 8 || t[2] != "category" || t[4] != "master" || t[6] != "blackout" ||
                !parseDouble(t[5], tmp.masterOpacity))
                return fail("bad name line");
            tmp.name = t[1];
            tmp.category = t[3];
            tmp.blackout = t[7] == "1";
        } else if (head == "tags") {
            tmp.tags.assign(t.begin() + 1, t.end());
        } else if (head == "gen") {
            if (t.size() != 22) return fail("bad gen line");
            Generator g;
            long long idx = -1, blend = 0, seed = 1, life = 0, gm = 0, kern = 0, mask = 0;
            long long every = 2, off = 0, begin = 0, end = -1, group = 0;
            if (!parseInt(t[1], idx) || idx != static_cast<long long>(tmp.size()) ||
                !genKindFromName(t[2], g.kind) || !parseDouble(t[7], g.opacity) ||
                !parseInt(t[8], blend) || !parseInt(t[9], seed) ||
                !parseDouble(t[11], g.beatsPerCycle) ||
                !fieldKindFromName(t[12], g.field) || !parseInt(t[13], life) ||
                !parseInt(t[14], gm) || !parseInt(t[15], kern) || !parseInt(t[16], mask) ||
                !parseInt(t[17], every) || !parseInt(t[18], off) ||
                !parseInt(t[19], begin) || !parseInt(t[20], end) || !parseInt(t[21], group))
                return fail("bad gen line values");
            if (blend < 0 || blend > 7 || life < 0 || life > 6 || gm < 0 || gm > 2 ||
                kern < 0 || kern > 3 || mask < 0 || mask > 6)
                return fail("gen enum out of range");
            g.name = t[3];
            g.enabled = t[4] == "1";
            g.solo = t[5] == "1";
            g.locked = t[6] == "1";
            g.blend = static_cast<BlendMode>(blend);
            g.seed = static_cast<std::uint64_t>(seed);
            g.beatSync = t[10] == "1";
            g.life = static_cast<LifeRule>(life);
            g.gridMap = static_cast<GridMap>(gm);
            g.kernel = static_cast<Kernel>(kern);
            g.mask = static_cast<MaskMode>(mask);
            g.maskEveryN = static_cast<int>(every);
            g.maskOffset = static_cast<int>(off);
            g.maskBegin = static_cast<int>(begin);
            g.maskEnd = static_cast<int>(end);
            g.maskGroup = static_cast<int>(group);
            tmp.add(std::move(g));
        } else if (head == "param") {
            Generator* g = nullptr;
            double v = 0;
            if (t.size() != 4 || !genAt(t, g) || !parseDouble(t[3], v))
                return fail("bad param line");
            g->params[t[2]] = v;
        } else if (head == "centre" || head == "direction" || head == "source") {
            Generator* g = nullptr;
            Vec3 v;
            if (t.size() != 5 || !genAt(t, g) || !readVec(t, 2, v))
                return fail("bad vector line");
            if (head == "centre") g->centre = v;
            else if (head == "direction") g->direction = v;
            else g->sources.push_back(v);
        } else if (head == "colorA" || head == "colorB" || head == "stateColor") {
            Generator* g = nullptr;
            Rgba c;
            if (t.size() != 6 || !genAt(t, g) || !readRgba(t, 2, c))
                return fail("bad colour line");
            if (head == "colorA") g->colorA = c;
            else if (head == "colorB") g->colorB = c;
            else g->stateColors.push_back(c);
        } else if (head == "ramp") {
            Generator* g = nullptr;
            RampStop st;
            if (t.size() != 7 || !genAt(t, g) || !parseDouble(t[2], st.pos) ||
                !readRgba(t, 3, st.color))
                return fail("bad ramp line");
            g->ramp.push_back(st);
        } else if (head == "explicit") {
            Generator* g = nullptr;
            if (!genAt(t, g)) return fail("bad explicit line");
            for (std::size_t i = 2; i < t.size(); ++i) {
                long long id = 0;
                if (!parseInt(t[i], id)) return fail("bad explicit id");
                g->explicitIds.push_back(static_cast<int>(id));
            }
        } else if (head == "matrix" || head == "stateValues") {
            Generator* g = nullptr;
            if (!genAt(t, g)) return fail("bad matrix line");
            std::vector<double>& dst = head == "matrix" ? g->matrix : g->stateValues;
            for (std::size_t i = 2; i < t.size(); ++i) {
                double v = 0;
                if (!parseDouble(t[i], v)) return fail("bad matrix value");
                dst.push_back(v);
            }
        } else if (head == "map") {
            Generator* g = nullptr;
            if (t.size() != 17 || !genAt(t, g)) return fail("bad map line");
            OutputMap& m = g->map;
            long long dim = 0, color = 0, pt = 0;
            if (!parseInt(t[2], dim) || dim < 0 || dim > 65535 ||
                !parseInt(t[4], color) || color < 0 || color > 4 ||
                !parseInt(t[7], pt) || pt < 0 || pt > 4 ||
                !parseDouble(t[8], m.panCentre) || !parseDouble(t[9], m.tiltCentre) ||
                !parseDouble(t[10], m.panSize) || !parseDouble(t[11], m.tiltSize) ||
                !parseDouble(t[12], m.low) || !parseDouble(t[13], m.high) ||
                !parseDouble(t[14], m.gamma) || !parseDouble(t[15], m.threshold))
                return fail("bad map values");
            m.dimmerAttr = static_cast<AttributeId>(dim);
            m.driveDimmer = t[3] == "1";
            m.color = static_cast<ColorMode>(color);
            m.colorScaleByValue = t[5] == "1";
            m.driveWhite = t[6] == "1";
            m.panTilt = static_cast<PanTiltMode>(pt);
            m.invert = t[16] == "1";
        } else {
            return fail("unknown line '" + head + "'");
        }
    }
    if (!sawEnd) return fail("missing end");
    out = std::move(tmp);
    return true;
}

SceneDiff7 diffScenes(const Scene7& a, const Scene7& b) {
    SceneDiff7 d;
    d.masterChanged = a.masterOpacity != b.masterOpacity || a.blackout != b.blackout;
    std::set<std::string> aNames, bNames;
    for (const Generator& g : a.generators()) aNames.insert(g.name);
    for (const Generator& g : b.generators()) bNames.insert(g.name);
    for (std::size_t i = 0; i < b.size(); ++i)
        if (!aNames.count(b.at(i)->name)) d.added.push_back(i);
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!bNames.count(a.at(i)->name)) { d.removed.push_back(i); continue; }
        for (const Generator& g : b.generators())
            if (g.name == a.at(i)->name && !(g == *a.at(i))) d.changed.push_back(i);
    }
    return d;
}
Scene7 morphScenes(const Scene7& a, const Scene7& b, double t) {
    t = clamp01(t);
    Scene7 out = a;
    out.masterOpacity = a.masterOpacity + (b.masterOpacity - a.masterOpacity) * t;
    for (std::size_t i = 0; i < out.size() && i < b.size(); ++i) {
        Generator* g = out.at(i);
        const Generator* o = b.at(i);
        if (g->kind != o->kind) continue;
        g->opacity += (o->opacity - g->opacity) * t;
        g->centre = g->centre + (o->centre - g->centre) * t;
        g->direction = g->direction + (o->direction - g->direction) * t;
        g->colorA = lerpRgba(g->colorA, o->colorA, t);
        g->colorB = lerpRgba(g->colorB, o->colorB, t);
        for (auto& [key, v] : g->params) {
            const auto it = o->params.find(key);
            if (it != o->params.end()) v += (it->second - v) * t;
        }
        g->map.low += (o->map.low - g->map.low) * t;
        g->map.high += (o->map.high - g->map.high) * t;
        g->map.panSize += (o->map.panSize - g->map.panSize) * t;
        g->map.tiltSize += (o->map.tiltSize - g->map.tiltSize) * t;
    }
    return out;
}
Scene7 varyScene(const Scene7& s, std::uint64_t seed, double amount) {
    amount = clamp01(amount);
    Scene7 out = s;
    Rng rng(seed);
    for (std::size_t i = 0; i < out.size(); ++i) {
        Generator* g = out.at(i);
        if (g->locked) continue;
        g->seed ^= rng.next();
        for (const ParamSpec& spec : paramSpecs(g->kind)) {
            // Structural params stay put so the variation still cooks the same.
            if (spec.name == "count" || spec.name == "gridW" || spec.name == "gridH" ||
                spec.name == "steps" || spec.name == "wolfram" || spec.name == "wrap" ||
                spec.name == "mirror" || spec.name == "byIndex" ||
                spec.name == "syncFixtures")
                continue;
            const double cur = g->param(spec.name);
            const double jitter = (rng.uniform() * 2.0 - 1.0) * amount *
                                  (spec.max - spec.min) * 0.25;
            g->setParam(spec.name, clampd(cur + jitter, spec.min, spec.max));
        }
        const double hueShift = (rng.uniform() - 0.5) * amount * 0.5;
        auto shift = [&](Rgba c) {
            fx3::Hsv hsv = fx3::rgbToHsv(c);
            hsv.h = std::fmod(hsv.h + hueShift * 360.0 + 360.0, 360.0);
            return fx3::hsvToRgb(hsv, c.a);
        };
        g->colorA = shift(g->colorA);
        g->colorB = shift(g->colorB);
        for (RampStop& st : g->ramp) st.color = shift(st.color);
    }
    return out;
}

// ---------------------------------------------------------------- cook/eval
namespace {
bool maskIncludes(const Generator& g, std::size_t i, const FixtureGeom& f, std::size_t n) {
    switch (g.mask) {
        case MaskMode::All: return true;
        case MaskMode::Odd: return i % 2 == 1;
        case MaskMode::Even: return i % 2 == 0;
        case MaskMode::EveryN: {
            const int every = std::max(1, g.maskEveryN);
            return static_cast<int>(i % static_cast<std::size_t>(every)) ==
                   ((g.maskOffset % every) + every) % every;
        }
        case MaskMode::Range: {
            const int end = g.maskEnd < 0 ? static_cast<int>(n) - 1 : g.maskEnd;
            return static_cast<int>(i) >= g.maskBegin && static_cast<int>(i) <= end;
        }
        case MaskMode::Group: return f.group == g.maskGroup;
        case MaskMode::ExplicitIds:
            return std::find(g.explicitIds.begin(), g.explicitIds.end(), f.id) !=
                   g.explicitIds.end();
    }
    return true;
}
double shapedValue(const Generator& g, double v) noexcept {
    v = clamp01(v);
    if (g.map.invert) v = 1.0 - v;
    const double thr = clamp01(g.map.threshold);
    if (thr > 0) v = v <= thr ? 0.0 : (v - thr) / (1.0 - thr);
    if (g.map.gamma != 1.0) v = std::pow(v, std::max(0.01, g.map.gamma));
    return v;
}
} // namespace

int CookedScene7::colOf(AttributeId a) const noexcept {
    for (std::size_t i = 0; i < attrs_.size(); ++i)
        if (attrs_[i] == a) return static_cast<int>(i);
    return -1;
}
double CookedScene7::valueAt(std::size_t gi, std::size_t fi) const noexcept {
    if (gi >= gens_.size() || fi >= gens_[gi].value.size()) return 0.0;
    return gens_[gi].value[fi];
}
std::size_t CookedScene7::aliveParticles(std::size_t gi) const noexcept {
    if (gi >= gens_.size()) return 0;
    std::size_t n = 0;
    for (const Agent& a : gens_[gi].agents)
        if (a.life > 0) ++n;
    return n;
}

void CookedScene7::resetGen(CookedGen& cg) noexcept {
    const Generator& g = cg.gen;
    cg.rng.reseed(g.seed * 2654435761ull +
                  static_cast<std::uint64_t>(g.kind) * 40503ull + 1);
    cg.clock = g.param("phase");
    cg.stepAcc = 0;
    cg.lastStep = -1;
    cg.shockT = 0;
    cg.shockArmed = true;
    std::fill(cg.value.begin(), cg.value.end(), 0.0);
    std::fill(cg.auxPan.begin(), cg.auxPan.end(), 0.0);
    std::fill(cg.auxTilt.begin(), cg.auxTilt.end(), 0.0);
    std::fill(cg.auxHue.begin(), cg.auxHue.end(), 0.0);
    std::fill(cg.envelope.begin(), cg.envelope.end(), 0.0);
    std::fill(cg.smoothVal.begin(), cg.smoothVal.end(), 0.0);
    const Vec3 lo = bounds_.min - Vec3{1, 1, 0.5};
    const Vec3 hi = bounds_.max + Vec3{1, 1, 1.5};
    auto randomInBox = [&]() {
        return Vec3{cg.rng.range(lo.x, hi.x), cg.rng.range(lo.y, hi.y),
                    cg.rng.range(lo.z, hi.z)};
    };
    auto randomDir = [&]() {
        return normalize(Vec3{cg.rng.range(-1, 1), cg.rng.range(-1, 1),
                              cg.rng.range(-1, 1)});
    };
    if (g.kind == GenKind::Particles) {
        const double life = std::max(0.05, g.param("life", 3));
        for (Agent& a : cg.agents) {
            a.pos = randomInBox();
            a.vel = randomDir() * g.param("speed", 4) * cg.rng.range(0.2, 1.0);
            a.maxLife = life * cg.rng.range(0.5, 1.5);
            a.life = a.maxLife * cg.rng.uniform();
            a.hue = cg.rng.uniform();
        }
    } else if (g.kind == GenKind::Flock) {
        for (Agent& a : cg.agents) {
            a.pos = randomInBox();
            a.vel = randomDir() * g.param("speed", 3);
            a.maxLife = a.life = 1e9;
            a.hue = cg.rng.uniform();
        }
    } else if (g.kind == GenKind::Cellular) {
        const double density = clamp01(g.param("density", 0.3));
        for (std::uint8_t& c : cg.grid)
            c = cg.rng.uniform() < density ? 1 : 0;
        std::fill(cg.gridNext.begin(), cg.gridNext.end(), 0);
    } else if (g.kind == GenKind::Reaction) {
        std::fill(cg.rdU.begin(), cg.rdU.end(), 1.0);
        std::fill(cg.rdV.begin(), cg.rdV.end(), 0.0);
        const int spots = static_cast<int>(std::lround(g.param("seedSpots", 12)));
        for (int s = 0; s < spots && cg.gridW > 0; ++s) {
            const int cx = cg.rng.below(cg.gridW), cy = cg.rng.below(cg.gridH);
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {
                    const int x = ((cx + dx) % cg.gridW + cg.gridW) % cg.gridW;
                    const int y = ((cy + dy) % cg.gridH + cg.gridH) % cg.gridH;
                    const std::size_t i = static_cast<std::size_t>(y * cg.gridW + x);
                    cg.rdU[i] = 0.5;
                    cg.rdV[i] = 0.25;
                }
        }
    } else if (g.kind == GenKind::Markov) {
        const int states = static_cast<int>(g.stateValues.size());
        for (int& st : cg.markovState) st = states > 0 ? cg.rng.below(states) : 0;
        for (std::size_t i = 0; i < cg.smoothVal.size(); ++i)
            cg.smoothVal[i] = states > 0
                ? g.stateValues[static_cast<std::size_t>(cg.markovState[i])] : 0.0;
    }
}
void CookedScene7::reset() noexcept {
    elapsed_ = 0;
    for (CookedGen& cg : gens_) resetGen(cg);
}

void CookedScene7::copyState(CookedGen& dst, const CookedGen& src) noexcept {
    dst.clock = src.clock;
    dst.stepAcc = src.stepAcc;
    dst.lastStep = src.lastStep;
    dst.rng = src.rng;
    dst.shockArmed = src.shockArmed;
    dst.shockT = src.shockT;
    auto cp = [](auto& d, const auto& s) {
        if (d.size() == s.size()) std::copy(s.begin(), s.end(), d.begin());
    };
    cp(dst.value, src.value); cp(dst.auxPan, src.auxPan);
    cp(dst.auxTilt, src.auxTilt); cp(dst.auxHue, src.auxHue);
    cp(dst.agents, src.agents); cp(dst.grid, src.grid); cp(dst.gridNext, src.gridNext);
    cp(dst.rdU, src.rdU); cp(dst.rdV, src.rdV); cp(dst.rdU2, src.rdU2); cp(dst.rdV2, src.rdV2);
    cp(dst.markovState, src.markovState); cp(dst.smoothVal, src.smoothVal);
    cp(dst.envelope, src.envelope);
}

void CookedScene7::stepGen(CookedGen& cg, const EvalInput7& in) noexcept {
    const Generator& g = cg.gen;
    const std::size_t n = rig_.size();
    const double dt = std::max(0.0, in.dtSec);
    const double bpm = in.bpm > 1.0 ? in.bpm : 120.0;
    const double cyclesPerSec = g.beatSync ? (bpm / 60.0) / std::max(0.01, g.beatsPerCycle)
                                           : g.param("rate");
    const double simSpeed = g.beatSync ? bpm / 120.0 : g.param("rate", 1.0);
    if (in.trigger) {
        switch (g.kind) {
            case GenKind::Field: cg.shockT = 0; break;
            case GenKind::Cellular: {
                const double density = clamp01(g.param("density", 0.3));
                for (std::uint8_t& c : cg.grid) c = cg.rng.uniform() < density ? 1 : 0;
                break;
            }
            case GenKind::Particles:
                for (Agent& a : cg.agents) a.life = std::min(a.life, 0.001);
                break;
            case GenKind::Flock:
                for (Agent& a : cg.agents)
                    a.vel = a.vel + Vec3{cg.rng.range(-1, 1), cg.rng.range(-1, 1),
                                         cg.rng.range(-0.5, 0.5)} * g.param("speed", 3);
                break;
            case GenKind::Pendulum: cg.clock = g.param("phase"); break;
            case GenKind::Euclidean:
                std::fill(cg.envelope.begin(), cg.envelope.end(), 1.0);
                break;
            case GenKind::Markov: cg.lastStep = -2; break; // force transition
            default: break;
        }
    }

    switch (g.kind) {
        case GenKind::Field: {
            cg.clock += dt * cyclesPerSec;
            double phase = cg.clock;
            if (g.field == FieldKind::Shockwave) {
                cg.shockT += dt;
                const double period = cyclesPerSec > 1e-6 ? 1.0 / cyclesPerSec : 4.0;
                if (cg.shockT >= period) cg.shockT = std::fmod(cg.shockT, period);
                phase = g.param("phase") +
                        cg.shockT * g.param("shockSpeed", 8) / 30.0;
            }
            for (std::size_t i = 0; i < n; ++i) {
                if (!cg.mask[i]) { cg.value[i] = 0; continue; }
                cg.value[i] = fieldValue(g, rig_[i].pos, phase);
                if (g.map.panTilt == PanTiltMode::Orbit) {
                    const Vec3 rel = rig_[i].pos - g.centre;
                    const double ang = std::atan2(rel.y, rel.x) + 2.0 * kPi * phase;
                    cg.auxPan[i] = std::cos(ang);
                    cg.auxTilt[i] = std::sin(ang);
                } else if (g.map.panTilt == PanTiltMode::FieldGradient) {
                    const double eps = 0.25;
                    cg.auxPan[i] = clampd(
                        (fieldValue(g, rig_[i].pos + Vec3{eps, 0, 0}, phase) -
                         fieldValue(g, rig_[i].pos - Vec3{eps, 0, 0}, phase)) * 2.0, -1, 1);
                    cg.auxTilt[i] = clampd(
                        (fieldValue(g, rig_[i].pos + Vec3{0, 0, eps}, phase) -
                         fieldValue(g, rig_[i].pos - Vec3{0, 0, eps}, phase)) * 2.0, -1, 1);
                }
            }
            break;
        }
        case GenKind::Particles:
        case GenKind::Flock: {
            const double sdt = dt * std::max(0.0, simSpeed);
            const Vec3 lo = bounds_.min - Vec3{1, 1, 0.5};
            const Vec3 hi = bounds_.max + Vec3{1, 1, 1.5};
            if (g.kind == GenKind::Particles) {
                const Vec3 dir = normalize(g.direction);
                const double life = std::max(0.05, g.param("life", 3));
                for (Agent& a : cg.agents) {
                    a.life -= sdt;
                    if (a.life <= 0) { // respawn at emitter
                        const double ang = cg.rng.uniform() * 2.0 * kPi;
                        const double rr = g.param("emitterSize", 0.5) *
                                          std::sqrt(cg.rng.uniform());
                        a.pos = g.centre + Vec3{std::cos(ang) * rr, std::sin(ang) * rr, 0};
                        Vec3 jitter{cg.rng.range(-1, 1), cg.rng.range(-1, 1),
                                    cg.rng.range(-1, 1)};
                        a.vel = normalize(dir + jitter * g.param("spread", 0.35)) *
                                g.param("speed", 4) * cg.rng.range(0.5, 1.3);
                        a.maxLife = life * cg.rng.range(0.5, 1.5);
                        a.life = a.maxLife;
                        a.hue = cg.rng.uniform();
                    }
                    a.vel.z += g.param("gravity", -3) * sdt;
                    a.vel = a.vel * std::exp(-g.param("drag", 0.2) * sdt);
                    a.pos = a.pos + a.vel * sdt;
                    const double bounce = clamp01(g.param("bounce", 0.6));
                    auto reflect = [&](double& p, double& v, double mn, double mx) {
                        if (p < mn) { p = mn; v = std::abs(v) * bounce; }
                        if (p > mx) { p = mx; v = -std::abs(v) * bounce; }
                    };
                    reflect(a.pos.x, a.vel.x, lo.x, hi.x);
                    reflect(a.pos.y, a.vel.y, lo.y, hi.y);
                    reflect(a.pos.z, a.vel.z, lo.z, hi.z);
                }
            } else {
                const double perception = std::max(0.05, g.param("perception", 3));
                const double cruise = std::max(0.05, g.param("speed", 3));
                // Forces accumulate into aux via a scratch pass over agents:
                // velocity update uses neighbour state from frame start.
                for (Agent& a : cg.agents) {
                    Vec3 cohesion{0, 0, 0}, alignment{0, 0, 0}, separation{0, 0, 0};
                    int neighbours = 0;
                    for (const Agent& b : cg.agents) {
                        if (&b == &a) continue;
                        const double d = distance(a.pos, b.pos);
                        if (d > perception || d < 1e-9) continue;
                        ++neighbours;
                        cohesion = cohesion + b.pos;
                        alignment = alignment + b.vel;
                        separation = separation + (a.pos - b.pos) * (1.0 / (d * d));
                    }
                    Vec3 force{0, 0, 0};
                    if (neighbours > 0) {
                        const double inv = 1.0 / neighbours;
                        force = force + (cohesion * inv - a.pos) *
                                            (g.param("cohesion", 1) * 0.5);
                        force = force + (alignment * inv - a.vel) *
                                            (g.param("alignment", 1) * 0.8);
                        force = force + separation * (g.param("separation", 1.2) * 2.0);
                    }
                    const Vec3 toCentre = g.centre - a.pos;
                    const double dc = std::max(0.1, length(toCentre));
                    const Vec3 tangent = normalize(cross(Vec3{0, 0, 1}, toCentre));
                    force = force + toCentre * (g.param("attractor", 0.5) * 0.3 / dc) +
                            tangent * (g.param("attractor", 0.5) * cruise * 0.4);
                    // Soft bounds steering.
                    if (a.pos.x < lo.x) force.x += (lo.x - a.pos.x) * 4;
                    if (a.pos.x > hi.x) force.x -= (a.pos.x - hi.x) * 4;
                    if (a.pos.y < lo.y) force.y += (lo.y - a.pos.y) * 4;
                    if (a.pos.y > hi.y) force.y -= (a.pos.y - hi.y) * 4;
                    if (a.pos.z < lo.z) force.z += (lo.z - a.pos.z) * 4;
                    if (a.pos.z > hi.z) force.z -= (a.pos.z - hi.z) * 4;
                    a.vel = a.vel + force * sdt;
                    const double sp = length(a.vel);
                    if (sp > cruise * 1.6) a.vel = a.vel * (cruise * 1.6 / sp);
                    else if (sp < cruise * 0.35 && sp > 1e-9)
                        a.vel = a.vel * (cruise * 0.35 / sp);
                    a.pos = a.pos + a.vel * sdt;
                }
            }
            const double radius = std::max(0.05, g.param("radius", 2.5));
            const double velScale = std::max(0.1, g.param("speed", 3));
            for (std::size_t i = 0; i < n; ++i) {
                if (!cg.mask[i]) { cg.value[i] = 0; continue; }
                double sum = 0, wPan = 0, wTilt = 0, wHue = 0;
                for (const Agent& a : cg.agents) {
                    if (a.life <= 0) continue;
                    const double d = distance(rig_[i].pos, a.pos);
                    if (d >= radius) continue;
                    double w = kernelValue(g.kernel, d, radius);
                    if (g.kind == GenKind::Particles && a.maxLife > 0) {
                        const double frac = clamp01(a.life / a.maxLife);
                        w *= std::sin(kPi * (1.0 - frac)); // fade in/out
                    }
                    sum += w;
                    wPan += w * clampd(a.vel.x / velScale, -1, 1);
                    wTilt += w * clampd(a.vel.z / velScale, -1, 1);
                    wHue += w * a.hue;
                }
                cg.value[i] = clamp01(sum);
                if (sum > 1e-9) {
                    cg.auxPan[i] = clampd(wPan / sum, -1, 1);
                    cg.auxTilt[i] = clampd(wTilt / sum, -1, 1);
                    cg.auxHue[i] = wHue / sum;
                }
            }
            break;
        }
        case GenKind::Cellular: {
            const double stepsPerSec = g.beatSync
                ? (bpm / 60.0) * g.param("stepsPerBeat", 2)
                : g.param("rate", 8);
            cg.stepAcc += dt * std::max(0.0, stepsPerSec);
            int steps = static_cast<int>(cg.stepAcc);
            if (steps > 0) {
                cg.stepAcc -= steps;
                steps = std::min(steps, 16);
                const bool wrap = g.param("wrap", 1) > 0.5;
                const bool wolfram = g.param("wolfram", 0) > 0.5;
                for (int s = 0; s < steps; ++s) {
                    if (wolfram) {
                        // In-place-safe 1D step through gridNext row 0.
                        const int rule = static_cast<int>(std::lround(g.param("ruleNumber", 30)));
                        for (int x = 0; x < cg.gridW; ++x) {
                            auto at = [&](int j) {
                                if (wrap) j = ((j % cg.gridW) + cg.gridW) % cg.gridW;
                                else if (j < 0 || j >= cg.gridW) return 0;
                                return cg.grid[static_cast<std::size_t>(j)] ? 1 : 0;
                            };
                            const int idx = (at(x - 1) << 2) | (at(x) << 1) | at(x + 1);
                            cg.gridNext[static_cast<std::size_t>(x)] =
                                static_cast<std::uint8_t>((rule >> idx) & 1);
                        }
                        std::copy_n(cg.gridNext.begin(), cg.gridW, cg.grid.begin());
                    } else {
                        lifeStep(cg.grid, cg.gridNext, cg.gridW, cg.gridH, g.life, wrap);
                        cg.grid.swap(cg.gridNext);
                    }
                    ++cg.lastStep;
                    const double reseed = g.param("reseedSteps", 0);
                    if (reseed > 0 && cg.lastStep > 0 &&
                        cg.lastStep % static_cast<long long>(reseed) == 0) {
                        const double density = clamp01(g.param("density", 0.3));
                        for (std::uint8_t& c : cg.grid)
                            c = cg.rng.uniform() < density ? 1 : 0;
                    }
                }
            }
            for (std::size_t i = 0; i < n; ++i) {
                if (!cg.mask[i] || cg.cellOf[i] < 0) { cg.value[i] = 0; continue; }
                const std::uint8_t cell = cg.grid[static_cast<std::size_t>(cg.cellOf[i])];
                cg.value[i] = cell == 1 ? 1.0 : (cell == 2 ? 0.45 : 0.0);
            }
            break;
        }
        case GenKind::Reaction: {
            const double iterF = g.param("iterations", 8) * dt * 60.0 *
                                 std::max(0.0, simSpeed);
            int iters = static_cast<int>(std::lround(iterF));
            iters = std::clamp(iters, dt > 0 ? 1 : 0, 80);
            for (int s = 0; s < iters; ++s) {
                grayScottStep(cg.rdU, cg.rdV, cg.rdU2, cg.rdV2, cg.gridW, cg.gridH,
                              g.param("feed", 0.037), g.param("kill", 0.060));
                cg.rdU.swap(cg.rdU2);
                cg.rdV.swap(cg.rdV2);
            }
            const double gain = g.param("gain", 3);
            for (std::size_t i = 0; i < n; ++i) {
                if (!cg.mask[i] || cg.cellOf[i] < 0) { cg.value[i] = 0; continue; }
                cg.value[i] = clamp01(cg.rdV[static_cast<std::size_t>(cg.cellOf[i])] * gain);
            }
            break;
        }
        case GenKind::Pendulum: {
            cg.clock += dt * cyclesPerSec;
            const double spread = g.param("freqSpread", 0.5);
            const double phaseSpread = g.param("phaseSpread", 0);
            const double damp = std::exp(-g.param("damping", 0) * elapsed_ * 0.1);
            const int waveform = static_cast<int>(std::lround(g.param("waveform", 0)));
            for (std::size_t i = 0; i < n; ++i) {
                if (!cg.mask[i]) { cg.value[i] = 0; continue; }
                const double t = n > 1 ? static_cast<double>(i) / (n - 1) : 0.5;
                const double freqFactor = 1.0 + spread * (t - 0.5);
                const double ph = cg.clock * freqFactor + phaseSpread * t;
                double v;
                if (waveform == 1) v = 1.0 - std::abs(2.0 * fract(ph) - 1.0);
                else if (waveform == 2) v = fract(ph) < 0.5 ? 1.0 : 0.0;
                else v = 0.5 + 0.5 * std::sin(2.0 * kPi * ph);
                cg.value[i] = clamp01(0.5 + (v - 0.5) * damp);
                cg.auxPan[i] = std::cos(2.0 * kPi * ph) * damp;
                cg.auxTilt[i] = std::sin(2.0 * kPi * ph) * 0.6 * damp;
            }
            break;
        }
        case GenKind::Euclidean: {
            const int steps = std::max(1, static_cast<int>(std::lround(g.param("steps", 16))));
            const int pulses = std::clamp(
                static_cast<int>(std::lround(g.param("pulses", 5))), 0, steps);
            const int rotation = static_cast<int>(std::lround(g.param("rotation", 0)));
            const int offset = static_cast<int>(std::lround(g.param("offsetPerFixture", 1)));
            // Pattern without allocation: Bresenham hit test inline.
            auto hit = [&](long long step, std::size_t fixture) {
                if (pulses <= 0) return false;
                long long idx = (step + static_cast<long long>(fixture) * offset) % steps;
                if (idx < 0) idx += steps;
                const long long pos = ((idx - rotation) % steps + steps) % steps;
                return (pos * pulses) % steps < pulses;
            };
            double stepPos;
            if (g.beatSync) {
                stepPos = in.beatPosition * g.param("stepsPerBeat", 2) +
                          g.param("phase") * steps;
            } else {
                cg.stepAcc += dt * std::max(0.0, g.param("rate", 4));
                stepPos = cg.stepAcc + g.param("phase") * steps;
            }
            const long long curStep = static_cast<long long>(std::floor(stepPos));
            if (cg.lastStep == -1) cg.lastStep = curStep - 1;
            const long long from = std::max(cg.lastStep + 1, curStep - 63);
            const int accentEvery =
                static_cast<int>(std::lround(g.param("accentEvery", 4)));
            for (long long s = from; s <= curStep; ++s) {
                const double velocity = (accentEvery > 0 && s % accentEvery == 0)
                                            ? g.param("accentGain", 1.3) : 1.0;
                for (std::size_t i = 0; i < n; ++i)
                    if (cg.mask[i] && hit(s, i)) cg.envelope[i] = velocity;
            }
            cg.lastStep = curStep;
            const double decay = std::exp(-dt / std::max(0.01, g.param("decay", 0.25)));
            for (std::size_t i = 0; i < n; ++i) {
                cg.envelope[i] *= decay;
                cg.value[i] = cg.mask[i] ? clamp01(cg.envelope[i]) : 0.0;
                cg.auxPan[i] = cg.value[i] * 2.0 - 1.0;
            }
            break;
        }
        case GenKind::Markov: {
            const int states = static_cast<int>(g.stateValues.size());
            double stepPos;
            if (g.beatSync) {
                stepPos = in.beatPosition * g.param("stepsPerBeat", 1) + g.param("phase");
            } else {
                cg.stepAcc += dt * std::max(0.0, g.param("rate", 2));
                stepPos = cg.stepAcc + g.param("phase");
            }
            const long long curStep = static_cast<long long>(std::floor(stepPos));
            const bool advance = states >= 2 &&
                (cg.lastStep == -2 || (cg.lastStep != -1 && curStep > cg.lastStep));
            if (advance) {
                const bool sync = g.param("syncFixtures", 0) > 0.5;
                const double temperature = g.param("temperature", 1);
                auto transition = [&](int cur) {
                    // Weighted pick without allocation (temperature via pow).
                    double total = 0;
                    for (int s = 0; s < states; ++s)
                        total += std::pow(std::max(0.0, g.matrix[static_cast<std::size_t>(
                            cur * states + s)]), 1.0 / std::max(0.01, temperature));
                    if (total <= 0) return cg.rng.below(states);
                    double pick = cg.rng.uniform() * total;
                    for (int s = 0; s < states; ++s) {
                        pick -= std::pow(std::max(0.0, g.matrix[static_cast<std::size_t>(
                            cur * states + s)]), 1.0 / std::max(0.01, temperature));
                        if (pick <= 0) return s;
                    }
                    return states - 1;
                };
                if (sync && n > 0) {
                    const int next = transition(cg.markovState[0]);
                    std::fill(cg.markovState.begin(), cg.markovState.end(), next);
                } else {
                    for (std::size_t i = 0; i < n; ++i)
                        if (cg.mask[i]) cg.markovState[i] = transition(cg.markovState[i]);
                }
            }
            cg.lastStep = curStep;
            const double glide = g.param("glide", 0.2);
            const double alpha = glide <= 0.001 ? 1.0 : 1.0 - std::exp(-dt / glide);
            for (std::size_t i = 0; i < n; ++i) {
                if (!cg.mask[i] || states < 1) { cg.value[i] = 0; continue; }
                const double target =
                    g.stateValues[static_cast<std::size_t>(cg.markovState[i])];
                cg.smoothVal[i] += (target - cg.smoothVal[i]) * alpha;
                cg.value[i] = clamp01(cg.smoothVal[i]);
                cg.auxHue[i] = static_cast<double>(cg.markovState[i]);
                cg.auxPan[i] = cg.value[i] * 2.0 - 1.0;
            }
            break;
        }
        case GenKind::Spectrum: {
            const double smoothing = clampd(g.param("smoothing", 0.5), 0, 0.99);
            const double alpha = dt <= 0 ? 1.0
                : 1.0 - std::pow(smoothing, dt * 60.0);
            const bool mirror = g.param("mirror", 0) > 0.5;
            const bool byIndex = g.param("byIndex", 0) > 0.5;
            for (std::size_t i = 0; i < n; ++i) {
                if (!cg.mask[i]) { cg.value[i] = 0; continue; }
                double t = byIndex
                    ? (n > 1 ? static_cast<double>(i) / (n - 1) : 0.5)
                    : normX_[i];
                if (mirror) t = 1.0 - std::abs(2.0 * t - 1.0);
                const double bandPos = clamp01(t) * (kBandCount - 1);
                const int b0 = static_cast<int>(std::floor(bandPos));
                const int b1 = std::min(b0 + 1, static_cast<int>(kBandCount) - 1);
                const double frac = bandPos - b0;
                double band = in.bands[static_cast<std::size_t>(b0)] * (1 - frac) +
                              in.bands[static_cast<std::size_t>(b1)] * frac;
                band = std::max(0.0, band - g.param("floor", 0));
                band *= 1.0 + g.param("tilt", 0) * (t - 0.5);
                cg.envelope[i] += (clamp01(band) - cg.envelope[i]) * alpha;
                cg.smoothVal[i] = std::max(cg.envelope[i],
                    cg.smoothVal[i] - g.param("peakDecay", 0.8) * dt);
                cg.value[i] = clamp01(cg.smoothVal[i]);
                cg.auxTilt[i] = cg.value[i] * 2.0 - 1.0;
            }
            break;
        }
    }
    const double sharp = g.param("sharpness", 1.0);
    if (sharp != 1.0 && g.kind != GenKind::Field)
        for (double& v : cg.value) v = std::pow(clamp01(v), sharp);
}

void CookedScene7::render(std::span<double> out) noexcept {
    const std::size_t n = rig_.size();
    const std::size_t cols = attrs_.size();
    if (blackout_) {
        std::fill(out.begin(), out.end(), 0.0);
        return;
    }
    const int cDimmerDefault = colOf(attr::Dimmer);
    const int cR = colOf(attr::Red), cG = colOf(attr::Green), cB = colOf(attr::Blue);
    const int cW = colOf(attr::White), cPan = colOf(attr::Pan), cTilt = colOf(attr::Tilt);
    for (const CookedGen& cg : gens_) {
        const Generator& g = cg.gen;
        if (!g.enabled || (anySolo_ && !g.solo)) continue;
        const double energyScale = clamp01(g.param("energyScale", 0));
        const double opacity = clamp01(g.opacity * master_) *
                               ((1.0 - energyScale) + energyScale * clamp01(lastEnergy_));
        if (opacity <= 0) continue;
        const int cDim = g.map.dimmerAttr == attr::Dimmer ? cDimmerDefault
                                                           : colOf(g.map.dimmerAttr);
        const double size = g.param("size", 1);
        for (std::size_t i = 0; i < n; ++i) {
            if (!cg.mask[i]) continue;
            double* row = &out[i * cols];
            const double shaped = shapedValue(g, cg.value[i]);
            const double mapped = clamp01(
                g.map.low + (g.map.low + (g.map.high - g.map.low) * shaped - g.map.low) * size);
            if (g.map.driveDimmer && cDim >= 0)
                row[cDim] = clamp01(fx3::blendValue(row[cDim], mapped, g.blend, opacity));
            if (g.map.color != ColorMode::None && (cR >= 0 || cG >= 0 || cB >= 0)) {
                Rgba c;
                switch (g.map.color) {
                    case ColorMode::Fixed: c = g.colorA; break;
                    case ColorMode::Ramp:
                        c = g.ramp.empty()
                            ? lerpRgba(g.colorA, g.colorB, shaped)
                            : sampleRamp(g.ramp, shaped);
                        break;
                    case ColorMode::HueCycle: {
                        const double hue = fract(cg.auxHue[i] + shaped * 0.25 +
                                                 elapsed_ * 0.02);
                        c = fx3::hsvToRgb({hue * 360.0, 0.9, 1.0});
                        break;
                    }
                    case ColorMode::StateColor: {
                        const int st = static_cast<int>(std::lround(cg.auxHue[i]));
                        c = (st >= 0 && static_cast<std::size_t>(st) < g.stateColors.size())
                                ? g.stateColors[static_cast<std::size_t>(st)]
                                : g.colorA;
                        break;
                    }
                    default: c = g.colorA; break;
                }
                const double scale = g.map.colorScaleByValue ? mapped : 1.0;
                if (cR >= 0) row[cR] = clamp01(fx3::blendValue(row[cR], c.r * scale, g.blend, opacity));
                if (cG >= 0) row[cG] = clamp01(fx3::blendValue(row[cG], c.g * scale, g.blend, opacity));
                if (cB >= 0) row[cB] = clamp01(fx3::blendValue(row[cB], c.b * scale, g.blend, opacity));
                if (g.map.driveWhite && cW >= 0) {
                    const double w = std::min({c.r, c.g, c.b}) * scale;
                    row[cW] = clamp01(fx3::blendValue(row[cW], w, g.blend, opacity));
                }
            }
            if (g.map.panTilt != PanTiltMode::None) {
                if (cPan >= 0)
                    row[cPan] = clamp01(fx3::blendValue(
                        row[cPan], clamp01(g.map.panCentre + cg.auxPan[i] * g.map.panSize),
                        g.blend, opacity));
                if (cTilt >= 0)
                    row[cTilt] = clamp01(fx3::blendValue(
                        row[cTilt], clamp01(g.map.tiltCentre + cg.auxTilt[i] * g.map.tiltSize),
                        g.blend, opacity));
            }
        }
    }
}

void CookedScene7::evaluate(std::span<const double> base, std::span<double> out,
                            const EvalInput7& in) noexcept {
    const std::size_t need = rig_.size() * attrs_.size();
    if (out.size() < need) return;
    if (base.size() >= need && base.data() != out.data())
        std::copy_n(base.begin(), need, out.begin());
    else if (base.size() < need)
        std::fill_n(out.begin(), need, 0.0);
    lastEnergy_ = in.energy;
    elapsed_ += std::max(0.0, in.dtSec);
    for (CookedGen& cg : gens_) {
        if (!cg.gen.enabled || (anySolo_ && !cg.gen.solo)) continue;
        stepGen(cg, in);
    }
    render(out);
}

void CookedScene7::evaluateAtPhase(std::span<const double> base, std::span<double> out,
                                   double phase, const EvalInput7& in) noexcept {
    const std::size_t need = rig_.size() * attrs_.size();
    if (out.size() < need) return;
    for (std::size_t i = 0; i < gens_.size() && i < snapshot_.size(); ++i)
        copyState(snapshot_[i], gens_[i]);
    snapshotElapsed_ = elapsed_;
    reset();
    // Preview window: one cycle = 4 s of fixed-step simulation.
    const int steps = static_cast<int>(std::lround(fract(std::abs(phase)) * 240.0));
    EvalInput7 step = in;
    step.dtSec = 1.0 / 60.0;
    step.trigger = false;
    for (int s = 0; s < steps; ++s) {
        step.beatPosition = in.beatPosition + s * (in.bpm / 60.0) / 60.0;
        elapsed_ += step.dtSec;
        for (CookedGen& cg : gens_) {
            if (!cg.gen.enabled || (anySolo_ && !cg.gen.solo)) continue;
            stepGen(cg, step);
        }
    }
    if (steps == 0) {
        EvalInput7 zero = in;
        zero.dtSec = 0;
        for (CookedGen& cg : gens_) {
            if (!cg.gen.enabled || (anySolo_ && !cg.gen.solo)) continue;
            stepGen(cg, zero);
        }
    }
    if (base.size() >= need && base.data() != out.data())
        std::copy_n(base.begin(), need, out.begin());
    else if (base.size() < need)
        std::fill_n(out.begin(), need, 0.0);
    lastEnergy_ = in.energy;
    render(out);
    for (std::size_t i = 0; i < gens_.size() && i < snapshot_.size(); ++i)
        copyState(gens_[i], snapshot_[i]);
    elapsed_ = snapshotElapsed_;
}

void CookedScene7::seek(double seconds, const EvalInput7& in) noexcept {
    reset();
    const int steps = std::clamp(static_cast<int>(std::lround(seconds * 60.0)), 0, 36000);
    EvalInput7 step = in;
    step.dtSec = 1.0 / 60.0;
    step.trigger = false;
    for (int s = 0; s < steps; ++s) {
        step.beatPosition = in.beatPosition + s * (in.bpm / 60.0) / 60.0;
        elapsed_ += step.dtSec;
        for (CookedGen& cg : gens_) {
            if (!cg.gen.enabled || (anySolo_ && !cg.gen.solo)) continue;
            stepGen(cg, step);
        }
    }
}

CookResult7 cook(const Scene7& s, const CookContext7& ctx) {
    CookResult7 result;
    CookedScene7& cooked = result.cooked;
    cooked.rig_ = ctx.rig;
    cooked.attrs_ = ctx.attributes;
    cooked.master_ = clamp01(s.masterOpacity);
    cooked.blackout_ = s.blackout;
    cooked.bounds_ = RigBounds::compute(ctx.rig);
    if (ctx.rig.empty()) {
        result.issues.push_back({true, "cook: empty rig"});
        result.ok = false;
        return result;
    }
    if (ctx.attributes.empty())
        result.issues.push_back({false, "cook: no attributes (nothing to drive)"});
    const std::size_t n = ctx.rig.size();
    cooked.normX_.assign(n, 0.5);
    cooked.normY_.assign(n, 0.5);
    cooked.normZ_.assign(n, 0.5);
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3 p = ctx.rig[i].pos;
        if (cooked.bounds_.size.x > 1e-9)
            cooked.normX_[i] = (p.x - cooked.bounds_.min.x) / cooked.bounds_.size.x;
        if (cooked.bounds_.size.y > 1e-9)
            cooked.normY_[i] = (p.y - cooked.bounds_.min.y) / cooked.bounds_.size.y;
        if (cooked.bounds_.size.z > 1e-9)
            cooked.normZ_[i] = (p.z - cooked.bounds_.min.z) / cooked.bounds_.size.z;
    }
    cooked.scratch_.assign(n * ctx.attributes.size(), 0.0);
    bool anyError = false;
    for (const Generator& src : s.generators()) {
        std::vector<Issue> issues = src.validate();
        bool genError = false;
        for (const Issue& issue : issues) {
            result.issues.push_back(issue);
            if (issue.error) genError = true;
        }
        if (genError) {
            anyError = true;
            if (ctx.strict) { result.ok = false; return result; }
            continue; // partial cook: skip the bad generator
        }
        CookedScene7::CookedGen cg;
        cg.gen = src;
        cg.gen.applyDefaults();
        // Clamp params into registry ranges so cooked state is always sane.
        for (const ParamSpec& spec : paramSpecs(cg.gen.kind)) {
            const double v = cg.gen.param(spec.name);
            cg.gen.setParam(spec.name, clampd(v, spec.min, spec.max));
        }
        cg.mask.assign(n, 0);
        for (std::size_t i = 0; i < n; ++i)
            cg.mask[i] = maskIncludes(cg.gen, i, ctx.rig[i], n) ? 1 : 0;
        cg.value.assign(n, 0);
        cg.auxPan.assign(n, 0);
        cg.auxTilt.assign(n, 0);
        cg.auxHue.assign(n, 0);
        cg.envelope.assign(n, 0);
        cg.smoothVal.assign(n, 0);
        cg.markovState.assign(n, 0);
        cg.cellOf.assign(n, -1);
        if (cg.gen.kind == GenKind::Particles || cg.gen.kind == GenKind::Flock) {
            const int count = std::clamp(
                static_cast<int>(std::lround(cg.gen.param("count", 64))), 1, kMaxParticles);
            cg.agents.assign(static_cast<std::size_t>(count), CookedScene7::Agent{});
        }
        if (cg.gen.kind == GenKind::Cellular || cg.gen.kind == GenKind::Reaction) {
            cg.gridW = std::clamp(static_cast<int>(std::lround(cg.gen.param("gridW", 32))),
                                  1, 256);
            cg.gridH = std::clamp(static_cast<int>(std::lround(cg.gen.param("gridH", 18))),
                                  1, 256);
            if (cg.gen.kind == GenKind::Cellular && cg.gen.param("wolfram", 0) > 0.5)
                cg.gridH = 1;
            const std::size_t cells =
                static_cast<std::size_t>(cg.gridW * cg.gridH);
            cg.grid.assign(cells, 0);
            cg.gridNext.assign(cells, 0);
            cg.rdU.assign(cells, 1.0);
            cg.rdV.assign(cells, 0.0);
            cg.rdU2.assign(cells, 1.0);
            cg.rdV2.assign(cells, 0.0);
            const bool hasGridAddr = std::any_of(
                ctx.rig.begin(), ctx.rig.end(),
                [](const FixtureGeom& f) { return f.row != 0 || f.col != 0; });
            for (std::size_t i = 0; i < n; ++i) {
                int cx = 0, cy = 0;
                GridMap mode = cg.gen.gridMap;
                if (mode == GridMap::RowCol && !hasGridAddr) mode = GridMap::StageXY;
                switch (mode) {
                    case GridMap::RowCol:
                        cx = ((ctx.rig[i].col % cg.gridW) + cg.gridW) % cg.gridW;
                        cy = ((ctx.rig[i].row % cg.gridH) + cg.gridH) % cg.gridH;
                        break;
                    case GridMap::StageXY:
                        cx = std::clamp(static_cast<int>(cooked.normX_[i] * cg.gridW),
                                        0, cg.gridW - 1);
                        cy = std::clamp(static_cast<int>((1.0 - cooked.normY_[i]) * cg.gridH),
                                        0, cg.gridH - 1);
                        break;
                    case GridMap::Index:
                        cx = static_cast<int>(i % static_cast<std::size_t>(cg.gridW));
                        cy = static_cast<int>((i / static_cast<std::size_t>(cg.gridW)) %
                                              static_cast<std::size_t>(cg.gridH));
                        break;
                }
                cg.cellOf[i] = cy * cg.gridW + cx;
            }
        }
        cooked.gens_.push_back(std::move(cg));
    }
    cooked.anySolo_ = std::any_of(cooked.gens_.begin(), cooked.gens_.end(),
                                  [](const CookedScene7::CookedGen& cg) {
                                      return cg.gen.solo && cg.gen.enabled;
                                  });
    cooked.reset();
    cooked.snapshot_ = cooked.gens_; // preallocated snapshot storage
    result.ok = !anyError || !ctx.strict;
    if (ctx.strict && anyError) result.ok = false;
    return result;
}

std::vector<double> bakeFrames(CookedScene7& cooked, std::span<const double> base,
                               int samples, const EvalInput7& in) {
    const std::size_t frame = cooked.rig().size() * cooked.attributes().size();
    std::vector<double> out;
    if (samples <= 0 || frame == 0) return out;
    out.resize(frame * static_cast<std::size_t>(samples));
    EvalInput7 step = in;
    for (int s = 0; s < samples; ++s) {
        cooked.evaluate(base, std::span<double>(out).subspan(
                                  static_cast<std::size_t>(s) * frame, frame), step);
        step.beatPosition += step.dtSec * step.bpm / 60.0;
        step.trigger = false;
    }
    return out;
}
bool preview(CookedScene7& cooked, std::span<const double> base, int samples,
             std::vector<PreviewStats7>& perAttr, const EvalInput7& in) {
    const std::size_t cols = cooked.attributes().size();
    const std::size_t rows = cooked.rig().size();
    if (samples <= 0 || cols == 0 || rows == 0) return false;
    perAttr.assign(cols, PreviewStats7{1e9, -1e9, 0});
    std::vector<double> frame(rows * cols, 0.0);
    EvalInput7 step = in;
    for (int s = 0; s < samples; ++s) {
        cooked.evaluateAtPhase(base, frame,
                               static_cast<double>(s) / samples, step);
        for (std::size_t r = 0; r < rows; ++r)
            for (std::size_t c = 0; c < cols; ++c) {
                const double v = frame[r * cols + c];
                PreviewStats7& st = perAttr[c];
                st.min = std::min(st.min, v);
                st.max = std::max(st.max, v);
                st.mean += v;
            }
    }
    const double denom = static_cast<double>(samples) * rows;
    for (PreviewStats7& st : perAttr) st.mean /= denom;
    return true;
}

// ------------------------------------------------------------------ analysis
SceneAnalysis7 analyze(const Scene7& s, std::size_t fixtureCount) {
    SceneAnalysis7 a;
    a.generators = static_cast<int>(s.size());
    std::set<AttributeId> driven;
    for (const Generator& g : s.generators()) {
        ++a.byKind[g.kind];
        if (!g.enabled) continue;
        ++a.enabled;
        if (g.map.driveDimmer) driven.insert(g.map.dimmerAttr);
        if (g.map.color != ColorMode::None) {
            driven.insert(attr::Red); driven.insert(attr::Green); driven.insert(attr::Blue);
            if (g.map.driveWhite) driven.insert(attr::White);
        }
        if (g.map.panTilt != PanTiltMode::None) {
            driven.insert(attr::Pan); driven.insert(attr::Tilt);
        }
        const double fx = fixtureCount ? static_cast<double>(fixtureCount) : 64.0;
        switch (g.kind) {
            case GenKind::Field:
                a.costUnits += fx * (g.field == FieldKind::Noise ? 6.0 : 1.5);
                if (g.map.panTilt == PanTiltMode::FieldGradient) a.costUnits += fx * 6.0;
                break;
            case GenKind::Particles:
                a.costUnits += fx * g.param("count", 128) * 0.02;
                if (g.param("count", 128) > fx * 4)
                    a.warnings.push_back(g.name + ": particle count >> fixture count");
                break;
            case GenKind::Flock: {
                const double c = g.param("count", 64);
                a.costUnits += c * c * 0.02 + fx * c * 0.02;
                break;
            }
            case GenKind::Cellular:
                a.costUnits += g.param("gridW", 32) * g.param("gridH", 18) * 0.05 + fx;
                break;
            case GenKind::Reaction:
                a.costUnits += g.param("gridW", 48) * g.param("gridH", 27) *
                               g.param("iterations", 8) * 0.05 + fx;
                break;
            default: a.costUnits += fx; break;
        }
        if (g.mask == MaskMode::ExplicitIds && g.explicitIds.empty())
            a.warnings.push_back(g.name + ": explicit mask matches nothing");
    }
    a.drivenAttributes.assign(driven.begin(), driven.end());
    if (a.enabled == 0 && a.generators > 0)
        a.warnings.push_back("no enabled generators");
    return a;
}

// ------------------------------------------------------------------- library
int SceneLibrary7::store(SceneEntry7 entry, bool overwriteSameName) {
    if (overwriteSameName) {
        for (SceneEntry7& e : entries_) {
            if (e.scene.name == entry.scene.name && e.category == entry.category) {
                const int id = e.id;
                const int uses = e.useCount;
                e = std::move(entry);
                e.id = id;
                e.useCount = uses;
                return id;
            }
        }
    }
    entry.id = nextId_++;
    entries_.push_back(std::move(entry));
    return entries_.back().id;
}
const SceneEntry7* SceneLibrary7::recall(int id) const noexcept {
    for (const SceneEntry7& e : entries_)
        if (e.id == id) return &e;
    return nullptr;
}
const SceneEntry7* SceneLibrary7::recallByName(std::string_view name) const noexcept {
    for (const SceneEntry7& e : entries_)
        if (e.scene.name == name) return &e;
    return nullptr;
}
bool SceneLibrary7::remove(int id) {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].id == id) {
            entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    return false;
}
int SceneLibrary7::duplicate(int id) {
    const SceneEntry7* e = recall(id);
    if (!e) return -1;
    SceneEntry7 copy = *e;
    copy.scene.name += " copy";
    copy.useCount = 0;
    return store(std::move(copy), false);
}
bool SceneLibrary7::rename(int id, std::string name) {
    for (SceneEntry7& e : entries_)
        if (e.id == id) { e.scene.name = std::move(name); return true; }
    return false;
}
bool SceneLibrary7::setFavorite(int id, bool fav) {
    for (SceneEntry7& e : entries_)
        if (e.id == id) { e.favorite = fav; return true; }
    return false;
}
bool SceneLibrary7::setRating(int id, double rating) {
    for (SceneEntry7& e : entries_)
        if (e.id == id) { e.rating = clampd(rating, 0, 5); return true; }
    return false;
}
void SceneLibrary7::noteUse(int id) {
    for (SceneEntry7& e : entries_)
        if (e.id == id) ++e.useCount;
}
std::vector<const SceneEntry7*> SceneLibrary7::search(std::string_view query) const {
    std::vector<const SceneEntry7*> out;
    for (const SceneEntry7& e : entries_) {
        bool hit = contains(e.scene.name, query) || contains(e.category, query);
        for (const std::string& t : e.tags) hit = hit || contains(t, query);
        for (const Generator& g : e.scene.generators())
            hit = hit || contains(genKindName(g.kind), query);
        if (hit) out.push_back(&e);
    }
    return out;
}
std::vector<const SceneEntry7*> SceneLibrary7::filter(std::string_view category,
                                                      bool favoritesOnly) const {
    std::vector<const SceneEntry7*> out;
    for (const SceneEntry7& e : entries_)
        if ((category.empty() || e.category == category) &&
            (!favoritesOnly || e.favorite))
            out.push_back(&e);
    return out;
}
std::vector<const SceneEntry7*> SceneLibrary7::sorted(SceneSort7 by) const {
    std::vector<const SceneEntry7*> out;
    for (const SceneEntry7& e : entries_) out.push_back(&e);
    std::sort(out.begin(), out.end(), [&](const SceneEntry7* a, const SceneEntry7* b) {
        switch (by) {
            case SceneSort7::Name: return a->scene.name < b->scene.name;
            case SceneSort7::Category:
                return a->category != b->category ? a->category < b->category
                                                  : a->scene.name < b->scene.name;
            case SceneSort7::MostUsed: return a->useCount > b->useCount;
            case SceneSort7::Rating: return a->rating > b->rating;
            case SceneSort7::FavoritesFirst:
                return a->favorite != b->favorite ? a->favorite : a->scene.name < b->scene.name;
        }
        return false;
    });
    return out;
}
std::size_t SceneLibrary7::merge(const SceneLibrary7& other, bool overwrite) {
    std::size_t added = 0;
    for (const SceneEntry7& e : other.entries_) {
        const bool exists = recallByName(e.scene.name) != nullptr;
        if (exists && !overwrite) continue;
        store(e, overwrite);
        ++added;
    }
    return added;
}
std::vector<Issue> SceneLibrary7::validateAll() const {
    std::vector<Issue> issues;
    for (const SceneEntry7& e : entries_) {
        std::vector<Issue> si = e.scene.validate();
        issues.insert(issues.end(), si.begin(), si.end());
    }
    return issues;
}
std::string SceneLibrary7::exportText() const {
    std::string out = "FX7LIB 1\n";
    for (const SceneEntry7& e : entries_) {
        out += "entry " + std::to_string(e.id) + " " + quote(e.category) + " " +
               (e.favorite ? "1" : "0") + " " + fmt(e.rating) + " " +
               std::to_string(e.useCount) + "\n";
        out += "entrytags";
        for (const std::string& t : e.tags) out += " " + quote(t);
        out += "\n";
        out += sceneToText(e.scene);
        out += "endentry\n";
    }
    out += "endlib\n";
    return out;
}
int SceneLibrary7::importText(std::string_view text, std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return -1;
    };
    const std::vector<std::string> lines = splitLines(text);
    if (lines.empty() || tokenize(lines[0]) != std::vector<std::string>{"FX7LIB", "1"})
        return fail("missing FX7LIB 1 header");
    SceneLibrary7 tmp;
    std::size_t i = 1;
    int imported = 0;
    while (i < lines.size()) {
        const std::vector<std::string> t = tokenize(lines[i]);
        if (t.empty()) { ++i; continue; }
        if (t[0] == "endlib") break;
        if (t[0] != "entry" || t.size() != 6) return fail("bad entry line");
        SceneEntry7 entry;
        long long id = 0, uses = 0;
        if (!parseInt(t[1], id) || !parseDouble(t[4], entry.rating) ||
            !parseInt(t[5], uses))
            return fail("bad entry values");
        entry.category = t[2];
        entry.favorite = t[3] == "1";
        entry.useCount = static_cast<int>(uses);
        ++i;
        if (i >= lines.size()) return fail("truncated library");
        const std::vector<std::string> tagLine = tokenize(lines[i]);
        if (tagLine.empty() || tagLine[0] != "entrytags") return fail("missing entrytags");
        entry.tags.assign(tagLine.begin() + 1, tagLine.end());
        ++i;
        // Collect the scene block up to its "end" line.
        std::string block;
        bool sawEnd = false;
        while (i < lines.size()) {
            block += lines[i] + "\n";
            if (tokenize(lines[i]) == std::vector<std::string>{"end"}) {
                sawEnd = true;
                ++i;
                break;
            }
            ++i;
        }
        if (!sawEnd) return fail("truncated scene in library");
        std::string sceneError;
        if (!sceneFromText(block, entry.scene, &sceneError))
            return fail("scene import failed: " + sceneError);
        if (i >= lines.size() ||
            tokenize(lines[i]) != std::vector<std::string>{"endentry"})
            return fail("missing endentry");
        ++i;
        entry.id = static_cast<int>(id);
        tmp.entries_.push_back(std::move(entry));
        tmp.nextId_ = std::max(tmp.nextId_, static_cast<int>(id) + 1);
        ++imported;
    }
    *this = std::move(tmp);
    return imported;
}

SceneLibrary7 SceneLibrary7::factory() {
    SceneLibrary7 lib;
    auto add = [&](Scene7 scene, std::string category,
                   std::vector<std::string> tags, double rating) {
        SceneEntry7 e;
        e.scene = std::move(scene);
        e.category = std::move(category);
        e.tags = std::move(tags);
        e.rating = rating;
        lib.store(std::move(e), false);
    };
    {
        Scene7 s; s.name = "Aurora Field"; s.category = "Ambient";
        Generator g = makeGenerator(GenKind::Field, "Noise Aurora");
        g.field = FieldKind::Noise;
        g.setParam("wavelength", 14);
        g.setParam("rate", 0.06);
        s.add(g);
        Generator p = makeGenerator(GenKind::Pendulum, "Slow Swing");
        p.setParam("rate", 0.12);
        p.opacity = 0.5;
        p.blend = BlendMode::Screen;
        s.add(p);
        add(s, "Ambient", {"aurora", "noise", "slow"}, 4.5);
    }
    {
        Scene7 s; s.name = "Ember Rain"; s.category = "Particles";
        Generator g = makeGenerator(GenKind::Particles, "Embers");
        g.setParam("gravity", -1.2);
        g.setParam("speed", 2.5);
        g.setParam("life", 5);
        s.add(g);
        Generator f = makeGenerator(GenKind::Field, "Warm Wash");
        f.field = FieldKind::GravityWell;
        f.opacity = 0.45;
        f.blend = BlendMode::Screen;
        f.ramp = rampPreset("ember");
        s.add(f);
        add(s, "Particles", {"ember", "rain", "warm"}, 4.0);
    }
    {
        Scene7 s; s.name = "Murmuration"; s.category = "Particles";
        Generator g = makeGenerator(GenKind::Flock, "Starlings");
        g.setParam("count", 96);
        s.add(g);
        add(s, "Particles", {"flock", "birds", "organic"}, 4.5);
    }
    {
        Scene7 s; s.name = "Living Grid"; s.category = "Generative";
        Generator g = makeGenerator(GenKind::Cellular, "Life");
        g.setParam("rate", 6);
        s.add(g);
        Generator e = makeGenerator(GenKind::Euclidean, "Pulse");
        e.opacity = 0.6;
        e.blend = BlendMode::Screen;
        s.add(e);
        add(s, "Generative", {"life", "grid", "pixel"}, 4.0);
    }
    {
        Scene7 s; s.name = "Coral Bloom"; s.category = "Generative";
        Generator g = makeGenerator(GenKind::Reaction, "Coral");
        double f = 0, k = 0;
        if (grayScottPreset("coral", f, k)) { g.setParam("feed", f); g.setParam("kill", k); }
        s.add(g);
        add(s, "Generative", {"reaction", "coral", "organic"}, 4.0);
    }
    {
        Scene7 s; s.name = "Techno Euclid"; s.category = "Rhythm";
        Generator e = makeGenerator(GenKind::Euclidean, "Kick Pattern");
        e.setParam("steps", 16); e.setParam("pulses", 4);
        e.setParam("offsetPerFixture", 0);
        s.add(e);
        Generator e2 = makeGenerator(GenKind::Euclidean, "Hat Chase");
        e2.setParam("steps", 16); e2.setParam("pulses", 7);
        e2.setParam("stepsPerBeat", 4);
        e2.colorA = {0.2, 0.8, 1, 1};
        e2.opacity = 0.8;
        e2.blend = BlendMode::Screen;
        s.add(e2);
        Generator m = makeGenerator(GenKind::Markov, "Colour Brain");
        m.opacity = 0.7;
        m.blend = BlendMode::Screen;
        s.add(m);
        add(s, "Rhythm", {"techno", "euclidean", "beat"}, 4.5);
    }
    {
        Scene7 s; s.name = "Shock Drop"; s.category = "Rhythm";
        Generator g = makeGenerator(GenKind::Field, "Shockwave");
        g.field = FieldKind::Shockwave;
        g.beatSync = true;
        g.beatsPerCycle = 4;
        g.ramp = rampPreset("ice");
        s.add(g);
        Generator sp = makeGenerator(GenKind::Spectrum, "Bass Floor");
        sp.setParam("mirror", 1);
        sp.opacity = 0.7;
        sp.blend = BlendMode::Screen;
        s.add(sp);
        add(s, "Rhythm", {"drop", "shockwave", "bass"}, 4.0);
    }
    {
        Scene7 s; s.name = "Vortex Orbit"; s.category = "Movement";
        Generator g = makeGenerator(GenKind::Field, "Vortex");
        g.field = FieldKind::Vortex;
        g.setParam("arms", 4);
        g.map.panTilt = PanTiltMode::Orbit;
        s.add(g);
        Generator i2 = makeGenerator(GenKind::Field, "Interference");
        i2.field = FieldKind::Interference;
        i2.opacity = 0.5;
        i2.blend = BlendMode::Screen;
        s.add(i2);
        add(s, "Movement", {"vortex", "orbit", "spiral"}, 4.0);
    }
    return lib;
}

// ------------------------------------------------------------------ AI hooks
SceneSuggestion7 suggestScene(const AiContext7& ctx, const fx2::TeachLog* teach) {
    const std::string intent = lower(ctx.intent);
    auto has = [&](std::initializer_list<const char*> words) {
        for (const char* w : words)
            if (intent.find(w) != std::string::npos) return true;
        return false;
    };
    SceneSuggestion7 out;
    Scene7& s = out.scene;
    s.name = "Suggested Scene";
    s.category = "AI";
    double confidence = 0.45;
    std::string why;
    const double energy = clamp01(ctx.energy);
    auto push = [&](Generator g, const char* reason) {
        g.setParam("energyScale", ctx.hasAudio ? 0.4 : 0.0);
        s.add(std::move(g));
        if (!why.empty()) why += "; ";
        why += reason;
        confidence += 0.12;
    };
    if (has({"particle", "rain", "snow", "ember", "spark", "fountain", "confetti"})) {
        Generator g = makeGenerator(GenKind::Particles, "Particles");
        if (has({"snow"})) { g.setParam("gravity", -0.8); g.ramp = rampPreset("ice"); }
        if (has({"fountain"})) { g.direction = {0, 0, 1}; g.centre = {0, 0, 0.5}; }
        g.setParam("count", ctx.fixtureCount > 256 ? 256 : 128);
        push(g, "particle emitter for rain/ember intent");
    }
    if (has({"flock", "bird", "swarm", "murmuration", "fireflies"})) {
        push(makeGenerator(GenKind::Flock, "Flock"), "boids flock for swarm intent");
    }
    if (has({"life", "cellular", "automaton", "pixel", "grid", "game"})) {
        Generator g = makeGenerator(GenKind::Cellular, "Cellular");
        g.gridMap = ctx.hasPixelGrid ? GridMap::RowCol : GridMap::StageXY;
        push(g, "cellular automaton for grid intent");
    }
    if (has({"reaction", "coral", "organic", "growth", "bloom", "diffusion"})) {
        push(makeGenerator(GenKind::Reaction, "Reaction"),
             "Gray-Scott reaction-diffusion for organic growth");
    }
    if (has({"euclidean", "rhythm", "techno", "beat", "chase", "strobe", "pulse"})) {
        Generator g = makeGenerator(GenKind::Euclidean, "Euclidean");
        g.setParam("pulses", energy > 0.7 ? 7 : 5);
        g.setParam("stepsPerBeat", energy > 0.7 ? 4 : 2);
        push(g, "beat-synced Euclidean rhythm");
    }
    if (has({"markov", "random colour", "random color", "generative colour"})) {
        push(makeGenerator(GenKind::Markov, "Markov"), "Markov colour chain");
    }
    if (has({"spectrum", "audio", "bass", "music reactive", "analyser", "analyzer"}) ||
        (ctx.hasAudio && s.empty())) {
        Generator g = makeGenerator(GenKind::Spectrum, "Spectrum");
        g.setParam("mirror", 1);
        push(g, "audio spectrum mapping");
    }
    if (has({"pendulum", "swing", "wave of"})) {
        Generator g = makeGenerator(GenKind::Pendulum, "Pendulum");
        g.setParam("rate", ctx.bpm / 60.0 / 2.0);
        push(g, "pendulum-wave oscillator bank");
    }
    if (has({"vortex", "spiral", "orbit", "swirl"})) {
        Generator g = makeGenerator(GenKind::Field, "Vortex");
        g.field = FieldKind::Vortex;
        g.map.panTilt = PanTiltMode::Orbit;
        push(g, "vortex field with orbital pan/tilt");
    }
    if (has({"shockwave", "drop", "impact", "ring"})) {
        Generator g = makeGenerator(GenKind::Field, "Shockwave");
        g.field = FieldKind::Shockwave;
        g.beatSync = true;
        g.beatsPerCycle = 4;
        push(g, "beat-synced shockwave rings");
    }
    if (has({"noise", "cloud", "fog", "aurora", "ambient", "wash", "slow"})) {
        Generator g = makeGenerator(GenKind::Field, "Aurora Noise");
        g.field = FieldKind::Noise;
        g.setParam("rate", 0.05 + energy * 0.1);
        g.setParam("wavelength", 14);
        push(g, "slow fBm noise field for ambient wash");
    }
    if (s.empty()) {
        Generator g = makeGenerator(GenKind::Field, "Plane Wave");
        g.setParam("rate", 0.1 + energy * 0.4);
        push(g, "default travelling plane wave over the rig");
        confidence = 0.4;
    }
    // Secondary layers blend over the first instead of replacing it.
    for (std::size_t i = 1; i < s.size(); ++i) {
        s.at(i)->blend = BlendMode::Screen;
        s.at(i)->opacity = std::min(s.at(i)->opacity, 0.8);
    }
    if (teach) confidence += teach->bias();
    out.confidence = clamp01(confidence);
    out.rationale = why + " (energy " + fmt(energy) + ", " +
                    std::to_string(ctx.fixtureCount) + " fixtures)";
    return out;
}
std::string explainGenerator(const Generator& g) {
    std::string s = g.name + " (" + std::string(genKindName(g.kind));
    if (g.kind == GenKind::Field) s += "/" + std::string(fieldKindName(g.field));
    s += ")";
    if (!g.enabled) s += " [disabled]";
    if (g.solo) s += " [solo]";
    if (g.locked) s += " [locked]";
    s += " opacity " + fmt(g.opacity) + ", blend " +
         std::string(fx3::blendName(g.blend)) + ", seed " + std::to_string(g.seed);
    s += g.beatSync ? ", beat-synced (" + fmt(g.beatsPerCycle) + " beats/cycle)"
                    : ", rate " + fmt(g.param("rate")) + "/s";
    switch (g.kind) {
        case GenKind::Particles:
        case GenKind::Flock:
            s += ", " + std::to_string(static_cast<int>(g.param("count"))) +
                 " agents, kernel radius " + fmt(g.param("radius")) + " m";
            break;
        case GenKind::Cellular:
            s += ", " + std::to_string(static_cast<int>(g.param("gridW"))) + "x" +
                 std::to_string(static_cast<int>(g.param("gridH"))) + " grid";
            break;
        case GenKind::Reaction:
            s += ", feed " + fmt(g.param("feed")) + " kill " + fmt(g.param("kill"));
            break;
        case GenKind::Euclidean:
            s += ", " + std::to_string(static_cast<int>(g.param("pulses"))) + " of " +
                 std::to_string(static_cast<int>(g.param("steps"))) + " steps";
            break;
        case GenKind::Markov:
            s += ", " + std::to_string(g.stateValues.size()) + " states";
            break;
        default: break;
    }
    return s;
}
std::string explain(const Scene7& s) {
    std::string out = s.name + ": " + std::to_string(s.size()) + " generator(s), master " +
                      fmt(s.masterOpacity) + (s.blackout ? ", BLACKOUT" : "") + "\n";
    for (const Generator& g : s.generators()) out += "  - " + explainGenerator(g) + "\n";
    const SceneAnalysis7 a = analyze(s);
    out += "  cost ~" + fmt(a.costUnits) + " units, drives " +
           std::to_string(a.drivenAttributes.size()) + " attribute(s)";
    for (const std::string& w : a.warnings) out += "\n  warning: " + w;
    return out;
}

} // namespace lumen::fx7
