#pragma once
// LUMEN media16 — invisible watermarking, LSB payload embedding and
// steganalysis on virtual frames. Pure in-memory math: no file I/O, no
// decoder/encoder, no display/LED/DMX/network output. Watermark plans are
// suggest-only and never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media16 {

std::uint32_t watermarkCrc32(const std::vector<std::uint8_t>& data);
std::uint32_t watermarkCrc32(const std::uint8_t* data, std::size_t n);

enum class WatermarkMethod { Lsb, SpreadSpectrum };
std::string toString(WatermarkMethod m);
std::optional<WatermarkMethod> watermarkMethodFromString(const std::string& s);

struct LsbOptions {
    int bitsPerChannel = 1;      // 1..3, RGB channels (alpha untouched)
    std::uint32_t key = 0;       // 0 = sequential; else keyed permutation
    bool operator==(const LsbOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Payload capacity in bytes after the 12-byte header (magic/length/CRC).
std::size_t lsbCapacityBytes(const ledvideo::Frame& f, const LsbOptions& o);
// Embed payload with header+CRC. Nullopt if it does not fit / bad options.
std::optional<ledvideo::Frame> embedLsb(const ledvideo::Frame& f,
                                        const std::vector<std::uint8_t>& payload,
                                        const LsbOptions& o = {});
// Extract and verify (magic + length + CRC). Nullopt on any mismatch —
// a wrong key therefore fails cleanly instead of returning garbage.
std::optional<std::vector<std::uint8_t>> extractLsb(const ledvideo::Frame& f,
                                                    const LsbOptions& o = {});

// Image-quality cost of an embedding. PSNR in dB over RGB (inf if equal).
double framePsnrDb(const ledvideo::Frame& a, const ledvideo::Frame& b);
int frameMaxDelta(const ledvideo::Frame& a, const ledvideo::Frame& b);
double frameMeanAbsDelta(const ledvideo::Frame& a, const ledvideo::Frame& b);

// ---- spread-spectrum watermark ------------------------------------------------
// A keyed +/-1 pseudo-random sequence is added to luminance. Detection is
// by correlation, so it survives brightness shifts and moderate noise /
// quantization that destroy LSB payloads.
struct SpreadOptions {
    std::uint32_t key = 0x4C554D45u;  // "LUME"
    double strength = 6.0;            // luminance amplitude, 0.5..32
    bool operator==(const SpreadOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
std::optional<ledvideo::Frame> embedSpreadMark(const ledvideo::Frame& f,
                                               const SpreadOptions& o = {});
struct SpreadDetection {
    double correlation = 0;  // normalized, roughly strength/sigma scale
    double score = 0;        // 0..1 confidence the mark is present
    bool present = false;    // score >= 0.5
};
SpreadDetection detectSpreadMark(const ledvideo::Frame& f,
                                 const SpreadOptions& o = {});
// 32-bit message: pixels are partitioned by the key into 32 groups, each
// group carries one bit as the sign of its spread sequence.
std::optional<ledvideo::Frame> embedSpreadMessage(const ledvideo::Frame& f,
                                                  std::uint32_t message,
                                                  const SpreadOptions& o = {});
struct SpreadMessage {
    std::uint32_t message = 0;
    double meanConfidence = 0;  // 0..1 across the 32 bits
    int weakestBit = -1;
};
std::optional<SpreadMessage> extractSpreadMessage(const ledvideo::Frame& f,
                                                  const SpreadOptions& o = {});
// Minimum pixels for a spread message (each bit needs a usable group).
inline constexpr std::size_t kSpreadMessageMinPixels = 32 * 64;

// ---- attack simulation (for robustness checks, virtual frames only) -----------
ledvideo::Frame simulateBrightness(const ledvideo::Frame& f, double delta);
ledvideo::Frame simulateNoise(const ledvideo::Frame& f, double sigma,
                              std::uint32_t seed = 1);
ledvideo::Frame simulateQuantize(const ledvideo::Frame& f, int levels);
ledvideo::Frame simulateBlur3(const ledvideo::Frame& f);

struct RobustnessReport {
    double cleanScore = 0, brightnessScore = 0, noiseScore = 0;
    double quantizeScore = 0, blurScore = 0;
    bool survivesAll = false;
};
RobustnessReport spreadRobustness(const ledvideo::Frame& watermarked,
                                  const SpreadOptions& o = {});

// ---- steganalysis ---------------------------------------------------------------
struct StegStats {
    double chiSquare = 0;       // LSB pairs-of-values chi-square
    double suspicion = 0;       // 0..1 heuristic: near 0.5 pairs => embedded
    double lsbEntropy = 0;      // bits, 0..1 for the LSB plane
    double lsbOnesRatio = 0;
};
StegStats analyzeLsb(const ledvideo::Frame& f);

// Suggest-only plan.
struct WatermarkPlan {
    WatermarkMethod method = WatermarkMethod::SpreadSpectrum;
    std::size_t payloadBytes = 0;
    double strength = 6.0;
    int bitsPerChannel = 1;
    double expectedPsnrDb = 0;
    std::string rationale;
    bool operator==(const WatermarkPlan&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<WatermarkPlan> parse(const std::string& text);
};
// Robustness need -> spread-spectrum; large payload -> LSB (if it fits).
WatermarkPlan suggestWatermarkPlan(const ledvideo::Frame& f,
                                   std::size_t payloadBytes,
                                   bool robustnessNeeded);

}  // namespace lumen::media16
