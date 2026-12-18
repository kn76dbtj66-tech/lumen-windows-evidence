#pragma once
// LUMEN color science — core colorimetry.
// CIE XYZ / xyY / Lab / LCh, RGB working spaces, Bradford adaptation,
// delta-E (CIE76, CIE94, CIEDE2000). Demo mode only: no physical output.
// All values are plain doubles; XYZ is normalized so reference white Y = 1
// unless a luminance is explicitly carried (XyY::Y).
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

namespace lumen::color {

inline double clampd(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
inline double clamp01(double v) { return clampd(v, 0.0, 1.0); }
inline bool finite(double v) { return std::isfinite(v); }

// ---------------------------------------------------------------- types
struct Xyz {
    double x = 0, y = 0, z = 0;
    Xyz operator+(const Xyz& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Xyz operator-(const Xyz& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Xyz operator*(double s) const { return {x * s, y * s, z * s}; }
    bool operator==(const Xyz& o) const { return x == o.x && y == o.y && z == o.z; }
    [[nodiscard]] bool isFinite() const { return finite(x) && finite(y) && finite(z); }
    [[nodiscard]] bool isBlack(double eps = 1e-12) const {
        return std::abs(x) <= eps && std::abs(y) <= eps && std::abs(z) <= eps;
    }
};

struct Xy {
    double x = 0, y = 0;
    bool operator==(const Xy& o) const { return x == o.x && y == o.y; }
    [[nodiscard]] bool isFinite() const { return finite(x) && finite(y); }
};

struct XyY {
    double x = 0, y = 0, Y = 0; // chromaticity + luminance
    [[nodiscard]] Xyz toXyz() const;
};
XyY xyzToXyY(const Xyz& xyz);           // black -> {0,0,0}
std::optional<Xy> xyzToXy(const Xyz& xyz); // nullopt for black / degenerate

struct LinearRgb { // linear-light RGB in some working space, nominally 0..1
    double r = 0, g = 0, b = 0;
    LinearRgb operator+(const LinearRgb& o) const { return {r + o.r, g + o.g, b + o.b}; }
    LinearRgb operator-(const LinearRgb& o) const { return {r - o.r, g - o.g, b - o.b}; }
    LinearRgb operator*(double s) const { return {r * s, g * s, b * s}; }
    LinearRgb operator*(const LinearRgb& o) const { return {r * o.r, g * o.g, b * o.b}; }
    bool operator==(const LinearRgb& o) const { return r == o.r && g == o.g && b == o.b; }
    [[nodiscard]] LinearRgb clamped() const { return {clamp01(r), clamp01(g), clamp01(b)}; }
    [[nodiscard]] bool inGamut(double eps = 1e-9) const {
        return r >= -eps && g >= -eps && b >= -eps && r <= 1 + eps && g <= 1 + eps && b <= 1 + eps;
    }
    [[nodiscard]] bool isFinite() const { return finite(r) && finite(g) && finite(b); }
    [[nodiscard]] double maxChannel() const { return std::max(r, std::max(g, b)); }
    [[nodiscard]] double minChannel() const { return std::min(r, std::min(g, b)); }
};

struct Srgb { // gamma-encoded sRGB, 0..1 per channel
    double r = 0, g = 0, b = 0;
    bool operator==(const Srgb& o) const { return r == o.r && g == o.g && b == o.b; }
    [[nodiscard]] Srgb clamped() const { return {clamp01(r), clamp01(g), clamp01(b)}; }
    [[nodiscard]] LinearRgb toLinear() const;
    static Srgb fromLinear(const LinearRgb& lin); // clamps into 0..1
    [[nodiscard]] std::array<std::uint8_t, 3> to8bit() const;
    static Srgb from8bit(std::uint8_t r, std::uint8_t g, std::uint8_t b);
    [[nodiscard]] std::string toHex() const;                 // "#RRGGBB"
    static std::optional<Srgb> fromHex(const std::string& s); // "#RGB" / "#RRGGBB"
};

struct Lab { double l = 0, a = 0, b = 0; };        // CIE L*a*b*, L 0..100
struct Lch { double l = 0, c = 0, hDeg = 0; };     // CIE LCh(ab), h in [0,360)
struct Hsv { double hDeg = 0, s = 0, v = 0; };
struct Hsl { double hDeg = 0, s = 0, l = 0; };

double srgbEncode(double linear); // linear -> gamma, sign-preserving extension
double srgbDecode(double encoded);

// ---------------------------------------------------------------- whites
enum class WhitePoint { D65, D50, D55, D75, A, E };
Xy whiteXy(WhitePoint wp);
Xyz whiteXyz(WhitePoint wp); // Y = 1

// ---------------------------------------------------------------- RGB spaces
struct RgbSpace {
    Xy red, green, blue, white;
    const char* name = "";
};
RgbSpace srgbSpace();
RgbSpace displayP3Space();
RgbSpace rec2020Space();
RgbSpace adobeRgbSpace();

struct Matrix3 {
    double m[3][3] = {};
    [[nodiscard]] Xyz mul(const Xyz& v) const;
    [[nodiscard]] LinearRgb mul(const LinearRgb& v) const;
    [[nodiscard]] std::optional<Matrix3> inverse() const;
    [[nodiscard]] double determinant() const;
};

// Matrix mapping linear RGB (given space) to CIE XYZ, white Y = 1.
Matrix3 rgbToXyzMatrix(const RgbSpace& space);
Matrix3 xyzToRgbMatrix(const RgbSpace& space);

Xyz linearRgbToXyz(const LinearRgb& rgb, const RgbSpace& space = srgbSpace());
LinearRgb xyzToLinearRgb(const Xyz& xyz, const RgbSpace& space = srgbSpace());
Xyz srgbToXyz(const Srgb& c);
Srgb xyzToSrgb(const Xyz& xyz); // clamps; use xyzToLinearRgb to detect OOG

// ---------------------------------------------------------------- Lab / LCh
Lab xyzToLab(const Xyz& xyz, WhitePoint wp = WhitePoint::D65);
Xyz labToXyz(const Lab& lab, WhitePoint wp = WhitePoint::D65);
Lch labToLch(const Lab& lab);
Lab lchToLab(const Lch& lch);
Lab srgbToLab(const Srgb& c);
Srgb labToSrgb(const Lab& lab); // clamps

double deltaE76(const Lab& a, const Lab& b);
double deltaE94(const Lab& a, const Lab& b, bool graphicArts = true);
double deltaE2000(const Lab& a, const Lab& b);
double deltaE2000Srgb(const Srgb& a, const Srgb& b);

// ---------------------------------------------------------------- adaptation
// Bradford chromatic adaptation between reference whites.
Xyz adaptBradford(const Xyz& xyz, WhitePoint from, WhitePoint to);
Xyz adaptBradfordXy(const Xyz& xyz, Xy fromWhite, Xy toWhite);

// ---------------------------------------------------------------- HSV/HSL
Hsv srgbToHsv(const Srgb& c);
Srgb hsvToSrgb(const Hsv& hsv);
Hsl srgbToHsl(const Srgb& c);
Srgb hslToSrgb(const Hsl& hsl);
double normalizeHueDeg(double h); // -> [0,360)
double hueDistanceDeg(double a, double b); // absolute, [0,180]

// ---------------------------------------------------------------- luminance
double relativeLuminance(const Srgb& c);       // WCAG, 0..1
double contrastRatio(const Srgb& a, const Srgb& b); // 1..21
// CIE 1960 UCS (u,v) — used for CCT/Duv work.
struct Uv1960 { double u = 0, v = 0; };
std::optional<Uv1960> xyToUv1960(Xy xy);
std::optional<Xy> uv1960ToXy(Uv1960 uv);
// CIE 1976 u'v'
struct Uv1976 { double u = 0, v = 0; };
std::optional<Uv1976> xyToUv1976(Xy xy);

} // namespace lumen::color
