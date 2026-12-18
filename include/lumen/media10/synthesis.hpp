#pragma once
// LUMEN media10 — deterministic procedural synthesis depth: seeded
// value/gradient (Perlin-style) noise, fBm, ridged noise, Worley
// cellular noise, domain warping, marble/wood/plasma patterns and
// palette-mapped rendering. Periodic (tileable) lattice option for
// seamless LED-wall loops. Pure functions of (seed, x, y): same input,
// same output, on every platform. No GPU, no output device.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media10 {

// Deterministic 32-bit integer hash of a lattice point (platform-stable).
std::uint32_t latticeHash(std::uint32_t seed, int x, int y);
// Hash mapped to 0..1.
double hashUnit(std::uint32_t seed, int x, int y);

// Smooth value noise. period>0 wraps the lattice with that period in
// lattice cells, making the field tileable over `period` units.
double valueNoise(std::uint32_t seed, double x, double y, int period = 0);
// Gradient (Perlin-style) noise, roughly -1..1 (not clamped).
double gradientNoise(std::uint32_t seed, double x, double y, int period = 0);

struct WorleyResult {
    double f1 = 0;        // distance to nearest feature point
    double f2 = 0;        // distance to second nearest
    double edge = 0;      // f2 - f1 (small near cell borders)
    std::uint32_t cellId = 0;
};
WorleyResult worleyNoise(std::uint32_t seed, double x, double y, int period = 0);

enum class NoiseKind { Value, Gradient, Ridged, Cellular };
// Fractal Brownian motion, normalized to roughly 0..1 for Value/Ridged/
// Cellular and -1..1 for Gradient. octaves clamped 1..12; period>0 keeps
// every octave tileable (period doubles per octave).
double fbm(std::uint32_t seed, double x, double y, int octaves = 4,
           double lacunarity = 2.0, double gain = 0.5,
           NoiseKind kind = NoiseKind::Value, int period = 0);
// Domain-warped fBm: sample fbm at p + strength * fbm(p + offset).
double domainWarpedFbm(std::uint32_t seed, double x, double y, double strength = 1.0,
                       int octaves = 4, int period = 0);

// Classic closed-form patterns, all returning 0..1.
double marblePattern(std::uint32_t seed, double x, double y, double turbulence = 4.0);
double woodPattern(std::uint32_t seed, double x, double y, double rings = 8.0);
double plasmaPattern(double x, double y, double phase = 0.0);

// ---- palette-mapped rendering ---------------------------------------------------
struct PaletteStop { double at = 0; ledvideo::Pixel color{}; };
// Sorted-by-`at` stops; sampling clamps outside the stop range and
// linearly interpolates in RGBA. Empty palette -> transparent black.
ledvideo::Pixel samplePalette(const std::vector<PaletteStop>& palette, double t);
std::vector<PaletteStop> builtinPalette(const std::string& name); // ember|ice|viridis-ish|mono
std::vector<std::string> builtinPaletteNames();

struct NoiseRenderParams {
    std::uint32_t seed = 1;
    double scale = 4.0;      // lattice cells across the frame width
    int octaves = 4;
    double lacunarity = 2.0;
    double gain = 0.5;
    NoiseKind kind = NoiseKind::Value;
    double warpStrength = 0.0;
    bool tileable = false;   // period = round(scale) cells
    std::vector<PaletteStop> palette; // empty -> mono
};
// Render into a virtual frame. Non-positive size/scale -> invalid frame.
ledvideo::Frame renderNoise(int w, int h, const NoiseRenderParams& params);
enum class PatternKind { Marble, Wood, Plasma };
ledvideo::Frame renderPattern(int w, int h, PatternKind kind, std::uint32_t seed = 1,
                              double scale = 1.0,
                              const std::vector<PaletteStop>& palette = {});
// Seam error of a rendered tile: mean absolute RGB difference between
// opposite edges, 0..1. 0 for a perfectly tileable render (approx, since
// edge pixels sample cell centres). Invalid frame -> -1.
double tileSeamError(const ledvideo::Frame& tile);
// Serialize/parse render params (seed/scale/octaves/kind/tileable) for
// show-file storage. Palette is stored by builtin name only.
std::string serializeNoiseParams(const NoiseRenderParams& params,
                                 const std::string& paletteName = "mono");
std::optional<NoiseRenderParams> parseNoiseParams(const std::string& text,
                                                  std::string* paletteNameOut = nullptr);

} // namespace lumen::media10
