#pragma once
// LUMEN media23 — site-percolation MOCK: deterministic occupation
// field on a square lattice (per-cell hash threshold, so raising p
// with the same seed only adds sites), union-find cluster labelling
// with 4- or 8-connectivity, spanning-cluster detection, finite-size
// scaling width around the known pc, and a suggest-only probability.
// A preview toy only: no materials/transport claim and no
// display/projector/LED/DMX or other physical output is produced.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media23 {

inline constexpr bool kPercolationMockOnly = true;
std::string percolationMockDisclaimer();

enum class PercolationConnectivity { Four, Eight };

struct PercolationConfig {
    int width = 128;    // 4..512
    int height = 128;   // 4..512
    double probability = 0.5927;  // occupation p, [0, 1]
    std::uint64_t seed = 1;
    PercolationConnectivity connectivity =
        PercolationConnectivity::Four;
};

struct PercolationStats {
    double occupiedFraction = 0;
    std::size_t clusterCount = 0;
    std::size_t largestCluster = 0;         // sites
    double largestShareOfOccupied = 0;      // 0..1
    double largestShareOfLattice = 0;       // 0..1
    double meanClusterSize = 0;  // excluding the largest cluster
    double susceptibility = 0;   // <s^2>/<s> excluding largest, 0 if none
    double clusterEntropy = 0;   // normalised entropy of size shares
    bool spansLeftRight = false;
    bool spansTopBottom = false;
    bool percolates = false;  // either spanning direction
    double distanceFromCritical = 0;  // p - pc
    double finiteSizeWidth = 0;       // ~ L^(-1/nu), nu = 4/3
};

struct PercolationSuggestion {
    double probability = 0;
    double criticalP = 0;
    double confidence = 0;  // 0..1, heuristic
    std::string rationale;
};

class SitePercolation {
public:
    explicit SitePercolation(const PercolationConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const PercolationConfig& config() const {
        return config_;
    }
    // false / -1 when invalid or out of bounds.
    [[nodiscard]] bool occupiedAt(int x, int y) const;
    [[nodiscard]] int clusterIdAt(int x, int y) const;  // -1 empty
    [[nodiscard]] std::size_t clusterSize(int id) const;
    [[nodiscard]] const std::vector<std::size_t>& clusterSizes() const {
        return sizes_;
    }

    // Redraw the occupation field (optionally new seed / probability).
    void regenerate(std::uint64_t seed);
    void regenerate() { regenerate(config_.seed); }

    // Explicit, validated caller changes. Suggestions never call these.
    // setProbability redraws with the same seed (monotone in p).
    bool setProbability(double p);
    bool setCell(int x, int y, bool occupied);  // relabels clusters

    [[nodiscard]] PercolationStats stats() const;

    // Known square-lattice site threshold (4-connectivity) and the
    // 2D correlation-length exponent nu = 4/3.
    static double criticalP();
    static double nu();
    // Width of the finite-size transition for a square L x L lattice.
    static double finiteSizeWidth(int side);

    // Suggest-only: p a few finite-size widths above/below pc for a
    // clearly percolating / clearly fragmented preview.
    // Never applied automatically.
    [[nodiscard]] PercolationSuggestion suggestProbability(
        bool wantPercolating) const;

    // Virtual cluster preview (largest cluster cyan, others indigo
    // shades by id hash, empty graphite), nearest-neighbour scaled.
    // Empty frame when invalid or size out of [16, 1024].
    [[nodiscard]] ledvideo::Frame render(int width, int height) const;
    [[nodiscard]] std::uint64_t checksum() const;

private:
    void drawField();
    void labelClusters();

    PercolationConfig config_;
    bool valid_ = false;
    std::vector<char> occupied_;
    std::vector<int> labels_;
    std::vector<std::size_t> sizes_;
    bool spansLR_ = false, spansTB_ = false;
};

std::string toString(PercolationConnectivity c);

} // namespace lumen::media23
