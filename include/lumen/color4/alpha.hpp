#pragma once
// LUMEN color4 — alpha colour, CSS Color 4 parse/format, Porter-Duff
// compositing and W3C blend modes. Builds on color/color2/color3.
// Demo mode only: virtual colours, no physical output.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color4 {

using color::LinearRgb;
using color::Srgb;

struct Rgba { // gamma-encoded sRGB + alpha, nominally 0..1 each
    double r = 0, g = 0, b = 0, a = 1;
    bool operator==(const Rgba& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
    [[nodiscard]] Rgba clamped() const;
    [[nodiscard]] Srgb rgb() const { return {r, g, b}; }
    [[nodiscard]] bool isFinite() const;
    [[nodiscard]] bool isOpaque(double eps = 1e-9) const { return a >= 1.0 - eps; }
    [[nodiscard]] bool isTransparent(double eps = 1e-9) const { return a <= eps; }
    [[nodiscard]] std::string toHex(bool withAlpha = false) const; // #RRGGBB[AA]
    static std::optional<Rgba> fromHex(const std::string& s); // #RGB/#RGBA/#RRGGBB/#RRGGBBAA
    static Rgba fromSrgb(const Srgb& c, double alpha = 1.0) { return {c.r, c.g, c.b, alpha}; }
};

struct Premultiplied { double r = 0, g = 0, b = 0, a = 0; }; // r,g,b already * a
Premultiplied premultiply(const Rgba& c);
Rgba unpremultiply(const Premultiplied& p); // a==0 -> transparent black

// Flatten over an opaque background / over another alpha colour (source-over).
Srgb flattenOver(const Rgba& fg, const Srgb& bg);
Rgba flattenOver(const Rgba& fg, const Rgba& bg);
// Preview over a checkerboard cell (light/dark by parity of cellX+cellY).
Srgb flattenOnChecker(const Rgba& fg, long long cellX, long long cellY);
// WCAG contrast of fg (flattened) against bg.
double contrastOver(const Rgba& fg, const Srgb& bg);

// ---------------------------------------------------------- Porter-Duff
enum class CompositeOp {
    Clear, Source, Destination, SourceOver, DestinationOver, SourceIn,
    DestinationIn, SourceOut, DestinationOut, SourceAtop, DestinationAtop,
    Xor, Plus
};
const char* compositeOpName(CompositeOp op);
std::optional<CompositeOp> compositeOpFromName(const std::string& name);
// Operates on gamma-encoded values (UI compositing convention).
Rgba composite(const Rgba& src, const Rgba& dst, CompositeOp op);
// Same algebra in linear light (physically nicer for light mixing previews).
Rgba compositeLinear(const Rgba& src, const Rgba& dst, CompositeOp op);
// Fold a stack bottom..top with source-over.
Rgba compositeStack(const std::vector<Rgba>& bottomToTop);

// ---------------------------------------------------------- blend modes
enum class BlendMode4 {
    Normal, Darken, Lighten, Multiply, Screen, ColorDodge, ColorBurn,
    HardLight, SoftLight, Difference, Exclusion,
    Hue, Saturation, Color, Luminosity
};
const char* blendMode4Name(BlendMode4 m);
std::optional<BlendMode4> blendMode4FromName(const std::string& name);
// W3C Compositing & Blending: blend(top,bottom) composited source-over.
Rgba blendRgba(const Rgba& top, const Rgba& bottom, BlendMode4 mode);

// Premultiplied interpolation (transparent red -> opaque blue passes through
// translucent blue, not purple). t clamped; non-finite t -> a.
Rgba interpolateRgba(const Rgba& a, const Rgba& b, double t01);
std::vector<Rgba> gradientRgba(const std::vector<Rgba>& stops, std::size_t steps);
Rgba withAlpha(Rgba c, double alpha);
Rgba scaleAlpha(Rgba c, double factor);

// ---------------------------------------------------------- CSS Color 4
// Parses: #hex forms, rgb()/rgba(), hsl()/hsla(), hwb(), lab(), lch(),
// oklab(), oklch(), color(srgb|display-p3|rec2020|a98-rgb ...), transparent
// and a built-in named-colour subset. Comma and space/slash syntaxes,
// percentages, angle units (deg/grad/rad/turn) and `none` are supported.
// Returns nullopt on malformed input (never throws, never guesses).
std::optional<Rgba> parseCssColor(const std::string& text);
bool isNamedCssColor(const std::string& name);
std::vector<std::string> namedCssColors(); // sorted names in the subset
std::optional<Rgba> namedCssColor(const std::string& name);

enum class CssFormat { Hex, HexAlpha, Rgb, Hsl, Hwb, Lab, Lch, OkLab, OkLch };
const char* cssFormatName(CssFormat f);
// precision = decimals for fractional components (clamped 0..6).
std::string formatCssColor(const Rgba& c, CssFormat f, int precision = 2);

} // namespace lumen::color4
