#pragma once
// LUMEN media12 — feature depth: Harris / Shi-Tomasi corner response,
// FAST-9 segment test, non-maximum suppression with sub-pixel refinement,
// intensity-centroid orientation, rotation-steered BRIEF-style binary
// descriptors, Hamming matching with Lowe ratio + cross-check, and
// deterministic RANSAC affine/homography estimation from matches.
// Pure math on caller-supplied virtual frames: no camera/PTZ, capture,
// display, projector, LED, DMX or network output; estimated transforms
// are values for the operator, never auto-applied to a rig.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media12 {

struct Keypoint {
    double x = 0, y = 0;     // px, sub-pixel after refinement
    double response = 0;     // detector response (higher = stronger)
    double angleDeg = 0;     // intensity-centroid orientation, -180..180
    int octave = 0;          // pyramid level it was found at (0 = full res)
    bool operator==(const Keypoint&) const = default;
    std::string serialize() const;
    static std::optional<Keypoint> parse(const std::string& text);
};

enum class DetectorKind { Harris, ShiTomasi, Fast };
std::string toString(DetectorKind k);
std::optional<DetectorKind> detectorFromString(const std::string& s);

struct DetectorOptions {
    DetectorKind kind = DetectorKind::Harris;
    int maxKeypoints = 500;      // clamped 1..10000, strongest kept
    double quality01 = 0.01;     // keep response >= quality * maxResponse
    int minDistancePx = 4;       // NMS radius, clamped 1..64
    int borderPx = 8;            // exclusion border (descriptor support)
    double harrisK = 0.04;       // Harris free parameter, clamped 0.01..0.2
    int fastThreshold = 20;      // FAST luma threshold, clamped 1..128
    bool refineSubpixel = true;  // quadratic peak fit on the response map
    bool computeOrientation = true;
    bool operator==(const DetectorOptions&) const = default;
    std::string serialize() const;
    static std::optional<DetectorOptions> parse(const std::string& text);
};

// Corner response map (Harris R or Shi-Tomasi min-eigenvalue), row-major,
// same size as the frame; empty on invalid. FAST has no dense response:
// returns the FAST score map (max threshold margin) instead.
std::vector<double> cornerResponse(const ledvideo::Frame& f,
                                   const DetectorOptions& opt = {});
// Detect keypoints: response + NMS + (optional) sub-pixel + orientation.
// Sorted by descending response. Deterministic for identical input.
std::vector<Keypoint> detectKeypoints(const ledvideo::Frame& f,
                                      const DetectorOptions& opt = {});
// Multi-scale: detect on a 2x-downsampled pyramid (levels clamped 1..5),
// coordinates mapped back to full resolution, octave tagged.
std::vector<Keypoint> detectKeypointsPyramid(const ledvideo::Frame& f,
                                             const DetectorOptions& opt = {},
                                             int levels = 3);

// ---- binary descriptors ---------------------------------------------------------
// 256-bit steered BRIEF: fixed deterministic sampling pattern rotated by
// the keypoint orientation, compared on box-smoothed luma.
struct Descriptor {
    std::array<std::uint64_t, 4> bits{0, 0, 0, 0};
    bool operator==(const Descriptor&) const = default;
    std::string serialize() const; // 64 hex chars
    static std::optional<Descriptor> parse(const std::string& text);
};
int hammingDistance(const Descriptor& a, const Descriptor& b);
// One descriptor per keypoint (same order); keypoints too close to the
// border still get a descriptor from clamped samples.
std::vector<Descriptor> describeKeypoints(const ledvideo::Frame& f,
                                          const std::vector<Keypoint>& kps);

// ---- matching ---------------------------------------------------------------------
struct Match {
    int queryIdx = -1, trainIdx = -1;
    int distance = 0;        // Hamming distance 0..256
    double ratio = 1;        // best / second-best distance, 0..1
    bool operator==(const Match&) const = default;
};
struct MatchOptions {
    double maxRatio = 0.8;   // Lowe ratio test, clamped 0.1..1
    int maxDistance = 96;    // absolute Hamming cap, clamped 0..256
    bool crossCheck = true;  // mutual-best only
    bool operator==(const MatchOptions&) const = default;
};
// Brute-force matching, sorted by ascending distance.
std::vector<Match> matchDescriptors(const std::vector<Descriptor>& query,
                                    const std::vector<Descriptor>& train,
                                    const MatchOptions& opt = {});

// ---- geometric verification (deterministic RANSAC) ---------------------------------
struct Affine2D {
    double a = 1, b = 0, tx = 0, c = 0, d = 1, ty = 0; // [a b tx; c d ty]
    bool operator==(const Affine2D&) const = default;
    std::pair<double, double> apply(double x, double y) const {
        return {a * x + b * y + tx, c * x + d * y + ty};
    }
    double determinant() const { return a * d - b * c; }
    std::optional<Affine2D> inverse() const;
    std::string serialize() const;
    static std::optional<Affine2D> parse(const std::string& text);
};
struct Homography {
    std::array<double, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1}; // row-major
    bool operator==(const Homography&) const = default;
    std::pair<double, double> apply(double x, double y) const;
    std::string serialize() const;
    static std::optional<Homography> parse(const std::string& text);
};
struct RansacResult {
    bool valid = false;
    Affine2D affine{};
    Homography homography{};
    std::vector<int> inliers;   // indices into matches
    double inlierRatio01 = 0;
    double meanInlierErrorPx = 0;
    int iterationsUsed = 0;
};
// Estimate query->train transform from matched keypoints. Fixed-seed
// sampling: same input -> same output. Needs >= 3 (affine) / >= 4
// (homography) matches; invalid result otherwise.
RansacResult estimateAffineRansac(const std::vector<Keypoint>& query,
                                  const std::vector<Keypoint>& train,
                                  const std::vector<Match>& matches,
                                  double maxErrorPx = 3.0, int maxIterations = 500);
RansacResult estimateHomographyRansac(const std::vector<Keypoint>& query,
                                      const std::vector<Keypoint>& train,
                                      const std::vector<Match>& matches,
                                      double maxErrorPx = 3.0, int maxIterations = 1000);

// Overlay: circles + orientation ticks at keypoints (virtual preview only).
ledvideo::Frame drawKeypoints(const ledvideo::Frame& f,
                              const std::vector<Keypoint>& kps, int radiusPx = 4);
// Side-by-side match preview with connecting lines (virtual preview only).
ledvideo::Frame drawMatches(const ledvideo::Frame& left, const ledvideo::Frame& right,
                            const std::vector<Keypoint>& lk,
                            const std::vector<Keypoint>& rk,
                            const std::vector<Match>& matches);

} // namespace lumen::media12
