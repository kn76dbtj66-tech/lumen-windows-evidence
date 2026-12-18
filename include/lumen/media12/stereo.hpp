#pragma once
// LUMEN media12 — stereo depth depth: dense block-matching disparity
// (SAD / SSD / ZNCC costs, winner-take-all, parabolic sub-pixel peak,
// left-right consistency, uniqueness confidence, median + hole fill),
// metric depth from disparity, point-cloud back-projection, disparity
// colourisation and a suggest-only stereo-rig plan. Pure math on
// caller-supplied virtual frames: no camera, capture, display,
// projector, LED, DMX or network output; plans are never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <vector>

namespace lumen::media12 {

enum class MatchCost { Sad, Ssd, Zncc };
std::string toString(MatchCost c);
std::optional<MatchCost> matchCostFromString(const std::string& s);

struct StereoOptions {
    int minDisparity = 0;    // px, clamped -256..256
    int maxDisparity = 64;   // px, > minDisparity, span clamped <= 512
    int blockRadius = 3;     // window half-size, clamped 1..8
    MatchCost cost = MatchCost::Sad;
    bool subpixel = true;    // parabolic refinement of the cost peak
    bool leftRightCheck = true;
    double lrTolerancePx = 1.0;
    double minUniqueness01 = 0.0; // reject ambiguous minima below this
    bool operator==(const StereoOptions&) const = default;
    std::string serialize() const;
    static std::optional<StereoOptions> parse(const std::string& text);
};

struct DisparityMap {
    int width = 0, height = 0;
    std::vector<double> disparity;  // px; NaN-free, valid[] gates use
    std::vector<double> confidence; // 0..1 uniqueness confidence
    std::vector<char> valid;
    bool ok() const {
        return width > 0 && height > 0 &&
               disparity.size() == std::size_t(width) * std::size_t(height) &&
               confidence.size() == disparity.size() &&
               valid.size() == disparity.size();
    }
    double at(int x, int y) const;        // 0 when invalid/outside
    bool isValid(int x, int y) const;
    double validFraction() const;         // 0..1
    double meanConfidence() const;        // over valid pixels
};
// Dense disparity of `left` w.r.t. `right`: a left pixel (x,y) matches
// right at (x - disparity, y). Same size required, else empty map.
DisparityMap computeDisparity(const ledvideo::Frame& left,
                              const ledvideo::Frame& right,
                              const StereoOptions& opt = {});
// 3x3 median over valid neighbours (invalid pixels stay invalid).
DisparityMap medianFilterDisparity(const DisparityMap& d);
// Fill invalid pixels by iterative neighbour averaging (scanline
// propagation); filled confidence is halved. No-op when nothing valid.
DisparityMap fillDisparityHoles(const DisparityMap& d);
// Turbo-like false colour (near = warm), invalid = black.
ledvideo::Frame colorizeDisparity(const DisparityMap& d, double minD, double maxD);

// ---- metric depth ------------------------------------------------------------------
struct StereoCalibration {
    double focalPx = 800;    // focal length in px, > 0
    double baselineM = 0.12; // camera separation in metres, > 0
    double cx = -1, cy = -1; // principal point; <0 = frame centre
    bool operator==(const StereoCalibration&) const = default;
    bool valid() const { return focalPx > 0 && baselineM > 0; }
    std::string serialize() const;
    static std::optional<StereoCalibration> parse(const std::string& text);
};
// Z = f*B/d for disparity d > 0.25px; 0 where invalid/too small.
std::vector<double> depthFromDisparity(const DisparityMap& d,
                                       const StereoCalibration& cal);
struct Point3D { double x = 0, y = 0, z = 0; std::uint8_t r = 0, g = 0, b = 0; };
// Back-project valid disparity pixels (stride subsampling, z in metres,
// camera at origin looking +Z, x right, y down). Colour from `left`.
std::vector<Point3D> backProject(const DisparityMap& d, const ledvideo::Frame& left,
                                 const StereoCalibration& cal, int stride = 1,
                                 double maxDepthM = 0); // 0 = unlimited
// ASCII PLY serialisation of a point cloud (text only, no file I/O).
std::string pointsToPly(const std::vector<Point3D>& pts);

// ---- suggest-only rig plan ------------------------------------------------------------
struct StereoPlan {
    int suggestedMaxDisparity = 0;
    double expectedValidFraction01 = 0;
    double meanDisparityPx = 0;
    double nearDepthM = 0, farDepthM = 0; // at the measured disparity range
    bool rectificationSuspect = false;    // vertical mismatch proxy high
    double confidence01 = 0;
    std::string reason;
    bool operator==(const StereoPlan&) const = default;
    std::string serialize() const;
    static std::optional<StereoPlan> parse(const std::string& text);
};
// Measure a pair (coarse disparity sweep + vertical-shift proxy) and
// propose settings. Never applies anything.
StereoPlan suggestStereoPlan(const ledvideo::Frame& left, const ledvideo::Frame& right,
                             const StereoCalibration& cal = {});

} // namespace lumen::media12
