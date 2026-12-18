#pragma once
// LUMEN core15 — consistent hash ring with virtual nodes.
// The substrate under assigning fixtures / cues / shows / sessions
// to console nodes (main + backup, multi-operator desks) so that
// adding or losing a node remaps only ~1/N of the keys instead of
// everything (mod-N hashing's failure mode, mid-show). Each node
// owns weight * virtualNodesPerWeight points on a 64-bit ring; a
// key belongs to the first point clockwise from its hash.
// Pure logic, no Qt, no I/O, no sockets, no physical output: this
// decides ownership on paper, it opens nothing (demo mode only).
//
// Honesty rules:
//  * lookup() on an empty ring throws — there is no plausible-
//    looking default node. replicas(key, n) throws when n exceeds
//    the node count instead of silently returning fewer replicas.
//  * Duplicate node ids, unknown removals, empty/oversize ids or
//    keys, and out-of-range weights/config all throw; a throwing
//    call changes nothing except stats().rejected. Caps (nodes,
//    total ring points) refuse, never evict a node to make room.
//  * previewAddNode()/previewRemoveNode() are pure dry runs over a
//    caller-supplied key sample: exactly how many sampled keys
//    would move, and to/from where, before anyone commits — the
//    Copilot/Director "what breaks if the backup desk joins" hook.
//    The preview is exact for the sample; the fraction over all
//    possible keys is an expectation (~weight share), and
//    explain()/expectedShare() say so.
//  * Hashing is deterministic (seeded splitmix64 over FNV-1a of the
//    raw bytes, UTF-8 opaque; ring ties break by (hash, node id,
//    vnode index) so the ring is a total order): same seed + same
//    nodes = same ownership, bit for bit, on every platform.
//    lookupHash() serves callers with their own 64-bit ids; mixing
//    key spaces for the "same" entity is the caller's documented
//    responsibility.
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core15 {

struct RingNode {
    std::string id;
    std::uint32_t weight = 1;
    bool operator==(const RingNode&) const = default;
};

// Exact movement over one caller-supplied key sample.
struct MovementReport {
    std::size_t total = 0;   // sampled keys
    std::size_t moved = 0;   // keys whose owner would change
    // Per-node key counts after the previewed change (every node
    // present, zero counts included).
    std::map<std::string, std::size_t> countsAfter;
    [[nodiscard]] double movedFraction() const {
        return total == 0 ? 0.0
                          : static_cast<double>(moved) /
                                static_cast<double>(total);
    }
};

struct RingStats {
    std::uint64_t lookups = 0, adds = 0, removes = 0, previews = 0;
    std::uint64_t rejected = 0;
};

class ConsistentHashRing {
public:
    static constexpr std::size_t kMaxNodes = 4096;
    static constexpr std::size_t kMaxPoints = std::size_t(1) << 20;
    static constexpr std::uint32_t kMinWeight = 1;
    static constexpr std::uint32_t kMaxWeight = 1000;
    static constexpr int kMinVnodesPerWeight = 1;
    static constexpr int kMaxVnodesPerWeight = 1024;
    static constexpr std::size_t kMaxIdBytes = 128;
    static constexpr std::size_t kMaxKeyBytes = 1024;
    static constexpr std::size_t kMaxSampleKeys = 1000000;

    // Throws on vnodesPerWeight outside [1,1024].
    explicit ConsistentHashRing(int virtualNodesPerWeight = 128,
                                std::uint64_t seed = 0);

    [[nodiscard]] int virtualNodesPerWeight() const {
        return vnodesPerWeight_;
    }
    [[nodiscard]] std::uint64_t seed() const { return seed_; }
    [[nodiscard]] std::size_t nodeCount() const { return nodes_.size(); }
    [[nodiscard]] std::size_t pointCount() const { return ring_.size(); }
    [[nodiscard]] bool empty() const { return nodes_.empty(); }
    [[nodiscard]] bool hasNode(const std::string& id) const;
    // Nodes sorted by id (canonical order, also the JSON order).
    [[nodiscard]] std::vector<RingNode> nodes() const;
    // weight / totalWeight: the expected share of the key space.
    // Throws for an unknown node.
    [[nodiscard]] double expectedShare(const std::string& id) const;

    void addNode(const std::string& id, std::uint32_t weight = 1);
    void removeNode(const std::string& id);
    void clear();

    // Owning node id. Throws on empty ring / bad key.
    [[nodiscard]] std::string lookup(const std::string& key) const;
    [[nodiscard]] std::string lookupHash(std::uint64_t hash) const;
    // First n distinct owners clockwise from the key (replica set,
    // primary first). Throws unless 1 <= n <= nodeCount.
    [[nodiscard]] std::vector<std::string> replicas(
        const std::string& key, std::size_t n) const;
    // Exact owner counts over a key sample (every node present,
    // zeros included). Sample must be 1..kMaxSampleKeys valid keys.
    [[nodiscard]] std::map<std::string, std::size_t> distribution(
        const std::vector<std::string>& sampleKeys) const;
    // Dry runs: exact movement over the sample, no mutation.
    // previewAddNode throws if the id already exists (like addNode);
    // previewRemoveNode throws for an unknown id, and for removing
    // the last node (the sample would have nowhere to go).
    // previewAddNode on an empty ring throws (no current owner to
    // move from; add the first node directly).
    [[nodiscard]] MovementReport previewAddNode(
        const std::string& id, std::uint32_t weight,
        const std::vector<std::string>& sampleKeys) const;
    [[nodiscard]] MovementReport previewRemoveNode(
        const std::string& id,
        const std::vector<std::string>& sampleKeys) const;

    [[nodiscard]] const RingStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core15-hashring/1. Strict: unknown keys, duplicate or
    // unsorted node ids, out-of-range weights/config, point-cap
    // overflow and a broken adds-removes==nodeCount identity all
    // throw, atomically. The ring itself is rebuilt deterministically
    // from (seed, vnodesPerWeight, nodes), so restored ownership is
    // bit-identical. Seed persists as 32-bit halves.
    [[nodiscard]] core::json::Value toJson() const;
    static ConsistentHashRing fromJson(const core::json::Value& v);

private:
    struct Point {
        std::uint64_t hash = 0;
        std::string nodeId;
        std::uint32_t vnode = 0;
        bool operator<(const Point& o) const {
            if (hash != o.hash) return hash < o.hash;
            if (nodeId != o.nodeId) return nodeId < o.nodeId;
            return vnode < o.vnode;
        }
    };

    [[noreturn]] void reject(const std::string& msg) const;
    void checkId(const std::string& id, const char* what) const;
    void checkKey(const std::string& key, const char* what) const;
    void checkSample(const std::vector<std::string>& keys,
                     const char* what) const;
    [[nodiscard]] std::uint64_t hashKey(const std::string& key) const;
    [[nodiscard]] std::string ownerOf(std::uint64_t h) const;
    void rebuildRing();

    int vnodesPerWeight_;
    std::uint64_t seed_;
    std::map<std::string, std::uint32_t> nodes_;  // id -> weight
    std::vector<Point> ring_;                     // sorted total order
    mutable RingStats stats_;
};

}  // namespace lumen::core15
