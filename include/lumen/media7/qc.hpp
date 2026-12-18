#pragma once
// LUMEN media7 — media QC / conformance depth: black & freeze segment
// detection over virtual frame sequences, letterbox/pillarbox and active-
// picture analysis, safe-area checks, clipping statistics, interlace comb
// scoring, duplicate-frame cadence classification (incl. 3:2-pulldown-like
// patterns) and an aggregate QC report with severity-ranked issues and
// suggest-only fixes. Engineering aid on caller-supplied virtual frames:
// not a broadcast compliance certification; no output is driven.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <vector>

namespace lumen::media7 {

struct FrameRange {
    int begin = 0, end = 0;  // inclusive frame indices
    [[nodiscard]] int length() const { return end - begin + 1; }
    bool operator==(const FrameRange&) const = default;
};
// Mean luma (0..1) of a frame; 0 for invalid.
double meanLuma(const ledvideo::Frame& f);
// Frames whose mean luma <= threshold01 (and near-black pixel fraction
// >= 0.98), merged into ranges of at least minFrames.
std::vector<FrameRange> detectBlackFrames(
    const std::vector<ledvideo::Frame>& frames, double threshold01 = 0.02,
    int minFrames = 1);
// Runs where consecutive frames differ by <= epsilon mean absolute luma
// (freeze / stuck frame), at least minFrames long.
std::vector<FrameRange> detectFreezeFrames(
    const std::vector<ledvideo::Frame>& frames, double epsilon = 0.001,
    int minFrames = 5);
// Indices of frames identical (checksum) to their predecessor.
std::vector<int> duplicateFrameIndices(
    const std::vector<ledvideo::Frame>& frames);

// ---- active picture / safe areas -------------------------------------------------
struct ActivePicture {
    ledvideo::RectI rect{};  // bounding box of non-black content
    int barTop = 0, barBottom = 0, barLeft = 0, barRight = 0;
    double activeAspect = 0;
    bool letterboxed = false, pillarboxed = false;
    bool allBlack = false;
};
ActivePicture analyzeActivePicture(const ledvideo::Frame& f,
                                   double blackThreshold01 = 0.02);
// Action-safe (93%) and title-safe (90% w / 80% h is legacy; here the
// common 90%/90% graphics-safe) rects for a raster.
ledvideo::RectI actionSafeRect(int width, int height);
ledvideo::RectI titleSafeRect(int width, int height);
// Fraction of non-black content pixels outside the given rect.
double contentOutsideFraction(const ledvideo::Frame& f, ledvideo::RectI rect,
                              double blackThreshold01 = 0.02);

// ---- clipping / comb ----------------------------------------------------------------
struct ClippingStats {
    double blackClip01 = 0;  // pixels with all channels <= 1
    double whiteClip01 = 0;  // pixels with any channel >= 254
    double channelClip01[3] = {0, 0, 0};
};
ClippingStats clippingStats(const ledvideo::Frame& f);
// Interlace comb estimate 0..1: energy of alternating-row differences
// relative to vertical gradient. Progressive content scores near 0.
double combScore(const ledvideo::Frame& f);

// ---- cadence classification ------------------------------------------------------------
enum class CadenceKind { Progressive, Duplicates, Pulldown32, Irregular };
std::string toString(CadenceKind k);
struct CadenceReport {
    CadenceKind kind = CadenceKind::Progressive;
    double duplicateRatio = 0;
    int periodFrames = 0;  // detected repeat period, 0 = none
    std::string note;
};
// Classifies a duplicate-flag sequence (true = same as previous frame).
// 3:2 pulldown at 60Hz from 24p shows 2 duplicates per 5 frames.
CadenceReport classifyCadence(const std::vector<bool>& isDuplicate);

// ---- aggregate report ---------------------------------------------------------------------
enum class QcSeverity { Info, Warning, Error };
std::string toString(QcSeverity s);
struct QcIssue {
    QcSeverity severity = QcSeverity::Info;
    std::string code;     // stable machine code, e.g. "black-segment"
    std::string message;
    std::string suggestion;  // suggest-only fix, never auto-applied
    int frameBegin = -1, frameEnd = -1;
};
struct QcSpec {
    int expectedWidth = 0, expectedHeight = 0;  // 0 = don't check
    double maxBlackSec = 2.0;
    double maxFreezeSec = 3.0;
    double maxWhiteClip01 = 0.05;
    double maxCombScore = 0.35;
    bool allowLetterbox = true;
    double fps = 25;
};
struct QcReport {
    bool pass = false;
    double score01 = 0;  // 1 = clean
    std::vector<QcIssue> issues;
    int framesChecked = 0;
    [[nodiscard]] int errors() const;
    [[nodiscard]] int warnings() const;
    [[nodiscard]] std::string summary() const;
};
QcReport runQc(const std::vector<ledvideo::Frame>& frames, const QcSpec& spec);
// Loudness conformance as a QC issue (nullopt when within tolerance).
std::optional<QcIssue> loudnessIssue(double integratedLufs, double truePeakDb,
                                     double targetLufs = -23,
                                     double toleranceLu = 1.0,
                                     double ceilingDbtp = -1.0);

} // namespace lumen::media7
