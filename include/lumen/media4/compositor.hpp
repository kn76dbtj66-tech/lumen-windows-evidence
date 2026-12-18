#pragma once
// LUMEN media4 — CPU compositor depth: extended blend modes, affine layer
// transforms, chroma/luma keying, feather masks, lift/gamma/gain + HSL
// qualifier + tone-curve grading, colour-space / HDR transfer math, and
// scopes (histogram, waveform, vectorscope, clipping). Works on virtual
// ledvideo frames only: no GPU, capture device or physical output.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media4 {

using ledvideo::Frame;
using ledvideo::Pixel;

// ---- extended blending ------------------------------------------------------
enum class BlendX {
    Normal, Add, Multiply, Screen, Overlay, SoftLight, HardLight,
    Difference, Exclusion, Darken, Lighten, ColorDodge, ColorBurn,
    Hue, Saturation, Color, Luminosity
};
std::string toString(BlendX m);
std::optional<BlendX> blendXFromString(const std::string& s);
// Blend src over dst with layer opacity (src alpha also honoured).
Pixel blendPixelX(Pixel dst, Pixel src, double opacity, BlendX mode);

// ---- affine transform -------------------------------------------------------
// Maps destination UV -> source UV when sampling (inverse mapping), built
// from translate/rotate/scale about the canvas centre via fromTRS().
struct Affine2D {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0; // x'=a x+b y+e, y'=c x+d y+f
    [[nodiscard]] std::pair<double, double> apply(double x, double y) const {
        return {a * x + b * y + e, c * x + d * y + f};
    }
    [[nodiscard]] Affine2D compose(const Affine2D& inner) const; // this ∘ inner
    [[nodiscard]] std::optional<Affine2D> inverse() const;
    [[nodiscard]] double determinant() const { return a * d - b * c; }
    static Affine2D identity() { return {}; }
    static Affine2D translate(double tx, double ty);
    static Affine2D scale(double sx, double sy);
    static Affine2D rotateDeg(double deg);
    // Forward transform of layer content: scale/rotate about centre (0.5,0.5)
    // then translate by (tx,ty) in normalized canvas units.
    static Affine2D fromTRS(double tx, double ty, double scale, double rotationDeg);
};

// ---- keying -----------------------------------------------------------------
struct ChromaKey {
    Pixel keyColor{0, 255, 0, 255};
    double tolerance = 0.25;   // colour distance kept fully transparent
    double softness = 0.15;    // extra distance over which alpha ramps up
    double spillSuppress = 0.5;// 0..1 desaturate key-colour spill on edges
};
struct LumaKey {
    double low = 0.1, high = 0.9; // luminance window kept
    double softness = 0.1;
    bool invert = false;
};
// Return a copy with alpha keyed (RGB spill-suppressed for chroma).
Frame applyChromaKey(const Frame& src, const ChromaKey& key);
Frame applyLumaKey(const Frame& src, const LumaKey& key);
// Fraction of pixels keyed fully out (alpha==0) — key quality diagnostic.
double keyedOutShare(const Frame& keyed);

// ---- feather masks ----------------------------------------------------------
enum class MaskShapeX { Rect, Ellipse, LinearGradient, RadialGradient };
// Alpha mask frame (white = keep). Rect/ellipse are centred, sized by
// width/height in 0..1 canvas units, feathered by feather (0..0.5).
Frame makeFeatherMask(int w, int h, MaskShapeX shape, double width = 0.8,
                      double height = 0.8, double feather = 0.1,
                      double angleDeg = 0);
// Multiply frame alpha by mask luminance.
Frame applyMaskAlpha(const Frame& src, const Frame& mask);

// ---- colour grading ---------------------------------------------------------
struct LiftGammaGain {
    std::array<double, 3> lift{0, 0, 0};    // shadows, -0.5..0.5
    std::array<double, 3> gamma{1, 1, 1};   // midtones, 0.2..3
    std::array<double, 3> gain{1, 1, 1};    // highlights, 0..3
    [[nodiscard]] bool isIdentity() const;
};
struct HslQualifier {
    double hueCenterDeg = 0;   // 0..360
    double hueWidthDeg = 60;   // full width kept
    double hueSoftDeg = 20;
    double satMin = 0, satMax = 1, lumMin = 0, lumMax = 1;
    double softness = 0.1;
    // Correction applied only inside the qualified region.
    double hueShiftDeg = 0, satScale = 1, lumScale = 1;
};
// 256-entry tone LUT from control points (x,y in 0..1, monotone-ish).
class ToneCurve {
public:
    bool setPoints(std::vector<std::pair<double, double>> pts); // >=2, sorted
    [[nodiscard]] const std::array<std::uint8_t, 256>& lut() const { return lut_; }
    [[nodiscard]] double eval(double x) const;
    static ToneCurve identity();
    static ToneCurve sCurve(double strength); // 0..1 contrast S
    static ToneCurve filmic();                // soft highlight rolloff
private:
    std::vector<std::pair<double, double>> pts_{{0, 0}, {1, 1}};
    std::array<std::uint8_t, 256> lut_{};
    void rebuild();
};

Frame applyLiftGammaGain(const Frame& src, const LiftGammaGain& g);
Frame applyHslQualifier(const Frame& src, const HslQualifier& q);
Frame applyToneCurve(const Frame& src, const ToneCurve& curve);
// Saturation / temperature-tint quick grade.
Frame applyQuickGrade(const Frame& src, double saturation, double temperature,
                      double tint);

// ---- colour spaces & HDR transfer -------------------------------------------
enum class ColorSpace { Srgb, Rec709, Rec2020, LinearSrgb };
std::string toString(ColorSpace cs);
// Convert one pixel between spaces (matrix + transfer approximation).
Pixel convertColorSpace(Pixel p, ColorSpace from, ColorSpace to);
// PQ (ST 2084) and HLG transfer functions, normalized 0..1 both ways.
double pqEncode(double linear);   // linear 0..1 (=10000 nits) -> signal
double pqDecode(double signal);
double hlgEncode(double linear);
double hlgDecode(double signal);
// Tone mapping operators for HDR -> display range.
double tonemapReinhard(double x, double white = 4.0);
double tonemapAces(double x);
Frame tonemapFrame(const Frame& src, double exposure, bool useAces = true);

// ---- scopes & analysis ------------------------------------------------------
struct Histogram {
    std::array<std::uint64_t, 256> r{}, g{}, b{}, luma{};
    std::uint64_t peak = 0;
};
Histogram histogramOf(const Frame& f);

struct ScopeStats {
    double meanR = 0, meanG = 0, meanB = 0, meanLuma = 0; // 0..1
    double clipBlackShare = 0, clipWhiteShare = 0;         // luma <=2 / >=253
    double saturationMean = 0;
    Pixel averageColor{0, 0, 0, 255};
    bool broadcastLegal = true; // no channel outside 16..235 beyond tolerance
    double illegalShare = 0;
};
ScopeStats scopeStats(const Frame& f);
// Waveform: columns x rows density grid (row 0 = top/bright), normalized 0..1.
std::vector<std::vector<double>> waveform(const Frame& f, int columns = 64,
                                          int rows = 64);
// Vectorscope: size x size density grid over (Cb,Cr), normalized 0..1.
std::vector<std::vector<double>> vectorscope(const Frame& f, int size = 64);
// Mean absolute per-channel difference 0..1 (freeze / cut detection).
double frameDifference(const Frame& a, const Frame& b);
bool isFreezeFrame(const Frame& a, const Frame& b, double epsilon = 0.001);
bool isSceneCut(const Frame& a, const Frame& b, double threshold = 0.25);

// Safe-area / grid overlays drawn onto a copy (preview diagnostics only).
Frame drawSafeAreas(const Frame& src, double actionSafe = 0.05,
                    double titleSafe = 0.1);
Frame drawGrid(const Frame& src, int cols, int rows);

// ---- layer stack compositing ------------------------------------------------
struct CompLayer {
    Frame frame;
    double opacity = 1;
    BlendX blend = BlendX::Normal;
    Affine2D transform;                 // forward TRS of the content
    std::optional<ChromaKey> chromaKey;
    std::optional<LumaKey> lumaKey;
    std::optional<Frame> mask;          // alpha mask, any size
    std::optional<LiftGammaGain> grade;
    bool visible = true;
    std::string name;
};
struct CompositeStats {
    std::size_t layersDrawn = 0, layersSkipped = 0;
    double meanLuma = 0;
    std::uint64_t checksum = 0;
};
// Render bottom-to-top into a w x h canvas. Layers are sampled through the
// inverse of their forward transform; outside-source samples are transparent.
Frame composite(int w, int h, const std::vector<CompLayer>& layers,
                Pixel background = {0, 0, 0, 255},
                CompositeStats* stats = nullptr);

} // namespace lumen::media4
