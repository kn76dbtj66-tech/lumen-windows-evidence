#pragma once
// LUMEN color6 — 1D shaper + 3D colour LUTs: build/compose/blend/resample,
// trilinear & tetrahedral interpolation, approximate inversion, identity
// deviation / smoothness / clipping analysis, .cube import/export and
// Hald CLUT pixel encode/decode. Values are plain RGB triples (encoded or
// linear, caller's choice); demo mode only, nothing is transmitted.
#include "lumen/color/color.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color6 {

using color::LinearRgb;
using color::Srgb;
using RgbTriple = std::array<double, 3>;

// --------------------------------------------------------------- 1D shaper
struct Lut1D {
    std::vector<RgbTriple> entries; // >= 2, evenly spaced over [0,1] input
    [[nodiscard]] bool isValid() const;
    [[nodiscard]] RgbTriple apply(const RgbTriple& in) const; // clamped input
    static Lut1D identity(std::size_t size = 256);
    static Lut1D gamma(double exponent, std::size_t size = 256); // x^exponent
    static Lut1D fromFunction(std::size_t size,
                              const std::function<RgbTriple(double)>& f);
};

// ----------------------------------------------------------------- 3D LUT
enum class LutInterp { Trilinear, Tetrahedral };
const char* lutInterpName(LutInterp i);
std::optional<LutInterp> lutInterpFromName(const std::string& name);

struct Lut3D {
    int size = 0;                        // nodes per axis, 2..65
    std::vector<RgbTriple> nodes;        // size^3, red fastest (.cube order)
    RgbTriple domainMin{0, 0, 0};
    RgbTriple domainMax{1, 1, 1};
    [[nodiscard]] bool isValid() const;
    [[nodiscard]] std::size_t index(int r, int g, int b) const;
    [[nodiscard]] RgbTriple nodeAt(int r, int g, int b) const;
    // Inputs outside the domain are clamped to it (standard .cube behaviour).
    [[nodiscard]] RgbTriple apply(const RgbTriple& in,
                                  LutInterp interp = LutInterp::Tetrahedral) const;
    [[nodiscard]] Srgb applySrgb(const Srgb& c,
                                 LutInterp interp = LutInterp::Tetrahedral) const;
    [[nodiscard]] std::vector<RgbTriple> applyBatch(
        const std::vector<RgbTriple>& in,
        LutInterp interp = LutInterp::Tetrahedral) const;

    static Lut3D identity(int size = 17);
    static Lut3D fromFunction(
        int size, const std::function<RgbTriple(const RgbTriple&)>& f);
    // Per-channel 1D curves baked into a 3D LUT.
    static Lut3D fromLut1D(const Lut1D& shaper, int size = 17);
};

struct CubeLut {
    std::string title;
    std::optional<Lut1D> shaper; // applied before the 3D LUT
    Lut3D lut;
    [[nodiscard]] bool isValid() const;
    [[nodiscard]] RgbTriple apply(const RgbTriple& in,
                                  LutInterp interp = LutInterp::Tetrahedral) const;
};

// Compose: result(x) = outer(inner(x)), resampled at `size` nodes/axis.
Lut3D composeLuts(const Lut3D& outer, const Lut3D& inner, int size = 0);
Lut3D blendLuts(const Lut3D& a, const Lut3D& b, double t01); // same size only
Lut3D resampleLut(const Lut3D& lut, int newSize);
// out = offset + scale * (in - pivot), baked node-wise.
Lut3D adjustLut(const Lut3D& lut, double scale, double offset = 0.0,
                double pivot = 0.5);
// Approximate inverse LUT (Gauss-Newton per node, warm-started). Works for
// well-behaved invertible transforms; check inverseResidual() afterwards.
Lut3D invertLut(const Lut3D& lut, int size = 0);

struct LutStats {
    bool valid = false;
    double identityMaxDev = 0;   // max |node - identity| over all nodes
    double identityMeanDev = 0;
    double maxNeighborStep = 0;  // largest output jump between adjacent nodes
    double clippedFraction = 0;  // nodes with any channel outside [0,1]
    double monotonicFraction = 1; // adjacent steps moving the "right" way
    RgbTriple outMin{0, 0, 0}, outMax{0, 0, 0};
};
LutStats analyzeLut(const Lut3D& lut);
// Max |inverse(original(x)) - x| over a probe grid (0 for a perfect inverse).
double inverseResidual(const Lut3D& original, const Lut3D& inverse,
                       int probesPerAxis = 9);

// ------------------------------------------------------------- .cube I/O
struct CubeParseResult {
    std::optional<CubeLut> lut;
    std::string error;   // empty on success; includes 1-based line number
    int errorLine = 0;
};
CubeParseResult parseCube(const std::string& text);
std::string formatCube(const CubeLut& cube, int precision = 6);

// -------------------------------------------------------------- Hald CLUT
// Level L -> LUT size L^2, image (L^3) x (L^3) pixels, row-major RGB.
// Identity Hald pixels can be graded externally and decoded back.
int haldLutSize(int level);                 // level^2, 0 if level invalid
std::vector<RgbTriple> haldIdentityPixels(int level);
std::optional<Lut3D> lutFromHaldPixels(const std::vector<RgbTriple>& pixels,
                                       int level);
std::vector<RgbTriple> haldPixelsFromLut(const Lut3D& lut, int level);

} // namespace lumen::color6
