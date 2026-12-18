// LUMEN color6 — constrained palette optimisation (seeded annealing).
#include "lumen/color6/optimize.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::color6 {
namespace {
using color::clamp01;
using color::clampd;

struct Rng {
    std::uint64_t state;
    explicit Rng(std::uint64_t seed) : state(seed ? seed : 0x9e3779b97f4a7c15ULL) {}
    std::uint64_t next() { // splitmix64
        std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 31)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 33);
    }
    double uniform() { return (next() >> 11) * (1.0 / 9007199254740992.0); }
    double gaussian() { // approx N(0,1)
        return (uniform() + uniform() + uniform() + uniform() - 2.0) * 0.866;
    }
};

bool hueInSector(double hDeg, const PaletteConstraints& c) {
    if (c.hueCenterDeg < 0 || c.hueSpanDeg >= 360) return true;
    return color::hueDistanceDeg(hDeg, c.hueCenterDeg) <= c.hueSpanDeg / 2 + 1e-9;
}
double hueSectorExcess(double hDeg, const PaletteConstraints& c) {
    if (c.hueCenterDeg < 0 || c.hueSpanDeg >= 360) return 0;
    return std::max(0.0, color::hueDistanceDeg(hDeg, c.hueCenterDeg) -
                             c.hueSpanDeg / 2);
}
} // namespace

std::vector<std::string> validateConstraints(const PaletteConstraints& c) {
    std::vector<std::string> issues;
    if (c.count == 0) issues.push_back("count must be at least 1");
    if (c.locked.size() > c.count)
        issues.push_back("more locked colours than count");
    if (c.minLightness < 0 || c.maxLightness > 1 ||
        c.minLightness > c.maxLightness)
        issues.push_back("lightness bounds invalid");
    if (c.minChroma < 0 || c.minChroma > c.maxChroma)
        issues.push_back("chroma bounds invalid");
    if (c.background && c.minContrast > 21)
        issues.push_back("minContrast above the WCAG maximum of 21");
    if (c.hueCenterDeg >= 0 && (c.hueSpanDeg <= 0 || c.hueSpanDeg > 360))
        issues.push_back("hue span invalid");
    if (c.iterations < 0) issues.push_back("iterations must be >= 0");
    return issues;
}

PaletteScore scorePalette(const std::vector<Srgb>& colors,
                          const PaletteConstraints& c) {
    PaletteScore s;
    if (colors.empty()) {
        s.violations.push_back("empty palette");
        return s;
    }
    double pairSum = 0, cvdSum = 0;
    std::size_t pairCount = 0, cvdCount = 0;
    s.minPairwiseDeltaE = 1e30;
    s.minCvdDeltaE = 1e30;
    static constexpr CvdType kCvd[3] = {CvdType::Protanopia,
                                        CvdType::Deuteranopia,
                                        CvdType::Tritanopia};
    std::vector<std::vector<Srgb>> simulated;
    if (c.checkAllCvd) {
        for (CvdType t : kCvd) {
            std::vector<Srgb> sim;
            for (const auto& col : colors)
                sim.push_back(color2::simulateCvd(col, t));
            simulated.push_back(std::move(sim));
        }
    }
    for (std::size_t i = 0; i < colors.size(); ++i)
        for (std::size_t j = i + 1; j < colors.size(); ++j) {
            const double de = color::deltaE2000Srgb(colors[i], colors[j]);
            s.minPairwiseDeltaE = std::min(s.minPairwiseDeltaE, de);
            pairSum += de;
            ++pairCount;
            for (const auto& sim : simulated) {
                const double d = color::deltaE2000Srgb(sim[i], sim[j]);
                s.minCvdDeltaE = std::min(s.minCvdDeltaE, d);
                cvdSum += d;
                ++cvdCount;
            }
        }
    if (pairCount == 0) s.minPairwiseDeltaE = 0;
    if (cvdCount == 0) s.minCvdDeltaE = s.minPairwiseDeltaE;
    s.meanPairwiseDeltaE = pairCount ? pairSum / pairCount : 0;
    const double meanCvd = cvdCount ? cvdSum / cvdCount : s.meanPairwiseDeltaE;

    double penalty = 0;
    s.minContrast = 21;
    if (c.background) {
        for (const auto& col : colors) {
            const double ratio = color::contrastRatio(col, *c.background);
            s.minContrast = std::min(s.minContrast, ratio);
            if (ratio < c.minContrast) penalty += 25.0 * (c.minContrast - ratio);
        }
        if (s.minContrast < c.minContrast)
            s.violations.push_back("contrast below minimum");
    }
    for (const auto& col : colors) {
        const color2::OkLch lch =
            color2::okLabToOkLch(color2::srgbToOkLab(col.clamped()));
        if (lch.l < c.minLightness - 1e-6 || lch.l > c.maxLightness + 1e-6)
            penalty += 100.0 * std::max(c.minLightness - lch.l,
                                        lch.l - c.maxLightness);
        if (lch.c < c.minChroma - 1e-6 || lch.c > c.maxChroma + 1e-6)
            penalty += 100.0 * std::max(c.minChroma - lch.c,
                                        lch.c - c.maxChroma);
        penalty += 0.5 * hueSectorExcess(lch.hDeg, c);
    }
    // Objective: emphasise the worst pair (maximin), reward mean spread and
    // CVD robustness, subtract constraint penalties.
    s.total = 2.0 * s.minPairwiseDeltaE + 0.5 * s.meanPairwiseDeltaE +
              std::max(0.0, c.cvdWeight) *
                  (1.5 * s.minCvdDeltaE + 0.25 * meanCvd) -
              penalty;
    s.constraintsSatisfied = penalty < 1e-6 && s.violations.empty();
    if (penalty >= 1e-6 && s.violations.empty())
        s.violations.push_back("lightness/chroma/hue bounds violated");
    return s;
}

OptimizeResult optimizePalette(const PaletteConstraints& cIn,
                               const std::vector<Srgb>& startFrom) {
    PaletteConstraints c = cIn;
    c.count = std::clamp<std::size_t>(c.count, 1, 64);
    if (c.locked.size() > c.count) c.locked.resize(c.count);
    const std::size_t freeCount = c.count - c.locked.size();
    Rng rng(c.seed);

    // Initial free colours: caller's, else golden-angle hue spread.
    std::vector<color2::OkLch> state;
    for (std::size_t i = 0; i < freeCount; ++i) {
        if (i < startFrom.size()) {
            state.push_back(
                color2::okLabToOkLch(color2::srgbToOkLab(startFrom[i].clamped())));
        } else {
            const double baseHue = c.hueCenterDeg >= 0 ? c.hueCenterDeg : 15.0;
            const double spread = c.hueCenterDeg >= 0
                                      ? std::min(c.hueSpanDeg, 360.0)
                                      : 360.0;
            color2::OkLch lch;
            lch.hDeg = color::normalizeHueDeg(
                baseHue - spread / 2 +
                spread * std::fmod(0.61803398875 * double(i + 1), 1.0));
            lch.l = clampd(0.45 + 0.35 * std::fmod(0.7548776662 * double(i + 1), 1.0),
                           c.minLightness, c.maxLightness);
            lch.c = clampd(0.14, c.minChroma, c.maxChroma);
            state.push_back(lch);
        }
    }
    auto assemble = [&](const std::vector<color2::OkLch>& st) {
        std::vector<Srgb> colors = c.locked;
        for (const auto& lch : st)
            colors.push_back(color2::okLabToSrgb(color2::okLchToOkLab(lch)));
        return colors;
    };
    OptimizeResult result;
    std::vector<Srgb> current = assemble(state);
    PaletteScore currentScore = scorePalette(current, c);
    result.initialScore = currentScore;
    std::vector<color2::OkLch> bestState = state;
    PaletteScore bestScore = currentScore;

    const int iterations = std::clamp(c.iterations, 0, 500000);
    if (freeCount > 0) {
        for (int iter = 0; iter < iterations; ++iter) {
            const double frac = iterations > 1 ? double(iter) / (iterations - 1) : 1;
            const double temp = 2.5 * std::pow(0.002 / 2.5, frac); // 2.5 -> 0.002
            const double stepScale = 1.0 - 0.85 * frac;
            const std::size_t slot =
                std::min<std::size_t>(std::size_t(rng.uniform() * freeCount),
                                      freeCount - 1);
            std::vector<color2::OkLch> trial = state;
            color2::OkLch& t = trial[slot];
            t.l = clampd(t.l + rng.gaussian() * 0.05 * stepScale,
                         c.minLightness, c.maxLightness);
            t.c = clampd(t.c + rng.gaussian() * 0.03 * stepScale,
                         c.minChroma, c.maxChroma);
            t.hDeg = color::normalizeHueDeg(
                t.hDeg + rng.gaussian() * 18.0 * stepScale);
            if (!hueInSector(t.hDeg, c)) {
                // Reflect back into the sector.
                const double excess = hueSectorExcess(t.hDeg, c);
                const double dir = color::hueDistanceDeg(
                                       color::normalizeHueDeg(t.hDeg + 1),
                                       c.hueCenterDeg) >
                                       color::hueDistanceDeg(t.hDeg, c.hueCenterDeg)
                                   ? -1 : 1;
                t.hDeg = color::normalizeHueDeg(t.hDeg + dir * 2 * excess);
            }
            std::vector<Srgb> trialColors = assemble(trial);
            const PaletteScore trialScore = scorePalette(trialColors, c);
            const double delta = trialScore.total - currentScore.total;
            if (delta >= 0 || rng.uniform() < std::exp(delta / temp)) {
                state = std::move(trial);
                currentScore = trialScore;
                if (trialScore.total > bestScore.total) {
                    bestScore = trialScore;
                    bestState = state;
                }
            }
            result.iterationsRun = iter + 1;
        }
    }
    result.colors = assemble(bestState);
    result.score = scorePalette(result.colors, c);
    result.improved = result.score.total > result.initialScore.total + 1e-9;
    return result;
}

std::string explainPaletteScore(const PaletteScore& s,
                                const PaletteConstraints& c) {
    char buf[512];
    std::snprintf(
        buf, sizeof(buf),
        "min pairwise dE2000 %.1f, mean %.1f; worst CVD pair %.1f; "
        "min contrast %.2f (required %.2f); constraints %s; objective %.2f",
        s.minPairwiseDeltaE, s.meanPairwiseDeltaE, s.minCvdDeltaE,
        s.minContrast, c.background ? c.minContrast : 1.0,
        s.constraintsSatisfied ? "satisfied" : "VIOLATED", s.total);
    std::string out = buf;
    for (const auto& v : s.violations) out += "; " + v;
    return out;
}

PaletteSuggestion6 suggestPalette(const PaletteConstraints& c,
                                 const std::vector<Srgb>& current) {
    const OptimizeResult opt = optimizePalette(c, current);
    PaletteSuggestion6 sug;
    sug.colors = opt.colors;
    sug.score = opt.score;
    // Heuristic confidence: constraint satisfaction dominates, then how far
    // the worst pair clears a comfortable distinguishability threshold.
    double conf = opt.score.constraintsSatisfied ? 0.55 : 0.2;
    conf += 0.35 * clamp01(opt.score.minPairwiseDeltaE / 25.0);
    conf += 0.10 * clamp01(opt.score.minCvdDeltaE / 15.0);
    sug.confidence = clamp01(conf);
    sug.rationale = "Annealed palette (seed " + std::to_string(c.seed) +
                    "): " + explainPaletteScore(opt.score, c) +
                    ". Preview before applying as an undoable intent.";
    return sug;
}

} // namespace lumen::color6
