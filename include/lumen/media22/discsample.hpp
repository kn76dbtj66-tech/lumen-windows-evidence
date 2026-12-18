#pragma once
// LUMEN media22 — Bridson Poisson-disc sampling MOCK: deterministic
// blue-noise point sets with a guaranteed minimum separation
// (background-grid acceleration), fixed seed points, a min-distance
// preserving relaxation pass, nearest-neighbour statistics and a
// suggest-only radius for a target point count. Distinct from the
// media11 Poisson *blending* solver. A layout/preview toy only: no
// print, CNC, LED-placement or other physical output is driven.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media22 {

inline constexpr bool kDiscSampleMockOnly = true;
std::string discSampleMockDisclaimer();

struct DiscPoint {
    double x = 0, y = 0; // inside [0, width] x [0, height]
    bool operator==(const DiscPoint&) const = default;
};

struct DiscSampleConfig {
    double width = 100.0;   // (0, 4096]
    double height = 100.0;  // (0, 4096]
    double radius = 5.0;    // min separation r, (0, min(width,height)]
    std::uint64_t seed = 1;
    int candidates = 30;    // Bridson k, 1..100
    std::size_t maxPoints = 20000; // 1..20000
};

struct DiscSampleStats {
    std::size_t count = 0;
    double density = 0;           // points per unit area
    double coverageEstimate = 0;  // n*pi*(r/2)^2 / area, capped at 1
    double minNearest = 0;        // smallest nearest-neighbour distance
    double meanNearest = 0;
    double maxNearest = 0;        // largest nearest-neighbour distance
    double uniformity = 0;        // minNearest / meanNearest, 0..1
};

struct DiscSampleSuggestion {
    double radius = 5.0;
    double expectedCount = 0;  // heuristic count at the suggested radius
    double confidence = 0;     // 0..1, heuristic
    std::string rationale;
};

struct DiscNearest {
    std::size_t index = 0;
    double distance = 0;
};

class BridsonDiscSampler {
public:
    explicit BridsonDiscSampler(const DiscSampleConfig& config);
    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] const DiscSampleConfig& config() const { return config_; }
    [[nodiscard]] const std::vector<DiscPoint>& points() const { return points_; }
    [[nodiscard]] const std::vector<DiscPoint>& fixedPoints() const {
        return fixed_;
    }

    // Fixed points are honoured by generate(): they must lie inside
    // the domain and respect the min separation among themselves.
    bool addFixedPoint(DiscPoint point);
    void clearFixedPoints();

    // (Re)generate the point set deterministically from the seed
    // (fixed points first). Returns the point count, 0 when invalid.
    std::size_t generate();
    std::size_t generate(std::uint64_t seed);

    // Exact pairwise check that every pair is >= r - epsilon apart.
    [[nodiscard]] bool validateMinDistance(double epsilon = 1e-9) const;
    [[nodiscard]] DiscSampleStats stats() const;
    [[nodiscard]] std::vector<DiscPoint> pointsInRect(double x0, double y0,
                                                      double x1, double y1) const;
    [[nodiscard]] std::optional<DiscNearest> nearestPoint(double x,
                                                          double y) const;
    [[nodiscard]] std::uint64_t checksum() const; // quantised FNV-1a

    // Deterministic repulsion relaxation: nudges points away from
    // neighbours closer than 1.5r, rejecting any move that would
    // break the min separation or leave the domain. Fixed points
    // never move. Returns accepted moves.
    std::size_t relax(int iterations = 1);

    // Virtual preview: cyan dots on dark indigo. Size clamped to
    // 16..1024 per side. Never sent to any output.
    [[nodiscard]] ledvideo::Frame render(int width = 160, int height = 160,
                                         int dotRadiusPx = 2) const;

    // Heuristic saturated count at a radius: C * area / r^2 with the
    // Bridson packing constant below (calibrated, not exact).
    [[nodiscard]] static double expectedCount(double width, double height,
                                              double radius);
    // Suggest-only radius for a target count. Pure advice: the
    // configured radius is never changed here.
    [[nodiscard]] DiscSampleSuggestion suggestRadiusForCount(
        std::size_t targetCount) const;

private:
    DiscSampleConfig config_;
    bool valid_ = false;
    std::vector<DiscPoint> points_;
    std::vector<DiscPoint> fixed_;
};

} // namespace lumen::media22
