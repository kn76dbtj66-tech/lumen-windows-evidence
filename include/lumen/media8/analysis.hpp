#pragma once
// LUMEN media8 — content-analysis depth: luma histograms, frame/histogram
// distances, adaptive scene-cut detection + segmentation, keyframe
// selection (sharpness x diversity), dHash perceptual fingerprints with
// duplicate clustering, PSNR / SSIM-lite quality metrics, contact-sheet
// layout + rendering and thumbnail timestamp planning. Analysis of
// caller-supplied virtual frames only; nothing is decoded or displayed.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media8 {

// Normalized luma histogram (bins clamped 2..256, sums to 1; empty if invalid).
std::vector<double> lumaHistogram(const ledvideo::Frame& f, int bins = 32);
// Mean absolute per-channel difference 0..255; -1 on mismatch.
double meanAbsDifference(const ledvideo::Frame& a, const ledvideo::Frame& b);
// 1 - histogram intersection, 0 (identical) .. 1 (disjoint); -1 on invalid.
double histogramDistance(const ledvideo::Frame& a, const ledvideo::Frame& b,
                         int bins = 32);

// ---- scene cuts ------------------------------------------------------------------
struct SceneCut {
    std::size_t frameIndex = 0;  // first frame of the new scene
    double score01 = 0;          // combined difference score at the cut
    bool operator==(const SceneCut&) const = default;
};
// Score per adjacent pair (size = frames-1): 0.5*histDist + 0.5*MAD/255.
std::vector<double> sceneScores(const std::vector<ledvideo::Frame>& frames);
// Adaptive threshold: cut when score > max(minScore, mean + k*stddev) and at
// least minSceneLen frames since the previous cut. Deterministic.
std::vector<SceneCut> detectSceneCuts(const std::vector<ledvideo::Frame>& frames,
                                      double minScore = 0.35,
                                      std::size_t minSceneLen = 5,
                                      double sigmaK = 3.0);
struct Scene {
    std::size_t start = 0, end = 0;  // [start, end)
    std::size_t representative = 0;   // sharpest frame in the scene
    bool operator==(const Scene&) const = default;
};
std::vector<Scene> segmentScenes(const std::vector<ledvideo::Frame>& frames,
                                 const std::vector<SceneCut>& cuts);

// ---- keyframes ---------------------------------------------------------------------
// Greedy: repeatedly pick the frame maximizing sharpness01 * diversity
// (min histogram distance to already-picked), honouring minGap frames.
// Returns sorted indices, at most count.
std::vector<std::size_t> selectKeyframes(
    const std::vector<ledvideo::Frame>& frames, std::size_t count,
    std::size_t minGap = 1);

// ---- perceptual hash / duplicates ----------------------------------------------------
// 64-bit dHash: 9x8 luma gradient signs. 0 on invalid frame.
std::uint64_t perceptualHash(const ledvideo::Frame& f);
int hammingDistance(std::uint64_t a, std::uint64_t b);
// Groups (size>=2) of frame indices whose hashes are within maxDistance,
// transitively clustered. Groups sorted by first index.
std::vector<std::vector<std::size_t>> clusterDuplicates(
    const std::vector<ledvideo::Frame>& frames, int maxDistance = 6);
// Order-sensitive fingerprint of a sequence (FNV-1a over per-frame hashes).
std::uint64_t sequenceFingerprint(const std::vector<ledvideo::Frame>& frames);
std::string fingerprintHex(std::uint64_t v);  // 16 lowercase hex digits

// ---- quality metrics -------------------------------------------------------------------
// PSNR in dB over RGB; +inf (1e9 sentinel) when identical, -1 on mismatch.
double psnrDb(const ledvideo::Frame& a, const ledvideo::Frame& b);
// Global SSIM-lite on luma (single window), -1..1; -2 on mismatch.
double ssimLite(const ledvideo::Frame& a, const ledvideo::Frame& b);

// ---- contact sheet / thumbnails ----------------------------------------------------------
struct ContactSheet {
    int cols = 0, rows = 0, cellW = 0, cellH = 0, gapPx = 0;
    int sheetW = 0, sheetH = 0;
    std::vector<ledvideo::RectI> cells;  // one per item, row-major
};
// Choose cols so cells keep cellAspect inside maxW, then lay out count cells.
ContactSheet planContactSheet(std::size_t count, double cellAspect, int maxW,
                              int cellW, int gapPx = 4);
// Render frames into the planned cells (cover-fit), background fill.
ledvideo::Frame renderContactSheet(const std::vector<ledvideo::Frame>& frames,
                                   const ContactSheet& sheet,
                                   ledvideo::Pixel background = {17, 19, 24, 255});
// Evenly spaced thumbnail times, inset from both ends by inset01 of duration.
std::vector<double> thumbnailTimestamps(double durationSec, std::size_t count,
                                        double inset01 = 0.02);

} // namespace lumen::media8
