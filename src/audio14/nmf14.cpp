// LUMEN audio14 — STFT + NMF implementation.
#include "lumen/audio14/nmf14.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <numeric>

namespace lumen::audio14 {
namespace {
constexpr double PI = 3.14159265358979323846;
int pow2Clamp(int n, int lo, int hi) {
    int p = lo;
    while (p < n && p < hi) p <<= 1;
    return p;
}
void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = 2 * PI / double(len) * (inverse ? 1 : -1);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                auto u = a[i + k];
                auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse)
        for (auto& v : a) v /= double(n);
}
double hann(std::size_t i, std::size_t n) {
    return n <= 1 ? 1.0
                  : 0.5 - 0.5 * std::cos(2 * PI * double(i) / double(n - 1));
}
std::string num(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.6g", std::isfinite(v) ? v : 0.0);
    return b;
}
}  // namespace

Spectrogram stft(std::span<const float> x, int sampleRate, int fftSize,
                 int hop) {
    Spectrogram s;
    if (x.empty() || sampleRate <= 0) return s;
    fftSize = pow2Clamp(fftSize, 128, 8192);
    hop = std::clamp(hop, 1, fftSize);
    s.sampleRate = sampleRate;
    s.fftSize = fftSize;
    s.hop = hop;
    s.numSamples = x.size();
    std::vector<std::complex<double>> buf(static_cast<std::size_t>(fftSize));
    for (std::size_t start = 0; start < x.size(); start += std::size_t(hop)) {
        std::fill(buf.begin(), buf.end(), std::complex<double>(0, 0));
        std::size_t len = std::min<std::size_t>(std::size_t(fftSize),
                                                x.size() - start);
        for (std::size_t i = 0; i < len; ++i)
            buf[i] = double(x[start + i]) * hann(i, std::size_t(fftSize));
        fft(buf, false);
        std::vector<double> mag(static_cast<std::size_t>(fftSize / 2 + 1)),
            ph(std::size_t(fftSize / 2 + 1));
        for (int k = 0; k <= fftSize / 2; ++k) {
            mag[std::size_t(k)] = std::abs(buf[std::size_t(k)]);
            ph[std::size_t(k)] = std::arg(buf[std::size_t(k)]);
        }
        s.magnitude.push_back(std::move(mag));
        s.phase.push_back(std::move(ph));
        if (start + std::size_t(hop) >= x.size() &&
            len < std::size_t(fftSize))
            break;
    }
    s.valid = !s.magnitude.empty();
    return s;
}

std::vector<float> istft(const Spectrogram& spec,
                         const std::vector<std::vector<double>>& magnitude) {
    std::vector<float> out(spec.numSamples, 0.0f);
    if (!spec.valid || magnitude.size() != spec.magnitude.size()) return out;
    const int n = spec.fftSize;
    std::vector<double> acc(spec.numSamples, 0.0), wsum(spec.numSamples, 0.0);
    std::vector<std::complex<double>> buf(static_cast<std::size_t>(n));
    for (std::size_t f = 0; f < magnitude.size(); ++f) {
        if (magnitude[f].size() != spec.bins()) return out;
        std::fill(buf.begin(), buf.end(), std::complex<double>(0, 0));
        for (int k = 0; k <= n / 2; ++k) {
            double m = std::max(magnitude[f][std::size_t(k)], 0.0);
            double ph = spec.phase[f][std::size_t(k)];
            buf[std::size_t(k)] =
                m * std::complex<double>(std::cos(ph), std::sin(ph));
            if (k > 0 && k < n / 2)
                buf[std::size_t(n - k)] = std::conj(buf[std::size_t(k)]);
        }
        fft(buf, true);
        std::size_t start = f * std::size_t(spec.hop);
        for (int i = 0; i < n && start + std::size_t(i) < spec.numSamples;
             ++i) {
            double w = hann(std::size_t(i), std::size_t(n));
            acc[start + std::size_t(i)] += w * buf[std::size_t(i)].real();
            wsum[start + std::size_t(i)] += w * w;
        }
    }
    for (std::size_t i = 0; i < out.size(); ++i)
        if (wsum[i] > 1e-9) out[i] = float(acc[i] / wsum[i]);
    return out;
}

NmfResult nmfDecompose(const std::vector<std::vector<double>>& V,
                       int components, int iterations, unsigned seed) {
    NmfResult r;
    if (V.empty() || V[0].empty() || components <= 0) return r;
    const std::size_t T = V.size(), F = V[0].size();
    for (const auto& row : V)
        if (row.size() != F) return r;
    const int K = std::clamp(components, 1, 64);
    iterations = std::clamp(iterations, 1, 10000);
    r.components = K;
    // Deterministic LCG init scaled to the mean magnitude.
    double mean = 0;
    for (const auto& row : V)
        for (double v : row) mean += std::max(v, 0.0);
    mean /= double(T * F);
    if (mean <= 0) {  // all-zero V: trivial exact factorisation
        r.W.assign(F, std::vector<double>(std::size_t(K), 0.0));
        r.H.assign(std::size_t(K), std::vector<double>(T, 0.0));
        r.relativeError = {0.0};
        r.valid = true;
        return r;
    }
    std::uint32_t rng = seed ? seed : 1u;
    auto rnd = [&]() {
        rng = rng * 1664525u + 1013904223u;
        return double(rng >> 8) / 16777216.0;  // [0,1)
    };
    double scale = std::sqrt(mean / K);
    r.W.assign(F, std::vector<double>(std::size_t(K)));
    r.H.assign(std::size_t(K), std::vector<double>(T));
    for (auto& row : r.W)
        for (double& v : row) v = scale * (0.5 + rnd());
    for (auto& row : r.H)
        for (double& v : row) v = scale * (0.5 + rnd());

    double vNorm2 = 0;
    for (const auto& row : V)
        for (double v : row) vNorm2 += std::max(v, 0.0) * std::max(v, 0.0);
    const double eps = 1e-12;
    // Working matrices: WtV [K][T], WtW [K][K], VHt [F][K], HHt [K][K].
    for (int it = 0; it < iterations; ++it) {
        // H *= (W^T V) / (W^T W H)   (V is [T][F], so W^T V^T)
        std::vector<std::vector<double>> numH(std::size_t(K),
                                              std::vector<double>(T, 0.0));
        for (std::size_t t = 0; t < T; ++t)
            for (std::size_t f = 0; f < F; ++f) {
                double v = std::max(V[t][f], 0.0);
                if (v == 0) continue;
                for (int k = 0; k < K; ++k)
                    numH[std::size_t(k)][t] += r.W[f][std::size_t(k)] * v;
            }
        std::vector<std::vector<double>> WtW(std::size_t(K),
                                             std::vector<double>(std::size_t(K), 0.0));
        for (std::size_t f = 0; f < F; ++f)
            for (int a = 0; a < K; ++a)
                for (int b = 0; b < K; ++b)
                    WtW[std::size_t(a)][std::size_t(b)] +=
                        r.W[f][std::size_t(a)] * r.W[f][std::size_t(b)];
        for (int k = 0; k < K; ++k)
            for (std::size_t t = 0; t < T; ++t) {
                double den = eps;
                for (int b = 0; b < K; ++b)
                    den += WtW[std::size_t(k)][std::size_t(b)] *
                           r.H[std::size_t(b)][t];
                r.H[std::size_t(k)][t] *= numH[std::size_t(k)][t] / den;
            }
        // W *= (V H^T) / (W H H^T)
        std::vector<std::vector<double>> numW(F, std::vector<double>(std::size_t(K), 0.0));
        for (std::size_t t = 0; t < T; ++t)
            for (std::size_t f = 0; f < F; ++f) {
                double v = std::max(V[t][f], 0.0);
                if (v == 0) continue;
                for (int k = 0; k < K; ++k)
                    numW[f][std::size_t(k)] += v * r.H[std::size_t(k)][t];
            }
        std::vector<std::vector<double>> HHt(std::size_t(K),
                                             std::vector<double>(std::size_t(K), 0.0));
        for (int a = 0; a < K; ++a)
            for (int b = 0; b < K; ++b) {
                double s = 0;
                for (std::size_t t = 0; t < T; ++t)
                    s += r.H[std::size_t(a)][t] * r.H[std::size_t(b)][t];
                HHt[std::size_t(a)][std::size_t(b)] = s;
            }
        for (std::size_t f = 0; f < F; ++f)
            for (int k = 0; k < K; ++k) {
                double den = eps;
                for (int b = 0; b < K; ++b)
                    den += r.W[f][std::size_t(b)] *
                           HHt[std::size_t(b)][std::size_t(k)];
                r.W[f][std::size_t(k)] *= numW[f][std::size_t(k)] / den;
            }
        // Normalise W columns (product WH unchanged).
        for (int k = 0; k < K; ++k) {
            double norm = 0;
            for (std::size_t f = 0; f < F; ++f)
                norm += r.W[f][std::size_t(k)] * r.W[f][std::size_t(k)];
            norm = std::sqrt(norm);
            if (norm <= 0) continue;
            for (std::size_t f = 0; f < F; ++f) r.W[f][std::size_t(k)] /= norm;
            for (std::size_t t = 0; t < T; ++t) r.H[std::size_t(k)][t] *= norm;
        }
        double err2 = 0;
        for (std::size_t t = 0; t < T; ++t)
            for (std::size_t f = 0; f < F; ++f) {
                double rec = 0;
                for (int k = 0; k < K; ++k)
                    rec += r.W[f][std::size_t(k)] * r.H[std::size_t(k)][t];
                double d = std::max(V[t][f], 0.0) - rec;
                err2 += d * d;
            }
        r.relativeError.push_back(std::sqrt(err2 / vNorm2));
        r.iterations = it + 1;
    }
    r.finalRelativeError = r.relativeError.empty() ? 0 : r.relativeError.back();
    r.valid = true;
    return r;
}

std::vector<std::vector<double>> nmfReconstruct(const NmfResult& r) {
    std::vector<std::vector<double>> out;
    if (!r.valid || r.W.empty() || r.H.empty()) return out;
    const std::size_t F = r.W.size(), T = r.H[0].size();
    out.assign(T, std::vector<double>(F, 0.0));
    for (std::size_t t = 0; t < T; ++t)
        for (std::size_t f = 0; f < F; ++f) {
            double s = 0;
            for (int k = 0; k < r.components; ++k)
                s += r.W[f][std::size_t(k)] * r.H[std::size_t(k)][t];
            out[t][f] = s;
        }
    return out;
}

std::vector<std::vector<double>> nmfComponentMagnitude(
    const std::vector<std::vector<double>>& V, const NmfResult& r,
    int component) {
    std::vector<std::vector<double>> out;
    if (!r.valid || component < 0 || component >= r.components ||
        V.empty() || V[0].size() != r.W.size() ||
        V.size() != r.H[0].size())
        return out;
    auto rec = nmfReconstruct(r);
    out.assign(V.size(), std::vector<double>(V[0].size(), 0.0));
    for (std::size_t t = 0; t < V.size(); ++t)
        for (std::size_t f = 0; f < V[0].size(); ++f) {
            double part = r.W[f][std::size_t(component)] *
                          r.H[std::size_t(component)][t];
            double mask = part / (rec[t][f] + 1e-12);
            out[t][f] = std::max(V[t][f], 0.0) * std::clamp(mask, 0.0, 1.0);
        }
    return out;
}

std::vector<float> nmfRenderComponent(const Spectrogram& spec,
                                      const NmfResult& r, int component) {
    auto mag = nmfComponentMagnitude(spec.magnitude, r, component);
    if (mag.empty()) return {};
    return istft(spec, mag);
}

std::vector<double> nmfComponentShares(const NmfResult& r) {
    std::vector<double> shares;
    if (!r.valid) return shares;
    shares.assign(std::size_t(r.components), 0.0);
    double total = 0;
    for (int k = 0; k < r.components; ++k) {
        double wSum = 0, hSum = 0;
        for (const auto& row : r.W) wSum += row[std::size_t(k)];
        for (double v : r.H[std::size_t(k)]) hSum += v;
        shares[std::size_t(k)] = wSum * hSum;
        total += shares[std::size_t(k)];
    }
    if (total > 0)
        for (double& s : shares) s /= total;
    return shares;
}

double hoyerSparsity(std::span<const double> v) {
    if (v.size() <= 1) return v.empty() ? 0.0 : 1.0;
    double l1 = 0, l2 = 0;
    for (double x : v) {
        l1 += std::abs(x);
        l2 += x * x;
    }
    l2 = std::sqrt(l2);
    if (l2 <= 0) return 0.0;
    double n = double(v.size());
    return (std::sqrt(n) - l1 / l2) / (std::sqrt(n) - 1.0);
}

std::string nmfToJson(const NmfResult& r) {
    std::string s = "{\"valid\":" + std::string(r.valid ? "true" : "false") +
        ",\"components\":" + std::to_string(r.components) +
        ",\"iterations\":" + std::to_string(r.iterations) +
        ",\"finalRelativeError\":" + num(r.finalRelativeError) +
        ",\"shares\":[";
    auto shares = nmfComponentShares(r);
    for (std::size_t i = 0; i < shares.size(); ++i) {
        if (i) s += ",";
        s += num(shares[i]);
    }
    return s + "]}";
}
std::string explainNmf(const NmfResult& r) {
    char b[384];
    std::snprintf(b, sizeof b,
        "NMF: %d component(s), %d iteration(s), relative reconstruction "
        "error %.3f. Component renders are phase-reused previews only.",
        r.components, r.iterations, r.finalRelativeError);
    return b;
}

}  // namespace lumen::audio14
