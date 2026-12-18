// LUMEN audio20 — deep sequence models implementation.
#include "lumen/audio20/seq20.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>

namespace lumen::audio20 {
namespace {
bool rect(const Matrix20& X, std::size_t& rows, std::size_t& cols) {
    rows = X.size();
    cols = rows ? X[0].size() : 0;
    for (auto& r : X)
        if (r.size() != cols) return false;
    return true;
}
double sigmoid(double x) {
    return x >= 0 ? 1.0 / (1.0 + std::exp(-x))
                  : std::exp(x) / (1.0 + std::exp(x));
}
std::vector<double> affine(const Matrix20& W, const std::vector<double>& x,
                           const std::vector<double>& b) {
    std::vector<double> y(W.size(), 0.0);
    for (std::size_t i = 0; i < W.size(); ++i) {
        double s = i < b.size() ? b[i] : 0.0;
        for (std::size_t j = 0; j < x.size() && j < W[i].size(); ++j)
            s += W[i][j] * x[j];
        y[i] = s;
    }
    return y;
}
std::vector<double> addVec(const std::vector<double>& a,
                           const std::vector<double>& b) {
    std::vector<double> y(std::max(a.size(), b.size()), 0.0);
    for (std::size_t i = 0; i < a.size(); ++i) y[i] += a[i];
    for (std::size_t i = 0; i < b.size(); ++i) y[i] += b[i];
    return y;
}
std::string fmt(const char* f, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
}  // namespace

Matrix20 matMul20(const Matrix20& A, const Matrix20& B) {
    std::size_t ra, ca, rb, cb;
    if (!rect(A, ra, ca) || !rect(B, rb, cb) || ca != rb || ra == 0) return {};
    Matrix20 C(ra, std::vector<double>(cb, 0.0));
    for (std::size_t i = 0; i < ra; ++i)
        for (std::size_t k = 0; k < ca; ++k) {
            double aik = A[i][k];
            if (aik == 0.0) continue;
            for (std::size_t j = 0; j < cb; ++j) C[i][j] += aik * B[k][j];
        }
    return C;
}
Matrix20 transpose20(const Matrix20& A) {
    std::size_t r, c;
    if (!rect(A, r, c) || r == 0) return {};
    Matrix20 T(c, std::vector<double>(r));
    for (std::size_t i = 0; i < r; ++i)
        for (std::size_t j = 0; j < c; ++j) T[j][i] = A[i][j];
    return T;
}
std::vector<double> softmax20(const std::vector<double>& z) {
    std::vector<double> p(z.size(), 0.0);
    if (z.empty()) return p;
    double mx = -std::numeric_limits<double>::infinity();
    for (double v : z)
        if (std::isfinite(v)) mx = std::max(mx, v);
    if (!std::isfinite(mx)) return p;
    double sum = 0.0;
    for (std::size_t i = 0; i < z.size(); ++i) {
        p[i] = std::isfinite(z[i]) ? std::exp(z[i] - mx) : 0.0;
        sum += p[i];
    }
    if (sum > 0)
        for (double& v : p) v /= sum;
    return p;
}
double gelu20(double x) {
    return 0.5 * x * (1.0 + std::erf(x / std::sqrt(2.0)));
}
Matrix20 layerNorm20(const Matrix20& X, double eps) {
    std::size_t r, c;
    if (!rect(X, r, c) || c == 0) return {};
    Matrix20 Y = X;
    for (std::size_t i = 0; i < r; ++i) {
        double mean = 0.0;
        for (double v : X[i]) mean += v;
        mean /= c;
        double var = 0.0;
        for (double v : X[i]) var += (v - mean) * (v - mean);
        var /= c;
        double inv = 1.0 / std::sqrt(var + eps);
        for (std::size_t j = 0; j < c; ++j) Y[i][j] = (X[i][j] - mean) * inv;
    }
    return Y;
}
Matrix20 positionalEncoding20(int length, int dim) {
    if (length <= 0 || dim <= 0) return {};
    Matrix20 P(length, std::vector<double>(dim, 0.0));
    for (int pos = 0; pos < length; ++pos)
        for (int i = 0; i < dim; ++i) {
            double angle = pos / std::pow(10000.0, (2.0 * (i / 2)) / dim);
            P[pos][i] = (i % 2 == 0) ? std::sin(angle) : std::cos(angle);
        }
    return P;
}
Matrix20 xavier20(int rows, int cols, std::uint32_t seed) {
    if (rows <= 0 || cols <= 0) return {};
    std::mt19937 rng(seed);
    double bound = std::sqrt(6.0 / (rows + cols));
    std::uniform_real_distribution<double> u(-bound, bound);
    Matrix20 W(rows, std::vector<double>(cols));
    for (auto& row : W)
        for (double& v : row) v = u(rng);
    return W;
}

// ---- Attention -----------------------------------------------------------
Attention20 scaledDotAttention20(const Matrix20& Q, const Matrix20& K,
                                 const Matrix20& V, bool causal) {
    Attention20 a;
    std::size_t rq, cq, rk, ck, rv, cv;
    if (!rect(Q, rq, cq) || !rect(K, rk, ck) || !rect(V, rv, cv) || rq == 0 ||
        rk == 0 || cq != ck || rk != rv || cq == 0)
        return a;
    const double scale = 1.0 / std::sqrt(double(cq));
    a.weights.assign(rq, std::vector<double>(rk, 0.0));
    for (std::size_t i = 0; i < rq; ++i) {
        std::vector<double> scores(rk,
                                   -std::numeric_limits<double>::infinity());
        for (std::size_t j = 0; j < rk; ++j) {
            if (causal && j > i) continue;
            double s = 0.0;
            for (std::size_t d = 0; d < cq; ++d) s += Q[i][d] * K[j][d];
            scores[j] = s * scale;
        }
        a.weights[i] = softmax20(scores);
    }
    a.output = matMul20(a.weights, V);
    a.valid = !a.output.empty();
    return a;
}
Attention20 MultiHeadAttention20::forward(const Matrix20& X, bool causal) const {
    Attention20 out;
    std::size_t r, c;
    if (!valid || !rect(X, r, c) || int(c) != dim || heads <= 0 ||
        dim % heads != 0)
        return out;
    const int dh = dim / heads;
    Matrix20 Q = matMul20(X, transpose20(Wq));
    Matrix20 K = matMul20(X, transpose20(Wk));
    Matrix20 V = matMul20(X, transpose20(Wv));
    Matrix20 concat(r, std::vector<double>(dim, 0.0));
    Matrix20 meanW(r, std::vector<double>(r, 0.0));
    for (int h = 0; h < heads; ++h) {
        auto slice = [&](const Matrix20& M) {
            Matrix20 S(r, std::vector<double>(dh));
            for (std::size_t i = 0; i < r; ++i)
                for (int d = 0; d < dh; ++d) S[i][d] = M[i][h * dh + d];
            return S;
        };
        auto att = scaledDotAttention20(slice(Q), slice(K), slice(V), causal);
        if (!att.valid) return out;
        for (std::size_t i = 0; i < r; ++i) {
            for (int d = 0; d < dh; ++d) concat[i][h * dh + d] = att.output[i][d];
            for (std::size_t j = 0; j < r; ++j)
                meanW[i][j] += att.weights[i][j] / heads;
        }
    }
    out.output = matMul20(concat, transpose20(Wo));
    out.weights = meanW;
    out.valid = !out.output.empty();
    return out;
}
MultiHeadAttention20 initMultiHead20(int dim, int heads, std::uint32_t seed) {
    MultiHeadAttention20 m;
    if (dim <= 0 || heads <= 0 || dim % heads != 0) return m;
    m.dim = dim;
    m.heads = heads;
    m.Wq = xavier20(dim, dim, seed);
    m.Wk = xavier20(dim, dim, seed + 101);
    m.Wv = xavier20(dim, dim, seed + 202);
    m.Wo = xavier20(dim, dim, seed + 303);
    m.valid = true;
    return m;
}

// ---- Transformer block ---------------------------------------------------
Matrix20 TransformerBlock20::forward(const Matrix20& X, bool causal) const {
    std::size_t r, c;
    if (!valid || !rect(X, r, c) || int(c) != dim) return {};
    auto att = attn.forward(layerNorm20(X), causal);
    if (!att.valid) return {};
    Matrix20 Y = X;
    for (std::size_t i = 0; i < r; ++i)
        for (std::size_t j = 0; j < c; ++j) Y[i][j] += att.output[i][j];
    Matrix20 H = layerNorm20(Y);
    for (std::size_t i = 0; i < r; ++i) {
        auto hid = affine(W1, H[i], b1);
        for (double& v : hid) v = gelu20(v);
        auto ff = affine(W2, hid, b2);
        for (std::size_t j = 0; j < c; ++j) Y[i][j] += ff[j];
    }
    return Y;
}
TransformerBlock20 initTransformerBlock20(int dim, int heads, int hidden,
                                          std::uint32_t seed) {
    TransformerBlock20 t;
    if (dim <= 0 || hidden <= 0) return t;
    t.attn = initMultiHead20(dim, heads, seed);
    if (!t.attn.valid) return t;
    t.dim = dim;
    t.hidden = hidden;
    t.W1 = xavier20(hidden, dim, seed + 404);
    t.W2 = xavier20(dim, hidden, seed + 505);
    t.b1.assign(hidden, 0.0);
    t.b2.assign(dim, 0.0);
    t.valid = true;
    return t;
}

// ---- Attention pooling ---------------------------------------------------
AttentionPool20 attentionPool20(const Matrix20& X,
                                const std::vector<double>& query) {
    AttentionPool20 a;
    std::size_t r, c;
    if (!rect(X, r, c) || r == 0 || query.size() != c || c == 0) return a;
    std::vector<double> scores(r);
    double scale = 1.0 / std::sqrt(double(c));
    for (std::size_t i = 0; i < r; ++i) {
        double s = 0.0;
        for (std::size_t j = 0; j < c; ++j) s += X[i][j] * query[j];
        scores[i] = s * scale;
    }
    a.weights = softmax20(scores);
    a.pooled.assign(c, 0.0);
    a.focusIndex = 0;
    for (std::size_t i = 0; i < r; ++i) {
        if (a.weights[i] > a.weights[a.focusIndex]) a.focusIndex = int(i);
        if (a.weights[i] > 0) a.entropy -= a.weights[i] * std::log(a.weights[i]);
        for (std::size_t j = 0; j < c; ++j) a.pooled[j] += a.weights[i] * X[i][j];
    }
    a.valid = true;
    return a;
}

// ---- GRU -----------------------------------------------------------------
std::vector<double> Gru20::step(const std::vector<double>& x,
                                const std::vector<double>& h) const {
    if (!valid || int(x.size()) != inputDim || int(h.size()) != hiddenDim)
        return {};
    auto z = addVec(affine(Wz, x, bz), affine(Uz, h, {}));
    auto r = addVec(affine(Wr, x, br), affine(Ur, h, {}));
    for (double& v : z) v = sigmoid(v);
    for (double& v : r) v = sigmoid(v);
    auto uh = affine(Un, h, {});
    for (int i = 0; i < hiddenDim; ++i) uh[i] *= r[i];
    auto n = addVec(affine(Wn, x, bn), uh);
    std::vector<double> out(hiddenDim);
    for (int i = 0; i < hiddenDim; ++i)
        out[i] = (1.0 - z[i]) * std::tanh(n[i]) + z[i] * h[i];
    return out;
}
Matrix20 Gru20::sequence(const Matrix20& X) const {
    Matrix20 H;
    if (!valid) return H;
    std::vector<double> h(hiddenDim, 0.0);
    for (auto& x : X) {
        h = step(x, h);
        if (h.empty()) return {};
        H.push_back(h);
    }
    return H;
}
Gru20 initGru20(int inputDim, int hiddenDim, std::uint32_t seed) {
    Gru20 g;
    if (inputDim <= 0 || hiddenDim <= 0) return g;
    g.inputDim = inputDim;
    g.hiddenDim = hiddenDim;
    g.Wz = xavier20(hiddenDim, inputDim, seed);
    g.Wr = xavier20(hiddenDim, inputDim, seed + 11);
    g.Wn = xavier20(hiddenDim, inputDim, seed + 22);
    g.Uz = xavier20(hiddenDim, hiddenDim, seed + 33);
    g.Ur = xavier20(hiddenDim, hiddenDim, seed + 44);
    g.Un = xavier20(hiddenDim, hiddenDim, seed + 55);
    g.bz.assign(hiddenDim, 0.0);
    g.br.assign(hiddenDim, 0.0);
    g.bn.assign(hiddenDim, 0.0);
    g.valid = true;
    return g;
}

// ---- LSTM ----------------------------------------------------------------
Lstm20::State Lstm20::step(const std::vector<double>& x, const State& s) const {
    State out;
    if (!valid || int(x.size()) != inputDim ||
        int(s.h.size()) != hiddenDim || int(s.c.size()) != hiddenDim)
        return out;
    auto gate = [&](const Matrix20& W, const Matrix20& U,
                    const std::vector<double>& b, bool tanhGate) {
        auto v = addVec(affine(W, x, b), affine(U, s.h, {}));
        for (double& e : v) e = tanhGate ? std::tanh(e) : sigmoid(e);
        return v;
    };
    auto i = gate(Wi, Ui, bi, false);
    auto f = gate(Wf, Uf, bf, false);
    auto o = gate(Wo, Uo, bo, false);
    auto g = gate(Wg, Ug, bg, true);
    out.c.assign(hiddenDim, 0.0);
    out.h.assign(hiddenDim, 0.0);
    for (int k = 0; k < hiddenDim; ++k) {
        out.c[k] = f[k] * s.c[k] + i[k] * g[k];
        out.h[k] = o[k] * std::tanh(out.c[k]);
    }
    return out;
}
Matrix20 Lstm20::sequence(const Matrix20& X) const {
    Matrix20 H;
    if (!valid) return H;
    State s{std::vector<double>(hiddenDim, 0.0),
            std::vector<double>(hiddenDim, 0.0)};
    for (auto& x : X) {
        s = step(x, s);
        if (s.h.empty()) return {};
        H.push_back(s.h);
    }
    return H;
}
Lstm20 initLstm20(int inputDim, int hiddenDim, std::uint32_t seed) {
    Lstm20 m;
    if (inputDim <= 0 || hiddenDim <= 0) return m;
    m.inputDim = inputDim;
    m.hiddenDim = hiddenDim;
    m.Wi = xavier20(hiddenDim, inputDim, seed);
    m.Wf = xavier20(hiddenDim, inputDim, seed + 11);
    m.Wo = xavier20(hiddenDim, inputDim, seed + 22);
    m.Wg = xavier20(hiddenDim, inputDim, seed + 33);
    m.Ui = xavier20(hiddenDim, hiddenDim, seed + 44);
    m.Uf = xavier20(hiddenDim, hiddenDim, seed + 55);
    m.Uo = xavier20(hiddenDim, hiddenDim, seed + 66);
    m.Ug = xavier20(hiddenDim, hiddenDim, seed + 77);
    m.bi.assign(hiddenDim, 0.0);
    m.bf.assign(hiddenDim, 1.0);  // forget-bias trick
    m.bo.assign(hiddenDim, 0.0);
    m.bg.assign(hiddenDim, 0.0);
    m.valid = true;
    return m;
}

// ---- Conv1d --------------------------------------------------------------
std::vector<std::vector<double>> Conv1d20::forward(
    const std::vector<std::vector<double>>& x, bool samePadding,
    bool relu) const {
    if (!valid || int(x.size()) != inChannels || x.empty()) return {};
    const int T = int(x[0].size());
    for (auto& ch : x)
        if (int(ch.size()) != T) return {};
    const int span = dilation * (kernel - 1) + 1;
    const int outT = samePadding ? T : T - span + 1;
    if (outT <= 0) return {};
    const int pad = samePadding ? span / 2 : 0;
    std::vector<std::vector<double>> y(outChannels,
                                       std::vector<double>(outT, 0.0));
    for (int oc = 0; oc < outChannels; ++oc)
        for (int t = 0; t < outT; ++t) {
            double s = bias[oc];
            for (int ic = 0; ic < inChannels; ++ic)
                for (int tap = 0; tap < kernel; ++tap) {
                    int src = t - pad + tap * dilation;
                    if (src >= 0 && src < T)
                        s += weights[oc][ic][tap] * x[ic][src];
                }
            y[oc][t] = relu ? std::max(s, 0.0) : s;
        }
    return y;
}
Conv1d20 initConv1d20(int inChannels, int outChannels, int kernel,
                      int dilation, std::uint32_t seed) {
    Conv1d20 c;
    if (inChannels <= 0 || outChannels <= 0 || kernel <= 0 || dilation <= 0)
        return c;
    c.inChannels = inChannels;
    c.outChannels = outChannels;
    c.kernel = kernel;
    c.dilation = dilation;
    std::mt19937 rng(seed);
    double bound = std::sqrt(6.0 / (inChannels * kernel + outChannels * kernel));
    std::uniform_real_distribution<double> u(-bound, bound);
    c.weights.assign(outChannels,
                     std::vector<std::vector<double>>(
                         inChannels, std::vector<double>(kernel)));
    for (auto& oc : c.weights)
        for (auto& ic : oc)
            for (double& v : ic) v = u(rng);
    c.bias.assign(outChannels, 0.0);
    c.valid = true;
    return c;
}
std::vector<std::vector<double>> maxPool1d20(
    const std::vector<std::vector<double>>& x, int pool, int stride) {
    if (x.empty() || pool <= 0) return {};
    if (stride <= 0) stride = pool;
    const int T = int(x[0].size());
    const int outT = T >= pool ? (T - pool) / stride + 1 : 0;
    if (outT <= 0) return {};
    std::vector<std::vector<double>> y(x.size(),
                                       std::vector<double>(outT));
    for (std::size_t ch = 0; ch < x.size(); ++ch)
        for (int t = 0; t < outT; ++t) {
            double m = -std::numeric_limits<double>::infinity();
            for (int k = 0; k < pool; ++k)
                m = std::max(m, x[ch][t * stride + k]);
            y[ch][t] = m;
        }
    return y;
}
std::vector<double> globalAveragePool20(
    const std::vector<std::vector<double>>& x) {
    std::vector<double> y;
    for (auto& ch : x) {
        if (ch.empty()) { y.push_back(0.0); continue; }
        double s = 0.0;
        for (double v : ch) s += v;
        y.push_back(s / ch.size());
    }
    return y;
}
int receptiveField20(int kernel, int dilation, int layers) {
    if (kernel <= 0 || dilation <= 0 || layers <= 0) return 0;
    // Stacked dilated layers with dilations d, 2d, 4d, ... (WaveNet style).
    long rf = 1, d = dilation;
    for (int i = 0; i < layers; ++i) {
        rf += long(kernel - 1) * d;
        d *= 2;
    }
    return int(rf);
}

// ---- Autoencoder ---------------------------------------------------------
std::vector<double> Autoencoder20::encode(const std::vector<double>& x) const {
    if (!valid || int(x.size()) != inputDim) return {};
    auto h = affine(W1, x, b1);
    for (double& v : h) v = std::tanh(v);
    return affine(W2, h, b2);
}
std::vector<double> Autoencoder20::decode(const std::vector<double>& z) const {
    if (!valid || int(z.size()) != latentDim) return {};
    auto h = affine(W3, z, b3);
    for (double& v : h) v = std::tanh(v);
    return affine(W4, h, b4);
}
std::vector<double> Autoencoder20::reconstruct(
    const std::vector<double>& x) const {
    auto z = encode(x);
    return z.empty() ? z : decode(z);
}
std::vector<double> Autoencoder20::perSampleMse(const Matrix20& X) const {
    std::vector<double> out;
    for (auto& x : X) {
        auto r = reconstruct(x);
        if (r.empty()) { out.push_back(std::numeric_limits<double>::quiet_NaN()); continue; }
        double se = 0.0;
        for (std::size_t j = 0; j < x.size(); ++j) se += (r[j] - x[j]) * (r[j] - x[j]);
        out.push_back(se / x.size());
    }
    return out;
}
double Autoencoder20::reconstructionMse(const Matrix20& X) const {
    auto per = perSampleMse(X);
    if (per.empty()) return std::numeric_limits<double>::quiet_NaN();
    double s = 0.0;
    for (double v : per) s += v;
    return s / per.size();
}

Autoencoder20 trainAutoencoder20(const Matrix20& X, int hiddenDim,
                                 int latentDim, int epochs, double lr,
                                 std::uint32_t seed) {
    Autoencoder20 a;
    std::size_t n, d;
    if (!rect(X, n, d) || n == 0 || d == 0 || hiddenDim <= 0 ||
        latentDim <= 0)
        return a;
    a.inputDim = int(d);
    a.hiddenDim = hiddenDim;
    a.latentDim = latentDim;
    a.W1 = xavier20(hiddenDim, int(d), seed);
    a.W2 = xavier20(latentDim, hiddenDim, seed + 11);
    a.W3 = xavier20(hiddenDim, latentDim, seed + 22);
    a.W4 = xavier20(int(d), hiddenDim, seed + 33);
    a.b1.assign(hiddenDim, 0.0);
    a.b2.assign(latentDim, 0.0);
    a.b3.assign(hiddenDim, 0.0);
    a.b4.assign(d, 0.0);
    a.valid = true;
    a.initialMse = a.reconstructionMse(X);

    auto zerosLike = [](const Matrix20& M) {
        Matrix20 Z = M;
        for (auto& row : Z) std::fill(row.begin(), row.end(), 0.0);
        return Z;
    };
    // Adam state per parameter tensor.
    struct AdamM { Matrix20 m, v; };
    struct AdamV { std::vector<double> m, v; };
    AdamM aW1{zerosLike(a.W1), zerosLike(a.W1)}, aW2{zerosLike(a.W2), zerosLike(a.W2)},
          aW3{zerosLike(a.W3), zerosLike(a.W3)}, aW4{zerosLike(a.W4), zerosLike(a.W4)};
    AdamV ab1{std::vector<double>(hiddenDim, 0), std::vector<double>(hiddenDim, 0)},
          ab2{std::vector<double>(latentDim, 0), std::vector<double>(latentDim, 0)},
          ab3{std::vector<double>(hiddenDim, 0), std::vector<double>(hiddenDim, 0)},
          ab4{std::vector<double>(d, 0), std::vector<double>(d, 0)};
    auto adamM = [&](Matrix20& P, const Matrix20& G, AdamM& st, int t) {
        const double b1c = 1 - std::pow(0.9, t), b2c = 1 - std::pow(0.999, t);
        for (std::size_t i = 0; i < P.size(); ++i)
            for (std::size_t j = 0; j < P[i].size(); ++j) {
                st.m[i][j] = 0.9 * st.m[i][j] + 0.1 * G[i][j];
                st.v[i][j] = 0.999 * st.v[i][j] + 0.001 * G[i][j] * G[i][j];
                P[i][j] -= lr * (st.m[i][j] / b1c) /
                           (std::sqrt(st.v[i][j] / b2c) + 1e-8);
            }
    };
    auto adamV = [&](std::vector<double>& P, const std::vector<double>& G,
                     AdamV& st, int t) {
        const double b1c = 1 - std::pow(0.9, t), b2c = 1 - std::pow(0.999, t);
        for (std::size_t i = 0; i < P.size(); ++i) {
            st.m[i] = 0.9 * st.m[i] + 0.1 * G[i];
            st.v[i] = 0.999 * st.v[i] + 0.001 * G[i] * G[i];
            P[i] -= lr * (st.m[i] / b1c) / (std::sqrt(st.v[i] / b2c) + 1e-8);
        }
    };

    const double scale = 2.0 / (double(n) * double(d));
    for (int epoch = 1; epoch <= std::max(epochs, 1); ++epoch) {
        Matrix20 gW1 = zerosLike(a.W1), gW2 = zerosLike(a.W2),
                 gW3 = zerosLike(a.W3), gW4 = zerosLike(a.W4);
        std::vector<double> gb1(hiddenDim, 0), gb2(latentDim, 0),
            gb3(hiddenDim, 0), gb4(d, 0);
        for (auto& x : X) {
            auto h1 = affine(a.W1, x, a.b1);
            for (double& v : h1) v = std::tanh(v);
            auto z = affine(a.W2, h1, a.b2);
            auto h3 = affine(a.W3, z, a.b3);
            for (double& v : h3) v = std::tanh(v);
            auto out = affine(a.W4, h3, a.b4);
            std::vector<double> dOut(d);
            for (std::size_t j = 0; j < d; ++j) {
                dOut[j] = scale * (out[j] - x[j]);
                gb4[j] += dOut[j];
                for (int k = 0; k < hiddenDim; ++k) gW4[j][k] += dOut[j] * h3[k];
            }
            std::vector<double> dH3(hiddenDim, 0.0);
            for (int k = 0; k < hiddenDim; ++k) {
                double s = 0.0;
                for (std::size_t j = 0; j < d; ++j) s += a.W4[j][k] * dOut[j];
                dH3[k] = s * (1 - h3[k] * h3[k]);
                gb3[k] += dH3[k];
                for (int l = 0; l < latentDim; ++l) gW3[k][l] += dH3[k] * z[l];
            }
            std::vector<double> dZ(latentDim, 0.0);
            for (int l = 0; l < latentDim; ++l) {
                double s = 0.0;
                for (int k = 0; k < hiddenDim; ++k) s += a.W3[k][l] * dH3[k];
                dZ[l] = s;
                gb2[l] += dZ[l];
                for (int k = 0; k < hiddenDim; ++k) gW2[l][k] += dZ[l] * h1[k];
            }
            for (int k = 0; k < hiddenDim; ++k) {
                double s = 0.0;
                for (int l = 0; l < latentDim; ++l) s += a.W2[l][k] * dZ[l];
                double dh1 = s * (1 - h1[k] * h1[k]);
                gb1[k] += dh1;
                for (std::size_t j = 0; j < d; ++j) gW1[k][j] += dh1 * x[j];
            }
        }
        adamM(a.W1, gW1, aW1, epoch);
        adamM(a.W2, gW2, aW2, epoch);
        adamM(a.W3, gW3, aW3, epoch);
        adamM(a.W4, gW4, aW4, epoch);
        adamV(a.b1, gb1, ab1, epoch);
        adamV(a.b2, gb2, ab2, epoch);
        adamV(a.b3, gb3, ab3, epoch);
        adamV(a.b4, gb4, ab4, epoch);
    }
    a.finalMse = a.reconstructionMse(X);
    return a;
}

// ---- JSON / explain ------------------------------------------------------
std::string attentionJson20(const Attention20& a) {
    double maxW = 0.0;
    for (auto& row : a.weights)
        for (double v : row) maxW = std::max(maxW, v);
    return "{\"valid\":" + std::string(a.valid ? "true" : "false") +
           ",\"queries\":" + std::to_string(a.weights.size()) +
           ",\"keys\":" +
           std::to_string(a.weights.empty() ? 0 : a.weights[0].size()) +
           ",\"maxWeight\":" + fmt("%.6g", maxW) + "}";
}
std::string attentionExplain20(const Attention20& a) {
    if (!a.valid) return "Attention: invalid shapes.";
    return "Scaled dot-product attention over " +
           std::to_string(a.weights.size()) + " positions (preview only).";
}
std::string autoencoderJson20(const Autoencoder20& a) {
    return "{\"valid\":" + std::string(a.valid ? "true" : "false") +
           ",\"inputDim\":" + std::to_string(a.inputDim) +
           ",\"latentDim\":" + std::to_string(a.latentDim) +
           ",\"initialMse\":" + fmt("%.6g", a.initialMse) +
           ",\"finalMse\":" + fmt("%.6g", a.finalMse) + "}";
}
std::string autoencoderExplain20(const Autoencoder20& a) {
    if (!a.valid) return "Autoencoder: no usable data.";
    return "Autoencoder " + std::to_string(a.inputDim) + "->" +
           std::to_string(a.latentDim) + "->" + std::to_string(a.inputDim) +
           ", reconstruction MSE " + fmt("%.4g", a.initialMse) + " -> " +
           fmt("%.4g", a.finalMse) + " (anomaly score, preview only).";
}

}  // namespace lumen::audio20
