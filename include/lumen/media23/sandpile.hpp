#pragma once
// LUMEN media23 — Abelian sandpile (chip-firing) MOCK: parallel
// toppling rounds on a square lattice with open (grains fall off the
// edge, counted as lost) or toroidal boundaries, avalanche
// size/area/duration diagnostics and a suggest-only grid size.
// A preview toy only: no granular-physics or placement claim and no
// display/projector/LED/DMX or other physical output is produced.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::media23 {

inline constexpr bool kSandpileMockOnly = true;
std::string sandpileMockDisclaimer();

enum class SandpileBoundary { Open, Toroidal };
enum class SandpileInit { Empty, CenterPile, Uniform, Random };

struct SandpileConfig {
    int width = 64;    // 4..256
    int height = 64;   // 4..256
    SandpileBoundary boundary = SandpileBoundary::Open;
    SandpileInit init = SandpileInit::CenterPile;
    std::uint64_t grains = 4096;  // centre pile / per-cell (Uniform) /
                                  // max height (Random); 0..200000
    std::uint64_t seed = 1;
};

struct SandpileAvalanche {
    std::uint64_t topplings = 0;  // total cell-topplings
    std::uint64_t area = 0;       // distinct cells that toppled
    std::uint64_t duration = 0;   // parallel rounds
    std::uint64_t lost = 0;       // grains that fell off (open only)
    bool stabilized = false;      // no unstable cell remains
};

struct SandpileStats {
    std::uint64_t totalGrains = 0;
    std::uint64_t lostGrains = 0;   // cumulative, open boundary only
    std::uint64_t addedGrains = 0;  // initial + explicit adds
    int maxHeight = 0;
    std::uint64_t unstableCells = 0;  // height >= 4
    double meanHeight = 0;
    // Share of cells with height 0,1,2,3 and >=4 (sums to 1).
    std::array<double, 5> heightShares{};
    double heightEntropy = 0;  // normalised entropy of heightShares
    std::uint64_t totalTopplings = 0;
    SandpileAvalanche lastAvalanche{};
};

struct SandpileSuggestion {
    int side = 0;           // suggested square grid side
    double confidence = 0;  // 0..1, heuristic
    std::string rationale;
};

class AbelianSandpile {
public:
    explicit AbelianSandpile(const SandpileConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const SandpileConfig& config() const { return config_; }
    [[nodiscard]] const std::vector<int>& heights() const { return cells_; }
    // -1 when invalid / out of bounds (no wrapping on access).
    [[nodiscard]] int heightAt(int x, int y) const;

    // Rebuild the configured initial pile (optionally new seed).
    void reset(std::uint64_t seed);
    void reset() { reset(config_.seed); }

    // Explicit, validated caller changes. Suggestions never call these.
    bool addGrains(int x, int y, std::uint64_t n);  // n <= 200000
    bool dropAtCenter(std::uint64_t n) {
        return addGrains(config_.width / 2, config_.height / 2, n);
    }
    bool setHeight(int x, int y, int h);  // h in [0, 200000]

    // One parallel round: every cell with height >= 4 topples once
    // (sends one grain to each von-Neumann neighbour). Returns the
    // number of cells that toppled.
    std::uint64_t toppleRound();
    // Rounds until stable or maxRounds exhausted (toroidal piles can
    // cycle forever; the cap is honoured and reported).
    SandpileAvalanche stabilize(std::uint64_t maxRounds = 1000000);

    [[nodiscard]] SandpileStats stats() const;
    [[nodiscard]] bool stable() const;

    // Suggest-only: square side expected to contain a centre pile of
    // `grains` without most grains falling off. Never auto-applied.
    [[nodiscard]] SandpileSuggestion suggestGridSize(
        std::uint64_t grains) const;

    // Virtual height preview (graphite/indigo/cyan, unstable amber),
    // nearest-neighbour scaled. Empty frame when invalid or size out
    // of [16, 1024]. No physical output.
    [[nodiscard]] ledvideo::Frame render(int width, int height) const;
    [[nodiscard]] std::uint64_t checksum() const;

private:
    void buildInitial();

    SandpileConfig config_;
    bool valid_ = false;
    std::vector<int> cells_;
    std::vector<int> delta_;
    std::vector<int> touched_;
    std::vector<std::uint64_t> toppleStamp_;
    std::uint64_t avalancheSerial_ = 0;
    std::uint64_t lost_ = 0;
    std::uint64_t added_ = 0;
    std::uint64_t totalTopplings_ = 0;
    SandpileAvalanche last_{};
};

std::string toString(SandpileBoundary b);
std::string toString(SandpileInit i);

} // namespace lumen::media23
