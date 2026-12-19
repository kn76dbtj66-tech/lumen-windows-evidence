// LUMEN media13 — edges & shape. See include/lumen/media13/edges.hpp.
#include "lumen/media13/edges.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <queue>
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

std::vector<double> gaussianBlur(const std::vector<double>& in, int w, int h,
                                 double sigma) {
    if (sigma <= 0.01 || in.empty()) return in;
    int radius = std::max(1, int(std::ceil(3 * sigma)));
    std::vector<double> kernel(2 * radius + 1);
    double sum = 0;
    for (int i = -radius; i <= radius; ++i) {
        kernel[i + radius] = std::exp(-(i * i) / (2 * sigma * sigma));
        sum += kernel[i + radius];
    }
    for (auto& k : kernel) k /= sum;
    std::vector<double> tmp(in.size()), out(in.size());
    auto at = [&](const std::vector<double>& v, int x, int y) {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return v[std::size_t(y) * w + x];
    };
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

std::uint8_t clampByte(double v) {
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}

ledvideo::Frame grayFrame(int w, int h, const std::vector<double>& v, double scale) {
    ledvideo::Frame out(w, h);
    for (std::size_t i = 0; i < v.size() && i < out.pixels().size(); ++i) {
        auto g = clampByte(v[i] * scale);
        out.pixels()[i] = {g, g, g, 255};
    }
    return out;
}

void drawLine(ledvideo::Frame& f, PointD a, PointD b, ledvideo::Pixel color) {
    int steps = int(std::max(std::abs(b.x - a.x), std::abs(b.y - a.y))) + 1;
    for (int i = 0; i <= steps; ++i) {
        double t = steps ? double(i) / steps : 0;
        f.set(int(std::lround(a.x + (b.x - a.x) * t)),
              int(std::lround(a.y + (b.y - a.y) * t)), color);
    }
}

double cross(PointD o, PointD a, PointD b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}
double dist(PointD a, PointD b) { return std::hypot(a.x - b.x, a.y - b.y); }

void douglasPeucker(const std::vector<PointD>& pts, int lo, int hi, double eps,
                    std::vector<char>& keep) {
    if (hi <= lo + 1) return;
    PointD a = pts[lo], b = pts[hi];
    double len = dist(a, b);
    double best = -1;
    int bestIdx = -1;
    for (int i = lo + 1; i < hi; ++i) {
        double d = len < 1e-12 ? dist(pts[i], a)
                               : std::abs(cross(a, b, pts[i])) / len;
        if (d > best) { best = d; bestIdx = i; }
    }
    if (bestIdx >= 0 && best > eps) {
        keep[bestIdx] = 1;
        douglasPeucker(pts, lo, bestIdx, eps, keep);
        douglasPeucker(pts, bestIdx, hi, eps, keep);
    }
}
} // namespace

std::string toString(GradientOperator op) {
    switch (op) {
        case GradientOperator::Sobel: return "sobel";
        case GradientOperator::Scharr: return "scharr";
        case GradientOperator::Prewitt: return "prewitt";
        case GradientOperator::Roberts: return "roberts";
    }
    return "sobel";
}
std::optional<GradientOperator> gradientOperatorFromString(const std::string& s) {
    if (s == "sobel") return GradientOperator::Sobel;
    if (s == "scharr") return GradientOperator::Scharr;
    if (s == "prewitt") return GradientOperator::Prewitt;
    if (s == "roberts") return GradientOperator::Roberts;
    return std::nullopt;
}

double GradientField::magnitudeAt(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= width || y >= height) return 0;
    return magnitude[std::size_t(y) * width + x];
}
double GradientField::maxMagnitude() const {
    if (!valid()) return 0;
    return *std::max_element(magnitude.begin(), magnitude.end());
}
double GradientField::edgeDensity(double threshold) const {
    if (!valid() || magnitude.empty()) return 0;
    std::size_t n = 0;
    for (double m : magnitude) n += m >= threshold;
    return double(n) / double(magnitude.size());
}
double GradientField::magnitudePercentile(double p) const {
    if (!valid() || magnitude.empty()) return 0;
    std::vector<double> sorted = magnitude;
    std::sort(sorted.begin(), sorted.end());
    std::size_t idx = std::size_t(std::clamp(p, 0.0, 1.0) * (sorted.size() - 1));
    return sorted[idx];
}

GradientField computeGradient(const ledvideo::Frame& f, GradientOperator op,
                              double blurSigma) {
    GradientField g;
    if (!f.valid()) return g;
    int w = f.width(), h = f.height();
    auto plane = gaussianBlur(lumaPlane(f), w, h, std::clamp(blurSigma, 0.0, 4.0));
    g.width = w; g.height = h;
    std::size_t n = std::size_t(w) * h;
    g.gx.assign(n, 0); g.gy.assign(n, 0);
    g.magnitude.assign(n, 0); g.orientationDeg.assign(n, 0);
    auto at = [&](int x, int y) {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return plane[std::size_t(y) * w + x];
    };
    // 3x3 kernels, normalised so a unit ramp gives gx = 1 for Sobel/Prewitt;
    // Scharr keeps its stronger smoothing (ramp response 32/32 = 1 too).
    double kx[3][3], ky[3][3];
    double norm = 1;
    switch (op) {
        case GradientOperator::Sobel:
            norm = 8;
            kx[0][0] = -1; kx[0][1] = 0; kx[0][2] = 1;
            kx[1][0] = -2; kx[1][1] = 0; kx[1][2] = 2;
            kx[2][0] = -1; kx[2][1] = 0; kx[2][2] = 1;
            break;
        case GradientOperator::Scharr:
            norm = 32;
            kx[0][0] = -3; kx[0][1] = 0; kx[0][2] = 3;
            kx[1][0] = -10; kx[1][1] = 0; kx[1][2] = 10;
            kx[2][0] = -3; kx[2][1] = 0; kx[2][2] = 3;
            break;
        case GradientOperator::Prewitt:
            norm = 6;
            kx[0][0] = -1; kx[0][1] = 0; kx[0][2] = 1;
            kx[1][0] = -1; kx[1][1] = 0; kx[1][2] = 1;
            kx[2][0] = -1; kx[2][1] = 0; kx[2][2] = 1;
            break;
        case GradientOperator::Roberts:
            norm = 1;
            kx[0][0] = 0; kx[0][1] = 0; kx[0][2] = 0;
            kx[1][0] = 0; kx[1][1] = 0; kx[1][2] = 0;
            kx[2][0] = 0; kx[2][1] = 0; kx[2][2] = 0;
            break;
    }
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) ky[j][i] = kx[i][j];
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double sx = 0, sy = 0;
            if (op == GradientOperator::Roberts) {
                sx = at(x + 1, y + 1) - at(x, y);
                sy = at(x, y + 1) - at(x + 1, y);
                // Rotate the diagonal basis back to image axes.
                double rx = (sx - sy) / 2, ry = (sx + sy) / 2;
                sx = rx; sy = ry;
            } else {
                for (int j = -1; j <= 1; ++j)
                    for (int i = -1; i <= 1; ++i) {
                        double v = at(x + i, y + j);
                        sx += kx[j + 1][i + 1] * v;
                        sy += ky[j + 1][i + 1] * v;
                    }
                sx /= norm; sy /= norm;
            }
            std::size_t idx = std::size_t(y) * w + x;
            g.gx[idx] = sx; g.gy[idx] = sy;
            g.magnitude[idx] = std::hypot(sx, sy);
            g.orientationDeg[idx] = std::atan2(sy, sx) * 180 / kPi;
        }
    return g;
}

ledvideo::Frame magnitudeToFrame(const GradientField& g, double maxMag) {
    if (!g.valid()) return {};
    double m = maxMag > 0 ? maxMag : g.maxMagnitude();
    if (m <= 0) m = 1;
    return grayFrame(g.width, g.height, g.magnitude, 255 / m);
}

ledvideo::Frame orientationToFrame(const GradientField& g) {
    if (!g.valid()) return {};
    ledvideo::Frame out(g.width, g.height);
    double maxMag = std::max(1e-9, g.maxMagnitude());
    for (std::size_t i = 0; i < g.magnitude.size(); ++i) {
        double hue = std::fmod(g.orientationDeg[i] + 360, 360) / 60;
        double v = std::clamp(g.magnitude[i] / maxMag, 0.0, 1.0);
        double c = v, x = c * (1 - std::abs(std::fmod(hue, 2) - 1));
        double r = 0, gg = 0, b = 0;
        int sector = int(hue) % 6;
        if (sector == 0) { r = c; gg = x; }
        else if (sector == 1) { r = x; gg = c; }
        else if (sector == 2) { gg = c; b = x; }
        else if (sector == 3) { gg = x; b = c; }
        else if (sector == 4) { r = x; b = c; }
        else { r = c; b = x; }
        out.pixels()[i] = {clampByte(r * 255), clampByte(gg * 255),
                           clampByte(b * 255), 255};
    }
    return out;
}

std::vector<double> nonMaximumSuppression(const GradientField& g) {
    if (!g.valid()) return {};
    int w = g.width, h = g.height;
    std::vector<double> out(g.magnitude.size(), 0);
    auto mag = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h) return 0.0;
        return g.magnitude[std::size_t(y) * w + x];
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t idx = std::size_t(y) * w + x;
            double m = g.magnitude[idx];
            if (m <= 0) continue;
            double ang = std::fmod(g.orientationDeg[idx] + 180, 180);
            double n1, n2;
            if (ang < 22.5 || ang >= 157.5) { n1 = mag(x - 1, y); n2 = mag(x + 1, y); }
            else if (ang < 67.5) { n1 = mag(x - 1, y - 1); n2 = mag(x + 1, y + 1); }
            else if (ang < 112.5) { n1 = mag(x, y - 1); n2 = mag(x, y + 1); }
            else { n1 = mag(x + 1, y - 1); n2 = mag(x - 1, y + 1); }
            if (m >= n1 && m >= n2) out[idx] = m;
        }
    return out;
}

ledvideo::Frame hysteresisThreshold(const std::vector<double>& mag, int width,
                                    int height, double low, double high) {
    if (width <= 0 || height <= 0 ||
        mag.size() != std::size_t(width) * std::size_t(height))
        return {};
    if (high < low) std::swap(low, high);
    ledvideo::Frame out(width, height, {0, 0, 0, 255});
    std::vector<char> keep(mag.size(), 0);
    std::queue<std::pair<int, int>> q;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            std::size_t idx = std::size_t(y) * width + x;
            if (mag[idx] >= high) { keep[idx] = 1; q.emplace(x, y); }
        }
    while (!q.empty()) {
        auto [x, y] = q.front(); q.pop();
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                int nx = x + dx, ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                std::size_t idx = std::size_t(ny) * width + nx;
                if (!keep[idx] && mag[idx] >= low) {
                    keep[idx] = 1;
                    q.emplace(nx, ny);
                }
            }
    }
    for (std::size_t i = 0; i < keep.size(); ++i)
        if (keep[i]) out.pixels()[i] = {255, 255, 255, 255};
    return out;
}

ledvideo::Frame canny(const ledvideo::Frame& f, double low, double high,
                      double blurSigma, GradientOperator op) {
    if (!f.valid()) return {};
    auto g = computeGradient(f, op, blurSigma);
    auto nms = nonMaximumSuppression(g);
    return hysteresisThreshold(nms, f.width(), f.height(), low, high);
}

std::vector<double> laplacianResponse(const ledvideo::Frame& f) {
    if (!f.valid()) return {};
    int w = f.width(), h = f.height();
    auto plane = lumaPlane(f);
    auto at = [&](int x, int y) {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return plane[std::size_t(y) * w + x];
    };
    std::vector<double> out(plane.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out[std::size_t(y) * w + x] =
                at(x - 1, y) + at(x + 1, y) + at(x, y - 1) + at(x, y + 1) -
                4 * at(x, y);
    return out;
}

std::vector<double> logResponse(const ledvideo::Frame& f, double sigma) {
    if (!f.valid()) return {};
    sigma = std::clamp(sigma, 0.4, 6.0);
    int w = f.width(), h = f.height();
    auto blurred = gaussianBlur(lumaPlane(f), w, h, sigma);
    auto at = [&](int x, int y) {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return blurred[std::size_t(y) * w + x];
    };
    std::vector<double> out(blurred.size());
    double scale = sigma * sigma; // scale-normalised Laplacian
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out[std::size_t(y) * w + x] =
                scale * (at(x - 1, y) + at(x + 1, y) + at(x, y - 1) +
                         at(x, y + 1) - 4 * at(x, y));
    return out;
}

std::vector<double> dogResponse(const ledvideo::Frame& f, double sigma1,
                                double sigma2) {
    if (!f.valid()) return {};
    int w = f.width(), h = f.height();
    auto plane = lumaPlane(f);
    auto a = gaussianBlur(plane, w, h, std::clamp(sigma1, 0.1, 8.0));
    auto b = gaussianBlur(plane, w, h, std::clamp(sigma2, 0.1, 8.0));
    std::vector<double> out(plane.size());
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = a[i] - b[i];
    return out;
}

ledvideo::Frame zeroCrossings(const std::vector<double>& resp, int width,
                              int height, double minSlope) {
    if (width <= 0 || height <= 0 ||
        resp.size() != std::size_t(width) * std::size_t(height))
        return {};
    ledvideo::Frame out(width, height, {0, 0, 0, 255});
    auto at = [&](int x, int y) { return resp[std::size_t(y) * width + x]; };
    const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            double v = at(x, y);
            bool crossing = false;
            for (int k = 0; k < 4 && !crossing; ++k) {
                int nx = x + dx[k], ny = y + dy[k];
                if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                double nv = at(nx, ny);
                if (((v <= 0 && nv > 0) || (v >= 0 && nv < 0)) &&
                    std::abs(nv - v) >= minSlope)
                    crossing = true;
            }
            if (crossing) out.set(x, y, {255, 255, 255, 255});
        }
    return out;
}

// ---- contours -------------------------------------------------------------------
double polygonArea(const std::vector<PointD>& pts) {
    if (pts.size() < 3) return 0;
    double s = 0;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        PointD a = pts[i], b = pts[(i + 1) % pts.size()];
        s += a.x * b.y - b.x * a.y;
    }
    return s / 2;
}
double polygonPerimeter(const std::vector<PointD>& pts, bool closed) {
    if (pts.size() < 2) return 0;
    double s = 0;
    for (std::size_t i = 1; i < pts.size(); ++i) s += dist(pts[i - 1], pts[i]);
    if (closed) s += dist(pts.back(), pts.front());
    return s;
}
PointD polygonCentroid(const std::vector<PointD>& pts) {
    if (pts.empty()) return {};
    double a = polygonArea(pts);
    if (std::abs(a) < 1e-12) {
        PointD c{};
        for (auto p : pts) { c.x += p.x; c.y += p.y; }
        return {c.x / pts.size(), c.y / pts.size()};
    }
    double cx = 0, cy = 0;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        PointD p = pts[i], q = pts[(i + 1) % pts.size()];
        double cr = p.x * q.y - q.x * p.y;
        cx += (p.x + q.x) * cr;
        cy += (p.y + q.y) * cr;
    }
    return {cx / (6 * a), cy / (6 * a)};
}

std::vector<Contour> traceContours(const ledvideo::Frame& f, int threshold,
                                   int minPoints) {
    std::vector<Contour> result;
    if (!f.valid()) return result;
    int w = f.width(), h = f.height();
    auto plane = lumaPlane(f);
    auto fg = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < w && y < h &&
               plane[std::size_t(y) * w + x] > threshold;
    };
    // Label components (8-connected) so each is traced once.
    std::vector<int> label(plane.size(), -1);
    std::vector<std::pair<int, int>> seeds;
    const int dx8[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    const int dy8[8] = {0, 1, 1, 1, 0, -1, -1, -1}; // clockwise from E (y down)
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t idx = std::size_t(y) * w + x;
            if (!fg(x, y) || label[idx] >= 0) continue;
            int id = int(seeds.size());
            seeds.emplace_back(x, y); // raster-first = topmost, then leftmost
            std::queue<std::pair<int, int>> q;
            q.emplace(x, y);
            label[idx] = id;
            while (!q.empty()) {
                auto [cx, cy] = q.front(); q.pop();
                for (int k = 0; k < 8; ++k) {
                    int nx = cx + dx8[k], ny = cy + dy8[k];
                    if (!fg(nx, ny)) continue;
                    std::size_t ni = std::size_t(ny) * w + nx;
                    if (label[ni] < 0) { label[ni] = id; q.emplace(nx, ny); }
                }
            }
        }
    for (auto [sx, sy] : seeds) {
        // Moore-neighbour tracing with Jacob's stopping criterion.
        std::vector<PointD> pts;
        pts.push_back({double(sx), double(sy)});
        int cx = sx, cy = sy;
        int backDir = 4; // came from the west (background by construction)
        std::pair<int, int> second{-1, -1};
        std::size_t cap = plane.size() * 4 + 16;
        for (std::size_t step = 0; step < cap; ++step) {
            int foundDir = -1, prevBgDir = backDir;
            for (int k = 1; k <= 8; ++k) {
                int dir = (backDir + k) % 8;
                int nx = cx + dx8[dir], ny = cy + dy8[dir];
                if (fg(nx, ny)) { foundDir = dir; break; }
                prevBgDir = dir;
            }
            if (foundDir < 0) break; // isolated pixel
            int nx = cx + dx8[foundDir], ny = cy + dy8[foundDir];
            if (second.first < 0) second = {nx, ny};
            else if (cx == sx && cy == sy && nx == second.first && ny == second.second)
                break;
            // Backtrack: direction from the new pixel to the last background
            // pixel examined.
            int bgx = cx + dx8[prevBgDir], bgy = cy + dy8[prevBgDir];
            int nBack = 0;
            for (int k = 0; k < 8; ++k)
                if (nx + dx8[k] == bgx && ny + dy8[k] == bgy) nBack = k;
            cx = nx; cy = ny; backDir = nBack;
            if (cx == sx && cy == sy) {
                // Continue one more probe to satisfy Jacob's criterion; the
                // start point itself is not duplicated.
                continue;
            }
            pts.push_back({double(cx), double(cy)});
        }
        if (int(pts.size()) < std::max(1, minPoints)) continue;
        Contour c;
        c.points = pts;
        c.closed = true;
        c.area = std::abs(polygonArea(pts));
        c.perimeter = polygonPerimeter(pts, true);
        c.centroid = polygonCentroid(pts);
        int x0 = w, y0 = h, x1 = -1, y1 = -1;
        for (auto p : pts) {
            x0 = std::min(x0, int(p.x)); x1 = std::max(x1, int(p.x));
            y0 = std::min(y0, int(p.y)); y1 = std::max(y1, int(p.y));
        }
        c.bbox = {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
        c.circularity = c.perimeter > 0
                            ? std::clamp(4 * kPi * c.area /
                                             (c.perimeter * c.perimeter),
                                         0.0, 1.0)
                            : 0;
        result.push_back(std::move(c));
    }
    std::sort(result.begin(), result.end(),
              [](const Contour& a, const Contour& b) { return a.area > b.area; });
    return result;
}

std::vector<PointD> approximatePolygon(const std::vector<PointD>& pts,
                                       double epsilon, bool closed) {
    if (pts.size() < 3 || epsilon < 0) return pts;
    std::vector<char> keep(pts.size(), 0);
    if (!closed) {
        keep.front() = keep.back() = 1;
        douglasPeucker(pts, 0, int(pts.size()) - 1, epsilon, keep);
    } else {
        // Split the ring at the point farthest from pts[0].
        int far = 0;
        double best = -1;
        for (int i = 1; i < int(pts.size()); ++i) {
            double d = dist(pts[0], pts[i]);
            if (d > best) { best = d; far = i; }
        }
        keep[0] = keep[far] = 1;
        douglasPeucker(pts, 0, far, epsilon, keep);
        // Second chain wraps around: build it explicitly.
        std::vector<PointD> chain;
        std::vector<int> chainIdx;
        for (int i = far; i < int(pts.size()); ++i) {
            chain.push_back(pts[i]); chainIdx.push_back(i);
        }
        chain.push_back(pts[0]); chainIdx.push_back(0);
        std::vector<char> chainKeep(chain.size(), 0);
        chainKeep.front() = chainKeep.back() = 1;
        douglasPeucker(chain, 0, int(chain.size()) - 1, epsilon, chainKeep);
        for (std::size_t i = 0; i < chain.size(); ++i)
            if (chainKeep[i]) keep[chainIdx[i]] = 1;
    }
    std::vector<PointD> out;
    for (std::size_t i = 0; i < pts.size(); ++i)
        if (keep[i]) out.push_back(pts[i]);
    return out;
}

std::vector<PointD> convexHull(std::vector<PointD> pts) {
    std::sort(pts.begin(), pts.end(), [](PointD a, PointD b) {
        return a.x != b.x ? a.x < b.x : a.y < b.y;
    });
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    if (pts.size() < 3) return pts;
    std::vector<PointD> lower, upper;
    for (auto p : pts) {
        while (lower.size() >= 2 &&
               cross(lower[lower.size() - 2], lower.back(), p) <= 0)
            lower.pop_back();
        lower.push_back(p);
    }
    for (auto it = pts.rbegin(); it != pts.rend(); ++it) {
        PointD p = *it;
        while (upper.size() >= 2 &&
               cross(upper[upper.size() - 2], upper.back(), p) <= 0)
            upper.pop_back();
        upper.push_back(p);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    return lower;
}

std::array<PointD, 4> RotatedRect::corners() const {
    double a = angleDeg * kPi / 180;
    PointD u{std::cos(a), std::sin(a)}, v{-std::sin(a), std::cos(a)};
    std::array<PointD, 4> out;
    const double su[4] = {-1, 1, 1, -1}, sv[4] = {-1, -1, 1, 1};
    for (int i = 0; i < 4; ++i)
        out[i] = {center.x + u.x * width / 2 * su[i] + v.x * height / 2 * sv[i],
                  center.y + u.y * width / 2 * su[i] + v.y * height / 2 * sv[i]};
    return out;
}

RotatedRect minAreaRect(const std::vector<PointD>& pts) {
    RotatedRect best;
    if (pts.empty()) return best;
    auto hull = convexHull(pts);
    if (hull.size() == 1) { best.center = hull[0]; return best; }
    double bestArea = 1e300;
    for (std::size_t i = 0; i < hull.size(); ++i) {
        PointD a = hull[i], b = hull[(i + 1) % hull.size()];
        double ang = std::atan2(b.y - a.y, b.x - a.x);
        PointD u{std::cos(ang), std::sin(ang)}, v{-std::sin(ang), std::cos(ang)};
        double minu = 1e300, maxu = -1e300, minv = 1e300, maxv = -1e300;
        for (auto p : hull) {
            double pu = p.x * u.x + p.y * u.y;
            double pv = p.x * v.x + p.y * v.y;
            minu = std::min(minu, pu); maxu = std::max(maxu, pu);
            minv = std::min(minv, pv); maxv = std::max(maxv, pv);
        }
        double w = maxu - minu, h = maxv - minv;
        if (w * h < bestArea) {
            bestArea = w * h;
            double cu = (minu + maxu) / 2, cv = (minv + maxv) / 2;
            best.center = {u.x * cu + v.x * cv, u.y * cu + v.y * cv};
            best.width = w; best.height = h;
            double deg = ang * 180 / kPi;
            // Normalise so width is the long side.
            if (best.height > best.width) {
                std::swap(best.width, best.height);
                deg += 90;
            }
            while (deg > 90) deg -= 180;
            while (deg <= -90) deg += 180;
            best.angleDeg = deg;
        }
    }
    return best;
}

HuMoments huMoments(const ledvideo::Frame& f, int threshold) {
    HuMoments out;
    if (!f.valid()) return out;
    int w = f.width(), h = f.height();
    auto plane = lumaPlane(f);
    double m00 = 0, m10 = 0, m01 = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (plane[std::size_t(y) * w + x] > threshold) {
                m00 += 1; m10 += x; m01 += y;
            }
    if (m00 == 0) return out;
    double cx = m10 / m00, cy = m01 / m00;
    double mu[4][4] = {};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (plane[std::size_t(y) * w + x] > threshold) {
                double dx = x - cx, dy = y - cy;
                double px[4] = {1, dx, dx * dx, dx * dx * dx};
                double py[4] = {1, dy, dy * dy, dy * dy * dy};
                for (int p = 0; p < 4; ++p)
                    for (int q = 0; q < 4 - p; ++q) mu[p][q] += px[p] * py[q];
            }
    auto eta = [&](int p, int q) {
        return mu[p][q] / std::pow(m00, 1.0 + (p + q) / 2.0);
    };
    double e20 = eta(2, 0), e02 = eta(0, 2), e11 = eta(1, 1);
    double e30 = eta(3, 0), e12 = eta(1, 2), e21 = eta(2, 1), e03 = eta(0, 3);
    out.hu[0] = e20 + e02;
    out.hu[1] = (e20 - e02) * (e20 - e02) + 4 * e11 * e11;
    out.hu[2] = std::pow(e30 - 3 * e12, 2) + std::pow(3 * e21 - e03, 2);
    out.hu[3] = std::pow(e30 + e12, 2) + std::pow(e21 + e03, 2);
    out.hu[4] = (e30 - 3 * e12) * (e30 + e12) *
                    (std::pow(e30 + e12, 2) - 3 * std::pow(e21 + e03, 2)) +
                (3 * e21 - e03) * (e21 + e03) *
                    (3 * std::pow(e30 + e12, 2) - std::pow(e21 + e03, 2));
    out.hu[5] = (e20 - e02) *
                    (std::pow(e30 + e12, 2) - std::pow(e21 + e03, 2)) +
                4 * e11 * (e30 + e12) * (e21 + e03);
    out.hu[6] = (3 * e21 - e03) * (e30 + e12) *
                    (std::pow(e30 + e12, 2) - 3 * std::pow(e21 + e03, 2)) -
                (e30 - 3 * e12) * (e21 + e03) *
                    (3 * std::pow(e30 + e12, 2) - std::pow(e21 + e03, 2));
    for (int i = 0; i < 7; ++i)
        out.logHu[i] = out.hu[i] == 0
                           ? 0
                           : -std::copysign(1.0, out.hu[i]) *
                                 std::log10(std::abs(out.hu[i]));
    out.area = m00;
    out.centroid = {cx, cy};
    out.valid = true;
    return out;
}

double huDistance(const HuMoments& a, const HuMoments& b) {
    if (!a.valid || !b.valid) return 1e9;
    double s = 0;
    for (int i = 0; i < 7; ++i) s += std::abs(a.logHu[i] - b.logHu[i]);
    return s;
}

// ---- Hough -------------------------------------------------------------------------
std::vector<HoughLine> houghLines(const ledvideo::Frame& edges, int voteThreshold,
                                  int maxLines, double thetaStepDeg) {
    std::vector<HoughLine> out;
    if (!edges.valid() || maxLines <= 0) return out;
    thetaStepDeg = std::clamp(thetaStepDeg, 0.25, 10.0);
    int w = edges.width(), h = edges.height();
    auto plane = lumaPlane(edges);
    std::vector<PointD> pts;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (plane[std::size_t(y) * w + x] > 127) pts.push_back({double(x), double(y)});
    if (pts.empty()) return out;
    int nTheta = int(std::ceil(180 / thetaStepDeg));
    double diag = std::hypot(w, h);
    int nRho = int(2 * diag) + 1;
    std::vector<int> acc(std::size_t(nTheta) * nRho, 0);
    std::vector<double> cosT(nTheta), sinT(nTheta);
    for (int t = 0; t < nTheta; ++t) {
        double a = t * thetaStepDeg * kPi / 180;
        cosT[t] = std::cos(a); sinT[t] = std::sin(a);
    }
    for (auto p : pts)
        for (int t = 0; t < nTheta; ++t) {
            double rho = p.x * cosT[t] + p.y * sinT[t];
            int ri = int(std::lround(rho + diag));
            if (ri >= 0 && ri < nRho) acc[std::size_t(t) * nRho + ri]++;
        }
    struct Peak { int votes, t, r; };
    std::vector<Peak> peaks;
    for (int t = 0; t < nTheta; ++t)
        for (int r = 0; r < nRho; ++r) {
            int v = acc[std::size_t(t) * nRho + r];
            if (v >= voteThreshold) peaks.push_back({v, t, r});
        }
    std::sort(peaks.begin(), peaks.end(),
              [](const Peak& a, const Peak& b) { return a.votes > b.votes; });
    int rhoWindow = 4;
    int thetaWindow = std::max(1, int(std::lround(4 / thetaStepDeg)));
    std::vector<Peak> chosen;
    for (auto pk : peaks) {
        bool suppressed = false;
        for (auto c : chosen) {
            int dt = std::abs(pk.t - c.t);
            dt = std::min(dt, nTheta - dt);
            int dr = std::abs(pk.r - c.r);
            // Opposite theta wrap flips rho sign.
            if (std::abs(pk.t - c.t) > nTheta / 2)
                dr = std::abs((pk.r - int(diag)) + (c.r - int(diag)));
            if (dt <= thetaWindow && dr <= rhoWindow) { suppressed = true; break; }
        }
        if (!suppressed) {
            chosen.push_back(pk);
            if (int(chosen.size()) >= maxLines) break;
        }
    }
    for (auto c : chosen)
        out.push_back({c.r - diag, c.t * thetaStepDeg, c.votes});
    return out;
}

std::vector<LineSegment> lineSegments(const ledvideo::Frame& edges,
                                      const std::vector<HoughLine>& lines,
                                      double minLength, double maxGap,
                                      double maxDistance) {
    std::vector<LineSegment> out;
    if (!edges.valid()) return out;
    int w = edges.width(), h = edges.height();
    auto plane = lumaPlane(edges);
    std::vector<PointD> pts;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (plane[std::size_t(y) * w + x] > 127) pts.push_back({double(x), double(y)});
    for (auto line : lines) {
        double a = line.thetaDeg * kPi / 180;
        PointD n{std::cos(a), std::sin(a)}, d{-std::sin(a), std::cos(a)};
        std::vector<double> ts;
        for (auto p : pts) {
            double rho = p.x * n.x + p.y * n.y;
            if (std::abs(rho - line.rho) <= maxDistance)
                ts.push_back(p.x * d.x + p.y * d.y);
        }
        std::sort(ts.begin(), ts.end());
        std::size_t i = 0;
        while (i < ts.size()) {
            std::size_t j = i;
            while (j + 1 < ts.size() && ts[j + 1] - ts[j] <= maxGap + 1) ++j;
            double len = ts[j] - ts[i];
            if (len >= minLength) {
                PointD base{n.x * line.rho, n.y * line.rho};
                LineSegment seg;
                seg.a = {base.x + d.x * ts[i], base.y + d.y * ts[i]};
                seg.b = {base.x + d.x * ts[j], base.y + d.y * ts[j]};
                seg.length = len;
                seg.angleDeg = std::atan2(seg.b.y - seg.a.y, seg.b.x - seg.a.x) *
                               180 / kPi;
                seg.support = int(j - i + 1);
                out.push_back(seg);
            }
            i = j + 1;
        }
    }
    std::sort(out.begin(), out.end(), [](const LineSegment& a, const LineSegment& b) {
        return a.length > b.length;
    });
    return out;
}

ledvideo::Frame drawContours(const ledvideo::Frame& base,
                             const std::vector<Contour>& contours,
                             ledvideo::Pixel color, bool drawPoints) {
    if (!base.valid()) return {};
    ledvideo::Frame out = base;
    for (auto& c : contours) {
        if (drawPoints) {
            for (auto p : c.points)
                out.set(int(std::lround(p.x)), int(std::lround(p.y)), color);
        } else {
            for (std::size_t i = 0; i < c.points.size(); ++i)
                drawLine(out, c.points[i], c.points[(i + 1) % c.points.size()], color);
        }
    }
    return out;
}

ledvideo::Frame drawSegments(const ledvideo::Frame& base,
                             const std::vector<LineSegment>& segments,
                             ledvideo::Pixel color) {
    if (!base.valid()) return {};
    ledvideo::Frame out = base;
    for (auto& s : segments) drawLine(out, s.a, s.b, color);
    return out;
}

// ---- plan --------------------------------------------------------------------------------
std::string EdgePlan::serialize() const {
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "edgeplan low=%.4f high=%.4f sigma=%.3f density=%.5f "
                  "noise=%.4f conf=%.3f",
                  suggestedLow, suggestedHigh, suggestedSigma, edgeDensity01,
                  noiseSigma, confidence01);
    return buf;
}
std::optional<EdgePlan> EdgePlan::parse(const std::string& text) {
    EdgePlan p;
    if (std::sscanf(text.c_str(),
                    "edgeplan low=%lf high=%lf sigma=%lf density=%lf "
                    "noise=%lf conf=%lf",
                    &p.suggestedLow, &p.suggestedHigh, &p.suggestedSigma,
                    &p.edgeDensity01, &p.noiseSigma, &p.confidence01) != 6)
        return std::nullopt;
    return p;
}

EdgePlan suggestEdgePlan(const ledvideo::Frame& f) {
    EdgePlan plan;
    if (!f.valid()) { plan.reason = "invalid frame"; return plan; }
    auto g = computeGradient(f, GradientOperator::Sobel, 1.0);
    double median = g.magnitudePercentile(0.5);
    std::vector<double> dev;
    dev.reserve(g.magnitude.size());
    for (double m : g.magnitude) dev.push_back(std::abs(m - median));
    std::sort(dev.begin(), dev.end());
    double mad = dev.empty() ? 0 : dev[dev.size() / 2];
    plan.noiseSigma = 1.4826 * mad;
    double p90 = g.magnitudePercentile(0.90);
    double p99 = g.magnitudePercentile(0.99);
    plan.suggestedHigh = std::max({p90, median + 6 * plan.noiseSigma, 4.0});
    plan.suggestedHigh = std::min(plan.suggestedHigh, std::max(p99, 4.0));
    plan.suggestedLow = plan.suggestedHigh * 0.4;
    plan.suggestedSigma = plan.noiseSigma > 6 ? 1.6 : 1.0;
    plan.edgeDensity01 = g.edgeDensity(plan.suggestedLow);
    plan.confidence01 = std::clamp(
        0.35 + 0.65 * std::min(1.0, p99 / 60.0) *
                   (plan.edgeDensity01 < 0.35 ? 1.0 : 0.5),
        0.0, 1.0);
    plan.reason = "percentile thresholds from gradient distribution";
    return plan;
}

} // namespace lumen::media13
