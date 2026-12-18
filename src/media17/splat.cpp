// LUMEN media17 — 2D Gaussian splatting (CPU mock renderer, virtual only).
#include "lumen/media17/splat.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::media17 {
namespace {
constexpr double kPi = 3.14159265358979323846;
std::uint8_t clampByte(double v01) {
    return std::uint8_t(std::clamp(std::lround(v01 * 255.0), 0L, 255L));
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
}  // namespace

// ---- splat basics ----------------------------------------------------------------------
std::vector<std::string> Splat2D::validate() const {
    std::vector<std::string> issues;
    if (!std::isfinite(x) || !std::isfinite(y))
        issues.push_back("centre not finite");
    if (scaleX <= 0 || scaleY <= 0 || scaleX > 4096 || scaleY > 4096)
        issues.push_back("scale outside 0..4096");
    if (opacity < 0 || opacity > 1) issues.push_back("opacity outside 0..1");
    if (r < 0 || r > 1 || g < 0 || g > 1 || b < 0 || b > 1)
        issues.push_back("colour outside 0..1");
    return issues;
}
double Splat2D::area() const { return kPi * scaleX * scaleY; }
double Splat2D::mahalanobis2(double px, double py) const {
    double th = rotationDeg * kPi / 180.0;
    double dx = px - x, dy = py - y;
    double lx = dx * std::cos(th) + dy * std::sin(th);
    double ly = -dx * std::sin(th) + dy * std::cos(th);
    double nx = lx / scaleX, ny = ly / scaleY;
    return nx * nx + ny * ny;
}
double Splat2D::weightAt(double px, double py) const {
    double m2 = mahalanobis2(px, py);
    if (m2 > 9.0) return 0;
    return opacity * std::exp(-0.5 * m2);
}
ledvideo::RectI Splat2D::bounds(int w, int h) const {
    double th = rotationDeg * kPi / 180.0;
    double c = std::cos(th), s = std::sin(th);
    // Half extents of the rotated 3-sigma ellipse.
    double ex = 3.0 * std::sqrt((scaleX * c) * (scaleX * c) +
                                (scaleY * s) * (scaleY * s));
    double ey = 3.0 * std::sqrt((scaleX * s) * (scaleX * s) +
                                (scaleY * c) * (scaleY * c));
    int x0 = std::max(0, int(std::floor(x - ex)));
    int y0 = std::max(0, int(std::floor(y - ey)));
    int x1 = std::min(w - 1, int(std::ceil(x + ex)));
    int y1 = std::min(h - 1, int(std::ceil(y + ey)));
    if (x1 < x0 || y1 < y0) return {0, 0, 0, 0};
    return {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

bool SplatScene::valid() const {
    if (width <= 0 || height <= 0) return false;
    for (auto& s : splats)
        if (!s.validate().empty()) return false;
    return true;
}
double SplatScene::meanOpacity() const {
    if (splats.empty()) return 0;
    double sum = 0;
    for (auto& s : splats) sum += s.opacity;
    return sum / double(splats.size());
}
double SplatScene::totalArea() const {
    double sum = 0;
    for (auto& s : splats) sum += s.area();
    return sum;
}
std::size_t SplatScene::estimatedBytes() const {
    return 32 + splats.size() * 9 * sizeof(float);
}
std::string SplatScene::serialize() const {
    std::ostringstream out;
    out << "media17-splats/1 w=" << width << " h=" << height
        << " bg=" << int(background.r) << "," << int(background.g) << ","
        << int(background.b) << "," << int(background.a)
        << " count=" << splats.size() << "\n";
    out << std::fixed << std::setprecision(5);
    for (auto& s : splats)
        out << "splat " << s.x << ' ' << s.y << ' ' << s.scaleX << ' '
            << s.scaleY << ' ' << s.rotationDeg << ' ' << s.r << ' ' << s.g
            << ' ' << s.b << ' ' << s.opacity << "\n";
    return out.str();
}
std::optional<SplatScene> SplatScene::parse(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line)) return std::nullopt;
    std::istringstream head(line);
    std::string magic, tok;
    if (!(head >> magic) || magic != "media17-splats/1") return std::nullopt;
    SplatScene scene;
    std::size_t count = 0;
    bool haveW = false, haveH = false, haveCount = false;
    try {
        while (head >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos) return std::nullopt;
            std::string key = tok.substr(0, eq), val = tok.substr(eq + 1);
            if (key == "w") {
                scene.width = std::stoi(val);
                haveW = true;
            } else if (key == "h") {
                scene.height = std::stoi(val);
                haveH = true;
            } else if (key == "count") {
                count = std::size_t(std::stoul(val));
                haveCount = true;
            } else if (key == "bg") {
                std::istringstream bg(val);
                std::string part;
                int vals[4], n = 0;
                while (std::getline(bg, part, ',') && n < 4)
                    vals[n++] = std::stoi(part);
                if (n != 4) return std::nullopt;
                for (int v : vals)
                    if (v < 0 || v > 255) return std::nullopt;
                scene.background = {std::uint8_t(vals[0]),
                                    std::uint8_t(vals[1]),
                                    std::uint8_t(vals[2]),
                                    std::uint8_t(vals[3])};
            } else {
                return std::nullopt;
            }
        }
        if (!haveW || !haveH || !haveCount) return std::nullopt;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            std::istringstream ls(line);
            std::string tag;
            Splat2D s;
            if (!(ls >> tag) || tag != "splat") return std::nullopt;
            if (!(ls >> s.x >> s.y >> s.scaleX >> s.scaleY >> s.rotationDeg >>
                  s.r >> s.g >> s.b >> s.opacity))
                return std::nullopt;
            scene.splats.push_back(s);
        }
    } catch (...) {
        return std::nullopt;
    }
    if (scene.splats.size() != count || !scene.valid()) return std::nullopt;
    return scene;
}

// ---- rendering ----------------------------------------------------------------------------
namespace {
std::vector<double> renderFloat(const SplatScene& scene) {
    const int w = scene.width, h = scene.height;
    std::vector<double> buf(std::size_t(w * h) * 3);
    for (int i = 0; i < w * h; ++i) {
        buf[std::size_t(i * 3)] = scene.background.r / 255.0;
        buf[std::size_t(i * 3 + 1)] = scene.background.g / 255.0;
        buf[std::size_t(i * 3 + 2)] = scene.background.b / 255.0;
    }
    for (auto& s : scene.splats) {
        auto b = s.bounds(w, h);
        for (int y = b.y; y < b.y + b.h; ++y)
            for (int x = b.x; x < b.x + b.w; ++x) {
                double a = s.weightAt(x, y);
                if (a <= 0) continue;
                std::size_t i = std::size_t(y * w + x) * 3;
                buf[i] = s.r * a + buf[i] * (1 - a);
                buf[i + 1] = s.g * a + buf[i + 1] * (1 - a);
                buf[i + 2] = s.b * a + buf[i + 2] * (1 - a);
            }
    }
    return buf;
}
}  // namespace

ledvideo::Frame renderSplats(const SplatScene& scene) {
    if (!scene.valid()) return {};
    const int w = scene.width, h = scene.height;
    std::vector<double> buf = renderFloat(scene);
    ledvideo::Frame out(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::size_t i = std::size_t(y * w + x) * 3;
            out.set(x, y,
                    {clampByte(buf[i]), clampByte(buf[i + 1]),
                     clampByte(buf[i + 2]), scene.background.a});
        }
    return out;
}

double TileBinning::meanPerTile() const {
    return splatsPerTile.empty()
               ? 0
               : double(totalTouches) / double(splatsPerTile.size());
}
TileBinning binSplats(const SplatScene& scene, int tileSize) {
    TileBinning bin;
    if (!scene.valid() || tileSize < 1) return bin;
    bin.tileSize = tileSize;
    bin.tilesX = (scene.width + tileSize - 1) / tileSize;
    bin.tilesY = (scene.height + tileSize - 1) / tileSize;
    bin.splatsPerTile.assign(std::size_t(bin.tilesX * bin.tilesY), 0);
    for (auto& s : scene.splats) {
        auto b = s.bounds(scene.width, scene.height);
        if (b.w <= 0 || b.h <= 0) continue;
        int tx0 = b.x / tileSize, ty0 = b.y / tileSize;
        int tx1 = (b.x + b.w - 1) / tileSize;
        int ty1 = (b.y + b.h - 1) / tileSize;
        for (int ty = ty0; ty <= ty1; ++ty)
            for (int tx = tx0; tx <= tx1; ++tx) {
                int& cell = bin.splatsPerTile[std::size_t(ty * bin.tilesX + tx)];
                ++cell;
                bin.maxPerTile = std::max(bin.maxPerTile, cell);
                ++bin.totalTouches;
            }
    }
    bin.valid = true;
    return bin;
}

double splatSceneMse(const ledvideo::Frame& target, const SplatScene& scene) {
    if (!target.valid() || !scene.valid() || target.width() != scene.width ||
        target.height() != scene.height)
        return -1;
    auto rendered = renderSplats(scene);
    double sum = 0;
    for (std::size_t i = 0; i < target.pixelCount(); ++i) {
        auto a = target.pixels()[i], b = rendered.pixels()[i];
        double dr = (a.r - b.r) / 255.0, dg = (a.g - b.g) / 255.0,
               db = (a.b - b.b) / 255.0;
        sum += dr * dr + dg * dg + db * db;
    }
    return sum / (3.0 * double(target.pixelCount()));
}

// ---- fitting --------------------------------------------------------------------------------
std::vector<std::string> SplatFitOptions::validate() const {
    std::vector<std::string> issues;
    if (splatCount < 1 || splatCount > 65536)
        issues.push_back("splatCount outside 1..65536");
    if (iterations < 0 || iterations > 1000)
        issues.push_back("iterations outside 0..1000");
    return issues;
}

namespace {

SplatScene gridSeed(const ledvideo::Frame& target, int count) {
    SplatScene scene;
    scene.width = target.width();
    scene.height = target.height();
    double mr = 0, mg = 0, mb = 0;
    for (auto& px : target.pixels()) { mr += px.r; mg += px.g; mb += px.b; }
    double npx = double(target.pixelCount());
    scene.background = {std::uint8_t(std::lround(mr / npx)),
                        std::uint8_t(std::lround(mg / npx)),
                        std::uint8_t(std::lround(mb / npx)), 255};
    double aspect = double(target.width()) / target.height();
    int cols = std::max(1, int(std::lround(std::sqrt(count * aspect))));
    int rows = std::max(1, (count + cols - 1) / cols);
    double cellW = double(target.width()) / cols;
    double cellH = double(target.height()) / rows;
    for (int ry = 0; ry < rows && int(scene.splats.size()) < count; ++ry)
        for (int cx = 0; cx < cols && int(scene.splats.size()) < count; ++cx) {
            Splat2D s;
            s.x = (cx + 0.5) * cellW;
            s.y = (ry + 0.5) * cellH;
            s.scaleX = std::max(0.8, cellW * 0.65);
            s.scaleY = std::max(0.8, cellH * 0.65);
            int px = std::clamp(int(s.x), 0, target.width() - 1);
            int py = std::clamp(int(s.y), 0, target.height() - 1);
            auto p = *target.at(px, py);
            s.r = p.r / 255.0;
            s.g = p.g / 255.0;
            s.b = p.b / 255.0;
            s.opacity = 0.95;
            scene.splats.push_back(s);
        }
    return scene;
}

// One refinement round: Gauss-Newton colour update from the actual
// rendered residual. The Jacobian of a splat's colour is its alpha times
// the transmittance of everything painted after it, accumulated in a
// reverse pass; positions move slightly toward the residual centroid.
void emRound(const ledvideo::Frame& target, SplatScene& scene) {
    const int w = target.width(), h = target.height();
    std::vector<double> rendered = renderFloat(scene);
    struct Accum { double den=0,nr=0,ng=0,nb=0,mass=0,mx=0,my=0; };
    std::vector<Accum> acc(scene.splats.size());
    std::vector<double> transmittance(std::size_t(w * h), 1.0);
    for (int idx = int(scene.splats.size()) - 1; idx >= 0; --idx) {
        const auto& s = scene.splats[std::size_t(idx)];
        auto b = s.bounds(w, h);
        Accum& a = acc[std::size_t(idx)];
        for (int y = b.y; y < b.y + b.h; ++y)
            for (int x = b.x; x < b.x + b.w; ++x) {
                double alpha = s.weightAt(x, y);
                if (alpha <= 0) continue;
                std::size_t px = std::size_t(y * w + x);
                double influence = alpha * transmittance[px];
                std::size_t i = px * 3;
                auto p = *target.at(x, y);
                double rr = p.r / 255.0 - rendered[i];
                double rg = p.g / 255.0 - rendered[i + 1];
                double rb = p.b / 255.0 - rendered[i + 2];
                a.den += influence * influence;
                a.nr += influence * rr;
                a.ng += influence * rg;
                a.nb += influence * rb;
                double m = influence *
                           (std::abs(rr) + std::abs(rg) + std::abs(rb));
                a.mass += m; a.mx += m * x; a.my += m * y;
                transmittance[px] *= (1.0 - alpha);
            }
    }
    for (std::size_t idx = 0; idx < scene.splats.size(); ++idx) {
        auto& s = scene.splats[idx];
        const Accum& a = acc[idx];
        if (a.den <= 1e-12) continue;
        const double damp = 0.35;  // Jacobi update: all splats move at once
        s.r = clamp01(s.r + damp * a.nr / a.den);
        s.g = clamp01(s.g + damp * a.ng / a.den);
        s.b = clamp01(s.b + damp * a.nb / a.den);
        if (a.mass > 1e-9) {
            double cx = a.mx / a.mass, cy = a.my / a.mass;
            s.x = std::clamp(s.x + std::clamp(0.05 * (cx - s.x), -0.5, 0.5),
                             0.0, w - 1.0);
            s.y = std::clamp(s.y + std::clamp(0.05 * (cy - s.y), -0.5, 0.5),
                             0.0, h - 1.0);
        }
    }
}

// Split the splat covering the most rendered error into two children
// offset along its major axis. Returns false when nothing can split.
bool splitWorst(const ledvideo::Frame& target, SplatScene& scene) {
    auto rendered = renderSplats(scene);
    const int w = target.width(), h = target.height();
    std::vector<double> err(std::size_t(w * h), 0);
    for (int i = 0; i < w * h; ++i) {
        auto a = target.pixels()[std::size_t(i)];
        auto b = rendered.pixels()[std::size_t(i)];
        double dr = (a.r - b.r) / 255.0, dg = (a.g - b.g) / 255.0,
               db = (a.b - b.b) / 255.0;
        err[std::size_t(i)] = dr * dr + dg * dg + db * db;
    }
    int worst = -1;
    double worstScore = 0;
    for (int i = 0; i < int(scene.splats.size()); ++i) {
        auto b = scene.splats[std::size_t(i)].bounds(w, h);
        double score = 0;
        for (int y = b.y; y < b.y + b.h; ++y)
            for (int x = b.x; x < b.x + b.w; ++x)
                score += err[std::size_t(y * w + x)];
        // Normalise by footprint so huge background splats don't always win.
        score /= std::sqrt(std::max(1.0, scene.splats[std::size_t(i)].area()));
        if (score > worstScore) {
            worstScore = score;
            worst = i;
        }
    }
    if (worst < 0 || worstScore <= 1e-12) return false;
    Splat2D parent = scene.splats[std::size_t(worst)];
    double th = parent.rotationDeg * kPi / 180.0;
    double major = std::max(parent.scaleX, parent.scaleY);
    double dirx = parent.scaleX >= parent.scaleY ? std::cos(th) : -std::sin(th);
    double diry = parent.scaleX >= parent.scaleY ? std::sin(th) : std::cos(th);
    auto child = [&](double sign) {
        Splat2D c = parent;
        c.x = std::clamp(parent.x + sign * 0.4 * major * dirx, 0.0, w - 1.0);
        c.y = std::clamp(parent.y + sign * 0.4 * major * diry, 0.0, h - 1.0);
        c.scaleX = std::max(0.6, parent.scaleX * 0.8);
        c.scaleY = std::max(0.6, parent.scaleY * 0.8);
        auto p = *target.at(std::clamp(int(c.x), 0, w - 1),
                            std::clamp(int(c.y), 0, h - 1));
        c.r = p.r / 255.0;
        c.g = p.g / 255.0;
        c.b = p.b / 255.0;
        return c;
    };
    scene.splats[std::size_t(worst)] = child(-1);
    scene.splats.insert(scene.splats.begin() + worst + 1, child(+1));
    return true;
}

}  // namespace

SplatFitResult fitSplats(const ledvideo::Frame& target,
                         const SplatFitOptions& o) {
    SplatFitResult result;
    if (!target.valid()) {
        result.issues.push_back("invalid target frame");
        return result;
    }
    result.issues = o.validate();
    if (!result.issues.empty()) return result;
    int seedCount = o.splitByError ? std::max(4, o.splatCount / 2)
                                   : o.splatCount;
    seedCount = std::min(seedCount, o.splatCount);
    SplatScene scene = gridSeed(target, seedCount);
    result.initialMse = splatSceneMse(target, scene);
    while (int(scene.splats.size()) < o.splatCount) {
        // Periodic EM so split choices reflect the current fit; the
        // caller's iteration budget is reserved for final refinement.
        if (result.splitsPerformed % 8 == 7) emRound(target, scene);
        if (!splitWorst(target, scene)) break;
        ++result.splitsPerformed;
    }
    SplatScene best = scene;
    double bestMse = splatSceneMse(target, scene);
    for (int i = 0; i < o.iterations; ++i) {
        emRound(target, scene);
        double mse = splatSceneMse(target, scene);
        if (mse < bestMse) {
            bestMse = mse;
            best = scene;
        }
    }
    scene = best;
    result.scene = scene;
    result.finalMse = bestMse;
    result.finalPsnrDb =
        result.finalMse > 1e-12 ? std::min(99.0, -10.0 * std::log10(result.finalMse))
                                : 99.0;
    result.ok = true;
    return result;
}

SplatScene pruneSplats(const SplatScene& scene, double minOpacity,
                       double maxAreaPx) {
    SplatScene out = scene;
    out.splats.clear();
    for (auto& s : scene.splats)
        if (s.opacity >= minOpacity && s.area() <= maxAreaPx)
            out.splats.push_back(s);
    return out;
}

// ---- plan -----------------------------------------------------------------------------------
std::vector<std::string> SplatPlan::validate() const {
    std::vector<std::string> issues;
    SplatFitOptions o;
    o.splatCount = splatCount;
    o.iterations = iterations;
    for (auto& i : o.validate()) issues.push_back(i);
    if (detailScore < 0 || detailScore > 1)
        issues.push_back("detailScore outside 0..1");
    return issues;
}
std::string SplatPlan::serialize() const {
    std::ostringstream out;
    out << "media17-splat-plan/1 count=" << splatCount
        << " iterations=" << iterations << " detail=" << detailScore
        << " bytes=" << estimatedBytes;
    return out.str();
}
std::optional<SplatPlan> SplatPlan::parse(const std::string& text) {
    std::istringstream in(text);
    std::string magic, tok;
    if (!(in >> magic) || magic != "media17-splat-plan/1") return std::nullopt;
    SplatPlan p;
    bool haveCount = false;
    try {
        while (in >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos) return std::nullopt;
            std::string key = tok.substr(0, eq), val = tok.substr(eq + 1);
            if (key == "count") {
                p.splatCount = std::stoi(val);
                haveCount = true;
            } else if (key == "iterations") {
                p.iterations = std::stoi(val);
            } else if (key == "detail") {
                p.detailScore = std::stod(val);
            } else if (key == "bytes") {
                p.estimatedBytes = std::size_t(std::stoul(val));
            } else {
                return std::nullopt;
            }
        }
    } catch (...) {
        return std::nullopt;
    }
    if (!haveCount || !p.validate().empty()) return std::nullopt;
    return p;
}
SplatPlan suggestSplatPlan(const ledvideo::Frame& frame) {
    SplatPlan p;
    if (!frame.valid()) {
        p.rationale = "invalid frame: defaults kept (suggest-only)";
        p.estimatedBytes = 32 + std::size_t(p.splatCount) * 36;
        return p;
    }
    double grad = 0;
    std::size_t n = 0;
    for (int y = 0; y < frame.height(); ++y)
        for (int x = 1; x < frame.width(); ++x) {
            grad += std::abs(frame.at(x, y)->luminance() -
                             frame.at(x - 1, y)->luminance());
            ++n;
        }
    p.detailScore = n ? std::clamp(grad / double(n) * 4.0, 0.0, 1.0) : 0;
    double base = double(frame.pixelCount()) / 256.0;  // ~1 splat / 16x16
    p.splatCount = int(std::clamp(base * (0.5 + 2.0 * p.detailScore), 32.0,
                                  8192.0));
    p.iterations = p.detailScore > 0.4 ? 36 : 20;
    p.estimatedBytes = 32 + std::size_t(p.splatCount) * 36;
    p.rationale =
        "splat budget scaled by gradient detail and pixel count "
        "(suggest-only, never auto-applied)";
    return p;
}

}  // namespace lumen::media17
