#pragma once
// Deterministic 2D spatial index: the "what is near / inside / closest"
// substrate under Stage Designer picking, fixture layout queries, follow
// targets and AI placement proposals. Uniform hashed grid over caller
// chosen cell size; every query result has a total order (distance, then
// id) so equal layouts answer identically on every platform. Pure logic,
// no I/O, no wall clock, no physical output (demo mode only).
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core7 {

struct SpatialPoint {
    std::int64_t id = 0;
    double x = 0.0;
    double y = 0.0;
    bool operator==(const SpatialPoint&) const = default;
};

struct SpatialHit {
    std::int64_t id = 0;
    double x = 0.0;
    double y = 0.0;
    double distance = 0.0; // Euclidean, from the query centre
    bool operator==(const SpatialHit&) const = default;
};

struct SpatialRect {
    double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
    [[nodiscard]] bool contains(double x, double y) const {
        return x >= minX && x <= maxX && y >= minY && y <= maxY; // inclusive
    }
    bool operator==(const SpatialRect&) const = default;
};

struct SpatialStats {
    std::size_t points = 0;
    std::size_t cells = 0;             // occupied grid cells
    std::size_t maxCellOccupancy = 0;  // densest cell (tuning signal)
    double cellSize = 0.0;
};

class SpatialIndex {
public:
    // cellSize must be finite and > 0; pick roughly the typical query
    // radius / fixture spacing. Throws std::invalid_argument otherwise.
    explicit SpatialIndex(double cellSize = 1.0);

    // Mutation. Non-finite coordinates and duplicate insert throw (never
    // silently clamped or overwritten); upsert reports whether it replaced.
    void insert(std::int64_t id, double x, double y);
    bool upsert(std::int64_t id, double x, double y);
    void move(std::int64_t id, double x, double y); // unknown id throws
    bool remove(std::int64_t id);
    void clear();

    [[nodiscard]] bool empty() const { return points_.empty(); }
    [[nodiscard]] std::size_t size() const { return points_.size(); }
    [[nodiscard]] double cellSize() const { return cellSize_; }
    [[nodiscard]] bool contains(std::int64_t id) const;
    [[nodiscard]] std::optional<SpatialPoint> get(std::int64_t id) const;
    [[nodiscard]] std::vector<SpatialPoint> points() const; // sorted by id
    [[nodiscard]] std::optional<SpatialRect> bounds() const; // nullopt if empty
    [[nodiscard]] SpatialStats stats() const;

    // Queries (pure dry runs). Inverted rects, negative radius and
    // non-finite inputs throw. Rect/radius boundaries are inclusive.
    [[nodiscard]] std::vector<SpatialPoint> queryRect(const SpatialRect& rect) const;
    [[nodiscard]] std::vector<SpatialHit> queryRadius(double cx, double cy,
                                                      double radius) const;
    [[nodiscard]] std::size_t countInRect(const SpatialRect& rect) const {
        return queryRect(rect).size();
    }
    [[nodiscard]] std::size_t countInRadius(double cx, double cy, double radius) const {
        return queryRadius(cx, cy, radius).size();
    }
    // Nearest by (distance, id); excludeId skips one point (e.g. self when
    // asking for a fixture's nearest neighbour). nullopt when nothing
    // (else) exists. nearestWithin additionally caps the distance.
    [[nodiscard]] std::optional<SpatialHit> nearest(
        double cx, double cy, std::optional<std::int64_t> excludeId = std::nullopt) const;
    [[nodiscard]] std::optional<SpatialHit> nearestWithin(
        double cx, double cy, double maxDistance,
        std::optional<std::int64_t> excludeId = std::nullopt) const;
    [[nodiscard]] std::vector<SpatialHit> kNearest(
        double cx, double cy, std::size_t k,
        std::optional<std::int64_t> excludeId = std::nullopt) const;
    // Human/AI explanation of a nearest answer ("why this fixture").
    [[nodiscard]] std::string explainNearest(
        double cx, double cy, std::optional<std::int64_t> excludeId = std::nullopt) const;

    bool operator==(const SpatialIndex& o) const {
        return cellSize_ == o.cellSize_ && points() == o.points();
    }

    // Strict JSON: {"format":"lumen-core7-spatial/1","cellSize":n,
    // "points":[[id,x,y],...]} sorted by id; ids limited to exactly
    // representable +/-2^53. fromJson is atomic: on error returns false,
    // sets *error, *this unchanged.
    [[nodiscard]] lumen::core::json::Value toJson() const;
    bool fromJson(const lumen::core::json::Value& v, std::string* error = nullptr);

private:
    struct Cell {
        std::int64_t cx = 0, cy = 0;
        bool operator==(const Cell&) const = default;
    };
    struct CellHash {
        std::size_t operator()(const Cell& c) const noexcept {
            // splitmix64-style mix; deterministic across runs/platforms.
            auto mix = [](std::uint64_t z) {
                z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
                z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
                return z ^ (z >> 31);
            };
            return static_cast<std::size_t>(mix(static_cast<std::uint64_t>(c.cx) +
                                                0x9e3779b97f4a7c15ULL *
                                                    mix(static_cast<std::uint64_t>(c.cy))));
        }
    };
    [[nodiscard]] Cell cellOf(double x, double y) const;
    void addToCell(const SpatialPoint& p);
    void removeFromCell(const SpatialPoint& p);
    // Candidate ids whose cells intersect rect; falls back to all ids when
    // the rect spans vastly more cells than there are points (a huge
    // query must not iterate empty space).
    [[nodiscard]] std::vector<std::int64_t> candidates(const SpatialRect& rect) const;

    double cellSize_;
    std::unordered_map<std::int64_t, SpatialPoint> points_;
    std::unordered_map<Cell, std::vector<std::int64_t>, CellHash> cells_;
};

} // namespace lumen::core7
