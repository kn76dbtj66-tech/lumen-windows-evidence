#pragma once
// LUMEN media13 — fiducial markers & calibration targets: a binary square
// marker family (black border, 4x4 payload = 8-bit id + CRC-4 + fixed
// asymmetric orientation corners), dictionary Hamming analysis and greedy
// well-separated id selection, perspective rendering through a solved
// homography, quad detection + grid sampling + nearest-codeword decoding
// with error correction, checkerboard / dot-grid target generation and
// detection, overlays and a suggest-only calibration-target plan.
// Demo/virtual only: markers are rendered into caller frames and detected
// in caller frames — no camera, projector, display, LED, DMX or network
// output; plans are never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include "lumen/media13/edges.hpp" // PointD
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media13 {

// ---- marker codewords ------------------------------------------------------------------
// Payload layout (4x4, row-major). Corners are fixed orientation bits
// (TL=1, TR=0, BR=1, BL=0 read clockwise as 1,0,0,1 — distinct under every
// rotation); the other 12 cells carry id (8 bits, MSB first) then CRC-4.
// Bit i of the codeword = payload cell i (1 = white cell).
inline constexpr int kMarkerCells = 6;      // total incl. black border ring
inline constexpr int kMarkerPayload = 4;    // inner payload grid
inline constexpr int kMarkerMaxId = 255;
std::uint16_t markerCodeword(int id);       // id clamped 0..255
int markerCrc4(int id);                     // CRC-4 (poly x^4+x+1) of the id byte
bool markerCodewordValid(std::uint16_t codeword); // corners + CRC agree
// Hamming distance minimised over the 4 rotations of b.
int markerDistance(int idA, int idB);
// Minimum pairwise rotation-aware distance over ids 0..maxId (inclusive).
int markerDictionaryMinDistance(int maxId = kMarkerMaxId);
// Greedy largest subset of ids whose pairwise distance >= minDistance
// (deterministic, ascending scan; stops at `count` when count > 0).
std::vector<int> selectMarkerIds(int minDistance, int count = 0);

// Axis-aligned rendering: quietZoneCells of white around the marker.
ledvideo::Frame renderMarker(int id, int cellPx = 16, int quietZoneCells = 1);

// ---- homography --------------------------------------------------------------------------------
struct Homography {
    std::array<double, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1}; // row-major, m[8] ~ 1
    PointD apply(PointD p) const;
    std::optional<Homography> inverse() const;
    bool operator==(const Homography&) const = default;
    std::string serialize() const;
    static std::optional<Homography> parse(const std::string& text);
};
// Solve src[i] -> dst[i] (DLT, Gaussian elimination); nullopt when singular.
std::optional<Homography> solveHomography(const std::array<PointD, 4>& src,
                                          const std::array<PointD, 4>& dst);
// Warp `src` into a new canvas: dst pixel p samples src at H^-1(p)
// (bilinear, white outside). H maps src coordinates to dst coordinates.
ledvideo::Frame warpPerspective(const ledvideo::Frame& src, const Homography& h,
                               int dstWidth, int dstHeight,
                               ledvideo::Pixel outside = {255, 255, 255, 255});
// Render a marker whose outer square lands on `corners` (TL,TR,BR,BL) of a
// white canvas — the virtual-projector view used to test detection.
ledvideo::Frame renderMarkerPerspective(int id, int canvasWidth, int canvasHeight,
                                        const std::array<PointD, 4>& corners);

// ---- detection ------------------------------------------------------------------------------------
struct MarkerOptions {
    int threshold = -1;     // luma cut; -1 = Otsu
    int minAreaPx = 200;    // dark-component area floor
    int maxErrorBits = 2;   // nearest-codeword acceptance radius
    bool operator==(const MarkerOptions&) const = default;
    std::string serialize() const;
    static std::optional<MarkerOptions> parse(const std::string& text);
};
struct MarkerDetection {
    int id = -1;
    std::array<PointD, 4> corners{}; // TL,TR,BR,BL in marker orientation
    PointD center{};
    double rotationDeg = 0; // direction of marker +x axis in the frame
    double sizePx = 0;      // mean outer edge length
    int errorBits = 0;      // Hamming distance to the accepted codeword
    double confidence01 = 0;
    bool operator==(const MarkerDetection&) const = default;
};
// Detect markers: threshold -> dark components -> convex hull -> quad
// approximation -> homography grid sampling -> nearest codeword over all
// ids and rotations. Sorted by id. Border cells must sample dark.
std::vector<MarkerDetection> detectMarkers(const ledvideo::Frame& f,
                                           const MarkerOptions& opt = {});
ledvideo::Frame drawDetections(const ledvideo::Frame& base,
                               const std::vector<MarkerDetection>& detections,
                               ledvideo::Pixel color = {34, 211, 238, 255});

// ---- calibration targets ------------------------------------------------------------------------------
// Checkerboard with `cols` x `rows` squares (top-left dark), no quiet zone.
ledvideo::Frame renderCheckerboard(int cols, int rows, int cellPx);
// Inner-corner response map value at (x,y): |quadrant saddle template|
// normalised 0..1 over a window of half-size radius.
double checkerCornerScore(const ledvideo::Frame& f, int x, int y, int radius);
// Detect inner corners: score map + non-maximum suppression, returned
// row-major when a full (cols-1)x(rows-1) grid is found, else the raw
// peaks sorted by score. Sub-pixel refined by score centroid.
std::vector<PointD> detectCheckerCorners(const ledvideo::Frame& f, int cols,
                                         int rows, int cellPxHint = 0);

// Dot grid: dark discs on white, centres at cell centres.
ledvideo::Frame renderDotGrid(int cols, int rows, int cellPx, double dotRadiusFrac = 0.3);
// Detect dot centroids (dark components), clustered into rows, row-major.
std::vector<PointD> detectDotGrid(const ledvideo::Frame& f, int threshold = -1,
                                  int minAreaPx = 8);

// ---- suggest-only plan -------------------------------------------------------------------------------------
struct CalibrationPlan {
    int suggestedMarkerCellPx = 0;
    int suggestedMarkerCount = 0;
    std::vector<int> suggestedIds; // well-separated subset
    int checkerCols = 0, checkerRows = 0, checkerCellPx = 0;
    double coverage01 = 0; // fraction of frame the target set would cover
    double confidence01 = 0;
    std::string reason;
    bool operator==(const CalibrationPlan&) const = default;
    std::string serialize() const;
    static std::optional<CalibrationPlan> parse(const std::string& text);
};
// Size a marker set + checkerboard for a virtual canvas of the frame's
// size. Never applies anything.
CalibrationPlan suggestCalibrationPlan(const ledvideo::Frame& f,
                                       int markerCount = 8);

} // namespace lumen::media13
