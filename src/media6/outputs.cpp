#include "lumen/media6/outputs.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <utility>

namespace lumen::media6 {
namespace {
double clampd(double v, double lo, double hi) { return std::clamp(v, lo, hi); }
}

std::string toString(Chroma6 c) {
    switch (c) {
        case Chroma6::Rgb444: return "4:4:4";
        case Chroma6::Ycbcr422: return "4:2:2";
        case Chroma6::Ycbcr420: return "4:2:0";
    }
    return "4:4:4";
}
std::optional<Chroma6> chroma6FromString(const std::string& s) {
    if (s == "4:4:4" || s == "rgb") return Chroma6::Rgb444;
    if (s == "4:2:2") return Chroma6::Ycbcr422;
    if (s == "4:2:0") return Chroma6::Ycbcr420;
    return std::nullopt;
}
double bitsPerPixel(Chroma6 c, int bitDepth) {
    double samples = c == Chroma6::Rgb444 ? 3 : c == Chroma6::Ycbcr422 ? 2 : 1.5;
    return samples * bitDepth;
}
std::vector<std::string> DisplayMode::validate() const {
    std::vector<std::string> e;
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
        e.push_back("resolution out of range");
    if (refreshHz <= 0 || refreshHz > 480) e.push_back("refreshHz out of range");
    if (bitDepth != 8 && bitDepth != 10 && bitDepth != 12)
        e.push_back("bitDepth must be 8/10/12");
    return e;
}
std::string DisplayMode::name() const {
    char buf[64];
    double r = refreshHz;
    if (std::abs(r - std::round(r)) < 1e-9)
        std::snprintf(buf, sizeof buf, "%dx%d%c%d", width, height,
                      interlaced ? 'i' : 'p', int(std::round(r)));
    else
        std::snprintf(buf, sizeof buf, "%dx%d%c%.2f", width, height,
                      interlaced ? 'i' : 'p', r);
    return buf;
}
std::vector<DisplayMode> commonModes() {
    std::vector<DisplayMode> out;
    for (auto [w, h] : {std::pair{1280, 720}, {1920, 1080}, {2560, 1440},
                        {3840, 2160}, {7680, 4320}})
        for (double hz : {24.0, 25.0, 30.0, 50.0, 60.0, 120.0}) {
            DisplayMode m;
            m.width = w; m.height = h; m.refreshHz = hz;
            out.push_back(m);
        }
    return out;
}
ModeTiming estimateTiming(const DisplayMode& m) {
    ModeTiming t;
    t.hBlank = 160;  // CVT reduced blanking
    t.hTotal = m.width + t.hBlank;
    // Vertical blank: at least 460us, at least 8 lines (iterate, since the
    // line period depends on the total).
    double vBlank = 8;
    for (int i = 0; i < 8; ++i) {
        double vTotal = m.height + vBlank;
        double frameUs = 1e6 / std::max(1.0, m.refreshHz);
        double lineUs = frameUs / vTotal;
        vBlank = std::max(8.0, std::ceil(460.0 / lineUs));
    }
    t.vBlank = int(vBlank);
    t.vTotal = m.height + t.vBlank;
    t.pixelClockMHz = double(t.hTotal) * t.vTotal * m.refreshHz / 1e6;
    return t;
}
std::string toString(LinkKind k) {
    switch (k) {
        case LinkKind::Hdmi20: return "hdmi-2.0";
        case LinkKind::Hdmi21: return "hdmi-2.1";
        case LinkKind::DpHbr2: return "dp-hbr2";
        case LinkKind::DpHbr3: return "dp-hbr3";
        case LinkKind::DpUhbr10: return "dp-uhbr10";
        case LinkKind::DpUhbr135: return "dp-uhbr13.5";
    }
    return "hdmi-2.0";
}
std::optional<LinkKind> linkKindFromString(const std::string& s) {
    if (s == "hdmi-2.0") return LinkKind::Hdmi20;
    if (s == "hdmi-2.1") return LinkKind::Hdmi21;
    if (s == "dp-hbr2") return LinkKind::DpHbr2;
    if (s == "dp-hbr3") return LinkKind::DpHbr3;
    if (s == "dp-uhbr10") return LinkKind::DpUhbr10;
    if (s == "dp-uhbr13.5") return LinkKind::DpUhbr135;
    return std::nullopt;
}
double linkCapacityGbps(LinkKind k) {
    // Usable data rate: HDMI 2.0 18Gbps TMDS (8b/10b), HDMI 2.1 48Gbps
    // FRL (16b/18b), DP HBR2/HBR3 4 lanes 8b/10b, UHBR 128b/132b.
    switch (k) {
        case LinkKind::Hdmi20: return 14.40;
        case LinkKind::Hdmi21: return 42.67;
        case LinkKind::DpHbr2: return 17.28;
        case LinkKind::DpHbr3: return 25.92;
        case LinkKind::DpUhbr10: return 38.69;
        case LinkKind::DpUhbr135: return 52.22;
    }
    return 0;
}
LinkCheck checkLink(const DisplayMode& m, LinkKind k) {
    LinkCheck c;
    c.capacityGbps = linkCapacityGbps(k);
    ModeTiming t = estimateTiming(m);
    c.requiredGbps = t.pixelClockMHz * bitsPerPixel(m.chroma, m.bitDepth) / 1000.0;
    c.fits = c.requiredGbps <= c.capacityGbps + 1e-9;
    c.headroom01 = c.capacityGbps > 0
                       ? clampd(1 - c.requiredGbps / c.capacityGbps, -1, 1) : 0;
    c.dscRecommended = !c.fits && c.requiredGbps / 3.0 <= c.capacityGbps;
    if (!c.fits) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s needs %.2f Gbps, %s carries %.2f Gbps%s",
                      m.name().c_str(), c.requiredGbps, toString(k).c_str(),
                      c.capacityGbps, c.dscRecommended ? " (fits with DSC)" : "");
        c.warnings.push_back(buf);
    } else if (c.headroom01 < 0.05) {
        c.warnings.push_back("link headroom under 5%");
    }
    if (m.hdr && m.bitDepth < 10) c.warnings.push_back("HDR with 8-bit depth bands");
    return c;
}
std::optional<DisplayMode> suggestMode(const std::vector<DisplayMode>& modes,
                                       LinkKind k, int minWidth, int minHeight,
                                       double minRefreshHz) {
    std::optional<DisplayMode> best;
    for (auto& m : modes) {
        if (m.width < minWidth || m.height < minHeight ||
            m.refreshHz < minRefreshHz || !m.validate().empty())
            continue;
        if (!checkLink(m, k).fits) continue;
        if (!best) { best = m; continue; }
        double px = double(m.width) * m.height, bpx = double(best->width) * best->height;
        if (px > bpx || (px == bpx && m.refreshHz > best->refreshHz) ||
            (px == bpx && m.refreshHz == best->refreshHz &&
             m.bitDepth > best->bitDepth))
            best = m;
    }
    return best;
}

// ---- canvas ---------------------------------------------------------------------
std::vector<std::string> CanvasSlice::validate() const {
    std::vector<std::string> e;
    if (id.empty()) e.push_back("slice id empty");
    if (outputId.empty()) e.push_back("slice outputId empty");
    if (dst.w <= 0 || dst.h <= 0) e.push_back("slice dst empty");
    if (src.u1 <= src.u0 || src.v1 <= src.v0) e.push_back("slice src empty/inverted");
    if (rotationDeg != 0 && rotationDeg != 90 && rotationDeg != 180 &&
        rotationDeg != 270)
        e.push_back("rotationDeg must be 0/90/180/270");
    if (featherPx < 0) e.push_back("featherPx negative");
    return e;
}
std::vector<std::string> Canvas::validate() const {
    std::vector<std::string> e;
    if (width <= 0 || height <= 0) e.push_back("canvas size invalid");
    std::set<std::string> ids;
    for (auto& s : slices) {
        for (auto& m : s.validate()) e.push_back(s.id + ": " + m);
        if (!ids.insert(s.id).second) e.push_back("duplicate slice id " + s.id);
    }
    return e;
}
namespace {
struct Cell { double u0, v0, u1, v1; bool covered; };
std::vector<Cell> compressionCells(const Canvas& c) {
    std::vector<double> xs{0, 1}, ys{0, 1};
    struct R { double u0, v0, u1, v1; };
    std::vector<R> rects;
    for (auto& s : c.slices) {
        if (!s.enabled) continue;
        R r{clampd(s.src.u0, 0, 1), clampd(s.src.v0, 0, 1),
            clampd(s.src.u1, 0, 1), clampd(s.src.v1, 0, 1)};
        if (r.u1 <= r.u0 || r.v1 <= r.v0) continue;
        rects.push_back(r);
        xs.push_back(r.u0); xs.push_back(r.u1);
        ys.push_back(r.v0); ys.push_back(r.v1);
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    std::vector<Cell> cells;
    for (std::size_t j = 0; j + 1 < ys.size(); ++j)
        for (std::size_t i = 0; i + 1 < xs.size(); ++i) {
            double cu = (xs[i] + xs[i + 1]) / 2, cv = (ys[j] + ys[j + 1]) / 2;
            bool cov = false;
            for (auto& r : rects)
                if (cu >= r.u0 && cu < r.u1 && cv >= r.v0 && cv < r.v1) cov = true;
            cells.push_back({xs[i], ys[j], xs[i + 1], ys[j + 1], cov});
        }
    return cells;
}
} // namespace
double Canvas::coverage01() const {
    double area = 0;
    for (auto& cell : compressionCells(*this))
        if (cell.covered) area += (cell.u1 - cell.u0) * (cell.v1 - cell.v0);
    return clampd(area, 0, 1);
}
std::vector<ledvideo::RectF> Canvas::gapRects() const {
    std::vector<ledvideo::RectF> out;
    for (auto& cell : compressionCells(*this))
        if (!cell.covered) out.push_back({cell.u0, cell.v0, cell.u1, cell.v1});
    return out;
}
const CanvasSlice* Canvas::sliceAt(double u, double v) const {
    for (auto& s : slices)
        if (s.enabled && u >= s.src.u0 && u < s.src.u1 && v >= s.src.v0 &&
            v < s.src.v1)
            return &s;
    return nullptr;
}
std::vector<std::string> Canvas::outputIds() const {
    std::set<std::string> ids;
    for (auto& s : slices) if (s.enabled) ids.insert(s.outputId);
    return {ids.begin(), ids.end()};
}
double featherWeight(const CanvasSlice& s, int x, int y) {
    if (x < s.dst.x || x >= s.dst.x + s.dst.w || y < s.dst.y ||
        y >= s.dst.y + s.dst.h)
        return 0;
    if (s.featherPx <= 0) return 1;
    double d = std::min({x - s.dst.x + 0.5, s.dst.x + s.dst.w - x - 0.5,
                         y - s.dst.y + 0.5, s.dst.y + s.dst.h - y - 0.5});
    return clampd(d / s.featherPx, 0, 1);
}
ledvideo::Frame renderOutput(const ledvideo::Frame& canvas, const Canvas& c,
                             const std::string& outputId, int outWidth,
                             int outHeight) {
    ledvideo::Frame out(outWidth, outHeight, {0, 0, 0, 255});
    if (!canvas.valid() || !out.valid()) return out;
    for (auto& s : c.slices) {
        if (!s.enabled || s.outputId != outputId) continue;
        for (int y = s.dst.y; y < s.dst.y + s.dst.h; ++y)
            for (int x = s.dst.x; x < s.dst.x + s.dst.w; ++x) {
                if (x < 0 || y < 0 || x >= outWidth || y >= outHeight) continue;
                double lu = (x - s.dst.x + 0.5) / s.dst.w;
                double lv = (y - s.dst.y + 0.5) / s.dst.h;
                double ru = lu, rv = lv;
                switch (s.rotationDeg) {  // output -> source local coords
                    case 90: ru = lv; rv = 1 - lu; break;
                    case 180: ru = 1 - lu; rv = 1 - lv; break;
                    case 270: ru = 1 - lv; rv = lu; break;
                    default: break;
                }
                if (s.flipH) ru = 1 - ru;
                if (s.flipV) rv = 1 - rv;
                double u = s.src.u0 + ru * (s.src.u1 - s.src.u0);
                double v = s.src.v0 + rv * (s.src.v1 - s.src.v0);
                auto px = canvas.sampleUv(clampd(u, 0, 1), clampd(v, 0, 1),
                                          ledvideo::SampleMode::Nearest);
                double w = featherWeight(s, x, y);
                auto cur = out.at(x, y).value_or(ledvideo::Pixel{});
                auto mix = [&](std::uint8_t a, std::uint8_t b) {
                    return std::uint8_t(std::lround(a + (b - a) * w));
                };
                out.set(x, y, {mix(cur.r, px.r), mix(cur.g, px.g),
                               mix(cur.b, px.b), 255});
            }
    }
    return out;
}

// ---- pacing -----------------------------------------------------------------------
PacingReport analyzePacing(const std::vector<std::int64_t>& ts, double expectedFps) {
    PacingReport r;
    r.frames = ts.size();
    if (ts.size() < 2 || expectedFps <= 0) return r;
    double expectedMs = 1000.0 / expectedFps;
    std::vector<double> intervals;
    for (std::size_t i = 1; i < ts.size(); ++i)
        intervals.push_back((ts[i] - ts[i - 1]) / 1000.0);
    double sum = 0;
    for (double v : intervals) {
        sum += v;
        r.maxGapMs = std::max(r.maxGapMs, v);
        if (v > 1.5 * expectedMs)
            r.droppedEstimate += std::size_t(std::llround(v / expectedMs)) - 1;
        if (v < 0.25 * expectedMs) ++r.duplicateEstimate;
    }
    r.meanIntervalMs = sum / intervals.size();
    double var = 0;
    for (double v : intervals) var += (v - r.meanIntervalMs) * (v - r.meanIntervalMs);
    r.jitterStdMs = std::sqrt(var / intervals.size());
    double spanSec = (ts.back() - ts.front()) / 1e6;
    r.measuredFps = spanSec > 0 ? (ts.size() - 1) / spanSec : 0;
    r.stable = r.jitterStdMs <= 0.10 * expectedMs && r.droppedEstimate == 0;
    return r;
}
std::int64_t nextVsyncUs(std::int64_t nowUs, double fps, std::int64_t phaseUs) {
    if (fps <= 0) return nowUs;
    double period = 1e6 / fps;
    double rel = (nowUs - phaseUs) / period;
    return phaseUs + std::int64_t(std::ceil(rel - 1e-9) * period);
}
std::int64_t frameIndexAtUs(std::int64_t nowUs, double fps, std::int64_t phaseUs) {
    if (fps <= 0) return 0;
    return std::int64_t(std::floor((nowUs - phaseUs) * fps / 1e6));
}
std::vector<double> outputAlignmentDelaysMs(const std::vector<double>& latencyMs) {
    std::vector<double> out(latencyMs.size(), 0);
    if (latencyMs.empty()) return out;
    double slowest = *std::max_element(latencyMs.begin(), latencyMs.end());
    for (std::size_t i = 0; i < latencyMs.size(); ++i)
        out[i] = std::max(0.0, slowest - latencyMs[i]);
    return out;
}

} // namespace lumen::media6
