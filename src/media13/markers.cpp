// LUMEN media13 — fiducial markers & calibration targets.
// See include/lumen/media13/markers.hpp.
#include "lumen/media13/markers.hpp"
#include <bit>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <queue>
#include <utility>

namespace lumen::media13 {
namespace {
constexpr double kPi = 3.14159265358979323846;

// Payload cell indices carrying data, in order: id bits then CRC bits.
constexpr int kDataCells[12] = {1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14};

double lumaAt(const ledvideo::Frame& f, int x, int y) {
    auto p = f.at(std::clamp(x, 0, f.width() - 1),
                  std::clamp(y, 0, f.height() - 1));
    return p ? 0.2126 * p->r + 0.7152 * p->g + 0.0722 * p->b : 0;
}
double sampleLumaBilinear(const ledvideo::Frame& f, double x, double y) {
    // Continuous coords: pixel (i,j) covers [i,i+1) x [j,j+1).
    double px = x - 0.5, py = y - 0.5;
    int x0 = int(std::floor(px)), y0 = int(std::floor(py));
    double fx = px - x0, fy = py - y0;
    return lumaAt(f, x0, y0) * (1 - fx) * (1 - fy) +
           lumaAt(f, x0 + 1, y0) * fx * (1 - fy) +
           lumaAt(f, x0, y0 + 1) * (1 - fx) * fy +
           lumaAt(f, x0 + 1, y0 + 1) * fx * fy;
}

int otsu(const ledvideo::Frame& f) {
    std::uint64_t hist[256] = {};
    for (auto p : f.pixels())
        hist[std::clamp(int(std::lround(0.2126 * p.r + 0.7152 * p.g +
                                        0.0722 * p.b)),
                        0, 255)]++;
    double total = double(f.pixelCount()), sumAll = 0;
    for (int i = 0; i < 256; ++i) sumAll += i * double(hist[i]);
    double sumB = 0, wB = 0, best = -1;
    int bestT = 127;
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

std::uint16_t rotateCodewordCW(std::uint16_t cw) {
    std::uint16_t out = 0;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            if (cw & (1u << (r * 4 + c)))
                out |= std::uint16_t(1u << (c * 4 + (3 - r)));
    return out;
}

struct ComponentInfo {
    std::vector<PointD> boundary;
    int area = 0;
    PointD centroid{};
    ledvideo::RectI bbox{};
};

// Dark components (luma <= threshold), 8-connected.
std::vector<ComponentInfo> darkComponents(const ledvideo::Frame& f, int threshold,
                                          int minArea) {
    std::vector<ComponentInfo> out;
    int w = f.width(), h = f.height();
    std::vector<char> dark(std::size_t(w) * h, 0), seen(std::size_t(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            dark[std::size_t(y) * w + x] = lumaAt(f, x, y) <= threshold;
    const int dx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
    const int dy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t idx = std::size_t(y) * w + x;
            if (!dark[idx] || seen[idx]) continue;
            ComponentInfo comp;
            comp.bbox = {x, y, x, y};
            double sumX = 0, sumY = 0;
            std::queue<std::pair<int, int>> q;
            q.emplace(x, y);
            seen[idx] = 1;
            while (!q.empty()) {
                auto [cx, cy] = q.front(); q.pop();
                comp.area++;
                sumX += cx; sumY += cy;
                comp.bbox.x = std::min(comp.bbox.x, cx);
                comp.bbox.y = std::min(comp.bbox.y, cy);
                comp.bbox.w = std::max(comp.bbox.w, cx);
                comp.bbox.h = std::max(comp.bbox.h, cy);
                bool boundary = false;
                for (int k = 0; k < 8; ++k) {
                    int nx = cx + dx[k], ny = cy + dy[k];
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h ||
                        !dark[std::size_t(ny) * w + nx]) {
                        if (k % 2 == 0) boundary = true;
                        continue;
                    }
                    std::size_t ni = std::size_t(ny) * w + nx;
                    if (!seen[ni]) { seen[ni] = 1; q.emplace(nx, ny); }
                }
                if (boundary) comp.boundary.push_back({double(cx), double(cy)});
            }
            comp.centroid = {sumX / comp.area, sumY / comp.area};
            comp.bbox.w = comp.bbox.w - comp.bbox.x + 1;
            comp.bbox.h = comp.bbox.h - comp.bbox.y + 1;
            if (comp.area >= minArea) out.push_back(std::move(comp));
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
} // namespace

// ---- codewords --------------------------------------------------------------------------------
int markerCrc4(int id) {
    int crc = 0;
    for (int bit = 7; bit >= 0; --bit) {
        int inBit = (id >> bit) & 1;
        int top = (crc >> 3) & 1;
        crc = ((crc << 1) & 0xf) | inBit;
        if (top) crc ^= 0b0011; // x^4 + x + 1, low terms
    }
    // Augment with 4 zero bits.
    for (int i = 0; i < 4; ++i) {
        int top = (crc >> 3) & 1;
        crc = (crc << 1) & 0xf;
        if (top) crc ^= 0b0011;
    }
    return crc;
}

std::uint16_t markerCodeword(int id) {
    id = std::clamp(id, 0, kMarkerMaxId);
    std::uint16_t cw = 0;
    // Orientation corners: TL=1, TR=0, BL=1, BR=0.
    cw |= std::uint16_t(1u << 0);
    cw |= std::uint16_t(1u << 12);
    int crc = markerCrc4(id);
    for (int i = 0; i < 8; ++i)
        if ((id >> (7 - i)) & 1) cw |= std::uint16_t(1u << kDataCells[i]);
    for (int i = 0; i < 4; ++i)
        if ((crc >> (3 - i)) & 1) cw |= std::uint16_t(1u << kDataCells[8 + i]);
    return cw;
}

bool markerCodewordValid(std::uint16_t cw) {
    if (!(cw & (1u << 0)) || (cw & (1u << 3)) || !(cw & (1u << 12)) ||
        (cw & (1u << 15)))
        return false;
    int id = 0, crc = 0;
    for (int i = 0; i < 8; ++i)
        id = (id << 1) | ((cw >> kDataCells[i]) & 1);
    for (int i = 0; i < 4; ++i)
        crc = (crc << 1) | ((cw >> kDataCells[8 + i]) & 1);
    return crc == markerCrc4(id);
}

int markerDistance(int idA, int idB) {
    std::uint16_t a = markerCodeword(idA);
    std::uint16_t b = markerCodeword(idB);
    int best = 16;
    for (int r = 0; r < 4; ++r) {
        best = std::min(best, std::popcount(unsigned(a ^ b)));
        b = rotateCodewordCW(b);
    }
    return best;
}

int markerDictionaryMinDistance(int maxId) {
    maxId = std::clamp(maxId, 0, kMarkerMaxId);
    int best = 16;
    for (int i = 0; i <= maxId; ++i)
        for (int j = i + 1; j <= maxId; ++j)
            best = std::min(best, markerDistance(i, j));
    return best;
}

std::vector<int> selectMarkerIds(int minDistance, int count) {
    std::vector<int> chosen;
    for (int id = 0; id <= kMarkerMaxId; ++id) {
        bool ok = true;
        for (int c : chosen)
            if (markerDistance(id, c) < minDistance) { ok = false; break; }
        if (ok) {
            chosen.push_back(id);
            if (count > 0 && int(chosen.size()) >= count) break;
        }
    }
    return chosen;
}

ledvideo::Frame renderMarker(int id, int cellPx, int quietZoneCells) {
    cellPx = std::clamp(cellPx, 1, 256);
    quietZoneCells = std::clamp(quietZoneCells, 0, 8);
    int cells = kMarkerCells + 2 * quietZoneCells;
    ledvideo::Frame out(cells * cellPx, cells * cellPx, {255, 255, 255, 255});
    std::uint16_t cw = markerCodeword(id);
    for (int r = 0; r < kMarkerCells; ++r)
        for (int c = 0; c < kMarkerCells; ++c) {
            bool white;
            if (r == 0 || c == 0 || r == kMarkerCells - 1 || c == kMarkerCells - 1)
                white = false;
            else
                white = (cw >> ((r - 1) * 4 + (c - 1))) & 1;
            if (!white)
                out.fillRect({(c + quietZoneCells) * cellPx,
                              (r + quietZoneCells) * cellPx, cellPx, cellPx},
                             {0, 0, 0, 255});
        }
    return out;
}

// ---- homography ----------------------------------------------------------------------------------
PointD Homography::apply(PointD p) const {
    double d = m[6] * p.x + m[7] * p.y + m[8];
    if (std::abs(d) < 1e-15) return p;
    return {(m[0] * p.x + m[1] * p.y + m[2]) / d,
            (m[3] * p.x + m[4] * p.y + m[5]) / d};
}

std::optional<Homography> Homography::inverse() const {
    double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5];
    double g = m[6], h = m[7], i = m[8];
    double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (std::abs(det) < 1e-15) return std::nullopt;
    Homography inv;
    inv.m = {(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det,
             (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det,
             (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det};
    return inv;
}

std::string Homography::serialize() const {
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "homography %.10g %.10g %.10g %.10g %.10g %.10g %.10g %.10g %.10g",
                  m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]);
    return buf;
}
std::optional<Homography> Homography::parse(const std::string& text) {
    Homography h;
    if (std::sscanf(text.c_str(),
                    "homography %lf %lf %lf %lf %lf %lf %lf %lf %lf", &h.m[0],
                    &h.m[1], &h.m[2], &h.m[3], &h.m[4], &h.m[5], &h.m[6],
                    &h.m[7], &h.m[8]) != 9)
        return std::nullopt;
    return h;
}

std::optional<Homography> solveHomography(const std::array<PointD, 4>& src,
                                          const std::array<PointD, 4>& dst) {
    double a[8][9] = {};
    for (int i = 0; i < 4; ++i) {
        double x = src[i].x, y = src[i].y, u = dst[i].x, v = dst[i].y;
        double* r0 = a[2 * i];
        double* r1 = a[2 * i + 1];
        r0[0] = x; r0[1] = y; r0[2] = 1; r0[6] = -u * x; r0[7] = -u * y; r0[8] = u;
        r1[3] = x; r1[4] = y; r1[5] = 1; r1[6] = -v * x; r1[7] = -v * y; r1[8] = v;
    }
    for (int col = 0; col < 8; ++col) {
        int pivot = col;
        for (int r = col + 1; r < 8; ++r)
            if (std::abs(a[r][col]) > std::abs(a[pivot][col])) pivot = r;
        if (std::abs(a[pivot][col]) < 1e-12) return std::nullopt;
        if (pivot != col)
            for (int k = col; k < 9; ++k) std::swap(a[pivot][k], a[col][k]);
        for (int r = 0; r < 8; ++r) {
            if (r == col) continue;
            double factor = a[r][col] / a[col][col];
            for (int k = col; k < 9; ++k) a[r][k] -= factor * a[col][k];
        }
    }
    Homography h;
    for (int i = 0; i < 8; ++i) h.m[i] = a[i][8] / a[i][i];
    h.m[8] = 1;
    return h;
}

ledvideo::Frame warpPerspective(const ledvideo::Frame& src, const Homography& h,
                               int dstWidth, int dstHeight,
                               ledvideo::Pixel outside) {
    if (!src.valid() || dstWidth <= 0 || dstHeight <= 0) return {};
    auto inv = h.inverse();
    if (!inv) return {};
    ledvideo::Frame out(dstWidth, dstHeight, outside);
    for (int y = 0; y < dstHeight; ++y)
        for (int x = 0; x < dstWidth; ++x) {
            PointD s = inv->apply({x + 0.5, y + 0.5});
            if (s.x < 0 || s.y < 0 || s.x > src.width() || s.y > src.height())
                continue;
            double px = s.x - 0.5, py = s.y - 0.5;
            int x0 = int(std::floor(px)), y0 = int(std::floor(py));
            double fx = px - x0, fy = py - y0;
            auto sample = [&](int sx, int sy) {
                sx = std::clamp(sx, 0, src.width() - 1);
                sy = std::clamp(sy, 0, src.height() - 1);
                return *src.at(sx, sy);
            };
            auto p00 = sample(x0, y0), p10 = sample(x0 + 1, y0);
            auto p01 = sample(x0, y0 + 1), p11 = sample(x0 + 1, y0 + 1);
            auto mix = [&](int a, int b, int c, int d) {
                double v = a * (1 - fx) * (1 - fy) + b * fx * (1 - fy) +
                           c * (1 - fx) * fy + d * fx * fy;
                return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
            };
            out.set(x, y,
                    {mix(p00.r, p10.r, p01.r, p11.r),
                     mix(p00.g, p10.g, p01.g, p11.g),
                     mix(p00.b, p10.b, p01.b, p11.b), 255});
        }
    return out;
}

ledvideo::Frame renderMarkerPerspective(int id, int canvasWidth, int canvasHeight,
                                        const std::array<PointD, 4>& corners) {
    auto marker = renderMarker(id, 32, 0);
    double s = marker.width();
    auto h = solveHomography(
        {PointD{0, 0}, PointD{s, 0}, PointD{s, s}, PointD{0, s}}, corners);
    if (!h) return {};
    return warpPerspective(marker, *h, canvasWidth, canvasHeight);
}

// ---- detection --------------------------------------------------------------------------------------
std::string MarkerOptions::serialize() const {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "markeropt threshold=%d minarea=%d maxerr=%d",
                  threshold, minAreaPx, maxErrorBits);
    return buf;
}
std::optional<MarkerOptions> MarkerOptions::parse(const std::string& text) {
    MarkerOptions o;
    if (std::sscanf(text.c_str(), "markeropt threshold=%d minarea=%d maxerr=%d",
                    &o.threshold, &o.minAreaPx, &o.maxErrorBits) != 3)
        return std::nullopt;
    return o;
}

std::vector<MarkerDetection> detectMarkers(const ledvideo::Frame& f,
                                           const MarkerOptions& opt) {
    std::vector<MarkerDetection> out;
    if (!f.valid()) return out;
    int threshold = opt.threshold >= 0 ? opt.threshold : otsu(f);
    auto components = darkComponents(f, threshold, std::max(1, opt.minAreaPx));
    for (auto& comp : components) {
        auto hull = convexHull(comp.boundary);
        if (hull.size() < 4) continue;
        // Max-area quadrilateral over hull vertices (subsampled if huge).
        std::vector<PointD> verts = hull;
        if (verts.size() > 90) {
            std::vector<PointD> sub;
            double stride = double(verts.size()) / 90;
            for (int i = 0; i < 90; ++i) sub.push_back(verts[int(i * stride)]);
            verts = sub;
        }
        std::array<PointD, 4> quad{};
        double bestArea = -1;
        int m = int(verts.size());
        for (int i = 0; i < m; ++i)
            for (int j = i + 1; j < m; ++j)
                for (int k = j + 1; k < m; ++k)
                    for (int l = k + 1; l < m; ++l) {
                        std::vector<PointD> q = {verts[i], verts[j], verts[k],
                                                 verts[l]};
                        double area = std::abs(polygonArea(q));
                        if (area > bestArea) {
                            bestArea = area;
                            quad = {verts[i], verts[j], verts[k], verts[l]};
                        }
                    }
        if (bestArea <= 0) continue;
        double fillRatio = comp.area / bestArea;
        if (fillRatio < 0.2 || fillRatio > 1.05) continue;
        // Order corners TL, TR, BR, BL (frame orientation). Hull vertices are
        // boundary pixel centres; expand by half a pixel along the diagonals
        // so the quad matches the marker's outer extent.
        PointD center{};
        for (auto p : quad) { center.x += p.x; center.y += p.y; }
        center.x /= 4; center.y /= 4;
        std::sort(quad.begin(), quad.end(), [&](PointD a, PointD b) {
            return std::atan2(a.y - center.y, a.x - center.x) <
                   std::atan2(b.y - center.y, b.x - center.x);
        });
        int tl = 0;
        for (int i = 1; i < 4; ++i)
            if (quad[i].x + quad[i].y < quad[tl].x + quad[tl].y) tl = i;
        std::rotate(quad.begin(), quad.begin() + tl, quad.end());
        for (auto& p : quad) {
            double dx = p.x - center.x, dy = p.y - center.y;
            double len = std::hypot(dx, dy);
            if (len > 0) {
                p.x += dx / len * 0.5;
                p.y += dy / len * 0.5;
            }
            p.x += 0.5; // pixel centre -> continuous coords
            p.y += 0.5;
        }
        center.x += 0.5; center.y += 0.5;
        auto h = solveHomography(
            {PointD{0, 0}, PointD{1, 0}, PointD{1, 1}, PointD{0, 1}}, quad);
        if (!h) continue;
        // Sample the 6x6 grid.
        bool white[6][6];
        for (int r = 0; r < 6; ++r)
            for (int c = 0; c < 6; ++c) {
                PointD p = h->apply({(c + 0.5) / 6, (r + 0.5) / 6});
                white[r][c] = sampleLumaBilinear(f, p.x, p.y) > threshold;
            }
        int borderDark = 0, borderTotal = 0;
        for (int r = 0; r < 6; ++r)
            for (int c = 0; c < 6; ++c)
                if (r == 0 || c == 0 || r == 5 || c == 5) {
                    borderTotal++;
                    borderDark += !white[r][c];
                }
        double borderFrac = double(borderDark) / borderTotal;
        if (borderFrac < 0.7) continue;
        std::uint16_t sampled = 0;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                if (white[r + 1][c + 1]) sampled |= std::uint16_t(1u << (r * 4 + c));
        int bestId = -1, bestErr = 17, bestRot = 0;
        std::uint16_t rotated = sampled;
        for (int rot = 0; rot < 4; ++rot) {
            for (int id = 0; id <= kMarkerMaxId; ++id) {
                int err = std::popcount(
                    unsigned(rotated ^ markerCodeword(id)));
                if (err < bestErr) {
                    bestErr = err; bestId = id; bestRot = rot;
                }
            }
            rotated = rotateCodewordCW(rotated);
        }
        if (bestId < 0 || bestErr > std::max(0, opt.maxErrorBits)) continue;
        MarkerDetection det;
        det.id = bestId;
        int shift = (4 - bestRot) % 4;
        for (int i = 0; i < 4; ++i) det.corners[i] = quad[(i + shift) % 4];
        det.center = center;
        double edgeSum = 0;
        for (int i = 0; i < 4; ++i) {
            PointD a = det.corners[i], b = det.corners[(i + 1) % 4];
            edgeSum += std::hypot(b.x - a.x, b.y - a.y);
        }
        det.sizePx = edgeSum / 4;
        det.rotationDeg =
            std::atan2(det.corners[1].y - det.corners[0].y,
                       det.corners[1].x - det.corners[0].x) * 180 / kPi;
        det.errorBits = bestErr;
        det.confidence01 = (1.0 - bestErr / 16.0) * borderFrac;
        bool duplicate = false;
        for (auto& existing : out)
            if (std::hypot(existing.center.x - det.center.x,
                           existing.center.y - det.center.y) < det.sizePx * 0.5)
                duplicate = true;
        if (!duplicate) out.push_back(det);
    }
    std::sort(out.begin(), out.end(),
              [](const MarkerDetection& a, const MarkerDetection& b) {
                  return a.id < b.id;
              });
    return out;
}

ledvideo::Frame drawDetections(const ledvideo::Frame& base,
                               const std::vector<MarkerDetection>& detections,
                               ledvideo::Pixel color) {
    if (!base.valid()) return {};
    ledvideo::Frame out = base;
    for (auto& d : detections) {
        for (int i = 0; i < 4; ++i)
            drawLine(out, d.corners[i], d.corners[(i + 1) % 4], color);
        drawLine(out, d.corners[0], d.center, color); // orientation spoke
        out.set(int(std::lround(d.center.x)), int(std::lround(d.center.y)), color);
    }
    return out;
}

// ---- calibration targets --------------------------------------------------------------------------------
ledvideo::Frame renderCheckerboard(int cols, int rows, int cellPx) {
    cols = std::clamp(cols, 1, 64);
    rows = std::clamp(rows, 1, 64);
    cellPx = std::clamp(cellPx, 1, 512);
    ledvideo::Frame out(cols * cellPx, rows * cellPx, {255, 255, 255, 255});
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
            if ((r + c) % 2 == 0)
                out.fillRect({c * cellPx, r * cellPx, cellPx, cellPx},
                             {0, 0, 0, 255});
    return out;
}

double checkerCornerScore(const ledvideo::Frame& f, int x, int y, int radius) {
    if (!f.valid() || radius < 1) return 0;
    double sums[4] = {0, 0, 0, 0}; // TL TR BL BR
    int counts[4] = {0, 0, 0, 0};
    for (int dy = -radius; dy <= radius; ++dy) {
        if (dy == 0) continue;
        for (int dx = -radius; dx <= radius; ++dx) {
            if (dx == 0) continue;
            int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || nx >= f.width() || ny >= f.height())
                continue;
            int q = (dy > 0 ? 2 : 0) + (dx > 0 ? 1 : 0);
            sums[q] += lumaAt(f, nx, ny);
            counts[q]++;
        }
    }
    for (int q = 0; q < 4; ++q)
        if (counts[q] == 0) return 0;
    double tl = sums[0] / counts[0], tr = sums[1] / counts[1];
    double bl = sums[2] / counts[2], br = sums[3] / counts[3];
    return std::abs(tl + br - tr - bl) / 510.0;
}

std::vector<PointD> detectCheckerCorners(const ledvideo::Frame& f, int cols,
                                         int rows, int cellPxHint) {
    std::vector<PointD> out;
    if (!f.valid() || cols < 2 || rows < 2) return out;
    int cell = cellPxHint > 0 ? cellPxHint
                              : std::max(8, std::min(f.width() / cols,
                                                     f.height() / rows));
    int radius = std::clamp(cell / 3, 2, 32);
    int w = f.width(), h = f.height();
    std::vector<double> score(std::size_t(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            score[std::size_t(y) * w + x] = checkerCornerScore(f, x, y, radius);
    struct Peak { double score; int x, y; };
    std::vector<Peak> peaks;
    int nms = std::max(2, cell / 2);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double s = score[std::size_t(y) * w + x];
            if (s < 0.45) continue;
            bool isMax = true;
            for (int dy = -nms; dy <= nms && isMax; ++dy)
                for (int dx = -nms; dx <= nms; ++dx) {
                    int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    if (score[std::size_t(ny) * w + nx] > s) isMax = false;
                }
            if (isMax) peaks.push_back({s, x, y});
        }
    std::sort(peaks.begin(), peaks.end(),
              [](const Peak& a, const Peak& b) { return a.score > b.score; });
    std::vector<Peak> chosen;
    double minDist = cell * 0.6;
    for (auto& p : peaks) {
        bool far = true;
        for (auto& c : chosen)
            if (std::hypot(p.x - c.x, p.y - c.y) < minDist) far = false;
        if (far) chosen.push_back(p);
    }
    int expected = (cols - 1) * (rows - 1);
    if (int(chosen.size()) > expected) chosen.resize(expected);
    // Sub-pixel refinement by score centroid.
    for (auto& p : chosen) {
        double sw = 0, sx = 0, sy = 0;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                int nx = p.x + dx, ny = p.y + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                double s = score[std::size_t(ny) * w + nx];
                double weight = s * s;
                sw += weight; sx += weight * nx; sy += weight * ny;
            }
        out.push_back(sw > 0 ? PointD{sx / sw, sy / sw}
                             : PointD{double(p.x), double(p.y)});
    }
    if (int(out.size()) == expected) {
        // Row-major ordering: cluster by y.
        std::sort(out.begin(), out.end(), [](PointD a, PointD b) {
            return a.y < b.y;
        });
        std::vector<PointD> ordered;
        for (int r = 0; r < rows - 1; ++r) {
            std::vector<PointD> row(out.begin() + r * (cols - 1),
                                    out.begin() + (r + 1) * (cols - 1));
            std::sort(row.begin(), row.end(),
                      [](PointD a, PointD b) { return a.x < b.x; });
            ordered.insert(ordered.end(), row.begin(), row.end());
        }
        return ordered;
    }
    return out;
}

ledvideo::Frame renderDotGrid(int cols, int rows, int cellPx,
                              double dotRadiusFrac) {
    cols = std::clamp(cols, 1, 64);
    rows = std::clamp(rows, 1, 64);
    cellPx = std::clamp(cellPx, 4, 512);
    double radius = cellPx * std::clamp(dotRadiusFrac, 0.05, 0.49);
    ledvideo::Frame out(cols * cellPx, rows * cellPx, {255, 255, 255, 255});
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            double cx = (c + 0.5) * cellPx, cy = (r + 0.5) * cellPx;
            int x0 = int(cx - radius - 1), x1 = int(cx + radius + 1);
            int y0 = int(cy - radius - 1), y1 = int(cy + radius + 1);
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x)
                    if (std::hypot(x + 0.5 - cx, y + 0.5 - cy) <= radius)
                        out.set(x, y, {0, 0, 0, 255});
        }
    return out;
}

std::vector<PointD> detectDotGrid(const ledvideo::Frame& f, int threshold,
                                  int minAreaPx) {
    std::vector<PointD> points;
    if (!f.valid()) return points;
    int t = threshold >= 0 ? threshold : otsu(f);
    for (auto& comp : darkComponents(f, t, std::max(1, minAreaPx))) {
        double aspect = double(comp.bbox.w) / std::max(1, comp.bbox.h);
        if (aspect < 0.5 || aspect > 2.0) continue;
        double fill = double(comp.area) / (comp.bbox.w * comp.bbox.h);
        if (fill < 0.45 || fill > 0.95) continue; // disc-like, not a square
        points.push_back(comp.centroid);
    }
    if (points.size() < 2) return points;
    // Row clustering tolerance from median nearest-neighbour distance.
    std::vector<double> nn;
    for (std::size_t i = 0; i < points.size(); ++i) {
        double best = 1e300;
        for (std::size_t j = 0; j < points.size(); ++j)
            if (i != j)
                best = std::min(best, std::hypot(points[i].x - points[j].x,
                                                 points[i].y - points[j].y));
        nn.push_back(best);
    }
    std::sort(nn.begin(), nn.end());
    double tol = std::max(3.0, nn[nn.size() / 2] * 0.45);
    std::sort(points.begin(), points.end(),
              [](PointD a, PointD b) { return a.y < b.y; });
    std::vector<PointD> ordered;
    std::size_t i = 0;
    while (i < points.size()) {
        std::size_t j = i;
        while (j < points.size() && points[j].y - points[i].y <= tol) j++;
        std::vector<PointD> row(points.begin() + i, points.begin() + j);
        std::sort(row.begin(), row.end(),
                  [](PointD a, PointD b) { return a.x < b.x; });
        ordered.insert(ordered.end(), row.begin(), row.end());
        i = j;
    }
    return ordered;
}

// ---- plan --------------------------------------------------------------------------------------------
std::string CalibrationPlan::serialize() const {
    std::string ids;
    for (std::size_t i = 0; i < suggestedIds.size(); ++i) {
        if (i) ids += ',';
        ids += std::to_string(suggestedIds[i]);
    }
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "calplan cell=%d count=%d ids=%s checker=%dx%d@%d "
                  "coverage=%.4f conf=%.3f",
                  suggestedMarkerCellPx, suggestedMarkerCount,
                  ids.empty() ? "-" : ids.c_str(), checkerCols, checkerRows,
                  checkerCellPx, coverage01, confidence01);
    return buf;
}
std::optional<CalibrationPlan> CalibrationPlan::parse(const std::string& text) {
    CalibrationPlan p;
    char ids[256] = {};
    if (std::sscanf(text.c_str(),
                    "calplan cell=%d count=%d ids=%255s checker=%dx%d@%d "
                    "coverage=%lf conf=%lf",
                    &p.suggestedMarkerCellPx, &p.suggestedMarkerCount, ids,
                    &p.checkerCols, &p.checkerRows, &p.checkerCellPx,
                    &p.coverage01, &p.confidence01) != 8)
        return std::nullopt;
    std::string idText = ids;
    if (idText != "-") {
        std::size_t pos = 0;
        while (pos < idText.size()) {
            int id = -1, consumed = 0;
            if (std::sscanf(idText.c_str() + pos, "%d%n", &id, &consumed) != 1 ||
                id < 0 || id > kMarkerMaxId)
                return std::nullopt;
            p.suggestedIds.push_back(id);
            pos += consumed;
            if (pos < idText.size()) {
                if (idText[pos] != ',') return std::nullopt;
                pos++;
            }
        }
    }
    return p;
}

CalibrationPlan suggestCalibrationPlan(const ledvideo::Frame& f, int markerCount) {
    CalibrationPlan plan;
    if (!f.valid()) { plan.reason = "invalid frame"; return plan; }
    markerCount = std::clamp(markerCount, 1, 64);
    int minDim = std::min(f.width(), f.height());
    plan.suggestedMarkerCellPx = std::clamp(minDim / 24, 6, 64);
    plan.suggestedMarkerCount = markerCount;
    for (int dist = 6; dist >= 2 && int(plan.suggestedIds.size()) < markerCount;
         --dist)
        plan.suggestedIds = selectMarkerIds(dist, markerCount);
    plan.checkerCols = 9;
    plan.checkerRows = 6;
    plan.checkerCellPx = std::clamp(minDim / 12, 8, 128);
    double markerArea = std::pow(6.0 * plan.suggestedMarkerCellPx, 2) *
                        markerCount;
    double checkerArea = double(plan.checkerCols * plan.checkerCellPx) *
                         (plan.checkerRows * plan.checkerCellPx);
    plan.coverage01 = std::clamp(
        std::max(markerArea, checkerArea) / double(f.pixelCount()), 0.0, 1.0);
    plan.confidence01 = minDim >= 240 ? 0.9 : 0.55;
    plan.reason = "marker/checker sizes scaled to the smaller canvas dimension";
    return plan;
}

} // namespace lumen::media13
