#pragma once
// LUMEN core16 — Merkle fingerprint tree over named show blobs.
// The substrate under multi-console show sync and backup checks:
// each leaf is a named chunk (cue list, preset bank, patch, media
// manifest...), the root fingerprints the whole show, an inclusion
// proof shows one chunk belongs to a root without sending the show,
// and diff() finds which chunks changed between two desks while
// visiting only O(changed * log n) tree nodes when sizes match.
// Pure logic, no Qt, no I/O, no physical output (demo mode only).
//
// Honesty rules:
//  * The 64-bit hash (FNV-1a + splitmix64 finaliser) is a
//    FINGERPRINT, not cryptography: it detects accidental
//    corruption and drives sync diffs, it does NOT resist a
//    deliberate forger. explain() says so. Never use the root as
//    a signature or a security boundary.
//  * Odd levels duplicate their last node (Bitcoin-style), which
//    alone would make [a,b,c] and [a,b,c,c] share a root; the
//    published root therefore mixes in the leaf count, and proofs
//    carry leafCount so verification applies the same binding.
//  * Leaf names are unique and part of the leaf hash: renaming a
//    chunk changes the root even if its bytes are identical.
//  * diff() is exact about WHICH leaves differ (hash or name);
//    its node-visit count is reported, not hidden, and pruning
//    only applies when both trees have the same leaf count.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core16 {

struct MerkleStats {
    std::uint64_t appends = 0, updates = 0, removes = 0;
    std::uint64_t clearedLeaves = 0, proofs = 0, diffs = 0;
    std::uint64_t rejected = 0;
};

struct MerkleProof {
    std::size_t index = 0;
    std::size_t leafCount = 0;
    std::string name;
    std::uint64_t leafHash = 0;
    // Bottom-up siblings; second=true means the sibling is on the
    // left of the running node.
    std::vector<std::pair<std::uint64_t, bool>> siblings;
};

struct MerkleDiff {
    std::vector<std::size_t> changed;  // indices present in both, differing
    std::size_t added = 0;             // indices only in the other tree
    std::size_t removed = 0;           // indices only in this tree
    std::size_t visitedNodes = 0;      // tree nodes actually compared
    bool pruned = false;               // true iff node pruning was used
};

class MerkleTree {
public:
    static constexpr std::size_t kMaxLeaves = 1u << 20;
    static constexpr std::size_t kMaxNameBytes = 256;
    static constexpr std::size_t kMaxDataBytes = 1u << 20;

    MerkleTree() = default;

    [[nodiscard]] std::size_t size() const { return leaves_.size(); }
    [[nodiscard]] bool empty() const { return leaves_.empty(); }
    // Published root: tree root bound to the leaf count (see header).
    // The empty tree has a defined root (hash of the empty marker).
    [[nodiscard]] std::uint64_t root() const;
    [[nodiscard]] std::size_t height() const;  // 0 when empty
    [[nodiscard]] const std::string& nameAt(std::size_t index) const;
    [[nodiscard]] std::uint64_t leafHashAt(std::size_t index) const;
    [[nodiscard]] std::optional<std::size_t> indexOf(
        const std::string& name) const;

    // Hash of one leaf from its name + raw bytes (UTF-8 opaque).
    static std::uint64_t hashLeaf(const std::string& name,
                                  const std::string& data);

    // All mutators are atomic: a throw changes nothing but
    // stats().rejected. Duplicate/empty/oversize names and
    // oversize data throw; nothing is truncated or evicted.
    void append(const std::string& name, const std::string& data);
    void appendHash(const std::string& name, std::uint64_t leafHash);
    void setLeaf(std::size_t index, const std::string& data);
    void setLeafHash(std::size_t index, std::uint64_t leafHash);
    void setLeafByName(const std::string& name, const std::string& data);
    // Removes and shifts later leaves down (indices change; the
    // root changes). Returns the removed leaf hash (undo data).
    std::uint64_t removeLeaf(std::size_t index);
    void clear();

    [[nodiscard]] MerkleProof proof(std::size_t index) const;
    [[nodiscard]] MerkleProof proofByName(const std::string& name) const;
    // Standalone verification against a published root. Returns
    // false (never throws) for any malformed/inconsistent proof.
    static bool verify(std::uint64_t root, const MerkleProof& proof);
    static bool verifyLeaf(std::uint64_t root, const std::string& name,
                           const std::string& data,
                           const MerkleProof& proof);

    // Exact changed/added/removed leaf indices vs `other`.
    [[nodiscard]] MerkleDiff diff(const MerkleTree& other) const;

    [[nodiscard]] const MerkleStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core16-merkle/1. Strict: unknown/duplicate keys,
    // duplicate leaf names, bad hashes and the identity
    // appends - removes - clearedLeaves == size all enforced.
    // Leaf hashes persist bit-exactly as 32-bit halves.
    [[nodiscard]] core::json::Value toJson() const;
    static MerkleTree fromJson(const core::json::Value& v);

private:
    struct Leaf {
        std::string name;
        std::uint64_t hash = 0;
    };
    [[noreturn]] void reject(const std::string& msg) const;
    void checkName(const std::string& name) const;
    void rebuild() const;  // levels_ from leaves_ (lazy, mutable)
    void diffRec(const MerkleTree& other, std::size_t level,
                 std::size_t node, MerkleDiff& out) const;

    std::vector<Leaf> leaves_;
    std::unordered_map<std::string, std::size_t> byName_;
    mutable std::vector<std::vector<std::uint64_t>> levels_;
    mutable bool dirty_ = true;
    mutable MerkleStats stats_;
};

}  // namespace lumen::core16
