// LUMEN fx4 implementation. See include/lumen/fx4/fx4.hpp.
#include "lumen/fx4/fx4.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <set>
#include <sstream>

namespace lumen::fx4 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clampd(double v, double lo, double hi) noexcept {
    return std::isfinite(v) ? std::min(hi, std::max(lo, v)) : lo;
}
double clamp01(double v) noexcept { return clampd(v, 0.0, 1.0); }
double lerp(double a, double b, double t) noexcept { return a + (b - a) * t; }
std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
bool contains(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
std::uint64_t hash64(std::uint64_t x) noexcept {
    x ^= x >> 33; x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ULL;
    return x ^ (x >> 33);
}
double hash01(std::uint64_t x) noexcept {
    return static_cast<double>(hash64(x) >> 11) / 9007199254740992.0;
}
// Smooth deterministic value noise, `cells` cells per cycle, wrapping.
double valueNoise(double p, std::uint32_t seed, int cells) noexcept {
    const double g = fx2::wrapPhase(p) * cells;
    const auto i0 = static_cast<std::uint64_t>(std::floor(g));
    const double f = g - std::floor(g), s = f * f * (3 - 2 * f);
    const double a = hash01(seed * 2654435761ULL + i0);
    const double b = hash01(seed * 2654435761ULL + (i0 + 1) % static_cast<std::uint64_t>(cells));
    return a + (b - a) * s;
}
std::string enc(std::string_view s) { // percent-encode for text formats
    std::string r;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.') r += static_cast<char>(c);
        else { char buf[4]; std::snprintf(buf, sizeof buf, "%%%02X", c); r += buf; }
    }
    return r.empty() ? std::string("-") : r;
}
std::string dec(std::string_view s) {
    if (s == "-") return {};
    std::string r;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            r += static_cast<char>(std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16));
            i += 2;
        } else r += s[i];
    }
    return r;
}
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
bool parseDouble(std::string_view s, double& out) {
    try { std::size_t n = 0; out = std::stod(std::string(s), &n); return n == s.size(); }
    catch (...) { return false; }
}
bool parseInt(std::string_view s, long long& out) {
    try { std::size_t n = 0; out = std::stoll(std::string(s), &n); return n == s.size(); }
    catch (...) { return false; }
}
std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> r;
    std::size_t b = 0;
    while (b <= s.size()) {
        const std::size_t e = s.find(sep, b);
        r.emplace_back(s.substr(b, e == std::string_view::npos ? s.size() - b : e - b));
        if (e == std::string_view::npos) break;
        b = e + 1;
    }
    return r;
}
} // namespace

// ------------------------------------------------------------------- forms
std::string_view formName(FormKind k) noexcept {
    switch (k) {
    case FormKind::Circle: return "Circle";
    case FormKind::FigureEight: return "FigureEight";
    case FormKind::Lissajous: return "Lissajous";
    case FormKind::Triangle: return "Triangle";
    case FormKind::Square: return "Square";
    case FormKind::Diamond: return "Diamond";
    case FormKind::Polygon: return "Polygon";
    case FormKind::LineSweep: return "LineSweep";
    case FormKind::Diagonal: return "Diagonal";
    case FormKind::Spiral: return "Spiral";
    case FormKind::Bounce: return "Bounce";
    case FormKind::Arc: return "Arc";
    case FormKind::Star: return "Star";
    case FormKind::RandomWalk: return "RandomWalk";
    case FormKind::SineWave: return "SineWave";
    case FormKind::Chase: return "Chase";
    case FormKind::StrobePulse: return "StrobePulse";
    case FormKind::Twinkle: return "Twinkle";
    case FormKind::Bump: return "Bump";
    case FormKind::Rainbow: return "Rainbow";
    case FormKind::TwoColor: return "TwoColor";
    case FormKind::ColorChase: return "ColorChase";
    case FormKind::Custom: return "Custom";
    }
    return "Circle";
}
bool formFromName(std::string_view name, FormKind& out) noexcept {
    for (int i = 0; i <= static_cast<int>(FormKind::Custom); ++i) {
        const auto k = static_cast<FormKind>(i);
        if (lower(formName(k)) == lower(name)) { out = k; return true; }
    }
    return false;
}
bool isMovementForm(FormKind k) noexcept {
    return static_cast<int>(k) <= static_cast<int>(FormKind::RandomWalk) ||
           k == FormKind::Custom;
}
bool isColorForm(FormKind k) noexcept {
    return k == FormKind::Rainbow || k == FormKind::TwoColor || k == FormKind::ColorChase;
}

std::vector<Issue> validate(const FormParams& p, FormKind k) {
    std::vector<Issue> v;
    auto err = [&](const char* m) { v.push_back({true, m}); };
    auto warn = [&](const char* m) { v.push_back({false, m}); };
    if (!std::isfinite(p.centerX) || !std::isfinite(p.centerY)) err("form centre not finite");
    if (p.sizeX < 0 || p.sizeY < 0) err("form size negative");
    if (p.sizeX > 0.5 || p.sizeY > 0.5) warn("form size > 0.5 will clamp at attribute limits");
    if (p.centerX - p.sizeX < 0 || p.centerX + p.sizeX > 1 ||
        p.centerY - p.sizeY < 0 || p.centerY + p.sizeY > 1)
        warn("form extends beyond 0..1 attribute space (clamped)");
    if (p.direction != 1 && p.direction != -1) err("form direction must be +1 or -1");
    if (p.points < 3 || p.points > 720) err("form points out of range 3..720");
    if ((k == FormKind::Polygon || k == FormKind::Star) && (p.sides < 3 || p.sides > 24))
        err("polygon/star sides out of range 3..24");
    if (k == FormKind::Lissajous && (p.ratioY <= 0 || p.ratioY > 16))
        err("lissajous ratioY out of range (0,16]");
    if (p.width <= 0 || p.width > 1) err("form width out of range (0,1]");
    if (p.low > p.high) warn("form low > high (inverted range)");
    if (isMovementForm(k) && p.attributeX == p.attributeY)
        err("movement form needs two distinct attributes");
    return v;
}

namespace {
// Unit-space (-1..1) movement shape before centre/size/rotation.
std::pair<double, double> unitShape(FormKind k, const FormParams& p, double ph) noexcept {
    const double t = 2 * kPi * ph;
    switch (k) {
    case FormKind::Circle: return {std::sin(t), -std::cos(t)};
    case FormKind::FigureEight: return {std::sin(t), std::sin(2 * t) * 0.7};
    case FormKind::Lissajous:
        return {std::sin(t), std::sin(p.ratioY * t + 2 * kPi * p.phaseY)};
    case FormKind::Triangle: case FormKind::Square: case FormKind::Diamond:
    case FormKind::Polygon: case FormKind::Star: {
        const int sides = k == FormKind::Triangle ? 3 : k == FormKind::Square ? 4
                          : k == FormKind::Diamond ? 4 : std::max(3, p.sides);
        const int verts = k == FormKind::Star ? sides * 2 : sides;
        const double rot = k == FormKind::Diamond ? 0.0 : kPi / sides; // flat-ish top
        const double g = ph * verts;
        const int i0 = static_cast<int>(std::floor(g)) % verts;
        const int i1 = (i0 + 1) % verts;
        const double f = g - std::floor(g);
        auto vert = [&](int i) {
            const double a = 2 * kPi * i / verts + rot - kPi / 2;
            const double r = (k == FormKind::Star && i % 2 == 1)
                                 ? clampd(p.innerRatio, 0.05, 1.0) : 1.0;
            return std::pair{r * std::cos(a), r * std::sin(a)};
        };
        const auto a = vert(i0), b = vert(i1);
        // Normalize so the polygon bounding box spans -1..1 on both axes
        // (a square form then really reaches the size extremes).
        double mx = 0, my = 0;
        for (int i = 0; i < verts; ++i) {
            const auto v = vert(i);
            mx = std::max(mx, std::abs(v.first));
            my = std::max(my, std::abs(v.second));
        }
        return {lerp(a.first, b.first, f) / std::max(mx, 1e-9),
                lerp(a.second, b.second, f) / std::max(my, 1e-9)};
    }
    case FormKind::LineSweep: return {std::sin(t), 0.0};
    case FormKind::Diagonal: { const double s = std::sin(t); return {s, s}; }
    case FormKind::Spiral: {
        const double r = 0.25 + 0.75 * (0.5 + 0.5 * std::sin(t));
        return {r * std::sin(3 * t), -r * std::cos(3 * t)};
    }
    case FormKind::Bounce: return {std::sin(t), -1.0 + 2.0 * std::abs(std::sin(t))};
    case FormKind::Arc: { // fan arc, ping-pong
        const double a = lerp(-1.1, 1.1, 0.5 + 0.5 * std::sin(t - kPi / 2));
        return {std::sin(a), -std::cos(a) * 0.6 + 0.4};
    }
    case FormKind::RandomWalk:
        return {2 * valueNoise(ph, p.seed, 6) - 1, 2 * valueNoise(ph, p.seed + 7919, 6) - 1};
    default: return {0.0, 0.0};
    }
}
double unit1D(FormKind k, const FormParams& p, double ph) noexcept {
    const double w = clampd(p.width, 0.01, 1.0);
    switch (k) {
    case FormKind::SineWave: return 0.5 + 0.5 * std::sin(2 * kPi * (ph - 0.25));
    case FormKind::Chase: { // smooth bump of duty `width`
        const double d = std::abs(ph - w / 2);
        return clamp01(1.0 - d / (w / 2));
    }
    case FormKind::StrobePulse: return ph < w ? 1.0 : 0.0;
    case FormKind::Twinkle: {
        const double n = valueNoise(ph, p.seed, 16);
        return clamp01((n - (1.0 - w)) / std::max(w, 1e-6));
    }
    case FormKind::Bump: return std::pow(0.5 + 0.5 * std::sin(2 * kPi * (ph - 0.25)),
                                          1.0 / std::max(w, 0.05));
    default: return 0.0;
    }
}
} // namespace

std::pair<double, double> sampleForm(FormKind k, const FormParams& p, double phase01) noexcept {
    const double ph = fx2::wrapPhase(phase01 * (p.direction < 0 ? -1.0 : 1.0));
    if (!isMovementForm(k) || k == FormKind::Custom)
        return {sampleForm1D(k, p, phase01), clamp01(p.centerY)};
    auto [ux, uy] = unitShape(k, p, ph);
    const double a = p.rotationDeg * kPi / 180.0;
    const double rx = ux * std::cos(a) - uy * std::sin(a);
    const double ry = ux * std::sin(a) + uy * std::cos(a);
    return {clamp01(p.centerX + rx * clampd(p.sizeX, 0, 0.5)),
            clamp01(p.centerY + ry * clampd(p.sizeY, 0, 0.5))};
}
double sampleForm1D(FormKind k, const FormParams& p, double phase01) noexcept {
    const double ph = fx2::wrapPhase(phase01 * (p.direction < 0 ? -1.0 : 1.0));
    if (isMovementForm(k) && k != FormKind::Custom) return sampleForm(k, p, phase01).first;
    if (isColorForm(k)) {
        const auto c = sampleFormColor(k, p, phase01);
        return std::max({c[0], c[1], c[2]});
    }
    return lerp(p.low, p.high, unit1D(k, p, ph));
}
std::array<double, 3> sampleFormColor(FormKind k, const FormParams& p, double phase01) noexcept {
    const double ph = fx2::wrapPhase(phase01 * (p.direction < 0 ? -1.0 : 1.0));
    std::array<double, 3> c{0, 0, 0};
    if (k == FormKind::Rainbow) {
        for (int i = 0; i < 3; ++i)
            c[i] = 0.5 + 0.5 * std::sin(2 * kPi * (ph - 0.25) + i * 2 * kPi / 3);
    } else if (k == FormKind::TwoColor) {
        const double t = 0.5 + 0.5 * std::sin(2 * kPi * (ph - 0.25));
        for (int i = 0; i < 3; ++i) c[i] = lerp(p.colorA[i], p.colorB[i], t);
    } else if (k == FormKind::ColorChase) {
        const int idx = std::min(2, static_cast<int>(ph * 3));
        c = idx == 0 ? p.colorA : idx == 1 ? p.colorB : p.colorC;
    } else {
        const double v = unit1D(k, p, ph);
        c = {v, v, v};
    }
    for (double& v : c) v = lerp(p.low, p.high, clamp01(v));
    return c;
}

fx2::Phaser instantiateForm(FormKind k, const FormParams& p, std::string name) {
    fx2::Phaser ph;
    ph.name = name.empty() ? std::string(formName(k)) : std::move(name);
    if (isMovementForm(k) && k != FormKind::Custom) {
        ph.mode = fx2::PhaserMode::Steps;
        const int n = std::clamp(p.points, 3, 720);
        ph.steps.reserve(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            const auto [x, y] = sampleForm(k, p, static_cast<double>(i) / n);
            fx2::PhaserStep s;
            s.width = 1.0; s.transition = 1.0; // continuous polyline
            s.values = {{p.attributeX, x}, {p.attributeY, y}};
            ph.steps.push_back(std::move(s));
        }
    } else if (k == FormKind::ColorChase) {
        ph.mode = fx2::PhaserMode::Steps;
        const std::array<std::array<double, 3>, 3> cols{p.colorA, p.colorB, p.colorC};
        for (const auto& c : cols) {
            fx2::PhaserStep s;
            s.width = 1.0; s.transition = clampd(p.width, 0.0, 1.0);
            s.values = {{attr::Red, lerp(p.low, p.high, clamp01(c[0]))},
                        {attr::Green, lerp(p.low, p.high, clamp01(c[1]))},
                        {attr::Blue, lerp(p.low, p.high, clamp01(c[2]))}};
            ph.steps.push_back(std::move(s));
        }
    } else if (isColorForm(k)) {
        ph.mode = fx2::PhaserMode::Waveform;
        const AttributeId ids[3] = {attr::Red, attr::Green, attr::Blue};
        for (int i = 0; i < 3; ++i) {
            fx2::AttributeTrack t;
            t.attribute = ids[i]; t.low = p.low; t.high = p.high;
            t.wave.kind = fx2::WaveKind::Sine;
            t.phaseShift = (k == FormKind::Rainbow)
                               ? i / 3.0 * (p.direction < 0 ? -1.0 : 1.0)
                               : (i == 0 ? 0.0 : 0.5); // TwoColor approx: A/B swing
            if (k == FormKind::TwoColor) { // exact endpoints via low/high remap
                t.low = lerp(p.low, p.high, clamp01(p.colorA[i]));
                t.high = lerp(p.low, p.high, clamp01(p.colorB[i]));
                t.phaseShift = 0.0;
            }
            ph.tracks.push_back(t);
        }
    } else { // 1D attribute form -> waveform track (custom curve = exact shape)
        ph.mode = fx2::PhaserMode::Waveform;
        fx2::AttributeTrack t;
        t.attribute = p.attributeX; t.low = p.low; t.high = p.high;
        if (k == FormKind::SineWave) {
            t.wave.kind = fx2::WaveKind::Sine;
        } else if (k == FormKind::StrobePulse) {
            t.wave.kind = fx2::WaveKind::Pulse; t.wave.width = clampd(p.width, 0.01, 1.0);
        } else {
            t.wave.kind = fx2::WaveKind::Custom;
            std::vector<fx2::CurvePoint> pts;
            const int n = 65;
            for (int i = 0; i < n; ++i) {
                const double x = static_cast<double>(i) / (n - 1);
                pts.push_back({x, unit1D(k, p, fx2::wrapPhase(x)), fx2::Interp::Linear});
            }
            t.wave.curve.setPoints(std::move(pts));
        }
        if (p.direction < 0) t.wave.mirror = true;
        ph.tracks.push_back(t);
    }
    return ph;
}

// CustomForm
double CustomForm::length() const noexcept {
    if (points.size() < 2) return 0.0;
    double total = 0;
    const std::size_t n = points.size(), segs = closed ? n : n - 1;
    for (std::size_t i = 0; i < segs; ++i) {
        const auto& a = points[i]; const auto& b = points[(i + 1) % n];
        total += std::hypot(b.first - a.first, b.second - a.second);
    }
    return total;
}
std::pair<double, double> CustomForm::sample(double phase01) const noexcept {
    if (points.empty()) return {0.5, 0.5};
    if (points.size() == 1) return points[0];
    const double total = length();
    if (total <= 1e-12) return points[0];
    double target = (closed ? fx2::wrapPhase(phase01) : clamp01(phase01)) * total;
    const std::size_t n = points.size(), segs = closed ? n : n - 1;
    for (std::size_t i = 0; i < segs; ++i) {
        const auto& a = points[i]; const auto& b = points[(i + 1) % n];
        const double len = std::hypot(b.first - a.first, b.second - a.second);
        if (target <= len || i + 1 == segs) {
            const double f = len > 1e-12 ? clamp01(target / len) : 0.0;
            return {clamp01(lerp(a.first, b.first, f)), clamp01(lerp(a.second, b.second, f))};
        }
        target -= len;
    }
    return points.back();
}
CustomForm CustomForm::resampled(int count) const {
    CustomForm r;
    r.name = name; r.closed = closed;
    count = std::clamp(count, 2, 720);
    for (int i = 0; i < count; ++i)
        r.points.push_back(sample(closed ? static_cast<double>(i) / count
                                         : static_cast<double>(i) / (count - 1)));
    return r;
}
fx2::Phaser CustomForm::instantiate(const FormParams& p) const {
    fx2::Phaser ph;
    ph.name = name;
    ph.mode = fx2::PhaserMode::Steps;
    const CustomForm rs = resampled(std::clamp(p.points, 3, 720));
    for (const auto& pt : rs.points) {
        fx2::PhaserStep s;
        s.width = 1.0; s.transition = 1.0;
        s.values = {{p.attributeX, pt.first}, {p.attributeY, pt.second}};
        ph.steps.push_back(std::move(s));
    }
    return ph;
}
CustomForm morphForms(const CustomForm& a, const CustomForm& b, double t, int points) {
    const CustomForm ra = a.resampled(points), rb = b.resampled(points);
    CustomForm r;
    r.name = a.name + ">" + b.name;
    r.closed = a.closed && b.closed;
    const double f = clamp01(t);
    for (std::size_t i = 0; i < ra.points.size(); ++i)
        r.points.push_back({clamp01(lerp(ra.points[i].first, rb.points[i].first, f)),
                            clamp01(lerp(ra.points[i].second, rb.points[i].second, f))});
    return r;
}
CustomForm transformForm(const CustomForm& f, double rotationDeg, double scaleX,
                         double scaleY, double dx, double dy, bool mirrorX, bool mirrorY) {
    CustomForm r = f;
    if (f.points.empty()) return r;
    double cx = 0, cy = 0;
    for (const auto& p : f.points) { cx += p.first; cy += p.second; }
    cx /= static_cast<double>(f.points.size());
    cy /= static_cast<double>(f.points.size());
    const double a = rotationDeg * kPi / 180.0;
    for (auto& p : r.points) {
        double x = (p.first - cx) * scaleX * (mirrorX ? -1 : 1);
        double y = (p.second - cy) * scaleY * (mirrorY ? -1 : 1);
        p = {clamp01(cx + dx + x * std::cos(a) - y * std::sin(a)),
             clamp01(cy + dy + x * std::sin(a) + y * std::cos(a))};
    }
    return r;
}

FormLibrary FormLibrary::factory() {
    FormLibrary lib;
    auto add = [&](FormKind k, const char* cat, std::vector<std::string> tags,
                   FormParams d = {}) {
        lib.add({k, std::string(formName(k)), cat, std::move(tags), d});
    };
    add(FormKind::Circle, "Movement", {"pan", "tilt", "round", "smooth"});
    add(FormKind::FigureEight, "Movement", {"pan", "tilt", "eight", "smooth"});
    { FormParams d; d.ratioY = 3; add(FormKind::Lissajous, "Movement", {"pan", "tilt", "complex"}, d); }
    add(FormKind::Triangle, "Movement", {"pan", "tilt", "sharp"});
    add(FormKind::Square, "Movement", {"pan", "tilt", "sharp", "box"});
    add(FormKind::Diamond, "Movement", {"pan", "tilt", "sharp"});
    add(FormKind::Polygon, "Movement", {"pan", "tilt", "sharp"});
    add(FormKind::LineSweep, "Movement", {"pan", "sweep", "fan"});
    add(FormKind::Diagonal, "Movement", {"pan", "tilt", "sweep"});
    add(FormKind::Spiral, "Movement", {"pan", "tilt", "round", "big"});
    add(FormKind::Bounce, "Movement", {"pan", "tilt", "bounce", "energy"});
    add(FormKind::Arc, "Movement", {"tilt", "fan", "sweep"});
    add(FormKind::Star, "Movement", {"pan", "tilt", "sharp", "big"});
    add(FormKind::RandomWalk, "Movement", {"pan", "tilt", "organic", "random"});
    { FormParams d; d.attributeX = attr::Dimmer;
      add(FormKind::SineWave, "Dimmer", {"dimmer", "wave", "smooth"}, d);
      add(FormKind::Chase, "Dimmer", {"dimmer", "chase", "pulse"}, d);
      add(FormKind::StrobePulse, "Dimmer", {"dimmer", "strobe", "flash"}, d);
      add(FormKind::Twinkle, "Dimmer", {"dimmer", "twinkle", "sparkle", "random"}, d);
      add(FormKind::Bump, "Dimmer", {"dimmer", "bump", "pulse"}, d); }
    add(FormKind::Rainbow, "Colour", {"colour", "rainbow", "rgb", "smooth"});
    add(FormKind::TwoColor, "Colour", {"colour", "rgb", "fade"});
    add(FormKind::ColorChase, "Colour", {"colour", "rgb", "chase", "snap"});
    return lib;
}
const FormEntry* FormLibrary::find(std::string_view name) const noexcept {
    for (const auto& e : entries_) if (lower(e.name) == lower(name)) return &e;
    return nullptr;
}
std::vector<const FormEntry*> FormLibrary::search(std::string_view query) const {
    std::vector<const FormEntry*> r;
    for (const auto& e : entries_) {
        bool hit = contains(e.name, query) || contains(e.category, query);
        for (const auto& t : e.tags) hit = hit || contains(t, query);
        if (hit) r.push_back(&e);
    }
    return r;
}
std::vector<const FormEntry*> FormLibrary::byCategory(std::string_view cat) const {
    std::vector<const FormEntry*> r;
    for (const auto& e : entries_) if (lower(e.category) == lower(cat)) r.push_back(&e);
    return r;
}

// ---------------------------------------------------------------- MATricks
bool Matricks::isIdentity() const noexcept {
    return block == std::array<int,3>{1,1,1} && group == std::array<int,3>{0,0,0} &&
           wings == std::array<int,3>{0,0,0} && !invert[0] && !invert[1] && !invert[2] &&
           shift == std::array<int,3>{0,0,0} && !transposeXY && interleave <= 1 &&
           !shuffle && innerSpread == 0.0;
}
std::vector<Issue> validate(const Matricks& m) {
    std::vector<Issue> v;
    for (int a = 0; a < 3; ++a) {
        if (m.block[a] < 1) v.push_back({true, "matricks block must be >= 1"});
        if (m.group[a] < 0) v.push_back({true, "matricks group must be >= 0"});
        if (m.wings[a] < 0 || m.wings[a] > 16) v.push_back({true, "matricks wings 0..16"});
        if (!std::isfinite(m.phaseFrom[a]) || !std::isfinite(m.phaseTo[a]) ||
            !std::isfinite(m.delayFrom[a]) || !std::isfinite(m.delayTo[a]))
            v.push_back({true, "matricks phase/delay not finite"});
    }
    if (m.interleave < 0) v.push_back({true, "matricks interleave must be >= 0"});
    if (m.innerSpread < 0 || m.innerSpread > 1)
        v.push_back({true, "matricks innerSpread 0..1"});
    return v;
}
std::array<int, 3> GridLayout::dims(std::size_t count) const noexcept {
    if (!coords.empty()) {
        std::array<int, 3> d{1, 1, 1};
        for (std::size_t i = 0; i < std::min(count, coords.size()); ++i)
            for (int a = 0; a < 3; ++a) d[a] = std::max(d[a], coords[i][a] + 1);
        return d;
    }
    const int cols = columns > 0 ? columns : static_cast<int>(std::max<std::size_t>(count, 1));
    const int rows = count == 0 ? 1 : static_cast<int>((count + cols - 1) / cols);
    return {cols, rows, 1};
}

std::vector<Assignment> computeAssignments(std::size_t count, const GridLayout& layout,
                                           const Matricks& m) {
    std::vector<Assignment> out(count);
    if (count == 0) return out;
    const auto dims = layout.dims(count);
    // Source position per fixture: interleave stride, then seeded shuffle.
    std::vector<std::size_t> src(count);
    std::iota(src.begin(), src.end(), 0);
    if (m.interleave > 1 && std::gcd(m.interleave, static_cast<int>(count)) == 1)
        for (std::size_t i = 0; i < count; ++i)
            src[i] = (i * static_cast<std::size_t>(m.interleave)) % count;
    if (m.shuffle) { // Fisher-Yates, deterministic per seed
        std::uint64_t s = m.shuffleSeed * 2654435761ULL + 1;
        for (std::size_t i = count; i-- > 1;) {
            s = hash64(s + i);
            std::swap(src[i], src[s % (i + 1)]);
        }
    }
    auto gridOf = [&](std::size_t idx) {
        if (!layout.coords.empty() && idx < layout.coords.size()) return layout.coords[idx];
        const int cols = dims[0];
        return std::array<int, 3>{static_cast<int>(idx % cols),
                                  static_cast<int>(idx / cols), 0};
    };
    for (std::size_t i = 0; i < count; ++i) {
        auto g = gridOf(src[i]);
        auto d = dims;
        if (m.transposeXY) { std::swap(g[0], g[1]); std::swap(d[0], d[1]); }
        for (int a = 0; a < 3; ++a) {
            g[a] = std::clamp(g[a], 0, std::max(0, d[a] - 1));
            if (m.invert[a]) g[a] = d[a] - 1 - g[a];
            if (d[a] > 0 && m.shift[a] != 0)
                g[a] = ((g[a] + m.shift[a]) % d[a] + d[a]) % d[a];
        }
        Assignment as;
        as.fixtureIndex = i;
        as.grid = g;
        as.wing = d[0] <= 1 ? 0 : (g[0] * 2 < d[0] - 1 ? -1 : (g[0] * 2 > d[0] - 1 ? 1 : 0));
        double phaseSum = 0, delaySum = 0, phaseMax = -1e30, delayMax = -1e30;
        int active = 0;
        for (int a = 0; a < 3; ++a) {
            const int block = std::max(1, m.block[a]);
            const int nb = std::max(1, (d[a] + block - 1) / block);
            const int bid = g[a] / block;
            as.blockId[a] = bid;
            const int grp = m.group[a];
            as.groupId[a] = grp > 0 ? bid / grp : 0;
            const int denomBlocks = grp > 0 ? std::min(grp, nb) : nb;
            const int posInGroup = grp > 0 ? bid % grp : bid;
            double u = denomBlocks <= 1 ? 0.0
                       : static_cast<double>(posInGroup) / (denomBlocks - 1);
            if (m.innerSpread > 0 && block > 1 && denomBlocks > 1)
                u += (static_cast<double>(g[a] % block) / block) *
                     m.innerSpread / (denomBlocks - 1);
            if (m.wings[a] > 0) { // fold around centre, `wings` times
                double f = u;
                for (int w = 0; w < m.wings[a]; ++w) f = 1.0 - std::abs(2.0 * f - 1.0);
                u = f;
            }
            const bool axisActive = m.phaseFrom[a] != m.phaseTo[a] ||
                                    m.delayFrom[a] != m.delayTo[a];
            const double ph = lerp(m.phaseFrom[a], m.phaseTo[a], u);
            const double dl = lerp(m.delayFrom[a], m.delayTo[a], u);
            phaseSum += ph; delaySum += dl;
            phaseMax = std::max(phaseMax, ph); delayMax = std::max(delayMax, dl);
            if (axisActive) ++active;
        }
        switch (m.combine) {
        case AxisCombine::Sum: as.phase = phaseSum; as.delaySec = delaySum; break;
        case AxisCombine::Max:
            as.phase = active ? phaseMax : phaseSum;
            as.delaySec = active ? delayMax : delaySum; break;
        case AxisCombine::Average:
            as.phase = active ? phaseSum / active : phaseSum;
            as.delaySec = active ? delaySum / active : delaySum; break;
        }
        out[i] = as;
    }
    return out;
}
std::vector<int> phaseOrder(std::span<const int> fixtureIds, const GridLayout& layout,
                            const Matricks& m) {
    const auto as = computeAssignments(fixtureIds.size(), layout, m);
    std::vector<std::size_t> idx(fixtureIds.size());
    std::iota(idx.begin(), idx.end(), 0);
    std::stable_sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
        if (as[a].phase != as[b].phase) return as[a].phase < as[b].phase;
        return as[a].delaySec < as[b].delaySec;
    });
    std::vector<int> r;
    r.reserve(idx.size());
    for (std::size_t i : idx) r.push_back(fixtureIds[i]);
    return r;
}
fx2::Distribution applyToContexts(std::span<fx2::FixtureCtx> ctx,
                                  const GridLayout& layout, const Matricks& m) {
    const auto as = computeAssignments(ctx.size(), layout, m);
    for (std::size_t i = 0; i < ctx.size(); ++i) ctx[i].explicitPhase = as[i].phase;
    fx2::Distribution d;
    d.mode = fx2::DistributionMode::Explicit;
    d.spread = 1.0; d.offset = 0.0;
    return d;
}
std::string toText(const Matricks& m) {
    std::ostringstream o;
    o << "matricks " << enc(m.name) << "\n";
    auto ints = [&](const char* k, const std::array<int, 3>& a) {
        o << k << ' ' << a[0] << ' ' << a[1] << ' ' << a[2] << "\n";
    };
    auto dbls = [&](const char* k, const std::array<double, 3>& a) {
        o << k << ' ' << num(a[0]) << ' ' << num(a[1]) << ' ' << num(a[2]) << "\n";
    };
    ints("block", m.block); ints("group", m.group); ints("wings", m.wings);
    ints("shift", m.shift);
    o << "invert " << m.invert[0] << ' ' << m.invert[1] << ' ' << m.invert[2] << "\n";
    o << "transpose " << (m.transposeXY ? 1 : 0) << "\ninterleave " << m.interleave
      << "\nshuffle " << (m.shuffle ? 1 : 0) << ' ' << m.shuffleSeed
      << "\ninner " << num(m.innerSpread) << "\ncombine " << static_cast<int>(m.combine) << "\n";
    dbls("phasefrom", m.phaseFrom); dbls("phaseto", m.phaseTo);
    dbls("delayfrom", m.delayFrom); dbls("delayto", m.delayTo);
    o << "end\n";
    return o.str();
}
bool fromText(std::string_view text, Matricks& out, std::string* error) {
    Matricks m;
    bool sawHeader = false, sawEnd = false;
    for (const std::string& line : split(text, '\n')) {
        const auto tok = split(line, ' ');
        if (tok.empty() || tok[0].empty()) continue;
        auto ints = [&](std::array<int, 3>& a) {
            long long x, y, z;
            return tok.size() >= 4 && parseInt(tok[1], x) && parseInt(tok[2], y) &&
                   parseInt(tok[3], z) &&
                   (a = {static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)}, true);
        };
        auto dbls = [&](std::array<double, 3>& a) {
            return tok.size() >= 4 && parseDouble(tok[1], a[0]) &&
                   parseDouble(tok[2], a[1]) && parseDouble(tok[3], a[2]);
        };
        long long iv; double dv;
        if (tok[0] == "matricks" && tok.size() >= 2) { m.name = dec(tok[1]); sawHeader = true; }
        else if (tok[0] == "block" && ints(m.block)) {}
        else if (tok[0] == "group" && ints(m.group)) {}
        else if (tok[0] == "wings" && ints(m.wings)) {}
        else if (tok[0] == "shift" && ints(m.shift)) {}
        else if (tok[0] == "invert") {
            std::array<int, 3> a;
            if (!ints(a)) { if (error) *error = "bad invert"; return false; }
            m.invert = {a[0] != 0, a[1] != 0, a[2] != 0};
        }
        else if (tok[0] == "transpose" && tok.size() >= 2 && parseInt(tok[1], iv)) m.transposeXY = iv != 0;
        else if (tok[0] == "interleave" && tok.size() >= 2 && parseInt(tok[1], iv)) m.interleave = static_cast<int>(iv);
        else if (tok[0] == "shuffle" && tok.size() >= 3 && parseInt(tok[1], iv)) {
            long long seed; if (!parseInt(tok[2], seed)) { if (error) *error = "bad shuffle"; return false; }
            m.shuffle = iv != 0; m.shuffleSeed = static_cast<std::uint32_t>(seed);
        }
        else if (tok[0] == "inner" && tok.size() >= 2 && parseDouble(tok[1], dv)) m.innerSpread = dv;
        else if (tok[0] == "combine" && tok.size() >= 2 && parseInt(tok[1], iv))
            m.combine = static_cast<AxisCombine>(std::clamp<long long>(iv, 0, 2));
        else if (tok[0] == "phasefrom" && dbls(m.phaseFrom)) {}
        else if (tok[0] == "phaseto" && dbls(m.phaseTo)) {}
        else if (tok[0] == "delayfrom" && dbls(m.delayFrom)) {}
        else if (tok[0] == "delayto" && dbls(m.delayTo)) {}
        else if (tok[0] == "end") sawEnd = true;
        else { if (error) *error = "unknown matricks line: " + tok[0]; return false; }
    }
    if (!sawHeader || !sawEnd) { if (error) *error = "matricks header/end missing"; return false; }
    if (fx2::hasErrors(validate(m))) { if (error) *error = "matricks invalid"; return false; }
    out = std::move(m);
    return true;
}
int MatricksPool::store(Matricks m, bool overwriteSameName) {
    if (overwriteSameName)
        for (auto& [id, item] : items_)
            if (lower(item.name) == lower(m.name)) { item = std::move(m); return id; }
    const int id = nextId_++;
    items_.push_back({id, std::move(m)});
    return id;
}
const Matricks* MatricksPool::recall(int id) const noexcept {
    for (const auto& [i, m] : items_) if (i == id) return &m;
    return nullptr;
}
const Matricks* MatricksPool::recallByName(std::string_view name) const noexcept {
    for (const auto& [i, m] : items_) if (lower(m.name) == lower(name)) return &m;
    return nullptr;
}
bool MatricksPool::remove(int id) {
    const auto it = std::remove_if(items_.begin(), items_.end(),
                                   [&](const auto& p) { return p.first == id; });
    if (it == items_.end()) return false;
    items_.erase(it, items_.end());
    return true;
}
std::vector<const Matricks*> MatricksPool::search(std::string_view query) const {
    std::vector<const Matricks*> r;
    for (const auto& [i, m] : items_) if (contains(m.name, query)) r.push_back(&m);
    return r;
}
MatricksPool MatricksPool::factory() {
    MatricksPool pool;
    Matricks m;
    m.name = "Blocks of 2"; m.block = {2, 1, 1}; pool.store(m);
    m = Matricks{}; m.name = "Wings"; m.wings = {1, 0, 0}; pool.store(m);
    m = Matricks{}; m.name = "Groups of 4"; m.group = {4, 0, 0}; pool.store(m);
    m = Matricks{}; m.name = "Odd/Even"; m.group = {2, 0, 0}; m.phaseTo = {0.5, 0, 0}; pool.store(m);
    m = Matricks{}; m.name = "Rows"; m.phaseFrom = {0, 0, 0}; m.phaseTo = {0, 1, 0}; pool.store(m);
    m = Matricks{}; m.name = "Diagonal"; m.phaseTo = {0.5, 0.5, 0}; pool.store(m);
    m = Matricks{}; m.name = "Shuffle"; m.shuffle = true; pool.store(m);
    m = Matricks{}; m.name = "Delay Sweep"; m.delayTo = {1.0, 0, 0}; pool.store(m);
    return pool;
}

// ------------------------------------------------------------ rate/size masters
double faderToMultiplier(double pos01, FaderCurve curve) noexcept {
    const double p = clamp01(pos01);
    double shaped = p;
    switch (curve) {
    case FaderCurve::Linear: break;
    case FaderCurve::Square: shaped = p < 0.5 ? 0.5 * (2 * p) * (2 * p) / 1.0
                                               : 1.0 - 0.5 * (2 - 2 * p) * (2 - 2 * p);
        shaped = p < 0.5 ? 2 * p * p : 1.0 - 2 * (1 - p) * (1 - p); break;
    case FaderCurve::Log: shaped = std::log1p(p * (std::exp(1.0) - 1)); break;
    case FaderCurve::SCurve: shaped = p * p * (3 - 2 * p); break;
    }
    return clampd(2.0 * shaped, 0.0, 2.0);
}
double multiplierToFader(double mult, FaderCurve curve) noexcept {
    const double target = clampd(mult, 0.0, 2.0);
    double lo = 0.0, hi = 1.0; // curves are monotonic: bisect
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        (faderToMultiplier(mid, curve) < target ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}
void RateMaster::applyTap(double nowSec) noexcept {
    tap.tap(nowSec);
    if (const double b = tap.bpm(); b > 0) bpm = b;
}
double RateMaster::effective() const noexcept {
    if (paused) return 0.0;
    if (bpm > 0 && referenceBpm > 0) return value * bpm / referenceBpm;
    return value;
}
int MasterBank::addRate(std::string name) {
    RateMaster m; m.id = nextRateId_++; m.name = std::move(name);
    rates_.push_back(std::move(m));
    return rates_.back().id;
}
int MasterBank::addSize(std::string name) {
    SizeMaster m; m.id = nextSizeId_++; m.name = std::move(name);
    sizes_.push_back(std::move(m));
    return sizes_.back().id;
}
bool MasterBank::removeRate(int id) {
    const auto it = std::remove_if(rates_.begin(), rates_.end(),
                                   [&](const RateMaster& m) { return m.id == id; });
    if (it == rates_.end()) return false;
    rates_.erase(it, rates_.end()); return true;
}
bool MasterBank::removeSize(int id) {
    const auto it = std::remove_if(sizes_.begin(), sizes_.end(),
                                   [&](const SizeMaster& m) { return m.id == id; });
    if (it == sizes_.end()) return false;
    sizes_.erase(it, sizes_.end()); return true;
}
RateMaster* MasterBank::rate(int id) noexcept {
    for (auto& m : rates_) if (m.id == id) return &m;
    return nullptr;
}
const RateMaster* MasterBank::rate(int id) const noexcept {
    for (const auto& m : rates_) if (m.id == id) return &m;
    return nullptr;
}
SizeMaster* MasterBank::size(int id) noexcept {
    for (auto& m : sizes_) if (m.id == id) return &m;
    return nullptr;
}
const SizeMaster* MasterBank::size(int id) const noexcept {
    for (const auto& m : sizes_) if (m.id == id) return &m;
    return nullptr;
}
void MasterBank::setRateTarget(int id, double mult, bool instant) noexcept {
    if (RateMaster* m = rate(id)) {
        m->target = clampd(mult, 0.0, 4.0);
        if (instant || m->smoothingSec <= 0) m->value = m->target;
    }
}
void MasterBank::setSizeTarget(int id, double mult, bool instant) noexcept {
    if (SizeMaster* m = size(id)) {
        m->target = clampd(mult, 0.0, 2.0);
        if (instant || m->smoothingSec <= 0) m->value = m->target;
    }
}
void MasterBank::setRateFader(int id, double pos01, bool instant) noexcept {
    if (const RateMaster* m = rate(id))
        setRateTarget(id, faderToMultiplier(pos01, m->curve), instant);
}
void MasterBank::setSizeFader(int id, double pos01, bool instant) noexcept {
    if (const SizeMaster* m = size(id))
        setSizeTarget(id, faderToMultiplier(pos01, m->curve), instant);
}
bool MasterBank::halfRate(int id) noexcept {
    RateMaster* m = rate(id); if (!m) return false;
    setRateTarget(id, m->target / 2); return true;
}
bool MasterBank::doubleRate(int id) noexcept {
    RateMaster* m = rate(id); if (!m) return false;
    setRateTarget(id, m->target * 2); return true;
}
bool MasterBank::togglePauseRate(int id) noexcept {
    RateMaster* m = rate(id); if (!m) return false;
    m->paused = !m->paused; return true;
}
bool MasterBank::togglePauseSize(int id) noexcept {
    SizeMaster* m = size(id); if (!m) return false;
    m->paused = !m->paused; return true;
}
bool MasterBank::tapRate(int id, double nowSec) noexcept {
    RateMaster* m = rate(id); if (!m) return false;
    m->applyTap(nowSec); return true;
}
void MasterBank::resetAll(bool instant) noexcept {
    for (auto& m : rates_) setRateTarget(m.id, 1.0, instant);
    for (auto& m : sizes_) setSizeTarget(m.id, 1.0, instant);
    globalRateTarget = globalSizeTarget = 1.0;
    if (instant || globalSmoothingSec <= 0) globalRate = globalSize = 1.0;
}
namespace {
double smoothToward(double value, double target, double dt, double tau) noexcept {
    if (tau <= 0 || dt <= 0) return tau <= 0 ? target : value;
    const double k = 1.0 - std::exp(-dt / tau);
    const double v = value + (target - value) * k;
    return std::abs(v - target) < 1e-9 ? target : v;
}
} // namespace
void MasterBank::tick(double dtSec) noexcept {
    for (auto& m : rates_) m.value = smoothToward(m.value, m.target, dtSec, m.smoothingSec);
    for (auto& m : sizes_) m.value = smoothToward(m.value, m.target, dtSec, m.smoothingSec);
    globalRate = smoothToward(globalRate, globalRateTarget, dtSec, globalSmoothingSec);
    globalSize = smoothToward(globalSize, globalSizeTarget, dtSec, globalSmoothingSec);
}
double MasterBank::effectiveRate(double lineRate, int masterId) const noexcept {
    if (globalPaused) return 0.0;
    double r = lineRate * globalRate;
    if (masterId >= 0) if (const RateMaster* m = rate(masterId)) r *= m->effective();
    return r;
}
double MasterBank::effectiveSize(double lineSize, int masterId) const noexcept {
    double s = lineSize * globalSize;
    if (masterId >= 0) if (const SizeMaster* m = size(masterId)) s *= m->effective();
    return std::max(0.0, s);
}
MasterSnapshot MasterBank::snapshot() const {
    MasterSnapshot s;
    for (const auto& m : rates_) s.rateTargets.push_back({m.id, m.target});
    for (const auto& m : sizes_) s.sizeTargets.push_back({m.id, m.target});
    s.globalRate = globalRateTarget; s.globalSize = globalSizeTarget;
    return s;
}
void MasterBank::applySnapshot(const MasterSnapshot& s, bool instant) noexcept {
    for (const auto& [id, v] : s.rateTargets) setRateTarget(id, v, instant);
    for (const auto& [id, v] : s.sizeTargets) setSizeTarget(id, v, instant);
    globalRateTarget = clampd(s.globalRate, 0.0, 4.0);
    globalSizeTarget = clampd(s.globalSize, 0.0, 2.0);
    if (instant || globalSmoothingSec <= 0) {
        globalRate = globalRateTarget; globalSize = globalSizeTarget;
    }
}
std::vector<Issue> MasterBank::validate() const {
    std::vector<Issue> v;
    std::set<std::string> names;
    for (const auto& m : rates_) {
        if (!names.insert("r:" + lower(m.name)).second)
            v.push_back({false, "duplicate rate master name: " + m.name});
        if (m.target < 0 || m.target > 4) v.push_back({true, "rate target out of range"});
        if (m.bpm < 0) v.push_back({true, "rate bpm negative"});
    }
    for (const auto& m : sizes_) {
        if (!names.insert("s:" + lower(m.name)).second)
            v.push_back({false, "duplicate size master name: " + m.name});
        if (m.target < 0 || m.target > 2) v.push_back({true, "size target out of range"});
    }
    return v;
}
std::string MasterBank::toText() const {
    std::ostringstream o;
    o << "masters\n";
    o << "global " << num(globalRateTarget) << ' ' << num(globalSizeTarget) << ' '
      << num(globalSmoothingSec) << ' ' << (globalPaused ? 1 : 0) << "\n";
    for (const auto& m : rates_)
        o << "rate " << m.id << ' ' << enc(m.name) << ' ' << num(m.target) << ' '
          << (m.paused ? 1 : 0) << ' ' << num(m.bpm) << ' ' << num(m.referenceBpm)
          << ' ' << static_cast<int>(m.curve) << ' ' << num(m.smoothingSec) << "\n";
    for (const auto& m : sizes_)
        o << "size " << m.id << ' ' << enc(m.name) << ' ' << num(m.target) << ' '
          << (m.paused ? 1 : 0) << ' ' << static_cast<int>(m.curve) << ' '
          << num(m.smoothingSec) << "\n";
    o << "end\n";
    return o.str();
}
bool MasterBank::fromText(std::string_view text, std::string* error) {
    MasterBank bank;
    bool header = false, end = false;
    for (const std::string& line : split(text, '\n')) {
        const auto tok = split(line, ' ');
        if (tok.empty() || tok[0].empty()) continue;
        long long iv; double a, b, c, d;
        if (tok[0] == "masters") header = true;
        else if (tok[0] == "end") end = true;
        else if (tok[0] == "global" && tok.size() >= 5 && parseDouble(tok[1], a) &&
                 parseDouble(tok[2], b) && parseDouble(tok[3], c) && parseInt(tok[4], iv)) {
            bank.globalRate = bank.globalRateTarget = clampd(a, 0, 4);
            bank.globalSize = bank.globalSizeTarget = clampd(b, 0, 2);
            bank.globalSmoothingSec = std::max(0.0, c);
            bank.globalPaused = iv != 0;
        } else if (tok[0] == "rate" && tok.size() >= 9 && parseInt(tok[1], iv) &&
                   parseDouble(tok[3], a) && parseDouble(tok[5], b) &&
                   parseDouble(tok[6], c) && parseDouble(tok[8], d)) {
            RateMaster m;
            m.id = static_cast<int>(iv); m.name = dec(tok[2]);
            m.value = m.target = clampd(a, 0, 4);
            long long paused, curve;
            if (!parseInt(tok[4], paused) || !parseInt(tok[7], curve)) goto bad;
            m.paused = paused != 0; m.bpm = std::max(0.0, b);
            m.referenceBpm = c > 0 ? c : 120.0;
            m.curve = static_cast<FaderCurve>(std::clamp<long long>(curve, 0, 3));
            m.smoothingSec = std::max(0.0, d);
            bank.nextRateId_ = std::max(bank.nextRateId_, m.id + 1);
            bank.rates_.push_back(std::move(m));
        } else if (tok[0] == "size" && tok.size() >= 7 && parseInt(tok[1], iv) &&
                   parseDouble(tok[3], a) && parseDouble(tok[6], b)) {
            SizeMaster m;
            m.id = static_cast<int>(iv); m.name = dec(tok[2]);
            m.value = m.target = clampd(a, 0, 2);
            long long paused, curve;
            if (!parseInt(tok[4], paused) || !parseInt(tok[5], curve)) goto bad;
            m.paused = paused != 0;
            m.curve = static_cast<FaderCurve>(std::clamp<long long>(curve, 0, 3));
            m.smoothingSec = std::max(0.0, b);
            bank.nextSizeId_ = std::max(bank.nextSizeId_, m.id + 1);
            bank.sizes_.push_back(std::move(m));
        } else goto bad;
        continue;
    bad:
        if (error) *error = "bad masters line: " + line;
        return false;
    }
    if (!header || !end) { if (error) *error = "masters header/end missing"; return false; }
    *this = std::move(bank);
    return true;
}

// ------------------------------------------------------------------- recipes
int Recipe::addLine(RecipeLine line) {
    if (line.id == 0) {
        int mx = 0;
        for (const auto& l : lines) mx = std::max(mx, l.id);
        line.id = mx + 1;
    }
    const int id = line.id;
    lines.push_back(std::move(line));
    return id;
}
bool Recipe::removeLine(int id) {
    const auto it = std::remove_if(lines.begin(), lines.end(),
                                   [&](const RecipeLine& l) { return l.id == id; });
    if (it == lines.end()) return false;
    lines.erase(it, lines.end()); return true;
}
bool Recipe::moveLine(int id, int delta) {
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].id != id) continue;
        const long long j = std::clamp<long long>(static_cast<long long>(i) + delta, 0,
                                                  static_cast<long long>(lines.size()) - 1);
        RecipeLine tmp = std::move(lines[i]);
        lines.erase(lines.begin() + static_cast<long long>(i));
        lines.insert(lines.begin() + j, std::move(tmp));
        return true;
    }
    return false;
}
int Recipe::duplicateLine(int id) {
    const RecipeLine* src = find(id);
    if (!src) return -1;
    RecipeLine copy = *src;
    copy.id = 0;
    copy.name += " copy";
    return addLine(std::move(copy));
}
RecipeLine* Recipe::find(int id) noexcept {
    for (auto& l : lines) if (l.id == id) return &l;
    return nullptr;
}
const RecipeLine* Recipe::find(int id) const noexcept {
    for (const auto& l : lines) if (l.id == id) return &l;
    return nullptr;
}
void Recipe::setAllEnabled(bool on) noexcept { for (auto& l : lines) l.enabled = on; }
void Recipe::clearSolo() noexcept { for (auto& l : lines) l.solo = false; }

std::vector<Issue> validate(const Recipe& r) {
    std::vector<Issue> v;
    std::set<int> ids;
    for (const auto& l : r.lines) {
        const std::string tag = "line '" + l.name + "': ";
        if (!ids.insert(l.id).second) v.push_back({true, tag + "duplicate id"});
        if (l.kind == LineKind::PhaserPreset && l.refName.empty())
            v.push_back({true, tag + "preset reference empty"});
        if (l.kind == LineKind::StaticValues && l.values.empty())
            v.push_back({true, tag + "static line has no values"});
        if (l.fixtureIds.empty() && l.groupName.empty())
            v.push_back({true, tag + "no fixtures and no group"});
        if (l.opacity < 0 || l.opacity > 1) v.push_back({true, tag + "opacity 0..1"});
        if (l.fadeSec < 0 || l.delaySec < 0 || l.fadeOutSec < 0)
            v.push_back({true, tag + "fade/delay negative"});
        if (!std::isfinite(l.rate) || !std::isfinite(l.size) || l.size < 0)
            v.push_back({true, tag + "rate/size invalid"});
        if (l.kind == LineKind::Form)
            for (const auto& i : validate(l.formParams, l.form))
                v.push_back({i.error, tag + i.message});
        if (l.useMatricks)
            for (const auto& i : validate(l.matricks))
                v.push_back({i.error, tag + i.message});
        std::set<int> seen;
        for (int f : l.fixtureIds)
            if (!seen.insert(f).second)
                v.push_back({false, tag + "duplicate fixture " + std::to_string(f)});
    }
    if (r.lines.empty()) v.push_back({false, "recipe has no lines"});
    return v;
}

void RecipeHistory::push(Recipe state) {
    undo_.push_back(std::move(state));
    if (undo_.size() > capacity) undo_.erase(undo_.begin());
    redo_.clear();
}
bool RecipeHistory::undo(Recipe& current) {
    if (undo_.empty()) return false;
    redo_.push_back(std::move(current));
    current = std::move(undo_.back()); undo_.pop_back();
    return true;
}
bool RecipeHistory::redo(Recipe& current) {
    if (redo_.empty()) return false;
    undo_.push_back(std::move(current));
    current = std::move(redo_.back()); redo_.pop_back();
    return true;
}

std::string toText(const Recipe& r) {
    std::ostringstream o;
    o << "recipe " << enc(r.name) << "\n";
    for (const auto& l : r.lines) {
        o << "line " << l.id << ' ' << enc(l.name) << ' ' << static_cast<int>(l.kind)
          << ' ' << enc(l.refName) << ' ' << formName(l.form) << ' ' << enc(l.groupName)
          << ' ' << num(l.fadeSec) << ' ' << num(l.delaySec) << ' ' << num(l.fadeOutSec)
          << ' ' << num(l.rate) << ' ' << num(l.size) << ' ' << l.rateMasterId << ' '
          << l.sizeMasterId << ' ' << static_cast<int>(l.blend) << ' ' << l.priority
          << ' ' << num(l.opacity) << ' ' << (l.enabled ? 1 : 0) << ' ' << (l.solo ? 1 : 0)
          << ' ' << (l.useMatricks ? 1 : 0) << ' ' << l.layout.columns << "\n";
        o << "fixtures";
        for (int f : l.fixtureIds) o << ' ' << f;
        o << "\nvalues";
        for (const auto& v : l.values) o << ' ' << v.attribute << ':' << num(v.value);
        const FormParams& p = l.formParams;
        o << "\nform " << num(p.centerX) << ' ' << num(p.centerY) << ' ' << num(p.sizeX)
          << ' ' << num(p.sizeY) << ' ' << num(p.low) << ' ' << num(p.high) << ' '
          << num(p.rotationDeg) << ' ' << p.direction << ' ' << num(p.phaseY) << ' '
          << num(p.ratioY) << ' ' << p.sides << ' ' << num(p.innerRatio) << ' '
          << num(p.width) << ' ' << p.seed << ' ' << p.points << ' ' << p.attributeX
          << ' ' << p.attributeY;
        for (double c : p.colorA) o << ' ' << num(c);
        for (double c : p.colorB) o << ' ' << num(c);
        for (double c : p.colorC) o << ' ' << num(c);
        o << "\ncoords";
        for (const auto& c : l.layout.coords) o << ' ' << c[0] << ',' << c[1] << ',' << c[2];
        o << "\nmatricks-begin\n" << toText(l.matricks) << "matricks-end\n";
    }
    o << "end\n";
    return o.str();
}
bool fromText(std::string_view text, Recipe& out, std::string* error) {
    Recipe r;
    bool header = false, end = false;
    std::string matricksBuf;
    bool inMatricks = false;
    auto fail = [&](const std::string& m) { if (error) *error = m; return false; };
    for (const std::string& line : split(text, '\n')) {
        if (inMatricks) {
            if (line == "matricks-end") {
                inMatricks = false;
                if (r.lines.empty() || !fromText(matricksBuf, r.lines.back().matricks, error))
                    return false;
                matricksBuf.clear();
            } else matricksBuf += line + "\n";
            continue;
        }
        const auto tok = split(line, ' ');
        if (tok.empty() || tok[0].empty()) continue;
        long long iv;
        if (tok[0] == "recipe" && tok.size() >= 2) { r.name = dec(tok[1]); header = true; }
        else if (tok[0] == "end") end = true;
        else if (tok[0] == "line") {
            if (tok.size() < 20) return fail("short recipe line");
            RecipeLine l;
            double d[6];
            long long kind, rm, sm, blend, prio, en, solo, useM, cols;
            if (!parseInt(tok[1], iv) || !parseInt(tok[3], kind) ||
                !formFromName(tok[5], l.form) ||
                !parseDouble(tok[7], d[0]) || !parseDouble(tok[8], d[1]) ||
                !parseDouble(tok[9], d[2]) || !parseDouble(tok[10], d[3]) ||
                !parseDouble(tok[11], d[4]) || !parseInt(tok[12], rm) ||
                !parseInt(tok[13], sm) || !parseInt(tok[14], blend) ||
                !parseInt(tok[15], prio) || !parseDouble(tok[16], d[5]) ||
                !parseInt(tok[17], en) || !parseInt(tok[18], solo) ||
                !parseInt(tok[19], useM) || tok.size() < 21 || !parseInt(tok[20], cols))
                return fail("bad recipe line: " + line);
            l.id = static_cast<int>(iv); l.name = dec(tok[2]);
            l.kind = static_cast<LineKind>(std::clamp<long long>(kind, 0, 2));
            l.refName = dec(tok[4]); l.groupName = dec(tok[6]);
            l.fadeSec = d[0]; l.delaySec = d[1]; l.fadeOutSec = d[2];
            l.rate = d[3]; l.size = d[4]; l.opacity = d[5];
            l.rateMasterId = static_cast<int>(rm); l.sizeMasterId = static_cast<int>(sm);
            l.blend = static_cast<BlendMode>(std::clamp<long long>(blend, 0, 7));
            l.priority = static_cast<int>(prio);
            l.enabled = en != 0; l.solo = solo != 0; l.useMatricks = useM != 0;
            l.layout.columns = static_cast<int>(cols);
            r.lines.push_back(std::move(l));
        } else if (tok[0] == "fixtures" && !r.lines.empty()) {
            for (std::size_t i = 1; i < tok.size(); ++i) {
                if (!parseInt(tok[i], iv)) return fail("bad fixture id");
                r.lines.back().fixtureIds.push_back(static_cast<int>(iv));
            }
        } else if (tok[0] == "values" && !r.lines.empty()) {
            for (std::size_t i = 1; i < tok.size(); ++i) {
                const auto parts = split(tok[i], ':');
                double v;
                if (parts.size() != 2 || !parseInt(parts[0], iv) || !parseDouble(parts[1], v))
                    return fail("bad static value");
                r.lines.back().values.push_back({static_cast<AttributeId>(iv), v});
            }
        } else if (tok[0] == "form" && !r.lines.empty()) {
            if (tok.size() < 27) return fail("short form params");
            FormParams& p = r.lines.back().formParams;
            double* dbls[] = {&p.centerX, &p.centerY, &p.sizeX, &p.sizeY, &p.low, &p.high,
                              &p.rotationDeg, nullptr, &p.phaseY, &p.ratioY, nullptr,
                              &p.innerRatio, &p.width};
            for (int i = 0; i < 13; ++i)
                if (dbls[i] && !parseDouble(tok[1 + i], *dbls[i])) return fail("bad form param");
            long long dir, sides, seed, points, ax, ay;
            if (!parseInt(tok[8], dir) || !parseInt(tok[11], sides) ||
                !parseInt(tok[14], seed) || !parseInt(tok[15], points) ||
                !parseInt(tok[16], ax) || !parseInt(tok[17], ay))
                return fail("bad form param");
            p.direction = static_cast<int>(dir); p.sides = static_cast<int>(sides);
            p.seed = static_cast<std::uint32_t>(seed); p.points = static_cast<int>(points);
            p.attributeX = static_cast<AttributeId>(ax);
            p.attributeY = static_cast<AttributeId>(ay);
            double* cols[] = {&p.colorA[0], &p.colorA[1], &p.colorA[2], &p.colorB[0],
                              &p.colorB[1], &p.colorB[2], &p.colorC[0], &p.colorC[1],
                              &p.colorC[2]};
            for (int i = 0; i < 9; ++i)
                if (!parseDouble(tok[18 + i], *cols[i])) return fail("bad form colour");
        } else if (tok[0] == "coords" && !r.lines.empty()) {
            for (std::size_t i = 1; i < tok.size(); ++i) {
                const auto parts = split(tok[i], ',');
                long long x, y, z;
                if (parts.size() != 3 || !parseInt(parts[0], x) || !parseInt(parts[1], y) ||
                    !parseInt(parts[2], z)) return fail("bad coord");
                r.lines.back().layout.coords.push_back(
                    {static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)});
            }
        } else if (tok[0] == "matricks-begin") inMatricks = true;
        else return fail("unknown recipe line: " + tok[0]);
    }
    if (!header || !end || inMatricks) return fail("recipe header/end missing");
    out = std::move(r);
    return true;
}

// --------------------------------------------------------------------- cook
CookResult cook(const Recipe& r, const CookContext& ctx) {
    CookResult result;
    const bool anySolo = std::any_of(r.lines.begin(), r.lines.end(),
                                     [](const RecipeLine& l) { return l.enabled && l.solo; });
    std::vector<const RecipeLine*> order;
    for (const auto& l : r.lines)
        if (l.enabled && (!anySolo || l.solo)) order.push_back(&l);
    std::stable_sort(order.begin(), order.end(),
                     [](const RecipeLine* a, const RecipeLine* b) {
                         return a->priority < b->priority;
                     });
    struct Pending {
        const RecipeLine* line;
        fx2::Phaser phaser;
        std::vector<int> fixtures;
        std::vector<Assignment> assignments;
    };
    std::vector<Pending> pending;
    auto lineError = [&](const RecipeLine& l, const std::string& m) {
        result.issues.push_back({true, "line '" + l.name + "': " + m});
    };
    for (const RecipeLine* lp : order) {
        const RecipeLine& l = *lp;
        Pending p;
        p.line = lp;
        // Target fixtures.
        std::vector<int> fixtures = l.fixtureIds;
        if (fixtures.empty() && !l.groupName.empty()) {
            const auto it = ctx.groups.find(l.groupName);
            if (it == ctx.groups.end()) { lineError(l, "unknown group '" + l.groupName + "'"); continue; }
            fixtures = it->second;
        }
        if (fixtures.empty()) { lineError(l, "no target fixtures"); continue; }
        { // dedupe, preserve order
            std::set<int> seen;
            std::vector<int> ded;
            for (int f : fixtures) if (seen.insert(f).second) ded.push_back(f);
            if (ded.size() != fixtures.size())
                result.issues.push_back({false, "line '" + l.name + "': duplicate fixtures removed"});
            fixtures = std::move(ded);
        }
        // Resolve phaser.
        bool resolved = true;
        switch (l.kind) {
        case LineKind::PhaserPreset: {
            const fx2::Preset* preset =
                ctx.presets ? ctx.presets->recallByName(l.refName) : nullptr;
            if (!preset) { lineError(l, "unknown phaser preset '" + l.refName + "'"); resolved = false; }
            else p.phaser = preset->phaser;
            break;
        }
        case LineKind::Form: {
            FormKind kind = l.form;
            FormParams params = l.formParams;
            if (!l.refName.empty()) {
                const FormEntry* e = ctx.forms ? ctx.forms->find(l.refName) : nullptr;
                if (!e) { lineError(l, "unknown form '" + l.refName + "'"); resolved = false; break; }
                kind = e->kind;
            }
            p.phaser = instantiateForm(kind, params, l.name);
            break;
        }
        case LineKind::StaticValues: {
            if (l.values.empty()) { lineError(l, "static line has no values"); resolved = false; break; }
            p.phaser.name = l.name;
            p.phaser.mode = fx2::PhaserMode::Steps;
            fx2::PhaserStep s;
            s.width = 1.0; s.transition = 0.0; s.values = l.values;
            p.phaser.steps = {std::move(s)};
            break;
        }
        }
        if (!resolved) continue;
        p.phaser.blend = l.blend;
        if (l.useMatricks) {
            p.assignments = computeAssignments(fixtures.size(), l.layout, l.matricks);
            p.phaser.distribution.mode = fx2::DistributionMode::Explicit;
            p.phaser.distribution.spread = 1.0;
            p.phaser.distribution.offset = 0.0;
        } else if (l.kind != LineKind::PhaserPreset) {
            p.phaser.distribution.mode = fx2::DistributionMode::Selection;
            p.phaser.distribution.spread = 1.0;
        }
        const auto issues = fx2::validate(p.phaser);
        if (fx2::hasErrors(issues)) {
            for (const auto& i : issues) if (i.error) lineError(l, i.message);
            continue;
        }
        p.fixtures = std::move(fixtures);
        pending.push_back(std::move(p));
    }
    const bool anyError = fx2::hasErrors(result.issues);
    if (ctx.strict && anyError) { result.ok = false; return result; }

    CookedRecipe& cooked = result.cooked;
    cooked.fixtureIds_ = ctx.universe;
    if (cooked.fixtureIds_.empty())
        for (const auto& p : pending)
            for (int f : p.fixtures)
                if (std::find(cooked.fixtureIds_.begin(), cooked.fixtureIds_.end(), f) ==
                    cooked.fixtureIds_.end())
                    cooked.fixtureIds_.push_back(f);
    std::set<AttributeId> attrSet;
    for (const auto& p : pending)
        for (AttributeId a : p.phaser.attributeList()) attrSet.insert(a);
    cooked.attrs_.assign(attrSet.begin(), attrSet.end());

    std::size_t maxRows = 0, maxAttrs = 0;
    for (auto& p : pending) {
        CookedRecipe::CookedLine cl;
        cl.compiled = fx2::CompiledPhaser::compile(p.phaser);
        const auto lineAttrs = cl.compiled.attributes();
        for (AttributeId a : lineAttrs)
            cl.attrMap.push_back(static_cast<std::size_t>(
                std::lower_bound(cooked.attrs_.begin(), cooked.attrs_.end(), a) -
                cooked.attrs_.begin()));
        for (std::size_t i = 0; i < p.fixtures.size(); ++i) {
            const auto it = std::find(cooked.fixtureIds_.begin(), cooked.fixtureIds_.end(),
                                      p.fixtures[i]);
            if (it == cooked.fixtureIds_.end()) {
                result.issues.push_back({false, "line '" + p.line->name + "': fixture " +
                                         std::to_string(p.fixtures[i]) + " outside universe, dropped"});
                continue;
            }
            fx2::FixtureCtx c;
            c.fixtureId = p.fixtures[i];
            c.index = cl.ctx.size();
            c.count = p.fixtures.size();
            if (!p.assignments.empty()) c.explicitPhase = p.assignments[i].phase;
            cl.ctx.push_back(c);
            cl.scatter.push_back(static_cast<std::size_t>(it - cooked.fixtureIds_.begin()));
            cl.delays.push_back(p.assignments.empty() ? 0.0 : p.assignments[i].delaySec);
        }
        if (cl.ctx.empty()) {
            result.issues.push_back({true, "line '" + p.line->name + "': no fixtures in universe"});
            continue;
        }
        for (auto& c : cl.ctx) c.count = cl.ctx.size();
        cl.bounds = fx2::SelectionBounds::compute(cl.ctx);
        cl.rate = p.line->rate; cl.size = p.line->size;
        cl.opacity = clamp01(p.line->opacity);
        cl.fadeSec = std::max(0.0, p.line->fadeSec);
        cl.delaySec = std::max(0.0, p.line->delaySec);
        cl.fadeOutSec = std::max(0.0, p.line->fadeOutSec);
        cl.rateMasterId = p.line->rateMasterId;
        cl.sizeMasterId = p.line->sizeMasterId;
        maxRows = std::max(maxRows, cl.ctx.size());
        maxAttrs = std::max(maxAttrs, lineAttrs.size());
        cooked.lines_.push_back(std::move(cl));
    }
    cooked.scratchBase_.assign(maxRows * maxAttrs, 0.0);
    cooked.scratchOut_.assign(maxRows * maxAttrs, 0.0);
    result.ok = !cooked.lines_.empty() || r.lines.empty();
    if (ctx.strict && fx2::hasErrors(result.issues)) {
        result.ok = false;
        result.cooked = CookedRecipe{};
    }
    return result;
}

double CookedRecipe::lineGain(std::size_t i) const noexcept {
    return i < lines_.size() ? lines_[i].gain : 0.0;
}
double CookedRecipe::linePhase(std::size_t i) const noexcept {
    return i < lines_.size() ? lines_[i].phase : 0.0;
}
void CookedRecipe::activate() noexcept {
    active_ = true; releasing_ = false; elapsed_ = 0.0; releaseElapsed_ = 0.0;
    for (auto& l : lines_) { l.gain = 0.0; l.releaseFactor = 1.0; }
}
void CookedRecipe::deactivate() noexcept {
    if (active_) { releasing_ = true; releaseElapsed_ = 0.0; }
    active_ = false;
}
void CookedRecipe::restartPhases() noexcept { syncPhases(0.0); }
void CookedRecipe::syncPhases(double phase) noexcept {
    for (auto& l : lines_) l.phase = fx2::wrapPhase(phase);
}
namespace {
double envelope(double elapsed, double delay, double fade) noexcept {
    if (elapsed <= delay) return 0.0;
    if (fade <= 0) return 1.0;
    return clamp01((elapsed - delay) / fade);
}
} // namespace
void CookedRecipe::evaluate(std::span<const double> base, std::span<double> out,
                            double dtSec, double hz, const MasterBank* masters) noexcept {
    const double dt = std::max(0.0, dtSec);
    if (active_ || releasing_) elapsed_ += dt;
    if (releasing_) releaseElapsed_ += dt;
    for (auto& l : lines_) {
        const double rate = masters ? masters->effectiveRate(l.rate, l.rateMasterId) : l.rate;
        if (active_ || releasing_)
            l.phase = fx2::wrapPhase(l.phase + dt * hz * rate);
        const double fadeOut = l.fadeOutSec > 0 ? l.fadeOutSec : l.fadeSec;
        l.releaseFactor = releasing_
            ? (fadeOut <= 0 ? 0.0 : clamp01(1.0 - releaseElapsed_ / fadeOut)) : 1.0;
        l.gain = envelope(elapsed_, l.delaySec, l.fadeSec) * l.releaseFactor;
        if (releasing_ && l.releaseFactor <= 0) l.gain = 0.0;
    }
    if (releasing_ && std::all_of(lines_.begin(), lines_.end(),
                                  [](const CookedLine& l) { return l.releaseFactor <= 0; }))
        releasing_ = false;
    render(base, out, masters, false, 0.0);
}
void CookedRecipe::evaluateAtPhase(std::span<const double> base, std::span<double> out,
                                   double cyclePhase, const MasterBank* masters) const noexcept {
    render(base, out, masters, true, cyclePhase);
}
void CookedRecipe::render(std::span<const double> base, std::span<double> out,
                          const MasterBank* masters, bool previewMode,
                          double cyclePhase) const noexcept {
    const std::size_t na = attrs_.size(), nf = fixtureIds_.size();
    const std::size_t cells = std::min({na * nf, base.size(), out.size()});
    for (std::size_t i = 0; i < cells; ++i) out[i] = base[i];
    if (na == 0 || cells < na * nf) return;
    for (const auto& l : lines_) {
        if (l.opacity <= 0) continue;
        if (!previewMode && l.gain <= 0 && l.releaseFactor <= 0) continue;
        const std::size_t rows = l.ctx.size(), la = l.attrMap.size();
        if (rows * la > scratchBase_.size()) continue;
        for (std::size_t r = 0; r < rows; ++r)
            for (std::size_t j = 0; j < la; ++j)
                scratchBase_[r * la + j] = out[l.scatter[r] * na + l.attrMap[j]];
        const double rate = masters ? masters->effectiveRate(l.rate, l.rateMasterId) : l.rate;
        const double size = masters ? masters->effectiveSize(l.size, l.sizeMasterId)
                                    : std::max(0.0, l.size);
        const double phase = previewMode ? cyclePhase * rate : l.phase;
        l.compiled.evaluateBatch(l.ctx, l.bounds,
                                 std::span<const double>(scratchBase_.data(), rows * la),
                                 std::span<double>(scratchOut_.data(), rows * la),
                                 phase, size);
        for (std::size_t r = 0; r < rows; ++r) {
            double rowGain = 1.0;
            if (!previewMode) {
                rowGain = envelope(elapsed_, l.delaySec + l.delays[r], l.fadeSec) *
                          l.releaseFactor;
                if (rowGain <= 0) continue;
            }
            const double mixAmt = l.opacity * rowGain;
            for (std::size_t j = 0; j < la; ++j) {
                double& cell = out[l.scatter[r] * na + l.attrMap[j]];
                cell = clamp01(cell + (scratchOut_[r * la + j] - cell) * mixAmt);
            }
        }
    }
}

// ------------------------------------------------------------------ AI hooks
FormSuggestion suggestForm(std::string_view intent, double energy01, double bpm,
                           std::size_t fixtureCount, const fx2::TeachLog* teach) {
    FormSuggestion s;
    const std::string text = lower(intent);
    auto has = [&](std::initializer_list<const char*> words) {
        for (const char* w : words) if (text.find(w) != std::string::npos) return true;
        return false;
    };
    const double energy = clamp01(energy01);
    if (has({"rainbow", "colour", "color", "pride"})) {
        s.kind = FormKind::Rainbow; s.rationale = "colour intent -> rainbow tracks";
    } else if (has({"strobe", "flash", "blink"})) {
        s.kind = FormKind::StrobePulse; s.params.attributeX = attr::Dimmer;
        s.params.width = 0.12; s.rationale = "strobe intent -> narrow pulse";
    } else if (has({"twinkle", "sparkle", "stars"})) {
        s.kind = FormKind::Twinkle; s.params.attributeX = attr::Dimmer;
        s.rationale = "sparkle intent -> twinkle noise";
    } else if (has({"chase", "run", "pulse"})) {
        s.kind = FormKind::Chase; s.params.attributeX = attr::Dimmer;
        s.rationale = "chase intent -> dimmer chase";
    } else if (has({"eight", "infinity", "figure"})) {
        s.kind = FormKind::FigureEight; s.rationale = "figure-eight intent";
    } else if (has({"sweep", "fan", "line"})) {
        s.kind = FormKind::LineSweep; s.rationale = "sweep intent -> line sweep";
    } else if (has({"bounce", "jump", "energy", "party"})) {
        s.kind = FormKind::Bounce; s.rationale = "high-energy intent -> bounce";
    } else if (has({"sharp", "square", "box", "techno"})) {
        s.kind = FormKind::Square; s.rationale = "sharp intent -> square form";
    } else if (has({"organic", "random", "wander"})) {
        s.kind = FormKind::RandomWalk; s.rationale = "organic intent -> random walk";
    } else {
        s.kind = FormKind::Circle; s.rationale = "default smooth movement -> circle";
    }
    s.params.sizeX = s.params.sizeY = 0.12 + 0.3 * energy;
    if (bpm > 140) s.params.points = 48;
    if (fixtureCount >= 16) { // big rigs read better in blocks/wings
        s.matricks.block = {2, 1, 1};
        s.matricks.wings = {1, 0, 0};
        s.rationale += "; blocks of 2 + wings for a large selection";
    } else if (fixtureCount >= 4) {
        s.rationale += "; selection spread";
    }
    s.confidence = clamp01(0.55 + 0.3 * energy + (teach ? teach->bias() : 0.0));
    return s;
}
std::string explain(const Matricks& m) {
    std::ostringstream o;
    o << "MATricks '" << m.name << "': block " << m.block[0] << 'x' << m.block[1] << 'x'
      << m.block[2] << ", group " << m.group[0] << 'x' << m.group[1] << 'x' << m.group[2]
      << ", wings " << m.wings[0] << 'x' << m.wings[1] << 'x' << m.wings[2]
      << ", phase X " << m.phaseFrom[0] << "->" << m.phaseTo[0]
      << " Y " << m.phaseFrom[1] << "->" << m.phaseTo[1]
      << (m.shuffle ? ", shuffled" : "") << (m.transposeXY ? ", transposed" : "") << '.';
    return o.str();
}
std::string explain(const Recipe& r) {
    std::ostringstream o;
    o << "Recipe '" << r.name << "' with " << r.lines.size() << " line(s):";
    for (const auto& l : r.lines) {
        o << "\n- " << l.name << " [";
        o << (l.kind == LineKind::PhaserPreset ? "preset " + l.refName
              : l.kind == LineKind::Form
                    ? "form " + std::string(l.refName.empty() ? formName(l.form)
                                                              : std::string_view(l.refName))
                    : "static values");
        o << "] -> " << (l.groupName.empty()
                             ? std::to_string(l.fixtureIds.size()) + " fixture(s)"
                             : "group " + l.groupName)
          << ", rate x" << l.rate << ", size x" << l.size << ", opacity " << l.opacity
          << (l.enabled ? "" : ", disabled") << (l.solo ? ", solo" : "")
          << (l.useMatricks ? ", " + explain(l.matricks) : "") << '.';
    }
    return o.str();
}
bool preview(const CookedRecipe& cooked, std::span<const double> base, int samples,
             std::vector<fx2::AttrStats>& stats, std::span<double> frames) {
    const std::size_t nf = cooked.fixtureIds().size(), na = cooked.attributes().size();
    if (samples <= 0 || nf == 0 || na == 0 || base.size() < nf * na) return false;
    stats.assign(na, {});
    for (std::size_t a = 0; a < na; ++a) {
        stats[a].attribute = cooked.attributes()[a];
        stats[a].min = 1e30; stats[a].max = -1e30; stats[a].mean = 0;
    }
    std::vector<double> frame(nf * na);
    const bool wantFrames = frames.size() >= static_cast<std::size_t>(samples) * nf * na;
    for (int s = 0; s < samples; ++s) {
        cooked.evaluateAtPhase(base, frame, static_cast<double>(s) / samples);
        if (wantFrames)
            std::copy(frame.begin(), frame.end(),
                      frames.begin() + static_cast<long long>(s) * nf * na);
        for (std::size_t f = 0; f < nf; ++f)
            for (std::size_t a = 0; a < na; ++a) {
                const double v = frame[f * na + a];
                stats[a].min = std::min(stats[a].min, v);
                stats[a].max = std::max(stats[a].max, v);
                stats[a].mean += v;
            }
    }
    for (auto& st : stats) {
        st.mean /= static_cast<double>(samples) * nf;
        st.mean = clampd(st.mean, st.min, st.max); // summation epsilon
    }
    return true;
}

} // namespace lumen::fx4
