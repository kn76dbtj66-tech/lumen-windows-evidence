// LUMEN fx13 — spatial synthesis & procedural choreography (depth 13).
#include "lumen/fx13/fx13.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <set>

namespace lumen::fx13 {
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }
double clampd(double v, double lo, double hi) noexcept {
    return std::clamp(v, lo, hi);
}
bool finite(double v) noexcept { return std::isfinite(v); }
void err(std::vector<Issue>& v, const char* m) { v.push_back({true, m}); }
double frac(double v) noexcept { return v - std::floor(v); }
double smoothstep(double t) noexcept {
    t = clamp01(t);
    return t * t * (3 - 2 * t);
}
// splitmix64: deterministic across platforms, no <random> variance.
std::uint64_t splitmix(std::uint64_t& s) noexcept {
    std::uint64_t z = (s += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
double rand01(std::uint64_t& s) noexcept {
    return double(splitmix(s) >> 11) * (1.0 / 9007199254740992.0);
}
bool containsCi(std::string_view hay, std::string_view needle) {
    if (needle.empty() || needle.size() > hay.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (std::size_t j = 0; j < needle.size(); ++j)
            if (std::tolower((unsigned char)hay[i + j]) !=
                std::tolower((unsigned char)needle[j])) { ok = false; break; }
        if (ok) return true;
    }
    return false;
}
std::string fmt(const char* f, double a) {
    char buf[160];
    std::snprintf(buf, sizeof buf, f, a);
    return buf;
}
std::string fmt2(const char* f, double a, double b) {
    char buf[224];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}
// ---- text helpers
std::string trim(std::string_view s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return std::string(s.substr(a, b - a));
}
bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        out = std::stod(s, &used);
        return used == s.size() && std::isfinite(out);
    } catch (...) { return false; }
}
bool parseLong(const std::string& s, long long& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        out = std::stoll(s, &used);
        return used == s.size();
    } catch (...) { return false; }
}
bool parseU64(const std::string& s, std::uint64_t& out) {
    long long v;
    if (!parseLong(s, v) || v < 0) return false;
    out = std::uint64_t(v);
    return true;
}
bool parseBool(const std::string& s, bool& out) {
    if (s == "1" || s == "true") { out = true; return true; }
    if (s == "0" || s == "false") { out = false; return true; }
    return false;
}
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
// Iterate key=value lines; handler returns "" or an error message.
template <typename F>
bool parseLines(std::string_view text, F&& handler, std::string* error) {
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t nl = text.find('\n', pos);
        std::string line = trim(text.substr(
            pos, nl == std::string_view::npos ? std::string_view::npos
                                              : nl - pos));
        pos = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        if (line.empty() || line[0] == '#') continue;
        std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            if (error) *error = "expected key=value: " + line;
            return false;
        }
        std::string msg = handler(trim(std::string_view(line).substr(0, eq)),
                                  trim(std::string_view(line).substr(eq + 1)));
        if (!msg.empty()) {
            if (error) *error = msg;
            return false;
        }
    }
    return true;
}
} // namespace

// ---------------------------------------------------------------- geometry
double length13(Vec3 v) noexcept {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}
double distance13(Vec3 a, Vec3 b) noexcept { return length13(a - b); }
Vec3 normalize13(Vec3 v) noexcept {
    double l = length13(v);
    return l > 0 ? v * (1.0 / l) : Vec3{};
}
Layout13 makeLineLayout(int count, Vec3 start, Vec3 end) {
    Layout13 out;
    if (count <= 0) return out;
    out.reserve(std::size_t(count));
    for (int i = 0; i < count; ++i) {
        double t = count > 1 ? double(i) / (count - 1) : 0.5;
        FixturePos13 f;
        f.pos = start + (end - start) * t;
        out.push_back(f);
    }
    return out;
}
Layout13 makeGridLayout(int cols, int rows, Vec3 origin, double spacingX,
                        double spacingY) {
    Layout13 out;
    if (cols <= 0 || rows <= 0) return out;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            FixturePos13 f;
            f.pos = {origin.x + (c - (cols - 1) / 2.0) * spacingX,
                     origin.y + r * spacingY, origin.z};
            out.push_back(f);
        }
    return out;
}
Layout13 makeArcLayout(int count, Vec3 centre, double radius, double startDeg,
                       double endDeg) {
    Layout13 out;
    if (count <= 0) return out;
    for (int i = 0; i < count; ++i) {
        double t = count > 1 ? double(i) / (count - 1) : 0.5;
        double a = (startDeg + (endDeg - startDeg) * t) * kPi / 180.0;
        FixturePos13 f;
        f.pos = {centre.x + radius * std::sin(a), centre.y,
                 centre.z + radius * std::cos(a)};
        out.push_back(f);
    }
    return out;
}
Layout13 makeCircleLayout(int count, Vec3 centre, double radius) {
    Layout13 out;
    if (count <= 0) return out;
    for (int i = 0; i < count; ++i) {
        double a = 2 * kPi * i / count;
        FixturePos13 f;
        f.pos = {centre.x + radius * std::sin(a), centre.y,
                 centre.z + radius * std::cos(a)};
        out.push_back(f);
    }
    return out;
}
Layout13 makeTwinTrussLayout(int perTruss, double width, double height,
                             double depthGap) {
    Layout13 out;
    if (perTruss <= 0) return out;
    for (int i = 0; i < perTruss; ++i) {
        double x = perTruss > 1
                       ? -width / 2 + width * i / (perTruss - 1)
                       : 0.0;
        FixturePos13 front, back;
        front.pos = {x, height, depthGap / 2};
        back.pos = {x, height, -depthGap / 2};
        out.push_back(front);
        out.push_back(back);
    }
    return out;
}
LayoutStats13 layoutStats(const Layout13& layout) {
    LayoutStats13 s;
    s.count = int(layout.size());
    if (layout.empty()) return s;
    s.min = s.max = layout[0].pos;
    Vec3 sum{};
    for (const auto& f : layout) {
        s.min.x = std::min(s.min.x, f.pos.x);
        s.min.y = std::min(s.min.y, f.pos.y);
        s.min.z = std::min(s.min.z, f.pos.z);
        s.max.x = std::max(s.max.x, f.pos.x);
        s.max.y = std::max(s.max.y, f.pos.y);
        s.max.z = std::max(s.max.z, f.pos.z);
        sum = sum + f.pos;
    }
    s.centroid = sum * (1.0 / layout.size());
    s.diagonal = distance13(s.min, s.max);
    if (layout.size() >= 2) {
        double total = 0;
        for (std::size_t i = 0; i < layout.size(); ++i) {
            double best = std::numeric_limits<double>::max();
            for (std::size_t j = 0; j < layout.size(); ++j)
                if (i != j)
                    best = std::min(best, distance13(layout[i].pos, layout[j].pos));
            total += best;
        }
        s.meanSpacing = total / layout.size();
    }
    return s;
}
int nearestFixture(const Layout13& layout, Vec3 point) noexcept {
    int best = -1;
    double bd = std::numeric_limits<double>::max();
    for (int i = 0; i < int(layout.size()); ++i) {
        double d = distance13(layout[std::size_t(i)].pos, point);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}
std::string_view sortOrderName(SortOrder13 o) noexcept {
    switch (o) {
        case SortOrder13::AsIs: return "as-is";
        case SortOrder13::X: return "x";
        case SortOrder13::Y: return "y";
        case SortOrder13::Z: return "z";
        case SortOrder13::AngleAroundCentre: return "angle";
        case SortOrder13::DistanceFromCentre: return "distance";
    }
    return "as-is";
}
bool sortOrderFromName(std::string_view name, SortOrder13& out) noexcept {
    for (auto o : {SortOrder13::AsIs, SortOrder13::X, SortOrder13::Y,
                   SortOrder13::Z, SortOrder13::AngleAroundCentre,
                   SortOrder13::DistanceFromCentre})
        if (name == sortOrderName(o)) { out = o; return true; }
    return false;
}
std::vector<int> layoutOrder(const Layout13& layout, SortOrder13 order) {
    std::vector<int> idx(layout.size());
    std::iota(idx.begin(), idx.end(), 0);
    if (order == SortOrder13::AsIs || layout.size() < 2) return idx;
    Vec3 c = layoutStats(layout).centroid;
    auto key = [&](int i) {
        Vec3 p = layout[std::size_t(i)].pos;
        switch (order) {
            case SortOrder13::X: return p.x;
            case SortOrder13::Y: return p.y;
            case SortOrder13::Z: return p.z;
            case SortOrder13::AngleAroundCentre:
                return std::atan2(p.x - c.x, p.z - c.z);
            case SortOrder13::DistanceFromCentre: return distance13(p, c);
            default: return 0.0;
        }
    };
    std::stable_sort(idx.begin(), idx.end(),
                     [&](int a, int b) { return key(a) < key(b); });
    return idx;
}
Aim13 aimAt(const FixturePos13& fixture, Vec3 target) noexcept {
    Aim13 a;
    Vec3 d = target - fixture.pos;
    a.distance = length13(d);
    if (a.distance < 1e-9) return a;
    double heading = std::atan2(d.x, d.z) * 180.0 / kPi;
    double rel = heading - fixture.panHomeDeg;
    while (rel > 180) rel -= 360;
    while (rel < -180) rel += 360;
    double tiltDeg = std::atan2(d.y, std::hypot(d.x, d.z)) * 180.0 / kPi;
    double panRange = fixture.panRangeDeg > 0 ? fixture.panRangeDeg : 540;
    double tiltRange = fixture.tiltRangeDeg > 0 ? fixture.tiltRangeDeg : 270;
    a.pan = 0.5 + rel / panRange;
    a.tilt = 0.5 + tiltDeg / tiltRange;
    a.clamped = a.pan < 0 || a.pan > 1 || a.tilt < 0 || a.tilt > 1;
    a.pan = clamp01(a.pan);
    a.tilt = clamp01(a.tilt);
    return a;
}
double inverseSquareGain(double distance, double referenceDistance,
                         double maxGain) noexcept {
    if (maxGain < 0) maxGain = 0;
    if (distance <= 0 || referenceDistance <= 0) return maxGain;
    double g = (referenceDistance / distance) * (referenceDistance / distance);
    return clampd(g, 0, maxGain);
}
double beamRadius(double distance, double zoom01, double minBeamDeg,
                  double maxBeamDeg) noexcept {
    if (distance <= 0) return 0;
    double deg = minBeamDeg + (maxBeamDeg - minBeamDeg) * clamp01(zoom01);
    return distance * std::tan(deg * 0.5 * kPi / 180.0);
}
fx9::BakedShow9 renderAimBake(const Layout13& layout, int frames, double fps,
                              Vec3 start, Vec3 end, bool ease,
                              double referenceDistance) {
    if (layout.empty() || frames <= 0 || fps <= 0) return {};
    std::vector<AttributeId> attrs{attr::Dimmer, attr::Pan, attr::Tilt};
    std::vector<double> fr(std::size_t(frames) * layout.size() * 3, kNaN);
    for (int f = 0; f < frames; ++f) {
        double t = frames > 1 ? double(f) / (frames - 1) : 0.0;
        if (ease) t = smoothstep(t);
        Vec3 target = start + (end - start) * t;
        for (std::size_t i = 0; i < layout.size(); ++i) {
            Aim13 a = aimAt(layout[i], target);
            std::size_t base = (std::size_t(f) * layout.size() + i) * 3;
            fr[base] = clamp01(inverseSquareGain(a.distance, referenceDistance));
            fr[base + 1] = a.pan;
            fr[base + 2] = a.tilt;
        }
    }
    return fx9::makeBake(int(layout.size()), attrs, fps, std::move(fr));
}

// ------------------------------------------------------------------ palette
namespace {
// Palette sampling with stops already sorted by `at` (hot path).
std::array<double, 3> samplePaletteSorted(const Palette13& s, double t) noexcept {
    if (s.empty()) return {0, 0, 0};
    t = clamp01(t);
    if (t <= s.front().at) return {clamp01(s.front().r), clamp01(s.front().g),
                                   clamp01(s.front().b)};
    if (t >= s.back().at) return {clamp01(s.back().r), clamp01(s.back().g),
                                  clamp01(s.back().b)};
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (t <= s[i].at) {
            double span = s[i].at - s[i - 1].at;
            double u = span > 0 ? (t - s[i - 1].at) / span : 0;
            return {clamp01(s[i - 1].r + (s[i].r - s[i - 1].r) * u),
                    clamp01(s[i - 1].g + (s[i].g - s[i - 1].g) * u),
                    clamp01(s[i - 1].b + (s[i].b - s[i - 1].b) * u)};
        }
    }
    return {0, 0, 0};
}
} // namespace
std::array<double, 3> samplePalette(const Palette13& palette, double t) noexcept {
    Palette13 s = palette;
    std::stable_sort(s.begin(), s.end(),
                     [](const PaletteStop13& a, const PaletteStop13& b) {
                         return a.at < b.at;
                     });
    return samplePaletteSorted(s, t);
}
std::vector<std::pair<std::string, Palette13>> factoryPalettes() {
    return {
        {"Sunset", {{0, 0.05, 0.0, 0.25}, {0.35, 0.85, 0.15, 0.35},
                    {0.65, 1.0, 0.5, 0.1}, {1, 1.0, 0.9, 0.55}}},
        {"Ocean", {{0, 0.0, 0.05, 0.3}, {0.5, 0.0, 0.55, 0.8},
                   {1, 0.6, 0.95, 1.0}}},
        {"Neon", {{0, 0.1, 0.0, 0.6}, {0.4, 0.9, 0.0, 0.9},
                  {0.7, 0.0, 0.95, 0.9}, {1, 0.75, 1.0, 0.2}}},
        {"Ember", {{0, 0.0, 0.0, 0.0}, {0.4, 0.6, 0.05, 0.0},
                   {0.75, 1.0, 0.45, 0.05}, {1, 1.0, 0.95, 0.8}}},
        {"Ultraviolet", {{0, 0.05, 0.0, 0.2}, {0.5, 0.45, 0.1, 0.95},
                         {1, 0.95, 0.6, 1.0}}},
        {"Mono", {{0, 0, 0, 0}, {1, 1, 1, 1}}},
    };
}
bool paletteByName(std::string_view name, Palette13& out) {
    for (auto& [n, p] : factoryPalettes())
        if (name == n) { out = p; return true; }
    return false;
}

// ------------------------------------------------------------- noise / field
namespace {
double latticeHash(long long ix, long long iy, long long iz,
                   std::uint64_t seed) noexcept {
    std::uint64_t h = seed + 0x9e3779b97f4a7c15ull;
    auto mix = [&h](std::uint64_t v) {
        h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    };
    mix(std::uint64_t(ix) * 0xbf58476d1ce4e5b9ull);
    mix(std::uint64_t(iy) * 0x94d049bb133111ebull);
    mix(std::uint64_t(iz) * 0x2545f4914f6cdd1dull);
    std::uint64_t s = h;
    return rand01(s);
}
} // namespace
double valueNoise13(double x, double y, double z, std::uint64_t seed) noexcept {
    long long ix = (long long)std::floor(x), iy = (long long)std::floor(y),
              iz = (long long)std::floor(z);
    double fx = smoothstep(x - ix), fy = smoothstep(y - iy),
           fz = smoothstep(z - iz);
    auto L = [&](double a, double b, double t) { return a + (b - a) * t; };
    double c000 = latticeHash(ix, iy, iz, seed);
    double c100 = latticeHash(ix + 1, iy, iz, seed);
    double c010 = latticeHash(ix, iy + 1, iz, seed);
    double c110 = latticeHash(ix + 1, iy + 1, iz, seed);
    double c001 = latticeHash(ix, iy, iz + 1, seed);
    double c101 = latticeHash(ix + 1, iy, iz + 1, seed);
    double c011 = latticeHash(ix, iy + 1, iz + 1, seed);
    double c111 = latticeHash(ix + 1, iy + 1, iz + 1, seed);
    return L(L(L(c000, c100, fx), L(c010, c110, fx), fy),
             L(L(c001, c101, fx), L(c011, c111, fx), fy), fz);
}
double fbm13(double x, double y, double z, int octaves,
             std::uint64_t seed) noexcept {
    octaves = std::clamp(octaves, 1, 8);
    double sum = 0, amp = 0.5, norm = 0, fx = x, fy = y, fz = z;
    for (int o = 0; o < octaves; ++o) {
        sum += amp * valueNoise13(fx, fy, fz, seed + std::uint64_t(o) * 7919);
        norm += amp;
        amp *= 0.5;
        fx *= 2; fy *= 2; fz *= 2;
    }
    return norm > 0 ? clamp01(sum / norm) : 0;
}
std::string_view fieldKindName(FieldKind13 k) noexcept {
    switch (k) {
        case FieldKind13::Gradient: return "gradient";
        case FieldKind13::TravelingWave: return "traveling-wave";
        case FieldKind13::RadialRipple: return "radial-ripple";
        case FieldKind13::Spiral: return "spiral";
        case FieldKind13::Rings: return "rings";
        case FieldKind13::Checker: return "checker";
        case FieldKind13::Plasma: return "plasma";
        case FieldKind13::Noise: return "noise";
    }
    return "traveling-wave";
}
bool fieldKindFromName(std::string_view name, FieldKind13& out) noexcept {
    for (auto k : {FieldKind13::Gradient, FieldKind13::TravelingWave,
                   FieldKind13::RadialRipple, FieldKind13::Spiral,
                   FieldKind13::Rings, FieldKind13::Checker,
                   FieldKind13::Plasma, FieldKind13::Noise})
        if (name == fieldKindName(k)) { out = k; return true; }
    if (name == "wave") { out = FieldKind13::TravelingWave; return true; }
    if (name == "ripple") { out = FieldKind13::RadialRipple; return true; }
    if (name == "fbm") { out = FieldKind13::Noise; return true; }
    return false;
}
std::vector<Issue> validateFieldConfig(const FieldConfig13& cfg) {
    std::vector<Issue> v;
    if (!finite(cfg.scale) || cfg.scale < 0) err(v, "field scale must be >= 0");
    if (!finite(cfg.speed)) err(v, "field speed must be finite");
    if (!finite(cfg.phase) || !finite(cfg.directionDeg))
        err(v, "field phase/direction must be finite");
    if (!finite(cfg.amplitude) || cfg.amplitude < 0)
        err(v, "field amplitude must be >= 0");
    if (!finite(cfg.offset)) err(v, "field offset must be finite");
    if (!finite(cfg.sharpness) || cfg.sharpness <= 0)
        err(v, "field sharpness must be > 0");
    if (cfg.octaves < 1 || cfg.octaves > 8) err(v, "field octaves must be 1..8");
    for (const auto& s : cfg.palette)
        if (!finite(s.at) || s.at < 0 || s.at > 1)
            err(v, "palette stop position must be 0..1");
    return v;
}
double sampleFieldRaw(const FieldConfig13& cfg, Vec3 pos,
                      double timeSec) noexcept {
    double cyc = cfg.phase - cfg.speed * timeSec;
    auto projected = [&] {
        double dir = cfg.directionDeg * kPi / 180.0;
        return (pos.x - cfg.centre.x) * std::cos(dir) +
               (pos.z - cfg.centre.z) * std::sin(dir);
    };
    auto radius = [&] { return distance13(pos, cfg.centre); };
    switch (cfg.kind) {
        case FieldKind13::Gradient:
            return clamp01(0.5 + projected() * cfg.scale + cyc);
        case FieldKind13::TravelingWave:
            return 0.5 + 0.5 * std::sin(2 * kPi * (projected() * cfg.scale + cyc));
        case FieldKind13::RadialRipple:
            return 0.5 + 0.5 * std::sin(2 * kPi * (radius() * cfg.scale + cyc));
        case FieldKind13::Spiral: {
            double ang = std::atan2(pos.z - cfg.centre.z, pos.x - cfg.centre.x) /
                         (2 * kPi);
            return 0.5 + 0.5 * std::sin(2 * kPi * (ang + radius() * cfg.scale + cyc));
        }
        case FieldKind13::Rings:
            return frac(radius() * cfg.scale + cyc) < 0.5 ? 1.0 : 0.0;
        case FieldKind13::Checker: {
            long long ix = (long long)std::floor(pos.x * cfg.scale * 2);
            long long iy = (long long)std::floor(pos.y * cfg.scale * 2);
            long long iz = (long long)std::floor(pos.z * cfg.scale * 2);
            long long it = (long long)std::floor(timeSec * cfg.speed * 2 +
                                                 cfg.phase * 2);
            long long p = ((ix + iy + iz + it) % 2 + 2) % 2;
            return p ? 1.0 : 0.0;
        }
        case FieldKind13::Plasma: {
            double s = cfg.scale * 2 * kPi;
            double v = std::sin(pos.x * s + 2 * kPi * cyc) +
                       std::sin(pos.y * s * 1.3 - 2 * kPi * cyc) +
                       std::sin((pos.x + pos.z) * s * 0.7 + 2 * kPi * cyc) +
                       std::sin(radius() * s * 1.1 - 2 * kPi * cyc);
            return clamp01(0.5 + v / 8.0);
        }
        case FieldKind13::Noise: {
            double k = cfg.scale * 2;
            return fbm13(pos.x * k + cfg.speed * timeSec,
                         pos.y * k,
                         pos.z * k + 0.37 * cfg.speed * timeSec,
                         cfg.octaves, cfg.seed);
        }
    }
    return 0;
}
double sampleField(const FieldConfig13& cfg, Vec3 pos, double timeSec) noexcept {
    double raw = sampleFieldRaw(cfg, pos, timeSec);
    double shaped = cfg.sharpness == 1.0 ? raw : std::pow(raw, cfg.sharpness);
    return clamp01(cfg.offset + cfg.amplitude * shaped);
}
FieldResult13 renderFieldBake(const Layout13& layout, int frames, double fps,
                              const FieldConfig13& cfg) {
    FieldResult13 res;
    res.issues = validateFieldConfig(cfg);
    if (layout.empty()) err(res.issues, "field render needs a layout");
    if (frames <= 0 || frames > kMaxFieldFrames)
        err(res.issues, "field frames out of range");
    if (fps <= 0 || fps > 240) err(res.issues, "field fps must be in (0,240]");
    if (fx2::hasErrors(res.issues)) return res;
    std::vector<AttributeId> attrs{cfg.attribute};
    if (cfg.colorize)
        for (AttributeId a : {attr::Red, attr::Green, attr::Blue})
            if (std::find(attrs.begin(), attrs.end(), a) == attrs.end())
                attrs.push_back(a);
    Palette13 pal = cfg.palette;
    if (cfg.colorize && pal.empty()) (void)paletteByName("Sunset", pal);
    std::stable_sort(pal.begin(), pal.end(),
                     [](const PaletteStop13& a, const PaletteStop13& b) {
                         return a.at < b.at;
                     });
    std::vector<double> fr(std::size_t(frames) * layout.size() * attrs.size(),
                           kNaN);
    int colAttr = 0;
    int colR = -1, colG = -1, colB = -1;
    for (int i = 0; i < int(attrs.size()); ++i) {
        if (attrs[std::size_t(i)] == attr::Red) colR = i;
        if (attrs[std::size_t(i)] == attr::Green) colG = i;
        if (attrs[std::size_t(i)] == attr::Blue) colB = i;
    }
    for (int f = 0; f < frames; ++f) {
        double t = f / fps;
        for (std::size_t i = 0; i < layout.size(); ++i) {
            double v = sampleField(cfg, layout[i].pos, t);
            std::size_t base = (std::size_t(f) * layout.size() + i) * attrs.size();
            fr[base + std::size_t(colAttr)] = v;
            if (cfg.colorize) {
                auto rgb = samplePaletteSorted(pal, v);
                if (colR >= 0 && colR != colAttr) fr[base + std::size_t(colR)] = rgb[0];
                if (colG >= 0 && colG != colAttr) fr[base + std::size_t(colG)] = rgb[1];
                if (colB >= 0 && colB != colAttr) fr[base + std::size_t(colB)] = rgb[2];
            }
        }
    }
    res.baked = fx9::makeBake(int(layout.size()), attrs, fps, std::move(fr));
    res.ok = true;
    return res;
}
std::vector<std::pair<std::string, FieldConfig13>> factoryFieldPresets() {
    std::vector<std::pair<std::string, FieldConfig13>> out;
    auto add = [&](const char* name, FieldConfig13 c) { out.emplace_back(name, c); };
    { FieldConfig13 c; c.kind = FieldKind13::TravelingWave; c.scale = 0.18;
      c.speed = 0.4; c.colorize = true; (void)paletteByName("Ocean", c.palette);
      add("Ocean Wave", c); }
    { FieldConfig13 c; c.kind = FieldKind13::RadialRipple; c.scale = 0.3;
      c.speed = 0.6; c.sharpness = 1.6; add("Ripple Pond", c); }
    { FieldConfig13 c; c.kind = FieldKind13::Spiral; c.scale = 0.22;
      c.speed = 0.25; c.colorize = true;
      (void)paletteByName("Ultraviolet", c.palette); add("Spiral Galaxy", c); }
    { FieldConfig13 c; c.kind = FieldKind13::Checker; c.scale = 0.5;
      c.speed = 1.0; c.colorize = true; (void)paletteByName("Neon", c.palette);
      add("Neon Checker", c); }
    { FieldConfig13 c; c.kind = FieldKind13::Noise; c.scale = 0.35;
      c.speed = 0.15; c.octaves = 5; c.colorize = true;
      (void)paletteByName("Sunset", c.palette); add("Nebula Noise", c); }
    { FieldConfig13 c; c.kind = FieldKind13::Gradient; c.scale = 0.12;
      c.speed = 0.0; c.colorize = true; (void)paletteByName("Sunset", c.palette);
      add("Sunset Gradient", c); }
    { FieldConfig13 c; c.kind = FieldKind13::Plasma; c.scale = 0.2;
      c.speed = 0.3; c.colorize = true; (void)paletteByName("Neon", c.palette);
      add("Plasma Drift", c); }
    { FieldConfig13 c; c.kind = FieldKind13::Rings; c.scale = 0.35;
      c.speed = 0.8; add("Target Rings", c); }
    return out;
}
bool fieldPresetByName(std::string_view name, FieldConfig13& out) {
    for (auto& [n, c] : factoryFieldPresets())
        if (name == n) { out = c; return true; }
    return false;
}

// ------------------------------------------------------------------- rhythm
std::vector<char> rotatePattern(std::span<const char> p, int by) {
    std::vector<char> out(p.size(), 0);
    int n = int(p.size());
    if (n == 0) return out;
    int shift = ((by % n) + n) % n;
    for (int i = 0; i < n; ++i) out[std::size_t(i)] = p[std::size_t((i - shift + n) % n)];
    return out;
}
std::vector<char> euclideanPattern(int pulses, int steps, int rotation) {
    if (steps <= 0) return {};
    steps = std::min(steps, kMaxPatternSteps);
    std::vector<char> p(std::size_t(steps), 0);
    if (pulses <= 0) return rotatePattern(p, rotation);
    if (pulses >= steps) {
        std::fill(p.begin(), p.end(), char(1));
        return p;
    }
    // Hits at ceil(k*steps/pulses): E(3,8) = 10010010 (tresillo),
    // gaps differ by at most one step.
    for (int k = 0; k < pulses; ++k) {
        long long pos = (long long)(k * steps + pulses - 1) / pulses;
        if (k == 0) pos = 0;
        p[std::size_t(pos % steps)] = 1;
    }
    return rotatePattern(p, rotation);
}
std::vector<char> invertPattern(std::span<const char> p) {
    std::vector<char> out(p.size());
    for (std::size_t i = 0; i < p.size(); ++i) out[i] = p[i] ? 0 : 1;
    return out;
}
std::vector<char> reversePattern(std::span<const char> p) {
    return {p.rbegin(), p.rend()};
}
std::vector<char> combinePatterns(std::span<const char> a,
                                  std::span<const char> b, PatternOp13 op) {
    if (a.empty() || b.empty()) return {};
    long long l = std::lcm((long long)a.size(), (long long)b.size());
    if (l > kMaxPatternSteps) return {};
    std::vector<char> out(std::size_t(l), 0);
    for (long long i = 0; i < l; ++i) {
        bool x = a[std::size_t(i % (long long)a.size())] != 0;
        bool y = b[std::size_t(i % (long long)b.size())] != 0;
        bool r = op == PatternOp13::And ? (x && y)
                 : op == PatternOp13::Or ? (x || y) : (x != y);
        out[std::size_t(i)] = r ? 1 : 0;
    }
    return out;
}
PatternMetrics13 patternMetrics(std::span<const char> p) noexcept {
    PatternMetrics13 m;
    m.steps = int(p.size());
    if (p.empty()) return m;
    int oddHits = 0;
    for (int i = 0; i < m.steps; ++i)
        if (p[std::size_t(i)]) { ++m.hits; if (i % 2) ++oddHits; }
    m.density = double(m.hits) / m.steps;
    m.offbeat = m.hits ? double(oddHits) / m.hits : 0;
    auto longest = [&](bool want) {
        if (m.hits == 0) return want ? 0 : m.steps;
        if (m.hits == m.steps) return want ? m.steps : 0;
        int best = 0, run = 0;
        for (int i = 0; i < 2 * m.steps; ++i) {
            if ((p[std::size_t(i % m.steps)] != 0) == want) {
                best = std::max(best, ++run);
            } else run = 0;
        }
        return std::min(best, m.steps);
    };
    m.longestRun = longest(true);
    m.longestRest = longest(false);
    return m;
}
std::string_view seqSpreadName(SeqSpread13 s) noexcept {
    switch (s) {
        case SeqSpread13::Same: return "same";
        case SeqSpread13::RotatePerFixture: return "rotate";
        case SeqSpread13::InvertOdd: return "invert-odd";
        case SeqSpread13::MirrorHalf: return "mirror-half";
    }
    return "same";
}
bool seqSpreadFromName(std::string_view name, SeqSpread13& out) noexcept {
    for (auto s : {SeqSpread13::Same, SeqSpread13::RotatePerFixture,
                   SeqSpread13::InvertOdd, SeqSpread13::MirrorHalf})
        if (name == seqSpreadName(s)) { out = s; return true; }
    return false;
}
std::vector<Issue> validateSequenceConfig(const SequenceConfig13& cfg) {
    std::vector<Issue> v;
    if (cfg.pattern.empty()) err(v, "sequence pattern must not be empty");
    if ((int)cfg.pattern.size() > kMaxPatternSteps)
        err(v, "sequence pattern too long");
    if (!finite(cfg.bpm) || cfg.bpm <= 0 || cfg.bpm > 400)
        err(v, "sequence bpm must be in (0,400]");
    if (!finite(cfg.stepsPerBeat) || cfg.stepsPerBeat <= 0)
        err(v, "sequence stepsPerBeat must be > 0");
    if (!finite(cfg.gate) || cfg.gate <= 0 || cfg.gate > 1)
        err(v, "sequence gate must be in (0,1]");
    for (double lvl : {cfg.level, cfg.accentLevel, cfg.restLevel})
        if (!finite(lvl) || lvl < 0 || lvl > 1)
            err(v, "sequence levels must be 0..1");
    if (!finite(cfg.attackSec) || cfg.attackSec < 0 ||
        !finite(cfg.releaseSec) || cfg.releaseSec < 0)
        err(v, "sequence attack/release must be >= 0");
    return v;
}
std::vector<char> spreadPattern(const SequenceConfig13& cfg, int fixture,
                                int fixtureCount) {
    switch (cfg.spread) {
        case SeqSpread13::Same:
            return cfg.pattern;
        case SeqSpread13::RotatePerFixture:
            return rotatePattern(cfg.pattern, fixture);
        case SeqSpread13::InvertOdd:
            return fixture % 2 ? invertPattern(cfg.pattern) : cfg.pattern;
        case SeqSpread13::MirrorHalf:
            return (fixtureCount > 1 && fixture >= (fixtureCount + 1) / 2)
                       ? reversePattern(cfg.pattern)
                       : cfg.pattern;
    }
    return cfg.pattern;
}
SequenceResult13 renderSequenceBake(int fixtureCount, int frames, double fps,
                                    const SequenceConfig13& cfg) {
    SequenceResult13 res;
    res.issues = validateSequenceConfig(cfg);
    if (fixtureCount <= 0) err(res.issues, "sequence needs fixtures");
    if (frames <= 0 || frames > kMaxFieldFrames)
        err(res.issues, "sequence frames out of range");
    if (fps <= 0 || fps > 240) err(res.issues, "sequence fps must be in (0,240]");
    if (fx2::hasErrors(res.issues)) return res;
    std::vector<std::vector<char>> pats;
    for (int i = 0; i < fixtureCount; ++i)
        pats.push_back(spreadPattern(cfg, i, fixtureCount));
    double stepDur = 60.0 / (cfg.bpm * cfg.stepsPerBeat);
    int len = int(cfg.pattern.size());
    std::vector<double> fr(std::size_t(frames) * std::size_t(fixtureCount), kNaN);
    for (int f = 0; f < frames; ++f) {
        double t = f / fps;
        long long step = (long long)std::floor(t / stepDur);
        double local = t - step * stepDur;          // seconds into the step
        double gateDur = cfg.gate * stepDur;
        int idx = int(step % len);
        for (int i = 0; i < fixtureCount; ++i) {
            double v = cfg.restLevel;
            if (pats[std::size_t(i)][std::size_t(idx)] && local < gateDur) {
                double env = 1.0;
                if (cfg.attackSec > 0) env = std::min(env, local / cfg.attackSec);
                if (cfg.releaseSec > 0)
                    env = std::min(env, (gateDur - local) / cfg.releaseSec);
                env = clamp01(env);
                double lvl = idx == 0 ? cfg.accentLevel : cfg.level;
                v = cfg.restLevel + (lvl - cfg.restLevel) * env;
            }
            fr[std::size_t(f) * std::size_t(fixtureCount) + std::size_t(i)] = v;
        }
    }
    res.baked = fx9::makeBake(fixtureCount, {cfg.attribute}, fps, std::move(fr));
    res.ok = true;
    return res;
}
std::vector<std::pair<std::string, SequenceConfig13>> factorySequencePresets() {
    std::vector<std::pair<std::string, SequenceConfig13>> out;
    auto add = [&](const char* name, SequenceConfig13 c) { out.emplace_back(name, c); };
    { SequenceConfig13 c; c.pattern = euclideanPattern(3, 8);
      add("Tresillo 3-8", c); }
    { SequenceConfig13 c; c.pattern = euclideanPattern(5, 8);
      add("Cinquillo 5-8", c); }
    { SequenceConfig13 c; c.pattern = euclideanPattern(4, 16);
      c.stepsPerBeat = 4; c.gate = 0.5; add("Four Floor", c); }
    { SequenceConfig13 c; c.pattern = euclideanPattern(2, 8);
      c.accentLevel = 1; c.level = 0.7; add("Half-Time", c); }
    { SequenceConfig13 c;
      c.pattern = combinePatterns(euclideanPattern(3, 8),
                                  euclideanPattern(4, 8), PatternOp13::Or);
      c.spread = SeqSpread13::Same; add("Poly Union", c); }
    { SequenceConfig13 c; c.pattern = euclideanPattern(7, 16);
      c.stepsPerBeat = 4; c.gate = 0.6; add("Dense 7-16", c); }
    return out;
}
bool sequencePresetByName(std::string_view name, SequenceConfig13& out) {
    for (auto& [n, c] : factorySequencePresets())
        if (name == n) { out = c; return true; }
    return false;
}

// ----------------------------------------------------------------- movement
std::string_view movementKindName(MovementKind13 k) noexcept {
    switch (k) {
        case MovementKind13::Lissajous: return "lissajous";
        case MovementKind13::Circle: return "circle";
        case MovementKind13::FigureEight: return "figure-eight";
        case MovementKind13::Sweep: return "sweep";
        case MovementKind13::RandomWalk: return "random-walk";
    }
    return "lissajous";
}
bool movementKindFromName(std::string_view name, MovementKind13& out) noexcept {
    for (auto k : {MovementKind13::Lissajous, MovementKind13::Circle,
                   MovementKind13::FigureEight, MovementKind13::Sweep,
                   MovementKind13::RandomWalk})
        if (name == movementKindName(k)) { out = k; return true; }
    return false;
}
std::vector<Issue> validateMovementConfig(const MovementConfig13& cfg) {
    std::vector<Issue> v;
    if (!finite(cfg.freqX) || cfg.freqX < 0 || !finite(cfg.freqY) ||
        cfg.freqY < 0)
        err(v, "movement frequencies must be >= 0");
    if (!finite(cfg.ampX) || cfg.ampX < 0 || cfg.ampX > 0.5 ||
        !finite(cfg.ampY) || cfg.ampY < 0 || cfg.ampY > 0.5)
        err(v, "movement amplitudes must be 0..0.5");
    if (!finite(cfg.centreX) || cfg.centreX < 0 || cfg.centreX > 1 ||
        !finite(cfg.centreY) || cfg.centreY < 0 || cfg.centreY > 1)
        err(v, "movement centre must be 0..1");
    if (!finite(cfg.phaseSpread) || !finite(cfg.phase))
        err(v, "movement phase must be finite");
    return v;
}
std::pair<double, double> movementAt(const MovementConfig13& cfg, int fixture,
                                     int fixtureCount,
                                     double timeSec) noexcept {
    double spread = fixtureCount > 0
                        ? cfg.phaseSpread * double(fixture) / fixtureCount
                        : 0;
    double ph = cfg.phase + spread;
    double x = cfg.centreX, y = cfg.centreY;
    switch (cfg.kind) {
        case MovementKind13::Lissajous:
            x += cfg.ampX * std::sin(2 * kPi * (cfg.freqX * timeSec + ph));
            y += cfg.ampY * std::sin(2 * kPi * (cfg.freqY * timeSec + ph) +
                                     kPi / 2);
            break;
        case MovementKind13::Circle: {
            double a = 2 * kPi * (cfg.freqX * timeSec + ph);
            x += cfg.ampX * std::sin(a);
            y += cfg.ampY * std::cos(a);
            break;
        }
        case MovementKind13::FigureEight: {
            double a = 2 * kPi * (cfg.freqX * timeSec + ph);
            x += cfg.ampX * std::sin(a);
            y += cfg.ampY * std::sin(2 * a);
            break;
        }
        case MovementKind13::Sweep: {
            double u = frac(cfg.freqX * timeSec + ph);
            double tri = u < 0.5 ? (u * 4 - 1) : (3 - u * 4);
            x += cfg.ampX * tri;
            y += cfg.ampY * std::sin(2 * kPi * (cfg.freqY * timeSec + ph));
            break;
        }
        case MovementKind13::RandomWalk: {
            double nx = fbm13(timeSec * cfg.freqX * 2 + fixture * 13.7,
                              3.1, 7.7, 3, cfg.seed);
            double ny = fbm13(9.3, timeSec * cfg.freqY * 2 + fixture * 7.3,
                              1.9, 3, cfg.seed ^ 0x5eedull);
            x += cfg.ampX * (2 * nx - 1);
            y += cfg.ampY * (2 * ny - 1);
            break;
        }
    }
    return {clamp01(x), clamp01(y)};
}
std::pair<double, double> movementPeakSpeed(const MovementConfig13& cfg) noexcept {
    double px = 0, py = 0;
    const double dt = 1.0 / 240.0;
    auto prev = movementAt(cfg, 0, 1, 0);
    for (int i = 1; i <= 240 * 60; ++i) {
        auto cur = movementAt(cfg, 0, 1, i * dt);
        px = std::max(px, std::abs(cur.first - prev.first) / dt);
        py = std::max(py, std::abs(cur.second - prev.second) / dt);
        prev = cur;
    }
    return {px, py};
}
fx9::BakedShow9 renderMovementBake(int fixtureCount, int frames, double fps,
                                   const MovementConfig13& cfg) {
    if (fixtureCount <= 0 || frames <= 0 || frames > kMaxFieldFrames ||
        fps <= 0 || fps > 240 || fx2::hasErrors(validateMovementConfig(cfg)))
        return {};
    std::vector<double> fr(std::size_t(frames) * std::size_t(fixtureCount) * 2,
                           kNaN);
    for (int f = 0; f < frames; ++f)
        for (int i = 0; i < fixtureCount; ++i) {
            auto [pan, tilt] = movementAt(cfg, i, fixtureCount, f / fps);
            std::size_t base = (std::size_t(f) * std::size_t(fixtureCount) +
                                std::size_t(i)) * 2;
            fr[base] = pan;
            fr[base + 1] = tilt;
        }
    return fx9::makeBake(fixtureCount, {attr::Pan, attr::Tilt}, fps,
                         std::move(fr));
}
std::vector<std::pair<std::string, MovementConfig13>> factoryMovementPresets() {
    std::vector<std::pair<std::string, MovementConfig13>> out;
    auto add = [&](const char* name, MovementConfig13 c) { out.emplace_back(name, c); };
    { MovementConfig13 c; add("Slow Lissajous", c); }
    { MovementConfig13 c; c.kind = MovementKind13::Circle; c.freqX = 0.5;
      c.ampX = c.ampY = 0.3; add("Circle Chase", c); }
    { MovementConfig13 c; c.kind = MovementKind13::Circle; c.freqX = 0.25;
      c.phaseSpread = 0; add("Unison Circle", c); }
    { MovementConfig13 c; c.kind = MovementKind13::FigureEight;
      c.freqX = 0.3; add("Figure Eight", c); }
    { MovementConfig13 c; c.kind = MovementKind13::Sweep; c.freqX = 0.1;
      c.freqY = 0.05; c.ampX = 0.4; c.ampY = 0.1; c.phaseSpread = 0.25;
      add("Theatre Sweep", c); }
    { MovementConfig13 c; c.kind = MovementKind13::RandomWalk;
      c.freqX = c.freqY = 0.2; add("Organic Walk", c); }
    return out;
}
bool movementPresetByName(std::string_view name, MovementConfig13& out) {
    for (auto& [n, c] : factoryMovementPresets())
        if (name == n) { out = c; return true; }
    return false;
}

// ------------------------------------------------------------------ physics
std::vector<Issue> validateSpringConfig(const SpringConfig13& cfg) {
    std::vector<Issue> v;
    if (!finite(cfg.stiffness) || cfg.stiffness <= 0)
        err(v, "spring stiffness must be > 0");
    if (!finite(cfg.dampingRatio) || cfg.dampingRatio < 0)
        err(v, "spring dampingRatio must be >= 0");
    if (!finite(cfg.maxVelocity) || cfg.maxVelocity < 0)
        err(v, "spring maxVelocity must be >= 0");
    return v;
}
double springDampingCoeff(const SpringConfig13& cfg) noexcept {
    return 2 * cfg.dampingRatio * std::sqrt(std::max(0.0, cfg.stiffness));
}
double springNaturalHz(const SpringConfig13& cfg) noexcept {
    return std::sqrt(std::max(0.0, cfg.stiffness)) / (2 * kPi);
}
void SpringBank13::reset(double value) noexcept {
    std::fill(pos_.begin(), pos_.end(), value);
    std::fill(vel_.begin(), vel_.end(), 0.0);
}
void SpringBank13::setState(int i, double pos, double vel) noexcept {
    if (i < 0 || i >= size()) return;
    pos_[std::size_t(i)] = pos;
    vel_[std::size_t(i)] = vel;
}
void SpringBank13::step(std::span<const double> targets, double dtSec,
                        std::span<double> out) noexcept {
    int n = std::min({size(), int(targets.size()), int(out.size())});
    if (n <= 0 || dtSec <= 0) {
        for (int i = 0; i < n; ++i) out[std::size_t(i)] = pos_[std::size_t(i)];
        return;
    }
    double omega = std::sqrt(cfg_.stiffness);
    int sub = int(std::ceil(dtSec / std::max(1e-6, 0.2 / omega)));
    sub = std::clamp(sub, 1, 1000);
    double h = dtSec / sub;
    double c = springDampingCoeff(cfg_);
    for (int i = 0; i < n; ++i) {
        double target = targets[std::size_t(i)];
        double& p = pos_[std::size_t(i)];
        double& v = vel_[std::size_t(i)];
        if (std::isnan(target)) {
            v *= std::exp(-c * dtSec);  // hold position, bleed velocity
        } else {
            for (int s = 0; s < sub; ++s) {
                double accel = cfg_.stiffness * (target - p) - c * v;
                v += accel * h;
                if (cfg_.maxVelocity > 0)
                    v = clampd(v, -cfg_.maxVelocity, cfg_.maxVelocity);
                p += v * h;
            }
        }
        out[std::size_t(i)] = p;
    }
}
SpringResult13 cookSprings(int count, const SpringConfig13& cfg, double initial) {
    SpringResult13 res;
    res.issues = validateSpringConfig(cfg);
    if (count <= 0) err(res.issues, "spring bank needs a positive count");
    if (fx2::hasErrors(res.issues)) return res;
    res.bank.cfg_ = cfg;
    res.bank.pos_.assign(std::size_t(count), initial);
    res.bank.vel_.assign(std::size_t(count), 0.0);
    res.ok = true;
    return res;
}
fx9::BakedShow9 springBake(const fx9::BakedShow9& baked, AttributeId attribute,
                           const SpringConfig13& cfg) {
    int col = baked.attrColumn(attribute);
    if (col < 0 || baked.fixtureCount <= 0 || baked.fps <= 0 ||
        fx2::hasErrors(validateSpringConfig(cfg)))
        return baked;
    fx9::BakedShow9 out = baked;
    auto cooked = cookSprings(baked.fixtureCount, cfg, 0.0);
    SpringBank13& bank = cooked.bank;
    // Prime each spring at its first driven value: no startup sweep.
    for (int i = 0; i < baked.fixtureCount; ++i)
        for (int f = 0; f < baked.frameCount; ++f) {
            double v = baked.at(f, i, col);
            if (!std::isnan(v)) { bank.setState(i, v, 0); break; }
        }
    std::vector<double> targets(std::size_t(baked.fixtureCount));
    std::vector<double> vals(std::size_t(baked.fixtureCount));
    std::size_t stride = baked.attributes.size();
    for (int f = 0; f < baked.frameCount; ++f) {
        for (int i = 0; i < baked.fixtureCount; ++i)
            targets[std::size_t(i)] = baked.at(f, i, col);
        if (f > 0) bank.step(targets, 1.0 / baked.fps, vals);
        else vals.assign(bank.positions().begin(), bank.positions().end());
        for (int i = 0; i < baked.fixtureCount; ++i) {
            std::size_t idx = (std::size_t(f) * std::size_t(baked.fixtureCount) +
                               std::size_t(i)) * stride + std::size_t(col);
            out.frames[idx] = std::isnan(targets[std::size_t(i)])
                                  ? kNaN
                                  : vals[std::size_t(i)];
        }
    }
    out.hash = fx9::hashFrames(out.frames);
    return out;
}
double pendulumPeriodSec(double lengthM) noexcept {
    return lengthM > 0 ? 2 * kPi * std::sqrt(lengthM / 9.80665) : 0;
}
std::vector<double> pendulumSeries(const PendulumConfig13& cfg, int frames,
                                   double fps) {
    if (frames <= 0 || fps <= 0 || cfg.lengthM <= 0) return {};
    std::vector<double> out(std::size_t(frames), 0.5);
    double theta = cfg.startAngleDeg * kPi / 180.0;
    double omega = 0;
    double w0 = std::sqrt(9.80665 / cfg.lengthM);
    double dt = 1.0 / fps;
    int sub = std::clamp(int(std::ceil(dt / 0.001)), 1, 1000);
    double h = dt / sub;
    for (int f = 0; f < frames; ++f) {
        out[std::size_t(f)] = clamp01(0.5 + theta / kPi);
        for (int s = 0; s < sub; ++s) {
            double accel = -(9.80665 / cfg.lengthM) * std::sin(theta) -
                           2 * cfg.dampingRatio * w0 * omega;
            omega += accel * h;
            theta += omega * h;
        }
    }
    return out;
}
std::vector<Issue> validateParticleConfig(const ParticleConfig13& cfg) {
    std::vector<Issue> v;
    if (cfg.count <= 0 || cfg.count > kMaxParticles)
        err(v, "particle count out of range");
    if (!finite(cfg.spreadM) || cfg.spreadM < 0)
        err(v, "particle spread must be >= 0");
    if (!finite(cfg.initialSpeed) || cfg.initialSpeed < 0)
        err(v, "particle speed must be >= 0");
    if (!finite(cfg.drag) || cfg.drag < 0) err(v, "particle drag must be >= 0");
    if (!finite(cfg.lifeSec) || cfg.lifeSec <= 0)
        err(v, "particle life must be > 0");
    if (!finite(cfg.restitution) || cfg.restitution < 0 || cfg.restitution > 1)
        err(v, "particle restitution must be 0..1");
    if (!finite(cfg.splatRadiusM) || cfg.splatRadiusM <= 0)
        err(v, "particle splat radius must be > 0");
    return v;
}
std::vector<Vec3> simulateParticles(const ParticleConfig13& cfg, int frames,
                                    double fps) {
    if (frames <= 0 || fps <= 0 || fx2::hasErrors(validateParticleConfig(cfg)))
        return {};
    struct P { Vec3 pos, vel; double age; };
    std::uint64_t rng = cfg.seed * 0x9e3779b97f4a7c15ull + 1;
    auto spawn = [&](bool randomAge) {
        P p;
        p.pos = {cfg.emitter.x + (rand01(rng) - 0.5) * 2 * cfg.spreadM,
                 cfg.emitter.y + rand01(rng) * cfg.spreadM * 0.5,
                 cfg.emitter.z + (rand01(rng) - 0.5) * 2 * cfg.spreadM};
        p.vel = {(rand01(rng) - 0.5) * cfg.initialSpeed,
                 rand01(rng) * cfg.initialSpeed,
                 (rand01(rng) - 0.5) * cfg.initialSpeed};
        p.age = randomAge ? rand01(rng) * cfg.lifeSec : 0;
        return p;
    };
    std::vector<P> ps;
    ps.reserve(std::size_t(cfg.count));
    for (int i = 0; i < cfg.count; ++i) ps.push_back(spawn(true));
    std::vector<Vec3> out;
    out.reserve(std::size_t(frames) * std::size_t(cfg.count));
    double dt = 1.0 / fps;
    double dragK = std::exp(-cfg.drag * dt);
    for (int f = 0; f < frames; ++f) {
        for (const auto& p : ps) out.push_back(p.pos);
        for (auto& p : ps) {
            p.age += dt;
            if (p.age >= cfg.lifeSec) { p = spawn(false); continue; }
            p.vel = (p.vel + cfg.gravity * dt) * dragK;
            p.pos = p.pos + p.vel * dt;
            if (p.pos.y < cfg.floorY) {
                p.pos.y = cfg.floorY;
                if (p.vel.y < 0) p.vel.y = -p.vel.y * cfg.restitution;
            }
        }
    }
    return out;
}
fx9::BakedShow9 renderParticleBake(const Layout13& layout, int frames,
                                   double fps, const ParticleConfig13& cfg) {
    if (layout.empty() || frames <= 0 || frames > kMaxFieldFrames)
        return {};
    auto positions = simulateParticles(cfg, frames, fps);
    if (positions.empty()) return {};
    std::vector<double> fr(std::size_t(frames) * layout.size(), 0.0);
    double twoR2 = 2 * cfg.splatRadiusM * cfg.splatRadiusM;
    for (int f = 0; f < frames; ++f)
        for (std::size_t i = 0; i < layout.size(); ++i) {
            double sum = 0;
            for (int p = 0; p < cfg.count; ++p) {
                Vec3 d = positions[std::size_t(f) * std::size_t(cfg.count) +
                                   std::size_t(p)] - layout[i].pos;
                double d2 = d.x * d.x + d.y * d.y + d.z * d.z;
                if (d2 < 9 * twoR2) sum += std::exp(-d2 / twoR2);
            }
            fr[std::size_t(f) * layout.size() + i] = 1 - std::exp(-sum);
        }
    return fx9::makeBake(int(layout.size()), {attr::Dimmer}, fps, std::move(fr));
}

// --------------------------------------------------------------- transforms
fx9::BakedShow9 remapFixtures(const fx9::BakedShow9& baked,
                              std::span<const int> order) {
    int n = baked.fixtureCount;
    if ((int)order.size() != n) return {};
    std::vector<char> seen(std::size_t(std::max(0, n)), 0);
    for (int o : order) {
        if (o < 0 || o >= n || seen[std::size_t(o)]) return {};
        seen[std::size_t(o)] = 1;
    }
    std::size_t stride = baked.attributes.size();
    std::vector<double> fr(baked.frames.size(), kNaN);
    for (int f = 0; f < baked.frameCount; ++f)
        for (int i = 0; i < n; ++i)
            for (std::size_t c = 0; c < stride; ++c)
                fr[(std::size_t(f) * std::size_t(n) + std::size_t(i)) * stride + c] =
                    baked.frames[(std::size_t(f) * std::size_t(n) +
                                  std::size_t(order[std::size_t(i)])) * stride + c];
    return fx9::makeBake(n, baked.attributes, baked.fps, std::move(fr));
}
fx9::BakedShow9 mirrorFixtures(const fx9::BakedShow9& baked) {
    std::vector<int> order(std::size_t(std::max(0, baked.fixtureCount)));
    for (int i = 0; i < baked.fixtureCount; ++i)
        order[std::size_t(i)] = baked.fixtureCount - 1 - i;
    return remapFixtures(baked, order);
}
fx9::BakedShow9 rotateFixtureOrder(const fx9::BakedShow9& baked, int by) {
    int n = baked.fixtureCount;
    std::vector<int> order(std::size_t(std::max(0, n)));
    if (n > 0) {
        int shift = ((by % n) + n) % n;
        for (int i = 0; i < n; ++i)
            order[std::size_t(i)] = (i - shift + n) % n;
    }
    return remapFixtures(baked, order);
}
fx9::BakedShow9 kaleidoscopeFixtures(const fx9::BakedShow9& baked, int segment) {
    int n = baked.fixtureCount;
    if (n <= 0) return {};
    int seg = segment > 0 ? std::min(segment, n) : (n + 1) / 2;
    std::size_t stride = baked.attributes.size();
    std::vector<double> fr(baked.frames.size(), kNaN);
    for (int f = 0; f < baked.frameCount; ++f)
        for (int i = 0; i < n; ++i) {
            int block = i / seg, within = i % seg;
            int src = block % 2 == 0 ? within : seg - 1 - within;
            src = std::min(src, n - 1);
            for (std::size_t c = 0; c < stride; ++c)
                fr[(std::size_t(f) * std::size_t(n) + std::size_t(i)) * stride + c] =
                    baked.frames[(std::size_t(f) * std::size_t(n) +
                                  std::size_t(src)) * stride + c];
        }
    return fx9::makeBake(n, baked.attributes, baked.fps, std::move(fr));
}
fx9::BakedShow9 sortBakeByLayout(const fx9::BakedShow9& baked,
                                 const Layout13& layout, SortOrder13 order) {
    if ((int)layout.size() != baked.fixtureCount) return {};
    return remapFixtures(baked, layoutOrder(layout, order));
}
fx9::BakedShow9 propagationDelay(const fx9::BakedShow9& baked,
                                const Layout13& layout, Vec3 origin,
                                double speedMps) {
    if ((int)layout.size() != baked.fixtureCount || speedMps <= 0 ||
        baked.fps <= 0)
        return baked;
    fx9::BakedShow9 out = baked;
    std::size_t stride = baked.attributes.size();
    for (int i = 0; i < baked.fixtureCount; ++i) {
        double delayFrames =
            distance13(layout[std::size_t(i)].pos, origin) / speedMps * baked.fps;
        for (int f = 0; f < baked.frameCount; ++f) {
            double src = std::max(0.0, f - delayFrames);
            int f0 = int(std::floor(src));
            int f1 = std::min(f0 + 1, baked.frameCount - 1);
            double u = src - f0;
            for (std::size_t c = 0; c < stride; ++c) {
                double v0 = baked.at(f0, i, int(c));
                double v1 = baked.at(f1, i, int(c));
                double v;
                if (fx10::isDiscreteAttr10(baked.attributes[c]) || u == 0)
                    v = v0;
                else if (std::isnan(v0) || std::isnan(v1))
                    v = kNaN;
                else
                    v = v0 + (v1 - v0) * u;
                out.frames[(std::size_t(f) * std::size_t(baked.fixtureCount) +
                            std::size_t(i)) * stride + c] = v;
            }
        }
    }
    out.hash = fx9::hashFrames(out.frames);
    return out;
}

// ------------------------------------------------------------------- markov
std::vector<Issue> validateMarkovConfig(const MarkovConfig13& cfg) {
    std::vector<Issue> v;
    if (cfg.states <= 0 || cfg.states > 64) {
        err(v, "markov states must be 1..64");
        return v;
    }
    if ((int)cfg.transitions.size() != cfg.states * cfg.states)
        err(v, "markov transition matrix size mismatch");
    if (cfg.startState < 0 || cfg.startState >= cfg.states)
        err(v, "markov start state out of range");
    if ((int)cfg.transitions.size() == cfg.states * cfg.states)
        for (int r = 0; r < cfg.states; ++r) {
            double sum = 0;
            for (int c = 0; c < cfg.states; ++c) {
                double p = cfg.transitions[std::size_t(r * cfg.states + c)];
                if (!finite(p) || p < 0) err(v, "markov probabilities must be >= 0");
                sum += p;
            }
            if (std::abs(sum - 1.0) > 1e-6)
                err(v, "markov rows must sum to 1");
        }
    return v;
}
std::vector<double> markovStationary(const MarkovConfig13& cfg) {
    if (fx2::hasErrors(validateMarkovConfig(cfg))) return {};
    std::vector<double> dist(std::size_t(cfg.states), 1.0 / cfg.states);
    for (int iter = 0; iter < 10000; ++iter) {
        std::vector<double> next(std::size_t(cfg.states), 0);
        for (int r = 0; r < cfg.states; ++r)
            for (int c = 0; c < cfg.states; ++c)
                next[std::size_t(c)] +=
                    dist[std::size_t(r)] *
                    cfg.transitions[std::size_t(r * cfg.states + c)];
        double delta = 0;
        for (int i = 0; i < cfg.states; ++i)
            delta = std::max(delta, std::abs(next[std::size_t(i)] -
                                             dist[std::size_t(i)]));
        dist = next;
        if (delta < 1e-12) break;
    }
    return dist;
}
std::vector<int> markovSequence(const MarkovConfig13& cfg, int steps) {
    if (steps <= 0 || fx2::hasErrors(validateMarkovConfig(cfg))) return {};
    std::vector<int> out;
    out.reserve(std::size_t(steps));
    int state = cfg.startState;
    std::uint64_t rng = cfg.seed * 0x9e3779b97f4a7c15ull + 17;
    for (int i = 0; i < steps; ++i) {
        out.push_back(state);
        double u = rand01(rng), acc = 0;
        int next = state;
        for (int c = 0; c < cfg.states; ++c) {
            acc += cfg.transitions[std::size_t(state * cfg.states + c)];
            if (u < acc) { next = c; break; }
        }
        state = next;
    }
    return out;
}
fx9::BakedShow9 renderMarkovBake(int fixtureCount, int frames, double fps,
                                 const MarkovConfig13& cfg,
                                 const Palette13& palette, double stepSec) {
    if (fixtureCount <= 0 || frames <= 0 || frames > kMaxFieldFrames ||
        fps <= 0 || fps > 240 || stepSec <= 0 ||
        fx2::hasErrors(validateMarkovConfig(cfg)))
        return {};
    Palette13 pal = palette;
    if (pal.empty()) (void)paletteByName("Sunset", pal);
    int steps = int(std::ceil(frames / fps / stepSec)) + 1;
    std::vector<std::vector<int>> seqs;
    for (int i = 0; i < fixtureCount; ++i) {
        MarkovConfig13 c = cfg;
        c.seed = cfg.seed + std::uint64_t(i) * 0x2545f4914f6cdd1dull;
        c.startState = (cfg.startState + i) % cfg.states;
        seqs.push_back(markovSequence(c, steps));
    }
    std::vector<double> fr(std::size_t(frames) * std::size_t(fixtureCount) * 4,
                           kNaN);
    for (int f = 0; f < frames; ++f) {
        int step = std::min(steps - 1, int(std::floor(f / fps / stepSec)));
        for (int i = 0; i < fixtureCount; ++i) {
            int state = seqs[std::size_t(i)][std::size_t(step)];
            double t = cfg.states > 1 ? double(state) / (cfg.states - 1) : 0.5;
            auto rgb = samplePalette(pal, t);
            std::size_t base = (std::size_t(f) * std::size_t(fixtureCount) +
                                std::size_t(i)) * 4;
            fr[base] = std::max({rgb[0], rgb[1], rgb[2]});
            fr[base + 1] = rgb[0];
            fr[base + 2] = rgb[1];
            fr[base + 3] = rgb[2];
        }
    }
    return fx9::makeBake(fixtureCount,
                         {attr::Dimmer, attr::Red, attr::Green, attr::Blue},
                         fps, std::move(fr));
}

// -------------------------------------------------------------- text / AI
std::string fieldConfigToText(const FieldConfig13& cfg) {
    std::string s = "kind=" + std::string(fieldKindName(cfg.kind)) + "\n";
    s += "attribute=" + std::to_string(cfg.attribute) + "\n";
    s += "scale=" + num(cfg.scale) + "\n";
    s += "speed=" + num(cfg.speed) + "\n";
    s += "phase=" + num(cfg.phase) + "\n";
    s += "directionDeg=" + num(cfg.directionDeg) + "\n";
    s += "centre=" + num(cfg.centre.x) + "," + num(cfg.centre.y) + "," +
         num(cfg.centre.z) + "\n";
    s += "amplitude=" + num(cfg.amplitude) + "\n";
    s += "offset=" + num(cfg.offset) + "\n";
    s += "sharpness=" + num(cfg.sharpness) + "\n";
    s += "octaves=" + std::to_string(cfg.octaves) + "\n";
    s += "seed=" + std::to_string(cfg.seed) + "\n";
    s += std::string("colorize=") + (cfg.colorize ? "1" : "0") + "\n";
    s += "palette=";
    for (std::size_t i = 0; i < cfg.palette.size(); ++i) {
        const auto& p = cfg.palette[i];
        if (i) s += ";";
        s += num(p.at) + ":" + num(p.r) + "," + num(p.g) + "," + num(p.b);
    }
    s += "\n";
    return s;
}
bool fieldConfigFromText(std::string_view text, FieldConfig13& out,
                         std::string* error) {
    FieldConfig13 c = out;
    bool ok = parseLines(text, [&](const std::string& k, const std::string& val)
                                 -> std::string {
        double d; long long n; std::uint64_t u; bool b;
        if (k == "kind") {
            if (!fieldKindFromName(val, c.kind)) return "unknown field kind: " + val;
        } else if (k == "attribute") {
            if (!parseLong(val, n)) return "bad attribute";
            c.attribute = AttributeId(n);
        } else if (k == "scale") { if (!parseDouble(val, d)) return "bad scale"; c.scale = d; }
        else if (k == "speed") { if (!parseDouble(val, d)) return "bad speed"; c.speed = d; }
        else if (k == "phase") { if (!parseDouble(val, d)) return "bad phase"; c.phase = d; }
        else if (k == "directionDeg") { if (!parseDouble(val, d)) return "bad directionDeg"; c.directionDeg = d; }
        else if (k == "centre") {
            std::size_t p1 = val.find(','), p2 = val.rfind(',');
            double x, y, z;
            if (p1 == std::string::npos || p2 == p1 ||
                !parseDouble(val.substr(0, p1), x) ||
                !parseDouble(val.substr(p1 + 1, p2 - p1 - 1), y) ||
                !parseDouble(val.substr(p2 + 1), z))
                return "bad centre";
            c.centre = {x, y, z};
        }
        else if (k == "amplitude") { if (!parseDouble(val, d)) return "bad amplitude"; c.amplitude = d; }
        else if (k == "offset") { if (!parseDouble(val, d)) return "bad offset"; c.offset = d; }
        else if (k == "sharpness") { if (!parseDouble(val, d)) return "bad sharpness"; c.sharpness = d; }
        else if (k == "octaves") { if (!parseLong(val, n)) return "bad octaves"; c.octaves = int(n); }
        else if (k == "seed") { if (!parseU64(val, u)) return "bad seed"; c.seed = u; }
        else if (k == "colorize") { if (!parseBool(val, b)) return "bad colorize"; c.colorize = b; }
        else if (k == "palette") {
            Palette13 pal;
            std::size_t pos = 0;
            while (!val.empty() && pos <= val.size()) {
                std::size_t semi = val.find(';', pos);
                std::string stop = val.substr(
                    pos, semi == std::string::npos ? std::string::npos : semi - pos);
                pos = semi == std::string::npos ? val.size() + 1 : semi + 1;
                if (stop.empty()) continue;
                std::size_t colon = stop.find(':');
                std::size_t c1 = stop.find(',', colon), c2 = stop.rfind(',');
                PaletteStop13 st;
                if (colon == std::string::npos || c1 == std::string::npos ||
                    c2 == c1 ||
                    !parseDouble(stop.substr(0, colon), st.at) ||
                    !parseDouble(stop.substr(colon + 1, c1 - colon - 1), st.r) ||
                    !parseDouble(stop.substr(c1 + 1, c2 - c1 - 1), st.g) ||
                    !parseDouble(stop.substr(c2 + 1), st.b))
                    return "bad palette stop";
                pal.push_back(st);
            }
            c.palette = pal;
        }
        else return "unknown key: " + k;
        return "";
    }, error);
    if (!ok) return false;
    auto issues = validateFieldConfig(c);
    if (fx2::hasErrors(issues)) {
        if (error) *error = issues.front().message;
        return false;
    }
    out = c;
    return true;
}
std::string movementConfigToText(const MovementConfig13& cfg) {
    std::string s = "kind=" + std::string(movementKindName(cfg.kind)) + "\n";
    s += "freqX=" + num(cfg.freqX) + "\n";
    s += "freqY=" + num(cfg.freqY) + "\n";
    s += "ampX=" + num(cfg.ampX) + "\n";
    s += "ampY=" + num(cfg.ampY) + "\n";
    s += "centreX=" + num(cfg.centreX) + "\n";
    s += "centreY=" + num(cfg.centreY) + "\n";
    s += "phaseSpread=" + num(cfg.phaseSpread) + "\n";
    s += "phase=" + num(cfg.phase) + "\n";
    s += "seed=" + std::to_string(cfg.seed) + "\n";
    return s;
}
bool movementConfigFromText(std::string_view text, MovementConfig13& out,
                            std::string* error) {
    MovementConfig13 c = out;
    bool ok = parseLines(text, [&](const std::string& k, const std::string& val)
                                 -> std::string {
        double d; std::uint64_t u;
        if (k == "kind") {
            if (!movementKindFromName(val, c.kind))
                return "unknown movement kind: " + val;
        }
        else if (k == "freqX") { if (!parseDouble(val, d)) return "bad freqX"; c.freqX = d; }
        else if (k == "freqY") { if (!parseDouble(val, d)) return "bad freqY"; c.freqY = d; }
        else if (k == "ampX") { if (!parseDouble(val, d)) return "bad ampX"; c.ampX = d; }
        else if (k == "ampY") { if (!parseDouble(val, d)) return "bad ampY"; c.ampY = d; }
        else if (k == "centreX") { if (!parseDouble(val, d)) return "bad centreX"; c.centreX = d; }
        else if (k == "centreY") { if (!parseDouble(val, d)) return "bad centreY"; c.centreY = d; }
        else if (k == "phaseSpread") { if (!parseDouble(val, d)) return "bad phaseSpread"; c.phaseSpread = d; }
        else if (k == "phase") { if (!parseDouble(val, d)) return "bad phase"; c.phase = d; }
        else if (k == "seed") { if (!parseU64(val, u)) return "bad seed"; c.seed = u; }
        else return "unknown key: " + k;
        return "";
    }, error);
    if (!ok) return false;
    auto issues = validateMovementConfig(c);
    if (fx2::hasErrors(issues)) {
        if (error) *error = issues.front().message;
        return false;
    }
    out = c;
    return true;
}
std::string sequenceConfigToText(const SequenceConfig13& cfg) {
    std::string s = "pattern=";
    for (char hit : cfg.pattern) s += hit ? '1' : '0';
    s += "\n";
    s += "bpm=" + num(cfg.bpm) + "\n";
    s += "stepsPerBeat=" + num(cfg.stepsPerBeat) + "\n";
    s += "gate=" + num(cfg.gate) + "\n";
    s += "level=" + num(cfg.level) + "\n";
    s += "accentLevel=" + num(cfg.accentLevel) + "\n";
    s += "restLevel=" + num(cfg.restLevel) + "\n";
    s += "attackSec=" + num(cfg.attackSec) + "\n";
    s += "releaseSec=" + num(cfg.releaseSec) + "\n";
    s += "spread=" + std::string(seqSpreadName(cfg.spread)) + "\n";
    s += "attribute=" + std::to_string(cfg.attribute) + "\n";
    return s;
}
bool sequenceConfigFromText(std::string_view text, SequenceConfig13& out,
                            std::string* error) {
    SequenceConfig13 c = out;
    bool ok = parseLines(text, [&](const std::string& k, const std::string& val)
                                 -> std::string {
        double d; long long n;
        if (k == "pattern") {
            std::vector<char> p;
            for (char ch : val) {
                if (ch == '1' || ch == 'x' || ch == 'X') p.push_back(1);
                else if (ch == '0' || ch == '.') p.push_back(0);
                else return "bad pattern character";
            }
            c.pattern = p;
        }
        else if (k == "bpm") { if (!parseDouble(val, d)) return "bad bpm"; c.bpm = d; }
        else if (k == "stepsPerBeat") { if (!parseDouble(val, d)) return "bad stepsPerBeat"; c.stepsPerBeat = d; }
        else if (k == "gate") { if (!parseDouble(val, d)) return "bad gate"; c.gate = d; }
        else if (k == "level") { if (!parseDouble(val, d)) return "bad level"; c.level = d; }
        else if (k == "accentLevel") { if (!parseDouble(val, d)) return "bad accentLevel"; c.accentLevel = d; }
        else if (k == "restLevel") { if (!parseDouble(val, d)) return "bad restLevel"; c.restLevel = d; }
        else if (k == "attackSec") { if (!parseDouble(val, d)) return "bad attackSec"; c.attackSec = d; }
        else if (k == "releaseSec") { if (!parseDouble(val, d)) return "bad releaseSec"; c.releaseSec = d; }
        else if (k == "spread") {
            if (!seqSpreadFromName(val, c.spread)) return "unknown spread: " + val;
        }
        else if (k == "attribute") {
            if (!parseLong(val, n)) return "bad attribute";
            c.attribute = AttributeId(n);
        }
        else return "unknown key: " + k;
        return "";
    }, error);
    if (!ok) return false;
    auto issues = validateSequenceConfig(c);
    if (fx2::hasErrors(issues)) {
        if (error) *error = issues.front().message;
        return false;
    }
    out = c;
    return true;
}

FieldSuggestion13 suggestField(std::string_view intent, double bpm,
                               double energy, const fx2::TeachLog* teach) {
    FieldSuggestion13 s;
    auto pick = [&](const char* preset, double conf, std::string why) {
        (void)fieldPresetByName(preset, s.config);
        s.presetName = preset;
        s.confidence = conf;
        s.rationale = std::move(why);
    };
    if (containsCi(intent, "ripple") || containsCi(intent, "pond") ||
        containsCi(intent, "drop") || containsCi(intent, "rain"))
        pick("Ripple Pond", 0.85, "radial ripples read as drops on water");
    else if (containsCi(intent, "spiral") || containsCi(intent, "galaxy") ||
             containsCi(intent, "vortex") || containsCi(intent, "swirl"))
        pick("Spiral Galaxy", 0.85, "a rotating spiral arm sweeps the rig");
    else if (containsCi(intent, "checker") || containsCi(intent, "grid") ||
             containsCi(intent, "club") || containsCi(intent, "strobe") ||
             energy > 0.85)
        pick("Neon Checker", 0.8, "a hard checker grid suits high energy");
    else if (containsCi(intent, "noise") || containsCi(intent, "nebula") ||
             containsCi(intent, "cloud") || containsCi(intent, "organic") ||
             containsCi(intent, "smoke"))
        pick("Nebula Noise", 0.85, "fBm noise gives slow organic clouds");
    else if (containsCi(intent, "gradient") || containsCi(intent, "sunset") ||
             containsCi(intent, "theatre") || containsCi(intent, "gentle") ||
             containsCi(intent, "static"))
        pick("Sunset Gradient", 0.8, "a static colour gradient is theatrical");
    else if (containsCi(intent, "ring") || containsCi(intent, "target") ||
             containsCi(intent, "pulse"))
        pick("Target Rings", 0.8, "expanding rings pulse from the centre");
    else if (containsCi(intent, "plasma") || containsCi(intent, "psychedelic"))
        pick("Plasma Drift", 0.8, "interfering sines make plasma interference");
    else
        pick("Ocean Wave", 0.65, "a travelling wave is a safe musical default");
    if (bpm > 0 && s.config.kind != FieldKind13::Gradient &&
        s.config.kind != FieldKind13::Checker)
        s.config.speed = bpm / 240.0;  // one field cycle per bar of 4 beats
    if (teach) s.confidence += teach->bias();
    s.confidence = clampd(s.confidence, 0.05, 0.98);
    return s;
}
MovementSuggestion13 suggestMovement(std::string_view intent, double bpm,
                                     double energy,
                                     const fx2::TeachLog* teach) {
    MovementSuggestion13 s;
    auto pick = [&](const char* preset, double conf, std::string why) {
        (void)movementPresetByName(preset, s.config);
        s.presetName = preset;
        s.confidence = conf;
        s.rationale = std::move(why);
    };
    if (containsCi(intent, "circle") && containsCi(intent, "unison"))
        pick("Unison Circle", 0.85, "all fixtures circle together");
    else if (containsCi(intent, "circle") || containsCi(intent, "chase") ||
             containsCi(intent, "orbit"))
        pick("Circle Chase", 0.85, "phase-spread circles chase around the rig");
    else if (containsCi(intent, "eight") || containsCi(intent, "figure"))
        pick("Figure Eight", 0.85, "a figure eight crosses centre twice");
    else if (containsCi(intent, "sweep") || containsCi(intent, "theatre") ||
             containsCi(intent, "gentle") || containsCi(intent, "slow"))
        pick("Theatre Sweep", 0.8, "a slow sweep is gentle on motors and eyes");
    else if (containsCi(intent, "organic") || containsCi(intent, "random") ||
             containsCi(intent, "wander") || containsCi(intent, "walk"))
        pick("Organic Walk", 0.8, "smooth noise wanders without repeating");
    else if (energy > 0.8 || containsCi(intent, "drop"))
        pick("Circle Chase", 0.75, "fast phase-spread circles fit a drop");
    else
        pick("Slow Lissajous", 0.65, "Lissajous paths rarely repeat exactly");
    if (bpm > 0) {
        double ratio = s.config.freqX > 0 ? s.config.freqY / s.config.freqX : 1;
        s.config.freqX = bpm / 480.0;  // one pan cycle per two bars
        s.config.freqY = s.config.freqX * ratio;
    }
    if (teach) s.confidence += teach->bias();
    s.confidence = clampd(s.confidence, 0.05, 0.98);
    return s;
}
std::string explainField(const FieldConfig13& cfg) {
    std::string s = std::string(fieldKindName(cfg.kind)) + " field";
    s += fmt(", scale %.3g cycles/m", cfg.scale);
    s += fmt(", speed %.3g cycles/s", cfg.speed);
    if (cfg.sharpness != 1.0) s += fmt(", sharpness %.3g", cfg.sharpness);
    if (cfg.colorize) s += ", colourised through a palette";
    return s;
}
std::string explainMovement(const MovementConfig13& cfg) {
    auto peak = movementPeakSpeed(cfg);
    std::string s = std::string(movementKindName(cfg.kind)) + " movement";
    s += fmt2(", pan %.3g Hz tilt %.3g Hz", cfg.freqX, cfg.freqY);
    s += fmt(", phase spread %.3g cycles", cfg.phaseSpread);
    s += fmt2(", peak speed %.3g/%.3g units/s", peak.first, peak.second);
    return s;
}
std::string explainSequence(const SequenceConfig13& cfg) {
    auto m = patternMetrics(cfg.pattern);
    std::string s = "pattern ";
    for (char hit : cfg.pattern) s += hit ? '1' : '0';
    s += fmt2(" at %.3g bpm, %.3g steps/beat", cfg.bpm, cfg.stepsPerBeat);
    s += fmt(", density %.3g", m.density);
    s += ", spread " + std::string(seqSpreadName(cfg.spread));
    return s;
}
std::string explainLayout(const Layout13& layout) {
    auto st = layoutStats(layout);
    std::string s = std::to_string(st.count) + " fixtures";
    s += fmt(", diagonal %.3g m", st.diagonal);
    s += fmt(", mean spacing %.3g m", st.meanSpacing);
    return s;
}

} // namespace lumen::fx13
