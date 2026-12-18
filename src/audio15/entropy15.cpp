// LUMEN audio15 — Huffman / Rice / arithmetic / LZ77 entropy coding.
#include "lumen/audio15/entropy15.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <queue>
#include <utility>

namespace lumen::audio15 {
namespace {

struct BitWriter {
    Bitstream15 out;
    void bit(int b) {
        if (out.bitLength % 8 == 0) out.bytes.push_back(0);
        if (b) out.bytes.back() |= std::uint8_t(0x80u >> (out.bitLength % 8));
        ++out.bitLength;
    }
    void bits(std::uint32_t value, int count) {
        for (int i = count - 1; i >= 0; --i) bit(int((value >> i) & 1u));
    }
};
struct BitReader {
    const Bitstream15& in;
    std::size_t pos = 0;
    explicit BitReader(const Bitstream15& s) : in(s) {}
    int bit() {  // -1 when exhausted
        if (pos >= in.bitLength) return -1;
        const int b =
            (in.bytes[pos / 8] >> (7 - (pos % 8))) & 1;
        ++pos;
        return b;
    }
};
}  // namespace

double shannonEntropyBits(std::span<const int> symbols) {
    if (symbols.empty()) return 0.0;
    std::map<int, std::size_t> freq;
    for (int s : symbols) ++freq[s];
    double h = 0.0;
    for (const auto& [sym, count] : freq) {
        (void)sym;
        const double p = double(count) / double(symbols.size());
        h -= p * std::log2(p);
    }
    return h;
}

HuffmanResult huffmanEncode(std::span<const int> symbols) {
    HuffmanResult r;
    if (symbols.empty()) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    std::map<int, std::size_t> freq;
    for (int s : symbols) ++freq[s];
    r.entropyBits = shannonEntropyBits(symbols);
    std::map<int, int> lengths;
    if (freq.size() == 1) {
        lengths[freq.begin()->first] = 1;
    } else {
        struct Node {
            std::size_t weight;
            int symbol;  // -1 internal
            int left = -1, right = -1;
        };
        std::vector<Node> nodes;
        using Item = std::pair<std::pair<std::size_t, std::size_t>, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
        std::size_t seq = 0;
        for (const auto& [sym, count] : freq) {
            nodes.push_back({count, sym, -1, -1});
            pq.push({{count, seq++}, int(nodes.size()) - 1});
        }
        while (pq.size() > 1) {
            const int a = pq.top().second; pq.pop();
            const int b = pq.top().second; pq.pop();
            nodes.push_back({nodes[std::size_t(a)].weight +
                                 nodes[std::size_t(b)].weight,
                             -1, a, b});
            pq.push({{nodes.back().weight, seq++}, int(nodes.size()) - 1});
        }
        // Iterative depth walk from the root.
        std::vector<std::pair<int, int>> stack{{pq.top().second, 0}};
        while (!stack.empty()) {
            const auto [idx, depth] = stack.back();
            stack.pop_back();
            const Node& nd = nodes[std::size_t(idx)];
            if (nd.symbol != -1 || (nd.left < 0 && nd.right < 0)) {
                lengths[nd.symbol] = std::max(depth, 1);
            } else {
                stack.push_back({nd.left, depth + 1});
                stack.push_back({nd.right, depth + 1});
            }
        }
    }
    // Canonical assignment: sort by (length, symbol), count up.
    std::vector<std::pair<int, int>> byLen;  // (length, symbol)
    for (const auto& [sym, len] : lengths) byLen.push_back({len, sym});
    std::sort(byLen.begin(), byLen.end());
    std::map<int, HuffmanCode15> bySymbol;
    std::uint32_t code = 0;
    int prevLen = byLen.front().first;
    for (const auto& [len, sym] : byLen) {
        code <<= (len - prevLen);
        prevLen = len;
        bySymbol[sym] = {sym, code, len};
        ++code;
    }
    for (const auto& [sym, c] : bySymbol) {
        (void)sym;
        r.codes.push_back(c);
    }
    BitWriter w;
    for (int s : symbols) {
        const HuffmanCode15& c = bySymbol[s];
        w.bits(c.code, c.length);
    }
    r.stream = w.out;
    r.bitsPerSymbol = double(r.stream.bitLength) / double(symbols.size());
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"symbols\":%zu,\"distinct\":%zu,"
                  "\"entropyBits\":%.4f,\"bitsPerSymbol\":%.4f}",
                  symbols.size(), freq.size(), r.entropyBits,
                  r.bitsPerSymbol);
    r.diagnosticsJson = buf;
    return r;
}

std::vector<int> huffmanDecode(const Bitstream15& stream,
                               const std::vector<HuffmanCode15>& codes,
                               std::size_t count) {
    std::map<std::pair<int, std::uint32_t>, int> table;
    int maxLen = 0;
    for (const auto& c : codes) {
        table[{c.length, c.code}] = c.symbol;
        maxLen = std::max(maxLen, c.length);
    }
    std::vector<int> out;
    out.reserve(count);
    BitReader rd(stream);
    while (out.size() < count) {
        std::uint32_t code = 0;
        bool found = false;
        for (int len = 1; len <= maxLen; ++len) {
            const int b = rd.bit();
            if (b < 0) return {};
            code = (code << 1) | std::uint32_t(b);
            const auto it = table.find({len, code});
            if (it != table.end()) {
                out.push_back(it->second);
                found = true;
                break;
            }
        }
        if (!found) return {};
    }
    return out;
}

Bitstream15 riceEncode(std::span<const std::uint32_t> values, int k) {
    BitWriter w;
    k = std::clamp(k, 0, 31);
    for (std::uint32_t v : values) {
        const std::uint32_t q = (k >= 32) ? 0 : (v >> k);
        for (std::uint32_t i = 0; i < q; ++i) w.bit(0);
        w.bit(1);
        if (k > 0) w.bits(v & ((1u << k) - 1u), k);
    }
    return w.out;
}

std::vector<std::uint32_t> riceDecode(const Bitstream15& stream, int k,
                                      std::size_t count) {
    k = std::clamp(k, 0, 31);
    BitReader rd(stream);
    std::vector<std::uint32_t> out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t q = 0;
        for (;;) {
            const int b = rd.bit();
            if (b < 0) return {};
            if (b == 1) break;
            ++q;
            if (q > (1u << 26)) return {};  // corrupt stream guard
        }
        std::uint32_t rem = 0;
        for (int j = 0; j < k; ++j) {
            const int b = rd.bit();
            if (b < 0) return {};
            rem = (rem << 1) | std::uint32_t(b);
        }
        out.push_back((q << k) | rem);
    }
    return out;
}

std::uint32_t zigzagEncode(std::int32_t v) {
    return std::uint32_t((v << 1) ^ (v >> 31));
}
std::int32_t zigzagDecode(std::uint32_t v) {
    return std::int32_t((v >> 1) ^ std::uint32_t(-std::int32_t(v & 1u)));
}
int optimalRiceK(std::span<const std::uint32_t> values) {
    if (values.empty()) return 0;
    double mean = 0.0;
    for (std::uint32_t v : values) mean += v;
    mean /= double(values.size());
    if (mean < 1.0) return 0;
    return std::clamp(int(std::round(std::log2(mean))), 0, 31);
}

namespace {
// Scale frequencies to a total <= 16384 (16-bit coder, quarter = 16384),
// every present symbol keeping at least 1.
std::vector<std::uint32_t> scaledFreq(
    const std::vector<std::uint32_t>& freq, std::uint32_t& total) {
    std::uint64_t sum = 0;
    for (auto f : freq) sum += f;
    std::vector<std::uint32_t> out(freq.size(), 0);
    if (sum == 0) { total = 0; return out; }
    total = 0;
    for (std::size_t i = 0; i < freq.size(); ++i) {
        if (freq[i] == 0) continue;
        out[i] = std::max<std::uint32_t>(
            1, std::uint32_t(std::llround(double(freq[i]) * 16384.0 /
                                          double(sum))));
        total += out[i];
    }
    while (total > 16384) {  // trim the largest, never below 1
        std::size_t big = 0;
        for (std::size_t i = 1; i < out.size(); ++i)
            if (out[i] > out[big]) big = i;
        if (out[big] <= 1) break;
        --out[big];
        --total;
    }
    return out;
}
}  // namespace

ArithmeticResult arithmeticEncode(std::span<const int> symbols,
                                  int alphabetSize) {
    ArithmeticResult r;
    if (symbols.empty() || alphabetSize < 1 || alphabetSize > 4096) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    r.frequencies.assign(std::size_t(alphabetSize), 0);
    for (int s : symbols) {
        if (s < 0 || s >= alphabetSize) {
            r.diagnosticsJson = "{\"valid\":false}";
            return r;
        }
        ++r.frequencies[std::size_t(s)];
    }
    std::uint32_t total = 0;
    const auto scaled = scaledFreq(r.frequencies, total);
    std::vector<std::uint32_t> cum(std::size_t(alphabetSize) + 1, 0);
    for (int i = 0; i < alphabetSize; ++i)
        cum[std::size_t(i) + 1] = cum[std::size_t(i)] + scaled[std::size_t(i)];
    BitWriter w;
    std::uint32_t low = 0, high = 0xFFFF;
    std::size_t pending = 0;
    auto emit = [&](int b) {
        w.bit(b);
        for (; pending > 0; --pending) w.bit(b ^ 1);
    };
    for (int s : symbols) {
        const std::uint32_t range = high - low + 1;
        high = low + range * cum[std::size_t(s) + 1] / total - 1;
        low = low + range * cum[std::size_t(s)] / total;
        for (;;) {
            if (high < 0x8000) {
                emit(0);
            } else if (low >= 0x8000) {
                emit(1);
                low -= 0x8000;
                high -= 0x8000;
            } else if (low >= 0x4000 && high < 0xC000) {
                ++pending;
                low -= 0x4000;
                high -= 0x4000;
            } else {
                break;
            }
            low = (low << 1) & 0xFFFF;
            high = ((high << 1) | 1u) & 0xFFFF;
        }
    }
    ++pending;
    emit(low >= 0x4000 ? 1 : 0);
    r.bytes = w.out.bytes;
    r.symbolCount = symbols.size();
    r.bitsPerSymbol = double(w.out.bitLength) / double(symbols.size());
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"symbols\":%zu,\"alphabet\":%d,"
                  "\"bytes\":%zu,\"bitsPerSymbol\":%.4f}",
                  symbols.size(), alphabetSize, r.bytes.size(),
                  r.bitsPerSymbol);
    r.diagnosticsJson = buf;
    return r;
}

std::vector<int> arithmeticDecode(const ArithmeticResult& r) {
    if (!r.valid || r.frequencies.empty()) return {};
    const int alphabetSize = int(r.frequencies.size());
    std::uint32_t total = 0;
    const auto scaled = scaledFreq(r.frequencies, total);
    if (total == 0) return {};
    std::vector<std::uint32_t> cum(std::size_t(alphabetSize) + 1, 0);
    for (int i = 0; i < alphabetSize; ++i)
        cum[std::size_t(i) + 1] = cum[std::size_t(i)] + scaled[std::size_t(i)];
    Bitstream15 stream;
    stream.bytes = r.bytes;
    stream.bitLength = r.bytes.size() * 8;
    BitReader rd(stream);
    auto nextBit = [&]() {
        const int b = rd.bit();
        return b < 0 ? 0 : b;  // zero padding past the end
    };
    std::uint32_t value = 0;
    for (int i = 0; i < 16; ++i) value = (value << 1) | std::uint32_t(nextBit());
    std::uint32_t low = 0, high = 0xFFFF;
    std::vector<int> out;
    out.reserve(r.symbolCount);
    for (std::size_t n = 0; n < r.symbolCount; ++n) {
        const std::uint32_t range = high - low + 1;
        const std::uint32_t cumVal =
            ((value - low + 1) * total - 1) / range;
        int sym = 0;
        while (sym + 1 < alphabetSize && cum[std::size_t(sym) + 1] <= cumVal)
            ++sym;
        // Skip zero-frequency symbols (cum flat) defensively.
        while (scaled[std::size_t(sym)] == 0 && sym + 1 < alphabetSize) ++sym;
        out.push_back(sym);
        high = low + range * cum[std::size_t(sym) + 1] / total - 1;
        low = low + range * cum[std::size_t(sym)] / total;
        for (;;) {
            if (high < 0x8000) {
                // nothing
            } else if (low >= 0x8000) {
                value -= 0x8000;
                low -= 0x8000;
                high -= 0x8000;
            } else if (low >= 0x4000 && high < 0xC000) {
                value -= 0x4000;
                low -= 0x4000;
                high -= 0x4000;
            } else {
                break;
            }
            low = (low << 1) & 0xFFFF;
            high = ((high << 1) | 1u) & 0xFFFF;
            value = ((value << 1) | std::uint32_t(nextBit())) & 0xFFFF;
        }
    }
    return out;
}

LzResult lz77Tokenize(std::span<const std::uint8_t> data, int windowSize,
                      int maxMatch) {
    LzResult r;
    r.inputBytes = data.size();
    windowSize = std::clamp(windowSize, 16, 32768);
    maxMatch = std::clamp(maxMatch, 3, 4096);
    std::size_t pos = 0;
    while (pos < data.size()) {
        int bestLen = 0, bestOff = 0;
        const std::size_t maxOff = std::min<std::size_t>(
            std::size_t(windowSize), pos);
        const std::size_t maxLen = std::min<std::size_t>(
            std::size_t(maxMatch), data.size() - pos);
        if (maxLen >= 3) {
            for (std::size_t off = 1; off <= maxOff; ++off) {
                std::size_t len = 0;
                while (len < maxLen &&
                       data[pos - off + len] == data[pos + len])
                    ++len;
                if (int(len) > bestLen) {
                    bestLen = int(len);
                    bestOff = int(off);
                    if (len >= maxLen) break;
                }
            }
        }
        if (bestLen >= 3) {
            LzToken15 t;
            t.offset = bestOff;
            t.length = bestLen;
            const std::size_t after = pos + std::size_t(bestLen);
            t.literal = after < data.size() ? int(data[after]) : -1;
            r.tokens.push_back(t);
            r.estimatedBytes += 3;
            pos = after + (t.literal >= 0 ? 1 : 0);
        } else {
            LzToken15 t;
            t.literal = int(data[pos]);
            r.tokens.push_back(t);
            r.estimatedBytes += 1;
            ++pos;
        }
    }
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"inputBytes\":%zu,\"tokens\":%zu,"
                  "\"estimatedBytes\":%zu}",
                  r.inputBytes, r.tokens.size(), r.estimatedBytes);
    r.diagnosticsJson = buf;
    return r;
}

std::vector<std::uint8_t> lz77Detokenize(
    const std::vector<LzToken15>& tokens) {
    std::vector<std::uint8_t> out;
    for (const LzToken15& t : tokens) {
        if (t.offset > 0 && t.length > 0) {
            if (std::size_t(t.offset) > out.size()) return {};
            for (int i = 0; i < t.length; ++i)
                out.push_back(out[out.size() - std::size_t(t.offset)]);
        }
        if (t.literal >= 0) out.push_back(std::uint8_t(t.literal));
    }
    return out;
}

std::string explainHuffman(const HuffmanResult& r) {
    if (!r.valid) return "huffman: no symbols";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "huffman: %.3f bits/symbol vs %.3f entropy bound",
                  r.bitsPerSymbol, r.entropyBits);
    return buf;
}
std::string explainArithmetic(const ArithmeticResult& r) {
    if (!r.valid) return "arithmetic: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf, "arithmetic: %zu bytes, %.3f bits/symbol",
                  r.bytes.size(), r.bitsPerSymbol);
    return buf;
}
std::string explainLz(const LzResult& r) {
    if (!r.valid) return "lz77: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf, "lz77: %zu -> ~%zu bytes in %zu tokens",
                  r.inputBytes, r.estimatedBytes, r.tokens.size());
    return buf;
}

}  // namespace lumen::audio15
