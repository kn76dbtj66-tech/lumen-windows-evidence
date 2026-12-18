// LUMEN color science — palette generation + AI advisor hooks.
#include "lumen/color/palette.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <sstream>

namespace lumen::color {
namespace {
Srgb rotateHue(const Srgb& c, double deg, double satScale = 1.0, double valScale = 1.0) {
    Hsv hsv = srgbToHsv(c);
    hsv.hDeg = normalizeHueDeg(hsv.hDeg + deg);
    hsv.s = clamp01(hsv.s * satScale);
    hsv.v = clamp01(hsv.v * valScale);
    return hsvToSrgb(hsv);
}
double ease(double t, Easing e) {
    t = clamp01(t);
    switch (e) {
        case Easing::Linear: return t;
        case Easing::SmoothStep: return t * t * (3 - 2 * t);
        case Easing::EaseIn: return t * t;
        case Easing::EaseOut: return 1 - (1 - t) * (1 - t);
    }
    return t;
}
} // namespace

const char* harmonyName(Harmony h) {
    switch (h) {
        case Harmony::Complementary: return "Complementary";
        case Harmony::SplitComplementary: return "Split Complementary";
        case Harmony::Analogous: return "Analogous";
        case Harmony::Triadic: return "Triadic";
        case Harmony::Tetradic: return "Tetradic";
        case Harmony::Square: return "Square";
        case Harmony::Monochromatic: return "Monochromatic";
    }
    return "Triadic";
}

std::vector<double> harmonyHueOffsets(Harmony h) {
    switch (h) {
        case Harmony::Complementary: return {0, 180};
        case Harmony::SplitComplementary: return {0, 150, 210};
        case Harmony::Analogous: return {0, 30, 60, -30, -60};
        case Harmony::Triadic: return {0, 120, 240};
        case Harmony::Tetradic: return {0, 60, 180, 240};
        case Harmony::Square: return {0, 90, 180, 270};
        case Harmony::Monochromatic: return {0, 0, 0, 0, 0};
    }
    return {0};
}

std::vector<Srgb> harmonyPalette(const Srgb& base, Harmony harmony, size_t count) {
    const auto offsets = harmonyHueOffsets(harmony);
    const size_t n = count == 0 ? offsets.size() : count;
    std::vector<Srgb> out;
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const double off = offsets[i % offsets.size()];
        const size_t cycle = i / offsets.size();
        if (harmony == Harmony::Monochromatic) {
            // Walk value/saturation steps around the base.
            const double vScale = 1.0 - 0.16 * static_cast<double>(i % 5);
            const double sScale = 0.55 + 0.14 * static_cast<double>(i % 5);
            out.push_back(rotateHue(base, 0, sScale, vScale));
        } else {
            // Extra cycles become tints/shades of the harmony hues.
            const double vScale = cycle == 0 ? 1.0 : (cycle % 2 ? 0.72 : 1.0);
            const double sScale = cycle == 0 ? 1.0 : (cycle % 2 ? 1.0 : 0.55);
            out.push_back(rotateHue(base, off, sScale, vScale));
        }
    }
    return out;
}

Srgb interpolate(const Srgb& a, const Srgb& b, double t, InterpolationSpace space) {
    t = clamp01(t);
    switch (space) {
        case InterpolationSpace::Srgb:
            return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
        case InterpolationSpace::LinearRgb: {
            const LinearRgb la = a.toLinear(), lb = b.toLinear();
            return Srgb::fromLinear(la + (lb - la) * t);
        }
        case InterpolationSpace::Lab: {
            const Lab la = srgbToLab(a), lb = srgbToLab(b);
            return labToSrgb({la.l + (lb.l - la.l) * t, la.a + (lb.a - la.a) * t,
                              la.b + (lb.b - la.b) * t});
        }
        case InterpolationSpace::Lch: {
            const Lch la = labToLch(srgbToLab(a)), lb = labToLch(srgbToLab(b));
            double dh = lb.hDeg - la.hDeg; // shortest hue path
            if (dh > 180) dh -= 360;
            if (dh < -180) dh += 360;
            // Achromatic endpoints: adopt the other end's hue.
            const double h = la.c < 1e-4 ? lb.hDeg
                             : lb.c < 1e-4 ? la.hDeg
                                           : normalizeHueDeg(la.hDeg + dh * t);
            return labToSrgb(lchToLab({la.l + (lb.l - la.l) * t,
                                       la.c + (lb.c - la.c) * t, h}));
        }
    }
    return a;
}

std::vector<Srgb> gradient(const Srgb& from, const Srgb& to, size_t steps,
                           InterpolationSpace space, Easing easing) {
    std::vector<Srgb> out;
    if (steps == 0) return out;
    if (steps == 1) return {from};
    out.reserve(steps);
    for (size_t i = 0; i < steps; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(steps - 1);
        out.push_back(interpolate(from, to, ease(t, easing), space));
    }
    return out;
}

// ------------------------------------------------------------- moods
namespace {
const std::map<std::string, std::vector<Srgb>>& moods() {
    static const std::map<std::string, std::vector<Srgb>> kMoods = {
        {"sunset", {{0.98, 0.45, 0.20}, {0.95, 0.25, 0.45}, {0.45, 0.20, 0.65}}},
        {"ocean", {{0.05, 0.35, 0.75}, {0.05, 0.75, 0.80}, {0.55, 0.90, 0.85}}},
        {"forest", {{0.10, 0.45, 0.20}, {0.45, 0.75, 0.25}, {0.85, 0.80, 0.45}}},
        {"neon", {{0.95, 0.10, 0.75}, {0.10, 0.90, 0.95}, {0.60, 0.15, 0.98}}},
        {"pastel", {{0.98, 0.80, 0.85}, {0.80, 0.88, 0.98}, {0.82, 0.96, 0.85}}},
        {"fire", {{0.95, 0.20, 0.05}, {0.98, 0.55, 0.10}, {0.98, 0.85, 0.30}}},
        {"ice", {{0.75, 0.90, 0.98}, {0.35, 0.65, 0.95}, {0.90, 0.97, 1.00}}},
        {"royal", {{0.35, 0.10, 0.65}, {0.85, 0.65, 0.15}, {0.55, 0.05, 0.25}}},
        {"mono-warm", {{0.98, 0.80, 0.55}, {0.85, 0.55, 0.30}, {0.55, 0.32, 0.18}}},
        {"mono-cool", {{0.70, 0.85, 0.98}, {0.35, 0.55, 0.90}, {0.12, 0.25, 0.60}}},
    };
    return kMoods;
}
} // namespace
std::vector<std::string> moodNames() {
    std::vector<std::string> out;
    for (const auto& [name, _] : moods()) out.push_back(name);
    return out;
}
std::vector<Srgb> moodSeedColors(const std::string& mood) {
    const auto it = moods().find(mood);
    return it == moods().end() ? std::vector<Srgb>{} : it->second;
}

double minPairwiseDeltaE(const std::vector<Srgb>& colors) {
    if (colors.size() < 2) return 0.0;
    double best = 1e9;
    for (size_t i = 0; i < colors.size(); ++i)
        for (size_t j = i + 1; j < colors.size(); ++j)
            best = std::min(best, deltaE2000Srgb(colors[i], colors[j]));
    return best;
}

IntentValidation validatePaletteIntent(const std::vector<Srgb>& colors, size_t maxCount,
                                       double minDeltaE, double maxLuminanceJump) {
    IntentValidation v;
    if (colors.empty()) v.issues.push_back("palette is empty");
    if (colors.size() > maxCount)
        v.issues.push_back("palette exceeds max color count");
    for (const Srgb& c : colors) {
        if (!finite(c.r) || !finite(c.g) || !finite(c.b)) {
            v.issues.push_back("non-finite color channel");
            break;
        }
        if (c.r < -1e-9 || c.g < -1e-9 || c.b < -1e-9 || c.r > 1 + 1e-9 ||
            c.g > 1 + 1e-9 || c.b > 1 + 1e-9) {
            v.issues.push_back("color channel out of range 0..1");
            break;
        }
    }
    if (colors.size() >= 2 && minPairwiseDeltaE(colors) < minDeltaE)
        v.warnings.push_back("some colors are closer than requested separation");
    for (size_t i = 1; i < colors.size(); ++i) {
        const double jump = std::abs(relativeLuminance(colors[i]) -
                                     relativeLuminance(colors[i - 1]));
        if (jump > maxLuminanceJump)
            v.warnings.push_back("large neighbouring luminance jump (flashing risk if sequenced fast)");
    }
    v.ok = v.issues.empty();
    return v;
}

// ------------------------------------------------------------- advisor
PaletteSuggestion RuleBasedPaletteAdvisor::suggest(const PaletteRequest& request) {
    PaletteSuggestion out;
    const size_t count = std::clamp<size_t>(request.count, 1, 16);
    Srgb seed = request.seed.clamped();
    std::vector<std::string> why;
    if (!request.mood.empty()) {
        const auto seeds = moodSeedColors(request.mood);
        if (!seeds.empty()) {
            seed = seeds.front();
            why.push_back("mood '" + request.mood + "' supplied the seed hue family");
        } else {
            why.push_back("unknown mood '" + request.mood + "', kept request seed");
        }
    }
    const double warmth = clampd(request.warmthBias + warmth_, -1.0, 1.0);
    const double saturation = clampd(request.saturationBias + saturation_, -1.0, 1.0);
    // Warmth: rotate hue toward amber (~40 deg) or toward azure (~210 deg).
    {
        Hsv hsv = srgbToHsv(seed);
        const double targetHue = warmth >= 0 ? 40.0 : 210.0;
        double dh = targetHue - hsv.hDeg;
        if (dh > 180) dh -= 360;
        if (dh < -180) dh += 360;
        hsv.hDeg = normalizeHueDeg(hsv.hDeg + dh * std::abs(warmth) * 0.35);
        hsv.s = clamp01(hsv.s * (1.0 + saturation * 0.45));
        seed = hsvToSrgb(hsv);
    }
    why.push_back(std::string("harmony: ") + harmonyName(request.harmony));
    if (warmth != 0) why.push_back(warmth > 0 ? "warmth bias applied" : "cool bias applied");
    if (saturation != 0)
        why.push_back(saturation > 0 ? "saturation boosted" : "saturation softened");
    if (teachCount_ > 0) why.push_back("adjusted by Teach feedback history");

    // Deterministic candidate search: jitter harmony palettes, keep the one
    // with the best minimum separation (bounded, offline, reproducible).
    std::mt19937_64 rng(request.rngSeed);
    std::uniform_real_distribution<double> hueJitter(-14.0, 14.0);
    std::uniform_real_distribution<double> satJitter(0.8, 1.15);
    std::uniform_real_distribution<double> valJitter(0.7, 1.0);
    std::vector<Srgb> best = harmonyPalette(seed, request.harmony, count);
    double bestScore = minPairwiseDeltaE(best);
    for (int attempt = 0; attempt < 240; ++attempt) {
        std::vector<Srgb> candidate;
        candidate.reserve(count);
        const auto offsets = harmonyHueOffsets(request.harmony);
        for (size_t i = 0; i < count; ++i) {
            const double off = offsets[i % offsets.size()] +
                               (i == 0 ? 0.0 : hueJitter(rng));
            candidate.push_back(rotateHue(seed, off, satJitter(rng), valJitter(rng)));
        }
        const double score = minPairwiseDeltaE(candidate);
        if (score > bestScore) { bestScore = score; best = candidate; }
        if (bestScore >= request.minDeltaE * 1.6) break;
    }
    out.colors = best;
    out.minPairwiseDeltaE = bestScore;
    const double separationRatio =
        request.minDeltaE > 0 ? clamp01(bestScore / request.minDeltaE) : 1.0;
    out.confidence = clamp01(0.45 + 0.5 * separationRatio);
    char buf[128];
    std::snprintf(buf, sizeof(buf), "min pairwise dE00 %.1f (requested %.1f)",
                  bestScore, request.minDeltaE);
    why.push_back(buf);
    out.rationale = why;
    return out;
}

std::string RuleBasedPaletteAdvisor::explain(const PaletteSuggestion& suggestion) const {
    std::ostringstream os;
    os << "Palette of " << suggestion.colors.size() << " colors, confidence "
       << suggestion.confidence << ", min separation dE00 "
       << suggestion.minPairwiseDeltaE << ".";
    for (const std::string& line : suggestion.rationale) os << " " << line << ";";
    os << " Colors:";
    for (const Srgb& c : suggestion.colors) os << " " << c.toHex();
    return os.str();
}

void RuleBasedPaletteAdvisor::teach(const PaletteSuggestion& suggestion, bool accepted) {
    ++teachCount_;
    if (suggestion.colors.empty()) return;
    // Learn from the palette's average warmth/saturation direction.
    double warm = 0, sat = 0;
    for (const Srgb& c : suggestion.colors) {
        const Hsv hsv = srgbToHsv(c);
        // Warm hues cluster near 0-60 deg, cool near 180-270 deg.
        warm += std::cos((hsv.hDeg - 40.0) * 3.141592653589793 / 180.0);
        sat += hsv.s - 0.6;
    }
    warm /= static_cast<double>(suggestion.colors.size());
    sat /= static_cast<double>(suggestion.colors.size());
    const double step = accepted ? 0.08 : -0.08;
    warmth_ = clampd(warmth_ + step * warm, -0.6, 0.6);
    saturation_ = clampd(saturation_ + step * sat, -0.6, 0.6);
}

} // namespace lumen::color
