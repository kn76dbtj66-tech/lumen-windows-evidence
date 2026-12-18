#pragma once
// LUMEN stage2 optical depth — DOCUMENTED APPROXIMATIONS for visualization.
// Not photometry: no candela/lux claims, no IES data. Demo mode only.
#include "lumen/modules/common.hpp"
#include "lumen/stage2/stage.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::stage2 {
using modules::ColorRgb;
using modules::Vec3;

// ------------------------------------------------------------ shadow approx
struct Occluder {
  enum class Shape { Aabb, Sphere } shape = Shape::Aabb;
  Aabb box; Vec3 center; double radiusM = 0.5;
  double opacity = 1.0; // 1 = fully blocking
  static Occluder aabb(Aabb b, double opacity = 1.0);
  static Occluder sphere(Vec3 c, double r, double opacity = 1.0);
};
// Segment vs occluder intersection parameter t in (0,1), if any.
std::optional<double> segmentOccluderHit(Vec3 from, Vec3 to, const Occluder& o);
// Transmittance fixture->point: product over occluders of (1-opacity) for hits
// strictly between the endpoints. 1 = fully lit, 0 = full shadow.
double shadowTransmittance(Vec3 fixturePos, Vec3 surfacePoint,
                           const std::vector<Occluder>& occluders);
// Soft shadow: average transmittance over a deterministic disc of source
// samples (radius = apparent source size) facing the surface point.
double softShadowTransmittance(Vec3 fixturePos, Vec3 surfacePoint,
                               const std::vector<Occluder>& occluders,
                               double sourceRadiusM = 0.15, int samples = 9);

// ------------------------------------------------- surface illumination grid
struct BeamSource {
  Vec3 position; Vec3 direction{0,-1,0};      // aim (normalized internally)
  double beamAngleDeg = 15, fieldAngleDeg = 24; // 50% / 10% cones (full angle)
  double intensity = 1.0;                      // relative, at 1 m on axis
  ColorRgb color{1,1,1};
  int goboIndex = -1; double goboRotationDeg = 0; // -1 = open
  int prismFacets = 0; double prismRotationDeg = 0, prismSpreadDeg = 8;
};
struct SurfacePlane { Vec3 origin; Vec3 uAxis{1,0,0}, vAxis{0,0,1}; // metres, unit-ish
  double widthM = 10, depthM = 6; Vec3 normal{0,1,0}; };
struct IlluminationGrid {
  int nx = 0, ny = 0; std::vector<ColorRgb> cells; std::vector<double> luminance;
  double maxLum = 0, meanLum = 0, minLitLum = 0, uniformity = 0; // minLit/mean over lit cells
  double litFraction = 0; int hotspotIndex = -1;
  const ColorRgb& at(int x, int y) const { return cells[static_cast<size_t>(y)*nx+x]; }
  Vec3 cellCenter(const SurfacePlane& p, int x, int y) const;
};
// Per-cell RGB: inverse-square, cosine incidence, smooth cone falloff
// beam->field, optional shadow occluders and procedural gobo modulation.
// Prism sources are expanded into facet sub-beams before accumulation.
IlluminationGrid computeSurfaceGrid(const SurfacePlane& plane, int nx, int ny,
                                    const std::vector<BeamSource>& sources,
                                    const std::vector<Occluder>& occluders = {},
                                    bool softShadows = false);
// Single-point version (same model), for probes / spot checks.
ColorRgb illuminatePoint(Vec3 point, Vec3 normal, const std::vector<BeamSource>& sources,
                         const std::vector<Occluder>& occluders = {});

// ---------------------------------------------- bloom / exposure / tonemap
enum class TonemapCurve { None, Reinhard, AcesApprox, Filmic, Exponential };
struct PostParams {
  double exposureEv = 0.0;              // stops, multiplies by 2^EV
  TonemapCurve curve = TonemapCurve::AcesApprox;
  double bloomThreshold = 1.0, bloomKnee = 0.5, bloomIntensity = 0.35, bloomRadiusPx = 24;
  double gamma = 2.2; bool srgbEncode = true;
  double saturation = 1.0, contrast = 1.0;
};
double luminance(ColorRgb c);                       // Rec.709
ColorRgb applyExposure(ColorRgb hdr, double ev);
double tonemapScalar(double x, TonemapCurve c);     // monotonic, f(0)=0
ColorRgb tonemap(ColorRgb hdr, const PostParams& p); // exposure+curve+sRGB/sat/contrast
double bloomWeight(double lum, const PostParams& p); // soft-knee threshold weight 0..1
ColorRgb bloomContribution(ColorRgb hdr, const PostParams& p);
// Auto-exposure: EV that maps average luminance to middle grey (0.18).
double autoExposureEv(double avgLuminance, double targetGrey = 0.18,
                      double minEv = -4, double maxEv = 4);

// ------------------------------------------------------------ haze scatter
struct HazeParams { double density01 = 0.4;      // operator haze level
  double scatteringPerMetre = 0.06;              // at density 1 (visual approx)
  double anisotropyG = 0.35;                     // Henyey-Greenstein g, -1..1
  ColorRgb hazeColor{0.75,0.8,0.9}; };
double hazeSigma(const HazeParams& h);                       // extinction /m
double hazeTransmittance(double distanceM, const HazeParams& h); // exp(-sigma d)
double phaseHG(double cosTheta, double g);                   // normalized-ish phase
// In-scattered light along a view ray through a beam cone: numeric integral
// (midpoint samples) of beam intensity * sigma * phase * transmittance.
// Beam = apex + direction + half-angle; returns relative brightness.
double hazeBeamVisibility(Vec3 cameraPos, Vec3 rayDir, double rayLengthM,
                          Vec3 beamApex, Vec3 beamDir, double beamHalfAngleDeg,
                          double beamIntensity, const HazeParams& h, int steps = 32);
ColorRgb hazeFogBlend(ColorRgb scene, double distanceM, const HazeParams& h);

// ------------------------------------------------------- procedural gobos
enum class GoboPattern { Open, Dots, Breakup, Lines, Grid, Star, Rings, Triangles, Leaves };
const char* toString(GoboPattern p);
struct GoboTexture { int size = 0; std::vector<float> texels; GoboPattern pattern = GoboPattern::Open;
  double coverage = 0; // fraction of texels > 0.5
  float at(int x, int y) const { return texels[static_cast<size_t>(y)*size+x]; } };
// Deterministic procedural pattern in a unit disc (outside disc = 0).
// seed varies Breakup/Leaves/Dots layout.
GoboTexture generateGobo(GoboPattern p, int size = 128, std::uint32_t seed = 1);
// Bilinear sample in disc coords (-1..1), with rotation + softness (extra blur
// approximated by shrinking toward local mean via mip-ish 3x3 blend factor).
double sampleGobo(const GoboTexture& tex, double u, double v,
                  double rotationDeg = 0, double softness01 = 0);
// Gobo modulation for a beam: project surface point into beam disc coords.
double goboModulation(const BeamSource& s, Vec3 point, const GoboTexture& tex);

// ------------------------------------------------------------------- prism
struct SubBeam { Vec3 direction; double intensityScale = 1; ColorRgb color{1,1,1}; int facet = 0; };
// Split a beam into `facets` sub-beams on a cone of half-angle spreadDeg
// around the axis (facets<=1 => single original beam). Total intensity kept.
std::vector<SubBeam> prismSplit(Vec3 axisDir, int facets, double spreadDeg,
                                double rotationDeg = 0, ColorRgb color = {1,1,1});
std::vector<BeamSource> expandPrism(const BeamSource& s);

// -------------------------------------------------------------- color wheel
struct ColorWheelSlot { std::string name; ColorRgb color; };
struct ColorWheel { std::vector<ColorWheelSlot> slots;
  static ColorWheel standard(); // open + saturated theatrical palette (original values)
  // Continuous position 0..1 around the wheel; between slots = split colour
  // (linear blend, as a half-in beam would show).
  ColorRgb colorAt(double position01) const;
  int nearestSlot(double position01) const;
  double snapPosition(double position01) const; // centre of nearest slot
  // Advance a spinning wheel; returns new position01.
  double advance(double position01, double rpm, double dtSec) const;
};

// --------------------------------------------------------- multipixel map
enum class PixelLayout { Bar, Grid, Ring, MatrixSerpentine };
struct PixelEmitter { int index = 0; Vec3 localPos; ColorRgb color; double intensity = 0;
  int dmxOffset = 0; }; // channel offset within fixture footprint (RGB = 3 ch)
struct PixelMapParams { PixelLayout layout = PixelLayout::Bar; int countX = 8, countY = 1;
  double pitchM = 0.1, radiusM = 0.3; int channelsPerPixel = 3; };
std::vector<PixelEmitter> pixelLayout(const PixelMapParams& p);
// Fill colours from a pattern function f(u,v,t)->RGB, u,v in 0..1 across layout.
enum class PixelPattern { Solid, GradientX, GradientY, Chase, SineWave, Rainbow, Checker };
std::vector<PixelEmitter> mapPixels(const PixelMapParams& p, PixelPattern pattern,
                                    ColorRgb a, ColorRgb b, double phase01 = 0,
                                    double dimmer = 1.0);
double pixelPowerW(const std::vector<PixelEmitter>& px, double wattsPerPixelFull = 3.0);

} // namespace lumen::stage2
