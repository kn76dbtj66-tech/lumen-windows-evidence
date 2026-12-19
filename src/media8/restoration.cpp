#include "lumen/media8/restoration.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace lumen::media8 {
namespace {
using ledvideo::Frame;
using ledvideo::Pixel;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
double luma255(Pixel p) { return p.luminance() * 255.0; }
Pixel atClamped(const Frame& f, int x, int y) {
    x = std::clamp(x, 0, f.width() - 1);
    y = std::clamp(y, 0, f.height() - 1);
    return *f.at(x, y);
}
Frame boxBlur(const Frame& f, int radius) {
    Frame out(f.width(), f.height());
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            double s[4] = {0, 0, 0, 0};
            int n = 0;
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) {
                    Pixel p = atClamped(f, x + dx, y + dy);
                    s[0] += p.r; s[1] += p.g; s[2] += p.b; s[3] += p.a; ++n;
                }
            out.set(x, y, {clampByte(s[0] / n), clampByte(s[1] / n),
                           clampByte(s[2] / n), clampByte(s[3] / n)});
        }
    return out;
}
} // namespace

std::string toString(DenoiseMode m) {
    switch (m) {
        case DenoiseMode::None: return "none";
        case DenoiseMode::Median3: return "median3";
        case DenoiseMode::Bilateral: return "bilateral";
        case DenoiseMode::Temporal: return "temporal";
    }
    return "none";
}
std::optional<DenoiseMode> denoiseModeFromString(const std::string& s) {
    if (s == "none") return DenoiseMode::None;
    if (s == "median3" || s == "median") return DenoiseMode::Median3;
    if (s == "bilateral") return DenoiseMode::Bilateral;
    if (s == "temporal") return DenoiseMode::Temporal;
    return std::nullopt;
}
std::string toString(DeinterlaceMode m) {
    switch (m) {
        case DeinterlaceMode::Weave: return "weave";
        case DeinterlaceMode::Bob: return "bob";
        case DeinterlaceMode::MotionAdaptive: return "motion-adaptive";
    }
    return "weave";
}
std::optional<DeinterlaceMode> deinterlaceModeFromString(const std::string& s) {
    if (s == "weave") return DeinterlaceMode::Weave;
    if (s == "bob") return DeinterlaceMode::Bob;
    if (s == "motion-adaptive" || s == "motion") return DeinterlaceMode::MotionAdaptive;
    return std::nullopt;
}

double estimateNoiseSigma(const Frame& f) {
    if (!f.valid() || f.width() < 2) return 0;
    std::vector<double> diffs;
    diffs.reserve(std::size_t(f.width() - 1) * f.height());
    for (int y = 0; y < f.height(); ++y)
        for (int x = 1; x < f.width(); ++x)
            diffs.push_back(std::abs(luma255(*f.at(x, y)) - luma255(*f.at(x - 1, y))));
    std::nth_element(diffs.begin(), diffs.begin() + diffs.size() / 2, diffs.end());
    double median = diffs[diffs.size() / 2];
    // For gaussian noise, MAD of differences -> sigma: median|d| = 0.6745*sqrt2*sigma.
    return median / (0.6745 * std::sqrt(2.0));
}

double blockinessScore(const Frame& f, int blockSize) {
    if (!f.valid() || f.width() < 3 || blockSize < 2) return 0;
    double bSum = 0, iSum = 0;
    long bN = 0, iN = 0;
    for (int y = 0; y < f.height(); ++y)
        for (int x = 1; x < f.width(); ++x) {
            double d = std::abs(luma255(*f.at(x, y)) - luma255(*f.at(x - 1, y)));
            if (x % blockSize == 0) { bSum += d; ++bN; }
            else { iSum += d; ++iN; }
        }
    if (!bN || !iN) return 0;
    double excess = bSum / bN - iSum / iN;
    return clamp01(excess / 32.0);
}

double bandingScore(const Frame& f) {
    if (!f.valid() || f.width() < 4) return 0;
    long band = 0, total = 0;
    for (int y = 0; y < f.height(); ++y)
        for (int x = 2; x < f.width(); ++x) {
            double a = luma255(*f.at(x - 2, y)), b = luma255(*f.at(x - 1, y)),
                   c = luma255(*f.at(x, y));
            ++total;
            // Flat-flat then a 1..2 level step: classic contour band edge.
            if (std::abs(b - a) < 0.5 && std::abs(c - b) >= 0.5 &&
                std::abs(c - b) <= 2.5)
                ++band;
        }
    return total ? clamp01(double(band) / double(total) * 4.0) : 0;
}

double detailScore(const Frame& f) {
    if (!f.valid() || f.width() < 3 || f.height() < 3) return 0;
    double mean = 0, sq = 0;
    long n = 0;
    for (int y = 1; y + 1 < f.height(); ++y)
        for (int x = 1; x + 1 < f.width(); ++x) {
            double lap = 4 * luma255(*f.at(x, y)) - luma255(*f.at(x - 1, y)) -
                         luma255(*f.at(x + 1, y)) - luma255(*f.at(x, y - 1)) -
                         luma255(*f.at(x, y + 1));
            mean += lap; sq += lap * lap; ++n;
        }
    if (!n) return 0;
    mean /= n;
    return std::max(0.0, sq / n - mean * mean);
}

Frame medianDenoise(const Frame& f) {
    if (!f.valid()) return {};
    Frame out(f.width(), f.height());
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            std::array<int, 9> ch[3];
            int i = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    Pixel p = atClamped(f, x + dx, y + dy);
                    ch[0][i] = p.r; ch[1][i] = p.g; ch[2][i] = p.b; ++i;
                }
            std::uint8_t v[3];
            for (int c = 0; c < 3; ++c) {
                std::nth_element(ch[c].begin(), ch[c].begin() + 4, ch[c].end());
                v[c] = std::uint8_t(ch[c][4]);
            }
            out.set(x, y, {v[0], v[1], v[2], f.at(x, y)->a});
        }
    return out;
}

Frame bilateralDenoise(const Frame& f, double sigmaPx, double sigmaLevels) {
    if (!f.valid()) return {};
    sigmaPx = std::clamp(sigmaPx, 0.1, 8.0);
    sigmaLevels = std::clamp(sigmaLevels, 1.0, 255.0);
    int radius = std::max(1, int(std::ceil(2 * sigmaPx)));
    Frame out(f.width(), f.height());
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            Pixel c = *f.at(x, y);
            double s[3] = {0, 0, 0}, wSum = 0;
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) {
                    Pixel p = atClamped(f, x + dx, y + dy);
                    double dCol = std::sqrt(std::pow(p.r - c.r, 2) +
                                            std::pow(p.g - c.g, 2) +
                                            std::pow(p.b - c.b, 2));
                    double w = std::exp(-(dx * dx + dy * dy) / (2 * sigmaPx * sigmaPx)) *
                               std::exp(-(dCol * dCol) / (2 * sigmaLevels * sigmaLevels));
                    s[0] += w * p.r; s[1] += w * p.g; s[2] += w * p.b; wSum += w;
                }
            out.set(x, y, {clampByte(s[0] / wSum), clampByte(s[1] / wSum),
                           clampByte(s[2] / wSum), c.a});
        }
    return out;
}

Frame temporalDenoise(const Frame& prev, const Frame& cur, const Frame& next,
                      double strength01, double motionThresholdLevels) {
    if (!cur.valid() || prev.width() != cur.width() ||
        prev.height() != cur.height() || next.width() != cur.width() ||
        next.height() != cur.height())
        return {};
    double s = clamp01(strength01);
    Frame out(cur.width(), cur.height());
    for (int y = 0; y < cur.height(); ++y)
        for (int x = 0; x < cur.width(); ++x) {
            Pixel c = *cur.at(x, y);
            double sum[3] = {double(c.r), double(c.g), double(c.b)};
            int n = 1;
            for (const Frame* nb : {&prev, &next}) {
                Pixel p = *nb->at(x, y);
                if (std::abs(luma255(p) - luma255(c)) <= motionThresholdLevels) {
                    sum[0] += p.r; sum[1] += p.g; sum[2] += p.b; ++n;
                }
            }
            auto mix = [&](double curV, double avg) {
                return clampByte(curV * (1 - s) + avg * s);
            };
            out.set(x, y, {mix(c.r, sum[0] / n), mix(c.g, sum[1] / n),
                           mix(c.b, sum[2] / n), c.a});
        }
    return out;
}

Frame deblock(const Frame& f, int blockSize, double strength01) {
    if (!f.valid() || blockSize < 2) return {};
    double s = clamp01(strength01);
    Frame out = f;
    // Horizontal boundaries: blend the two columns straddling each grid line
    // toward their mean, weighted by strength/2 each.
    for (int x = blockSize; x < f.width(); x += blockSize)
        for (int y = 0; y < f.height(); ++y) {
            Pixel a = *f.at(x - 1, y), b = *f.at(x, y);
            auto blend = [&](int av, int bv, bool left) {
                double mean = (av + bv) / 2.0;
                return clampByte((left ? av : bv) * (1 - s / 2) + mean * (s / 2));
            };
            out.set(x - 1, y, {blend(a.r, b.r, true), blend(a.g, b.g, true),
                               blend(a.b, b.b, true), a.a});
            out.set(x, y, {blend(a.r, b.r, false), blend(a.g, b.g, false),
                           blend(a.b, b.b, false), b.a});
        }
    Frame src = out;
    for (int y = blockSize; y < f.height(); y += blockSize)
        for (int x = 0; x < f.width(); ++x) {
            Pixel a = *src.at(x, y - 1), b = *src.at(x, y);
            auto blend = [&](int av, int bv, bool top) {
                double mean = (av + bv) / 2.0;
                return clampByte((top ? av : bv) * (1 - s / 2) + mean * (s / 2));
            };
            out.set(x, y - 1, {blend(a.r, b.r, true), blend(a.g, b.g, true),
                               blend(a.b, b.b, true), a.a});
            out.set(x, y, {blend(a.r, b.r, false), blend(a.g, b.g, false),
                           blend(a.b, b.b, false), b.a});
        }
    return out;
}

Frame deband(const Frame& f, double strength01, double ditherLevels) {
    if (!f.valid()) return {};
    double s = clamp01(strength01);
    Frame blur = boxBlur(f, 1);
    static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6},
                                    {3, 11, 1, 9}, {15, 7, 13, 5}};
    Frame out(f.width(), f.height());
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            Pixel c = *f.at(x, y), b = *blur.at(x, y);
            double grad = std::abs(luma255(atClamped(f, x + 1, y)) -
                                   luma255(atClamped(f, x - 1, y))) +
                          std::abs(luma255(atClamped(f, x, y + 1)) -
                                   luma255(atClamped(f, x, y - 1)));
            double w = s * clamp01(1.0 - grad / 24.0);  // only smooth areas
            double dither = (bayer[y % 4][x % 4] / 15.0 - 0.5) * 2 * ditherLevels;
            auto mix = [&](int cv, int bv) {
                return clampByte(cv * (1 - w) + bv * w + dither * s);
            };
            out.set(x, y, {mix(c.r, b.r), mix(c.g, b.g), mix(c.b, b.b), c.a});
        }
    return out;
}

Frame unsharpMask(const Frame& f, double amount, int radius) {
    if (!f.valid()) return {};
    amount = std::clamp(amount, 0.0, 4.0);
    radius = std::clamp(radius, 1, 8);
    Frame blur = boxBlur(f, radius);
    Frame out(f.width(), f.height());
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            Pixel c = *f.at(x, y), b = *blur.at(x, y);
            auto sh = [&](int cv, int bv) { return clampByte(cv + amount * (cv - bv)); };
            out.set(x, y, {sh(c.r, b.r), sh(c.g, b.g), sh(c.b, b.b), c.a});
        }
    return out;
}

Frame deinterlace(const Frame& in, DeinterlaceMode mode, bool topFieldFirst,
                  const Frame* prev) {
    if (!in.valid()) return {};
    if (mode == DeinterlaceMode::Weave) return in;
    int keepParity = topFieldFirst ? 0 : 1;
    bool havePrev = prev && prev->width() == in.width() && prev->height() == in.height();
    Frame out = in;
    for (int y = 0; y < in.height(); ++y) {
        if (y % 2 == keepParity) continue;
        for (int x = 0; x < in.width(); ++x) {
            if (mode == DeinterlaceMode::MotionAdaptive && havePrev &&
                std::abs(luma255(*in.at(x, y)) - luma255(*prev->at(x, y))) <= 8.0)
                continue;  // static: woven line is correct
            Pixel a = atClamped(in, x, y - 1), b = atClamped(in, x, y + 1);
            out.set(x, y, {clampByte((a.r + b.r) / 2.0), clampByte((a.g + b.g) / 2.0),
                           clampByte((a.b + b.b) / 2.0), in.at(x, y)->a});
        }
    }
    return out;
}

std::vector<CameraPoint> smoothCameraPath(const std::vector<CameraPoint>& path,
                                          int window, double strength01) {
    double s = clamp01(strength01);
    int half = std::max(0, window / 2);
    std::vector<CameraPoint> out = path;
    for (std::size_t i = 0; i < path.size(); ++i) {
        std::size_t lo = i > std::size_t(half) ? i - half : 0;
        std::size_t hi = std::min(path.size() - 1, i + half);
        double x = 0, y = 0, r = 0;
        for (std::size_t j = lo; j <= hi; ++j) {
            x += path[j].xPx; y += path[j].yPx; r += path[j].rotDeg;
        }
        double n = double(hi - lo + 1);
        out[i].xPx = path[i].xPx * (1 - s) + (x / n) * s;
        out[i].yPx = path[i].yPx * (1 - s) + (y / n) * s;
        out[i].rotDeg = path[i].rotDeg * (1 - s) + (r / n) * s;
    }
    return out;
}

std::vector<CameraPoint> stabilizationCorrections(
    const std::vector<CameraPoint>& original,
    const std::vector<CameraPoint>& smoothed) {
    std::vector<CameraPoint> out;
    std::size_t n = std::min(original.size(), smoothed.size());
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i)
        out.push_back({original[i].timeSec, smoothed[i].xPx - original[i].xPx,
                       smoothed[i].yPx - original[i].yPx,
                       smoothed[i].rotDeg - original[i].rotDeg});
    return out;
}

CropBudget stabilizationCrop(const std::vector<CameraPoint>& corrections,
                             int frameW, int frameH, double maxScale) {
    CropBudget budget;
    if (frameW <= 0 || frameH <= 0) return budget;
    double maxDx = 0, maxDy = 0;
    double diag = std::hypot(frameW, frameH) / 2.0;
    for (const auto& c : corrections) {
        double rotPx = std::abs(std::sin(c.rotDeg * M_PI / 180.0)) * diag;
        maxDx = std::max(maxDx, std::abs(c.xPx) + rotPx * frameW / (frameW + frameH));
        maxDy = std::max(maxDy, std::abs(c.yPx) + rotPx * frameH / (frameW + frameH));
    }
    budget.cropXPx = int(std::ceil(2 * maxDx));
    budget.cropYPx = int(std::ceil(2 * maxDy));
    double sx = frameW > budget.cropXPx
                    ? double(frameW) / (frameW - budget.cropXPx) : 1e9;
    double sy = frameH > budget.cropYPx
                    ? double(frameH) / (frameH - budget.cropYPx) : 1e9;
    budget.scale = std::max({1.0, sx, sy});
    budget.feasible = budget.scale <= maxScale;
    return budget;
}

Frame translateFrame(const Frame& f, double dx, double dy, Pixel fill) {
    if (!f.valid()) return {};
    Frame out(f.width(), f.height(), fill);
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            double sx = x - dx, sy = y - dy;
            if (sx < -0.5 || sy < -0.5 || sx > f.width() - 0.5 ||
                sy > f.height() - 0.5)
                continue;
            out.set(x, y, f.sampleUv((sx + 0.5) / f.width(),
                                     (sy + 0.5) / f.height()));
        }
    return out;
}

std::string RestorationPlan::serialize() const {
    char buf[256];
    std::snprintf(buf, sizeof buf, "denoise=%s;strength=%.4f;deblock=%d/%.4f;"
                                   "deband=%d;sharpen=%.4f;confidence=%.4f",
                  toString(denoise).c_str(), denoiseStrength01,
                  deblockSuggested ? 1 : 0, deblockStrength01,
                  debandSuggested ? 1 : 0, sharpenAmount, confidence01);
    return buf;  // reason is free text and intentionally not serialized
}
std::optional<RestorationPlan> RestorationPlan::parse(const std::string& text) {
    RestorationPlan p;
    bool haveDenoise = false;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t semi = text.find(';', pos);
        std::string part = text.substr(pos, semi == std::string::npos
                                                ? std::string::npos : semi - pos);
        auto eq = part.find('=');
        if (eq == std::string::npos) return std::nullopt;
        std::string key = part.substr(0, eq), val = part.substr(eq + 1);
        try {
            if (key == "denoise") {
                auto m = denoiseModeFromString(val);
                if (!m) return std::nullopt;
                p.denoise = *m; haveDenoise = true;
            } else if (key == "strength") p.denoiseStrength01 = std::stod(val);
            else if (key == "deblock") {
                auto slash = val.find('/');
                if (slash == std::string::npos) return std::nullopt;
                p.deblockSuggested = std::stoi(val.substr(0, slash)) != 0;
                p.deblockStrength01 = std::stod(val.substr(slash + 1));
            } else if (key == "deband") p.debandSuggested = std::stoi(val) != 0;
            else if (key == "sharpen") p.sharpenAmount = std::stod(val);
            else if (key == "confidence") p.confidence01 = std::stod(val);
            else return std::nullopt;
        } catch (...) { return std::nullopt; }
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }
    if (!haveDenoise) return std::nullopt;
    p.denoiseStrength01 = clamp01(p.denoiseStrength01);
    p.deblockStrength01 = clamp01(p.deblockStrength01);
    p.sharpenAmount = std::clamp(p.sharpenAmount, 0.0, 4.0);
    p.confidence01 = clamp01(p.confidence01);
    return p;
}

RestorationPlan suggestRestoration(const Frame& f) {
    RestorationPlan p;
    if (!f.valid()) { p.reason = "invalid frame: no suggestion"; return p; }
    double sigma = estimateNoiseSigma(f);
    double block = blockinessScore(f);
    double band = bandingScore(f);
    double detail = detailScore(f);
    if (sigma >= 14) { p.denoise = DenoiseMode::Median3; p.denoiseStrength01 = 0.9; }
    else if (sigma >= 5) { p.denoise = DenoiseMode::Bilateral; p.denoiseStrength01 = clamp01(sigma / 20.0); }
    else if (sigma >= 2) { p.denoise = DenoiseMode::Temporal; p.denoiseStrength01 = 0.4; }
    p.deblockSuggested = block >= 0.25;
    p.deblockStrength01 = p.deblockSuggested ? clamp01(block) : 0;
    p.debandSuggested = band >= 0.3;
    // Sharpen only soft-but-clean frames; sharpening noise/blocking is harmful.
    p.sharpenAmount = (detail < 120 && sigma < 5 && block < 0.25) ? 0.5 : 0.0;
    p.confidence01 = clamp01(0.45 + 0.15 * (sigma >= 2) + 0.15 * p.deblockSuggested +
                             0.15 * p.debandSuggested + 0.1 * (p.sharpenAmount > 0));
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "noise sigma %.1f levels, blockiness %.2f, banding %.2f, "
                  "detail %.0f -> denoise=%s (suggest-only, not applied)",
                  sigma, block, band, detail, toString(p.denoise).c_str());
    p.reason = buf;
    return p;
}

} // namespace lumen::media8
