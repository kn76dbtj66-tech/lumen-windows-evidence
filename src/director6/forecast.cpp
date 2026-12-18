#include "lumen/director6/forecast.hpp"
#include "lumen/director6/motif.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::director6 {
namespace {
bool fin(double v) { return std::isfinite(v); }

struct Node {
    d5::Candidate cand;
    double nodeValue = 0;  // discounted expected score - fatigue cost
};

double transitionCost(const ForecastConfig& cfg, double discountPow,
                      double prob, const d2::Intent& from,
                      const d2::Intent& to, d3::Situation19 fromKind,
                      d3::Situation19 toKind, std::int64_t atMs) {
    if (toKind == d3::Situation19::Emergency) return 0;  // immediacy is safe
    double cost = cfg.transitionWeight * d2::intentDistance(from, to);
    double sim = motifSimilarity(motifEntryOf(from, fromKind, atMs),
                                 motifEntryOf(to, toKind, atMs));
    if (sim > 0.8) cost += cfg.repetitionWeight * sim;
    return discountPow * prob * cost;
}
} // namespace

bool ForecastStep::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (static_cast<int>(kind) < 0 ||
        static_cast<int>(kind) >= static_cast<int>(d3::kSituationCount))
        return bad("kind_range");
    if (!granted.valid(err)) return false;
    if (!fin(probability) || probability < 0 || probability > 1)
        return bad("probability_range");
    if (!fin(holdSec) || holdSec <= 0 || holdSec > 3600)
        return bad("hold_sec_range");
    if (!fin(energy) || !(energy == -1 || (energy >= 0 && energy <= 1)))
        return bad("energy_range");
    return true;
}

bool ForecastConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (maxSteps < 1 || maxSteps > 64) return bad("max_steps_range");
    for (double w : {transitionWeight, fatigueWeight, repetitionWeight})
        if (!fin(w) || w < 0 || w > 10) return bad("weight_range");
    if (!fin(discount) || discount < 0 || discount > 1)
        return bad("discount_range");
    if (!fin(strobeBudgetSec) || strobeBudgetSec > 86400)
        return bad("strobe_budget_range");
    return true;
}

HorizonPlan planHorizon(const std::vector<ForecastStep>& stepsIn,
                        const ForecastConfig& cfgIn,
                        const d5::CandidateConfig& candCfg,
                        const d5::ScoreWeights& weights,
                        const d2::TasteProfile& taste,
                        const d2::Intent* current) {
    const ForecastConfig cfg = cfgIn.valid() ? cfgIn : ForecastConfig{};
    HorizonPlan plan;
    std::vector<ForecastStep> steps;
    for (std::size_t i = 0; i < stepsIn.size(); ++i) {
        if (steps.size() >= cfg.maxSteps) {
            plan.codes.push_back("forecast:truncated");
            plan.complete = false;
            break;
        }
        std::string err;
        if (!stepsIn[i].valid(&err)) {
            plan.codes.push_back("forecast:invalid_step_" +
                                 std::to_string(i) + ":" + err);
            plan.complete = false;
            continue;
        }
        steps.push_back(stepsIn[i]);
    }
    if (steps.empty()) {
        plan.codes.push_back("forecast:empty");
        return plan;
    }
    const std::size_t n = steps.size();

    // Candidate sets, scored once; both DP passes and greedy share them.
    std::vector<std::vector<Node>> layers(n);
    std::vector<int> greedyIdx(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        auto cands = d5::generateCandidates(steps[i].granted, steps[i].kind,
                                            candCfg);
        d5::ScoreContext ctx;
        ctx.energy = steps[i].energy;
        ctx.fatigue = n > 1 ? 0.5 * static_cast<double>(i) / (n - 1) : 0;
        d5::scoreCandidates(cands, ctx, taste, weights);
        greedyIdx[i] = std::max(0, d5::selectBest(cands));
        double disc = std::pow(cfg.discount, static_cast<double>(i));
        for (auto& c : cands) {
            Node node;
            node.cand = c;
            double fatigue = cfg.fatigueWeight * c.intent.intensity *
                             c.intent.intensity *
                             std::min(steps[i].holdSec, 30.0) / 30.0;
            node.nodeValue =
                disc * steps[i].probability * (c.score - fatigue);
            layers[i].push_back(std::move(node));
        }
    }

    auto pathObjective = [&](const std::vector<int>& idx) {
        double total = 0;
        for (std::size_t i = 0; i < n; ++i) {
            total += layers[i][idx[i]].nodeValue;
            double disc = std::pow(cfg.discount, static_cast<double>(i));
            if (i == 0 && current) {
                total -= transitionCost(cfg, disc, steps[0].probability,
                                        *current, layers[0][idx[0]].cand.intent,
                                        steps[0].kind, steps[0].kind, 0);
            } else if (i > 0) {
                total -= transitionCost(
                    cfg, disc, steps[i].probability,
                    layers[i - 1][idx[i - 1]].cand.intent,
                    layers[i][idx[i]].cand.intent, steps[i - 1].kind,
                    steps[i].kind, static_cast<std::int64_t>(i));
            }
        }
        return total;
    };
    plan.greedyScore = pathObjective(greedyIdx);

    auto solve = [&](bool forbidStrobe) {
        const double kNeg = -std::numeric_limits<double>::infinity();
        std::vector<std::vector<double>> dp(n);
        std::vector<std::vector<int>> parent(n);
        auto allowed = [&](std::size_t i, std::size_t j) {
            return !forbidStrobe || layers[i][j].cand.intent.strobeHz <= 0 ||
                   layers[i].size() == 1;  // sole candidate: cannot forbid
        };
        for (std::size_t i = 0; i < n; ++i) {
            dp[i].assign(layers[i].size(), kNeg);
            parent[i].assign(layers[i].size(), -1);
            double disc = std::pow(cfg.discount, static_cast<double>(i));
            for (std::size_t j = 0; j < layers[i].size(); ++j) {
                if (!allowed(i, j)) continue;
                double best = kNeg;
                int bestParent = -1;
                if (i == 0) {
                    best = layers[0][j].nodeValue;
                    if (current)
                        best -= transitionCost(
                            cfg, disc, steps[0].probability, *current,
                            layers[0][j].cand.intent, steps[0].kind,
                            steps[0].kind, 0);
                } else {
                    for (std::size_t k = 0; k < layers[i - 1].size(); ++k) {
                        if (dp[i - 1][k] == kNeg) continue;
                        double v = dp[i - 1][k] -
                            transitionCost(cfg, disc, steps[i].probability,
                                           layers[i - 1][k].cand.intent,
                                           layers[i][j].cand.intent,
                                           steps[i - 1].kind, steps[i].kind,
                                           static_cast<std::int64_t>(i));
                        if (v > best + 1e-12) { best = v; bestParent = (int)k; }
                    }
                    if (best != kNeg) best += layers[i][j].nodeValue;
                }
                dp[i][j] = best;
                parent[i][j] = bestParent;
            }
        }
        int last = 0;
        for (std::size_t j = 1; j < layers[n - 1].size(); ++j)
            if (dp[n - 1][j] > dp[n - 1][last] + 1e-12) last = (int)j;
        std::vector<int> idx(n, 0);
        idx[n - 1] = last;
        for (std::size_t i = n - 1; i > 0; --i)
            idx[i - 1] = std::max(0, parent[i][idx[i]]);
        return idx;
    };

    auto strobeOf = [&](const std::vector<int>& idx) {
        double sec = 0;
        for (std::size_t i = 0; i < n; ++i)
            if (layers[i][idx[i]].cand.intent.strobeHz > 0)
                sec += steps[i].holdSec;  // worst case, not expected
        return sec;
    };

    std::vector<int> chosen = solve(false);
    plan.strobeSec = strobeOf(chosen);
    if (cfg.strobeBudgetSec >= 0 && plan.strobeSec > cfg.strobeBudgetSec) {
        chosen = solve(true);
        plan.strobeSec = strobeOf(chosen);
        plan.codes.push_back("forecast:strobe_budget_replanned");
        if (plan.strobeSec > cfg.strobeBudgetSec) {
            plan.feasible = false;
            plan.codes.push_back("forecast:strobe_budget_infeasible");
        }
    }
    plan.totalScore = pathObjective(chosen);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& node = layers[i][chosen[i]];
        PlanStep ps;
        ps.kind = steps[i].kind;
        ps.chosenKind = node.cand.kind;
        ps.intent = node.cand.intent;
        ps.candidateScore = node.cand.score;
        ps.codes = node.cand.codes;
        ps.codes.push_back(std::string("forecast:chosen_") +
                           d5::toString(ps.chosenKind));
        plan.peakIntensity =
            std::max(plan.peakIntensity, ps.intent.intensity);
        plan.steps.push_back(std::move(ps));
    }
    return plan;
}

std::string explainPlan(const HorizonPlan& plan) {
    std::ostringstream os;
    os << "horizon steps=" << plan.steps.size()
       << " total=" << plan.totalScore << " greedy=" << plan.greedyScore
       << " strobe_sec=" << plan.strobeSec
       << " peak=" << plan.peakIntensity
       << " feasible=" << (plan.feasible ? 1 : 0)
       << " complete=" << (plan.complete ? 1 : 0) << "\n";
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        const auto& s = plan.steps[i];
        os << i << " " << d3::toString(s.kind) << " "
           << d5::toString(s.chosenKind) << " intensity=" << s.intent.intensity
           << " strobe_hz=" << s.intent.strobeHz
           << " score=" << s.candidateScore << "\n";
    }
    for (auto& c : plan.codes) os << "code " << c << "\n";
    return os.str();
}

} // namespace lumen::director6
