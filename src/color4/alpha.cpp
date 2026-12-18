// LUMEN color4 — alpha / CSS / compositing / blending. See alpha.hpp.
#include "lumen/color4/alpha.hpp"

#include "lumen/color/temperature.hpp"
#include "lumen/color2/palette_gen.hpp"
#include "lumen/color3/appearance.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::color4 {
namespace {
using color::clamp01;
using color::clampd;
double sane(double v, double fallback = 0.0) { return std::isfinite(v) ? v : fallback; }
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}
int byteOf(double v01) { return static_cast<int>(std::lround(clamp01(sane(v01)) * 255.0)); }

const std::map<std::string, std::array<int, 3>>& namedMap() {
    static const std::map<std::string, std::array<int, 3>> m = {
        {"black",{0,0,0}},{"silver",{192,192,192}},{"gray",{128,128,128}},{"grey",{128,128,128}},
        {"white",{255,255,255}},{"maroon",{128,0,0}},{"red",{255,0,0}},{"purple",{128,0,128}},
        {"fuchsia",{255,0,255}},{"magenta",{255,0,255}},{"green",{0,128,0}},{"lime",{0,255,0}},
        {"olive",{128,128,0}},{"yellow",{255,255,0}},{"navy",{0,0,128}},{"blue",{0,0,255}},
        {"teal",{0,128,128}},{"aqua",{0,255,255}},{"cyan",{0,255,255}},{"orange",{255,165,0}},
        {"pink",{255,192,203}},{"brown",{165,42,42}},{"gold",{255,215,0}},{"violet",{238,130,238}},
        {"indigo",{75,0,130}},{"coral",{255,127,80}},{"salmon",{250,128,114}},{"khaki",{240,230,140}},
        {"beige",{245,245,220}},{"ivory",{255,255,240}},{"turquoise",{64,224,208}},
        {"crimson",{220,20,60}},{"lavender",{230,230,250}},{"skyblue",{135,206,235}},
        {"royalblue",{65,105,225}},{"darkred",{139,0,0}},{"darkgreen",{0,100,0}},
        {"darkblue",{0,0,139}},{"lightgray",{211,211,211}},{"lightgrey",{211,211,211}},
        {"hotpink",{255,105,180}},{"deeppink",{255,20,147}},{"tomato",{255,99,71}},
        {"orchid",{218,112,214}},{"plum",{221,160,221}},{"slateblue",{106,90,205}},
        {"seagreen",{46,139,87}},{"forestgreen",{34,139,34}},{"steelblue",{70,130,180}},
        {"chocolate",{210,105,30}},{"peru",{205,133,63}},{"tan",{210,180,140}},
        {"wheat",{245,222,179}},{"snow",{255,250,250}},{"azure",{240,255,255}},
        {"mintcream",{245,255,250}},{"rebeccapurple",{102,51,153}},
    };
    return m;
}

// Split function arguments on commas, whitespace and '/' (alpha separator
// recorded). Returns tokens; alphaSepIndex = token index after '/', or -1.
struct Tokens { std::vector<std::string> t; int alphaAt = -1; bool comma = false; };
Tokens tokenize(const std::string& inside) {
    Tokens out;
    std::string cur;
    auto flush = [&] { if (!cur.empty()) { out.t.push_back(cur); cur.clear(); } };
    for (char c : inside) {
        if (c == ',') { flush(); out.comma = true; }
        else if (c == '/') { flush(); out.alphaAt = static_cast<int>(out.t.size()); }
        else if (std::isspace(static_cast<unsigned char>(c))) flush();
        else cur += c;
    }
    flush();
    return out;
}
// Parse "12", "-3.5%", "120deg", "0.5turn", "none" -> value + unit flags.
struct Num { bool ok = false, percent = false, none = false; double v = 0; std::string unit; };
Num parseNum(std::string s) {
    s = lower(trim(s));
    Num n;
    if (s == "none") { n.ok = true; n.none = true; return n; }
    if (s.empty()) return n;
    char* end = nullptr;
    n.v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(n.v)) return n;
    n.unit = end;
    if (n.unit == "%") n.percent = true;
    n.ok = true;
    return n;
}
double angleDeg(const Num& n) { // bare number = degrees
    if (n.unit == "grad") return n.v * 0.9;
    if (n.unit == "rad") return n.v * 180.0 / 3.141592653589793;
    if (n.unit == "turn") return n.v * 360.0;
    return n.v;
}
double alphaOf(const Tokens& tk, std::size_t comps, bool& ok) {
    ok = true;
    std::size_t idx;
    if (tk.alphaAt >= 0) idx = static_cast<std::size_t>(tk.alphaAt);
    else if (tk.t.size() == comps + 1) idx = comps;
    else if (tk.t.size() == comps) return 1.0;
    else { ok = false; return 1.0; }
    if (idx >= tk.t.size()) { ok = false; return 1.0; }
    const Num n = parseNum(tk.t[idx]);
    if (!n.ok) { ok = false; return 1.0; }
    return clamp01(n.percent ? n.v / 100.0 : n.v);
}
double comp01(const Num& n, double percentScale = 1.0) {
    return n.percent ? n.v / 100.0 * percentScale : n.v;
}
std::string fmt(double v, int prec) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", prec, sane(v));
    std::string s = buf;
    if (prec > 0 && s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}
} // namespace

Rgba Rgba::clamped() const {
    return {clamp01(sane(r)), clamp01(sane(g)), clamp01(sane(b)), clamp01(sane(a, 1.0))};
}
bool Rgba::isFinite() const {
    return std::isfinite(r) && std::isfinite(g) && std::isfinite(b) && std::isfinite(a);
}
std::string Rgba::toHex(bool withAlpha) const {
    char buf[16];
    if (withAlpha)
        std::snprintf(buf, sizeof buf, "#%02X%02X%02X%02X", byteOf(r), byteOf(g), byteOf(b), byteOf(a));
    else
        std::snprintf(buf, sizeof buf, "#%02X%02X%02X", byteOf(r), byteOf(g), byteOf(b));
    return buf;
}
std::optional<Rgba> Rgba::fromHex(const std::string& sIn) {
    std::string s = trim(sIn);
    if (s.empty() || s[0] != '#') return std::nullopt;
    s = s.substr(1);
    auto hexv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (char c : s) if (hexv(c) < 0) return std::nullopt;
    auto pair = [&](std::size_t i) { return (hexv(s[i]) * 16 + hexv(s[i + 1])) / 255.0; };
    auto dup = [&](std::size_t i) { return (hexv(s[i]) * 17) / 255.0; };
    if (s.size() == 3) return Rgba{dup(0), dup(1), dup(2), 1.0};
    if (s.size() == 4) return Rgba{dup(0), dup(1), dup(2), dup(3)};
    if (s.size() == 6) return Rgba{pair(0), pair(2), pair(4), 1.0};
    if (s.size() == 8) return Rgba{pair(0), pair(2), pair(4), pair(6)};
    return std::nullopt;
}

Premultiplied premultiply(const Rgba& c) {
    const Rgba k = c.clamped();
    return {k.r * k.a, k.g * k.a, k.b * k.a, k.a};
}
Rgba unpremultiply(const Premultiplied& p) {
    const double a = clamp01(sane(p.a));
    if (a <= 1e-12) return {0, 0, 0, 0};
    return Rgba{clamp01(sane(p.r) / a), clamp01(sane(p.g) / a), clamp01(sane(p.b) / a), a};
}
Srgb flattenOver(const Rgba& fg, const Srgb& bg) {
    const Rgba f = fg.clamped();
    const Srgb b = bg.clamped();
    return {f.r * f.a + b.r * (1 - f.a), f.g * f.a + b.g * (1 - f.a),
            f.b * f.a + b.b * (1 - f.a)};
}
Rgba flattenOver(const Rgba& fg, const Rgba& bg) {
    return composite(fg, bg, CompositeOp::SourceOver);
}
Srgb flattenOnChecker(const Rgba& fg, long long cellX, long long cellY) {
    const bool light = ((cellX + cellY) & 1LL) == 0;
    return flattenOver(fg, light ? Srgb{0.92, 0.92, 0.92} : Srgb{0.55, 0.55, 0.55});
}
double contrastOver(const Rgba& fg, const Srgb& bg) {
    return color::contrastRatio(flattenOver(fg, bg), bg.clamped());
}

const char* compositeOpName(CompositeOp op) {
    switch (op) {
        case CompositeOp::Clear: return "clear";
        case CompositeOp::Source: return "source";
        case CompositeOp::Destination: return "destination";
        case CompositeOp::SourceOver: return "source-over";
        case CompositeOp::DestinationOver: return "destination-over";
        case CompositeOp::SourceIn: return "source-in";
        case CompositeOp::DestinationIn: return "destination-in";
        case CompositeOp::SourceOut: return "source-out";
        case CompositeOp::DestinationOut: return "destination-out";
        case CompositeOp::SourceAtop: return "source-atop";
        case CompositeOp::DestinationAtop: return "destination-atop";
        case CompositeOp::Xor: return "xor";
        case CompositeOp::Plus: return "plus";
    }
    return "source-over";
}
std::optional<CompositeOp> compositeOpFromName(const std::string& name) {
    const std::string n = lower(trim(name));
    for (int i = 0; i <= static_cast<int>(CompositeOp::Plus); ++i) {
        const auto op = static_cast<CompositeOp>(i);
        if (n == compositeOpName(op)) return op;
    }
    return std::nullopt;
}
namespace {
void factors(CompositeOp op, double as, double ad, double& fs, double& fd) {
    switch (op) {
        case CompositeOp::Clear: fs = 0; fd = 0; break;
        case CompositeOp::Source: fs = 1; fd = 0; break;
        case CompositeOp::Destination: fs = 0; fd = 1; break;
        case CompositeOp::SourceOver: fs = 1; fd = 1 - as; break;
        case CompositeOp::DestinationOver: fs = 1 - ad; fd = 1; break;
        case CompositeOp::SourceIn: fs = ad; fd = 0; break;
        case CompositeOp::DestinationIn: fs = 0; fd = as; break;
        case CompositeOp::SourceOut: fs = 1 - ad; fd = 0; break;
        case CompositeOp::DestinationOut: fs = 0; fd = 1 - as; break;
        case CompositeOp::SourceAtop: fs = ad; fd = 1 - as; break;
        case CompositeOp::DestinationAtop: fs = 1 - ad; fd = as; break;
        case CompositeOp::Xor: fs = 1 - ad; fd = 1 - as; break;
        case CompositeOp::Plus: fs = 1; fd = 1; break;
    }
}
Rgba compositeEncoded(const Rgba& src, const Rgba& dst, CompositeOp op) {
    const Premultiplied s = premultiply(src), d = premultiply(dst);
    double fs, fd;
    factors(op, s.a, d.a, fs, fd);
    Premultiplied o{s.r * fs + d.r * fd, s.g * fs + d.g * fd,
                    s.b * fs + d.b * fd, s.a * fs + d.a * fd};
    o.a = clamp01(o.a);
    o.r = std::min(o.r, o.a); o.g = std::min(o.g, o.a); o.b = std::min(o.b, o.a);
    return unpremultiply(o);
}
} // namespace
Rgba composite(const Rgba& src, const Rgba& dst, CompositeOp op) {
    return compositeEncoded(src, dst, op);
}
Rgba compositeLinear(const Rgba& src, const Rgba& dst, CompositeOp op) {
    auto toLin = [](const Rgba& c) {
        const LinearRgb l = c.clamped().rgb().toLinear();
        return Rgba{l.r, l.g, l.b, c.clamped().a};
    };
    const Rgba o = compositeEncoded(toLin(src), toLin(dst), op);
    const Srgb enc = Srgb::fromLinear({o.r, o.g, o.b});
    return {enc.r, enc.g, enc.b, o.a};
}
Rgba compositeStack(const std::vector<Rgba>& bottomToTop) {
    Rgba acc{0, 0, 0, 0};
    for (const Rgba& c : bottomToTop) acc = composite(c, acc, CompositeOp::SourceOver);
    return acc;
}

const char* blendMode4Name(BlendMode4 m) {
    switch (m) {
        case BlendMode4::Normal: return "normal";
        case BlendMode4::Darken: return "darken";
        case BlendMode4::Lighten: return "lighten";
        case BlendMode4::Multiply: return "multiply";
        case BlendMode4::Screen: return "screen";
        case BlendMode4::ColorDodge: return "color-dodge";
        case BlendMode4::ColorBurn: return "color-burn";
        case BlendMode4::HardLight: return "hard-light";
        case BlendMode4::SoftLight: return "soft-light";
        case BlendMode4::Difference: return "difference";
        case BlendMode4::Exclusion: return "exclusion";
        case BlendMode4::Hue: return "hue";
        case BlendMode4::Saturation: return "saturation";
        case BlendMode4::Color: return "color";
        case BlendMode4::Luminosity: return "luminosity";
    }
    return "normal";
}
std::optional<BlendMode4> blendMode4FromName(const std::string& name) {
    const std::string n = lower(trim(name));
    for (int i = 0; i <= static_cast<int>(BlendMode4::Luminosity); ++i) {
        const auto m = static_cast<BlendMode4>(i);
        if (n == blendMode4Name(m)) return m;
    }
    return std::nullopt;
}
namespace {
double lumW3c(const Srgb& c) { return 0.3 * c.r + 0.59 * c.g + 0.11 * c.b; }
double satW3c(const Srgb& c) {
    return std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b});
}
Srgb clipColor(Srgb c) {
    const double l = lumW3c(c), n = std::min({c.r, c.g, c.b}), x = std::max({c.r, c.g, c.b});
    if (n < 0 && l > n) { const double f = l / (l - n); c = {l + (c.r - l) * f, l + (c.g - l) * f, l + (c.b - l) * f}; }
    if (x > 1 && x > l) { const double f = (1 - l) / (x - l); c = {l + (c.r - l) * f, l + (c.g - l) * f, l + (c.b - l) * f}; }
    return c.clamped();
}
Srgb setLum(Srgb c, double l) {
    const double d = l - lumW3c(c);
    return clipColor({c.r + d, c.g + d, c.b + d});
}
Srgb setSat(Srgb c, double s) {
    double* ch[3] = {&c.r, &c.g, &c.b};
    std::sort(ch, ch + 3, [](double* a, double* b) { return *a < *b; });
    if (*ch[2] > *ch[0]) {
        *ch[1] = (*ch[1] - *ch[0]) * s / (*ch[2] - *ch[0]);
        *ch[2] = s;
    } else { *ch[1] = 0; *ch[2] = 0; }
    *ch[0] = 0;
    return c;
}
double blendChannel(double s, double d, BlendMode4 m) {
    switch (m) {
        case BlendMode4::Darken: return std::min(s, d);
        case BlendMode4::Lighten: return std::max(s, d);
        case BlendMode4::Multiply: return s * d;
        case BlendMode4::Screen: return s + d - s * d;
        case BlendMode4::ColorDodge: return d >= 1 ? 1 : (s <= 0 ? 0 : std::min(1.0, d / (1 - s)));
        case BlendMode4::ColorBurn: return d <= 0 ? 0 : (s >= 1 ? 1 : 1 - std::min(1.0, (1 - d) / s));
        case BlendMode4::HardLight: return s <= 0.5 ? 2 * s * d : 1 - 2 * (1 - s) * (1 - d);
        case BlendMode4::SoftLight: {
            if (s <= 0.5) return d - (1 - 2 * s) * d * (1 - d);
            const double dd = d <= 0.25 ? ((16 * d - 12) * d + 4) * d : std::sqrt(d);
            return d + (2 * s - 1) * (dd - d);
        }
        case BlendMode4::Difference: return std::abs(d - s);
        case BlendMode4::Exclusion: return d + s - 2 * d * s;
        default: return s;
    }
}
} // namespace
Rgba blendRgba(const Rgba& top, const Rgba& bottom, BlendMode4 mode) {
    const Rgba s = top.clamped(), d = bottom.clamped();
    Srgb b;
    switch (mode) {
        case BlendMode4::Hue: b = setLum(setSat(s.rgb(), satW3c(d.rgb())), lumW3c(d.rgb())); break;
        case BlendMode4::Saturation: b = setLum(setSat(d.rgb(), satW3c(s.rgb())), lumW3c(d.rgb())); break;
        case BlendMode4::Color: b = setLum(s.rgb(), lumW3c(d.rgb())); break;
        case BlendMode4::Luminosity: b = setLum(d.rgb(), lumW3c(s.rgb())); break;
        case BlendMode4::Normal: b = s.rgb(); break;
        default:
            b = {blendChannel(s.r, d.r, mode), blendChannel(s.g, d.g, mode),
                 blendChannel(s.b, d.b, mode)};
            break;
    }
    const double ao = s.a + d.a * (1 - s.a);
    if (ao <= 1e-12) return {0, 0, 0, 0};
    auto chan = [&](double cs, double cb, double cd) {
        return clamp01((s.a * (1 - d.a) * cs + s.a * d.a * cb + (1 - s.a) * d.a * cd) / ao);
    };
    return {chan(s.r, b.r, d.r), chan(s.g, b.g, d.g), chan(s.b, b.b, d.b), ao};
}

Rgba interpolateRgba(const Rgba& a, const Rgba& b, double t01) {
    const double t = clamp01(sane(t01));
    const Premultiplied pa = premultiply(a), pb = premultiply(b);
    return unpremultiply({pa.r + (pb.r - pa.r) * t, pa.g + (pb.g - pa.g) * t,
                          pa.b + (pb.b - pa.b) * t, pa.a + (pb.a - pa.a) * t});
}
std::vector<Rgba> gradientRgba(const std::vector<Rgba>& stops, std::size_t steps) {
    std::vector<Rgba> out;
    if (stops.empty() || steps == 0) return out;
    if (steps == 1 || stops.size() == 1) return {stops.front()};
    out.reserve(steps);
    for (std::size_t i = 0; i < steps; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(steps - 1);
        const double pos = t * static_cast<double>(stops.size() - 1);
        const std::size_t k = std::min<std::size_t>(static_cast<std::size_t>(pos), stops.size() - 2);
        out.push_back(interpolateRgba(stops[k], stops[k + 1], pos - static_cast<double>(k)));
    }
    return out;
}
Rgba withAlpha(Rgba c, double alpha) { c.a = clamp01(sane(alpha)); return c.clamped(); }
Rgba scaleAlpha(Rgba c, double factor) {
    c.a = clamp01(c.clamped().a * sane(factor));
    return c.clamped();
}

bool isNamedCssColor(const std::string& name) {
    const std::string n = lower(trim(name));
    return n == "transparent" || namedMap().count(n) > 0;
}
std::vector<std::string> namedCssColors() {
    std::vector<std::string> out{"transparent"};
    for (const auto& [k, v] : namedMap()) { (void)v; out.push_back(k); }
    std::sort(out.begin(), out.end());
    return out;
}
std::optional<Rgba> namedCssColor(const std::string& name) {
    const std::string n = lower(trim(name));
    if (n == "transparent") return Rgba{0, 0, 0, 0};
    const auto it = namedMap().find(n);
    if (it == namedMap().end()) return std::nullopt;
    return Rgba{it->second[0] / 255.0, it->second[1] / 255.0, it->second[2] / 255.0, 1.0};
}

std::optional<Rgba> parseCssColor(const std::string& text) {
    const std::string s = trim(text);
    if (s.empty()) return std::nullopt;
    if (s[0] == '#') return Rgba::fromHex(s);
    if (auto named = namedCssColor(s)) return named;
    const std::size_t open = s.find('(');
    if (open == std::string::npos || s.back() != ')') return std::nullopt;
    const std::string fn = lower(trim(s.substr(0, open)));
    const Tokens tk = tokenize(s.substr(open + 1, s.size() - open - 2));
    auto nums = [&](std::size_t count) -> std::optional<std::vector<Num>> {
        if (tk.t.size() < count) return std::nullopt;
        std::vector<Num> out;
        for (std::size_t i = 0; i < count; ++i) {
            Num n = parseNum(tk.t[i]);
            if (!n.ok) return std::nullopt;
            out.push_back(n);
        }
        return out;
    };
    bool ok = true;
    if (fn == "rgb" || fn == "rgba") {
        auto n = nums(3); if (!n) return std::nullopt;
        const double a = alphaOf(tk, 3, ok); if (!ok) return std::nullopt;
        auto ch = [](const Num& v) { return clamp01(v.percent ? v.v / 100.0 : v.v / 255.0); };
        return Rgba{ch((*n)[0]), ch((*n)[1]), ch((*n)[2]), a};
    }
    if (fn == "hsl" || fn == "hsla") {
        auto n = nums(3); if (!n) return std::nullopt;
        const double a = alphaOf(tk, 3, ok); if (!ok) return std::nullopt;
        const Srgb c = color::hslToSrgb({color::normalizeHueDeg(angleDeg((*n)[0])),
                                         clamp01(comp01((*n)[1])), clamp01(comp01((*n)[2]))});
        return Rgba::fromSrgb(c, a);
    }
    if (fn == "hwb") {
        auto n = nums(3); if (!n) return std::nullopt;
        const double a = alphaOf(tk, 3, ok); if (!ok) return std::nullopt;
        const Srgb c = color3::hwbToSrgb({color::normalizeHueDeg(angleDeg((*n)[0])),
                                          clamp01(comp01((*n)[1])), clamp01(comp01((*n)[2]))});
        return Rgba::fromSrgb(c, a);
    }
    if (fn == "lab" || fn == "lch") {
        auto n = nums(3); if (!n) return std::nullopt;
        const double a = alphaOf(tk, 3, ok); if (!ok) return std::nullopt;
        const double l = clampd(comp01((*n)[0], 100.0), 0, 100);
        color::Lab lab;
        if (fn == "lab") lab = {l, comp01((*n)[1], 125.0), comp01((*n)[2], 125.0)};
        else lab = color::lchToLab({l, std::max(0.0, comp01((*n)[1], 150.0)),
                                    color::normalizeHueDeg(angleDeg((*n)[2]))});
        return Rgba::fromSrgb(color::labToSrgb(lab), a);
    }
    if (fn == "oklab" || fn == "oklch") {
        auto n = nums(3); if (!n) return std::nullopt;
        const double a = alphaOf(tk, 3, ok); if (!ok) return std::nullopt;
        const double l = clamp01(comp01((*n)[0]));
        color2::OkLab lab;
        if (fn == "oklab") lab = {l, comp01((*n)[1], 0.4), comp01((*n)[2], 0.4)};
        else lab = color2::okLchToOkLab({l, std::max(0.0, comp01((*n)[1], 0.4)),
                                         color::normalizeHueDeg(angleDeg((*n)[2]))});
        return Rgba::fromSrgb(color2::okLabToSrgb(lab), a);
    }
    if (fn == "color") {
        if (tk.t.size() < 4) return std::nullopt;
        const std::string space = lower(tk.t[0]);
        std::vector<Num> n;
        for (int i = 1; i <= 3; ++i) {
            Num v = parseNum(tk.t[static_cast<std::size_t>(i)]);
            if (!v.ok) return std::nullopt;
            n.push_back(v);
        }
        // Alpha: token after components (slash or 5th token).
        double a = 1.0;
        if (tk.t.size() >= 5) {
            const Num av = parseNum(tk.t[4]);
            if (!av.ok) return std::nullopt;
            a = clamp01(av.percent ? av.v / 100.0 : av.v);
        }
        const LinearRgb comps{comp01(n[0]), comp01(n[1]), comp01(n[2])};
        Srgb c;
        if (space == "srgb") c = Srgb{comps.r, comps.g, comps.b}.clamped();
        else if (space == "srgb-linear") c = Srgb::fromLinear(comps);
        else {
            color::RgbSpace sp;
            if (space == "display-p3") sp = color::displayP3Space();
            else if (space == "rec2020") sp = color::rec2020Space();
            else if (space == "a98-rgb") sp = color::adobeRgbSpace();
            else return std::nullopt;
            c = color::xyzToSrgb(color::linearRgbToXyz(comps, sp));
        }
        return Rgba::fromSrgb(c, a);
    }
    return std::nullopt;
}

const char* cssFormatName(CssFormat f) {
    switch (f) {
        case CssFormat::Hex: return "hex";
        case CssFormat::HexAlpha: return "hex-alpha";
        case CssFormat::Rgb: return "rgb";
        case CssFormat::Hsl: return "hsl";
        case CssFormat::Hwb: return "hwb";
        case CssFormat::Lab: return "lab";
        case CssFormat::Lch: return "lch";
        case CssFormat::OkLab: return "oklab";
        case CssFormat::OkLch: return "oklch";
    }
    return "hex";
}
std::string formatCssColor(const Rgba& cIn, CssFormat f, int precision) {
    const Rgba c = cIn.clamped();
    const int p = static_cast<int>(clampd(precision, 0, 6));
    const std::string alpha = c.a < 1.0 ? " / " + fmt(c.a, std::max(p, 2)) : "";
    switch (f) {
        case CssFormat::Hex: return c.toHex(false);
        case CssFormat::HexAlpha: return c.toHex(true);
        case CssFormat::Rgb:
            return "rgb(" + std::to_string(byteOf(c.r)) + " " + std::to_string(byteOf(c.g)) +
                   " " + std::to_string(byteOf(c.b)) + alpha + ")";
        case CssFormat::Hsl: {
            const color::Hsl h = color::srgbToHsl(c.rgb());
            return "hsl(" + fmt(h.hDeg, p) + " " + fmt(h.s * 100, p) + "% " +
                   fmt(h.l * 100, p) + "%" + alpha + ")";
        }
        case CssFormat::Hwb: {
            const color3::Hwb h = color3::srgbToHwb(c.rgb());
            return "hwb(" + fmt(h.hDeg, p) + " " + fmt(h.w * 100, p) + "% " +
                   fmt(h.b * 100, p) + "%" + alpha + ")";
        }
        case CssFormat::Lab: {
            const color::Lab l = color::srgbToLab(c.rgb());
            return "lab(" + fmt(l.l, p) + "% " + fmt(l.a, p) + " " + fmt(l.b, p) + alpha + ")";
        }
        case CssFormat::Lch: {
            const color::Lch l = color::labToLch(color::srgbToLab(c.rgb()));
            return "lch(" + fmt(l.l, p) + "% " + fmt(l.c, p) + " " + fmt(l.hDeg, p) + alpha + ")";
        }
        case CssFormat::OkLab: {
            const color2::OkLab l = color2::srgbToOkLab(c.rgb());
            return "oklab(" + fmt(l.l * 100, p) + "% " + fmt(l.a, std::max(p, 3)) + " " +
                   fmt(l.b, std::max(p, 3)) + alpha + ")";
        }
        case CssFormat::OkLch: {
            const color2::OkLch l = color2::okLabToOkLch(color2::srgbToOkLab(c.rgb()));
            return "oklch(" + fmt(l.l * 100, p) + "% " + fmt(l.c, std::max(p, 3)) + " " +
                   fmt(l.hDeg, p) + alpha + ")";
        }
    }
    return c.toHex(false);
}

} // namespace lumen::color4
