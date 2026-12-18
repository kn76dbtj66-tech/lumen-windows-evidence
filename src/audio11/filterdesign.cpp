#include "lumen/audio11/filterdesign.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
namespace lumen::audio11 {
namespace {
constexpr double PI = 3.14159265358979323846;
using Cx = std::complex<double>;
void fft(std::vector<Cx>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit; if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = 2 * PI / double(len) * (inverse ? 1 : -1);
        Cx wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            Cx w(1, 0);
            for (std::size_t j = 0; j < len / 2; ++j) {
                Cx u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wlen;
            }
        }
    }
    if (inverse) for (auto& v : a) v /= double(n);
}
std::size_t nextPow2(std::size_t n) { std::size_t p = 1; while (p < n) p <<= 1; return p; }
double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k) {
        term *= (x / 2) * (x / 2) / (double(k) * k);
        sum += term;
        if (term < 1e-14 * sum) break;
    }
    return sum;
}
double windowAt(const FirSpec& s, int i, int taps) {
    double t = taps > 1 ? double(i) / (taps - 1) : 0.5;
    switch (s.window) {
    case FirWindow::Hamming: return 0.54 - 0.46 * std::cos(2 * PI * t);
    case FirWindow::Blackman: return 0.42 - 0.5 * std::cos(2 * PI * t) + 0.08 * std::cos(4 * PI * t);
    case FirWindow::Kaiser: {
        double r = 2 * t - 1;
        return besselI0(s.kaiserBeta * std::sqrt(std::max(0.0, 1 - r * r))) / besselI0(s.kaiserBeta);
    }
    }
    return 1.0;
}
std::vector<double> sincLowpass(double cutoffHz, int sr, FirSpec spec) {
    spec = sanitize(spec);
    double fc = std::clamp(cutoffHz, 10.0, sr / 2.0 * 0.98) / sr; // cycles/sample
    int M = spec.taps, mid = M / 2;
    std::vector<double> h(M);
    for (int i = 0; i < M; ++i) {
        int n = i - mid;
        double v = (n == 0) ? 2 * fc : std::sin(2 * PI * fc * n) / (PI * n);
        h[i] = v * windowAt(spec, i, M);
    }
    double sum = 0; for (double v : h) sum += v;
    if (std::abs(sum) > 1e-12) for (auto& v : h) v /= sum; // unity DC gain
    return h;
}
} // namespace

FirSpec sanitize(FirSpec s) {
    s.taps = std::clamp(s.taps, 15, 8191);
    if ((s.taps % 2) == 0) ++s.taps;
    if (!std::isfinite(s.kaiserBeta)) s.kaiserBeta = 8.6;
    s.kaiserBeta = std::clamp(s.kaiserBeta, 0.0, 20.0);
    return s;
}
std::vector<double> firLowpass(double cutoffHz, int sampleRate, FirSpec spec) {
    if (sampleRate <= 0 || !std::isfinite(cutoffHz)) return {};
    return sincLowpass(cutoffHz, sampleRate, spec);
}
std::vector<double> firHighpass(double cutoffHz, int sampleRate, FirSpec spec) {
    auto lp = firLowpass(cutoffHz, sampleRate, spec);
    if (lp.empty()) return {};
    for (auto& v : lp) v = -v;
    lp[lp.size() / 2] += 1.0; // spectral inversion
    return lp;
}
std::vector<double> firBandpass(double loHz, double hiHz, int sampleRate, FirSpec spec) {
    if (sampleRate <= 0 || !(loHz < hiHz)) return {};
    auto hi = sincLowpass(hiHz, sampleRate, spec);
    auto lo = sincLowpass(loHz, sampleRate, spec);
    std::vector<double> bp(hi.size());
    for (std::size_t i = 0; i < hi.size(); ++i) bp[i] = hi[i] - lo[i];
    // Normalise gain at band centre.
    double centre = std::sqrt(loHz * hiHz);
    double g = std::pow(10.0, firResponseDb(bp, centre, sampleRate) / 20.0);
    if (g > 1e-9) for (auto& v : bp) v /= g;
    return bp;
}
double firResponseDb(std::span<const double> fir, double freqHz, int sampleRate) {
    if (fir.empty() || sampleRate <= 0) return 0.0;
    double w = 2 * PI * std::clamp(freqHz, 0.0, sampleRate / 2.0) / sampleRate;
    Cx sum(0, 0);
    for (std::size_t i = 0; i < fir.size(); ++i) sum += fir[i] * std::polar(1.0, -w * double(i));
    double m = std::abs(sum);
    return m > 1e-12 ? 20 * std::log10(m) : -240.0;
}
double firGroupDelaySamples(std::span<const double> fir) {
    return fir.empty() ? 0.0 : double(fir.size() - 1) / 2.0;
}
bool firIsSymmetric(std::span<const double> fir, double tol) {
    for (std::size_t i = 0; i < fir.size() / 2; ++i)
        if (std::abs(fir[i] - fir[fir.size() - 1 - i]) > tol) return false;
    return !fir.empty();
}
std::vector<float> firConvolve(std::span<const float> x, std::span<const double> fir) {
    if (x.empty() || fir.empty()) return {};
    for (float v : x) if (!std::isfinite(v)) return {};
    std::size_t outLen = x.size() + fir.size() - 1;
    std::size_t n = nextPow2(outLen);
    std::vector<Cx> a(n), b(n);
    for (std::size_t i = 0; i < x.size(); ++i) a[i] = x[i];
    for (std::size_t i = 0; i < fir.size(); ++i) b[i] = fir[i];
    fft(a, false); fft(b, false);
    for (std::size_t i = 0; i < n; ++i) a[i] *= b[i];
    fft(a, true);
    std::vector<float> out(outLen);
    for (std::size_t i = 0; i < outLen; ++i) out[i] = float(a[i].real());
    return out;
}
std::vector<float> deconvolve(std::span<const float> y, std::span<const double> fir, double regularization) {
    if (y.empty() || fir.empty()) return {};
    double reg = std::clamp(std::isfinite(regularization) ? regularization : 1e-4, 1e-9, 1.0);
    std::size_t n = nextPow2(y.size() + fir.size());
    std::vector<Cx> a(n), b(n);
    for (std::size_t i = 0; i < y.size(); ++i) a[i] = y[i];
    for (std::size_t i = 0; i < fir.size(); ++i) b[i] = fir[i];
    fft(a, false); fft(b, false);
    double maxPow = 0;
    for (auto& v : b) maxPow = std::max(maxPow, std::norm(v));
    for (std::size_t i = 0; i < n; ++i)
        a[i] = a[i] * std::conj(b[i]) / (std::norm(b[i]) + reg * maxPow);
    fft(a, true);
    std::size_t outLen = y.size() >= fir.size() ? y.size() - fir.size() + 1 : y.size();
    std::vector<float> out(outLen);
    for (std::size_t i = 0; i < outLen; ++i) out[i] = float(std::clamp(a[i].real(), -8.0, 8.0));
    return out;
}
std::vector<double> designEqFir(std::span<const std::pair<double,double>> points, int sampleRate, FirSpec spec) {
    if (points.empty() || sampleRate <= 0) return {};
    spec = sanitize(spec);
    std::vector<std::pair<double,double>> pts(points.begin(), points.end());
    std::sort(pts.begin(), pts.end());
    auto gainDbAt = [&](double f) {
        f = std::max(f, 1.0);
        if (f <= pts.front().first) return pts.front().second;
        if (f >= pts.back().first) return pts.back().second;
        for (std::size_t i = 1; i < pts.size(); ++i) {
            if (f <= pts[i].first) {
                double t = (std::log(f) - std::log(pts[i-1].first)) /
                           (std::log(pts[i].first) - std::log(pts[i-1].first));
                return pts[i-1].second + t * (pts[i].second - pts[i-1].second);
            }
        }
        return pts.back().second;
    };
    // Frequency sampling on a large FFT grid, then windowed truncation.
    std::size_t N = nextPow2(std::size_t(spec.taps) * 8);
    std::vector<Cx> H(N);
    for (std::size_t k = 0; k < N; ++k) {
        double f = k <= N / 2 ? double(k) * sampleRate / double(N)
                              : double(N - k) * sampleRate / double(N);
        double g = std::pow(10.0, std::clamp(gainDbAt(std::max(f, 1.0)), -30.0, 30.0) / 20.0);
        H[k] = Cx(g, 0); // zero phase; delay added by centring below
    }
    fft(H, true);
    std::vector<double> h(std::size_t(spec.taps));
    int mid = spec.taps / 2;
    for (int i = 0; i < spec.taps; ++i) {
        long idx = long(i - mid);
        std::size_t src = idx >= 0 ? std::size_t(idx) : N - std::size_t(-idx);
        h[std::size_t(i)] = H[src].real() * windowAt(spec, i, spec.taps);
    }
    return h;
}
std::vector<double> minimumPhase(std::span<const double> fir) {
    if (fir.empty()) return {};
    std::size_t N = nextPow2(fir.size() * 4);
    std::vector<Cx> H(N);
    for (std::size_t i = 0; i < fir.size(); ++i) H[i] = fir[i];
    fft(H, false);
    std::vector<Cx> logMag(N);
    for (std::size_t i = 0; i < N; ++i) logMag[i] = Cx(std::log(std::max(1e-12, std::abs(H[i]))), 0);
    fft(logMag, true); // real cepstrum
    std::vector<Cx> cep(N, Cx(0, 0));
    cep[0] = logMag[0];
    for (std::size_t i = 1; i < N / 2; ++i) cep[i] = 2.0 * logMag[i];
    cep[N / 2] = logMag[N / 2];
    fft(cep, false);
    for (std::size_t i = 0; i < N; ++i) cep[i] = std::exp(cep[i]);
    fft(cep, true);
    std::vector<double> out(fir.size());
    for (std::size_t i = 0; i < fir.size(); ++i) out[i] = cep[i].real();
    return out;
}
double firEnergyFractionBefore(std::span<const double> fir, std::size_t sample) {
    double tot = 0, part = 0;
    for (std::size_t i = 0; i < fir.size(); ++i) {
        tot += fir[i] * fir[i];
        if (i < sample) part += fir[i] * fir[i];
    }
    return tot > 0 ? part / tot : 0.0;
}
std::string explainFir(std::span<const double> fir, int sampleRate) {
    if (fir.empty()) return "No FIR.";
    char buf[224];
    std::snprintf(buf, sizeof buf,
        "FIR %zu taps, %s, group delay %.1f samples (%.2f ms), DC %.1f dB, Nyquist %.1f dB.",
        fir.size(), firIsSymmetric(fir, 1e-6) ? "linear-phase symmetric" : "asymmetric/min-phase",
        firGroupDelaySamples(fir),
        sampleRate ? 1000.0 * firGroupDelaySamples(fir) / sampleRate : 0.0,
        firResponseDb(fir, 0, sampleRate), firResponseDb(fir, sampleRate / 2.0, sampleRate));
    return buf;
}
} // namespace lumen::audio11
