// LUMEN audio21 — probabilistic graphical models: discrete factors,
// Bayesian-network factorisation, exact inference by variable elimination
// (marginals + log partition), exact MAP by capped enumeration, loopy
// belief propagation and Gibbs sampling on pairwise MRFs (incl. Ising
// grids), and Chow-Liu tree structure learning from categorical data.
// Complements audio14's HMM (a single chain) and audio16's Markov-chain
// analysis: here arbitrary discrete dependency graphs are queried exactly
// or approximately. Synthetic/preview only: posteriors are suggestions for
// the Director's validated path; no capture, no output anywhere.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "lumen/audio21/gen21.hpp"  // Vec21 / Matrix21

namespace lumen::audio21 {

// A discrete factor: table over `vars` (row-major, last variable fastest),
// `cards[i]` = cardinality of vars[i]. Values are potentials (>= 0), not
// necessarily normalised.
struct Factor21 {
    std::vector<int> vars;
    std::vector<int> cards;
    std::vector<double> table;
    bool valid = false;
};

Factor21 makeFactor21(std::vector<int> vars, std::vector<int> cards,
                      std::vector<double> table);
// Potential at a full assignment (indexed by variable id); NaN if invalid.
double factorValue21(const Factor21& f, const std::vector<int>& assignment);
Factor21 multiplyFactors21(const Factor21& a, const Factor21& b);
// Sum out every variable not in keepVars.
Factor21 marginalizeFactor21(const Factor21& f, const std::vector<int>& keepVars);
// Fix evidence variables to values (they leave the scope).
Factor21 reduceFactor21(const Factor21& f,
                        const std::map<int, int>& evidence);
Factor21 normalizeFactor21(const Factor21& f);  // table sums to 1
double factorSum21(const Factor21& f);

struct GraphicalModel21 {
    std::vector<int> cards;        // cardinality per variable
    std::vector<Factor21> factors;
    bool valid = false;
};

// Bayesian network -> factors. parents[i] lists parent ids of variable i;
// cpts[i] is P(x_i | parents) with parents major, x_i fastest (each parent
// configuration's row must sum to ~1; rows are renormalised defensively).
GraphicalModel21 makeBayesianNetwork21(
    std::vector<int> cards, std::vector<std::vector<int>> parents,
    std::vector<std::vector<double>> cpts);

struct Inference21 {
    Factor21 marginal;        // normalised P(query | evidence)
    double logPartition = 0.0;  // log sum of unnormalised joint (with evidence)
    bool valid = false;
};

// Exact inference by variable elimination (min-fill-ish order: smallest
// resulting factor first). Evidence variables must not be queried.
Inference21 infer21(const GraphicalModel21& model,
                    const std::vector<int>& queryVars,
                    const std::map<int, int>& evidence = {});

struct MapResult21 {
    std::vector<int> assignment;  // full assignment, evidence honoured
    double logJoint = 0.0;        // log unnormalised joint at the MAP point
    bool valid = false;
};
// Exact MAP by enumeration, capped at 2^20 joint states (invalid beyond —
// honest limit; use BP/Gibbs for larger models).
MapResult21 mapInference21(const GraphicalModel21& model,
                           const std::map<int, int>& evidence = {});
std::string inferenceJson21(const Inference21& r);
std::string inferenceExplain21(const Inference21& r);

// ---- Pairwise MRF: loopy BP + Gibbs -----------------------------------------
struct MrfEdge21 {
    int i = 0, j = 0;
    std::vector<double> logTable;  // cards[i] x cards[j], i major
};

struct PairwiseMrf21 {
    std::vector<int> cards;
    std::vector<std::vector<double>> logUnary;  // per variable
    std::vector<MrfEdge21> edges;
    bool valid = false;
};

// Ising grid: binary spins, coupling J rewards agreement, field h rewards 1.
PairwiseMrf21 makeIsing21(int rows, int cols, double coupling, double field = 0.0);

struct BpResult21 {
    std::vector<std::vector<double>> beliefs;  // approximate marginals
    int iterations = 0;
    double maxChange = 0.0;
    bool converged = false;
    bool valid = false;
};
// Damped loopy belief propagation in the log domain. Exact on trees.
BpResult21 beliefPropagation21(const PairwiseMrf21& mrf, int maxIter = 200,
                               double damping = 0.5, double tol = 1e-9);

struct GibbsResult21 {
    std::vector<std::vector<double>> marginals;  // empirical frequencies
    std::vector<int> lastAssignment;
    int sweeps = 0;
    bool valid = false;
};
// Gibbs sampling (systematic scan) after burn-in. Deterministic per seed.
GibbsResult21 gibbsSample21(const PairwiseMrf21& mrf, int sweeps = 2000,
                            int burnIn = 200, std::uint64_t seed = 21);
std::string bpJson21(const BpResult21& r);
std::string bpExplain21(const BpResult21& r);

// ---- Chow-Liu structure learning ---------------------------------------------
struct ChowLiu21 {
    std::vector<std::pair<int, int>> edges;  // maximum-weight spanning tree
    Matrix21 mutualInfo;                     // pairwise empirical MI (nats)
    double totalMutualInfo = 0.0;            // sum of MI over tree edges
    bool valid = false;
};
// Learn the best tree approximation from categorical rows (values in
// [0, cards[j])). Empirical MI with no smoothing — small samples overfit,
// which the explain() text states plainly.
ChowLiu21 chowLiu21(const std::vector<std::vector<int>>& data,
                    const std::vector<int>& cards);
std::string chowLiuJson21(const ChowLiu21& r);
std::string chowLiuExplain21(const ChowLiu21& r);

}  // namespace lumen::audio21
