#pragma once
// LUMEN fx17 — mathematical pattern & field topology (depth 17).
// Model layer only (demo-safe: pure computation, no output of any kind).
// fx13 synthesises from space, fx14 knows mounts/volumes/limits, fx15
// knows time and life, fx16 knows what light does after it leaves the
// fixture. fx17 knows PATTERN as mathematics: coherent wave interference,
// standing waves and Chladni nodal figures, moire gratings, quasicrystals,
// metaballs, gyroid minimal surfaces, fractal escape fields, truchet
// tilings, epicycle / harmonograph / spirograph curves, phyllotaxis,
// iterated function systems and L-systems — plus the topology tools to
// interrogate any of them (marching-squares contours, connected
// components, extrema, histogram entropy, separable 2D DFT spectrum).
//
// Everything is deterministic (splitmix64, no <random>): same config,
// seed and time give bit-identical values on every platform. The nominal
// pattern domain is [-1,1] x [-1,1]; layout projection fits a rig into it
// preserving aspect. NaN means "not driven" and is preserved by the
// bake-consuming mask. Angles are degrees unless a name says Rad.
#include "lumen/fx16/fx16.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fx17 {

using fx2::AttributeId;
using fx2::Issue;
namespace attr = fx2::attr;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
using fx13::Layout13;
using fx13::Palette13;
using fx13::Vec3;

inline constexpr double kPerfBudgetGrid17Ms = 100.0;    // 256x256 field
inline constexpr double kPerfBudgetContourMs = 50.0;    // 256x256 marching sq
inline constexpr double kPerfBudgetDftMs = 250.0;       // 128x128 separable
inline constexpr double kPerfBudgetBake17Ms = 500.0;    // 256 fx x 1800 fr
inline constexpr double kPerfBudgetCurveMs = 250.0;     // 256 fx x 1800 fr
inline constexpr int kMaxFrames17 = 36000;              // 20 min @ 30 fps
inline constexpr int kMaxGridSide17 = 512;
inline constexpr int kMaxFixtures17 = 8192;
inline constexpr int kMaxSources17 = 64;
inline constexpr int kMaxPoints17 = 200000;
inline constexpr std::size_t kMaxLSystemChars = 200000;

struct BakeResult17 {
    bool ok = false;
    std::vector<Issue> issues;
    fx9::BakedShow9 baked;
};

struct Vec2 {
    double x = 0, y = 0;
    Vec2 operator+(const Vec2& o) const noexcept { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const noexcept { return {x - o.x, y - o.y}; }
    Vec2 operator*(double s) const noexcept { return {x * s, y * s}; }
    bool operator==(const Vec2&) const = default;
};
[[nodiscard]] double length17(Vec2 v) noexcept;
[[nodiscard]] double distance17(Vec2 a, Vec2 b) noexcept;

// ------------------------------------------------------------------ fields
enum class FieldKind17 {
    Interference,   // coherent point sources (config: symmetric pair/triple)
    StandingWave,   // separable rectangular membrane modes
    Chladni,        // nodal figure of a square plate
    Moire,          // two rotated gratings beating against each other
    Quasicrystal,   // 5-axis plane-wave sum (10-fold-ish order, no period)
    Metaballs,      // seeded moving implicit blobs (raw 0..1)
    Gyroid,         // triply-periodic minimal surface, z = phase slice
    FractalJulia,   // smooth escape-time field (raw 0..1)
    FractalMandelbrot,
    Truchet         // seeded quarter-arc tiling (raw 0..1)
};
[[nodiscard]] std::string_view fieldKindName(FieldKind17 k) noexcept;
[[nodiscard]] bool fieldKindFromName(std::string_view name,
                                     FieldKind17& out) noexcept;
// True when the raw field is already 0..1 (else signed -1..1).
[[nodiscard]] bool fieldIsUnit(FieldKind17 k) noexcept;

enum class Plane17 { XY, XZ, YZ };  // layout projection plane
[[nodiscard]] std::string_view planeName(Plane17 p) noexcept;
[[nodiscard]] bool planeFromName(std::string_view name, Plane17& out) noexcept;

struct PatternConfig17 {
    std::string name = "Pattern";
    FieldKind17 kind = FieldKind17::Interference;
    double scale = 3.0;        // spatial cycles across the domain radius
    double rotationDeg = 0.0;  // pattern rotation (moire: grating 2 angle)
    double phase = 0.0;        // cycles
    double speedHz = 0.1;      // phase cycles per second (may be negative)
    std::uint64_t seed = 17;
    int modeA = 3;             // standing/chladni mode, source count, balls
    int modeB = 2;             // second mode
    double sourceSep = 1.0;    // interference source separation (domain)
    double juliaRe = -0.8, juliaIm = 0.156;
    int maxIter = 96;          // fractal iteration cap
    double threshold = 0.0;    // 0 = bypass; else soft-knee cut on 0..1
    double softness = 0.08;    // knee half-width around threshold
    double gamma = 1.0;        // shaping exponent on the 0..1 value
    bool invert = false;
    int contourCount = 0;      // >0: iso-band (topographic) shaping
    double contourWidth = 0.35;  // band sharpness 0..1 (1 = hairlines)
    Plane17 plane = Plane17::XY;
    double extentScale = 1.0;  // >1 zooms the rig into the pattern centre
    double fps = 30.0;
    Vec3 aimTarget{0, 1.5, 0};
    double aimOrbitM = 0.0;    // aim point circles aimTarget (XZ) if > 0
    Palette13 palette{{0, 0.02, 0.02, 0.10},
                      {0.5, 0.10, 0.45, 0.95},
                      {1, 1.0, 0.85, 0.55}};
    bool operator==(const PatternConfig17&) const = default;
};
[[nodiscard]] std::vector<Issue> validatePattern(const PatternConfig17& c);

// Raw field value at domain point (x,y) and time tSec. Signed kinds
// return -1..1, unit kinds 0..1 (see fieldIsUnit). Non-finite input
// returns 0. Rotation/scale/phase/speed from the config are applied.
[[nodiscard]] double fieldAt(const PatternConfig17& c, double x, double y,
                             double tSec = 0.0) noexcept;
// Raw -> shaped 0..1 (unit map, contour bands, threshold knee, gamma,
// invert, in that order).
[[nodiscard]] double shaped01(const PatternConfig17& c, double raw) noexcept;
[[nodiscard]] double patternValue01(const PatternConfig17& c, double x,
                                    double y, double tSec = 0.0) noexcept;

// Explicit coherent sources (the config field is the symmetric special
// case). Wavelength in domain units; decay is 1/(1+decay*d) amplitude.
struct WaveSource17 {
    Vec2 pos;
    double amplitude = 1.0;
    double wavelength = 0.5;
    double phase = 0.0;      // cycles
    double speedHz = 0.0;    // phase cycles per second
    double decay = 0.0;
    bool operator==(const WaveSource17&) const = default;
};
[[nodiscard]] std::vector<Issue> validateSources(
    std::span<const WaveSource17> sources);
// Amplitude-normalised coherent sum, -1..1. Empty/invalid -> 0.
[[nodiscard]] double interferenceAt(std::span<const WaveSource17> sources,
                                    Vec2 p, double tSec = 0.0) noexcept;
// Incoherent intensity sum (no phase): sum of squared amplitudes,
// normalised by the squared amplitude sum. 0..1.
[[nodiscard]] double incoherentAt(std::span<const WaveSource17> sources,
                                  Vec2 p) noexcept;
// Gyroid implicit surface value (signed, ~-1.5..1.5 unnormalised core,
// returned divided by 1.5): sin x cos y + sin y cos z + sin z cos x.
[[nodiscard]] double gyroidAt(double x, double y, double z) noexcept;
// Smooth fractal escape value 0..1 (1 = interior / never escaped).
[[nodiscard]] double juliaAt(double x, double y, double cRe, double cIm,
                             int maxIter) noexcept;
[[nodiscard]] double mandelbrotAt(double x, double y, int maxIter) noexcept;

// -------------------------------------------------------------------- grid
struct Grid17 {
    int width = 0, height = 0;
    double x0 = -1, x1 = 1, y0 = -1, y1 = 1;  // domain covered (centres span)
    std::vector<double> values;               // row-major, row 0 = y0
    [[nodiscard]] bool empty() const noexcept { return values.empty(); }
    [[nodiscard]] double at(int col, int row) const noexcept;
    [[nodiscard]] Vec2 pointAt(int col, int row) const noexcept;
};
// Sample the shaped (or raw) field on a grid over [x0,x1]x[y0,y1].
// Invalid config/size -> empty grid (validate first for the reasons).
[[nodiscard]] Grid17 sampleGrid(const PatternConfig17& c, int width,
                                int height, double tSec = 0.0,
                                bool shaped = true, double x0 = -1,
                                double x1 = 1, double y0 = -1, double y1 = 1);
// Sample an arbitrary callable-free source set (interference, shaped by
// the unit map only). Convenience for analysis of explicit sources.
[[nodiscard]] Grid17 sampleSourcesGrid(std::span<const WaveSource17> sources,
                                       int width, int height,
                                       double tSec = 0.0);

struct FieldStats17 {
    bool ok = false;
    double min = 0, max = 0, mean = 0, rms = 0, stddev = 0;
    double coverage = 0;        // fraction >= threshold
    double gradientEnergy = 0;  // mean squared gradient (per domain unit)
    double laplacianRms = 0;
    double entropyBits = 0;     // histogram entropy over [min,max]
    int localMaxima = 0, localMinima = 0;  // strict 4-neighbour extrema
    double symmetryErrorX = 0;  // mean |v(x,y)-v(-x,y)| (grid must span 0)
    double symmetryErrorY = 0;
};
[[nodiscard]] FieldStats17 fieldStats(const Grid17& g,
                                      double threshold = 0.5,
                                      int histogramBins = 32);
// Bilinear sample of a grid at a domain point (clamped to the edges).
[[nodiscard]] double sampleGridBilinear(const Grid17& g, Vec2 p) noexcept;
// Central-difference gradient (per domain unit) at a cell.
[[nodiscard]] Vec2 gridGradient(const Grid17& g, int col, int row) noexcept;

// Connected components of cells >= threshold (4- or 8-connectivity).
struct Components17 {
    int count = 0;
    int largestCells = 0;
    double largestFraction = 0;  // of above-threshold cells
    std::vector<int> sizes;      // descending
};
[[nodiscard]] Components17 componentsAbove(const Grid17& g, double threshold,
                                           bool eightConnected = false);

// Marching-squares iso-contour segments in domain coordinates.
struct Segment17 {
    Vec2 a, b;
    bool operator==(const Segment17&) const = default;
};
struct Contour17 {
    std::vector<Segment17> segments;
    double totalLength = 0;  // domain units
};
[[nodiscard]] Contour17 contourSegments(const Grid17& g, double isoLevel);

// Separable 2D DFT analysis (grid side capped at 256; larger grids are
// box-downsampled by integer factors first, reported in the result).
struct Spectrum17 {
    bool ok = false;
    int width = 0, height = 0;      // size actually transformed
    int peakBinX = 0, peakBinY = 0; // signed bins of the strongest AC term
    double peakCyclesX = 0, peakCyclesY = 0;  // cycles across the domain
    double peakMagnitude = 0;       // normalised so DC of a constant 1 = 1
    double dcFraction = 0;          // |DC| / sum of magnitudes
    double spectralEntropyBits = 0;
    double dominantAngleDeg = 0;    // direction of the peak wavevector
    double dominantWavelength = 0;  // domain units (0 if no AC peak)
};
[[nodiscard]] Spectrum17 analyseSpectrum(const Grid17& g);

// ------------------------------------------------------------------ curves
struct Epicycle17 {
    double radius = 0.5;
    double freq = 1.0;      // turns per parameter cycle (may be fractional)
    double phaseDeg = 0.0;
    bool operator==(const Epicycle17&) const = default;
};
// Sum of rotating vectors at parameter u (cycles). Classic Fourier drawing.
[[nodiscard]] Vec2 epicyclePoint(std::span<const Epicycle17> terms,
                                 double u) noexcept;
// Damped two-pendulum harmonograph at time tSec.
struct Harmonograph17 {
    double f1 = 2, f2 = 3, f3 = 3, f4 = 2;      // Hz-ish (cycles/sec)
    double p1Deg = 0, p2Deg = 90, p3Deg = 0, p4Deg = 0;
    double a1 = 0.5, a2 = 0.5, a3 = 0.5, a4 = 0.5;
    double damping = 0.05;  // exponential decay per second
    bool operator==(const Harmonograph17&) const = default;
};
[[nodiscard]] Vec2 harmonographPoint(const Harmonograph17& h,
                                     double tSec) noexcept;
// Hypotrochoid (spirograph): ring R, wheel r, pen offset d, u in cycles.
[[nodiscard]] Vec2 spirographPoint(double ringR, double wheelR, double penD,
                                   double u) noexcept;
// Golden-angle phyllotaxis: n points in the unit disc, radius ~ sqrt(i).
[[nodiscard]] std::vector<Vec2> phyllotaxisPoints(int n,
                                                  double divergenceDeg = 137.50776405003785);
// Iterated function system (chaos game, deterministic seed). Each affine
// map is [a b c d e f]: x' = a x + b y + e, y' = c x + d y + f.
struct Affine17 {
    double a = 0.5, b = 0, c = 0, d = 0.5, e = 0, f = 0;
    double weight = 1.0;
    bool operator==(const Affine17&) const = default;
};
[[nodiscard]] std::vector<Vec2> ifsPoints(std::span<const Affine17> maps,
                                          int n, std::uint64_t seed = 17,
                                          int burnIn = 32);
// Sierpinski triangle / Barnsley fern map sets (fern scaled to ~unit).
[[nodiscard]] std::vector<Affine17> sierpinskiMaps();
[[nodiscard]] std::vector<Affine17> barnsleyMaps();

// Polyline geometry: total length, point at arc-length fraction, and
// closest-point query (distance + arc-length fraction of the closest
// point). `closed` joins last back to first.
[[nodiscard]] double polylineLength(std::span<const Vec2> pts,
                                    bool closed = false) noexcept;
[[nodiscard]] Vec2 polylinePointAt(std::span<const Vec2> pts, double frac01,
                                   bool closed = false) noexcept;
struct Closest17 {
    double distance = 0;
    double arcFrac = 0;   // 0..1 along the polyline
    Vec2 point;
    int segment = -1;
};
[[nodiscard]] Closest17 closestOnPolyline(std::span<const Vec2> pts, Vec2 p,
                                          bool closed = false) noexcept;
// Resample a polyline to n arc-length-uniform points.
[[nodiscard]] std::vector<Vec2> resamplePolyline(std::span<const Vec2> pts,
                                                 int n, bool closed = false);

// L-systems: parallel rewriting with a hard size cap (truncation is
// reported, never silent), then turtle interpretation to segments.
// Turtle symbols: F draw, f move, + - turn, [ ] push/pop, | reverse.
struct LSystem17 {
    std::string axiom = "F";
    std::vector<std::pair<char, std::string>> rules;
    int iterations = 4;
    double angleDeg = 25.0;
    double step = 0.1;
    std::string drawSymbols = "F";  // symbols that draw (f always moves)
    bool operator==(const LSystem17&) const = default;
};
struct LSystemResult17 {
    bool ok = false;
    bool truncated = false;
    std::vector<Issue> issues;
    std::string expanded;
    std::vector<Segment17> segments;
    double totalLength = 0;
    Vec2 boundsMin, boundsMax;
    int branchCount = 0;   // '[' pushes
    int maxDepth = 0;
};
[[nodiscard]] std::vector<Issue> validateLSystem(const LSystem17& ls);
[[nodiscard]] LSystemResult17 runLSystem(const LSystem17& ls);
// Named classics: "koch", "dragon", "plant", "sierpinski-arrowhead".
[[nodiscard]] bool lsystemPreset(std::string_view name, LSystem17& out);

// ------------------------------------------------------------------- bakes
// Project layout fixtures into the pattern domain (aspect preserved,
// centred). Exposed so callers can preview where fixtures land.
[[nodiscard]] std::vector<Vec2> projectLayout(const Layout13& layout,
                                              Plane17 plane,
                                              double extentScale = 1.0);
// Pattern bake: Dimmer/Pan/Tilt/Red/Green/Blue per fixture per frame.
// Dimmer = shaped field, RGB = palette(field) * dimmer, aim at the
// (optionally orbiting) target.
[[nodiscard]] BakeResult17 renderPatternBake(const Layout13& layout,
                                             int frames,
                                             const PatternConfig17& cfg);
// Curve bake: fixtures light by proximity to a polyline in pattern
// domain, with an optional brightness pulse travelling along arc length.
struct CurveConfig17 {
    double width = 0.12;       // gaussian falloff sigma (domain units)
    double pulseWidth = 0.08;  // arc-fraction sigma; 0 = no pulse
    double pulseSpeedHz = 0.25;
    double floor01 = 0.0;      // residual glow far from the curve
    bool closed = false;
    Plane17 plane = Plane17::XY;
    double extentScale = 1.0;
    double fps = 30.0;
    Vec3 aimTarget{0, 1.5, 0};
    Palette13 palette{{0, 0.02, 0.02, 0.10},
                      {0.5, 0.10, 0.45, 0.95},
                      {1, 1.0, 0.85, 0.55}};
    bool operator==(const CurveConfig17&) const = default;
};
[[nodiscard]] std::vector<Issue> validateCurveConfig(const CurveConfig17& c);
[[nodiscard]] BakeResult17 renderCurveBake(const Layout13& layout, int frames,
                                           std::span<const Vec2> curve,
                                           const CurveConfig17& cfg);
// Multiply an existing bake's Dimmer/Red/Green/Blue by the pattern value
// per fixture/frame (strength 0..1 blends the mask in). NaN cells stay
// NaN; other attributes untouched. Shape mismatch -> copy unchanged.
[[nodiscard]] fx9::BakedShow9 applyPatternMask(const fx9::BakedShow9& baked,
                                               const Layout13& layout,
                                               const PatternConfig17& cfg,
                                               double strength01 = 1.0);

// Temporal audit of a bake's dimmer column: how violently it moves.
// flashEstimate counts mean-dimmer direction reversals whose swing
// exceeds swingThreshold, per second — a model estimate for preview,
// NOT a photosafety compliance claim.
struct TemporalAudit17 {
    bool ok = false;
    double maxDelta = 0;        // largest per-cell frame-to-frame jump
    double meanAbsDelta = 0;
    double flashEstimateHz = 0;
    int framesOverDelta = 0;    // frames containing a jump > deltaLimit
    double deltaLimit = 0.5;
    int nanCells = 0;
};
[[nodiscard]] TemporalAudit17 auditTemporal(const fx9::BakedShow9& baked,
                                            double deltaLimit = 0.5,
                                            double swingThreshold = 0.2);

// ------------------------------------------------------- presets/text/AI
[[nodiscard]] std::vector<PatternConfig17> patternPresets();
[[nodiscard]] bool patternPresetByName(std::string_view name,
                                       PatternConfig17& out);
// Atomic line-based interchange (output untouched on parse error).
[[nodiscard]] std::string patternToText(const PatternConfig17& c);
[[nodiscard]] bool patternFromText(std::string_view text,
                                   PatternConfig17& out,
                                   std::vector<Issue>* issues = nullptr);
[[nodiscard]] std::string sourcesToText(std::span<const WaveSource17> sources);
[[nodiscard]] bool sourcesFromText(std::string_view text,
                                   std::vector<WaveSource17>& out,
                                   std::vector<Issue>* issues = nullptr);

struct PatternSuggestion17 {
    FieldKind17 kind = FieldKind17::Interference;
    std::string presetName;
    PatternConfig17 config;   // preset, energy-adjusted; preview before use
    double confidence = 0;    // 0..1, teach-biased
    std::string rationale;
};
// Offline deterministic intent mapping (EN + IT keywords). Returns a
// candidate config only — applying it stays a validated, undoable act
// for the caller, per the AI-native rules.
[[nodiscard]] PatternSuggestion17 suggestPattern(
    std::string_view intent, double energy,
    const fx2::TeachLog* teach = nullptr);
[[nodiscard]] std::string explainPattern(const PatternConfig17& c);
[[nodiscard]] std::string explainStats(const FieldStats17& s);
[[nodiscard]] std::string explainSpectrum(const Spectrum17& s);
[[nodiscard]] std::string explainAudit(const TemporalAudit17& a);

} // namespace lumen::fx17
