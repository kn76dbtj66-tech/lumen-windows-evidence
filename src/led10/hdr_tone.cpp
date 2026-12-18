#include "lumen/led10/hdr_tone.hpp"

namespace lumen::led10 {
namespace {
// ST 2084 constants.
constexpr double kM1 = 2610.0 / 16384.0;
constexpr double kM2 = 2523.0 / 4096.0 * 128.0;
constexpr double kC1 = 3424.0 / 4096.0;
constexpr double kC2 = 2413.0 / 4096.0 * 32.0;
constexpr double kC3 = 2392.0 / 4096.0 * 32.0;
bool toneValid(const ToneMapSpec& s) {
    return positiveFinite(s.sourcePeakNits) &&
           positiveFinite(s.displayPeakNits) &&
           nonNegativeFinite(s.kneeNits) &&
           s.kneeNits < s.displayPeakNits &&
           s.displayPeakNits <= s.sourcePeakNits &&
           nonNegativeFinite(s.rolloff);
}
bool ablValid(const AblSpec& s) {
    return positiveFinite(s.peakNits) && positiveFinite(s.fullFieldNits) &&
           s.fullFieldNits <= s.peakNits && nonNegativeFinite(s.idleWatts) &&
           positiveFinite(s.maxWatts) && s.maxWatts >= s.idleWatts;
}
}  // namespace

double pqEotfNits(double signal01) {
    if (!std::isfinite(signal01)) return 0.0;
    const double n = clamp01(signal01);
    if (n == 0.0) return 0.0;
    const double t = std::pow(n, 1.0 / kM2);
    const double num = std::max(t - kC1, 0.0);
    const double den = kC2 - kC3 * t;
    if (den <= 0.0) return 10000.0;
    return 10000.0 * std::pow(num / den, 1.0 / kM1);
}
double pqInverseSignal(double nits) {
    if (!std::isfinite(nits) || nits <= 0.0) return 0.0;
    const double y = std::pow(clampd(nits, 0.0, 10000.0) / 10000.0, kM1);
    return std::pow((kC1 + kC2 * y) / (1.0 + kC3 * y), kM2);
}
double hlgSceneLinear(double signal01) {
    if (!std::isfinite(signal01)) return 0.0;
    const double r = clamp01(signal01);
    constexpr double a = 0.17883277, b = 0.28466892, c = 0.55991073;
    if (r <= 0.5) return r * r / 3.0;
    return clamp01((std::exp((r - c) / a) + b) / 12.0);
}
double hlgDisplayNits(double signal01, double peakNits, double gamma) {
    if (!positiveFinite(peakNits) || !positiveFinite(gamma)) return 0.0;
    return peakNits * std::pow(hlgSceneLinear(signal01), gamma);
}
double gammaDecode(double signal01, double gamma) {
    if (!std::isfinite(signal01) || !positiveFinite(gamma)) return 0.0;
    return std::pow(clamp01(signal01), gamma);
}
double gammaEncode(double linear01, double gamma) {
    if (!std::isfinite(linear01) || !positiveFinite(gamma)) return 0.0;
    return std::pow(clamp01(linear01), 1.0 / gamma);
}
double srgbDecode(double signal01) {
    if (!std::isfinite(signal01)) return 0.0;
    const double s = clamp01(signal01);
    return s <= 0.04045 ? s / 12.92
                        : std::pow((s + 0.055) / 1.055, 2.4);
}
double srgbEncode(double linear01) {
    if (!std::isfinite(linear01)) return 0.0;
    const double l = clamp01(linear01);
    return l <= 0.0031308 ? 12.92 * l
                          : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
}

IssueList validateToneMap(const ToneMapSpec& s) {
    IssueList issues;
    if (!positiveFinite(s.sourcePeakNits) || !positiveFinite(s.displayPeakNits))
        addIssue(issues, Severity::Error, "hdr.tone_peak",
                 "source/display peak must be positive finite nits");
    else if (s.displayPeakNits > s.sourcePeakNits)
        addIssue(issues, Severity::Error, "hdr.tone_peak_order",
                 "display peak above source peak: nothing to compress");
    if (!nonNegativeFinite(s.kneeNits) ||
        (positiveFinite(s.displayPeakNits) && s.kneeNits >= s.displayPeakNits))
        addIssue(issues, Severity::Error, "hdr.tone_knee",
                 "knee must be >= 0 and below the display peak");
    if (!nonNegativeFinite(s.rolloff))
        addIssue(issues, Severity::Error, "hdr.tone_rolloff",
                 "rolloff must be >= 0");
    if (toneValid(s) && s.kneeNits > 0.9 * s.displayPeakNits)
        addIssue(issues, Severity::Warning, "hdr.tone_knee_high",
                 "knee above 90% of display peak leaves little rolloff room");
    return issues;
}
double toneMapNits(const ToneMapSpec& s, double sceneNits) {
    if (!toneValid(s) || !std::isfinite(sceneNits) || sceneNits <= 0.0)
        return 0.0;
    if (sceneNits <= s.kneeNits) return sceneNits;
    if (sceneNits >= s.sourcePeakNits) return s.displayPeakNits;
    const double x = (sceneNits - s.kneeNits) /
                     (s.sourcePeakNits - s.kneeNits);
    const double y = x * (1.0 + s.rolloff) / (1.0 + s.rolloff * x);
    return s.kneeNits + (s.displayPeakNits - s.kneeNits) * y;
}
double toneMapInverseNits(const ToneMapSpec& s, double displayNits) {
    if (!toneValid(s) || !std::isfinite(displayNits) || displayNits <= 0.0)
        return 0.0;
    if (displayNits <= s.kneeNits) return displayNits;
    if (displayNits >= s.displayPeakNits) return s.sourcePeakNits;
    const double y = (displayNits - s.kneeNits) /
                     (s.displayPeakNits - s.kneeNits);
    // y = x(1+s)/(1+s x)  =>  x = y / (1 + s - s y)
    const double x = y / (1.0 + s.rolloff - s.rolloff * y);
    return s.kneeNits + x * (s.sourcePeakNits - s.kneeNits);
}
std::vector<ToneCurvePoint> sampleToneCurve(const ToneMapSpec& s, int n) {
    std::vector<ToneCurvePoint> out;
    if (!toneValid(s)) return out;
    const int count = std::clamp(n, 2, 1024);
    const double lo = std::log(1.0), hi = std::log(s.sourcePeakNits);
    for (int i = 0; i < count; ++i) {
        const double scene = std::exp(lerp(lo, hi,
            static_cast<double>(i) / static_cast<double>(count - 1)));
        ToneCurvePoint p;
        p.sceneNits = scene;
        p.displayNits = toneMapNits(s, scene);
        const double d = std::max(scene * 0.001, 1e-6);
        p.slope = (toneMapNits(s, scene + d) - toneMapNits(s, scene - d)) /
                  (2.0 * d);
        out.push_back(p);
    }
    return out;
}
ToneReport analyzeToneMap(const ToneMapSpec& s,
                          const std::vector<double>& samples) {
    ToneReport r;
    r.issues = validateToneMap(s);
    if (hasErrors(r.issues)) return r;
    std::vector<double> scene, display;
    std::size_t dropped = 0, aboveKnee = 0, clipped = 0;
    for (double v : samples) {
        if (!std::isfinite(v) || v < 0.0) { ++dropped; continue; }
        scene.push_back(v);
        display.push_back(toneMapNits(s, v));
        if (v > s.kneeNits) ++aboveKnee;
        if (v > s.sourcePeakNits) ++clipped;
    }
    if (dropped)
        addIssue(r.issues, Severity::Warning, "hdr.tone_samples_dropped",
                 std::to_string(dropped) + " invalid scene samples excluded");
    if (scene.empty()) {
        addIssue(r.issues, Severity::Error, "hdr.tone_no_samples",
                 "no valid scene samples to analyse");
        return r;
    }
    r.ok = true;
    r.samples = scene.size();
    r.compressionRatio = s.sourcePeakNits / s.displayPeakNits;
    r.meanSceneNits = meanOf(scene);
    r.meanDisplayNits = meanOf(display);
    r.p95SceneNits = percentileOf(scene, 95.0);
    r.p95DisplayNits = percentileOf(display, 95.0);
    r.maxSceneNits = *std::max_element(scene.begin(), scene.end());
    r.fractionAboveKnee = static_cast<double>(aboveKnee) /
                          static_cast<double>(scene.size());
    r.fractionClipped = static_cast<double>(clipped) /
                        static_cast<double>(scene.size());
    if (r.fractionClipped > 0.0)
        addIssue(r.issues, Severity::Warning, "hdr.tone_clipping",
                 "samples above the source peak hard-clip at display peak");
    return r;
}

IssueList validateAbl(const AblSpec& s) {
    IssueList issues;
    if (!positiveFinite(s.peakNits) || !positiveFinite(s.fullFieldNits))
        addIssue(issues, Severity::Error, "hdr.abl_peak",
                 "peak/full-field nits must be positive finite");
    else if (s.fullFieldNits > s.peakNits)
        addIssue(issues, Severity::Error, "hdr.abl_peak_order",
                 "full-field nits cannot exceed the small-window peak");
    if (!nonNegativeFinite(s.idleWatts) || !positiveFinite(s.maxWatts) ||
        s.maxWatts < s.idleWatts)
        addIssue(issues, Severity::Error, "hdr.abl_power",
                 "require 0 <= idleWatts <= maxWatts, maxWatts > 0");
    return issues;
}
double ablKneeApl(const AblSpec& s) {
    return ablValid(s) ? s.fullFieldNits / s.peakNits : 0.0;
}
double ablPeakNits(const AblSpec& s, double apl01) {
    if (!ablValid(s) || !std::isfinite(apl01)) return 0.0;
    const double apl = clamp01(apl01);
    if (apl <= ablKneeApl(s)) return s.peakNits;
    return s.fullFieldNits / apl;
}
std::optional<double> maxAplForPeak(const AblSpec& s, double targetNits) {
    if (!ablValid(s) || !positiveFinite(targetNits) ||
        targetNits > s.peakNits)
        return std::nullopt;
    return clamp01(s.fullFieldNits / targetNits);
}
double ablPowerWatts(const AblSpec& s, double apl01, double requested) {
    if (!ablValid(s) || !std::isfinite(apl01) ||
        !nonNegativeFinite(requested))
        return 0.0;
    const double apl = clamp01(apl01);
    const double actual = std::min(requested, ablPeakNits(s, apl));
    const double dynamic = clamp01(apl * actual / s.fullFieldNits);
    return s.idleWatts + (s.maxWatts - s.idleWatts) * dynamic;
}

QuantReport analyzePqQuantisation(int bits, double minNits, double maxNits) {
    QuantReport r;
    r.bits = bits;
    if (bits < 4 || bits > 16) {
        addIssue(r.issues, Severity::Error, "hdr.quant_bits",
                 "bit depth must be 4..16");
        return r;
    }
    if (!positiveFinite(minNits) || !positiveFinite(maxNits) ||
        minNits >= maxNits || maxNits > 10000.0) {
        addIssue(r.issues, Severity::Error, "hdr.quant_range",
                 "require 0 < minNits < maxNits <= 10000");
        return r;
    }
    const std::int64_t codes = (std::int64_t{1} << bits) - 1;
    double prev = 0.0, stepSum = 0.0;
    std::size_t steps = 0;
    for (std::int64_t code = 0; code <= codes; ++code) {
        const double nits = pqEotfNits(static_cast<double>(code) /
                                       static_cast<double>(codes));
        if (nits < minNits || nits > maxNits) continue;
        ++r.codesInRange;
        if (prev > 0.0) {
            const double step = (nits - prev) / prev;
            stepSum += step;
            ++steps;
            if (step > r.maxStepRatio) {
                r.maxStepRatio = step;
                r.worstNits = prev;
            }
        }
        prev = nits;
    }
    if (steps == 0) {
        addIssue(r.issues, Severity::Error, "hdr.quant_no_codes",
                 "fewer than two PQ codes fall in the requested range");
        return r;
    }
    r.ok = true;
    r.meanStepRatio = stepSum / static_cast<double>(steps);
    return r;
}
std::optional<int> minBitsForStep(double limit, double minNits,
                                  double maxNits, int maxBits) {
    if (!positiveFinite(limit) || maxBits < 4 || maxBits > 16)
        return std::nullopt;
    for (int bits = 4; bits <= maxBits; ++bits) {
        const auto r = analyzePqQuantisation(bits, minNits, maxNits);
        if (r.ok && r.maxStepRatio <= limit) return bits;
    }
    return std::nullopt;
}

std::string toneCurveCsv(const ToneMapSpec& s, int n) {
    std::string out = "scene_nits,display_nits,slope\n";
    for (const auto& p : sampleToneCurve(s, n))
        out += num(p.sceneNits) + "," + num(p.displayNits) + "," +
               num(p.slope) + "\n";
    return out;
}
std::string hdrJson(const ToneMapSpec& s, const AblSpec& abl,
                    const QuantReport& q) {
    return "{\"sourcePeakNits\":" + num(s.sourcePeakNits) +
           ",\"displayPeakNits\":" + num(s.displayPeakNits) +
           ",\"kneeNits\":" + num(s.kneeNits) +
           ",\"rolloff\":" + num(s.rolloff) +
           ",\"ablKneeApl\":" + num(ablKneeApl(abl)) +
           ",\"ablFullFieldNits\":" + num(abl.fullFieldNits) +
           ",\"quantBits\":" + std::to_string(q.bits) +
           ",\"quantMaxStepRatio\":" + num(q.maxStepRatio) +
           ",\"quantWorstNits\":" + num(q.worstNits) + "}";
}
std::string hdrReport(const ToneMapSpec& s, const ToneReport& t,
                      const AblSpec& abl, const QuantReport& q) {
    std::string out = "HDR tone/ABL report (demo planning)\n";
    out += "Tone map " + num(s.sourcePeakNits) + " -> " +
           num(s.displayPeakNits) + " nits, knee " + num(s.kneeNits) +
           ", compression " + num(t.compressionRatio) + "x\n";
    out += "Samples " + std::to_string(t.samples) + ", above knee " +
           num(t.fractionAboveKnee * 100.0) + "%, clipped " +
           num(t.fractionClipped * 100.0) + "%\n";
    out += "ABL knee APL " + num(ablKneeApl(abl) * 100.0) +
           "%, full-field " + num(abl.fullFieldNits) + " nits\n";
    out += "PQ quantisation " + std::to_string(q.bits) +
           "-bit worst step " + num(q.maxStepRatio * 100.0) + "% at " +
           num(q.worstNits) + " nits\n";
    for (const auto& i : t.issues)
        out += std::string("[") + toString(i.severity) + "] " + i.code +
               ": " + i.message + "\n";
    return out;
}
std::string explainHdrAI(const ToneReport& t, const AblSpec& abl,
                         const QuantReport& q) {
    if (!t.ok) return "HDR analysis unavailable: fix the tone-map spec or "
                      "scene samples first.";
    std::string out = "Content is compressed " + num(t.compressionRatio) +
        "x onto this wall; " + num(t.fractionAboveKnee * 100.0) +
        "% of samples sit in the highlight rolloff";
    if (t.fractionClipped > 0.0)
        out += " and " + num(t.fractionClipped * 100.0) +
               "% hard-clip above the mastering peak";
    out += ". The wall holds full peak only up to " +
           num(ablKneeApl(abl) * 100.0) + "% average picture level. ";
    out += q.ok ? "Worst PQ code step is " + num(q.maxStepRatio * 100.0) +
                      "% at " + num(q.worstNits) + " nits (" +
                      std::to_string(q.bits) + "-bit)."
                : "PQ quantisation was not analysed.";
    return out;
}

}  // namespace lumen::led10
