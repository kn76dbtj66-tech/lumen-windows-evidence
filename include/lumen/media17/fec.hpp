#pragma once
// LUMEN media17 — forward error correction & secret sharing, in memory
// only: systematic Reed-Solomon erasure coding over GF(256), Shamir
// threshold shares, block interleaving against burst loss, and a
// deterministic MOCK lossy channel (no socket, file or network traffic;
// the channel only drops/corrupts copies handed to it). Shamir
// coefficients come from a caller seed for reproducibility — this is a
// demo/planning model, NOT a cryptographic RNG or key store. Plans are
// suggest-only and never auto-applied.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media17 {

inline constexpr bool kFecMockOnly = true;
std::string fecMockDisclaimer();

// ---- GF(256), primitive polynomial x^8+x^4+x^3+x^2+1 (0x11d), generator 2 --
std::uint8_t gfMul(std::uint8_t a, std::uint8_t b);
std::optional<std::uint8_t> gfDiv(std::uint8_t a, std::uint8_t b);  // b!=0
std::optional<std::uint8_t> gfInv(std::uint8_t a);                  // a!=0
std::uint8_t gfPow(std::uint8_t a, int exponent);  // exponent may be <0 if a!=0

// ---- systematic Reed-Solomon erasure shards ---------------------------------
// k data shards + m parity shards, all the same byte length. Any k of the
// k+m shards reconstruct the data exactly. k>=1, m>=1, k+m<=255.
struct ErasureSet {
    int dataShards = 0;    // k
    int parityShards = 0;  // m
    std::size_t shardBytes = 0;
    std::vector<std::vector<std::uint8_t>> shards;  // k+m, data first
    [[nodiscard]] bool valid() const;
    [[nodiscard]] double overheadRatio() const;  // (k+m)/k, 0 if invalid
};
std::optional<ErasureSet> erasureEncode(
    const std::vector<std::vector<std::uint8_t>>& data, int parityShards);
// Split a byte string into k zero-padded shards, then encode. The original
// length is carried in the result so decode can trim the padding.
struct ErasureBlob {
    ErasureSet set;
    std::size_t originalBytes = 0;
    [[nodiscard]] bool valid() const { return set.valid(); }
};
std::optional<ErasureBlob> erasureEncodeBlob(const std::vector<std::uint8_t>& data,
                                             int dataShards, int parityShards);
// present[i] marks surviving shards; needs >=k survivors. Returns the k
// data shards, or nullopt if too few / malformed.
std::optional<std::vector<std::vector<std::uint8_t>>> erasureDecode(
    const ErasureSet& set, const std::vector<bool>& present);
std::optional<std::vector<std::uint8_t>> erasureDecodeBlob(
    const ErasureBlob& blob, const std::vector<bool>& present);
// Convenience byte codeword: data bytes + parity bytes (shardBytes=1).
std::optional<std::vector<std::uint8_t>> rsEncodeBytes(
    const std::vector<std::uint8_t>& data, int parityBytes);
std::optional<std::vector<std::uint8_t>> rsRecoverBytes(
    const std::vector<std::uint8_t>& codeword, int dataBytes,
    const std::vector<bool>& present);

// ---- Shamir threshold secret sharing over GF(256) ---------------------------
// Any `threshold` shares reconstruct; fewer reveal nothing in the model.
// Shares carry x=1..n (x=0 is the secret itself and is never issued).
struct ShamirShare {
    std::uint8_t x = 0;
    std::vector<std::uint8_t> y;  // one byte per secret byte
    bool operator==(const ShamirShare&) const = default;
    [[nodiscard]] std::string serialize() const;  // "share17 x=.. y=<hex>"
    static std::optional<ShamirShare> parse(const std::string& text);
};
// Deterministic for a given seed (demo only — see header note).
std::optional<std::vector<ShamirShare>> shamirSplit(
    const std::vector<std::uint8_t>& secret, int threshold, int shareCount,
    std::uint32_t seed = 1);
// Lagrange interpolation at x=0. Duplicate x or inconsistent lengths fail;
// the caller must supply at least the threshold (fewer shares silently
// yield a wrong secret, which is exactly the threshold property).
std::optional<std::vector<std::uint8_t>> shamirCombine(
    const std::vector<ShamirShare>& shares);

// ---- block interleaving -------------------------------------------------------
// Write row-major into rows x cols, read column-major (and inverse). A
// contiguous burst in the interleaved stream spreads across codewords.
std::vector<std::uint8_t> interleaveBlock(const std::vector<std::uint8_t>& data,
                                          int rows, int cols);
std::vector<std::uint8_t> deinterleaveBlock(const std::vector<std::uint8_t>& data,
                                            int rows, int cols);
// Worst number of positions of one original row hit by a burst of
// `burstLength` consecutive losses in the interleaved stream.
int worstRowHitsAfterBurst(int rows, int cols, int burstLength);

// ---- mock lossy channel + reliability maths ---------------------------------
struct ChannelOptions {
    double lossRate = 0.1;    // independent per-shard drop probability
    int burstLength = 0;      // extra contiguous drop run (0 = none)
    std::uint32_t seed = 1;
    bool operator==(const ChannelOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Deterministic survivor mask for `shardCount` shards. Mock only.
std::vector<bool> mockChannelSurvivors(int shardCount,
                                       const ChannelOptions& o = {});
// Exact binomial probability that >=k of k+m shards survive at lossRate.
double erasureSuccessProbability(int dataShards, int parityShards,
                                 double lossRate);
// Monte-Carlo cross-check of the same quantity (deterministic seed).
double simulateErasureTrials(int dataShards, int parityShards, double lossRate,
                             int trials, std::uint32_t seed = 1);

// ---- suggest-only plan ---------------------------------------------------------
struct FecPlan {
    int dataShards = 8;
    int parityShards = 2;
    double assumedLossRate = 0.1;
    double targetReliability = 0.999;
    double predictedReliability = 0;
    std::string rationale;
    bool operator==(const FecPlan&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<FecPlan> parse(const std::string& text);
};
// Smallest parity count (<=64) whose exact reliability meets the target.
FecPlan suggestFecPlan(int dataShards, double lossRate,
                       double targetReliability = 0.999);

}  // namespace lumen::media17
