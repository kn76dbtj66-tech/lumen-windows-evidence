#include "lumen/audio22/meta22.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>
#include <sstream>

namespace lumen::audio22 {
namespace {
const double PI = 3.14159265358979323846;
bool finiteVec(const Vec22& v) {
    for (double x : v) if (!std::isfinite(x)) return false;
    return true;
}
struct Evaluator {
    const Objective22& f;
    const Box22& box;
    long evals = 0;
    double operator()(const Vec22& x) {
        ++evals;
        double v = f(box.clamp(x));
        return std::isfinite(v) ? v : std::numeric_limits<double>::infinity();
    }
};
Vec22 randomIn(std::mt19937_64& rng, const Box22& box) {
    std::uniform_real_distribution<double> u(0.0, 1.0);
    Vec22 x(box.dim());
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = box.lo[i] + u(rng) * (box.hi[i] - box.lo[i]);
    return x;
}
MetaResult22 finish(MetaResult22 r, const Evaluator& ev, const char* method) {
    r.evals = ev.evals;
    r.method = method;
    r.valid = std::isfinite(r.bestF) && !r.bestX.empty();
    return r;
}
}  // namespace

bool Box22::valid() const {
    if (lo.empty() || lo.size() != hi.size()) return false;
    for (std::size_t i = 0; i < lo.size(); ++i)
        if (!std::isfinite(lo[i]) || !std::isfinite(hi[i]) || !(lo[i] < hi[i]))
            return false;
    return true;
}
Vec22 Box22::clamp(const Vec22& x) const {
    Vec22 y = x;
    if (y.size() != dim()) y.assign(dim(), 0.0);
    for (std::size_t i = 0; i < dim(); ++i)
        y[i] = std::min(hi[i], std::max(lo[i], std::isfinite(y[i]) ? y[i] : lo[i]));
    return y;
}
Vec22 Box22::centre() const {
    Vec22 c(dim());
    for (std::size_t i = 0; i < dim(); ++i) c[i] = 0.5 * (lo[i] + hi[i]);
    return c;
}

double sphere22(const Vec22& x) {
    if (x.empty() || !finiteVec(x)) return std::numeric_limits<double>::quiet_NaN();
    double s = 0; for (double v : x) s += v * v; return s;
}
double rosenbrock22(const Vec22& x) {
    if (x.size() < 2 || !finiteVec(x)) return std::numeric_limits<double>::quiet_NaN();
    double s = 0;
    for (std::size_t i = 0; i + 1 < x.size(); ++i) {
        double a = x[i + 1] - x[i] * x[i], b = 1.0 - x[i];
        s += 100.0 * a * a + b * b;
    }
    return s;
}
double rastrigin22(const Vec22& x) {
    if (x.empty() || !finiteVec(x)) return std::numeric_limits<double>::quiet_NaN();
    double s = 10.0 * double(x.size());
    for (double v : x) s += v * v - 10.0 * std::cos(2 * PI * v);
    return s;
}
double ackley22(const Vec22& x) {
    if (x.empty() || !finiteVec(x)) return std::numeric_limits<double>::quiet_NaN();
    double sq = 0, cs = 0;
    for (double v : x) { sq += v * v; cs += std::cos(2 * PI * v); }
    double n = double(x.size());
    return -20.0 * std::exp(-0.2 * std::sqrt(sq / n)) -
           std::exp(cs / n) + 20.0 + std::exp(1.0);
}

MetaResult22 genetic22(const Objective22& f, const Box22& box, int pop,
                       int gens, std::uint64_t seed, double mutRate,
                       double mutScale, int elite) {
    MetaResult22 r;
    if (!box.valid() || pop < 4 || gens < 1) return r;
    elite = std::min(std::max(elite, 0), pop - 1);
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<double> gauss(0.0, 1.0);
    Evaluator ev{f, box};
    Matrix22 population(pop);
    Vec22 fit(pop);
    for (int i = 0; i < pop; ++i) { population[i] = randomIn(rng, box); fit[i] = ev(population[i]); }
    auto tournament = [&]() {
        int best = int(rng() % std::uint64_t(pop));
        for (int t = 0; t < 2; ++t) {
            int c = int(rng() % std::uint64_t(pop));
            if (fit[c] < fit[best]) best = c;
        }
        return best;
    };
    for (int g = 0; g < gens; ++g) {
        std::vector<int> order(pop);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return fit[a] < fit[b]; });
        if (fit[order[0]] < r.bestF) { r.bestF = fit[order[0]]; r.bestX = box.clamp(population[order[0]]); }
        r.history.push_back(r.bestF);
        Matrix22 next; Vec22 nextFit;
        for (int e = 0; e < elite; ++e) { next.push_back(population[order[e]]); nextFit.push_back(fit[order[e]]); }
        while (int(next.size()) < pop) {
            const Vec22& p1 = population[tournament()];
            const Vec22& p2 = population[tournament()];
            Vec22 child(box.dim());
            double alpha = u(rng);  // blend crossover
            for (std::size_t i = 0; i < child.size(); ++i) {
                child[i] = alpha * p1[i] + (1 - alpha) * p2[i];
                if (u(rng) < mutRate)
                    child[i] += gauss(rng) * mutScale * (box.hi[i] - box.lo[i]);
            }
            child = box.clamp(child);
            next.push_back(child);
            nextFit.push_back(ev(child));
        }
        population = std::move(next); fit = std::move(nextFit);
    }
    int best = int(std::min_element(fit.begin(), fit.end()) - fit.begin());
    if (fit[best] < r.bestF) { r.bestF = fit[best]; r.bestX = box.clamp(population[best]); }
    return finish(r, ev, "genetic");
}

MetaResult22 diffEvolution22(const Objective22& f, const Box22& box, int pop,
                             int gens, std::uint64_t seed, double F, double CR) {
    MetaResult22 r;
    if (!box.valid() || pop < 4 || gens < 1) return r;
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    Evaluator ev{f, box};
    Matrix22 population(pop); Vec22 fit(pop);
    for (int i = 0; i < pop; ++i) { population[i] = randomIn(rng, box); fit[i] = ev(population[i]); }
    auto pick = [&](int exclude) {
        int c; do { c = int(rng() % std::uint64_t(pop)); } while (c == exclude);
        return c;
    };
    for (int g = 0; g < gens; ++g) {
        for (int i = 0; i < pop; ++i) {
            int a = pick(i), b = pick(i), c = pick(i);
            Vec22 trial = population[i];
            std::size_t jrand = rng() % box.dim();
            for (std::size_t j = 0; j < box.dim(); ++j) {
                if (u(rng) < CR || j == jrand)
                    trial[j] = population[a][j] + F * (population[b][j] - population[c][j]);
            }
            trial = box.clamp(trial);
            double tf = ev(trial);
            if (tf <= fit[i]) { population[i] = trial; fit[i] = tf; }
        }
        int best = int(std::min_element(fit.begin(), fit.end()) - fit.begin());
        if (fit[best] < r.bestF) { r.bestF = fit[best]; r.bestX = box.clamp(population[best]); }
        r.history.push_back(r.bestF);
    }
    return finish(r, ev, "differential-evolution");
}

MetaResult22 particleSwarm22(const Objective22& f, const Box22& box,
                             int particles, int iters, std::uint64_t seed,
                             double w, double c1, double c2) {
    MetaResult22 r;
    if (!box.valid() || particles < 2 || iters < 1) return r;
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    Evaluator ev{f, box};
    Matrix22 pos(particles), vel(particles), pbest(particles);
    Vec22 pfit(particles);
    for (int i = 0; i < particles; ++i) {
        pos[i] = randomIn(rng, box);
        vel[i].assign(box.dim(), 0.0);
        for (std::size_t j = 0; j < box.dim(); ++j)
            vel[i][j] = (u(rng) - 0.5) * (box.hi[j] - box.lo[j]);
        pbest[i] = pos[i]; pfit[i] = ev(pos[i]);
        if (pfit[i] < r.bestF) { r.bestF = pfit[i]; r.bestX = pos[i]; }
    }
    for (int it = 0; it < iters; ++it) {
        for (int i = 0; i < particles; ++i) {
            for (std::size_t j = 0; j < box.dim(); ++j) {
                double vmax = box.hi[j] - box.lo[j];
                vel[i][j] = w * vel[i][j] +
                            c1 * u(rng) * (pbest[i][j] - pos[i][j]) +
                            c2 * u(rng) * (r.bestX[j] - pos[i][j]);
                vel[i][j] = std::min(vmax, std::max(-vmax, vel[i][j]));
                pos[i][j] += vel[i][j];
            }
            pos[i] = box.clamp(pos[i]);
            double fv = ev(pos[i]);
            if (fv < pfit[i]) { pfit[i] = fv; pbest[i] = pos[i]; }
            if (fv < r.bestF) { r.bestF = fv; r.bestX = pos[i]; }
        }
        r.history.push_back(r.bestF);
    }
    return finish(r, ev, "particle-swarm");
}

MetaResult22 simulatedAnnealing22(const Objective22& f, const Box22& box,
                                  int iters, std::uint64_t seed, double t0,
                                  double t1, double step) {
    MetaResult22 r;
    if (!box.valid() || iters < 1 || !(t0 > 0) || !(t1 > 0) || !(step > 0)) return r;
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    std::normal_distribution<double> gauss(0.0, 1.0);
    Evaluator ev{f, box};
    Vec22 x = randomIn(rng, box);
    double fx = ev(x);
    r.bestX = x; r.bestF = fx;
    int block = std::max(1, iters / 200);
    for (int it = 0; it < iters; ++it) {
        double frac = iters > 1 ? double(it) / double(iters - 1) : 1.0;
        double temp = t0 * std::pow(t1 / t0, frac);
        double scale = step * (0.05 + 0.95 * (1.0 - frac));
        Vec22 y = x;
        for (std::size_t j = 0; j < y.size(); ++j)
            y[j] += gauss(rng) * scale * (box.hi[j] - box.lo[j]);
        y = box.clamp(y);
        double fy = ev(y);
        if (fy <= fx || u(rng) < std::exp(-(fy - fx) / temp)) { x = y; fx = fy; }
        if (fx < r.bestF) { r.bestF = fx; r.bestX = x; }
        if (it % block == 0 || it == iters - 1) r.history.push_back(r.bestF);
    }
    return finish(r, ev, "simulated-annealing");
}

namespace {
// Cyclic Jacobi eigendecomposition of a symmetric matrix.
// Returns eigenvalues; columns of `vecs` are the eigenvectors.
Vec22 jacobiEigen(Matrix22 a, Matrix22& vecs) {
    std::size_t n = a.size();
    vecs.assign(n, Vec22(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) vecs[i][i] = 1.0;
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0;
        for (std::size_t p = 0; p < n; ++p)
            for (std::size_t q = p + 1; q < n; ++q) off += a[p][q] * a[p][q];
        if (off < 1e-24) break;
        for (std::size_t p = 0; p < n; ++p) {
            for (std::size_t q = p + 1; q < n; ++q) {
                if (std::abs(a[p][q]) < 1e-300) continue;
                double theta = 0.5 * std::atan2(2 * a[p][q], a[q][q] - a[p][p]);
                double c = std::cos(theta), s = std::sin(theta);
                for (std::size_t k = 0; k < n; ++k) {
                    double akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (std::size_t k = 0; k < n; ++k) {
                    double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (std::size_t k = 0; k < n; ++k) {
                    double vkp = vecs[k][p], vkq = vecs[k][q];
                    vecs[k][p] = c * vkp - s * vkq;
                    vecs[k][q] = s * vkp + c * vkq;
                }
            }
        }
    }
    Vec22 vals(n);
    for (std::size_t i = 0; i < n; ++i) vals[i] = a[i][i];
    return vals;
}
}  // namespace

MetaResult22 cmaEs22(const Objective22& f, const Box22& box, int pop,
                     int gens, std::uint64_t seed, double sigma0) {
    MetaResult22 r;
    if (!box.valid() || gens < 1 || !(sigma0 > 0)) return r;
    const std::size_t n = box.dim();
    int lambda = pop > 0 ? pop : 4 + int(3.0 * std::log(double(n)));
    lambda = std::max(lambda, 4);
    int mu = lambda / 2;
    Vec22 weights(mu);
    double wsum = 0;
    for (int i = 0; i < mu; ++i) { weights[i] = std::log(mu + 0.5) - std::log(i + 1.0); wsum += weights[i]; }
    double mueff = 0;
    for (double& w : weights) { w /= wsum; mueff += w * w; }
    mueff = 1.0 / mueff;
    double cc = (4 + mueff / n) / (n + 4 + 2 * mueff / n);
    double cs = (mueff + 2) / (n + mueff + 5);
    double c1 = 2 / ((n + 1.3) * (n + 1.3) + mueff);
    double cmu = std::min(1 - c1, 2 * (mueff - 2 + 1 / mueff) /
                                      ((n + 2) * (n + 2) + mueff));
    double damps = 1 + 2 * std::max(0.0, std::sqrt((mueff - 1) / (n + 1)) - 1) + cs;
    double chiN = std::sqrt(double(n)) * (1 - 1.0 / (4 * n) + 1.0 / (21.0 * n * n));

    std::mt19937_64 rng(seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    Evaluator ev{f, box};
    Vec22 mean = box.centre();
    double meanWidth = 0;
    for (std::size_t i = 0; i < n; ++i) meanWidth += box.hi[i] - box.lo[i];
    meanWidth /= double(n);
    double sigma = sigma0 * meanWidth;
    Matrix22 C(n, Vec22(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) C[i][i] = 1.0;
    Vec22 pc(n, 0.0), ps(n, 0.0);

    for (int g = 0; g < gens; ++g) {
        Matrix22 B;
        Vec22 evals = jacobiEigen(C, B);
        Vec22 d(n);
        for (std::size_t i = 0; i < n; ++i) d[i] = std::sqrt(std::max(evals[i], 1e-20));
        // Sample lambda candidates: x = mean + sigma * B diag(d) z
        Matrix22 xs(lambda, Vec22(n)), ys(lambda, Vec22(n)), zs(lambda, Vec22(n));
        Vec22 fit(lambda);
        for (int i = 0; i < lambda; ++i) {
            for (std::size_t j = 0; j < n; ++j) zs[i][j] = gauss(rng);
            for (std::size_t a = 0; a < n; ++a) {
                double s = 0;
                for (std::size_t b = 0; b < n; ++b) s += B[a][b] * d[b] * zs[i][b];
                ys[i][a] = s;
                xs[i][a] = mean[a] + sigma * s;
            }
            xs[i] = box.clamp(xs[i]);
            fit[i] = ev(xs[i]);
            if (fit[i] < r.bestF) { r.bestF = fit[i]; r.bestX = xs[i]; }
        }
        r.history.push_back(r.bestF);
        std::vector<int> order(lambda);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return fit[a] < fit[b]; });
        // Weighted recombination (in y space, before clamping distortion).
        Vec22 yMean(n, 0.0), zMean(n, 0.0);
        for (int i = 0; i < mu; ++i) {
            for (std::size_t a = 0; a < n; ++a) {
                yMean[a] += weights[i] * ys[order[i]][a];
                zMean[a] += weights[i] * zs[order[i]][a];
            }
        }
        for (std::size_t a = 0; a < n; ++a) mean[a] += sigma * yMean[a];
        mean = box.clamp(mean);
        // Evolution path ps uses C^{-1/2} yMean = B diag(1/d) zMean-ish:
        // zMean is already in the whitened basis, rotate back by B.
        Vec22 invSqrtY(n, 0.0);
        for (std::size_t a = 0; a < n; ++a) {
            double s = 0;
            for (std::size_t b = 0; b < n; ++b) s += B[a][b] * zMean[b];
            invSqrtY[a] = s;
        }
        double psNorm = 0;
        for (std::size_t a = 0; a < n; ++a) {
            ps[a] = (1 - cs) * ps[a] + std::sqrt(cs * (2 - cs) * mueff) * invSqrtY[a];
            psNorm += ps[a] * ps[a];
        }
        psNorm = std::sqrt(psNorm);
        double hsig = (psNorm / std::sqrt(1 - std::pow(1 - cs, 2.0 * (g + 1))) /
                       chiN < 1.4 + 2.0 / (n + 1)) ? 1.0 : 0.0;
        for (std::size_t a = 0; a < n; ++a)
            pc[a] = (1 - cc) * pc[a] + hsig * std::sqrt(cc * (2 - cc) * mueff) * yMean[a];
        // Covariance update: rank-one + rank-mu.
        double deltaH = (1 - hsig) * cc * (2 - cc);
        for (std::size_t a = 0; a < n; ++a) {
            for (std::size_t b = 0; b < n; ++b) {
                double rankMu = 0;
                for (int i = 0; i < mu; ++i)
                    rankMu += weights[i] * ys[order[i]][a] * ys[order[i]][b];
                C[a][b] = (1 - c1 - cmu) * C[a][b] +
                          c1 * (pc[a] * pc[b] + deltaH * C[a][b]) +
                          cmu * rankMu;
            }
        }
        for (std::size_t a = 0; a < n; ++a)
            for (std::size_t b = a + 1; b < n; ++b)
                C[a][b] = C[b][a] = 0.5 * (C[a][b] + C[b][a]);
        sigma *= std::exp((cs / damps) * (psNorm / chiN - 1));
        sigma = std::min(std::max(sigma, 1e-12), 10 * meanWidth);
        if (!finiteVec(mean)) break;
    }
    return finish(r, ev, "cma-es");
}

std::string metaJson22(const MetaResult22& r) {
    std::ostringstream os;
    os << "{\"method\":\"" << r.method << "\",\"valid\":" << (r.valid ? "true" : "false")
       << ",\"bestF\":" << (std::isfinite(r.bestF) ? std::to_string(r.bestF) : "null")
       << ",\"evals\":" << r.evals << ",\"bestX\":[";
    for (std::size_t i = 0; i < r.bestX.size(); ++i) {
        if (i) os << ",";
        os << r.bestX[i];
    }
    os << "]}";
    return os.str();
}
std::string metaExplain22(const MetaResult22& r) {
    std::ostringstream os;
    if (!r.valid) return "Metaheuristic preview invalid (bad box/budget or no finite objective value).";
    os << r.method << " preview: best objective " << r.bestF << " after "
       << r.evals << " in-process evaluations. Stochastic search gives no "
       << "optimality certificate; the point is a suggestion for validated, "
       << "undoable application, never applied directly to a live rig.";
    return os.str();
}

}  // namespace lumen::audio22
