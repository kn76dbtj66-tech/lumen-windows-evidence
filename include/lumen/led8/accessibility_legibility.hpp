#pragma once
// LUMEN led8 accessibility & legibility depth: can everyone in the room
// actually read and distinguish what is on the wall?
// Planning/preview only, demo mode (see common.hpp). Contrast ratios use
// the WCAG relative-luminance formula as planning guidance; the
// colour-vision simulation is a simplified fixed-matrix model, NOT a
// medical model or a standards certification; text-size figures are
// angular-size planning estimates, not a substitute for testing with the
// real audience at the real distance.
#include "lumen/led8/common.hpp"

namespace lumen::led8 {

// sRGB colour, channels in [0,1] (clamped on use).
struct Rgb {
    double r = 0.0, g = 0.0, b = 0.0;
    bool operator==(const Rgb&) const = default;
};

// --------------------------------------------------------------- contrast
double srgbToLinear(double c);          // one channel, clamped to [0,1]
double relativeLuminance(const Rgb& c); // WCAG: 0.2126R+0.7152G+0.0722B (linear)
// Contrast ratio in [1,21]; symmetric in its arguments.
double contrastRatio(const Rgb& a, const Rgb& b);

enum class ContrastLevel { Aa, Aaa };
// WCAG planning thresholds: AA 4.5 (3.0 large text), AAA 7.0 (4.5 large).
double requiredContrast(ContrastLevel level, bool largeText);
bool meetsContrast(double ratio, ContrastLevel level, bool largeText);

// Foreground luminance that would just reach `ratio` against a background
// of luminance `bgLuminance`, going lighter (`lighter=true`) or darker.
// nullopt when that direction cannot reach the ratio (would need
// luminance outside [0,1]) or inputs are invalid.
std::optional<double> luminanceForContrast(double bgLuminance, double ratio,
                                           bool lighter);

// ------------------------------------------- colour-vision deficiency (CVD)
enum class Vision {
    Normal,
    Protanopia,    // no L cones (red-blind)
    Deuteranopia,  // no M cones (green-blind)
    Tritanopia,    // no S cones (blue-blind)
    Achromatopsia  // no colour vision (planning worst case)
};
const char* toString(Vision v);
// Simplified simulation: fixed 3x3 matrix in sRGB space (widely used
// planning matrices for the dichromacies; achromatopsia = Rec.601 luma).
// Result clamped to [0,1]. Normal returns the input (clamped).
Rgb simulateVision(const Rgb& c, Vision v);
// Euclidean distance in linear RGB, in [0, sqrt(3)]. Planning metric for
// "can these two colours be told apart", not a perceptual Delta-E.
double colourDistance(const Rgb& a, const Rgb& b);

struct NamedColour {
    std::string id;
    Rgb colour;
};
struct PaletteReport {
    // Minimum pairwise distance per vision, indexed like `visions`.
    std::vector<Vision> visions;
    std::vector<double> minDistance;
    std::string worstPairA, worstPairB;  // closest pair under worst vision
    Vision worstVision = Vision::Normal;
    double worstDistance = 0.0;
    std::size_t confusablePairs = 0;  // (pair, vision) below threshold
    bool allDistinguishable = false;  // no confusable pair under any vision
    IssueList issues;
};
// Checks every pair under Normal + the three dichromacies + achromatopsia.
// `threshold` is the minimum acceptable linear-RGB distance (planning
// default 0.15). Duplicate/empty ids are reported and excluded.
PaletteReport evaluatePalette(const std::vector<NamedColour>& colours,
                              double threshold = 0.15);

// ------------------------------------------------------------ text sizing
// Angular size of an object of `heightM` at `distanceM`, in degrees.
// 0 on invalid input.
double angularSizeDeg(double heightM, double distanceM);
double angularSizeArcmin(double heightM, double distanceM);
// Cap height needed so text subtends `arcmin` at `distanceM`.
// (20/20 acuity resolves a 5-arcmin letter; comfortable signage reading
// wants several times that -- the caller picks the planning figure.)
double requiredCapHeightM(double distanceM, double arcmin);
// Furthest distance at which `capHeightM` still subtends `arcmin`.
double maxViewingDistanceM(double capHeightM, double arcmin);
// Pixels spanned by a physical height at a given pixel pitch.
double pixelsForHeight(double heightM, double pixelPitchMm);
// Font size (px, em) for a cap height in px; capHeightRatio is the
// typeface's cap-height / em ratio (planning default 0.7).
double fontPxForCapPx(double capPx, double capHeightRatio = 0.7);

struct TextSpec {
    double distanceM = 10.0;        // furthest viewer to serve
    double capHeightM = 0.10;       // planned cap height on the wall
    double pixelPitchMm = 3.9;
    double minArcmin = 15.0;        // planning legibility threshold
    double minCapPx = 8.0;          // below this glyphs rasterise poorly
    Rgb foreground{1.0, 1.0, 1.0};
    Rgb background{0.0, 0.0, 0.0};
    bool largeText = true;          // wall text is normally "large"
};
struct TextReport {
    double angularArcmin = 0.0;
    double requiredCapHeightM = 0.0;
    double maxDistanceM = 0.0;
    double capHeightPx = 0.0;
    double fontPx = 0.0;
    double contrast = 1.0;
    bool sizeOk = false;
    bool rasterOk = false;
    bool contrastAa = false;
    bool contrastAaa = false;
    bool legible = false;  // sizeOk && rasterOk && contrastAa
    IssueList issues;
};
TextReport evaluateText(const TextSpec& spec);

// How many characters fit one line: average glyph advance is planned at
// `advanceRatio` of the font size (0.55 is a typical sans planning figure).
int charactersPerLine(double wallWidthM, double fontSizeM,
                      double advanceRatio = 0.55);
// Lines that fit a wall height at a line-height multiple of the font size.
int linesPerWall(double wallHeightM, double fontSizeM,
                 double lineHeightRatio = 1.25);

// ---------------------------------------------------------------- captions
// Character count for reading-speed purposes: UTF-8 code points,
// whitespace excluded (spaces are not read letter by letter).
std::size_t captionCharCount(const std::string& text);
// Seconds a caption must stay up at a reading speed in chars/second
// (broadcast planning figures are roughly 15-20 cps for adults).
double captionDwellSec(const std::string& text, double charsPerSec = 17.0);

struct CaptionCue {
    std::string id;
    double startSec = 0.0;
    double endSec = 0.0;
    std::string text;
};
struct CaptionReport {
    std::size_t cueCount = 0;
    double worstCharsPerSec = 0.0;
    std::string worstCueId;
    std::size_t tooFastCues = 0;
    std::size_t overlappingCues = 0;  // starts before previous cue ends
    double compliantFraction = 0.0;   // cues within speed + no overlap
    IssueList issues;
};
// Cues are checked in start-time order (input order breaks ties);
// out-of-order input is reported, not silently re-sorted away.
CaptionReport evaluateCaptions(const std::vector<CaptionCue>& cues,
                               double maxCharsPerSec = 20.0,
                               double minDwellSec = 1.0);

// -------------------------------------------------------------- safe areas
struct RectD {
    double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
    bool operator==(const RectD&) const = default;
};
// Inset rectangle for a margin fraction of each dimension (title-safe is
// commonly planned at 5%, action-safe at 3.5%). Zero rect on bad input.
RectD safeArea(double width, double height, double marginFraction);
bool rectInside(const RectD& inner, const RectD& outer);

// ------------------------------------------------------------------ export
std::string accessibilityCsv(const PaletteReport& palette,
                             const TextReport& text,
                             const CaptionReport& captions);
std::string accessibilityJson(const PaletteReport& palette,
                              const TextReport& text,
                              const CaptionReport& captions);
std::string accessibilityReportText(const PaletteReport& palette,
                                    const TextReport& text,
                                    const CaptionReport& captions);
// AI hook (read/suggest/explain only).
std::string explainAccessibility(const PaletteReport& palette,
                                 const TextReport& text,
                                 const CaptionReport& captions);

}  // namespace lumen::led8
