// LUMEN media17 — FEC / secret sharing (mock channel, in-memory only).
#include "lumen/media17/fec.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <sstream>

namespace lumen::media17 {
namespace {

struct GfTables {
    std::array<std::uint8_t, 512> exp{};
    std::array<std::uint8_t, 256> log{};
    GfTables() {
        int x = 1;
        for (int i = 0; i < 255; ++i) {
            exp[std::size_t(i)] = std::uint8_t(x);
            log[std::uint8_t(x)] = std::uint8_t(i);
            x <<= 1;
            if (x & 0x100) x ^= 0x11d;
        }
        for (int i = 255; i < 512; ++i) exp[std::size_t(i)] = exp[std::size_t(i - 255)];
    }
};
const GfTables& gf() {
    static const GfTables t;
    return t;
}

std::uint32_t lcgNext(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}

// Vandermonde row for shard index i (evaluation point i+1): [1, x, x^2...]
std::vector<std::uint8_t> vandermondeRow(int shardIndex, int k) {
    std::vector<std::uint8_t> row; row.resize(std::size_t(k));
    std::uint8_t x = std::uint8_t(shardIndex + 1);
    std::uint8_t p = 1;
    for (int j = 0; j < k; ++j) {
        row[std::size_t(j)] = p;
        p = gfMul(p, x);
    }
    return row;
}

// Invert a square GF(256) matrix (Gauss-Jordan). Nullopt if singular.
std::optional<std::vector<std::vector<std::uint8_t>>> gfInvert(
    std::vector<std::vector<std::uint8_t>> a) {
    const int n = int(a.size());
    std::vector<std::vector<std::uint8_t>> inv(
        std::size_t(n), std::vector<std::uint8_t>(std::size_t(n), 0));
    for (int i = 0; i < n; ++i) inv[std::size_t(i)][std::size_t(i)] = 1;
    for (int col = 0; col < n; ++col) {
        int pivot = -1;
        for (int r = col; r < n; ++r)
            if (a[std::size_t(r)][std::size_t(col)] != 0) { pivot = r; break; }
        if (pivot < 0) return std::nullopt;
        std::swap(a[std::size_t(pivot)], a[std::size_t(col)]);
        std::swap(inv[std::size_t(pivot)], inv[std::size_t(col)]);
        auto invPivot = gfInv(a[std::size_t(col)][std::size_t(col)]);
        if (!invPivot) return std::nullopt;
        for (int j = 0; j < n; ++j) {
            a[std::size_t(col)][std::size_t(j)] =
                gfMul(a[std::size_t(col)][std::size_t(j)], *invPivot);
            inv[std::size_t(col)][std::size_t(j)] =
                gfMul(inv[std::size_t(col)][std::size_t(j)], *invPivot);
        }
        for (int r = 0; r < n; ++r) {
            if (r == col) continue;
            std::uint8_t factor = a[std::size_t(r)][std::size_t(col)];
            if (factor == 0) continue;
            for (int j = 0; j < n; ++j) {
                a[std::size_t(r)][std::size_t(j)] ^= gfMul(
                    factor, a[std::size_t(col)][std::size_t(j)]);
                inv[std::size_t(r)][std::size_t(j)] ^= gfMul(
                    factor, inv[std::size_t(col)][std::size_t(j)]);
            }
        }
    }
    return inv;
}

// Systematic generator rows: V * inv(top k rows of V), so the first k
// shards are the data itself and any k rows stay invertible.
std::optional<std::vector<std::vector<std::uint8_t>>> generatorRows(int k,
                                                                    int n) {
    std::vector<std::vector<std::uint8_t>> top;
    for (int i = 0; i < k; ++i) top.push_back(vandermondeRow(i, k));
    auto invTop = gfInvert(top);
    if (!invTop) return std::nullopt;
    std::vector<std::vector<std::uint8_t>> rows;
    for (int i = 0; i < n; ++i) {
        auto v = vandermondeRow(i, k);
        std::vector<std::uint8_t> row(std::size_t(k), 0);
        for (int j = 0; j < k; ++j)
            for (int t = 0; t < k; ++t)
                row[std::size_t(j)] ^= gfMul(
                    v[std::size_t(t)], (*invTop)[std::size_t(t)][std::size_t(j)]);
        rows.push_back(row);
    }
    return rows;
}

std::string toHex(const std::vector<std::uint8_t>& v) {
    std::string s;
    s.reserve(v.size() * 2);
    char buf[3];
    for (auto b : v) {
        std::snprintf(buf, sizeof buf, "%02x", b);
        s += buf;
    }
    return s;
}
std::optional<std::vector<std::uint8_t>> fromHex(const std::string& s) {
    if (s.size() % 2 != 0) return std::nullopt;
    std::vector<std::uint8_t> out;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < s.size(); i += 2) {
        int hi = nib(s[i]), lo = nib(s[i + 1]);
        if (hi < 0 || lo < 0) return std::nullopt;
        out.push_back(std::uint8_t(hi * 16 + lo));
    }
    return out;
}

bool parseKeyValues(const std::string& text, const std::string& magic,
                    std::vector<std::pair<std::string, std::string>>& kv) {
    std::istringstream in(text);
    std::string tok;
    if (!(in >> tok) || tok != magic) return false;
    while (in >> tok) {
        auto eq = tok.find('=');
        if (eq == std::string::npos) return false;
        kv.emplace_back(tok.substr(0, eq), tok.substr(eq + 1));
    }
    return true;
}
std::optional<std::string> getKv(
    const std::vector<std::pair<std::string, std::string>>& kv,
    const std::string& key) {
    for (auto& p : kv)
        if (p.first == key) return p.second;
    return std::nullopt;
}

}  // namespace

std::string fecMockDisclaimer() {
    return "mock only: no socket, file or network traffic; Shamir "
           "coefficients are seed-derived for reproducibility, not a "
           "cryptographic RNG";
}

// ---- GF(256) ------------------------------------------------------------------
std::uint8_t gfMul(std::uint8_t a, std::uint8_t b) {
    if (a == 0 || b == 0) return 0;
    return gf().exp[std::size_t(gf().log[a]) + gf().log[b]];
}
std::optional<std::uint8_t> gfInv(std::uint8_t a) {
    if (a == 0) return std::nullopt;
    return gf().exp[std::size_t(255 - gf().log[a])];
}
std::optional<std::uint8_t> gfDiv(std::uint8_t a, std::uint8_t b) {
    if (b == 0) return std::nullopt;
    if (a == 0) return std::uint8_t(0);
    int d = int(gf().log[a]) - int(gf().log[b]);
    if (d < 0) d += 255;
    return gf().exp[std::size_t(d)];
}
std::uint8_t gfPow(std::uint8_t a, int exponent) {
    if (exponent == 0) return 1;
    if (a == 0) return 0;
    long long e = (long long)(gf().log[a]) * exponent % 255;
    if (e < 0) e += 255;
    return gf().exp[std::size_t(e)];
}

// ---- erasure shards -------------------------------------------------------------
bool ErasureSet::valid() const {
    if (dataShards < 1 || parityShards < 1 || dataShards + parityShards > 255)
        return false;
    if (shardBytes == 0 ||
        shards.size() != std::size_t(dataShards + parityShards))
        return false;
    for (auto& s : shards)
        if (s.size() != shardBytes) return false;
    return true;
}
double ErasureSet::overheadRatio() const {
    return valid() ? double(dataShards + parityShards) / dataShards : 0.0;
}

std::optional<ErasureSet> erasureEncode(
    const std::vector<std::vector<std::uint8_t>>& data, int parityShards) {
    const int k = int(data.size());
    if (k < 1 || parityShards < 1 || k + parityShards > 255)
        return std::nullopt;
    const std::size_t bytes = data[0].size();
    if (bytes == 0) return std::nullopt;
    for (auto& d : data)
        if (d.size() != bytes) return std::nullopt;
    auto rows = generatorRows(k, k + parityShards);
    if (!rows) return std::nullopt;
    ErasureSet set;
    set.dataShards = k;
    set.parityShards = parityShards;
    set.shardBytes = bytes;
    set.shards.assign(std::size_t(k + parityShards),
                      std::vector<std::uint8_t>(bytes, 0));
    for (int i = 0; i < k + parityShards; ++i)
        for (int j = 0; j < k; ++j) {
            std::uint8_t c = (*rows)[std::size_t(i)][std::size_t(j)];
            if (c == 0) continue;
            for (std::size_t b = 0; b < bytes; ++b)
                set.shards[std::size_t(i)][b] ^=
                    gfMul(c, data[std::size_t(j)][b]);
        }
    return set;
}

std::optional<ErasureBlob> erasureEncodeBlob(
    const std::vector<std::uint8_t>& data, int dataShards, int parityShards) {
    if (data.empty() || dataShards < 1) return std::nullopt;
    std::size_t shardBytes =
        (data.size() + std::size_t(dataShards) - 1) / std::size_t(dataShards);
    std::vector<std::vector<std::uint8_t>> shards(
        std::size_t(dataShards), std::vector<std::uint8_t>(shardBytes, 0));
    for (std::size_t i = 0; i < data.size(); ++i)
        shards[i / shardBytes][i % shardBytes] = data[i];
    auto set = erasureEncode(shards, parityShards);
    if (!set) return std::nullopt;
    ErasureBlob blob;
    blob.set = *set;
    blob.originalBytes = data.size();
    return blob;
}

std::optional<std::vector<std::vector<std::uint8_t>>> erasureDecode(
    const ErasureSet& set, const std::vector<bool>& present) {
    if (!set.valid() || present.size() != set.shards.size())
        return std::nullopt;
    const int k = set.dataShards;
    std::vector<int> survivors;
    for (int i = 0; i < int(present.size()) && int(survivors.size()) < k; ++i)
        if (present[std::size_t(i)]) survivors.push_back(i);
    if (int(survivors.size()) < k) return std::nullopt;
    // Fast path: all data shards present.
    bool allData = true;
    for (int i = 0; i < k; ++i) allData = allData && present[std::size_t(i)];
    if (allData)
        return std::vector<std::vector<std::uint8_t>>(
            set.shards.begin(), set.shards.begin() + k);
    auto rows = generatorRows(k, k + set.parityShards);
    if (!rows) return std::nullopt;
    std::vector<std::vector<std::uint8_t>> sub;
    for (int idx : survivors) sub.push_back((*rows)[std::size_t(idx)]);
    auto inv = gfInvert(sub);
    if (!inv) return std::nullopt;
    std::vector<std::vector<std::uint8_t>> data(
        std::size_t(k), std::vector<std::uint8_t>(set.shardBytes, 0));
    for (int j = 0; j < k; ++j)
        for (int t = 0; t < k; ++t) {
            std::uint8_t c = (*inv)[std::size_t(j)][std::size_t(t)];
            if (c == 0) continue;
            const auto& shard = set.shards[std::size_t(survivors[std::size_t(t)])];
            for (std::size_t b = 0; b < set.shardBytes; ++b)
                data[std::size_t(j)][b] ^= gfMul(c, shard[b]);
        }
    return data;
}

std::optional<std::vector<std::uint8_t>> erasureDecodeBlob(
    const ErasureBlob& blob, const std::vector<bool>& present) {
    if (!blob.valid() || blob.originalBytes == 0) return std::nullopt;
    auto data = erasureDecode(blob.set, present);
    if (!data) return std::nullopt;
    std::vector<std::uint8_t> out;
    out.reserve(blob.originalBytes);
    for (auto& shard : *data)
        out.insert(out.end(), shard.begin(), shard.end());
    out.resize(blob.originalBytes);
    return out;
}

std::optional<std::vector<std::uint8_t>> rsEncodeBytes(
    const std::vector<std::uint8_t>& data, int parityBytes) {
    std::vector<std::vector<std::uint8_t>> shards;
    for (auto b : data) shards.push_back({b});
    auto set = erasureEncode(shards, parityBytes);
    if (!set) return std::nullopt;
    std::vector<std::uint8_t> out;
    for (auto& s : set->shards) out.push_back(s[0]);
    return out;
}

std::optional<std::vector<std::uint8_t>> rsRecoverBytes(
    const std::vector<std::uint8_t>& codeword, int dataBytes,
    const std::vector<bool>& present) {
    if (dataBytes < 1 || int(codeword.size()) <= dataBytes ||
        present.size() != codeword.size())
        return std::nullopt;
    ErasureSet set;
    set.dataShards = dataBytes;
    set.parityShards = int(codeword.size()) - dataBytes;
    set.shardBytes = 1;
    for (auto b : codeword) set.shards.push_back({b});
    auto data = erasureDecode(set, present);
    if (!data) return std::nullopt;
    std::vector<std::uint8_t> out;
    for (auto& s : *data) out.push_back(s[0]);
    return out;
}

// ---- Shamir ---------------------------------------------------------------------
std::string ShamirShare::serialize() const {
    return "share17 x=" + std::to_string(int(x)) + " y=" + toHex(y);
}
std::optional<ShamirShare> ShamirShare::parse(const std::string& text) {
    std::vector<std::pair<std::string, std::string>> kv;
    if (!parseKeyValues(text, "share17", kv)) return std::nullopt;
    auto xs = getKv(kv, "x");
    auto ys = getKv(kv, "y");
    if (!xs || !ys) return std::nullopt;
    int x = 0;
    try {
        std::size_t used = 0;
        x = std::stoi(*xs, &used);
        if (used != xs->size()) return std::nullopt;
    } catch (...) {
        return std::nullopt;
    }
    if (x < 1 || x > 255) return std::nullopt;
    auto y = fromHex(*ys);
    if (!y || y->empty()) return std::nullopt;
    return ShamirShare{std::uint8_t(x), *y};
}

std::optional<std::vector<ShamirShare>> shamirSplit(
    const std::vector<std::uint8_t>& secret, int threshold, int shareCount,
    std::uint32_t seed) {
    if (secret.empty() || threshold < 1 || shareCount < threshold ||
        shareCount > 255)
        return std::nullopt;
    std::uint32_t s = seed ? seed : 1;
    // coefficients[byte][degree], degree 0 = secret byte
    std::vector<std::vector<std::uint8_t>> coeff(
        secret.size(), std::vector<std::uint8_t>(std::size_t(threshold), 0));
    for (std::size_t i = 0; i < secret.size(); ++i) {
        coeff[i][0] = secret[i];
        for (int d = 1; d < threshold; ++d)
            coeff[i][std::size_t(d)] = std::uint8_t(lcgNext(s) & 0xff);
    }
    std::vector<ShamirShare> shares;
    for (int idx = 1; idx <= shareCount; ++idx) {
        ShamirShare share;
        share.x = std::uint8_t(idx);
        share.y.resize(secret.size());
        for (std::size_t i = 0; i < secret.size(); ++i) {
            std::uint8_t acc = 0, p = 1;
            for (int d = 0; d < threshold; ++d) {
                acc ^= gfMul(coeff[i][std::size_t(d)], p);
                p = gfMul(p, share.x);
            }
            share.y[i] = acc;
        }
        shares.push_back(share);
    }
    return shares;
}

std::optional<std::vector<std::uint8_t>> shamirCombine(
    const std::vector<ShamirShare>& shares) {
    if (shares.empty() || shares[0].y.empty()) return std::nullopt;
    const std::size_t len = shares[0].y.size();
    for (std::size_t i = 0; i < shares.size(); ++i) {
        if (shares[i].x == 0 || shares[i].y.size() != len)
            return std::nullopt;
        for (std::size_t j = i + 1; j < shares.size(); ++j)
            if (shares[i].x == shares[j].x) return std::nullopt;
    }
    // Lagrange basis at x=0: prod_{j!=i} x_j / (x_i - x_j); in GF(256)
    // subtraction is XOR.
    std::vector<std::uint8_t> basis(shares.size(), 1);
    for (std::size_t i = 0; i < shares.size(); ++i) {
        std::uint8_t num = 1, den = 1;
        for (std::size_t j = 0; j < shares.size(); ++j) {
            if (j == i) continue;
            num = gfMul(num, shares[j].x);
            den = gfMul(den, std::uint8_t(shares[i].x ^ shares[j].x));
        }
        auto b = gfDiv(num, den);
        if (!b) return std::nullopt;
        basis[i] = *b;
    }
    std::vector<std::uint8_t> secret(len, 0);
    for (std::size_t i = 0; i < shares.size(); ++i)
        for (std::size_t b = 0; b < len; ++b)
            secret[b] ^= gfMul(basis[i], shares[i].y[b]);
    return secret;
}

// ---- interleaving -----------------------------------------------------------------
std::vector<std::uint8_t> interleaveBlock(
    const std::vector<std::uint8_t>& data, int rows, int cols) {
    if (rows < 1 || cols < 1 || int(data.size()) != rows * cols) return {};
    std::vector<std::uint8_t> out(data.size());
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
            out[std::size_t(c * rows + r)] = data[std::size_t(r * cols + c)];
    return out;
}
std::vector<std::uint8_t> deinterleaveBlock(
    const std::vector<std::uint8_t>& data, int rows, int cols) {
    if (rows < 1 || cols < 1 || int(data.size()) != rows * cols) return {};
    std::vector<std::uint8_t> out(data.size());
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
            out[std::size_t(r * cols + c)] = data[std::size_t(c * rows + r)];
    return out;
}
int worstRowHitsAfterBurst(int rows, int cols, int burstLength) {
    if (rows < 1 || cols < 1 || burstLength < 1) return 0;
    burstLength = std::min(burstLength, rows * cols);
    int worst = 0;
    // Try every burst start; count hits per original row.
    for (int start = 0; start + burstLength <= rows * cols; ++start) {
        std::vector<int> hits(std::size_t(rows), 0);
        for (int i = start; i < start + burstLength; ++i)
            hits[std::size_t(i % rows)]++;
        worst = std::max(worst, *std::max_element(hits.begin(), hits.end()));
    }
    return worst;
}

// ---- mock channel + reliability -----------------------------------------------------
std::vector<std::string> ChannelOptions::validate() const {
    std::vector<std::string> issues;
    if (lossRate < 0 || lossRate > 1) issues.push_back("lossRate outside 0..1");
    if (burstLength < 0) issues.push_back("burstLength negative");
    return issues;
}
std::vector<bool> mockChannelSurvivors(int shardCount,
                                       const ChannelOptions& o) {
    if (shardCount < 1 || !o.validate().empty()) return {};
    std::vector<bool> present(std::size_t(shardCount), true);
    std::uint32_t s = o.seed ? o.seed : 1;
    for (int i = 0; i < shardCount; ++i) {
        double u = double(lcgNext(s) % 1000000u) / 1000000.0;
        if (u < o.lossRate) present[std::size_t(i)] = false;
    }
    if (o.burstLength > 0) {
        int start = int(lcgNext(s) % std::uint32_t(shardCount));
        for (int i = 0; i < o.burstLength; ++i)
            present[std::size_t((start + i) % shardCount)] = false;
    }
    return present;
}

double erasureSuccessProbability(int dataShards, int parityShards,
                                 double lossRate) {
    if (dataShards < 1 || parityShards < 0 || lossRate < 0 || lossRate > 1)
        return -1;
    const int n = dataShards + parityShards;
    double total = 0;
    for (int survivors = dataShards; survivors <= n; ++survivors) {
        // log binomial coefficient for stability at large n
        double logC = std::lgamma(n + 1) - std::lgamma(survivors + 1) -
                      std::lgamma(n - survivors + 1);
        double term = logC;
        if (survivors > 0) term += survivors * std::log(1.0 - lossRate + 1e-300);
        if (n - survivors > 0) term += (n - survivors) * std::log(lossRate + 1e-300);
        if ((lossRate == 0 && survivors < n) || (lossRate == 1 && survivors > 0))
            continue;
        total += std::exp(term);
    }
    return std::clamp(total, 0.0, 1.0);
}

double simulateErasureTrials(int dataShards, int parityShards, double lossRate,
                             int trials, std::uint32_t seed) {
    if (dataShards < 1 || parityShards < 0 || trials < 1 || lossRate < 0 ||
        lossRate > 1)
        return -1;
    std::uint32_t s = seed ? seed : 1;
    const int n = dataShards + parityShards;
    int successes = 0;
    for (int t = 0; t < trials; ++t) {
        int survivors = 0;
        for (int i = 0; i < n; ++i) {
            double u = double(lcgNext(s) % 1000000u) / 1000000.0;
            if (u >= lossRate) ++survivors;
        }
        if (survivors >= dataShards) ++successes;
    }
    return double(successes) / trials;
}

// ---- plan ---------------------------------------------------------------------------
std::vector<std::string> FecPlan::validate() const {
    std::vector<std::string> issues;
    if (dataShards < 1) issues.push_back("dataShards < 1");
    if (parityShards < 1 || dataShards + parityShards > 255)
        issues.push_back("parityShards out of range");
    if (assumedLossRate < 0 || assumedLossRate >= 1)
        issues.push_back("assumedLossRate outside 0..<1");
    if (targetReliability <= 0 || targetReliability > 1)
        issues.push_back("targetReliability outside 0..1");
    return issues;
}
std::string FecPlan::serialize() const {
    std::ostringstream out;
    out << "media17-fec-plan/1 k=" << dataShards << " m=" << parityShards
        << " loss=" << assumedLossRate << " target=" << targetReliability
        << " predicted=" << predictedReliability;
    return out.str();
}
std::optional<FecPlan> FecPlan::parse(const std::string& text) {
    std::vector<std::pair<std::string, std::string>> kv;
    if (!parseKeyValues(text, "media17-fec-plan/1", kv)) return std::nullopt;
    FecPlan p;
    try {
        auto k = getKv(kv, "k"), m = getKv(kv, "m"), loss = getKv(kv, "loss"),
             target = getKv(kv, "target"), pred = getKv(kv, "predicted");
        if (!k || !m || !loss || !target) return std::nullopt;
        p.dataShards = std::stoi(*k);
        p.parityShards = std::stoi(*m);
        p.assumedLossRate = std::stod(*loss);
        p.targetReliability = std::stod(*target);
        if (pred) p.predictedReliability = std::stod(*pred);
    } catch (...) {
        return std::nullopt;
    }
    if (!p.validate().empty()) return std::nullopt;
    return p;
}
FecPlan suggestFecPlan(int dataShards, double lossRate,
                       double targetReliability) {
    FecPlan p;
    p.dataShards = std::max(1, dataShards);
    p.assumedLossRate = std::clamp(lossRate, 0.0, 0.99);
    p.targetReliability = std::clamp(targetReliability, 0.5, 0.999999);
    p.parityShards = 64;
    for (int m = 1; m <= 64 && p.dataShards + m <= 255; ++m) {
        double prob = erasureSuccessProbability(p.dataShards, m, p.assumedLossRate);
        if (prob >= p.targetReliability) {
            p.parityShards = m;
            p.predictedReliability = prob;
            break;
        }
        p.predictedReliability = prob;
    }
    p.rationale = "smallest parity count meeting the reliability target "
                  "under independent loss (mock model, suggest-only)";
    return p;
}

}  // namespace lumen::media17
