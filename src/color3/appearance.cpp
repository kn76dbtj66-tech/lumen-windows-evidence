#include "lumen/color3/appearance.hpp"

#include "lumen/color2/palette_gen.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::color3 {
namespace {
double sane(double v, double fb = 0) { return std::isfinite(v) ? v : fb; }
struct KrKb { double kr, kb; };
KrKb krKb(LumaStandard s) {
    switch (s) {
        case LumaStandard::Bt601: return {0.299, 0.114};
        case LumaStandard::Bt709: return {0.2126, 0.0722};
        case LumaStandard::Bt2020: return {0.2627, 0.0593};
    }
    return {0.2126, 0.0722};
}
} // namespace

// ------------------------------------------------------------------- Luv
namespace {
struct UnVn { double un, vn; };
UnVn whiteUnVn(WhitePoint wp) {
    const Xyz w = color::whiteXyz(wp);
    const double d = w.x + 15 * w.y + 3 * w.z;
    return {4 * w.x / d, 9 * w.y / d};
}
} // namespace
Luv xyzToLuv(const Xyz& xyz, WhitePoint wp) {
    const Xyz w = color::whiteXyz(wp);
    const double yr = w.y > 0 ? xyz.y / w.y : 0;
    const double l = yr > 0.008856 ? 116 * std::cbrt(std::max(0.0, yr)) - 16
                                   : 903.3 * std::max(0.0, yr);
    const double d = xyz.x + 15 * xyz.y + 3 * xyz.z;
    if (d <= 0 || l <= 0) return {std::max(0.0, l), 0, 0};
    const UnVn ref = whiteUnVn(wp);
    const double up = 4 * xyz.x / d, vp = 9 * xyz.y / d;
    return {l, 13 * l * (up - ref.un), 13 * l * (vp - ref.vn)};
}
Xyz luvToXyz(const Luv& luv, WhitePoint wp) {
    if (luv.l <= 0) return {};
    const Xyz w = color::whiteXyz(wp);
    const UnVn ref = whiteUnVn(wp);
    const double up = luv.u / (13 * luv.l) + ref.un;
    const double vp = luv.v / (13 * luv.l) + ref.vn;
    const double y = luv.l > 8 ? w.y * std::pow((luv.l + 16) / 116.0, 3)
                               : w.y * luv.l / 903.3;
    if (std::abs(vp) < 1e-12) return {0, y, 0};
    const double x = y * 9 * up / (4 * vp);
    const double z = y * (12 - 3 * up - 20 * vp) / (4 * vp);
    return {x, y, z};
}
LchUv luvToLchUv(const Luv& luv) {
    const double c = std::hypot(luv.u, luv.v);
    const double h = c < 1e-12 ? 0 : color::normalizeHueDeg(
        std::atan2(luv.v, luv.u) * 180.0 / 3.141592653589793);
    return {luv.l, c, h};
}
Luv lchUvToLuv(const LchUv& lch) {
    const double h = sane(lch.hDeg) * 3.141592653589793 / 180.0;
    return {lch.l, lch.c * std::cos(h), lch.c * std::sin(h)};
}
double deltaEuv(const Luv& a, const Luv& b) {
    return std::sqrt((a.l - b.l) * (a.l - b.l) + (a.u - b.u) * (a.u - b.u)
                     + (a.v - b.v) * (a.v - b.v));
}

// ------------------------------------------------------------------- HWB
Hwb srgbToHwb(const Srgb& c) {
    const Srgb s = c.clamped();
    const double mx = std::max({s.r, s.g, s.b});
    const double mn = std::min({s.r, s.g, s.b});
    return {color::srgbToHsv(s).hDeg, mn, 1.0 - mx};
}
Srgb hwbToSrgb(const Hwb& hwb) {
    const double w = color::clamp01(sane(hwb.w));
    const double b = color::clamp01(sane(hwb.b));
    if (w + b >= 1.0) {
        const double gray = w / (w + b);
        return {gray, gray, gray};
    }
    Srgb pure = color::hsvToSrgb({hwb.hDeg, 1.0, 1.0});
    const double f = 1.0 - w - b;
    return {pure.r * f + w, pure.g * f + w, pure.b * f + w};
}

// ----------------------------------------------------------------- YCbCr
YCbCr srgbToYCbCr(const Srgb& c, LumaStandard std) {
    const Srgb s = c.clamped();
    const auto [kr, kb] = krKb(std);
    const double kg = 1 - kr - kb;
    const double y = kr * s.r + kg * s.g + kb * s.b;
    return {y, 0.5 * (s.b - y) / (1 - kb), 0.5 * (s.r - y) / (1 - kr)};
}
Srgb yCbCrToSrgb(const YCbCr& v, LumaStandard std) {
    const auto [kr, kb] = krKb(std);
    const double kg = 1 - kr - kb;
    const double r = v.y + 2 * (1 - kr) * v.cr;
    const double b = v.y + 2 * (1 - kb) * v.cb;
    const double g = kg > 0 ? (v.y - kr * r - kb * b) / kg : v.y;
    return Srgb{r, g, b}.clamped();
}
YCbCr8 srgbToYCbCr8Limited(const Srgb& c, LumaStandard std) {
    const YCbCr v = srgbToYCbCr(c, std);
    auto q = [](double x, double lo, double hi) {
        return static_cast<int>(std::lround(color::clampd(x, lo, hi)));
    };
    return {q(16 + 219 * v.y, 16, 235), q(128 + 224 * v.cb, 16, 240),
            q(128 + 224 * v.cr, 16, 240)};
}
Srgb yCbCr8LimitedToSrgb(const YCbCr8& v, LumaStandard std) {
    return yCbCrToSrgb({(v.y - 16) / 219.0, (v.cb - 128) / 224.0,
                        (v.cr - 128) / 224.0}, std);
}

// ------------------------------------------------------------ PQ / HLG
double pqEncode(double linear01) {
    const double L = color::clamp01(sane(linear01));
    constexpr double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0;
    constexpr double c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0;
    constexpr double c3 = 2392.0 / 4096.0 * 32.0;
    const double lm = std::pow(L, m1);
    return std::pow((c1 + c2 * lm) / (1 + c3 * lm), m2);
}
double pqDecode(double pq01) {
    const double e = color::clamp01(sane(pq01));
    constexpr double m1 = 2610.0 / 16384.0, m2 = 2523.0 / 4096.0 * 128.0;
    constexpr double c1 = 3424.0 / 4096.0, c2 = 2413.0 / 4096.0 * 32.0;
    constexpr double c3 = 2392.0 / 4096.0 * 32.0;
    const double em = std::pow(e, 1.0 / m2);
    const double num = std::max(0.0, em - c1);
    const double den = c2 - c3 * em;
    if (den <= 0) return 1.0;
    return std::pow(num / den, 1.0 / m1);
}
double hlgEncode(double linear01) {
    const double L = std::max(0.0, sane(linear01));
    constexpr double a = 0.17883277, b = 1.0 - 4 * a;
    const double c = 0.5 - a * std::log(4 * a);  // MSVC: std::log not constexpr
    return L <= 1.0 / 12.0 ? std::sqrt(3 * L) : a * std::log(12 * L - b) + c;
}
double hlgDecode(double hlg01) {
    const double e = std::max(0.0, sane(hlg01));
    constexpr double a = 0.17883277, b = 1.0 - 4 * a;
    const double c = 0.5 - a * std::log(4 * a);  // MSVC: std::log not constexpr
    return e <= 0.5 ? e * e / 3.0 : (std::exp((e - c) / a) + b) / 12.0;
}
ICtCp linearRec2020ToICtCp(const LinearRgb& lin) {
    // BT.2100: linear Rec2020 -> LMS (PQ-encoded), then ICtCp matrix.
    const double l = 0.3592 * lin.r + 0.6976 * lin.g - 0.0358 * lin.b;
    const double m = -0.1922 * lin.r + 1.1004 * lin.g + 0.0755 * lin.b;
    const double s = 0.0070 * lin.r + 0.0749 * lin.g + 0.8434 * lin.b;
    const double lp = pqEncode(std::max(0.0, l));
    const double mp = pqEncode(std::max(0.0, m));
    const double sp = pqEncode(std::max(0.0, s));
    return {0.5 * lp + 0.5 * mp,
            (6610.0 * lp - 13613.0 * mp + 7003.0 * sp) / 4096.0,
            (17933.0 * lp - 17390.0 * mp - 543.0 * sp) / 4096.0};
}
namespace {
// Exact 3x3 inverse (adjugate), so the ICtCp round trip does not depend on
// memorized inverse constants.
struct Mat3 { double m[3][3]; };
Mat3 invert(const Mat3& a) {
    const double det =
        a.m[0][0] * (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1])
        - a.m[0][1] * (a.m[1][0] * a.m[2][2] - a.m[1][2] * a.m[2][0])
        + a.m[0][2] * (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]);
    Mat3 inv{};
    if (std::abs(det) < 1e-18) return inv;
    inv.m[0][0] = (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]) / det;
    inv.m[0][1] = (a.m[0][2] * a.m[2][1] - a.m[0][1] * a.m[2][2]) / det;
    inv.m[0][2] = (a.m[0][1] * a.m[1][2] - a.m[0][2] * a.m[1][1]) / det;
    inv.m[1][0] = (a.m[1][2] * a.m[2][0] - a.m[1][0] * a.m[2][2]) / det;
    inv.m[1][1] = (a.m[0][0] * a.m[2][2] - a.m[0][2] * a.m[2][0]) / det;
    inv.m[1][2] = (a.m[0][2] * a.m[1][0] - a.m[0][0] * a.m[1][2]) / det;
    inv.m[2][0] = (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]) / det;
    inv.m[2][1] = (a.m[0][1] * a.m[2][0] - a.m[0][0] * a.m[2][1]) / det;
    inv.m[2][2] = (a.m[0][0] * a.m[1][1] - a.m[0][1] * a.m[1][0]) / det;
    return inv;
}
} // namespace
LinearRgb iCtCpToLinearRec2020(const ICtCp& v) {
    static const Mat3 kInvICtCp = invert(Mat3{{
        {0.5, 0.5, 0.0},
        {6610.0 / 4096, -13613.0 / 4096, 7003.0 / 4096},
        {17933.0 / 4096, -17390.0 / 4096, -543.0 / 4096}}});
    static const Mat3 kInvLms = invert(Mat3{{
        {0.3592, 0.6976, -0.0358},
        {-0.1922, 1.1004, 0.0755},
        {0.0070, 0.0749, 0.8434}}});
    const double in[3] = {v.i, v.ct, v.cp};
    double pq[3];
    for (int r = 0; r < 3; ++r)
        pq[r] = kInvICtCp.m[r][0] * in[0] + kInvICtCp.m[r][1] * in[1]
              + kInvICtCp.m[r][2] * in[2];
    const double lms[3] = {pqDecode(color::clamp01(pq[0])),
                           pqDecode(color::clamp01(pq[1])),
                           pqDecode(color::clamp01(pq[2]))};
    LinearRgb out;
    double* dst[3] = {&out.r, &out.g, &out.b};
    for (int r = 0; r < 3; ++r)
        *dst[r] = kInvLms.m[r][0] * lms[0] + kInvLms.m[r][1] * lms[1]
                + kInvLms.m[r][2] * lms[2];
    return out;
}
double deltaEItp(const ICtCp& a, const ICtCp& b) {
    return 720.0 * std::sqrt((a.i - b.i) * (a.i - b.i) + (a.ct - b.ct) * (a.ct - b.ct)
                             + (a.cp - b.cp) * (a.cp - b.cp));
}

// ------------------------------------------------------------ tone mapping
const char* toneMapName(ToneMap t) {
    switch (t) {
        case ToneMap::None: return "None";
        case ToneMap::Reinhard: return "Reinhard";
        case ToneMap::ReinhardExtended: return "Reinhard extended";
        case ToneMap::AcesApprox: return "ACES approx";
        case ToneMap::Filmic: return "Filmic";
        case ToneMap::Exponential: return "Exponential";
    }
    return "?";
}
namespace {
double toneChannel(double x, ToneMap t, double white) {
    x = std::max(0.0, sane(x));
    switch (t) {
        case ToneMap::None: return color::clamp01(x);
        case ToneMap::Reinhard: return x / (1 + x);
        case ToneMap::ReinhardExtended: {
            const double w = std::max(0.01, white);
            return color::clamp01(x * (1 + x / (w * w)) / (1 + x));
        }
        case ToneMap::AcesApprox: // Narkowicz fit
            return color::clamp01(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14));
        case ToneMap::Filmic: { // Hable/Uncharted2-ish, white-normalized
            auto h = [](double v) {
                return (v * (0.15 * v + 0.05) + 0.004)
                     / (v * (0.15 * v + 0.5) + 0.06);
            };
            const double w = std::max(0.1, white);
            return color::clamp01((h(2 * x) - h(0)) / (h(2 * w) - h(0)));
        }
        case ToneMap::Exponential: return 1.0 - std::exp(-x);
    }
    return x;
}
} // namespace
LinearRgb toneMap(const LinearRgb& hdr, ToneMap t, double exposureStops, double whitePoint) {
    const double gain = std::pow(2.0, sane(exposureStops));
    return {toneChannel(hdr.r * gain, t, whitePoint),
            toneChannel(hdr.g * gain, t, whitePoint),
            toneChannel(hdr.b * gain, t, whitePoint)};
}
LinearRgb toneMapLuminance(const LinearRgb& hdr, ToneMap t, double exposureStops,
                           double whitePoint) {
    const double gain = std::pow(2.0, sane(exposureStops));
    const LinearRgb e = hdr * gain;
    const double lum = 0.2126 * e.r + 0.7152 * e.g + 0.0722 * e.b;
    if (lum <= 1e-12) return {};
    const double mapped = toneChannel(lum, t, whitePoint);
    const double s = mapped / lum;
    return {color::clamp01(e.r * s), color::clamp01(e.g * s), color::clamp01(e.b * s)};
}
Srgb toneMapToSrgb(const LinearRgb& hdr, ToneMap t, double exposureStops, double whitePoint) {
    return Srgb::fromLinear(toneMap(hdr, t, exposureStops, whitePoint));
}

// ------------------------------------------------------- appearance tweaks
double helmholtzKohlrauschFactor(const Srgb& c) {
    const color::Lch lch = color::labToLch(color::srgbToLab(c.clamped()));
    if (lch.c < 1e-6) return 1.0;
    // Hue weighting peaks in blue/violet, dips in yellow (documented heuristic).
    const double h = lch.hDeg * 3.141592653589793 / 180.0;
    const double hueWeight = 0.75 + 0.45 * std::max(0.0, -std::sin(h - 0.6));
    return 1.0 + 0.0022 * lch.c * hueWeight;
}
double hkCompensatedLevel(const Srgb& c, const Srgb& reference, double level01) {
    const double ratio = helmholtzKohlrauschFactor(reference)
                         / std::max(1e-9, helmholtzKohlrauschFactor(c));
    return color::clamp01(sane(level01) * ratio);
}
double huntChromaScale(double luminance, double referenceLuminance) {
    const double l = std::max(1e-6, sane(luminance));
    const double r = std::max(1e-6, sane(referenceLuminance, 0.5));
    return color::clampd(std::pow(l / r, 0.18), 0.4, 2.0);
}
Srgb simultaneousContrastPreview(const Srgb& c, const Srgb& surround, double strength) {
    const auto a = color2::srgbToOkLab(c.clamped());
    const auto s = color2::srgbToOkLab(surround.clamped());
    const double k = color::clamp01(sane(strength, 0.12));
    color2::OkLab out{a.l + (a.l - s.l) * k * 0.5,
                      a.a + (a.a - s.a) * k,
                      a.b + (a.b - s.b) * k};
    out.l = color::clamp01(out.l);
    return color2::okLabToSrgb(out);
}
Srgb bloomColor(const Srgb& c, double intensity) {
    const double i = std::max(0.0, sane(intensity));
    const Srgb s = c.clamped();
    if (i <= 1.0) return {s.r * i, s.g * i, s.b * i};
    const double t = color::clamp01(1.0 - 1.0 / i); // -> white as intensity grows
    return {s.r + (1 - s.r) * t, s.g + (1 - s.g) * t, s.b + (1 - s.b) * t};
}

} // namespace lumen::color3
