#pragma once
// LUMEN play22: playback depth, twenty-second layer.
//
// Above playback2 (runtime) and play2..play21 (editing; pages/follow;
// mark/timecode/guard; timeline/blind/limiter; audit/trajectory;
// chase/surgery/search/energy; renumber/morph/cluster; merge3/trigger-
// graph/quantize/load/preset-mining; remap/dedup/workload/thinning;
// operator-error/flash/rehearsal/compression/reorder/CPM; jump-matrix/
// block/Monte-Carlo/PCA/paging/Merkle/motifs; sections/information/
// MST/alignment/layout/curves/choreography/intervals; periodicity/
// Markov/thermal/clock/Kalman/HMM/Fiedler/prep; wavelet/changepoints/
// cross-correlation/centrality/knapsack/assignment/survival/AR;
// isotonic/GMM/Lomb-Scargle/min-cost-flow/set-cover/beta/PID/LP;
// DTW/NNLS/GP/MDP/Erlang-C/Wasserstein/permutation-entropy/CUSUM;
// lasso/Pareto/particle-filter/Hawkes/Lempel-Ziv/recurrence/KLL/
// Reed-Solomon; conformal/UCB/Shapley/Huber/GARCH/Bloom/reservoir/
// stable-matching; Holt-Winters/logistic/HyperLogLog/Count-Min/
// Fenwick/SCC/Levenshtein/Nelder-Mead; FFT/decision-tree/Aho-Corasick/
// Huffman/NMF/graph-colouring/consistent-hashing/OR-Set). play22 adds
// the centroid-clustering / generative-classifier / substring-index /
// lazy-range / route-existence / stochastic-optimisation /
// singular-value / association-rule depth those layers leave out,
// without duplicating their models and without any DMX/physical
// output (demo-mode safe). Everything is a pure function of its
// inputs (the segment tree is copyable value state) -- plans and
// reports for the caller / AI read+preview hooks, never a direct
// mutation of a live engine:
//
//   * k-means++ clustering: partition settled looks (or any points)
//     into k centroid families with inertia, restarts and an exact
//     silhouette. play8 look clustering is threshold union-find and
//     play16 GMM is a soft probabilistic mixture; neither gives the
//     hard Voronoi partition with a chosen k.
//   * Gaussian naive Bayes: generative classifier with per-class
//     Gaussian feature models, priors and posterior probabilities.
//     play20 logistic / play21 CART are discriminative; neither
//     models the class-conditional densities (or works from a
//     handful of labelled faults with a stated prior).
//   * Suffix array + LCP: index a text (show log, cue-name corpus)
//     once, then count/locate any substring by binary search, count
//     distinct substrings and find the longest repeated substring.
//     play21 Aho-Corasick needs the patterns up front; it cannot
//     answer arbitrary substring queries or repetition structure.
//   * Lazy segment tree: range add / range assign with range
//     sum/min/max/mean queries over a timeline of slots. play20
//     Fenwick does prefix sums under point updates only; it cannot
//     apply a range offset or report a range minimum.
//   * Eulerian trail: does a route use every edge of a multigraph
//     exactly once (cable runs, fixture-to-fixture daisy chains,
//     executor visit orders), and what is it? play13 MST connects
//     vertices cheapest; play20 SCC is directed reachability.
//     Neither decides edge-exact traversability.
//   * Simulated annealing: seeded stochastic box optimisation with
//     geometric cooling and reheating cycles for rugged objectives
//     (layout scores with plateaus/cliffs). play20 Nelder-Mead is a
//     deterministic local simplex; it cannot accept a worse step to
//     escape a local minimum.
//   * SVD (one-sided Jacobi): singular values/vectors, condition
//     number, energy spectrum and Eckart-Young low-rank
//     approximation of any matrix (settled looks included). play12
//     PCA is the covariance eigenproblem of centred data and play21
//     NMF forces nonnegativity; neither exposes the singular
//     spectrum or the optimal rank-k error.
//   * Apriori association rules: frequent itemsets and
//     support/confidence/lift rules over transactions (parameters
//     that are on together per cue, executors used together per
//     scene). play9 preset mining finds recurring exact value
//     fragments; it does not mine co-occurrence implications.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play22 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// ------------------------------------------------------------------ k-means
struct KMeansOptions {
    int k = 3;              // clusters, 1..min(n, 256)
    int maxIterations = 300;  // Lloyd sweeps per restart, 1..10000
    int restarts = 4;       // k-means++ restarts, best inertia wins, 1..32
    std::uint64_t seed = 1; // deterministic initialisation
    // Converged when assignments stop changing or the relative
    // inertia decrease of one sweep falls below this (>= 0).
    double tolerance = 1e-9;
};

struct KMeansReport {
    bool valid = false;
    std::string error;
    int n = 0, dimension = 0, k = 0;
    int iterations = 0;   // sweeps of the winning restart
    int restartUsed = 0;  // index of the winning restart
    bool converged = false;
    double inertia = 0.0;         // sum of squared distances to centroid
    double initialInertia = 0.0;  // winning restart, after seeding
    std::vector<double> inertiaHistory;  // per sweep, non-increasing
    // Clusters are reordered by size descending (ties: centroid
    // lexicographic) so reports are stable across restarts/seeds
    // that find the same partition.
    std::vector<std::vector<double>> centroids;  // k x dimension
    std::vector<int> assignments;                // per point, 0..k-1
    std::vector<int> clusterSizes;
    std::vector<double> distances;  // Euclidean distance to own centroid
    // Exact mean silhouette in [-1, 1] (singletons score 0). Only
    // computed for n <= 2000 and k >= 2; silhouetteComputed says so.
    bool silhouetteComputed = false;
    double silhouette = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Lloyd's algorithm with k-means++ seeding (seeded splitmix64) and
// empty-cluster rescue (reseed at the farthest point). Caps:
// n <= 100000, dimension <= 128, n*dimension <= 4e6.
KMeansReport fitKMeans(const std::vector<std::vector<double>>& points,
                       const KMeansOptions& opts = {});

// Nearest centroid of one raw point; -1 when the model is invalid,
// the width mismatches, or a coordinate is non-finite. When
// distanceOut is given it receives the Euclidean distance (NaN on
// failure).
int predictKMeansCluster(const KMeansReport& model,
                         const std::vector<double>& point,
                         double* distanceOut = nullptr);

struct CueKMeansReport {
    bool valid = false;
    std::string error;
    std::vector<double> cueNumbers;
    std::vector<ParamId> paramIds;  // columns of the settled matrix
    KMeansReport model;             // rows = cues, cols = paramIds
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Cluster settled looks (tracking/block applied, absent = 0, values
// clamped to [0,1] with a warning). k is clamped to the cue count
// with a warning.
CueKMeansReport clusterCueLooks(const Sequence& seq,
                                const KMeansOptions& opts = {});

// ------------------------------------------------------- Gaussian naive Bayes
struct GnbOptions {
    // Variance smoothing: epsilon = varSmoothing * (largest feature
    // variance over the whole training set) is added to every
    // per-class variance. In [0, 1].
    double varSmoothing = 1e-9;
    // Optional class priors, in ascending sorted-label order. Empty
    // = empirical frequencies. Entries must be > 0; they are
    // normalised to sum 1 (warned when they did not already).
    std::vector<double> priors;
};

struct GnbReport {
    bool valid = false;
    std::string error;
    int n = 0, dimension = 0;
    std::vector<int> classes;      // sorted unique labels
    std::vector<int> classCounts;
    std::vector<double> priors;    // normalised, per class
    double epsilon = 0.0;          // variance smoothing actually added
    std::vector<std::vector<double>> means;      // class x dimension
    std::vector<std::vector<double>> variances;  // class x dimension
    std::vector<int> predicted;                  // training-set labels
    // Training-set posterior per class (rows sum to 1).
    std::vector<std::vector<double>> probabilities;
    double accuracy = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Gaussian naive Bayes: per-class mean / population variance per
// feature, log-joint scoring, softmax posteriors. A zero-variance
// feature inside a class is floored (never a division by zero).
// Caps: n <= 200000, dimension <= 128, n*dimension <= 4e6,
// classes <= 1024.
GnbReport fitGaussianNaiveBayes(
    const std::vector<std::vector<double>>& features,
    const std::vector<int>& labels, const GnbOptions& opts = {});

struct GnbPrediction {
    bool valid = false;
    std::string error;
    int label = 0;                      // argmax class (ties: lowest)
    std::vector<double> probabilities;  // per class, sums to 1
    std::vector<double> logJoints;      // log prior + log likelihood
    [[nodiscard]] std::string describe() const;
};

GnbPrediction predictGaussianNaiveBayes(const GnbReport& model,
                                        const std::vector<double>& features);

// -------------------------------------------------------------- suffix array
struct SuffixArrayReport {
    bool valid = false;
    std::string error;
    std::string text;
    std::vector<int> suffixArray;  // start offsets, lexicographic order
    std::vector<int> lcp;          // lcp[i] = common prefix of SA[i], SA[i-1]
    // n*(n+1)/2 - sum(lcp): exact count of distinct substrings.
    long long distinctSubstrings = 0;
    int longestRepeatedLength = 0;
    std::string longestRepeated;        // first (lowest SA index) witness
    long long longestRepeatedCount = 0; // occurrences of that witness
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// SA-doubling with counting sort, O(n log n); Kasai LCP. Byte-wise
// (unsigned) ordering. Empty text is an error. Cap: 1e6 bytes.
SuffixArrayReport buildSuffixArray(const std::string& text);

struct SuffixSearchOptions {
    // Stop recording after this many occurrences (report.truncated);
    // count stays exact. 0..1e7.
    long long maxOccurrences = 100000;
};

struct SuffixSearchReport {
    bool valid = false;
    std::string error;
    long long count = 0;                 // exact occurrence count
    std::vector<int> occurrences;        // start offsets, ascending
    bool truncated = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Binary-search the suffix array for `pattern` (overlapping
// occurrences included). Empty pattern is an error.
SuffixSearchReport searchSuffixArray(const SuffixArrayReport& model,
                                     const std::string& pattern,
                                     const SuffixSearchOptions& opts = {});

// --------------------------------------------------------- lazy segment tree
struct SegQuery {
    bool valid = false;
    double sum = 0.0;
    double min = 0.0;
    double max = 0.0;
    double mean = 0.0;
    long long count = 0;  // slots in the queried range
};

// Range add / range assign / range sum-min-max over a fixed-size
// array of slots (timeline cells, executor levels over time...).
// Copyable value state; ranges are half-open [l, r). Invalid ranges
// or non-finite values are refused without state change. Cap:
// 1e6 slots.
class LazySegmentTree {
public:
    LazySegmentTree() = default;
    explicit LazySegmentTree(const std::vector<double>& values);

    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] std::size_t size() const { return n_; }

    bool rangeAdd(std::size_t l, std::size_t r, double delta);
    bool rangeAssign(std::size_t l, std::size_t r, double value);
    [[nodiscard]] SegQuery query(std::size_t l, std::size_t r) const;
    // NaN when invalid or out of range.
    [[nodiscard]] double pointQuery(std::size_t index) const;
    [[nodiscard]] std::vector<double> values() const;  // materialised
    [[nodiscard]] std::string describe() const;

private:
    struct Node {
        double sum = 0.0, min = 0.0, max = 0.0;
        double lazyAdd = 0.0;
        double assignValue = 0.0;
        bool hasAssign = false;  // invariant: hasAssign => lazyAdd == 0
    };
    bool valid_ = false;
    std::size_t n_ = 0;
    mutable std::vector<Node> tree_;  // 4n, queries push lazily
    void build(std::size_t node, std::size_t l, std::size_t r,
               const std::vector<double>& values) const;
    void applyAssign(std::size_t node, std::size_t l, std::size_t r,
                     double value) const;
    void applyAdd(std::size_t node, std::size_t l, std::size_t r,
                  double delta) const;
    void push(std::size_t node, std::size_t l, std::size_t r) const;
    void pull(std::size_t node) const;
    void updateAdd(std::size_t node, std::size_t l, std::size_t r,
                   std::size_t ql, std::size_t qr, double delta) const;
    void updateAssign(std::size_t node, std::size_t l, std::size_t r,
                      std::size_t ql, std::size_t qr, double value) const;
    void queryRec(std::size_t node, std::size_t l, std::size_t r,
                  std::size_t ql, std::size_t qr, SegQuery& out) const;
};

// ------------------------------------------------------------- Eulerian trail
struct EulerianReport {
    bool valid = false;
    std::string error;
    int nodeCount = 0;
    long long edgeCount = 0;
    std::vector<int> degrees;  // self-loop contributes 2
    std::vector<int> oddDegreeNodes;
    int componentsWithEdges = 0;  // ignoring isolated nodes
    int isolatedNodes = 0;
    bool hasEulerianCircuit = false;  // closed trail using every edge
    bool hasEulerianTrail = false;    // circuit or open trail
    // Node sequence of one trail (edgeCount + 1 entries) and the
    // input edge indices it traverses; empty when no trail exists.
    std::vector<int> trailNodes;
    std::vector<int> trailEdgeIndices;
    int startNode = -1, endNode = -1;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Undirected multigraph (parallel edges and self-loops allowed).
// A trail exists iff edges lie in one component (ignoring isolated
// nodes) and 0 or 2 nodes have odd degree; Hierholzer constructs
// it. No edges: the trivial circuit at node 0. Caps: 100000 nodes,
// 1e6 edges.
EulerianReport analyzeEulerianTrail(
    int nodeCount, const std::vector<std::pair<int, int>>& edges);

// -------------------------------------------------------- simulated annealing
struct AnnealingOptions {
    std::uint64_t seed = 1;       // deterministic proposal stream
    long long maxEvaluations = 20000;  // objective calls, 10..5e6
    double initialTemperature = 1.0;   // > 0, in objective units
    double finalTemperature = 1e-4;    // > 0, <= initialTemperature
    // Gaussian proposal sigma as a fraction of each box width at
    // the initial temperature, in (0, 2]; sigma anneals with
    // sqrt(T / T0). Proposals are reflected back into the box.
    double stepScale = 0.1;
    // Reheating cycles: the temperature schedule restarts from the
    // best point found so far. Evaluations split evenly. 1..100.
    int cycles = 1;
};

struct AnnealingReport {
    bool valid = false;
    std::string error;
    int dimension = 0;
    long long evaluations = 0;
    long long accepted = 0;
    long long acceptedWorse = 0;       // uphill moves taken
    long long nonFiniteProposals = 0;  // rejected, never accepted
    double acceptanceRate = 0.0;
    double initialValue = 0.0;
    std::vector<double> initialPoint;
    double bestValue = 0.0;
    std::vector<double> bestPoint;
    double finalValue = 0.0;  // current point at the end (may be worse)
    std::vector<double> finalPoint;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Minimise `objective` over the box [lower, upper] starting from
// `start` (clamped into the box, warned). Geometric cooling from
// initialTemperature to finalTemperature across each cycle's
// evaluations; Metropolis acceptance exp(-delta / T). A non-finite
// objective at the start point is an error; later non-finite
// proposals are rejected and counted. Dimension 1..128.
AnnealingReport annealMinimize(
    const std::function<double(const std::vector<double>&)>& objective,
    const std::vector<double>& start, const std::vector<double>& lower,
    const std::vector<double>& upper, const AnnealingOptions& opts = {});

// ---------------------------------------------------------------------- SVD
struct SvdOptions {
    int maxSweeps = 100;  // one-sided Jacobi sweeps, 1..1000
    // Rank counts singular values > rankTolerance * sigma_max.
    double rankTolerance = 1e-10;  // in [0, 1)
};

struct SvdReport {
    bool valid = false;
    std::string error;
    int rows = 0, cols = 0;
    // r = min(rows, cols) singular values, descending, >= 0.
    std::vector<double> singularValues;
    std::vector<std::vector<double>> u;   // rows x r, orthonormal cols
    std::vector<std::vector<double>> vt;  // r x cols, orthonormal rows
    int rank = 0;                    // at rankTolerance
    double conditionNumber = 0.0;    // sigma_max / sigma_min (inf if 0)
    double frobeniusNorm = 0.0;      // ||A||_F = sqrt(sum sigma^2)
    double reconstructionError = 0.0; // ||A - U S Vt||_F
    // Cumulative fraction of sum(sigma^2) captured by the top i+1
    // components (the Eckart-Young energy spectrum).
    std::vector<double> cumulativeEnergy;
    int sweeps = 0;
    bool converged = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Thin SVD A = U diag(sigma) Vt by one-sided Jacobi rotations
// (transposed internally when rows < cols). Sign convention: the
// largest-|entry| of each U column is positive. Caps: rows*cols
// <= 4e6, min(rows, cols) <= 256.
SvdReport computeSvd(const std::vector<std::vector<double>>& matrix,
                     const SvdOptions& opts = {});

// Optimal rank-k approximation U_k diag(sigma_k) Vt_k; empty when
// the model is invalid or k is outside [0, r]. k = 0 gives zeros.
std::vector<std::vector<double>> lowRankApproximation(const SvdReport& model,
                                                      int k);
// Eckart-Young error of the rank-k approximation:
// sqrt(sum_{i>k} sigma_i^2). NaN when invalid / k out of range.
double lowRankError(const SvdReport& model, int k);

struct CueSvdReport {
    bool valid = false;
    std::string error;
    std::vector<double> cueNumbers;
    std::vector<ParamId> paramIds;  // columns of the settled matrix
    SvdReport model;                // rows = cues, cols = paramIds
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Singular spectrum of the settled cue x parameter matrix
// (tracking/block applied, absent = 0, values clamped to [0,1]
// with a warning): how many independent looks the stack really has.
CueSvdReport analyzeCueSvd(const Sequence& seq, const SvdOptions& opts = {});

// ------------------------------------------------------------------- Apriori
struct AprioriOptions {
    double minSupport = 0.1;  // fraction of transactions, in (0, 1]
    int maxItemsetSize = 4;   // 1..16
    double minConfidence = 0.5;  // rule filter, in [0, 1]
    long long maxItemsets = 100000;  // recording cap, 1..1e7
    long long maxRules = 100000;     // recording cap, 0..1e7
};

struct FrequentItemset {
    std::vector<std::string> items;  // sorted
    long long supportCount = 0;
    double support = 0.0;  // supportCount / transactionCount
};

struct AssociationRule {
    std::vector<std::string> antecedent;  // sorted, non-empty
    std::vector<std::string> consequent;  // sorted, non-empty, disjoint
    long long supportCount = 0;           // of antecedent + consequent
    double support = 0.0;
    double confidence = 0.0;  // P(consequent | antecedent)
    double lift = 0.0;        // confidence / P(consequent); 1 = indep.
};

struct AprioriReport {
    bool valid = false;
    std::string error;
    long long transactionCount = 0;
    long long emptyTransactions = 0;
    int distinctItems = 0;
    long long minSupportCount = 0;  // ceil(minSupport * transactions)
    // Sorted by size, then lexicographically by items.
    std::vector<FrequentItemset> itemsets;
    // Sorted by confidence desc, lift desc, then antecedent /
    // consequent lexicographic.
    std::vector<AssociationRule> rules;
    bool truncated = false;  // a recording cap stopped the mining
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Level-wise Apriori with downward-closure pruning; duplicate items
// inside one transaction count once, empty transactions still count
// toward the support denominator. Caps: 100000 transactions, 4e6
// total items, 10000 distinct items.
AprioriReport mineApriori(
    const std::vector<std::vector<std::string>>& transactions,
    const AprioriOptions& opts = {});

struct CueAprioriReport {
    bool valid = false;
    std::string error;
    std::vector<double> cueNumbers;
    std::vector<ParamId> paramIds;  // parameters seen above threshold
    double threshold = 0.0;
    AprioriReport model;  // items are parameter ids as decimal strings
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Co-occurrence rules over settled cues: one transaction per cue,
// items = parameters whose settled value exceeds `threshold`
// (in [0, 1)). "When param 101 is on, param 205 is on too (conf
// 0.9, lift 1.8)" -- candidate preset/group structure.
CueAprioriReport mineCueParameterRules(const Sequence& seq,
                                       const AprioriOptions& opts = {},
                                       double threshold = 0.01);

}  // namespace lumen::play22
