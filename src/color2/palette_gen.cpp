// LUMEN color2 — palette generation depth implementation.
#include "lumen/color2/palette_gen.hpp"

#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>

namespace lumen::color2 {
namespace {
using namespace lumen::color;
constexpr double kPi = 3.14159265358979323846;

double cbrtSigned(double v) { return std::cbrt(v); }

double applyEasing(double t, Easing e) {
    t = clamp01(t);
    switch (e) {
        case Easing::Linear: return t;
        case Easing::SmoothStep: return t * t * (3 - 2 * t);
        case Easing::EaseIn: return t * t;
        case Easing::EaseOut: return 1 - (1 - t) * (1 - t);
    }
    return t;
}
std::uint64_t splitmix(std::uint64_t& state) {
    state += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
double warmthOf(const OkLch& lch) {
    const double chromaWeight = std::min(1.0, lch.c / 0.15);
    return std::cos((lch.hDeg - 50.0) * kPi / 180.0) * chromaWeight;
}
std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char ch : s) {
        if (ch == '"' || ch == '\\') out += '\\';
        if (ch == '\n') { out += "\\n"; continue; }
        out += ch;
    }
    return out;
}
} // namespace

// ---------------------------------------------------------- OKLab
OkLab linearSrgbToOkLab(const LinearRgb& lin) {
    const double l = 0.4122214708 * lin.r + 0.5363325363 * lin.g +
                     0.0514459929 * lin.b;
    const double m = 0.2119034982 * lin.r + 0.6806995451 * lin.g +
                     0.1073969566 * lin.b;
    const double s = 0.0883024619 * lin.r + 0.2817188376 * lin.g +
                     0.6299787005 * lin.b;
    const double lp = cbrtSigned(l), mp = cbrtSigned(m), sp = cbrtSigned(s);
    return {0.2104542553 * lp + 0.7936177850 * mp - 0.0040720468 * sp,
            1.9779984951 * lp - 2.4285922050 * mp + 0.4505937099 * sp,
            0.0259040371 * lp + 0.7827717662 * mp - 0.8086757660 * sp};
}
LinearRgb okLabToLinearSrgb(const OkLab& lab) {
    const double lp = lab.l + 0.3963377774 * lab.a + 0.2158037573 * lab.b;
    const double mp = lab.l - 0.1055613458 * lab.a - 0.0638541728 * lab.b;
    const double sp = lab.l - 0.0894841775 * lab.a - 1.2914855480 * lab.b;
    const double l = lp * lp * lp, m = mp * mp * mp, s = sp * sp * sp;
    return {+4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
            -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
            -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
}
OkLab srgbToOkLab(const Srgb& c) { return linearSrgbToOkLab(c.toLinear()); }
Srgb okLabToSrgb(const OkLab& lab) {
    LinearRgb lin = okLabToLinearSrgb(lab);
    if (lin.inGamut(1e-9)) return Srgb::fromLinear(lin.clamped());
    // Reduce OKLCh chroma at constant L,h until inside sRGB.
    OkLch lch = okLabToOkLch(lab);
    double lo = 0.0, hi = lch.c;
    for (int i = 0; i < 40; ++i) {
        const double mid = (lo + hi) / 2.0;
        if (okLabToLinearSrgb(okLchToOkLab({lch.l, mid, lch.hDeg}))
                .inGamut(1e-9))
            lo = mid;
        else
            hi = mid;
    }
    return Srgb::fromLinear(
        okLabToLinearSrgb(okLchToOkLab({lch.l, lo, lch.hDeg})).clamped());
}
OkLch okLabToOkLch(const OkLab& lab) {
    const double c = std::hypot(lab.a, lab.b);
    double h = std::atan2(lab.b, lab.a) * 180.0 / kPi;
    if (h < 0) h += 360.0;
    if (c < 1e-12) h = 0.0;
    return {lab.l, c, h};
}
OkLab okLchToOkLab(const OkLch& lch) {
    const double rad = lch.hDeg * kPi / 180.0;
    return {lch.l, lch.c * std::cos(rad), lch.c * std::sin(rad)};
}
double deltaEOk(const OkLab& a, const OkLab& b) {
    return 100.0 * std::sqrt((a.l - b.l) * (a.l - b.l) +
                             (a.a - b.a) * (a.a - b.a) +
                             (a.b - b.b) * (a.b - b.b));
}

// ---------------------------------------------------------- generators
std::vector<Srgb> harmonyPaletteOk(const Srgb& base, Harmony harmony,
                                   std::size_t count) {
    const std::vector<double> offsets = harmonyHueOffsets(harmony);
    if (offsets.empty()) return {};
    if (count == 0) count = offsets.size();
    const OkLch baseLch = okLabToOkLch(srgbToOkLab(base));
    std::vector<Srgb> out;
    for (std::size_t i = 0; i < count; ++i) {
        const double hue = normalizeHueDeg(baseLch.hDeg + offsets[i % offsets.size()]);
        const std::size_t cycle = i / offsets.size();
        // Lightness arc: first cycle at base L, later cycles step away.
        const double l = clampd(baseLch.l + (i % 2 ? 0.07 : -0.03) +
                                    0.12 * static_cast<double>(cycle) *
                                        (cycle % 2 ? -1 : 1),
                                0.18, 0.92);
        out.push_back(okLabToSrgb(okLchToOkLab(
            {i == 0 ? baseLch.l : l, std::max(0.04, baseLch.c), hue})));
    }
    return out;
}
std::vector<Srgb> tonalScale(const Srgb& base, std::size_t steps, double minL,
                             double maxL) {
    std::vector<Srgb> out;
    if (steps == 0) return out;
    const OkLch lch = okLabToOkLch(srgbToOkLab(base));
    for (std::size_t i = 0; i < steps; ++i) {
        const double t = steps == 1 ? 0.5
                                    : static_cast<double>(i) / (steps - 1);
        const double l = minL + t * (maxL - minL);
        const double taper = 0.30 + 0.70 * std::sin(kPi * clamp01(t));
        out.push_back(okLabToSrgb(okLchToOkLab({l, lch.c * taper, lch.hDeg})));
    }
    return out;
}
std::vector<Srgb> sequentialPalette(const Srgb& from, const Srgb& to,
                                    std::size_t steps) {
    return multiStopGradient({from, to}, steps);
}
std::vector<Srgb> divergingPalette(const Srgb& low, const Srgb& mid,
                                   const Srgb& high, std::size_t steps) {
    return multiStopGradient({low, mid, high}, steps);
}
std::vector<Srgb> multiStopGradient(const std::vector<Srgb>& stops,
                                    std::size_t steps, Easing easing) {
    std::vector<Srgb> out;
    if (stops.empty() || steps == 0) return out;
    if (stops.size() == 1) return std::vector<Srgb>(steps, stops[0]);
    std::vector<OkLab> labs;
    for (const Srgb& s : stops) labs.push_back(srgbToOkLab(s));
    for (std::size_t i = 0; i < steps; ++i) {
        const double t = applyEasing(
            steps == 1 ? 0.0 : static_cast<double>(i) / (steps - 1), easing);
        const double pos = t * static_cast<double>(labs.size() - 1);
        const std::size_t seg =
            std::min<std::size_t>(static_cast<std::size_t>(pos), labs.size() - 2);
        const double f = pos - static_cast<double>(seg);
        const OkLab& a = labs[seg];
        const OkLab& b = labs[seg + 1];
        out.push_back(okLabToSrgb({a.l + f * (b.l - a.l),
                                   a.a + f * (b.a - a.a),
                                   a.b + f * (b.b - a.b)}));
    }
    return out;
}
std::vector<Srgb> categoricalPalette(std::size_t count, std::uint64_t seed,
                                     double minL, double maxL) {
    std::vector<Srgb> out;
    if (count == 0) return out;
    struct Cand { Srgb color; OkLab lab; };
    std::vector<Cand> cands;
    for (int li = 0; li < 5; ++li) {
        const double l = minL + (maxL - minL) * li / 4.0;
        for (double c : {0.06, 0.11, 0.16})
            for (int h = 0; h < 360; h += 10) {
                const Srgb col = okLabToSrgb(okLchToOkLab({l, c, double(h)}));
                cands.push_back({col, srgbToOkLab(col)});
            }
    }
    std::uint64_t state = seed ? seed : 1;
    std::size_t first = static_cast<std::size_t>(splitmix(state) % cands.size());
    std::vector<std::size_t> chosen{first};
    std::vector<double> minDist(cands.size(),
                                std::numeric_limits<double>::max());
    while (chosen.size() < count && chosen.size() < cands.size()) {
        const Cand& last = cands[chosen.back()];
        std::size_t best = 0;
        double bestD = -1;
        for (std::size_t i = 0; i < cands.size(); ++i) {
            minDist[i] = std::min(minDist[i], deltaEOk(cands[i].lab, last.lab));
            if (minDist[i] > bestD) { bestD = minDist[i]; best = i; }
        }
        chosen.push_back(best);
    }
    for (std::size_t i : chosen) out.push_back(cands[i].color);
    return out;
}
std::vector<Srgb> temperaturePalette(double fromKelvin, double toKelvin,
                                     std::size_t steps) {
    std::vector<Srgb> out;
    if (steps == 0) return out;
    const double m0 = kelvinToMired(clampd(fromKelvin, kMinKelvin, kMaxKelvin));
    const double m1 = kelvinToMired(clampd(toKelvin, kMinKelvin, kMaxKelvin));
    for (std::size_t i = 0; i < steps; ++i) {
        const double t = steps == 1 ? 0.0 : double(i) / (steps - 1);
        out.push_back(kelvinToSrgb(miredToKelvin(m0 + t * (m1 - m0))));
    }
    return out;
}
std::vector<Srgb> gelPalette(GelCategory category, std::size_t count,
                             double sourceKelvin) {
    const std::vector<Gel> gels = gelsInCategory(category);
    std::vector<Srgb> out;
    if (gels.empty() || count == 0) return out;
    const std::size_t n = std::min(count, gels.size());
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t idx = n == 1 ? 0 : i * (gels.size() - 1) / (n - 1);
        out.push_back(gels[idx].previewSrgb(sourceKelvin));
    }
    return out;
}

// ---------------------------------------------------------- accessibility / CVD
AccessibleResult makeAccessible(const std::vector<Srgb>& colors,
                                const Srgb& background, double minContrast) {
    AccessibleResult result;
    result.allPass = true;
    for (const Srgb& c : colors) {
        Srgb chosen = c;
        if (contrastRatio(c, background) < minContrast) {
            const OkLch lch = okLabToOkLch(srgbToOkLab(c));
            auto atL = [&](double l) {
                return okLabToSrgb(okLchToOkLab({clamp01(l), lch.c, lch.hDeg}));
            };
            // Try darkening and lightening; keep the nearer passing L.
            std::optional<Srgb> best;
            double bestMove = std::numeric_limits<double>::max();
            for (double dir : {-1.0, 1.0}) {
                double lo = lch.l, hi = dir < 0 ? 0.0 : 1.0;
                if (contrastRatio(atL(hi), background) < minContrast) continue;
                for (int i = 0; i < 40; ++i) {
                    const double mid = (lo + hi) / 2.0;
                    if (contrastRatio(atL(mid), background) >= minContrast)
                        hi = mid;
                    else
                        lo = mid;
                }
                if (std::abs(hi - lch.l) < bestMove) {
                    bestMove = std::abs(hi - lch.l);
                    best = atL(hi);
                }
            }
            if (best) chosen = *best;
            else chosen = contrastRatio(atL(0.0), background) >
                                  contrastRatio(atL(1.0), background)
                              ? atL(0.0) : atL(1.0);
        }
        const double ratio = contrastRatio(chosen, background);
        if (ratio < minContrast) result.allPass = false;
        result.colors.push_back(chosen);
        result.contrasts.push_back(ratio);
    }
    return result;
}

const char* cvdTypeName(CvdType t) {
    switch (t) {
        case CvdType::Protanopia: return "Protanopia";
        case CvdType::Deuteranopia: return "Deuteranopia";
        case CvdType::Tritanopia: return "Tritanopia";
        case CvdType::Achromatopsia: return "Achromatopsia";
    }
    return "Protanopia";
}
Srgb simulateCvd(const Srgb& c, CvdType type, double severity) {
    // Simplified dichromacy simulation matrices (approximation).
    static const double kProtan[3][3] = {{0.567, 0.433, 0.0},
                                         {0.558, 0.442, 0.0},
                                         {0.0, 0.242, 0.758}};
    static const double kDeutan[3][3] = {{0.625, 0.375, 0.0},
                                         {0.700, 0.300, 0.0},
                                         {0.0, 0.300, 0.700}};
    static const double kTritan[3][3] = {{0.950, 0.050, 0.0},
                                         {0.0, 0.433, 0.567},
                                         {0.0, 0.475, 0.525}};
    const double (*m)[3] = type == CvdType::Protanopia ? kProtan
                           : type == CvdType::Deuteranopia ? kDeutan
                           : kTritan;
    const double s = clamp01(severity);
    Srgb sim;
    if (type == CvdType::Achromatopsia) {
        const double y = 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
        sim = {y, y, y};
    } else {
        const double in[3] = {c.r, c.g, c.b};
        double o[3];
        for (int r = 0; r < 3; ++r)
            o[r] = m[r][0] * in[0] + m[r][1] * in[1] + m[r][2] * in[2];
        sim = {o[0], o[1], o[2]};
    }
    return Srgb{c.r + s * (sim.r - c.r), c.g + s * (sim.g - c.g),
                c.b + s * (sim.b - c.b)}.clamped();
}
double paletteCvdScore(const std::vector<Srgb>& colors, CvdType type) {
    if (colors.size() < 2) return std::numeric_limits<double>::infinity();
    double minDe = std::numeric_limits<double>::max();
    for (std::size_t i = 0; i < colors.size(); ++i)
        for (std::size_t j = i + 1; j < colors.size(); ++j)
            minDe = std::min(minDe, deltaE2000Srgb(simulateCvd(colors[i], type),
                                                   simulateCvd(colors[j], type)));
    return minDe;
}
bool paletteDistinguishable(const std::vector<Srgb>& colors, double minDeltaE) {
    for (CvdType t : {CvdType::Protanopia, CvdType::Deuteranopia,
                      CvdType::Tritanopia})
        if (paletteCvdScore(colors, t) < minDeltaE) return false;
    return true;
}

// ---------------------------------------------------------- from pixels
std::vector<WeightedColor> paletteFromPixels(const std::vector<Srgb>& pixels,
                                             std::size_t count,
                                             int kmeansIterations) {
    std::vector<WeightedColor> out;
    if (pixels.empty() || count == 0) return out;
    // Deterministic stride sample for very large inputs.
    std::vector<Srgb> sample = pixels;
    const std::size_t kMaxSample = 20000;
    if (sample.size() > kMaxSample) {
        std::vector<Srgb> sub;
        const double stride = double(sample.size()) / kMaxSample;
        for (std::size_t i = 0; i < kMaxSample; ++i)
            sub.push_back(sample[static_cast<std::size_t>(i * stride)]);
        sample = std::move(sub);
    }
    // Median-cut.
    struct Box { std::vector<Srgb> px; };
    std::vector<Box> boxes{Box{sample}};
    auto channelRange = [](const Box& box, int& channel) {
        double mn[3] = {1, 1, 1}, mx[3] = {0, 0, 0};
        for (const Srgb& p : box.px) {
            const double v[3] = {p.r, p.g, p.b};
            for (int c = 0; c < 3; ++c) {
                mn[c] = std::min(mn[c], v[c]);
                mx[c] = std::max(mx[c], v[c]);
            }
        }
        channel = 0;
        for (int c = 1; c < 3; ++c)
            if (mx[c] - mn[c] > mx[channel] - mn[channel]) channel = c;
        return mx[channel] - mn[channel];
    };
    while (boxes.size() < count) {
        std::size_t bestBox = boxes.size();
        double bestScore = 0;
        int bestChannel = 0;
        for (std::size_t i = 0; i < boxes.size(); ++i) {
            if (boxes[i].px.size() < 2) continue;
            int ch = 0;
            const double range = channelRange(boxes[i], ch);
            const double score = range * std::sqrt(double(boxes[i].px.size()));
            if (score > bestScore) { bestScore = score; bestBox = i; bestChannel = ch; }
        }
        if (bestBox == boxes.size() || bestScore <= 0) break;
        Box box = std::move(boxes[bestBox]);
        boxes.erase(boxes.begin() + static_cast<long>(bestBox));
        auto key = [&](const Srgb& p) {
            return bestChannel == 0 ? p.r : bestChannel == 1 ? p.g : p.b;
        };
        std::sort(box.px.begin(), box.px.end(),
                  [&](const Srgb& a, const Srgb& b) { return key(a) < key(b); });
        const std::size_t mid = box.px.size() / 2;
        Box lo{std::vector<Srgb>(box.px.begin(), box.px.begin() + long(mid))};
        Box hi{std::vector<Srgb>(box.px.begin() + long(mid), box.px.end())};
        boxes.push_back(std::move(lo));
        boxes.push_back(std::move(hi));
    }
    std::vector<OkLab> centers;
    std::vector<double> weights;
    for (const Box& box : boxes) {
        double r = 0, g = 0, b = 0;
        for (const Srgb& p : box.px) { r += p.r; g += p.g; b += p.b; }
        const double n = double(box.px.size());
        centers.push_back(srgbToOkLab({r / n, g / n, b / n}));
        weights.push_back(n / double(sample.size()));
    }
    // Deterministic k-means refinement in OKLab.
    if (kmeansIterations > 0 && centers.size() > 1) {
        std::vector<OkLab> labs;
        labs.reserve(sample.size());
        for (const Srgb& p : sample) labs.push_back(srgbToOkLab(p));
        for (int iter = 0; iter < kmeansIterations; ++iter) {
            std::vector<OkLab> sum(centers.size());
            std::vector<std::size_t> cnt(centers.size(), 0);
            for (const OkLab& lab : labs) {
                std::size_t best = 0;
                double bestD = std::numeric_limits<double>::max();
                for (std::size_t i = 0; i < centers.size(); ++i) {
                    const double d = deltaEOk(lab, centers[i]);
                    if (d < bestD) { bestD = d; best = i; }
                }
                sum[best].l += lab.l; sum[best].a += lab.a; sum[best].b += lab.b;
                ++cnt[best];
            }
            bool moved = false;
            for (std::size_t i = 0; i < centers.size(); ++i) {
                if (cnt[i] == 0) { weights[i] = 0; continue; }
                const OkLab next{sum[i].l / cnt[i], sum[i].a / cnt[i],
                                 sum[i].b / cnt[i]};
                if (deltaEOk(next, centers[i]) > 1e-6) moved = true;
                centers[i] = next;
                weights[i] = double(cnt[i]) / double(sample.size());
            }
            if (!moved) break;
        }
    }
    for (std::size_t i = 0; i < centers.size(); ++i)
        if (weights[i] > 0)
            out.push_back({okLabToSrgb(centers[i]), weights[i]});
    std::sort(out.begin(), out.end(),
              [](const WeightedColor& a, const WeightedColor& b) {
                  return a.weight > b.weight;
              });
    return out;
}

// ---------------------------------------------------------- analysis / editing
PaletteAnalysis analyzePalette(const std::vector<Srgb>& colors,
                               double duplicateThreshold) {
    PaletteAnalysis a;
    a.count = colors.size();
    if (colors.empty()) return a;
    std::vector<double> hues;
    double lSum = 0, cSum = 0, wSum = 0;
    for (const Srgb& c : colors) {
        const OkLch lch = okLabToOkLch(srgbToOkLab(c));
        lSum += lch.l; cSum += lch.c; wSum += warmthOf(lch);
        if (lch.c > 0.02) hues.push_back(lch.hDeg);
    }
    a.meanLightness = lSum / colors.size();
    a.meanChroma = cSum / colors.size();
    a.warmth = wSum / colors.size();
    if (hues.size() >= 2) {
        std::sort(hues.begin(), hues.end());
        double largestGap = 0;
        for (std::size_t i = 0; i < hues.size(); ++i) {
            const double next = hues[(i + 1) % hues.size()] +
                                (i + 1 == hues.size() ? 360.0 : 0.0);
            largestGap = std::max(largestGap, next - hues[i]);
        }
        a.hueSpreadDeg = 360.0 - largestGap;
    }
    if (colors.size() >= 2) {
        a.minDeltaE = std::numeric_limits<double>::max();
        double sum = 0;
        std::size_t pairs = 0;
        for (std::size_t i = 0; i < colors.size(); ++i)
            for (std::size_t j = i + 1; j < colors.size(); ++j) {
                const double de = deltaE2000Srgb(colors[i], colors[j]);
                a.minDeltaE = std::min(a.minDeltaE, de);
                sum += de; ++pairs;
                if (de < duplicateThreshold) a.nearDuplicates.emplace_back(i, j);
            }
        a.meanDeltaE = sum / double(pairs);
    }
    return a;
}
std::vector<Srgb> sortPalette(std::vector<Srgb> colors, PaletteSortKey key) {
    auto keyOf = [&](const Srgb& c) {
        const OkLch lch = okLabToOkLch(srgbToOkLab(c));
        switch (key) {
            case PaletteSortKey::Hue: return lch.hDeg;
            case PaletteSortKey::Lightness: return lch.l;
            case PaletteSortKey::Chroma: return lch.c;
            case PaletteSortKey::Warmth: return warmthOf(lch);
        }
        return 0.0;
    };
    std::stable_sort(colors.begin(), colors.end(),
                     [&](const Srgb& a, const Srgb& b) {
                         return keyOf(a) < keyOf(b);
                     });
    return colors;
}
std::vector<Srgb> deduplicatePalette(const std::vector<Srgb>& colors,
                                     double minDeltaE) {
    std::vector<Srgb> out;
    for (const Srgb& c : colors) {
        bool dup = false;
        for (const Srgb& kept : out)
            if (deltaE2000Srgb(c, kept) < minDeltaE) { dup = true; break; }
        if (!dup) out.push_back(c);
    }
    return out;
}

std::string nearestColorName(const Srgb& c) {
    static const std::pair<const char*, const char*> kNames[] = {
        {"Black", "#000000"}, {"White", "#FFFFFF"}, {"Gray", "#808080"},
        {"Silver", "#C0C0C0"}, {"Red", "#E53935"}, {"Maroon", "#800000"},
        {"Crimson", "#DC143C"}, {"Orange", "#FB8C00"}, {"Amber", "#FFB300"},
        {"Gold", "#D4AF37"}, {"Yellow", "#FDD835"}, {"Olive", "#808000"},
        {"Lime", "#7CB342"}, {"Green", "#2E7D32"}, {"Mint", "#98FF98"},
        {"Teal", "#008080"}, {"Turquoise", "#40E0D0"}, {"Cyan", "#00ACC1"},
        {"Sky Blue", "#4FC3F7"}, {"Blue", "#1E88E5"}, {"Navy", "#1A237E"},
        {"Indigo", "#3949AB"}, {"Violet", "#8E24AA"}, {"Purple", "#6A1B9A"},
        {"Lavender", "#B39DDB"}, {"Magenta", "#D81B60"}, {"Pink", "#F48FB1"},
        {"Rose", "#EC407A"}, {"Coral", "#FF7F50"}, {"Salmon", "#FA8072"},
        {"Brown", "#6D4C41"}, {"Beige", "#E8DCC8"}, {"Cream", "#FFF8E1"},
    };
    std::string best = "Gray";
    double bestDe = std::numeric_limits<double>::max();
    for (const auto& [name, hex] : kNames) {
        const auto ref = Srgb::fromHex(hex);
        if (!ref) continue;
        const double de = deltaE2000Srgb(c, *ref);
        if (de < bestDe) { bestDe = de; best = name; }
    }
    return best;
}
std::vector<std::string> namePalette(const std::vector<Srgb>& colors) {
    std::map<std::string, int> seen;
    std::vector<std::string> out;
    for (const Srgb& c : colors) {
        std::string name = nearestColorName(c);
        const int n = ++seen[name];
        if (n > 1) name += " " + std::to_string(n);
        out.push_back(name);
    }
    return out;
}

Srgb blendColors(const Srgb& a, const Srgb& b, BlendMode mode, double alpha) {
    const LinearRgb la = a.toLinear(), lb = b.toLinear();
    auto chan = [&](double x, double y) {
        switch (mode) {
            case BlendMode::Normal: return y;
            case BlendMode::Multiply: return x * y;
            case BlendMode::Screen: return 1 - (1 - x) * (1 - y);
            case BlendMode::Overlay:
                return x < 0.5 ? 2 * x * y : 1 - 2 * (1 - x) * (1 - y);
            case BlendMode::Additive: return clamp01(x + y);
            case BlendMode::Subtractive: return clamp01(x + y - 1);
        }
        return y;
    };
    const LinearRgb blended{chan(la.r, lb.r), chan(la.g, lb.g),
                            chan(la.b, lb.b)};
    const double t = clamp01(alpha);
    return Srgb::fromLinear({la.r + t * (blended.r - la.r),
                             la.g + t * (blended.g - la.g),
                             la.b + t * (blended.b - la.b)});
}

// ---------------------------------------------------------- import / export
std::string paletteToCss(const std::vector<Srgb>& colors,
                         const std::string& prefix) {
    std::ostringstream os;
    os << ":root {\n";
    for (std::size_t i = 0; i < colors.size(); ++i)
        os << "  --" << prefix << '-' << (i + 1) << ": " << colors[i].toHex()
           << ";\n";
    os << "}\n";
    return os.str();
}
std::string paletteToJson(const std::vector<Srgb>& colors,
                          const std::string& name) {
    const std::vector<std::string> names = namePalette(colors);
    std::ostringstream os;
    os << "{\"name\":\"" << jsonEscape(name) << "\",\"colors\":[";
    for (std::size_t i = 0; i < colors.size(); ++i) {
        if (i) os << ',';
        os << "{\"name\":\"" << jsonEscape(names[i]) << "\",\"hex\":\""
           << colors[i].toHex() << "\"}";
    }
    os << "]}\n";
    return os.str();
}
std::string paletteToGpl(const std::vector<Srgb>& colors,
                         const std::string& name) {
    const std::vector<std::string> names = namePalette(colors);
    std::ostringstream os;
    os << "GIMP Palette\nName: " << name << "\nColumns: 4\n#\n";
    for (std::size_t i = 0; i < colors.size(); ++i) {
        const auto rgb = colors[i].to8bit();
        os << int(rgb[0]) << ' ' << int(rgb[1]) << ' ' << int(rgb[2]) << '\t'
           << names[i] << '\n';
    }
    return os.str();
}
std::string paletteToHexList(const std::vector<Srgb>& colors) {
    std::ostringstream os;
    for (const Srgb& c : colors) os << c.toHex() << '\n';
    return os.str();
}
std::vector<Srgb> parseHexPalette(const std::string& text) {
    std::vector<Srgb> out;
    auto isHex = [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') ||
               (ch >= 'A' && ch <= 'F');
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '#') continue;
        std::size_t len = 0;
        while (i + 1 + len < text.size() && isHex(text[i + 1 + len])) ++len;
        if (len == 6 || len == 3) {
            if (const auto c = Srgb::fromHex(text.substr(i, len + 1)))
                out.push_back(*c);
            i += len;
        }
    }
    return out;
}

} // namespace lumen::color2
