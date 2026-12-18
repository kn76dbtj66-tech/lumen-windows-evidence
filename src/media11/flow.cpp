// LUMEN media11 — dense optical-flow implementation. See flow.hpp.
#include "lumen/media11/flow.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace lumen::media11 {
namespace {
using ledvideo::Frame;
using ledvideo::Pixel;
std::uint8_t byte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0)));
}
bool sameSize(const Frame& a, const Frame& b) {
    return a.valid() && b.valid() && a.width() == b.width() &&
           a.height() == b.height();
}
std::vector<double> lumaPlane(const Frame& f) {
    std::vector<double> p(f.pixelCount());
    for (std::size_t i = 0; i < p.size(); ++i) p[i] = f.pixels()[i].luminance();
    return p;
}
double sampleBilinear(const std::vector<double>& p, int w, int h, double x, double y) {
    x = std::clamp(x, 0.0, w - 1.0);
    y = std::clamp(y, 0.0, h - 1.0);
    int x0 = int(x), y0 = int(y);
    int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    double ax = x - x0, ay = y - y0;
    return (1 - ax) * (1 - ay) * p[std::size_t(y0) * w + x0] +
           ax * (1 - ay) * p[std::size_t(y0) * w + x1] +
           (1 - ax) * ay * p[std::size_t(y1) * w + x0] +
           ax * ay * p[std::size_t(y1) * w + x1];
}
} // namespace

std::pair<double, double> FlowField::at(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= w || y >= h) return {0, 0};
    std::size_t i = std::size_t(y) * w + x;
    return {u[i], v[i]};
}
double FlowField::magnitudeAt(int x, int y) const {
    auto [uu, vv] = at(x, y);
    return std::sqrt(uu * uu + vv * vv);
}
FlowField makeFlow(int w, int h) {
    FlowField f;
    if (w <= 0 || h <= 0) return f;
    f.w = w; f.h = h;
    f.u.assign(std::size_t(w) * h, 0.0f);
    f.v.assign(std::size_t(w) * h, 0.0f);
    return f;
}

FlowField hornSchunckFlow(const Frame& prev, const Frame& cur, int iterations,
                          double alpha) {
    if (!sameSize(prev, cur)) return FlowField{};
    int w = prev.width(), h = prev.height();
    std::vector<double> a = lumaPlane(prev), b = lumaPlane(cur);
    // Derivatives on the average image (classic HS formulation).
    std::vector<double> Ix(prev.pixelCount()), Iy(prev.pixelCount()),
        It(prev.pixelCount());
    auto avg = [&](int x, int y) {
        x = std::clamp(x, 0, w - 1); y = std::clamp(y, 0, h - 1);
        std::size_t i = std::size_t(y) * w + x;
        return (a[i] + b[i]) / 2.0;
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t i = std::size_t(y) * w + x;
            Ix[i] = (avg(x + 1, y) - avg(x - 1, y)) / 2.0;
            Iy[i] = (avg(x, y + 1) - avg(x, y - 1)) / 2.0;
            It[i] = b[i] - a[i];
        }
    std::vector<double> u(prev.pixelCount(), 0.0), v(prev.pixelCount(), 0.0);
    double alpha2 = std::max(1e-9, alpha) * std::max(1e-9, alpha);
    int iters = std::clamp(iterations, 1, 2000);
    std::vector<double> uAvg(u.size()), vAvg(v.size());
    for (int it = 0; it < iters; ++it) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                std::size_t i = std::size_t(y) * w + x;
                double su = 0, sv = 0;
                int cnt = 0;
                const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
                for (int d = 0; d < 4; ++d) {
                    int nx = std::clamp(x + dx[d], 0, w - 1);
                    int ny = std::clamp(y + dy[d], 0, h - 1);
                    su += u[std::size_t(ny) * w + nx];
                    sv += v[std::size_t(ny) * w + nx];
                    ++cnt;
                }
                uAvg[i] = su / cnt;
                vAvg[i] = sv / cnt;
            }
        for (std::size_t i = 0; i < u.size(); ++i) {
            double denom = alpha2 + Ix[i] * Ix[i] + Iy[i] * Iy[i];
            double common = (Ix[i] * uAvg[i] + Iy[i] * vAvg[i] + It[i]) / denom;
            u[i] = uAvg[i] - Ix[i] * common;
            v[i] = vAvg[i] - Iy[i] * common;
        }
    }
    FlowField out = makeFlow(w, h);
    for (std::size_t i = 0; i < u.size(); ++i) {
        out.u[i] = float(u[i]);
        out.v[i] = float(v[i]);
    }
    return out;
}

LucasKanadeResult lucasKanadeFlow(const Frame& prev, const Frame& cur, int radius) {
    LucasKanadeResult res;
    if (!sameSize(prev, cur)) return res;
    int w = prev.width(), h = prev.height();
    radius = std::clamp(radius, 1, 8);
    std::vector<double> a = lumaPlane(prev), b = lumaPlane(cur);
    auto A = [&](int x, int y) {
        return a[std::size_t(std::clamp(y, 0, h - 1)) * w + std::clamp(x, 0, w - 1)];
    };
    res.flow = makeFlow(w, h);
    res.confidence.assign(prev.pixelCount(), 0.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double sxx = 0, sxy = 0, syy = 0, sxt = 0, syt = 0;
            for (int dy = -radius; dy <= radius; ++dy)
                for (int dx = -radius; dx <= radius; ++dx) {
                    int px = x + dx, py = y + dy;
                    double ix = (A(px + 1, py) - A(px - 1, py)) / 2.0;
                    double iy = (A(px, py + 1) - A(px, py - 1)) / 2.0;
                    int cx = std::clamp(px, 0, w - 1), cy = std::clamp(py, 0, h - 1);
                    double it = b[std::size_t(cy) * w + cx] - a[std::size_t(cy) * w + cx];
                    sxx += ix * ix; sxy += ix * iy; syy += iy * iy;
                    sxt += ix * it; syt += iy * it;
                }
            double det = sxx * syy - sxy * sxy;
            double trace = sxx + syy;
            // Smaller eigenvalue of the structure tensor.
            double disc = std::sqrt(std::max(0.0, trace * trace / 4.0 - det));
            double lambdaMin = trace / 2.0 - disc;
            std::size_t i = std::size_t(y) * w + x;
            res.confidence[i] = float(lambdaMin / (lambdaMin + 0.001));
            if (det > 1e-9 && lambdaMin > 1e-6) {
                double uu = (-syy * sxt + sxy * syt) / det;
                double vv = (sxy * sxt - sxx * syt) / det;
                // Reject implausible jumps (linearization breakdown).
                if (std::abs(uu) < 32 && std::abs(vv) < 32) {
                    res.flow.u[i] = float(uu);
                    res.flow.v[i] = float(vv);
                } else res.confidence[i] = 0.0f;
            }
        }
    return res;
}

FlowField blockMatchingFlow(const Frame& prev, const Frame& cur, int blockSize,
                            int searchRadius) {
    if (!sameSize(prev, cur)) return FlowField{};
    int w = prev.width(), h = prev.height();
    blockSize = std::clamp(blockSize, 2, 64);
    searchRadius = std::clamp(searchRadius, 0, 64);
    std::vector<double> a = lumaPlane(prev), b = lumaPlane(cur);
    FlowField out = makeFlow(w, h);
    for (int by = 0; by < h; by += blockSize)
        for (int bx = 0; bx < w; bx += blockSize) {
            int bw = std::min(blockSize, w - bx), bh = std::min(blockSize, h - by);
            double bestSad = 1e100;
            int bestDx = 0, bestDy = 0;
            for (int dy = -searchRadius; dy <= searchRadius; ++dy)
                for (int dx = -searchRadius; dx <= searchRadius; ++dx) {
                    double sad = 0;
                    for (int y = 0; y < bh; ++y)
                        for (int x = 0; x < bw; ++x) {
                            int cx = std::clamp(bx + x + dx, 0, w - 1);
                            int cy = std::clamp(by + y + dy, 0, h - 1);
                            sad += std::abs(a[std::size_t(by + y) * w + bx + x] -
                                            b[std::size_t(cy) * w + cx]);
                        }
                    // Tie-break toward smaller displacement.
                    double penalized = sad + 1e-6 * (std::abs(dx) + std::abs(dy));
                    if (penalized < bestSad) {
                        bestSad = penalized; bestDx = dx; bestDy = dy;
                    }
                }
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x) {
                    std::size_t i = std::size_t(by + y) * w + bx + x;
                    out.u[i] = float(bestDx);
                    out.v[i] = float(bestDy);
                }
        }
    return out;
}

Frame warpByFlow(const Frame& f, const FlowField& flow, double scale) {
    if (!f.valid() || !flow.valid() || flow.w != f.width() ||
        flow.h != f.height())
        return Frame{};
    int w = f.width(), h = f.height();
    Frame out(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto [uu, vv] = flow.at(x, y);
            double sx = x - scale * uu, sy = y - scale * vv;
            // Bilinear per channel via sampleUv on pixel centres.
            out.set(x, y, f.sampleUv((sx + 0.5) / w, (sy + 0.5) / h,
                                     ledvideo::SampleMode::Bilinear));
        }
    out.sequence = f.sequence;
    out.timestampUs = f.timestampUs;
    out.sourceId = f.sourceId;
    return out;
}

double flowWarpError(const Frame& prev, const Frame& cur, const FlowField& flow) {
    if (!sameSize(prev, cur)) return -1;
    Frame warped = warpByFlow(prev, flow, 1.0);
    if (!warped.valid()) return -1;
    double sum = 0;
    for (std::size_t i = 0; i < cur.pixelCount(); ++i)
        sum += std::abs(warped.pixels()[i].luminance() -
                        cur.pixels()[i].luminance()) * 255.0;
    return sum / double(cur.pixelCount());
}

std::vector<float> divergenceMap(const FlowField& flow) {
    if (!flow.valid()) return {};
    std::vector<float> out(flow.u.size());
    for (int y = 0; y < flow.h; ++y)
        for (int x = 0; x < flow.w; ++x) {
            double dudx = (flow.at(std::min(x + 1, flow.w - 1), y).first -
                           flow.at(std::max(x - 1, 0), y).first) / 2.0;
            double dvdy = (flow.at(x, std::min(y + 1, flow.h - 1)).second -
                           flow.at(x, std::max(y - 1, 0)).second) / 2.0;
            out[std::size_t(y) * flow.w + x] = float(dudx + dvdy);
        }
    return out;
}
std::vector<float> curlMap(const FlowField& flow) {
    if (!flow.valid()) return {};
    std::vector<float> out(flow.u.size());
    for (int y = 0; y < flow.h; ++y)
        for (int x = 0; x < flow.w; ++x) {
            double dvdx = (flow.at(std::min(x + 1, flow.w - 1), y).second -
                           flow.at(std::max(x - 1, 0), y).second) / 2.0;
            double dudy = (flow.at(x, std::min(y + 1, flow.h - 1)).first -
                           flow.at(x, std::max(y - 1, 0)).first) / 2.0;
            out[std::size_t(y) * flow.w + x] = float(dvdx - dudy);
        }
    return out;
}

FlowStats flowStats(const FlowField& flow) {
    FlowStats s;
    if (!flow.valid()) return s;
    s.valid = true;
    double sumU = 0, sumV = 0, sumMag = 0;
    std::uint64_t moving = 0;
    for (std::size_t i = 0; i < flow.u.size(); ++i) {
        double mag = std::sqrt(double(flow.u[i]) * flow.u[i] +
                               double(flow.v[i]) * flow.v[i]);
        sumU += flow.u[i]; sumV += flow.v[i]; sumMag += mag;
        s.maxMagnitude = std::max(s.maxMagnitude, mag);
        if (mag > 0.5) ++moving;
    }
    double n = double(flow.u.size());
    s.meanU = sumU / n; s.meanV = sumV / n; s.meanMagnitude = sumMag / n;
    s.movingFraction = moving / n;
    auto div = divergenceMap(flow), curl = curlMap(flow);
    double sd = 0, sc = 0;
    for (float v : div) sd += v;
    for (float v : curl) sc += v;
    s.meanDivergence = sd / n;
    s.meanCurl = sc / n;
    return s;
}

std::pair<double, double> dominantMotion(const FlowField& flow) {
    if (!flow.valid()) return {0, 0};
    std::vector<float> us = flow.u, vs = flow.v;
    std::size_t mid = us.size() / 2;
    std::nth_element(us.begin(), us.begin() + std::ptrdiff_t(mid), us.end());
    std::nth_element(vs.begin(), vs.begin() + std::ptrdiff_t(mid), vs.end());
    return {us[mid], vs[mid]};
}

FlowField compensateGlobalMotion(const FlowField& flow) {
    if (!flow.valid()) return FlowField{};
    auto [mu, mv] = dominantMotion(flow);
    FlowField out = flow;
    for (std::size_t i = 0; i < out.u.size(); ++i) {
        out.u[i] = float(out.u[i] - mu);
        out.v[i] = float(out.v[i] - mv);
    }
    return out;
}

std::vector<std::uint8_t> motionMask(const FlowField& flow, double thresholdPx) {
    if (!flow.valid()) return {};
    std::vector<std::uint8_t> mask(flow.u.size(), 0);
    for (std::size_t i = 0; i < mask.size(); ++i) {
        double mag = std::sqrt(double(flow.u[i]) * flow.u[i] +
                               double(flow.v[i]) * flow.v[i]);
        mask[i] = mag >= thresholdPx ? 255 : 0;
    }
    return mask;
}

namespace {
std::vector<double> fbErrors(const FlowField& fwd, const FlowField& bwd) {
    std::vector<double> err(fwd.u.size(), 1e9);
    std::vector<double> bu(bwd.u.begin(), bwd.u.end()),
        bv(bwd.v.begin(), bwd.v.end());
    for (int y = 0; y < fwd.h; ++y)
        for (int x = 0; x < fwd.w; ++x) {
            auto [uu, vv] = fwd.at(x, y);
            double bx = x + uu, by = y + vv;
            if (bx < 0 || by < 0 || bx > bwd.w - 1 || by > bwd.h - 1) continue;
            double ru = uu + sampleBilinear(bu, bwd.w, bwd.h, bx, by);
            double rv = vv + sampleBilinear(bv, bwd.w, bwd.h, bx, by);
            err[std::size_t(y) * fwd.w + x] = std::sqrt(ru * ru + rv * rv);
        }
    return err;
}
bool fbUsable(const FlowField& a, const FlowField& b) {
    return a.valid() && b.valid() && a.w == b.w && a.h == b.h;
}
} // namespace

double forwardBackwardError(const FlowField& fwd, const FlowField& bwd) {
    if (!fbUsable(fwd, bwd)) return -1;
    auto err = fbErrors(fwd, bwd);
    double sum = 0;
    std::uint64_t cnt = 0;
    for (double e : err)
        if (e < 1e8) { sum += e; ++cnt; }
    return cnt ? sum / double(cnt) : -1;
}
std::vector<std::uint8_t> consistencyMask(const FlowField& fwd, const FlowField& bwd,
                                          double maxErrorPx) {
    if (!fbUsable(fwd, bwd)) return {};
    auto err = fbErrors(fwd, bwd);
    std::vector<std::uint8_t> mask(err.size(), 0);
    for (std::size_t i = 0; i < err.size(); ++i)
        mask[i] = err[i] <= maxErrorPx ? 255 : 0;
    return mask;
}

Frame renderFlow(const FlowField& flow, double maxMagnitude) {
    if (!flow.valid()) return Frame{};
    double mx = maxMagnitude > 0 ? maxMagnitude : flowStats(flow).maxMagnitude;
    Frame out(flow.w, flow.h, {0, 0, 0, 255});
    for (int y = 0; y < flow.h; ++y)
        for (int x = 0; x < flow.w; ++x) {
            auto [uu, vv] = flow.at(x, y);
            double mag = std::sqrt(uu * uu + vv * vv);
            if (mag < 1e-9 || mx <= 0) continue;
            double hue = std::atan2(-vv, uu); // screen y down
            if (hue < 0) hue += 2 * std::numbers::pi;
            double sat = std::clamp(mag / mx, 0.0, 1.0);
            double val = 0.35 + 0.65 * sat;
            double sector = hue / (std::numbers::pi / 3.0);
            int i = int(sector) % 6;
            double frac = sector - std::floor(sector);
            double p = val * (1 - sat), q = val * (1 - sat * frac),
                   t = val * (1 - sat * (1 - frac));
            std::array<double, 3> rgb{};
            switch (i) {
                case 0: rgb = {val, t, p}; break;
                case 1: rgb = {q, val, p}; break;
                case 2: rgb = {p, val, t}; break;
                case 3: rgb = {p, q, val}; break;
                case 4: rgb = {t, p, val}; break;
                default: rgb = {val, p, q}; break;
            }
            out.set(x, y, {byte(rgb[0] * 255), byte(rgb[1] * 255),
                           byte(rgb[2] * 255), 255});
        }
    return out;
}

Frame renderFlowArrows(const Frame& base, const FlowField& flow, int stepPx,
                       Pixel color) {
    if (!base.valid() || !flow.valid() || flow.w != base.width() ||
        flow.h != base.height())
        return Frame{};
    stepPx = std::clamp(stepPx, 2, 256);
    Frame out = base;
    for (auto& p : out.pixels()) {
        p.r = byte(p.r * 0.5); p.g = byte(p.g * 0.5); p.b = byte(p.b * 0.5);
    }
    for (int cy = stepPx / 2; cy < flow.h; cy += stepPx)
        for (int cx = stepPx / 2; cx < flow.w; cx += stepPx) {
            auto [uu, vv] = flow.at(cx, cy);
            double mag = std::sqrt(uu * uu + vv * vv);
            if (mag < 0.1) { out.set(cx, cy, color); continue; }
            double len = std::min(double(stepPx), 2.0 + mag * 2.0);
            double ex = cx + uu / mag * len, ey = cy + vv / mag * len;
            int steps = std::max(1, int(len * 2));
            for (int s = 0; s <= steps; ++s) {
                int px = int(std::lround(cx + (ex - cx) * s / steps));
                int py = int(std::lround(cy + (ey - cy) * s / steps));
                if (px >= 0 && py >= 0 && px < flow.w && py < flow.h)
                    out.set(px, py, color);
            }
            // Arrow head: two short barbs.
            double ang = std::atan2(vv, uu);
            for (double da : {2.6, -2.6}) {
                int hx = int(std::lround(ex + std::cos(ang + da) * 3.0));
                int hy = int(std::lround(ey + std::sin(ang + da) * 3.0));
                if (hx >= 0 && hy >= 0 && hx < flow.w && hy < flow.h)
                    out.set(hx, hy, color);
            }
        }
    return out;
}

} // namespace lumen::media11
