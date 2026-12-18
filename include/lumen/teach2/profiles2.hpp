#pragma once
// Style-profile depth: infer a profile from feedback, compare and
// cluster profiles, merge several operators into a consensus (with
// conflicts named), walk an interpolation path between two styles, and
// cold-start a profile from an onboarding questionnaire. Merging and
// interpolation never loosen a safety constraint.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/teach2/common.hpp"

namespace lumen::teach2 {

// Infer targets (mean liked look) and weights (liked-vs-disliked mean
// difference) from examples. Pairwise winners count as liked, losers as
// disliked; ratings weight by rating / (1-rating). The inferred strobe
// cap never exceeds the teach default 0.8 and tightens to what the
// operator actually approved. Returns nullopt with no usable examples.
std::optional<StyleProfile> inferProfile(
    const std::string& id, const std::string& name,
    const std::vector<PreferenceExample>& examples, std::int64_t now);

// Similarity in [0,1]: weight-direction cosine + target closeness.
double profileSimilarity(const StyleProfile& a, const StyleProfile& b);
struct ProfileMatch {
    std::string id;
    double similarity = 0.0;
};
std::vector<ProfileMatch> nearestProfiles(
    const StyleProfile& profile, const std::vector<StyleProfile>& library,
    std::size_t k);

// Which library profile best fits this look/context? Violating profiles
// are excluded. Returns profile id + fit score, empty id if none fit.
struct ProfileRecommendation {
    std::string id;
    double fit = 0.0;
    std::string reason;
};
ProfileRecommendation recommendProfile(
    const SceneFeatures& scene, const ShowContext& context,
    const std::vector<StyleProfile>& library);

// Deterministic k-means over [weights, targets] (farthest-point init).
struct ClusterResult {
    std::vector<std::vector<std::string>> clusters;  // profile ids
    double inertia = 0.0;  // sum of squared distances to centroids
    int iterations = 0;
};
ClusterResult clusterProfiles(const std::vector<StyleProfile>& profiles,
                              std::size_t k, int maxIterations = 50);

// Weighted consensus of several operators' profiles. Features where
// operators strongly disagree in sign are reported as conflicts and
// their consensus weight is damped toward zero.
struct ConsensusResult {
    StyleProfile profile;
    std::vector<std::string> conflicts;  // feature names
    double agreement = 1.0;              // 1 = unanimous direction
};
std::optional<ConsensusResult> consensusMerge(
    const std::vector<StyleProfile>& profiles,
    const std::vector<double>& weights, const std::string& newId,
    const std::string& newName, std::int64_t now);

// Keyframes from a to b (steps+1 profiles, endpoints included).
// Constraints stay at the stricter of the two along the whole path.
std::vector<StyleProfile> interpolationPath(const StyleProfile& a,
                                            const StyleProfile& b, int steps,
                                            std::int64_t now);

// ------------------------------------------------------------- onboarding
struct OnboardingAnswer {
    SceneFeatures sceneA, sceneB;
    int chosen = 0;  // 0 = A, 1 = B
};
// Cold start: a handful of A/B answers -> usable profile (prior for the
// adapter / online learner) before any show feedback exists.
std::optional<StyleProfile> profileFromOnboarding(
    const std::string& id, const std::string& name,
    const std::vector<OnboardingAnswer>& answers, std::int64_t now);

// Human-readable drift summary between two versions of a profile.
struct DriftReport {
    double weightDistance = 0.0;
    double similarity = 1.0;
    std::vector<std::string> changedFeatures;
    std::string verdict;  // "stable" / "evolving" / "major shift"
};
DriftReport profileDrift(const StyleProfile& before,
                         const StyleProfile& after);

}  // namespace lumen::teach2
