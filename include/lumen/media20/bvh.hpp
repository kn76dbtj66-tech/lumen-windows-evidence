#pragma once
// LUMEN media20 — bounding-volume hierarchy MOCK for virtual scene
// queries: median-split and binned-SAH builds over AABB items,
// iterative closest-hit / any-hit ray traversal, refit for moved
// items, an exact brute-force verifier and a suggest-only leaf-size
// choice measured by node visits. Pure in-memory geometry: this is
// not a renderer and drives no GPU, display/projector/LED/DMX output.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::media20 {

inline constexpr bool kBvhMockOnly = true;
std::string bvhMockDisclaimer();

struct BvhVec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const BvhVec3&) const = default;
};
struct BvhAabb {
    BvhVec3 min{}, max{};
    bool operator==(const BvhAabb&) const = default;
};
struct BvhItem {
    std::uint32_t id = 0;
    BvhAabb box{};
};
struct BvhRay {
    BvhVec3 origin{};
    BvhVec3 direction{0, 0, 1};  // need not be unit; t is parametric
    double tMin = 0.0;
    double tMax = 1e30;
};
struct BvhHit {
    std::uint32_t id = 0;
    double t = 0;          // max(entry t, ray.tMin): origin-inside => tMin
    BvhVec3 point{};
    bool operator==(const BvhHit&) const = default;
};

bool bvhBoxValid(const BvhAabb& b);  // finite and min <= max per axis
BvhAabb bvhUnion(const BvhAabb& a, const BvhAabb& b);
double bvhSurfaceArea(const BvhAabb& b);
BvhVec3 bvhCentroid(const BvhAabb& b);
bool bvhContains(const BvhAabb& outer, const BvhAabb& inner);

// Slab test. Returns the [tEnter, tExit] interval clipped to
// [ray.tMin, ray.tMax], or nullopt on a miss / degenerate ray.
std::optional<std::pair<double, double>> bvhRayBox(const BvhRay& ray,
                                                   const BvhAabb& box);

enum class BvhSplit { Median, SahBinned };

struct BvhStats {
    std::size_t itemCount = 0;
    std::size_t nodeCount = 0;
    std::size_t leafCount = 0;
    std::size_t maxDepth = 0;
    double sahCost = 0;        // sum over nodes of SA(node)/SA(root)*items
    BvhAabb rootBounds{};
};
struct BvhBuildReport {
    bool ok = false;
    std::size_t accepted = 0;
    std::size_t rejected = 0;  // invalid boxes, never inserted
    BvhStats stats;
};

class Bvh {
public:
    // leafSize clamped to [1, 64]. Rebuilds from scratch.
    BvhBuildReport build(const std::vector<BvhItem>& items,
                         std::size_t leafSize = 4,
                         BvhSplit split = BvhSplit::SahBinned);
    bool empty() const { return nodes_.empty(); }
    BvhStats stats() const;
    // Refit after items moved: same ids in the same build order, new
    // boxes. False (tree untouched) on count/id mismatch or bad box.
    bool refit(const std::vector<BvhItem>& moved);

    std::optional<BvhHit> closestHit(const BvhRay& ray) const;
    bool anyHit(const BvhRay& ray) const;  // occlusion query
    // Node-visit count of the last closestHit/anyHit (diagnostics).
    std::size_t lastVisits() const { return lastVisits_; }

private:
    struct Node {
        BvhAabb bounds{};
        std::uint32_t left = 0;    // child node index when interior
        std::uint32_t first = 0;   // first item index when leaf
        std::uint32_t count = 0;   // >0 => leaf
        std::uint32_t parent = 0xffffffffu;
    };
    std::vector<Node> nodes_;
    std::vector<BvhItem> items_;   // reordered by build
    std::vector<std::uint32_t> buildOrderIds_;
    mutable std::size_t lastVisits_ = 0;
    std::uint32_t buildRange(std::uint32_t first, std::uint32_t count,
                             std::size_t leafSize, BvhSplit split,
                             std::uint32_t parent, std::size_t depth,
                             std::size_t& maxDepth);
};

// Exact O(n) references the BVH is verified against.
std::optional<BvhHit> bvhBruteForceClosest(const std::vector<BvhItem>& items,
                                           const BvhRay& ray);
bool bvhBruteForceAny(const std::vector<BvhItem>& items, const BvhRay& ray);

struct BvhLeafSuggestion {
    std::size_t suggestedLeafSize = 4;
    std::vector<std::size_t> leafSizesTried;
    std::vector<double> meanVisits;  // parallel to leafSizesTried
    bool suggestOnly = true;
    std::string disclaimer;
};
// Suggest-only: build with leaf sizes {1,2,4,8,16} and report which
// minimises mean node visits over the probe rays. Never auto-applied.
BvhLeafSuggestion suggestBvhLeafSize(const std::vector<BvhItem>& items,
                                     const std::vector<BvhRay>& probeRays,
                                     BvhSplit split = BvhSplit::SahBinned);

}  // namespace lumen::media20
