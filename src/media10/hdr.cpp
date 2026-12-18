// LUMEN media10 — HDR / exposure implementations. Virtual frames only.
#include "lumen/media10/hdr.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::media10 {
namespace {
std::uint8_t clampByte(double v) {
    if (!std::isfinite(v)) return 0;
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
double srgbToLinear(double c) {
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}
} // namespace

std::optional<FloatPixel> FloatFrame::at(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= w || y >= h) return std::nullopt;
    return pixels[std::size_t(y) * w + x];
}
bool FloatFrame::set(int x, int y, FloatPixel p) {
    if (!valid() || x < 0 || y < 0 || x >= w || y >= h) return false;
    pixels[std::size_t(y) * w + x] = p;
    return true;
}
double floatLuminance(FloatPixel p) {
    return 0.2126 * p.r + 0.7152 * p.g + 0.0722 * p.b;
}

FloatFrame frameToFloat(const ledvideo::Frame& frame, double exposureEv) {
    FloatFrame out;
    if (!frame.valid() || !std::isfinite(exposureEv)) return out;
    double scale = std::pow(2.0, exposureEv);
    out.w = frame.width(); out.h = frame.height();
    out.pixels.resize(std::size_t(out.w) * out.h);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            auto p = *frame.at(x, y);
            out.pixels[std::size_t(y) * out.w + x] = {
                float(srgbToLinear(p.r / 255.0) * scale),
                float(srgbToLinear(p.g / 255.0) * scale),
                float(srgbToLinear(p.b / 255.0) * scale)};
        }
    return out;
}

double toneMapValue(ToneMap op, double x) {
    if (!std::isfinite(x) || x <= 0) return 0;
    switch (op) {
        case ToneMap::None: return x;
        case ToneMap::Reinhard: return x / (1.0 + x);
        case ToneMap::Aces: { // Narkowicz approximation
            double v = x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14);
            return std::clamp(v, 0.0, 1.0);
        }
        case ToneMap::Filmic: { // Hable approximation, normalized
            auto curve = [](double v) {
                return ((v * (0.15 * v + 0.10 * 0.50) + 0.20 * 0.02) /
                        (v * (0.15 * v + 0.50) + 0.20 * 0.30)) - 0.02 / 0.30;
            };
            return std::clamp(curve(x) / curve(11.2), 0.0, 1.0);
        }
    }
    return x;
}

ledvideo::Frame floatToFrame(const FloatFrame& frame, double exposureEv,
                             ToneMap toneMap, double gamma) {
    if (!frame.valid() || !std::isfinite(exposureEv)) return {};
    double scale = std::pow(2.0, exposureEv);
    ledvideo::Frame out(frame.w, frame.h);
    auto encode = [&](float c) {
        double v = toneMapValue(toneMap, c * scale);
        if (gamma > 0) v = std::pow(std::clamp(v, 0.0, 1.0), 1.0 / gamma);
        return clampByte(v * 255.0);
    };
    for (int y = 0; y < frame.h; ++y)
        for (int x = 0; x < frame.w; ++x) {
            auto p = frame.pixels[std::size_t(y) * frame.w + x];
            out.set(x, y, {encode(p.r), encode(p.g), encode(p.b), 255});
        }
    return out;
}

// ---- RGBE ---------------------------------------------------------------------
std::array<std::uint8_t, 4> encodeRgbe(FloatPixel p) {
    double m = std::max({double(p.r), double(p.g), double(p.b)});
    if (!(m > 1e-32) || !std::isfinite(m)) return {0, 0, 0, 0};
    int e = 0;
    double mantissa = std::frexp(m, &e); // m = mantissa * 2^e, mantissa in [0.5,1)
    double scale = mantissa * 256.0 / m;
    auto q = [&](float c) {
        return std::uint8_t(std::clamp(std::lround(std::max(0.0f, c) * scale), 0L, 255L));
    };
    return {q(p.r), q(p.g), q(p.b), std::uint8_t(std::clamp(e + 128, 0, 255))};
}
FloatPixel decodeRgbe(const std::array<std::uint8_t, 4>& rgbe) {
    if (rgbe[3] == 0) return {};
    double scale = std::ldexp(1.0, int(rgbe[3]) - 128 - 8);
    return {float(rgbe[0] * scale), float(rgbe[1] * scale), float(rgbe[2] * scale)};
}
std::vector<std::uint8_t> encodeRgbeFrame(const FloatFrame& frame) {
    if (!frame.valid()) return {};
    std::vector<std::uint8_t> out;
    out.reserve(frame.pixels.size() * 4);
    for (auto p : frame.pixels) {
        auto e = encodeRgbe(p);
        out.insert(out.end(), e.begin(), e.end());
    }
    return out;
}
std::optional<FloatFrame> decodeRgbeFrame(const std::vector<std::uint8_t>& bytes,
                                          int w, int h) {
    if (w <= 0 || h <= 0 || bytes.size() != std::size_t(w) * h * 4) return std::nullopt;
    FloatFrame out;
    out.w = w; out.h = h;
    out.pixels.resize(std::size_t(w) * h);
    for (std::size_t i = 0; i < out.pixels.size(); ++i)
        out.pixels[i] = decodeRgbe({bytes[4 * i], bytes[4 * i + 1],
                                    bytes[4 * i + 2], bytes[4 * i + 3]});
    return out;
}

// ---- brackets / exposure ---------------------------------------------------------
FloatFrame mergeBrackets(const std::vector<ledvideo::Frame>& brackets,
                         const std::vector<double>& exposureEvs) {
    FloatFrame out;
    if (brackets.empty() || brackets.size() != exposureEvs.size()) return out;
    const int w = brackets[0].width(), h = brackets[0].height();
    for (std::size_t i = 0; i < brackets.size(); ++i)
        if (!brackets[i].valid() || brackets[i].width() != w ||
            brackets[i].height() != h || !std::isfinite(exposureEvs[i]))
            return out;
    out.w = w; out.h = h;
    out.pixels.assign(std::size_t(w) * h, {});
    // Hat weight peaks at mid-tone, vanishes at clipped/crushed ends.
    auto weight = [](double v) {
        double t = std::clamp(v, 0.0, 1.0);
        return std::min(t, 1.0 - t) * 2.0 + 1e-4;
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double r = 0, g = 0, b = 0, wsum = 0;
            for (std::size_t i = 0; i < brackets.size(); ++i) {
                auto p = *brackets[i].at(x, y);
                double inv = std::pow(2.0, -exposureEvs[i]);
                double wr = weight(p.r / 255.0), wg = weight(p.g / 255.0),
                       wb = weight(p.b / 255.0);
                r += wr * srgbToLinear(p.r / 255.0) * inv;
                g += wg * srgbToLinear(p.g / 255.0) * inv;
                b += wb * srgbToLinear(p.b / 255.0) * inv;
                wsum += (wr + wg + wb) / 3.0;
            }
            // Per-channel weights differ; normalize each by its own sum.
            double wrS = 0, wgS = 0, wbS = 0;
            for (std::size_t i = 0; i < brackets.size(); ++i) {
                auto p = *brackets[i].at(x, y);
                wrS += weight(p.r / 255.0);
                wgS += weight(p.g / 255.0);
                wbS += weight(p.b / 255.0);
            }
            (void)wsum;
            out.pixels[std::size_t(y) * w + x] = {
                float(wrS > 0 ? r / wrS : 0), float(wgS > 0 ? g / wgS : 0),
                float(wbS > 0 ? b / wbS : 0)};
        }
    return out;
}

std::vector<std::uint64_t> evHistogram(const FloatFrame& frame, int bins,
                                       double minEv, double maxEv) {
    if (!frame.valid() || bins <= 0 || !(maxEv > minEv)) return {};
    std::vector<std::uint64_t> out(bins, 0);
    for (auto p : frame.pixels) {
        double luma = floatLuminance(p);
        double ev = luma > 0 ? std::log2(luma) : minEv;
        int b = int((ev - minEv) / (maxEv - minEv) * bins);
        out[std::clamp(b, 0, bins - 1)]++;
    }
    return out;
}

namespace {
std::vector<double> sortedLumas(const FloatFrame& frame) {
    std::vector<double> v;
    v.reserve(frame.pixels.size());
    for (auto p : frame.pixels) v.push_back(floatLuminance(p));
    std::sort(v.begin(), v.end());
    return v;
}
double percentile(const std::vector<double>& sorted, double q) {
    if (sorted.empty()) return 0;
    std::size_t i = std::min(sorted.size() - 1,
                             std::size_t(std::clamp(q, 0.0, 1.0) * sorted.size()));
    return sorted[i];
}
} // namespace

ExposureStats exposureStats(const FloatFrame& frame, double targetMedian) {
    ExposureStats s;
    if (!frame.valid()) return s;
    auto lumas = sortedLumas(frame);
    double sum = 0;
    std::size_t clipped = 0, crushed = 0;
    for (double l : lumas) {
        sum += l;
        if (l >= 0.99) ++clipped;
        if (l <= 0.01) ++crushed;
    }
    s.meanLuma = sum / double(lumas.size());
    s.medianLuma = percentile(lumas, 0.5);
    s.p95Luma = percentile(lumas, 0.95);
    s.clippedFraction = double(clipped) / double(lumas.size());
    s.crushedFraction = double(crushed) / double(lumas.size());
    if (s.medianLuma > 0 && targetMedian > 0)
        s.suggestedEv = std::clamp(std::log2(targetMedian / s.medianLuma), -6.0, 6.0);
    s.valid = true;
    return s;
}

std::vector<double> suggestBracketEvs(const FloatFrame& scene, double baseEv,
                                      int maxShots) {
    if (!scene.valid() || maxShots <= 0 || !std::isfinite(baseEv)) return {};
    auto lumas = sortedLumas(scene);
    double lo = percentile(lumas, 0.01), hi = percentile(lumas, 0.99);
    double spread = (lo > 0 && hi > lo) ? std::log2(hi / lo) : 0;
    // One shot covers ~8 EV usefully; add a shot per extra ~4 EV, step 2.
    int shots = 1 + int(std::max(0.0, spread - 8.0) / 4.0 + 0.5);
    shots = std::clamp(shots, 1, maxShots);
    if (shots % 2 == 0) shots = std::min(maxShots, shots + 1);
    std::vector<double> out;
    int half = shots / 2;
    for (int i = -half; i <= half; ++i) out.push_back(baseEv + 2.0 * i);
    return out;
}

// ---- overlays ---------------------------------------------------------------------
ledvideo::Frame renderFalseColor(const ledvideo::Frame& frame) {
    if (!frame.valid()) return {};
    ledvideo::Frame out(frame.width(), frame.height());
    for (int y = 0; y < frame.height(); ++y)
        for (int x = 0; x < frame.width(); ++x) {
            double l = frame.at(x, y)->luminance();
            ledvideo::Pixel c;
            if (l < 0.02) c = {128, 0, 180, 255};        // crushed
            else if (l < 0.18) c = {30, 60, 220, 255};   // shadow
            else if (l < 0.45) c = {40, 180, 80, 255};   // mid
            else if (l < 0.70) c = {230, 210, 60, 255};  // skin-ish/high-mid
            else if (l < 0.95) c = {240, 130, 30, 255};  // near clip
            else c = {235, 30, 30, 255};                 // clipped
            out.set(x, y, c);
        }
    return out;
}

ledvideo::Frame renderZebra(const ledvideo::Frame& frame, double threshold,
                            int stripePeriodPx, int stripePhase) {
    if (!frame.valid()) return {};
    if (stripePeriodPx < 2) stripePeriodPx = 2;
    ledvideo::Frame out = frame;
    for (int y = 0; y < frame.height(); ++y)
        for (int x = 0; x < frame.width(); ++x) {
            auto p = *frame.at(x, y);
            if (p.luminance() < threshold) continue;
            int band = ((x + y + stripePhase) % stripePeriodPx + stripePeriodPx) %
                       stripePeriodPx;
            if (band < stripePeriodPx / 2)
                out.set(x, y, {255, 0, 200, 255});
            else
                out.set(x, y, {std::uint8_t(p.r / 2), std::uint8_t(p.g / 2),
                               std::uint8_t(p.b / 2), 255});
        }
    return out;
}

ledvideo::Frame renderFocusPeaking(const ledvideo::Frame& frame, double threshold,
                                   ledvideo::Pixel color) {
    if (!frame.valid()) return {};
    const int w = frame.width(), h = frame.height();
    ledvideo::Frame out(w, h);
    auto luma = [&](int x, int y) {
        x = std::clamp(x, 0, w - 1); y = std::clamp(y, 0, h - 1);
        return frame.at(x, y)->luminance();
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double gx = (luma(x + 1, y - 1) + 2 * luma(x + 1, y) + luma(x + 1, y + 1)) -
                        (luma(x - 1, y - 1) + 2 * luma(x - 1, y) + luma(x - 1, y + 1));
            double gy = (luma(x - 1, y + 1) + 2 * luma(x, y + 1) + luma(x + 1, y + 1)) -
                        (luma(x - 1, y - 1) + 2 * luma(x, y - 1) + luma(x + 1, y - 1));
            double mag = std::hypot(gx, gy) / 4.0;
            if (mag >= threshold) {
                out.set(x, y, color);
            } else {
                auto v = clampByte(frame.at(x, y)->luminance() * 255.0);
                out.set(x, y, {v, v, v, 255});
            }
        }
    return out;
}

double overThresholdFraction(const ledvideo::Frame& frame, double threshold) {
    if (!frame.valid()) return 0;
    std::size_t over = 0;
    for (const auto& p : frame.pixels())
        if (p.luminance() >= threshold) ++over;
    return double(over) / double(frame.pixelCount());
}

} // namespace lumen::media10
