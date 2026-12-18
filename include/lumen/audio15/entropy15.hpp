// LUMEN audio15 — entropy coding for show/audio data: canonical Huffman,
// Rice/Golomb, arithmetic coding and LZ77 tokenisation. In-memory only;
// nothing is written to disk or sent anywhere by this module.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio15 {

struct Bitstream15 {
    std::vector<std::uint8_t> bytes;  // MSB-first packing
    std::size_t bitLength = 0;
};

// Shannon entropy of the empirical symbol distribution, bits/symbol.
double shannonEntropyBits(std::span<const int> symbols);

struct HuffmanCode15 {
    int symbol = 0;
    std::uint32_t code = 0;  // right-aligned, `length` significant bits
    int length = 0;
};

struct HuffmanResult {
    bool valid = false;
    std::vector<HuffmanCode15> codes;  // canonical, sorted by symbol
    Bitstream15 stream;
    double bitsPerSymbol = 0.0;
    double entropyBits = 0.0;
    std::string diagnosticsJson;
};

// Canonical Huffman codes from the symbols' own frequencies, plus the
// encoded stream. A single distinct symbol gets a 1-bit code.
HuffmanResult huffmanEncode(std::span<const int> symbols);
// Decode exactly `count` symbols; returns empty on a truncated stream.
std::vector<int> huffmanDecode(const Bitstream15& stream,
                               const std::vector<HuffmanCode15>& codes,
                               std::size_t count);

// Rice coding of unsigned values with parameter k (quotient in unary,
// remainder in k bits). Optimal k ~= log2(mean). Zigzag helpers map
// signed residuals (e.g. LPC/delta errors) onto unsigned values.
Bitstream15 riceEncode(std::span<const std::uint32_t> values, int k);
std::vector<std::uint32_t> riceDecode(const Bitstream15& stream, int k,
                                      std::size_t count);
std::uint32_t zigzagEncode(std::int32_t v);
std::int32_t zigzagDecode(std::uint32_t v);
int optimalRiceK(std::span<const std::uint32_t> values);

struct ArithmeticResult {
    bool valid = false;
    std::vector<std::uint8_t> bytes;
    std::vector<std::uint32_t> frequencies;  // per symbol id 0..alphabet-1
    std::size_t symbolCount = 0;
    double bitsPerSymbol = 0.0;
    std::string diagnosticsJson;
};

// 16-bit Witten-Neal-Cleary arithmetic coding. Symbols must be in
// [0, alphabetSize); frequencies are taken from the data (stored in the
// result, as a real format would store them in a header) and scaled to
// a total <= 16384. Typically within a few bits of the entropy bound.
ArithmeticResult arithmeticEncode(std::span<const int> symbols,
                                  int alphabetSize);
std::vector<int> arithmeticDecode(const ArithmeticResult& r);

struct LzToken15 {
    int offset = 0;    // 0 = literal-only token
    int length = 0;    // match length (0 for literal-only)
    int literal = -1;  // following byte 0..255, or -1 at end of input
};

struct LzResult {
    bool valid = false;
    std::vector<LzToken15> tokens;
    std::size_t inputBytes = 0;
    // Rough packed size: literal 1 B, match token 3 B (offset+length).
    std::size_t estimatedBytes = 0;
    std::string diagnosticsJson;
};

// Greedy LZ77 over a sliding window (hash-chain-free brute force is fine
// at show-data sizes; window capped at 32768). Min match 3.
LzResult lz77Tokenize(std::span<const std::uint8_t> data,
                      int windowSize = 4096, int maxMatch = 258);
std::vector<std::uint8_t> lz77Detokenize(const std::vector<LzToken15>& tokens);

std::string explainHuffman(const HuffmanResult& r);
std::string explainArithmetic(const ArithmeticResult& r);
std::string explainLz(const LzResult& r);

}  // namespace lumen::audio15
