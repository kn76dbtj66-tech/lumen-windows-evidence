// LUMEN led8 accessibility/legibility. Planning only, demo mode: no
// output path (see common.hpp). Contrast = WCAG formula as guidance;
// CVD simulation = simplified fixed matrices, not certification.
#include "lumen/led8/accessibility_legibility.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace lumen::led8 {

double srgbToLinear(double c) {
    c = clamp01(c);
    return c <= 0.04045 ? c / 12.92
                        : std::pow((c + 0.055) / 1.055, 2.4);
}

double relativeLuminance(const Rgb& c) {
    return 0.2126 * srgbToLinear(c.r) + 0.7152 * srgbToLinear(c.g) +
           0.0722 * srgbToLinear(c.b);
}

double contrastRatio(const Rgb& a, const Rgb& b) {
    const double la = relativeLuminance(a), lb = relativeLuminance(b);
    const double hi = std::max(la, lb), lo = std::min(la, lb);
    return (hi + 0.05) / (lo + 0.05);
}

double requiredContrast(ContrastLevel level, bool largeText) {
    if (level == ContrastLevel::Aa) return largeText ? 3.0 : 4.5;
    return largeText ? 4.5 : 7.0;
}

bool meetsContrast(double ratio, ContrastLevel level, bool largeText) {
    return std::isfinite(ratio) &&
           ratio >= requiredContrast(level, largeText) - 1e-9;
}

std::optional<double> luminanceForContrast(double bgLuminance, double ratio,
                                           bool lighter) {
    if (!finiteIn(bgLuminance, 0.0, 1.0) || !positiveFinite(ratio) ||
        ratio < 1.0)
        return std::nullopt;
    const double need = lighter ? ratio * (bgLuminance + 0.05) - 0.05
                                : (bgLuminance + 0.05) / ratio - 0.05;
    if (need < 0.0 || need > 1.0) return std::nullopt;
    return need;
}

const char* toString(Vision v) {
    switch (v) {
        case Vision::Normal: return "normal";
        case Vision::Protanopia: return "protanopia";
        case Vision::Deuteranopia: return "deuteranopia";
        case Vision::Tritanopia: return "tritanopia";
        case Vision::Achromatopsia: return "achromatopsia";
    }
    return "normal";
}

Rgb simulateVision(const Rgb& c, Vision v) {
    const double r = clamp01(c.r), g = clamp01(c.g), b = clamp01(c.b);
    // Simplified dichromacy simulation matrices (sRGB space), planning
    // model only. Rows sum to 1, so greys stay grey.
    static const double kProtan[3][3] = {{0.567, 0.433, 0.0},
                                         {0.558, 0.442, 0.0},
                                         {0.0, 0.242, 0.758}};
    static const double kDeutan[3][3] = {{0.625, 0.375, 0.0},
                                         {0.700, 0.300, 0.0},
                                         {0.0, 0.300, 0.700}};
    static const double kTritan[3][3] = {{0.950, 0.050, 0.0},
                                         {0.0, 0.433, 0.567},
                                         {0.0, 0.475, 0.525}};
    const double (*m)[3] = nullptr;
    switch (v) {
        case Vision::Normal: return Rgb{r, g, b};
        case Vision::Protanopia: m = kProtan; break;
        case Vision::Deuteranopia: m = kDeutan; break;
        case Vision::Tritanopia: m = kTritan; break;
        case Vision::Achromatopsia: {
            const double y = 0.299 * r + 0.587 * g + 0.114 * b;
            return Rgb{y, y, y};
        }
    }
    return Rgb{clamp01(m[0][0] * r + m[0][1] * g + m[0][2] * b),
               clamp01(m[1][0] * r + m[1][1] * g + m[1][2] * b),
               clamp01(m[2][0] * r + m[2][1] * g + m[2][2] * b)};
}

double colourDistance(const Rgb& a, const Rgb& b) {
    const double dr = srgbToLinear(a.r) - srgbToLinear(b.r);
    const double dg = srgbToLinear(a.g) - srgbToLinear(b.g);
    const double db = srgbToLinear(a.b) - srgbToLinear(b.b);
    return std::sqrt(dr * dr + dg * dg + db * db);
}

PaletteReport evaluatePalette(const std::vector<NamedColour>& colours,
                              double threshold) {
    PaletteReport r;
    r.visions = {Vision::Normal, Vision::Protanopia, Vision::Deuteranopia,
                 Vision::Tritanopia, Vision::Achromatopsia};
    r.minDistance.assign(r.visions.size(), 0.0);
    if (!nonNegativeFinite(threshold)) {
        addIssue(r.issues, Severity::Error, "palette.bad_threshold",
                 "distinguishability threshold must be non-negative");
        return r;
    }
    std::vector<NamedColour> valid;
    std::set<std::string> seen;
    for (const auto& c : colours) {
        if (c.id.empty()) {
            addIssue(r.issues, Severity::Error, "palette.empty_id",
                     "colour with empty id excluded");
            continue;
        }
        if (!seen.insert(c.id).second) {
            addIssue(r.issues, Severity::Error, "palette.duplicate_id",
                     "duplicate colour id excluded", c.id);
            continue;
        }
        if (!finiteIn(c.colour.r, 0.0, 1.0) ||
            !finiteIn(c.colour.g, 0.0, 1.0) ||
            !finiteIn(c.colour.b, 0.0, 1.0)) {
            addIssue(r.issues, Severity::Error, "palette.bad_colour",
                     "channels must be finite and in [0,1]; colour excluded",
                     c.id);
            continue;
        }
        valid.push_back(c);
    }
    if (valid.size() < 2) {
        addIssue(r.issues, Severity::Warning, "palette.too_few",
                 "fewer than two valid colours; nothing to distinguish");
        r.allDistinguishable = valid.size() == 1;
        return r;
    }
    bool first = true;
    for (std::size_t vi = 0; vi < r.visions.size(); ++vi) {
        double best = 0.0;
        bool firstPair = true;
        for (std::size_t i = 0; i < valid.size(); ++i) {
            for (std::size_t j = i + 1; j < valid.size(); ++j) {
                const double d = colourDistance(
                    simulateVision(valid[i].colour, r.visions[vi]),
                    simulateVision(valid[j].colour, r.visions[vi]));
                if (firstPair || d < best) {
                    best = d;
                    firstPair = false;
                }
                if (d < threshold) {
                    ++r.confusablePairs;
                    addIssue(r.issues, Severity::Warning,
                             "palette.confusable",
                             std::string("colours may be confusable under ") +
                                 toString(r.visions[vi]) + " (distance " +
                                 num(d) + " < " + num(threshold) + ")",
                             valid[i].id + "/" + valid[j].id);
                }
                if (first || d < r.worstDistance) {
                    first = false;
                    r.worstDistance = d;
                    r.worstPairA = valid[i].id;
                    r.worstPairB = valid[j].id;
                    r.worstVision = r.visions[vi];
                }
            }
        }
        r.minDistance[vi] = best;
    }
    r.allDistinguishable = r.confusablePairs == 0;
    return r;
}

// ------------------------------------------------------------ text sizing
double angularSizeDeg(double heightM, double distanceM) {
    if (!positiveFinite(heightM) || !positiveFinite(distanceM)) return 0.0;
    return radToDeg(2.0 * std::atan(heightM / (2.0 * distanceM)));
}
double angularSizeArcmin(double heightM, double distanceM) {
    return angularSizeDeg(heightM, distanceM) * 60.0;
}
double requiredCapHeightM(double distanceM, double arcmin) {
    if (!positiveFinite(distanceM) || !positiveFinite(arcmin)) return 0.0;
    return 2.0 * distanceM * std::tan(degToRad(arcmin / 60.0) / 2.0);
}
double maxViewingDistanceM(double capHeightM, double arcmin) {
    if (!positiveFinite(capHeightM) || !positiveFinite(arcmin)) return 0.0;
    return capHeightM / (2.0 * std::tan(degToRad(arcmin / 60.0) / 2.0));
}
double pixelsForHeight(double heightM, double pixelPitchMm) {
    if (!nonNegativeFinite(heightM) || !positiveFinite(pixelPitchMm))
        return 0.0;
    return heightM * 1000.0 / pixelPitchMm;
}
double fontPxForCapPx(double capPx, double capHeightRatio) {
    if (!nonNegativeFinite(capPx) || !finiteIn(capHeightRatio, 0.01, 1.0))
        return 0.0;
    return capPx / capHeightRatio;
}

TextReport evaluateText(const TextSpec& spec) {
    TextReport r;
    if (!positiveFinite(spec.distanceM) || !positiveFinite(spec.capHeightM) ||
        !positiveFinite(spec.pixelPitchMm) ||
        !positiveFinite(spec.minArcmin) || !nonNegativeFinite(spec.minCapPx)) {
        addIssue(r.issues, Severity::Error, "text.bad_spec",
                 "distance, cap height, pitch and arcmin threshold must "
                 "be positive");
        return r;
    }
    r.angularArcmin = angularSizeArcmin(spec.capHeightM, spec.distanceM);
    r.requiredCapHeightM =
        requiredCapHeightM(spec.distanceM, spec.minArcmin);
    r.maxDistanceM = maxViewingDistanceM(spec.capHeightM, spec.minArcmin);
    r.capHeightPx = pixelsForHeight(spec.capHeightM, spec.pixelPitchMm);
    r.fontPx = fontPxForCapPx(r.capHeightPx);
    r.contrast = contrastRatio(spec.foreground, spec.background);
    r.sizeOk = r.angularArcmin >= spec.minArcmin - 1e-9;
    r.rasterOk = r.capHeightPx >= spec.minCapPx - 1e-9;
    r.contrastAa = meetsContrast(r.contrast, ContrastLevel::Aa, spec.largeText);
    r.contrastAaa =
        meetsContrast(r.contrast, ContrastLevel::Aaa, spec.largeText);
    r.legible = r.sizeOk && r.rasterOk && r.contrastAa;
    if (!r.sizeOk)
        addIssue(r.issues, Severity::Warning, "text.too_small",
                 "cap height subtends " + num(r.angularArcmin) +
                     " arcmin at the furthest viewer, below the " +
                     num(spec.minArcmin) + " arcmin planning threshold; " +
                     num(r.requiredCapHeightM) + " m would be needed");
    if (!r.rasterOk)
        addIssue(r.issues, Severity::Warning, "text.raster_coarse",
                 "cap height spans only " + num(r.capHeightPx) +
                     " px at this pitch; glyphs will rasterise poorly");
    if (!r.contrastAa)
        addIssue(r.issues, Severity::Warning, "text.low_contrast",
                 "foreground/background contrast " + num(r.contrast) +
                     ":1 is below the AA planning threshold");
    return r;
}

int charactersPerLine(double wallWidthM, double fontSizeM,
                      double advanceRatio) {
    if (!positiveFinite(wallWidthM) || !positiveFinite(fontSizeM) ||
        !positiveFinite(advanceRatio))
        return 0;
    return static_cast<int>(
        std::floor(wallWidthM / (fontSizeM * advanceRatio)));
}
int linesPerWall(double wallHeightM, double fontSizeM,
                 double lineHeightRatio) {
    if (!positiveFinite(wallHeightM) || !positiveFinite(fontSizeM) ||
        !positiveFinite(lineHeightRatio))
        return 0;
    return static_cast<int>(
        std::floor(wallHeightM / (fontSizeM * lineHeightRatio)));
}

// ---------------------------------------------------------------- captions
std::size_t captionCharCount(const std::string& text) {
    std::size_t n = 0;
    for (unsigned char c : text) {
        if ((c & 0xC0) == 0x80) continue;  // UTF-8 continuation byte
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') continue;
        ++n;
    }
    return n;
}

double captionDwellSec(const std::string& text, double charsPerSec) {
    if (!positiveFinite(charsPerSec)) return 0.0;
    return static_cast<double>(captionCharCount(text)) / charsPerSec;
}

CaptionReport evaluateCaptions(const std::vector<CaptionCue>& cues,
                               double maxCharsPerSec, double minDwellSec) {
    CaptionReport r;
    if (!positiveFinite(maxCharsPerSec) || !nonNegativeFinite(minDwellSec)) {
        addIssue(r.issues, Severity::Error, "captions.bad_spec",
                 "max reading speed must be positive, min dwell "
                 "non-negative");
        return r;
    }
    std::vector<CaptionCue> valid;
    for (const auto& c : cues) {
        if (!std::isfinite(c.startSec) || !std::isfinite(c.endSec) ||
            c.endSec <= c.startSec) {
            addIssue(r.issues, Severity::Error, "captions.bad_cue",
                     "cue end must be after its start; cue excluded", c.id);
            continue;
        }
        valid.push_back(c);
    }
    r.cueCount = valid.size();
    if (valid.empty()) {
        addIssue(r.issues, Severity::Warning, "captions.none",
                 "no valid caption cues");
        return r;
    }
    bool outOfOrder = false;
    for (std::size_t i = 1; i < valid.size(); ++i)
        if (valid[i].startSec < valid[i - 1].startSec) outOfOrder = true;
    if (outOfOrder)
        addIssue(r.issues, Severity::Warning, "captions.out_of_order",
                 "cues were not in start-time order; checked in time order");
    std::stable_sort(valid.begin(), valid.end(),
                     [](const CaptionCue& a, const CaptionCue& b) {
                         return a.startSec < b.startSec;
                     });

    std::size_t compliant = 0;
    for (std::size_t i = 0; i < valid.size(); ++i) {
        const auto& c = valid[i];
        const double dwell = c.endSec - c.startSec;
        const double cps =
            static_cast<double>(captionCharCount(c.text)) / dwell;
        bool ok = true;
        if (cps > r.worstCharsPerSec) {
            r.worstCharsPerSec = cps;
            r.worstCueId = c.id;
        }
        if (cps > maxCharsPerSec) {
            ++r.tooFastCues;
            ok = false;
            addIssue(r.issues, Severity::Warning, "captions.too_fast",
                     "cue needs " + num(cps) +
                         " chars/s, above the planning maximum",
                     c.id);
        }
        if (dwell < minDwellSec) {
            ok = false;
            addIssue(r.issues, Severity::Warning, "captions.too_brief",
                     "cue dwell is below the minimum", c.id);
        }
        if (i > 0 && c.startSec < valid[i - 1].endSec) {
            ++r.overlappingCues;
            ok = false;
            addIssue(r.issues, Severity::Warning, "captions.overlap",
                     "cue starts before the previous cue ends", c.id);
        }
        if (captionCharCount(c.text) == 0)
            addIssue(r.issues, Severity::Info, "captions.empty_text",
                     "cue has no readable text", c.id);
        if (ok) ++compliant;
    }
    r.compliantFraction =
        static_cast<double>(compliant) / static_cast<double>(valid.size());
    return r;
}

// -------------------------------------------------------------- safe areas
RectD safeArea(double width, double height, double marginFraction) {
    if (!positiveFinite(width) || !positiveFinite(height) ||
        !finiteIn(marginFraction, 0.0, 0.5) || marginFraction >= 0.5)
        return RectD{};
    return RectD{width * marginFraction, height * marginFraction,
                 width * (1.0 - 2.0 * marginFraction),
                 height * (1.0 - 2.0 * marginFraction)};
}
bool rectInside(const RectD& inner, const RectD& outer) {
    const double eps = 1e-9;
    return inner.w >= 0.0 && inner.h >= 0.0 && inner.x >= outer.x - eps &&
           inner.y >= outer.y - eps &&
           inner.x + inner.w <= outer.x + outer.w + eps &&
           inner.y + inner.h <= outer.y + outer.h + eps;
}

// ------------------------------------------------------------------ export
std::string accessibilityCsv(const PaletteReport& palette,
                             const TextReport& text,
                             const CaptionReport& captions) {
    std::string out = "metric,value\n";
    for (std::size_t i = 0; i < palette.visions.size() &&
                            i < palette.minDistance.size();
         ++i)
        out += std::string("palette_min_distance_") +
               toString(palette.visions[i]) + "," +
               num(palette.minDistance[i]) + "\n";
    out += "palette_confusable_pairs," +
           std::to_string(palette.confusablePairs) + "\n";
    out += "text_angular_arcmin," + num(text.angularArcmin) + "\n";
    out += "text_required_cap_height_m," + num(text.requiredCapHeightM) +
           "\n";
    out += "text_cap_height_px," + num(text.capHeightPx) + "\n";
    out += "text_contrast," + num(text.contrast) + "\n";
    out += "text_legible," + std::string(text.legible ? "yes" : "no") + "\n";
    out += "captions_worst_chars_per_sec," +
           num(captions.worstCharsPerSec) + "\n";
    out += "captions_compliant_fraction," +
           num(captions.compliantFraction) + "\n";
    return out;
}

std::string accessibilityJson(const PaletteReport& palette,
                              const TextReport& text,
                              const CaptionReport& captions) {
    std::string out = "{\"palette\":{\"worstPair\":[\"" +
                      jsonEscape(palette.worstPairA) + "\",\"" +
                      jsonEscape(palette.worstPairB) +
                      "\"],\"worstVision\":\"" +
                      toString(palette.worstVision) +
                      "\",\"worstDistance\":" + num(palette.worstDistance) +
                      ",\"confusablePairs\":" +
                      std::to_string(palette.confusablePairs) +
                      ",\"allDistinguishable\":" +
                      (palette.allDistinguishable ? "true" : "false") +
                      "},\"text\":{\"angularArcmin\":" +
                      num(text.angularArcmin) +
                      ",\"requiredCapHeightM\":" +
                      num(text.requiredCapHeightM) +
                      ",\"capHeightPx\":" + num(text.capHeightPx) +
                      ",\"contrast\":" + num(text.contrast) +
                      ",\"legible\":" + (text.legible ? "true" : "false") +
                      "},\"captions\":{\"cueCount\":" +
                      std::to_string(captions.cueCount) +
                      ",\"worstCharsPerSec\":" +
                      num(captions.worstCharsPerSec) +
                      ",\"compliantFraction\":" +
                      num(captions.compliantFraction) + "}}";
    return out;
}

std::string accessibilityReportText(const PaletteReport& palette,
                                    const TextReport& text,
                                    const CaptionReport& captions) {
    std::string out =
        "LUMEN led8 accessibility plan (demo, planning only; CVD "
        "simulation is a simplified model, not certification)\n";
    out += "palette: worst pair " + palette.worstPairA + "/" +
           palette.worstPairB + " under " + toString(palette.worstVision) +
           " at distance " + num(palette.worstDistance) + "; " +
           std::to_string(palette.confusablePairs) + " confusable pair(s)\n";
    out += "text: " + num(text.angularArcmin) + " arcmin, cap " +
           num(text.capHeightPx) + " px, contrast " + num(text.contrast) +
           ":1, legible " + (text.legible ? "yes" : "no") + "\n";
    out += "captions: " + std::to_string(captions.cueCount) +
           " cue(s), worst " + num(captions.worstCharsPerSec) +
           " chars/s, compliant fraction " +
           num(captions.compliantFraction) + "\n";
    for (const IssueList* list :
         {&palette.issues, &text.issues, &captions.issues})
        for (const auto& i : *list)
            out += std::string("[") + toString(i.severity) + "] " + i.code +
                   (i.subjectId.empty() ? "" : " (" + i.subjectId + ")") +
                   ": " + i.message + "\n";
    return out;
}

std::string explainAccessibility(const PaletteReport& palette,
                                 const TextReport& text,
                                 const CaptionReport& captions) {
    std::string out;
    if (!palette.worstPairA.empty())
        out += "Hardest colours to tell apart are " + palette.worstPairA +
               " and " + palette.worstPairB + " under " +
               toString(palette.worstVision) + " vision (distance " +
               num(palette.worstDistance) + ")" +
               (palette.allDistinguishable
                    ? "; the palette stays distinguishable for every "
                      "simulated vision. "
                    : "; separate them by brightness or shape, not hue "
                      "alone. ");
    out += text.legible
               ? "Text is legible at the furthest viewer (" +
                     num(text.angularArcmin) + " arcmin, " +
                     num(text.capHeightPx) + " px cap, " +
                     num(text.contrast) + ":1). "
               : "Text is not yet legible at the furthest viewer: plan a "
                 "cap height of at least " +
                     num(text.requiredCapHeightM) +
                     " m and check contrast/raster issues. ";
    if (captions.cueCount > 0)
        out += captions.tooFastCues == 0
                   ? "Captions stay within the reading-speed plan."
                   : std::to_string(captions.tooFastCues) +
                         " caption cue(s) run too fast (worst " +
                         captions.worstCueId + " at " +
                         num(captions.worstCharsPerSec) +
                         " chars/s); split or shorten them.";
    return out;
}

}  // namespace lumen::led8
