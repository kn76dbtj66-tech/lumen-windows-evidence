// LUMEN media11 — inpainting / seamless-clone implementation. See inpaint.hpp.
#include "lumen/media11/inpaint.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <queue>

namespace lumen::media11 {
namespace {
using ledvideo::Frame;
using ledvideo::Pixel;
std::uint8_t byte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0)));
}
double luma(Pixel p) { return 0.2126 * p.r + 0.7152 * p.g + 0.0722 * p.b; }
const int kDx[4] = {1, -1, 0, 0}, kDy[4] = {0, 0, 1, -1};
bool usable(const Frame& f, const HoleMask& m) {
    return f.valid() && m.valid() && m.w == f.width() && m.h == f.height();
}
} // namespace

bool HoleMask::at(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= w || y >= h) return false;
    return v[std::size_t(y) * w + x] != 0;
}
std::size_t HoleMask::count() const {
    if (!valid()) return 0;
    return std::size_t(std::count_if(v.begin(), v.end(),
                                     [](std::uint8_t x) { return x != 0; }));
}
double HoleMask::coverage01() const {
    return valid() ? double(count()) / double(v.size()) : 0.0;
}
HoleMask makeHoleMask(int w, int h, bool filled) {
    HoleMask m;
    if (w <= 0 || h <= 0) return m;
    m.w = w; m.h = h;
    m.v.assign(std::size_t(w) * h, filled ? 255 : 0);
    return m;
}
HoleMask holeMaskFromRect(int w, int h, ledvideo::RectI rect) {
    HoleMask m = makeHoleMask(w, h);
    if (!m.valid()) return m;
    int x0 = std::clamp(rect.x, 0, w), x1 = std::clamp(rect.x + rect.w, 0, w);
    int y0 = std::clamp(rect.y, 0, h), y1 = std::clamp(rect.y + rect.h, 0, h);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) m.v[std::size_t(y) * w + x] = 255;
    return m;
}
HoleMask dilateHoleMask(const HoleMask& m, int iterations) {
    if (!m.valid()) return HoleMask{};
    HoleMask cur = m;
    for (int it = 0; it < std::clamp(iterations, 0, 512); ++it) {
        HoleMask next = cur;
        for (int y = 0; y < m.h; ++y)
            for (int x = 0; x < m.w; ++x) {
                if (cur.at(x, y)) continue;
                for (int d = 0; d < 4; ++d)
                    if (cur.at(x + kDx[d], y + kDy[d])) {
                        next.v[std::size_t(y) * m.w + x] = 255;
                        break;
                    }
            }
        cur = next;
    }
    return cur;
}

Frame inpaintDiffusion(const Frame& f, const HoleMask& mask, int iterations) {
    if (!usable(f, mask)) return Frame{};
    std::size_t holes = mask.count();
    if (holes == 0) return f;
    if (holes == f.pixelCount()) return Frame{};
    int w = f.width(), h = f.height();
    // Push-pull initialization: repeatedly average known pixels into a
    // half-size pyramid, then pull values back down into the holes, so
    // relaxation starts close to the harmonic solution.
    struct Level { int w, h; std::vector<std::array<double, 3>> c; std::vector<char> known; };
    std::vector<Level> pyr;
    Level base{w, h, {}, {}};
    base.c.resize(f.pixelCount());
    base.known.resize(f.pixelCount());
    for (std::size_t i = 0; i < f.pixelCount(); ++i) {
        Pixel p = f.pixels()[i];
        base.c[i] = {double(p.r), double(p.g), double(p.b)};
        base.known[i] = mask.v[i] == 0;
    }
    pyr.push_back(std::move(base));
    while (pyr.back().w > 1 || pyr.back().h > 1) {
        const Level& src = pyr.back();
        Level dst{std::max(1, (src.w + 1) / 2), std::max(1, (src.h + 1) / 2), {}, {}};
        dst.c.assign(std::size_t(dst.w) * dst.h, {0, 0, 0});
        dst.known.assign(std::size_t(dst.w) * dst.h, 0);
        for (int y = 0; y < dst.h; ++y)
            for (int x = 0; x < dst.w; ++x) {
                std::array<double, 3> sum{0, 0, 0};
                int cnt = 0;
                for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx) {
                        int sx = std::min(src.w - 1, x * 2 + dx);
                        int sy = std::min(src.h - 1, y * 2 + dy);
                        std::size_t si = std::size_t(sy) * src.w + sx;
                        if (src.known[si]) {
                            for (int c = 0; c < 3; ++c) sum[c] += src.c[si][c];
                            ++cnt;
                        }
                    }
                if (cnt) {
                    std::size_t di = std::size_t(y) * dst.w + x;
                    for (int c = 0; c < 3; ++c) dst.c[di][c] = sum[c] / cnt;
                    dst.known[di] = 1;
                }
            }
        pyr.push_back(std::move(dst));
        if (pyr.size() > 32) break;
    }
    // Pull: fill unknown pixels of each level from the coarser one.
    for (std::size_t li = pyr.size() - 1; li-- > 0;) {
        Level& dst = pyr[li];
        const Level& src = pyr[li + 1];
        for (int y = 0; y < dst.h; ++y)
            for (int x = 0; x < dst.w; ++x) {
                std::size_t di = std::size_t(y) * dst.w + x;
                if (dst.known[di]) continue;
                int sx = std::min(src.w - 1, x / 2), sy = std::min(src.h - 1, y / 2);
                dst.c[di] = src.c[std::size_t(sy) * src.w + sx];
            }
    }
    std::vector<std::array<double, 3>> img = pyr[0].c;
    // Gauss-Seidel relaxation of Laplace's equation inside the hole.
    int iters = std::clamp(iterations, 0, 10000);
    for (int it = 0; it < iters; ++it) {
        double maxDelta = 0;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (!mask.at(x, y)) continue;
                std::array<double, 3> sum{0, 0, 0};
                int cnt = 0;
                for (int d = 0; d < 4; ++d) {
                    int nx = x + kDx[d], ny = y + kDy[d];
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    const auto& nb = img[std::size_t(ny) * w + nx];
                    for (int c = 0; c < 3; ++c) sum[c] += nb[c];
                    ++cnt;
                }
                if (!cnt) continue;
                auto& px = img[std::size_t(y) * w + x];
                for (int c = 0; c < 3; ++c) {
                    double nv = sum[c] / cnt;
                    maxDelta = std::max(maxDelta, std::abs(nv - px[c]));
                    px[c] = nv;
                }
            }
        if (maxDelta < 1e-4) break;
    }
    Frame out = f;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (mask.at(x, y)) {
                const auto& c = img[std::size_t(y) * w + x];
                out.set(x, y, {byte(c[0]), byte(c[1]), byte(c[2]), f.at(x, y)->a});
            }
    return out;
}

Frame inpaintFastMarching(const Frame& f, const HoleMask& mask, int radius) {
    if (!usable(f, mask)) return Frame{};
    std::size_t holes = mask.count();
    if (holes == 0) return f;
    if (holes == f.pixelCount()) return Frame{};
    int w = f.width(), h = f.height();
    radius = std::clamp(radius, 1, 8);
    // BFS distance from known pixels: fill order (Telea's T field, approx).
    const int INF = 1 << 29;
    std::vector<int> dist(f.pixelCount(), INF);
    std::queue<std::pair<int, int>> q;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (!mask.at(x, y)) { dist[std::size_t(y) * w + x] = 0; q.emplace(x, y); }
    while (!q.empty()) {
        auto [x, y] = q.front(); q.pop();
        for (int d = 0; d < 4; ++d) {
            int nx = x + kDx[d], ny = y + kDy[d];
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            std::size_t ni = std::size_t(ny) * w + nx;
            if (dist[ni] == INF) {
                dist[ni] = dist[std::size_t(y) * w + x] + 1;
                q.emplace(nx, ny);
            }
        }
    }
    std::vector<std::pair<int, int>> order;
    order.reserve(holes);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (mask.at(x, y)) order.emplace_back(x, y);
    std::sort(order.begin(), order.end(), [&](auto& a, auto& b) {
        return dist[std::size_t(a.second) * w + a.first] <
               dist[std::size_t(b.second) * w + b.first];
    });
    Frame out = f;
    std::vector<char> known(f.pixelCount());
    for (std::size_t i = 0; i < known.size(); ++i) known[i] = mask.v[i] == 0;
    for (auto [x, y] : order) {
        // Gradient direction at the boundary (for the dir weight).
        double gx = 0, gy = 0;
        if (x > 0 && x + 1 < w && known[std::size_t(y) * w + x - 1] &&
            known[std::size_t(y) * w + x + 1])
            gx = luma(*out.at(x + 1, y)) - luma(*out.at(x - 1, y));
        if (y > 0 && y + 1 < h && known[std::size_t(y - 1) * w + x] &&
            known[std::size_t(y + 1) * w + x])
            gy = luma(*out.at(x, y + 1)) - luma(*out.at(x, y - 1));
        double gl = std::sqrt(gx * gx + gy * gy);
        std::array<double, 3> sum{0, 0, 0};
        double wSum = 0;
        for (int dy = -radius; dy <= radius; ++dy)
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx == 0 && dy == 0) continue;
                int nx = x + dx, ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                if (!known[std::size_t(ny) * w + nx]) continue;
                double d2 = double(dx * dx + dy * dy);
                double dstW = 1.0 / d2;                                   // dst
                double levW = 1.0 / (1.0 + std::abs(dist[std::size_t(ny) * w + nx] -
                                                     dist[std::size_t(y) * w + x])); // lev
                double dirW = 1.0;                                        // dir
                if (gl > 1e-6) {
                    // Prefer neighbours along the isophote (perp. to gradient).
                    double dot = std::abs((-gy * dx + gx * dy) / (gl * std::sqrt(d2)));
                    dirW = 0.25 + dot;
                }
                double weight = dstW * levW * dirW;
                Pixel p = *out.at(nx, ny);
                sum[0] += weight * p.r; sum[1] += weight * p.g; sum[2] += weight * p.b;
                wSum += weight;
            }
        if (wSum > 0)
            out.set(x, y, {byte(sum[0] / wSum), byte(sum[1] / wSum),
                           byte(sum[2] / wSum), f.at(x, y)->a});
        known[std::size_t(y) * w + x] = 1;
    }
    return out;
}

Frame poissonBlend(const Frame& src, const Frame& dst, const HoleMask& mask,
                   int offsetX, int offsetY, GradientMode mode, int iterations) {
    if (!dst.valid()) return Frame{};
    if (!src.valid() || !mask.valid() || mask.w != src.width() ||
        mask.h != src.height())
        return dst;
    int dw = dst.width(), dh = dst.height();
    // Unknowns: mask pixels landing inside dst.
    auto inside = [&](int sx, int sy) {
        int dx = sx + offsetX, dy = sy + offsetY;
        return mask.at(sx, sy) && dx >= 0 && dy >= 0 && dx < dw && dy < dh;
    };
    bool any = false;
    for (int y = 0; y < src.height() && !any; ++y)
        for (int x = 0; x < src.width(); ++x)
            if (inside(x, y)) { any = true; break; }
    if (!any) return dst;
    // Solve per channel on dst-sized grid; initialize with src values.
    std::vector<std::array<double, 3>> img(dst.pixelCount());
    std::vector<char> unknown(dst.pixelCount(), 0);
    for (std::size_t i = 0; i < img.size(); ++i) {
        Pixel p = dst.pixels()[i];
        img[i] = {double(p.r), double(p.g), double(p.b)};
    }
    for (int sy = 0; sy < src.height(); ++sy)
        for (int sx = 0; sx < src.width(); ++sx)
            if (inside(sx, sy)) {
                std::size_t di = std::size_t(sy + offsetY) * dw + (sx + offsetX);
                Pixel p = *src.at(sx, sy);
                img[di] = {double(p.r), double(p.g), double(p.b)};
                unknown[di] = 1;
            }
    auto srcAt = [&](int sx, int sy, int c) -> double {
        sx = std::clamp(sx, 0, src.width() - 1);
        sy = std::clamp(sy, 0, src.height() - 1);
        Pixel p = *src.at(sx, sy);
        return c == 0 ? p.r : c == 1 ? p.g : p.b;
    };
    auto dstAt = [&](int dx, int dy, int c) -> double {
        dx = std::clamp(dx, 0, dw - 1);
        dy = std::clamp(dy, 0, dh - 1);
        Pixel p = *dst.at(dx, dy);
        return c == 0 ? p.r : c == 1 ? p.g : p.b;
    };
    int iters = std::clamp(iterations, 0, 20000);
    for (int it = 0; it < iters; ++it) {
        double maxDelta = 0;
        for (int dy = 0; dy < dh; ++dy)
            for (int dx = 0; dx < dw; ++dx) {
                std::size_t di = std::size_t(dy) * dw + dx;
                if (!unknown[di]) continue;
                int sx = dx - offsetX, sy = dy - offsetY;
                for (int c = 0; c < 3; ++c) {
                    double sum = 0;
                    int cnt = 0;
                    for (int d = 0; d < 4; ++d) {
                        int ndx = dx + kDx[d], ndy = dy + kDy[d];
                        if (ndx < 0 || ndy < 0 || ndx >= dw || ndy >= dh) continue;
                        double neighbour = img[std::size_t(ndy) * dw + ndx][c];
                        double gradSrc = srcAt(sx, sy, c) -
                                         srcAt(sx + kDx[d], sy + kDy[d], c);
                        double grad = gradSrc;
                        if (mode == GradientMode::Mixed) {
                            double gradDst = dstAt(dx, dy, c) - dstAt(ndx, ndy, c);
                            if (std::abs(gradDst) > std::abs(gradSrc)) grad = gradDst;
                        }
                        sum += neighbour + grad;
                        ++cnt;
                    }
                    if (!cnt) continue;
                    double nv = sum / cnt;
                    maxDelta = std::max(maxDelta, std::abs(nv - img[di][c]));
                    img[di][c] = nv;
                }
            }
        if (maxDelta < 1e-4) break;
    }
    Frame out = dst;
    for (int dy = 0; dy < dh; ++dy)
        for (int dx = 0; dx < dw; ++dx) {
            std::size_t di = std::size_t(dy) * dw + dx;
            if (unknown[di])
                out.set(dx, dy, {byte(img[di][0]), byte(img[di][1]),
                                 byte(img[di][2]), dst.at(dx, dy)->a});
        }
    return out;
}

std::vector<DefectPoint> detectDefectPixels(const Frame& f, double threshold) {
    std::vector<DefectPoint> out;
    if (!f.valid() || f.width() < 3 || f.height() < 3) return out;
    double thr = std::max(1.0, threshold);
    for (int y = 1; y + 1 < f.height(); ++y)
        for (int x = 1; x + 1 < f.width(); ++x) {
            std::array<double, 8> nb{};
            int i = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (dx || dy) nb[i++] = luma(*f.at(x + dx, y + dy));
            std::array<double, 8> sorted = nb;
            std::sort(sorted.begin(), sorted.end());
            double median = (sorted[3] + sorted[4]) / 2.0;
            // Neighbourhood must be locally consistent: interquartile
            // spread small, else this is texture/an edge, not a defect.
            double spread = sorted[5] - sorted[2];
            double dev = luma(*f.at(x, y)) - median;
            if (std::abs(dev) > thr && spread < thr * 0.6)
                out.push_back({x, y, dev > 0, std::abs(dev)});
        }
    return out;
}

Frame repairDefects(const Frame& f, const std::vector<DefectPoint>& defects) {
    if (!f.valid()) return Frame{};
    Frame out = f;
    for (const DefectPoint& d : defects) {
        if (d.x < 0 || d.y < 0 || d.x >= f.width() || d.y >= f.height()) continue;
        std::array<std::array<int, 8>, 3> nb{};
        int i = 0;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                int nx = std::clamp(d.x + dx, 0, f.width() - 1);
                int ny = std::clamp(d.y + dy, 0, f.height() - 1);
                Pixel p = *f.at(nx, ny);
                nb[0][i] = p.r; nb[1][i] = p.g; nb[2][i] = p.b;
                ++i;
            }
        std::array<std::uint8_t, 3> med{};
        for (int c = 0; c < 3; ++c) {
            std::sort(nb[c].begin(), nb[c].end());
            med[c] = byte((nb[c][3] + nb[c][4]) / 2.0);
        }
        out.set(d.x, d.y, {med[0], med[1], med[2], f.at(d.x, d.y)->a});
    }
    return out;
}

Frame autoRepairDefects(const Frame& f, double threshold,
                        std::size_t* repairedCount) {
    if (!f.valid()) {
        if (repairedCount) *repairedCount = 0;
        return Frame{};
    }
    auto defects = detectDefectPixels(f, threshold);
    if (repairedCount) *repairedCount = defects.size();
    return repairDefects(f, defects);
}

double boundaryContinuity(const Frame& f, const HoleMask& mask) {
    if (!usable(f, mask)) return -1;
    double sum = 0;
    std::uint64_t cnt = 0;
    for (int y = 0; y < f.height(); ++y)
        for (int x = 0; x < f.width(); ++x) {
            if (!mask.at(x, y)) continue;
            for (int d = 0; d < 4; ++d) {
                int nx = x + kDx[d], ny = y + kDy[d];
                if (nx < 0 || ny < 0 || nx >= f.width() || ny >= f.height())
                    continue;
                if (mask.at(nx, ny)) continue;
                sum += std::abs(luma(*f.at(x, y)) - luma(*f.at(nx, ny)));
                ++cnt;
            }
        }
    return cnt ? sum / double(cnt) : -1;
}

} // namespace lumen::media11
