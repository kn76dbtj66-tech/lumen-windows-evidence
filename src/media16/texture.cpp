// LUMEN media16 — exemplar texture synthesis implementation.
#include "lumen/media16/texture.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::media16 {
namespace {
std::uint32_t lcg(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}
double pixDiff2(ledvideo::Pixel a, ledvideo::Pixel b) {
    double dr = double(a.r) - b.r, dg = double(a.g) - b.g,
           db = double(a.b) - b.b;
    return dr * dr + dg * dg + db * db;
}
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
ledvideo::Pixel blendPx(ledvideo::Pixel a, ledvideo::Pixel b, double t) {
    return {clampByte(a.r + (double(b.r) - a.r) * t),
            clampByte(a.g + (double(b.g) - a.g) * t),
            clampByte(a.b + (double(b.b) - a.b) * t),
            clampByte(a.a + (double(b.a) - a.a) * t)};
}
}  // namespace

// ---- seams --------------------------------------------------------------------
SeamPath findVerticalSeam(const std::vector<double>& cost, int w, int h) {
    SeamPath out;
    if (w <= 0 || h <= 0 || cost.size() != std::size_t(w) * std::size_t(h))
        return out;
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<double> dp = cost;
    std::vector<int> parent(cost.size(), 0);
    for (int y = 1; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double best = inf;
            int bx = x;
            for (int dx = -1; dx <= 1; ++dx) {
                int px = x + dx;
                if (px < 0 || px >= w) continue;
                double v = dp[std::size_t((y - 1) * w + px)];
                if (v < best) { best = v; bx = px; }
            }
            dp[std::size_t(y * w + x)] += best;
            parent[std::size_t(y * w + x)] = bx;
        }
    int bx = 0;
    for (int x = 1; x < w; ++x)
        if (dp[std::size_t((h - 1) * w + x)] < dp[std::size_t((h - 1) * w + bx)])
            bx = x;
    out.positions.assign(std::size_t(h), 0);
    out.totalCost = dp[std::size_t((h - 1) * w + bx)];
    for (int y = h - 1; y >= 0; --y) {
        out.positions[std::size_t(y)] = bx;
        bx = parent[std::size_t(y * w + bx)];
    }
    out.valid = true;
    return out;
}
SeamPath findHorizontalSeam(const std::vector<double>& cost, int w, int h) {
    if (w <= 0 || h <= 0 || cost.size() != std::size_t(w) * std::size_t(h))
        return {};
    std::vector<double> t(cost.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            t[std::size_t(x * h + y)] = cost[std::size_t(y * w + x)];
    return findVerticalSeam(t, h, w);
}

// ---- quilting -------------------------------------------------------------------
std::vector<std::string> QuiltOptions::validate() const {
    std::vector<std::string> e;
    if (tileSize < 8 || tileSize > 512) e.push_back("tileSize 8..512");
    if (overlap < 2 || overlap >= tileSize) e.push_back("overlap 2..tileSize-1");
    if (candidates < 1 || candidates > 512) e.push_back("candidates 1..512");
    return e;
}
double quiltOverlapError(const ledvideo::Frame& sample, int ax, int ay,
                         int bx, int by, int tileSize, int overlap) {
    if (!sample.valid() || tileSize <= 0 || overlap <= 0 || overlap >= tileSize)
        return -1;
    auto inside = [&](int x, int y) {
        return x >= 0 && y >= 0 && x + tileSize <= sample.width() &&
               y + tileSize <= sample.height();
    };
    if (!inside(ax, ay) || !inside(bx, by)) return -1;
    double sum = 0;
    for (int j = 0; j < tileSize; ++j)
        for (int i = 0; i < overlap; ++i) {
            auto a = sample.pixels()[std::size_t(
                (ay + j) * sample.width() + ax + tileSize - overlap + i)];
            auto b = sample.pixels()[std::size_t((by + j) * sample.width() +
                                                 bx + i)];
            sum += pixDiff2(a, b);
        }
    return sum / double(tileSize * overlap * 3);
}

ledvideo::Frame synthesizeQuilt(const ledvideo::Frame& sample, int outW,
                                int outH, const QuiltOptions& o) {
    if (!sample.valid() || outW <= 0 || outH <= 0 || outW > 8192 ||
        outH > 8192 || !o.validate().empty())
        return {};
    int tile = std::min({o.tileSize, sample.width(), sample.height()});
    int overlap = std::min(o.overlap, tile - 1);
    if (tile < 4 || overlap < 1) return {};
    int step = tile - overlap;
    ledvideo::Frame out(outW, outH, {0, 0, 0, 255});
    std::uint32_t seed = o.seed ? o.seed : 1;
    int maxOx = sample.width() - tile, maxOy = sample.height() - tile;

    auto overlapScore = [&](int ox, int oy, int px, int py) {
        // MSE of candidate block vs already-placed output in overlap bands.
        double sum = 0;
        int n = 0;
        if (px > 0)
            for (int j = 0; j < tile && py + j < outH; ++j)
                for (int i = 0; i < overlap && px + i < outW; ++i) {
                    sum += pixDiff2(
                        out.pixels()[std::size_t((py + j) * outW + px + i)],
                        sample.pixels()[std::size_t((oy + j) * sample.width() +
                                                    ox + i)]);
                    ++n;
                }
        if (py > 0)
            for (int j = 0; j < overlap && py + j < outH; ++j)
                for (int i = 0; i < tile && px + i < outW; ++i) {
                    sum += pixDiff2(
                        out.pixels()[std::size_t((py + j) * outW + px + i)],
                        sample.pixels()[std::size_t((oy + j) * sample.width() +
                                                    ox + i)]);
                    ++n;
                }
        return n ? sum / double(n * 3) : 0.0;
    };

    for (int py = 0; py < outH; py += step) {
        for (int px = 0; px < outW; px += step) {
            int bestOx = 0, bestOy = 0;
            double bestScore = std::numeric_limits<double>::infinity();
            int tries = (px == 0 && py == 0) ? 1 : o.candidates;
            // Keep the best few, then pick randomly among near-best for
            // variety (classic quilting tolerance), deterministically.
            std::vector<std::array<double, 3>> scored;
            for (int c = 0; c < tries; ++c) {
                int ox = maxOx ? int(lcg(seed) % std::uint32_t(maxOx + 1)) : 0;
                int oy = maxOy ? int(lcg(seed) % std::uint32_t(maxOy + 1)) : 0;
                double s = overlapScore(ox, oy, px, py);
                scored.push_back({s, double(ox), double(oy)});
                bestScore = std::min(bestScore, s);
            }
            std::vector<std::array<double, 3>> near;
            for (auto& s : scored)
                if (s[0] <= bestScore * 1.1 + 1.0) near.push_back(s);
            auto& pick = near[lcg(seed) % near.size()];
            bestOx = int(pick[1]);
            bestOy = int(pick[2]);

            // Composite with min-cost seams through the overlap bands.
            std::vector<int> vSeam, hSeam;
            if (px > 0) {
                std::vector<double> cost(std::size_t(overlap * tile));
                for (int j = 0; j < tile; ++j)
                    for (int i = 0; i < overlap; ++i) {
                        int gx = std::min(px + i, outW - 1);
                        int gy = std::min(py + j, outH - 1);
                        cost[std::size_t(j * overlap + i)] = pixDiff2(
                            out.pixels()[std::size_t(gy * outW + gx)],
                            sample.pixels()[std::size_t(
                                (bestOy + j) * sample.width() + bestOx + i)]);
                    }
                vSeam = findVerticalSeam(cost, overlap, tile).positions;
            }
            if (py > 0) {
                std::vector<double> cost(std::size_t(tile * overlap));
                for (int j = 0; j < overlap; ++j)
                    for (int i = 0; i < tile; ++i) {
                        int gx = std::min(px + i, outW - 1);
                        int gy = std::min(py + j, outH - 1);
                        cost[std::size_t(j * tile + i)] = pixDiff2(
                            out.pixels()[std::size_t(gy * outW + gx)],
                            sample.pixels()[std::size_t(
                                (bestOy + j) * sample.width() + bestOx + i)]);
                    }
                hSeam = findHorizontalSeam(cost, tile, overlap).positions;
            }
            for (int j = 0; j < tile && py + j < outH; ++j)
                for (int i = 0; i < tile && px + i < outW; ++i) {
                    bool takeNew = true;
                    if (px > 0 && i < overlap && i < vSeam[std::size_t(j)])
                        takeNew = false;
                    if (py > 0 && j < overlap && j < hSeam[std::size_t(i)])
                        takeNew = false;
                    if (takeNew)
                        out.pixels()[std::size_t((py + j) * outW + px + i)] =
                            sample.pixels()[std::size_t(
                                (bestOy + j) * sample.width() + bestOx + i)];
                }
        }
    }
    out.sourceId = "media16-quilt";
    return out;
}

// ---- PatchMatch -------------------------------------------------------------------
bool Nnf::valid() const {
    return srcW > 0 && srcH > 0 && dstW > 0 && dstH > 0 &&
           sourceIndex.size() == std::size_t(dstW) * std::size_t(dstH) &&
           distance.size() == sourceIndex.size();
}
double Nnf::meanDistance() const {
    if (distance.empty()) return -1;
    double s = 0;
    for (double d : distance) s += d;
    return s / double(distance.size());
}
double Nnf::medianDistance() const {
    if (distance.empty()) return -1;
    std::vector<double> v = distance;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}
namespace {
double patchDistance(const ledvideo::Frame& src, const ledvideo::Frame& dst,
                     int sx, int sy, int dx, int dy, int r) {
    double sum = 0;
    int n = 0;
    for (int j = -r; j <= r; ++j)
        for (int i = -r; i <= r; ++i) {
            int sxx = std::clamp(sx + i, 0, src.width() - 1);
            int syy = std::clamp(sy + j, 0, src.height() - 1);
            int dxx = std::clamp(dx + i, 0, dst.width() - 1);
            int dyy = std::clamp(dy + j, 0, dst.height() - 1);
            sum += pixDiff2(src.pixels()[std::size_t(syy * src.width() + sxx)],
                            dst.pixels()[std::size_t(dyy * dst.width() + dxx)]);
            ++n;
        }
    return sum / double(n * 3);
}
bool nnfInputsOk(const ledvideo::Frame& s, const ledvideo::Frame& t, int r) {
    return s.valid() && t.valid() && r >= 0 && r <= 16;
}
}  // namespace
Nnf computePatchMatchExact(const ledvideo::Frame& source,
                           const ledvideo::Frame& target, int patchRadius) {
    Nnf nnf;
    if (!nnfInputsOk(source, target, patchRadius)) return nnf;
    nnf.srcW = source.width(); nnf.srcH = source.height();
    nnf.dstW = target.width(); nnf.dstH = target.height();
    nnf.patchRadius = patchRadius;
    nnf.sourceIndex.assign(std::size_t(nnf.dstW * nnf.dstH), 0);
    nnf.distance.assign(std::size_t(nnf.dstW * nnf.dstH), 0);
    for (int y = 0; y < nnf.dstH; ++y)
        for (int x = 0; x < nnf.dstW; ++x) {
            double best = std::numeric_limits<double>::infinity();
            int bi = 0;
            for (int sy = 0; sy < nnf.srcH; ++sy)
                for (int sx = 0; sx < nnf.srcW; ++sx) {
                    double d = patchDistance(source, target, sx, sy, x, y,
                                             patchRadius);
                    if (d < best) { best = d; bi = sy * nnf.srcW + sx; }
                }
            nnf.sourceIndex[std::size_t(y * nnf.dstW + x)] = bi;
            nnf.distance[std::size_t(y * nnf.dstW + x)] = best;
        }
    return nnf;
}
Nnf computePatchMatch(const ledvideo::Frame& source,
                      const ledvideo::Frame& target, int patchRadius,
                      int iterations, std::uint32_t seed) {
    Nnf nnf;
    if (!nnfInputsOk(source, target, patchRadius) || iterations < 1 ||
        iterations > 32)
        return nnf;
    nnf.srcW = source.width(); nnf.srcH = source.height();
    nnf.dstW = target.width(); nnf.dstH = target.height();
    nnf.patchRadius = patchRadius;
    std::size_t n = std::size_t(nnf.dstW * nnf.dstH);
    nnf.sourceIndex.assign(n, 0);
    nnf.distance.assign(n, 0);
    std::uint32_t s = seed ? seed : 1;
    for (int y = 0; y < nnf.dstH; ++y)
        for (int x = 0; x < nnf.dstW; ++x) {
            int sx = int(lcg(s) % std::uint32_t(nnf.srcW));
            int sy = int(lcg(s) % std::uint32_t(nnf.srcH));
            nnf.sourceIndex[std::size_t(y * nnf.dstW + x)] = sy * nnf.srcW + sx;
            nnf.distance[std::size_t(y * nnf.dstW + x)] =
                patchDistance(source, target, sx, sy, x, y, patchRadius);
        }
    auto tryCandidate = [&](int x, int y, int sx, int sy) {
        if (sx < 0 || sy < 0 || sx >= nnf.srcW || sy >= nnf.srcH) return;
        double d = patchDistance(source, target, sx, sy, x, y, patchRadius);
        std::size_t idx = std::size_t(y * nnf.dstW + x);
        if (d < nnf.distance[idx]) {
            nnf.distance[idx] = d;
            nnf.sourceIndex[idx] = sy * nnf.srcW + sx;
        }
    };
    for (int it = 0; it < iterations; ++it) {
        bool forward = (it % 2 == 0);
        for (int yi = 0; yi < nnf.dstH; ++yi) {
            int y = forward ? yi : nnf.dstH - 1 - yi;
            for (int xi = 0; xi < nnf.dstW; ++xi) {
                int x = forward ? xi : nnf.dstW - 1 - xi;
                // Propagation from already-visited neighbours.
                const int dxs[2] = {forward ? -1 : 1, 0};
                const int dys[2] = {0, forward ? -1 : 1};
                for (int k = 0; k < 2; ++k) {
                    int nx = x + dxs[k], ny = y + dys[k];
                    if (nx < 0 || ny < 0 || nx >= nnf.dstW || ny >= nnf.dstH)
                        continue;
                    int src = nnf.sourceIndex[std::size_t(ny * nnf.dstW + nx)];
                    tryCandidate(x, y, src % nnf.srcW - dxs[k],
                                 src / nnf.srcW - dys[k]);
                }
                // Random search with shrinking radius.
                int cur = nnf.sourceIndex[std::size_t(y * nnf.dstW + x)];
                int cx = cur % nnf.srcW, cy = cur / nnf.srcW;
                int radius = std::max(nnf.srcW, nnf.srcH);
                while (radius >= 1) {
                    int sx = cx + int(lcg(s) % std::uint32_t(2 * radius + 1)) - radius;
                    int sy = cy + int(lcg(s) % std::uint32_t(2 * radius + 1)) - radius;
                    tryCandidate(x, y, sx, sy);
                    radius /= 2;
                }
            }
        }
    }
    return nnf;
}
ledvideo::Frame reconstructFromNnf(const ledvideo::Frame& source,
                                   const Nnf& nnf) {
    if (!source.valid() || !nnf.valid() || source.width() != nnf.srcW ||
        source.height() != nnf.srcH)
        return {};
    int r = nnf.patchRadius;
    std::vector<std::array<double, 4>> acc(
        std::size_t(nnf.dstW * nnf.dstH), {0, 0, 0, 0});
    for (int y = 0; y < nnf.dstH; ++y)
        for (int x = 0; x < nnf.dstW; ++x) {
            int src = nnf.sourceIndex[std::size_t(y * nnf.dstW + x)];
            int sx = src % nnf.srcW, sy = src / nnf.srcW;
            for (int j = -r; j <= r; ++j)
                for (int i = -r; i <= r; ++i) {
                    int dx = x + i, dy = y + j;
                    if (dx < 0 || dy < 0 || dx >= nnf.dstW || dy >= nnf.dstH)
                        continue;
                    int sxx = std::clamp(sx + i, 0, nnf.srcW - 1);
                    int syy = std::clamp(sy + j, 0, nnf.srcH - 1);
                    auto p = source.pixels()[std::size_t(syy * nnf.srcW + sxx)];
                    auto& a = acc[std::size_t(dy * nnf.dstW + dx)];
                    a[0] += p.r; a[1] += p.g; a[2] += p.b; a[3] += 1;
                }
        }
    ledvideo::Frame out(nnf.dstW, nnf.dstH);
    for (std::size_t i = 0; i < acc.size(); ++i) {
        double n = std::max(1.0, acc[i][3]);
        out.pixels()[i] = {clampByte(acc[i][0] / n), clampByte(acc[i][1] / n),
                           clampByte(acc[i][2] / n), 255};
    }
    return out;
}

// ---- statistics -------------------------------------------------------------------
namespace {
std::vector<double> luminance(const ledvideo::Frame& f) {
    std::vector<double> v(f.pixelCount());
    for (std::size_t i = 0; i < v.size(); ++i)
        v[i] = f.pixels()[i].luminance() * 255.0;
    return v;
}
std::vector<double> autocorr(const ledvideo::Frame& f, int maxLag, bool xAxis) {
    if (!f.valid() || maxLag < 0) return {};
    int dim = xAxis ? f.width() : f.height();
    maxLag = std::min(maxLag, dim - 1);
    if (maxLag < 0) return {};
    auto lum = luminance(f);
    double mean = 0;
    for (double v : lum) mean += v;
    mean /= double(lum.size());
    double var = 0;
    for (double v : lum) var += (v - mean) * (v - mean);
    var /= double(lum.size());
    std::vector<double> out(std::size_t(maxLag + 1), 0);
    if (var <= 0) { out[0] = 1; return out; }
    int w = f.width(), h = f.height();
    for (int lag = 0; lag <= maxLag; ++lag) {
        double sum = 0;
        std::size_t n = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                int x2 = xAxis ? x + lag : x;
                int y2 = xAxis ? y : y + lag;
                if (x2 >= w || y2 >= h) continue;
                sum += (lum[std::size_t(y * w + x)] - mean) *
                       (lum[std::size_t(y2 * w + x2)] - mean);
                ++n;
            }
        out[std::size_t(lag)] = n ? (sum / double(n)) / var : 0;
    }
    return out;
}
int detectPeriod(const std::vector<double>& ac, double& strength) {
    strength = 0;
    int best = 0;
    for (std::size_t lag = 2; lag < ac.size(); ++lag)
        if (ac[lag] > strength) { strength = ac[lag]; best = int(lag); }
    return strength >= 0.35 ? best : 0;
}
}  // namespace
std::vector<double> autocorrelationX(const ledvideo::Frame& f, int maxLag) {
    return autocorr(f, maxLag, true);
}
std::vector<double> autocorrelationY(const ledvideo::Frame& f, int maxLag) {
    return autocorr(f, maxLag, false);
}
double tileabilityScore(const ledvideo::Frame& f) {
    if (!f.valid() || f.width() < 2 || f.height() < 2) return 0;
    double sum = 0;
    int n = 0;
    int w = f.width(), h = f.height();
    for (int y = 0; y < h; ++y) {
        sum += std::sqrt(pixDiff2(f.pixels()[std::size_t(y * w)],
                                  f.pixels()[std::size_t(y * w + w - 1)]) / 3.0);
        ++n;
    }
    for (int x = 0; x < w; ++x) {
        sum += std::sqrt(pixDiff2(f.pixels()[std::size_t(x)],
                                  f.pixels()[std::size_t((h - 1) * w + x)]) / 3.0);
        ++n;
    }
    double meanDelta = sum / n;  // 0..255
    return std::clamp(1.0 - meanDelta / 48.0, 0.0, 1.0);
}
TextureStats analyzeTexture(const ledvideo::Frame& f) {
    TextureStats st;
    if (!f.valid() || f.pixelCount() == 0) return st;
    auto lum = luminance(f);
    double mean = 0;
    for (double v : lum) mean += v;
    mean /= double(lum.size());
    double var = 0;
    std::array<std::uint64_t, 256> hist{};
    for (double v : lum) {
        var += (v - mean) * (v - mean);
        ++hist[std::size_t(std::clamp(std::lround(v), 0L, 255L))];
    }
    st.meanLuminance = mean;
    st.stdLuminance = std::sqrt(var / double(lum.size()));
    for (auto c : hist)
        if (c) {
            double p = double(c) / double(lum.size());
            st.entropyBits -= p * std::log2(p);
        }
    auto acx = autocorrelationX(f, std::min(64, f.width() / 2));
    auto acy = autocorrelationY(f, std::min(64, f.height() / 2));
    st.periodX = detectPeriod(acx, st.periodStrengthX);
    st.periodY = detectPeriod(acy, st.periodStrengthY);
    st.tileability = tileabilityScore(f);
    st.valid = true;
    return st;
}
ledvideo::Frame makeTileable(const ledvideo::Frame& f, int blendWidth) {
    if (!f.valid()) return {};
    ledvideo::Frame out = f;
    int w = f.width(), h = f.height();
    int bx = std::clamp(blendWidth, 1, std::max(1, w / 2));
    for (int y = 0; y < h; ++y)
        for (int i = 0; i < bx; ++i) {
            auto left = f.pixels()[std::size_t(y * w + i)];
            auto right = f.pixels()[std::size_t(y * w + (w - 1 - i))];
            auto avg = blendPx(left, right, 0.5);
            double t = double(i) / double(bx);
            out.pixels()[std::size_t(y * w + i)] = blendPx(avg, left, t);
            out.pixels()[std::size_t(y * w + (w - 1 - i))] =
                blendPx(avg, right, t);
        }
    ledvideo::Frame in = out;
    int by = std::clamp(blendWidth, 1, std::max(1, h / 2));
    for (int x = 0; x < w; ++x)
        for (int i = 0; i < by; ++i) {
            auto top = in.pixels()[std::size_t(i * w + x)];
            auto bottom = in.pixels()[std::size_t((h - 1 - i) * w + x)];
            auto avg = blendPx(top, bottom, 0.5);
            double t = double(i) / double(by);
            out.pixels()[std::size_t(i * w + x)] = blendPx(avg, top, t);
            out.pixels()[std::size_t((h - 1 - i) * w + x)] =
                blendPx(avg, bottom, t);
        }
    return out;
}
ledvideo::Frame tilePreview2x2(const ledvideo::Frame& f) {
    if (!f.valid()) return {};
    ledvideo::Frame out(f.width() * 2, f.height() * 2);
    for (int ty = 0; ty < 2; ++ty)
        for (int tx = 0; tx < 2; ++tx)
            out.blit(f, {tx * f.width(), ty * f.height(), f.width(), f.height()});
    return out;
}

// ---- plan -------------------------------------------------------------------------
std::vector<std::string> TexturePlan::validate() const {
    std::vector<std::string> e;
    QuiltOptions q;
    q.tileSize = tileSize;
    q.overlap = overlap;
    for (auto& s : q.validate()) e.push_back(s);
    if (outW <= 0 || outH <= 0 || outW > 8192 || outH > 8192)
        e.push_back("output size out of range");
    return e;
}
std::string TexturePlan::serialize() const {
    std::ostringstream os;
    os << "media16-texture-plan/1 tile=" << tileSize << " overlap=" << overlap
       << " out=" << outW << "x" << outH
       << " tileable=" << (makeTileableFirst ? 1 : 0)
       << " score=" << sampleTileability;
    return os.str();
}
std::optional<TexturePlan> TexturePlan::parse(const std::string& text) {
    if (text.rfind("media16-texture-plan/1", 0) != 0) return std::nullopt;
    TexturePlan p;
    std::istringstream is(text);
    std::string tok;
    is >> tok;
    try {
        while (is >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos) return std::nullopt;
            std::string k = tok.substr(0, eq), v = tok.substr(eq + 1);
            if (k == "tile") p.tileSize = std::stoi(v);
            else if (k == "overlap") p.overlap = std::stoi(v);
            else if (k == "out") {
                auto x = v.find('x');
                if (x == std::string::npos) return std::nullopt;
                p.outW = std::stoi(v.substr(0, x));
                p.outH = std::stoi(v.substr(x + 1));
            } else if (k == "tileable") p.makeTileableFirst = v == "1";
            else if (k == "score") p.sampleTileability = std::stod(v);
            else return std::nullopt;
        }
    } catch (...) {
        return std::nullopt;
    }
    if (!p.validate().empty()) return std::nullopt;
    return p;
}
TexturePlan suggestTexturePlan(const ledvideo::Frame& sample, int outW, int outH) {
    TexturePlan p;
    p.outW = std::clamp(outW, 16, 8192);
    p.outH = std::clamp(outH, 16, 8192);
    int smallest = sample.valid() ? std::min(sample.width(), sample.height()) : 64;
    p.tileSize = std::clamp(smallest / 2, 16, 96);
    p.overlap = std::max(4, p.tileSize / 4);
    p.sampleTileability = tileabilityScore(sample);
    p.makeTileableFirst = p.sampleTileability < 0.7;
    p.rationale = p.makeTileableFirst
        ? "sample edges mismatch; make tileable before quilting"
        : "sample already tiles well; quilt directly";
    return p;
}

}  // namespace lumen::media16
