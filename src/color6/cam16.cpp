// LUMEN color6 — CAM16 implementation (Li et al. 2017).
#include "lumen/color6/cam16.hpp"

#include <algorithm>
#include <cctype>
#include <array>
#include <cmath>

namespace lumen::color6 {
namespace {

using color::clampd;
using color::normalizeHueDeg;
constexpr double kPi = 3.14159265358979323846;

// CAT16 transform matrix and its inverse.
constexpr double kM16[3][3] = {
    {0.401288, 0.650173, -0.051461},
    {-0.250268, 1.204414, 0.045854},
    {-0.002079, 0.048952, 0.953127}};
constexpr double kM16Inv[3][3] = {
    {1.86206786, -1.01125463, 0.14918677},
    {0.38752654, 0.62144744, -0.00897398},
    {-0.01584150, -0.03412294, 1.04996444}};

struct Vec3 { double v[3]; };
Vec3 mul(const double m[3][3], const Vec3& x) {
    Vec3 r{};
    for (int i = 0; i < 3; ++i)
        r.v[i] = m[i][0] * x.v[0] + m[i][1] * x.v[1] + m[i][2] * x.v[2];
    return r;
}

// Precomputed viewing-condition quantities shared by forward/inverse.
struct VcDerived {
    double d = 1, fl = 1, n = 0.2, nbb = 1, ncb = 1, z = 1.48;
    double c = 0.69, nc = 1, aw = 0;
    double dRgb[3] = {1, 1, 1};
    bool ok = false;
};

double compress(double rgbc, double fl) {
    const double t = fl * std::abs(rgbc) / 100.0;
    const double p = std::pow(t, 0.42);
    const double mag = 400.0 * p / (p + 27.13);
    return (rgbc < 0 ? -mag : mag) + 0.1;
}
double decompress(double ra, double fl) {
    const double x = ra - 0.1;
    const double ax = std::min(std::abs(x), 399.999);
    const double t = 27.13 * ax / (400.0 - ax);
    const double mag = (100.0 / fl) * std::pow(t, 1.0 / 0.42);
    return x < 0 ? -mag : mag;
}

VcDerived derive(const ViewingConditions& vc) {
    VcDerived d;
    if (!vc.isValid()) return d;
    d.c = vc.factorC();
    d.nc = vc.factorNc();
    d.d = vc.degreeD();
    d.fl = vc.luminanceFactorFL();
    const double yw = vc.white.y * 100.0;
    d.n = clampd(vc.backgroundY, 0.0, 100.0) / yw;
    d.n = std::max(d.n, 1e-6);
    d.nbb = d.ncb = 0.725 * std::pow(d.n, -0.2);
    d.z = 1.48 + std::sqrt(d.n);
    const Vec3 rgbw = mul(kM16, {{vc.white.x * 100, yw, vc.white.z * 100}});
    for (int i = 0; i < 3; ++i) {
        if (std::abs(rgbw.v[i]) < 1e-12) return d; // degenerate white
        d.dRgb[i] = d.d * yw / rgbw.v[i] + 1.0 - d.d;
    }
    // Achromatic response of the white itself (Aw).
    double ra[3];
    for (int i = 0; i < 3; ++i) ra[i] = compress(d.dRgb[i] * rgbw.v[i], d.fl);
    d.aw = (2 * ra[0] + ra[1] + ra[2] / 20.0 - 0.305) * d.nbb;
    d.ok = std::isfinite(d.aw) && d.aw > 0;
    return d;
}

} // namespace

const char* surround6Name(Surround6 s) {
    switch (s) {
        case Surround6::Average: return "average";
        case Surround6::Dim: return "dim";
        case Surround6::Dark: return "dark";
    }
    return "average";
}
std::optional<Surround6> surround6FromName(const std::string& name) {
    std::string n;
    for (char ch : name) n += static_cast<char>(std::tolower((unsigned char)ch));
    if (n == "average") return Surround6::Average;
    if (n == "dim") return Surround6::Dim;
    if (n == "dark") return Surround6::Dark;
    return std::nullopt;
}

bool ViewingConditions::isValid() const {
    return white.isFinite() && white.y > 1e-9 && white.x > 0 && white.z > 0 &&
           std::isfinite(adaptingLuminance) && adaptingLuminance > 0 &&
           std::isfinite(backgroundY) && backgroundY >= 0;
}
double ViewingConditions::factorF() const {
    switch (surround) {
        case Surround6::Average: return 1.0;
        case Surround6::Dim: return 0.9;
        case Surround6::Dark: return 0.8;
    }
    return 1.0;
}
double ViewingConditions::factorC() const {
    switch (surround) {
        case Surround6::Average: return 0.69;
        case Surround6::Dim: return 0.59;
        case Surround6::Dark: return 0.525;
    }
    return 0.69;
}
double ViewingConditions::factorNc() const {
    switch (surround) {
        case Surround6::Average: return 1.0;
        case Surround6::Dim: return 0.9;
        case Surround6::Dark: return 0.8;
    }
    return 1.0;
}
double ViewingConditions::degreeD() const {
    if (degreeOfAdaptation) return clampd(*degreeOfAdaptation, 0.0, 1.0);
    const double la = std::max(adaptingLuminance, 1e-9);
    const double d = factorF() * (1.0 - std::exp((-la - 42.0) / 92.0) / 3.6);
    return clampd(d, 0.0, 1.0);
}
double ViewingConditions::luminanceFactorFL() const {
    const double la = std::max(adaptingLuminance, 1e-9);
    const double k = 1.0 / (5.0 * la + 1.0);
    const double k4 = k * k * k * k;
    return 0.2 * k4 * la + 0.1 * (1 - k4) * (1 - k4) * std::cbrt(5.0 * la);
}

ViewingConditions vcStageBright() {
    ViewingConditions vc; vc.adaptingLuminance = 500; vc.backgroundY = 20;
    vc.surround = Surround6::Average; return vc;
}
ViewingConditions vcHouseDim() {
    ViewingConditions vc; vc.adaptingLuminance = 30; vc.backgroundY = 15;
    vc.surround = Surround6::Dim; return vc;
}
ViewingConditions vcTheatreDark() {
    ViewingConditions vc; vc.adaptingLuminance = 5; vc.backgroundY = 5;
    vc.surround = Surround6::Dark; return vc;
}
ViewingConditions vcSrgbReference() {
    ViewingConditions vc; vc.adaptingLuminance = 64; vc.backgroundY = 20;
    vc.surround = Surround6::Dim; return vc;
}
ViewingConditions vcDaylight() {
    ViewingConditions vc; vc.adaptingLuminance = 1000; vc.backgroundY = 20;
    vc.surround = Surround6::Average; return vc;
}

Cam16 xyzToCam16(const Xyz& xyz, const ViewingConditions& vc) {
    Cam16 out;
    const VcDerived d = derive(vc);
    if (!d.ok || !xyz.isFinite()) return out;
    const Vec3 rgb = mul(kM16, {{xyz.x * 100, xyz.y * 100, xyz.z * 100}});
    double ra[3];
    for (int i = 0; i < 3; ++i) ra[i] = compress(d.dRgb[i] * rgb.v[i], d.fl);
    const double a = ra[0] - 12.0 * ra[1] / 11.0 + ra[2] / 11.0;
    const double b = (ra[0] + ra[1] - 2.0 * ra[2]) / 9.0;
    double h = std::atan2(b, a) * 180.0 / kPi;
    if (h < 0) h += 360.0;
    const double achr = (2 * ra[0] + ra[1] + ra[2] / 20.0 - 0.305) * d.nbb;
    const double j = achr <= 0 ? 0.0
                               : 100.0 * std::pow(achr / d.aw, d.c * d.z);
    const double et = 0.25 * (std::cos(h * kPi / 180.0 + 2.0) + 3.8);
    const double denom = ra[0] + ra[1] + 21.0 * ra[2] / 20.0;
    const double t = denom <= 0 ? 0.0
        : (50000.0 / 13.0) * d.nc * d.ncb * et * std::hypot(a, b) / denom;
    const double c = std::pow(std::max(t, 0.0), 0.9) * std::sqrt(j / 100.0) *
                     std::pow(1.64 - std::pow(0.29, d.n), 0.73);
    const double q = (4.0 / d.c) * std::sqrt(j / 100.0) * (d.aw + 4.0) *
                     std::pow(d.fl, 0.25);
    const double m = c * std::pow(d.fl, 0.25);
    out.j = j; out.c = c; out.hDeg = h; out.q = q; out.m = m;
    out.s = q > 0 ? 100.0 * std::sqrt(m / q) : 0.0;
    out.hueQuadrature = hueQuadratureFromHue(h);
    out.valid = std::isfinite(j) && std::isfinite(c);
    return out;
}

Cam16 srgbToCam16(const Srgb& c, const ViewingConditions& vc) {
    return xyzToCam16(color::srgbToXyz(c.clamped()), vc);
}

std::optional<Xyz> cam16JchToXyz(double j, double c, double hDeg,
                                 const ViewingConditions& vc) {
    const VcDerived d = derive(vc);
    if (!d.ok || !std::isfinite(j) || !std::isfinite(c) || j < 0 || c < 0)
        return std::nullopt;
    if (j == 0) return Xyz{0, 0, 0};
    const double h = normalizeHueDeg(hDeg);
    const double achr = d.aw * std::pow(j / 100.0, 1.0 / (d.c * d.z));
    const double p2 = achr / d.nbb + 0.305; // = 2R+G+B/20
    double ra[3];
    if (c < 1e-12) {
        ra[0] = ra[1] = ra[2] = p2 / 3.05;
    } else {
        const double t = std::pow(
            c / (std::sqrt(j / 100.0) * std::pow(1.64 - std::pow(0.29, d.n), 0.73)),
            1.0 / 0.9);
        const double et = 0.25 * (std::cos(h * kPi / 180.0 + 2.0) + 3.8);
        // p1 * r = R + G + 21B/20 where r = hypot(a,b), a=r cos h, b=r sin h.
        const double p1 = (50000.0 / 13.0) * d.nc * d.ncb * et / t;
        const double ch = std::cos(h * kPi / 180.0);
        const double sh = std::sin(h * kPi / 180.0);
        // Solve 4x4 for (R,G,B,r):
        //  2R + G + B/20 = p2 ; R -12G/11 + B/11 - ch*r = 0
        //  R + G - 2B - 9 sh*r = 0 ; R + G + 21B/20 - p1*r = 0
        double a4[4][5] = {
            {2, 1, 1.0 / 20, 0, p2},
            {1, -12.0 / 11, 1.0 / 11, -ch, 0},
            {1, 1, -2, -9 * sh, 0},
            {1, 1, 21.0 / 20, -p1, 0}};
        for (int col = 0; col < 4; ++col) {
            int piv = col;
            for (int r2 = col + 1; r2 < 4; ++r2)
                if (std::abs(a4[r2][col]) > std::abs(a4[piv][col])) piv = r2;
            if (std::abs(a4[piv][col]) < 1e-14) return std::nullopt;
            if (piv != col)
                for (int k = 0; k < 5; ++k) std::swap(a4[piv][k], a4[col][k]);
            for (int r2 = 0; r2 < 4; ++r2) {
                if (r2 == col) continue;
                const double f = a4[r2][col] / a4[col][col];
                for (int k = col; k < 5; ++k) a4[r2][k] -= f * a4[col][k];
            }
        }
        for (int i = 0; i < 3; ++i) ra[i] = a4[i][4] / a4[i][i];
    }
    Vec3 rgbc;
    for (int i = 0; i < 3; ++i) rgbc.v[i] = decompress(ra[i], d.fl) / d.dRgb[i];
    const Vec3 xyz = mul(kM16Inv, rgbc);
    return Xyz{xyz.v[0] / 100.0, xyz.v[1] / 100.0, xyz.v[2] / 100.0};
}

std::optional<Xyz> cam16ToXyz(const Cam16& cam, const ViewingConditions& vc) {
    if (!cam.valid) return std::nullopt;
    return cam16JchToXyz(cam.j, cam.c, cam.hDeg, vc);
}

std::optional<Xyz> cam16QmhToXyz(double q, double m, double hDeg,
                                 const ViewingConditions& vc) {
    const VcDerived d = derive(vc);
    if (!d.ok || q < 0 || m < 0) return std::nullopt;
    const double sqrtJ = q * d.c / (4.0 * (d.aw + 4.0) * std::pow(d.fl, 0.25));
    const double j = 100.0 * sqrtJ * sqrtJ;
    const double c = m / std::pow(d.fl, 0.25);
    return cam16JchToXyz(j, c, hDeg, vc);
}

std::optional<Xyz> cam16JshToXyz(double j, double s, double hDeg,
                                 const ViewingConditions& vc) {
    const VcDerived d = derive(vc);
    if (!d.ok || j < 0 || s < 0) return std::nullopt;
    const double q = (4.0 / d.c) * std::sqrt(j / 100.0) * (d.aw + 4.0) *
                     std::pow(d.fl, 0.25);
    const double m = q * (s / 100.0) * (s / 100.0);
    const double c = m / std::pow(d.fl, 0.25);
    return cam16JchToXyz(j, c, hDeg, vc);
}

namespace {
// Unique hues: h, H, eccentricity e (CAM16/CIECAM02 table).
constexpr double kUniqueH[5] = {20.14, 90.0, 164.25, 237.53, 380.14};
constexpr double kUniqueQuad[5] = {0, 100, 200, 300, 400};
constexpr double kUniqueE[5] = {0.8, 0.7, 1.0, 1.2, 0.8};
int uniqueSegment(double h) { // h already shifted into [20.14, 380.14)
    for (int i = 0; i < 4; ++i)
        if (h < kUniqueH[i + 1]) return i;
    return 3;
}
} // namespace

double hueQuadratureFromHue(double hDeg) {
    double h = normalizeHueDeg(hDeg);
    if (h < kUniqueH[0]) h += 360.0;
    const int i = uniqueSegment(h);
    const double num = (h - kUniqueH[i]) / kUniqueE[i];
    const double den = num + (kUniqueH[i + 1] - h) / kUniqueE[i + 1];
    double quad = kUniqueQuad[i] + (den > 0 ? 100.0 * num / den : 0.0);
    if (quad >= 400.0) quad -= 400.0;
    return quad;
}

double hueFromQuadrature(double quadrature) {
    double quad = std::fmod(quadrature, 400.0);
    if (quad < 0) quad += 400.0;
    const int i = std::min(3, static_cast<int>(quad / 100.0));
    const double f = (quad - kUniqueQuad[i]) / 100.0; // 0..1 in segment
    // Invert f = u/(u+v), u=(h-hi)/ei, v=(h{i+1}-h)/e{i+1}.
    const double ei = kUniqueE[i], ej = kUniqueE[i + 1];
    const double span = kUniqueH[i + 1] - kUniqueH[i];
    // f = ((h-hi)/ei) / ((h-hi)/ei + (span-(h-hi))/ej)
    // solve for x=h-hi: x = f*ei*span / (ej*(1-f) + f*ei)... derived:
    // f*(x/ei + (span-x)/ej) = x/ei -> x*(1/ei - f/ei + f/ej) = f*span/ej
    const double denom = (1.0 - f) / ei + f / ej;
    const double x = denom > 0 ? (f * span / ej) / denom : 0.0;
    return normalizeHueDeg(kUniqueH[i] + x);
}

const char* nearestUniqueHueName(double hDeg) {
    const double quad = hueQuadratureFromHue(hDeg);
    static const char* names[4] = {"red", "yellow", "green", "blue"};
    const int idx = static_cast<int>(std::lround(quad / 100.0)) % 4;
    return names[idx];
}

std::optional<Xyz> correspondingColor(const Xyz& xyz,
                                      const ViewingConditions& from,
                                      const ViewingConditions& to) {
    const Cam16 cam = xyzToCam16(xyz, from);
    if (!cam.valid) return std::nullopt;
    return cam16JchToXyz(cam.j, cam.c, cam.hDeg, to);
}

Srgb correspondingSrgb(const Srgb& c, const ViewingConditions& from,
                       const ViewingConditions& to) {
    const auto xyz = correspondingColor(color::srgbToXyz(c.clamped()), from, to);
    if (!xyz) return c;
    return color::xyzToSrgb(*xyz);
}

const char* cam16SpaceName(Cam16Space s) {
    switch (s) {
        case Cam16Space::Ucs: return "CAM16-UCS";
        case Cam16Space::Lcd: return "CAM16-LCD";
        case Cam16Space::Scd: return "CAM16-SCD";
    }
    return "CAM16-UCS";
}

namespace {
void ucsParams(Cam16Space s, double& kl, double& c1, double& c2) {
    c1 = 0.007;
    switch (s) {
        case Cam16Space::Ucs: kl = 1.0; c2 = 0.0228; break;
        case Cam16Space::Lcd: kl = 0.77; c2 = 0.0053; break;
        case Cam16Space::Scd: kl = 1.24; c2 = 0.0363; break;
    }
}
} // namespace

Cam16Ucs cam16ToUcs(const Cam16& cam, Cam16Space space) {
    double kl = 1, c1 = 0.007, c2 = 0.0228;
    ucsParams(space, kl, c1, c2);
    const double jp = (1 + 100 * c1) * cam.j / (1 + c1 * cam.j);
    const double mp = std::log1p(c2 * cam.m) / c2;
    const double hr = cam.hDeg * kPi / 180.0;
    return {jp, mp * std::cos(hr), mp * std::sin(hr)};
}

Cam16Ucs xyzToCam16Ucs(const Xyz& xyz, const ViewingConditions& vc,
                       Cam16Space space) {
    return cam16ToUcs(xyzToCam16(xyz, vc), space);
}

double deltaECam16(const Xyz& a, const Xyz& b, const ViewingConditions& vc,
                   Cam16Space space) {
    double kl = 1, c1 = 0.007, c2 = 0.0228;
    ucsParams(space, kl, c1, c2);
    const Cam16Ucs ua = xyzToCam16Ucs(a, vc, space);
    const Cam16Ucs ub = xyzToCam16Ucs(b, vc, space);
    const double dj = (ua.j - ub.j) / kl;
    return std::sqrt(dj * dj + (ua.a - ub.a) * (ua.a - ub.a) +
                     (ua.b - ub.b) * (ua.b - ub.b));
}

double deltaECam16Srgb(const Srgb& a, const Srgb& b,
                       const ViewingConditions& vc, Cam16Space space) {
    return deltaECam16(color::srgbToXyz(a.clamped()),
                       color::srgbToXyz(b.clamped()), vc, space);
}

} // namespace lumen::color6
