#pragma once
// LUMEN teach2 — depth layer over lumen::teach (preference learning).
//
// HONESTY / SAFETY: teach2 learns operator taste locally/offline and only
// ever produces ranking signals, questions for the operator, or
// explanations. Nothing here drives output; suggestions still pass the
// validated-intent + safety path, and profile constraint violations are
// treated as hard exclusions/abstentions, never traded against taste.
// Demo mode only — no physical DMX/network output behind this code.
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "lumen/teach/teach.hpp"

namespace lumen::teach2 {

using teach::AdapterWeights;
using teach::PreferenceExample;
using teach::SceneFeatures;
using teach::ShowContext;
using teach::StyleProfile;

double clampd(double x, double lo, double hi);  // NaN -> lo
double clamp01(double x);
double logit(double p);                 // p clamped away from 0/1
double binaryEntropyBits(double p);     // 0..1
std::string jsonEscape(const std::string& s);  // includes quotes
std::string num(double x);              // compact, round-trippable

// Euclidean distance in scene-feature space (each feature in [0,1]).
double sceneDistance(const SceneFeatures& a, const SceneFeatures& b);
// Cosine similarity of two equal-length vectors (0 if either is zero).
double cosine(const std::vector<double>& a, const std::vector<double>& b);

// Flat parameter layout shared by online/contextual persistence:
// [bias, scene(12), context(6), energyInteraction(12), temperature]
inline constexpr int kParamDim = 1 + teach::kSceneDim + teach::kContextDim +
                                 teach::kSceneDim + 1;
std::array<double, kParamDim> flatten(const AdapterWeights& w);
std::optional<AdapterWeights> unflatten(const std::array<double, kParamDim>& p);
std::string paramsToString(const AdapterWeights& w);  // space-separated
std::optional<AdapterWeights> paramsFromString(const std::string& s);

// Effective per-feature coefficient of a scene feature at this context:
// d(score)/d(scene_i) = scene_i + energyInteraction_i * (energy - 0.5).
std::array<double, teach::kSceneDim> effectiveCoefficients(
    const AdapterWeights& w, const ShowContext& c);

// Quantized scene identity key (grid step 0.05) for duplicate /
// contradiction / transitivity analysis.
std::string sceneKey(const SceneFeatures& s);

}  // namespace lumen::teach2
