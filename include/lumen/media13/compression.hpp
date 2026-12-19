#pragma once
// LUMEN media13 — lossless compression depth: byte entropy, PackBits RLE,
// length-limited canonical Huffman coding (package-merge), PNG-style
// predictive row filters (Sub/Up/Average/Paeth) with per-row choice,
// hash-chain LZ77 with a packed token stream, delta coding and a
// suggest-only compression plan that measures every candidate on the
// caller's frame. Pure byte math: no file, network, decoder or display
// output — sizes and plans are advice, never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media13 {

using Bytes = std::vector<std::uint8_t>;

// ---- entropy ---------------------------------------------------------------------
std::array<std::uint64_t, 256> byteHistogram(const Bytes& data);
// Shannon entropy in bits per symbol (0 for empty / single-symbol data).
double entropyBitsPerSymbol(const Bytes& data);
// Ideal coded size estimate: ceil(entropy * n / 8) bytes.
std::size_t entropyCodedBytes(const Bytes& data);
// Raw RGB byte plane of a frame (row-major, alpha dropped).
Bytes frameRgbBytes(const ledvideo::Frame& f);
Bytes frameLumaBytes(const ledvideo::Frame& f);

// ---- PackBits RLE -------------------------------------------------------------------
// Classic PackBits: header 0..127 = copy next header+1 literals,
// 129..255 = repeat next byte 257-header times, 128 = no-op (never emitted).
Bytes packBitsEncode(const Bytes& data);
// nullopt on truncated / overrunning stream.
std::optional<Bytes> packBitsDecode(const Bytes& encoded);

// ---- delta coding ---------------------------------------------------------------------
// out[i] = data[i] - data[i-stride] (mod 256); first `stride` bytes verbatim.
Bytes deltaEncode(const Bytes& data, std::size_t stride = 1);
Bytes deltaDecode(const Bytes& data, std::size_t stride = 1);

// ---- Huffman ------------------------------------------------------------------------------
struct HuffmanCode {
    std::array<std::uint8_t, 256> lengths{}; // code length per symbol, 0 = unused
    std::array<std::uint32_t, 256> codes{};  // canonical codes (MSB-first)
    int maxLength = 0;
    int symbolsUsed = 0;
    bool valid() const { return symbolsUsed > 0; }
    // Kraft sum; == 1 for a complete code (single-symbol code gives 0.5).
    double kraftSum() const;
    bool operator==(const HuffmanCode& o) const {
        return lengths == o.lengths && codes == o.codes;
    }
};
// Length-limited Huffman via package-merge (maxLength clamped 1..24;
// infeasible limits are raised to ceil(log2(symbols))).
HuffmanCode buildHuffman(const Bytes& data, int maxLength = 15);
// Canonical codes from lengths alone (nullopt when over-subscribed).
std::optional<HuffmanCode> huffmanFromLengths(
    const std::array<std::uint8_t, 256>& lengths);
// Compact text form of the length table ("sym:len,..."), parse is strict.
std::string huffmanLengthsToString(const HuffmanCode& code);
std::optional<HuffmanCode> huffmanLengthsFromString(const std::string& text);

struct BitStream {
    Bytes bytes;
    std::size_t bitCount = 0;
    bool operator==(const BitStream&) const = default;
};
BitStream huffmanEncode(const Bytes& data, const HuffmanCode& code);
// Decode exactly `symbolCount` symbols; nullopt on invalid code path or
// when the stream runs out early.
std::optional<Bytes> huffmanDecode(const BitStream& stream,
                                   const HuffmanCode& code,
                                   std::size_t symbolCount);

// ---- predictive row filters (PNG-style) -----------------------------------------------------
enum class RowFilter { None, Sub, Up, Average, Paeth };
std::string toString(RowFilter f);
std::optional<RowFilter> rowFilterFromString(const std::string& s);
// Paeth predictor (PNG spec): nearest of a (left), b (up), c (up-left).
int paethPredictor(int a, int b, int c);

struct FilteredImage {
    int width = 0, height = 0;
    int channels = 3;                  // bytes per pixel (bpp for Sub/Paeth)
    std::vector<RowFilter> filters;    // one per row
    Bytes data;                        // filtered bytes, height*width*channels
    bool valid() const {
        return width > 0 && height > 0 && channels > 0 &&
               filters.size() == std::size_t(height) &&
               data.size() == std::size_t(width) * std::size_t(height) *
                                  std::size_t(channels);
    }
    // Entropy of the filtered byte plane (bits/symbol).
    double entropy() const;
};
// fixedFilter >= 0 forces that RowFilter on every row; -1 = per-row choice
// minimising the sum of absolute signed filtered bytes.
FilteredImage filterImage(const ledvideo::Frame& f, int fixedFilter = -1,
                          int channels = 3);
std::optional<ledvideo::Frame> unfilterImage(const FilteredImage& img);

// ---- LZ77 -------------------------------------------------------------------------------------
struct LzToken {
    bool isMatch = false;
    std::uint8_t literal = 0; // when !isMatch
    int offset = 0;           // match: distance back, 1..window
    int length = 0;           // match: 3..258
    bool operator==(const LzToken&) const = default;
};
// Hash-chain match finder (3-byte hash, bounded chain walk). Deterministic.
std::vector<LzToken> lzCompress(const Bytes& data, int window = 32768,
                                int maxChain = 64);
// nullopt when a match reaches before the output start or is malformed.
std::optional<Bytes> lzDecompress(const std::vector<LzToken>& tokens);
// Packed form: flag byte 0 = literal follows; 1 = offset u16 LE + length
// byte (length-3). Round-trips exactly; nullopt on truncation.
Bytes lzTokensToBytes(const std::vector<LzToken>& tokens);
std::optional<std::vector<LzToken>> lzTokensFromBytes(const Bytes& packed);

// ---- suggest-only plan ----------------------------------------------------------------------------
enum class CompressionMethod { Raw, PackBits, Huffman, FilteredHuffman, Lz77 };
std::string toString(CompressionMethod m);
std::optional<CompressionMethod> compressionMethodFromString(const std::string& s);

struct CompressionPlan {
    std::size_t rawBytes = 0;
    std::size_t packBitsBytes = 0;
    std::size_t huffmanBytes = 0;        // payload + length-table text
    std::size_t filteredHuffmanBytes = 0;
    std::size_t lzBytes = 0;
    double entropyBits = 0;              // of the raw RGB plane
    double filteredEntropyBits = 0;
    CompressionMethod suggested = CompressionMethod::Raw;
    double ratio01 = 1;                  // suggested / raw (<= 1 when useful)
    std::string reason;
    bool operator==(const CompressionPlan&) const = default;
    std::string serialize() const;
    static std::optional<CompressionPlan> parse(const std::string& text);
};
// Actually runs every candidate on the frame's RGB plane and reports real
// sizes. Never writes or applies anything.
CompressionPlan suggestCompressionPlan(const ledvideo::Frame& f);

} // namespace lumen::media13
