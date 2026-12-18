#pragma once
// LUMEN media23 — Hopfield associative-memory MOCK: bipolar neurons
// with Hebbian or Storkey learning, asynchronous (energy
// non-increasing) or synchronous (2-cycle detecting) recall,
// overlap/capacity diagnostics against the 0.138N reference and a
// suggest-only network size. A preview toy only: no neural/hardware
// or cognition claim and no display/projector/LED/DMX or other
// physical output is produced.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media23 {

inline constexpr bool kHopfieldMockOnly = true;
std::string hopfieldMockDisclaimer();

enum class HopfieldRule { Hebbian, Storkey };
enum class HopfieldUpdate { Asynchronous, Synchronous };

struct HopfieldConfig {
    int neurons = 100;  // 4..1024
    std::uint64_t seed = 1;
    HopfieldRule rule = HopfieldRule::Hebbian;
    HopfieldUpdate update = HopfieldUpdate::Asynchronous;
};

struct HopfieldRun {
    std::uint64_t sweeps = 0;
    std::uint64_t flips = 0;
    bool converged = false;     // a sweep flipped nothing
    bool cycleDetected = false; // synchronous 2-cycle
    double energy = 0;
};

struct HopfieldStats {
    std::size_t patterns = 0;
    double capacityRatio = 0;   // P / (0.138 * N)
    double energy = 0;
    double energyPerNeuron = 0;
    double magnetization = 0;   // mean state, -1..1
    double meanAbsOverlap = 0;  // over stored patterns, 0 if none
    double bestOverlap = 0;     // signed overlap of best |overlap|
    int bestPattern = -1;       // -1 when no pattern stored
    bool recalled = false;      // |bestOverlap| >= 0.9
};

struct HopfieldSuggestion {
    int neurons = 0;
    double capacityRatio = 0;  // at the suggested size
    double confidence = 0;     // 0..1, heuristic
    std::string rationale;
};

class HopfieldNetwork {
public:
    explicit HopfieldNetwork(const HopfieldConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const HopfieldConfig& config() const { return config_; }
    [[nodiscard]] const std::vector<int>& state() const { return state_; }
    [[nodiscard]] std::size_t patternCount() const {
        return patterns_.size();
    }
    // Stored pattern (empty when index out of range).
    [[nodiscard]] const std::vector<int>& pattern(std::size_t i) const;
    // Weight w(i,j); 0 when invalid/out of range. Symmetric, zero diag.
    [[nodiscard]] double weight(int i, int j) const;

    // Drop all patterns/weights; state back to all +1.
    void clear();

    // Explicit, validated caller changes. Suggestions never call these.
    // Patterns are bipolar (+1/-1) vectors of length == neurons.
    bool storePattern(const std::vector<int>& pattern);
    bool storeRandomPatterns(std::size_t count);  // count <= 4096
    bool setState(const std::vector<int>& state);
    bool setStateToPattern(std::size_t i);
    // Flip exactly round(fraction * N) distinct neurons, seeded.
    bool corruptState(double fraction, std::uint64_t seed);

    // One sweep; returns flips. Async visits neurons in a seeded
    // shuffled order (order advances each sweep); sync updates all
    // neurons from the previous state at once.
    std::uint64_t step();
    HopfieldRun run(std::uint64_t maxSweeps = 100);

    [[nodiscard]] double energy() const;  // -0.5 * s^T W s
    [[nodiscard]] double overlap(std::size_t i) const;  // -1..1, 0 if bad
    [[nodiscard]] std::vector<double> overlaps() const;
    [[nodiscard]] HopfieldStats stats() const;

    static double capacityPerNeuron();  // 0.138 reference
    static int maxPatternsFor(int neurons);

    // Suggest-only: neuron count keeping `patterns` at/below the
    // reference capacity. Never applied automatically.
    [[nodiscard]] HopfieldSuggestion suggestNeurons(
        std::size_t patterns) const;

    // Virtual state preview (near-square grid, +1 cyan / -1 indigo,
    // border tinted by recall quality). Empty frame when invalid or
    // size out of [16, 1024]. No physical output.
    [[nodiscard]] ledvideo::Frame render(int width, int height) const;
    [[nodiscard]] std::uint64_t checksum() const;

private:
    double field(int i, const std::vector<int>& s) const;

    HopfieldConfig config_;
    bool valid_ = false;
    std::vector<int> state_;
    std::vector<std::vector<int>> patterns_;
    std::vector<double> weights_;  // N x N row-major
    std::uint64_t sweepSerial_ = 0;
    static const std::vector<int> kEmpty;
};

std::string toString(HopfieldRule r);
std::string toString(HopfieldUpdate u);

} // namespace lumen::media23
