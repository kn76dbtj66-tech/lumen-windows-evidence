// LUMEN media13 — lossless compression. See include/lumen/media13/compression.hpp.
#include "lumen/media13/compression.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>
#include <utility>

namespace lumen::media13 {
namespace {

bool assignCanonical(HuffmanCode& code) {
    std::vector<int> syms;
    for (int s = 0; s < 256; ++s)
        if (code.lengths[s] > 0) syms.push_back(s);
    std::sort(syms.begin(), syms.end(), [&](int a, int b) {
        return code.lengths[a] != code.lengths[b] ? code.lengths[a] < code.lengths[b]
                                                  : a < b;
    });
    code.codes.fill(0);
    code.maxLength = 0;
    code.symbolsUsed = int(syms.size());
    std::uint32_t next = 0;
    int prevLen = 0;
    for (int s : syms) {
        int len = code.lengths[s];
        if (len > 24) return false;
        next <<= (len - prevLen);
        if (next >= (std::uint32_t(1) << len)) return false; // over-subscribed
        code.codes[s] = next;
        next++;
        prevLen = len;
        code.maxLength = std::max(code.maxLength, len);
    }
    return true;
}

std::uint8_t channelByte(ledvideo::Pixel p, int c) {
    return c == 0 ? p.r : c == 1 ? p.g : c == 2 ? p.b : p.a;
}
} // namespace

std::array<std::uint64_t, 256> byteHistogram(const Bytes& data) {
    std::array<std::uint64_t, 256> hist{};
    hist.fill(0);
    for (auto b : data) hist[b]++;
    return hist;
}

double entropyBitsPerSymbol(const Bytes& data) {
    if (data.empty()) return 0;
    auto hist = byteHistogram(data);
    double n = double(data.size()), entropy = 0;
    for (auto c : hist)
        if (c) {
            double p = c / n;
            entropy -= p * std::log2(p);
        }
    return entropy;
}

std::size_t entropyCodedBytes(const Bytes& data) {
    if (data.empty()) return 0;
    return std::size_t(std::ceil(entropyBitsPerSymbol(data) * data.size() / 8));
}

Bytes frameRgbBytes(const ledvideo::Frame& f) {
    Bytes out;
    if (!f.valid()) return out;
    out.reserve(f.pixelCount() * 3);
    for (auto p : f.pixels()) {
        out.push_back(p.r); out.push_back(p.g); out.push_back(p.b);
    }
    return out;
}
Bytes frameLumaBytes(const ledvideo::Frame& f) {
    Bytes out;
    if (!f.valid()) return out;
    out.reserve(f.pixelCount());
    for (auto p : f.pixels())
        out.push_back(std::uint8_t(std::clamp(
            std::lround(0.2126 * p.r + 0.7152 * p.g + 0.0722 * p.b), 0L, 255L)));
    return out;
}

// ---- PackBits ---------------------------------------------------------------------
Bytes packBitsEncode(const Bytes& data) {
    Bytes out;
    std::size_t i = 0, n = data.size();
    while (i < n) {
        // Run length at i.
        std::size_t run = 1;
        while (i + run < n && data[i + run] == data[i] && run < 128) run++;
        if (run >= 3) {
            out.push_back(std::uint8_t(257 - run));
            out.push_back(data[i]);
            i += run;
            continue;
        }
        // Literal block: extend until a run of >= 3 starts or 128 bytes.
        std::size_t start = i;
        while (i < n && i - start < 128) {
            std::size_t r = 1;
            while (i + r < n && data[i + r] == data[i] && r < 3) r++;
            if (r >= 3 && i > start) break;
            i += r;
            if (i - start > 128) { i = start + 128; break; }
        }
        std::size_t len = i - start;
        out.push_back(std::uint8_t(len - 1));
        out.insert(out.end(), data.begin() + start, data.begin() + i);
    }
    return out;
}

std::optional<Bytes> packBitsDecode(const Bytes& encoded) {
    Bytes out;
    std::size_t i = 0;
    while (i < encoded.size()) {
        std::uint8_t header = encoded[i++];
        if (header <= 127) {
            std::size_t len = std::size_t(header) + 1;
            if (i + len > encoded.size()) return std::nullopt;
            out.insert(out.end(), encoded.begin() + i, encoded.begin() + i + len);
            i += len;
        } else if (header == 128) {
            continue; // no-op
        } else {
            if (i >= encoded.size()) return std::nullopt;
            out.insert(out.end(), 257 - header, encoded[i++]);
        }
    }
    return out;
}

// ---- delta ---------------------------------------------------------------------------
Bytes deltaEncode(const Bytes& data, std::size_t stride) {
    if (stride == 0) stride = 1;
    Bytes out = data;
    for (std::size_t i = stride; i < data.size(); ++i)
        out[i] = std::uint8_t(data[i] - data[i - stride]);
    return out;
}
Bytes deltaDecode(const Bytes& data, std::size_t stride) {
    if (stride == 0) stride = 1;
    Bytes out = data;
    for (std::size_t i = stride; i < data.size(); ++i)
        out[i] = std::uint8_t(out[i] + out[i - stride]);
    return out;
}

// ---- Huffman ------------------------------------------------------------------------------
double HuffmanCode::kraftSum() const {
    double s = 0;
    for (auto len : lengths)
        if (len > 0) s += std::pow(2.0, -double(len));
    return s;
}

HuffmanCode buildHuffman(const Bytes& data, int maxLength) {
    HuffmanCode code;
    code.lengths.fill(0);
    if (data.empty()) return code;
    auto hist = byteHistogram(data);
    struct Item {
        std::uint64_t weight;
        std::vector<int> symbols; // with multiplicity (package contents)
    };
    std::vector<Item> symbols;
    for (int s = 0; s < 256; ++s)
        if (hist[s]) symbols.push_back({hist[s], {s}});
    if (symbols.size() == 1) {
        code.lengths[symbols[0].symbols[0]] = 1;
        assignCanonical(code);
        return code;
    }
    int limit = std::clamp(maxLength, 1, 24);
    int minFeasible = 0;
    while ((std::size_t(1) << minFeasible) < symbols.size()) minFeasible++;
    limit = std::max(limit, minFeasible);
    std::sort(symbols.begin(), symbols.end(),
              [](const Item& a, const Item& b) { return a.weight < b.weight; });
    std::vector<Item> list = symbols;
    for (int iter = 0; iter < limit - 1; ++iter) {
        std::vector<Item> packages;
        for (std::size_t i = 0; i + 1 < list.size(); i += 2) {
            Item pkg;
            pkg.weight = list[i].weight + list[i + 1].weight;
            pkg.symbols = list[i].symbols;
            pkg.symbols.insert(pkg.symbols.end(), list[i + 1].symbols.begin(),
                               list[i + 1].symbols.end());
            packages.push_back(std::move(pkg));
        }
        std::vector<Item> merged;
        merged.reserve(packages.size() + symbols.size());
        std::size_t a = 0, b = 0;
        while (a < packages.size() || b < symbols.size()) {
            if (b == symbols.size() ||
                (a < packages.size() && packages[a].weight <= symbols[b].weight))
                merged.push_back(std::move(packages[a++]));
            else
                merged.push_back(symbols[b++]);
        }
        list = std::move(merged);
    }
    std::size_t take = std::min(list.size(), 2 * symbols.size() - 2);
    for (std::size_t i = 0; i < take; ++i)
        for (int s : list[i].symbols) code.lengths[s]++;
    assignCanonical(code);
    return code;
}

std::optional<HuffmanCode> huffmanFromLengths(
    const std::array<std::uint8_t, 256>& lengths) {
    HuffmanCode code;
    code.lengths = lengths;
    if (code.kraftSum() > 1.0 + 1e-12) return std::nullopt;
    if (!assignCanonical(code)) return std::nullopt;
    if (code.symbolsUsed == 0) return std::nullopt;
    return code;
}

std::string huffmanLengthsToString(const HuffmanCode& code) {
    std::string out;
    char buf[16];
    for (int s = 0; s < 256; ++s)
        if (code.lengths[s] > 0) {
            if (!out.empty()) out += ',';
            std::snprintf(buf, sizeof(buf), "%d:%d", s, code.lengths[s]);
            out += buf;
        }
    return out;
}

std::optional<HuffmanCode> huffmanLengthsFromString(const std::string& text) {
    std::array<std::uint8_t, 256> lengths{};
    lengths.fill(0);
    if (text.empty()) return std::nullopt;
    std::size_t pos = 0;
    while (pos < text.size()) {
        int sym = -1, len = -1, consumed = 0;
        if (std::sscanf(text.c_str() + pos, "%d:%d%n", &sym, &len, &consumed) != 2)
            return std::nullopt;
        if (sym < 0 || sym > 255 || len < 1 || len > 24 || lengths[sym] != 0)
            return std::nullopt;
        lengths[sym] = std::uint8_t(len);
        pos += consumed;
        if (pos < text.size()) {
            if (text[pos] != ',') return std::nullopt;
            pos++;
            if (pos >= text.size()) return std::nullopt;
        }
    }
    return huffmanFromLengths(lengths);
}

BitStream huffmanEncode(const Bytes& data, const HuffmanCode& code) {
    BitStream out;
    if (!code.valid()) return out;
    std::uint32_t buffer = 0;
    int buffered = 0;
    for (auto sym : data) {
        int len = code.lengths[sym];
        if (len == 0) continue; // symbol not in code: skipped (caller error)
        buffer = (buffer << len) | code.codes[sym];
        buffered += len;
        out.bitCount += len;
        while (buffered >= 8) {
            buffered -= 8;
            out.bytes.push_back(std::uint8_t(buffer >> buffered));
        }
        buffer &= buffered ? ((1u << buffered) - 1) : 0;
    }
    if (buffered > 0)
        out.bytes.push_back(std::uint8_t(buffer << (8 - buffered)));
    return out;
}

std::optional<Bytes> huffmanDecode(const BitStream& stream,
                                   const HuffmanCode& code,
                                   std::size_t symbolCount) {
    if (!code.valid()) return std::nullopt;
    std::map<std::pair<int, std::uint32_t>, int> table;
    for (int s = 0; s < 256; ++s)
        if (code.lengths[s] > 0) table[{code.lengths[s], code.codes[s]}] = s;
    Bytes out;
    out.reserve(symbolCount);
    std::size_t bitPos = 0;
    while (out.size() < symbolCount) {
        std::uint32_t cur = 0;
        bool found = false;
        for (int len = 1; len <= code.maxLength; ++len) {
            if (bitPos >= stream.bitCount) return std::nullopt;
            std::size_t byteIdx = bitPos / 8;
            if (byteIdx >= stream.bytes.size()) return std::nullopt;
            int bit = (stream.bytes[byteIdx] >> (7 - (bitPos % 8))) & 1;
            bitPos++;
            cur = (cur << 1) | std::uint32_t(bit);
            auto it = table.find({len, cur});
            if (it != table.end()) {
                out.push_back(std::uint8_t(it->second));
                found = true;
                break;
            }
        }
        if (!found) return std::nullopt;
    }
    return out;
}

// ---- predictive filters ------------------------------------------------------------------------
std::string toString(RowFilter f) {
    switch (f) {
        case RowFilter::None: return "none";
        case RowFilter::Sub: return "sub";
        case RowFilter::Up: return "up";
        case RowFilter::Average: return "average";
        case RowFilter::Paeth: return "paeth";
    }
    return "none";
}
std::optional<RowFilter> rowFilterFromString(const std::string& s) {
    if (s == "none") return RowFilter::None;
    if (s == "sub") return RowFilter::Sub;
    if (s == "up") return RowFilter::Up;
    if (s == "average") return RowFilter::Average;
    if (s == "paeth") return RowFilter::Paeth;
    return std::nullopt;
}

int paethPredictor(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

double FilteredImage::entropy() const { return entropyBitsPerSymbol(data); }

FilteredImage filterImage(const ledvideo::Frame& f, int fixedFilter, int channels) {
    FilteredImage img;
    if (!f.valid()) return img;
    channels = std::clamp(channels, 1, 4);
    int w = f.width(), h = f.height();
    int rowBytes = w * channels;
    Bytes raw(std::size_t(rowBytes) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto p = f.pixels()[std::size_t(y) * w + x];
            if (channels == 1) {
                raw[std::size_t(y) * rowBytes + x] = std::uint8_t(std::clamp(
                    std::lround(0.2126 * p.r + 0.7152 * p.g + 0.0722 * p.b),
                    0L, 255L));
            } else {
                for (int c = 0; c < channels; ++c)
                    raw[std::size_t(y) * rowBytes + x * channels + c] =
                        channelByte(p, c);
            }
        }
    auto filterRow = [&](int y, RowFilter filter, std::uint8_t* dst) {
        const std::uint8_t* row = &raw[std::size_t(y) * rowBytes];
        const std::uint8_t* prev = y > 0 ? &raw[std::size_t(y - 1) * rowBytes] : nullptr;
        for (int i = 0; i < rowBytes; ++i) {
            int a = i >= channels ? row[i - channels] : 0;
            int b = prev ? prev[i] : 0;
            int c = (prev && i >= channels) ? prev[i - channels] : 0;
            int pred = 0;
            switch (filter) {
                case RowFilter::None: pred = 0; break;
                case RowFilter::Sub: pred = a; break;
                case RowFilter::Up: pred = b; break;
                case RowFilter::Average: pred = (a + b) / 2; break;
                case RowFilter::Paeth: pred = paethPredictor(a, b, c); break;
            }
            dst[i] = std::uint8_t(row[i] - pred);
        }
    };
    img.width = w; img.height = h; img.channels = channels;
    img.filters.resize(h);
    img.data.resize(raw.size());
    std::vector<std::uint8_t> candidate(rowBytes);
    for (int y = 0; y < h; ++y) {
        RowFilter chosen = RowFilter::None;
        if (fixedFilter >= 0 && fixedFilter <= 4) {
            chosen = RowFilter(fixedFilter);
            filterRow(y, chosen, &img.data[std::size_t(y) * rowBytes]);
        } else {
            long long bestScore = -1;
            for (int fi = 0; fi < 5; ++fi) {
                filterRow(y, RowFilter(fi), candidate.data());
                long long score = 0;
                for (auto byte : candidate)
                    score += std::abs(int(std::int8_t(byte)));
                if (bestScore < 0 || score < bestScore) {
                    bestScore = score;
                    chosen = RowFilter(fi);
                    std::copy(candidate.begin(), candidate.end(),
                              img.data.begin() + std::size_t(y) * rowBytes);
                }
            }
        }
        img.filters[y] = chosen;
    }
    return img;
}

std::optional<ledvideo::Frame> unfilterImage(const FilteredImage& img) {
    if (!img.valid()) return std::nullopt;
    int w = img.width, h = img.height, channels = img.channels;
    int rowBytes = w * channels;
    Bytes raw(img.data.size());
    for (int y = 0; y < h; ++y) {
        const std::uint8_t* src = &img.data[std::size_t(y) * rowBytes];
        std::uint8_t* row = &raw[std::size_t(y) * rowBytes];
        const std::uint8_t* prev = y > 0 ? &raw[std::size_t(y - 1) * rowBytes] : nullptr;
        for (int i = 0; i < rowBytes; ++i) {
            int a = i >= channels ? row[i - channels] : 0;
            int b = prev ? prev[i] : 0;
            int c = (prev && i >= channels) ? prev[i - channels] : 0;
            int pred = 0;
            switch (img.filters[y]) {
                case RowFilter::None: pred = 0; break;
                case RowFilter::Sub: pred = a; break;
                case RowFilter::Up: pred = b; break;
                case RowFilter::Average: pred = (a + b) / 2; break;
                case RowFilter::Paeth: pred = paethPredictor(a, b, c); break;
            }
            row[i] = std::uint8_t(src[i] + pred);
        }
    }
    ledvideo::Frame out(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const std::uint8_t* px = &raw[std::size_t(y) * rowBytes + x * channels];
            if (channels == 1)
                out.pixels()[std::size_t(y) * w + x] = {px[0], px[0], px[0], 255};
            else
                out.pixels()[std::size_t(y) * w + x] = {
                    px[0], channels > 1 ? px[1] : px[0],
                    channels > 2 ? px[2] : px[0],
                    channels > 3 ? px[3] : std::uint8_t(255)};
        }
    return out;
}

// ---- LZ77 -----------------------------------------------------------------------------------------
std::vector<LzToken> lzCompress(const Bytes& data, int window, int maxChain) {
    std::vector<LzToken> out;
    window = std::clamp(window, 1, 65535);
    maxChain = std::clamp(maxChain, 1, 4096);
    std::size_t n = data.size();
    if (n == 0) return out;
    constexpr int kHashBits = 15;
    constexpr int kHashSize = 1 << kHashBits;
    auto hash3 = [&](std::size_t i) {
        std::uint32_t v = (std::uint32_t(data[i]) << 16) |
                          (std::uint32_t(data[i + 1]) << 8) | data[i + 2];
        return int((v * 2654435761u) >> (32 - kHashBits));
    };
    std::vector<int> head(kHashSize, -1);
    std::vector<int> prev(n, -1);
    auto insert = [&](std::size_t i) {
        if (i + 2 >= n) return;
        int h = hash3(i);
        prev[i] = head[h];
        head[h] = int(i);
    };
    std::size_t i = 0;
    while (i < n) {
        int bestLen = 0, bestOffset = 0;
        if (i + 2 < n) {
            int cand = head[hash3(i)];
            int chain = 0;
            std::size_t maxLen = std::min<std::size_t>(258, n - i);
            while (cand >= 0 && chain < maxChain) {
                std::size_t offset = i - std::size_t(cand);
                if (offset > std::size_t(window)) break;
                std::size_t len = 0;
                while (len < maxLen && data[cand + len] == data[i + len]) len++;
                if (int(len) > bestLen) {
                    bestLen = int(len);
                    bestOffset = int(offset);
                    if (len >= maxLen) break;
                }
                cand = prev[cand];
                chain++;
            }
        }
        if (bestLen >= 3) {
            out.push_back({true, 0, bestOffset, bestLen});
            for (int k = 0; k < bestLen; ++k) insert(i + k);
            i += bestLen;
        } else {
            out.push_back({false, data[i], 0, 0});
            insert(i);
            i++;
        }
    }
    return out;
}

std::optional<Bytes> lzDecompress(const std::vector<LzToken>& tokens) {
    Bytes out;
    for (auto& t : tokens) {
        if (!t.isMatch) {
            out.push_back(t.literal);
        } else {
            if (t.offset < 1 || t.length < 3 || t.length > 258 ||
                std::size_t(t.offset) > out.size())
                return std::nullopt;
            std::size_t start = out.size() - t.offset;
            for (int k = 0; k < t.length; ++k) out.push_back(out[start + k]);
        }
    }
    return out;
}

Bytes lzTokensToBytes(const std::vector<LzToken>& tokens) {
    Bytes out;
    for (auto& t : tokens) {
        if (!t.isMatch) {
            out.push_back(0);
            out.push_back(t.literal);
        } else {
            out.push_back(1);
            out.push_back(std::uint8_t(t.offset & 0xff));
            out.push_back(std::uint8_t((t.offset >> 8) & 0xff));
            out.push_back(std::uint8_t(t.length - 3));
        }
    }
    return out;
}

std::optional<std::vector<LzToken>> lzTokensFromBytes(const Bytes& packed) {
    std::vector<LzToken> out;
    std::size_t i = 0;
    while (i < packed.size()) {
        std::uint8_t flag = packed[i++];
        if (flag == 0) {
            if (i >= packed.size()) return std::nullopt;
            out.push_back({false, packed[i++], 0, 0});
        } else if (flag == 1) {
            if (i + 2 >= packed.size()) return std::nullopt;
            int offset = packed[i] | (packed[i + 1] << 8);
            int length = packed[i + 2] + 3;
            i += 3;
            if (offset < 1) return std::nullopt;
            out.push_back({true, 0, offset, length});
        } else {
            return std::nullopt;
        }
    }
    return out;
}

// ---- plan ----------------------------------------------------------------------------------------------
std::string toString(CompressionMethod m) {
    switch (m) {
        case CompressionMethod::Raw: return "raw";
        case CompressionMethod::PackBits: return "packbits";
        case CompressionMethod::Huffman: return "huffman";
        case CompressionMethod::FilteredHuffman: return "filtered-huffman";
        case CompressionMethod::Lz77: return "lz77";
    }
    return "raw";
}
std::optional<CompressionMethod> compressionMethodFromString(const std::string& s) {
    if (s == "raw") return CompressionMethod::Raw;
    if (s == "packbits") return CompressionMethod::PackBits;
    if (s == "huffman") return CompressionMethod::Huffman;
    if (s == "filtered-huffman") return CompressionMethod::FilteredHuffman;
    if (s == "lz77") return CompressionMethod::Lz77;
    return std::nullopt;
}

std::string CompressionPlan::serialize() const {
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "compplan raw=%zu packbits=%zu huffman=%zu filtered=%zu "
                  "lz=%zu entropy=%.4f fentropy=%.4f method=%s ratio=%.4f",
                  rawBytes, packBitsBytes, huffmanBytes, filteredHuffmanBytes,
                  lzBytes, entropyBits, filteredEntropyBits,
                  toString(suggested).c_str(), ratio01);
    return buf;
}
std::optional<CompressionPlan> CompressionPlan::parse(const std::string& text) {
    CompressionPlan p;
    char method[64] = {};
    if (std::sscanf(text.c_str(),
                    "compplan raw=%zu packbits=%zu huffman=%zu filtered=%zu "
                    "lz=%zu entropy=%lf fentropy=%lf method=%63s ratio=%lf",
                    &p.rawBytes, &p.packBitsBytes, &p.huffmanBytes,
                    &p.filteredHuffmanBytes, &p.lzBytes, &p.entropyBits,
                    &p.filteredEntropyBits, method, &p.ratio01) != 9)
        return std::nullopt;
    auto m = compressionMethodFromString(method);
    if (!m) return std::nullopt;
    p.suggested = *m;
    return p;
}

CompressionPlan suggestCompressionPlan(const ledvideo::Frame& f) {
    CompressionPlan plan;
    if (!f.valid()) { plan.reason = "invalid frame"; return plan; }
    Bytes raw = frameRgbBytes(f);
    plan.rawBytes = raw.size();
    plan.entropyBits = entropyBitsPerSymbol(raw);
    plan.packBitsBytes = packBitsEncode(raw).size();
    {
        auto code = buildHuffman(raw);
        auto stream = huffmanEncode(raw, code);
        plan.huffmanBytes = stream.bytes.size() +
                            huffmanLengthsToString(code).size();
    }
    {
        auto img = filterImage(f, -1, 3);
        plan.filteredEntropyBits = img.entropy();
        auto code = buildHuffman(img.data);
        auto stream = huffmanEncode(img.data, code);
        plan.filteredHuffmanBytes = stream.bytes.size() +
                                    huffmanLengthsToString(code).size() +
                                    img.filters.size();
    }
    plan.lzBytes = lzTokensToBytes(lzCompress(raw)).size();
    std::pair<CompressionMethod, std::size_t> candidates[] = {
        {CompressionMethod::Raw, plan.rawBytes},
        {CompressionMethod::PackBits, plan.packBitsBytes},
        {CompressionMethod::Huffman, plan.huffmanBytes},
        {CompressionMethod::FilteredHuffman, plan.filteredHuffmanBytes},
        {CompressionMethod::Lz77, plan.lzBytes},
    };
    auto best = std::min_element(
        std::begin(candidates), std::end(candidates),
        [](auto& a, auto& b) { return a.second < b.second; });
    plan.suggested = best->first;
    plan.ratio01 = plan.rawBytes ? double(best->second) / double(plan.rawBytes) : 1;
    plan.reason = "measured sizes on the frame RGB plane";
    return plan;
}

} // namespace lumen::media13
