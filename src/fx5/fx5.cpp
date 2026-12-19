// LUMEN fx5 implementation. See include/lumen/fx5/fx5.hpp.
#include "lumen/fx5/fx5.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>
#include <set>
#include <sstream>

namespace lumen::fx5 {
namespace {

constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }
bool finite(double v) noexcept { return std::isfinite(v); }
double sane(double v, double fallback = 0.0) noexcept { return finite(v) ? v : fallback; }

std::uint32_t hash32(std::uint32_t x) noexcept {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
double rand01(std::uint32_t seed, std::uint32_t i) noexcept {
    return (hash32(seed ^ (i * 2654435761u)) >> 8) / 16777216.0;
}

std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}

// Percent-encode anything outside [A-Za-z0-9._-] (and empty -> "%00").
std::string enc(std::string_view s) {
    if (s.empty()) return "%00";
    std::string r;
    char buf[4];
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '.' || c == '_' || c == '-') r += static_cast<char>(c);
        else { std::snprintf(buf, sizeof buf, "%%%02X", c); r += buf; }
    }
    return r;
}
bool dec(std::string_view s, std::string& out) {
    if (s == "%00") { out.clear(); return true; }
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%') {
            if (i + 2 >= s.size()) return false;
            auto val = [](char c) {
                return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10
                     : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            };
            const int hi = val(s[i + 1]), lo = val(s[i + 2]);
            if (hi < 0 || lo < 0) return false;
            out += static_cast<char>(hi * 16 + lo);
            i += 2;
        } else out += s[i];
    }
    return true;
}
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", sane(v));
    return buf;
}
bool parseDouble(std::string_view s, double& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        out = std::stod(std::string(s), &used);
        return used == s.size() && finite(out);
    } catch (...) { return false; }
}
bool parseInt(std::string_view s, long long& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        out = std::stoll(std::string(s), &used);
        return used == s.size();
    } catch (...) { return false; }
}
std::vector<std::string> splitWs(std::string_view line) {
    std::vector<std::string> tok;
    std::istringstream in{std::string(line)};
    std::string t;
    while (in >> t) tok.push_back(t);
    return tok;
}
std::vector<std::string> splitLines(std::string_view text) {
    std::vector<std::string> lines;
    std::string cur;
    for (char c : text) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

// ------------------------------------------------------------------ 5x7 font
// Each glyph: 7 rows of 5 pixels, '#' = on. Original hand-drawn patterns.
struct Glyph { char c; const char* rows; };
constexpr Glyph kGlyphs[] = {
    {'A', ".###.#...##...#######...##...##...#"},
    {'B', "####.#...##...#####.#...##...#####."},
    {'C', ".####....#....#....#....#.....####"},
    {'D', "###..#..#.#...##...##...##..#.###.."},
    {'E', "######....#....####.#....#....#####"},
    {'F', "######....#....####.#....#....#...."},
    {'G', ".####....#....#.####...##...#.###.#"},
    {'H', "#...##...##...#######...##...##...#"},
    {'I', ".###...#....#....#....#....#..###."},
    {'J', "..###....#....#....#....##...#.###."},
    {'K', "#...##..#.#.#..##....#.#..#..#.#...#"},
    {'L', "#....#....#....#....#....#....#####"},
    {'M', "#...###.###.#.##.#.##...##...##...#"},
    {'N', "#...###..###.#.##..###...##...##...#"},
    {'O', ".###.#...##...##...##...##...#.###."},
    {'P', "####.#...##...#####.#....#....#...."},
    {'Q', ".###.#...##...##...##.#.##..#..##.#"},
    {'R', "####.#...##...#####.#.#..#..#.#...#"},
    {'S', ".#####....#.....###......#....#####."},
    {'T', "#####..#....#....#....#....#....#.."},
    {'U', "#...##...##...##...##...##...#.###."},
    {'V', "#...##...##...##...##...#.#.#...#.."},
    {'W', "#...##...##...##.#.##.#.###.###...#"},
    {'X', "#...#.#.#...#....#....#...#.#.#...#"},
    {'Y', "#...##...#.#.#...#....#....#....#.."},
    {'Z', "#####....#...#....#....#...#....#####"},
    {'0', ".###.#..###.#.###..###...##...#.###."},
    {'1', "..#...##....#....#....#....#...###."},
    {'2', ".###.#...#....#...#...#....#...#####"},
    {'3', "#####...#....#...###......#....#####."},
    {'4', "...#....##...#.#..#..#####...#....#."},
    {'5', "######....####......#....##...#.###."},
    {'6', ".###.#....#....####.#...##...#.###."},
    {'7', "#####....#...#....#....#....#....#.."},
    {'8', ".###.#...##...#.###.#...##...#.###."},
    {'9', ".###.#...##...#.####....#....#.###."},
    {' ', "..................................."},
    {'.', "..........................##...##..."},
    {'!', "..#....#....#....#....#.........#.."},
    {'?', ".###.#...#....#...#....#.........#.."},
    {'-', "...............#####..............."},
    {':', "......##...##..........##...##......"},
    {'+', ".......#....#..#####..#....#......."},
    {'*', ".......#.#.#.#..###..#.#.#.#......."},
    {'/', "....#....#...#....#....#...#....#..."},
    {'#', ".#.#..#.#.#####.#.#.#####.#.#..#.#."},
    {'%', "##..###.#.#....#....#...#.#.#.##..##"},
    {'\'', "..#....#...#......................."},
    {'(', "...#....#....#....#....#....#.....#."},
    {')', ".#.....#....#....#....#....#...#...."},
    {'=', "..........#####.....#####.........."},
    {'&', ".##..#..#.#.#...#...#.#.##..#..##.#"},
};
const Glyph* glyphFor(char c) noexcept {
    const char up = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const Glyph& g : kGlyphs) if (g.c == up) return &g;
    for (const Glyph& g : kGlyphs) if (g.c == '?') return &g;
    return nullptr;
}

Rgba premix(Rgba a, Rgba b, double t) noexcept { // plain lerp incl. alpha
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

} // namespace

// ============================================================ bitmap: text
bool glyphSupported(char c) noexcept {
    const char up = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const Glyph& g : kGlyphs) if (g.c == up) return true;
    return false;
}
int textWidth(std::string_view text, int scale, int spacing) noexcept {
    if (text.empty()) return 0;
    scale = std::max(1, scale);
    return static_cast<int>(text.size()) * (5 * scale + spacing) - spacing;
}
int drawText(Bitmap& bmp, int x, int y, std::string_view text, Rgba fg, int scale, int spacing) {
    scale = std::max(1, scale);
    int painted = 0;
    int cx = x;
    for (char ch : text) {
        const Glyph* g = glyphFor(ch);
        if (g) {
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col) {
                    if (g->rows[row * 5 + col] != '#') continue;
                    for (int dy = 0; dy < scale; ++dy)
                        for (int dx = 0; dx < scale; ++dx)
                            if (bmp.set(cx + col * scale + dx, y + row * scale + dy, fg)) ++painted;
                }
        }
        cx += 5 * scale + spacing;
    }
    return painted;
}
Bitmap textBitmap(std::string_view text, Rgba fg, Rgba bg, int scale) {
    scale = std::max(1, scale);
    Bitmap bmp(std::max(1, textWidth(text, scale)), 7 * scale, bg);
    drawText(bmp, 0, 0, text, fg, scale);
    return bmp;
}

// ====================================================== bitmap: paint tools
int drawLine(Bitmap& bmp, double x0, double y0, double x1, double y1, Rgba c, double thickness) {
    const double len = std::hypot(x1 - x0, y1 - y0);
    const int steps = std::max(1, static_cast<int>(std::ceil(len * 2)));
    const double r = std::max(0.0, thickness * 0.5);
    int painted = 0;
    std::set<std::pair<int, int>> done;
    for (int i = 0; i <= steps; ++i) {
        const double t = steps ? static_cast<double>(i) / steps : 0;
        const double x = x0 + (x1 - x0) * t, y = y0 + (y1 - y0) * t;
        if (r <= 0.5) {
            const int px = static_cast<int>(std::lround(x)), py = static_cast<int>(std::lround(y));
            if (done.insert({px, py}).second && bmp.set(px, py, c)) ++painted;
        } else {
            painted += bmp.paintDisc(x, y, r, c);
        }
    }
    return painted;
}
int drawRectOutline(Bitmap& bmp, int x, int y, int w, int h, Rgba c, int thickness) {
    if (w <= 0 || h <= 0) return 0;
    thickness = std::max(1, thickness);
    int painted = 0;
    painted += bmp.paintRect(x, y, w, thickness, c);
    painted += bmp.paintRect(x, y + h - thickness, w, thickness, c);
    painted += bmp.paintRect(x, y, thickness, h, c);
    painted += bmp.paintRect(x + w - thickness, y, thickness, h, c);
    return painted;
}
int drawEllipse(Bitmap& bmp, double cx, double cy, double rx, double ry, Rgba c, bool filled) {
    if (rx <= 0 || ry <= 0 || !bmp.valid()) return 0;
    int painted = 0;
    const int x0 = static_cast<int>(std::floor(cx - rx)), x1 = static_cast<int>(std::ceil(cx + rx));
    const int y0 = static_cast<int>(std::floor(cy - ry)), y1 = static_cast<int>(std::ceil(cy + ry));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const double d = ((x - cx) * (x - cx)) / (rx * rx) + ((y - cy) * (y - cy)) / (ry * ry);
            const bool inside = filled ? d <= 1.0 : (d <= 1.0 && d >= 0.72);
            if (inside && bmp.set(x, y, c)) ++painted;
        }
    return painted;
}
int drawPolygon(Bitmap& bmp, std::span<const std::pair<double, double>> pts, Rgba c, bool filled) {
    if (pts.size() < 2 || !bmp.valid()) return 0;
    int painted = 0;
    if (!filled || pts.size() < 3) {
        for (std::size_t i = 0; i < pts.size(); ++i) {
            const auto& a = pts[i];
            const auto& b = pts[(i + 1) % pts.size()];
            painted += drawLine(bmp, a.first, a.second, b.first, b.second, c, 1);
        }
        return painted;
    }
    double minY = pts[0].second, maxY = pts[0].second;
    for (auto& p : pts) { minY = std::min(minY, p.second); maxY = std::max(maxY, p.second); }
    for (int y = static_cast<int>(std::floor(minY)); y <= static_cast<int>(std::ceil(maxY)); ++y) {
        std::vector<double> xs;
        for (std::size_t i = 0; i < pts.size(); ++i) {
            const auto& a = pts[i];
            const auto& b = pts[(i + 1) % pts.size()];
            if ((a.second <= y && b.second > y) || (b.second <= y && a.second > y)) {
                const double t = (y - a.second) / (b.second - a.second);
                xs.push_back(a.first + t * (b.first - a.first));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (std::size_t i = 0; i + 1 < xs.size(); i += 2)
            for (int x = static_cast<int>(std::ceil(xs[i])); x <= static_cast<int>(std::floor(xs[i + 1])); ++x)
                if (bmp.set(x, y, c)) ++painted;
    }
    return painted;
}

// ==================================================== bitmap: image depth
void compositeOver(Bitmap& dst, const Bitmap& src, int dx, int dy, double opacity) {
    if (!dst.valid() || !src.valid()) return;
    const double o = clamp01(opacity);
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x) {
            const int tx = x + dx, ty = y + dy;
            if (tx < 0 || ty < 0 || tx >= dst.width() || ty >= dst.height()) continue;
            const Rgba s = src.get(x, y);
            const double sa = clamp01(s.a) * o;
            if (sa <= 0) continue;
            const Rgba d = dst.get(tx, ty);
            const double outA = sa + d.a * (1 - sa);
            Rgba out;
            if (outA > 1e-9) {
                out.r = (s.r * sa + d.r * d.a * (1 - sa)) / outA;
                out.g = (s.g * sa + d.g * d.a * (1 - sa)) / outA;
                out.b = (s.b * sa + d.b * d.a * (1 - sa)) / outA;
            }
            out.a = outA;
            dst.set(tx, ty, out);
        }
}
void applyMask(Bitmap& bmp, const Bitmap& mask, bool invert) {
    if (!bmp.valid() || !mask.valid()) return;
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            const Rgba m = mask.sample((x + 0.5) / bmp.width(), (y + 0.5) / bmp.height(),
                                       fx3::WrapMode::Clamp, fx3::SampleMode::Bilinear);
            double f = clamp01(m.luminance() * m.a);
            if (invert) f = 1 - f;
            Rgba c = bmp.get(x, y);
            c.a *= f;
            bmp.set(x, y, c);
        }
}
Bitmap cropped(const Bitmap& bmp, int x, int y, int w, int h, Rgba pad) {
    w = std::clamp(w, 1, 1024); h = std::clamp(h, 1, 1024);
    Bitmap out(w, h, pad);
    if (!bmp.valid()) return out;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            const int sx = x + i, sy = y + j;
            if (sx >= 0 && sy >= 0 && sx < bmp.width() && sy < bmp.height())
                out.set(i, j, bmp.get(sx, sy));
        }
    return out;
}
Bitmap padded(const Bitmap& bmp, int left, int top, int right, int bottom, Rgba fill) {
    left = std::max(0, left); top = std::max(0, top);
    right = std::max(0, right); bottom = std::max(0, bottom);
    Bitmap out(std::max(1, bmp.width() + left + right), std::max(1, bmp.height() + top + bottom), fill);
    if (bmp.valid()) compositeOver(out, bmp, left, top, 1.0);
    // compositeOver blends alpha; for opaque sources this is exact. Force
    // exact copy where the source pixel is fully opaque:
    if (bmp.valid())
        for (int y = 0; y < bmp.height(); ++y)
            for (int x = 0; x < bmp.width(); ++x)
                if (bmp.get(x, y).a >= 1.0) out.set(x + left, y + top, bmp.get(x, y));
    return out;
}
Bitmap tiled(const Bitmap& bmp, int w, int h) {
    w = std::clamp(w, 1, 1024); h = std::clamp(h, 1, 1024);
    Bitmap out(w, h);
    if (!bmp.valid()) return out;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) out.set(x, y, bmp.get(x % bmp.width(), y % bmp.height()));
    return out;
}
Bitmap kaleidoscope(const Bitmap& bmp, int segments) {
    if (!bmp.valid()) return bmp;
    Bitmap out(bmp.width(), bmp.height());
    const double cx = (bmp.width() - 1) / 2.0, cy = (bmp.height() - 1) / 2.0;
    const int seg = (segments >= 8) ? 8 : 4;
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            double dx = std::abs(x - cx), dy = std::abs(y - cy);
            if (seg == 8 && dy > dx) std::swap(dx, dy);
            const int sx = std::clamp(static_cast<int>(std::lround(cx + dx)), 0, bmp.width() - 1);
            const int sy = std::clamp(static_cast<int>(std::lround(cy + dy)), 0, bmp.height() - 1);
            out.set(x, y, bmp.get(sx, sy));
        }
    return out;
}
Bitmap swirled(const Bitmap& bmp, double angleDeg, double radius01) {
    if (!bmp.valid()) return bmp;
    Bitmap out(bmp.width(), bmp.height());
    const double cx = (bmp.width() - 1) / 2.0, cy = (bmp.height() - 1) / 2.0;
    const double maxR = std::max(1.0, std::min(bmp.width(), bmp.height()) / 2.0 *
                                          std::clamp(radius01, 0.05, 2.0));
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            const double dx = x - cx, dy = y - cy;
            const double r = std::hypot(dx, dy);
            const double fall = std::max(0.0, 1.0 - r / maxR);
            const double ang = angleDeg * kPi / 180.0 * fall * fall;
            const double ca = std::cos(ang), sa = std::sin(ang);
            const double sx = cx + dx * ca - dy * sa, sy = cy + dx * sa + dy * ca;
            out.set(x, y, bmp.sample((sx + 0.5) / bmp.width(), (sy + 0.5) / bmp.height(),
                                     fx3::WrapMode::Clamp, fx3::SampleMode::Bilinear));
        }
    return out;
}
void hueRotate(Bitmap& bmp, double degrees) noexcept {
    if (!bmp.valid() || !finite(degrees)) return;
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            Rgba c = bmp.get(x, y);
            fx3::Hsv hsv = fx3::rgbToHsv(c);
            hsv.h = std::fmod(hsv.h + degrees, 360.0);
            if (hsv.h < 0) hsv.h += 360.0;
            bmp.set(x, y, fx3::hsvToRgb(hsv, c.a));
        }
}
void colorize(Bitmap& bmp, const fx3::Palette& pal) noexcept {
    if (!bmp.valid() || !pal.valid()) return;
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            Rgba c = bmp.get(x, y);
            Rgba m = pal.sample(clamp01(c.luminance()));
            m.a = c.a;
            bmp.set(x, y, m);
        }
}
namespace {
Bitmap convolve3(const Bitmap& bmp, const std::array<double, 9>& k, double bias = 0.0) {
    if (!bmp.valid()) return bmp;
    Bitmap out(bmp.width(), bmp.height());
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            double r = bias, g = bias, b = bias;
            int ki = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx, ++ki) {
                    const Rgba c = bmp.get(std::clamp(x + dx, 0, bmp.width() - 1),
                                           std::clamp(y + dy, 0, bmp.height() - 1));
                    r += k[ki] * c.r; g += k[ki] * c.g; b += k[ki] * c.b;
                }
            out.set(x, y, {clamp01(r), clamp01(g), clamp01(b), bmp.get(x, y).a});
        }
    return out;
}
} // namespace
Bitmap sharpened(const Bitmap& bmp, double amount) {
    const double a = std::clamp(sane(amount, 1.0), 0.0, 4.0);
    return convolve3(bmp, {0, -a, 0, -a, 1 + 4 * a, -a, 0, -a, 0});
}
Bitmap edgeDetected(const Bitmap& bmp, double strength, bool invert) {
    if (!bmp.valid()) return bmp;
    const double s = std::clamp(sane(strength, 1.0), 0.0, 8.0);
    auto lum = [&](int x, int y) {
        return bmp.get(std::clamp(x, 0, bmp.width() - 1), std::clamp(y, 0, bmp.height() - 1))
            .luminance();
    };
    Bitmap out(bmp.width(), bmp.height());
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            const double gx = -lum(x - 1, y - 1) - 2 * lum(x - 1, y) - lum(x - 1, y + 1)
                            + lum(x + 1, y - 1) + 2 * lum(x + 1, y) + lum(x + 1, y + 1);
            const double gy = -lum(x - 1, y - 1) - 2 * lum(x, y - 1) - lum(x + 1, y - 1)
                            + lum(x - 1, y + 1) + 2 * lum(x, y + 1) + lum(x + 1, y + 1);
            double v = clamp01(std::hypot(gx, gy) * s);
            if (invert) v = 1 - v;
            out.set(x, y, {v, v, v, bmp.get(x, y).a});
        }
    return out;
}
Bitmap medianFiltered(const Bitmap& bmp) {
    if (!bmp.valid()) return bmp;
    Bitmap out(bmp.width(), bmp.height());
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            std::array<double, 9> rs{}, gs{}, bs{};
            int i = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx, ++i) {
                    const Rgba c = bmp.get(std::clamp(x + dx, 0, bmp.width() - 1),
                                           std::clamp(y + dy, 0, bmp.height() - 1));
                    rs[i] = c.r; gs[i] = c.g; bs[i] = c.b;
                }
            auto med = [](std::array<double, 9>& a) {
                std::nth_element(a.begin(), a.begin() + 4, a.end());
                return a[4];
            };
            out.set(x, y, {med(rs), med(gs), med(bs), bmp.get(x, y).a});
        }
    return out;
}
Bitmap gaussianBlurred(const Bitmap& bmp, int passes) {
    Bitmap cur = bmp;
    for (int i = 0; i < std::clamp(passes, 0, 16); ++i) cur = cur.blurred(1);
    return cur;
}

std::vector<Rgba> extractPalette(const Bitmap& bmp, int n) {
    std::vector<Rgba> out;
    if (!bmp.valid()) return out;
    n = std::clamp(n, 1, 64);
    struct Bin { double r = 0, g = 0, b = 0, a = 0; long long count = 0; };
    std::map<int, Bin> bins;
    for (Rgba c : bmp.pixels()) {
        const int key = (static_cast<int>(clamp01(c.r) * 15.999) << 8) |
                        (static_cast<int>(clamp01(c.g) * 15.999) << 4) |
                        static_cast<int>(clamp01(c.b) * 15.999);
        Bin& bin = bins[key];
        bin.r += c.r; bin.g += c.g; bin.b += c.b; bin.a += c.a; ++bin.count;
    }
    std::vector<Bin> sorted;
    for (auto& [k, bin] : bins) sorted.push_back(bin);
    std::sort(sorted.begin(), sorted.end(),
              [](const Bin& a, const Bin& b) { return a.count > b.count; });
    for (int i = 0; i < n && i < static_cast<int>(sorted.size()); ++i) {
        const Bin& bin = sorted[static_cast<std::size_t>(i)];
        const double inv = 1.0 / static_cast<double>(bin.count);
        out.push_back({bin.r * inv, bin.g * inv, bin.b * inv, bin.a * inv});
    }
    return out;
}
namespace {
std::size_t nearestColor(Rgba c, std::span<const Rgba> colors) noexcept {
    std::size_t best = 0;
    double bestD = 1e30;
    for (std::size_t i = 0; i < colors.size(); ++i) {
        const double dr = c.r - colors[i].r, dg = c.g - colors[i].g, db = c.b - colors[i].b;
        const double d = 0.30 * dr * dr + 0.59 * dg * dg + 0.11 * db * db;
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}
} // namespace
Bitmap quantized(const Bitmap& bmp, int colors) {
    if (!bmp.valid()) return bmp;
    const auto pal = extractPalette(bmp, colors);
    if (pal.empty()) return bmp;
    Bitmap out(bmp.width(), bmp.height());
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            Rgba c = bmp.get(x, y);
            Rgba q = pal[nearestColor(c, pal)];
            q.a = c.a;
            out.set(x, y, q);
        }
    return out;
}
Bitmap dithered(const Bitmap& bmp, double level, DitherMode mode) {
    const std::array<Rgba, 2> bw{Rgba{0, 0, 0, 1}, Rgba{1, 1, 1, 1}};
    Bitmap grey(bmp.width(), bmp.height());
    if (!bmp.valid()) return bmp;
    const double lv = clamp01(sane(level, 0.5));
    // Shift luminance so `level` becomes the 0.5 decision point.
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            Rgba c = bmp.get(x, y);
            const double v = clamp01(c.luminance() - lv + 0.5);
            grey.set(x, y, {v, v, v, c.a});
        }
    return ditheredToPalette(grey, bw, mode);
}
Bitmap ditheredToPalette(const Bitmap& bmp, std::span<const Rgba> colors, DitherMode mode) {
    if (!bmp.valid() || colors.empty()) return bmp;
    Bitmap out(bmp.width(), bmp.height());
    if (mode == DitherMode::OrderedBayer) {
        static constexpr int kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6},
                                             {3, 11, 1, 9}, {15, 7, 13, 5}};
        for (int y = 0; y < bmp.height(); ++y)
            for (int x = 0; x < bmp.width(); ++x) {
                Rgba c = bmp.get(x, y);
                const double t = (kBayer[y % 4][x % 4] / 16.0 - 0.5) * 0.5;
                Rgba shifted{clamp01(c.r + t), clamp01(c.g + t), clamp01(c.b + t), c.a};
                Rgba q = colors[nearestColor(shifted, colors)];
                q.a = c.a;
                out.set(x, y, q);
            }
        return out;
    }
    std::vector<std::array<double, 3>> work(static_cast<std::size_t>(bmp.width()) * bmp.height());
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            const Rgba c = bmp.get(x, y);
            work[static_cast<std::size_t>(y) * bmp.width() + x] = {c.r, c.g, c.b};
        }
    auto diffuse = [&](int x, int y, const std::array<double, 3>& err, double f) {
        if (x < 0 || y < 0 || x >= bmp.width() || y >= bmp.height()) return;
        auto& w = work[static_cast<std::size_t>(y) * bmp.width() + x];
        for (int i = 0; i < 3; ++i) w[i] += err[i] * f;
    };
    for (int y = 0; y < bmp.height(); ++y)
        for (int x = 0; x < bmp.width(); ++x) {
            const auto& w = work[static_cast<std::size_t>(y) * bmp.width() + x];
            const Rgba c{w[0], w[1], w[2], bmp.get(x, y).a};
            Rgba q = colors[nearestColor(c, colors)];
            const std::array<double, 3> err{w[0] - q.r, w[1] - q.g, w[2] - q.b};
            q.a = c.a;
            out.set(x, y, q);
            diffuse(x + 1, y, err, 7.0 / 16);
            diffuse(x - 1, y + 1, err, 3.0 / 16);
            diffuse(x, y + 1, err, 5.0 / 16);
            diffuse(x + 1, y + 1, err, 1.0 / 16);
        }
    return out;
}

BitmapStats analyze(const Bitmap& bmp, double coverageThreshold) {
    BitmapStats s;
    s.histogram.fill(0);
    if (!bmp.valid()) return s;
    double sr = 0, sg = 0, sb = 0, sa = 0, sl = 0;
    s.minLuminance = 1; s.maxLuminance = 0;
    long long covered = 0, transparent = 0;
    const double thr = clamp01(sane(coverageThreshold, 0.1));
    for (Rgba c : bmp.pixels()) {
        sr += c.r; sg += c.g; sb += c.b; sa += c.a;
        const double l = c.luminance();
        sl += l;
        s.minLuminance = std::min(s.minLuminance, l);
        s.maxLuminance = std::max(s.maxLuminance, l);
        s.histogram[static_cast<std::size_t>(std::clamp(static_cast<int>(l * 16), 0, 15))]++;
        if (l * c.a > thr) ++covered;
        if (c.a < 0.05) ++transparent;
    }
    const double n = static_cast<double>(bmp.pixels().size());
    s.mean = {sr / n, sg / n, sb / n, sa / n};
    s.meanLuminance = sl / n;
    s.coverage = covered / n;
    s.transparentFraction = transparent / n;
    s.dominant = extractPalette(bmp, 5);
    return s;
}

std::string toRle(const Bitmap& bmp) {
    std::ostringstream o;
    o << "FX5RLE " << bmp.width() << ' ' << bmp.height() << '\n';
    if (!bmp.valid()) return o.str();
    auto byteHex = [](double v) {
        char buf[3];
        std::snprintf(buf, sizeof buf, "%02X",
                      static_cast<int>(std::lround(clamp01(v) * 255)));
        return std::string(buf);
    };
    auto key = [&](Rgba c) { return byteHex(c.r) + byteHex(c.g) + byteHex(c.b) + byteHex(c.a); };
    std::string cur = key(bmp.pixels()[0]);
    long long run = 1;
    for (std::size_t i = 1; i < bmp.pixels().size(); ++i) {
        std::string k = key(bmp.pixels()[i]);
        if (k == cur) ++run;
        else { o << cur << ':' << run << ' '; cur = std::move(k); run = 1; }
    }
    o << cur << ':' << run << '\n';
    return o.str();
}
bool fromRle(std::string_view text, Bitmap& out, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    const auto lines = splitLines(text);
    if (lines.empty()) return fail("empty RLE");
    const auto head = splitWs(lines[0]);
    long long w = 0, h = 0;
    if (head.size() != 3 || head[0] != "FX5RLE" || !parseInt(head[1], w) || !parseInt(head[2], h) ||
        w < 1 || h < 1 || w > 1024 || h > 1024)
        return fail("bad RLE header");
    Bitmap bmp(static_cast<int>(w), static_cast<int>(h));
    std::size_t idx = 0;
    const std::size_t total = static_cast<std::size_t>(w * h);
    for (std::size_t li = 1; li < lines.size(); ++li) {
        for (const std::string& tok : splitWs(lines[li])) {
            const auto colon = tok.find(':');
            long long count = 0;
            if (colon != 8 || !parseInt(std::string_view(tok).substr(9), count) || count < 1)
                return fail("bad RLE run");
            Bitmap one;
            if (!one.fromHex(1, 1, std::string_view(tok).substr(0, 8)))
                return fail("bad RLE colour");
            const Rgba c = one.get(0, 0);
            for (long long i = 0; i < count; ++i) {
                if (idx >= total) return fail("RLE overflows bitmap");
                bmp.set(static_cast<int>(idx % static_cast<std::size_t>(w)),
                        static_cast<int>(idx / static_cast<std::size_t>(w)), c);
                ++idx;
            }
        }
    }
    if (idx != total) return fail("RLE underflows bitmap");
    out = std::move(bmp);
    return true;
}

Rgba sampleArea(const Bitmap& bmp, double u, double v, double radiusU, double radiusV,
                int samples, fx3::WrapMode wrap) noexcept {
    if (!bmp.valid()) return {};
    samples = std::clamp(samples, 1, 16);
    double r = 0, g = 0, b = 0, a = 0;
    for (int j = 0; j < samples; ++j)
        for (int i = 0; i < samples; ++i) {
            const double fu = samples == 1 ? 0 : (2.0 * i / (samples - 1) - 1);
            const double fv = samples == 1 ? 0 : (2.0 * j / (samples - 1) - 1);
            const Rgba c = bmp.sample(u + fu * radiusU, v + fv * radiusV, wrap,
                                      fx3::SampleMode::Bilinear);
            r += c.r; g += c.g; b += c.b; a += c.a;
        }
    const double inv = 1.0 / (samples * samples);
    return {r * inv, g * inv, b * inv, a * inv};
}

// ====================================================== bitmap: animation
double BitmapClip::totalDuration() const noexcept {
    return std::accumulate(durations_.begin(), durations_.end(), 0.0);
}
void BitmapClip::addFrame(Bitmap frame, double duration) {
    insertFrame(frames_.size(), std::move(frame), duration);
}
bool BitmapClip::insertFrame(std::size_t at, Bitmap frame, double duration) {
    if (!frame.valid() || at > frames_.size()) return false;
    if (!frames_.empty() && (frame.width() != width() || frame.height() != height()))
        frame = frame.resized(width(), height());
    frames_.insert(frames_.begin() + static_cast<std::ptrdiff_t>(at), std::move(frame));
    durations_.insert(durations_.begin() + static_cast<std::ptrdiff_t>(at),
                      std::max(1e-6, sane(duration, 1.0)));
    return true;
}
bool BitmapClip::removeFrame(std::size_t at) {
    if (at >= frames_.size()) return false;
    frames_.erase(frames_.begin() + static_cast<std::ptrdiff_t>(at));
    durations_.erase(durations_.begin() + static_cast<std::ptrdiff_t>(at));
    return true;
}
int BitmapClip::duplicateFrame(std::size_t at) {
    if (at >= frames_.size()) return -1;
    insertFrame(at + 1, frames_[at], durations_[at]);
    return static_cast<int>(at + 1);
}
bool BitmapClip::moveFrame(std::size_t from, std::size_t to) {
    if (from >= frames_.size() || to >= frames_.size()) return false;
    if (from == to) return true;
    Bitmap f = std::move(frames_[from]);
    const double d = durations_[from];
    frames_.erase(frames_.begin() + static_cast<std::ptrdiff_t>(from));
    durations_.erase(durations_.begin() + static_cast<std::ptrdiff_t>(from));
    frames_.insert(frames_.begin() + static_cast<std::ptrdiff_t>(to), std::move(f));
    durations_.insert(durations_.begin() + static_cast<std::ptrdiff_t>(to), d);
    return true;
}
void BitmapClip::reverseFrames() noexcept {
    std::reverse(frames_.begin(), frames_.end());
    std::reverse(durations_.begin(), durations_.end());
}
bool BitmapClip::setDuration(std::size_t at, double duration) {
    if (at >= durations_.size() || !finite(duration) || duration <= 0) return false;
    durations_[at] = duration;
    return true;
}
void BitmapClip::setAllDurations(double duration) noexcept {
    for (double& d : durations_) d = std::max(1e-6, sane(duration, 1.0));
}
void BitmapClip::retime(double factor) noexcept {
    const double f = std::clamp(sane(factor, 1.0), 1e-6, 1e6);
    for (double& d : durations_) d *= f;
}
void BitmapClip::trim(std::size_t first, std::size_t count) {
    if (frames_.empty()) { clear(); return; }
    first = std::min(first, frames_.size() - 1);
    count = std::clamp<std::size_t>(count, 1, frames_.size() - first);
    std::vector<Bitmap> f(frames_.begin() + static_cast<std::ptrdiff_t>(first),
                          frames_.begin() + static_cast<std::ptrdiff_t>(first + count));
    std::vector<double> d(durations_.begin() + static_cast<std::ptrdiff_t>(first),
                          durations_.begin() + static_cast<std::ptrdiff_t>(first + count));
    frames_ = std::move(f);
    durations_ = std::move(d);
}
BitmapClip BitmapClip::reversed() const {
    BitmapClip c = *this;
    c.reverseFrames();
    return c;
}
std::vector<Issue> BitmapClip::validate() const {
    std::vector<Issue> v;
    if (frames_.empty()) v.push_back({true, "clip '" + name + "' has no frames"});
    if (frames_.size() != durations_.size()) v.push_back({true, "clip durations mismatch"});
    if (crossfade < 0 || crossfade > 1) v.push_back({true, "clip crossfade 0..1"});
    for (double d : durations_)
        if (!finite(d) || d <= 0) { v.push_back({true, "clip frame duration must be > 0"}); break; }
    return v;
}
FramePick BitmapClip::pickAtPhase(double phase01) const noexcept {
    FramePick pick;
    if (frames_.empty()) return pick;
    const double total = totalDuration();
    if (total <= 0) return pick;
    double t = sane(phase01);
    switch (loop) {
        case LoopMode::Loop: t = t - std::floor(t); break;
        case LoopMode::PingPong: {
            double m = std::fmod(t, 2.0);
            if (m < 0) m += 2.0;
            t = m <= 1.0 ? m : 2.0 - m;
            break;
        }
        case LoopMode::Once:
            if (t < 0) t = 0;
            if (t >= 1.0) return pick; // past end: transparent
            break;
        case LoopMode::HoldLast: t = std::clamp(t, 0.0, 0.999999); break;
    }
    double pos = t * total;
    std::size_t idx = 0;
    while (idx + 1 < frames_.size() && pos >= durations_[idx]) {
        pos -= durations_[idx];
        ++idx;
    }
    pick.index = static_cast<int>(idx);
    pick.localT = durations_[idx] > 0 ? std::clamp(pos / durations_[idx], 0.0, 1.0) : 0;
    const double cf = std::clamp(crossfade, 0.0, 1.0);
    if (cf > 0 && frames_.size() > 1 && pick.localT > 1.0 - cf) {
        int next = -1;
        if (idx + 1 < frames_.size()) next = static_cast<int>(idx + 1);
        else if (loop == LoopMode::Loop || loop == LoopMode::PingPong) next = 0;
        if (next >= 0 && next != pick.index) {
            pick.nextIndex = next;
            pick.blend = (pick.localT - (1.0 - cf)) / cf;
        }
    }
    return pick;
}
FramePick BitmapClip::pickAtTime(double seconds) const noexcept {
    const double total = totalDuration();
    if (total <= 0) return {};
    return pickAtPhase(sane(seconds) / total);
}
Rgba BitmapClip::sampleUv(double u, double v, double phase01, fx3::WrapMode wrap,
                          fx3::SampleMode mode) const noexcept {
    const FramePick pick = pickAtPhase(phase01);
    if (pick.index < 0) return {0, 0, 0, 0};
    Rgba c = frames_[static_cast<std::size_t>(pick.index)].sample(u, v, wrap, mode);
    if (pick.nextIndex >= 0 && pick.blend > 0) {
        const Rgba n = frames_[static_cast<std::size_t>(pick.nextIndex)].sample(u, v, wrap, mode);
        c = premix(c, n, clamp01(pick.blend));
    }
    return c;
}
Bitmap BitmapClip::materialize(double phase01) const {
    if (frames_.empty()) return {};
    const FramePick pick = pickAtPhase(phase01);
    if (pick.index < 0) return Bitmap(width(), height(), {0, 0, 0, 0});
    Bitmap out = frames_[static_cast<std::size_t>(pick.index)];
    if (pick.nextIndex >= 0 && pick.blend > 0) {
        const Bitmap& next = frames_[static_cast<std::size_t>(pick.nextIndex)];
        for (int y = 0; y < out.height(); ++y)
            for (int x = 0; x < out.width(); ++x)
                out.set(x, y, premix(out.get(x, y), next.get(x, y), clamp01(pick.blend)));
    }
    return out;
}
Bitmap BitmapClip::onionSkin(std::size_t frame, int neighbours, double neighbourAlpha) const {
    if (frame >= frames_.size()) return {};
    Bitmap out(width(), height(), {0, 0, 0, 0});
    neighbours = std::clamp(neighbours, 0, 8);
    for (int d = -neighbours; d <= neighbours; ++d) {
        if (d == 0) continue;
        const long long idx = static_cast<long long>(frame) + d;
        if (idx < 0 || idx >= static_cast<long long>(frames_.size())) continue;
        compositeOver(out, frames_[static_cast<std::size_t>(idx)], 0, 0,
                      clamp01(neighbourAlpha) / std::abs(d));
    }
    compositeOver(out, frames_[frame], 0, 0, 1.0);
    return out;
}
Bitmap BitmapClip::spriteStrip() const {
    if (frames_.empty()) return {};
    Bitmap strip(width() * static_cast<int>(frames_.size()), height(), {0, 0, 0, 0});
    for (std::size_t i = 0; i < frames_.size(); ++i)
        for (int y = 0; y < height(); ++y)
            for (int x = 0; x < width(); ++x)
                strip.set(static_cast<int>(i) * width() + x, y, frames_[i].get(x, y));
    return strip;
}
bool BitmapClip::fromSpriteStrip(const Bitmap& strip, int frameWidth, BitmapClip& out,
                                 double duration) {
    if (!strip.valid() || frameWidth < 1 || strip.width() % frameWidth != 0) return false;
    BitmapClip clip;
    for (int x = 0; x < strip.width(); x += frameWidth)
        clip.addFrame(cropped(strip, x, 0, frameWidth, strip.height()), duration);
    out = std::move(clip);
    return true;
}

BitmapClip BitmapClip::scrollingText(std::string_view text, int w, int h, int frames,
                                     Rgba fg, Rgba bg, int scale) {
    BitmapClip clip;
    clip.name = "Scrolling text";
    frames = std::clamp(frames, 1, 512);
    w = std::clamp(w, 1, 1024); h = std::clamp(h, 1, 1024);
    const Bitmap strip = textBitmap(text, fg, bg, scale);
    const int travel = w + strip.width();
    const int y = std::max(0, (h - strip.height()) / 2);
    for (int i = 0; i < frames; ++i) {
        Bitmap frame(w, h, bg);
        const int x = w - static_cast<int>(std::lround(
                                 travel * static_cast<double>(i) / frames));
        compositeOver(frame, strip, x, y, 1.0);
        clip.addFrame(std::move(frame), 1.0);
    }
    return clip;
}
BitmapClip BitmapClip::expandingRings(int w, int h, int frames, const fx3::Palette& pal) {
    BitmapClip clip;
    clip.name = "Expanding rings";
    frames = std::clamp(frames, 1, 512);
    for (int i = 0; i < frames; ++i) {
        Bitmap frame(std::clamp(w, 1, 1024), std::clamp(h, 1, 1024));
        const double phase = static_cast<double>(i) / frames;
        for (int y = 0; y < frame.height(); ++y)
            for (int x = 0; x < frame.width(); ++x) {
                const double dx = (x + 0.5) / frame.width() - 0.5;
                const double dy = (y + 0.5) / frame.height() - 0.5;
                const double r = std::hypot(dx, dy) * 2;
                double t = std::fmod(r - phase, 1.0);
                if (t < 0) t += 1;
                frame.set(x, y, pal.sample(t));
            }
        clip.addFrame(std::move(frame), 1.0);
    }
    return clip;
}
BitmapClip BitmapClip::gradientSweep(int w, int h, int frames, const fx3::Palette& pal,
                                     bool vertical) {
    BitmapClip clip;
    clip.name = "Gradient sweep";
    frames = std::clamp(frames, 1, 512);
    for (int i = 0; i < frames; ++i) {
        Bitmap frame(std::clamp(w, 1, 1024), std::clamp(h, 1, 1024));
        const double phase = static_cast<double>(i) / frames;
        for (int y = 0; y < frame.height(); ++y)
            for (int x = 0; x < frame.width(); ++x) {
                double t = vertical ? (y + 0.5) / frame.height() : (x + 0.5) / frame.width();
                t = std::fmod(t + phase, 1.0);
                frame.set(x, y, pal.sample(t));
            }
        clip.addFrame(std::move(frame), 1.0);
    }
    return clip;
}
BitmapClip BitmapClip::chaseBlocks(int w, int h, int frames, int blocks, Rgba fg, Rgba bg) {
    BitmapClip clip;
    clip.name = "Chase blocks";
    frames = std::clamp(frames, 1, 512);
    blocks = std::clamp(blocks, 1, 256);
    for (int i = 0; i < frames; ++i) {
        Bitmap frame(std::clamp(w, 1, 1024), std::clamp(h, 1, 1024), bg);
        const int active = i % blocks;
        const int x0 = active * frame.width() / blocks;
        const int x1 = (active + 1) * frame.width() / blocks;
        frame.paintRect(x0, 0, std::max(1, x1 - x0), frame.height(), fg);
        clip.addFrame(std::move(frame), 1.0);
    }
    return clip;
}
BitmapClip BitmapClip::plasmaPhase(int w, int h, int frames, double scale,
                                   const fx3::Palette& pal) {
    BitmapClip clip;
    clip.name = "Plasma";
    frames = std::clamp(frames, 1, 512);
    for (int i = 0; i < frames; ++i) {
        Bitmap frame(std::clamp(w, 1, 1024), std::clamp(h, 1, 1024));
        const double ph = 2 * kPi * i / frames;
        for (int y = 0; y < frame.height(); ++y)
            for (int x = 0; x < frame.width(); ++x) {
                const double u = (x + 0.5) / frame.width(), v = (y + 0.5) / frame.height();
                const double s = std::sin(u * scale * 2 * kPi + ph) +
                                 std::sin(v * scale * 2 * kPi - ph) +
                                 std::sin((u + v) * scale * kPi + ph * 0.5);
                frame.set(x, y, pal.sample(clamp01(0.5 + s / 6)));
            }
        clip.addFrame(std::move(frame), 1.0);
    }
    return clip;
}
BitmapClip BitmapClip::starfield(int w, int h, int frames, int stars, std::uint32_t seed,
                                 Rgba fg) {
    BitmapClip clip;
    clip.name = "Starfield";
    frames = std::clamp(frames, 1, 512);
    stars = std::clamp(stars, 1, 4096);
    w = std::clamp(w, 1, 1024); h = std::clamp(h, 1, 1024);
    for (int i = 0; i < frames; ++i) {
        Bitmap frame(w, h, {0, 0, 0, 1});
        const double phase = static_cast<double>(i) / frames;
        for (int s = 0; s < stars; ++s) {
            const double ang = rand01(seed, static_cast<std::uint32_t>(s * 3)) * 2 * kPi;
            double r = std::fmod(rand01(seed, static_cast<std::uint32_t>(s * 3 + 1)) + phase, 1.0);
            const double speed = 0.4 + rand01(seed, static_cast<std::uint32_t>(s * 3 + 2));
            r = std::pow(r, 1.0 / speed);
            const int x = static_cast<int>(std::lround((0.5 + std::cos(ang) * r * 0.5) * (w - 1)));
            const int y = static_cast<int>(std::lround((0.5 + std::sin(ang) * r * 0.5) * (h - 1)));
            Rgba c = fg;
            c.a = clamp01(r * 1.5);
            frame.set(x, y, c);
        }
        clip.addFrame(std::move(frame), 1.0);
    }
    return clip;
}
BitmapClip BitmapClip::countdown(int from, int w, int h, Rgba fg, Rgba bg) {
    BitmapClip clip;
    clip.name = "Countdown";
    clip.loop = LoopMode::HoldLast;
    from = std::clamp(from, 0, 999);
    w = std::clamp(w, 1, 1024); h = std::clamp(h, 1, 1024);
    for (int n = from; n >= 0; --n) {
        Bitmap frame(w, h, bg);
        const std::string label = std::to_string(n);
        const int scale = std::max(1, std::min(h / 7, w / std::max(1, textWidth(label))));
        const int tw = textWidth(label, scale);
        drawText(frame, std::max(0, (w - tw) / 2), std::max(0, (h - 7 * scale) / 2),
                 label, fg, scale);
        clip.addFrame(std::move(frame), 1.0);
    }
    return clip;
}

// ================================================ bitmap <-> phaser bridge
namespace {
double channelValue(Rgba c, Channel ch) noexcept {
    switch (ch) {
        case Channel::Luminance: return clamp01(c.luminance() * c.a);
        case Channel::Red: return clamp01(c.r);
        case Channel::Green: return clamp01(c.g);
        case Channel::Blue: return clamp01(c.b);
        case Channel::Alpha: return clamp01(c.a);
    }
    return 0;
}
std::pair<double, double> scanUv(ScanPath path, double t) noexcept {
    switch (path) {
        case ScanPath::Row: return {t, 0.5};
        case ScanPath::ReverseRow: return {1 - t, 0.5};
        case ScanPath::Column: return {0.5, t};
        case ScanPath::ReverseColumn: return {0.5, 1 - t};
        case ScanPath::Diagonal: return {t, t};
        case ScanPath::AntiDiagonal: return {t, 1 - t};
    }
    return {t, 0.5};
}
fx2::WaveformCurve curveFromValues(std::span<const double> values) {
    fx2::WaveformCurve curve;
    std::vector<fx2::CurvePoint> pts;
    const std::size_t n = values.size();
    for (std::size_t i = 0; i < n; ++i) {
        fx2::CurvePoint p;
        p.x = n <= 1 ? 0.0 : static_cast<double>(i) / static_cast<double>(n - 1);
        p.y = clamp01(values[i]);
        p.interp = fx2::Interp::Smooth;
        pts.push_back(p);
    }
    if (pts.size() == 1) pts.push_back(pts[0]), pts[1].x = 1.0;
    curve.setPoints(std::move(pts));
    return curve;
}
} // namespace

std::vector<double> bitmapToTrack(const Bitmap& bmp, ScanPath path, Channel ch, int points,
                                  int smoothing) {
    points = std::clamp(points, 2, 1024);
    std::vector<double> values(static_cast<std::size_t>(points), 0.0);
    if (!bmp.valid()) return values;
    for (int i = 0; i < points; ++i) {
        const double t = static_cast<double>(i) / (points - 1);
        const auto [u, v] = scanUv(path, t);
        values[static_cast<std::size_t>(i)] =
            channelValue(bmp.sample(u, v, fx3::WrapMode::Clamp, fx3::SampleMode::Bilinear), ch);
    }
    for (int pass = 0; pass < std::clamp(smoothing, 0, 16); ++pass) {
        std::vector<double> next = values;
        for (int i = 0; i < points; ++i) {
            const double a = values[static_cast<std::size_t>((i - 1 + points) % points)];
            const double b = values[static_cast<std::size_t>(i)];
            const double c = values[static_cast<std::size_t>((i + 1) % points)];
            next[static_cast<std::size_t>(i)] = (a + 2 * b + c) / 4;
        }
        values = std::move(next);
    }
    return values;
}
fx2::Phaser trackToPhaser(std::span<const double> values, AttributeId attribute, std::string name) {
    fx2::Phaser p;
    p.name = std::move(name);
    p.mode = fx2::PhaserMode::Waveform;
    fx2::AttributeTrack track;
    track.attribute = attribute;
    track.low = 0.0;
    track.high = 1.0;
    track.wave.kind = fx2::WaveKind::Custom;
    track.wave.curve = curveFromValues(values);
    p.tracks.push_back(std::move(track));
    return p;
}
fx2::Phaser bitmapToPhaser(const Bitmap& bmp, ScanPath path, int points, int smoothing) {
    fx2::Phaser p;
    p.name = "Bitmap phaser";
    p.mode = fx2::PhaserMode::Waveform;
    const std::array<std::pair<AttributeId, Channel>, 4> channels{{
        {attr::Red, Channel::Red}, {attr::Green, Channel::Green},
        {attr::Blue, Channel::Blue}, {attr::Dimmer, Channel::Luminance}}};
    for (auto [attribute, ch] : channels) {
        fx2::AttributeTrack track;
        track.attribute = attribute;
        track.low = 0.0;
        track.high = 1.0;
        track.wave.kind = fx2::WaveKind::Custom;
        track.wave.curve = curveFromValues(bitmapToTrack(bmp, path, ch, points, smoothing));
        p.tracks.push_back(std::move(track));
    }
    return p;
}
fx2::Phaser bitmapColumnsToSteps(const Bitmap& bmp, double transition, std::string name) {
    fx2::Phaser p;
    p.name = std::move(name);
    p.mode = fx2::PhaserMode::Steps;
    if (!bmp.valid()) return p;
    for (int x = 0; x < bmp.width(); ++x) {
        double r = 0, g = 0, b = 0, l = 0;
        for (int y = 0; y < bmp.height(); ++y) {
            const Rgba c = bmp.get(x, y);
            r += c.r; g += c.g; b += c.b; l += c.luminance() * c.a;
        }
        const double inv = 1.0 / bmp.height();
        fx2::PhaserStep step;
        step.width = 1.0;
        step.transition = clamp01(sane(transition, 0.5));
        step.values = {{attr::Red, clamp01(r * inv)}, {attr::Green, clamp01(g * inv)},
                       {attr::Blue, clamp01(b * inv)}, {attr::Dimmer, clamp01(l * inv)}};
        p.steps.push_back(std::move(step));
    }
    return p;
}
Bitmap phaserToBitmap(const fx2::Phaser& p, int fixtures, int phases) {
    fixtures = std::clamp(fixtures, 1, 512);
    phases = std::clamp(phases, 1, 512);
    Bitmap bmp(fixtures, phases, {0, 0, 0, 1});
    const auto compiled = fx2::CompiledPhaser::compile(p);
    if (!compiled.valid()) return bmp;
    std::vector<fx2::FixtureCtx> ctx(static_cast<std::size_t>(fixtures));
    for (int i = 0; i < fixtures; ++i) {
        ctx[static_cast<std::size_t>(i)].fixtureId = i + 1;
        ctx[static_cast<std::size_t>(i)].index = static_cast<std::size_t>(i);
        ctx[static_cast<std::size_t>(i)].count = static_cast<std::size_t>(fixtures);
        ctx[static_cast<std::size_t>(i)].x = i;
        ctx[static_cast<std::size_t>(i)].pixelCol = i;
        ctx[static_cast<std::size_t>(i)].pixelCols = fixtures;
    }
    const auto bounds = fx2::SelectionBounds::compute(ctx);
    const auto attrs = compiled.attributes();
    auto colOf = [&](AttributeId a) -> long long {
        for (std::size_t i = 0; i < attrs.size(); ++i) if (attrs[i] == a) return static_cast<long long>(i);
        return -1;
    };
    const long long cr = colOf(attr::Red), cg = colOf(attr::Green), cb = colOf(attr::Blue);
    const long long cd = colOf(attr::Dimmer);
    std::vector<double> base(static_cast<std::size_t>(fixtures) * attrs.size(), 0.0);
    std::vector<double> out(base.size(), 0.0);
    for (int y = 0; y < phases; ++y) {
        compiled.evaluateBatch(ctx, bounds, base, out,
                               phases == 1 ? 0.0 : static_cast<double>(y) / phases);
        for (int x = 0; x < fixtures; ++x) {
            const std::size_t row = static_cast<std::size_t>(x) * attrs.size();
            Rgba c{0, 0, 0, 1};
            if (cr >= 0 || cg >= 0 || cb >= 0) {
                c.r = cr >= 0 ? clamp01(out[row + static_cast<std::size_t>(cr)]) : 0;
                c.g = cg >= 0 ? clamp01(out[row + static_cast<std::size_t>(cg)]) : 0;
                c.b = cb >= 0 ? clamp01(out[row + static_cast<std::size_t>(cb)]) : 0;
                if (cd >= 0) {
                    const double d = clamp01(out[row + static_cast<std::size_t>(cd)]);
                    c.r *= d; c.g *= d; c.b *= d;
                }
            } else {
                const double v = clamp01(out[row + static_cast<std::size_t>(cd >= 0 ? cd : 0)]);
                c = {v, v, v, 1};
            }
            bmp.set(x, y, c);
        }
    }
    return bmp;
}

// ============================================================ recipe model
std::string_view lineKindName(LineKind5 k) noexcept {
    switch (k) {
        case LineKind5::PhaserPreset: return "phaser-preset";
        case LineKind5::Form: return "form";
        case LineKind5::StaticValues: return "static";
        case LineKind5::Bitmap: return "bitmap";
        case LineKind5::BitmapClip: return "bitmap-clip";
        case LineKind5::NestedRecipe: return "nested-recipe";
    }
    return "?";
}
bool conditionPasses(const Condition& c, const EvalContext& ctx) noexcept {
    switch (c.kind) {
        case ConditionKind::Always: return true;
        case ConditionKind::EnergyAbove: return ctx.energy >= c.a;
        case ConditionKind::EnergyBelow: return ctx.energy <= c.a;
        case ConditionKind::BpmBetween: return ctx.bpm >= std::min(c.a, c.b) &&
                                               ctx.bpm <= std::max(c.a, c.b);
        case ConditionKind::SectionIs: return ctx.section == c.section;
        case ConditionKind::Probability: {
            const double p = clamp01(c.a);
            if (p <= 0) return false;
            if (p >= 1) return true;
            const std::uint32_t h = hash32(c.seed ^ ctx.seed ^
                static_cast<std::uint32_t>(ctx.cycleIndex * 2654435761LL));
            return (h >> 8) / 16777216.0 < p;
        }
        case ConditionKind::BeatModulo: {
            const long long m = std::max(1, c.modulo);
            long long r = ctx.cycleIndex % m;
            if (r < 0) r += m;
            return r == ((c.remainder % m) + m) % m;
        }
    }
    return true;
}
std::string explainCondition(const Condition& c) {
    std::ostringstream o;
    switch (c.kind) {
        case ConditionKind::Always: return "always";
        case ConditionKind::EnergyAbove: o << "energy >= " << c.a; break;
        case ConditionKind::EnergyBelow: o << "energy <= " << c.a; break;
        case ConditionKind::BpmBetween: o << "bpm " << c.a << ".." << c.b; break;
        case ConditionKind::SectionIs: o << "section is '" << c.section << "'"; break;
        case ConditionKind::Probability: o << "probability " << c.a << " per cycle"; break;
        case ConditionKind::BeatModulo:
            o << "every " << std::max(1, c.modulo) << " cycles (offset " << c.remainder << ")";
            break;
    }
    return o.str();
}

int Recipe5::addLine(RecipeLine5 line) {
    if (line.id == 0) {
        int maxId = 0;
        for (const auto& l : lines) maxId = std::max(maxId, l.id);
        line.id = maxId + 1;
    }
    const int id = line.id;
    lines.push_back(std::move(line));
    return id;
}
RecipeLine5* Recipe5::find(int id) noexcept {
    for (auto& l : lines) if (l.id == id) return &l;
    return nullptr;
}
const RecipeLine5* Recipe5::find(int id) const noexcept {
    for (const auto& l : lines) if (l.id == id) return &l;
    return nullptr;
}
bool Recipe5::removeLine(int id) {
    for (std::size_t i = 0; i < lines.size(); ++i)
        if (lines[i].id == id) {
            if (lines[i].locked) return false;
            lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    return false;
}
bool Recipe5::moveLine(int id, int delta) {
    for (std::size_t i = 0; i < lines.size(); ++i)
        if (lines[i].id == id) {
            const long long to = static_cast<long long>(i) + delta;
            if (to < 0 || to >= static_cast<long long>(lines.size())) return false;
            RecipeLine5 tmp = std::move(lines[i]);
            lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(i));
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(to), std::move(tmp));
            return true;
        }
    return false;
}
int Recipe5::duplicateLine(int id) {
    const RecipeLine5* src = find(id);
    if (!src) return -1;
    RecipeLine5 copy = *src;
    copy.id = 0;
    copy.name += " copy";
    copy.locked = false;
    return addLine(std::move(copy));
}
void Recipe5::setAllEnabled(bool on) noexcept {
    for (auto& l : lines) if (!l.locked) l.enabled = on;
}
void Recipe5::clearSolo() noexcept { for (auto& l : lines) l.solo = false; }
const ParamDef* Recipe5::findParam(std::string_view name) const noexcept {
    for (const auto& p : params) if (p.name == name) return &p;
    return nullptr;
}
bool Recipe5::setParam(std::string_view name, double value) noexcept {
    for (auto& p : params)
        if (p.name == name) {
            p.value = sane(value, p.value);
            if (p.max > p.min) p.value = std::clamp(p.value, p.min, p.max);
            return true;
        }
    return false;
}

std::vector<Issue> validate(const Recipe5& r) {
    std::vector<Issue> v;
    if (r.name.empty()) v.push_back({true, "recipe name is empty"});
    std::set<std::string> paramNames;
    for (const auto& p : r.params) {
        if (p.name.empty()) v.push_back({true, "param with empty name"});
        if (!paramNames.insert(p.name).second)
            v.push_back({true, "duplicate param '" + p.name + "'"});
        if (!finite(p.value)) v.push_back({true, "param '" + p.name + "' not finite"});
        if (p.max > p.min && (p.value < p.min || p.value > p.max))
            v.push_back({false, "param '" + p.name + "' default outside its range"});
    }
    std::set<int> ids;
    for (const auto& l : r.lines) {
        const std::string tag = "line '" + l.name + "': ";
        if (!ids.insert(l.id).second) v.push_back({true, tag + "duplicate line id"});
        if (l.opacity < 0 || l.opacity > 1) v.push_back({true, tag + "opacity 0..1"});
        if (!finite(l.rate) || !finite(l.size)) v.push_back({true, tag + "rate/size not finite"});
        if (l.fadeSec < 0 || l.delaySec < 0 || l.fadeOutSec < 0)
            v.push_back({true, tag + "fade/delay must be >= 0"});
        if (l.fixtureIds.empty() && l.groupName.empty() && l.kind != LineKind5::NestedRecipe)
            v.push_back({false, tag + "no target fixtures or group"});
        for (const std::string* var : {&l.rateVar, &l.sizeVar, &l.opacityVar})
            if (!var->empty() && !paramNames.count(*var))
                v.push_back({true, tag + "unknown param $" + *var});
        if (l.dependsOn >= 0 && l.dependsOn == l.id)
            v.push_back({true, tag + "depends on itself"});
        switch (l.kind) {
            case LineKind5::PhaserPreset:
                if (l.refName.empty()) v.push_back({true, tag + "missing phaser preset name"});
                break;
            case LineKind5::Form: {
                for (const auto& i : fx4::validate(l.formParams, l.form))
                    if (i.error) v.push_back({true, tag + i.message});
                break;
            }
            case LineKind5::StaticValues:
                if (l.values.empty()) v.push_back({true, tag + "static line has no values"});
                break;
            case LineKind5::Bitmap:
                if (!l.bitmap.bitmap.valid()) v.push_back({true, tag + "bitmap is empty"});
                break;
            case LineKind5::BitmapClip:
                for (const auto& i : l.clip.validate())
                    v.push_back({i.error, tag + i.message});
                break;
            case LineKind5::NestedRecipe:
                if (l.nestedName.empty()) v.push_back({true, tag + "missing nested recipe name"});
                if (l.nestedName == r.name) v.push_back({true, tag + "recipe nests itself"});
                break;
        }
        const Condition& c = l.condition;
        if (c.kind == ConditionKind::Probability && (c.a < 0 || c.a > 1))
            v.push_back({true, tag + "probability 0..1"});
        if (c.kind == ConditionKind::BeatModulo && c.modulo < 1)
            v.push_back({true, tag + "beat modulo must be >= 1"});
        if (c.kind == ConditionKind::SectionIs && c.section.empty())
            v.push_back({true, tag + "section condition needs a section name"});
    }
    for (const auto& l : r.lines)
        if (l.dependsOn >= 0 && !ids.count(l.dependsOn))
            v.push_back({true, "line '" + l.name + "': dependsOn unknown line id"});
    return v;
}

std::map<std::string, double> resolveParams(const Recipe5& r,
                                            const std::map<std::string, double>& overrides,
                                            std::vector<Issue>* issues) {
    std::map<std::string, double> out;
    for (const auto& p : r.params) {
        double value = p.value;
        const auto it = overrides.find(p.name);
        if (it != overrides.end()) value = sane(it->second, value);
        if (p.max > p.min) value = std::clamp(value, p.min, p.max);
        out[p.name] = value;
    }
    if (issues)
        for (const auto& [name, value] : overrides) {
            (void)value;
            if (!out.count(name))
                issues->push_back({false, "unknown param override $" + name + " ignored"});
        }
    return out;
}

void RecipeHistory5::push(Recipe5 state) {
    undo_.push_back(std::move(state));
    if (undo_.size() > capacity) undo_.erase(undo_.begin());
    redo_.clear();
}
bool RecipeHistory5::undo(Recipe5& current) {
    if (undo_.empty()) return false;
    redo_.push_back(std::move(current));
    current = std::move(undo_.back());
    undo_.pop_back();
    return true;
}
bool RecipeHistory5::redo(Recipe5& current) {
    if (redo_.empty()) return false;
    undo_.push_back(std::move(current));
    current = std::move(redo_.back());
    redo_.pop_back();
    return true;
}

// ------------------------------------------------------------ serialization
namespace {
void writeBitmapEffect(std::ostringstream& o, const fx3::BitmapEffect& b) {
    o << "bitmap " << enc(b.name) << ' ' << static_cast<int>(b.wrap) << ' '
      << static_cast<int>(b.sampling) << ' ' << static_cast<int>(b.coords) << ' '
      << static_cast<int>(b.mapping) << ' ' << num(b.scrollX) << ' ' << num(b.scrollY) << ' '
      << num(b.rotationPerCycle) << ' ' << num(b.zoomPulse) << ' ' << num(b.phaseOffset) << ' '
      << (b.pingPong ? 1 : 0) << ' ' << (b.invert ? 1 : 0) << ' ' << num(b.threshold) << ' '
      << num(b.brightness) << ' ' << num(b.contrast) << ' ' << num(b.gamma) << ' '
      << num(b.hueShiftDeg) << ' ' << num(b.saturation) << ' ' << num(b.alphaScale) << "\n";
    const auto& t = b.transform;
    o << "btransform " << num(t.offsetX) << ' ' << num(t.offsetY) << ' ' << num(t.scaleX) << ' '
      << num(t.scaleY) << ' ' << num(t.rotationDeg) << ' ' << num(t.anchorX) << ' '
      << num(t.anchorY) << ' ' << (t.flipX ? 1 : 0) << ' ' << (t.flipY ? 1 : 0) << ' '
      << num(t.tileX) << ' ' << num(t.tileY) << "\n";
    o << "bpalette";
    for (const auto& s : b.palette.stops())
        o << ' ' << num(s.pos) << ':' << num(s.color.r) << ',' << num(s.color.g) << ','
          << num(s.color.b) << ',' << num(s.color.a);
    o << "\nbpixels " << b.bitmap.width() << ' ' << b.bitmap.height() << ' '
      << (b.bitmap.valid() ? b.bitmap.toHex() : std::string("-")) << "\n";
}
bool readDoubles(const std::vector<std::string>& tok, std::size_t from, std::size_t count,
                 std::vector<double>& out) {
    if (tok.size() < from + count) return false;
    out.clear();
    for (std::size_t i = 0; i < count; ++i) {
        double d = 0;
        if (!parseDouble(tok[from + i], d)) return false;
        out.push_back(d);
    }
    return true;
}
bool readBitmapEffectLine(const std::vector<std::string>& tok, fx3::BitmapEffect& b) {
    // bitmap name wrap sampling coords mapping + 13 numbers/flags
    if (tok.size() != 20) return false;
    long long wrap = 0, sampling = 0, coords = 0, mapping = 0;
    if (!dec(tok[1], b.name) || !parseInt(tok[2], wrap) || !parseInt(tok[3], sampling) ||
        !parseInt(tok[4], coords) || !parseInt(tok[5], mapping))
        return false;
    b.wrap = static_cast<fx3::WrapMode>(std::clamp<long long>(wrap, 0, 3));
    b.sampling = static_cast<fx3::SampleMode>(std::clamp<long long>(sampling, 0, 1));
    b.coords = static_cast<fx3::CoordMode>(std::clamp<long long>(coords, 0, 3));
    b.mapping = static_cast<fx3::MappingMode>(std::clamp<long long>(mapping, 0, 5));
    std::vector<double> d;
    if (!readDoubles(tok, 6, 5, d)) return false;
    b.scrollX = d[0]; b.scrollY = d[1]; b.rotationPerCycle = d[2];
    b.zoomPulse = d[3]; b.phaseOffset = d[4];
    long long ping = 0, inv = 0;
    if (!parseInt(tok[11], ping) || !parseInt(tok[12], inv)) return false;
    b.pingPong = ping != 0;
    b.invert = inv != 0;
    if (!readDoubles(tok, 13, 6, d)) return false;
    b.threshold = d[0]; b.brightness = d[1]; b.contrast = d[2];
    b.gamma = d[3]; b.hueShiftDeg = d[4]; b.saturation = d[5];
    // alphaScale is token 19
    return parseDouble(tok[19], b.alphaScale);
}
void writeClipBody(std::ostringstream& o, const BitmapClip& clip) {
    o << "clip " << enc(clip.name) << ' ' << static_cast<int>(clip.loop) << ' '
      << num(clip.crossfade) << "\n";
    for (std::size_t i = 0; i < clip.frameCount(); ++i)
        o << "frame " << num(clip.durations()[i]) << ' ' << clip.frames()[i].width() << ' '
          << clip.frames()[i].height() << ' ' << clip.frames()[i].toHex() << "\n";
    o << "clipend\n";
}
} // namespace

std::string toText(const BitmapClip& clip) {
    std::ostringstream o;
    o << "FX5CLIP 1\n";
    writeClipBody(o, clip);
    o << "end\n";
    return o.str();
}
bool fromText(std::string_view text, BitmapClip& out, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    BitmapClip clip;
    bool sawHeader = false, sawClip = false, sawEnd = false;
    for (const std::string& line : splitLines(text)) {
        const auto tok = splitWs(line);
        if (tok.empty()) continue;
        if (tok[0] == "FX5CLIP") { sawHeader = tok.size() == 2 && tok[1] == "1"; }
        else if (tok[0] == "clip") {
            long long loop = 0;
            if (tok.size() != 4 || !dec(tok[1], clip.name) || !parseInt(tok[2], loop) ||
                !parseDouble(tok[3], clip.crossfade))
                return fail("bad clip line");
            clip.loop = static_cast<LoopMode>(std::clamp<long long>(loop, 0, 3));
            sawClip = true;
        } else if (tok[0] == "frame") {
            double dur = 0; long long w = 0, h = 0;
            if (tok.size() != 5 || !parseDouble(tok[1], dur) || !parseInt(tok[2], w) ||
                !parseInt(tok[3], h))
                return fail("bad frame line");
            Bitmap bmp;
            if (!bmp.fromHex(static_cast<int>(w), static_cast<int>(h), tok[4]))
                return fail("bad frame pixels");
            clip.addFrame(std::move(bmp), dur);
        } else if (tok[0] == "clipend") { /* marker */ }
        else if (tok[0] == "end") sawEnd = true;
        else return fail("unknown clip keyword");
    }
    if (!sawHeader || !sawClip || !sawEnd) return fail("incomplete clip text");
    out = std::move(clip);
    return true;
}

std::string toText(const Recipe5& r) {
    std::ostringstream o;
    o << "FX5RECIPE 1\n";
    o << "name " << enc(r.name) << "\ndescription " << enc(r.description)
      << "\ncategory " << enc(r.category) << "\nauthor " << enc(r.author)
      << "\nversion " << r.version << "\ntags";
    for (const auto& t : r.tags) o << ' ' << enc(t);
    o << "\n";
    for (const auto& p : r.params)
        o << "param " << enc(p.name) << ' ' << num(p.value) << ' ' << num(p.min) << ' '
          << num(p.max) << ' ' << enc(p.description) << "\n";
    for (const auto& l : r.lines) {
        o << "line " << l.id << ' ' << enc(l.name) << ' ' << static_cast<int>(l.kind) << ' '
          << enc(l.refName) << ' ' << enc(l.nestedName) << ' ' << enc(l.groupName) << ' '
          << num(l.fadeSec) << ' ' << num(l.delaySec) << ' ' << num(l.fadeOutSec) << ' '
          << num(l.rate) << ' ' << num(l.size) << ' ' << num(l.opacity) << ' '
          << num(l.phaseOffset) << ' ' << l.rateMasterId << ' ' << l.sizeMasterId << ' '
          << static_cast<int>(l.blend) << ' ' << l.priority << ' ' << (l.enabled ? 1 : 0)
          << ' ' << (l.solo ? 1 : 0) << ' ' << (l.locked ? 1 : 0) << ' '
          << (l.useMatricks ? 1 : 0) << ' ' << l.layout.columns << ' ' << l.dependsOn << ' '
          << enc(l.excludeGroup) << ' ' << enc(l.rateVar) << ' ' << enc(l.sizeVar) << ' '
          << enc(l.opacityVar) << "\n";
        o << "condition " << static_cast<int>(l.condition.kind) << ' ' << num(l.condition.a)
          << ' ' << num(l.condition.b) << ' ' << enc(l.condition.section) << ' '
          << l.condition.modulo << ' ' << l.condition.remainder << ' ' << l.condition.seed
          << "\n";
        o << "fixtures";
        for (int f : l.fixtureIds) o << ' ' << f;
        o << "\nvalues";
        for (const auto& v : l.values) o << ' ' << v.attribute << ':' << num(v.value);
        const fx4::FormParams& p = l.formParams;
        o << "\nform " << fx4::formName(l.form) << ' ' << num(p.centerX) << ' ' << num(p.centerY)
          << ' ' << num(p.sizeX) << ' ' << num(p.sizeY) << ' ' << num(p.low) << ' '
          << num(p.high) << ' ' << num(p.rotationDeg) << ' ' << p.direction << ' '
          << num(p.phaseY) << ' ' << num(p.ratioY) << ' ' << p.sides << ' '
          << num(p.innerRatio) << ' ' << num(p.width) << ' ' << p.seed << ' ' << p.points
          << ' ' << p.attributeX << ' ' << p.attributeY;
        for (double c : p.colorA) o << ' ' << num(c);
        for (double c : p.colorB) o << ' ' << num(c);
        for (double c : p.colorC) o << ' ' << num(c);
        o << "\ncoords";
        for (const auto& c : l.layout.coords) o << ' ' << c[0] << ',' << c[1] << ',' << c[2];
        o << "\n";
        writeBitmapEffect(o, l.bitmap);
        writeClipBody(o, l.clip);
        o << "matricks-begin\n" << fx4::toText(l.matricks) << "matricks-end\n";
    }
    o << "end\n";
    return o.str();
}

bool fromText(std::string_view text, Recipe5& out, std::string* error) {
    auto fail = [&](const std::string& m) { if (error) *error = m; return false; };
    Recipe5 r;
    bool sawHeader = false, sawEnd = false;
    RecipeLine5* cur = nullptr;
    bool inMatricks = false;
    std::string matricksText;
    for (const std::string& line : splitLines(text)) {
        if (inMatricks) {
            if (line == "matricks-end") {
                inMatricks = false;
                if (!cur || !fx4::fromText(matricksText, cur->matricks))
                    return fail("bad matricks block");
                matricksText.clear();
            } else matricksText += line + "\n";
            continue;
        }
        const auto tok = splitWs(line);
        if (tok.empty()) continue;
        const std::string& kw = tok[0];
        if (kw == "FX5RECIPE") {
            if (tok.size() != 2 || tok[1] != "1") return fail("bad recipe header");
            sawHeader = true;
        } else if (kw == "name" || kw == "description" || kw == "category" || kw == "author") {
            if (tok.size() != 2) return fail("bad " + kw);
            std::string* dst = kw == "name" ? &r.name : kw == "description" ? &r.description
                               : kw == "category" ? &r.category : &r.author;
            if (!dec(tok[1], *dst)) return fail("bad encoding");
        } else if (kw == "version") {
            long long v = 0;
            if (tok.size() != 2 || !parseInt(tok[1], v)) return fail("bad version");
            r.version = static_cast<int>(v);
        } else if (kw == "tags") {
            r.tags.clear();
            for (std::size_t i = 1; i < tok.size(); ++i) {
                std::string t;
                if (!dec(tok[i], t)) return fail("bad tag");
                r.tags.push_back(std::move(t));
            }
        } else if (kw == "param") {
            if (tok.size() != 6) return fail("bad param");
            ParamDef p;
            if (!dec(tok[1], p.name) || !parseDouble(tok[2], p.value) ||
                !parseDouble(tok[3], p.min) || !parseDouble(tok[4], p.max) ||
                !dec(tok[5], p.description))
                return fail("bad param values");
            r.params.push_back(std::move(p));
        } else if (kw == "line") {
            if (tok.size() != 28) return fail("bad line record");
            RecipeLine5 l;
            long long id = 0, kind = 0, rm = 0, sm = 0, blend = 0, prio = 0, en = 0, solo = 0,
                      locked = 0, useM = 0, cols = 0, dep = 0;
            std::vector<double> d;
            if (!parseInt(tok[1], id) || !dec(tok[2], l.name) || !parseInt(tok[3], kind) ||
                !dec(tok[4], l.refName) || !dec(tok[5], l.nestedName) ||
                !dec(tok[6], l.groupName) || !readDoubles(tok, 7, 7, d) ||
                !parseInt(tok[14], rm) || !parseInt(tok[15], sm) || !parseInt(tok[16], blend) ||
                !parseInt(tok[17], prio) || !parseInt(tok[18], en) || !parseInt(tok[19], solo) ||
                !parseInt(tok[20], locked) || !parseInt(tok[21], useM) ||
                !parseInt(tok[22], cols) || !parseInt(tok[23], dep) ||
                !dec(tok[24], l.excludeGroup) || !dec(tok[25], l.rateVar) ||
                !dec(tok[26], l.sizeVar) || !dec(tok[27], l.opacityVar))
                return fail("bad line values");
            l.id = static_cast<int>(id);
            l.kind = static_cast<LineKind5>(std::clamp<long long>(kind, 0, 5));
            l.fadeSec = d[0]; l.delaySec = d[1]; l.fadeOutSec = d[2]; l.rate = d[3];
            l.size = d[4]; l.opacity = d[5]; l.phaseOffset = d[6];
            l.rateMasterId = static_cast<int>(rm);
            l.sizeMasterId = static_cast<int>(sm);
            l.blend = static_cast<BlendMode>(std::clamp<long long>(blend, 0, 7));
            l.priority = static_cast<int>(prio);
            l.enabled = en != 0; l.solo = solo != 0; l.locked = locked != 0;
            l.useMatricks = useM != 0;
            l.layout.columns = static_cast<int>(cols);
            l.dependsOn = static_cast<int>(dep);
            r.lines.push_back(std::move(l));
            cur = &r.lines.back();
        } else if (!cur) {
            return fail("record outside line: " + kw);
        } else if (kw == "condition") {
            long long kind = 0, modulo = 0, rem = 0, seed = 0;
            if (tok.size() != 8 || !parseInt(tok[1], kind) ||
                !parseDouble(tok[2], cur->condition.a) || !parseDouble(tok[3], cur->condition.b) ||
                !dec(tok[4], cur->condition.section) || !parseInt(tok[5], modulo) ||
                !parseInt(tok[6], rem) || !parseInt(tok[7], seed))
                return fail("bad condition");
            cur->condition.kind = static_cast<ConditionKind>(std::clamp<long long>(kind, 0, 6));
            cur->condition.modulo = static_cast<int>(modulo);
            cur->condition.remainder = static_cast<int>(rem);
            cur->condition.seed = static_cast<std::uint32_t>(seed);
        } else if (kw == "fixtures") {
            cur->fixtureIds.clear();
            for (std::size_t i = 1; i < tok.size(); ++i) {
                long long f = 0;
                if (!parseInt(tok[i], f)) return fail("bad fixture id");
                cur->fixtureIds.push_back(static_cast<int>(f));
            }
        } else if (kw == "values") {
            cur->values.clear();
            for (std::size_t i = 1; i < tok.size(); ++i) {
                const auto colon = tok[i].find(':');
                long long a = 0; double v = 0;
                if (colon == std::string::npos ||
                    !parseInt(std::string_view(tok[i]).substr(0, colon), a) ||
                    !parseDouble(std::string_view(tok[i]).substr(colon + 1), v))
                    return fail("bad static value");
                cur->values.push_back({static_cast<AttributeId>(a), v});
            }
        } else if (kw == "form") {
            // form name + 7 doubles + direction + 2 doubles + sides + 2 doubles
            // + seed + points + attrX + attrY + 9 colour doubles = 28 tokens
            if (tok.size() != 28 || !fx4::formFromName(tok[1], cur->form))
                return fail("bad form record");
            fx4::FormParams& p = cur->formParams;
            std::vector<double> d;
            long long direction = 0, sides = 0, seed = 0, points = 0, ax = 0, ay = 0;
            if (!readDoubles(tok, 2, 7, d)) return fail("bad form values");
            p.centerX = d[0]; p.centerY = d[1]; p.sizeX = d[2]; p.sizeY = d[3];
            p.low = d[4]; p.high = d[5]; p.rotationDeg = d[6];
            if (!parseInt(tok[9], direction) || !readDoubles(tok, 10, 2, d))
                return fail("bad form values");
            p.direction = static_cast<int>(direction);
            p.phaseY = d[0]; p.ratioY = d[1];
            if (!parseInt(tok[12], sides) || !readDoubles(tok, 13, 2, d))
                return fail("bad form values");
            p.sides = static_cast<int>(sides);
            p.innerRatio = d[0]; p.width = d[1];
            if (!parseInt(tok[15], seed) || !parseInt(tok[16], points) ||
                !parseInt(tok[17], ax) || !parseInt(tok[18], ay) || !readDoubles(tok, 19, 9, d))
                return fail("bad form values");
            p.seed = static_cast<std::uint32_t>(seed);
            p.points = static_cast<int>(points);
            p.attributeX = static_cast<AttributeId>(ax);
            p.attributeY = static_cast<AttributeId>(ay);
            p.colorA = {d[0], d[1], d[2]};
            p.colorB = {d[3], d[4], d[5]};
            p.colorC = {d[6], d[7], d[8]};
        } else if (kw == "coords") {
            cur->layout.coords.clear();
            for (std::size_t i = 1; i < tok.size(); ++i) {
                long long xyz[3] = {0, 0, 0};
                std::size_t pos = 0;
                bool ok = true;
                for (int k = 0; k < 3; ++k) {
                    const auto comma = tok[i].find(',', pos);
                    const std::string part = tok[i].substr(
                        pos, comma == std::string::npos ? std::string::npos : comma - pos);
                    if (!parseInt(part, xyz[k])) ok = false;
                    pos = comma == std::string::npos ? tok[i].size() : comma + 1;
                }
                if (!ok) return fail("bad coord");
                cur->layout.coords.push_back({static_cast<int>(xyz[0]), static_cast<int>(xyz[1]),
                                              static_cast<int>(xyz[2])});
            }
        } else if (kw == "bitmap") {
            if (!readBitmapEffectLine(tok, cur->bitmap)) return fail("bad bitmap record");
        } else if (kw == "btransform") {
            std::vector<double> d;
            long long fx = 0, fy = 0;
            if (tok.size() != 12 || !readDoubles(tok, 1, 7, d) || !parseInt(tok[8], fx) ||
                !parseInt(tok[9], fy))
                return fail("bad btransform");
            auto& t = cur->bitmap.transform;
            t.offsetX = d[0]; t.offsetY = d[1]; t.scaleX = d[2]; t.scaleY = d[3];
            t.rotationDeg = d[4]; t.anchorX = d[5]; t.anchorY = d[6];
            t.flipX = fx != 0; t.flipY = fy != 0;
            if (!parseDouble(tok[10], t.tileX) || !parseDouble(tok[11], t.tileY))
                return fail("bad btransform tile");
        } else if (kw == "bpalette") {
            std::vector<fx3::PaletteStop> stops;
            for (std::size_t i = 1; i < tok.size(); ++i) {
                const auto colon = tok[i].find(':');
                if (colon == std::string::npos) return fail("bad palette stop");
                double pos = 0;
                if (!parseDouble(std::string_view(tok[i]).substr(0, colon), pos))
                    return fail("bad palette stop");
                std::vector<double> rgba;
                std::string rest = tok[i].substr(colon + 1);
                std::size_t p0 = 0;
                while (true) {
                    const auto comma = rest.find(',', p0);
                    double v = 0;
                    if (!parseDouble(rest.substr(p0, comma == std::string::npos
                                                         ? std::string::npos : comma - p0), v))
                        return fail("bad palette colour");
                    rgba.push_back(v);
                    if (comma == std::string::npos) break;
                    p0 = comma + 1;
                }
                if (rgba.size() != 4) return fail("bad palette colour");
                stops.push_back({pos, {rgba[0], rgba[1], rgba[2], rgba[3]}});
            }
            cur->bitmap.palette.setStops(std::move(stops));
        } else if (kw == "bpixels") {
            long long w = 0, h = 0;
            if (tok.size() != 4 || !parseInt(tok[1], w) || !parseInt(tok[2], h))
                return fail("bad bpixels");
            if (tok[3] == "-") cur->bitmap.bitmap = Bitmap{};
            else if (!cur->bitmap.bitmap.fromHex(static_cast<int>(w), static_cast<int>(h), tok[3]))
                return fail("bad bitmap pixels");
        } else if (kw == "clip") {
            long long loop = 0;
            if (tok.size() != 4 || !dec(tok[1], cur->clip.name) || !parseInt(tok[2], loop) ||
                !parseDouble(tok[3], cur->clip.crossfade))
                return fail("bad clip record");
            cur->clip.loop = static_cast<LoopMode>(std::clamp<long long>(loop, 0, 3));
            cur->clip.clear();
        } else if (kw == "frame") {
            double dur = 0; long long w = 0, h = 0;
            if (tok.size() != 5 || !parseDouble(tok[1], dur) || !parseInt(tok[2], w) ||
                !parseInt(tok[3], h))
                return fail("bad frame record");
            Bitmap bmp;
            if (!bmp.fromHex(static_cast<int>(w), static_cast<int>(h), tok[4]))
                return fail("bad frame pixels");
            cur->clip.addFrame(std::move(bmp), dur);
        } else if (kw == "clipend") {
            // marker
        } else if (kw == "matricks-begin") {
            inMatricks = true;
            matricksText.clear();
        } else if (kw == "end") {
            sawEnd = true;
            cur = nullptr;
        } else {
            return fail("unknown keyword: " + kw);
        }
    }
    if (!sawHeader || !sawEnd || inMatricks) return fail("incomplete recipe text");
    out = std::move(r);
    return true;
}

// ------------------------------------------------------------ batch edits
int remapAttributes(Recipe5& r, const std::map<AttributeId, AttributeId>& map) {
    int touched = 0;
    auto remap = [&](AttributeId& a) {
        const auto it = map.find(a);
        if (it != map.end() && it->second != a) { a = it->second; return true; }
        return false;
    };
    for (auto& l : r.lines) {
        bool any = false;
        for (auto& v : l.values) any = remap(v.attribute) || any;
        any = remap(l.formParams.attributeX) || any;
        any = remap(l.formParams.attributeY) || any;
        if (any) ++touched;
    }
    return touched;
}
int retargetGroup(Recipe5& r, std::string_view from, std::string_view to) {
    int touched = 0;
    for (auto& l : r.lines)
        if (l.groupName == from) { l.groupName = std::string(to); ++touched; }
    return touched;
}
int scaleRates(Recipe5& r, double factor) noexcept {
    const double f = sane(factor, 1.0);
    for (auto& l : r.lines) l.rate *= f;
    return static_cast<int>(r.lines.size());
}
int shiftHues(Recipe5& r, double degrees) {
    int touched = 0;
    for (auto& l : r.lines) {
        bool any = false;
        if (l.kind == LineKind5::Bitmap || l.kind == LineKind5::BitmapClip) {
            l.bitmap.hueShiftDeg += degrees;
            any = true;
        }
        if (l.kind == LineKind5::Form && fx4::isColorForm(l.form)) {
            for (auto* col : {&l.formParams.colorA, &l.formParams.colorB, &l.formParams.colorC}) {
                fx3::Hsv hsv = fx3::rgbToHsv({(*col)[0], (*col)[1], (*col)[2], 1});
                hsv.h = std::fmod(hsv.h + degrees, 360.0);
                if (hsv.h < 0) hsv.h += 360.0;
                const Rgba c = fx3::hsvToRgb(hsv);
                *col = {c.r, c.g, c.b};
            }
            any = true;
        }
        if (any) ++touched;
    }
    return touched;
}
Recipe5 variation(const Recipe5& r, std::uint32_t seed, double amount) {
    Recipe5 out = r;
    out.name = r.name + " (variation)";
    const double amt = std::clamp(sane(amount, 0.25), 0.0, 1.0);
    std::uint32_t i = 0;
    auto jitter = [&](double v, double lo, double hi) {
        const double f = 1.0 + (rand01(seed, i++) * 2 - 1) * amt;
        return std::clamp(v * f, lo, hi);
    };
    for (auto& l : out.lines) {
        l.rate = jitter(l.rate, 0.05, 8.0);
        l.size = jitter(l.size, 0.0, 2.0);
        l.opacity = jitter(l.opacity, 0.05, 1.0);
        l.phaseOffset += (rand01(seed, i++) * 2 - 1) * amt * 0.5;
        if (l.kind == LineKind5::Bitmap || l.kind == LineKind5::BitmapClip)
            l.bitmap.hueShiftDeg += (rand01(seed, i++) * 2 - 1) * amt * 120;
        if (l.kind == LineKind5::Form) {
            l.formParams.sizeX = jitter(l.formParams.sizeX, 0.02, 0.5);
            l.formParams.sizeY = jitter(l.formParams.sizeY, 0.02, 0.5);
        }
    }
    return out;
}
RecipeDiff diffRecipes(const Recipe5& a, const Recipe5& b) {
    RecipeDiff diff;
    diff.paramsChanged = a.params.size() != b.params.size();
    if (!diff.paramsChanged)
        for (std::size_t i = 0; i < a.params.size(); ++i)
            if (a.params[i].name != b.params[i].name || a.params[i].value != b.params[i].value)
                diff.paramsChanged = true;
    for (const auto& lb : b.lines) {
        const RecipeLine5* la = a.find(lb.id);
        if (!la) { diff.addedLines.push_back(lb.name); continue; }
        std::vector<std::string> fields;
        if (la->name != lb.name) fields.push_back("name");
        if (la->kind != lb.kind) fields.push_back("kind");
        if (la->rate != lb.rate) fields.push_back("rate");
        if (la->size != lb.size) fields.push_back("size");
        if (la->opacity != lb.opacity) fields.push_back("opacity");
        if (la->priority != lb.priority) fields.push_back("priority");
        if (la->enabled != lb.enabled) fields.push_back("enabled");
        if (la->fixtureIds != lb.fixtureIds || la->groupName != lb.groupName)
            fields.push_back("target");
        if (la->condition.kind != lb.condition.kind) fields.push_back("condition");
        if (!fields.empty()) {
            std::string entry = lb.name + ": ";
            for (std::size_t i = 0; i < fields.size(); ++i) {
                if (i) entry += ", ";
                entry += fields[i];
            }
            diff.changedLines.push_back(std::move(entry));
        }
    }
    for (const auto& la : a.lines)
        if (!b.find(la.id)) diff.removedLines.push_back(la.name);
    return diff;
}

// ============================================================ recipe library
int RecipeLibrary::store(Recipe5 recipe, bool overwriteSameNameCategory) {
    if (overwriteSameNameCategory)
        for (auto& e : entries_)
            if (e.recipe.name == recipe.name && e.recipe.category == recipe.category) {
                e.recipe = std::move(recipe);
                return e.id;
            }
    LibraryEntry entry;
    entry.id = nextId_++;
    entry.recipe = std::move(recipe);
    entries_.push_back(std::move(entry));
    return entries_.back().id;
}
const LibraryEntry* RecipeLibrary::recall(int id) const noexcept {
    for (const auto& e : entries_) if (e.id == id) return &e;
    return nullptr;
}
const Recipe5* RecipeLibrary::recallByName(std::string_view name) const noexcept {
    for (const auto& e : entries_) if (e.recipe.name == name) return &e.recipe;
    return nullptr;
}
LibraryEntry* RecipeLibrary::recallEntryByName(std::string_view name) noexcept {
    for (auto& e : entries_) if (e.recipe.name == name) return &e;
    return nullptr;
}
bool RecipeLibrary::remove(int id) {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].id == id) {
            entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    return false;
}
int RecipeLibrary::duplicate(int id, std::string newName) {
    const LibraryEntry* src = recall(id);
    if (!src) return -1;
    Recipe5 copy = src->recipe;
    copy.name = newName.empty() ? copy.name + " copy" : std::move(newName);
    return store(std::move(copy), false);
}
bool RecipeLibrary::rename(int id, std::string name) {
    for (auto& e : entries_)
        if (e.id == id) { e.recipe.name = std::move(name); return true; }
    return false;
}
bool RecipeLibrary::setFavorite(int id, bool on) {
    for (auto& e : entries_) if (e.id == id) { e.favorite = on; return true; }
    return false;
}
bool RecipeLibrary::setRating(int id, int rating) {
    for (auto& e : entries_)
        if (e.id == id) { e.rating = std::clamp(rating, 0, 5); return true; }
    return false;
}
bool RecipeLibrary::recordUse(int id) {
    for (auto& e : entries_) if (e.id == id) { ++e.useCount; return true; }
    return false;
}
std::vector<const LibraryEntry*> RecipeLibrary::search(std::string_view query) const {
    std::vector<const LibraryEntry*> out;
    for (const auto& e : entries_) {
        bool hit = containsCi(e.recipe.name, query) || containsCi(e.recipe.category, query) ||
                   containsCi(e.recipe.description, query);
        for (const auto& t : e.recipe.tags) hit = hit || containsCi(t, query);
        if (hit) out.push_back(&e);
    }
    return out;
}
std::vector<const LibraryEntry*> RecipeLibrary::filter(std::string_view category,
                                                       std::string_view tag, bool favoritesOnly,
                                                       int minRating) const {
    std::vector<const LibraryEntry*> out;
    for (const auto& e : entries_) {
        if (!category.empty() && e.recipe.category != category) continue;
        if (favoritesOnly && !e.favorite) continue;
        if (e.rating < minRating) continue;
        if (!tag.empty() &&
            std::find(e.recipe.tags.begin(), e.recipe.tags.end(), tag) == e.recipe.tags.end())
            continue;
        out.push_back(&e);
    }
    return out;
}
std::vector<std::string> RecipeLibrary::categories() const {
    std::set<std::string> set;
    for (const auto& e : entries_) set.insert(e.recipe.category);
    return {set.begin(), set.end()};
}
std::vector<std::string> RecipeLibrary::tags() const {
    std::set<std::string> set;
    for (const auto& e : entries_)
        for (const auto& t : e.recipe.tags) set.insert(t);
    return {set.begin(), set.end()};
}
std::vector<const LibraryEntry*> RecipeLibrary::sorted(LibrarySort mode) const {
    std::vector<const LibraryEntry*> out;
    for (const auto& e : entries_) out.push_back(&e);
    std::stable_sort(out.begin(), out.end(), [&](const LibraryEntry* a, const LibraryEntry* b) {
        switch (mode) {
            case LibrarySort::Name: return a->recipe.name < b->recipe.name;
            case LibrarySort::Category:
                return a->recipe.category != b->recipe.category
                           ? a->recipe.category < b->recipe.category
                           : a->recipe.name < b->recipe.name;
            case LibrarySort::MostUsed: return a->useCount > b->useCount;
            case LibrarySort::Rating: return a->rating > b->rating;
            case LibrarySort::FavoritesFirst:
                return a->favorite != b->favorite ? a->favorite : a->recipe.name < b->recipe.name;
        }
        return false;
    });
    return out;
}
int RecipeLibrary::merge(const RecipeLibrary& other, bool overwrite) {
    int count = 0;
    for (const auto& e : other.entries_) {
        const bool exists = recallByName(e.recipe.name) != nullptr;
        if (exists && !overwrite) continue;
        store(e.recipe, overwrite);
        ++count;
    }
    return count;
}
std::vector<Issue> RecipeLibrary::validateAll() const {
    std::vector<Issue> v;
    for (const auto& e : entries_)
        for (const auto& i : validate(e.recipe))
            v.push_back({i.error, e.recipe.name + ": " + i.message});
    return v;
}
std::string RecipeLibrary::exportText() const {
    std::ostringstream o;
    o << "FX5LIBRARY 1\n";
    for (const auto& e : entries_) {
        o << "entry " << (e.favorite ? 1 : 0) << ' ' << e.rating << ' ' << e.useCount << "\n";
        o << toText(e.recipe);
    }
    o << "library-end\n";
    return o.str();
}
int RecipeLibrary::importText(std::string_view text, std::string* error) {
    // Split into per-recipe blocks at FX5RECIPE markers; atomic on error.
    const auto lines = splitLines(text);
    if (lines.empty() || lines[0] != "FX5LIBRARY 1") {
        if (error) *error = "bad library header";
        return -1;
    }
    struct Pending { Recipe5 recipe; bool favorite = false; int rating = 0, useCount = 0; };
    std::vector<Pending> pending;
    std::size_t i = 1;
    while (i < lines.size()) {
        if (lines[i].empty()) { ++i; continue; }
        if (lines[i] == "library-end") break;
        const auto tok = splitWs(lines[i]);
        long long fav = 0, rating = 0, uses = 0;
        if (tok.size() != 4 || tok[0] != "entry" || !parseInt(tok[1], fav) ||
            !parseInt(tok[2], rating) || !parseInt(tok[3], uses)) {
            if (error) *error = "bad library entry";
            return -1;
        }
        ++i;
        std::string block;
        bool closed = false;
        bool inMatricks = false; // matricks blocks contain their own "end"
        while (i < lines.size()) {
            block += lines[i] + "\n";
            if (lines[i] == "matricks-begin") inMatricks = true;
            else if (lines[i] == "matricks-end") inMatricks = false;
            else if (lines[i] == "end" && !inMatricks) { closed = true; ++i; break; }
            ++i;
        }
        if (!closed) {
            if (error) *error = "unterminated recipe in library";
            return -1;
        }
        Pending p;
        p.favorite = fav != 0;
        p.rating = static_cast<int>(rating);
        p.useCount = static_cast<int>(uses);
        if (!fromText(block, p.recipe, error)) return -1;
        pending.push_back(std::move(p));
    }
    int count = 0;
    for (auto& p : pending) {
        const int id = store(std::move(p.recipe));
        setFavorite(id, p.favorite);
        setRating(id, p.rating);
        for (auto& e : entries_) if (e.id == id) e.useCount = p.useCount;
        ++count;
    }
    return count;
}

namespace {
RecipeLine5 baseLine(std::string name, LineKind5 kind, int priority = 0) {
    RecipeLine5 l;
    l.name = std::move(name);
    l.kind = kind;
    l.groupName = "All";
    l.priority = priority;
    return l;
}
fx3::BitmapEffect bitmapLineEffect(Bitmap bmp, fx3::MappingMode mapping = fx3::MappingMode::Rgb) {
    fx3::BitmapEffect e;
    e.bitmap = std::move(bmp);
    e.mapping = mapping;
    e.coords = fx3::CoordMode::PixelGrid;
    return e;
}
} // namespace

RecipeLibrary RecipeLibrary::factory() {
    RecipeLibrary lib;
    {   // Slow aurora wash: bitmap plasma + rainbow form, $speed param.
        Recipe5 r;
        r.name = "Aurora Wash";
        r.category = "Wash";
        r.description = "Slow plasma bitmap under a rainbow colour phaser";
        r.tags = {"slow", "wash", "aurora", "colour", "ambient"};
        r.params = {{"speed", 0.5, 0.05, 4.0, "overall rate"}, {"glow", 0.85, 0.0, 1.0, "bitmap opacity"}};
        auto bmp = baseLine("Plasma", LineKind5::Bitmap, 0);
        bmp.bitmap = bitmapLineEffect(Bitmap::plasma(32, 16, 2.5));
        bmp.bitmap.scrollX = 0.25;
        bmp.rateVar = "speed";
        bmp.opacityVar = "glow";
        r.addLine(std::move(bmp));
        auto form = baseLine("Rainbow", LineKind5::Form, 1);
        form.form = fx4::FormKind::Rainbow;
        form.opacity = 0.45;
        form.blend = BlendMode::Screen;
        form.rateVar = "speed";
        r.addLine(std::move(form));
        lib.store(std::move(r));
    }
    {   // Text announcement: scrolling text clip + static dimmer floor.
        Recipe5 r;
        r.name = "Text Announcement";
        r.category = "Bitmap";
        r.description = "Scrolling text clip over a dim static floor";
        r.tags = {"text", "bitmap", "announcement", "pixel"};
        r.params = {{"speed", 1.0, 0.1, 4.0, "scroll rate"}};
        auto floorLine = baseLine("Floor", LineKind5::StaticValues, 0);
        floorLine.values = {{attr::Dimmer, 0.15}};
        r.addLine(std::move(floorLine));
        auto clip = baseLine("Scroll", LineKind5::BitmapClip, 1);
        clip.clip = BitmapClip::scrollingText("LUMEN", 48, 9, 48, {0.2, 0.9, 1, 1}, {0, 0, 0, 1});
        clip.bitmap = bitmapLineEffect(Bitmap::solid(1, 1, {1, 1, 1, 1}));
        clip.rateVar = "speed";
        r.addLine(std::move(clip));
        lib.store(std::move(r));
    }
    {   // Drop chase: energy-gated strobe chase + chase blocks clip.
        Recipe5 r;
        r.name = "Drop Chase";
        r.category = "Chase";
        r.description = "High-energy chase that only fires on the drop";
        r.tags = {"fast", "chase", "strobe", "drop", "energy"};
        auto chase = baseLine("Chase", LineKind5::Form, 0);
        chase.form = fx4::FormKind::Chase;
        chase.formParams.attributeX = attr::Dimmer;
        chase.formParams.width = 0.2;
        chase.condition.kind = ConditionKind::EnergyAbove;
        chase.condition.a = 0.65;
        r.addLine(std::move(chase));
        auto blocks = baseLine("Blocks", LineKind5::BitmapClip, 1);
        blocks.clip = BitmapClip::chaseBlocks(32, 4, 8, 8, {1, 0.3, 0.1, 1}, {0, 0, 0, 1});
        blocks.bitmap = bitmapLineEffect(Bitmap::solid(1, 1, {1, 1, 1, 1}));
        blocks.condition.kind = ConditionKind::EnergyAbove;
        blocks.condition.a = 0.65;
        blocks.blend = BlendMode::Add;
        r.addLine(std::move(blocks));
        lib.store(std::move(r));
    }
    {   // Movement: circle form with MATricks wings + bitmap rings.
        Recipe5 r;
        r.name = "Orbit Rings";
        r.category = "Movement";
        r.description = "Winged circle movement with expanding bitmap rings";
        r.tags = {"movement", "circle", "rings", "wings"};
        auto move = baseLine("Orbit", LineKind5::Form, 0);
        move.form = fx4::FormKind::Circle;
        move.useMatricks = true;
        move.layout.columns = 8;
        move.matricks.wings = {1, 0, 0};
        r.addLine(std::move(move));
        auto rings = baseLine("Rings", LineKind5::BitmapClip, 1);
        rings.clip = BitmapClip::expandingRings(24, 24, 16, fx3::Palette::ice());
        rings.clip.crossfade = 0.4;
        rings.bitmap = bitmapLineEffect(Bitmap::solid(1, 1, {1, 1, 1, 1}));
        rings.blend = BlendMode::Screen;
        rings.opacity = 0.8;
        r.addLine(std::move(rings));
        lib.store(std::move(r));
    }
    {   // Chorus lift: section-gated gradient sweep + bump.
        Recipe5 r;
        r.name = "Chorus Lift";
        r.category = "Wash";
        r.description = "Gradient sweep and dimmer bump that lift the chorus";
        r.tags = {"chorus", "lift", "gradient", "section"};
        auto sweep = baseLine("Sweep", LineKind5::BitmapClip, 0);
        sweep.clip = BitmapClip::gradientSweep(32, 8, 16, fx3::Palette::ember());
        sweep.bitmap = bitmapLineEffect(Bitmap::solid(1, 1, {1, 1, 1, 1}));
        sweep.condition.kind = ConditionKind::SectionIs;
        sweep.condition.section = "chorus";
        r.addLine(std::move(sweep));
        auto bump = baseLine("Bump", LineKind5::Form, 1);
        bump.form = fx4::FormKind::Bump;
        bump.formParams.attributeX = attr::Dimmer;
        bump.blend = BlendMode::Htp;
        r.addLine(std::move(bump));
        lib.store(std::move(r));
    }
    {   // Starfield ambient.
        Recipe5 r;
        r.name = "Starfield Ambient";
        r.category = "Ambient";
        r.description = "Slow starfield clip with a twinkle phaser";
        r.tags = {"slow", "ambient", "stars", "twinkle"};
        auto stars = baseLine("Stars", LineKind5::BitmapClip, 0);
        stars.clip = BitmapClip::starfield(40, 20, 24, 80, 7);
        stars.clip.crossfade = 0.5;
        stars.bitmap = bitmapLineEffect(Bitmap::solid(1, 1, {1, 1, 1, 1}));
        stars.rate = 0.4;
        r.addLine(std::move(stars));
        auto twinkle = baseLine("Twinkle", LineKind5::Form, 1);
        twinkle.form = fx4::FormKind::Twinkle;
        twinkle.formParams.attributeX = attr::Dimmer;
        twinkle.blend = BlendMode::Multiply;
        twinkle.opacity = 0.6;
        r.addLine(std::move(twinkle));
        lib.store(std::move(r));
    }
    {   // Nested showpiece: Aurora Wash + probability sparkle.
        Recipe5 r;
        r.name = "Aurora Showpiece";
        r.category = "Show";
        r.description = "Nested Aurora Wash with occasional sparkle";
        r.tags = {"show", "nested", "aurora", "sparkle"};
        auto nested = baseLine("Aurora", LineKind5::NestedRecipe, 0);
        nested.nestedName = "Aurora Wash";
        r.addLine(std::move(nested));
        auto sparkle = baseLine("Sparkle", LineKind5::Form, 2);
        sparkle.form = fx4::FormKind::Twinkle;
        sparkle.formParams.attributeX = attr::White;
        sparkle.condition.kind = ConditionKind::Probability;
        sparkle.condition.a = 0.5;
        sparkle.condition.seed = 42;
        sparkle.blend = BlendMode::Add;
        r.addLine(std::move(sparkle));
        lib.store(std::move(r));
    }
    return lib;
}

// ============================================================ flatten + analysis
namespace {
struct FlatLine {
    RecipeLine5 line;
    std::vector<Condition> conditions; // own + inherited
    std::string path;                  // nesting path, for dependency lookup
    std::vector<int> restriction;      // parent target restriction (empty = none)
};

std::vector<int> resolveTargets(const RecipeLine5& l, const CookContext5& ctx, bool& ok) {
    ok = true;
    std::vector<int> fixtures = l.fixtureIds;
    if (fixtures.empty() && !l.groupName.empty()) {
        const auto it = ctx.groups.find(l.groupName);
        if (it == ctx.groups.end()) { ok = false; return {}; }
        fixtures = it->second;
    }
    std::set<int> seen;
    std::vector<int> ded;
    for (int f : fixtures) if (seen.insert(f).second) ded.push_back(f);
    return ded;
}

void flattenInto(const Recipe5& r, const CookContext5& ctx, std::vector<Condition> inherited,
                 double opacityMul, double rateMul, int priorityAdd,
                 std::vector<int> restriction, const std::string& path,
                 std::set<std::string> visiting, int depth,
                 std::vector<FlatLine>& out, std::vector<Issue>& issues) {
    const auto params = resolveParams(r, ctx.paramOverrides,
                                      depth == 0 ? &issues : nullptr);
    const bool anySolo = std::any_of(r.lines.begin(), r.lines.end(),
                                     [](const RecipeLine5& l) { return l.enabled && l.solo; });
    for (const RecipeLine5& src : r.lines) {
        if (!src.enabled || (anySolo && !src.solo)) continue;
        RecipeLine5 l = src;
        // Parameter bindings.
        bool badParam = false;
        auto bind = [&](const std::string& var, double& dst) {
            if (var.empty()) return;
            const auto it = params.find(var);
            if (it == params.end()) {
                issues.push_back({true, "line '" + l.name + "': unknown param $" + var});
                badParam = true;
            } else dst = it->second;
        };
        bind(l.rateVar, l.rate);
        bind(l.sizeVar, l.size);
        bind(l.opacityVar, l.opacity);
        if (badParam) continue;
        l.opacity = clamp01(l.opacity * opacityMul);
        l.rate *= rateMul;
        l.priority += priorityAdd;
        std::vector<Condition> conditions = inherited;
        if (l.condition.kind != ConditionKind::Always) conditions.push_back(l.condition);

        if (l.kind == LineKind5::NestedRecipe) {
            const Recipe5* nested = ctx.library ? ctx.library->recallByName(l.nestedName) : nullptr;
            if (!nested) {
                issues.push_back({true, "line '" + l.name + "': unknown nested recipe '" +
                                            l.nestedName + "'"});
                continue;
            }
            if (visiting.count(l.nestedName)) {
                issues.push_back({true, "line '" + l.name + "': nested recipe cycle via '" +
                                            l.nestedName + "'"});
                continue;
            }
            if (depth + 1 > ctx.maxNestDepth) {
                issues.push_back({true, "line '" + l.name + "': nesting deeper than " +
                                            std::to_string(ctx.maxNestDepth)});
                continue;
            }
            bool ok = true;
            std::vector<int> own = resolveTargets(l, ctx, ok);
            if (!ok) {
                issues.push_back({true, "line '" + l.name + "': unknown group '" + l.groupName + "'"});
                continue;
            }
            std::vector<int> childRestriction = restriction;
            if (!own.empty()) {
                if (childRestriction.empty()) childRestriction = own;
                else {
                    std::vector<int> inter;
                    for (int f : own)
                        if (std::find(childRestriction.begin(), childRestriction.end(), f) !=
                            childRestriction.end())
                            inter.push_back(f);
                    childRestriction = std::move(inter);
                }
            }
            std::set<std::string> childVisiting = visiting;
            childVisiting.insert(l.nestedName);
            flattenInto(*nested, ctx, std::move(conditions), l.opacity, l.rate, l.priority,
                        std::move(childRestriction), path + "/" + l.nestedName,
                        std::move(childVisiting), depth + 1, out, issues);
            continue;
        }
        FlatLine flat;
        flat.line = std::move(l);
        flat.conditions = std::move(conditions);
        flat.path = path;
        flat.restriction = restriction;
        out.push_back(std::move(flat));
    }
}

std::vector<FlatLine> flatten(const Recipe5& r, const CookContext5& ctx,
                              std::vector<Issue>& issues) {
    std::vector<FlatLine> out;
    flattenInto(r, ctx, {}, 1.0, 1.0, 0, {}, r.name, {r.name}, 0, out, issues);
    std::stable_sort(out.begin(), out.end(), [](const FlatLine& a, const FlatLine& b) {
        return a.line.priority < b.line.priority;
    });
    return out;
}

// Resolve a leaf line to a phaser (phaser path) or bitmap attribute list.
struct ResolvedLeaf {
    bool isBitmap = false;
    fx2::Phaser phaser;
    std::vector<AttributeId> attrs;
    std::vector<int> fixtures;
};
bool resolveLeaf(const FlatLine& flat, const CookContext5& ctx, ResolvedLeaf& out,
                 std::vector<Issue>& issues) {
    const RecipeLine5& l = flat.line;
    auto lineError = [&](const std::string& m) {
        issues.push_back({true, "line '" + l.name + "': " + m});
        return false;
    };
    bool ok = true;
    std::vector<int> fixtures = resolveTargets(l, ctx, ok);
    if (!ok) return lineError("unknown group '" + l.groupName + "'");
    if (!flat.restriction.empty()) {
        if (fixtures.empty()) fixtures = flat.restriction;
        else {
            std::vector<int> inter;
            for (int f : fixtures)
                if (std::find(flat.restriction.begin(), flat.restriction.end(), f) !=
                    flat.restriction.end())
                    inter.push_back(f);
            fixtures = std::move(inter);
        }
    }
    if (fixtures.empty()) return lineError("no target fixtures");
    out.fixtures = std::move(fixtures);

    switch (l.kind) {
        case LineKind5::PhaserPreset: {
            const fx2::Preset* preset = ctx.presets ? ctx.presets->recallByName(l.refName) : nullptr;
            if (!preset) return lineError("unknown phaser preset '" + l.refName + "'");
            out.phaser = preset->phaser;
            break;
        }
        case LineKind5::Form: {
            fx4::FormKind kind = l.form;
            if (!l.refName.empty()) {
                const fx4::FormEntry* e = ctx.forms ? ctx.forms->find(l.refName) : nullptr;
                if (!e) return lineError("unknown form '" + l.refName + "'");
                kind = e->kind;
            }
            out.phaser = fx4::instantiateForm(kind, l.formParams, l.name);
            break;
        }
        case LineKind5::StaticValues: {
            if (l.values.empty()) return lineError("static line has no values");
            out.phaser.name = l.name;
            out.phaser.mode = fx2::PhaserMode::Steps;
            fx2::PhaserStep step;
            step.width = 1.0;
            step.transition = 0.0;
            step.values = l.values;
            out.phaser.steps = {std::move(step)};
            break;
        }
        case LineKind5::Bitmap: {
            if (!l.bitmap.bitmap.valid()) return lineError("bitmap is empty");
            out.isBitmap = true;
            out.attrs = l.bitmap.attributeList();
            break;
        }
        case LineKind5::BitmapClip: {
            const auto clipIssues = l.clip.validate();
            if (fx2::hasErrors(clipIssues)) return lineError(clipIssues.front().message);
            out.isBitmap = true;
            out.attrs = l.bitmap.attributeList();
            break;
        }
        case LineKind5::NestedRecipe:
            return lineError("unflattened nested line");
    }
    if (out.isBitmap) {
        if (out.attrs.empty()) return lineError("bitmap mapping drives no attributes");
    } else {
        out.phaser.blend = l.blend;
        out.phaser.phaseOffset += l.phaseOffset;
        if (l.useMatricks) {
            out.phaser.distribution.mode = fx2::DistributionMode::Explicit;
            out.phaser.distribution.spread = 1.0;
            out.phaser.distribution.offset = 0.0;
        } else if (l.kind != LineKind5::PhaserPreset) {
            out.phaser.distribution.mode = fx2::DistributionMode::Selection;
            out.phaser.distribution.spread = 1.0;
        }
        const auto phaserIssues = fx2::validate(out.phaser);
        if (fx2::hasErrors(phaserIssues))
            for (const auto& i : phaserIssues) if (i.error) return lineError(i.message);
        out.attrs = out.phaser.attributeList();
        if (out.attrs.empty()) return lineError("phaser drives no attributes");
    }
    return true;
}

bool conditionsDisjoint(const std::vector<Condition>& a, const std::vector<Condition>& b) {
    for (const Condition& x : a)
        for (const Condition& y : b) {
            if (x.kind == ConditionKind::SectionIs && y.kind == ConditionKind::SectionIs &&
                x.section != y.section)
                return true;
            if (x.kind == ConditionKind::EnergyAbove && y.kind == ConditionKind::EnergyBelow &&
                y.a < x.a)
                return true;
            if (x.kind == ConditionKind::EnergyBelow && y.kind == ConditionKind::EnergyAbove &&
                x.a < y.a)
                return true;
            if (x.kind == ConditionKind::BpmBetween && y.kind == ConditionKind::BpmBetween &&
                (std::max(x.a, x.b) < std::min(y.a, y.b) ||
                 std::max(y.a, y.b) < std::min(x.a, x.b)))
                return true;
        }
    return false;
}
} // namespace

std::vector<Conflict> analyzeConflicts(const Recipe5& r, const CookContext5& ctx) {
    std::vector<Issue> issues;
    const auto flat = flatten(r, ctx, issues);
    struct Entry { const FlatLine* flat; ResolvedLeaf leaf; };
    std::vector<Entry> entries;
    for (const auto& f : flat) {
        ResolvedLeaf leaf;
        std::vector<Issue> leafIssues;
        if (resolveLeaf(f, ctx, leaf, leafIssues)) entries.push_back({&f, std::move(leaf)});
    }
    std::vector<Conflict> out;
    for (std::size_t i = 0; i < entries.size(); ++i)
        for (std::size_t j = i + 1; j < entries.size(); ++j) {
            const auto& a = entries[i];
            const auto& b = entries[j];
            // Mutually exclusive lines never run together.
            if (!a.flat->line.excludeGroup.empty() &&
                a.flat->line.excludeGroup == b.flat->line.excludeGroup)
                continue;
            if (conditionsDisjoint(a.flat->conditions, b.flat->conditions)) continue;
            for (int fixture : a.leaf.fixtures) {
                if (std::find(b.leaf.fixtures.begin(), b.leaf.fixtures.end(), fixture) ==
                    b.leaf.fixtures.end())
                    continue;
                for (AttributeId attrId : a.leaf.attrs) {
                    if (std::find(b.leaf.attrs.begin(), b.leaf.attrs.end(), attrId) ==
                        b.leaf.attrs.end())
                        continue;
                    Conflict c;
                    c.lineA = a.flat->line.name;
                    c.lineB = b.flat->line.name;
                    c.fixtureId = fixture;
                    c.attribute = attrId;
                    c.samePriority = a.flat->line.priority == b.flat->line.priority;
                    c.message = "'" + c.lineA + "' and '" + c.lineB + "' both drive fixture " +
                                std::to_string(fixture) + " " +
                                std::string(fx2::attributeName(attrId)) +
                                (c.samePriority ? " at the same priority (order-dependent)"
                                                : " (higher priority wins by blend)");
                    out.push_back(std::move(c));
                }
            }
        }
    return out;
}
Coverage analyzeCoverage(const Recipe5& r, const CookContext5& ctx) {
    std::vector<Issue> issues;
    const auto flat = flatten(r, ctx, issues);
    Coverage cov;
    cov.lineCount = static_cast<int>(flat.size());
    std::set<int> fixtures;
    std::set<AttributeId> attrs;
    for (const auto& f : flat) {
        ResolvedLeaf leaf;
        std::vector<Issue> leafIssues;
        if (!resolveLeaf(f, ctx, leaf, leafIssues)) continue;
        for (int fixture : leaf.fixtures) fixtures.insert(fixture);
        for (AttributeId a : leaf.attrs) {
            attrs.insert(a);
            cov.linesPerAttribute[a]++;
        }
    }
    cov.fixtures.assign(fixtures.begin(), fixtures.end());
    cov.attributes.assign(attrs.begin(), attrs.end());
    return cov;
}

// ============================================================ cook + evaluate
CookResult5 cook(const Recipe5& r, const CookContext5& ctx) {
    CookResult5 result;
    const auto flat = flatten(r, ctx, result.issues);
    struct Pending { const FlatLine* flat; ResolvedLeaf leaf; };
    std::vector<Pending> pending;
    for (const auto& f : flat) {
        ResolvedLeaf leaf;
        if (resolveLeaf(f, ctx, leaf, result.issues))
            pending.push_back({&f, std::move(leaf)});
    }
    if (ctx.strict && fx2::hasErrors(result.issues)) {
        result.ok = false;
        return result;
    }
    CookedRecipe5& cooked = result.cooked;
    cooked.fixtureIds_ = ctx.universe;
    if (cooked.fixtureIds_.empty())
        for (const auto& p : pending)
            for (int f : p.leaf.fixtures)
                if (std::find(cooked.fixtureIds_.begin(), cooked.fixtureIds_.end(), f) ==
                    cooked.fixtureIds_.end())
                    cooked.fixtureIds_.push_back(f);
    std::set<AttributeId> attrSet;
    for (const auto& p : pending)
        for (AttributeId a : p.leaf.attrs) attrSet.insert(a);
    cooked.attrs_.assign(attrSet.begin(), attrSet.end());

    std::map<int, fx3::FixturePoint> pointById;
    for (const auto& pt : ctx.points) pointById[pt.fixtureId] = pt;
    auto globalRow = [&](int fixtureId) -> long long {
        const auto it = std::find(cooked.fixtureIds_.begin(), cooked.fixtureIds_.end(), fixtureId);
        return it == cooked.fixtureIds_.end() ? -1 : it - cooked.fixtureIds_.begin();
    };

    std::size_t maxRows = 0, maxAttrs = 0;
    for (const auto& p : pending) {
        const RecipeLine5& l = p.flat->line;
        CookedRecipe5::CookedLine cl;
        cl.name = l.name;
        cl.isBitmap = p.leaf.isBitmap;
        cl.rate = l.rate;
        cl.size = l.size;
        cl.opacity = clamp01(l.opacity);
        cl.phaseOffset = l.phaseOffset;
        cl.fadeSec = std::max(0.0, l.fadeSec);
        cl.delaySec = std::max(0.0, l.delaySec);
        cl.fadeOutSec = std::max(0.0, l.fadeOutSec);
        cl.rateMasterId = l.rateMasterId;
        cl.sizeMasterId = l.sizeMasterId;
        cl.blend = l.blend;
        cl.conditions = p.flat->conditions;
        cl.excludeGroup = l.excludeGroup;
        cl.lineAttrs = p.leaf.attrs;
        for (AttributeId a : p.leaf.attrs)
            cl.attrMap.push_back(static_cast<std::size_t>(
                std::lower_bound(cooked.attrs_.begin(), cooked.attrs_.end(), a) -
                cooked.attrs_.begin()));

        std::vector<fx4::Assignment> assignments;
        if (l.useMatricks)
            assignments = fx4::computeAssignments(p.leaf.fixtures.size(), l.layout, l.matricks);
        cl.delays.assign(p.leaf.fixtures.size(), 0.0);

        const int cols = l.layout.columns > 0
                             ? l.layout.columns
                             : static_cast<int>(std::max<std::size_t>(1, cooked.fixtureIds_.size()));
        const int rows = static_cast<int>((cooked.fixtureIds_.size() + cols - 1) / cols);
        for (std::size_t i = 0; i < p.leaf.fixtures.size(); ++i) {
            const int fixtureId = p.leaf.fixtures[i];
            const long long row = globalRow(fixtureId);
            if (row < 0) continue;
            cl.scatter.push_back(static_cast<std::size_t>(row));
            if (i < assignments.size()) cl.delays[cl.scatter.size() - 1] = assignments[i].delaySec;

            fx3::FixturePoint pt;
            const auto pit = pointById.find(fixtureId);
            if (pit != pointById.end()) pt = pit->second;
            else {
                pt.fixtureId = fixtureId;
                pt.col = static_cast<int>(row % cols);
                pt.row = static_cast<int>(row / cols);
                pt.cols = cols;
                pt.rows = std::max(1, rows);
                pt.x = pt.col;
                pt.y = pt.row;
            }
            pt.index = cl.points.size();
            pt.count = p.leaf.fixtures.size();
            cl.points.push_back(pt);

            fx2::FixtureCtx fctx;
            fctx.fixtureId = fixtureId;
            fctx.index = cl.ctx.size();
            fctx.count = p.leaf.fixtures.size();
            fctx.x = pt.x;
            fctx.y = pt.y;
            fctx.pixelRow = pt.row;
            fctx.pixelCol = pt.col;
            fctx.pixelRows = std::max(1, pt.rows);
            fctx.pixelCols = std::max(1, pt.cols);
            if (i < assignments.size()) fctx.explicitPhase = assignments[i].phase;
            cl.ctx.push_back(fctx);
        }
        cl.delays.resize(cl.scatter.size());
        if (cl.scatter.empty()) continue;

        if (cl.isBitmap) {
            cl.stageBounds = fx3::StageBounds::compute(cl.points);
            if (l.kind == LineKind5::BitmapClip) {
                cl.clipTiming = l.clip;
                for (const Bitmap& frame : l.clip.frames()) {
                    fx3::BitmapEffect effect = l.bitmap;
                    effect.bitmap = frame;
                    cl.frameEffects.push_back(std::move(effect));
                }
            } else {
                cl.frameEffects.push_back(l.bitmap);
            }
        } else {
            cl.compiled = fx2::CompiledPhaser::compile(p.leaf.phaser);
            cl.bounds = fx2::SelectionBounds::compute(cl.ctx);
            // Compiled attribute order may differ from leaf order; remap.
            cl.lineAttrs.assign(cl.compiled.attributes().begin(), cl.compiled.attributes().end());
            cl.attrMap.clear();
            for (AttributeId a : cl.lineAttrs)
                cl.attrMap.push_back(static_cast<std::size_t>(
                    std::lower_bound(cooked.attrs_.begin(), cooked.attrs_.end(), a) -
                    cooked.attrs_.begin()));
        }
        maxRows = std::max(maxRows, cl.scatter.size());
        maxAttrs = std::max(maxAttrs, cl.attrMap.size());
        cooked.lines_.push_back(std::move(cl));
    }
    // Dependency indices: same nesting path + source line id.
    for (std::size_t i = 0; i < pending.size() && i < cooked.lines_.size(); ++i) {
        // pending and cooked lines correspond 1:1 unless a line had no rows
        // in the universe (then later indices shift; handled by name+path
        // search below using flat order stored in pending).
        (void)i;
    }
    // Rebuild mapping flat-index -> cooked-index by re-walking pending:
    // cooked lines were appended in pending order skipping empty scatters,
    // which only happens when the universe excludes every target.
    {
        std::vector<long long> cookedIndexOf(pending.size(), -1);
        std::size_t ci = 0;
        for (std::size_t pi = 0; pi < pending.size(); ++pi) {
            bool anyRow = false;
            for (int f : pending[pi].leaf.fixtures)
                if (globalRow(f) >= 0) { anyRow = true; break; }
            if (anyRow && ci < cooked.lines_.size()) cookedIndexOf[pi] = static_cast<long long>(ci++);
        }
        for (std::size_t pi = 0; pi < pending.size(); ++pi) {
            const long long self = cookedIndexOf[pi];
            if (self < 0) continue;
            const int dep = pending[pi].flat->line.dependsOn;
            if (dep < 0) continue;
            long long found = -2; // dependency not cooked -> never active
            for (std::size_t pj = 0; pj < pending.size(); ++pj)
                if (pending[pj].flat->path == pending[pi].flat->path &&
                    pending[pj].flat->line.id == dep && cookedIndexOf[pj] >= 0)
                    found = cookedIndexOf[pj];
            cooked.lines_[static_cast<std::size_t>(self)].dependsIndex = static_cast<int>(found);
            if (found == -2)
                result.issues.push_back({false, "line '" + pending[pi].flat->line.name +
                                                    "': dependency line is not running"});
        }
    }
    cooked.scratchBase_.assign(maxRows * maxAttrs, 0.0);
    cooked.scratchOut_.assign(maxRows * maxAttrs, 0.0);
    cooked.savedState_.assign(cooked.lines_.size() * 3, 0.0);
    cooked.activeFlags_.assign(cooked.lines_.size(), 0);
    result.ok = !cooked.lines_.empty() || !fx2::hasErrors(result.issues);
    if (ctx.strict && fx2::hasErrors(result.issues)) result.ok = false;
    return result;
}

std::string_view CookedRecipe5::lineName(std::size_t i) const noexcept {
    return i < lines_.size() ? std::string_view(lines_[i].name) : std::string_view{};
}
double CookedRecipe5::lineGain(std::size_t i) const noexcept {
    return i < lines_.size() ? lines_[i].gain : 0.0;
}
double CookedRecipe5::linePhase(std::size_t i) const noexcept {
    return i < lines_.size() ? lines_[i].phase : 0.0;
}
bool CookedRecipe5::lineActive(std::size_t i) const noexcept {
    return i < activeFlags_.size() && activeFlags_[i] == 2;
}
void CookedRecipe5::activate() noexcept {
    active_ = true;
    releasing_ = false;
    elapsed_ = 0;
    for (auto& l : lines_) { l.gain = 0; l.releaseFactor = 1.0; }
}
void CookedRecipe5::deactivate() noexcept {
    if (active_) releasing_ = true;
    active_ = false;
}
void CookedRecipe5::restartPhases() noexcept {
    for (auto& l : lines_) l.phase = 0;
}
void CookedRecipe5::syncPhases(double phase) noexcept {
    for (auto& l : lines_) l.phase = fx2::wrapPhase(phase);
}

namespace {
double envelope(double elapsed, double delay, double fade) noexcept {
    if (elapsed < delay) return 0.0;
    if (fade <= 0) return 1.0;
    return clamp01((elapsed - delay) / fade);
}
fx3::BlendMode mapBlend(BlendMode m) noexcept {
    switch (m) {
        case BlendMode::Replace: return fx3::BlendMode::Replace;
        case BlendMode::Add: return fx3::BlendMode::Add;
        case BlendMode::Multiply: return fx3::BlendMode::Multiply;
        case BlendMode::Htp: return fx3::BlendMode::Htp;
        case BlendMode::Ltp: return fx3::BlendMode::Ltp;
        case BlendMode::Min: return fx3::BlendMode::Min;
        case BlendMode::Subtract: return fx3::BlendMode::Subtract;
        case BlendMode::Screen: return fx3::BlendMode::Screen;
    }
    return fx3::BlendMode::Replace;
}
} // namespace

void CookedRecipe5::evaluate(std::span<const double> base, std::span<double> out, double dtSec,
                             double hz, const fx4::MasterBank* masters,
                             const EvalContext& ctx) noexcept {
    const double dt = std::max(0.0, sane(dtSec));
    if (active_ || releasing_) {
        elapsed_ += dt;
        for (auto& l : lines_) {
            const double rate = masters ? masters->effectiveRate(l.rate, l.rateMasterId) : l.rate;
            l.phase = fx2::wrapPhase(l.phase + dt * sane(hz) * rate);
            l.gain = envelope(elapsed_, l.delaySec, l.fadeSec);
            if (releasing_) {
                const double fadeOut = l.fadeOutSec > 0 ? l.fadeOutSec : l.fadeSec;
                l.releaseFactor = fadeOut > 0
                                      ? clamp01(l.releaseFactor - dt / fadeOut)
                                      : 0.0;
            }
        }
        if (releasing_ &&
            std::all_of(lines_.begin(), lines_.end(),
                        [](const CookedLine& l) { return l.releaseFactor <= 0; }))
            releasing_ = false;
    }
    // Render with envelopes.
    const std::size_t na = attrs_.size(), nf = fixtureIds_.size();
    const std::size_t cells = std::min({na * nf, base.size(), out.size()});
    for (std::size_t i = 0; i < cells; ++i) out[i] = base[i];
    if (na == 0 || cells < na * nf) return;
    // Active flags: 0 cond-fail, 1 unresolved, 2 active, 3 inactive, 4 visiting.
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        bool pass = true;
        for (const Condition& c : lines_[i].conditions)
            if (!conditionPasses(c, ctx)) { pass = false; break; }
        activeFlags_[i] = pass ? 1 : 0;
    }
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        if (activeFlags_[i] != 1 || lines_[i].excludeGroup.empty()) continue;
        for (std::size_t j = 0; j < i; ++j)
            if (activeFlags_[j] != 0 && activeFlags_[j] != 3 &&
                lines_[j].excludeGroup == lines_[i].excludeGroup) {
                activeFlags_[i] = 3;
                break;
            }
    }
    auto resolveActive = [&](auto&& self, std::size_t i) -> bool {
        if (activeFlags_[i] == 2) return true;
        if (activeFlags_[i] == 0 || activeFlags_[i] == 3 || activeFlags_[i] == 4) return false;
        activeFlags_[i] = 4;
        const int dep = lines_[i].dependsIndex;
        bool ok = true;
        if (dep == -2) ok = false;
        else if (dep >= 0) ok = self(self, static_cast<std::size_t>(dep));
        activeFlags_[i] = ok ? 2 : 3;
        return ok;
    };
    for (std::size_t i = 0; i < lines_.size(); ++i) resolveActive(resolveActive, i);

    for (std::size_t li = 0; li < lines_.size(); ++li) {
        const CookedLine& l = lines_[li];
        if (activeFlags_[li] != 2 || l.opacity <= 0) continue;
        const double size = masters ? masters->effectiveSize(l.size, l.sizeMasterId)
                                    : std::max(0.0, l.size);
        const std::size_t rows = l.scatter.size(), la = l.attrMap.size();
        if (l.isBitmap) {
            const double phase = l.phase + l.phaseOffset;
            const FramePick pick = l.frameEffects.size() > 1 || !l.clipTiming.empty()
                                       ? l.clipTiming.pickAtPhase(phase)
                                       : FramePick{0, -1, 0, 0};
            if (pick.index < 0) continue;
            const fx3::BitmapEffect& effect =
                l.frameEffects[static_cast<std::size_t>(std::min(
                    pick.index, static_cast<int>(l.frameEffects.size()) - 1))];
            const fx3::BitmapEffect* nextEffect =
                pick.nextIndex >= 0 &&
                        pick.nextIndex < static_cast<int>(l.frameEffects.size())
                    ? &l.frameEffects[static_cast<std::size_t>(pick.nextIndex)]
                    : nullptr;
            for (std::size_t r = 0; r < rows; ++r) {
                const double rowGain =
                    envelope(elapsed_, l.delaySec + l.delays[r], l.fadeSec) * l.releaseFactor;
                if (rowGain <= 0) continue;
                Rgba c = effect.sampleAt(l.points[r], l.stageBounds, phase);
                if (nextEffect && pick.blend > 0)
                    c = premix(c, nextEffect->sampleAt(l.points[r], l.stageBounds, phase),
                               clamp01(pick.blend));
                for (std::size_t j = 0; j < la; ++j) {
                    double v = 0;
                    if (!effect.valueFor(l.lineAttrs[j], c, v)) continue;
                    v = clamp01(0.5 + (v - 0.5) * size);
                    double& cell = out[l.scatter[r] * na + l.attrMap[j]];
                    cell = fx3::blendValue(cell, v, mapBlend(l.blend), l.opacity * rowGain);
                }
            }
        } else {
            if (rows * la > scratchBase_.size()) continue;
            bool anyGain = false;
            for (std::size_t r = 0; r < rows; ++r)
                if (envelope(elapsed_, l.delaySec + l.delays[r], l.fadeSec) * l.releaseFactor > 0)
                    anyGain = true;
            if (!anyGain) continue;
            for (std::size_t r = 0; r < rows; ++r)
                for (std::size_t j = 0; j < la; ++j)
                    scratchBase_[r * la + j] = out[l.scatter[r] * na + l.attrMap[j]];
            l.compiled.evaluateBatch(l.ctx, l.bounds,
                                     std::span<const double>(scratchBase_.data(), rows * la),
                                     std::span<double>(scratchOut_.data(), rows * la),
                                     l.phase, size);
            for (std::size_t r = 0; r < rows; ++r) {
                const double rowGain =
                    envelope(elapsed_, l.delaySec + l.delays[r], l.fadeSec) * l.releaseFactor;
                if (rowGain <= 0) continue;
                const double mixAmt = l.opacity * rowGain;
                for (std::size_t j = 0; j < la; ++j) {
                    double& cell = out[l.scatter[r] * na + l.attrMap[j]];
                    cell = clamp01(cell + (scratchOut_[r * la + j] - cell) * mixAmt);
                }
            }
        }
    }
}

void CookedRecipe5::evaluateAtPhase(std::span<const double> base, std::span<double> out,
                                    double cyclePhase, const fx4::MasterBank* masters,
                                    const EvalContext& ctx) const noexcept {
    // Preview reuses the stateful renderer on a phase/envelope snapshot:
    // set line phases from cyclePhase, open envelopes, render, restore.
    // (CookedLine phase/gain are runtime state, not const model data.)
    auto& self = const_cast<CookedRecipe5&>(*this);
    const std::size_t n = lines_.size();
    for (std::size_t i = 0; i < n; ++i) {
        savedState_[i * 3] = lines_[i].phase;
        savedState_[i * 3 + 1] = lines_[i].gain;
        savedState_[i * 3 + 2] = lines_[i].releaseFactor;
    }
    const double savedElapsed = elapsed_;
    const bool savedActive = active_, savedReleasing = releasing_;
    for (auto& l : self.lines_) {
        const double rate = masters ? masters->effectiveRate(l.rate, l.rateMasterId) : l.rate;
        l.phase = fx2::wrapPhase(cyclePhase * rate);
        l.gain = 1.0;
        l.releaseFactor = 1.0;
    }
    self.elapsed_ = 1e9; // envelopes fully open
    self.active_ = false;
    self.releasing_ = false;
    self.evaluate(base, out, 0.0, 0.0, masters, ctx);
    self.elapsed_ = savedElapsed;
    self.active_ = savedActive;
    self.releasing_ = savedReleasing;
    for (std::size_t i = 0; i < n; ++i) {
        self.lines_[i].phase = savedState_[i * 3];
        self.lines_[i].gain = savedState_[i * 3 + 1];
        self.lines_[i].releaseFactor = savedState_[i * 3 + 2];
    }
}

BakedCue bakeAtPhase(const CookedRecipe5& cooked, std::span<const double> base, double phase,
                     const EvalContext& ctx) {
    BakedCue cue;
    cue.fixtureIds.assign(cooked.fixtureIds().begin(), cooked.fixtureIds().end());
    cue.attributes.assign(cooked.attributes().begin(), cooked.attributes().end());
    cue.values.assign(cue.fixtureIds.size() * cue.attributes.size(), 0.0);
    std::vector<double> baseFull = cue.values;
    for (std::size_t i = 0; i < std::min(base.size(), baseFull.size()); ++i) baseFull[i] = base[i];
    cooked.evaluateAtPhase(baseFull, cue.values, phase, nullptr, ctx);
    return cue;
}
std::vector<double> bakeFrames(const CookedRecipe5& cooked, std::span<const double> base,
                               int samples, const EvalContext& ctx) {
    samples = std::clamp(samples, 1, 4096);
    const std::size_t cells = cooked.fixtureIds().size() * cooked.attributes().size();
    std::vector<double> frames(static_cast<std::size_t>(samples) * cells, 0.0);
    std::vector<double> baseFull(cells, 0.0);
    for (std::size_t i = 0; i < std::min(base.size(), cells); ++i) baseFull[i] = base[i];
    for (int s = 0; s < samples; ++s)
        cooked.evaluateAtPhase(baseFull,
                               std::span<double>(frames.data() + static_cast<std::size_t>(s) * cells,
                                                 cells),
                               static_cast<double>(s) / samples, nullptr, ctx);
    return frames;
}
bool preview(const CookedRecipe5& cooked, std::span<const double> base, int samples,
             std::vector<fx2::AttrStats>& stats, const EvalContext& ctx,
             std::span<double> frames) {
    if (!cooked.valid() || samples < 1) return false;
    const std::size_t nf = cooked.fixtureIds().size(), na = cooked.attributes().size();
    if (base.size() < nf * na) return false;
    const auto baked = bakeFrames(cooked, base, samples, ctx);
    if (frames.size() == baked.size()) std::copy(baked.begin(), baked.end(), frames.begin());
    stats.clear();
    for (std::size_t a = 0; a < na; ++a) {
        fx2::AttrStats s;
        s.attribute = cooked.attributes()[a];
        s.min = 1e30; s.max = -1e30;
        double sum = 0;
        long long count = 0;
        for (int sample = 0; sample < samples; ++sample)
            for (std::size_t f = 0; f < nf; ++f) {
                const double v = baked[(static_cast<std::size_t>(sample) * nf + f) * na + a];
                s.min = std::min(s.min, v);
                s.max = std::max(s.max, v);
                sum += v;
                ++count;
            }
        s.mean = count ? sum / count : 0;
        if (count == 0) { s.min = s.max = 0; }
        stats.push_back(s);
    }
    return true;
}

// ============================================================ AI hooks
RecipeSuggestion suggestRecipe(const RecipeLibrary& lib, const AiContext5& ctx,
                               const fx2::TeachLog* teach) {
    RecipeSuggestion best;
    if (lib.size() == 0) return best;
    const std::string intent = lower(ctx.intent);
    auto has = [&](std::initializer_list<const char*> words) {
        for (const char* w : words) if (intent.find(w) != std::string::npos) return true;
        return false;
    };
    const bool wantFast = has({"fast", "strobe", "chase", "drop", "rave", "pump"});
    const bool wantSlow = has({"slow", "ambient", "wash", "aurora", "calm", "ballad"});
    const bool wantText = has({"text", "announce", "logo", "words"});
    const bool wantMove = has({"move", "circle", "orbit", "pan", "tilt", "sweep"});
    double bestScore = -1e30;
    for (const LibraryEntry& e : lib.all()) {
        if (!ctx.category.empty() && e.recipe.category != ctx.category) continue;
        double score = 0;
        std::string why;
        for (const std::string& tag : e.recipe.tags)
            if (intent.find(lower(tag)) != std::string::npos) { score += 2; why += tag + " "; }
        if (containsCi(ctx.intent, e.recipe.category)) score += 1;
        const bool isFast = std::find(e.recipe.tags.begin(), e.recipe.tags.end(), "fast") !=
                                e.recipe.tags.end() ||
                            e.recipe.category == "Chase";
        const bool isSlow = std::find(e.recipe.tags.begin(), e.recipe.tags.end(), "slow") !=
                            e.recipe.tags.end();
        if (wantFast && isFast) score += 3;
        if (wantSlow && isSlow) score += 3;
        if (wantText && e.recipe.category == "Bitmap") score += 3;
        if (wantMove && e.recipe.category == "Movement") score += 3;
        score += (ctx.energy - 0.5) * (isFast ? 2.0 : isSlow ? -2.0 : 0.0);
        if (ctx.bpm >= 130 && isFast) score += 1;
        if (ctx.bpm <= 90 && isSlow) score += 1;
        if (ctx.hasPixelGrid && e.recipe.category == "Bitmap") score += 1.5;
        if (e.favorite) score += 0.5;
        score += e.rating * 0.1;
        if (score > bestScore) {
            bestScore = score;
            best.recipeName = e.recipe.name;
            best.rationale = "matched " + (why.empty() ? e.recipe.category : why) +
                             " for energy " + std::to_string(ctx.energy);
        }
    }
    if (best.recipeName.empty()) return best;
    best.confidence = clamp01(0.35 + bestScore * 0.09 + (teach ? teach->bias() : 0.0));
    return best;
}
std::string explain(const Recipe5& r) {
    std::ostringstream o;
    o << "Recipe '" << r.name << "' [" << r.category << "] v" << r.version << ": "
      << r.lines.size() << " line(s), " << r.params.size() << " param(s)";
    if (!r.description.empty()) o << " — " << r.description;
    o << "\n";
    for (const auto& p : r.params)
        o << "  $" << p.name << " = " << p.value;
    if (!r.params.empty()) o << "\n";
    for (const auto& l : r.lines) {
        o << "  [" << l.priority << "] " << l.name << " (" << lineKindName(l.kind) << ") -> "
          << (l.fixtureIds.empty() ? ("group " + l.groupName)
                                   : std::to_string(l.fixtureIds.size()) + " fixtures")
          << ", rate " << l.rate << ", size " << l.size << ", opacity " << l.opacity
          << ", when " << explainCondition(l.condition);
        if (!l.excludeGroup.empty()) o << ", excludes '" << l.excludeGroup << "'";
        if (l.dependsOn >= 0) o << ", depends on line " << l.dependsOn;
        if (!l.enabled) o << " (disabled)";
        o << "\n";
    }
    return o.str();
}
std::string explain(const BitmapClip& clip) {
    std::ostringstream o;
    o << "Clip '" << clip.name << "': " << clip.frameCount() << " frame(s) " << clip.width()
      << "x" << clip.height() << ", total duration " << clip.totalDuration() << ", loop "
      << (clip.loop == LoopMode::Loop ? "loop"
          : clip.loop == LoopMode::PingPong ? "ping-pong"
          : clip.loop == LoopMode::Once ? "once" : "hold-last")
      << ", crossfade " << clip.crossfade;
    return o.str();
}

} // namespace lumen::fx5
