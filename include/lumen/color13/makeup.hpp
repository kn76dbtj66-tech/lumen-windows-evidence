#pragma once
// LUMEN color13 — stage makeup & skin colour under coloured light:
// diverse skin-tone presets, foundation shade matching by CIEDE2000,
// illuminant cast on skin, complementary colour-corrector neutralisation
// (green vs redness, peach vs dark circles...), lip/blush contrast and
// how makeup contrast washes out with viewing distance. Skin ITA and
// chart work live in color9, memory skin colours in color11; this is
// the makeup-design layer. Presets are original planning approximations
// across a range of skin tones, not measured data. Virtual colours only.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color13 {

using color::Lab;
using color::LinearRgb;
using color::Srgb;

enum class Undertone { Cool, Neutral, Warm, Olive };
const char* undertoneName(Undertone u);

struct SkinTone {
    std::string name;
    Srgb color{}; // bare-skin preview under D65-like white
    Undertone undertone = Undertone::Neutral;
};
// Six-step range from very fair to deep, mixed undertones.
std::vector<SkinTone> skinTones();
std::optional<SkinTone> skinToneByName(const std::string& name);
// Nearest preset to an arbitrary skin colour, with its delta-E.
struct SkinMatch {
    SkinTone tone;
    double deltaE = 0;
};
SkinMatch nearestSkinTone(const Srgb& color);

// ------------------------------------------------------------- foundation
struct FoundationShade {
    std::string name;
    Srgb color{};
    Undertone undertone = Undertone::Neutral;
};
// Planning shade range spanning the skin-tone presets.
std::vector<FoundationShade> foundationShades();
// Shades ranked best-first for a skin colour (CIEDE2000 ascending).
std::vector<FoundationShade> rankFoundations(const Srgb& skin);
// Best shade + its delta-E + margin over the runner-up (small margin =
// ambiguous match, worth a swatch test).
struct FoundationMatch {
    FoundationShade shade;
    double deltaE = 0;
    double marginOverRunnerUp = 0;
};
FoundationMatch bestFoundation(const Srgb& skin);
// A foundation is a match when delta-E <= 2 (barely perceptible) —
// stricter than general colour matching because it sits on skin.
bool isFoundationMatch(double deltaE);

// ------------------------------------------------------ light cast on skin
// Skin preview under a coloured stage light (linear-light multiply,
// normalised so white light returns the skin colour unchanged).
Srgb skinUnderLight(const Srgb& skin, const LinearRgb& light);
// How far the light drags the skin colour from its white-light look.
double skinCastDeltaE(const Srgb& skin, const LinearRgb& light);
// Light colour that would restore the skin's white-light appearance
// (per-channel inverse, capped): the "skin-tone rescue" gel direction.
// Channels where skin is ~0 return 1 (nothing to rescue).
LinearRgb rescueLightForSkin(const Srgb& skin, const LinearRgb& light,
                             double maxGain = 4.0);

// ------------------------------------------------------------- correctors
enum class SkinConcern { Redness, Sallowness, DarkCircles, Bruise, Dullness };
const char* skinConcernName(SkinConcern c);
struct Corrector {
    SkinConcern concern;
    Srgb color{};          // corrector pigment preview
    std::string rationale; // why this hue neutralises the concern
};
Corrector correctorFor(SkinConcern concern);
// Skin with corrector blended over it at coverage alpha (linear light).
Srgb applyCorrector(const Srgb& skin, const Corrector& corrector, double alpha);
// Chroma (Lab C*) reduction achieved — neutralisation should lower it
// for a correctly chosen corrector at moderate alpha.
double neutralisationChromaDrop(const Srgb& skin, const Corrector& corrector,
                                double alpha);

// ------------------------------------------------------------ contrast
// Lip/blush feature contrast against skin: delta-E and luminance ratio.
double featureDeltaE(const Srgb& skin, const Srgb& feature);
double featureLuminanceRatio(const Srgb& skin, const Srgb& feature);
// Makeup contrast washout with distance: fine detail blends toward the
// surrounding skin/background. Returns the feature colour as seen from
// distanceM (featureSizeM = feature width); at distance 0 unchanged.
Srgb featureAtDistance(const Srgb& feature, const Srgb& surround,
                       double featureSizeM, double distanceM);
// Distance at which feature-vs-surround delta-E halves (bisection).
double halfContrastDistanceM(const Srgb& feature, const Srgb& surround,
                             double featureSizeM);

std::string explainMakeup(const Srgb& skin, const LinearRgb& light);

} // namespace lumen::color13
