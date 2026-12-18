// LUMEN fx14 — spatial intelligence & constrained choreography (depth 14).
#include "lumen/fx14/fx14.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <queue>

namespace lumen::fx14 {
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }
bool finite(double v) noexcept { return std::isfinite(v); }
bool finite3(Vec3 v) noexcept { return finite(v.x) && finite(v.y) && finite(v.z); }
void err(std::vector<Issue>& v, const char* m) { v.push_back({true, m}); }
double deg2rad(double d) noexcept { return d * kPi / 180.0; }
double rad2deg(double r) noexcept { return r * 180.0 / kPi; }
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
    char buf[192];
    std::snprintf(buf, sizeof buf, f, a);
    return buf;
}
std::string fmt2(const char* f, double a, double b) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}
double dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 rotateY(Vec3 v, double deg) noexcept {
    double c = std::cos(deg2rad(deg)), s = std::sin(deg2rad(deg));
    return {c * v.x + s * v.z, v.y, -s * v.x + c * v.z};
}
bool framesOk(int frames, double fps, std::vector<Issue>& issues) {
    if (frames <= 0 || frames > kMaxFrames14) { err(issues, "frames out of range"); return false; }
    if (!finite(fps) || fps <= 0 || fps > 240) { err(issues, "fps out of range"); return false; }
    return true;
}
// Shared bake builder: attrs deduplicated, caller fills cells.
struct BakeBuilder {
    int fixtures = 0, frames = 0;
    double fps = 30;
    std::vector<AttributeId> attrs;
    std::vector<double> cells;
    BakeBuilder(int fx, int fr, double f, std::vector<AttributeId> a)
        : fixtures(fx), frames(fr), fps(f) {
        for (auto id : a)
            if (std::find(attrs.begin(), attrs.end(), id) == attrs.end())
                attrs.push_back(id);
        cells.assign(std::size_t(frames) * fixtures * attrs.size(), kNaN);
    }
    int col(AttributeId a) const {
        for (int i = 0; i < int(attrs.size()); ++i)
            if (attrs[i] == a) return i;
        return -1;
    }
    void set(int frame, int fixture, int c, double v) {
        cells[(std::size_t(frame) * fixtures + fixture) * attrs.size() + c] = v;
    }
    fx9::BakedShow9 finish() {
        return fx9::makeBake(fixtures, attrs, fps, std::move(cells));
    }
};
Palette13 paletteOr(const Palette13& p, const char* factory) {
    if (!p.empty()) return p;
    Palette13 out;
    (void)fx13::paletteByName(factory, out);
    return out;
}
void writeRgb(BakeBuilder& b, int frame, int fixture, const Palette13& pal,
              double t, double scale) {
    auto rgb = fx13::samplePalette(pal, t);
    b.set(frame, fixture, b.col(attr::Red), clamp01(rgb[0] * scale));
    b.set(frame, fixture, b.col(attr::Green), clamp01(rgb[1] * scale));
    b.set(frame, fixture, b.col(attr::Blue), clamp01(rgb[2] * scale));
}
// ---- text helpers (fx13 conventions)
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
bool parseBool(const std::string& s, bool& out) {
    if (s == "1" || s == "true") { out = true; return true; }
    if (s == "0" || s == "false") { out = false; return true; }
    return false;
}
bool parseVec3(const std::string& s, Vec3& out) {
    auto p1 = s.find(','), p2 = s.rfind(',');
    if (p1 == std::string::npos || p2 == p1) return false;
    return parseDouble(s.substr(0, p1), out.x) &&
           parseDouble(s.substr(p1 + 1, p2 - p1 - 1), out.y) &&
           parseDouble(s.substr(p2 + 1), out.z);
}
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string vec3Text(Vec3 v) { return num(v.x) + "," + num(v.y) + "," + num(v.z); }
std::string paletteText(const Palette13& p) {
    std::string s;
    for (std::size_t i = 0; i < p.size(); ++i) {
        if (i) s += ";";
        s += num(p[i].at) + ":" + num(p[i].r) + "," + num(p[i].g) + "," + num(p[i].b);
    }
    return s;
}
bool paletteFromText(const std::string& s, Palette13& out) {
    out.clear();
    if (s.empty()) return true;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        auto semi = s.find(';', pos);
        std::string stop = s.substr(pos, semi == std::string::npos
                                             ? std::string::npos : semi - pos);
        auto colon = stop.find(':');
        if (colon == std::string::npos) return false;
        fx13::PaletteStop13 st;
        Vec3 rgb;
        if (!parseDouble(stop.substr(0, colon), st.at) ||
            !parseVec3(stop.substr(colon + 1), rgb)) return false;
        st.r = rgb.x; st.g = rgb.y; st.b = rgb.z;
        out.push_back(st);
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }
    return true;
}
// Iterate key=value lines; handler returns "" or an error message.
template <typename F>
bool parseKv(std::string_view text, std::string_view header, F&& handler,
             std::string* error) {
    std::size_t pos = 0;
    bool sawHeader = false;
    while (pos <= text.size()) {
        auto nl = text.find('\n', pos);
        std::string line = trim(text.substr(
            pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos));
        pos = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        if (line.empty()) continue;
        if (!sawHeader) {
            if (line != header) {
                if (error) *error = "expected header " + std::string(header);
                return false;
            }
            sawHeader = true;
            continue;
        }
        auto eq = line.find('=');
        if (eq == std::string::npos) {
            if (error) *error = "bad line: " + line;
            return false;
        }
        std::string problem = handler(trim(std::string_view(line).substr(0, eq)),
                                      trim(std::string_view(line).substr(eq + 1)));
        if (!problem.empty()) {
            if (error) *error = problem;
            return false;
        }
    }
    if (!sawHeader) {
        if (error) *error = "empty input";
        return false;
    }
    return true;
}
} // namespace

// ------------------------------------------------------------- orientation
Mat3 mountMatrix(const Mount14& m) noexcept {
    double cy = std::cos(deg2rad(m.yawDeg)), sy = std::sin(deg2rad(m.yawDeg));
    double cp = std::cos(deg2rad(m.pitchDeg)), sp = std::sin(deg2rad(m.pitchDeg));
    double cr = std::cos(deg2rad(m.rollDeg)), sr = std::sin(deg2rad(m.rollDeg));
    Mat3 ry{{{cy, 0, sy}, {0, 1, 0}, {-sy, 0, cy}}};
    Mat3 rx{{{1, 0, 0}, {0, cp, -sp}, {0, sp, cp}}};
    Mat3 rz{{{cr, -sr, 0}, {sr, cr, 0}, {0, 0, 1}}};
    return multiplyMat(multiplyMat(ry, rx), rz);
}
Mat3 transpose14(const Mat3& a) noexcept {
    Mat3 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r.m[i][j] = a.m[j][i];
    return r;
}
Vec3 applyMat(const Mat3& a, Vec3 v) noexcept {
    return {a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z,
            a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z,
            a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z};
}
Mat3 multiplyMat(const Mat3& a, const Mat3& b) noexcept {
    Mat3 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] +
                        a.m[i][2] * b.m[2][j];
    return r;
}
double determinant14(const Mat3& a) noexcept {
    return a.m[0][0] * (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]) -
           a.m[0][1] * (a.m[1][0] * a.m[2][2] - a.m[1][2] * a.m[2][0]) +
           a.m[0][2] * (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]);
}
OrientedLayout14 orientLayout(const Layout13& layout, const Mount14& mount) {
    OrientedLayout14 out;
    out.reserve(layout.size());
    for (const auto& f : layout) out.push_back({f, mount});
    return out;
}
fx13::Aim13 aimOriented(const OrientedFixture14& f, Vec3 target) noexcept {
    Mat3 inv = transpose14(mountMatrix(f.mount));  // rotation: inv = T
    Vec3 local = applyMat(inv, target - f.base.pos);
    fx13::FixturePos13 lf = f.base;
    lf.pos = {0, 0, 0};
    fx13::Aim13 aim = fx13::aimAt(lf, local);
    aim.distance = fx13::distance13(f.base.pos, target);
    return aim;
}
Vec3 beamDirection14(const OrientedFixture14& f, double pan01,
                     double tilt01) noexcept {
    double heading = f.base.panHomeDeg + (clamp01(pan01) - 0.5) * f.base.panRangeDeg;
    double elev = (clamp01(tilt01) - 0.5) * f.base.tiltRangeDeg;
    double ch = std::cos(deg2rad(elev));
    Vec3 local{std::sin(deg2rad(heading)) * ch, std::sin(deg2rad(elev)),
               std::cos(deg2rad(heading)) * ch};
    return fx13::normalize13(applyMat(mountMatrix(f.mount), local));
}
double beamSeparationDeg(const OrientedFixture14& a, double panA, double tiltA,
                         const OrientedFixture14& b, double panB,
                         double tiltB) noexcept {
    double d = std::clamp(dot(beamDirection14(a, panA, tiltA),
                              beamDirection14(b, panB, tiltB)), -1.0, 1.0);
    return rad2deg(std::acos(d));
}

// --------------------------------------------------------------------- SDF
std::string_view sdfKindName(SdfKind14 k) noexcept {
    switch (k) {
        case SdfKind14::Sphere: return "sphere";
        case SdfKind14::Box: return "box";
        case SdfKind14::Capsule: return "capsule";
        case SdfKind14::Torus: return "torus";
        case SdfKind14::Plane: return "plane";
    }
    return "sphere";
}
bool sdfKindFromName(std::string_view n, SdfKind14& out) noexcept {
    for (auto k : {SdfKind14::Sphere, SdfKind14::Box, SdfKind14::Capsule,
                   SdfKind14::Torus, SdfKind14::Plane})
        if (n == sdfKindName(k)) { out = k; return true; }
    return false;
}
std::string_view sdfOpName(SdfOp14 o) noexcept {
    switch (o) {
        case SdfOp14::Union: return "union";
        case SdfOp14::Intersect: return "intersect";
        case SdfOp14::Subtract: return "subtract";
        case SdfOp14::SmoothUnion: return "smooth-union";
    }
    return "union";
}
bool sdfOpFromName(std::string_view n, SdfOp14& out) noexcept {
    for (auto o : {SdfOp14::Union, SdfOp14::Intersect, SdfOp14::Subtract,
                   SdfOp14::SmoothUnion})
        if (n == sdfOpName(o)) { out = o; return true; }
    return false;
}
std::string_view sdfLookName(SdfLook14 l) noexcept {
    switch (l) {
        case SdfLook14::Solid: return "solid";
        case SdfLook14::Shell: return "shell";
        case SdfLook14::Glow: return "glow";
    }
    return "shell";
}
bool sdfLookFromName(std::string_view n, SdfLook14& out) noexcept {
    for (auto l : {SdfLook14::Solid, SdfLook14::Shell, SdfLook14::Glow})
        if (n == sdfLookName(l)) { out = l; return true; }
    return false;
}
double sdfDistance(const SdfShape14& s, Vec3 p) noexcept {
    if (!finite3(p)) return kInf;
    switch (s.kind) {
        case SdfKind14::Sphere:
            return fx13::distance13(p, s.centre) - std::abs(s.radius);
        case SdfKind14::Box: {
            Vec3 q{std::abs(p.x - s.centre.x) - std::abs(s.halfExtents.x),
                   std::abs(p.y - s.centre.y) - std::abs(s.halfExtents.y),
                   std::abs(p.z - s.centre.z) - std::abs(s.halfExtents.z)};
            Vec3 outside{std::max(q.x, 0.0), std::max(q.y, 0.0), std::max(q.z, 0.0)};
            return fx13::length13(outside) +
                   std::min(std::max(q.x, std::max(q.y, q.z)), 0.0);
        }
        case SdfKind14::Capsule: {
            Vec3 pa = p - s.centre, ba = s.end - s.centre;
            double h = dot(ba, ba) > 1e-12
                           ? std::clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0)
                           : 0.0;
            return fx13::length13(pa - ba * h) - std::abs(s.radius);
        }
        case SdfKind14::Torus: {
            Vec3 q = p - s.centre;
            double ring = std::hypot(q.x, q.z) - std::abs(s.ringRadius);
            return std::hypot(ring, q.y) - std::abs(s.radius);
        }
        case SdfKind14::Plane: {
            Vec3 n = fx13::normalize13(s.normal);
            if (fx13::length13(n) < 0.5) n = {0, 1, 0};
            return dot(p - s.centre, n);
        }
    }
    return kInf;
}
double sdfCombine(double a, double b, SdfOp14 op, double smoothK) noexcept {
    switch (op) {
        case SdfOp14::Union: return std::min(a, b);
        case SdfOp14::Intersect: return std::max(a, b);
        case SdfOp14::Subtract: return std::max(a, -b);
        case SdfOp14::SmoothUnion: {
            if (!(smoothK > 0) || !finite(a) || !finite(b)) return std::min(a, b);
            double h = clamp01(0.5 + 0.5 * (b - a) / smoothK);
            return b * (1 - h) + a * h - smoothK * h * (1 - h);
        }
    }
    return std::min(a, b);
}
namespace {
void validateShape(const SdfShape14& s, const char* tag,
                   std::vector<Issue>& v) {
    if (!finite3(s.centre) || !finite3(s.end) || !finite3(s.halfExtents) ||
        !finite3(s.normal) || !finite(s.radius) || !finite(s.ringRadius))
        err(v, (std::string(tag) + ": non-finite geometry").c_str());
    if (s.kind != SdfKind14::Box && s.kind != SdfKind14::Plane && s.radius <= 0)
        err(v, (std::string(tag) + ": radius must be > 0").c_str());
    if (s.kind == SdfKind14::Torus && s.ringRadius <= 0)
        err(v, (std::string(tag) + ": ringRadius must be > 0").c_str());
    if (s.kind == SdfKind14::Box &&
        (s.halfExtents.x <= 0 || s.halfExtents.y <= 0 || s.halfExtents.z <= 0))
        err(v, (std::string(tag) + ": halfExtents must be > 0").c_str());
    if (s.kind == SdfKind14::Plane && fx13::length13(s.normal) < 1e-9)
        err(v, (std::string(tag) + ": plane normal is zero").c_str());
}
SdfShape14 shiftedShape(SdfShape14 s, Vec3 offset, Vec3 orbitCentre,
                        double orbitDeg) {
    if (orbitDeg != 0.0) {
        s.centre = orbitCentre + rotateY(s.centre - orbitCentre, orbitDeg);
        s.end = orbitCentre + rotateY(s.end - orbitCentre, orbitDeg);
        s.normal = rotateY(s.normal, orbitDeg);
        // Box half-extents are axis-aligned by design: orbiting a box
        // moves its centre but does not rotate it (documented in README).
    }
    s.centre = s.centre + offset;
    s.end = s.end + offset;
    return s;
}
} // namespace
std::vector<Issue> validateSdfConfig(const SdfConfig14& cfg) {
    std::vector<Issue> v;
    validateShape(cfg.a, "a", v);
    if (cfg.useB) validateShape(cfg.b, "b", v);
    if (!finite(cfg.softnessM) || cfg.softnessM <= 0) err(v, "softnessM must be > 0");
    if (!finite(cfg.smoothK) || cfg.smoothK < 0) err(v, "smoothK must be >= 0");
    if (!finite3(cfg.velocity) || !finite3(cfg.orbitCentre) ||
        !finite(cfg.orbitDegPerSec))
        err(v, "non-finite motion");
    return v;
}
double sdfConfigDistance(const SdfConfig14& cfg, Vec3 p, double t) noexcept {
    Vec3 offset = cfg.velocity * t;
    double orbit = cfg.orbitDegPerSec * t;
    double da = sdfDistance(shiftedShape(cfg.a, offset, cfg.orbitCentre, orbit), p);
    if (!cfg.useB) return da;
    double db = sdfDistance(shiftedShape(cfg.b, offset, cfg.orbitCentre, orbit), p);
    return sdfCombine(da, db, cfg.op, cfg.smoothK);
}
double sdfSample(const SdfConfig14& cfg, Vec3 p, double t) noexcept {
    double d = sdfConfigDistance(cfg, p, t);
    if (!finite(d)) return 0;
    double soft = std::max(cfg.softnessM, 1e-6);
    switch (cfg.look) {
        case SdfLook14::Solid: return clamp01(0.5 - d / soft);
        case SdfLook14::Shell: return clamp01(1.0 - std::abs(d) / soft);
        case SdfLook14::Glow: return clamp01(std::exp(-std::max(d, 0.0) / soft));
    }
    return 0;
}
BakeResult14 renderSdfBake(const Layout13& layout, int frames, double fps,
                           const SdfConfig14& cfg) {
    BakeResult14 r;
    r.issues = validateSdfConfig(cfg);
    if (layout.empty()) err(r.issues, "empty layout");
    framesOk(frames, fps, r.issues);
    for (auto& i : r.issues) if (i.error) return r;
    std::vector<AttributeId> attrs{cfg.attribute};
    if (cfg.colorize) { attrs.push_back(attr::Red); attrs.push_back(attr::Green); attrs.push_back(attr::Blue); }
    BakeBuilder b(int(layout.size()), frames, fps, attrs);
    Palette13 pal = paletteOr(cfg.palette, "Neon");
    int col = b.col(cfg.attribute);
    double soft = std::max(cfg.softnessM, 1e-6);
    for (int f = 0; f < frames; ++f) {
        double t = f / fps;
        // Shift shapes once per frame, not once per fixture.
        Vec3 offset = cfg.velocity * t;
        double orbit = cfg.orbitDegPerSec * t;
        SdfShape14 a = shiftedShape(cfg.a, offset, cfg.orbitCentre, orbit);
        SdfShape14 bb = shiftedShape(cfg.b, offset, cfg.orbitCentre, orbit);
        for (int i = 0; i < int(layout.size()); ++i) {
            double d = sdfDistance(a, layout[i].pos);
            if (cfg.useB)
                d = sdfCombine(d, sdfDistance(bb, layout[i].pos), cfg.op,
                               cfg.smoothK);
            double v = 0;
            if (finite(d)) {
                switch (cfg.look) {
                    case SdfLook14::Solid: v = clamp01(0.5 - d / soft); break;
                    case SdfLook14::Shell: v = clamp01(1.0 - std::abs(d) / soft); break;
                    case SdfLook14::Glow: v = clamp01(std::exp(-std::max(d, 0.0) / soft)); break;
                }
            }
            b.set(f, i, col, v);
            if (cfg.colorize)
                writeRgb(b, f, i, pal, clamp01(0.5 + d / (4 * soft)), v);
        }
    }
    r.baked = b.finish();
    r.ok = true;
    return r;
}
std::vector<std::pair<std::string, SdfConfig14>> factorySdfPresets() {
    std::vector<std::pair<std::string, SdfConfig14>> out;
    SdfConfig14 c;
    c.a = {SdfKind14::Sphere, {0, 4, 0}, {}, {}, {}, 2.2, 0};
    c.look = SdfLook14::Shell; c.softnessM = 0.7; c.orbitCentre = {0, 4, 0};
    c.orbitDegPerSec = 12; c.a.centre = {3, 4, 0}; c.colorize = true;
    out.emplace_back("Orbiting Orb", c);
    c = {}; c.a.kind = SdfKind14::Torus; c.a.centre = {0, 4, 0};
    c.a.ringRadius = 3.5; c.a.radius = 0.8; c.look = SdfLook14::Glow;
    c.softnessM = 1.0; c.colorize = true;
    out.emplace_back("Halo Ring", c);
    c = {}; c.a.kind = SdfKind14::Box; c.a.centre = {0, 3, 0};
    c.a.halfExtents = {4, 2, 1}; c.useB = true; c.op = SdfOp14::Subtract;
    c.b.kind = SdfKind14::Sphere; c.b.centre = {0, 3, 0}; c.b.radius = 1.6;
    c.look = SdfLook14::Solid; c.softnessM = 0.5; c.velocity = {0.4, 0, 0};
    out.emplace_back("Carved Monolith", c);
    c = {}; c.a.kind = SdfKind14::Capsule; c.a.centre = {-4, 2, 0};
    c.a.end = {-4, 7, 0}; c.a.radius = 0.9; c.useB = true;
    c.op = SdfOp14::SmoothUnion; c.smoothK = 1.2;
    c.b.kind = SdfKind14::Sphere; c.b.centre = {3, 4.5, 0}; c.b.radius = 1.8;
    c.look = SdfLook14::Glow; c.softnessM = 0.9; c.colorize = true;
    out.emplace_back("Metaball Merge", c);
    c = {}; c.a.kind = SdfKind14::Plane; c.a.centre = {0, 0, 0};
    c.a.normal = {0, 1, 0}; c.look = SdfLook14::Shell; c.softnessM = 1.2;
    c.velocity = {0, 0.55, 0};
    out.emplace_back("Rising Horizon", c);
    c = {}; c.a.kind = SdfKind14::Sphere; c.a.centre = {-2.5, 4, 0};
    c.a.radius = 2.4; c.useB = true; c.op = SdfOp14::Intersect;
    c.b.kind = SdfKind14::Sphere; c.b.centre = {2.5, 4, 0}; c.b.radius = 2.4;
    c.look = SdfLook14::Solid; c.softnessM = 0.6; c.colorize = true;
    out.emplace_back("Venn Lens", c);
    return out;
}
bool sdfPresetByName(std::string_view name, SdfConfig14& out) {
    for (auto& [n, c] : factorySdfPresets())
        if (n == name) { out = c; return true; }
    return false;
}

// ----------------------------------------------------------------- voronoi
std::vector<Issue> validateVoronoiConfig(const VoronoiConfig14& cfg) {
    std::vector<Issue> v;
    if (cfg.sites < 1 || cfg.sites > 512) err(v, "sites out of range 1..512");
    if (!finite3(cfg.boundsMin) || !finite3(cfg.boundsMax) ||
        cfg.boundsMax.x < cfg.boundsMin.x || cfg.boundsMax.y < cfg.boundsMin.y ||
        cfg.boundsMax.z < cfg.boundsMin.z)
        err(v, "bounds invalid");
    if (!finite(cfg.driftM) || cfg.driftM < 0) err(v, "driftM must be >= 0");
    if (!finite(cfg.driftHz) || cfg.driftHz < 0) err(v, "driftHz must be >= 0");
    if (!finite(cfg.edgeWidthM) || cfg.edgeWidthM <= 0) err(v, "edgeWidthM must be > 0");
    return v;
}
std::vector<Vec3> voronoiSites(const VoronoiConfig14& cfg, double t) {
    std::vector<Vec3> out;
    if (cfg.sites <= 0) return out;
    out.reserve(cfg.sites);
    std::uint64_t s = cfg.seed * 0x9e3779b97f4a7c15ull + 0x1234567ull;
    for (int i = 0; i < cfg.sites; ++i) {
        Vec3 base{cfg.boundsMin.x + rand01(s) * (cfg.boundsMax.x - cfg.boundsMin.x),
                  cfg.boundsMin.y + rand01(s) * (cfg.boundsMax.y - cfg.boundsMin.y),
                  cfg.boundsMin.z + rand01(s) * (cfg.boundsMax.z - cfg.boundsMin.z)};
        double ph[3] = {rand01(s) * 2 * kPi, rand01(s) * 2 * kPi, rand01(s) * 2 * kPi};
        double w = 2 * kPi * cfg.driftHz;
        base.x += cfg.driftM * std::sin(w * t + ph[0]);
        base.y += cfg.driftM * 0.6 * std::sin(w * 0.83 * t + ph[1]);
        base.z += cfg.driftM * std::cos(w * 1.13 * t + ph[2]);
        out.push_back(base);
    }
    return out;
}
VoronoiSample14 voronoiSample(const VoronoiConfig14& cfg,
                              std::span<const Vec3> sites, Vec3 p) noexcept {
    VoronoiSample14 r;
    r.f1 = r.f2 = kInf;
    for (int i = 0; i < int(sites.size()); ++i) {
        double d = fx13::distance13(p, sites[i]);
        if (d < r.f1) { r.f2 = r.f1; r.f1 = d; r.cell = i; }
        else if (d < r.f2) { r.f2 = d; }
    }
    if (r.cell < 0) { r.f1 = r.f2 = 0; return r; }
    if (!finite(r.f2)) r.f2 = r.f1 + cfg.edgeWidthM;  // single site: no edge
    r.edge = clamp01(1.0 - (r.f2 - r.f1) / std::max(cfg.edgeWidthM, 1e-6));
    r.value = cfg.edgesOnly ? r.edge : clamp01(0.35 + 0.65 * r.edge);
    return r;
}
BakeResult14 renderVoronoiBake(const Layout13& layout, int frames, double fps,
                               const VoronoiConfig14& cfg) {
    BakeResult14 r;
    r.issues = validateVoronoiConfig(cfg);
    if (layout.empty()) err(r.issues, "empty layout");
    framesOk(frames, fps, r.issues);
    for (auto& i : r.issues) if (i.error) return r;
    std::vector<AttributeId> attrs{cfg.attribute};
    if (cfg.colorize) { attrs.push_back(attr::Red); attrs.push_back(attr::Green); attrs.push_back(attr::Blue); }
    BakeBuilder b(int(layout.size()), frames, fps, attrs);
    Palette13 pal = paletteOr(cfg.palette, "Ultraviolet");
    int col = b.col(cfg.attribute);
    for (int f = 0; f < frames; ++f) {
        auto sites = voronoiSites(cfg, f / fps);
        for (int i = 0; i < int(layout.size()); ++i) {
            auto s = voronoiSample(cfg, sites, layout[i].pos);
            b.set(f, i, col, s.value);
            if (cfg.colorize) {
                double t = cfg.sites > 1 ? double(s.cell) / (cfg.sites - 1) : 0.5;
                writeRgb(b, f, i, pal, t, s.value);
            }
        }
    }
    r.baked = b.finish();
    r.ok = true;
    return r;
}
std::vector<std::pair<std::string, VoronoiConfig14>> factoryVoronoiPresets() {
    std::vector<std::pair<std::string, VoronoiConfig14>> out;
    VoronoiConfig14 c;
    out.emplace_back("Stained Glass", c);
    c = {}; c.sites = 28; c.edgeWidthM = 0.22; c.edgesOnly = true; c.driftHz = 0.09;
    out.emplace_back("Cracked Ice", c);
    c = {}; c.sites = 6; c.driftM = 1.6; c.driftHz = 0.03; c.edgeWidthM = 0.6;
    out.emplace_back("Slow Continents", c);
    c = {}; c.sites = 48; c.driftM = 0.35; c.driftHz = 0.16; c.edgeWidthM = 0.16;
    c.edgesOnly = true;
    out.emplace_back("Neon Web", c);
    return out;
}
bool voronoiPresetByName(std::string_view name, VoronoiConfig14& out) {
    for (auto& [n, c] : factoryVoronoiPresets())
        if (n == name) { out = c; return true; }
    return false;
}

// --------------------------------------------------------------- rig graph
int Graph14::edgeCount() const noexcept {
    long long n = 0;
    for (auto& a : adjacency) n += (long long)a.size();
    return int(n / 2);
}
bool Graph14::connected() const {
    if (nodes <= 1) return nodes == 1;
    auto d = graphDistances(*this, 0);
    for (double x : d) if (!finite(x)) return false;
    return true;
}
namespace {
Graph14 graphFromEdges(int nodes, std::vector<std::pair<int, int>>& edges,
                       const Layout13& layout) {
    Graph14 g;
    g.nodes = nodes;
    g.adjacency.assign(nodes, {});
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    for (auto [a, b] : edges) {
        double w = fx13::distance13(layout[a].pos, layout[b].pos);
        g.adjacency[a].push_back({b, w});
        g.adjacency[b].push_back({a, w});
    }
    for (auto& a : g.adjacency) std::sort(a.begin(), a.end());
    return g;
}
} // namespace
Graph14 knnGraph(const Layout13& layout, int k) {
    int n = int(layout.size());
    if (n == 0 || n > kMaxGraphNodes) return {};
    k = std::clamp(k, 0, n - 1);
    std::vector<std::pair<int, int>> edges;
    std::vector<std::pair<double, int>> d;
    for (int i = 0; i < n; ++i) {
        d.clear();
        for (int j = 0; j < n; ++j)
            if (j != i) d.push_back({fx13::distance13(layout[i].pos, layout[j].pos), j});
        std::partial_sort(d.begin(), d.begin() + k, d.end());
        for (int t = 0; t < k; ++t)
            edges.push_back({std::min(i, d[t].second), std::max(i, d[t].second)});
    }
    return graphFromEdges(n, edges, layout);
}
Graph14 radiusGraph(const Layout13& layout, double radiusM) {
    int n = int(layout.size());
    if (n == 0 || n > kMaxGraphNodes) return {};
    std::vector<std::pair<int, int>> edges;
    if (radiusM > 0)
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
                if (fx13::distance13(layout[i].pos, layout[j].pos) <= radiusM)
                    edges.push_back({i, j});
    return graphFromEdges(n, edges, layout);
}
std::vector<double> graphDistances(const Graph14& g, int source) {
    std::vector<double> dist(g.nodes, kInf);
    if (source < 0 || source >= g.nodes) return dist;
    using Node = std::pair<double, int>;
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;
    dist[source] = 0;
    pq.push({0, source});
    while (!pq.empty()) {
        auto [d, u] = pq.top(); pq.pop();
        if (d > dist[u]) continue;
        for (auto [v, w] : g.adjacency[u])
            if (d + w < dist[v]) { dist[v] = d + w; pq.push({dist[v], v}); }
    }
    return dist;
}
Path14 shortestPath(const Graph14& g, int source, int target) {
    Path14 r;
    if (source < 0 || source >= g.nodes || target < 0 || target >= g.nodes)
        return r;
    std::vector<double> dist(g.nodes, kInf);
    std::vector<int> prev(g.nodes, -1);
    using Node = std::pair<double, int>;
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;
    dist[source] = 0;
    pq.push({0, source});
    while (!pq.empty()) {
        auto [d, u] = pq.top(); pq.pop();
        if (d > dist[u]) continue;
        if (u == target) break;
        for (auto [v, w] : g.adjacency[u])
            if (d + w < dist[v] - 1e-12) {
                dist[v] = d + w; prev[v] = u; pq.push({dist[v], v});
            }
    }
    if (!finite(dist[target])) return r;
    r.reachable = true;
    r.distance = dist[target];
    for (int u = target; u != -1; u = prev[u]) r.nodes.push_back(u);
    std::reverse(r.nodes.begin(), r.nodes.end());
    return r;
}
Mst14 minimumSpanningTree(const Graph14& g, int root) {
    Mst14 r;
    if (g.nodes <= 0) return r;
    std::vector<char> inTree(g.nodes, 0);
    using Edge = std::tuple<double, int, int>;  // weight, parent, child
    for (int start = 0; start < g.nodes; ++start) {
        int seed = start == 0 ? std::clamp(root, 0, g.nodes - 1) : start;
        if (inTree[seed]) continue;
        ++r.components;
        std::priority_queue<Edge, std::vector<Edge>, std::greater<Edge>> pq;
        pq.push({0.0, -1, seed});
        while (!pq.empty()) {
            auto [w, parent, u] = pq.top(); pq.pop();
            if (inTree[u]) continue;
            inTree[u] = 1;
            if (parent >= 0) {
                r.edges.push_back({parent, u});
                r.totalWeight += w;
            }
            for (auto [v, ew] : g.adjacency[u])
                if (!inTree[v]) pq.push({ew, u, v});
        }
    }
    return r;
}
std::vector<int> mstChaseOrder(const Graph14& g, int root) {
    std::vector<int> order;
    if (g.nodes <= 0) return order;
    auto mst = minimumSpanningTree(g, root);
    std::vector<std::vector<int>> children(g.nodes);
    std::vector<char> hasParent(g.nodes, 0);
    for (auto [p, c] : mst.edges) { children[p].push_back(c); hasParent[c] = 1; }
    // Iterative DFS from each component root (root first when valid).
    std::vector<int> roots;
    if (root >= 0 && root < g.nodes && !hasParent[root]) roots.push_back(root);
    for (int i = 0; i < g.nodes; ++i)
        if (!hasParent[i] && i != root) roots.push_back(i);
    std::vector<char> seen(g.nodes, 0);
    for (int r0 : roots) {
        std::vector<int> stack{r0};
        while (!stack.empty()) {
            int u = stack.back(); stack.pop_back();
            if (seen[u]) continue;
            seen[u] = 1;
            order.push_back(u);
            for (int i = int(children[u].size()) - 1; i >= 0; --i)
                stack.push_back(children[u][i]);
        }
    }
    return order;
}
std::vector<double> diffuseGraph(const Graph14& g,
                                 std::span<const double> initial,
                                 double rate, int steps) {
    std::vector<double> cur(g.nodes, 0.0), next(g.nodes, 0.0);
    for (int i = 0; i < g.nodes && i < int(initial.size()); ++i)
        cur[i] = finite(initial[i]) ? initial[i] : 0.0;
    int maxDeg = 1;
    for (auto& a : g.adjacency) maxDeg = std::max(maxDeg, int(a.size()));
    // Symmetric edge flux: heat flows down the gradient across each
    // link, so total heat is conserved exactly and the stationary
    // state is uniform (the mean), not degree-weighted.
    double r = std::clamp(rate, 0.0, 1.0) / maxDeg;
    for (int s = 0; s < steps; ++s) {
        next = cur;
        for (int u = 0; u < g.nodes; ++u)
            for (auto [v, w] : g.adjacency[u]) {
                (void)w;
                if (v <= u) continue;  // each undirected edge once
                double flux = r * (cur[u] - cur[v]);
                next[u] -= flux;
                next[v] += flux;
            }
        cur.swap(next);
    }
    return cur;
}
namespace {
BakeResult14 graphBakeCommon(const Layout13& layout, int frames, double fps,
                             const Graph14& g) {
    BakeResult14 r;
    if (layout.empty()) err(r.issues, "empty layout");
    if (g.nodes != int(layout.size())) err(r.issues, "graph/layout size mismatch");
    framesOk(frames, fps, r.issues);
    return r;
}
bool anyError(const std::vector<Issue>& v) {
    for (auto& i : v) if (i.error) return true;
    return false;
}
} // namespace
BakeResult14 renderDiffusionBake(const Layout13& layout, int frames, double fps,
                                 const Graph14& g, std::span<const int> seeds,
                                 double rate, AttributeId attribute) {
    BakeResult14 r = graphBakeCommon(layout, frames, fps, g);
    if (!(rate > 0 && rate <= 1)) err(r.issues, "rate must be in (0,1]");
    if (anyError(r.issues)) return r;
    std::vector<double> cur(g.nodes, 0.0);
    for (int s : seeds) if (s >= 0 && s < g.nodes) cur[s] = 1.0;
    BakeBuilder b(g.nodes, frames, fps, {attribute});
    for (int f = 0; f < frames; ++f) {
        for (int i = 0; i < g.nodes; ++i) b.set(f, i, 0, clamp01(cur[i]));
        cur = diffuseGraph(g, cur, rate, 1);
    }
    r.baked = b.finish(); r.ok = true;
    return r;
}
BakeResult14 renderGraphWaveBake(const Layout13& layout, int frames, double fps,
                                 const Graph14& g, int source, double speedMps,
                                 double widthM, AttributeId attribute) {
    BakeResult14 r = graphBakeCommon(layout, frames, fps, g);
    if (source < 0 || source >= g.nodes) err(r.issues, "source out of range");
    if (!(speedMps > 0)) err(r.issues, "speedMps must be > 0");
    if (!(widthM > 0)) err(r.issues, "widthM must be > 0");
    if (anyError(r.issues)) return r;
    auto dist = graphDistances(g, source);
    BakeBuilder b(g.nodes, frames, fps, {attribute});
    for (int f = 0; f < frames; ++f) {
        double front = speedMps * f / fps;
        for (int i = 0; i < g.nodes; ++i) {
            double v = finite(dist[i])
                           ? clamp01(1.0 - std::abs(dist[i] - front) / widthM)
                           : 0.0;
            b.set(f, i, 0, v);
        }
    }
    r.baked = b.finish(); r.ok = true;
    return r;
}
BakeResult14 renderMstChaseBake(int fixtureCount, int frames, double fps,
                                const Graph14& g, double stepsPerSec, int tail,
                                AttributeId attribute) {
    BakeResult14 r;
    if (fixtureCount <= 0 || g.nodes != fixtureCount)
        err(r.issues, "graph/fixtureCount mismatch");
    if (!(stepsPerSec > 0)) err(r.issues, "stepsPerSec must be > 0");
    framesOk(frames, fps, r.issues);
    if (anyError(r.issues)) return r;
    auto order = mstChaseOrder(g, 0);
    BakeBuilder b(fixtureCount, frames, fps, {attribute});
    int n = int(order.size());
    for (int f = 0; f < frames; ++f) {
        double head = std::fmod(stepsPerSec * f / fps, double(std::max(n, 1)));
        for (int pos = 0; pos < n; ++pos) {
            double behind = head - pos;
            if (behind < 0) behind += n;
            double v = tail > 0 ? clamp01(1.0 - behind / (tail + 1.0))
                                : (behind < 1.0 ? 1.0 : 0.0);
            b.set(f, order[pos], 0, v);
        }
    }
    r.baked = b.finish(); r.ok = true;
    return r;
}

// -------------------------------------------------------------- assignment
namespace {
Assignment14 assignCommon(std::span<const double> cost, int fixtures, int targets,
                          bool optimal) {
    Assignment14 r;
    if (fixtures <= 0 || targets <= 0) { err(r.issues, "empty assignment"); return r; }
    if (fixtures > kMaxAssign || targets > kMaxAssign) {
        err(r.issues, "assignment side over cap"); return r;
    }
    if (int(cost.size()) != fixtures * targets) {
        err(r.issues, "cost size mismatch"); return r;
    }
    for (double c : cost)
        if (!finite(c) || c < 0) { err(r.issues, "cost must be finite >= 0"); return r; }
    r.targetOf.assign(fixtures, -1);
    auto at = [&](int i, int j) { return cost[std::size_t(i) * targets + j]; };
    if (!optimal) {
        std::vector<std::tuple<double, int, int>> pairs;
        for (int i = 0; i < fixtures; ++i)
            for (int j = 0; j < targets; ++j) pairs.push_back({at(i, j), i, j});
        std::sort(pairs.begin(), pairs.end());
        std::vector<char> usedT(targets, 0);
        for (auto [c, i, j] : pairs) {
            if (r.targetOf[i] >= 0 || usedT[j]) continue;
            r.targetOf[i] = j; usedT[j] = 1;
            r.totalCost += c; ++r.assigned;
        }
        r.ok = true;
        return r;
    }
    // Hungarian on the padded square (dummy rows/cols cost 0; real pairs
    // in the optimal perfect matching of the padded problem are exactly
    // the optimal partial assignment — dummies absorb the surplus side).
    int n = std::max(fixtures, targets);
    auto costSq = [&](int i, int j) {
        return (i < fixtures && j < targets) ? at(i, j) : 0.0;
    };
    // O(n^3) potentials algorithm (1-indexed), min cost.
    std::vector<double> u(n + 1, 0), v(n + 1, 0);
    std::vector<int> p(n + 1, 0), way(n + 1, 0);  // p[j] = row matched to col j
    for (int i = 1; i <= n; ++i) {
        p[0] = i;
        int j0 = 0;
        std::vector<double> minv(n + 1, kInf);
        std::vector<char> used(n + 1, 0);
        do {
            used[j0] = 1;
            int i0 = p[j0], j1 = -1;
            double delta = kInf;
            for (int j = 1; j <= n; ++j) if (!used[j]) {
                double cur = costSq(i0 - 1, j - 1) - u[i0] - v[j];
                if (cur < minv[j]) { minv[j] = cur; way[j] = j0; }
                if (minv[j] < delta) { delta = minv[j]; j1 = j; }
            }
            for (int j = 0; j <= n; ++j) {
                if (used[j]) { u[p[j]] += delta; v[j] -= delta; }
                else minv[j] -= delta;
            }
            j0 = j1;
        } while (p[j0] != 0);
        do {
            int j1 = way[j0];
            p[j0] = p[j1];
            j0 = j1;
        } while (j0 != 0);
    }
    for (int j = 1; j <= n; ++j) {
        int i = p[j] - 1, jj = j - 1;
        if (i >= 0 && i < fixtures && jj < targets) {
            r.targetOf[i] = jj;
            r.totalCost += at(i, jj);
            ++r.assigned;
        }
    }
    r.ok = true;
    return r;
}
} // namespace
Assignment14 hungarianAssign(std::span<const double> cost, int fixtures,
                             int targets) {
    return assignCommon(cost, fixtures, targets, true);
}
Assignment14 greedyAssign(std::span<const double> cost, int fixtures, int targets) {
    return assignCommon(cost, fixtures, targets, false);
}
std::vector<double> aimCostMatrix(
    const OrientedLayout14& fixtures,
    std::span<const std::pair<double, double>> currentPanTilt,
    std::span<const Vec3> targets) {
    std::vector<double> cost(fixtures.size() * targets.size(), 0.0);
    for (int i = 0; i < int(fixtures.size()); ++i) {
        auto cur = i < int(currentPanTilt.size())
                       ? currentPanTilt[i]
                       : std::pair<double, double>{0.5, 0.5};
        for (int j = 0; j < int(targets.size()); ++j) {
            auto aim = aimOriented(fixtures[i], targets[j]);
            double dp = aim.pan - cur.first, dt = aim.tilt - cur.second;
            double c = std::hypot(dp, dt);
            if (aim.clamped) c += 2.0;  // unreachable target: heavy penalty
            cost[std::size_t(i) * targets.size() + j] = c;
        }
    }
    return cost;
}
BakeResult14 renderAssignedAimBake(const OrientedLayout14& fixtures, int frames,
                                   double fps,
                                   std::span<const Vec3> targetsPerFrame,
                                   int targetCount,
                                   const AssignedAimConfig14& cfg) {
    BakeResult14 r;
    if (fixtures.empty()) err(r.issues, "empty fixtures");
    if (targetCount <= 0) err(r.issues, "no targets");
    if (int(targetsPerFrame.size()) < frames * targetCount)
        err(r.issues, "targetsPerFrame too small");
    if (!(cfg.reassignSec > 0)) err(r.issues, "reassignSec must be > 0");
    if (!finite(cfg.hysteresis) || cfg.hysteresis < 0)
        err(r.issues, "hysteresis must be >= 0");
    framesOk(frames, fps, r.issues);
    if (anyError(r.issues)) return r;
    int nf = int(fixtures.size());
    BakeBuilder b(nf, frames, fps, {attr::Dimmer, attr::Pan, attr::Tilt});
    std::vector<std::pair<double, double>> current(nf, {0.5, 0.5});
    std::vector<int> pairing(nf, -1);
    int reassignEvery = std::max(1, int(std::lround(cfg.reassignSec * fps)));
    for (int f = 0; f < frames; ++f) {
        std::span<const Vec3> targets =
            targetsPerFrame.subspan(std::size_t(f) * targetCount, targetCount);
        if (f % reassignEvery == 0) {
            auto cost = aimCostMatrix(fixtures, current, targets);
            auto fresh = hungarianAssign(cost, nf, targetCount);
            bool haveOld = std::any_of(pairing.begin(), pairing.end(),
                                       [](int t) { return t >= 0; });
            if (!haveOld || !fresh.ok) {
                if (fresh.ok) pairing = fresh.targetOf;
            } else {
                double oldCost = 0;
                std::vector<char> seen(targetCount, 0);
                bool valid = true;
                for (int i = 0; i < nf; ++i) {
                    int t = pairing[i];
                    if (t < 0) continue;
                    if (t >= targetCount || seen[t]) { valid = false; break; }
                    seen[t] = 1;
                    oldCost += cost[std::size_t(i) * targetCount + t];
                }
                // Switch only when the optimum beats keeping the pairing
                // by more than the hysteresis margin (anti-swap).
                if (!valid || fresh.totalCost < oldCost - cfg.hysteresis)
                    pairing = fresh.targetOf;
            }
        }
        for (int i = 0; i < nf; ++i) {
            int t = pairing[i];
            if (t < 0 || t >= targetCount) {
                b.set(f, i, 0, 0.0);
                b.set(f, i, 1, current[i].first);
                b.set(f, i, 2, current[i].second);
                continue;
            }
            auto aim = aimOriented(fixtures[i], targets[t]);
            current[i] = {aim.pan, aim.tilt};
            double dim = cfg.dimmerByDistance
                             ? clamp01(fx13::inverseSquareGain(
                                   aim.distance, cfg.referenceDistance))
                             : 1.0;
            b.set(f, i, 0, dim);
            b.set(f, i, 1, aim.pan);
            b.set(f, i, 2, aim.tilt);
        }
    }
    r.baked = b.finish(); r.ok = true;
    return r;
}

// ------------------------------------------------------------------- paths
std::vector<Issue> validatePathConfig(const PathConfig14& cfg) {
    std::vector<Issue> v;
    if (int(cfg.points.size()) < (cfg.closed ? 3 : 2))
        err(v, cfg.closed ? "closed path needs >= 3 points"
                          : "path needs >= 2 points");
    for (auto& p : cfg.points)
        if (!finite3(p)) { err(v, "non-finite control point"); break; }
    return v;
}
namespace {
// Catmull-Rom segment i (p1->p2) at local t.
Vec3 catmull(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, double t) noexcept {
    double t2 = t * t, t3 = t2 * t;
    auto axis = [&](double a, double b, double c, double d) {
        return 0.5 * (2 * b + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 +
                      (-a + 3 * b - 3 * c + d) * t3);
    };
    return {axis(p0.x, p1.x, p2.x, p3.x), axis(p0.y, p1.y, p2.y, p3.y),
            axis(p0.z, p1.z, p2.z, p3.z)};
}
struct PathTable {
    std::vector<Vec3> samples;    // dense polyline
    std::vector<double> cum;      // cumulative length at each sample
    double length = 0;
};
PathTable buildPathTable(const PathConfig14& cfg) {
    PathTable t;
    int n = int(cfg.points.size());
    if (n < 2) return t;
    int segs = cfg.closed ? n : n - 1;
    const int kPer = 32;
    auto pt = [&](int i) {
        if (cfg.closed) return cfg.points[((i % n) + n) % n];
        return cfg.points[std::clamp(i, 0, n - 1)];
    };
    for (int s = 0; s < segs; ++s)
        for (int k = 0; k < kPer; ++k)
            t.samples.push_back(catmull(pt(s - 1), pt(s), pt(s + 1), pt(s + 2),
                                        double(k) / kPer));
    t.samples.push_back(cfg.closed ? cfg.points[0] : cfg.points.back());
    t.cum.assign(t.samples.size(), 0.0);
    for (std::size_t i = 1; i < t.samples.size(); ++i)
        t.cum[i] = t.cum[i - 1] +
                   fx13::distance13(t.samples[i - 1], t.samples[i]);
    t.length = t.cum.back();
    return t;
}
Vec3 tablePointAt(const PathTable& t, double dist) {
    if (t.samples.empty()) return {};
    if (t.length <= 0) return t.samples.front();
    dist = std::clamp(dist, 0.0, t.length);
    auto it = std::upper_bound(t.cum.begin(), t.cum.end(), dist);
    std::size_t i = it == t.cum.begin() ? 0 : std::size_t(it - t.cum.begin() - 1);
    if (i + 1 >= t.samples.size()) return t.samples.back();
    double seg = t.cum[i + 1] - t.cum[i];
    double u = seg > 0 ? (dist - t.cum[i]) / seg : 0.0;
    return t.samples[i] + (t.samples[i + 1] - t.samples[i]) * u;
}
} // namespace
double pathLength(const PathConfig14& cfg) {
    if (anyError(validatePathConfig(cfg))) return 0;
    return buildPathTable(cfg).length;
}
Vec3 pathPointAt(const PathConfig14& cfg, double u) {
    if (anyError(validatePathConfig(cfg)) || !finite(u)) return {};
    auto t = buildPathTable(cfg);
    double frac = cfg.closed ? u - std::floor(u) : clamp01(u);
    return tablePointAt(t, frac * t.length);
}
Vec3 pathTangentAt(const PathConfig14& cfg, double u) {
    if (anyError(validatePathConfig(cfg)) || !finite(u)) return {};
    auto t = buildPathTable(cfg);
    if (t.length <= 0) return {};
    double frac = cfg.closed ? u - std::floor(u) : clamp01(u);
    double d = frac * t.length;
    double eps = std::min(0.01, t.length * 0.01);
    Vec3 a = tablePointAt(t, cfg.closed && d - eps < 0 ? d - eps + t.length
                                                       : std::max(d - eps, 0.0));
    Vec3 b = tablePointAt(t, cfg.closed && d + eps > t.length
                                 ? d + eps - t.length
                                 : std::min(d + eps, t.length));
    return fx13::normalize13(b - a);
}
BakeResult14 renderPathAimBake(const OrientedLayout14& fixtures, int frames,
                               double fps, const PathConfig14& cfg,
                               double speedMps, double referenceDistance) {
    BakeResult14 r;
    r.issues = validatePathConfig(cfg);
    if (fixtures.empty()) err(r.issues, "empty fixtures");
    if (!finite(speedMps)) err(r.issues, "speedMps must be finite");
    framesOk(frames, fps, r.issues);
    if (anyError(r.issues)) return r;
    auto table = buildPathTable(cfg);
    BakeBuilder b(int(fixtures.size()), frames, fps,
                  {attr::Dimmer, attr::Pan, attr::Tilt});
    for (int f = 0; f < frames; ++f) {
        double travelled = speedMps * f / fps;
        double dist;
        if (table.length <= 0) dist = 0;
        else if (cfg.closed) {
            dist = std::fmod(travelled, table.length);
            if (dist < 0) dist += table.length;
        } else {
            double cycle = 2 * table.length;
            double m = std::fmod(std::abs(travelled), cycle);
            dist = m <= table.length ? m : cycle - m;  // ping-pong
        }
        Vec3 target = tablePointAt(table, dist);
        for (int i = 0; i < int(fixtures.size()); ++i) {
            auto aim = aimOriented(fixtures[i], target);
            b.set(f, i, 0,
                  clamp01(fx13::inverseSquareGain(aim.distance,
                                                  referenceDistance)));
            b.set(f, i, 1, aim.pan);
            b.set(f, i, 2, aim.tilt);
        }
    }
    r.baked = b.finish(); r.ok = true;
    return r;
}

// -------------------------------------------------------------- constraints
bool insideKeepOut(const KeepOut14& z, Vec3 p) noexcept {
    if (z.isBox) {
        return std::abs(p.x - z.centre.x) < std::abs(z.halfExtents.x) + z.marginM &&
               std::abs(p.y - z.centre.y) < std::abs(z.halfExtents.y) + z.marginM &&
               std::abs(p.z - z.centre.z) < std::abs(z.halfExtents.z) + z.marginM;
    }
    return fx13::distance13(p, z.centre) < std::abs(z.radius) + z.marginM;
}
Vec3 projectOutOfKeepOut(std::span<const KeepOut14> zones, Vec3 p) noexcept {
    if (!finite3(p)) return p;
    auto projectOne = [](const KeepOut14& z, Vec3 q) {
        if (z.isBox) {
            double hx = std::abs(z.halfExtents.x) + z.marginM;
            double hy = std::abs(z.halfExtents.y) + z.marginM;
            double hz = std::abs(z.halfExtents.z) + z.marginM;
            double dx = hx - std::abs(q.x - z.centre.x);
            double dy = hy - std::abs(q.y - z.centre.y);
            double dz = hz - std::abs(q.z - z.centre.z);
            if (dx <= dy && dx <= dz)
                q.x = z.centre.x + (q.x >= z.centre.x ? hx : -hx);
            else if (dy <= dz)
                q.y = z.centre.y + (q.y >= z.centre.y ? hy : -hy);
            else
                q.z = z.centre.z + (q.z >= z.centre.z ? hz : -hz);
            return q;
        }
        double r = std::abs(z.radius) + z.marginM;
        Vec3 d = q - z.centre;
        double len = fx13::length13(d);
        return len > 1e-12 ? z.centre + d * (r / len)
                           : Vec3{z.centre.x, z.centre.y + r, z.centre.z};
    };
    for (int iter = 0; iter < 64; ++iter) {
        int violated = 0;
        Vec3 grad{};
        double worst = 0;
        for (const auto& z : zones) {
            if (!insideKeepOut(z, p)) continue;
            ++violated;
            Vec3 exit = projectOne(z, p);
            Vec3 push = exit - p;
            grad = grad + push;
            worst = std::max(worst, fx13::length13(push));
        }
        if (violated == 0) return p;
        if (violated == 1) {  // exact shortest exit
            for (const auto& z : zones)
                if (insideKeepOut(z, p)) { p = projectOne(z, p); break; }
            continue;
        }
        // Overlapping zones: follow the summed exit gradient. At a
        // saddle (pushes cancel, e.g. between two spheres) step
        // perpendicular so the iteration escapes instead of oscillating.
        double gl = fx13::length13(grad);
        if (gl < 0.25 * worst) {
            Vec3 perp = std::abs(grad.y) < 0.9 * std::max(gl, 1e-12)
                            ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
            p = p + perp * (0.5 * worst) + grad * 0.5;
        } else {
            p = p + grad * (worst / gl);
        }
    }
    return p;
}
double enforceBeamSeparation(const OrientedLayout14& fixtures,
                             std::span<std::pair<double, double>> panTilt,
                             double minDeg, int iterations) {
    int n = int(std::min(fixtures.size(), panTilt.size()));
    auto worst = [&] {
        double w = 180.0;
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
                w = std::min(w, beamSeparationDeg(fixtures[i], panTilt[i].first,
                                                  panTilt[i].second, fixtures[j],
                                                  panTilt[j].first,
                                                  panTilt[j].second));
        return n < 2 ? 180.0 : w;
    };
    if (!(minDeg > 0) || n < 2) return worst();
    for (int it = 0; it < iterations; ++it) {
        bool any = false;
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j) {
                double sep = beamSeparationDeg(fixtures[i], panTilt[i].first,
                                               panTilt[i].second, fixtures[j],
                                               panTilt[j].first,
                                               panTilt[j].second);
                if (sep >= minDeg) continue;
                any = true;
                // Push apart in pan/tilt space along their difference;
                // coincident aims get a deterministic split direction.
                double dp = panTilt[j].first - panTilt[i].first;
                double dt = panTilt[j].second - panTilt[i].second;
                double len = std::hypot(dp, dt);
                if (len < 1e-9) {
                    double ang = (i * 7 + j * 13) * 0.7;
                    dp = std::cos(ang); dt = std::sin(ang); len = 1;
                }
                // Normalised step sized from the angular deficit and the
                // fixtures' mean travel (deg per unit), half each.
                double travel = 0.25 * (fixtures[i].base.panRangeDeg +
                                        fixtures[i].base.tiltRangeDeg +
                                        fixtures[j].base.panRangeDeg +
                                        fixtures[j].base.tiltRangeDeg);
                double step = travel > 0 ? (minDeg - sep) / travel * 0.5 : 0.01;
                step = std::clamp(step, 1e-4, 0.1);
                double ux = dp / len, uy = dt / len;
                panTilt[i].first = clamp01(panTilt[i].first - ux * step);
                panTilt[i].second = clamp01(panTilt[i].second - uy * step);
                panTilt[j].first = clamp01(panTilt[j].first + ux * step);
                panTilt[j].second = clamp01(panTilt[j].second + uy * step);
            }
        if (!any) break;
    }
    return worst();
}
std::vector<Issue> validateLimiterConfig(const LimiterConfig14& cfg) {
    std::vector<Issue> v;
    if (!finite(cfg.maxVelocity) || cfg.maxVelocity <= 0)
        err(v, "maxVelocity must be > 0");
    if (!finite(cfg.maxAcceleration) || cfg.maxAcceleration <= 0)
        err(v, "maxAcceleration must be > 0");
    return v;
}
void LimiterBank14::reset(double value) noexcept {
    std::fill(pos_.begin(), pos_.end(), value);
    std::fill(vel_.begin(), vel_.end(), 0.0);
}
void LimiterBank14::setState(int i, double pos, double vel) noexcept {
    if (i < 0 || i >= size()) return;
    pos_[i] = pos;
    vel_[i] = vel;
}
void LimiterBank14::step(std::span<const double> targets, double dtSec,
                         std::span<double> out) noexcept {
    int n = size();
    if (!(dtSec > 0) || !finite(dtSec)) {
        for (int i = 0; i < n && i < int(out.size()); ++i) out[i] = pos_[i];
        return;
    }
    double vmax = cfg_.maxVelocity, amax = cfg_.maxAcceleration;
    for (int i = 0; i < n; ++i) {
        double target = i < int(targets.size()) ? targets[i] : kNaN;
        if (!finite(target)) {  // hold: bleed velocity, keep position
            vel_[i] *= std::max(0.0, 1.0 - 4.0 * dtSec);
            if (i < int(out.size())) out[i] = pos_[i];
            continue;
        }
        // Sub-step so braking distance is honoured at frame dt.
        int sub = std::clamp(int(std::ceil(dtSec / 0.004)), 1, 64);
        double h = dtSec / sub;
        for (int s = 0; s < sub; ++s) {
            double err = target - pos_[i];
            if (err == 0.0) {  // on target: brake in place, never drift past
                double dv0 = std::clamp(-vel_[i], -amax * h, amax * h);
                vel_[i] += dv0;
                continue;
            }
            // Fastest speed that can still stop on target: v^2 = 2 a d.
            double vAllow = std::sqrt(2.0 * amax * std::abs(err));
            double vDes = std::clamp(std::copysign(std::min(vmax, vAllow), err),
                                     -vmax, vmax);
            if (std::abs(err) < 1e-12) vDes = 0;
            double dv = std::clamp(vDes - vel_[i], -amax * h, amax * h);
            vel_[i] += dv;
            double move = vel_[i] * h;
            if (std::abs(move) >= std::abs(err) &&
                ((move > 0) == (err > 0))) {
                pos_[i] = target;  // arrive exactly, never overshoot
                if (std::abs(vel_[i]) <= amax * h * 2) vel_[i] = 0;
            } else {
                pos_[i] += move;
            }
        }
        if (i < int(out.size())) out[i] = pos_[i];
    }
}
LimiterResult14 cookLimiter(int count, const LimiterConfig14& cfg,
                            double initial) {
    LimiterResult14 r;
    r.issues = validateLimiterConfig(cfg);
    if (count <= 0 || count > 65536) err(r.issues, "count out of range");
    if (anyError(r.issues)) return r;
    r.bank.cfg_ = cfg;
    r.bank.pos_.assign(count, initial);
    r.bank.vel_.assign(count, 0.0);
    r.ok = true;
    return r;
}
fx9::BakedShow9 limitBake(const fx9::BakedShow9& baked, AttributeId attribute,
                          const LimiterConfig14& cfg) {
    int col = baked.attrColumn(attribute);
    if (col < 0 || baked.fixtureCount <= 0 || baked.frameCount <= 0 ||
        anyError(validateLimiterConfig(cfg)))
        return baked;
    auto cooked = cookLimiter(baked.fixtureCount, cfg, 0.0);
    if (!cooked.ok) return baked;
    LimiterBank14& bank = cooked.bank;
    std::vector<char> primed(baked.fixtureCount, 0);
    std::vector<double> frames = baked.frames;
    std::size_t stride = baked.attributes.size();
    double dt = baked.fps > 0 ? 1.0 / baked.fps : 1.0 / 30.0;
    std::vector<double> targets(baked.fixtureCount), out(baked.fixtureCount);
    for (int f = 0; f < baked.frameCount; ++f) {
        for (int i = 0; i < baked.fixtureCount; ++i) {
            double v = baked.at(f, i, col);
            targets[i] = v;
            if (!primed[i] && finite(v)) {
                bank.setState(i, v, 0.0);
                primed[i] = 1;
            }
        }
        if (f > 0) bank.step(targets, dt, out);
        else out.assign(bank.positions().begin(), bank.positions().end());
        for (int i = 0; i < baked.fixtureCount; ++i) {
            double v = baked.at(f, i, col);
            frames[(std::size_t(f) * baked.fixtureCount + i) * stride + col] =
                finite(v) ? out[i] : kNaN;
        }
    }
    return fx9::makeBake(baked.fixtureCount, baked.attributes, baked.fps,
                         std::move(frames));
}
std::pair<double, double> bakeMotionPeaks(const fx9::BakedShow9& baked,
                                          AttributeId attribute) noexcept {
    int col = baked.attrColumn(attribute);
    if (col < 0 || baked.fps <= 0 || baked.frameCount < 2) return {0, 0};
    double peakV = 0, peakA = 0;
    for (int i = 0; i < baked.fixtureCount; ++i) {
        double prevV = kNaN;
        for (int f = 1; f < baked.frameCount; ++f) {
            double a = baked.at(f - 1, i, col), b = baked.at(f, i, col);
            if (!finite(a) || !finite(b)) { prevV = kNaN; continue; }
            double v = (b - a) * baked.fps;
            peakV = std::max(peakV, std::abs(v));
            if (finite(prevV))
                peakA = std::max(peakA, std::abs(v - prevV) * baked.fps);
            prevV = v;
        }
    }
    return {peakV, peakA};
}

// -------------------------------------------------------------------- cloth
std::string_view clothPinName(ClothPin14 p) noexcept {
    switch (p) {
        case ClothPin14::TopEdge: return "top-edge";
        case ClothPin14::Corners: return "corners";
        case ClothPin14::LeftEdge: return "left-edge";
        case ClothPin14::None: return "none";
    }
    return "top-edge";
}
bool clothPinFromName(std::string_view n, ClothPin14& out) noexcept {
    for (auto p : {ClothPin14::TopEdge, ClothPin14::Corners,
                   ClothPin14::LeftEdge, ClothPin14::None})
        if (n == clothPinName(p)) { out = p; return true; }
    return false;
}
std::vector<Issue> validateClothConfig(const ClothConfig14& cfg) {
    std::vector<Issue> v;
    if (cfg.cols < 2 || cfg.cols > kMaxClothSide ||
        cfg.rows < 2 || cfg.rows > kMaxClothSide)
        err(v, "cloth grid out of range");
    if (!finite(cfg.widthM) || cfg.widthM <= 0) err(v, "widthM must be > 0");
    if (!finite(cfg.heightM) || cfg.heightM <= 0) err(v, "heightM must be > 0");
    if (!finite3(cfg.origin) || !finite3(cfg.gravity) || !finite3(cfg.wind))
        err(v, "non-finite cloth vectors");
    if (!finite(cfg.damping) || cfg.damping < 0 || cfg.damping > 1)
        err(v, "damping must be in [0,1]");
    if (cfg.iterations < 1 || cfg.iterations > 64)
        err(v, "iterations out of range");
    if (!finite(cfg.gustHz) || cfg.gustHz < 0) err(v, "gustHz must be >= 0");
    return v;
}
void Cloth14::reset() noexcept {
    if (pos_.empty()) return;
    std::uint64_t s = cfg_.seed * 2654435761ull + 97;
    double phase = rand01(s) * 2 * kPi;
    for (int row = 0; row < cfg_.rows; ++row)
        for (int col = 0; col < cfg_.cols; ++col) {
            double u = double(col) / (cfg_.cols - 1);
            double v = double(row) / (cfg_.rows - 1);
            Vec3 p{cfg_.origin.x + (u - 0.5) * cfg_.widthM,
                   cfg_.origin.y - v * cfg_.heightM,
                   cfg_.origin.z + 0.05 * std::sin(phase + u * 6.0) *
                                       std::sin(v * kPi)};
            pos_[std::size_t(row) * cfg_.cols + col] = p;
            prev_[std::size_t(row) * cfg_.cols + col] = p;
        }
    time_ = 0;
}
Vec3 Cloth14::at(int col, int row) const noexcept {
    if (pos_.empty()) return {};
    col = std::clamp(col, 0, cfg_.cols - 1);
    row = std::clamp(row, 0, cfg_.rows - 1);
    return pos_[std::size_t(row) * cfg_.cols + col];
}
double Cloth14::maxStretch() const noexcept {
    double worst = 0;
    auto check = [&](Vec3 a, Vec3 b, double rest) {
        if (rest > 0)
            worst = std::max(worst, std::abs(fx13::distance13(a, b) / rest - 1));
    };
    for (int row = 0; row < cfg_.rows; ++row)
        for (int col = 0; col < cfg_.cols; ++col) {
            if (col + 1 < cfg_.cols) check(at(col, row), at(col + 1, row), restX_);
            if (row + 1 < cfg_.rows) check(at(col, row), at(col, row + 1), restY_);
        }
    return worst;
}
void Cloth14::step(double dtSec) noexcept {
    if (pos_.empty() || !(dtSec > 0) || !finite(dtSec)) return;
    // Sub-step large dt for stability; no allocation anywhere below.
    int sub = std::clamp(int(std::ceil(dtSec / 0.008)), 1, 32);
    double h = dtSec / sub;
    for (int s = 0; s < sub; ++s) {
        time_ += h;
        double gust = cfg_.gustHz > 0
                          ? 1.0 + 0.7 * std::sin(2 * kPi * cfg_.gustHz * time_)
                          : 1.0;
        Vec3 accel = cfg_.gravity + cfg_.wind * gust;
        double keep = 1.0 - cfg_.damping;
        for (std::size_t i = 0; i < pos_.size(); ++i) {
            if (pinned_[i]) { prev_[i] = pos_[i]; continue; }
            Vec3 vel = (pos_[i] - prev_[i]) * keep;
            prev_[i] = pos_[i];
            pos_[i] = pos_[i] + vel + accel * (h * h);
        }
        for (int it = 0; it < cfg_.iterations; ++it) {
            auto satisfy = [&](int a, int b, double rest) {
                Vec3 d = pos_[b] - pos_[a];
                double len = fx13::length13(d);
                if (len < 1e-12) return;
                double diff = (len - rest) / len;
                bool pa = pinned_[a], pb = pinned_[b];
                if (pa && pb) return;
                if (pa) pos_[b] = pos_[b] - d * diff;
                else if (pb) pos_[a] = pos_[a] + d * diff;
                else {
                    pos_[a] = pos_[a] + d * (0.5 * diff);
                    pos_[b] = pos_[b] - d * (0.5 * diff);
                }
            };
            for (int row = 0; row < cfg_.rows; ++row)
                for (int col = 0; col < cfg_.cols; ++col) {
                    int i = row * cfg_.cols + col;
                    if (col + 1 < cfg_.cols) satisfy(i, i + 1, restX_);
                    if (row + 1 < cfg_.rows) satisfy(i, i + cfg_.cols, restY_);
                }
        }
    }
}
Vec3 Cloth14::sample(double u, double v) const noexcept {
    if (pos_.empty()) return {};
    double x = clamp01(u) * (cfg_.cols - 1);
    double y = clamp01(v) * (cfg_.rows - 1);
    int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    int x1 = std::min(x0 + 1, cfg_.cols - 1), y1 = std::min(y0 + 1, cfg_.rows - 1);
    double fx = x - x0, fy = y - y0;
    Vec3 top = at(x0, y0) * (1 - fx) + at(x1, y0) * fx;
    Vec3 bot = at(x0, y1) * (1 - fx) + at(x1, y1) * fx;
    return top * (1 - fy) + bot * fy;
}
ClothResult14 cookCloth(const ClothConfig14& cfg) {
    ClothResult14 r;
    r.issues = validateClothConfig(cfg);
    if (anyError(r.issues)) return r;
    r.cloth.cfg_ = cfg;
    r.cloth.pos_.assign(std::size_t(cfg.cols) * cfg.rows, {});
    r.cloth.prev_.assign(std::size_t(cfg.cols) * cfg.rows, {});
    r.cloth.pinned_.assign(std::size_t(cfg.cols) * cfg.rows, 0);
    r.cloth.restX_ = cfg.widthM / (cfg.cols - 1);
    r.cloth.restY_ = cfg.heightM / (cfg.rows - 1);
    for (int row = 0; row < cfg.rows; ++row)
        for (int col = 0; col < cfg.cols; ++col) {
            bool pin = false;
            switch (cfg.pin) {
                case ClothPin14::TopEdge: pin = row == 0; break;
                case ClothPin14::Corners:
                    pin = (row == 0 && (col == 0 || col == cfg.cols - 1)); break;
                case ClothPin14::LeftEdge: pin = col == 0; break;
                case ClothPin14::None: pin = false; break;
            }
            r.cloth.pinned_[std::size_t(row) * cfg.cols + col] = pin ? 1 : 0;
        }
    r.cloth.reset();
    r.ok = true;
    return r;
}
BakeResult14 renderClothBake(const Layout13& layout, int frames, double fps,
                             const ClothConfig14& cfg, double gain,
                             const Palette13* palette) {
    BakeResult14 r;
    r.issues = validateClothConfig(cfg);
    if (layout.empty()) err(r.issues, "empty layout");
    if (!finite(gain)) err(r.issues, "gain must be finite");
    framesOk(frames, fps, r.issues);
    if (anyError(r.issues)) return r;
    auto cooked = cookCloth(cfg);
    if (!cooked.ok) { r.issues = cooked.issues; return r; }
    Cloth14 cloth = std::move(cooked.cloth);
    std::vector<AttributeId> attrs{attr::Dimmer};
    if (palette) { attrs.push_back(attr::Red); attrs.push_back(attr::Green); attrs.push_back(attr::Blue); }
    BakeBuilder b(int(layout.size()), frames, fps, attrs);
    double dt = 1.0 / fps;
    for (int f = 0; f < frames; ++f) {
        if (f > 0) cloth.step(dt);
        for (int i = 0; i < int(layout.size()); ++i) {
            double u = (layout[i].pos.x - (cfg.origin.x - cfg.widthM / 2)) / cfg.widthM;
            double v = (cfg.origin.y - layout[i].pos.y) / cfg.heightM;
            double value = 0;
            if (u >= 0 && u <= 1 && v >= 0 && v <= 1) {
                Vec3 p = cloth.sample(u, v);
                value = clamp01(std::abs(p.z - cfg.origin.z) * gain);
            }
            b.set(f, i, 0, value);
            if (palette) writeRgb(b, f, i, *palette, value, value);
        }
    }
    r.baked = b.finish(); r.ok = true;
    return r;
}

// --------------------------------------------------------------- text / AI
namespace {
std::string shapeText(const char* tag, const SdfShape14& s) {
    std::string t = tag;
    return t + "Kind=" + std::string(sdfKindName(s.kind)) + "\n" + t +
           "Centre=" + vec3Text(s.centre) + "\n" + t + "End=" + vec3Text(s.end) +
           "\n" + t + "HalfExtents=" + vec3Text(s.halfExtents) + "\n" + t +
           "Normal=" + vec3Text(s.normal) + "\n" + t + "Radius=" + num(s.radius) +
           "\n" + t + "RingRadius=" + num(s.ringRadius) + "\n";
}
bool shapeKey(SdfShape14& s, const std::string& field, const std::string& val,
              std::string& problem) {
    if (field == "Kind") {
        if (!sdfKindFromName(val, s.kind)) problem = "bad shape kind: " + val;
    } else if (field == "Centre") { if (!parseVec3(val, s.centre)) problem = "bad centre"; }
    else if (field == "End") { if (!parseVec3(val, s.end)) problem = "bad end"; }
    else if (field == "HalfExtents") { if (!parseVec3(val, s.halfExtents)) problem = "bad halfExtents"; }
    else if (field == "Normal") { if (!parseVec3(val, s.normal)) problem = "bad normal"; }
    else if (field == "Radius") { if (!parseDouble(val, s.radius)) problem = "bad radius"; }
    else if (field == "RingRadius") { if (!parseDouble(val, s.ringRadius)) problem = "bad ringRadius"; }
    else problem = "unknown shape field: " + field;
    return problem.empty();
}
} // namespace
std::string sdfConfigToText(const SdfConfig14& cfg) {
    std::string s = "lumen-fx14-sdf v1\n";
    s += shapeText("a", cfg.a);
    s += shapeText("b", cfg.b);
    s += "useB=" + std::string(cfg.useB ? "1" : "0") + "\n";
    s += "op=" + std::string(sdfOpName(cfg.op)) + "\n";
    s += "smoothK=" + num(cfg.smoothK) + "\n";
    s += "look=" + std::string(sdfLookName(cfg.look)) + "\n";
    s += "softnessM=" + num(cfg.softnessM) + "\n";
    s += "velocity=" + vec3Text(cfg.velocity) + "\n";
    s += "orbitCentre=" + vec3Text(cfg.orbitCentre) + "\n";
    s += "orbitDegPerSec=" + num(cfg.orbitDegPerSec) + "\n";
    s += "attribute=" + std::to_string(cfg.attribute) + "\n";
    s += "colorize=" + std::string(cfg.colorize ? "1" : "0") + "\n";
    s += "palette=" + paletteText(cfg.palette) + "\n";
    return s;
}
bool sdfConfigFromText(std::string_view text, SdfConfig14& out,
                       std::string* error) {
    SdfConfig14 c;
    bool ok = parseKv(text, "lumen-fx14-sdf v1",
                      [&](const std::string& k, const std::string& val) {
        std::string problem;
        if (k.size() > 1 && (k[0] == 'a' || k[0] == 'b') &&
            std::isupper((unsigned char)k[1])) {
            shapeKey(k[0] == 'a' ? c.a : c.b, k.substr(1), val, problem);
            return problem;
        }
        if (k == "useB") { if (!parseBool(val, c.useB)) problem = "bad useB"; }
        else if (k == "op") { if (!sdfOpFromName(val, c.op)) problem = "bad op"; }
        else if (k == "smoothK") { if (!parseDouble(val, c.smoothK)) problem = "bad smoothK"; }
        else if (k == "look") { if (!sdfLookFromName(val, c.look)) problem = "bad look"; }
        else if (k == "softnessM") { if (!parseDouble(val, c.softnessM)) problem = "bad softnessM"; }
        else if (k == "velocity") { if (!parseVec3(val, c.velocity)) problem = "bad velocity"; }
        else if (k == "orbitCentre") { if (!parseVec3(val, c.orbitCentre)) problem = "bad orbitCentre"; }
        else if (k == "orbitDegPerSec") { if (!parseDouble(val, c.orbitDegPerSec)) problem = "bad orbitDegPerSec"; }
        else if (k == "attribute") {
            long long v; if (!parseLong(val, v) || v < 0 || v > 65535) problem = "bad attribute";
            else c.attribute = AttributeId(v);
        }
        else if (k == "colorize") { if (!parseBool(val, c.colorize)) problem = "bad colorize"; }
        else if (k == "palette") { if (!paletteFromText(val, c.palette)) problem = "bad palette"; }
        else problem = "unknown key: " + k;
        return problem;
    }, error);
    if (!ok) return false;
    auto issues = validateSdfConfig(c);
    if (anyError(issues)) {
        if (error) *error = issues.front().message;
        return false;
    }
    out = c;
    return true;
}
std::string clothConfigToText(const ClothConfig14& cfg) {
    std::string s = "lumen-fx14-cloth v1\n";
    s += "cols=" + std::to_string(cfg.cols) + "\n";
    s += "rows=" + std::to_string(cfg.rows) + "\n";
    s += "widthM=" + num(cfg.widthM) + "\n";
    s += "heightM=" + num(cfg.heightM) + "\n";
    s += "origin=" + vec3Text(cfg.origin) + "\n";
    s += "gravity=" + vec3Text(cfg.gravity) + "\n";
    s += "wind=" + vec3Text(cfg.wind) + "\n";
    s += "gustHz=" + num(cfg.gustHz) + "\n";
    s += "damping=" + num(cfg.damping) + "\n";
    s += "iterations=" + std::to_string(cfg.iterations) + "\n";
    s += "pin=" + std::string(clothPinName(cfg.pin)) + "\n";
    s += "seed=" + std::to_string(cfg.seed) + "\n";
    return s;
}
bool clothConfigFromText(std::string_view text, ClothConfig14& out,
                         std::string* error) {
    ClothConfig14 c;
    bool ok = parseKv(text, "lumen-fx14-cloth v1",
                      [&](const std::string& k, const std::string& val) {
        std::string problem;
        long long iv;
        if (k == "cols") { if (!parseLong(val, iv)) problem = "bad cols"; else c.cols = int(iv); }
        else if (k == "rows") { if (!parseLong(val, iv)) problem = "bad rows"; else c.rows = int(iv); }
        else if (k == "widthM") { if (!parseDouble(val, c.widthM)) problem = "bad widthM"; }
        else if (k == "heightM") { if (!parseDouble(val, c.heightM)) problem = "bad heightM"; }
        else if (k == "origin") { if (!parseVec3(val, c.origin)) problem = "bad origin"; }
        else if (k == "gravity") { if (!parseVec3(val, c.gravity)) problem = "bad gravity"; }
        else if (k == "wind") { if (!parseVec3(val, c.wind)) problem = "bad wind"; }
        else if (k == "gustHz") { if (!parseDouble(val, c.gustHz)) problem = "bad gustHz"; }
        else if (k == "damping") { if (!parseDouble(val, c.damping)) problem = "bad damping"; }
        else if (k == "iterations") { if (!parseLong(val, iv)) problem = "bad iterations"; else c.iterations = int(iv); }
        else if (k == "pin") { if (!clothPinFromName(val, c.pin)) problem = "bad pin"; }
        else if (k == "seed") {
            if (!parseLong(val, iv) || iv < 0) problem = "bad seed";
            else c.seed = std::uint64_t(iv);
        }
        else problem = "unknown key: " + k;
        return problem;
    }, error);
    if (!ok) return false;
    auto issues = validateClothConfig(c);
    if (anyError(issues)) {
        if (error) *error = issues.front().message;
        return false;
    }
    out = c;
    return true;
}
namespace {
double teachBias(const fx2::TeachLog* teach) {
    return teach ? teach->bias() : 0.0;
}
} // namespace
SdfSuggestion14 suggestSdf(std::string_view intent, double energy,
                           const fx2::TeachLog* teach) {
    SdfSuggestion14 s;
    energy = clamp01(finite(energy) ? energy : 0.5);
    std::string why = "default volumetric shell";
    double conf = 0.45;
    auto pick = [&](const char* name, const char* rationale, double c) {
        (void)sdfPresetByName(name, s.config);
        s.presetName = name;
        why = rationale;
        conf = c;
    };
    if (containsCi(intent, "halo") || containsCi(intent, "ring") ||
        containsCi(intent, "circle"))
        pick("Halo Ring", "ring/halo intent -> torus glow", 0.85);
    else if (containsCi(intent, "orb") || containsCi(intent, "planet") ||
             containsCi(intent, "orbit") || containsCi(intent, "sphere") ||
             containsCi(intent, "ball"))
        pick("Orbiting Orb", "orb/orbit intent -> orbiting sphere shell", 0.85);
    else if (containsCi(intent, "monolith") || containsCi(intent, "block") ||
             containsCi(intent, "carve") || containsCi(intent, "architecture"))
        pick("Carved Monolith", "architectural intent -> carved box", 0.8);
    else if (containsCi(intent, "merge") || containsCi(intent, "blob") ||
             containsCi(intent, "liquid") || containsCi(intent, "metaball"))
        pick("Metaball Merge", "liquid/merge intent -> smooth-union", 0.85);
    else if (containsCi(intent, "horizon") || containsCi(intent, "rise") ||
             containsCi(intent, "sweep") || containsCi(intent, "plane"))
        pick("Rising Horizon", "horizon intent -> rising plane shell", 0.8);
    else if (containsCi(intent, "lens") || containsCi(intent, "venn") ||
             containsCi(intent, "overlap"))
        pick("Venn Lens", "overlap intent -> intersected spheres", 0.8);
    else
        pick(energy > 0.66 ? "Metaball Merge" : "Orbiting Orb",
             "no shape keyword: energy picks the volume", 0.45);
    // Energy retunes motion/softness: calm = slow + soft, hot = fast + tight.
    s.config.orbitDegPerSec *= 0.4 + 1.6 * energy;
    s.config.velocity = s.config.velocity * (0.4 + 1.6 * energy);
    s.config.softnessM *= 1.3 - 0.6 * energy;
    s.confidence = clamp01(conf + teachBias(teach));
    s.rationale = why + fmt(" (energy %.2f retuned speed/softness)", energy);
    return s;
}
VoronoiSuggestion14 suggestVoronoi(std::string_view intent, double energy,
                                   const fx2::TeachLog* teach) {
    VoronoiSuggestion14 s;
    energy = clamp01(finite(energy) ? energy : 0.5);
    std::string why = "default stained-glass cells";
    double conf = 0.45;
    auto pick = [&](const char* name, const char* rationale, double c) {
        (void)voronoiPresetByName(name, s.config);
        s.presetName = name;
        why = rationale;
        conf = c;
    };
    if (containsCi(intent, "ice") || containsCi(intent, "crack") ||
        containsCi(intent, "frost"))
        pick("Cracked Ice", "ice/crack intent -> edge-only cells", 0.85);
    else if (containsCi(intent, "continent") || containsCi(intent, "slow") ||
             containsCi(intent, "drift") || containsCi(intent, "calm"))
        pick("Slow Continents", "calm intent -> few large drifting cells", 0.8);
    else if (containsCi(intent, "web") || containsCi(intent, "neon") ||
             containsCi(intent, "club") || containsCi(intent, "dense"))
        pick("Neon Web", "club/dense intent -> many thin edges", 0.85);
    else if (containsCi(intent, "glass") || containsCi(intent, "stained") ||
             containsCi(intent, "cell") || containsCi(intent, "voronoi"))
        pick("Stained Glass", "glass/cell intent -> filled cells", 0.85);
    else
        pick(energy > 0.66 ? "Neon Web" : "Stained Glass",
             "no cell keyword: energy picks density", 0.45);
    s.config.driftHz *= 0.4 + 1.6 * energy;
    s.confidence = clamp01(conf + teachBias(teach));
    s.rationale = why + fmt(" (energy %.2f retuned drift)", energy);
    return s;
}
std::string explainSdf(const SdfConfig14& cfg) {
    std::string s = std::string(sdfLookName(cfg.look)) + " " +
                    std::string(sdfKindName(cfg.a.kind));
    if (cfg.useB)
        s += " " + std::string(sdfOpName(cfg.op)) + " " +
             std::string(sdfKindName(cfg.b.kind));
    s += fmt(", softness %.2f m", cfg.softnessM);
    if (cfg.orbitDegPerSec != 0)
        s += fmt(", orbiting %.1f deg/s", cfg.orbitDegPerSec);
    if (fx13::length13(cfg.velocity) > 0)
        s += fmt(", drifting %.2f m/s", fx13::length13(cfg.velocity));
    if (cfg.colorize) s += ", colourised by distance";
    return s;
}
std::string explainVoronoi(const VoronoiConfig14& cfg) {
    return std::to_string(cfg.sites) + " drifting cells, " +
           (cfg.edgesOnly ? "edges only" : "filled cells with bright edges") +
           fmt2(", edge width %.2f m, drift %.2f Hz", cfg.edgeWidthM,
                cfg.driftHz);
}
std::string explainGraph(const Graph14& g) {
    if (g.nodes <= 0) return "empty graph";
    double meanDeg = g.nodes ? 2.0 * g.edgeCount() / g.nodes : 0;
    auto mst = minimumSpanningTree(g, 0);
    return std::to_string(g.nodes) + " fixtures, " +
           std::to_string(g.edgeCount()) + " neighbour links" +
           fmt(", mean degree %.1f", meanDeg) +
           (g.connected() ? ", connected" : ", DISCONNECTED") +
           fmt(", spanning tree %.1f m", mst.totalWeight) +
           (mst.components > 1
                ? " in " + std::to_string(mst.components) + " components"
                : "");
}
std::string explainCloth(const ClothConfig14& cfg) {
    return std::to_string(cfg.cols) + "x" + std::to_string(cfg.rows) +
           " verlet cloth" + fmt2(", %.1f x %.1f m", cfg.widthM, cfg.heightM) +
           ", pinned " + std::string(clothPinName(cfg.pin)) +
           fmt(", wind %.1f m/s^2", fx13::length13(cfg.wind));
}
std::string explainAssignment(const Assignment14& a, int fixtures, int targets) {
    if (!a.ok) return "assignment failed";
    return std::to_string(a.assigned) + " of " + std::to_string(fixtures) +
           " fixtures assigned to " + std::to_string(targets) + " targets" +
           fmt(", total travel %.3f", a.totalCost);
}

} // namespace lumen::fx14
