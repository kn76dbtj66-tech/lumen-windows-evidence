#include "lumen/media20/bvh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace lumen::media20 {
namespace {
double axisOf(BvhVec3 v, int axis) {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}
bool finite3(BvhVec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
BvhHit makeHit(const BvhRay& ray, std::uint32_t id, double t) {
    return BvhHit{id, t,
                  {ray.origin.x + ray.direction.x * t,
                   ray.origin.y + ray.direction.y * t,
                   ray.origin.z + ray.direction.z * t}};
}
}  // namespace

std::string bvhMockDisclaimer() {
    return "BVH mock only: virtual in-memory ray queries, not a renderer "
           "and no physical output; suggested leaf size is never "
           "auto-applied";
}
bool bvhBoxValid(const BvhAabb& b) {
    return finite3(b.min) && finite3(b.max) && b.min.x <= b.max.x &&
           b.min.y <= b.max.y && b.min.z <= b.max.z;
}
BvhAabb bvhUnion(const BvhAabb& a, const BvhAabb& b) {
    return {{std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y),
             std::min(a.min.z, b.min.z)},
            {std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y),
             std::max(a.max.z, b.max.z)}};
}
double bvhSurfaceArea(const BvhAabb& b) {
    if (!bvhBoxValid(b)) return 0.0;
    const double dx = b.max.x - b.min.x, dy = b.max.y - b.min.y,
                 dz = b.max.z - b.min.z;
    return 2.0 * (dx * dy + dy * dz + dz * dx);
}
BvhVec3 bvhCentroid(const BvhAabb& b) {
    return {(b.min.x + b.max.x) * 0.5, (b.min.y + b.max.y) * 0.5,
            (b.min.z + b.max.z) * 0.5};
}
bool bvhContains(const BvhAabb& outer, const BvhAabb& inner) {
    return inner.min.x >= outer.min.x && inner.min.y >= outer.min.y &&
           inner.min.z >= outer.min.z && inner.max.x <= outer.max.x &&
           inner.max.y <= outer.max.y && inner.max.z <= outer.max.z;
}
std::optional<std::pair<double, double>> bvhRayBox(const BvhRay& ray,
                                                   const BvhAabb& box) {
    if (!bvhBoxValid(box) || !finite3(ray.origin) ||
        !finite3(ray.direction) || !(ray.tMax >= ray.tMin))
        return std::nullopt;
    double tEnter = ray.tMin, tExit = ray.tMax;
    for (int axis = 0; axis < 3; ++axis) {
        const double o = axisOf(ray.origin, axis);
        const double d = axisOf(ray.direction, axis);
        const double lo = axisOf(box.min, axis);
        const double hi = axisOf(box.max, axis);
        if (std::abs(d) < 1e-15) {
            if (o < lo || o > hi) return std::nullopt;
            continue;
        }
        double t0 = (lo - o) / d, t1 = (hi - o) / d;
        if (t0 > t1) std::swap(t0, t1);
        tEnter = std::max(tEnter, t0);
        tExit = std::min(tExit, t1);
        if (tEnter > tExit) return std::nullopt;
    }
    return std::pair{tEnter, tExit};
}

BvhBuildReport Bvh::build(const std::vector<BvhItem>& items,
                          std::size_t leafSize, BvhSplit split) {
    nodes_.clear();
    items_.clear();
    buildOrderIds_.clear();
    lastVisits_ = 0;
    BvhBuildReport report;
    for (const BvhItem& item : items) {
        if (bvhBoxValid(item.box)) {
            items_.push_back(item);
            buildOrderIds_.push_back(item.id);
            ++report.accepted;
        } else {
            ++report.rejected;
        }
    }
    report.ok = true;
    if (!items_.empty()) {
        std::size_t maxDepth = 0;
        buildRange(0, static_cast<std::uint32_t>(items_.size()),
                   std::clamp<std::size_t>(leafSize, 1, 64), split,
                   0xffffffffu, 0, maxDepth);
    }
    report.stats = stats();
    return report;
}

std::uint32_t Bvh::buildRange(std::uint32_t first, std::uint32_t count,
                              std::size_t leafSize, BvhSplit split,
                              std::uint32_t parent, std::size_t depth,
                              std::size_t& maxDepth) {
    maxDepth = std::max(maxDepth, depth);
    const std::uint32_t nodeIdx = static_cast<std::uint32_t>(nodes_.size());
    nodes_.push_back(Node{});
    nodes_[nodeIdx].parent = parent;
    BvhAabb bounds = items_[first].box;
    BvhAabb centroidBounds{bvhCentroid(items_[first].box),
                           bvhCentroid(items_[first].box)};
    for (std::uint32_t i = first + 1; i < first + count; ++i) {
        bounds = bvhUnion(bounds, items_[i].box);
        const BvhVec3 c = bvhCentroid(items_[i].box);
        centroidBounds = bvhUnion(centroidBounds, BvhAabb{c, c});
    }
    nodes_[nodeIdx].bounds = bounds;
    const BvhVec3 ext{centroidBounds.max.x - centroidBounds.min.x,
                      centroidBounds.max.y - centroidBounds.min.y,
                      centroidBounds.max.z - centroidBounds.min.z};
    const int axis = (ext.x >= ext.y && ext.x >= ext.z)
                         ? 0
                         : (ext.y >= ext.z ? 1 : 2);
    const double extent = axisOf(ext, axis);
    if (count <= leafSize || extent <= 0.0) {
        nodes_[nodeIdx].first = first;
        nodes_[nodeIdx].count = count;
        return nodeIdx;
    }
    std::uint32_t mid = first + count / 2;
    if (split == BvhSplit::Median) {
        std::nth_element(items_.begin() + first, items_.begin() + mid,
                         items_.begin() + first + count,
                         [axis](const BvhItem& a, const BvhItem& b) {
                             return axisOf(bvhCentroid(a.box), axis) <
                                    axisOf(bvhCentroid(b.box), axis);
                         });
    } else {
        // Binned SAH over the widest centroid axis.
        constexpr int kBins = 12;
        struct Bin {
            std::uint32_t count = 0;
            BvhAabb bounds{};
            bool empty = true;
        };
        std::array<Bin, kBins> bins;
        const double lo = axisOf(centroidBounds.min, axis);
        const double scale = kBins / extent;
        auto binOf = [&](const BvhItem& item) {
            const int b = static_cast<int>(
                (axisOf(bvhCentroid(item.box), axis) - lo) * scale);
            return std::clamp(b, 0, kBins - 1);
        };
        for (std::uint32_t i = first; i < first + count; ++i) {
            Bin& bin = bins[static_cast<std::size_t>(binOf(items_[i]))];
            bin.bounds = bin.empty ? items_[i].box
                                   : bvhUnion(bin.bounds, items_[i].box);
            bin.empty = false;
            ++bin.count;
        }
        double bestCost = std::numeric_limits<double>::infinity();
        int bestSplit = -1;
        for (int s = 1; s < kBins; ++s) {
            std::uint32_t cl = 0, cr = 0;
            BvhAabb bl{}, br{};
            bool el = true, er = true;
            for (int b = 0; b < s; ++b)
                if (!bins[static_cast<std::size_t>(b)].empty) {
                    bl = el ? bins[static_cast<std::size_t>(b)].bounds
                            : bvhUnion(bl, bins[static_cast<std::size_t>(b)].bounds);
                    el = false;
                    cl += bins[static_cast<std::size_t>(b)].count;
                }
            for (int b = s; b < kBins; ++b)
                if (!bins[static_cast<std::size_t>(b)].empty) {
                    br = er ? bins[static_cast<std::size_t>(b)].bounds
                            : bvhUnion(br, bins[static_cast<std::size_t>(b)].bounds);
                    er = false;
                    cr += bins[static_cast<std::size_t>(b)].count;
                }
            if (cl == 0 || cr == 0) continue;
            const double cost =
                cl * bvhSurfaceArea(bl) + cr * bvhSurfaceArea(br);
            if (cost < bestCost) {
                bestCost = cost;
                bestSplit = s;
            }
        }
        if (bestSplit < 0) {  // degenerate: fall back to a leaf
            nodes_[nodeIdx].first = first;
            nodes_[nodeIdx].count = count;
            return nodeIdx;
        }
        const auto it = std::partition(
            items_.begin() + first, items_.begin() + first + count,
            [&](const BvhItem& item) { return binOf(item) < bestSplit; });
        mid = static_cast<std::uint32_t>(it - items_.begin());
        if (mid == first || mid == first + count) mid = first + count / 2;
    }
    const std::uint32_t left = buildRange(first, mid - first, leafSize, split,
                                          nodeIdx, depth + 1, maxDepth);
    const std::uint32_t right =
        buildRange(mid, first + count - mid, leafSize, split, nodeIdx,
                   depth + 1, maxDepth);
    // Children are allocated consecutively only for the left subtree
    // root; store left explicitly and rely on right == left subtree
    // end. To keep traversal simple, record right in `first`.
    nodes_[nodeIdx].left = left;
    nodes_[nodeIdx].first = right;
    nodes_[nodeIdx].count = 0;
    return nodeIdx;
}

BvhStats Bvh::stats() const {
    BvhStats s;
    s.itemCount = items_.size();
    s.nodeCount = nodes_.size();
    if (nodes_.empty()) return s;
    s.rootBounds = nodes_[0].bounds;
    const double rootArea = bvhSurfaceArea(s.rootBounds);
    // Depth via parent chain; SAH cost normalised by root area.
    std::vector<std::uint32_t> subtreeItems(nodes_.size(), 0);
    for (std::size_t i = nodes_.size(); i-- > 0;) {
        const Node& n = nodes_[i];
        if (n.count > 0) {
            ++s.leafCount;
            subtreeItems[i] = n.count;
        } else {
            subtreeItems[i] = subtreeItems[n.left] + subtreeItems[n.first];
        }
        if (rootArea > 0)
            s.sahCost += bvhSurfaceArea(n.bounds) / rootArea *
                         static_cast<double>(subtreeItems[i]);
        std::size_t depth = 0;
        for (std::uint32_t p = n.parent; p != 0xffffffffu;
             p = nodes_[p].parent)
            ++depth;
        s.maxDepth = std::max(s.maxDepth, depth);
    }
    return s;
}

bool Bvh::refit(const std::vector<BvhItem>& moved) {
    if (moved.size() != buildOrderIds_.size()) return false;
    for (std::size_t i = 0; i < moved.size(); ++i)
        if (moved[i].id != buildOrderIds_[i] || !bvhBoxValid(moved[i].box))
            return false;
    // items_ was reordered by build; map id -> new box. Ids are
    // expected unique; duplicates take the last supplied box.
    for (BvhItem& item : items_)
        for (const BvhItem& m : moved)
            if (m.id == item.id) item.box = m.box;
    for (std::size_t i = nodes_.size(); i-- > 0;) {
        Node& n = nodes_[i];
        if (n.count > 0) {
            BvhAabb b = items_[n.first].box;
            for (std::uint32_t k = n.first + 1; k < n.first + n.count; ++k)
                b = bvhUnion(b, items_[k].box);
            n.bounds = b;
        } else {
            n.bounds = bvhUnion(nodes_[n.left].bounds, nodes_[n.first].bounds);
        }
    }
    return true;
}

std::optional<BvhHit> Bvh::closestHit(const BvhRay& ray) const {
    lastVisits_ = 0;
    if (nodes_.empty()) return std::nullopt;
    std::optional<BvhHit> best;
    double bestT = ray.tMax;
    std::vector<std::uint32_t> stack{0};
    while (!stack.empty()) {
        const std::uint32_t idx = stack.back();
        stack.pop_back();
        ++lastVisits_;
        const Node& node = nodes_[idx];
        BvhRay clipped = ray;
        clipped.tMax = bestT;
        if (!bvhRayBox(clipped, node.bounds)) continue;
        if (node.count > 0) {
            for (std::uint32_t k = node.first; k < node.first + node.count;
                 ++k) {
                const auto hit = bvhRayBox(clipped, items_[k].box);
                if (hit && (!best || hit->first < bestT ||
                            (hit->first == bestT && items_[k].id < best->id))) {
                    bestT = hit->first;
                    best = makeHit(ray, items_[k].id, hit->first);
                }
            }
        } else {
            stack.push_back(node.left);
            stack.push_back(node.first);  // right child
        }
    }
    return best;
}
bool Bvh::anyHit(const BvhRay& ray) const {
    lastVisits_ = 0;
    if (nodes_.empty()) return false;
    std::vector<std::uint32_t> stack{0};
    while (!stack.empty()) {
        const std::uint32_t idx = stack.back();
        stack.pop_back();
        ++lastVisits_;
        const Node& node = nodes_[idx];
        if (!bvhRayBox(ray, node.bounds)) continue;
        if (node.count > 0) {
            for (std::uint32_t k = node.first; k < node.first + node.count;
                 ++k)
                if (bvhRayBox(ray, items_[k].box)) return true;
        } else {
            stack.push_back(node.left);
            stack.push_back(node.first);
        }
    }
    return false;
}

std::optional<BvhHit> bvhBruteForceClosest(const std::vector<BvhItem>& items,
                                           const BvhRay& ray) {
    std::optional<BvhHit> best;
    for (const BvhItem& item : items) {
        const auto hit = bvhRayBox(ray, item.box);
        if (hit && (!best || hit->first < best->t ||
                    (hit->first == best->t && item.id < best->id)))
            best = makeHit(ray, item.id, hit->first);
    }
    return best;
}
bool bvhBruteForceAny(const std::vector<BvhItem>& items, const BvhRay& ray) {
    for (const BvhItem& item : items)
        if (bvhRayBox(ray, item.box)) return true;
    return false;
}

BvhLeafSuggestion suggestBvhLeafSize(const std::vector<BvhItem>& items,
                                     const std::vector<BvhRay>& probeRays,
                                     BvhSplit split) {
    BvhLeafSuggestion s;
    s.disclaimer = bvhMockDisclaimer();
    double bestMean = std::numeric_limits<double>::infinity();
    for (std::size_t leaf : {std::size_t{1}, std::size_t{2}, std::size_t{4},
                             std::size_t{8}, std::size_t{16}}) {
        Bvh bvh;
        bvh.build(items, leaf, split);
        double visits = 0;
        for (const BvhRay& ray : probeRays) {
            (void)bvh.closestHit(ray);
            visits += static_cast<double>(bvh.lastVisits());
        }
        const double mean =
            probeRays.empty() ? 0.0 : visits / probeRays.size();
        s.leafSizesTried.push_back(leaf);
        s.meanVisits.push_back(mean);
        if (mean < bestMean) {
            bestMean = mean;
            s.suggestedLeafSize = leaf;
        }
    }
    return s;
}

}  // namespace lumen::media20
