// LUMEN audio9 — audio fingerprinting, alignment and cover similarity.
// Constellation-landmark hashing (anchor/target spectral-peak pairs) for
// duplicate detection and time-offset alignment between two recordings of
// the same material (e.g. FOH mix vs. desk recording), plus chroma-sequence
// DTW for transposition-tolerant similarity. Analysis only, no output.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio9 {

struct Landmark {
    std::uint32_t hash = 0;   // packed (anchor bin, target bin, dt frames)
    int frame = 0;            // anchor frame index
};

struct Fingerprint {
    bool valid = false;
    int sampleRate = 0;
    double durationSec = 0.0;
    double frameRate = 0.0;   // STFT frames per second
    std::size_t peakCount = 0;
    std::vector<Landmark> landmarks;
};

struct FingerprintOptions {
    int fftSize = 2048;
    int hop = 512;
    int peaksPerFrame = 4;    // strongest local maxima kept per frame
    int fanOut = 3;           // targets paired with each anchor
    int maxDeltaFrames = 32;  // target window after the anchor
    double minHz = 60.0;
    double maxHz = 8000.0;
    double peakFloorDb = -60.0;  // vs. loudest peak in the whole signal
};

Fingerprint computeFingerprint(std::span<const float> mono, int sampleRate,
                               FingerprintOptions opt = {});

struct MatchResult {
    bool valid = false;
    std::size_t matchedLandmarks = 0;
    double score01 = 0.0;        // matched / min(landmarks) (capped 1)
    double offsetSec = 0.0;      // b time - a time at the winning alignment
    int offsetFrames = 0;
    std::string verdict;         // "same-recording" | "likely-same" | "different"
    std::string reason;
};

// Offset-histogram voting: every equal-hash pair votes for (b.frame-a.frame);
// the winning bin is the alignment. Robust to a constant time shift and to
// level differences (peak picking is relative).
MatchResult matchFingerprints(const Fingerprint& a, const Fingerprint& b);

// ---- chroma-sequence similarity (cover / transposition tolerant) ----------
struct ChromaSequence {
    bool valid = false;
    double frameRate = 0.0;
    std::vector<std::vector<double>> frames;  // each 12 pitch classes, L1-norm
};
ChromaSequence chromaSequence(std::span<const float> mono, int sampleRate,
                              int fftSize = 4096, int hop = 1024);

struct SimilarityResult {
    bool valid = false;
    double distance = 0.0;      // mean per-step DTW cost in [0,2]
    double similarity01 = 0.0;  // exp(-2.5 * distance)
    int bestTransposition = 0;  // semitones b sits above a at the best match
    std::string verdict;        // "near-identical" | "similar" | "different"
};
// DTW over chroma frames, minimised over the 12 transpositions of b when
// allowTransposition is set (a cover in another key still matches).
SimilarityResult chromaSimilarity(const ChromaSequence& a, const ChromaSequence& b,
                                  bool allowTransposition = true);

std::string fingerprintJson(const Fingerprint& fp);
std::string matchJson(const MatchResult& m);
std::string explainMatch(const MatchResult& m);

} // namespace lumen::audio9
