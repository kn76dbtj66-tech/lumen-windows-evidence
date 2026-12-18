#pragma once
// LUMEN core15 — MinHash Jaccard-similarity estimation.
// The substrate under "how similar are these two shows / presets /
// Director styles / fixture rigs" when each side is a set too large
// (or too streamed) to keep: k hash functions, keep the minimum hash
// per function, and the fraction of equal minima estimates the
// Jaccard similarity |A n B| / |A u B|. One pass, fixed memory,
// mergeable (component-wise min = signature of the union).
// Pure logic, no Qt, no I/O, no physical output (demo mode only).
//
// Honesty rules (the whole point of this class):
//  * estimateJaccard() is an ESTIMATE with standard error
//    sqrt(J(1-J)/k) <= 1/(2 sqrt(k)) (standardErrorBound());
//    explain() states it next to the number. It is never presented
//    as the exact similarity.
//  * Empty sets are not papered over: two empty signatures have
//    undefined Jaccard and estimateJaccard() returns nullopt; one
//    empty and one non-empty side is exactly 0.0 (known from adds(),
//    not estimated). matchingComponents() still reports the raw
//    signature agreement for callers who want it.
//  * Members cannot be enumerated, removed, or tested for
//    membership — there is deliberately no contains(). Adding the
//    same key twice changes nothing (set semantics); adds() counts
//    calls, not distinct keys, and the distinct count is unknown.
//  * merge()/unionWith() require identical k and seed and are
//    atomic: mismatched configurations throw and change nothing.
//    unionWith() is the pure dry run (Copilot/Director preview);
//    merge() commits it. Merging equals one sketch fed both streams.
//  * Hashing is deterministic (seeded splitmix64 over FNV-1a of the
//    raw bytes, UTF-8 opaque): same seed + same keys = same
//    signature, bit for bit, on every platform. addHash() lets a
//    caller with its own 64-bit ids skip string hashing; mixing
//    add() and addHash() for the "same" entity is the caller's
//    documented responsibility (different hash spaces).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core15 {

struct MinHashStats {
    std::uint64_t adds = 0, estimates = 0, merges = 0, cleared = 0;
    std::uint64_t rejected = 0;
};

class MinHash {
public:
    static constexpr int kMinHashes = 8;
    static constexpr int kMaxHashes = 4096;
    static constexpr std::size_t kMaxKeyBytes = 1024;
    // Adds cap keeps JSON counters exact in double (2^53).
    static constexpr std::uint64_t kMaxAdds = 9007199254740992ULL;

    // hashes k => k signature components; throws outside [8,4096].
    explicit MinHash(int hashes = 128, std::uint64_t seed = 0);
    // Smallest k whose worst-case standard error 1/(2 sqrt(k)) is
    // <= eps (eps in (0, 0.5)); throws if even k=4096 cannot reach
    // it (eps below ~0.0078) or eps is not a finite fraction.
    static MinHash forError(double eps, std::uint64_t seed = 0);

    [[nodiscard]] int hashes() const { return hashes_; }
    [[nodiscard]] std::uint64_t seed() const { return seed_; }
    [[nodiscard]] std::uint64_t adds() const { return adds_; }
    [[nodiscard]] bool empty() const { return adds_ == 0; }
    // Worst-case (J=0.5) standard error of estimateJaccard().
    [[nodiscard]] double standardErrorBound() const;
    // Standard error at a hypothesised true Jaccard j in [0,1].
    [[nodiscard]] double standardErrorAt(double j) const;
    [[nodiscard]] std::vector<std::uint64_t> signature() const {
        return signature_;
    }

    void add(const std::string& key);    // throws empty/oversize key
    void addHash(std::uint64_t hash);    // caller-hashed id space
    // Raw count of equal signature components. Throws on k/seed
    // mismatch (signatures from different configs are incomparable).
    [[nodiscard]] std::size_t matchingComponents(
        const MinHash& other) const;
    // Estimated Jaccard similarity; nullopt iff both sides empty,
    // exactly 0.0 iff exactly one side empty. Throws on mismatch.
    [[nodiscard]] std::optional<double> estimateJaccard(
        const MinHash& other) const;
    // Signature of the union WITHOUT mutating either side (dry run).
    [[nodiscard]] MinHash unionWith(const MinHash& other) const;
    void merge(const MinHash& other);  // atomic; throws mismatch
    void clear();                      // signature+adds reset

    [[nodiscard]] const MinHashStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core15-minhash/1. Strict: unknown keys, component count
    // mismatch, adds/signature inconsistency (zero adds iff every
    // component is the untouched UINT64_MAX sentinel) and bad stats
    // throw, atomically. Seed and components persist bit-exactly as
    // 32-bit halves.
    [[nodiscard]] core::json::Value toJson() const;
    static MinHash fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void addHashed(std::uint64_t base);
    void checkCompatible(const MinHash& other, const char* what) const;

    int hashes_;
    std::uint64_t seed_;
    std::vector<std::uint64_t> signature_;
    std::uint64_t adds_ = 0;
    mutable MinHashStats stats_;
};

}  // namespace lumen::core15
