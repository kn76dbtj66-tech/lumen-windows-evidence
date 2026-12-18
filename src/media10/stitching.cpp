// LUMEN media10 — stitching / alignment implementations. Virtual only;
// alignment and gain results are suggest-only values.
#include "lumen/media10/stitching.hpp"
#include "lumen/media10/frequency.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace lumen::media10 {
namespace {
std::uint8_t clampByte(double v) {
    if (!std::isfinite(v)) return 0;
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
double lumaAt(const ledvideo::Frame& f, int x, int y) {
    return f.at(x, y)->luminance();
}
} // namespace

ShiftEstimate phaseCorrelationShift(const ledvideo::Frame& a, const ledvideo::Frame& b) {
    ShiftEstimate out;
    if (!a.valid() || !b.valid() || a.width() != b.width() || a.height() != b.height())
        return out;
    auto fa = fft2Frame(a), fb = fft2Frame(b);
    if (!fa.valid() || !fb.valid()) return out;
    Spectrum2D cross;
    cross.w = fa.w; cross.h = fa.h;
    cross.bins.resize(fa.bins.size());
    for (std::size_t i = 0; i < fa.bins.size(); ++i) {
        Complex prod = fa.bins[i].conj() * fb.bins[i];
        double m = prod.magnitude();
        cross.bins[i] = m > 1e-9 ? Complex{prod.re / m, prod.im / m} : Complex{0, 0};
    }
    // Inverse 2D FFT via spectrumToFrame would clamp; do it manually.
    const int w = cross.w, h = cross.h;
    std::vector<Complex> data = cross.bins;
    for (int x = 0; x < w; ++x) {
        std::vector<Complex> col(h);
        for (int y = 0; y < h; ++y) col[y] = data[std::size_t(y) * w + x];
        auto done = fft(col, true);
        for (int y = 0; y < h; ++y) data[std::size_t(y) * w + x] = (*done)[y];
    }
    double best = -std::numeric_limits<double>::infinity();
    int bestX = 0, bestY = 0;
    for (int y = 0; y < h; ++y) {
        std::vector<Complex> row(data.begin() + std::size_t(y) * w,
                                 data.begin() + std::size_t(y + 1) * w);
        auto done = fft(row, true);
        for (int x = 0; x < w; ++x) {
            double v = (*done)[x].re;
            if (v > best) { best = v; bestX = x; bestY = y; }
        }
    }
    out.dx = bestX > w / 2 ? bestX - w : bestX;
    out.dy = bestY > h / 2 ? bestY - h : bestY;
    out.response = std::clamp(best, 0.0, 1.0);
    out.valid = true;
    return out;
}

double normalizedCrossCorrelation(const ledvideo::Frame& a, const ledvideo::Frame& b) {
    if (!a.valid() || !b.valid() || a.width() != b.width() || a.height() != b.height())
        return -2;
    double ma = 0, mb = 0;
    const std::size_t n = a.pixelCount();
    for (std::size_t i = 0; i < n; ++i) {
        ma += a.pixels()[i].luminance();
        mb += b.pixels()[i].luminance();
    }
    ma /= double(n); mb /= double(n);
    double num = 0, da = 0, db = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double xa = a.pixels()[i].luminance() - ma;
        double xb = b.pixels()[i].luminance() - mb;
        num += xa * xb; da += xa * xa; db += xb * xb;
    }
    if (da <= 1e-12 || db <= 1e-12) return -2;
    return std::clamp(num / std::sqrt(da * db), -1.0, 1.0);
}

TemplateMatch templateMatch(const ledvideo::Frame& frame, const ledvideo::Frame& templ) {
    TemplateMatch out;
    if (!frame.valid() || !templ.valid() || templ.width() > frame.width() ||
        templ.height() > frame.height())
        return out;
    const int tw = templ.width(), th = templ.height();
    double mt = 0;
    for (const auto& p : templ.pixels()) mt += p.luminance();
    mt /= double(templ.pixelCount());
    double dt = 0;
    for (const auto& p : templ.pixels()) {
        double d = p.luminance() - mt;
        dt += d * d;
    }
    if (dt <= 1e-12) return out; // flat template: undefined
    double best = -2;
    for (int oy = 0; oy + th <= frame.height(); ++oy)
        for (int ox = 0; ox + tw <= frame.width(); ++ox) {
            double mf = 0;
            for (int y = 0; y < th; ++y)
                for (int x = 0; x < tw; ++x) mf += lumaAt(frame, ox + x, oy + y);
            mf /= double(templ.pixelCount());
            double num = 0, df = 0;
            for (int y = 0; y < th; ++y)
                for (int x = 0; x < tw; ++x) {
                    double xf = lumaAt(frame, ox + x, oy + y) - mf;
                    double xt = lumaAt(templ, x, y) - mt;
                    num += xf * xt; df += xf * xf;
                }
            double score = df > 1e-12 ? num / std::sqrt(df * dt) : -2;
            if (score > best) { best = score; out.x = ox; out.y = oy; }
        }
    out.score = std::clamp(best, -1.0, 1.0);
    out.valid = true;
    return out;
}

ledvideo::RectI overlapRect(int aw, int ah, int bw, int bh, int dx, int dy) {
    int x0 = std::max(0, dx), y0 = std::max(0, dy);
    int x1 = std::min(aw, dx + bw), y1 = std::min(ah, dy + bh);
    return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

std::optional<double> suggestOverlapGain(const ledvideo::Frame& a,
                                         const ledvideo::Frame& b, int dx, int dy) {
    if (!a.valid() || !b.valid()) return std::nullopt;
    auto ov = overlapRect(a.width(), a.height(), b.width(), b.height(), dx, dy);
    if (ov.w <= 0 || ov.h <= 0) return std::nullopt;
    std::vector<double> ratios;
    for (int y = ov.y; y < ov.y + ov.h; ++y)
        for (int x = ov.x; x < ov.x + ov.w; ++x) {
            double la = lumaAt(a, x, y), lb = lumaAt(b, x - dx, y - dy);
            if (lb > 0.02 && la > 0.02 && la < 0.98 && lb < 0.98)
                ratios.push_back(la / lb);
        }
    if (ratios.empty()) return std::nullopt;
    std::nth_element(ratios.begin(), ratios.begin() + ratios.size() / 2, ratios.end());
    return std::clamp(ratios[ratios.size() / 2], 0.25, 4.0);
}

double ghostScore(const ledvideo::Frame& a, const ledvideo::Frame& b, int dx, int dy) {
    if (!a.valid() || !b.valid()) return -1;
    auto ov = overlapRect(a.width(), a.height(), b.width(), b.height(), dx, dy);
    if (ov.w <= 0 || ov.h <= 0) return -1;
    double sum = 0;
    for (int y = ov.y; y < ov.y + ov.h; ++y)
        for (int x = ov.x; x < ov.x + ov.w; ++x)
            sum += std::abs(lumaAt(a, x, y) - lumaAt(b, x - dx, y - dy));
    return sum / double(ov.w * ov.h);
}

// ---- blending ---------------------------------------------------------------------
namespace {
ledvideo::Pixel mixPixel(ledvideo::Pixel a, ledvideo::Pixel b, double t) {
    auto m = [&](std::uint8_t x, std::uint8_t y) {
        return clampByte(x + (double(y) - x) * t);
    };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}
bool sameSize(const ledvideo::Frame& a, const ledvideo::Frame& b) {
    return a.valid() && b.valid() && a.width() == b.width() && a.height() == b.height();
}
} // namespace

ledvideo::Frame featherBlend(const ledvideo::Frame& a, const ledvideo::Frame& b,
                             int seamX, int featherWidth) {
    if (!sameSize(a, b)) return {};
    ledvideo::Frame out(a.width(), a.height());
    double half = std::max(1, featherWidth) / 2.0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            double t = std::clamp((x - (seamX - half)) / (2 * half), 0.0, 1.0);
            out.set(x, y, mixPixel(*a.at(x, y), *b.at(x, y), t));
        }
    return out;
}

ledvideo::Frame pyramidDown(const ledvideo::Frame& frame) {
    if (!frame.valid() || frame.width() < 2 || frame.height() < 2) return {};
    const int w = frame.width() / 2, h = frame.height() / 2;
    static const double k[5] = {1, 4, 6, 4, 1}; // /16
    ledvideo::Frame out(w, h);
    auto sample = [&](int x, int y) {
        x = std::clamp(x, 0, frame.width() - 1);
        y = std::clamp(y, 0, frame.height() - 1);
        return *frame.at(x, y);
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double r = 0, g = 0, b = 0, al = 0;
            for (int j = -2; j <= 2; ++j)
                for (int i = -2; i <= 2; ++i) {
                    auto p = sample(2 * x + i, 2 * y + j);
                    double wgt = k[i + 2] * k[j + 2] / 256.0;
                    r += p.r * wgt; g += p.g * wgt; b += p.b * wgt; al += p.a * wgt;
                }
            out.set(x, y, {clampByte(r), clampByte(g), clampByte(b), clampByte(al)});
        }
    return out;
}

ledvideo::Frame pyramidUp(const ledvideo::Frame& frame, int w, int h) {
    if (!frame.valid() || w <= 0 || h <= 0) return {};
    return frame.scaled(w, h, ledvideo::SampleMode::Bilinear);
}

namespace {
// Float pyramid helpers for multi-band blending (avoid 8-bit band clipping).
struct FImg {
    int w = 0, h = 0;
    std::vector<std::array<double, 3>> px;
    bool valid() const { return w > 0 && h > 0 && px.size() == std::size_t(w) * h; }
};
FImg toFloat(const ledvideo::Frame& f) {
    FImg out; out.w = f.width(); out.h = f.height();
    out.px.resize(std::size_t(out.w) * out.h);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            auto p = *f.at(x, y);
            out.px[std::size_t(y) * out.w + x] = {double(p.r), double(p.g), double(p.b)};
        }
    return out;
}
ledvideo::Frame toFrame(const FImg& img) {
    ledvideo::Frame out(img.w, img.h);
    for (int y = 0; y < img.h; ++y)
        for (int x = 0; x < img.w; ++x) {
            auto& p = img.px[std::size_t(y) * img.w + x];
            out.set(x, y, {clampByte(p[0]), clampByte(p[1]), clampByte(p[2]), 255});
        }
    return out;
}
FImg downF(const FImg& in) {
    FImg out; out.w = in.w / 2; out.h = in.h / 2;
    out.px.resize(std::size_t(out.w) * out.h);
    static const double k[5] = {1, 4, 6, 4, 1};
    auto at = [&](int x, int y) {
        x = std::clamp(x, 0, in.w - 1); y = std::clamp(y, 0, in.h - 1);
        return in.px[std::size_t(y) * in.w + x];
    };
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            std::array<double, 3> acc{0, 0, 0};
            for (int j = -2; j <= 2; ++j)
                for (int i = -2; i <= 2; ++i) {
                    auto p = at(2 * x + i, 2 * y + j);
                    double wgt = k[i + 2] * k[j + 2] / 256.0;
                    for (int c = 0; c < 3; ++c) acc[c] += p[c] * wgt;
                }
            out.px[std::size_t(y) * out.w + x] = acc;
        }
    return out;
}
FImg upF(const FImg& in, int w, int h) {
    FImg out; out.w = w; out.h = h;
    out.px.resize(std::size_t(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double sx = (x + 0.5) * in.w / w - 0.5;
            double sy = (y + 0.5) * in.h / h - 0.5;
            int x0 = int(std::floor(sx)), y0 = int(std::floor(sy));
            double fx = sx - x0, fy = sy - y0;
            auto at = [&](int cx, int cy) {
                cx = std::clamp(cx, 0, in.w - 1); cy = std::clamp(cy, 0, in.h - 1);
                return in.px[std::size_t(cy) * in.w + cx];
            };
            auto p00 = at(x0, y0), p10 = at(x0 + 1, y0);
            auto p01 = at(x0, y0 + 1), p11 = at(x0 + 1, y0 + 1);
            std::array<double, 3> v;
            for (int c = 0; c < 3; ++c)
                v[c] = (p00[c] * (1 - fx) + p10[c] * fx) * (1 - fy) +
                       (p01[c] * (1 - fx) + p11[c] * fx) * fy;
            out.px[std::size_t(y) * w + x] = v;
        }
    return out;
}
} // namespace

ledvideo::Frame multiBandBlend(const ledvideo::Frame& a, const ledvideo::Frame& b,
                               const ledvideo::Frame& mask, int levels) {
    if (!sameSize(a, b) || !sameSize(a, mask)) return {};
    levels = std::clamp(levels, 1, 8);
    // Gaussian pyramids of a, b, mask (mask as grayscale in all channels).
    std::vector<FImg> ga{toFloat(a)}, gb{toFloat(b)}, gm{toFloat(mask)};
    for (int l = 1; l < levels; ++l) {
        if (ga.back().w < 4 || ga.back().h < 4) break;
        ga.push_back(downF(ga.back()));
        gb.push_back(downF(gb.back()));
        gm.push_back(downF(gm.back()));
    }
    const int n = int(ga.size());
    // Blend Laplacian bands; coarsest level blends the Gaussian residual.
    FImg blended;
    for (int l = n - 1; l >= 0; --l) {
        FImg bandA = ga[l], bandB = gb[l];
        if (l + 1 < n) {
            FImg upA = upF(ga[l + 1], ga[l].w, ga[l].h);
            FImg upB = upF(gb[l + 1], gb[l].w, gb[l].h);
            for (std::size_t i = 0; i < bandA.px.size(); ++i)
                for (int c = 0; c < 3; ++c) {
                    bandA.px[i][c] -= upA.px[i][c];
                    bandB.px[i][c] -= upB.px[i][c];
                }
        }
        FImg cur; cur.w = ga[l].w; cur.h = ga[l].h;
        cur.px.resize(ga[l].px.size());
        for (std::size_t i = 0; i < cur.px.size(); ++i) {
            double m = std::clamp(gm[l].px[i][0] / 255.0, 0.0, 1.0);
            for (int c = 0; c < 3; ++c)
                cur.px[i][c] = bandA.px[i][c] * m + bandB.px[i][c] * (1 - m);
        }
        if (l == n - 1) {
            blended = cur;
        } else {
            FImg up = upF(blended, cur.w, cur.h);
            for (std::size_t i = 0; i < cur.px.size(); ++i)
                for (int c = 0; c < 3; ++c) cur.px[i][c] += up.px[i][c];
            blended = cur;
        }
    }
    return toFrame(blended);
}

// ---- seam ---------------------------------------------------------------------------
SeamPath findVerticalSeam(const ledvideo::Frame& a, const ledvideo::Frame& b,
                          int x0, int x1) {
    SeamPath out;
    if (!sameSize(a, b)) return out;
    x0 = std::clamp(x0, 0, a.width() - 1);
    x1 = std::clamp(x1, 0, a.width() - 1);
    if (x1 < x0) std::swap(x0, x1);
    const int w = x1 - x0 + 1, h = a.height();
    auto cost = [&](int x, int y) {
        return std::abs(lumaAt(a, x0 + x, y) - lumaAt(b, x0 + x, y));
    };
    std::vector<std::vector<double>> dp(h, std::vector<double>(w, 0));
    std::vector<std::vector<int>> parent(h, std::vector<int>(w, 0));
    for (int x = 0; x < w; ++x) dp[0][x] = cost(x, 0);
    for (int y = 1; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double best = std::numeric_limits<double>::infinity();
            int bestP = x;
            for (int d = -1; d <= 1; ++d) {
                int px = x + d;
                if (px < 0 || px >= w) continue;
                if (dp[y - 1][px] < best) { best = dp[y - 1][px]; bestP = px; }
            }
            dp[y][x] = best + cost(x, y);
            parent[y][x] = bestP;
        }
    int bestX = 0;
    for (int x = 1; x < w; ++x)
        if (dp[h - 1][x] < dp[h - 1][bestX]) bestX = x;
    out.xPerRow.assign(h, 0);
    int cur = bestX;
    for (int y = h - 1; y >= 0; --y) {
        out.xPerRow[y] = x0 + cur;
        cur = parent[y][cur];
    }
    out.totalCost = dp[h - 1][bestX];
    out.valid = true;
    return out;
}

ledvideo::Frame blendAlongSeam(const ledvideo::Frame& a, const ledvideo::Frame& b,
                               const SeamPath& seam, int featherWidth) {
    if (!sameSize(a, b) || !seam.valid ||
        int(seam.xPerRow.size()) != a.height())
        return {};
    ledvideo::Frame out(a.width(), a.height());
    double half = std::max(1, featherWidth) / 2.0;
    for (int y = 0; y < a.height(); ++y)
        for (int x = 0; x < a.width(); ++x) {
            double t = std::clamp((x - (seam.xPerRow[y] - half)) / (2 * half), 0.0, 1.0);
            out.set(x, y, mixPixel(*a.at(x, y), *b.at(x, y), t));
        }
    return out;
}

// ---- panorama -------------------------------------------------------------------------
PanoramaPlan planPanorama(const std::vector<std::pair<int,int>>& sizes,
                          const std::vector<std::pair<int,int>>& shifts) {
    PanoramaPlan out;
    if (sizes.empty() || sizes.size() != shifts.size()) return out;
    int minX = std::numeric_limits<int>::max(), minY = minX;
    int maxX = std::numeric_limits<int>::min(), maxY = maxX;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        if (sizes[i].first <= 0 || sizes[i].second <= 0) return out;
        minX = std::min(minX, shifts[i].first);
        minY = std::min(minY, shifts[i].second);
        maxX = std::max(maxX, shifts[i].first + sizes[i].first);
        maxY = std::max(maxY, shifts[i].second + sizes[i].second);
    }
    out.canvasW = maxX - minX;
    out.canvasH = maxY - minY;
    for (auto s : shifts) out.offsets.push_back({s.first - minX, s.second - minY});
    // Coverage via a coarse occupancy grid (exact for small canvases).
    const int gw = std::min(out.canvasW, 512), gh = std::min(out.canvasH, 512);
    std::vector<char> occ(std::size_t(gw) * gh, 0);
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        int gx0 = out.offsets[i].first * gw / out.canvasW;
        int gy0 = out.offsets[i].second * gh / out.canvasH;
        int gx1 = std::max(gx0 + 1, (out.offsets[i].first + sizes[i].first) * gw / out.canvasW);
        int gy1 = std::max(gy0 + 1, (out.offsets[i].second + sizes[i].second) * gh / out.canvasH);
        for (int y = gy0; y < std::min(gy1, gh); ++y)
            for (int x = gx0; x < std::min(gx1, gw); ++x)
                occ[std::size_t(y) * gw + x] = 1;
    }
    std::size_t covered = 0;
    for (char c : occ) covered += c ? 1 : 0;
    out.coverage = double(covered) / double(occ.size());
    out.valid = true;
    return out;
}

ledvideo::Frame renderPanorama(const std::vector<ledvideo::Frame>& frames,
                               const PanoramaPlan& plan) {
    if (!plan.valid || frames.size() != plan.offsets.size() || frames.empty())
        return {};
    for (const auto& f : frames) if (!f.valid()) return {};
    const int W = plan.canvasW, H = plan.canvasH;
    std::vector<std::array<double, 4>> acc(std::size_t(W) * H, {0, 0, 0, 0});
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& f = frames[i];
        int ox = plan.offsets[i].first, oy = plan.offsets[i].second;
        for (int y = 0; y < f.height(); ++y)
            for (int x = 0; x < f.width(); ++x) {
                // Distance-to-edge weight feathers overlaps.
                double edge = std::min({x, y, f.width() - 1 - x, f.height() - 1 - y});
                double wgt = std::min(1.0, (edge + 1) / 16.0);
                auto p = *f.at(x, y);
                auto& a = acc[std::size_t(oy + y) * W + (ox + x)];
                a[0] += p.r * wgt; a[1] += p.g * wgt; a[2] += p.b * wgt; a[3] += wgt;
            }
    }
    ledvideo::Frame out(W, H, {0, 0, 0, 255});
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            auto& a = acc[std::size_t(y) * W + x];
            if (a[3] > 0)
                out.set(x, y, {clampByte(a[0] / a[3]), clampByte(a[1] / a[3]),
                               clampByte(a[2] / a[3]), 255});
        }
    return out;
}

} // namespace lumen::media10
