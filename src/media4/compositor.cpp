// LUMEN media4 — compositor implementation. Demo/virtual only.
#include "lumen/media4/compositor.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::media4 {
namespace {
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
std::uint8_t toByte(double v) {
    return static_cast<std::uint8_t>(std::lround(clamp01(v) * 255.0));
}
struct Rgb { double r, g, b; };
Rgb toRgb(Pixel p) { return {p.r / 255.0, p.g / 255.0, p.b / 255.0}; }
double luma(Rgb c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }
double satOf(Rgb c) {
    return std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b});
}
Rgb setLuma(Rgb c, double target) {
    double d = target - luma(c);
    c.r += d; c.g += d; c.b += d;
    double mn = std::min({c.r, c.g, c.b});
    double mx = std::max({c.r, c.g, c.b});
    double l = luma(c);
    if (mn < 0 && l > 1e-9) {
        double f = l / (l - mn);
        c.r = l + (c.r - l) * f; c.g = l + (c.g - l) * f; c.b = l + (c.b - l) * f;
    } else if (mx > 1 && l < 1 - 1e-9) {
        double f = (1 - l) / (mx - l);
        c.r = l + (c.r - l) * f; c.g = l + (c.g - l) * f; c.b = l + (c.b - l) * f;
    }
    return c;
}
Rgb setSat(Rgb c, double target) {
    double s = satOf(c);
    if (s < 1e-9) return c;
    double l = luma(c);
    double f = target / s;
    return setLuma({l + (c.r - l) * f, l + (c.g - l) * f, l + (c.b - l) * f}, l);
}
void rgbToHsl(Rgb c, double& hDeg, double& s, double& l) {
    double mx = std::max({c.r, c.g, c.b});
    double mn = std::min({c.r, c.g, c.b});
    l = (mx + mn) / 2;
    double d = mx - mn;
    if (d < 1e-9) { hDeg = 0; s = 0; return; }
    s = l > 0.5 ? d / (2 - mx - mn) : d / (mx + mn);
    if (mx == c.r) hDeg = 60 * std::fmod((c.g - c.b) / d, 6.0);
    else if (mx == c.g) hDeg = 60 * ((c.b - c.r) / d + 2);
    else hDeg = 60 * ((c.r - c.g) / d + 4);
    if (hDeg < 0) hDeg += 360;
}
Rgb hslToRgb(double hDeg, double s, double l) {
    hDeg = std::fmod(std::fmod(hDeg, 360.0) + 360.0, 360.0);
    double c = (1 - std::abs(2 * l - 1)) * s;
    double x = c * (1 - std::abs(std::fmod(hDeg / 60, 2.0) - 1));
    double m = l - c / 2;
    Rgb out{0, 0, 0};
    if (hDeg < 60) out = {c, x, 0};
    else if (hDeg < 120) out = {x, c, 0};
    else if (hDeg < 180) out = {0, c, x};
    else if (hDeg < 240) out = {0, x, c};
    else if (hDeg < 300) out = {x, 0, c};
    else out = {c, 0, x};
    return {out.r + m, out.g + m, out.b + m};
}
double hueDistance(double a, double b) {
    double d = std::abs(std::fmod(a - b, 360.0));
    return d > 180 ? 360 - d : d;
}
double smoothBand(double v, double lo, double hi, double soft) {
    // 1 inside [lo,hi], ramping to 0 over `soft` outside.
    if (soft <= 1e-9) return (v >= lo && v <= hi) ? 1 : 0;
    double a = clamp01((v - (lo - soft)) / soft);
    double b = clamp01(((hi + soft) - v) / soft);
    return std::min(a, b);
}
} // namespace

// ---- blending ---------------------------------------------------------------
std::string toString(BlendX m) {
    switch (m) {
    case BlendX::Normal: return "normal";
    case BlendX::Add: return "add";
    case BlendX::Multiply: return "multiply";
    case BlendX::Screen: return "screen";
    case BlendX::Overlay: return "overlay";
    case BlendX::SoftLight: return "soft-light";
    case BlendX::HardLight: return "hard-light";
    case BlendX::Difference: return "difference";
    case BlendX::Exclusion: return "exclusion";
    case BlendX::Darken: return "darken";
    case BlendX::Lighten: return "lighten";
    case BlendX::ColorDodge: return "color-dodge";
    case BlendX::ColorBurn: return "color-burn";
    case BlendX::Hue: return "hue";
    case BlendX::Saturation: return "saturation";
    case BlendX::Color: return "color";
    case BlendX::Luminosity: return "luminosity";
    }
    return "normal";
}
std::optional<BlendX> blendXFromString(const std::string& s) {
    for (auto m : {BlendX::Normal, BlendX::Add, BlendX::Multiply,
                   BlendX::Screen, BlendX::Overlay, BlendX::SoftLight,
                   BlendX::HardLight, BlendX::Difference, BlendX::Exclusion,
                   BlendX::Darken, BlendX::Lighten, BlendX::ColorDodge,
                   BlendX::ColorBurn, BlendX::Hue, BlendX::Saturation,
                   BlendX::Color, BlendX::Luminosity})
        if (toString(m) == s) return m;
    return std::nullopt;
}
Pixel blendPixelX(Pixel dst, Pixel src, double opacity, BlendX mode) {
    double a = clamp01(opacity) * (src.a / 255.0);
    Rgb d = toRgb(dst), s = toRgb(src), b{0, 0, 0};
    auto per = [&](double (*fn)(double, double)) {
        b = {fn(d.r, s.r), fn(d.g, s.g), fn(d.b, s.b)};
    };
    switch (mode) {
    case BlendX::Normal: b = s; break;
    case BlendX::Add: per([](double x, double y) { return x + y; }); break;
    case BlendX::Multiply: per([](double x, double y) { return x * y; }); break;
    case BlendX::Screen:
        per([](double x, double y) { return 1 - (1 - x) * (1 - y); }); break;
    case BlendX::Overlay:
        per([](double x, double y) {
            return x < 0.5 ? 2 * x * y : 1 - 2 * (1 - x) * (1 - y);
        }); break;
    case BlendX::SoftLight:
        per([](double x, double y) {
            return y < 0.5 ? x - (1 - 2 * y) * x * (1 - x)
                           : x + (2 * y - 1) * (std::sqrt(std::max(x, 0.0)) - x);
        }); break;
    case BlendX::HardLight:
        per([](double x, double y) {
            return y < 0.5 ? 2 * x * y : 1 - 2 * (1 - x) * (1 - y);
        }); break;
    case BlendX::Difference:
        per([](double x, double y) { return std::abs(x - y); }); break;
    case BlendX::Exclusion:
        per([](double x, double y) { return x + y - 2 * x * y; }); break;
    case BlendX::Darken: per([](double x, double y) { return std::min(x, y); }); break;
    case BlendX::Lighten: per([](double x, double y) { return std::max(x, y); }); break;
    case BlendX::ColorDodge:
        per([](double x, double y) { return y >= 1 ? 1 : x / (1 - y); }); break;
    case BlendX::ColorBurn:
        per([](double x, double y) { return y <= 0 ? 0 : 1 - (1 - x) / y; }); break;
    case BlendX::Hue: b = setLuma(setSat(s, satOf(d)), luma(d)); break;
    case BlendX::Saturation: b = setLuma(setSat(d, satOf(s)), luma(d)); break;
    case BlendX::Color: b = setLuma(s, luma(d)); break;
    case BlendX::Luminosity: b = setLuma(d, luma(s)); break;
    }
    Rgb out{d.r + (clamp01(b.r) - d.r) * a,
            d.g + (clamp01(b.g) - d.g) * a,
            d.b + (clamp01(b.b) - d.b) * a};
    double outA = a + (dst.a / 255.0) * (1 - a);
    return {toByte(out.r), toByte(out.g), toByte(out.b), toByte(outA)};
}

// ---- affine -----------------------------------------------------------------
Affine2D Affine2D::compose(const Affine2D& in) const {
    Affine2D o;
    o.a = a * in.a + b * in.c;
    o.b = a * in.b + b * in.d;
    o.c = c * in.a + d * in.c;
    o.d = c * in.b + d * in.d;
    o.e = a * in.e + b * in.f + e;
    o.f = c * in.e + d * in.f + f;
    return o;
}
std::optional<Affine2D> Affine2D::inverse() const {
    double det = determinant();
    if (std::abs(det) < 1e-12) return std::nullopt;
    Affine2D o;
    o.a = d / det; o.b = -b / det; o.c = -c / det; o.d = a / det;
    o.e = (b * f - d * e) / det;
    o.f = (c * e - a * f) / det;
    return o;
}
Affine2D Affine2D::translate(double tx, double ty) {
    Affine2D o; o.e = tx; o.f = ty; return o;
}
Affine2D Affine2D::scale(double sx, double sy) {
    Affine2D o; o.a = sx; o.d = sy; return o;
}
Affine2D Affine2D::rotateDeg(double deg) {
    double rad = deg * 3.141592653589793 / 180.0;
    double cs = std::cos(rad), sn = std::sin(rad);
    Affine2D o; o.a = cs; o.b = -sn; o.c = sn; o.d = cs; return o;
}
Affine2D Affine2D::fromTRS(double tx, double ty, double scale, double rot) {
    // T(centre+offset) ∘ R ∘ S ∘ T(-centre)
    return translate(0.5 + tx, 0.5 + ty)
        .compose(rotateDeg(rot))
        .compose(Affine2D::scale(scale, scale))
        .compose(translate(-0.5, -0.5));
}

// ---- keying -----------------------------------------------------------------
Frame applyChromaKey(const Frame& src, const ChromaKey& key) {
    if (!src.valid()) return src;
    Frame out = src;
    Rgb k = toRgb(key.keyColor);
    double tol = std::max(0.0, key.tolerance);
    double soft = std::max(1e-6, key.softness);
    for (auto& p : out.pixels()) {
        Rgb c = toRgb(p);
        double dist = std::sqrt((c.r - k.r) * (c.r - k.r) +
                                (c.g - k.g) * (c.g - k.g) +
                                (c.b - k.b) * (c.b - k.b)) /
                      std::sqrt(3.0);
        double alpha = clamp01((dist - tol) / soft);
        // Spill suppression: pull the dominant key channel toward luma on
        // semi-transparent edge pixels.
        if (alpha < 1 && key.spillSuppress > 0) {
            double l = luma(c);
            double f = clamp01(key.spillSuppress) * (1 - alpha);
            if (k.g >= k.r && k.g >= k.b) c.g += (l - c.g) * f;
            else if (k.b >= k.r) c.b += (l - c.b) * f;
            else c.r += (l - c.r) * f;
            p.r = toByte(c.r); p.g = toByte(c.g); p.b = toByte(c.b);
        }
        p.a = toByte(alpha * (p.a / 255.0));
    }
    return out;
}
Frame applyLumaKey(const Frame& src, const LumaKey& key) {
    if (!src.valid()) return src;
    Frame out = src;
    for (auto& p : out.pixels()) {
        double l = p.luminance();
        double alpha = smoothBand(l, key.low, key.high, key.softness);
        if (key.invert) alpha = 1 - alpha;
        p.a = toByte(alpha * (p.a / 255.0));
    }
    return out;
}
double keyedOutShare(const Frame& keyed) {
    if (!keyed.valid() || keyed.pixelCount() == 0) return 0;
    std::size_t n = 0;
    for (const auto& p : keyed.pixels()) if (p.a == 0) ++n;
    return double(n) / double(keyed.pixelCount());
}

// ---- masks ------------------------------------------------------------------
Frame makeFeatherMask(int w, int h, MaskShapeX shape, double width,
                      double height, double feather, double angleDeg) {
    if (w <= 0 || h <= 0) return {};
    Frame out(w, h, {0, 0, 0, 255});
    double fw = std::clamp(width, 0.0, 2.0) / 2;
    double fh = std::clamp(height, 0.0, 2.0) / 2;
    double fe = std::clamp(feather, 0.0, 0.5);
    double rad = angleDeg * 3.141592653589793 / 180.0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double u = (x + 0.5) / w - 0.5;
            double v = (y + 0.5) / h - 0.5;
            double a = 0;
            switch (shape) {
            case MaskShapeX::Rect: {
                double dx = std::abs(u) - fw;
                double dy = std::abs(v) - fh;
                double dist = std::max(dx, dy);
                a = fe <= 1e-9 ? (dist <= 0 ? 1 : 0)
                               : clamp01(0.5 - dist / (2 * fe));
                break;
            }
            case MaskShapeX::Ellipse: {
                double q = std::sqrt((fw > 0 ? (u / fw) * (u / fw) : 9) +
                                     (fh > 0 ? (v / fh) * (v / fh) : 9));
                a = fe <= 1e-9 ? (q <= 1 ? 1 : 0)
                               : clamp01((1 + fe - q) / (2 * fe));
                break;
            }
            case MaskShapeX::LinearGradient: {
                double t = u * std::cos(rad) + v * std::sin(rad) + 0.5;
                a = clamp01(t);
                break;
            }
            case MaskShapeX::RadialGradient: {
                double q = std::sqrt(u * u + v * v) * 2;
                a = clamp01(1 - q);
                break;
            }
            }
            auto byte = toByte(a);
            out.set(x, y, {byte, byte, byte, 255});
        }
    return out;
}
Frame applyMaskAlpha(const Frame& src, const Frame& mask) {
    if (!src.valid() || !mask.valid()) return src;
    Frame out = src;
    for (int y = 0; y < src.height(); ++y)
        for (int x = 0; x < src.width(); ++x) {
            double u = (x + 0.5) / src.width();
            double v = (y + 0.5) / src.height();
            double m = mask.sampleUv(u, v).luminance();
            Pixel p = out.at(x, y).value_or(Pixel{});
            p.a = toByte(m * (p.a / 255.0));
            out.set(x, y, p);
        }
    return out;
}

// ---- grading ----------------------------------------------------------------
bool LiftGammaGain::isIdentity() const {
    for (int i = 0; i < 3; ++i)
        if (std::abs(lift[i]) > 1e-9 || std::abs(gamma[i] - 1) > 1e-9 ||
            std::abs(gain[i] - 1) > 1e-9)
            return false;
    return true;
}
Frame applyLiftGammaGain(const Frame& src, const LiftGammaGain& g) {
    if (!src.valid() || g.isIdentity()) return src;
    Frame out = src;
    for (auto& p : out.pixels()) {
        std::array<double, 3> c{p.r / 255.0, p.g / 255.0, p.b / 255.0};
        for (int i = 0; i < 3; ++i) {
            double lift = std::clamp(g.lift[i], -0.5, 0.5);
            double gamma = std::clamp(g.gamma[i], 0.2, 3.0);
            double gain = std::clamp(g.gain[i], 0.0, 3.0);
            double v = c[i] * gain + lift * (1 - c[i]);
            v = std::pow(clamp01(v), 1.0 / gamma);
            c[i] = v;
        }
        p.r = toByte(c[0]); p.g = toByte(c[1]); p.b = toByte(c[2]);
    }
    return out;
}
Frame applyHslQualifier(const Frame& src, const HslQualifier& q) {
    if (!src.valid()) return src;
    Frame out = src;
    for (auto& p : out.pixels()) {
        double h, s, l;
        rgbToHsl(toRgb(p), h, s, l);
        double hueDist = hueDistance(h, q.hueCenterDeg);
        double wHue = smoothBand(hueDist, 0, q.hueWidthDeg / 2,
                                 std::max(q.hueSoftDeg, 1e-6));
        double wSat = smoothBand(s, q.satMin, q.satMax, q.softness);
        double wLum = smoothBand(l, q.lumMin, q.lumMax, q.softness);
        double w = wHue * wSat * wLum;
        if (w <= 1e-9) continue;
        Rgb corrected = hslToRgb(h + q.hueShiftDeg * w,
                                 clamp01(s * (1 + (q.satScale - 1) * w)),
                                 clamp01(l * (1 + (q.lumScale - 1) * w)));
        p.r = toByte(corrected.r);
        p.g = toByte(corrected.g);
        p.b = toByte(corrected.b);
    }
    return out;
}
void ToneCurve::rebuild() {
    for (int i = 0; i < 256; ++i)
        lut_[static_cast<std::size_t>(i)] = toByte(eval(i / 255.0));
}
double ToneCurve::eval(double x) const {
    x = clamp01(x);
    if (x <= pts_.front().first) return pts_.front().second;
    for (std::size_t i = 0; i + 1 < pts_.size(); ++i) {
        if (x <= pts_[i + 1].first) {
            double span = pts_[i + 1].first - pts_[i].first;
            double f = span < 1e-9 ? 0 : (x - pts_[i].first) / span;
            // Smoothstep interpolation keeps the curve C1-ish at points.
            f = f * f * (3 - 2 * f);
            return pts_[i].second + (pts_[i + 1].second - pts_[i].second) * f;
        }
    }
    return pts_.back().second;
}
bool ToneCurve::setPoints(std::vector<std::pair<double, double>> pts) {
    if (pts.size() < 2) return false;
    std::sort(pts.begin(), pts.end());
    for (auto& p : pts) {
        p.first = clamp01(p.first);
        p.second = clamp01(p.second);
    }
    pts_ = std::move(pts);
    rebuild();
    return true;
}
ToneCurve ToneCurve::identity() {
    ToneCurve c;
    c.setPoints({{0, 0}, {1, 1}});
    return c;
}
ToneCurve ToneCurve::sCurve(double strength) {
    double s = clamp01(strength) * 0.25;
    ToneCurve c;
    c.setPoints({{0, 0}, {0.25, 0.25 - s}, {0.5, 0.5}, {0.75, 0.75 + s}, {1, 1}});
    return c;
}
ToneCurve ToneCurve::filmic() {
    ToneCurve c;
    c.setPoints({{0, 0}, {0.2, 0.16}, {0.5, 0.46}, {0.8, 0.72}, {1, 0.92}});
    return c;
}
Frame applyToneCurve(const Frame& src, const ToneCurve& curve) {
    if (!src.valid()) return src;
    Frame out = src;
    const auto& lut = curve.lut();
    for (auto& p : out.pixels()) {
        p.r = lut[p.r]; p.g = lut[p.g]; p.b = lut[p.b];
    }
    return out;
}
Frame applyQuickGrade(const Frame& src, double saturation, double temperature,
                      double tint) {
    if (!src.valid()) return src;
    Frame out = src;
    double sat = std::clamp(saturation, 0.0, 3.0);
    double temp = std::clamp(temperature, -1.0, 1.0);
    double tnt = std::clamp(tint, -1.0, 1.0);
    for (auto& p : out.pixels()) {
        Rgb c = toRgb(p);
        double l = luma(c);
        c.r = l + (c.r - l) * sat;
        c.g = l + (c.g - l) * sat;
        c.b = l + (c.b - l) * sat;
        c.r += temp * 0.08;
        c.b -= temp * 0.08;
        c.g += tnt * 0.05;
        p.r = toByte(c.r); p.g = toByte(c.g); p.b = toByte(c.b);
    }
    return out;
}

// ---- colour spaces & HDR ----------------------------------------------------
std::string toString(ColorSpace cs) {
    switch (cs) {
    case ColorSpace::Srgb: return "srgb";
    case ColorSpace::Rec709: return "rec709";
    case ColorSpace::Rec2020: return "rec2020";
    case ColorSpace::LinearSrgb: return "linear-srgb";
    }
    return "srgb";
}
namespace {
double srgbToLinear(double v) {
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}
double linearToSrgb(double v) {
    v = std::max(v, 0.0);
    return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
}
double gammaToLinear(double v, double g) { return std::pow(std::max(v, 0.0), g); }
double linearToGamma(double v, double g) {
    return std::pow(std::max(v, 0.0), 1.0 / g);
}
Rgb toLinearRgb(Rgb c, ColorSpace cs) {
    switch (cs) {
    case ColorSpace::Srgb:
        return {srgbToLinear(c.r), srgbToLinear(c.g), srgbToLinear(c.b)};
    case ColorSpace::Rec709:
        return {gammaToLinear(c.r, 2.2), gammaToLinear(c.g, 2.2),
                gammaToLinear(c.b, 2.2)};
    case ColorSpace::Rec2020:
        return {gammaToLinear(c.r, 2.4), gammaToLinear(c.g, 2.4),
                gammaToLinear(c.b, 2.4)};
    case ColorSpace::LinearSrgb: return c;
    }
    return c;
}
Rgb fromLinearRgb(Rgb c, ColorSpace cs) {
    switch (cs) {
    case ColorSpace::Srgb:
        return {linearToSrgb(c.r), linearToSrgb(c.g), linearToSrgb(c.b)};
    case ColorSpace::Rec709:
        return {linearToGamma(c.r, 2.2), linearToGamma(c.g, 2.2),
                linearToGamma(c.b, 2.2)};
    case ColorSpace::Rec2020:
        return {linearToGamma(c.r, 2.4), linearToGamma(c.g, 2.4),
                linearToGamma(c.b, 2.4)};
    case ColorSpace::LinearSrgb: return c;
    }
    return c;
}
bool is2020(ColorSpace cs) { return cs == ColorSpace::Rec2020; }
} // namespace
Pixel convertColorSpace(Pixel p, ColorSpace from, ColorSpace to) {
    if (from == to) return p;
    Rgb lin = toLinearRgb(toRgb(p), from);
    // Primaries conversion between Rec.2020 and sRGB/709 gamuts (linear).
    if (is2020(from) && !is2020(to)) {
        Rgb o{1.6605 * lin.r - 0.5876 * lin.g - 0.0728 * lin.b,
              -0.1246 * lin.r + 1.1329 * lin.g - 0.0083 * lin.b,
              -0.0182 * lin.r - 0.1006 * lin.g + 1.1187 * lin.b};
        lin = o;
    } else if (!is2020(from) && is2020(to)) {
        Rgb o{0.6274 * lin.r + 0.3293 * lin.g + 0.0433 * lin.b,
              0.0691 * lin.r + 0.9195 * lin.g + 0.0114 * lin.b,
              0.0164 * lin.r + 0.0880 * lin.g + 0.8956 * lin.b};
        lin = o;
    }
    Rgb out = fromLinearRgb(lin, to);
    return {toByte(out.r), toByte(out.g), toByte(out.b), p.a};
}
double pqEncode(double linear) {
    constexpr double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128;
    constexpr double c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32,
                     c3 = 2392.0 / 4096 * 32;
    double y = std::pow(clamp01(linear), m1);
    return std::pow((c1 + c2 * y) / (1 + c3 * y), m2);
}
double pqDecode(double signal) {
    constexpr double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128;
    constexpr double c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32,
                     c3 = 2392.0 / 4096 * 32;
    double s = std::pow(clamp01(signal), 1.0 / m2);
    double num = std::max(s - c1, 0.0);
    double den = c2 - c3 * s;
    if (den <= 1e-12) return 1;
    return std::pow(num / den, 1.0 / m1);
}
double hlgEncode(double linear) {
    constexpr double a = 0.17883277, b = 0.28466892, c = 0.55991073;
    double e = std::max(linear, 0.0);
    return e <= 1.0 / 12 ? std::sqrt(3 * e) : a * std::log(12 * e - b) + c;
}
double hlgDecode(double signal) {
    constexpr double a = 0.17883277, b = 0.28466892, c = 0.55991073;
    double s = std::max(signal, 0.0);
    return s <= 0.5 ? s * s / 3 : (std::exp((s - c) / a) + b) / 12;
}
double tonemapReinhard(double x, double white) {
    x = std::max(x, 0.0);
    double w = std::max(white, 1e-6);
    return clamp01(x * (1 + x / (w * w)) / (1 + x));
}
double tonemapAces(double x) {
    x = std::max(x, 0.0);
    return clamp01(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14));
}
Frame tonemapFrame(const Frame& src, double exposure, bool useAces) {
    if (!src.valid()) return src;
    Frame out = src;
    double ex = std::clamp(exposure, 0.01, 16.0);
    for (auto& p : out.pixels()) {
        Rgb c = toRgb(p);
        auto map = [&](double v) {
            double lin = srgbToLinear(v) * ex;
            return linearToSrgb(useAces ? tonemapAces(lin)
                                        : tonemapReinhard(lin));
        };
        p.r = toByte(map(c.r)); p.g = toByte(map(c.g)); p.b = toByte(map(c.b));
    }
    return out;
}

// ---- scopes -----------------------------------------------------------------
Histogram histogramOf(const Frame& f) {
    Histogram h;
    if (!f.valid()) return h;
    for (const auto& p : f.pixels()) {
        ++h.r[p.r]; ++h.g[p.g]; ++h.b[p.b];
        auto l = static_cast<std::uint8_t>(std::lround(p.luminance() * 255));
        ++h.luma[l];
    }
    for (int i = 0; i < 256; ++i)
        h.peak = std::max({h.peak, h.r[i], h.g[i], h.b[i], h.luma[i]});
    return h;
}
ScopeStats scopeStats(const Frame& f) {
    ScopeStats s;
    if (!f.valid() || f.pixelCount() == 0) return s;
    double sr = 0, sg = 0, sb = 0, sl = 0, ssat = 0;
    std::size_t black = 0, white = 0, illegal = 0;
    for (const auto& p : f.pixels()) {
        Rgb c = toRgb(p);
        sr += c.r; sg += c.g; sb += c.b;
        double l = p.luminance();
        sl += l;
        ssat += satOf(c);
        if (l * 255 <= 2) ++black;
        if (l * 255 >= 253) ++white;
        if (p.r < 16 || p.r > 235 || p.g < 16 || p.g > 235 || p.b < 16 ||
            p.b > 235)
            ++illegal;
    }
    double n = double(f.pixelCount());
    s.meanR = sr / n; s.meanG = sg / n; s.meanB = sb / n;
    s.meanLuma = sl / n;
    s.saturationMean = ssat / n;
    s.clipBlackShare = black / n;
    s.clipWhiteShare = white / n;
    s.illegalShare = illegal / n;
    s.broadcastLegal = s.illegalShare <= 0.01;
    s.averageColor = {toByte(s.meanR), toByte(s.meanG), toByte(s.meanB), 255};
    return s;
}
std::vector<std::vector<double>> waveform(const Frame& f, int columns, int rows) {
    columns = std::max(columns, 1);
    rows = std::max(rows, 1);
    std::vector<std::vector<double>> grid(
        static_cast<std::size_t>(rows),
        std::vector<double>(static_cast<std::size_t>(columns), 0));
    if (!f.valid()) return grid;
    double peak = 0;
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            double l = f.at(x, y)->luminance();
            int col = std::min(columns - 1, x * columns / f.width());
            int row = std::min(rows - 1,
                               static_cast<int>((1 - l) * rows));
            double v = ++grid[static_cast<std::size_t>(row)]
                             [static_cast<std::size_t>(col)];
            peak = std::max(peak, v);
        }
    if (peak > 0)
        for (auto& row : grid)
            for (auto& v : row) v /= peak;
    return grid;
}
std::vector<std::vector<double>> vectorscope(const Frame& f, int size) {
    size = std::max(size, 2);
    std::vector<std::vector<double>> grid(
        static_cast<std::size_t>(size),
        std::vector<double>(static_cast<std::size_t>(size), 0));
    if (!f.valid()) return grid;
    double peak = 0;
    for (const auto& p : f.pixels()) {
        Rgb c = toRgb(p);
        double cb = 0.5 - 0.168736 * c.r - 0.331264 * c.g + 0.5 * c.b;
        double cr = 0.5 + 0.5 * c.r - 0.418688 * c.g - 0.081312 * c.b;
        int col = std::clamp(static_cast<int>(cb * size), 0, size - 1);
        int row = std::clamp(static_cast<int>((1 - cr) * size), 0, size - 1);
        double v = ++grid[static_cast<std::size_t>(row)]
                         [static_cast<std::size_t>(col)];
        peak = std::max(peak, v);
    }
    if (peak > 0)
        for (auto& row : grid)
            for (auto& v : row) v /= peak;
    return grid;
}
double frameDifference(const Frame& a, const Frame& b) {
    if (!a.valid() || !b.valid()) return 1;
    int w = std::min(a.width(), b.width());
    int h = std::min(a.height(), b.height());
    if (w <= 0 || h <= 0) return 1;
    double sum = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            Pixel pa = a.at(x, y).value_or(Pixel{});
            Pixel pb = b.at(x, y).value_or(Pixel{});
            sum += (std::abs(int(pa.r) - pb.r) + std::abs(int(pa.g) - pb.g) +
                    std::abs(int(pa.b) - pb.b)) /
                   (3.0 * 255.0);
        }
    return sum / (double(w) * h);
}
bool isFreezeFrame(const Frame& a, const Frame& b, double epsilon) {
    return frameDifference(a, b) <= epsilon;
}
bool isSceneCut(const Frame& a, const Frame& b, double threshold) {
    return frameDifference(a, b) >= threshold;
}
Frame drawSafeAreas(const Frame& src, double actionSafe, double titleSafe) {
    if (!src.valid()) return src;
    Frame out = src;
    auto rect = [&](double inset, Pixel color) {
        int x0 = static_cast<int>(inset * src.width());
        int y0 = static_cast<int>(inset * src.height());
        int x1 = src.width() - 1 - x0;
        int y1 = src.height() - 1 - y0;
        for (int x = x0; x <= x1; ++x) { out.set(x, y0, color); out.set(x, y1, color); }
        for (int y = y0; y <= y1; ++y) { out.set(x0, y, color); out.set(x1, y, color); }
    };
    rect(std::clamp(actionSafe, 0.0, 0.4), {34, 211, 238, 255});
    rect(std::clamp(titleSafe, 0.0, 0.4), {99, 102, 241, 255});
    // Centre cross.
    int cx = src.width() / 2, cy = src.height() / 2;
    for (int d = -4; d <= 4; ++d) {
        out.set(cx + d, cy, {255, 255, 255, 255});
        out.set(cx, cy + d, {255, 255, 255, 255});
    }
    return out;
}
Frame drawGrid(const Frame& src, int cols, int rows) {
    if (!src.valid() || cols <= 0 || rows <= 0) return src;
    Frame out = src;
    Pixel color{99, 102, 241, 255};
    for (int i = 1; i < cols; ++i) {
        int x = i * src.width() / cols;
        for (int y = 0; y < src.height(); ++y) out.set(x, y, color);
    }
    for (int i = 1; i < rows; ++i) {
        int y = i * src.height() / rows;
        for (int x = 0; x < src.width(); ++x) out.set(x, y, color);
    }
    return out;
}

// ---- compositing ------------------------------------------------------------
Frame composite(int w, int h, const std::vector<CompLayer>& layers,
                Pixel background, CompositeStats* stats) {
    if (w <= 0 || h <= 0) return {};
    Frame canvas(w, h, background);
    std::size_t drawn = 0, skipped = 0;
    for (const auto& layer : layers) {
        if (!layer.visible || !layer.frame.valid() || layer.opacity <= 0) {
            ++skipped;
            continue;
        }
        Frame src = layer.frame;
        if (layer.chromaKey) src = applyChromaKey(src, *layer.chromaKey);
        if (layer.lumaKey) src = applyLumaKey(src, *layer.lumaKey);
        if (layer.mask) src = applyMaskAlpha(src, *layer.mask);
        if (layer.grade) src = applyLiftGammaGain(src, *layer.grade);
        auto inv = layer.transform.inverse();
        if (!inv) { ++skipped; continue; }
        ++drawn;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double u = (x + 0.5) / w;
                double v = (y + 0.5) / h;
                auto [su, sv] = inv->apply(u, v);
                if (su < 0 || su > 1 || sv < 0 || sv > 1) continue;
                Pixel s = src.sampleUv(su, sv);
                if (s.a == 0) continue;
                Pixel d = canvas.at(x, y).value_or(background);
                canvas.set(x, y,
                           blendPixelX(d, s, layer.opacity, layer.blend));
            }
    }
    if (stats) {
        stats->layersDrawn = drawn;
        stats->layersSkipped = skipped;
        stats->meanLuma = scopeStats(canvas).meanLuma;
        stats->checksum = canvas.checksum();
    }
    return canvas;
}

} // namespace lumen::media4
