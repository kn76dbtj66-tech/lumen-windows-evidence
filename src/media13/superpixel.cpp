// LUMEN media13 — segmentation depth. See include/lumen/media13/superpixel.hpp.
#include "lumen/media13/superpixel.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>
#include <queue>
#include <set>
#include <utility>

namespace lumen::media13 {
namespace {
constexpr double kPi = 3.14159265358979323846;

std::vector<double> lumaPlane(const ledvideo::Frame& f) {
    std::vector<double> v;
    if (!f.valid()) return v;
    v.reserve(f.pixelCount());
    for (auto p : f.pixels())
        v.push_back(0.2126 * p.r + 0.7152 * p.g + 0.0722 * p.b);
    return v;
}
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
std::array<std::uint64_t, 256> lumaHist(const ledvideo::Frame& f) {
    std::array<std::uint64_t, 256> hist{};
    hist.fill(0);
    for (double v : lumaPlane(f))
        hist[std::clamp(int(std::lround(v)), 0, 255)]++;
    return hist;
}

// sRGB -> CIELAB (D65).
struct Lab { double l, a, b; };
Lab toLab(ledvideo::Pixel p) {
    auto lin = [](double c) {
        c /= 255;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    double r = lin(p.r), g = lin(p.g), b = lin(p.b);
    double x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047;
    double y = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    double z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883;
    auto f = [](double t) {
        return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116;
    };
    double fx = f(x), fy = f(y), fz = f(z);
    return {116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)};
}

std::vector<double> gaussianBlurPlane(const std::vector<double>& in, int w,
                                      int h, double sigma) {
    if (sigma <= 0.01) return in;
    int radius = std::max(1, int(std::ceil(3 * sigma)));
    std::vector<double> kernel(2 * radius + 1);
    double sum = 0;
    for (int i = -radius; i <= radius; ++i) {
        kernel[i + radius] = std::exp(-(i * i) / (2 * sigma * sigma));
        sum += kernel[i + radius];
    }
    for (auto& k : kernel) k /= sum;
    auto at = [&](const std::vector<double>& v, int x, int y) {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return v[std::size_t(y) * w + x];
    };
    std::vector<double> tmp(in.size()), out(in.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double s = 0;
            for (int i = -radius; i <= radius; ++i)
                s += kernel[i + radius] * at(in, x + i, y);
            tmp[std::size_t(y) * w + x] = s;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double s = 0;
            for (int i = -radius; i <= radius; ++i)
                s += kernel[i + radius] * at(tmp, x, y + i);
            out[std::size_t(y) * w + x] = s;
        }
    return out;
}

struct Dsu {
    std::vector<int> parent;
    explicit Dsu(int n) : parent(n) { std::iota(parent.begin(), parent.end(), 0); }
    int find(int x) { return parent[x] == x ? x : parent[x] = find(parent[x]); }
    void unite(int a, int b) {
        a = find(a); b = find(b);
        if (a != b) parent[std::max(a, b)] = std::min(a, b);
    }
};

LabelMap relabelFromRoots(const LabelMap& in, const std::vector<int>& rootOf) {
    LabelMap out;
    out.width = in.width; out.height = in.height;
    out.labels.resize(in.labels.size());
    std::map<int, int> remap;
    for (std::size_t i = 0; i < in.labels.size(); ++i) {
        int root = rootOf[in.labels[i]];
        auto [it, inserted] = remap.emplace(root, int(remap.size()));
        (void)inserted;
        out.labels[i] = it->second;
    }
    out.count = int(remap.size());
    return out;
}
} // namespace

int otsuThreshold(const ledvideo::Frame& f) {
    if (!f.valid()) return 0;
    auto hist = lumaHist(f);
    double total = double(f.pixelCount());
    double sumAll = 0;
    for (int i = 0; i < 256; ++i) sumAll += i * double(hist[i]);
    double sumB = 0, wB = 0, best = -1;
    int bestT = 0;
    for (int t = 0; t < 256; ++t) {
        wB += double(hist[t]);
        if (wB == 0) continue;
        double wF = total - wB;
        if (wF == 0) break;
        sumB += t * double(hist[t]);
        double mB = sumB / wB, mF = (sumAll - sumB) / wF;
        double between = wB * wF * (mB - mF) * (mB - mF);
        if (between > best) { best = between; bestT = t; }
    }
    return bestT;
}

std::vector<int> otsuMultiThreshold(const ledvideo::Frame& f, int classes) {
    if (!f.valid() || classes < 2 || classes > 4) return {};
    auto hist = lumaHist(f);
    // Prefix count / weighted sum; cost(a,b) = sum^2/count over [a,b).
    double cnt[257] = {}, sum[257] = {};
    for (int i = 0; i < 256; ++i) {
        cnt[i + 1] = cnt[i] + double(hist[i]);
        sum[i + 1] = sum[i] + i * double(hist[i]);
    }
    auto cost = [&](int a, int b) {
        double c = cnt[b] - cnt[a];
        if (c <= 0) return 0.0;
        double s = sum[b] - sum[a];
        return s * s / c;
    };
    const double kNeg = -1e300;
    // dp[k][i] = best score splitting levels [0,i) into k classes.
    std::vector<std::vector<double>> dp(classes + 1, std::vector<double>(257, kNeg));
    std::vector<std::vector<int>> cut(classes + 1, std::vector<int>(257, -1));
    for (int i = 1; i <= 256; ++i) dp[1][i] = cost(0, i);
    for (int k = 2; k <= classes; ++k)
        for (int i = k; i <= 256; ++i)
            for (int j = k - 1; j < i; ++j) {
                if (dp[k - 1][j] == kNeg) continue;
                double v = dp[k - 1][j] + cost(j, i);
                if (v > dp[k][i]) { dp[k][i] = v; cut[k][i] = j; }
            }
    std::vector<int> thresholds;
    int i = 256;
    for (int k = classes; k >= 2; --k) {
        int j = cut[k][i];
        if (j < 0) return {};
        thresholds.push_back(j - 1); // last level of the lower class
        i = j;
    }
    std::reverse(thresholds.begin(), thresholds.end());
    return thresholds;
}

ledvideo::Frame thresholdFrame(const ledvideo::Frame& f, int threshold, bool invert) {
    if (!f.valid()) return {};
    ledvideo::Frame out(f.width(), f.height(), {0, 0, 0, 255});
    auto plane = lumaPlane(f);
    for (std::size_t i = 0; i < plane.size(); ++i) {
        bool on = plane[i] > threshold;
        if (invert) on = !on;
        if (on) out.pixels()[i] = {255, 255, 255, 255};
    }
    return out;
}

std::string toString(AdaptiveMethod m) {
    return m == AdaptiveMethod::Mean ? "mean" : "gaussian";
}
std::optional<AdaptiveMethod> adaptiveMethodFromString(const std::string& s) {
    if (s == "mean") return AdaptiveMethod::Mean;
    if (s == "gaussian") return AdaptiveMethod::Gaussian;
    return std::nullopt;
}

ledvideo::Frame adaptiveThreshold(const ledvideo::Frame& f, int radius,
                                  double offset, AdaptiveMethod method) {
    if (!f.valid()) return {};
    radius = std::clamp(radius, 1, 128);
    int w = f.width(), h = f.height();
    auto plane = lumaPlane(f);
    std::vector<double> local(plane.size());
    if (method == AdaptiveMethod::Gaussian) {
        local = gaussianBlurPlane(plane, w, h, std::max(0.5, radius / 2.0));
    } else {
        // Integral image with a zero border.
        std::vector<double> integral(std::size_t(w + 1) * (h + 1), 0);
        auto I = [&](int x, int y) -> double& {
            return integral[std::size_t(y) * (w + 1) + x];
        };
        for (int y = 0; y < h; ++y) {
            double rowSum = 0;
            for (int x = 0; x < w; ++x) {
                rowSum += plane[std::size_t(y) * w + x];
                I(x + 1, y + 1) = I(x + 1, y) + rowSum;
            }
        }
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                int x0 = std::max(0, x - radius), x1 = std::min(w, x + radius + 1);
                int y0 = std::max(0, y - radius), y1 = std::min(h, y + radius + 1);
                double s = I(x1, y1) - I(x0, y1) - I(x1, y0) + I(x0, y0);
                local[std::size_t(y) * w + x] = s / double((x1 - x0) * (y1 - y0));
            }
    }
    ledvideo::Frame out(w, h, {0, 0, 0, 255});
    for (std::size_t i = 0; i < plane.size(); ++i)
        if (plane[i] > local[i] - offset) out.pixels()[i] = {255, 255, 255, 255};
    return out;
}

ledvideo::Frame quantizeByThresholds(const ledvideo::Frame& f,
                                     const std::vector<int>& thresholds) {
    if (!f.valid()) return {};
    ledvideo::Frame out(f.width(), f.height());
    auto plane = lumaPlane(f);
    int levels = int(thresholds.size()) + 1;
    for (std::size_t i = 0; i < plane.size(); ++i) {
        int cls = 0;
        for (int t : thresholds) cls += plane[i] > t;
        auto g = clampByte(levels > 1 ? 255.0 * cls / (levels - 1) : 0);
        out.pixels()[i] = {g, g, g, 255};
    }
    return out;
}

// ---- label maps -------------------------------------------------------------------
int LabelMap::at(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= width || y >= height) return -1;
    return labels[std::size_t(y) * width + x];
}
std::vector<int> LabelMap::areas() const {
    std::vector<int> a(std::max(0, count), 0);
    for (int l : labels)
        if (l >= 0 && l < count) a[l]++;
    return a;
}

std::string SuperpixelOptions::serialize() const {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "slic count=%d compact=%.3f iter=%d conn=%d",
                  count, compactness, iterations, enforceConnectivity ? 1 : 0);
    return buf;
}
std::optional<SuperpixelOptions> SuperpixelOptions::parse(const std::string& text) {
    SuperpixelOptions o;
    int conn = 1;
    if (std::sscanf(text.c_str(), "slic count=%d compact=%lf iter=%d conn=%d",
                    &o.count, &o.compactness, &o.iterations, &conn) != 4)
        return std::nullopt;
    o.enforceConnectivity = conn != 0;
    return o;
}

LabelMap slicSuperpixels(const ledvideo::Frame& f, const SuperpixelOptions& optIn) {
    LabelMap out;
    if (!f.valid()) return out;
    int w = f.width(), h = f.height();
    int n = w * h;
    int k = std::clamp(optIn.count, 1, n);
    double m = std::clamp(optIn.compactness, 0.1, 100.0);
    int iterations = std::clamp(optIn.iterations, 1, 50);
    std::vector<Lab> lab(n);
    for (int i = 0; i < n; ++i) lab[i] = toLab(f.pixels()[i]);
    double step = std::sqrt(double(n) / k);
    int gridX = std::max(1, int(std::lround(w / step)));
    int gridY = std::max(1, int(std::lround(h / step)));
    struct Center { double l, a, b, x, y; };
    std::vector<Center> centers;
    auto gradientAt = [&](int x, int y) {
        x = std::clamp(x, 1, w - 2);
        y = std::clamp(y, 1, h - 2);
        if (w < 3 || h < 3) return 0.0;
        Lab dx1 = lab[std::size_t(y) * w + x + 1], dx0 = lab[std::size_t(y) * w + x - 1];
        Lab dy1 = lab[std::size_t(y + 1) * w + x], dy0 = lab[std::size_t(y - 1) * w + x];
        auto d2 = [](Lab p, Lab q) {
            return (p.l - q.l) * (p.l - q.l) + (p.a - q.a) * (p.a - q.a) +
                   (p.b - q.b) * (p.b - q.b);
        };
        return d2(dx1, dx0) + d2(dy1, dy0);
    };
    for (int gy = 0; gy < gridY; ++gy)
        for (int gx = 0; gx < gridX; ++gx) {
            int cx = std::clamp(int((gx + 0.5) * w / gridX), 0, w - 1);
            int cy = std::clamp(int((gy + 0.5) * h / gridY), 0, h - 1);
            double bestG = 1e300;
            int bx = cx, by = cy;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    int x = std::clamp(cx + dx, 0, w - 1);
                    int y = std::clamp(cy + dy, 0, h - 1);
                    double gv = gradientAt(x, y);
                    if (gv < bestG) { bestG = gv; bx = x; by = y; }
                }
            Lab c = lab[std::size_t(by) * w + bx];
            centers.push_back({c.l, c.a, c.b, double(bx), double(by)});
        }
    int kc = int(centers.size());
    std::vector<int> labels(n, -1);
    std::vector<double> dist(n);
    double spatialWeight = (m / step) * (m / step);
    for (int iter = 0; iter < iterations; ++iter) {
        std::fill(dist.begin(), dist.end(), 1e300);
        int search = int(std::ceil(step));
        for (int ci = 0; ci < kc; ++ci) {
            auto& c = centers[ci];
            int x0 = std::max(0, int(c.x) - search), x1 = std::min(w - 1, int(c.x) + search);
            int y0 = std::max(0, int(c.y) - search), y1 = std::min(h - 1, int(c.y) + search);
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    std::size_t idx = std::size_t(y) * w + x;
                    Lab p = lab[idx];
                    double dc = (p.l - c.l) * (p.l - c.l) +
                                (p.a - c.a) * (p.a - c.a) +
                                (p.b - c.b) * (p.b - c.b);
                    double ds = (x - c.x) * (x - c.x) + (y - c.y) * (y - c.y);
                    double d = dc + ds * spatialWeight;
                    if (d < dist[idx]) { dist[idx] = d; labels[idx] = ci; }
                }
        }
        // Any pixel outside every search window joins its nearest centre.
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                std::size_t idx = std::size_t(y) * w + x;
                if (labels[idx] >= 0) continue;
                double best = 1e300;
                for (int ci = 0; ci < kc; ++ci) {
                    double ds = (x - centers[ci].x) * (x - centers[ci].x) +
                                (y - centers[ci].y) * (y - centers[ci].y);
                    if (ds < best) { best = ds; labels[idx] = ci; }
                }
            }
        std::vector<Center> sums(kc, {0, 0, 0, 0, 0});
        std::vector<int> counts(kc, 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                std::size_t idx = std::size_t(y) * w + x;
                int ci = labels[idx];
                sums[ci].l += lab[idx].l; sums[ci].a += lab[idx].a;
                sums[ci].b += lab[idx].b; sums[ci].x += x; sums[ci].y += y;
                counts[ci]++;
            }
        for (int ci = 0; ci < kc; ++ci)
            if (counts[ci] > 0) {
                centers[ci] = {sums[ci].l / counts[ci], sums[ci].a / counts[ci],
                               sums[ci].b / counts[ci], sums[ci].x / counts[ci],
                               sums[ci].y / counts[ci]};
            }
    }
    out.width = w; out.height = h; out.labels = labels; out.count = kc;
    // Drop empty labels.
    {
        std::vector<int> roots(kc);
        std::iota(roots.begin(), roots.end(), 0);
        auto areas = out.areas();
        std::map<int, int> remap;
        for (int i = 0; i < kc; ++i)
            if (areas[i] > 0) remap[i] = int(remap.size());
        for (auto& l : out.labels) l = remap[l];
        out.count = int(remap.size());
    }
    if (optIn.enforceConnectivity) {
        int minArea = std::max(1, n / std::max(1, k) / 4);
        out = enforceLabelConnectivity(out, minArea);
    }
    return out;
}

LabelMap enforceLabelConnectivity(const LabelMap& in, int minArea) {
    if (!in.valid()) return {};
    int w = in.width, h = in.height;
    std::vector<int> comp(in.labels.size(), -1);
    std::vector<int> compLabel;
    std::vector<int> compArea;
    const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t idx = std::size_t(y) * w + x;
            if (comp[idx] >= 0) continue;
            int id = int(compLabel.size());
            int label = in.labels[idx];
            int area = 0;
            std::queue<std::pair<int, int>> q;
            q.emplace(x, y);
            comp[idx] = id;
            while (!q.empty()) {
                auto [cx, cy] = q.front(); q.pop();
                area++;
                for (int k = 0; k < 4; ++k) {
                    int nx = cx + dx[k], ny = cy + dy[k];
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    std::size_t ni = std::size_t(ny) * w + nx;
                    if (comp[ni] < 0 && in.labels[ni] == label) {
                        comp[ni] = id;
                        q.emplace(nx, ny);
                    }
                }
            }
            compLabel.push_back(label);
            compArea.push_back(area);
        }
    int nc = int(compLabel.size());
    Dsu dsu(nc);
    // Absorb small components into their largest neighbouring component.
    std::vector<std::map<int, int>> borders(nc);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t idx = std::size_t(y) * w + x;
            if (x + 1 < w && comp[idx + 1] != comp[idx]) {
                borders[comp[idx]][comp[idx + 1]]++;
                borders[comp[idx + 1]][comp[idx]]++;
            }
            if (y + 1 < h && comp[idx + w] != comp[idx]) {
                borders[comp[idx]][comp[idx + w]]++;
                borders[comp[idx + w]][comp[idx]]++;
            }
        }
    for (int c = 0; c < nc; ++c) {
        if (compArea[c] >= std::max(1, minArea)) continue;
        int bestNeighbour = -1, bestBorder = -1;
        for (auto [nb, len] : borders[c])
            if (len > bestBorder) { bestBorder = len; bestNeighbour = nb; }
        if (bestNeighbour >= 0) dsu.unite(c, bestNeighbour);
    }
    LabelMap out;
    out.width = w; out.height = h;
    out.labels.resize(comp.size());
    std::map<int, int> remap;
    for (std::size_t i = 0; i < comp.size(); ++i) {
        int root = dsu.find(comp[i]);
        auto [it, inserted] = remap.emplace(root, int(remap.size()));
        (void)inserted;
        out.labels[i] = it->second;
    }
    out.count = int(remap.size());
    return out;
}

// ---- regions ----------------------------------------------------------------------------
std::vector<RegionStats> regionStats(const ledvideo::Frame& f,
                                     const LabelMap& labels) {
    std::vector<RegionStats> out;
    if (!f.valid() || !labels.valid() || f.width() != labels.width ||
        f.height() != labels.height)
        return out;
    int w = f.width(), h = f.height();
    out.assign(std::max(0, labels.count), {});
    std::vector<double> sumX(labels.count, 0), sumY(labels.count, 0);
    for (int i = 0; i < labels.count; ++i) {
        out[i].label = i;
        out[i].bbox = {w, h, 0, 0};
    }
    auto plane = lumaPlane(f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t idx = std::size_t(y) * w + x;
            int l = labels.labels[idx];
            if (l < 0 || l >= labels.count) continue;
            auto& s = out[l];
            auto p = f.pixels()[idx];
            s.area++;
            s.meanR += p.r; s.meanG += p.g; s.meanB += p.b;
            s.meanLuma += plane[idx];
            sumX[l] += x; sumY[l] += y;
            s.bbox.x = std::min(s.bbox.x, x);
            s.bbox.y = std::min(s.bbox.y, y);
            s.bbox.w = std::max(s.bbox.w, x);
            s.bbox.h = std::max(s.bbox.h, y);
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1)
                s.touchesBorder = true;
            const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k) {
                int nx = x + dx[k], ny = y + dy[k];
                if (nx < 0 || ny < 0 || nx >= w || ny >= h ||
                    labels.labels[std::size_t(ny) * w + nx] != l)
                    s.perimeter++;
            }
        }
    for (int i = 0; i < labels.count; ++i) {
        auto& s = out[i];
        if (s.area == 0) { s.bbox = {}; continue; }
        s.meanR /= s.area; s.meanG /= s.area; s.meanB /= s.area;
        s.meanLuma /= s.area;
        s.centroid = {sumX[i] / s.area, sumY[i] / s.area};
        s.bbox.w = s.bbox.w - s.bbox.x + 1;
        s.bbox.h = s.bbox.h - s.bbox.y + 1;
    }
    return out;
}

std::vector<RegionEdge> regionAdjacency(const ledvideo::Frame& f,
                                        const LabelMap& labels) {
    std::vector<RegionEdge> out;
    if (!f.valid() || !labels.valid() || f.width() != labels.width ||
        f.height() != labels.height)
        return out;
    int w = labels.width, h = labels.height;
    std::map<std::pair<int, int>, int> borders;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int l = labels.labels[std::size_t(y) * w + x];
            if (x + 1 < w) {
                int r = labels.labels[std::size_t(y) * w + x + 1];
                if (r != l) borders[{std::min(l, r), std::max(l, r)}]++;
            }
            if (y + 1 < h) {
                int d = labels.labels[std::size_t(y + 1) * w + x];
                if (d != l) borders[{std::min(l, d), std::max(l, d)}]++;
            }
        }
    auto stats = regionStats(f, labels);
    for (auto& [pair, len] : borders) {
        auto& a = stats[pair.first];
        auto& b = stats[pair.second];
        double dist = std::sqrt((a.meanR - b.meanR) * (a.meanR - b.meanR) +
                                (a.meanG - b.meanG) * (a.meanG - b.meanG) +
                                (a.meanB - b.meanB) * (a.meanB - b.meanB));
        out.push_back({pair.first, pair.second, len, dist});
    }
    std::sort(out.begin(), out.end(), [](const RegionEdge& a, const RegionEdge& b) {
        return a.colorDistance < b.colorDistance;
    });
    return out;
}

LabelMap mergeRegions(const ledvideo::Frame& f, const LabelMap& labels,
                      double maxColorDistance) {
    if (!f.valid() || !labels.valid() || labels.count == 0) return {};
    auto stats = regionStats(f, labels);
    int n = labels.count;
    std::vector<double> sumR(n), sumG(n), sumB(n), area(n);
    for (int i = 0; i < n; ++i) {
        area[i] = stats[i].area;
        sumR[i] = stats[i].meanR * area[i];
        sumG[i] = stats[i].meanG * area[i];
        sumB[i] = stats[i].meanB * area[i];
    }
    auto edges = regionAdjacency(f, labels);
    Dsu dsu(n);
    // Repeated passes: after a union the merged mean may newly qualify.
    bool changed = true;
    while (changed) {
        changed = false;
        for (auto& e : edges) {
            int ra = dsu.find(e.a), rb = dsu.find(e.b);
            if (ra == rb || area[ra] <= 0 || area[rb] <= 0) continue;
            double dr = sumR[ra] / area[ra] - sumR[rb] / area[rb];
            double dg = sumG[ra] / area[ra] - sumG[rb] / area[rb];
            double db = sumB[ra] / area[ra] - sumB[rb] / area[rb];
            if (std::sqrt(dr * dr + dg * dg + db * db) <= maxColorDistance) {
                dsu.unite(ra, rb);
                int root = dsu.find(ra);
                int other = root == ra ? rb : ra;
                sumR[root] += sumR[other];
                sumG[root] += sumG[other];
                sumB[root] += sumB[other];
                area[root] += area[other];
                changed = true;
            }
        }
    }
    std::vector<int> roots(n);
    for (int i = 0; i < n; ++i) roots[i] = dsu.find(i);
    return relabelFromRoots(labels, roots);
}

ledvideo::Frame renderMeanColor(const ledvideo::Frame& f, const LabelMap& labels) {
    if (!f.valid() || !labels.valid() || f.width() != labels.width ||
        f.height() != labels.height)
        return {};
    auto stats = regionStats(f, labels);
    ledvideo::Frame out(f.width(), f.height());
    for (std::size_t i = 0; i < labels.labels.size(); ++i) {
        int l = labels.labels[i];
        if (l < 0 || l >= labels.count) continue;
        out.pixels()[i] = {clampByte(stats[l].meanR), clampByte(stats[l].meanG),
                           clampByte(stats[l].meanB), 255};
    }
    return out;
}

ledvideo::Frame renderBoundaries(const ledvideo::Frame& base,
                                 const LabelMap& labels, ledvideo::Pixel color) {
    if (!base.valid() || !labels.valid() || base.width() != labels.width ||
        base.height() != labels.height)
        return {};
    ledvideo::Frame out = base;
    int w = labels.width, h = labels.height;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int l = labels.labels[std::size_t(y) * w + x];
            bool boundary =
                (x + 1 < w && labels.labels[std::size_t(y) * w + x + 1] != l) ||
                (y + 1 < h && labels.labels[std::size_t(y + 1) * w + x] != l);
            if (boundary) out.set(x, y, color);
        }
    return out;
}

ledvideo::Frame renderLabels(const LabelMap& labels) {
    if (!labels.valid()) return {};
    ledvideo::Frame out(labels.width, labels.height);
    for (std::size_t i = 0; i < labels.labels.size(); ++i) {
        int l = labels.labels[i];
        double hue = std::fmod(l * 137.508, 360) / 60; // golden angle
        double c = 0.85, x = c * (1 - std::abs(std::fmod(hue, 2) - 1));
        double r = 0, g = 0, b = 0;
        int sector = int(hue) % 6;
        if (sector == 0) { r = c; g = x; }
        else if (sector == 1) { r = x; g = c; }
        else if (sector == 2) { g = c; b = x; }
        else if (sector == 3) { g = x; b = c; }
        else if (sector == 4) { r = x; b = c; }
        else { r = c; b = x; }
        out.pixels()[i] = {clampByte((r + 0.15) * 255), clampByte((g + 0.15) * 255),
                           clampByte((b + 0.15) * 255), 255};
    }
    return out;
}

// ---- flood fill & scoring ------------------------------------------------------------------
ledvideo::Frame floodFillMask(const ledvideo::Frame& f, int seedX, int seedY,
                              double tolerance, Connectivity conn) {
    if (!f.valid() || seedX < 0 || seedY < 0 || seedX >= f.width() ||
        seedY >= f.height())
        return {};
    int w = f.width(), h = f.height();
    auto seed = *f.at(seedX, seedY);
    auto within = [&](ledvideo::Pixel p) {
        double dr = p.r - seed.r, dg = p.g - seed.g, db = p.b - seed.b;
        return std::sqrt(dr * dr + dg * dg + db * db) <= tolerance;
    };
    ledvideo::Frame out(w, h, {0, 0, 0, 255});
    std::vector<char> seen(std::size_t(w) * h, 0);
    std::queue<std::pair<int, int>> q;
    q.emplace(seedX, seedY);
    seen[std::size_t(seedY) * w + seedX] = 1;
    const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
    const int dx8[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    const int dy8[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    int ndir = conn == Connectivity::Eight ? 8 : 4;
    while (!q.empty()) {
        auto [x, y] = q.front(); q.pop();
        out.set(x, y, {255, 255, 255, 255});
        for (int k = 0; k < ndir; ++k) {
            int nx = x + (ndir == 8 ? dx8[k] : dx4[k]);
            int ny = y + (ndir == 8 ? dy8[k] : dy4[k]);
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            std::size_t idx = std::size_t(ny) * w + nx;
            if (!seen[idx] && within(f.pixels()[idx])) {
                seen[idx] = 1;
                q.emplace(nx, ny);
            }
        }
    }
    return out;
}

ledvideo::Frame floodFillReplace(const ledvideo::Frame& f, int seedX, int seedY,
                                 ledvideo::Pixel color, double tolerance,
                                 Connectivity conn) {
    auto mask = floodFillMask(f, seedX, seedY, tolerance, conn);
    if (!mask.valid()) return {};
    ledvideo::Frame out = f;
    for (std::size_t i = 0; i < mask.pixels().size(); ++i)
        if (mask.pixels()[i].r > 127) out.pixels()[i] = color;
    return out;
}

MaskScore scoreMask(const ledvideo::Frame& predicted, const ledvideo::Frame& truth) {
    MaskScore s;
    if (!predicted.valid() || !truth.valid() ||
        predicted.width() != truth.width() || predicted.height() != truth.height())
        return s;
    auto pp = lumaPlane(predicted), tp = lumaPlane(truth);
    for (std::size_t i = 0; i < pp.size(); ++i) {
        bool p = pp[i] > 127, t = tp[i] > 127;
        if (p && t) s.truePos++;
        else if (p) s.falsePos++;
        else if (t) s.falseNeg++;
        else s.trueNeg++;
    }
    auto ratio = [](double a, double b) { return b > 0 ? a / b : 1.0; };
    s.iou = ratio(s.truePos, s.truePos + s.falsePos + s.falseNeg);
    s.dice = ratio(2.0 * s.truePos, 2.0 * s.truePos + s.falsePos + s.falseNeg);
    s.precision = ratio(s.truePos, s.truePos + s.falsePos);
    s.recall = ratio(s.truePos, s.truePos + s.falseNeg);
    s.valid = true;
    return s;
}

// ---- plan --------------------------------------------------------------------------------------
std::string SuperpixelPlan::serialize() const {
    char buf[192];
    std::snprintf(buf, sizeof(buf),
                  "superplan count=%d compact=%.3f area=%.2f var=%.3f conf=%.3f",
                  suggestedCount, suggestedCompactness, meanRegionAreaPx,
                  colorVariance, confidence01);
    return buf;
}
std::optional<SuperpixelPlan> SuperpixelPlan::parse(const std::string& text) {
    SuperpixelPlan p;
    if (std::sscanf(text.c_str(),
                    "superplan count=%d compact=%lf area=%lf var=%lf conf=%lf",
                    &p.suggestedCount, &p.suggestedCompactness,
                    &p.meanRegionAreaPx, &p.colorVariance, &p.confidence01) != 5)
        return std::nullopt;
    return p;
}

SuperpixelPlan suggestSuperpixelPlan(const ledvideo::Frame& f,
                                     double targetRegionPx) {
    SuperpixelPlan plan;
    if (!f.valid()) { plan.reason = "invalid frame"; return plan; }
    targetRegionPx = std::clamp(targetRegionPx, 16.0, 1e6);
    double n = double(f.pixelCount());
    int count = std::clamp(int(std::lround(n / targetRegionPx)), 1,
                           int(f.pixelCount()));
    // Detail estimate: mean gradient magnitude raises compactness advice
    // down (adhere to boundaries) and count up for busy frames.
    auto g = computeGradient(f, GradientOperator::Sobel, 0);
    double meanMag = 0;
    for (double v : g.magnitude) meanMag += v;
    meanMag /= std::max<std::size_t>(1, g.magnitude.size());
    if (meanMag > 12) count = std::min(int(f.pixelCount()), count * 2);
    plan.suggestedCount = count;
    plan.suggestedCompactness = meanMag > 12 ? 6 : (meanMag > 4 ? 10 : 20);
    plan.meanRegionAreaPx = n / count;
    // Measure within-region variance at the suggestion (bounded work).
    if (f.pixelCount() <= 512 * 512) {
        auto labels = slicSuperpixels(
            f, {count, plan.suggestedCompactness, 6, true});
        auto mean = renderMeanColor(f, labels);
        double var = 0;
        for (std::size_t i = 0; i < f.pixels().size(); ++i) {
            double dr = f.pixels()[i].r - mean.pixels()[i].r;
            double dg = f.pixels()[i].g - mean.pixels()[i].g;
            double db = f.pixels()[i].b - mean.pixels()[i].b;
            var += (dr * dr + dg * dg + db * db) / 3;
        }
        plan.colorVariance = var / std::max<std::size_t>(1, f.pixels().size());
    }
    plan.confidence01 = std::clamp(0.5 + std::min(0.5, meanMag / 40), 0.0, 1.0);
    (void)kPi;
    plan.reason = "count from target region size, compactness from gradient energy";
    return plan;
}

} // namespace lumen::media13
