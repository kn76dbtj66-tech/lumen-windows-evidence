#pragma once
// Active learning + abstention: ask the operator only about looks that
// teach the model something (uncertain, diverse, novel), and refuse to
// suggest when the model does not know or the look breaks a profile
// constraint. Asking good questions beats collecting random feedback.
#include <string>
#include <vector>

#include "lumen/teach2/common.hpp"

namespace lumen::teach2 {

struct Candidate {
    std::string id;
    SceneFeatures scene;
    ShowContext context;
};

struct QueryConfig {
    std::size_t budget = 5;          // questions to ask this round
    double uncertaintyWeight = 1.0;  // entropy of P(approve)
    double diversityWeight = 0.6;    // distance to already-picked queries
    double noveltyWeight = 0.4;      // distance to labelled looks
    double minDistanceToLabeled = 0.05;  // closer = already known, skip
    bool requireEligible = true;     // never ask about violating looks
};

struct QueryPick {
    std::string id;
    std::size_t index = 0;
    double probability = 0.5;
    double uncertainty = 0.0;  // entropy bits, 0..1
    double diversity = 0.0;    // min distance to earlier picks
    double novelty = 0.0;      // min distance to labelled looks
    double score = 0.0;
    std::string reason;        // human-readable, for the Teach UI
};

// Greedy max-score selection. Deterministic (ties break by index).
// `profile` may be null; when given and requireEligible, candidates
// violating its constraints are excluded entirely.
std::vector<QueryPick> selectQueries(
    const AdapterWeights& weights, const StyleProfile* profile,
    const std::vector<Candidate>& candidates,
    const std::vector<SceneFeatures>& labeledScenes,
    const QueryConfig& config = {});

// Expected information gain of labelling this look, in bits (entropy).
double expectedInformationGain(const AdapterWeights& weights,
                               const SceneFeatures& scene,
                               const ShowContext& context);

// ------------------------------------------------------------- abstention
enum class Decision { Suggest, AskOperator, Abstain };
const char* toString(Decision d);

struct AbstentionConfig {
    double askMargin = 0.15;      // |p - 0.5| below this = too unsure
    double askNovelty = 1.2;      // farther than this from any label = ask
    double suggestProb = 0.5;     // below this, do not suggest the look
};
struct DecisionReport {
    Decision decision = Decision::Abstain;
    double probability = 0.5;
    double margin = 0.0;
    double novelty = 0.0;  // distance to nearest labelled look (inf if none)
    std::vector<std::string> reasons;
    std::string toJson() const;
};

// Constraint violations always abstain — taste never overrides a cap.
DecisionReport decide(const AdapterWeights& weights,
                      const StyleProfile* profile, const SceneFeatures& scene,
                      const ShowContext& context,
                      const std::vector<SceneFeatures>& labeledScenes,
                      const AbstentionConfig& config = {});

}  // namespace lumen::teach2
