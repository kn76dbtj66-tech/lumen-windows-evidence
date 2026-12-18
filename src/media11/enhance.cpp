// LUMEN media11 — enhancement implementation. See enhance.hpp.
#include "lumen/media11/enhance.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace lumen::media11 {
namespace {
using ledvideo::Frame;
using ledvideo::Pixel;
double clampd(double v, double lo, double hi) { return std::clamp(v, lo, hi); }
std::uint8_t byte(double v) {
    return std::uint8_t(std::lround(clampd(v, 0.0, 255.0)));
}
double luma255(Pixel p) { return 0.2126 * p.r + 0.7152 * p.g + 0.0722 * p.b; }
int lumaBin(Pixel p) { return std::clamp(int(std::lround(luma255(p))), 0, 255); }

// Apply a luma mapping table (0..255 -> 0..255) preserving colour ratio.
Frame applyLumaMap(const Frame& f, const std::array<double, 256>& map,
                   double strength) {
    Frame out = f;
    for (auto& p : out.pixels()) {
        double y = luma255(p);
        double target = map[std::clamp(int(std::lround(y)), 0, 255)];
        double yNew = y + strength * (target - y);
        if (y > 1e-6) {
            double s = yNew / y;
            p.r = byte(p.r * s); p.g = byte(p.g * s); p.b = byte(p.b * s);
        } else {
            p.r = p.g = p.b = byte(yNew);
        }
    }
    return out;
}
std::array<double, 256> cdfMap(const std::array<std::uint64_t, 256>& hist,
                               std::uint64_t total) {
    std::array<double, 256> map{};
    std::uint64_t cdf = 0, cdfMin = 0;
    for (int i = 0; i < 256; ++i) {
        cdf += hist[i];
        if (cdfMin == 0 && cdf > 0) cdfMin = cdf;
    }
    cdf = 0;
    double denom = double(total > cdfMin ? total - cdfMin : 1);
    for (int i = 0; i < 256; ++i) {
        cdf += hist[i];
        map[i] = total == cdfMin ? double(i)
                                 : clampd((double(cdf) - double(cdfMin)) / denom, 0, 1) * 255.0;
    }
    return map;
}
// Integral-image box blur of a scalar plane (clamped borders).
std::vector<double> boxBlur(const std::vector<double>& in, int w, int h, int r) {
    std::vector<double> integ(std::size_t(w + 1) * (h + 1), 0.0);
    for (int y = 0; y < h; ++y) {
        double rowSum = 0;
        for (int x = 0; x < w; ++x) {
            rowSum += in[std::size_t(y) * w + x];
            integ[std::size_t(y + 1) * (w + 1) + x + 1] =
                integ[std::size_t(y) * (w + 1) + x + 1] + rowSum;
        }
    }
    std::vector<double> out(in.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int x0 = std::max(0, x - r), x1 = std::min(w - 1, x + r);
            int y0 = std::max(0, y - r), y1 = std::min(h - 1, y + r);
            double s = integ[std::size_t(y1 + 1) * (w + 1) + x1 + 1] -
                       integ[std::size_t(y0) * (w + 1) + x1 + 1] -
                       integ[std::size_t(y1 + 1) * (w + 1) + x0] +
                       integ[std::size_t(y0) * (w + 1) + x0];
            out[std::size_t(y) * w + x] = s / double((x1 - x0 + 1) * (y1 - y0 + 1));
        }
    return out;
}
} // namespace

ChannelStats channelStats(const Frame& f) {
    ChannelStats s;
    if (!f.valid()) return s;
    s.valid = true;
    s.minV = {255, 255, 255};
    std::array<double, 3> sum{0, 0, 0}, sum2{0, 0, 0};
    double ySum = 0, ySum2 = 0;
    std::uint64_t clipped = 0, crushed = 0;
    for (Pixel p : f.pixels()) {
        std::array<int, 3> c{p.r, p.g, p.b};
        for (int i = 0; i < 3; ++i) {
            sum[i] += c[i]; sum2[i] += double(c[i]) * c[i];
            s.minV[i] = std::min(s.minV[i], c[i]);
            s.maxV[i] = std::max(s.maxV[i], c[i]);
        }
        double y = luma255(p);
        ySum += y; ySum2 += y * y;
        if (p.r >= 254 || p.g >= 254 || p.b >= 254) ++clipped;
        if (p.r <= 1 && p.g <= 1 && p.b <= 1) ++crushed;
    }
    double n = double(f.pixelCount());
    for (int i = 0; i < 3; ++i) {
        s.mean[i] = sum[i] / n;
        s.stddev[i] = std::sqrt(std::max(0.0, sum2[i] / n - s.mean[i] * s.mean[i]));
    }
    s.meanLuma = ySum / n;
    s.stddevLuma = std::sqrt(std::max(0.0, ySum2 / n - s.meanLuma * s.meanLuma));
    s.clippedFraction = clipped / n;
    s.crushedFraction = crushed / n;
    return s;
}

Frame equalizeHistogram(const Frame& f, double strength01) {
    if (!f.valid()) return Frame{};
    std::array<std::uint64_t, 256> hist{};
    for (Pixel p : f.pixels()) ++hist[lumaBin(p)];
    return applyLumaMap(f, cdfMap(hist, f.pixelCount()), clampd(strength01, 0, 1));
}

Frame clahe(const Frame& f, int tilesX, int tilesY, double clipLimit,
            double strength01) {
    if (!f.valid()) return Frame{};
    int w = f.width(), h = f.height();
    tilesX = std::clamp(tilesX, 1, std::min(16, w));
    tilesY = std::clamp(tilesY, 1, std::min(16, h));
    double strength = clampd(strength01, 0, 1);
    // Per-tile clipped CDF maps.
    std::vector<std::array<double, 256>> maps(std::size_t(tilesX) * tilesY);
    for (int ty = 0; ty < tilesY; ++ty)
        for (int tx = 0; tx < tilesX; ++tx) {
            int x0 = tx * w / tilesX, x1 = (tx + 1) * w / tilesX;
            int y0 = ty * h / tilesY, y1 = (ty + 1) * h / tilesY;
            std::array<std::uint64_t, 256> hist{};
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) ++hist[lumaBin(*f.at(x, y))];
            std::uint64_t total = std::uint64_t(x1 - x0) * std::uint64_t(y1 - y0);
            int occupied = 0;
            for (auto v : hist) if (v) ++occupied;
            if (occupied <= 1) { // flat tile: identity, no colour shift
                std::array<double, 256> identity{};
                for (int i = 0; i < 256; ++i) identity[i] = double(i);
                maps[std::size_t(ty) * tilesX + tx] = identity;
                continue;
            }
            if (clipLimit > 0 && std::isfinite(clipLimit)) {
                auto limit = std::uint64_t(std::max(
                    1.0, clipLimit * double(total) / 256.0));
                std::uint64_t excess = 0;
                for (auto& v : hist)
                    if (v > limit) { excess += v - limit; v = limit; }
                for (int i = 0; i < 256; ++i) hist[i] += excess / 256;
                for (std::uint64_t i = 0; i < excess % 256; ++i) ++hist[i];
            }
            maps[std::size_t(ty) * tilesX + tx] = cdfMap(hist, total);
        }
    Frame out = f;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            // Bilinear blend of tile maps around tile centres.
            double fx = (x + 0.5) * tilesX / w - 0.5;
            double fy = (y + 0.5) * tilesY / h - 0.5;
            int tx0 = std::clamp(int(std::floor(fx)), 0, tilesX - 1);
            int ty0 = std::clamp(int(std::floor(fy)), 0, tilesY - 1);
            int tx1 = std::min(tx0 + 1, tilesX - 1), ty1 = std::min(ty0 + 1, tilesY - 1);
            double ax = clampd(fx - tx0, 0, 1), ay = clampd(fy - ty0, 0, 1);
            Pixel p = *f.at(x, y);
            int bin = lumaBin(p);
            double target =
                (1 - ax) * (1 - ay) * maps[std::size_t(ty0) * tilesX + tx0][bin] +
                ax * (1 - ay) * maps[std::size_t(ty0) * tilesX + tx1][bin] +
                (1 - ax) * ay * maps[std::size_t(ty1) * tilesX + tx0][bin] +
                ax * ay * maps[std::size_t(ty1) * tilesX + tx1][bin];
            double yv = luma255(p);
            double yNew = yv + strength * (target - yv);
            Pixel q = p;
            if (yv > 1e-6) {
                double s = yNew / yv;
                q.r = byte(p.r * s); q.g = byte(p.g * s); q.b = byte(p.b * s);
            } else q.r = q.g = q.b = byte(yNew);
            out.set(x, y, q);
        }
    return out;
}

Frame matchHistogram(const Frame& source, const Frame& reference, double strength01) {
    if (!source.valid() || !reference.valid()) return Frame{};
    double strength = clampd(strength01, 0, 1);
    std::array<std::array<double, 256>, 3> lut;
    for (int c = 0; c < 3; ++c) {
        std::array<std::uint64_t, 256> hs{}, hr{};
        for (Pixel p : source.pixels()) ++hs[c == 0 ? p.r : c == 1 ? p.g : p.b];
        for (Pixel p : reference.pixels()) ++hr[c == 0 ? p.r : c == 1 ? p.g : p.b];
        std::array<double, 256> cdfS{}, cdfR{};
        std::uint64_t acc = 0;
        for (int i = 0; i < 256; ++i) { acc += hs[i]; cdfS[i] = double(acc) / double(source.pixelCount()); }
        acc = 0;
        for (int i = 0; i < 256; ++i) { acc += hr[i]; cdfR[i] = double(acc) / double(reference.pixelCount()); }
        int j = 0;
        for (int i = 0; i < 256; ++i) {
            while (j < 255 && cdfR[j] < cdfS[i]) ++j;
            lut[c][i] = double(j);
        }
    }
    Frame out = source;
    for (auto& p : out.pixels()) {
        p.r = byte(p.r + strength * (lut[0][p.r] - p.r));
        p.g = byte(p.g + strength * (lut[1][p.g] - p.g));
        p.b = byte(p.b + strength * (lut[2][p.b] - p.b));
    }
    return out;
}

Frame transferColor(const Frame& source, const Frame& reference, double strength01) {
    if (!source.valid() || !reference.valid()) return Frame{};
    double strength = clampd(strength01, 0, 1);
    ChannelStats ss = channelStats(source), rs = channelStats(reference);
    Frame out = source;
    for (auto& p : out.pixels()) {
        std::array<int, 3> c{p.r, p.g, p.b};
        std::array<std::uint8_t, 3> o{};
        for (int i = 0; i < 3; ++i) {
            double scale = ss.stddev[i] > 1e-6
                               ? clampd(rs.stddev[i] / ss.stddev[i], 0.25, 4.0)
                               : 1.0;
            double v = (c[i] - ss.mean[i]) * scale + rs.mean[i];
            o[i] = byte(c[i] + strength * (v - c[i]));
        }
        p.r = o[0]; p.g = o[1]; p.b = o[2];
    }
    return out;
}

std::string WhiteBalance::serialize() const {
    char buf[160];
    std::snprintf(buf, sizeof buf, "wb1 r=%.6f g=%.6f b=%.6f conf=%.4f valid=%d",
                  rGain, gGain, bGain, confidence01, valid ? 1 : 0);
    return buf;
}
std::optional<WhiteBalance> WhiteBalance::parse(const std::string& text) {
    WhiteBalance wb;
    int valid = 0;
    if (std::sscanf(text.c_str(), "wb1 r=%lf g=%lf b=%lf conf=%lf valid=%d",
                    &wb.rGain, &wb.gGain, &wb.bGain, &wb.confidence01, &valid) != 5)
        return std::nullopt;
    if (!(wb.rGain > 0 && wb.gGain > 0 && wb.bGain > 0) ||
        !std::isfinite(wb.rGain + wb.gGain + wb.bGain + wb.confidence01))
        return std::nullopt;
    wb.valid = valid != 0;
    wb.confidence01 = clampd(wb.confidence01, 0, 1);
    return wb;
}

WhiteBalance suggestGrayWorld(const Frame& f) {
    WhiteBalance wb;
    ChannelStats s = channelStats(f);
    if (!s.valid || s.mean[0] < 1 || s.mean[1] < 1 || s.mean[2] < 1) return wb;
    wb.valid = true;
    wb.rGain = clampd(s.mean[1] / s.mean[0], 0.25, 4.0);
    wb.gGain = 1.0;
    wb.bGain = clampd(s.mean[1] / s.mean[2], 0.25, 4.0);
    double spread = (std::max({s.mean[0], s.mean[1], s.mean[2]}) -
                     std::min({s.mean[0], s.mean[1], s.mean[2]})) /
                    std::max(1.0, s.meanLuma);
    // A strong cast on a varied scene is a reliable signal; a flat frame
    // may simply BE that colour.
    double variety = clampd(s.stddevLuma / 40.0, 0, 1);
    wb.confidence01 = clampd(0.25 + 0.75 * variety, 0, 1) *
                      clampd(0.4 + spread, 0, 1);
    return wb;
}

WhiteBalance suggestWhitePatch(const Frame& f, double percentile01) {
    WhiteBalance wb;
    if (!f.valid()) return wb;
    double frac = clampd(percentile01, 0.0001, 0.5);
    std::vector<Pixel> px = f.pixels();
    std::size_t k = std::max<std::size_t>(1, std::size_t(frac * double(px.size())));
    std::nth_element(px.begin(), px.begin() + std::ptrdiff_t(px.size() - k), px.end(),
                     [](Pixel a, Pixel b) { return luma255(a) < luma255(b); });
    std::array<double, 3> mean{0, 0, 0};
    for (std::size_t i = px.size() - k; i < px.size(); ++i) {
        mean[0] += px[i].r; mean[1] += px[i].g; mean[2] += px[i].b;
    }
    for (double& m : mean) m /= double(k);
    if (mean[0] < 8 || mean[1] < 8 || mean[2] < 8) return wb; // no bright patch
    wb.valid = true;
    double target = std::max({mean[0], mean[1], mean[2]});
    wb.rGain = clampd(target / mean[0], 0.25, 4.0);
    wb.gGain = clampd(target / mean[1], 0.25, 4.0);
    wb.bGain = clampd(target / mean[2], 0.25, 4.0);
    wb.confidence01 = clampd(target / 255.0, 0, 1) * 0.9;
    return wb;
}

Frame applyWhiteBalance(const Frame& f, const WhiteBalance& wb, double strength01) {
    if (!f.valid()) return Frame{};
    if (!wb.valid) return f;
    double s = clampd(strength01, 0, 1);
    auto gain = [s](double g) { return 1.0 + s * (clampd(g, 0.05, 8.0) - 1.0); };
    Frame out = f;
    for (auto& p : out.pixels()) {
        p.r = byte(p.r * gain(wb.rGain));
        p.g = byte(p.g * gain(wb.gGain));
        p.b = byte(p.b * gain(wb.bGain));
    }
    return out;
}

Frame guidedFilter(const Frame& input, const Frame& guide, int radius, double epsilon) {
    if (!input.valid() || !guide.valid() || input.width() != guide.width() ||
        input.height() != guide.height())
        return Frame{};
    int w = input.width(), h = input.height();
    radius = std::clamp(radius, 1, 64);
    double eps = std::max(1e-9, epsilon);
    std::size_t n = input.pixelCount();
    std::vector<double> I(n);
    for (std::size_t i = 0; i < n; ++i) I[i] = luma255(guide.pixels()[i]) / 255.0;
    std::vector<double> meanI = boxBlur(I, w, h, radius);
    std::vector<double> II(n);
    for (std::size_t i = 0; i < n; ++i) II[i] = I[i] * I[i];
    std::vector<double> meanII = boxBlur(II, w, h, radius);
    std::vector<double> varI(n);
    for (std::size_t i = 0; i < n; ++i)
        varI[i] = std::max(0.0, meanII[i] - meanI[i] * meanI[i]);
    Frame out = input;
    for (int c = 0; c < 3; ++c) {
        std::vector<double> P(n), IP(n);
        for (std::size_t i = 0; i < n; ++i) {
            Pixel p = input.pixels()[i];
            P[i] = (c == 0 ? p.r : c == 1 ? p.g : p.b) / 255.0;
            IP[i] = I[i] * P[i];
        }
        std::vector<double> meanP = boxBlur(P, w, h, radius);
        std::vector<double> meanIP = boxBlur(IP, w, h, radius);
        std::vector<double> a(n), b(n);
        for (std::size_t i = 0; i < n; ++i) {
            double cov = meanIP[i] - meanI[i] * meanP[i];
            a[i] = cov / (varI[i] + eps);
            b[i] = meanP[i] - a[i] * meanI[i];
        }
        std::vector<double> meanA = boxBlur(a, w, h, radius);
        std::vector<double> meanB = boxBlur(b, w, h, radius);
        for (std::size_t i = 0; i < n; ++i) {
            double v = (meanA[i] * I[i] + meanB[i]) * 255.0;
            Pixel& p = out.pixels()[i];
            if (c == 0) p.r = byte(v); else if (c == 1) p.g = byte(v); else p.b = byte(v);
        }
    }
    return out;
}

Frame guidedDetailEnhance(const Frame& f, double amount, int radius, double epsilon) {
    if (!f.valid()) return Frame{};
    Frame base = guidedFilter(f, f, radius, epsilon);
    double a = clampd(amount, 0, 4);
    Frame out = f;
    for (std::size_t i = 0; i < f.pixelCount(); ++i) {
        Pixel p = f.pixels()[i], q = base.pixels()[i];
        out.pixels()[i].r = byte(p.r + a * (p.r - q.r));
        out.pixels()[i].g = byte(p.g + a * (p.g - q.g));
        out.pixels()[i].b = byte(p.b + a * (p.b - q.b));
    }
    return out;
}

Frame anisotropicDiffusion(const Frame& f, int iterations, double kappa, double lambda) {
    if (!f.valid()) return Frame{};
    int w = f.width(), h = f.height();
    iterations = std::clamp(iterations, 0, 200);
    double lam = clampd(lambda, 0.0, 0.25);
    double k = std::max(1.0, kappa);
    std::vector<std::array<double, 3>> cur(f.pixelCount()), next(f.pixelCount());
    for (std::size_t i = 0; i < cur.size(); ++i) {
        Pixel p = f.pixels()[i];
        cur[i] = {double(p.r), double(p.g), double(p.b)};
    }
    auto lumaOf = [](const std::array<double, 3>& c) {
        return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
    };
    const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    for (int it = 0; it < iterations; ++it) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                std::size_t idx = std::size_t(y) * w + x;
                double yc = lumaOf(cur[idx]);
                std::array<double, 3> acc = cur[idx];
                for (int d = 0; d < 4; ++d) {
                    int nx = std::clamp(x + dx[d], 0, w - 1);
                    int ny = std::clamp(y + dy[d], 0, h - 1);
                    const auto& nb = cur[std::size_t(ny) * w + nx];
                    double grad = lumaOf(nb) - yc;
                    double conductance = std::exp(-(grad / k) * (grad / k));
                    for (int c = 0; c < 3; ++c)
                        acc[c] += lam * conductance * (nb[c] - cur[idx][c]);
                }
                next[idx] = acc;
            }
        cur.swap(next);
    }
    Frame out = f;
    for (std::size_t i = 0; i < cur.size(); ++i) {
        out.pixels()[i].r = byte(cur[i][0]);
        out.pixels()[i].g = byte(cur[i][1]);
        out.pixels()[i].b = byte(cur[i][2]);
    }
    return out;
}

Frame nonLocalMeans(const Frame& f, int searchRadius, int patchRadius, double h) {
    if (!f.valid()) return Frame{};
    int w = f.width(), hgt = f.height();
    searchRadius = std::clamp(searchRadius, 1, 4);
    patchRadius = std::clamp(patchRadius, 0, 3);
    double hh = std::max(1.0, h);
    std::vector<double> luma(f.pixelCount());
    for (std::size_t i = 0; i < luma.size(); ++i) luma[i] = luma255(f.pixels()[i]);
    auto at = [&](int x, int y) {
        return luma[std::size_t(std::clamp(y, 0, hgt - 1)) * w +
                    std::clamp(x, 0, w - 1)];
    };
    Frame out = f;
    double patchArea = double((2 * patchRadius + 1) * (2 * patchRadius + 1));
    for (int y = 0; y < hgt; ++y)
        for (int x = 0; x < w; ++x) {
            std::array<double, 3> acc{0, 0, 0};
            double wSum = 0;
            for (int sy = -searchRadius; sy <= searchRadius; ++sy)
                for (int sx = -searchRadius; sx <= searchRadius; ++sx) {
                    int nx = std::clamp(x + sx, 0, w - 1);
                    int ny = std::clamp(y + sy, 0, hgt - 1);
                    double dist2 = 0;
                    for (int py = -patchRadius; py <= patchRadius; ++py)
                        for (int px = -patchRadius; px <= patchRadius; ++px) {
                            double d = at(x + px, y + py) - at(nx + px, ny + py);
                            dist2 += d * d;
                        }
                    dist2 /= patchArea;
                    double weight = std::exp(-dist2 / (hh * hh));
                    Pixel p = *f.at(nx, ny);
                    acc[0] += weight * p.r; acc[1] += weight * p.g; acc[2] += weight * p.b;
                    wSum += weight;
                }
            out.set(x, y, {byte(acc[0] / wSum), byte(acc[1] / wSum),
                           byte(acc[2] / wSum), f.at(x, y)->a});
        }
    return out;
}

std::string EnhancementPlan::serialize() const {
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "enh1 eq=%d eqs=%.4f clahe=%d wb=%.4f denoise=%.4f conf=%.4f",
                  equalizeSuggested ? 1 : 0, equalizeStrength01,
                  claheSuggested ? 1 : 0, whiteBalanceStrength01,
                  denoiseStrength01, confidence01);
    return buf;
}
std::optional<EnhancementPlan> EnhancementPlan::parse(const std::string& text) {
    EnhancementPlan p;
    int eq = 0, cl = 0;
    if (std::sscanf(text.c_str(),
                    "enh1 eq=%d eqs=%lf clahe=%d wb=%lf denoise=%lf conf=%lf",
                    &eq, &p.equalizeStrength01, &cl, &p.whiteBalanceStrength01,
                    &p.denoiseStrength01, &p.confidence01) != 6)
        return std::nullopt;
    if (!std::isfinite(p.equalizeStrength01 + p.whiteBalanceStrength01 +
                       p.denoiseStrength01 + p.confidence01))
        return std::nullopt;
    p.equalizeSuggested = eq != 0;
    p.claheSuggested = cl != 0;
    p.equalizeStrength01 = clampd(p.equalizeStrength01, 0, 1);
    p.whiteBalanceStrength01 = clampd(p.whiteBalanceStrength01, 0, 1);
    p.denoiseStrength01 = clampd(p.denoiseStrength01, 0, 1);
    p.confidence01 = clampd(p.confidence01, 0, 1);
    return p;
}

EnhancementPlan suggestEnhancement(const Frame& f) {
    EnhancementPlan plan;
    ChannelStats s = channelStats(f);
    if (!s.valid) { plan.reason = "invalid frame"; return plan; }
    double range = double(std::max({s.maxV[0], s.maxV[1], s.maxV[2]}) -
                          std::min({s.minV[0], s.minV[1], s.minV[2]}));
    bool lowContrast = s.stddevLuma < 28.0 && range < 200.0;
    plan.equalizeSuggested = lowContrast;
    plan.equalizeStrength01 = lowContrast
                                  ? clampd(1.0 - s.stddevLuma / 40.0, 0.2, 0.9)
                                  : 0.0;
    // CLAHE when contrast is low but highlights already clip (global
    // equalization would blow them further).
    plan.claheSuggested = lowContrast && s.clippedFraction > 0.01;
    WhiteBalance wb = suggestGrayWorld(f);
    double cast = wb.valid ? std::max({std::abs(wb.rGain - 1), std::abs(wb.bGain - 1)})
                           : 0.0;
    plan.whiteBalanceStrength01 =
        cast > 0.08 ? clampd(wb.confidence01 * clampd(cast * 2.0, 0, 1), 0, 1) : 0.0;
    // Flat-area noise proxy: mean |horizontal diff| where the local
    // gradient is small.
    double noiseSum = 0;
    std::uint64_t noiseCount = 0;
    for (int y = 0; y < f.height(); ++y)
        for (int x = 1; x < f.width(); ++x) {
            double d = std::abs(luma255(*f.at(x, y)) - luma255(*f.at(x - 1, y)));
            if (d < 24.0) { noiseSum += d; ++noiseCount; }
        }
    double noise = noiseCount ? noiseSum / double(noiseCount) : 0.0;
    plan.denoiseStrength01 = clampd((noise - 2.0) / 14.0, 0, 1);
    plan.confidence01 = clampd(0.35 + 0.65 * clampd(s.stddevLuma / 50.0, 0, 1), 0, 1);
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "meanLuma=%.1f stddev=%.1f range=%.0f clipped=%.3f cast=%.2f "
                  "flatNoise=%.2f",
                  s.meanLuma, s.stddevLuma, range, s.clippedFraction, cast, noise);
    plan.reason = buf;
    return plan;
}

} // namespace lumen::media11
