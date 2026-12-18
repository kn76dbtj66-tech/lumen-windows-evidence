#include "lumen/teach2/active.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::teach2 {
namespace {

double nearestDistance(const SceneFeatures& s,
                       const std::vector<SceneFeatures>& set) {
    double best = std::numeric_limits<double>::infinity();
    for (const auto& other : set) best = std::min(best, sceneDistance(s, other));
    return best;
}

}  // namespace

double expectedInformationGain(const AdapterWeights& weights,
                               const SceneFeatures& scene,
                               const ShowContext& context) {
    return binaryEntropyBits(weights.probability(scene, context));
}

std::vector<QueryPick> selectQueries(
    const AdapterWeights& weights, const StyleProfile* profile,
    const std::vector<Candidate>& candidates,
    const std::vector<SceneFeatures>& labeledScenes,
    const QueryConfig& cfg) {
    struct Scored {
        std::size_t index;
        double probability, uncertainty, novelty;
    };
    std::vector<Scored> pool;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto& cand = candidates[i];
        if (!cand.scene.valid() || !cand.context.valid()) continue;
        if (cfg.requireEligible && profile &&
            !profile->violations(cand.scene).empty())
            continue;
        const double novelty = nearestDistance(cand.scene, labeledScenes);
        if (std::isfinite(novelty) && novelty < cfg.minDistanceToLabeled)
            continue;  // effectively already labelled
        const double p = weights.probability(cand.scene, cand.context);
        pool.push_back({i, p, binaryEntropyBits(p),
                        std::isfinite(novelty) ? novelty : 1.0});
    }
    std::vector<QueryPick> picks;
    std::vector<SceneFeatures> pickedScenes;
    while (picks.size() < cfg.budget && !pool.empty()) {
        std::size_t bestPos = 0;
        double bestScore = -std::numeric_limits<double>::infinity();
        double bestDiversity = 0.0;
        for (std::size_t pos = 0; pos < pool.size(); ++pos) {
            const auto& s = pool[pos];
            const double diversity =
                pickedScenes.empty()
                    ? 1.0
                    : std::min(nearestDistance(candidates[s.index].scene,
                                               pickedScenes),
                               2.0);
            const double score = cfg.uncertaintyWeight * s.uncertainty +
                                 cfg.diversityWeight * diversity +
                                 cfg.noveltyWeight * std::min(s.novelty, 2.0);
            if (score > bestScore + 1e-12) {
                bestScore = score;
                bestPos = pos;
                bestDiversity = diversity;
            }
        }
        const auto chosen = pool[bestPos];
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(bestPos));
        QueryPick pick;
        pick.id = candidates[chosen.index].id;
        pick.index = chosen.index;
        pick.probability = chosen.probability;
        pick.uncertainty = chosen.uncertainty;
        pick.diversity = bestDiversity;
        pick.novelty = chosen.novelty;
        pick.score = bestScore;
        std::ostringstream reason;
        reason << "P(approve)=" << num(chosen.probability)
               << ", uncertainty " << num(chosen.uncertainty) << " bits";
        if (chosen.uncertainty > 0.9)
            reason << " (model is undecided)";
        else if (chosen.novelty > 1.0)
            reason << " (unexplored region of look space)";
        else
            reason << " (diverse vs other questions)";
        pick.reason = reason.str();
        picks.push_back(pick);
        pickedScenes.push_back(candidates[chosen.index].scene);
    }
    return picks;
}

const char* toString(Decision d) {
    switch (d) {
        case Decision::Suggest: return "suggest";
        case Decision::AskOperator: return "ask_operator";
        case Decision::Abstain: return "abstain";
    }
    return "abstain";
}

DecisionReport decide(const AdapterWeights& weights,
                      const StyleProfile* profile, const SceneFeatures& scene,
                      const ShowContext& context,
                      const std::vector<SceneFeatures>& labeledScenes,
                      const AbstentionConfig& cfg) {
    DecisionReport rep;
    rep.probability = weights.probability(scene, context);
    rep.margin = std::abs(rep.probability - 0.5);
    rep.novelty = nearestDistance(scene, labeledScenes);
    if (profile) {
        const auto violations = profile->violations(scene);
        if (!violations.empty()) {
            rep.decision = Decision::Abstain;
            rep.reasons = violations;
            rep.reasons.push_back(
                "constraint violation: taste never overrides a cap");
            return rep;
        }
    }
    if (rep.margin < cfg.askMargin) {
        rep.decision = Decision::AskOperator;
        rep.reasons.push_back("model undecided (P=" + num(rep.probability) +
                              ")");
        return rep;
    }
    if (rep.novelty > cfg.askNovelty) {
        rep.decision = Decision::AskOperator;
        rep.reasons.push_back("look is far from anything labelled (novelty " +
                              (std::isfinite(rep.novelty)
                                   ? num(rep.novelty)
                                   : std::string("inf")) +
                              ")");
        return rep;
    }
    if (rep.probability < cfg.suggestProb) {
        rep.decision = Decision::Abstain;
        rep.reasons.push_back("model expects rejection (P=" +
                              num(rep.probability) + ")");
        return rep;
    }
    rep.decision = Decision::Suggest;
    rep.reasons.push_back("confident and in-distribution (P=" +
                          num(rep.probability) + ")");
    return rep;
}

std::string DecisionReport::toJson() const {
    std::ostringstream o;
    o << "{\"decision\":" << jsonEscape(toString(decision))
      << ",\"probability\":" << num(probability)
      << ",\"margin\":" << num(margin) << ",\"novelty\":"
      << (std::isfinite(novelty) ? num(novelty) : std::string("null"))
      << ",\"reasons\":[";
    bool first = true;
    for (const auto& r : reasons) {
        if (!first) o << ',';
        first = false;
        o << jsonEscape(r);
    }
    o << "]}";
    return o.str();
}

}  // namespace lumen::teach2
