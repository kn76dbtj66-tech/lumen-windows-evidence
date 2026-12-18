// LUMEN audio22 — algebraic coding-theory previews for protecting
// show/feature data: GF(256) arithmetic, an evaluation-form (generalised)
// Reed-Solomon code with Berlekamp-Welch error+erasure decoding,
// Hamming(7,4) extended to SECDED(8,4), a rate-1/2 K=3 convolutional code
// with hard-decision trellis (Viterbi) decoding, and BSC capacity maths.
// audio13 had CRC-32 + single-erasure XOR FEC and audio14 HMM Viterbi;
// no algebraic error-correcting code existed before. Pure in-process maths
// on caller bytes: nothing is transmitted, captured or output.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::audio22 {

using Bytes22 = std::vector<std::uint8_t>;

// ---- GF(256), primitive polynomial x^8+x^4+x^3+x^2+1 (0x11d), generator 2 --
std::uint8_t gfMul22(std::uint8_t a, std::uint8_t b);
std::uint8_t gfDiv22(std::uint8_t a, std::uint8_t b);  // b==0 -> 0 (guard)
std::uint8_t gfInv22(std::uint8_t a);                  // a==0 -> 0 (guard)
std::uint8_t gfPow22(std::uint8_t a, int e);           // e may be negative

// ---- Reed-Solomon (evaluation form, systematic) ------------------------------
// Data bytes are values of a degree<k polynomial P at points 2^0..2^(k-1);
// parity bytes are P at 2^k..2^(n-1). This is a generalised RS code with
// minimum distance nsym+1, but the point set/layout is NOT the conventional
// generator-polynomial layout of QR/CD codes — not interoperable with them.
Bytes22 rsEncode22(const Bytes22& data, int nsym);  // empty on invalid
bool rsCheck22(const Bytes22& codeword, int nsym);  // systematic re-encode

struct RsDecode22 {
    Bytes22 data;
    bool ok = false;
    int errorsCorrected = 0;  // non-erased positions changed
    int erasures = 0;
};
// Corrects any combination with 2*errors + erasures <= nsym
// (Berlekamp-Welch, verified by re-encoding). Beyond that radius it may
// fail (ok=false) or, as with any bounded-distance decoder, miscorrect.
RsDecode22 rsDecode22(const Bytes22& codeword, int nsym,
                      const std::vector<int>& erasurePos = {});

// ---- Hamming(7,4) + overall parity = SECDED(8,4) -----------------------------
// Bit i of the code byte is position i+1; data bits (LSB first) sit at
// positions 3,5,6,7, parity at 1,2,4, overall parity at position 8.
std::uint8_t hammingEncode22(int nibble);  // low 4 bits used
enum class HammingStatus22 { Clean, Corrected, DoubleError };
struct HammingDecode22 {
    int data = 0;  // recovered nibble (meaningless on DoubleError)
    HammingStatus22 status = HammingStatus22::DoubleError;
    int errorPos = 0;  // 1..8 corrected position, 0 if none/uncorrectable
};
HammingDecode22 hammingDecode22(std::uint8_t code);

// ---- Convolutional code, rate 1/2, K=3, generators 111 / 101 -----------------
// Two zero tail bits flush the register, so encode emits 2*(n+2) bits.
std::vector<int> convEncode22(const std::vector<int>& bits);
struct ConvDecode22 {
    std::vector<int> bits;  // data bits, tail stripped
    int metric = 0;         // Hamming distance of the chosen path
    bool valid = false;
};
// Hard-decision Viterbi over the 4-state trellis (distinct from audio14's
// HMM Viterbi: this trellis is the code's shift register).
ConvDecode22 convDecode22(const std::vector<int>& received);

// ---- Distances / channel maths ------------------------------------------------
int hammingDistance22(const Bytes22& a, const Bytes22& b);  // bits; -1 mismatch
int bitDistance22(const std::vector<int>& a, const std::vector<int>& b);
double binaryEntropy22(double p);   // bits; NaN outside [0,1]
double bscCapacity22(double p);     // 1 - H(p) bits/use; NaN outside [0,1]
double codeRate22(int k, int n);    // k/n; NaN on invalid

std::string codeJson22(const RsDecode22& r, int nsym);
std::string codeExplain22();

}  // namespace lumen::audio22
