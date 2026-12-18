// LUMEN media11 — content-aware retargeting implementation. See retarget.hpp.
#include "lumen/media11/retarget.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::media11 {
namespace {
using ledvideo::Frame;
using ledvideo::Pixel;
std::uint8_t byte(double v) {
    return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0)));
}
double luma(Pixel p) { return 0.2126 * p.r + 0.7152 * p.g + 0.0722 * p.b; }
} // namespace

double EnergyMap::at(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= w || y >= h) return 0;
    return e[std::size_t(y) * w + x];
}
double EnergyMap::mean() const {
    if (!valid()) return 0;
    double s = 0;
    for (double v : e) s += v;
    return s / double(e.size());
}
double EnergyMap::max() const {
    if (!valid()) return 0;
    return *std::max_element(e.begin(), e.end());
}

EnergyMap energyMap(const Frame& f, const EnergyWeights& weights,
                    const std::vector<std::uint8_t>& protectMask) {
    EnergyMap m;
    if (!f.valid()) return m;
    int w = f.width(), h = f.height();
    m.w = w; m.h = h;
    m.e.assign(f.pixelCount(), 0.0);
    bool haveMask = protectMask.size() == f.pixelCount();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            Pixel p = *f.at(x, y);
            double gx = luma(*f.at(std::min(x + 1, w - 1), y)) -
                        luma(*f.at(std::max(x - 1, 0), y));
            double gy = luma(*f.at(x, std::min(y + 1, h - 1))) -
                        luma(*f.at(x, std::max(y - 1, 0)));
            double grad = std::sqrt(gx * gx + gy * gy) / 255.0;
            int mx = std::max({p.r, p.g, p.b}), mn = std::min({p.r, p.g, p.b});
            double sat = mx > 0 ? double(mx - mn) / double(mx) : 0.0;
            double cx = w > 1 ? std::abs(x - (w - 1) / 2.0) / ((w - 1) / 2.0) : 0;
            double cy = h > 1 ? std::abs(y - (h - 1) / 2.0) / ((h - 1) / 2.0) : 0;
            double center = 1.0 - std::min(1.0, std::sqrt(cx * cx + cy * cy) / std::sqrt(2.0));
            double e = weights.gradient * grad + weights.saturation * sat * 0.25 +
                       weights.centerBias * center * 0.05;
            if (haveMask && protectMask[std::size_t(y) * w + x])
                e += std::max(0.0, weights.protectBoost);
            m.e[std::size_t(y) * w + x] = std::max(0.0, e);
        }
    return m;
}

std::vector<std::uint8_t> protectRectMask(int w, int h, ledvideo::RectI rect) {
    if (w <= 0 || h <= 0) return {};
    std::vector<std::uint8_t> mask(std::size_t(w) * h, 0);
    int x0 = std::clamp(rect.x, 0, w), x1 = std::clamp(rect.x + rect.w, 0, w);
    int y0 = std::clamp(rect.y, 0, h), y1 = std::clamp(rect.y + rect.h, 0, h);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) mask[std::size_t(y) * w + x] = 255;
    return mask;
}

CarveSeam findCarveSeam(const EnergyMap& energy, bool vertical) {
    CarveSeam seam;
    seam.vertical = vertical;
    if (!energy.valid()) return seam;
    int w = energy.w, h = energy.h;
    // DP along the seam direction: rows for vertical, columns for horizontal.
    int lines = vertical ? h : w;   // seam length
    int span = vertical ? w : h;    // positions per line
    auto costAt = [&](int line, int pos) {
        return vertical ? energy.at(pos, line) : energy.at(line, pos);
    };
    const double INF = std::numeric_limits<double>::infinity();
    std::vector<double> prev(span), cur(span);
    std::vector<std::vector<short>> back(lines, std::vector<short>(span, 0));
    for (int p = 0; p < span; ++p) prev[p] = costAt(0, p);
    for (int line = 1; line < lines; ++line) {
        for (int p = 0; p < span; ++p) {
            double best = INF;
            short bestOff = 0;
            for (int off = -1; off <= 1; ++off) {
                int q = p + off;
                if (q < 0 || q >= span) continue;
                if (prev[q] < best) { best = prev[q]; bestOff = short(off); }
            }
            cur[p] = best + costAt(line, p);
            back[line][p] = bestOff;
        }
        prev.swap(cur);
    }
    int bestPos = int(std::min_element(prev.begin(), prev.end()) - prev.begin());
    seam.cost = prev[bestPos];
    seam.pos.assign(lines, 0);
    int p = bestPos;
    for (int line = lines - 1; line >= 0; --line) {
        seam.pos[line] = p;
        p += back[line][p];
        p = std::clamp(p, 0, span - 1);
    }
    seam.valid = true;
    return seam;
}

namespace {
bool seamFits(const Frame& f, const CarveSeam& seam) {
    if (!f.valid() || !seam.valid) return false;
    if (seam.vertical) {
        if (int(seam.pos.size()) != f.height() || f.width() < 2) return false;
        for (int x : seam.pos) if (x < 0 || x >= f.width()) return false;
    } else {
        if (int(seam.pos.size()) != f.width() || f.height() < 2) return false;
        for (int y : seam.pos) if (y < 0 || y >= f.height()) return false;
    }
    return true;
}
Pixel avgPixel(Pixel a, Pixel b) {
    return {byte((a.r + b.r) / 2.0), byte((a.g + b.g) / 2.0),
            byte((a.b + b.b) / 2.0), byte((a.a + b.a) / 2.0)};
}
} // namespace

Frame removeSeam(const Frame& f, const CarveSeam& seam) {
    if (!seamFits(f, seam)) return Frame{};
    int w = f.width(), h = f.height();
    if (seam.vertical) {
        Frame out(w - 1, h);
        for (int y = 0; y < h; ++y) {
            int ox = 0;
            for (int x = 0; x < w; ++x)
                if (x != seam.pos[y]) out.set(ox++, y, *f.at(x, y));
        }
        out.sequence = f.sequence; out.timestampUs = f.timestampUs;
        out.sourceId = f.sourceId;
        return out;
    }
    Frame out(w, h - 1);
    for (int x = 0; x < w; ++x) {
        int oy = 0;
        for (int y = 0; y < h; ++y)
            if (y != seam.pos[x]) out.set(x, oy++, *f.at(x, y));
    }
    out.sequence = f.sequence; out.timestampUs = f.timestampUs;
    out.sourceId = f.sourceId;
    return out;
}

Frame insertSeam(const Frame& f, const CarveSeam& seam) {
    // Insertion also works on a 1-px dimension, so validate loosely here.
    if (!f.valid() || !seam.valid) return Frame{};
    int w = f.width(), h = f.height();
    if (seam.vertical) {
        if (int(seam.pos.size()) != h) return Frame{};
        Frame out(w + 1, h);
        for (int y = 0; y < h; ++y) {
            int sx = std::clamp(seam.pos[y], 0, w - 1);
            int ox = 0;
            for (int x = 0; x < w; ++x) {
                out.set(ox++, y, *f.at(x, y));
                if (x == sx)
                    out.set(ox++, y,
                            avgPixel(*f.at(x, y), *f.at(std::min(x + 1, w - 1), y)));
            }
        }
        out.sequence = f.sequence; out.timestampUs = f.timestampUs;
        out.sourceId = f.sourceId;
        return out;
    }
    if (int(seam.pos.size()) != w) return Frame{};
    Frame out(w, h + 1);
    for (int x = 0; x < w; ++x) {
        int sy = std::clamp(seam.pos[x], 0, h - 1);
        int oy = 0;
        for (int y = 0; y < h; ++y) {
            out.set(x, oy++, *f.at(x, y));
            if (y == sy)
                out.set(x, oy++,
                        avgPixel(*f.at(x, y), *f.at(x, std::min(y + 1, h - 1))));
        }
    }
    out.sequence = f.sequence; out.timestampUs = f.timestampUs;
    out.sourceId = f.sourceId;
    return out;
}

std::vector<std::uint8_t> carveMask(const std::vector<std::uint8_t>& mask,
                                    int w, int h, const CarveSeam& seam,
                                    bool insert) {
    if (w <= 0 || h <= 0 || mask.size() != std::size_t(w) * h || !seam.valid)
        return {};
    if (seam.vertical) {
        if (int(seam.pos.size()) != h || (!insert && w < 2)) return {};
        int nw = insert ? w + 1 : w - 1;
        std::vector<std::uint8_t> out(std::size_t(nw) * h, 0);
        for (int y = 0; y < h; ++y) {
            int sx = std::clamp(seam.pos[y], 0, w - 1), ox = 0;
            for (int x = 0; x < w; ++x) {
                if (!insert && x == sx) continue;
                out[std::size_t(y) * nw + ox++] = mask[std::size_t(y) * w + x];
                if (insert && x == sx)
                    out[std::size_t(y) * nw + ox++] = mask[std::size_t(y) * w + x];
            }
        }
        return out;
    }
    if (int(seam.pos.size()) != w || (!insert && h < 2)) return {};
    int nh = insert ? h + 1 : h - 1;
    std::vector<std::uint8_t> out(std::size_t(w) * nh, 0);
    for (int x = 0; x < w; ++x) {
        int sy = std::clamp(seam.pos[x], 0, h - 1), oy = 0;
        for (int y = 0; y < h; ++y) {
            if (!insert && y == sy) continue;
            out[std::size_t(oy++) * w + x] = mask[std::size_t(y) * w + x];
            if (insert && y == sy)
                out[std::size_t(oy++) * w + x] = mask[std::size_t(y) * w + x];
        }
    }
    return out;
}

Frame contentAwareResize(const Frame& f, int targetW, int targetH,
                         const EnergyWeights& weights,
                         const std::vector<std::uint8_t>& protectMask) {
    if (!f.valid() || targetW < 1 || targetH < 1) return Frame{};
    targetW = std::min(targetW, f.width() * 4);
    targetH = std::min(targetH, f.height() * 4);
    Frame cur = f;
    std::vector<std::uint8_t> mask =
        protectMask.size() == f.pixelCount() ? protectMask
                                             : std::vector<std::uint8_t>{};
    // Interleave axes proportionally to remaining work.
    while (cur.width() != targetW || cur.height() != targetH) {
        int dw = targetW - cur.width(), dh = targetH - cur.height();
        bool doWidth;
        if (dw == 0) doWidth = false;
        else if (dh == 0) doWidth = true;
        else doWidth = std::abs(dw) * cur.height() >= std::abs(dh) * cur.width();
        EnergyMap e = energyMap(cur, weights, mask);
        CarveSeam seam = findCarveSeam(e, doWidth);
        if (!seam.valid) return Frame{};
        bool insert = doWidth ? dw > 0 : dh > 0;
        if (!mask.empty()) mask = carveMask(mask, cur.width(), cur.height(), seam, insert);
        cur = insert ? insertSeam(cur, seam) : removeSeam(cur, seam);
        if (!cur.valid()) return Frame{};
    }
    return cur;
}

Frame renderEnergyMap(const EnergyMap& energy) {
    if (!energy.valid()) return Frame{};
    Frame out(energy.w, energy.h);
    double mx = energy.max();
    // Photon-ish ramp: black -> indigo -> cyan -> white.
    const double stops[4][3] = {{0, 0, 0}, {99, 102, 241}, {34, 211, 238}, {255, 255, 255}};
    for (int y = 0; y < energy.h; ++y)
        for (int x = 0; x < energy.w; ++x) {
            double t = mx > 0 ? std::clamp(energy.at(x, y) / mx, 0.0, 1.0) : 0.0;
            double seg = t * 3.0;
            int i = std::min(2, int(seg));
            double a = seg - i;
            out.set(x, y, {byte(stops[i][0] + a * (stops[i + 1][0] - stops[i][0])),
                           byte(stops[i][1] + a * (stops[i + 1][1] - stops[i][1])),
                           byte(stops[i][2] + a * (stops[i + 1][2] - stops[i][2])),
                           255});
        }
    return out;
}

Frame renderSeamOverlay(const Frame& f, const CarveSeam& seam, Pixel color) {
    if (!f.valid() || !seam.valid) return Frame{};
    Frame out = f;
    for (auto& p : out.pixels()) {
        p.r = byte(p.r * 0.55); p.g = byte(p.g * 0.55); p.b = byte(p.b * 0.55);
    }
    if (seam.vertical) {
        if (int(seam.pos.size()) != f.height()) return Frame{};
        for (int y = 0; y < f.height(); ++y)
            out.set(std::clamp(seam.pos[y], 0, f.width() - 1), y, color);
    } else {
        if (int(seam.pos.size()) != f.width()) return Frame{};
        for (int x = 0; x < f.width(); ++x)
            out.set(x, std::clamp(seam.pos[x], 0, f.height() - 1), color);
    }
    return out;
}

RetargetPlan planRetarget(const Frame& f, int targetW, int targetH,
                          const EnergyWeights& weights) {
    RetargetPlan plan;
    if (!f.valid() || targetW < 1 || targetH < 1 ||
        targetW > f.width() * 4 || targetH > f.height() * 4) {
        plan.reason = "target outside 1..4x source size";
        return plan;
    }
    plan.feasible = true;
    plan.removeVertical = std::max(0, f.width() - targetW);
    plan.removeHorizontal = std::max(0, f.height() - targetH);
    plan.insertVertical = std::max(0, targetW - f.width());
    plan.insertHorizontal = std::max(0, targetH - f.height());
    // Simulate shrinking on the frame itself (energy-only would drift);
    // frames here are operator previews, so exactness beats speed.
    Frame cur = f;
    double seamEnergySum = 0;
    std::uint64_t seamPixels = 0;
    double meanE = energyMap(f, weights).mean();
    int guard = plan.removeVertical + plan.removeHorizontal;
    while (guard-- > 0 && cur.valid() &&
           (cur.width() > targetW || cur.height() > targetH)) {
        bool doWidth = cur.width() > targetW &&
                       (cur.height() <= targetH ||
                        (cur.width() - targetW) >= (cur.height() - targetH));
        CarveSeam seam = findCarveSeam(energyMap(cur, weights), doWidth);
        if (!seam.valid) break;
        seamEnergySum += seam.cost;
        seamPixels += seam.pos.size();
        cur = removeSeam(cur, seam);
    }
    if (seamPixels == 0 && (plan.insertVertical || plan.insertHorizontal)) {
        CarveSeam seam = findCarveSeam(energyMap(f, weights), plan.insertVertical > 0);
        if (seam.valid && !seam.pos.empty()) {
            seamEnergySum = seam.cost;
            seamPixels = seam.pos.size();
        }
    }
    double meanSeam = seamPixels ? seamEnergySum / double(seamPixels) : 0.0;
    plan.estimatedDistortion01 =
        meanE > 1e-9 ? std::clamp(meanSeam / (meanE * 4.0), 0.0, 1.0) : 0.0;
    char buf[192];
    std::snprintf(buf, sizeof buf,
                  "%dx%d -> %dx%d: remove %dv/%dh, insert %dv/%dh, "
                  "meanSeamEnergy=%.3f meanEnergy=%.3f",
                  f.width(), f.height(), targetW, targetH, plan.removeVertical,
                  plan.removeHorizontal, plan.insertVertical,
                  plan.insertHorizontal, meanSeam, meanE);
    plan.reason = buf;
    return plan;
}

} // namespace lumen::media11
