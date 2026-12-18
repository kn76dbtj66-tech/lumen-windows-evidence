// LUMEN audio22 — metaheuristic (population / stochastic) optimisation
// previews: real-coded genetic algorithm, differential evolution, particle
// swarm, simulated annealing and a (mu/mu_w, lambda) CMA-ES. audio16 had
// convex optimisation + Nelder-Mead/golden-section and audio21 Bayesian
// optimisation; no population metaheuristic existed before. Objectives are
// caller-supplied pure functions evaluated in-process only — a result is a
// preview suggestion for a human/Director validated path, never applied to
// a live rig. No capture, no output.
#pragma once
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace lumen::audio22 {

using Vec22 = std::vector<double>;
using Matrix22 = std::vector<Vec22>;
using Objective22 = std::function<double(const Vec22&)>;

struct Box22 {
    Vec22 lo;
    Vec22 hi;
    bool valid() const;                 // same size, finite, lo < hi
    std::size_t dim() const { return lo.size(); }
    Vec22 clamp(const Vec22& x) const;  // component-wise into the box
    Vec22 centre() const;
};

struct MetaResult22 {
    Vec22 bestX;
    double bestF = std::numeric_limits<double>::infinity();
    std::vector<double> history;  // best-so-far per generation/iteration block
    long evals = 0;
    bool valid = false;
    std::string method;
};

// Classic benchmark objectives (global minimum 0; Rosenbrock at all-ones,
// the others at the origin). NaN on empty input.
double sphere22(const Vec22& x);
double rosenbrock22(const Vec22& x);
double rastrigin22(const Vec22& x);
double ackley22(const Vec22& x);

// All optimisers minimise f over box, are deterministic for a given seed,
// treat non-finite objective values as +inf, and return valid=false on an
// invalid box / non-positive budget / no finite evaluation. Candidates are
// clamped into the box before evaluation (documented bias at boundaries).
MetaResult22 genetic22(const Objective22& f, const Box22& box,
                       int pop = 40, int gens = 100, std::uint64_t seed = 1,
                       double mutRate = 0.15, double mutScale = 0.10,
                       int elite = 2);
MetaResult22 diffEvolution22(const Objective22& f, const Box22& box,
                             int pop = 30, int gens = 100,
                             std::uint64_t seed = 1, double F = 0.7,
                             double CR = 0.9);
MetaResult22 particleSwarm22(const Objective22& f, const Box22& box,
                             int particles = 30, int iters = 100,
                             std::uint64_t seed = 1, double w = 0.7,
                             double c1 = 1.5, double c2 = 1.5);
MetaResult22 simulatedAnnealing22(const Objective22& f, const Box22& box,
                                  int iters = 5000, std::uint64_t seed = 1,
                                  double t0 = 1.0, double t1 = 1e-3,
                                  double step = 0.2);
// (mu/mu_w, lambda) CMA-ES with rank-one + rank-mu covariance update and
// evolution paths; pop<=0 picks lambda = 4 + floor(3 ln dim). sigma0 is a
// fraction of the mean box width. Covariance eigendecomposition by cyclic
// Jacobi each generation — small dimensions only (preview).
MetaResult22 cmaEs22(const Objective22& f, const Box22& box,
                     int pop = 0, int gens = 100, std::uint64_t seed = 1,
                     double sigma0 = 0.3);

std::string metaJson22(const MetaResult22& r);
std::string metaExplain22(const MetaResult22& r);

}  // namespace lumen::audio22
