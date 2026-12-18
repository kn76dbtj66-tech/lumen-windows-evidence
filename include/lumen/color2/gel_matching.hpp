#pragma once
// LUMEN color2 — gel matching depth: ranked single/stack matches with a
// dimmer allowance and transmission-aware scoring, chromaticity-only
// matching, required-transmittance inversion, correction-gel selection for
// a Kelvin shift, brightest-within-tolerance search and gel-vs-LED
// comparison. Gels are the original lumen::color library approximations.
#include "lumen/color/color.hpp"
#include "lumen/color/gel.hpp"
#include "lumen/color/mixing.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color2 {

using color::EmitterSet;
using color::Gel;
using color::Srgb;
using color::Xy;
using color::GelCategory;
using color::LinearRgb;
using color::MixResult;

struct GelMatchOptions {
    double sourceKelvin = 3200.0;      // lamp behind the gel
    double transmissionWeight = 2.0;   // score penalty per unit lost light
    bool allowStacks = true;           // also search 2-gel stacks
    std::size_t maxStack = 2;          // 1 or 2 (higher values clamp to 2)
    bool excludeDiffusion = true;      // frosts are not color matches
    bool allowDimmer = true;           // dim lamp to match target luminance
    double minTransmission = 0.0;      // reject darker gels/stacks
    std::optional<GelCategory> onlyCategory; // singles only when set
};

struct GelMatch2 {
    std::vector<Gel> gels;             // 1 or 2 gels, stack order
    Srgb achieved{};                   // preview incl. dimmer allowance
    double deltaE = 0.0;               // CIEDE2000 vs target
    double transmissionY = 1.0;        // luminous transmission of the stack
    double dimmer = 1.0;               // lamp level needed (<= 1)
    double score = 0.0;                // deltaE + weight*(1-transmissionY)
    [[nodiscard]] std::string describe() const; // "Deep Amber + CTO Half"
};

// Best matches first (by score). Empty when the library is filtered away.
std::vector<GelMatch2> matchGel(const Srgb& target, std::size_t count = 5,
                                const GelMatchOptions& opts = {});

// Luminance-free matching: rank by CIE 1960 uv distance of chromaticity.
// deltaE field carries uv distance * 1000 (so 1.0 ~= 0.001 uv, ~1 MacAdam
// step order of magnitude); score equals deltaE.
std::vector<GelMatch2> matchGelChromaticity(Xy targetXy, std::size_t count = 5,
                                            const GelMatchOptions& opts = {});

// Per-channel transmittance that turns `source` into `target` (linear RGB),
// clamped to 0..1; a zero source channel yields 1 (cannot be recovered).
LinearRgb requiredTransmittance(const LinearRgb& source,
                                const LinearRgb& target);

// Brightest single gel/stack whose deltaE stays within tolerance, if any.
std::optional<GelMatch2> brightestGelWithin(const Srgb& target,
                                            double maxDeltaE,
                                            const GelMatchOptions& opts = {});

// Best color gel combined with exactly one correction gel (CTO/CTB/green).
std::vector<GelMatch2> matchGelWithCorrection(const Srgb& target,
                                              std::size_t count = 5,
                                              const GelMatchOptions& opts = {});

struct KelvinShiftMatch {
    std::vector<Gel> gels;       // correction gel(s), possibly empty
    double achievedKelvin = 0;   // source shifted by summed mired shift
    double kelvinError = 0;      // achieved - requested target
    double transmissionY = 1.0;
};
// Correction gel (or pair) whose mired shift best moves fromKelvin to
// toKelvin. A shift under ~5 mired needs no gel (empty stack).
KelvinShiftMatch gelForKelvinShift(double fromKelvin, double toKelvin);

struct GelVsEmitter {
    std::optional<GelMatch2> bestGel;
    MixResult emitterMix;
    bool gelCloser = false;      // gel deltaE < emitter deltaE
};
// "Gel in a tungsten fixture, or mix it on the LED?" — both scored vs target.
GelVsEmitter compareGelVsEmitters(const Srgb& target, const EmitterSet& set,
                                  const GelMatchOptions& opts = {});

} // namespace lumen::color2
