#pragma once
// LUMEN media22 — 2D Ising lattice MOCK: deterministic Metropolis
// single-spin-flip sampling on a toroidal virtual grid, exact energy /
// magnetisation / domain-wall / largest-cluster diagnostics, the
// Onsager critical temperature, and a suggest-only temperature for a
// target spontaneous magnetisation. A preview/statistical toy only:
// no materials, sensor or thermometer claim and no display/projector/
// LED/DMX or other physical output is driven.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media22 {

inline constexpr bool kIsingMockOnly = true;
std::string isingMockDisclaimer();

enum class IsingInit { Random, AllUp, AllDown, Checkerboard };

struct IsingConfig {
    int width = 48;              // 4..256
    int height = 48;             // 4..256, width*height <= 65536
    std::uint64_t seed = 1;
    double temperature = 2.27;   // k_B = 1 units, (0, 10]
    double coupling = 1.0;       // J, (0, 5]
    double field = 0.0;          // external h, [-5, 5]
    IsingInit init = IsingInit::Random;
    double upFraction = 0.5;     // Random init only, [0, 1]
};

struct IsingStats {
    double energy = 0;               // total, k_B = 1 units
    double energyPerSpin = 0;
    double magnetization = 0;        // per spin, -1..1
    double absMagnetization = 0;     // 0..1
    double upFraction = 0;           // 0..1
    double domainWallFraction = 0;   // unlike bonds / all bonds, 0..1
    double largestClusterFraction = 0; // largest same-spin cluster / N
    double binaryEntropy = 0;        // normalised H(upFraction), 0..1
    std::uint64_t sweeps = 0;
    std::uint64_t attemptedFlips = 0;
    std::uint64_t acceptedFlips = 0;
    double acceptanceRate = 0;       // accepted / attempted, 0..1
};

struct IsingSuggestion {
    double temperature = 2.27;
    double criticalTemperature = 0;  // Onsager Tc for this J
    double confidence = 0;           // 0..1, heuristic
    std::string rationale;
};

class IsingLattice {
public:
    explicit IsingLattice(const IsingConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const IsingConfig& config() const { return config_; }
    [[nodiscard]] const std::vector<std::int8_t>& spins() const { return spins_; }
    [[nodiscard]] std::uint64_t sweeps() const { return sweeps_; }

    // Re-initialise spins (deterministic for a given seed/init) and
    // clear counters. Temperature/coupling/field are kept.
    void reset(std::uint64_t seed, IsingInit init);
    void reset() { reset(config_.seed, config_.init); }

    // Explicit, validated parameter changes by the caller. The
    // suggest-only helper below never calls these.
    bool setTemperature(double temperature);
    bool setField(double field);
    bool setSpin(int x, int y, int spin); // spin must be +1 or -1

    [[nodiscard]] int spinAt(int x, int y) const; // wraps; 0 if invalid
    // Exact energy change if the spin at (x, y) were flipped.
    [[nodiscard]] double deltaEnergyForFlip(int x, int y) const;
    [[nodiscard]] double energy() const;
    [[nodiscard]] double magnetization() const; // per spin, -1..1

    // One sweep = width*height Metropolis attempts at uniformly drawn
    // sites (with replacement). No-op when invalid or count <= 0.
    void sweep(int count = 1);

    [[nodiscard]] IsingStats stats() const;
    [[nodiscard]] std::uint64_t checksum() const; // FNV-1a over spins+size

    // Virtual preview frame, one pixel per spin: up = cyan,
    // down = dark indigo/graphite. Never sent to any output.
    [[nodiscard]] ledvideo::Frame render() const;

    // Onsager Tc = 2J / ln(1 + sqrt(2)) for the square lattice.
    [[nodiscard]] static double criticalTemperature(double coupling);
    // Exact spontaneous magnetisation below Tc (zero field):
    // m = [1 - sinh(2J/T)^-4]^(1/8), 0 at/above Tc.
    [[nodiscard]] static double spontaneousMagnetization(double temperature,
                                                         double coupling);

    // Suggest-only temperature whose Onsager spontaneous magnetisation
    // matches `targetAbs` (0..1). Pure advice: nothing is applied.
    [[nodiscard]] IsingSuggestion suggestTemperatureForMagnetization(
        double targetAbs) const;

private:
    IsingConfig config_;
    bool valid_ = false;
    std::vector<std::int8_t> spins_;
    std::uint64_t rngState_ = 1;
    std::uint64_t sweeps_ = 0;
    std::uint64_t attempted_ = 0;
    std::uint64_t accepted_ = 0;
    double nextUnit(); // deterministic splitmix64, [0,1)
    [[nodiscard]] std::size_t index(int x, int y) const;
};

} // namespace lumen::media22
