#pragma once
// LUMEN media17 — visual saliency / attention modelling on virtual
// frames: spectral-residual saliency (Hou & Zhang style, own radix-2
// FFT), multi-scale centre-surround with colour opponency (Itti-lite),
// centre-bias priors, greedy fixation prediction with inhibition of
// return, and standard saliency evaluation metrics (AUC-Judd, NSS, CC,
// KL, SIM) against caller-supplied fixation points. No eye tracker,
// camera or display output; maps and plans are suggest-only.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::media17 {

struct SaliencyMap {
    int width = 0, height = 0;
    std::vector<double> values;  // row-major, normalised 0..1 (max = 1)
    [[nodiscard]] bool valid() const;
    [[nodiscard]] double at(int x, int y) const;  // 0 outside
    [[nodiscard]] double mean() const;
    [[nodiscard]] double entropyBits() const;      // of the normalised mass
    [[nodiscard]] double coverageAbove(double threshold) const;  // 0..1
    // Centre of mass in pixel coordinates; {-1,-1} if no mass.
    [[nodiscard]] std::pair<double, double> centroid() const;
    [[nodiscard]] std::pair<int, int> peak() const;  // {-1,-1} if invalid
};

// Spectral residual: log-spectrum minus its local average, inverse FFT,
// squared and blurred. Computed at 64x64 (or 32 for tiny frames) and
// upscaled bilinearly. Flat frames yield a near-uniform map.
SaliencyMap spectralResidualSaliency(const ledvideo::Frame& frame);
// Centre-surround: luminance + R-G / B-Y opponency differences between
// fine and coarse box-blurred scales, each channel range-normalised.
SaliencyMap centreSurroundSaliency(const ledvideo::Frame& frame);
// Weighted blend of same-sized maps, renormalised. Empty on mismatch.
SaliencyMap combineSaliency(const std::vector<SaliencyMap>& maps,
                            const std::vector<double>& weights);
// Multiply by a Gaussian centre prior (sigma as fraction of the diagonal).
SaliencyMap applyCentreBias(const SaliencyMap& map, double sigmaFraction = 0.35);
SaliencyMap normaliseSaliency(SaliencyMap map);  // min-max to 0..1

struct Fixation {
    int x = 0, y = 0;
    double score = 0;  // map value at the fixation
    bool operator==(const Fixation&) const = default;
};
// Greedy peaks with inhibition-of-return radius (px). Deterministic:
// ties break toward the top-left.
std::vector<Fixation> predictFixations(const SaliencyMap& map, int count,
                                       int inhibitionRadiusPx = 16);

// ---- evaluation metrics (fixations = ground-truth points) --------------------
// AUC-Judd: Mann-Whitney probability a fixated pixel outranks a random
// non-fixated one. 0.5 = chance. -1 on malformed input.
double saliencyAuc(const SaliencyMap& map,
                   const std::vector<std::pair<int, int>>& fixations);
// Normalised scanpath saliency: mean z-score of the map at fixations.
double saliencyNss(const SaliencyMap& map,
                   const std::vector<std::pair<int, int>>& fixations);
// Pearson correlation between two same-sized maps, -1..1 (0 if flat).
double saliencyCorrelation(const SaliencyMap& a, const SaliencyMap& b);
// KL divergence D(a||b) of the mass distributions (>=0, 0 iff equal).
double saliencyKlDivergence(const SaliencyMap& a, const SaliencyMap& b);
// Similarity: histogram intersection of the mass distributions, 0..1.
double saliencySimilarity(const SaliencyMap& a, const SaliencyMap& b);

// Heat-tinted overlay of the map on the frame (virtual preview only).
ledvideo::Frame saliencyOverlay(const ledvideo::Frame& frame,
                                const SaliencyMap& map, double alpha = 0.55);

// ---- suggest-only plan ---------------------------------------------------------
enum class SaliencyMethod { SpectralResidual, CentreSurround, Combined };
std::string toString(SaliencyMethod m);
std::optional<SaliencyMethod> saliencyMethodFromString(const std::string& s);

struct SaliencyPlan {
    SaliencyMethod method = SaliencyMethod::Combined;
    int fixationCount = 8;
    int inhibitionRadiusPx = 16;
    bool centreBias = true;
    double frameEntropyBits = 0;
    std::string rationale;
    bool operator==(const SaliencyPlan&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<SaliencyPlan> parse(const std::string& text);
};
// Busy frames get centre-surround + more fixations; calm frames spectral.
SaliencyPlan suggestSaliencyPlan(const ledvideo::Frame& frame);

}  // namespace lumen::media17
