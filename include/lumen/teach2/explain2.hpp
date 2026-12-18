#pragma once
// Explainability depth over the linear adapter: exact minimal-change
// counterfactuals ("the smallest edit that would make the model like
// this look"), feature sensitivity, what-if curves, and adapter-change
// summaries. Because the model is linear, the counterfactual is solved
// exactly (box-constrained least-norm), not approximated by search.
// Counterfactuals respect profile constraints: they will never propose
// raising strobe past the cap to win approval.
#include <string>
#include <vector>

#include "lumen/teach2/common.hpp"

namespace lumen::teach2 {

struct FeatureChange {
    std::string feature;
    double from = 0.0, to = 0.0, delta = 0.0;
};
struct Counterfactual {
    bool feasible = false;      // target probability reachable in the box
    SceneFeatures scene;        // proposed look (best effort if infeasible)
    std::vector<FeatureChange> changes;  // sorted by |delta| desc
    double distance = 0.0;      // L2 edit size
    double achievedProb = 0.0;
    std::string explanation;
};

// Smallest L2 edit reaching P(approve) >= targetProb (or <= when the
// current probability already exceeds the target and targetProb <
// current: the edit then moves toward the target from above, e.g.
// "what would make this look calmer in the model's eyes").
Counterfactual counterfactual(const AdapterWeights& weights,
                              const SceneFeatures& scene,
                              const ShowContext& context, double targetProb,
                              const StyleProfile* profile = nullptr);

struct Sensitivity {
    std::string feature;
    double coefficient = 0.0;  // d(score)/d(feature) at this context
    std::string direction;     // "more raises approval" / "more lowers..."
};
// Ranked by |coefficient| desc.
std::vector<Sensitivity> sensitivity(const AdapterWeights& weights,
                                     const ShowContext& context);

struct WhatIfPoint {
    double value = 0.0;
    double probability = 0.0;
};
// P(approve) as one feature sweeps `values` (others fixed).
// Empty result for an unknown feature name.
std::vector<WhatIfPoint> whatIf(const AdapterWeights& weights,
                                const SceneFeatures& scene,
                                const ShowContext& context,
                                const std::string& feature,
                                const std::vector<double>& values);

// What changed between two adapter versions (e.g. before/after online
// learning), ranked, with a one-line verdict for the explain log.
struct AdapterDelta {
    double distance = 0.0;
    std::vector<FeatureChange> topChanges;  // weight changes, |delta| desc
    std::string summary;
};
AdapterDelta adapterDelta(const AdapterWeights& before,
                          const AdapterWeights& after,
                          std::size_t topK = 5);

}  // namespace lumen::teach2
