// LUMEN audio21 generative models implementation. See gen21.hpp.
#include "lumen/audio21/gen21.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::audio21 {
namespace {

constexpr double kPi = 3.14159265358979323846;
double nan21() { return std::numeric_limits<double>::quiet_NaN(); }

struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed ? seed : 0x9e3779b97f4a7c15ULL) {}
    std::uint64_t next() {
        s += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double uni() { return double(next() >> 11) / 9007199254740992.0; }
    double gauss() {
        double u1 = std::max(uni(), 1e-12), u2 = uni();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * kPi * u2);
    }
};

std::string num(double v) {
    char buf[64];
    if (!std::isfinite(v)) return "null";
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}

bool finiteVec(const Vec21& v) {
    for (double x : v)
        if (!std::isfinite(x)) return false;
    return true;
}

// ---- VAE parameter layout ---------------------------------------------------
struct VaeLayout {
    int d, h, l;
    int oW1, ob1, oWmu, obmu, oWlv, oblv, oW3, ob3, oW4, ob4, total;
    VaeLayout(int d_, int h_, int l_) : d(d_), h(h_), l(l_) {
        oW1 = 0; ob1 = oW1 + h * d;
        oWmu = ob1 + h; obmu = oWmu + l * h;
        oWlv = obmu + l; oblv = oWlv + l * h;
        oW3 = oblv + l; ob3 = oW3 + h * l;
        oW4 = ob3 + h; ob4 = oW4 + d * h;
        total = ob4 + d;
    }
};

Vec21 linear(const Vec21& p, int offW, int offB, int out, int in,
             const Vec21& x) {
    Vec21 y(out);
    for (int i = 0; i < out; ++i) {
        double s = p[offB + i];
        for (int j = 0; j < in; ++j) s += p[offW + i * in + j] * x[j];
        y[i] = s;
    }
    return y;
}

}  // namespace

double klGaussian21(const Vec21& mu, const Vec21& logVar) {
    if (mu.empty() || mu.size() != logVar.size() || !finiteVec(mu) ||
        !finiteVec(logVar))
        return nan21();
    double s = 0.0;
    for (std::size_t i = 0; i < mu.size(); ++i)
        s += 1.0 + logVar[i] - mu[i] * mu[i] - std::exp(logVar[i]);
    return -0.5 * s;
}

VaeEncoding21 Vae21::encode(const Vec21& x) const {
    VaeEncoding21 e;
    if (!valid || int(x.size()) != inputDim || !finiteVec(x)) return e;
    VaeLayout lay(inputDim, hidden, latent);
    Vec21 h = linear(params, lay.oW1, lay.ob1, hidden, inputDim, x);
    for (double& v : h) v = std::tanh(v);
    e.mu = linear(params, lay.oWmu, lay.obmu, latent, hidden, h);
    e.logVar = linear(params, lay.oWlv, lay.oblv, latent, hidden, h);
    for (double& v : e.logVar) v = std::clamp(v, -8.0, 8.0);
    e.valid = true;
    return e;
}

Vec21 Vae21::decode(const Vec21& z) const {
    if (!valid || int(z.size()) != latent || !finiteVec(z)) return {};
    VaeLayout lay(inputDim, hidden, latent);
    Vec21 h = linear(params, lay.oW3, lay.ob3, hidden, latent, z);
    for (double& v : h) v = std::tanh(v);
    return linear(params, lay.oW4, lay.ob4, inputDim, hidden, h);
}

Vec21 Vae21::reconstruct(const Vec21& x) const {
    auto e = encode(x);
    if (!e.valid) return {};
    return decode(e.mu);
}

double Vae21::reconMse(const Vec21& x) const {
    Vec21 r = reconstruct(x);
    if (r.empty()) return nan21();
    double s = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) s += (x[i] - r[i]) * (x[i] - r[i]);
    return s / double(x.size());
}

double Vae21::kl(const Vec21& x) const {
    auto e = encode(x);
    if (!e.valid) return nan21();
    return klGaussian21(e.mu, e.logVar);
}

Vec21 Vae21::samplePrior(std::uint64_t seed) const {
    if (!valid) return {};
    Rng rng(seed);
    Vec21 z(latent);
    for (double& v : z) v = rng.gauss();
    return decode(z);
}

Vec21 Vae21::samplePosterior(const Vec21& x, std::uint64_t seed) const {
    auto e = encode(x);
    if (!e.valid) return {};
    Rng rng(seed);
    Vec21 z(latent);
    for (int i = 0; i < latent; ++i)
        z[i] = e.mu[i] + std::exp(0.5 * e.logVar[i]) * rng.gauss();
    return decode(z);
}

Vae21 trainVae21(const Matrix21& data, int latent, int hidden, int epochs,
                 double lr, double beta, std::uint64_t seed) {
    Vae21 m;
    if (data.empty() || data[0].empty() || latent <= 0 || hidden <= 0 ||
        epochs <= 0 || !(lr > 0.0) || beta < 0.0)
        return m;
    const int d = int(data[0].size());
    for (const auto& row : data)
        if (int(row.size()) != d || !finiteVec(row)) return m;
    VaeLayout lay(d, hidden, latent);
    m.inputDim = d; m.hidden = hidden; m.latent = latent;
    m.params.assign(lay.total, 0.0);
    Rng rng(seed);
    auto initW = [&](int off, int out, int in) {
        double scale = std::sqrt(2.0 / double(in + out));
        for (int i = 0; i < out * in; ++i) m.params[off + i] = scale * rng.gauss();
    };
    initW(lay.oW1, hidden, d); initW(lay.oWmu, latent, hidden);
    initW(lay.oWlv, latent, hidden); initW(lay.oW3, hidden, latent);
    initW(lay.oW4, d, hidden);
    m.valid = true;

    Vec21 adamM(lay.total, 0.0), adamV(lay.total, 0.0);
    const double n = double(data.size());
    for (int epoch = 1; epoch <= epochs; ++epoch) {
        Vec21 grad(lay.total, 0.0);
        double lossSum = 0.0, mseSum = 0.0, klSum = 0.0;
        for (const auto& x : data) {
            // Forward.
            Vec21 hPre = linear(m.params, lay.oW1, lay.ob1, hidden, d, x);
            Vec21 h(hidden);
            for (int i = 0; i < hidden; ++i) h[i] = std::tanh(hPre[i]);
            Vec21 mu = linear(m.params, lay.oWmu, lay.obmu, latent, hidden, h);
            Vec21 lvRaw = linear(m.params, lay.oWlv, lay.oblv, latent, hidden, h);
            Vec21 lv(latent), eps(latent), z(latent);
            for (int i = 0; i < latent; ++i) {
                lv[i] = std::clamp(lvRaw[i], -8.0, 8.0);
                eps[i] = rng.gauss();
                z[i] = mu[i] + std::exp(0.5 * lv[i]) * eps[i];
            }
            Vec21 h2Pre = linear(m.params, lay.oW3, lay.ob3, hidden, latent, z);
            Vec21 h2(hidden);
            for (int i = 0; i < hidden; ++i) h2[i] = std::tanh(h2Pre[i]);
            Vec21 out = linear(m.params, lay.oW4, lay.ob4, d, hidden, h2);

            double reconTerm = 0.0, mse = 0.0;
            Vec21 dOut(d);
            for (int i = 0; i < d; ++i) {
                double diff = out[i] - x[i];
                reconTerm += 0.5 * diff * diff;
                mse += diff * diff;
                dOut[i] = diff / n;
            }
            double kl = klGaussian21(mu, lv);
            lossSum += reconTerm + beta * kl;
            mseSum += mse / d;
            klSum += kl;

            // Backward: decoder.
            Vec21 dh2(hidden, 0.0);
            for (int i = 0; i < d; ++i) {
                grad[lay.ob4 + i] += dOut[i];
                for (int j = 0; j < hidden; ++j) {
                    grad[lay.oW4 + i * hidden + j] += dOut[i] * h2[j];
                    dh2[j] += dOut[i] * m.params[lay.oW4 + i * hidden + j];
                }
            }
            Vec21 dz(latent, 0.0);
            for (int i = 0; i < hidden; ++i) {
                double dpre = dh2[i] * (1.0 - h2[i] * h2[i]);
                grad[lay.ob3 + i] += dpre;
                for (int j = 0; j < latent; ++j) {
                    grad[lay.oW3 + i * latent + j] += dpre * z[j];
                    dz[j] += dpre * m.params[lay.oW3 + i * latent + j];
                }
            }
            // Latent heads: recon path + beta * KL gradient.
            Vec21 dmu(latent), dlv(latent);
            for (int i = 0; i < latent; ++i) {
                dmu[i] = dz[i] + beta * mu[i] / n;
                double dlvRecon = dz[i] * 0.5 * std::exp(0.5 * lv[i]) * eps[i];
                double dlvKl = beta * 0.5 * (std::exp(lv[i]) - 1.0) / n;
                dlv[i] = (lvRaw[i] > -8.0 && lvRaw[i] < 8.0)
                             ? dlvRecon + dlvKl : 0.0;
            }
            Vec21 dh(hidden, 0.0);
            for (int i = 0; i < latent; ++i) {
                grad[lay.obmu + i] += dmu[i];
                grad[lay.oblv + i] += dlv[i];
                for (int j = 0; j < hidden; ++j) {
                    grad[lay.oWmu + i * hidden + j] += dmu[i] * h[j];
                    grad[lay.oWlv + i * hidden + j] += dlv[i] * h[j];
                    dh[j] += dmu[i] * m.params[lay.oWmu + i * hidden + j] +
                             dlv[i] * m.params[lay.oWlv + i * hidden + j];
                }
            }
            for (int i = 0; i < hidden; ++i) {
                double dpre = dh[i] * (1.0 - h[i] * h[i]);
                grad[lay.ob1 + i] += dpre;
                for (int j = 0; j < d; ++j)
                    grad[lay.oW1 + i * d + j] += dpre * x[j];
            }
        }
        m.lossHistory.push_back(lossSum / n);
        m.reconHistory.push_back(mseSum / n);
        m.klHistory.push_back(klSum / n);
        // Adam step.
        const double b1 = 0.9, b2 = 0.999, epsA = 1e-8;
        double bc1 = 1.0 - std::pow(b1, epoch), bc2 = 1.0 - std::pow(b2, epoch);
        for (int i = 0; i < lay.total; ++i) {
            adamM[i] = b1 * adamM[i] + (1 - b1) * grad[i];
            adamV[i] = b2 * adamV[i] + (1 - b2) * grad[i] * grad[i];
            m.params[i] -= lr * (adamM[i] / bc1) /
                           (std::sqrt(adamV[i] / bc2) + epsA);
        }
    }
    return m;
}

std::string vaeJson21(const Vae21& m) {
    return "{\"valid\":" + std::string(m.valid ? "true" : "false") +
           ",\"inputDim\":" + std::to_string(m.inputDim) +
           ",\"hidden\":" + std::to_string(m.hidden) +
           ",\"latent\":" + std::to_string(m.latent) +
           ",\"epochs\":" + std::to_string(m.lossHistory.size()) +
           ",\"finalLoss\":" +
           (m.lossHistory.empty() ? "null" : num(m.lossHistory.back())) +
           ",\"finalReconMse\":" +
           (m.reconHistory.empty() ? "null" : num(m.reconHistory.back())) +
           ",\"finalKl\":" +
           (m.klHistory.empty() ? "null" : num(m.klHistory.back())) + "}";
}

std::string vaeExplain21(const Vae21& m) {
    if (!m.valid) return "VAE: invalid (no usable training data).";
    return "VAE " + std::to_string(m.inputDim) + "->" +
           std::to_string(m.latent) + " latent, trained " +
           std::to_string(m.lossHistory.size()) +
           " epochs on caller features only; reconstruction error is a "
           "preview anomaly score, not a validated audio model.";
}

// ---- Diffusion ---------------------------------------------------------------
namespace {
DiffusionSchedule21 finishSchedule(std::vector<double> betas) {
    DiffusionSchedule21 s;
    if (betas.empty()) return s;
    for (double b : betas)
        if (!(b > 0.0 && b < 1.0)) return s;
    s.betas = betas;
    double prod = 1.0;
    for (double b : betas) {
        s.alphas.push_back(1.0 - b);
        prod *= 1.0 - b;
        s.alphaBars.push_back(prod);
    }
    s.valid = true;
    return s;
}
bool tOk(const DiffusionSchedule21& s, int t) {
    return s.valid && t >= 0 && t < s.steps();
}
}  // namespace

DiffusionSchedule21 linearSchedule21(int steps, double betaStart,
                                     double betaEnd) {
    if (steps <= 0) return {};
    std::vector<double> b(steps);
    for (int i = 0; i < steps; ++i)
        b[i] = steps == 1 ? betaStart
                          : betaStart + (betaEnd - betaStart) * i / (steps - 1);
    return finishSchedule(b);
}

DiffusionSchedule21 cosineSchedule21(int steps, double s) {
    if (steps <= 0 || s < 0.0) return {};
    auto f = [&](double t) {
        double c = std::cos(((t / steps) + s) / (1.0 + s) * kPi / 2.0);
        return c * c;
    };
    std::vector<double> b(steps);
    double f0 = f(0.0);
    for (int i = 0; i < steps; ++i) {
        double abPrev = f(double(i)) / f0, ab = f(double(i + 1)) / f0;
        b[i] = std::clamp(1.0 - ab / abPrev, 1e-5, 0.999);
    }
    return finishSchedule(b);
}

double logSnr21(const DiffusionSchedule21& sch, int t) {
    if (!tOk(sch, t)) return nan21();
    double ab = sch.alphaBars[t];
    return std::log(ab / (1.0 - ab));
}

Vec21 qSample21(const Vec21& x0, int t, const Vec21& eps,
                const DiffusionSchedule21& sch) {
    if (!tOk(sch, t) || x0.empty() || x0.size() != eps.size() ||
        !finiteVec(x0) || !finiteVec(eps))
        return {};
    double a = std::sqrt(sch.alphaBars[t]), b = std::sqrt(1.0 - sch.alphaBars[t]);
    Vec21 y(x0.size());
    for (std::size_t i = 0; i < x0.size(); ++i) y[i] = a * x0[i] + b * eps[i];
    return y;
}

Vec21 predictX0FromEps21(const Vec21& xt, int t, const Vec21& epsPred,
                         const DiffusionSchedule21& sch) {
    if (!tOk(sch, t) || xt.empty() || xt.size() != epsPred.size() ||
        !finiteVec(xt) || !finiteVec(epsPred))
        return {};
    double a = std::sqrt(sch.alphaBars[t]), b = std::sqrt(1.0 - sch.alphaBars[t]);
    Vec21 y(xt.size());
    for (std::size_t i = 0; i < xt.size(); ++i) y[i] = (xt[i] - b * epsPred[i]) / a;
    return y;
}

Vec21 diffusionPosteriorMean21(const Vec21& xt, const Vec21& x0, int t,
                               const DiffusionSchedule21& sch) {
    if (!tOk(sch, t) || xt.empty() || xt.size() != x0.size() ||
        !finiteVec(xt) || !finiteVec(x0))
        return {};
    if (t == 0) return x0;
    double ab = sch.alphaBars[t], abPrev = sch.alphaBars[t - 1];
    double beta = sch.betas[t], alpha = sch.alphas[t];
    double cX0 = std::sqrt(abPrev) * beta / (1.0 - ab);
    double cXt = std::sqrt(alpha) * (1.0 - abPrev) / (1.0 - ab);
    Vec21 y(xt.size());
    for (std::size_t i = 0; i < xt.size(); ++i) y[i] = cX0 * x0[i] + cXt * xt[i];
    return y;
}

double diffusionPosteriorVar21(int t, const DiffusionSchedule21& sch) {
    if (!tOk(sch, t)) return nan21();
    if (t == 0) return 0.0;
    return (1.0 - sch.alphaBars[t - 1]) / (1.0 - sch.alphaBars[t]) * sch.betas[t];
}

Vec21 ddimStep21(const Vec21& xt, int t, int tPrev, const Vec21& epsPred,
                 const DiffusionSchedule21& sch) {
    if (!tOk(sch, t) || tPrev < -1 || tPrev >= t) return {};
    Vec21 x0 = predictX0FromEps21(xt, t, epsPred, sch);
    if (x0.empty()) return {};
    if (tPrev < 0) return x0;
    double abPrev = sch.alphaBars[tPrev];
    Vec21 y(xt.size());
    for (std::size_t i = 0; i < xt.size(); ++i)
        y[i] = std::sqrt(abPrev) * x0[i] +
               std::sqrt(1.0 - abPrev) * epsPred[i];
    return y;
}

GaussianMixture21 makeMixture21(std::vector<double> weights, Matrix21 means,
                                Matrix21 vars) {
    GaussianMixture21 mix;
    if (weights.empty() || weights.size() != means.size() ||
        means.size() != vars.size() || means[0].empty())
        return mix;
    double sum = 0.0;
    for (std::size_t k = 0; k < weights.size(); ++k) {
        if (!(weights[k] > 0.0) || means[k].size() != means[0].size() ||
            vars[k].size() != means[0].size() || !finiteVec(means[k]))
            return mix;
        for (double v : vars[k])
            if (!(v > 0.0) || !std::isfinite(v)) return mix;
        sum += weights[k];
    }
    for (double& w : weights) w /= sum;
    mix.weights = std::move(weights);
    mix.means = std::move(means);
    mix.vars = std::move(vars);
    mix.valid = true;
    return mix;
}

namespace {
std::vector<double> mixtureLogComps(const GaussianMixture21& mix,
                                    const Vec21& x) {
    std::vector<double> lc;
    if (!mix.valid || x.size() != mix.means[0].size() || !finiteVec(x))
        return lc;
    for (std::size_t k = 0; k < mix.weights.size(); ++k) {
        double s = std::log(mix.weights[k]);
        for (std::size_t j = 0; j < x.size(); ++j) {
            double diff = x[j] - mix.means[k][j];
            s += -0.5 * (std::log(2.0 * kPi * mix.vars[k][j]) +
                         diff * diff / mix.vars[k][j]);
        }
        lc.push_back(s);
    }
    return lc;
}
}  // namespace

double mixtureLogDensity21(const GaussianMixture21& mix, const Vec21& x) {
    auto lc = mixtureLogComps(mix, x);
    if (lc.empty()) return nan21();
    double mx = *std::max_element(lc.begin(), lc.end());
    double s = 0.0;
    for (double v : lc) s += std::exp(v - mx);
    return mx + std::log(s);
}

Vec21 mixtureScore21(const GaussianMixture21& mix, const Vec21& x) {
    auto lc = mixtureLogComps(mix, x);
    if (lc.empty()) return {};
    double mx = *std::max_element(lc.begin(), lc.end());
    std::vector<double> resp(lc.size());
    double s = 0.0;
    for (std::size_t k = 0; k < lc.size(); ++k) {
        resp[k] = std::exp(lc[k] - mx);
        s += resp[k];
    }
    Vec21 score(x.size(), 0.0);
    for (std::size_t k = 0; k < lc.size(); ++k) {
        resp[k] /= s;
        for (std::size_t j = 0; j < x.size(); ++j)
            score[j] += resp[k] * (mix.means[k][j] - x[j]) / mix.vars[k][j];
    }
    return score;
}

Vec21 langevinSample21(const GaussianMixture21& mix, Vec21 x, int steps,
                       double stepSize, std::uint64_t seed) {
    if (!mix.valid || x.size() != mix.means[0].size() || steps < 0 ||
        !(stepSize > 0.0) || !finiteVec(x))
        return {};
    Rng rng(seed);
    for (int i = 0; i < steps; ++i) {
        Vec21 score = mixtureScore21(mix, x);
        for (std::size_t j = 0; j < x.size(); ++j)
            x[j] += 0.5 * stepSize * score[j] +
                    std::sqrt(stepSize) * rng.gauss();
    }
    return x;
}

std::string diffusionJson21(const DiffusionSchedule21& sch) {
    return "{\"valid\":" + std::string(sch.valid ? "true" : "false") +
           ",\"steps\":" + std::to_string(sch.steps()) +
           ",\"alphaBarFirst\":" +
           (sch.valid ? num(sch.alphaBars.front()) : "null") +
           ",\"alphaBarLast\":" +
           (sch.valid ? num(sch.alphaBars.back()) : "null") + "}";
}

std::string diffusionExplain21(const DiffusionSchedule21& sch) {
    if (!sch.valid) return "Diffusion schedule: invalid.";
    return "Diffusion schedule over " + std::to_string(sch.steps()) +
           " steps; forward/reverse maths only — no epsilon/score network "
           "is pretrained here, generation needs a caller model or the "
           "exact mixture score.";
}

// ---- Affine-coupling flow ------------------------------------------------------
namespace {
// Indices transformed (B) / conditioning (A) for a layer.
void flowPartition(int dim, int layer, std::vector<int>& a,
                   std::vector<int>& b) {
    a.clear(); b.clear();
    for (int i = 0; i < dim; ++i)
        ((i % 2 == layer % 2) ? a : b).push_back(i);
}
int flowLayerParams(int dim, int layer) {
    std::vector<int> a, b;
    flowPartition(dim, layer, a, b);
    return int(2 * b.size() * (a.size() + 1));
}
int flowTotalParams(int dim, int layers) {
    int s = 0;
    for (int l = 0; l < layers; ++l) s += flowLayerParams(dim, l);
    return s;
}
// s (bounded) and t for the B block given A values, params at offset.
void flowST(const AffineFlow21& f, int /*layer*/, int offset, const Vec21& x,
            const std::vector<int>& a, const std::vector<int>& b, Vec21& s,
            Vec21& t) {
    int in = int(a.size()), out = int(b.size());
    s.assign(out, 0.0); t.assign(out, 0.0);
    int oS = offset, oSb = offset + out * in;
    int oT = oSb + out, oTb = oT + out * in;
    for (int i = 0; i < out; ++i) {
        double rs = f.params[oSb + i], rt = f.params[oTb + i];
        for (int j = 0; j < in; ++j) {
            rs += f.params[oS + i * in + j] * x[a[j]];
            rt += f.params[oT + i * in + j] * x[a[j]];
        }
        s[i] = 0.5 * std::tanh(rs);
        t[i] = rt;
    }
}
}  // namespace

AffineFlow21 makeFlow21(int dim, int layers, std::uint64_t seed) {
    AffineFlow21 f;
    if (dim < 2 || layers <= 0) return f;
    f.dim = dim; f.layers = layers;
    f.params.assign(flowTotalParams(dim, layers), 0.0);
    Rng rng(seed);
    for (double& p : f.params) p = 0.05 * rng.gauss();
    f.valid = true;
    return f;
}

FlowForward21 AffineFlow21::forward(const Vec21& x) const {
    FlowForward21 r;
    if (!valid || int(x.size()) != dim || !finiteVec(x)) return r;
    Vec21 y = x;
    double logDet = 0.0;
    int offset = 0;
    for (int l = 0; l < layers; ++l) {
        std::vector<int> a, b;
        flowPartition(dim, l, a, b);
        Vec21 s, t;
        flowST(*this, l, offset, y, a, b, s, t);
        for (std::size_t i = 0; i < b.size(); ++i) {
            y[b[i]] = y[b[i]] * std::exp(s[i]) + t[i];
            logDet += s[i];
        }
        offset += flowLayerParams(dim, l);
    }
    r.y = y; r.logDet = logDet; r.valid = true;
    return r;
}

Vec21 AffineFlow21::inverse(const Vec21& y) const {
    if (!valid || int(y.size()) != dim || !finiteVec(y)) return {};
    Vec21 x = y;
    std::vector<int> offsets(layers);
    int off = 0;
    for (int l = 0; l < layers; ++l) {
        offsets[l] = off;
        off += flowLayerParams(dim, l);
    }
    for (int l = layers - 1; l >= 0; --l) {
        std::vector<int> a, b;
        flowPartition(dim, l, a, b);
        Vec21 s, t;
        flowST(*this, l, offsets[l], x, a, b, s, t);
        for (std::size_t i = 0; i < b.size(); ++i)
            x[b[i]] = (x[b[i]] - t[i]) * std::exp(-s[i]);
    }
    return x;
}

double AffineFlow21::logDensity(const Vec21& x) const {
    auto fw = forward(x);
    if (!fw.valid) return nan21();
    double s = fw.logDet;
    for (double v : fw.y) s += -0.5 * (std::log(2.0 * kPi) + v * v);
    return s;
}

Vec21 AffineFlow21::sample(std::uint64_t seed) const {
    if (!valid) return {};
    Rng rng(seed);
    Vec21 z(dim);
    for (double& v : z) v = rng.gauss();
    return inverse(z);
}

AffineFlow21 trainFlow21(const Matrix21& data, int layers, int epochs,
                         double lr, std::uint64_t seed) {
    AffineFlow21 f;
    if (data.size() < 4 || data[0].size() < 2 || data[0].size() > 8 ||
        epochs <= 0 || !(lr > 0.0))
        return f;
    const int dim = int(data[0].size());
    for (const auto& row : data)
        if (int(row.size()) != dim || !finiteVec(row)) return f;
    f = makeFlow21(dim, layers, seed);
    if (!f.valid) return f;
    auto nll = [&](const AffineFlow21& fl) {
        double s = 0.0;
        for (const auto& row : data) s -= fl.logDensity(row);
        return s / double(data.size());
    };
    const int np = int(f.params.size());
    Vec21 adamM(np, 0.0), adamV(np, 0.0);
    const double h = 1e-5;
    for (int epoch = 1; epoch <= epochs; ++epoch) {
        f.nllHistory.push_back(nll(f));
        Vec21 grad(np, 0.0);
        for (int i = 0; i < np; ++i) {
            double orig = f.params[i];
            f.params[i] = orig + h;
            double plus = nll(f);
            f.params[i] = orig - h;
            double minus = nll(f);
            f.params[i] = orig;
            grad[i] = (plus - minus) / (2.0 * h);
        }
        const double b1 = 0.9, b2 = 0.999;
        double bc1 = 1.0 - std::pow(b1, epoch), bc2 = 1.0 - std::pow(b2, epoch);
        for (int i = 0; i < np; ++i) {
            adamM[i] = b1 * adamM[i] + (1 - b1) * grad[i];
            adamV[i] = b2 * adamV[i] + (1 - b2) * grad[i] * grad[i];
            f.params[i] -= lr * (adamM[i] / bc1) /
                           (std::sqrt(adamV[i] / bc2) + 1e-8);
        }
    }
    return f;
}

std::string flowJson21(const AffineFlow21& f) {
    return "{\"valid\":" + std::string(f.valid ? "true" : "false") +
           ",\"dim\":" + std::to_string(f.dim) +
           ",\"layers\":" + std::to_string(f.layers) +
           ",\"trainedEpochs\":" + std::to_string(f.nllHistory.size()) +
           ",\"finalNll\":" +
           (f.nllHistory.empty() ? "null" : num(f.nllHistory.back())) + "}";
}

std::string flowExplain21(const AffineFlow21& f) {
    if (!f.valid) return "Affine flow: invalid.";
    return "Affine-coupling flow dim " + std::to_string(f.dim) + ", " +
           std::to_string(f.layers) + " layers, " +
           (f.nllHistory.empty()
                ? std::string("untrained near-identity init")
                : "trained " + std::to_string(f.nllHistory.size()) +
                      " epochs on caller features") +
           "; exact log-density, small-scale preview model.";
}

// ---- Vector quantisation -------------------------------------------------------
int vqEncode21(const Matrix21& codebook, const Vec21& x) {
    if (codebook.empty() || x.empty() || !finiteVec(x)) return -1;
    int best = -1;
    double bestD = std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < codebook.size(); ++k) {
        if (codebook[k].size() != x.size()) return -1;
        double d = 0.0;
        for (std::size_t j = 0; j < x.size(); ++j)
            d += (x[j] - codebook[k][j]) * (x[j] - codebook[k][j]);
        if (d < bestD) { bestD = d; best = int(k); }
    }
    return best;
}

VqResult21 vectorQuantize21(const Matrix21& data, int k, int iters,
                            std::uint64_t seed) {
    VqResult21 r;
    if (data.empty() || data[0].empty() || k <= 0 || k > int(data.size()) ||
        iters <= 0)
        return r;
    const int dim = int(data[0].size());
    for (const auto& row : data)
        if (int(row.size()) != dim || !finiteVec(row)) return r;
    Rng rng(seed);
    // k-means++ seeding.
    Matrix21 code;
    code.push_back(data[int(rng.uni() * data.size()) % int(data.size())]);
    while (int(code.size()) < k) {
        std::vector<double> d2(data.size(), 0.0);
        double total = 0.0;
        for (std::size_t i = 0; i < data.size(); ++i) {
            double best = std::numeric_limits<double>::infinity();
            for (const auto& c : code) {
                double d = 0.0;
                for (int j = 0; j < dim; ++j)
                    d += (data[i][j] - c[j]) * (data[i][j] - c[j]);
                best = std::min(best, d);
            }
            d2[i] = best; total += best;
        }
        if (total <= 0.0) { code.push_back(data[0]); continue; }
        double pick = rng.uni() * total, acc = 0.0;
        std::size_t idx = data.size() - 1;
        for (std::size_t i = 0; i < data.size(); ++i) {
            acc += d2[i];
            if (acc >= pick) { idx = i; break; }
        }
        code.push_back(data[idx]);
    }
    std::vector<int> assign(data.size(), 0);
    for (int it = 0; it < iters; ++it) {
        bool changed = false;
        for (std::size_t i = 0; i < data.size(); ++i) {
            int a = vqEncode21(code, data[i]);
            if (a != assign[i]) changed = true;
            assign[i] = a;
        }
        Matrix21 sums(k, Vec21(dim, 0.0));
        std::vector<int> counts(k, 0);
        for (std::size_t i = 0; i < data.size(); ++i) {
            counts[assign[i]]++;
            for (int j = 0; j < dim; ++j) sums[assign[i]][j] += data[i][j];
        }
        for (int c = 0; c < k; ++c) {
            if (counts[c] > 0) {
                for (int j = 0; j < dim; ++j) code[c][j] = sums[c][j] / counts[c];
            } else {
                // Re-seed empty code at the worst-reconstructed point.
                std::size_t worst = 0;
                double worstD = -1.0;
                for (std::size_t i = 0; i < data.size(); ++i) {
                    double d = 0.0;
                    for (int j = 0; j < dim; ++j)
                        d += (data[i][j] - code[assign[i]][j]) *
                             (data[i][j] - code[assign[i]][j]);
                    if (d > worstD) { worstD = d; worst = i; }
                }
                code[c] = data[worst];
                changed = true;
            }
        }
        if (!changed) break;
    }
    r.codebook = code;
    r.assignments.resize(data.size());
    r.quantized.resize(data.size());
    r.usage.assign(k, 0);
    double dist = 0.0;
    for (std::size_t i = 0; i < data.size(); ++i) {
        int a = vqEncode21(code, data[i]);
        r.assignments[i] = a;
        r.quantized[i] = code[a];
        r.usage[a]++;
        for (int j = 0; j < dim; ++j)
            dist += (data[i][j] - code[a][j]) * (data[i][j] - code[a][j]);
    }
    r.distortion = dist / double(data.size());
    r.commitmentLoss = r.distortion;
    double ent = 0.0;
    for (int u : r.usage)
        if (u > 0) {
            double p = double(u) / double(data.size());
            ent -= p * std::log(p);
        }
    r.perplexity = std::exp(ent);
    r.valid = true;
    return r;
}

std::string vqJson21(const VqResult21& r) {
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"codes\":" + std::to_string(r.codebook.size()) +
           ",\"distortion\":" + num(r.distortion) +
           ",\"perplexity\":" + num(r.perplexity) + "}";
}

std::string vqExplain21(const VqResult21& r) {
    if (!r.valid) return "Vector quantisation: invalid.";
    return "VQ codebook with " + std::to_string(r.codebook.size()) +
           " codes, perplexity " + num(r.perplexity) +
           " (usage spread); tokenisation preview only, no encoder/decoder "
           "is trained.";
}

}  // namespace lumen::audio21
