#pragma once
// LUMEN color4 — colour-picker geometry: hue wheel / SV square, CIE xy
// diagram (spectral locus, Planckian curve, gamut triangles), kelvin+Duv
// and LCh-slice pickers, snapping and keyboard nudging. Pure geometry for
// UI layers; demo mode only.
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color4 {

using color::EmitterSet;
using color::Hsl;
using color::Hsv;
using color::Lch;
using color::RgbSpace;
using color::Srgb;
using color::Xy;

struct Point2 { double x = 0, y = 0; };
double pointDistance(Point2 a, Point2 b);
// Index of nearest point within maxDist, else nullopt (handle hit-testing).
std::optional<std::size_t> nearestHandle(const std::vector<Point2>& points,
                                         Point2 p, double maxDist);

// ---------------------------------------------------------- hue wheel
// Unit-disc coordinates: centre (0,0), radius 1 = full saturation,
// angle = hue (0 deg = +x axis, counter-clockwise). Points outside the
// disc are clamped to the rim.
Hsv hsvFromWheelPoint(Point2 p, double value);
Point2 wheelPointFromHsv(const Hsv& hsv);
Hsl hslFromWheelPoint(Point2 p, double lightness);
Point2 wheelPointFromHsl(const Hsl& hsl);
bool inWheel(Point2 p, double innerRadius = 0.0); // ring hit test if inner>0
double wheelHueDeg(Point2 p);                     // centre -> 0

// ---------------------------------------------------------- SV / SL squares
// Unit square: x = saturation, y = 0 at top (value/lightness 1) .. 1 bottom.
Hsv hsvFromSvSquare(Point2 p, double hueDeg);
Point2 svSquarePoint(const Hsv& hsv);
Hsl hslFromSlSquare(Point2 p, double hueDeg);
Point2 slSquarePoint(const Hsl& hsl);

// ---------------------------------------------------------- xy diagram
struct DiagramBounds { double minX = 0.0, maxX = 0.8, minY = 0.0, maxY = 0.9; };
// Diagram point: (0,0) top-left .. (1,1) bottom-right (screen convention).
Point2 xyToDiagramPoint(Xy xy, const DiagramBounds& b = {});
Xy diagramPointToXy(Point2 p, const DiagramBounds& b = {});
// Spectral locus polygon (380..780 nm) closed by the purple line.
std::vector<Xy> spectralLocusPolygon(std::size_t steps = 81);
bool pointInPolygon(Xy p, const std::vector<Xy>& polygon);
bool isInsideSpectralLocus(Xy xy);
Xy clampToSpectralLocus(Xy xy); // nearest locus/polygon point if outside
std::vector<Xy> planckianCurvePoints(double minKelvin = 1000, double maxKelvin = 25000,
                                     std::size_t steps = 49);
std::vector<Xy> gamutTrianglePoints(const RgbSpace& space);       // R,G,B
std::vector<Xy> gamutTrianglePoints(const EmitterSet& set);       // emitter xys
bool xyInGamutTriangle(Xy xy, const RgbSpace& space);

// ---------------------------------------------------------- kelvin + Duv
// Inverse of color::cctDuvFromXy: chromaticity at (kelvin, signed Duv),
// offset perpendicular to the Planckian locus in CIE 1960 uv.
Xy kelvinDuvToXy(double kelvin, double duv);
Srgb kelvinDuvToSrgb(double kelvin, double duv, double luminanceY = 1.0);

enum class KelvinScale { Mired, Logarithmic, Linear };
// Slider position 0..1 <-> kelvin between minK (pos 0) and maxK (pos 1).
double kelvinFromSlider(double pos01, double minK = 1800, double maxK = 10000,
                        KelvinScale scale = KelvinScale::Mired);
double kelvinToSlider(double kelvin, double minK = 1800, double maxK = 10000,
                      KelvinScale scale = KelvinScale::Mired);
// Duv slider: pos 0..1 <-> -range..+range (0.5 = on locus).
double duvFromSlider(double pos01, double range = 0.02);
double duvToSlider(double duv, double range = 0.02);
// Standard white presets offered by consoles (original generic list).
std::vector<double> standardKelvins();
std::optional<double> snapKelvin(double kelvin, double toleranceK = 120);

// ---------------------------------------------------------- LCh slice
// Disc at fixed L*: angle = hue, radius = chroma / maxChroma (sRGB gamut).
double lchSliceMaxChroma(double lightness, double hueDeg);
Lch lchFromSlicePoint(Point2 p, double lightness);
Point2 slicePointFromLch(const Lch& lch);
Lch clampLchToSrgbGamut(const Lch& lch); // chroma reduced, L/h kept

// ---------------------------------------------------------- snapping
struct SnapTarget { std::string name; Srgb color; };
struct SnapResult { bool snapped = false; SnapTarget target; double deltaE = 0; };
// Nearest target within maxDeltaE (CIEDE2000), else snapped=false.
SnapResult snapColor(const Srgb& c, const std::vector<SnapTarget>& targets,
                     double maxDeltaE = 3.0);
// Snap hue to the nearest multiple of stepDeg if within toleranceDeg.
double snapHueDeg(double hueDeg, double stepDeg = 30, double toleranceDeg = 4);

// ---------------------------------------------------------- nudging
enum class NudgeField { Hue, Saturation, Value, Lightness, Chroma, Kelvin, Duv };
// direction = +1/-1 (any sign used); fine = 1/10 step. Hue wraps, others clamp.
Hsv nudgeHsv(Hsv hsv, NudgeField field, int direction, bool fine = false);
Lch nudgeLch(Lch lch, NudgeField field, int direction, bool fine = false);
struct KelvinDuv { double kelvin = 3200, duv = 0; };
KelvinDuv nudgeKelvinDuv(KelvinDuv kd, NudgeField field, int direction, bool fine = false);

} // namespace lumen::color4
