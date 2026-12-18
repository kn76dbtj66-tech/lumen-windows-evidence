// LUMEN color science — core colorimetry implementation.
#include "lumen/color/color.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace lumen::color {
namespace {
constexpr double kPi = 3.14159265358979323846;
}

Xyz XyY::toXyz() const {
    if (y == 0.0) return {};
    return {x * Y / y, Y, (1.0 - x - y) * Y / y};
}

XyY xyzToXyY(const Xyz& xyz) {
    const double sum = xyz.x + xyz.y + xyz.z;
    if (sum == 0.0) return {};
    return {xyz.x / sum, xyz.y / sum, xyz.y};
}

std::optional<Xy> xyzToXy(const Xyz& xyz) {
    const double sum = xyz.x + xyz.y + xyz.z;
    if (!xyz.isFinite() || sum == 0.0) return std::nullopt;
    return Xy{xyz.x / sum, xyz.y / sum};
}

double srgbEncode(double linear) {
    const double a = std::abs(linear);
    const double e = a <= 0.0031308 ? 12.92 * a : 1.055 * std::pow(a, 1.0 / 2.4) - 0.055;
    return linear < 0 ? -e : e;
}
double srgbDecode(double encoded) {
    const double a = std::abs(encoded);
    const double l = a <= 0.04045 ? a / 12.92 : std::pow((a + 0.055) / 1.055, 2.4);
    return encoded < 0 ? -l : l;
}

LinearRgb Srgb::toLinear() const { return {srgbDecode(r), srgbDecode(g), srgbDecode(b)}; }
Srgb Srgb::fromLinear(const LinearRgb& lin) {
    return {clamp01(srgbEncode(lin.r)), clamp01(srgbEncode(lin.g)), clamp01(srgbEncode(lin.b))};
}
std::array<std::uint8_t, 3> Srgb::to8bit() const {
    auto q = [](double v) {
        return static_cast<std::uint8_t>(std::lround(clamp01(v) * 255.0));
    };
    return {q(r), q(g), q(b)};
}
Srgb Srgb::from8bit(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    return {r / 255.0, g / 255.0, b / 255.0};
}
std::string Srgb::toHex() const {
    const auto v = to8bit();
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X", v[0], v[1], v[2]);
    return buf;
}
std::optional<Srgb> Srgb::fromHex(const std::string& s) {
    std::string t;
    for (char c : s) if (!std::isspace(static_cast<unsigned char>(c))) t += c;
    if (!t.empty() && t[0] == '#') t.erase(t.begin());
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    if (t.size() == 3) {
        int r = hexVal(t[0]), g = hexVal(t[1]), b = hexVal(t[2]);
        if (r < 0 || g < 0 || b < 0) return std::nullopt;
        return from8bit(static_cast<std::uint8_t>(r * 17), static_cast<std::uint8_t>(g * 17),
                        static_cast<std::uint8_t>(b * 17));
    }
    if (t.size() != 6) return std::nullopt;
    int v[6];
    for (int i = 0; i < 6; ++i) { v[i] = hexVal(t[static_cast<size_t>(i)]); if (v[i] < 0) return std::nullopt; }
    return from8bit(static_cast<std::uint8_t>(v[0] * 16 + v[1]),
                    static_cast<std::uint8_t>(v[2] * 16 + v[3]),
                    static_cast<std::uint8_t>(v[4] * 16 + v[5]));
}

// ---------------------------------------------------------------- whites
Xy whiteXy(WhitePoint wp) {
    switch (wp) {
        case WhitePoint::D65: return {0.31271, 0.32902};
        case WhitePoint::D50: return {0.34567, 0.35850};
        case WhitePoint::D55: return {0.33242, 0.34743};
        case WhitePoint::D75: return {0.29902, 0.31485};
        case WhitePoint::A:   return {0.44757, 0.40745};
        case WhitePoint::E:   return {1.0 / 3.0, 1.0 / 3.0};
    }
    return {0.31271, 0.32902};
}
Xyz whiteXyz(WhitePoint wp) {
    const Xy xy = whiteXy(wp);
    return XyY{xy.x, xy.y, 1.0}.toXyz();
}

// ---------------------------------------------------------------- RGB spaces
RgbSpace srgbSpace()       { return {{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}, whiteXy(WhitePoint::D65), "sRGB"}; }
RgbSpace displayP3Space()  { return {{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}, whiteXy(WhitePoint::D65), "Display P3"}; }
RgbSpace rec2020Space()    { return {{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046}, whiteXy(WhitePoint::D65), "Rec.2020"}; }
RgbSpace adobeRgbSpace()   { return {{0.640, 0.330}, {0.210, 0.710}, {0.150, 0.060}, whiteXy(WhitePoint::D65), "Adobe RGB"}; }

Xyz Matrix3::mul(const Xyz& v) const {
    return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
            m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
            m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
}
LinearRgb Matrix3::mul(const LinearRgb& v) const {
    const Xyz r = mul(Xyz{v.r, v.g, v.b});
    return {r.x, r.y, r.z};
}
double Matrix3::determinant() const {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
         - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
         + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}
std::optional<Matrix3> Matrix3::inverse() const {
    const double det = determinant();
    if (std::abs(det) < 1e-15) return std::nullopt;
    Matrix3 inv;
    inv.m[0][0] =  (m[1][1] * m[2][2] - m[1][2] * m[2][1]) / det;
    inv.m[0][1] = -(m[0][1] * m[2][2] - m[0][2] * m[2][1]) / det;
    inv.m[0][2] =  (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / det;
    inv.m[1][0] = -(m[1][0] * m[2][2] - m[1][2] * m[2][0]) / det;
    inv.m[1][1] =  (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / det;
    inv.m[1][2] = -(m[0][0] * m[1][2] - m[0][2] * m[1][0]) / det;
    inv.m[2][0] =  (m[1][0] * m[2][1] - m[1][1] * m[2][0]) / det;
    inv.m[2][1] = -(m[0][0] * m[2][1] - m[0][1] * m[2][0]) / det;
    inv.m[2][2] =  (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / det;
    return inv;
}

Matrix3 rgbToXyzMatrix(const RgbSpace& s) {
    // Columns: primaries at unit luminance, scaled so R+G+B = white (Y=1).
    auto col = [](Xy p) { return XyY{p.x, p.y, 1.0}.toXyz(); };
    const Xyz R = col(s.red), G = col(s.green), B = col(s.blue);
    Matrix3 prim;
    prim.m[0][0] = R.x; prim.m[0][1] = G.x; prim.m[0][2] = B.x;
    prim.m[1][0] = R.y; prim.m[1][1] = G.y; prim.m[1][2] = B.y;
    prim.m[2][0] = R.z; prim.m[2][1] = G.z; prim.m[2][2] = B.z;
    const Xyz W = XyY{s.white.x, s.white.y, 1.0}.toXyz();
    const auto inv = prim.inverse();
    Xyz scale{1, 1, 1};
    if (inv) scale = inv->mul(W);
    Matrix3 out = prim;
    for (int i = 0; i < 3; ++i) {
        out.m[i][0] *= scale.x;
        out.m[i][1] *= scale.y;
        out.m[i][2] *= scale.z;
    }
    return out;
}
Matrix3 xyzToRgbMatrix(const RgbSpace& s) {
    const auto inv = rgbToXyzMatrix(s).inverse();
    return inv.value_or(Matrix3{});
}
Xyz linearRgbToXyz(const LinearRgb& rgb, const RgbSpace& space) {
    return rgbToXyzMatrix(space).mul(Xyz{rgb.r, rgb.g, rgb.b});
}
LinearRgb xyzToLinearRgb(const Xyz& xyz, const RgbSpace& space) {
    const Xyz r = xyzToRgbMatrix(space).mul(xyz);
    return {r.x, r.y, r.z};
}
Xyz srgbToXyz(const Srgb& c) { return linearRgbToXyz(c.toLinear(), srgbSpace()); }
Srgb xyzToSrgb(const Xyz& xyz) { return Srgb::fromLinear(xyzToLinearRgb(xyz, srgbSpace())); }

// ---------------------------------------------------------------- Lab / LCh
namespace {
double labF(double t) {
    constexpr double d = 6.0 / 29.0;
    return t > d * d * d ? std::cbrt(t) : t / (3 * d * d) + 4.0 / 29.0;
}
double labFInv(double f) {
    constexpr double d = 6.0 / 29.0;
    return f > d ? f * f * f : 3 * d * d * (f - 4.0 / 29.0);
}
} // namespace

Lab xyzToLab(const Xyz& xyz, WhitePoint wp) {
    const Xyz w = whiteXyz(wp);
    const double fx = labF(xyz.x / w.x), fy = labF(xyz.y / w.y), fz = labF(xyz.z / w.z);
    return {116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)};
}
Xyz labToXyz(const Lab& lab, WhitePoint wp) {
    const Xyz w = whiteXyz(wp);
    const double fy = (lab.l + 16.0) / 116.0;
    const double fx = fy + lab.a / 500.0;
    const double fz = fy - lab.b / 200.0;
    return {w.x * labFInv(fx), w.y * labFInv(fy), w.z * labFInv(fz)};
}
Lch labToLch(const Lab& lab) {
    double h = std::atan2(lab.b, lab.a) * 180.0 / kPi;
    if (h < 0) h += 360.0;
    return {lab.l, std::hypot(lab.a, lab.b), h};
}
Lab lchToLab(const Lch& lch) {
    const double h = lch.hDeg * kPi / 180.0;
    return {lch.l, lch.c * std::cos(h), lch.c * std::sin(h)};
}
Lab srgbToLab(const Srgb& c) { return xyzToLab(srgbToXyz(c)); }
Srgb labToSrgb(const Lab& lab) { return xyzToSrgb(labToXyz(lab)); }

double deltaE76(const Lab& a, const Lab& b) {
    return std::sqrt((a.l - b.l) * (a.l - b.l) + (a.a - b.a) * (a.a - b.a) +
                     (a.b - b.b) * (a.b - b.b));
}
double deltaE94(const Lab& a, const Lab& b, bool graphicArts) {
    const double dL = a.l - b.l;
    const double c1 = std::hypot(a.a, a.b), c2 = std::hypot(b.a, b.b);
    const double dC = c1 - c2;
    const double dA = a.a - b.a, dB = a.b - b.b;
    const double dH2 = std::max(0.0, dA * dA + dB * dB - dC * dC);
    const double kL = graphicArts ? 1.0 : 2.0;
    const double k1 = graphicArts ? 0.045 : 0.048;
    const double k2 = graphicArts ? 0.015 : 0.014;
    const double sL = 1.0, sC = 1.0 + k1 * c1, sH = 1.0 + k2 * c1;
    const double tL = dL / (kL * sL), tC = dC / sC, tH = std::sqrt(dH2) / sH;
    return std::sqrt(tL * tL + tC * tC + tH * tH);
}
double deltaE2000(const Lab& p, const Lab& q) {
    const double c1 = std::hypot(p.a, p.b), c2 = std::hypot(q.a, q.b);
    const double cBar = (c1 + c2) / 2.0;
    const double cBar7 = std::pow(cBar, 7);
    const double g = 0.5 * (1.0 - std::sqrt(cBar7 / (cBar7 + std::pow(25.0, 7))));
    const double a1 = p.a * (1.0 + g), a2 = q.a * (1.0 + g);
    const double c1p = std::hypot(a1, p.b), c2p = std::hypot(a2, q.b);
    auto hue = [](double a, double b) {
        if (a == 0.0 && b == 0.0) return 0.0;
        double h = std::atan2(b, a) * 180.0 / kPi;
        return h < 0 ? h + 360.0 : h;
    };
    const double h1 = hue(a1, p.b), h2 = hue(a2, q.b);
    const double dL = q.l - p.l;
    const double dC = c2p - c1p;
    double dh = 0.0;
    if (c1p * c2p != 0.0) {
        dh = h2 - h1;
        if (dh > 180.0) dh -= 360.0;
        if (dh < -180.0) dh += 360.0;
    }
    const double dH = 2.0 * std::sqrt(c1p * c2p) * std::sin(dh * kPi / 360.0);
    const double lBar = (p.l + q.l) / 2.0;
    const double cBarP = (c1p + c2p) / 2.0;
    double hBar;
    if (c1p * c2p == 0.0) hBar = h1 + h2;
    else if (std::abs(h1 - h2) <= 180.0) hBar = (h1 + h2) / 2.0;
    else hBar = (h1 + h2 + (h1 + h2 < 360.0 ? 360.0 : -360.0)) / 2.0;
    const double t = 1.0 - 0.17 * std::cos((hBar - 30.0) * kPi / 180.0)
                   + 0.24 * std::cos(2.0 * hBar * kPi / 180.0)
                   + 0.32 * std::cos((3.0 * hBar + 6.0) * kPi / 180.0)
                   - 0.20 * std::cos((4.0 * hBar - 63.0) * kPi / 180.0);
    const double dTheta = 30.0 * std::exp(-std::pow((hBar - 275.0) / 25.0, 2));
    const double cBarP7 = std::pow(cBarP, 7);
    const double rC = 2.0 * std::sqrt(cBarP7 / (cBarP7 + std::pow(25.0, 7)));
    const double sL = 1.0 + 0.015 * (lBar - 50.0) * (lBar - 50.0) /
                            std::sqrt(20.0 + (lBar - 50.0) * (lBar - 50.0));
    const double sC = 1.0 + 0.045 * cBarP;
    const double sH = 1.0 + 0.015 * cBarP * t;
    const double rT = -std::sin(2.0 * dTheta * kPi / 180.0) * rC;
    const double tL = dL / sL, tC = dC / sC, tH = dH / sH;
    return std::sqrt(std::max(0.0, tL * tL + tC * tC + tH * tH + rT * tC * tH));
}
double deltaE2000Srgb(const Srgb& a, const Srgb& b) {
    return deltaE2000(srgbToLab(a), srgbToLab(b));
}

// ---------------------------------------------------------------- adaptation
Xyz adaptBradfordXy(const Xyz& xyz, Xy fromWhite, Xy toWhite) {
    static const Matrix3 kBradford{{{0.8951, 0.2664, -0.1614},
                                    {-0.7502, 1.7135, 0.0367},
                                    {0.0389, -0.0685, 1.0296}}};
    const Xyz src = XyY{fromWhite.x, fromWhite.y, 1.0}.toXyz();
    const Xyz dst = XyY{toWhite.x, toWhite.y, 1.0}.toXyz();
    const Xyz cs = kBradford.mul(src), cd = kBradford.mul(dst);
    if (cs.x == 0 || cs.y == 0 || cs.z == 0) return xyz;
    Xyz cone = kBradford.mul(xyz);
    cone = {cone.x * cd.x / cs.x, cone.y * cd.y / cs.y, cone.z * cd.z / cs.z};
    const auto inv = kBradford.inverse();
    return inv ? inv->mul(cone) : xyz;
}
Xyz adaptBradford(const Xyz& xyz, WhitePoint from, WhitePoint to) {
    if (from == to) return xyz;
    return adaptBradfordXy(xyz, whiteXy(from), whiteXy(to));
}

// ---------------------------------------------------------------- HSV/HSL
double normalizeHueDeg(double h) {
    h = std::fmod(h, 360.0);
    return h < 0 ? h + 360.0 : h;
}
double hueDistanceDeg(double a, double b) {
    double d = std::abs(normalizeHueDeg(a) - normalizeHueDeg(b));
    return d > 180.0 ? 360.0 - d : d;
}
namespace {
Srgb hueWheel(double hDeg, double c, double m) {
    const double h = normalizeHueDeg(hDeg) / 60.0;
    const double x = c * (1.0 - std::abs(std::fmod(h, 2.0) - 1.0));
    double r = 0, g = 0, b = 0;
    if (h < 1) { r = c; g = x; }
    else if (h < 2) { r = x; g = c; }
    else if (h < 3) { g = c; b = x; }
    else if (h < 4) { g = x; b = c; }
    else if (h < 5) { r = x; b = c; }
    else { r = c; b = x; }
    return {clamp01(r + m), clamp01(g + m), clamp01(b + m)};
}
} // namespace
Hsv srgbToHsv(const Srgb& c) {
    const double mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b});
    const double d = mx - mn;
    double h = 0;
    if (d > 0) {
        if (mx == c.r) h = 60.0 * std::fmod((c.g - c.b) / d, 6.0);
        else if (mx == c.g) h = 60.0 * ((c.b - c.r) / d + 2.0);
        else h = 60.0 * ((c.r - c.g) / d + 4.0);
    }
    return {normalizeHueDeg(h), mx == 0 ? 0.0 : d / mx, mx};
}
Srgb hsvToSrgb(const Hsv& hsv) {
    const double c = clamp01(hsv.v) * clamp01(hsv.s);
    return hueWheel(hsv.hDeg, c, clamp01(hsv.v) - c);
}
Hsl srgbToHsl(const Srgb& c) {
    const double mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b});
    const double d = mx - mn, l = (mx + mn) / 2.0;
    double h = 0;
    if (d > 0) {
        if (mx == c.r) h = 60.0 * std::fmod((c.g - c.b) / d, 6.0);
        else if (mx == c.g) h = 60.0 * ((c.b - c.r) / d + 2.0);
        else h = 60.0 * ((c.r - c.g) / d + 4.0);
    }
    const double s = d == 0 ? 0.0 : d / (1.0 - std::abs(2.0 * l - 1.0));
    return {normalizeHueDeg(h), clamp01(s), l};
}
Srgb hslToSrgb(const Hsl& hsl) {
    const double l = clamp01(hsl.l);
    const double c = (1.0 - std::abs(2.0 * l - 1.0)) * clamp01(hsl.s);
    return hueWheel(hsl.hDeg, c, l - c / 2.0);
}

// ---------------------------------------------------------------- luminance
double relativeLuminance(const Srgb& c) {
    const LinearRgb lin = c.toLinear();
    return 0.2126 * lin.r + 0.7152 * lin.g + 0.0722 * lin.b;
}
double contrastRatio(const Srgb& a, const Srgb& b) {
    const double la = relativeLuminance(a), lb = relativeLuminance(b);
    const double hi = std::max(la, lb), lo = std::min(la, lb);
    return (hi + 0.05) / (lo + 0.05);
}
std::optional<Uv1960> xyToUv1960(Xy xy) {
    const double den = -2.0 * xy.x + 12.0 * xy.y + 3.0;
    if (den == 0.0) return std::nullopt;
    return Uv1960{4.0 * xy.x / den, 6.0 * xy.y / den};
}
std::optional<Xy> uv1960ToXy(Uv1960 uv) {
    const double den = 2.0 * uv.u - 8.0 * uv.v + 4.0;
    if (den == 0.0) return std::nullopt;
    return Xy{3.0 * uv.u / den, 2.0 * uv.v / den};
}
std::optional<Uv1976> xyToUv1976(Xy xy) {
    const double den = -2.0 * xy.x + 12.0 * xy.y + 3.0;
    if (den == 0.0) return std::nullopt;
    return Uv1976{4.0 * xy.x / den, 9.0 * xy.y / den};
}

} // namespace lumen::color
