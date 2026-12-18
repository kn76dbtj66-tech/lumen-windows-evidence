// LUMEN media17 — autostereograms + lenticular mock (virtual only).
#include "lumen/media17/stereogram.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::media17 {
namespace {
std::uint32_t lcgNext(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}
}  // namespace

std::string stereogramMockDisclaimer() {
    return "mock only: no printer, display, projector or LED output; "
           "geometry is planning maths to verify on real hardware";
}

// ---- depth map ---------------------------------------------------------------------
bool DepthMap::valid() const {
    return width > 0 && height > 0 &&
           depth.size() == std::size_t(width) * std::size_t(height);
}
double DepthMap::at(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= width || y >= height) return 0;
    return depth[std::size_t(y * width + x)];
}
double DepthMap::meanDepth() const {
    if (!valid()) return 0;
    double s = 0;
    for (double d : depth) s += d;
    return s / double(depth.size());
}
double DepthMap::minDepth() const {
    return valid() ? *std::min_element(depth.begin(), depth.end()) : 0;
}
double DepthMap::maxDepth() const {
    return valid() ? *std::max_element(depth.begin(), depth.end()) : 0;
}

DepthMap depthFromLuminance(const ledvideo::Frame& frame, bool invert) {
    if (!frame.valid()) return {};
    DepthMap m;
    m.width = frame.width();
    m.height = frame.height();
    m.depth.resize(frame.pixelCount());
    for (std::size_t i = 0; i < m.depth.size(); ++i) {
        double l = frame.pixels()[i].luminance();
        m.depth[i] = invert ? 1.0 - l : l;
    }
    return m;
}

std::string toString(DepthShape s) {
    switch (s) {
        case DepthShape::Disc: return "disc";
        case DepthShape::Sphere: return "sphere";
        case DepthShape::Box: return "box";
        case DepthShape::Pyramid: return "pyramid";
        case DepthShape::Ring: return "ring";
    }
    return "disc";
}
std::optional<DepthShape> depthShapeFromString(const std::string& s) {
    if (s == "disc") return DepthShape::Disc;
    if (s == "sphere") return DepthShape::Sphere;
    if (s == "box") return DepthShape::Box;
    if (s == "pyramid") return DepthShape::Pyramid;
    if (s == "ring") return DepthShape::Ring;
    return std::nullopt;
}

DepthMap makeDepthShape(int width, int height, DepthShape shape,
                        double background, double foreground) {
    if (width < 4 || height < 4) return {};
    background = std::clamp(background, 0.0, 1.0);
    foreground = std::clamp(foreground, 0.0, 1.0);
    DepthMap m;
    m.width = width;
    m.height = height;
    m.depth.assign(std::size_t(width * height), background);
    double cx = (width - 1) / 2.0, cy = (height - 1) / 2.0;
    double rx = width * 0.30, ry = height * 0.30;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            double nx = (x - cx) / rx, ny = (y - cy) / ry;
            double r2 = nx * nx + ny * ny;
            double t = -1;  // -1 = background
            switch (shape) {
                case DepthShape::Disc:
                    if (r2 <= 1) t = 1;
                    break;
                case DepthShape::Sphere:
                    if (r2 <= 1) t = std::sqrt(1 - r2);
                    break;
                case DepthShape::Box:
                    if (std::abs(nx) <= 1 && std::abs(ny) <= 1) t = 1;
                    break;
                case DepthShape::Pyramid: {
                    double d = std::max(std::abs(nx), std::abs(ny));
                    if (d <= 1) t = 1 - d;
                    break;
                }
                case DepthShape::Ring:
                    if (r2 <= 1 && r2 >= 0.36) t = 1;
                    break;
            }
            if (t >= 0)
                m.depth[std::size_t(y * width + x)] =
                    background + (foreground - background) * t;
        }
    return m;
}

// ---- autostereogram -------------------------------------------------------------------
std::vector<std::string> StereogramOptions::validate() const {
    std::vector<std::string> issues;
    if (eyeSeparationPx < 16 || eyeSeparationPx > 1024)
        issues.push_back("eyeSeparationPx outside 16..1024");
    if (depthFactor <= 0 || depthFactor > 0.9)
        issues.push_back("depthFactor outside 0..0.9");
    return issues;
}
int StereogramOptions::periodForDepth(double depth) const {
    double d = std::clamp(depth, 0.0, 1.0);
    int p = int(std::lround(eyeSeparationPx * (1.0 - depthFactor * d)));
    return std::max(4, p);
}
double StereogramOptions::depthForPeriod(int periodPx) const {
    if (eyeSeparationPx <= 0 || depthFactor <= 0) return 0;
    return std::clamp((1.0 - double(periodPx) / eyeSeparationPx) / depthFactor,
                      0.0, 1.0);
}

ledvideo::Frame generateAutostereogram(const DepthMap& depth,
                                       const StereogramOptions& o,
                                       const ledvideo::Frame* pattern) {
    if (!depth.valid() || !o.validate().empty()) return {};
    if (depth.width <= o.eyeSeparationPx) return {};
    if (pattern && !pattern->valid()) return {};
    const int w = depth.width, h = depth.height;
    ledvideo::Frame out(w, h);
    std::uint32_t s = o.seed ? o.seed : 1;
    const int strip = o.eyeSeparationPx;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            ledvideo::Pixel p;
            if (x < strip) {
                if (pattern) {
                    p = *pattern->at(x % pattern->width(),
                                     y % pattern->height());
                } else if (o.colourDots) {
                    p = {std::uint8_t(lcgNext(s) & 0xff),
                         std::uint8_t(lcgNext(s) & 0xff),
                         std::uint8_t(lcgNext(s) & 0xff), 255};
                } else {
                    auto v = std::uint8_t(lcgNext(s) & 0xff);
                    p = {v, v, v, 255};
                }
            } else {
                int period = o.periodForDepth(depth.at(x, y));
                p = *out.at(x - period, y);
            }
            out.set(x, y, p);
        }
    }
    return out;
}

ShiftEstimate estimateLocalShift(const ledvideo::Frame& frame,
                                 ledvideo::RectI region, int minShift,
                                 int maxShift) {
    ShiftEstimate est;
    if (!frame.valid() || minShift < 1 || maxShift < minShift) return est;
    int x0 = std::max(0, region.x), y0 = std::max(0, region.y);
    int x1 = std::min(frame.width(), region.x + region.w);
    int y1 = std::min(frame.height(), region.y + region.h);
    if (x1 - x0 <= maxShift || y1 <= y0) return est;
    double best = 1e30, second = 1e30;
    int bestShift = 0;
    for (int shift = minShift; shift <= maxShift; ++shift) {
        double sum = 0;
        std::size_t n = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0 + shift; x < x1; ++x) {
                auto a = *frame.at(x, y), b = *frame.at(x - shift, y);
                sum += std::abs(int(a.r) - b.r) + std::abs(int(a.g) - b.g) +
                       std::abs(int(a.b) - b.b);
                ++n;
            }
        double mean = n ? sum / double(n) / 3.0 : 1e30;
        if (mean < best) {
            second = best;
            best = mean;
            bestShift = shift;
        } else if (mean < second) {
            second = mean;
        }
    }
    est.shiftPx = bestShift;
    est.meanAbsDiff = best;
    est.confidence =
        second > 1e-9 ? std::clamp(1.0 - best / second, 0.0, 1.0) : 0;
    est.valid = true;
    return est;
}

// ---- lenticular -------------------------------------------------------------------------
std::vector<std::string> LenticularOptions::validate() const {
    std::vector<std::string> issues;
    if (lensesPerInch <= 0 || lensesPerInch > 500)
        issues.push_back("lensesPerInch outside 0..500");
    if (printDpi <= 0 || printDpi > 9600)
        issues.push_back("printDpi outside 0..9600");
    if (viewingDistanceMm <= 0)
        issues.push_back("viewingDistanceMm must be positive");
    if (misalignmentPx < 0) issues.push_back("misalignmentPx negative");
    if (issues.empty() && pixelsPerLens() < 2)
        issues.push_back("pixelsPerLens < 2: raise dpi or lower LPI");
    return issues;
}
double LenticularOptions::lensPitchMm() const {
    return lensesPerInch > 0 ? 25.4 / lensesPerInch : 0;
}
double LenticularOptions::pixelsPerLens() const {
    return lensesPerInch > 0 ? printDpi / lensesPerInch : 0;
}
double LenticularOptions::stripWidthPx(int views) const {
    return views > 0 ? pixelsPerLens() / views : 0;
}
double LenticularOptions::viewAngleDeg(int views) const {
    if (views < 1 || viewingDistanceMm <= 0) return 0;
    double stripMm = lensPitchMm() / views;
    return 2.0 * std::atan((stripMm / 2) / viewingDistanceMm) * 180.0 /
           3.14159265358979323846;
}
double LenticularOptions::crosstalk(int views) const {
    double strip = stripWidthPx(views);
    if (strip <= 0) return 1;
    return std::clamp(misalignmentPx / strip, 0.0, 1.0);
}

namespace {
// View owning output column x: position inside its lens, scaled to views.
int viewForColumn(int x, int viewCount, double pixelsPerLens) {
    double posInLens = std::fmod(double(x), pixelsPerLens);
    int v = int(posInLens / pixelsPerLens * viewCount);
    return std::clamp(v, 0, viewCount - 1);
}
}  // namespace

ledvideo::Frame interlaceLenticular(const std::vector<ledvideo::Frame>& views,
                                    const LenticularOptions& o) {
    if (views.empty() || !o.validate().empty()) return {};
    const int w = views[0].width(), h = views[0].height();
    for (auto& v : views)
        if (!v.valid() || v.width() != w || v.height() != h) return {};
    ledvideo::Frame out(w, h);
    double ppl = o.pixelsPerLens();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int v = viewForColumn(x, int(views.size()), ppl);
            out.set(x, y, *views[std::size_t(v)].at(x, y));
        }
    return out;
}

ledvideo::Frame deinterlaceLenticular(const ledvideo::Frame& interlaced,
                                      int viewIndex, int viewCount,
                                      const LenticularOptions& o) {
    if (!interlaced.valid() || viewCount < 1 || viewIndex < 0 ||
        viewIndex >= viewCount || !o.validate().empty())
        return {};
    const int w = interlaced.width(), h = interlaced.height();
    ledvideo::Frame out(w, h);
    double ppl = o.pixelsPerLens();
    // Nearest column belonging to this view (search outward, wrap-safe).
    std::vector<int> sourceColumn(std::size_t(w), -1);
    for (int x = 0; x < w; ++x) {
        if (viewForColumn(x, viewCount, ppl) == viewIndex) {
            sourceColumn[std::size_t(x)] = x;
            continue;
        }
        for (int d = 1; d < w; ++d) {
            if (x - d >= 0 &&
                viewForColumn(x - d, viewCount, ppl) == viewIndex) {
                sourceColumn[std::size_t(x)] = x - d;
                break;
            }
            if (x + d < w &&
                viewForColumn(x + d, viewCount, ppl) == viewIndex) {
                sourceColumn[std::size_t(x)] = x + d;
                break;
            }
        }
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int sx = sourceColumn[std::size_t(x)];
            out.set(x, y, sx >= 0 ? *interlaced.at(sx, y)
                                  : ledvideo::Pixel{0, 0, 0, 255});
        }
    return out;
}

// ---- plan -----------------------------------------------------------------------------------
std::vector<std::string> StereogramPlan::validate() const {
    std::vector<std::string> issues;
    StereogramOptions o;
    o.eyeSeparationPx = eyeSeparationPx;
    o.depthFactor = depthFactor;
    for (auto& i : o.validate()) issues.push_back(i);
    if (lenticularViews < 0 || lenticularViews > 32)
        issues.push_back("lenticularViews outside 0..32");
    if (lensesPerInch <= 0 || lensesPerInch > 500)
        issues.push_back("lensesPerInch outside 0..500");
    if (predictedCrosstalk < 0 || predictedCrosstalk > 1)
        issues.push_back("predictedCrosstalk outside 0..1");
    return issues;
}
std::string StereogramPlan::serialize() const {
    std::ostringstream out;
    out << "media17-stereogram-plan/1 eyeSep=" << eyeSeparationPx
        << " depthFactor=" << depthFactor << " views=" << lenticularViews
        << " lpi=" << lensesPerInch << " crosstalk=" << predictedCrosstalk;
    return out.str();
}
std::optional<StereogramPlan> StereogramPlan::parse(const std::string& text) {
    std::istringstream in(text);
    std::string magic, tok;
    if (!(in >> magic) || magic != "media17-stereogram-plan/1")
        return std::nullopt;
    StereogramPlan p;
    bool haveEye = false;
    try {
        while (in >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos) return std::nullopt;
            std::string key = tok.substr(0, eq), val = tok.substr(eq + 1);
            if (key == "eyeSep") {
                p.eyeSeparationPx = std::stoi(val);
                haveEye = true;
            } else if (key == "depthFactor") {
                p.depthFactor = std::stod(val);
            } else if (key == "views") {
                p.lenticularViews = std::stoi(val);
            } else if (key == "lpi") {
                p.lensesPerInch = std::stod(val);
            } else if (key == "crosstalk") {
                p.predictedCrosstalk = std::stod(val);
            } else {
                return std::nullopt;
            }
        }
    } catch (...) {
        return std::nullopt;
    }
    if (!haveEye || !p.validate().empty()) return std::nullopt;
    return p;
}
StereogramPlan suggestStereogramPlan(const DepthMap& depth,
                                     int lenticularViews) {
    StereogramPlan p;
    p.lenticularViews = std::clamp(lenticularViews, 0, 32);
    if (!depth.valid()) {
        p.rationale = "invalid depth map: defaults kept (suggest-only)";
        return p;
    }
    p.eyeSeparationPx = std::clamp(depth.width / 8, 32, 160);
    double range = depth.maxDepth() - depth.minDepth();
    p.depthFactor = range > 0.7 ? 0.28 : 0.38;
    if (p.lenticularViews > 0) {
        LenticularOptions o;
        o.lensesPerInch = p.lensesPerInch;
        o.misalignmentPx = 0.5;  // half-pixel registration assumption
        p.predictedCrosstalk = o.crosstalk(p.lenticularViews);
    }
    p.rationale =
        "eye separation ~width/8; gentler depth factor for deep scenes; "
        "crosstalk assumes half-pixel misregistration (mock, suggest-only)";
    return p;
}

}  // namespace lumen::media17
