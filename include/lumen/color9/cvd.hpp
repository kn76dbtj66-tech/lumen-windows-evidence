#pragma once
// LUMEN color9 — colour-vision-deficiency (CVD) depth: daltonization
// (error-redistribution correction), pairwise palette auditing under
// simulation, lightness-based palette repair, confusion-line geometry
// (copunctal points), severity sweeps and deterministic Ishihara-style
// dot-plate generation. Simulation itself is lumen::color2's Machado-
// style matrices; this layer builds workflow on top. Preview aid only —
// not a diagnostic tool. Virtual colours only; no physical output.
#include "lumen/color/color.hpp"
#include "lumen/color2/palette_gen.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::color9 {

using color::Srgb;
using color::Xy;
using color2::CvdType;

// ------------------------------------------------------------ daltonize
// Daltonization by opponent-axis rotation in OKLab: the confused axis
// (a* red-green, or b* blue-yellow for tritan) is mapped onto the
// surviving axis, so confusable colours separate along a hue direction
// the deficient viewer can still see. Lightness is preserved.
// severity 0 returns the input; 1 is full dichromacy correction.
Srgb daltonize(const Srgb& c, CvdType type, double severity = 1.0);
std::vector<Srgb> daltonizePalette(const std::vector<Srgb>& palette, CvdType type,
                                   double severity = 1.0);
// How much a colour moves under daltonization (CIEDE2000); 0 for greys.
double daltonizeShift(const Srgb& c, CvdType type, double severity = 1.0);

// ------------------------------------------------------------ audit
struct CvdPair {
    std::size_t i = 0, j = 0;
    double deltaOriginal = 0;  // CIEDE2000 before simulation
    double deltaSimulated = 0; // CIEDE2000 as the deficient viewer sees it
    double retention = 1;      // simulated / original (1 = fully kept)
};
struct CvdAudit {
    CvdType type = CvdType::Protanopia;
    double severity = 1;
    std::vector<CvdPair> pairs; // all i<j, worst retention first
    double worstDeltaSimulated = 0;
    double meanRetention = 1;
    double passFraction = 1; // pairs with deltaSimulated >= minDeltaE
    double minDeltaE = 8;
    std::string explain;
};
CvdAudit auditPaletteCvd(const std::vector<Srgb>& palette, CvdType type,
                         double severity = 1.0, double minDeltaE = 8.0);
// Audit all four deficiency types at once (protan/deutan/tritan/achroma).
std::vector<CvdAudit> auditPaletteAllCvd(const std::vector<Srgb>& palette,
                                         double severity = 1.0,
                                         double minDeltaE = 8.0);
// Worst simulated pairwise deltaE as severity sweeps 0..1 (monotone-ish
// decreasing); useful for anomalous-trichromacy robustness checks.
std::vector<double> severitySweep(const std::vector<Srgb>& palette, CvdType type,
                                  std::size_t steps = 11);

// ------------------------------------------------------------ repair
struct CvdRepair {
    std::vector<Srgb> colors;
    CvdAudit before;
    CvdAudit after;
    int adjustedCount = 0;
};
// Push confusable colours apart in OKLab lightness (hue kept) until every
// pair clears minDeltaE under simulation or the iteration budget ends.
// Honest: check `after.passFraction` — some palettes cannot fully repair.
CvdRepair repairPaletteForCvd(const std::vector<Srgb>& palette, CvdType type,
                              double severity = 1.0, double minDeltaE = 8.0,
                              int maxIterations = 200);

// ------------------------------------------------- confusion geometry
// Copunctal point: chromaticities on a line through this point (in CIE xy)
// are confused by the corresponding dichromat. Achromatopsia has none
// (returns D65 white; every hue collapses to lightness).
Xy copunctalPoint(CvdType type);
// Angle (deg, xy plane) of the confusion line through chromaticity `xy`.
double confusionLineAngleDeg(Xy xy, CvdType type);
// True when two chromaticities lie (nearly) on one confusion line:
// angular difference of their copunctal directions below tolerance.
bool onSameConfusionLine(Xy a, Xy b, CvdType type, double toleranceDeg = 2.0);

// ------------------------------------------------------------ Ishihara
// 3x5 digit masks ('#' = foreground) used by the plate generator.
std::vector<std::string> digitMaskRows(int digit);
struct PlateDot {
    double x = 0, y = 0; // unit disc, centre 0,0 radius 1
    double radius = 0.03;
    bool foreground = false;
    Srgb color{};
};
struct IshiharaPlate {
    int digit = 0;
    std::vector<PlateDot> dots;
    Srgb foregroundBase{};
    Srgb backgroundBase{};
};
// Deterministic dot plate: digit dots in fg hue family, field dots in bg
// family, per-dot lightness jitter so the digit is not readable by
// luminance alone. Same seed -> same plate.
IshiharaPlate makeIshiharaPlate(int digit, const Srgb& foreground,
                                const Srgb& background, std::uint64_t seed = 1,
                                std::size_t dotCount = 600);
// Fraction of the foreground/background base separation lost under
// simulation: ~1 means the digit vanishes for that viewer, 0 means the
// full original separation is retained.
double plateVanishingScore(const IshiharaPlate& plate, CvdType type,
                           double severity = 1.0);

std::string explainCvd(CvdType type, double severity = 1.0);

} // namespace lumen::color9
