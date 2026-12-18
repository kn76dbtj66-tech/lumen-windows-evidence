#pragma once
// LUMEN media15 — deconvolution & PSF depth: point-spread-function
// kernels (Gaussian / disk bokeh / motion / Airy / defocus ring),
// edge-aware convolution, Richardson-Lucy iterative deconvolution,
// Wiener deconvolution via an internal radix-2 FFT, step-edge blur
// estimation and a suggest-only deconvolution plan. Pure math on
// caller-supplied virtual frames: no camera, decoder, display,
// projector, LED, DMX or network output; plans are never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <vector>

namespace lumen::media15 {

// ---- kernels ----------------------------------------------------------------------
struct Kernel {
    int w = 0, h = 0;
    std::vector<double> v;  // row-major
    [[nodiscard]] bool valid() const {
        return w > 0 && h > 0 && v.size() == std::size_t(w) * std::size_t(h);
    }
    [[nodiscard]] double sum() const;
    // Copy scaled to unit sum (zero-sum kernels return unchanged).
    [[nodiscard]] Kernel normalized() const;
    // 180-degree rotation (the correlation/convolution adjoint).
    [[nodiscard]] Kernel flipped() const;
    [[nodiscard]] double at(int x, int y) const;  // 0 outside
    bool operator==(const Kernel&) const = default;
};

enum class PsfKind { Gaussian, Disk, Motion, Airy, Ring };
std::string toString(PsfKind k);
std::optional<PsfKind> psfKindFromString(const std::string& s);

// Build a unit-sum PSF. `size` is forced odd and clamped 1..129.
// `param` meaning per kind: Gaussian sigma px, Disk radius px,
// Motion length px, Airy first-zero radius px, Ring radius px.
// `angleDeg` orients Motion (0 = horizontal, clockwise, y down).
Kernel makePsf(PsfKind kind, int size, double param, double angleDeg = 0.0);
// Smallest odd size covering a PSF of the given parameter (for planning).
int suggestedPsfSize(PsfKind kind, double param);

// ---- convolution --------------------------------------------------------------------
enum class ConvEdge { Clamp, Wrap, Mirror, Zero };
std::string toString(ConvEdge e);
std::optional<ConvEdge> convEdgeFromString(const std::string& s);

// Per-channel (RGB) convolution, alpha copied through. The kernel is
// applied as-is (not renormalized). Invalid input -> invalid frame.
ledvideo::Frame convolve(const ledvideo::Frame& f, const Kernel& k,
                         ConvEdge edge = ConvEdge::Clamp);
// Separable Gaussian blur convenience (sigma px, clamp edges).
ledvideo::Frame gaussianBlur(const ledvideo::Frame& f, double sigmaPx);

// ---- deconvolution --------------------------------------------------------------------
enum class DeconvMethod { RichardsonLucy, Wiener };
std::string toString(DeconvMethod m);
std::optional<DeconvMethod> deconvMethodFromString(const std::string& s);

// Richardson-Lucy: multiplicative EM iterations, positivity preserving.
// `damping` 0..1 blends each update toward the previous estimate
// (0 = classic RL). Iterations clamped 1..500. Alpha copied through.
// The PSF is normalized internally; a zero/negative-sum PSF is rejected.
ledvideo::Frame richardsonLucy(const ledvideo::Frame& f, const Kernel& psf,
                               int iterations = 20, double damping = 0.0);
// Wiener deconvolution in the frequency domain. The frame is padded to
// the next power of two per axis, so wrap-around ringing can appear at
// borders (documented, not hidden). `nsr` is the noise-to-signal power
// ratio (>0; larger = more regularized / less sharpening).
ledvideo::Frame wienerDeconvolve(const ledvideo::Frame& f, const Kernel& psf,
                                 double nsr = 0.001);

// ---- blur estimation --------------------------------------------------------------------
// Gaussian sigma from a 1D step-edge profile via the 10-90% rise width
// (rise = 2.563 * sigma). Nullopt when no clear step is present.
std::optional<double> estimateSigmaFromEdgeProfile(
    const std::vector<double>& profile);
// Scan a frame for the strongest vertical step edge (column-mean luma
// profile) and estimate its blur sigma. Nullopt when the frame is flat.
std::optional<double> estimateFrameBlurSigma(const ledvideo::Frame& f);
// Sharpness proxy: mean |Laplacian| / (mean |gradient| + eps). Higher =
// sharper. 0 for invalid/flat frames. Comparable only within a scene.
double blurMetric(const ledvideo::Frame& f);

// ---- suggest-only plan --------------------------------------------------------------------
struct DeconvPlan {
    DeconvMethod method = DeconvMethod::RichardsonLucy;
    PsfKind psfKind = PsfKind::Gaussian;
    int psfSize = 9;
    double psfParam = 1.5;    // sigma / radius / length per kind
    double angleDeg = 0.0;
    int iterations = 20;      // Richardson-Lucy
    double nsr = 0.001;       // Wiener
    double estimatedSigma = 0.0;  // 0 = unknown
    double megaOps = 0.0;
    std::string rationale;
    std::vector<std::string> warnings;
    bool operator==(const DeconvPlan&) const = default;
};
// Suggests a plan from frame size and (optional) measured blur sigma.
// Never applied automatically.
DeconvPlan suggestDeconvPlan(int frameW, int frameH, double estimatedSigma,
                             bool noiseSensitive = false);
std::string serializeDeconvPlan(const DeconvPlan& p);
std::optional<DeconvPlan> parseDeconvPlan(const std::string& s);

}  // namespace lumen::media15
