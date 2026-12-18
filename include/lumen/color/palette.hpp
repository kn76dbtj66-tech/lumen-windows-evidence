#pragma once
// LUMEN color science — palette generation + AI hooks.
// Deterministic harmony / gradient generation, mood seeds, and the
// read/suggest/preview/apply/teach/explain contract the AI director uses:
// suggestions carry confidence + rationale, applies are validated intents
// (never direct mutation), and Teach feedback adapts future suggestions.
#include "lumen/color/color.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lumen::color {

enum class Harmony {
    Complementary, SplitComplementary, Analogous, Triadic,
    Tetradic, Square, Monochromatic
};
const char* harmonyName(Harmony h);
// Hue offsets (degrees) defining each harmony, base color first.
std::vector<double> harmonyHueOffsets(Harmony h);

std::vector<Srgb> harmonyPalette(const Srgb& base, Harmony harmony, size_t count = 0);

enum class InterpolationSpace { Lab, Lch, LinearRgb, Srgb };
enum class Easing { Linear, SmoothStep, EaseIn, EaseOut };
std::vector<Srgb> gradient(const Srgb& from, const Srgb& to, size_t steps,
                           InterpolationSpace space = InterpolationSpace::Lch,
                           Easing easing = Easing::Linear);
Srgb interpolate(const Srgb& a, const Srgb& b, double t,
                 InterpolationSpace space = InterpolationSpace::Lch);

// Original mood seeds (name -> base colors). Unknown mood -> empty.
std::vector<std::string> moodNames();
std::vector<Srgb> moodSeedColors(const std::string& mood);

// ------------------------------------------------------------- AI hooks
struct PaletteRequest {
    Srgb seed{0.39, 0.40, 0.95};
    Harmony harmony = Harmony::Triadic;
    size_t count = 5;
    double minDeltaE = 12.0;    // minimum pairwise separation requested
    double warmthBias = 0.0;    // -1 cool .. +1 warm
    double saturationBias = 0.0;// -1 muted .. +1 vivid
    std::string mood;           // optional mood name, overrides seed hue family
    std::uint64_t rngSeed = 42; // deterministic per seed
};

struct PaletteSuggestion {
    std::vector<Srgb> colors;
    double confidence = 0.0;            // 0..1
    double minPairwiseDeltaE = 0.0;
    std::vector<std::string> rationale; // explainability log lines
};

struct IntentValidation {
    bool ok = false;
    std::vector<std::string> issues;    // blocking problems
    std::vector<std::string> warnings;  // non-blocking (e.g. harsh contrast)
};
// Validate an AI-proposed palette before apply: count, finiteness,
// separation, and flashing-risk luminance jumps between neighbours.
IntentValidation validatePaletteIntent(const std::vector<Srgb>& colors,
                                       size_t maxCount = 16,
                                       double minDeltaE = 4.0,
                                       double maxLuminanceJump = 0.85);

class PaletteAdvisor {
public:
    virtual ~PaletteAdvisor() = default;
    // read/suggest
    virtual PaletteSuggestion suggest(const PaletteRequest& request) = 0;
    // explain: human-readable account of a suggestion
    virtual std::string explain(const PaletteSuggestion& suggestion) const = 0;
    // teach: operator accepted/rejected a suggestion; adapt preferences
    virtual void teach(const PaletteSuggestion& suggestion, bool accepted) = 0;
};

// Deterministic rule-based advisor (offline, zero-cost). Teach feedback
// shifts its internal warmth/saturation preference, bounded to +-0.6.
class RuleBasedPaletteAdvisor : public PaletteAdvisor {
public:
    PaletteSuggestion suggest(const PaletteRequest& request) override;
    std::string explain(const PaletteSuggestion& suggestion) const override;
    void teach(const PaletteSuggestion& suggestion, bool accepted) override;
    [[nodiscard]] double learnedWarmth() const { return warmth_; }
    [[nodiscard]] double learnedSaturation() const { return saturation_; }
    [[nodiscard]] int teachCount() const { return teachCount_; }

private:
    double warmth_ = 0.0, saturation_ = 0.0;
    int teachCount_ = 0;
};

double minPairwiseDeltaE(const std::vector<Srgb>& colors);

} // namespace lumen::color
