// LUMEN media22 — Kuramoto ensemble MOCK implementation. See kuramoto.hpp.
#include "lumen/media22/kuramoto.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media22 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite(double v) { return std::isfinite(v); }
std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
double wrapPi(double a) {
    while (a > kPi) a -= 2 * kPi;
    while (a <= -kPi) a += 2 * kPi;
    return a;
}
} // namespace

std::string kuramotoMockDisclaimer() {
    return "Kuramoto ensemble mock only: virtual preview, no oscillator "
           "or sync hardware and no physical output.";
}

KuramotoEnsemble::KuramotoEnsemble(const KuramotoConfig& config)
    : config_(config) {
    valid_ = config_.oscillators >= 2 && config_.oscillators <= 4096 &&
             finite(config_.coupling) && config_.coupling >= 0 &&
             config_.coupling <= 20 && finite(config_.meanFrequency) &&
             std::abs(config_.meanFrequency) <= 100 &&
             finite(config_.frequencySpread) &&
             config_.frequencySpread >= 0 && config_.frequencySpread <= 20;
    if (valid_) reset(config_.seed);
}

void KuramotoEnsemble::reset(std::uint64_t seed) {
    if (!valid_) return;
    config_.seed = seed;
    std::uint64_t state = seed ? seed : 0x2545f4914f6cdd1dULL;
    auto unit = [&state]() {
        return double(splitmix64(state) >> 11) * (1.0 / 9007199254740992.0);
    };
    const std::size_t n = std::size_t(config_.oscillators);
    frequencies_.assign(n, config_.meanFrequency);
    for (std::size_t i = 0; i < n; ++i) {
        double offset = 0;
        switch (config_.distribution) {
            case KuramotoFreqDist::Identical: offset = 0; break;
            case KuramotoFreqDist::Uniform:
                offset = (2 * unit() - 1) * config_.frequencySpread;
                break;
            case KuramotoFreqDist::Lorentzian: {
                // Inverse CDF; clamp away from the poles.
                const double u = std::clamp(unit(), 1e-6, 1 - 1e-6);
                offset = config_.frequencySpread * std::tan(kPi * (u - 0.5));
                break;
            }
            case KuramotoFreqDist::Gaussian: {
                const double u1 = std::max(unit(), 1e-12);
                const double u2 = unit();
                offset = config_.frequencySpread *
                         std::sqrt(-2 * std::log(u1)) * std::cos(2 * kPi * u2);
                break;
            }
        }
        frequencies_[i] = config_.meanFrequency + offset;
    }
    phases_.assign(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        switch (config_.phaseInit) {
            case KuramotoPhaseInit::Aligned: phases_[i] = 0; break;
            case KuramotoPhaseInit::Splayed:
                phases_[i] = wrapPi(2 * kPi * double(i) / double(n));
                break;
            case KuramotoPhaseInit::Random:
                phases_[i] = wrapPi(2 * kPi * unit());
                break;
        }
    }
    history_.clear();
    time_ = 0;
    steps_ = 0;
}

bool KuramotoEnsemble::setCoupling(double coupling) {
    if (!valid_ || !finite(coupling) || coupling < 0 || coupling > 20)
        return false;
    config_.coupling = coupling;
    return true;
}

bool KuramotoEnsemble::setPhase(std::size_t index, double phase) {
    if (!valid_ || index >= phases_.size() || !finite(phase)) return false;
    phases_[index] = wrapPi(phase);
    return true;
}

bool KuramotoEnsemble::applyPhaseKick(std::size_t index, double delta) {
    if (!valid_ || index >= phases_.size() || !finite(delta)) return false;
    phases_[index] = wrapPi(phases_[index] + delta);
    return true;
}

void KuramotoEnsemble::derivatives(const std::vector<double>& theta,
                                   std::vector<double>& out) const {
    // Mean-field form: dtheta_i = omega_i + K*r*sin(psi - theta_i),
    // exactly equivalent to the pairwise sum, O(n) instead of O(n^2).
    double sumCos = 0, sumSin = 0;
    for (double t : theta) {
        sumCos += std::cos(t);
        sumSin += std::sin(t);
    }
    const double n = double(theta.size());
    const double r = std::hypot(sumCos, sumSin) / n;
    const double psi = std::atan2(sumSin, sumCos);
    out.resize(theta.size());
    for (std::size_t i = 0; i < theta.size(); ++i)
        out[i] = frequencies_[i] +
                 config_.coupling * r * std::sin(psi - theta[i]);
}

bool KuramotoEnsemble::step(double dt, int count) {
    if (!valid_ || !finite(dt) || dt <= 0 || dt > 1 || count < 1 ||
        count > 100000)
        return false;
    const std::size_t n = phases_.size();
    std::vector<double> k1, k2, k3, k4, tmp(n);
    for (int s = 0; s < count; ++s) {
        derivatives(phases_, k1);
        for (std::size_t i = 0; i < n; ++i) tmp[i] = phases_[i] + 0.5 * dt * k1[i];
        derivatives(tmp, k2);
        for (std::size_t i = 0; i < n; ++i) tmp[i] = phases_[i] + 0.5 * dt * k2[i];
        derivatives(tmp, k3);
        for (std::size_t i = 0; i < n; ++i) tmp[i] = phases_[i] + dt * k3[i];
        derivatives(tmp, k4);
        for (std::size_t i = 0; i < n; ++i)
            phases_[i] = wrapPi(phases_[i] + dt / 6 *
                                (k1[i] + 2 * k2[i] + 2 * k3[i] + k4[i]));
        time_ += dt;
        ++steps_;
        history_.push_back(orderParameter().r);
        if (history_.size() > 10000)
            history_.erase(history_.begin(),
                           history_.begin() +
                               std::ptrdiff_t(history_.size() - 10000));
    }
    return true;
}

KuramotoOrder KuramotoEnsemble::orderParameter() const {
    KuramotoOrder out;
    if (!valid_ || phases_.empty()) return out;
    double sumCos = 0, sumSin = 0;
    for (double t : phases_) {
        sumCos += std::cos(t);
        sumSin += std::sin(t);
    }
    out.r = std::clamp(std::hypot(sumCos, sumSin) / double(phases_.size()),
                       0.0, 1.0);
    out.psi = std::atan2(sumSin, sumCos);
    return out;
}

KuramotoStats KuramotoEnsemble::stats() const {
    KuramotoStats out;
    if (!valid_) return out;
    const auto order = orderParameter();
    out.r = order.r;
    out.psi = order.psi;
    out.circularVariance = 1 - order.r;
    constexpr int kBins = 16;
    std::vector<std::size_t> bins(kBins, 0);
    for (double t : phases_) {
        const double u = (t + kPi) / (2 * kPi); // 0..1
        bins[std::min(kBins - 1, int(u * kBins))]++;
    }
    double entropy = 0;
    for (std::size_t c : bins) {
        if (!c) continue;
        const double p = double(c) / double(phases_.size());
        entropy -= p * std::log2(p);
    }
    out.phaseEntropy = entropy / std::log2(double(kBins));
    double mean = 0;
    for (double f : frequencies_) mean += f;
    mean /= double(frequencies_.size());
    double var = 0;
    for (double f : frequencies_) var += (f - mean) * (f - mean);
    out.meanFrequency = mean;
    out.frequencyStdDev = std::sqrt(var / double(frequencies_.size()));
    std::size_t locked = 0;
    for (double f : frequencies_)
        locked += std::abs(f - mean) <= config_.coupling * order.r;
    out.lockedFraction = double(locked) / double(frequencies_.size());
    if (history_.empty()) {
        out.meanR = out.minR = out.maxR = order.r;
    } else {
        double sum = 0;
        out.minR = 1;
        out.maxR = 0;
        for (double r : history_) {
            sum += r;
            out.minR = std::min(out.minR, r);
            out.maxR = std::max(out.maxR, r);
        }
        out.meanR = sum / double(history_.size());
    }
    out.time = time_;
    out.steps = steps_;
    return out;
}

std::uint64_t KuramotoEnsemble::checksum() const {
    std::uint64_t hash = 1469598103934665603ULL;
    auto mix = [&hash](std::uint64_t v) {
        hash ^= v;
        hash *= 1099511628211ULL;
    };
    mix(phases_.size());
    for (double t : phases_)
        mix(std::uint64_t(std::llround((t + kPi) * 1e6)));
    return hash;
}

ledvideo::Frame KuramotoEnsemble::render(int width, int height) const {
    if (!valid_) return {};
    width = std::clamp(width, 16, 1024);
    height = std::clamp(height, 16, 1024);
    ledvideo::Frame frame(width, height, {17, 19, 24, 255});
    const double cx = (width - 1) / 2.0, cy = (height - 1) / 2.0;
    const double radius = std::min(cx, cy) - 2;
    for (double t : phases_) {
        const int x = int(std::lround(cx + radius * std::cos(t)));
        const int y = int(std::lround(cy - radius * std::sin(t)));
        auto channel = [](double v) {
            return std::uint8_t(std::clamp(127.5 + 127.5 * v, 0.0, 255.0));
        };
        frame.set(x, y,
                  {channel(std::cos(t)), channel(std::cos(t - 2 * kPi / 3)),
                   channel(std::cos(t + 2 * kPi / 3)), 255});
    }
    const auto order = orderParameter();
    const int steps = int(radius * order.r);
    for (int i = 0; i <= steps; ++i) {
        const double f = steps ? double(i) / steps : 0;
        frame.set(int(std::lround(cx + f * radius * order.r *
                                  std::cos(order.psi))),
                  int(std::lround(cy - f * radius * order.r *
                                  std::sin(order.psi))),
                  {245, 158, 11, 255}); // amber
    }
    frame.sourceId = "media22-kuramoto-mock";
    return frame;
}

double KuramotoEnsemble::criticalCouplingApprox() const {
    if (!valid_) return 0;
    const double s = config_.frequencySpread;
    switch (config_.distribution) {
        case KuramotoFreqDist::Identical: return 0;
        case KuramotoFreqDist::Gaussian: return std::sqrt(8 / kPi) * s;
        case KuramotoFreqDist::Lorentzian: return 2 * s;
        case KuramotoFreqDist::Uniform: return 4 * s / kPi;
    }
    return 0;
}

KuramotoSuggestion KuramotoEnsemble::suggestCouplingForCoherence(
    double targetR) const {
    KuramotoSuggestion out;
    out.coupling = config_.coupling;
    out.criticalCoupling = criticalCouplingApprox();
    if (!valid_ || !finite(targetR) || targetR < 0 || targetR > 1) {
        out.rationale = "invalid target; keeping current coupling";
        return out;
    }
    if (targetR <= 0.001) {
        out.coupling = 0;
        out.confidence = 0.8;
        out.rationale = "zero coupling leaves phases incoherent";
        return out;
    }
    if (out.criticalCoupling <= 0) {
        // Identical frequencies: any K > 0 eventually synchronises.
        out.coupling = 0.1 + targetR;
        out.confidence = 0.55;
        out.rationale =
            "identical frequencies synchronise for any K > 0; small K "
            "only sets the convergence rate";
        return out;
    }
    const double capped = std::min(targetR, 0.99);
    out.coupling = std::min(20.0, out.criticalCoupling /
                                       (1 - capped * capped));
    const double sizeFactor =
        std::min(1.0, double(config_.oscillators) / 512.0);
    const double distFactor =
        config_.distribution == KuramotoFreqDist::Lorentzian ? 0.9 : 0.7;
    out.confidence = distFactor * (0.5 + 0.5 * sizeFactor);
    if (targetR > 0.99) out.confidence *= 0.5;
    out.rationale =
        "mean-field r ~= sqrt(1 - Kc/K) inverted; finite ensembles "
        "fluctuate around it";
    return out;
}

} // namespace lumen::media22
