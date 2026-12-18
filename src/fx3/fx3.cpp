// LUMEN fx3 implementation — see include/lumen/fx3/fx3.hpp.
#include "lumen/fx3/fx3.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace lumen::fx3 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clampd(double v, double lo, double hi) noexcept { return std::clamp(v, lo, hi); }
std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
// Percent-escape for text format (keeps [A-Za-z0-9._-] literal).
std::string esc(std::string_view s) {
    std::string r;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '.' || c == '_' || c == '-') r += static_cast<char>(c);
        else { char buf[4]; std::snprintf(buf, sizeof buf, "%%%02X", c); r += buf; }
    }
    return r;
}
std::string unesc(std::string_view s) {
    std::string r;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0'
                : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
            int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
            if (hi >= 0 && lo >= 0) { r += static_cast<char>(hi * 16 + lo); i += 2; continue; }
        }
        r += s[i];
    }
    return r;
}
std::string num(double v) { char b[40]; std::snprintf(b, sizeof b, "%.9g", v); return b; }
bool parseNum(std::string_view s, double& out) {
    try { std::size_t n = 0; out = std::stod(std::string(s), &n); return n == s.size(); }
    catch (...) { return false; }
}
std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> r; std::size_t i = 0;
    while (i <= s.size()) {
        std::size_t j = s.find(sep, i);
        if (j == std::string_view::npos) j = s.size();
        r.emplace_back(s.substr(i, j - i));
        if (j == s.size()) break;
        i = j + 1;
    }
    return r;
}
std::uint32_t hash32(std::uint32_t x) noexcept {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x;
}
} // namespace

double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }
double wrap01(double v) noexcept { double f = v - std::floor(v); return f >= 1.0 ? 0.0 : f; }

std::string_view attributeName(AttributeId id) noexcept {
    switch (id) {
        case attr::Dimmer: return "Dimmer"; case attr::Pan: return "Pan";
        case attr::Tilt: return "Tilt"; case attr::Red: return "Red";
        case attr::Green: return "Green"; case attr::Blue: return "Blue";
        case attr::White: return "White"; case attr::Amber: return "Amber";
        case attr::Uv: return "UV"; case attr::Zoom: return "Zoom";
        case attr::Focus: return "Focus"; case attr::Iris: return "Iris";
        case attr::Frost: return "Frost"; case attr::Strobe: return "Strobe";
        case attr::Gobo: return "Gobo"; case attr::ColorWheel: return "ColorWheel";
        case attr::Cto: return "CTO"; default: return "Custom";
    }
}

// --------------------------------------------------------------------- colour
Hsv rgbToHsv(Rgba c) noexcept {
    double mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b}), d = mx - mn;
    Hsv o; o.v = mx; o.s = mx <= 0 ? 0 : d / mx;
    if (d <= 1e-12) { o.h = 0; return o; }
    if (mx == c.r) o.h = 60 * std::fmod((c.g - c.b) / d, 6.0);
    else if (mx == c.g) o.h = 60 * ((c.b - c.r) / d + 2);
    else o.h = 60 * ((c.r - c.g) / d + 4);
    if (o.h < 0) o.h += 360;
    return o;
}
Rgba hsvToRgb(Hsv c, double alpha) noexcept {
    double h = std::fmod(std::fmod(c.h, 360.0) + 360.0, 360.0);
    double s = clamp01(c.s), v = clamp01(c.v);
    double ch = v * s, x = ch * (1 - std::abs(std::fmod(h / 60, 2.0) - 1)), m = v - ch;
    Rgba o; o.a = alpha;
    if (h < 60) { o.r = ch; o.g = x; } else if (h < 120) { o.r = x; o.g = ch; }
    else if (h < 180) { o.g = ch; o.b = x; } else if (h < 240) { o.g = x; o.b = ch; }
    else if (h < 300) { o.r = x; o.b = ch; } else { o.r = ch; o.b = x; }
    o.r += m; o.g += m; o.b += m;
    return o;
}
Rgba lerpColor(Rgba a, Rgba b, double t) noexcept {
    t = clamp01(t);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

void Palette::setStops(std::vector<PaletteStop> stops) {
    for (auto& s : stops) {
        s.pos = clamp01(s.pos);
        s.color = {clamp01(s.color.r), clamp01(s.color.g), clamp01(s.color.b), clamp01(s.color.a)};
    }
    std::sort(stops.begin(), stops.end(),
              [](const PaletteStop& a, const PaletteStop& b) { return a.pos < b.pos; });
    stops_ = std::move(stops);
}
Rgba Palette::sample(double t) const noexcept {
    if (stops_.empty()) return {};
    t = clamp01(t);
    if (t <= stops_.front().pos) return stops_.front().color;
    if (t >= stops_.back().pos) return stops_.back().color;
    for (std::size_t i = 1; i < stops_.size(); ++i) {
        if (t <= stops_[i].pos) {
            double span = stops_[i].pos - stops_[i - 1].pos;
            double f = span <= 1e-12 ? 0 : (t - stops_[i - 1].pos) / span;
            return lerpColor(stops_[i - 1].color, stops_[i].color, f);
        }
    }
    return stops_.back().color;
}
Palette Palette::rainbow() {
    std::vector<PaletteStop> s;
    for (int i = 0; i <= 6; ++i) s.push_back({i / 6.0, hsvToRgb({i * 60.0, 1, 1})});
    return Palette(std::move(s));
}
Palette Palette::ember() {
    return Palette({{0, {0, 0, 0, 1}}, {0.35, {0.8, 0.08, 0, 1}},
                    {0.7, {1, 0.55, 0.05, 1}}, {1, {1, 0.95, 0.85, 1}}});
}
Palette Palette::ice() {
    return Palette({{0, {0, 0, 0.05, 1}}, {0.4, {0, 0.25, 0.9, 1}},
                    {0.75, {0.1, 0.85, 1, 1}}, {1, {0.95, 1, 1, 1}}});
}
Palette Palette::mono(Rgba c) { return Palette({{0, {0, 0, 0, c.a}}, {1, c}}); }

// --------------------------------------------------------------------- bitmap
void Bitmap::resize(int w, int h, Rgba fill) {
    w = std::clamp(w, 0, 1024); h = std::clamp(h, 0, 1024);
    std::vector<Rgba> next(static_cast<std::size_t>(w) * h, fill);
    for (int y = 0; y < std::min(h, h_); ++y)
        for (int x = 0; x < std::min(w, w_); ++x)
            next[static_cast<std::size_t>(y) * w + x] = px_[static_cast<std::size_t>(y) * w_ + x];
    w_ = w; h_ = h; px_ = std::move(next);
}
void Bitmap::clear(Rgba fill) { std::fill(px_.begin(), px_.end(), fill); }
bool Bitmap::set(int x, int y, Rgba c) noexcept {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return false;
    px_[static_cast<std::size_t>(y) * w_ + x] =
        {clamp01(c.r), clamp01(c.g), clamp01(c.b), clamp01(c.a)};
    return true;
}
Rgba Bitmap::get(int x, int y) const noexcept {
    if (!valid()) return {};
    x = std::clamp(x, 0, w_ - 1); y = std::clamp(y, 0, h_ - 1);
    return px_[static_cast<std::size_t>(y) * w_ + x];
}
int Bitmap::paintRect(int x, int y, int w, int h, Rgba c) {
    int n = 0;
    for (int yy = y; yy < y + h; ++yy)
        for (int xx = x; xx < x + w; ++xx) if (set(xx, yy, c)) ++n;
    return n;
}
int Bitmap::paintDisc(double cx, double cy, double radius, Rgba c) {
    int n = 0, r = static_cast<int>(std::ceil(std::abs(radius)));
    for (int y = static_cast<int>(cy) - r; y <= static_cast<int>(cy) + r; ++y)
        for (int x = static_cast<int>(cx) - r; x <= static_cast<int>(cx) + r; ++x)
            if (std::hypot(x - cx, y - cy) <= radius && set(x, y, c)) ++n;
    return n;
}
int Bitmap::floodFill(int x, int y, Rgba c, double tolerance) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return 0;
    Rgba target = get(x, y);
    auto near = [&](Rgba p) {
        return std::abs(p.r - target.r) <= tolerance && std::abs(p.g - target.g) <= tolerance &&
               std::abs(p.b - target.b) <= tolerance && std::abs(p.a - target.a) <= tolerance;
    };
    if (near(c) && tolerance < 0.5) { /* still paint, visited set prevents loop */ }
    std::vector<char> seen(px_.size(), 0);
    std::vector<std::pair<int, int>> stack{{x, y}};
    int n = 0;
    while (!stack.empty()) {
        auto [cx, cy] = stack.back(); stack.pop_back();
        if (cx < 0 || cy < 0 || cx >= w_ || cy >= h_) continue;
        std::size_t i = static_cast<std::size_t>(cy) * w_ + cx;
        if (seen[i] || !near(px_[i])) continue;
        seen[i] = 1; px_[i] = {clamp01(c.r), clamp01(c.g), clamp01(c.b), clamp01(c.a)}; ++n;
        stack.emplace_back(cx + 1, cy); stack.emplace_back(cx - 1, cy);
        stack.emplace_back(cx, cy + 1); stack.emplace_back(cx, cy - 1);
    }
    return n;
}
void Bitmap::flipHorizontal() noexcept {
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_ / 2; ++x)
            std::swap(px_[static_cast<std::size_t>(y) * w_ + x],
                      px_[static_cast<std::size_t>(y) * w_ + (w_ - 1 - x)]);
}
void Bitmap::flipVertical() noexcept {
    for (int y = 0; y < h_ / 2; ++y)
        for (int x = 0; x < w_; ++x)
            std::swap(px_[static_cast<std::size_t>(y) * w_ + x],
                      px_[static_cast<std::size_t>(h_ - 1 - y) * w_ + x]);
}
void Bitmap::rotate90(bool clockwise) {
    if (!valid()) return;
    Bitmap out(h_, w_);
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_; ++x)
            out.set(clockwise ? h_ - 1 - y : y, clockwise ? x : w_ - 1 - x, get(x, y));
    *this = std::move(out);
}
void Bitmap::invert() noexcept {
    for (auto& p : px_) { p.r = 1 - p.r; p.g = 1 - p.g; p.b = 1 - p.b; }
}
void Bitmap::grayscale() noexcept {
    for (auto& p : px_) { double l = p.luminance(); p.r = p.g = p.b = l; }
}
void Bitmap::threshold(double level) noexcept {
    for (auto& p : px_) { double v = p.luminance() >= level ? 1 : 0; p.r = p.g = p.b = v; }
}
void Bitmap::adjust(double brightness, double contrast, double gamma) noexcept {
    double g = gamma > 1e-6 ? gamma : 1.0;
    auto f = [&](double v) {
        v = (v - 0.5) * contrast + 0.5 + brightness;
        return clamp01(std::pow(clamp01(v), g));
    };
    for (auto& p : px_) { p.r = f(p.r); p.g = f(p.g); p.b = f(p.b); }
}
namespace {
double wrapCoord(double t, int size, WrapMode mode, bool& outside) noexcept {
    // t in pixel-centre coordinates: pixel i centre at i.
    outside = false;
    switch (mode) {
        case WrapMode::Clamp: return clampd(t, 0, size - 1);
        case WrapMode::Wrap: {
            double m = std::fmod(t, static_cast<double>(size));
            return m < 0 ? m + size : m;
        }
        case WrapMode::Mirror: {
            if (size <= 1) return 0;
            double period = 2.0 * (size - 1);
            double m = std::fmod(t, period); if (m < 0) m += period;
            return m <= size - 1 ? m : period - m;
        }
        case WrapMode::Transparent:
            outside = t < 0 || t > size - 1;
            return clampd(t, 0, size - 1);
    }
    return t;
}
} // namespace
Rgba Bitmap::sample(double u, double v, WrapMode wrap, SampleMode mode) const noexcept {
    if (!valid()) return {0, 0, 0, 0};
    // Wrap in uv space first: u=0 is the first pixel centre, u=1 the last.
    auto wrapUv = [&](double t, bool& outside) {
        outside = false;
        if (t >= 0.0 && t <= 1.0) return t; // edges are pixel centres, incl. wrap
        switch (wrap) {
            case WrapMode::Clamp: return clamp01(t);
            case WrapMode::Wrap: return wrap01(t);
            case WrapMode::Mirror: {
                double m = t - 2.0 * std::floor(t * 0.5);
                return m <= 1.0 ? m : 2.0 - m;
            }
            case WrapMode::Transparent:
                outside = t < 0.0 || t > 1.0;
                return clamp01(t);
        }
        return t;
    };
    bool outX = false, outY = false;
    double px = wrapUv(u, outX) * (w_ - 1);
    double py = wrapUv(v, outY) * (h_ - 1);
    if (outX || outY) return {0, 0, 0, 0};
    // Interior fast path (the common case): no wrap fix-ups needed.
    if (px >= 0.0 && px < w_ - 1 && py >= 0.0 && py < h_ - 1) {
        const Rgba* pxData = px_.data();
        if (mode == SampleMode::Nearest)
            return pxData[static_cast<std::size_t>(std::lround(py)) * w_ +
                          static_cast<std::size_t>(std::lround(px))];
        int x0 = static_cast<int>(px), y0 = static_cast<int>(py); // px,py >= 0
        double fx = px - x0, fy = py - y0;
        const Rgba* row0 = pxData + static_cast<std::size_t>(y0) * w_ + x0;
        const Rgba* row1 = row0 + w_;
        auto mix = [&](double a, double b, double c, double d) {
            double top = a + (b - a) * fx, bot = c + (d - c) * fx;
            return top + (bot - top) * fy;
        };
        return {mix(row0[0].r, row0[1].r, row1[0].r, row1[1].r),
                mix(row0[0].g, row0[1].g, row1[0].g, row1[1].g),
                mix(row0[0].b, row0[1].b, row1[0].b, row1[1].b),
                mix(row0[0].a, row0[1].a, row1[0].a, row1[1].a)};
    }
    auto at = [&](int x, int y) {
        if (x >= 0 && x < w_ && y >= 0 && y < h_)
            return px_[static_cast<std::size_t>(y) * w_ + x];
        bool ox = false, oy = false;
        int wx = static_cast<int>(std::lround(wrapCoord(x, w_, wrap, ox)));
        int wy = static_cast<int>(std::lround(wrapCoord(y, h_, wrap, oy)));
        if (ox || oy) return Rgba{0, 0, 0, 0};
        return px_[static_cast<std::size_t>(wy) * w_ + wx];
    };
    if (mode == SampleMode::Nearest)
        return at(static_cast<int>(std::lround(px)), static_cast<int>(std::lround(py)));
    int x0 = static_cast<int>(std::floor(px)), y0 = static_cast<int>(std::floor(py));
    double fx = px - x0, fy = py - y0;
    Rgba c00 = at(x0, y0), c10 = at(x0 + 1, y0), c01 = at(x0, y0 + 1), c11 = at(x0 + 1, y0 + 1);
    auto mix = [&](double a, double b, double c, double d) {
        double top = a + (b - a) * fx, bot = c + (d - c) * fx;
        return top + (bot - top) * fy;
    };
    return {mix(c00.r, c10.r, c01.r, c11.r), mix(c00.g, c10.g, c01.g, c11.g),
            mix(c00.b, c10.b, c01.b, c11.b), mix(c00.a, c10.a, c01.a, c11.a)};
}
Bitmap Bitmap::resized(int w, int h, SampleMode mode) const {
    Bitmap out(std::max(1, w), std::max(1, h));
    for (int y = 0; y < out.h_; ++y)
        for (int x = 0; x < out.w_; ++x)
            out.set(x, y, sample((x + 0.5) / out.w_, (y + 0.5) / out.h_, WrapMode::Clamp, mode));
    return out;
}
Bitmap Bitmap::blurred(int radius) const {
    if (!valid() || radius <= 0) return *this;
    Bitmap out(w_, h_);
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_; ++x) {
            Rgba acc{}; int n = 0;
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) {
                    Rgba p = get(x + dx, y + dy);
                    acc.r += p.r; acc.g += p.g; acc.b += p.b; acc.a += p.a; ++n;
                }
            out.set(x, y, {acc.r / n, acc.g / n, acc.b / n, acc.a / n});
        }
    return out;
}
Bitmap Bitmap::solid(int w, int h, Rgba c) { return Bitmap(w, h, c); }
Bitmap Bitmap::gradient(int w, int h, Rgba from, Rgba to, double angleDeg) {
    Bitmap b(w, h);
    double a = angleDeg * kPi / 180, dx = std::cos(a), dy = std::sin(a);
    for (int y = 0; y < b.h_; ++y)
        for (int x = 0; x < b.w_; ++x) {
            double u = b.w_ > 1 ? static_cast<double>(x) / (b.w_ - 1) : 0;
            double v = b.h_ > 1 ? static_cast<double>(y) / (b.h_ - 1) : 0;
            double t = clamp01(0.5 + (u - 0.5) * dx + (v - 0.5) * dy);
            b.set(x, y, lerpColor(from, to, t));
        }
    return b;
}
Bitmap Bitmap::checker(int w, int h, int cellsX, int cellsY, Rgba a, Rgba bb) {
    Bitmap b(w, h);
    cellsX = std::max(1, cellsX); cellsY = std::max(1, cellsY);
    for (int y = 0; y < b.h_; ++y)
        for (int x = 0; x < b.w_; ++x) {
            int cx = x * cellsX / std::max(1, b.w_), cy = y * cellsY / std::max(1, b.h_);
            b.set(x, y, (cx + cy) % 2 == 0 ? a : bb);
        }
    return b;
}
Bitmap Bitmap::bars(int w, int h, int count, bool vertical, const Palette& pal) {
    Bitmap b(w, h); count = std::max(1, count);
    for (int y = 0; y < b.h_; ++y)
        for (int x = 0; x < b.w_; ++x) {
            double t = vertical ? (b.w_ > 1 ? static_cast<double>(x) / (b.w_ - 1) : 0)
                                : (b.h_ > 1 ? static_cast<double>(y) / (b.h_ - 1) : 0);
            int idx = std::min(count - 1, static_cast<int>(t * count));
            b.set(x, y, pal.sample(count > 1 ? static_cast<double>(idx) / (count - 1) : 0.5));
        }
    return b;
}
Bitmap Bitmap::radial(int w, int h, const Palette& pal, bool rings, int ringCount) {
    Bitmap b(w, h);
    for (int y = 0; y < b.h_; ++y)
        for (int x = 0; x < b.w_; ++x) {
            double u = b.w_ > 1 ? static_cast<double>(x) / (b.w_ - 1) - 0.5 : 0;
            double v = b.h_ > 1 ? static_cast<double>(y) / (b.h_ - 1) - 0.5 : 0;
            double d = clamp01(std::hypot(u, v) * 2);
            double t = rings ? wrap01(d * std::max(1, ringCount)) : d;
            b.set(x, y, pal.sample(t));
        }
    return b;
}
Bitmap Bitmap::frame(int w, int h, int thickness, Rgba c, Rgba bg) {
    Bitmap b(w, h, bg);
    for (int y = 0; y < b.h_; ++y)
        for (int x = 0; x < b.w_; ++x)
            if (x < thickness || y < thickness || x >= b.w_ - thickness || y >= b.h_ - thickness)
                b.set(x, y, c);
    return b;
}
Bitmap Bitmap::cross(int w, int h, int thickness, Rgba c, Rgba bg) {
    Bitmap b(w, h, bg);
    int cx = b.w_ / 2, cy = b.h_ / 2, t = std::max(1, thickness);
    b.paintRect(cx - t / 2, 0, t, b.h_, c);
    b.paintRect(0, cy - t / 2, b.w_, t, c);
    return b;
}
Bitmap Bitmap::noise(int w, int h, std::uint32_t seed, bool colour) {
    Bitmap b(w, h);
    for (int y = 0; y < b.h_; ++y)
        for (int x = 0; x < b.w_; ++x) {
            auto rnd = [&](std::uint32_t salt) {
                return hash32(seed ^ salt ^ (static_cast<std::uint32_t>(x) * 2654435761u) ^
                              (static_cast<std::uint32_t>(y) * 40503u)) / 4294967295.0;
            };
            if (colour) b.set(x, y, {rnd(1), rnd(2), rnd(3), 1});
            else { double v = rnd(0); b.set(x, y, {v, v, v, 1}); }
        }
    return b;
}
Bitmap Bitmap::plasma(int w, int h, double scale, const Palette& pal) {
    Bitmap b(w, h);
    for (int y = 0; y < b.h_; ++y)
        for (int x = 0; x < b.w_; ++x) {
            double u = b.w_ > 1 ? static_cast<double>(x) / (b.w_ - 1) : 0;
            double v = b.h_ > 1 ? static_cast<double>(y) / (b.h_ - 1) : 0;
            double s = std::sin(u * scale * kPi) + std::sin(v * scale * kPi) +
                       std::sin((u + v) * scale * 0.7 * kPi) +
                       std::sin(std::hypot(u - 0.5, v - 0.5) * scale * 2 * kPi);
            b.set(x, y, pal.sample(0.5 + s / 8));
        }
    return b;
}
std::string Bitmap::toPpm() const {
    std::ostringstream o;
    o << "P3\n" << w_ << ' ' << h_ << "\n255\n";
    for (int y = 0; y < h_; ++y) {
        for (int x = 0; x < w_; ++x) {
            Rgba p = get(x, y);
            o << static_cast<int>(std::lround(clamp01(p.r) * 255)) << ' '
              << static_cast<int>(std::lround(clamp01(p.g) * 255)) << ' '
              << static_cast<int>(std::lround(clamp01(p.b) * 255)) << (x + 1 == w_ ? '\n' : ' ');
        }
    }
    return o.str();
}
bool Bitmap::fromPpm(std::string_view text, Bitmap& out, std::string* error) {
    // Tokenize, skipping # comments.
    std::vector<std::string> tok;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == '#') { while (i < text.size() && text[i] != '\n') ++i; continue; }
        if (std::isspace(static_cast<unsigned char>(text[i]))) { ++i; continue; }
        std::size_t j = i;
        while (j < text.size() && !std::isspace(static_cast<unsigned char>(text[j])) && text[j] != '#') ++j;
        tok.emplace_back(text.substr(i, j - i)); i = j;
    }
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (tok.size() < 4 || tok[0] != "P3") return fail("not a P3 PPM");
    int w = 0, h = 0, maxv = 0;
    try { w = std::stoi(tok[1]); h = std::stoi(tok[2]); maxv = std::stoi(tok[3]); }
    catch (...) { return fail("bad PPM header"); }
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || maxv <= 0) return fail("bad PPM size");
    if (tok.size() < 4 + static_cast<std::size_t>(w) * h * 3) return fail("truncated PPM");
    Bitmap b(w, h);
    std::size_t k = 4;
    try {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double r = std::stod(tok[k++]) / maxv, g = std::stod(tok[k++]) / maxv,
                       bl = std::stod(tok[k++]) / maxv;
                b.set(x, y, {r, g, bl, 1});
            }
    } catch (...) { return fail("bad PPM pixel"); }
    out = std::move(b);
    return true;
}
std::string Bitmap::toHex() const {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string r; r.reserve(px_.size() * 8);
    for (Rgba p : px_)
        for (double v : {p.r, p.g, p.b, p.a}) {
            int byte = static_cast<int>(std::lround(clamp01(v) * 255));
            r += kHex[byte >> 4]; r += kHex[byte & 15];
        }
    return r;
}
bool Bitmap::fromHex(int w, int h, std::string_view hex) {
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024) return false;
    if (hex.size() != static_cast<std::size_t>(w) * h * 8) return false;
    auto val = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10
             : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    };
    Bitmap b(w, h);
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
        double ch[4];
        for (int c = 0; c < 4; ++c) {
            int hi = val(hex[i * 8 + c * 2]), lo = val(hex[i * 8 + c * 2 + 1]);
            if (hi < 0 || lo < 0) return false;
            ch[c] = (hi * 16 + lo) / 255.0;
        }
        b.px_[i] = {ch[0], ch[1], ch[2], ch[3]};
    }
    *this = std::move(b);
    return true;
}

// --------------------------------------------------------------- bitmap effect
StageBounds StageBounds::compute(std::span<const FixturePoint> f) noexcept {
    StageBounds b;
    if (f.empty()) return b;
    b.minX = b.maxX = f[0].x; b.minY = b.maxY = f[0].y;
    for (const auto& p : f) {
        b.minX = std::min(b.minX, p.x); b.maxX = std::max(b.maxX, p.x);
        b.minY = std::min(b.minY, p.y); b.maxY = std::max(b.maxY, p.y);
    }
    b.centreX = (b.minX + b.maxX) / 2; b.centreY = (b.minY + b.maxY) / 2;
    for (const auto& p : f)
        b.maxRadius = std::max(b.maxRadius, std::hypot(p.x - b.centreX, p.y - b.centreY));
    return b;
}
void fixtureUv(const FixturePoint& f, const StageBounds& b, CoordMode mode,
               double& u, double& v) noexcept {
    switch (mode) {
        case CoordMode::PixelGrid:
            u = f.cols > 1 ? static_cast<double>(f.col) / (f.cols - 1) : 0.5;
            v = f.rows > 1 ? static_cast<double>(f.row) / (f.rows - 1) : 0.5;
            break;
        case CoordMode::StageXY:
            u = b.maxX > b.minX ? (f.x - b.minX) / (b.maxX - b.minX) : 0.5;
            v = b.maxY > b.minY ? (f.y - b.minY) / (b.maxY - b.minY) : 0.5;
            break;
        case CoordMode::Selection1D:
            u = f.count > 1 ? static_cast<double>(f.index) / static_cast<double>(f.count - 1) : 0.5;
            v = 0.5;
            break;
        case CoordMode::Radial: {
            double dx = f.x - b.centreX, dy = f.y - b.centreY;
            u = wrap01(std::atan2(dy, dx) / (2 * kPi));
            v = b.maxRadius > 1e-9 ? clamp01(std::hypot(dx, dy) / b.maxRadius) : 0;
            break;
        }
    }
}
namespace {
// Per-(effect, phase) constants hoisted out of the per-fixture loop:
// rotation trig, zoom pulse, ping-pong/scroll offsets, inverse scale.
// Stateless value type, so const evaluate() stays thread-safe.
struct PreparedBitmap {
    const BitmapEffect* fx = nullptr;
    double invSx = 1, invSy = 1, cs = 1, sn = 0, offX = 0, offY = 0;
    bool hasRot = false;
    [[nodiscard]] Rgba sample(const FixturePoint& f, const StageBounds& b) const noexcept {
        const BitmapEffect& e = *fx;
        double u = 0.5, v = 0.5;
        fixtureUv(f, b, e.coords, u, v);
        u = u * e.transform.tileX; v = v * e.transform.tileY;
        double du = (u - e.transform.anchorX) * invSx;
        double dv = (v - e.transform.anchorY) * invSy;
        double ru = du, rv = dv;
        if (hasRot) { ru = du * cs + dv * sn; rv = -du * sn + dv * cs; }
        double bu = e.transform.anchorX + ru + offX;
        double bv = e.transform.anchorY + rv + offY;
        if (e.transform.flipX) bu = 1 - bu;
        if (e.transform.flipY) bv = 1 - bv;
        Rgba c = e.bitmap.sample(bu, bv, e.wrap, e.sampling);
        // Grading.
        if (e.invert) { c.r = 1 - c.r; c.g = 1 - c.g; c.b = 1 - c.b; }
        if (e.threshold >= 0) {
            double t = c.luminance() >= e.threshold ? 1 : 0;
            c.r = c.g = c.b = t;
        }
        if (e.brightness != 0.0 || e.contrast != 1.0 || e.gamma != 1.0) {
            double g = e.gamma > 1e-6 ? e.gamma : 1.0;
            auto grade = [&](double x) {
                x = clamp01((x - 0.5) * e.contrast + 0.5 + e.brightness);
                return g == 1.0 ? x : clamp01(std::pow(x, g));
            };
            c.r = grade(c.r); c.g = grade(c.g); c.b = grade(c.b);
        }
        if (e.hueShiftDeg != 0 || e.saturation != 1.0) {
            Hsv hsv = rgbToHsv(c);
            hsv.h += e.hueShiftDeg;
            hsv.s = clamp01(hsv.s * e.saturation);
            c = hsvToRgb(hsv, c.a);
        }
        c.a = clamp01(c.a * e.alphaScale);
        return c;
    }
};
PreparedBitmap prepareBitmap(const BitmapEffect& e, double phase) noexcept {
    PreparedBitmap p;
    p.fx = &e;
    double ph = phase + e.phaseOffset;
    double anim = e.pingPong ? (1 - std::abs(1 - 2 * wrap01(ph))) : ph;
    double zoom = e.zoomPulse == 0.0 ? 1.0 : 1.0 + e.zoomPulse * std::sin(2 * kPi * ph);
    double sx = e.transform.scaleX * zoom, sy = e.transform.scaleY * zoom;
    if (std::abs(sx) < 1e-9) sx = 1e-9;
    if (std::abs(sy) < 1e-9) sy = 1e-9;
    p.invSx = 1.0 / sx; p.invSy = 1.0 / sy;
    double rotDeg = e.transform.rotationDeg + e.rotationPerCycle * anim;
    p.hasRot = rotDeg != 0.0;
    if (p.hasRot) {
        double rot = rotDeg * kPi / 180;
        p.cs = std::cos(rot); p.sn = std::sin(rot);
    }
    p.offX = e.transform.offsetX + e.scrollX * anim;
    p.offY = e.transform.offsetY + e.scrollY * anim;
    return p;
}
} // namespace
Rgba BitmapEffect::sampleAt(const FixturePoint& f, const StageBounds& b, double phase) const noexcept {
    return prepareBitmap(*this, phase).sample(f, b);
}
std::vector<AttributeId> BitmapEffect::attributeList() const {
    switch (mapping) {
        case MappingMode::Rgb: return {attr::Dimmer, attr::Red, attr::Green, attr::Blue};
        case MappingMode::Rgbw: return {attr::Dimmer, attr::Red, attr::Green, attr::Blue, attr::White};
        case MappingMode::LuminanceDimmer: case MappingMode::AlphaDimmer: return {attr::Dimmer};
        case MappingMode::PaletteGradient: case MappingMode::HueDimmer:
            return {attr::Dimmer, attr::Red, attr::Green, attr::Blue};
    }
    return {};
}
bool BitmapEffect::valueFor(AttributeId a, Rgba c, double& out) const noexcept {
    switch (mapping) {
        case MappingMode::Rgb:
            if (a == attr::Dimmer) out = c.a;
            else if (a == attr::Red) out = c.r;
            else if (a == attr::Green) out = c.g;
            else if (a == attr::Blue) out = c.b;
            else return false;
            return true;
        case MappingMode::Rgbw: {
            double w = std::min({c.r, c.g, c.b});
            if (a == attr::Dimmer) out = c.a;
            else if (a == attr::Red) out = c.r - w;
            else if (a == attr::Green) out = c.g - w;
            else if (a == attr::Blue) out = c.b - w;
            else if (a == attr::White) out = w;
            else return false;
            return true;
        }
        case MappingMode::LuminanceDimmer:
            if (a != attr::Dimmer) return false;
            out = clamp01(c.luminance() * c.a); return true;
        case MappingMode::AlphaDimmer:
            if (a != attr::Dimmer) return false;
            out = c.a; return true;
        case MappingMode::PaletteGradient: {
            Rgba p = palette.sample(c.luminance());
            if (a == attr::Dimmer) out = c.a;
            else if (a == attr::Red) out = p.r;
            else if (a == attr::Green) out = p.g;
            else if (a == attr::Blue) out = p.b;
            else return false;
            return true;
        }
        case MappingMode::HueDimmer: {
            Hsv hsv = rgbToHsv(c);
            Rgba pure = hsvToRgb({hsv.h, 1, 1}, c.a);
            if (a == attr::Dimmer) out = clamp01(hsv.v * c.a);
            else if (a == attr::Red) out = pure.r;
            else if (a == attr::Green) out = pure.g;
            else if (a == attr::Blue) out = pure.b;
            else return false;
            return true;
        }
    }
    return false;
}

// --------------------------------------------------------------------- layers
double blendValue(double base, double value, BlendMode mode, double opacity) noexcept {
    double o = clamp01(opacity);
    double blended = value;
    switch (mode) {
        case BlendMode::Replace: case BlendMode::Ltp: blended = value; break;
        case BlendMode::Add: blended = base + value; break;
        case BlendMode::Subtract: blended = base - value; break;
        case BlendMode::Multiply: blended = base * value; break;
        case BlendMode::Htp: blended = std::max(base, value); break;
        case BlendMode::Min: blended = std::min(base, value); break;
        case BlendMode::Screen: blended = 1 - (1 - base) * (1 - value); break;
    }
    return clamp01(base + (clamp01(blended) - base) * o);
}
std::string_view blendName(BlendMode m) noexcept {
    switch (m) {
        case BlendMode::Replace: return "replace"; case BlendMode::Add: return "add";
        case BlendMode::Subtract: return "subtract"; case BlendMode::Multiply: return "multiply";
        case BlendMode::Htp: return "htp"; case BlendMode::Min: return "min";
        case BlendMode::Ltp: return "ltp"; case BlendMode::Screen: return "screen";
    }
    return "replace";
}
bool blendFromName(std::string_view s, BlendMode& out) noexcept {
    std::string l = lower(s);
    for (auto m : {BlendMode::Replace, BlendMode::Add, BlendMode::Subtract, BlendMode::Multiply,
                   BlendMode::Htp, BlendMode::Min, BlendMode::Ltp, BlendMode::Screen})
        if (l == blendName(m)) { out = m; return true; }
    return false;
}
bool LayerMask::fixturePasses(const FixturePoint& f) const noexcept {
    switch (fixtures) {
        case FixtureMaskMode::All: return true;
        case FixtureMaskMode::Odd: return f.index % 2 == 0;  // 1st,3rd,... in selection
        case FixtureMaskMode::Even: return f.index % 2 == 1;
        case FixtureMaskMode::EveryN: {
            int n = std::max(1, everyN);
            return static_cast<int>(f.index % static_cast<std::size_t>(n)) ==
                   ((everyOffset % n) + n) % n;
        }
        case FixtureMaskMode::FirstN: return static_cast<int>(f.index) < everyN;
        case FixtureMaskMode::LastN:
            return f.count > 0 && f.index + static_cast<std::size_t>(std::max(0, everyN)) >= f.count;
        case FixtureMaskMode::Range:
            return static_cast<int>(f.index) >= rangeBegin &&
                   (rangeEnd < 0 || static_cast<int>(f.index) <= rangeEnd);
        case FixtureMaskMode::ExplicitIds:
            return std::find(explicitIds.begin(), explicitIds.end(), f.fixtureId) != explicitIds.end();
    }
    return true;
}
bool LayerMask::attributePasses(AttributeId a) const noexcept {
    return allAttributes ||
           std::find(attributes.begin(), attributes.end(), a) != attributes.end();
}
const AttrValue* EffectLayer::findStatic(AttributeId a) const noexcept {
    for (const auto& v : staticValues) if (v.attribute == a) return &v;
    return nullptr;
}
bool hasErrors(const std::vector<Issue>& issues) noexcept {
    return std::any_of(issues.begin(), issues.end(), [](const Issue& i) { return i.error; });
}

const EffectLayer* LayerStack::find(int id) const noexcept {
    for (const auto& l : layers_) if (l.id == id) return &l;
    return nullptr;
}
EffectLayer* LayerStack::find(int id) noexcept {
    for (auto& l : layers_) if (l.id == id) return &l;
    return nullptr;
}
bool LayerStack::anySolo() const noexcept {
    return std::any_of(layers_.begin(), layers_.end(),
                       [](const EffectLayer& l) { return l.solo && l.enabled; });
}
int LayerStack::addLayer(EffectLayer layer) {
    if (layer.id == 0 || find(layer.id)) layer.id = nextId_;
    nextId_ = std::max(nextId_, layer.id + 1);
    layer.opacity = clamp01(layer.opacity);
    layer.currentOpacity = clamp01(layer.currentOpacity);
    int id = layer.id;
    layers_.push_back(std::move(layer));
    return id;
}
bool LayerStack::removeLayer(int id) {
    auto it = std::find_if(layers_.begin(), layers_.end(),
                           [&](const EffectLayer& l) { return l.id == id; });
    if (it == layers_.end() || it->locked) return false;
    layers_.erase(it);
    return true;
}
int LayerStack::duplicateLayer(int id) {
    const EffectLayer* src = find(id);
    if (!src) return -1;
    EffectLayer copy = *src;
    copy.id = 0; copy.locked = false; copy.solo = false;
    copy.name += " copy";
    return addLayer(std::move(copy));
}
bool LayerStack::moveLayerTo(int id, std::size_t index) {
    auto it = std::find_if(layers_.begin(), layers_.end(),
                           [&](const EffectLayer& l) { return l.id == id; });
    if (it == layers_.end() || it->locked || index >= layers_.size()) return false;
    EffectLayer moved = std::move(*it);
    layers_.erase(it);
    layers_.insert(layers_.begin() + static_cast<std::ptrdiff_t>(index), std::move(moved));
    return true;
}
bool LayerStack::moveLayer(int id, int delta) {
    for (std::size_t i = 0; i < layers_.size(); ++i)
        if (layers_[i].id == id) {
            long target = static_cast<long>(i) + delta;
            if (target < 0 || target >= static_cast<long>(layers_.size())) return false;
            return moveLayerTo(id, static_cast<std::size_t>(target));
        }
    return false;
}
bool LayerStack::renameLayer(int id, std::string name) {
    EffectLayer* l = find(id);
    if (!l || l->locked || name.empty()) return false;
    l->name = std::move(name); return true;
}
bool LayerStack::setEnabled(int id, bool on) {
    EffectLayer* l = find(id); if (!l) return false;
    l->enabled = on;
    if (on ? l->fadeInSec <= 0 : l->fadeOutSec <= 0)
        l->currentOpacity = on ? l->opacity : 0.0;
    return true;
}
bool LayerStack::setSolo(int id, bool on, bool exclusive) {
    EffectLayer* l = find(id); if (!l) return false;
    if (on && exclusive) for (auto& o : layers_) o.solo = false;
    l->solo = on; return true;
}
bool LayerStack::setLocked(int id, bool on) {
    EffectLayer* l = find(id); if (!l) return false;
    l->locked = on; return true;
}
bool LayerStack::setOpacity(int id, double opacity) {
    EffectLayer* l = find(id); if (!l) return false;
    l->opacity = clamp01(opacity);
    if (l->fadeInSec <= 0 && l->fadeOutSec <= 0 && l->enabled) l->currentOpacity = l->opacity;
    return true;
}
void LayerStack::clearSolo() { for (auto& l : layers_) l.solo = false; }
void LayerStack::enableAll(bool on) { for (auto& l : layers_) setEnabled(l.id, on); }
int LayerStack::setGroupEnabled(std::string_view group, bool on) {
    int n = 0;
    for (auto& l : layers_) if (l.group == group) { setEnabled(l.id, on); ++n; }
    return n;
}
std::vector<const EffectLayer*> LayerStack::search(std::string_view query) const {
    std::vector<const EffectLayer*> r;
    for (const auto& l : layers_)
        if (query.empty() || containsCi(l.name, query) || containsCi(l.group, query) ||
            containsCi(l.colorTag, query))
            r.push_back(&l);
    return r;
}
std::vector<std::string> LayerStack::groups() const {
    std::set<std::string> s;
    for (const auto& l : layers_) if (!l.group.empty()) s.insert(l.group);
    return {s.begin(), s.end()};
}
void LayerStack::tick(double dtSec) noexcept {
    if (dtSec <= 0) return;
    for (auto& l : layers_) {
        double target = l.enabled ? l.opacity : 0.0;
        double fade = target > l.currentOpacity ? l.fadeInSec : l.fadeOutSec;
        if (fade <= 0) { l.currentOpacity = target; continue; }
        double step = dtSec / fade;
        l.currentOpacity = target > l.currentOpacity
            ? std::min(target, l.currentOpacity + step)
            : std::max(target, l.currentOpacity - step);
    }
}
void LayerStack::snapFades() noexcept {
    for (auto& l : layers_) l.currentOpacity = l.enabled ? l.opacity : 0.0;
}
void LayerStack::evaluate(std::span<const FixturePoint> fixtures,
                          std::span<const AttributeId> attrs,
                          std::span<const double> base, std::span<double> out,
                          double phase, std::span<const double> external) const noexcept {
    const std::size_t nf = fixtures.size(), na = attrs.size();
    if (base.size() < nf * na || out.size() < nf * na) return;
    for (std::size_t i = 0; i < nf * na; ++i) out[i] = clamp01(base[i]);
    if (blackout) {
        for (std::size_t i = 0; i < nf * na; ++i) out[i] = 0.0;
        return;
    }
    const bool solo = anySolo();
    const double master = clamp01(masterOpacity);
    if (master <= 0) return;
    // Apply in (priority, stack order). Small stacks: selection passes
    // without allocation; priorities visited in ascending order.
    // Collect order indices on the stack via repeated min-scan.
    const std::size_t nl = layers_.size();
    int lastPriority = std::numeric_limits<int>::min();
    std::size_t applied = 0;
    // Bounds only if some bitmap layer samples in stage coordinates
    // (avoids a hypot pass over all fixtures for pixel-grid stacks).
    StageBounds bounds;
    for (const auto& l : layers_)
        if (l.kind == LayerKind::Bitmap &&
            (l.bitmap.coords == CoordMode::StageXY || l.bitmap.coords == CoordMode::Radial)) {
            bounds = StageBounds::compute(fixtures);
            break;
        }
    while (applied < nl) {
        // Next priority level >= lastPriority not yet done: track by
        // scanning for smallest priority > lastPriority, but equal
        // priorities must run once in stack order.
        int nextPriority = std::numeric_limits<int>::max();
        bool found = false;
        for (const auto& l : layers_)
            if (l.priority > lastPriority || (applied == 0 && l.priority == lastPriority)) {
                if (!found || l.priority < nextPriority) { nextPriority = l.priority; found = true; }
            }
        if (!found) break;
        for (std::size_t li = 0; li < nl; ++li) {
            const EffectLayer& l = layers_[li];
            if (l.priority != nextPriority) continue;
            ++applied;
            if (!l.activeInStack(solo)) continue;
            const double opacity = clamp01(l.currentOpacity) * master;
            const double layerPhase = phase * l.speedScale + l.phaseOffset;
            const PreparedBitmap prep =
                l.kind == LayerKind::Bitmap ? prepareBitmap(l.bitmap, layerPhase)
                                            : PreparedBitmap{};
            const bool allAttrs = l.mask.allAttributes;
            const bool replaceFull = l.blend == BlendMode::Replace && opacity >= 1.0;
            for (std::size_t fi = 0; fi < nf; ++fi) {
                const FixturePoint& f = fixtures[fi];
                if (!l.mask.fixturePasses(f)) continue;
                Rgba sampled{};
                bool haveSample = false;
                if (l.kind == LayerKind::Bitmap) {
                    sampled = prep.sample(f, bounds);
                    haveSample = true;
                }
                for (std::size_t ai = 0; ai < na; ++ai) {
                    AttributeId a = attrs[ai];
                    if (!allAttrs && !l.mask.attributePasses(a)) continue;
                    double value = 0; bool drives = false;
                    switch (l.kind) {
                        case LayerKind::Static:
                            if (const AttrValue* v = l.findStatic(a)) {
                                value = 0.5 + (v->value - 0.5) * l.sizeScale; drives = true;
                            }
                            break;
                        case LayerKind::Bitmap:
                            drives = haveSample && l.bitmap.valueFor(a, sampled, value);
                            break;
                        case LayerKind::External: {
                            std::size_t idx = (li * nf + fi) * na + ai;
                            if (idx < external.size() && !std::isnan(external[idx])) {
                                value = 0.5 + (external[idx] - 0.5) * l.sizeScale; drives = true;
                            }
                            break;
                        }
                    }
                    if (!drives) continue;
                    double& cell = out[fi * na + ai];
                    cell = replaceFull ? clamp01(value)
                                       : blendValue(cell, clamp01(value), l.blend, opacity);
                }
            }
        }
        lastPriority = nextPriority;
    }
}
std::vector<Issue> LayerStack::validate() const {
    std::vector<Issue> issues;
    std::set<int> ids;
    for (const auto& l : layers_) {
        if (!ids.insert(l.id).second)
            issues.push_back({true, "duplicate layer id " + std::to_string(l.id)});
        if (l.name.empty()) issues.push_back({false, "layer with empty name"});
        if (l.opacity < 0 || l.opacity > 1)
            issues.push_back({true, "layer '" + l.name + "' opacity out of range"});
        if (l.fadeInSec < 0 || l.fadeOutSec < 0)
            issues.push_back({true, "layer '" + l.name + "' negative fade"});
        if (l.kind == LayerKind::Bitmap && !l.bitmap.bitmap.valid())
            issues.push_back({true, "bitmap layer '" + l.name + "' has no bitmap"});
        if (l.kind == LayerKind::Static && l.staticValues.empty())
            issues.push_back({false, "static layer '" + l.name + "' drives nothing"});
        if (l.kind == LayerKind::External && l.externalId < 0)
            issues.push_back({false, "external layer '" + l.name + "' has no reference"});
        std::set<AttributeId> seen;
        for (const auto& v : l.staticValues) {
            if (!seen.insert(v.attribute).second)
                issues.push_back({true, "layer '" + l.name + "' duplicate attribute"});
            if (v.value < 0 || v.value > 1)
                issues.push_back({false, "layer '" + l.name + "' value out of 0..1"});
        }
        if (l.mask.fixtures == FixtureMaskMode::EveryN && l.mask.everyN < 1)
            issues.push_back({true, "layer '" + l.name + "' everyN < 1"});
    }
    if (masterOpacity < 0 || masterOpacity > 1)
        issues.push_back({true, "master opacity out of range"});
    return issues;
}

// ------------------------------------------------------------- transition/undo
void FrameTransition::start(std::vector<double> from, std::vector<double> to) {
    from_ = std::move(from); to_ = std::move(to);
    t_ = (from_.empty() || from_.size() != to_.size()) ? 1.0 : 0.0;
}
void FrameTransition::advance(double dtSec) noexcept {
    if (durationSec <= 0) { t_ = 1.0; return; }
    t_ = clamp01(t_ + dtSec / durationSec);
}
bool FrameTransition::render(std::span<double> out) const noexcept {
    if (from_.empty() || from_.size() != to_.size() || out.size() < from_.size()) return false;
    double f = smooth ? t_ * t_ * (3 - 2 * t_) : t_;
    for (std::size_t i = 0; i < from_.size(); ++i)
        out[i] = clamp01(from_[i] + (to_[i] - from_[i]) * f);
    return true;
}
void StackHistory::push(LayerStack state) {
    undo_.push_back(std::move(state));
    if (undo_.size() > capacity) undo_.erase(undo_.begin());
    redo_.clear();
}
bool StackHistory::undo(LayerStack& current) {
    if (undo_.empty()) return false;
    redo_.push_back(current);
    current = std::move(undo_.back()); undo_.pop_back();
    return true;
}
bool StackHistory::redo(LayerStack& current) {
    if (redo_.empty()) return false;
    undo_.push_back(current);
    current = std::move(redo_.back()); redo_.pop_back();
    return true;
}

// -------------------------------------------------------------- serialization
namespace {
const char* kindName(LayerKind k) {
    return k == LayerKind::Static ? "static" : k == LayerKind::Bitmap ? "bitmap" : "external";
}
const char* wrapName(WrapMode w) {
    switch (w) { case WrapMode::Clamp: return "clamp"; case WrapMode::Wrap: return "wrap";
                 case WrapMode::Mirror: return "mirror"; case WrapMode::Transparent: return "transparent"; }
    return "wrap";
}
const char* mappingName(MappingMode m) {
    switch (m) { case MappingMode::Rgb: return "rgb"; case MappingMode::Rgbw: return "rgbw";
        case MappingMode::LuminanceDimmer: return "lumdim"; case MappingMode::PaletteGradient: return "palette";
        case MappingMode::AlphaDimmer: return "alphadim"; case MappingMode::HueDimmer: return "huedim"; }
    return "rgb";
}
const char* coordName(CoordMode m) {
    switch (m) { case CoordMode::PixelGrid: return "grid"; case CoordMode::StageXY: return "stage";
        case CoordMode::Selection1D: return "selection"; case CoordMode::Radial: return "radial"; }
    return "grid";
}
const char* maskName(FixtureMaskMode m) {
    switch (m) { case FixtureMaskMode::All: return "all"; case FixtureMaskMode::Odd: return "odd";
        case FixtureMaskMode::Even: return "even"; case FixtureMaskMode::EveryN: return "everyn";
        case FixtureMaskMode::FirstN: return "firstn"; case FixtureMaskMode::LastN: return "lastn";
        case FixtureMaskMode::Range: return "range"; case FixtureMaskMode::ExplicitIds: return "ids"; }
    return "all";
}
std::string paletteText(const Palette& p) {
    std::string r;
    for (const auto& s : p.stops()) {
        if (!r.empty()) r += ';';
        r += num(s.pos) + "," + num(s.color.r) + "," + num(s.color.g) + "," +
             num(s.color.b) + "," + num(s.color.a);
    }
    return r;
}
bool paletteFromText(std::string_view s, Palette& out) {
    if (s.empty()) return false;
    std::vector<PaletteStop> stops;
    for (const auto& part : split(s, ';')) {
        auto f = split(part, ',');
        if (f.size() != 5) return false;
        double v[5];
        for (int i = 0; i < 5; ++i) if (!parseNum(f[i], v[i])) return false;
        stops.push_back({v[0], {v[1], v[2], v[3], v[4]}});
    }
    out.setStops(std::move(stops));
    return true;
}
} // namespace

std::string LayerStack::toText() const {
    std::ostringstream o;
    o << "LUMEN-FX3-STACK 1\n";
    o << "name=" << esc(name) << "\nmaster=" << num(masterOpacity)
      << "\nblackout=" << (blackout ? 1 : 0) << "\n";
    for (const auto& l : layers_) {
        o << "layer\n";
        o << "id=" << l.id << "\nname=" << esc(l.name) << "\nkind=" << kindName(l.kind)
          << "\nenabled=" << (l.enabled ? 1 : 0) << "\nsolo=" << (l.solo ? 1 : 0)
          << "\nlocked=" << (l.locked ? 1 : 0) << "\nopacity=" << num(l.opacity)
          << "\nfadein=" << num(l.fadeInSec) << "\nfadeout=" << num(l.fadeOutSec)
          << "\nblend=" << blendName(l.blend) << "\npriority=" << l.priority
          << "\nspeed=" << num(l.speedScale) << "\nphase=" << num(l.phaseOffset)
          << "\nsize=" << num(l.sizeScale) << "\nexternal=" << l.externalId
          << "\ngroup=" << esc(l.group) << "\ntag=" << esc(l.colorTag) << "\n";
        o << "mask=" << maskName(l.mask.fixtures) << "," << l.mask.everyN << ","
          << l.mask.everyOffset << "," << l.mask.rangeBegin << "," << l.mask.rangeEnd << "\n";
        o << "maskids=";
        for (std::size_t i = 0; i < l.mask.explicitIds.size(); ++i)
            o << (i ? "," : "") << l.mask.explicitIds[i];
        o << "\nmaskattrs=" << (l.mask.allAttributes ? "all" : "");
        if (!l.mask.allAttributes)
            for (std::size_t i = 0; i < l.mask.attributes.size(); ++i)
                o << (i ? "," : "") << l.mask.attributes[i];
        o << "\nstatic=";
        for (std::size_t i = 0; i < l.staticValues.size(); ++i)
            o << (i ? "," : "") << l.staticValues[i].attribute << ":" << num(l.staticValues[i].value);
        o << "\n";
        if (l.kind == LayerKind::Bitmap) {
            const BitmapEffect& b = l.bitmap;
            o << "bname=" << esc(b.name) << "\nbw=" << b.bitmap.width()
              << "\nbh=" << b.bitmap.height() << "\nbpixels=" << b.bitmap.toHex()
              << "\nbwrap=" << wrapName(b.wrap)
              << "\nbsampling=" << (b.sampling == SampleMode::Nearest ? "nearest" : "bilinear")
              << "\nbcoords=" << coordName(b.coords) << "\nbmapping=" << mappingName(b.mapping)
              << "\nbpalette=" << paletteText(b.palette)
              << "\nboffset=" << num(b.transform.offsetX) << "," << num(b.transform.offsetY)
              << "\nbscale=" << num(b.transform.scaleX) << "," << num(b.transform.scaleY)
              << "\nbrot=" << num(b.transform.rotationDeg)
              << "\nbanchor=" << num(b.transform.anchorX) << "," << num(b.transform.anchorY)
              << "\nbflip=" << (b.transform.flipX ? 1 : 0) << "," << (b.transform.flipY ? 1 : 0)
              << "\nbtile=" << num(b.transform.tileX) << "," << num(b.transform.tileY)
              << "\nbscroll=" << num(b.scrollX) << "," << num(b.scrollY)
              << "\nbrotcycle=" << num(b.rotationPerCycle)
              << "\nbzoom=" << num(b.zoomPulse) << "\nbphase=" << num(b.phaseOffset)
              << "\nbpingpong=" << (b.pingPong ? 1 : 0)
              << "\nbinvert=" << (b.invert ? 1 : 0) << "\nbthreshold=" << num(b.threshold)
              << "\nbgrade=" << num(b.brightness) << "," << num(b.contrast) << ","
              << num(b.gamma) << "," << num(b.hueShiftDeg) << "," << num(b.saturation)
              << "," << num(b.alphaScale) << "\n";
        }
        o << "endlayer\n";
    }
    o << "endstack\n";
    return o.str();
}

bool LayerStack::fromText(std::string_view text, std::string* error) {
    auto fail = [&](const std::string& m) { if (error) *error = m; return false; };
    std::vector<std::string> lines = split(text, '\n');
    std::size_t i = 0;
    auto nextLine = [&]() -> std::string {
        while (i < lines.size()) {
            std::string l = lines[i++];
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (!l.empty()) return l;
        }
        return {};
    };
    if (nextLine() != "LUMEN-FX3-STACK 1") return fail("bad fx3 stack header");
    LayerStack tmp;
    std::map<std::string, std::string> kv;
    bool sawEnd = false;
    while (true) {
        std::string line = nextLine();
        if (line.empty()) break;
        if (line == "endstack") { sawEnd = true; break; }
        if (line == "layer") {
            kv.clear();
            bool closed = false;
            while (true) {
                std::string l2 = nextLine();
                if (l2.empty()) break;
                if (l2 == "endlayer") { closed = true; break; }
                auto eq = l2.find('=');
                if (eq == std::string::npos) return fail("bad layer line: " + l2);
                kv[l2.substr(0, eq)] = l2.substr(eq + 1);
            }
            if (!closed) return fail("unterminated layer");
            EffectLayer l;
            auto get = [&](const char* k) -> std::string {
                auto it = kv.find(k); return it == kv.end() ? std::string{} : it->second;
            };
            auto getD = [&](const char* k, double dflt, bool& ok) {
                std::string s = get(k); if (s.empty()) return dflt;
                double v = dflt; ok = ok && parseNum(s, v); return v;
            };
            bool ok = true;
            l.id = static_cast<int>(getD("id", 0, ok));
            l.name = unesc(get("name"));
            std::string kind = get("kind");
            l.kind = kind == "bitmap" ? LayerKind::Bitmap
                   : kind == "external" ? LayerKind::External : LayerKind::Static;
            if (kind != "bitmap" && kind != "external" && kind != "static")
                return fail("unknown layer kind");
            l.enabled = get("enabled") != "0";
            l.solo = get("solo") == "1";
            l.locked = get("locked") == "1";
            l.opacity = clamp01(getD("opacity", 1, ok));
            l.currentOpacity = l.enabled ? l.opacity : 0;
            l.fadeInSec = getD("fadein", 0, ok);
            l.fadeOutSec = getD("fadeout", 0, ok);
            if (!get("blend").empty() && !blendFromName(get("blend"), l.blend))
                return fail("unknown blend mode");
            l.priority = static_cast<int>(getD("priority", 0, ok));
            l.speedScale = getD("speed", 1, ok);
            l.phaseOffset = getD("phase", 0, ok);
            l.sizeScale = getD("size", 1, ok);
            l.externalId = static_cast<int>(getD("external", -1, ok));
            l.group = unesc(get("group"));
            l.colorTag = unesc(get("tag"));
            if (!get("mask").empty()) {
                auto f = split(get("mask"), ',');
                if (f.size() != 5) return fail("bad mask");
                const std::map<std::string, FixtureMaskMode> modes = {
                    {"all", FixtureMaskMode::All}, {"odd", FixtureMaskMode::Odd},
                    {"even", FixtureMaskMode::Even}, {"everyn", FixtureMaskMode::EveryN},
                    {"firstn", FixtureMaskMode::FirstN}, {"lastn", FixtureMaskMode::LastN},
                    {"range", FixtureMaskMode::Range}, {"ids", FixtureMaskMode::ExplicitIds}};
                auto it = modes.find(f[0]);
                if (it == modes.end()) return fail("unknown mask mode");
                l.mask.fixtures = it->second;
                double v[4];
                for (int k = 0; k < 4; ++k) if (!parseNum(f[k + 1], v[k])) return fail("bad mask numbers");
                l.mask.everyN = static_cast<int>(v[0]); l.mask.everyOffset = static_cast<int>(v[1]);
                l.mask.rangeBegin = static_cast<int>(v[2]); l.mask.rangeEnd = static_cast<int>(v[3]);
            }
            if (!get("maskids").empty())
                for (const auto& s : split(get("maskids"), ',')) {
                    double v; if (!parseNum(s, v)) return fail("bad mask id");
                    l.mask.explicitIds.push_back(static_cast<int>(v));
                }
            if (get("maskattrs") != "all") {
                l.mask.allAttributes = false;
                if (!get("maskattrs").empty())
                    for (const auto& s : split(get("maskattrs"), ',')) {
                        double v; if (!parseNum(s, v)) return fail("bad mask attribute");
                        l.mask.attributes.push_back(static_cast<AttributeId>(v));
                    }
            }
            if (!get("static").empty())
                for (const auto& s : split(get("static"), ',')) {
                    auto colon = s.find(':');
                    double a, v;
                    if (colon == std::string::npos || !parseNum(s.substr(0, colon), a) ||
                        !parseNum(s.substr(colon + 1), v))
                        return fail("bad static value");
                    l.staticValues.push_back({static_cast<AttributeId>(a), v});
                }
            if (l.kind == LayerKind::Bitmap) {
                BitmapEffect& b = l.bitmap;
                b.name = unesc(get("bname"));
                int bw = static_cast<int>(getD("bw", 0, ok));
                int bh = static_cast<int>(getD("bh", 0, ok));
                if (!b.bitmap.fromHex(bw, bh, get("bpixels")))
                    return fail("bad bitmap pixels");
                const std::map<std::string, WrapMode> wraps = {
                    {"clamp", WrapMode::Clamp}, {"wrap", WrapMode::Wrap},
                    {"mirror", WrapMode::Mirror}, {"transparent", WrapMode::Transparent}};
                auto wit = wraps.find(get("bwrap"));
                if (wit != wraps.end()) b.wrap = wit->second;
                b.sampling = get("bsampling") == "nearest" ? SampleMode::Nearest : SampleMode::Bilinear;
                const std::map<std::string, CoordMode> coords = {
                    {"grid", CoordMode::PixelGrid}, {"stage", CoordMode::StageXY},
                    {"selection", CoordMode::Selection1D}, {"radial", CoordMode::Radial}};
                auto cit = coords.find(get("bcoords"));
                if (cit != coords.end()) b.coords = cit->second;
                const std::map<std::string, MappingMode> maps = {
                    {"rgb", MappingMode::Rgb}, {"rgbw", MappingMode::Rgbw},
                    {"lumdim", MappingMode::LuminanceDimmer}, {"palette", MappingMode::PaletteGradient},
                    {"alphadim", MappingMode::AlphaDimmer}, {"huedim", MappingMode::HueDimmer}};
                auto mit = maps.find(get("bmapping"));
                if (mit != maps.end()) b.mapping = mit->second;
                if (!get("bpalette").empty() && !paletteFromText(get("bpalette"), b.palette))
                    return fail("bad palette");
                auto pair = [&](const char* k, double& x, double& y) {
                    if (get(k).empty()) return;
                    auto f = split(get(k), ',');
                    if (f.size() != 2 || !parseNum(f[0], x) || !parseNum(f[1], y)) ok = false;
                };
                pair("boffset", b.transform.offsetX, b.transform.offsetY);
                pair("bscale", b.transform.scaleX, b.transform.scaleY);
                pair("banchor", b.transform.anchorX, b.transform.anchorY);
                pair("btile", b.transform.tileX, b.transform.tileY);
                pair("bscroll", b.scrollX, b.scrollY);
                double fx = 0, fy = 0; pair("bflip", fx, fy);
                b.transform.flipX = fx != 0; b.transform.flipY = fy != 0;
                b.transform.rotationDeg = getD("brot", 0, ok);
                b.rotationPerCycle = getD("brotcycle", 0, ok);
                b.zoomPulse = getD("bzoom", 0, ok);
                b.phaseOffset = getD("bphase", 0, ok);
                b.pingPong = get("bpingpong") == "1";
                b.invert = get("binvert") == "1";
                b.threshold = getD("bthreshold", -1, ok);
                if (!get("bgrade").empty()) {
                    auto f = split(get("bgrade"), ',');
                    if (f.size() != 6) return fail("bad grade");
                    double* dst[6] = {&b.brightness, &b.contrast, &b.gamma,
                                      &b.hueShiftDeg, &b.saturation, &b.alphaScale};
                    for (int k = 0; k < 6; ++k) if (!parseNum(f[k], *dst[k])) return fail("bad grade value");
                }
            }
            if (!ok) return fail("bad numeric field in layer");
            tmp.addLayer(std::move(l));
            continue;
        }
        auto eq = line.find('=');
        if (eq == std::string::npos) return fail("bad stack line: " + line);
        std::string key = line.substr(0, eq), val = line.substr(eq + 1);
        if (key == "name") tmp.name = unesc(val);
        else if (key == "master") { if (!parseNum(val, tmp.masterOpacity)) return fail("bad master"); }
        else if (key == "blackout") tmp.blackout = val == "1";
        else return fail("unknown stack key: " + key);
    }
    if (!sawEnd) return fail("unterminated stack");
    if (hasErrors(tmp.validate())) return fail("stack failed validation");
    *this = std::move(tmp);
    return true;
}

// ------------------------------------------------------------- preset library
int PresetLibrary::store(EffectPreset preset, bool overwriteSameNameCategory) {
    preset.rating = std::clamp(preset.rating, 0, 5);
    if (overwriteSameNameCategory)
        for (auto& p : presets_)
            if (lower(p.name) == lower(preset.name) && lower(p.category) == lower(preset.category)) {
                preset.id = p.id;
                preset.useCount = std::max(preset.useCount, p.useCount);
                p = std::move(preset);
                return p.id;
            }
    if (preset.id == 0 || recall(preset.id)) preset.id = nextId_;
    nextId_ = std::max(nextId_, preset.id + 1);
    int id = preset.id;
    presets_.push_back(std::move(preset));
    return id;
}
const EffectPreset* PresetLibrary::recall(int id) const noexcept {
    for (const auto& p : presets_) if (p.id == id) return &p;
    return nullptr;
}
EffectPreset* PresetLibrary::recall(int id) noexcept {
    for (auto& p : presets_) if (p.id == id) return &p;
    return nullptr;
}
const EffectPreset* PresetLibrary::recallByName(std::string_view name) const noexcept {
    for (const auto& p : presets_) if (lower(p.name) == lower(name)) return &p;
    return nullptr;
}
bool PresetLibrary::remove(int id) {
    auto it = std::find_if(presets_.begin(), presets_.end(),
                           [&](const EffectPreset& p) { return p.id == id; });
    if (it == presets_.end()) return false;
    presets_.erase(it);
    return true;
}
int PresetLibrary::duplicate(int id, std::string newName) {
    const EffectPreset* src = recall(id);
    if (!src) return -1;
    EffectPreset copy = *src;
    copy.id = 0; copy.useCount = 0;
    copy.name = newName.empty() ? copy.name + " copy" : std::move(newName);
    return store(std::move(copy), false);
}
bool PresetLibrary::rename(int id, std::string name) {
    EffectPreset* p = recall(id);
    if (!p || name.empty()) return false;
    p->name = std::move(name); return true;
}
bool PresetLibrary::setFavorite(int id, bool on) {
    EffectPreset* p = recall(id); if (!p) return false;
    p->favorite = on; return true;
}
bool PresetLibrary::setRating(int id, int rating) {
    EffectPreset* p = recall(id); if (!p) return false;
    p->rating = std::clamp(rating, 0, 5); return true;
}
bool PresetLibrary::recordUse(int id) {
    EffectPreset* p = recall(id); if (!p) return false;
    ++p->useCount; return true;
}
std::vector<const EffectPreset*> PresetLibrary::search(std::string_view query) const {
    std::vector<const EffectPreset*> r;
    for (const auto& p : presets_) {
        bool hit = query.empty() || containsCi(p.name, query) || containsCi(p.category, query) ||
                   containsCi(p.description, query) || containsCi(p.author, query);
        if (!hit)
            for (const auto& t : p.tags) if (containsCi(t, query)) { hit = true; break; }
        if (hit) r.push_back(&p);
    }
    return r;
}
std::vector<const EffectPreset*> PresetLibrary::filter(std::string_view category,
    std::string_view tag, bool favoritesOnly, int minRating) const {
    std::vector<const EffectPreset*> r;
    for (const auto& p : presets_) {
        if (!category.empty() && lower(p.category) != lower(category)) continue;
        if (favoritesOnly && !p.favorite) continue;
        if (p.rating < minRating) continue;
        if (!tag.empty() &&
            std::none_of(p.tags.begin(), p.tags.end(),
                         [&](const std::string& t) { return lower(t) == lower(tag); }))
            continue;
        r.push_back(&p);
    }
    return r;
}
std::vector<std::string> PresetLibrary::categories() const {
    std::set<std::string> s;
    for (const auto& p : presets_) s.insert(p.category);
    return {s.begin(), s.end()};
}
std::vector<std::string> PresetLibrary::tags() const {
    std::set<std::string> s;
    for (const auto& p : presets_) for (const auto& t : p.tags) s.insert(t);
    return {s.begin(), s.end()};
}
std::vector<const EffectPreset*> PresetLibrary::sorted(PresetSort mode) const {
    std::vector<const EffectPreset*> r;
    for (const auto& p : presets_) r.push_back(&p);
    std::sort(r.begin(), r.end(), [&](const EffectPreset* a, const EffectPreset* b) {
        switch (mode) {
            case PresetSort::Name: return lower(a->name) < lower(b->name);
            case PresetSort::Category:
                return lower(a->category) != lower(b->category)
                    ? lower(a->category) < lower(b->category) : lower(a->name) < lower(b->name);
            case PresetSort::MostUsed: return a->useCount > b->useCount;
            case PresetSort::Rating: return a->rating > b->rating;
            case PresetSort::FavoritesFirst:
                return a->favorite != b->favorite ? a->favorite : lower(a->name) < lower(b->name);
        }
        return false;
    });
    return r;
}
int PresetLibrary::merge(const PresetLibrary& other, bool overwrite) {
    int n = 0;
    for (const auto& p : other.presets_) {
        bool exists = std::any_of(presets_.begin(), presets_.end(), [&](const EffectPreset& q) {
            return lower(q.name) == lower(p.name) && lower(q.category) == lower(p.category);
        });
        if (exists && !overwrite) continue;
        EffectPreset copy = p; copy.id = 0;
        store(std::move(copy), overwrite);
        ++n;
    }
    return n;
}
std::vector<Issue> PresetLibrary::validateAll() const {
    std::vector<Issue> issues;
    for (const auto& p : presets_) {
        if (p.name.empty()) issues.push_back({true, "preset with empty name"});
        for (auto& i : p.stack.validate())
            issues.push_back({i.error, "preset '" + p.name + "': " + i.message});
    }
    return issues;
}
std::string PresetLibrary::exportText() const {
    std::ostringstream o;
    o << "LUMEN-FX3-LIBRARY 1\n";
    for (const auto& p : presets_) {
        o << "preset\nname=" << esc(p.name) << "\ncategory=" << esc(p.category)
          << "\ndescription=" << esc(p.description) << "\nauthor=" << esc(p.author)
          << "\nversion=" << p.version << "\nfavorite=" << (p.favorite ? 1 : 0)
          << "\nuses=" << p.useCount << "\nrating=" << p.rating << "\ntags=";
        for (std::size_t i = 0; i < p.tags.size(); ++i) o << (i ? "," : "") << esc(p.tags[i]);
        o << "\n" << p.stack.toText() << "endpreset\n";
    }
    o << "endlibrary\n";
    return o.str();
}
int PresetLibrary::importText(std::string_view text, std::string* error) {
    auto fail = [&](const std::string& m) { if (error) *error = m; return -1; };
    std::vector<std::string> lines = split(text, '\n');
    std::size_t i = 0;
    auto nextLine = [&]() -> std::string {
        while (i < lines.size()) {
            std::string l = lines[i++];
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (!l.empty()) return l;
        }
        return {};
    };
    if (nextLine() != "LUMEN-FX3-LIBRARY 1") return fail("bad fx3 library header");
    PresetLibrary tmp = *this;
    int imported = 0;
    while (true) {
        std::string line = nextLine();
        if (line == "endlibrary") break;
        if (line.empty()) return fail("unterminated library");
        if (line != "preset") return fail("expected preset, got: " + line);
        EffectPreset p;
        bool sawStack = false;
        while (true) {
            std::string l2 = nextLine();
            if (l2.empty()) return fail("unterminated preset");
            if (l2 == "LUMEN-FX3-STACK 1") {
                std::string stackText = l2 + "\n";
                bool closed = false;
                while (true) {
                    std::string l3 = nextLine();
                    if (l3.empty()) break;
                    stackText += l3 + "\n";
                    if (l3 == "endstack") { closed = true; break; }
                }
                if (!closed) return fail("unterminated stack in preset");
                std::string err;
                if (!p.stack.fromText(stackText, &err)) return fail(err);
                sawStack = true;
                continue;
            }
            if (l2 == "endpreset") break;
            auto eq = l2.find('=');
            if (eq == std::string::npos) return fail("bad preset line: " + l2);
            std::string key = l2.substr(0, eq), val = l2.substr(eq + 1);
            double v = 0;
            if (key == "name") p.name = unesc(val);
            else if (key == "category") p.category = unesc(val);
            else if (key == "description") p.description = unesc(val);
            else if (key == "author") p.author = unesc(val);
            else if (key == "version") { if (!parseNum(val, v)) return fail("bad version"); p.version = static_cast<int>(v); }
            else if (key == "favorite") p.favorite = val == "1";
            else if (key == "uses") { if (!parseNum(val, v)) return fail("bad uses"); p.useCount = static_cast<int>(v); }
            else if (key == "rating") { if (!parseNum(val, v)) return fail("bad rating"); p.rating = static_cast<int>(v); }
            else if (key == "tags") {
                if (!val.empty())
                    for (const auto& t : split(val, ',')) p.tags.push_back(unesc(t));
            } else return fail("unknown preset key: " + key);
        }
        if (!sawStack || p.name.empty()) return fail("preset missing name or stack");
        p.id = 0;
        tmp.store(std::move(p), true);
        ++imported;
    }
    *this = std::move(tmp);
    return imported;
}
ApplyResult applyPreset(PresetLibrary& lib, int presetId, LayerStack& target, StackHistory& history) {
    const EffectPreset* p = lib.recall(presetId);
    if (!p) return {false, {{true, "preset not found"}}};
    auto issues = p->stack.validate();
    if (hasErrors(issues)) return {false, issues};
    history.push(target);
    target = p->stack;
    target.snapFades();
    lib.recordUse(presetId);
    return {true, issues};
}

// -------------------------------------------------------------------- factory
namespace {
EffectLayer bitmapLayer(std::string name, BitmapEffect fx, BlendMode blend = BlendMode::Replace,
                        double opacity = 1.0) {
    EffectLayer l;
    l.name = std::move(name); l.kind = LayerKind::Bitmap; l.bitmap = std::move(fx);
    l.blend = blend; l.opacity = opacity; l.currentOpacity = opacity;
    return l;
}
EffectLayer staticLayer(std::string name, std::vector<AttrValue> values,
                        BlendMode blend = BlendMode::Replace, double opacity = 1.0) {
    EffectLayer l;
    l.name = std::move(name); l.kind = LayerKind::Static;
    l.staticValues = std::move(values); l.blend = blend;
    l.opacity = opacity; l.currentOpacity = opacity;
    return l;
}
EffectPreset makePreset(std::string name, std::string category, std::vector<std::string> tags,
                        std::string description, LayerStack stack) {
    EffectPreset p;
    p.name = std::move(name); p.category = std::move(category); p.tags = std::move(tags);
    p.description = std::move(description); p.author = "LUMEN factory"; p.stack = std::move(stack);
    return p;
}
} // namespace

PresetLibrary PresetLibrary::factory() {
    PresetLibrary lib;
    {   // Scrolling rainbow gradient over the pixel grid.
        BitmapEffect fx; fx.name = "Rainbow scroll";
        fx.bitmap = Bitmap::bars(64, 8, 12, true, Palette::rainbow());
        fx.scrollX = 1.0;
        LayerStack s; s.name = "Rainbow Wash";
        s.addLayer(bitmapLayer("Rainbow", fx));
        lib.store(makePreset("Rainbow Wash", "Colour", {"rainbow", "wash", "scroll", "slow"},
                             "Scrolling rainbow gradient across the grid", std::move(s)));
    }
    {   // Ember radial pulse (luminance -> palette).
        BitmapEffect fx; fx.name = "Ember pulse";
        fx.bitmap = Bitmap::radial(48, 48, Palette::mono({1, 1, 1, 1}), true, 3);
        fx.mapping = MappingMode::PaletteGradient; fx.palette = Palette::ember();
        fx.zoomPulse = 0.35;
        LayerStack s; s.name = "Ember Pulse";
        s.addLayer(bitmapLayer("Ember", fx));
        lib.store(makePreset("Ember Pulse", "Colour", {"warm", "pulse", "radial", "fire"},
                             "Warm radial rings breathing from the centre", std::move(s)));
    }
    {   // Ice diagonal sweep.
        BitmapEffect fx; fx.name = "Ice sweep";
        fx.bitmap = Bitmap::gradient(64, 64, {0, 0, 0.1, 1}, {0.2, 0.9, 1, 1}, 45);
        fx.scrollX = 0.5; fx.scrollY = 0.5; fx.wrap = WrapMode::Mirror;
        LayerStack s; s.name = "Ice Sweep";
        s.addLayer(bitmapLayer("Ice", fx));
        lib.store(makePreset("Ice Sweep", "Colour", {"cool", "sweep", "blue", "slow"},
                             "Mirrored icy diagonal sweep", std::move(s)));
    }
    {   // Checker chase: bitmap dimmer over static colour.
        LayerStack s; s.name = "Checker Chase";
        s.addLayer(staticLayer("Base colour",
            {{attr::Red, 0.1}, {attr::Green, 0.3}, {attr::Blue, 1.0}}));
        BitmapEffect fx; fx.name = "Checker";
        fx.bitmap = Bitmap::checker(16, 16, 4, 4, {1, 1, 1, 1}, {0, 0, 0, 1});
        fx.mapping = MappingMode::LuminanceDimmer;
        fx.sampling = SampleMode::Nearest; fx.scrollX = 0.25;
        EffectLayer l = bitmapLayer("Checker dimmer", fx);
        l.priority = 1;
        s.addLayer(std::move(l));
        lib.store(makePreset("Checker Chase", "Chase", {"checker", "chase", "dimmer", "fast"},
                             "Checkerboard dimmer chase over a blue base", std::move(s)));
    }
    {   // Bars chase along selection order.
        BitmapEffect fx; fx.name = "Bars";
        fx.bitmap = Bitmap::bars(32, 4, 8, true, Palette::mono({1, 1, 1, 1}));
        fx.coords = CoordMode::Selection1D;
        fx.mapping = MappingMode::LuminanceDimmer;
        fx.sampling = SampleMode::Nearest; fx.scrollX = 1.0;
        LayerStack s; s.name = "Bar Chase";
        s.addLayer(staticLayer("Warm base", {{attr::Red, 1}, {attr::Green, 0.45}, {attr::Blue, 0.05}}));
        EffectLayer l = bitmapLayer("Bars dimmer", fx); l.priority = 1;
        s.addLayer(std::move(l));
        lib.store(makePreset("Bar Chase", "Chase", {"bars", "chase", "dimmer", "selection"},
                             "Stepped dimmer bars running along the selection", std::move(s)));
    }
    {   // Plasma colour field.
        BitmapEffect fx; fx.name = "Plasma";
        fx.bitmap = Bitmap::plasma(64, 64, 3.0, Palette::rainbow());
        fx.rotationPerCycle = 90; fx.scrollX = 0.2;
        LayerStack s; s.name = "Plasma Field";
        s.addLayer(bitmapLayer("Plasma", fx));
        lib.store(makePreset("Plasma Field", "Colour", {"plasma", "psychedelic", "rotate"},
                             "Rotating plasma colour field", std::move(s)));
    }
    {   // Odd/even static split (two masked layers).
        LayerStack s; s.name = "Odd Even Split";
        EffectLayer odd = staticLayer("Odd magenta",
            {{attr::Dimmer, 1}, {attr::Red, 1}, {attr::Green, 0}, {attr::Blue, 0.8}});
        odd.mask.fixtures = FixtureMaskMode::Odd;
        EffectLayer even = staticLayer("Even cyan",
            {{attr::Dimmer, 1}, {attr::Red, 0}, {attr::Green, 0.9}, {attr::Blue, 1}});
        even.mask.fixtures = FixtureMaskMode::Even; even.priority = 1;
        s.addLayer(std::move(odd)); s.addLayer(std::move(even));
        lib.store(makePreset("Odd Even Split", "Static", {"odd", "even", "split", "static"},
                             "Magenta odds, cyan evens", std::move(s)));
    }
    {   // Soft white wash with additive amber accent.
        LayerStack s; s.name = "Soft Wash";
        s.addLayer(staticLayer("White wash",
            {{attr::Dimmer, 0.85}, {attr::Red, 1}, {attr::Green, 0.95}, {attr::Blue, 0.9}}));
        EffectLayer accent = staticLayer("Amber accent", {{attr::Amber, 0.6}, {attr::Dimmer, 0.2}},
                                         BlendMode::Add, 0.7);
        accent.priority = 1; accent.group = "accents";
        s.addLayer(std::move(accent));
        lib.store(makePreset("Soft Wash", "Static", {"wash", "white", "soft", "slow"},
                             "Gentle warm-white wash with amber accent", std::move(s)));
    }
    {   // Frame + cross bitmap (stage picture).
        BitmapEffect fx; fx.name = "Frame cross";
        fx.bitmap = Bitmap::frame(32, 32, 3, {0.2, 0.8, 1, 1}, {0, 0, 0, 1});
        Bitmap cross = Bitmap::cross(32, 32, 3, {1, 0.3, 0.6, 1}, {0, 0, 0, 0});
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) {
                Rgba c = cross.get(x, y);
                if (c.a > 0) fx.bitmap.set(x, y, c);
            }
        fx.wrap = WrapMode::Clamp;
        LayerStack s; s.name = "Frame Cross";
        s.addLayer(bitmapLayer("Picture", fx));
        lib.store(makePreset("Frame Cross", "Picture", {"frame", "cross", "picture", "grid"},
                             "Cyan frame with magenta cross on the grid", std::move(s)));
    }
    {   // Noise sparkle (thresholded, additive).
        BitmapEffect fx; fx.name = "Sparkle";
        fx.bitmap = Bitmap::noise(64, 64, 42, false);
        fx.mapping = MappingMode::LuminanceDimmer;
        fx.threshold = 0.82; fx.sampling = SampleMode::Nearest; fx.scrollX = 0.37; fx.scrollY = 0.61;
        LayerStack s; s.name = "Sparkle";
        s.addLayer(staticLayer("Deep blue", {{attr::Dimmer, 0.5}, {attr::Red, 0}, {attr::Green, 0.1}, {attr::Blue, 0.6}}));
        EffectLayer l = bitmapLayer("Sparkles", fx, BlendMode::Add, 0.9); l.priority = 1;
        s.addLayer(std::move(l));
        lib.store(makePreset("Sparkle", "Texture", {"noise", "sparkle", "stars", "texture"},
                             "Thresholded noise sparkles over deep blue", std::move(s)));
    }
    {   // Radial hue wheel (stage coords).
        BitmapEffect fx; fx.name = "Hue wheel";
        fx.bitmap = Bitmap::bars(72, 8, 24, true, Palette::rainbow());
        fx.coords = CoordMode::Radial; fx.scrollX = 0.25;
        LayerStack s; s.name = "Hue Wheel";
        s.addLayer(bitmapLayer("Wheel", fx));
        lib.store(makePreset("Hue Wheel", "Colour", {"radial", "hue", "wheel", "stage"},
                             "Rainbow wheel mapped by stage angle", std::move(s)));
    }
    {   // Strobe-ish checker, high energy (dimmer only, fast scroll).
        BitmapEffect fx; fx.name = "Strobe checker";
        fx.bitmap = Bitmap::checker(8, 8, 2, 2, {1, 1, 1, 1}, {0, 0, 0, 1});
        fx.mapping = MappingMode::LuminanceDimmer;
        fx.sampling = SampleMode::Nearest; fx.scrollX = 0.5;
        LayerStack s; s.name = "Strobe Checker";
        s.addLayer(staticLayer("White", {{attr::Red, 1}, {attr::Green, 1}, {attr::Blue, 1}}));
        EffectLayer l = bitmapLayer("Strobe dimmer", fx); l.priority = 1; l.speedScale = 4;
        s.addLayer(std::move(l));
        lib.store(makePreset("Strobe Checker", "Chase", {"strobe", "fast", "checker", "energy"},
                             "Fast alternating checker dimmer (use with care)", std::move(s)));
    }
    return lib;
}

// ------------------------------------------------------------------ AI hooks
void TeachLog::record(bool accepted, bool edited) noexcept {
    if (accepted) { ++accepted_; if (edited) ++edited_; }
    else ++rejected_;
}
double TeachLog::bias() const noexcept {
    int total = accepted_ + rejected_;
    if (total == 0) return 0;
    double rate = static_cast<double>(accepted_) / total;
    double editPenalty = accepted_ ? 0.1 * edited_ / accepted_ : 0;
    return clampd((rate - 0.5) * 0.6 - editPenalty, -0.3, 0.3);
}
Suggestion suggestPreset(const PresetLibrary& lib, const AiContext& ctx, const TeachLog* teach) {
    std::string intent = lower(ctx.intent);
    auto has = [&](std::string_view w) { return intent.find(w) != std::string::npos; };
    // Intent keyword -> tag/category boosts (original rule table).
    static const std::pair<const char*, const char*> kRules[] = {
        {"rainbow", "rainbow"}, {"warm", "warm"}, {"fire", "fire"}, {"cool", "cool"},
        {"blue", "blue"}, {"chase", "chase"}, {"checker", "checker"}, {"strobe", "strobe"},
        {"sparkle", "sparkle"}, {"stars", "stars"}, {"plasma", "plasma"}, {"wash", "wash"},
        {"soft", "soft"}, {"radial", "radial"}, {"wheel", "wheel"}, {"picture", "picture"},
        {"frame", "frame"}, {"bars", "bars"}, {"static", "static"}, {"split", "split"},
        {"noise", "noise"}, {"pulse", "pulse"}, {"sweep", "sweep"},
    };
    bool wantFast = has("fast") || has("energy") || has("party") || has("drop") || ctx.energy > 0.75;
    bool wantSlow = has("slow") || has("calm") || has("ambient") || has("ballad") || ctx.energy < 0.3;
    const EffectPreset* best = nullptr;
    double bestScore = -1e9;
    std::string bestWhy;
    for (const auto& p : lib.all()) {
        if (!ctx.category.empty() && lower(p.category) != lower(ctx.category)) continue;
        double score = 0;
        std::string why;
        for (const auto& [kw, tag] : kRules) {
            if (!has(kw)) continue;
            bool tagHit = std::any_of(p.tags.begin(), p.tags.end(),
                                      [&](const std::string& t) { return lower(t) == tag; });
            if (tagHit || containsCi(p.name, kw)) {
                score += 3;
                if (!why.empty()) why += ", ";
                why += kw;
            }
        }
        auto hasTag = [&](const char* t) {
            return std::any_of(p.tags.begin(), p.tags.end(),
                               [&](const std::string& x) { return lower(x) == t; });
        };
        if (wantFast && (hasTag("fast") || hasTag("energy") || hasTag("chase"))) score += 1.5;
        if (wantSlow && (hasTag("slow") || hasTag("soft") || hasTag("wash"))) score += 1.5;
        if (wantFast && hasTag("slow")) score -= 1.5;
        if (wantSlow && (hasTag("strobe") || hasTag("fast"))) score -= 2.0;
        if (ctx.hasPixelGrid && (hasTag("grid") || hasTag("picture") || hasTag("rainbow"))) score += 0.5;
        if (ctx.bpm >= 140 && hasTag("chase")) score += 0.5;
        score += 0.2 * p.rating + (p.favorite ? 0.3 : 0);
        score += std::min(0.5, 0.05 * p.useCount);
        if (score > bestScore) { bestScore = score; best = &p; bestWhy = why; }
    }
    Suggestion s;
    if (!best) { s.rationale = "no preset matches the requested category"; return s; }
    s.presetId = best->id;
    s.confidence = clamp01(0.35 + 0.12 * std::max(0.0, bestScore) +
                           (teach ? teach->bias() : 0.0));
    s.rationale = "picked '" + best->name + "' (" + best->category + ")" +
                  (bestWhy.empty() ? std::string(" as best general fit")
                                   : " matching: " + bestWhy) +
                  (wantFast ? "; high-energy bias" : wantSlow ? "; low-energy bias" : "");
    return s;
}
std::string explainStack(const LayerStack& stack) {
    std::ostringstream o;
    o << "Stack '" << stack.name << "': " << stack.size() << " layer(s), master "
      << static_cast<int>(stack.masterOpacity * 100) << "%"
      << (stack.blackout ? ", BLACKOUT" : "") << (stack.anySolo() ? ", solo active" : "") << ".";
    for (const auto& l : stack.layers()) {
        o << "\n- [" << kindName(l.kind) << "] " << l.name << " blend=" << blendName(l.blend)
          << " opacity=" << static_cast<int>(l.opacity * 100) << "% priority=" << l.priority
          << (l.enabled ? "" : " (disabled)") << (l.solo ? " (solo)" : "")
          << (l.locked ? " (locked)" : "");
        if (!l.group.empty()) o << " group=" << l.group;
        if (l.kind == LayerKind::Bitmap)
            o << " bitmap=" << l.bitmap.bitmap.width() << "x" << l.bitmap.bitmap.height()
              << " mapping=" << mappingName(l.bitmap.mapping)
              << " coords=" << coordName(l.bitmap.coords);
        if (l.kind == LayerKind::Static) o << " values=" << l.staticValues.size();
        if (l.kind == LayerKind::External) o << " externalId=" << l.externalId;
    }
    return o.str();
}
std::string explainPreset(const EffectPreset& preset) {
    std::ostringstream o;
    o << "Preset '" << preset.name << "' [" << preset.category << "] v" << preset.version
      << " rating=" << preset.rating << " uses=" << preset.useCount
      << (preset.favorite ? " favourite" : "") << "\n" << preset.description
      << "\n" << explainStack(preset.stack);
    return o.str();
}
bool previewStack(const LayerStack& stack, std::span<const FixturePoint> fixtures,
                  std::span<const AttributeId> attrs, std::span<const double> base,
                  int samples, std::vector<AttrStats>& stats, std::span<double> frames) {
    if (samples < 1 || fixtures.empty() || attrs.empty()) return false;
    if (base.size() < fixtures.size() * attrs.size()) return false;
    if (hasErrors(stack.validate())) return false;
    stats.assign(attrs.size(), {});
    for (std::size_t a = 0; a < attrs.size(); ++a) {
        stats[a].attribute = attrs[a];
        stats[a].min = 1; stats[a].max = 0; stats[a].mean = 0;
    }
    std::vector<double> out(fixtures.size() * attrs.size());
    bool wantFrames = frames.size() >= static_cast<std::size_t>(samples) * out.size();
    for (int s = 0; s < samples; ++s) {
        double phase = static_cast<double>(s) / samples;
        stack.evaluate(fixtures, attrs, base, out, phase);
        if (wantFrames)
            std::copy(out.begin(), out.end(), frames.begin() + static_cast<std::ptrdiff_t>(s * out.size()));
        for (std::size_t f = 0; f < fixtures.size(); ++f)
            for (std::size_t a = 0; a < attrs.size(); ++a) {
                double v = out[f * attrs.size() + a];
                stats[a].min = std::min(stats[a].min, v);
                stats[a].max = std::max(stats[a].max, v);
                stats[a].mean += v;
            }
    }
    double denom = static_cast<double>(samples) * fixtures.size();
    for (auto& st : stats) st.mean /= denom;
    return true;
}

} // namespace lumen::fx3
