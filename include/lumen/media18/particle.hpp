#pragma once
// LUMEN media18 — sequential Monte Carlo (particle filter) MOCK tracking:
// sampling-importance-resampling over a constant-velocity state, exact
// systematic resampling, effective-sample-size / entropy diagnostics,
// roughening, and a deterministic simulated track for planning. No
// camera, sensor, PTZ or any physical output is driven; the simulated
// measurements are generated in memory and plans are suggest-only.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media18 {

inline constexpr bool kParticleMockOnly = true;
std::string particleMockDisclaimer();

struct Particle {
    double x = 0, y = 0, vx = 0, vy = 0, weight = 0;
    bool operator==(const Particle&) const = default;
};

struct ParticleConfig {
    std::size_t count = 500;
    double processNoisePos = 0.05;   // px, per predict step (sigma)
    double processNoiseVel = 0.25;   // px/step, per predict step (sigma)
    double measurementSigma = 1.5;   // px
    double resampleThresholdRatio = 0.5;  // resample when ESS < ratio*N
    double roughening = 0.02;        // jitter sigma added after resampling
    std::uint64_t seed = 0x9e3779b97f4a7c15ULL;
    [[nodiscard]] std::vector<std::string> validate() const;
};

// Weights normalised to sum 1 (empty / non-positive total -> empty).
std::vector<double> normalizedWeights(const std::vector<double>& weights);
// Effective sample size 1/sum(w^2) of normalised weights; 0 if empty.
double effectiveSampleSize(const std::vector<double>& weights);
// Shannon entropy (nats) of normalised weights; 0 if empty.
double weightEntropy(const std::vector<double>& weights);
// Systematic resampling: positions (u0+i)/N, u0 in [0,1/N). Returns N
// parent indices; a particle with weight w is copied floor/ceil(N*w).
std::vector<std::size_t> systematicResampleIndices(
    const std::vector<double>& weights, double u0);
// Multinomial resampling from a caller seed (deterministic).
std::vector<std::size_t> multinomialResampleIndices(
    const std::vector<double>& weights, std::uint64_t seed);

struct ParticleEstimate {
    double x = 0, y = 0, vx = 0, vy = 0;
    double covXX = 0, covYY = 0, covXY = 0;  // position covariance
    double ess = 0, maxWeight = 0, entropy = 0, spread = 0;  // spread=sqrt(tr)
    bool valid = false;
};

class ParticleFilter {
public:
    explicit ParticleFilter(ParticleConfig cfg = {});
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const ParticleConfig& config() const { return cfg_; }
    [[nodiscard]] const std::vector<Particle>& particles() const { return ps_; }
    [[nodiscard]] std::size_t stepCount() const { return steps_; }
    [[nodiscard]] std::size_t resampleCount() const { return resamples_; }

    // Seed particles as a Gaussian around a state. False if invalid.
    bool initGaussian(double x, double y, double vx, double vy,
                      double posSigma, double velSigma);
    // Constant-velocity prediction with process noise. dt must be > 0.
    bool predict(double dt = 1.0);
    // Gaussian position measurement update. Returns the log of the mean
    // particle likelihood (evidence estimate); nullopt if invalid.
    std::optional<double> update(double mx, double my);
    // Resample iff ESS below the configured threshold. Returns whether
    // resampling happened; weights are uniform afterwards.
    bool maybeResample();
    // Force systematic resampling (+ roughening jitter).
    bool resample();
    [[nodiscard]] ParticleEstimate estimate() const;

private:
    double uniform01();
    double gaussian();  // standard normal, Box-Muller on the seeded RNG
    ParticleConfig cfg_;
    std::vector<Particle> ps_;
    std::uint64_t rng_ = 1;
    double spare_ = 0;
    bool hasSpare_ = false, valid_ = false;
    std::size_t steps_ = 0, resamples_ = 0;
};

struct MockTrackPoint { double x = 0, y = 0; };
struct MockTrackResult {
    std::vector<MockTrackPoint> truth, measurements, estimates;
    double filterRmse = 0, rawRmse = 0, meanEss = 0;
    std::size_t resamples = 0;
    bool valid = false;
};
// Deterministic MOCK: a gently curving target, Gaussian-noised virtual
// measurements, SIR filtering. Nothing is captured or tracked for real.
MockTrackResult simulateMockTrack(std::size_t steps, double measurementSigma,
                                  std::size_t particleCount,
                                  std::uint64_t seed = 42);

struct ParticlePlan {
    std::size_t suggestedCount = 0;
    double expectedEssRatio = 0, estimatedCostPerStep = 0;  // relative units
    bool suggestOnly = true, valid = false;
    std::string note;
};
// Suggest-only sizing: more particles for noisier measurements / tighter
// accuracy targets. Never applied to any tracker automatically.
ParticlePlan suggestParticlePlan(double measurementSigma,
                                 double targetRmse);

}  // namespace lumen::media18
