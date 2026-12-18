// LUMEN audio10 adaptive filtering. See adaptive.hpp.
#include "lumen/audio10/adaptive.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio10 {
namespace {
double clampd(double v, double lo, double hi) {
    return std::isfinite(v) ? std::min(hi, std::max(lo, v)) : lo;
}
double clean(double v) { return std::isfinite(v) ? v : 0.0; }
} // namespace

std::vector<float> convolveFir(std::span<const float> x,
                               std::span<const double> taps) {
    std::vector<float> y(x.size(), 0.0f);
    if (taps.empty()) return y;
    for (std::size_t i = 0; i < x.size(); ++i) {
        double acc = 0;
        std::size_t kmax = std::min(i + 1, taps.size());
        for (std::size_t k = 0; k < kmax; ++k)
            acc += taps[k] * clean(x[i - k]);
        y[i] = float(acc);
    }
    return y;
}

// Ring history: hist_[head_] is newest after push; tap k reads
// hist_[(head_ - k) mod N]. predict() uses the would-be history.
NlmsFilter::NlmsFilter(int taps, double mu, double leakage)
    : w_(std::size_t(std::min(4096, std::max(1, taps))), 0.0),
      hist_(w_.size(), 0.0),
      mu_(clampd(mu, 0.001, 1.9)), leakage_(clampd(leakage, 0.0, 0.01)) {}
void NlmsFilter::reset() {
    std::fill(w_.begin(), w_.end(), 0.0);
    std::fill(hist_.begin(), hist_.end(), 0.0);
    head_ = 0; power_ = 0.0;
}
double NlmsFilter::predict(double reference) const {
    double acc = w_[0] * clean(reference);
    std::size_t n = w_.size();
    for (std::size_t k = 1; k < n; ++k)
        acc += w_[k] * hist_[(head_ + n - (k - 1)) % n];
    return acc;
}
double NlmsFilter::process(double reference, double desired, bool adapt) {
    reference = clean(reference); desired = clean(desired);
    double y = predict(reference);
    double e = desired - y;
    // Push reference into history.
    head_ = (head_ + 1) % hist_.size();
    hist_[head_] = reference;
    power_ = 0.999 * power_ + 0.001 * reference * reference;
    if (adapt) {
        double norm = 1e-8;
        for (double v : hist_) norm += v * v;
        double step = mu_ * e / norm;
        std::size_t n = w_.size();
        for (std::size_t k = 0; k < n; ++k) {
            double xk = hist_[(head_ + n - k) % n];
            w_[k] = w_[k] * (1.0 - leakage_) + step * xk;
        }
    }
    return e;
}

RlsFilter::RlsFilter(int taps, double forgetting, double delta)
    : w_(std::size_t(std::min(256, std::max(1, taps))), 0.0),
      hist_(w_.size(), 0.0), P_(w_.size() * w_.size(), 0.0),
      lambda_(clampd(forgetting, 0.9, 1.0)),
      delta_(clampd(delta, 1e-6, 1.0)) {
    reset();
}
void RlsFilter::reset() {
    std::fill(w_.begin(), w_.end(), 0.0);
    std::fill(hist_.begin(), hist_.end(), 0.0);
    std::fill(P_.begin(), P_.end(), 0.0);
    std::size_t n = w_.size();
    for (std::size_t i = 0; i < n; ++i) P_[i * n + i] = 1.0 / delta_;
    head_ = 0;
}
double RlsFilter::process(double reference, double desired, bool adapt) {
    reference = clean(reference); desired = clean(desired);
    std::size_t n = w_.size();
    head_ = (head_ + 1) % n;
    hist_[head_] = reference;
    std::vector<double> x(n);
    for (std::size_t k = 0; k < n; ++k) x[k] = hist_[(head_ + n - k) % n];
    double y = 0;
    for (std::size_t k = 0; k < n; ++k) y += w_[k] * x[k];
    double e = desired - y;
    if (!adapt) return e;
    // k = P x / (lambda + x' P x); P = (P - k x' P) / lambda; w += k e
    std::vector<double> Px(n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) Px[i] += P_[i * n + j] * x[j];
    double denom = lambda_;
    for (std::size_t i = 0; i < n; ++i) denom += x[i] * Px[i];
    std::vector<double> gain(n);
    for (std::size_t i = 0; i < n; ++i) gain[i] = Px[i] / denom;
    std::vector<double> xP(n, 0.0);
    for (std::size_t j = 0; j < n; ++j)
        for (std::size_t i = 0; i < n; ++i) xP[j] += x[i] * P_[i * n + j];
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j)
            P_[i * n + j] = (P_[i * n + j] - gain[i] * xP[j]) / lambda_;
    for (std::size_t k = 0; k < n; ++k) w_[k] += gain[k] * e;
    return e;
}

double misalignment01(std::span<const double> w, std::span<const double> truth) {
    double num = 0, den = 0;
    std::size_t n = std::max(w.size(), truth.size());
    for (std::size_t i = 0; i < n; ++i) {
        double a = i < w.size() ? w[i] : 0.0;
        double b = i < truth.size() ? truth[i] : 0.0;
        num += (a - b) * (a - b);
        den += b * b;
    }
    if (den <= 0) return num <= 0 ? 0.0 : 1e9;
    return std::sqrt(num / den);
}

IdentifyReport identifySystem(std::span<const float> reference,
                              std::span<const float> desired, int taps,
                              double mu, std::span<const double> truth,
                              bool useRls) {
    IdentifyReport r;
    std::size_t n = std::min(reference.size(), desired.size());
    if (n == 0 || taps <= 0) return r;
    const std::size_t block = std::max<std::size_t>(64, n / 50);
    double desPower = 0;
    for (std::size_t i = 0; i < n; ++i) desPower += double(desired[i]) * desired[i];
    desPower /= double(n);
    NlmsFilter nlms(taps, mu);
    RlsFilter rls(taps);
    double blockErr = 0;
    std::size_t blockCount = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double e = useRls ? rls.process(reference[i], desired[i])
                          : nlms.process(reference[i], desired[i]);
        blockErr += e * e;
        if (++blockCount == block || i + 1 == n) {
            double mse = blockErr / double(blockCount);
            r.blockErrorDb.push_back(desPower > 1e-24
                ? 10.0 * std::log10(std::max(mse, 1e-24) / desPower) : 0.0);
            blockErr = 0; blockCount = 0;
        }
    }
    r.weights = useRls ? rls.weights() : nlms.weights();
    r.finalErrorDb = r.blockErrorDb.empty() ? 0.0 : r.blockErrorDb.back();
    // Average the last few blocks for a stable verdict.
    if (r.blockErrorDb.size() >= 3) {
        std::size_t m = r.blockErrorDb.size();
        r.finalErrorDb = (r.blockErrorDb[m - 1] + r.blockErrorDb[m - 2] +
                          r.blockErrorDb[m - 3]) / 3.0;
    }
    if (!truth.empty()) r.misalignment = misalignment01(r.weights, truth);
    r.converged = r.finalErrorDb < -20.0;
    r.valid = true;
    return r;
}

EchoReport cancelEcho(std::span<const float> farEnd,
                      std::span<const float> mic, int taps, double mu,
                      double doubleTalkThreshold) {
    EchoReport r;
    std::size_t n = std::min(farEnd.size(), mic.size());
    if (n == 0 || taps <= 0) return r;
    double thresh = clampd(doubleTalkThreshold, 0.5, 100.0);
    NlmsFilter f(taps, mu);
    r.cleaned.assign(n, 0.0f);
    std::size_t frozen = 0;
    // Sliding max of |far| over the filter span (recomputed coarsely).
    double farMax = 0;
    for (std::size_t i = 0; i < n; ++i) {
        farMax = std::max(farMax * 0.9995, double(std::abs(farEnd[i])));
        bool doubleTalk = std::abs(mic[i]) > thresh * farMax && farMax > 1e-6;
        if (doubleTalk) ++frozen;
        double e = f.process(farEnd[i], mic[i], !doubleTalk);
        r.cleaned[i] = float(e);
    }
    // ERLE over the second half (after convergence).
    double micP = 0, outP = 0;
    for (std::size_t i = n / 2; i < n; ++i) {
        micP += double(mic[i]) * mic[i];
        outP += double(r.cleaned[i]) * r.cleaned[i];
    }
    r.erleDb = (micP > 1e-24 && outP > 1e-24)
                   ? 10.0 * std::log10(micP / outP) : 0.0;
    r.frozenFraction01 = double(frozen) / double(n);
    r.echoPath = f.weights();
    r.valid = true;
    return r;
}

NoiseCancelReport cancelNoise(std::span<const float> primary,
                              std::span<const float> reference, int taps,
                              double mu) {
    NoiseCancelReport r;
    std::size_t n = std::min(primary.size(), reference.size());
    if (n == 0 || taps <= 0) return r;
    NlmsFilter f(taps, mu);
    r.cleaned.assign(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i)
        r.cleaned[i] = float(f.process(reference[i], primary[i]));
    double inP = 0, outP = 0;
    for (std::size_t i = n / 2; i < n; ++i) {
        inP += double(primary[i]) * primary[i];
        outP += double(r.cleaned[i]) * r.cleaned[i];
    }
    r.improvementDb = (inP > 1e-24 && outP > 1e-24)
                          ? 10.0 * std::log10(inP / outP) : 0.0;
    r.valid = true;
    return r;
}

std::vector<float> adaptiveLineEnhancer(std::span<const float> x, int taps,
                                        int delaySamples, double mu) {
    std::vector<float> out(x.size(), 0.0f);
    if (x.empty() || taps <= 0) return out;
    int delay = std::max(1, delaySamples);
    NlmsFilter f(taps, mu);
    for (std::size_t i = 0; i < x.size(); ++i) {
        double ref = i >= std::size_t(delay) ? clean(x[i - std::size_t(delay)]) : 0.0;
        double e = f.process(ref, clean(x[i]));
        out[i] = float(clean(x[i]) - e);  // the prediction
    }
    return out;
}

std::string identifyJson(const IdentifyReport& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
        "{\"valid\":%s,\"taps\":%zu,\"finalErrorDb\":%.2f,"
        "\"misalignment\":%.4f,\"converged\":%s,\"blocks\":%zu}",
        r.valid ? "true" : "false", r.weights.size(), r.finalErrorDb,
        r.misalignment, r.converged ? "true" : "false",
        r.blockErrorDb.size());
    return buf;
}
std::string explainIdentify(const IdentifyReport& r) {
    if (!r.valid) return "identify: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf,
        "identify: %zu taps, final error %.1f dB (%s)%s",
        r.weights.size(), r.finalErrorDb,
        r.converged ? "converged" : "not converged",
        r.misalignment >= 0 ? ", misalignment reported" : "");
    return buf;
}
std::string echoJson(const EchoReport& r) {
    char buf[256];
    std::snprintf(buf, sizeof buf,
        "{\"valid\":%s,\"erleDb\":%.2f,\"frozenFraction01\":%.3f,"
        "\"echoPathTaps\":%zu}",
        r.valid ? "true" : "false", r.erleDb, r.frozenFraction01,
        r.echoPath.size());
    return buf;
}
std::string explainEcho(const EchoReport& r) {
    if (!r.valid) return "echo: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf,
        "echo: ERLE %.1f dB, adaptation frozen %.0f%% of the time "
        "(double-talk guard)", r.erleDb, 100.0 * r.frozenFraction01);
    return buf;
}

} // namespace lumen::audio10
