#pragma once
// HDR transfer, tone mapping, APL power limiting and PQ quantisation
// (demo-mode planning arithmetic). PQ is the exact SMPTE ST 2084 EOTF and
// its inverse; HLG is the BT.2100 inverse OETF with the achromatic OOTF
// simplification documented below. Nothing is rendered or output.
#include "lumen/led10/common.hpp"

namespace lumen::led10 {

// ---- transfer functions (invalid/non-finite input -> 0, inputs clamped) --
// ST 2084 PQ: signal 0..1 -> absolute luminance 0..10000 cd/m2 (nits).
double pqEotfNits(double signal01);
// Inverse PQ: nits (clamped 0..10000) -> signal 0..1.
double pqInverseSignal(double nits);
// BT.2100 HLG inverse OETF: signal 0..1 -> scene-linear 0..1
// (E = r^2/3 for r <= 1/2, else (exp((r-c)/a)+b)/12).
double hlgSceneLinear(double signal01);
// Achromatic HLG display luminance: peak * scene^gamma (the BT.2100 OOTF
// Fd = Lw * Ys^(gamma-1) * E collapses to this when E == Ys). gamma is
// typically 1.2 for a 1000-nit reference; invalid peak/gamma -> 0.
double hlgDisplayNits(double signal01, double peakNits, double gamma = 1.2);
double gammaDecode(double signal01, double gamma);   // signal^gamma
double gammaEncode(double linear01, double gamma);   // linear^(1/gamma)
double srgbDecode(double signal01);                  // sRGB EOTF -> linear
double srgbEncode(double linear01);                  // linear -> sRGB signal

// ------------------------------------------------------------- tone mapping
struct ToneMapSpec {
    double sourcePeakNits = 4000.0;   // mastering peak of the content
    double displayPeakNits = 1000.0;  // what this wall can actually do
    double kneeNits = 700.0;          // identity below this (display nits)
    double rolloff = 2.0;             // s >= 0; 0 = linear knee->peak ramp
};
IssueList validateToneMap(const ToneMapSpec& spec);
// Identity at/below the knee; above it, with x = (L-knee)/(source-knee),
// y = x(1+s)/(1+s*x) and out = knee + (display-knee)*y. Exact endpoints:
// knee -> knee, sourcePeak -> displayPeak; monotonic; inputs above the
// source peak clamp to displayPeak (hard clip is reported, not hidden).
// Invalid spec -> 0.
double toneMapNits(const ToneMapSpec& spec, double sceneNits);
// Exact inverse of toneMapNits on [0, displayPeak]; above -> sourcePeak.
double toneMapInverseNits(const ToneMapSpec& spec, double displayNits);

struct ToneCurvePoint { double sceneNits = 0, displayNits = 0, slope = 0; };
// n points log-spaced from 1 nit to sourcePeak (n clamped 2..1024); slope
// is the local dOut/dIn (central difference), 1 in the identity region.
std::vector<ToneCurvePoint> sampleToneCurve(const ToneMapSpec& spec, int n);

struct ToneReport {
    bool ok = false;
    std::size_t samples = 0;
    double compressionRatio = 0.0;   // sourcePeak / displayPeak
    double meanSceneNits = 0, meanDisplayNits = 0;
    double p95SceneNits = 0, p95DisplayNits = 0, maxSceneNits = 0;
    double fractionAboveKnee = 0.0;  // samples in the rolloff region
    double fractionClipped = 0.0;    // samples above sourcePeak (hard clip)
    IssueList issues;
};
// Non-finite/negative samples are excluded and counted in an issue.
ToneReport analyzeToneMap(const ToneMapSpec& spec,
                          const std::vector<double>& sceneSamplesNits);

// ------------------------------------------------- APL / power limiting
// Average-picture-level limiting: the wall holds peakNits only while
// APL <= kneeApl = fullFieldNits/peakNits; above that the power cap
// APL * L <= fullFieldNits governs, so L(apl) = min(peak, fullField/apl).
struct AblSpec {
    double peakNits = 1500.0;       // small-window peak
    double fullFieldNits = 600.0;   // sustained full-white luminance
    double idleWatts = 200.0;       // electronics, APL-independent
    double maxWatts = 6000.0;       // at the power cap (apl*L = fullField)
};
IssueList validateAbl(const AblSpec& spec);
double ablKneeApl(const AblSpec& spec);              // 0 on invalid spec
double ablPeakNits(const AblSpec& spec, double apl01);
// Largest APL that still allows targetNits; nullopt if target > peak.
std::optional<double> maxAplForPeak(const AblSpec& spec, double targetNits);
// Power when requesting requestedPeakNits at this APL: the request is
// first limited by ablPeakNits, then dynamic power scales with
// apl*actual/fullFieldNits (1.0 exactly at the cap).
double ablPowerWatts(const AblSpec& spec, double apl01,
                     double requestedPeakNits);

// -------------------------------------------------------- PQ quantisation
struct QuantReport {
    bool ok = false;
    int bits = 0;
    std::size_t codesInRange = 0;
    double maxStepRatio = 0.0;    // worst (next-this)/this luminance step
    double worstNits = 0.0;       // luminance where the worst step sits
    double meanStepRatio = 0.0;
    IssueList issues;
};
// Walks every PQ code whose luminance lies in [minNits, maxNits] and
// measures relative step size (a Weber-fraction proxy for banding).
// bits must be 4..16 and 0 < minNits < maxNits <= 10000.
QuantReport analyzePqQuantisation(int bits, double minNits, double maxNits);
// Smallest bit depth in [4, maxBits] whose maxStepRatio <= limit;
// nullopt if none qualifies (reported by caller, never approximated).
std::optional<int> minBitsForStep(double maxStepRatioLimit, double minNits,
                                  double maxNits, int maxBits = 16);

std::string toneCurveCsv(const ToneMapSpec& spec, int n = 33);
std::string hdrJson(const ToneMapSpec& spec, const AblSpec& abl,
                    const QuantReport& quant);
std::string hdrReport(const ToneMapSpec& spec, const ToneReport& tone,
                      const AblSpec& abl, const QuantReport& quant);
std::string explainHdrAI(const ToneReport& tone, const AblSpec& abl,
                         const QuantReport& quant);

}  // namespace lumen::led10
