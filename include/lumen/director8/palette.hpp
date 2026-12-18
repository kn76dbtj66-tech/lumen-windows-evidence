#pragma once
// Palette legibility: does the granted colour picture actually read?
// Earlier waves capped how *much* light; none looked at whether the
// hues fight each other — muddy near-duplicate hues, complementary
// pairs vibrating at full saturation/contrast, a red+green pair that
// collapses for red-green colour-vision deficiency, saturated red
// under strobe, or the same hue family held so long the show goes
// monochrome by accident (motif memory in director6 recalls themes on
// purpose; this catches monotony nobody chose).
//
// Honest limits: hue-only heuristics on the intent palette. This is
// NOT a colour-vision simulation (no LMS transform, no per-fixture
// spectra) and NOT a photosafety assessment. The only remedies are
// tighten-only: cap saturation and contrast. Hues are never moved —
// recolouring the designer's look is not a guard's job.
#include "lumen/director8/access.hpp"
#include <deque>

namespace lumen::director8 {

struct PaletteConfig {
    double muddySeparation = 0.04;     // hue gap (0, this) reads muddy
    double vibrationSaturation = 0.75; // complementary pair above this
    double vibrationContrast = 0.7;
    double clashSaturationCap = 0.55;
    double clashContrastCap = 0.55;
    double saturatedRedSaturation = 0.85;
    std::size_t monotonyWindow = 12;   // granted looks remembered
    std::size_t monotonyMinSamples = 6;
    double monotonyHueTolerance = 0.05;
    double monotonyShare = 0.8;        // share in one hue family
    double monotonySaturationFactor = 0.85;
    bool valid(std::string* err = nullptr) const;
};

struct PaletteReport {
    int hueCount = 0;          // finite hues in [0,1)
    int invalidHues = 0;
    double minSeparation = -1; // -1 when fewer than 2 valid hues
    double meanHue = -1;       // circular mean, -1 when undefined
    double resultant = 0;      // circular concentration [0,1]
    bool duplicateHues = false;
    bool muddyHues = false;
    bool complementaryVibration = false;
    bool redGreenPair = false;
    bool saturatedRed = false;
    double legibility = 1.0;   // 1 = clean, penalties per finding
    std::vector<std::string> codes;
};

PaletteReport analyzePalette(const d2::Intent& intent,
                             const PaletteConfig& cfg = {});

struct MonotonyReport {
    std::size_t samples = 0;
    double dominantHue = -1;
    double share = 0;          // share of samples in the dominant family
    bool monotonous = false;
    std::vector<std::string> codes;
};

// Bounded memory of the dominant hue of granted virtual looks.
// House/emergency/blackout looks are not observed (egress light is
// not a colour choice); proposals never granted do not count.
class PaletteMemory {
public:
    explicit PaletteMemory(PaletteConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : PaletteConfig{}) {}
    const PaletteConfig& config() const { return cfg_; }
    void observe(const d2::Intent& granted, d3::Situation19 kind);
    MonotonyReport monotony() const;
    std::size_t size() const { return hues_.size(); }
    void reset() { hues_.clear(); }
    std::string serialize() const;
    static std::optional<PaletteMemory> parse(const std::string& text,
                                              PaletteConfig cfg = {},
                                              std::string* err = nullptr);
private:
    PaletteConfig cfg_;
    std::deque<double> hues_;  // dominant hue per granted look
};

struct GuardedPalette {
    d2::Intent intent;
    PaletteReport report;
    MonotonyReport monotony;
    std::vector<std::string> codes;
};

// Cap saturation/contrast when the palette clashes; desaturate a
// further factor when recent granted looks were monotonous.
// Emergency/house/blackout: exact passthrough (house colour is
// egress signage, not a look to grade).
GuardedPalette applyPalette(const d2::Intent& granted,
                            d3::Situation19 kind,
                            const PaletteConfig& cfg = {},
                            const PaletteMemory* memory = nullptr);

} // namespace lumen::director8
