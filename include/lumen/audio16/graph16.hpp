// LUMEN audio16 — Markov chains and graph analysis for section/cue
// structure: transition estimation from label sequences, stationary
// distribution, entropy rate, PageRank, Dijkstra shortest paths,
// Kruskal minimum spanning tree and graph-Laplacian spectrum
// (algebraic connectivity / Fiedler vector). Planning/analysis only.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio16 {

using Matrix16 = std::vector<std::vector<double>>;

struct MarkovResult16 {
    bool valid = false;
    Matrix16 transition;               // row-stochastic
    Matrix16 counts;                  // observed transition counts
    std::vector<double> stationary;    // pi, pi P = pi, sum = 1
    std::vector<double> meanReturn;    // 1/pi_i (steps)
    double entropyRateBits = 0.0;      // -sum pi_i sum_j Pij log2 Pij
    std::string diagnosticsJson;
};

// Estimate a Markov chain from a label sequence (labels in
// [0, numStates)); alpha = additive (Laplace) smoothing per cell.
MarkovResult16 markovFromSequence(std::span<const int> labels, int numStates,
                                  double alpha = 0.0);
// Analyse a given row-stochastic matrix (rows renormalised; zero rows
// become uniform). Stationary distribution by direct linear solve,
// so periodic chains are handled too.
MarkovResult16 markovAnalyze(const Matrix16& transition);

struct PageRankResult16 {
    bool valid = false;
    std::vector<double> rank;  // sums to 1
    int iterations = 0;
    std::string diagnosticsJson;
};

// PageRank on a weighted directed adjacency matrix (w[i][j] = i -> j);
// dangling nodes redistribute uniformly. damping in (0,1).
PageRankResult16 pageRank(const Matrix16& weights, double damping = 0.85);

struct DijkstraResult16 {
    bool valid = false;
    std::vector<double> distance;  // inf when unreachable
    std::vector<int> previous;     // predecessor, -1 for source/unreached
    int source = -1;
    std::string diagnosticsJson;
};

// Dijkstra on a weighted adjacency matrix; entries <= 0 or non-finite
// mean "no edge" (self-loops ignored).
DijkstraResult16 dijkstra(const Matrix16& weights, int source);
// Reconstruct source->target path (empty when unreachable).
std::vector<int> dijkstraPath(const DijkstraResult16& r, int target);

struct MstEdge16 {
    int u = -1, v = -1;
    double weight = 0.0;
};
struct MstResult16 {
    bool valid = false;
    std::vector<MstEdge16> edges;  // spanning forest when disconnected
    double totalWeight = 0.0;
    int components = 0;
    std::string diagnosticsJson;
};

// Kruskal minimum spanning forest of an undirected weighted matrix
// (upper triangle read; <= 0 / non-finite = no edge).
MstResult16 kruskalMst(const Matrix16& weights);

struct LaplacianResult16 {
    bool valid = false;
    std::vector<double> eigenvalues;  // ascending, >= 0 (clamped)
    double fiedlerValue = 0.0;        // second-smallest eigenvalue
    std::vector<double> fiedlerVector;
    int components = 0;  // multiplicity of eigenvalue 0
    std::string diagnosticsJson;
};

// Spectrum of the combinatorial Laplacian L = D - W of an undirected
// weighted graph (symmetrised), by cyclic Jacobi rotation.
LaplacianResult16 graphLaplacian(const Matrix16& weights);

std::string explainMarkov(const MarkovResult16& r);

}  // namespace lumen::audio16
