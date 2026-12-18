#pragma once
// LUMEN media22 — Kuramoto coupled-oscillator MOCK: deterministic
// RK4 integration of phase oscillators with Gaussian / Lorentzian /
// uniform / identical natural frequencies, order-parameter (r, psi)
// diagnostics, a mean-field critical-coupling estimate and a
// suggest-only coupling for a target coherence. A preview toy only:
// no oscillator, clock, audio or sync hardware is driven and no
// display/projector/LED/DMX or other physical output is produced.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media22 {

inline constexpr bool kKuramotoMockOnly = true;
std::string kuramotoMockDisclaimer();

enum class KuramotoFreqDist { Gaussian, Lorentzian, Uniform, Identical };
enum class KuramotoPhaseInit { Random, Aligned, Splayed };

struct KuramotoConfig {
    int oscillators = 128;       // 2..4096
    std::uint64_t seed = 1;
    double coupling = 1.0;       // K, [0, 20]
    double meanFrequency = 0.0;  // rad/s, finite, |.| <= 100
    double frequencySpread = 1.0; // sigma / gamma / half-width, [0, 20]
    KuramotoFreqDist distribution = KuramotoFreqDist::Gaussian;
    KuramotoPhaseInit phaseInit = KuramotoPhaseInit::Random;
};

struct KuramotoOrder {
    double r = 0;    // coherence, 0..1
    double psi = 0;  // mean phase, (-pi, pi]
};

struct KuramotoStats {
    double r = 0;
    double psi = 0;
    double circularVariance = 1;  // 1 - r
    double phaseEntropy = 0;      // normalised 16-bin histogram entropy
    double meanFrequency = 0;     // of natural frequencies
    double frequencyStdDev = 0;
    double lockedFraction = 0;    // |omega_i - mean| <= K*r share
    double meanR = 0;             // over recorded history (current if none)
    double minR = 0;
    double maxR = 0;
    double time = 0;
    std::uint64_t steps = 0;
};

struct KuramotoSuggestion {
    double coupling = 0;
    double criticalCoupling = 0; // mean-field Kc estimate
    double confidence = 0;       // 0..1, heuristic
    std::string rationale;
};

class KuramotoEnsemble {
public:
    explicit KuramotoEnsemble(const KuramotoConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const KuramotoConfig& config() const { return config_; }
    [[nodiscard]] const std::vector<double>& phases() const { return phases_; }
    [[nodiscard]] const std::vector<double>& naturalFrequencies() const {
        return frequencies_;
    }
    [[nodiscard]] const std::vector<double>& coherenceHistory() const {
        return history_;
    }
    [[nodiscard]] double time() const { return time_; }
    [[nodiscard]] std::uint64_t steps() const { return steps_; }

    // Re-draw frequencies/phases deterministically; clears time/history.
    void reset(std::uint64_t seed);
    void reset() { reset(config_.seed); }

    // Explicit, validated caller changes. Suggestions never call these.
    bool setCoupling(double coupling);
    bool setPhase(std::size_t index, double phase); // wrapped to (-pi, pi]
    bool applyPhaseKick(std::size_t index, double deltaRadians);

    // RK4 steps of size dt (0, 1]; count 1..100000. False (state
    // untouched) on invalid arguments. Records r after every step
    // (history capped at 10000 entries, oldest dropped).
    bool step(double dt, int count = 1);

    [[nodiscard]] KuramotoOrder orderParameter() const;
    [[nodiscard]] KuramotoStats stats() const;
    [[nodiscard]] std::uint64_t checksum() const; // quantised FNV-1a

    // Virtual preview: oscillators as dots on the unit circle coloured
    // by phase, amber order-parameter vector from the centre. Size is
    // clamped to 16..1024 per side. Never sent to any output.
    [[nodiscard]] ledvideo::Frame render(int width = 128, int height = 128) const;

    // Mean-field Kc = 2 / (pi * g(0)) for the configured distribution:
    // Gaussian sqrt(8/pi)*sigma, Lorentzian 2*gamma,
    // uniform 4*a/pi, identical 0.
    [[nodiscard]] double criticalCouplingApprox() const;

    // Suggest-only K for a target coherence r (0..1) via the
    // mean-field relation r ~= sqrt(1 - Kc/K). Pure advice.
    [[nodiscard]] KuramotoSuggestion suggestCouplingForCoherence(
        double targetR) const;

private:
    KuramotoConfig config_;
    bool valid_ = false;
    std::vector<double> phases_;
    std::vector<double> frequencies_;
    std::vector<double> history_;
    double time_ = 0;
    std::uint64_t steps_ = 0;
    void derivatives(const std::vector<double>& theta,
                     std::vector<double>& out) const;
};

} // namespace lumen::media22
