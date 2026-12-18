// LUMEN color science — emitter mixing, CMY, gamut, dimming.
#include "lumen/color/mixing.hpp"
#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lumen::color {
namespace {

// Solve small dense linear system (Gaussian elimination, partial pivot).
bool solveLinear(std::vector<std::vector<double>> a, std::vector<double> b,
                 std::vector<double>& x) {
    const size_t n = b.size();
    x.assign(n, 0.0);
    for (size_t col = 0; col < n; ++col) {
        size_t piv = col;
        for (size_t r = col + 1; r < n; ++r)
            if (std::abs(a[r][col]) > std::abs(a[piv][col])) piv = r;
        if (std::abs(a[piv][col]) < 1e-14) return false;
        std::swap(a[piv], a[col]);
        std::swap(b[piv], b[col]);
        for (size_t r = col + 1; r < n; ++r) {
            const double f = a[r][col] / a[col][col];
            for (size_t c = col; c < n; ++c) a[r][c] -= f * a[col][c];
            b[r] -= f * b[col];
        }
    }
    for (size_t i = n; i-- > 0;) {
        double s = b[i];
        for (size_t c = i + 1; c < n; ++c) s -= a[i][c] * x[c];
        x[i] = s / a[i][i];
    }
    return true;
}

Emitter ledEmitter(const char* name, Xy xy, double yOut, double watts) {
    return Emitter{name, XyY{xy.x, xy.y, yOut}.toXyz(), 1.0, watts};
}
} // namespace

// ------------------------------------------------------------- NNLS
std::vector<double> nnls(const std::vector<std::vector<double>>& a,
                         const std::vector<double>& b) {
    const size_t rows = a.size();
    const size_t cols = rows ? a[0].size() : 0;
    std::vector<double> x(cols, 0.0);
    if (rows == 0 || cols == 0 || b.size() != rows) return x;
    std::vector<bool> passive(cols, false);
    auto gradient = [&]() { // w = A^T (b - A x)
        std::vector<double> w(cols, 0.0);
        for (size_t r = 0; r < rows; ++r) {
            double ax = 0;
            for (size_t c = 0; c < cols; ++c) ax += a[r][c] * x[c];
            const double resid = b[r] - ax;
            for (size_t c = 0; c < cols; ++c) w[c] += a[r][c] * resid;
        }
        return w;
    };
    for (int outer = 0; outer < 100; ++outer) {
        const auto w = gradient();
        int best = -1;
        double bestW = 1e-12;
        for (size_t c = 0; c < cols; ++c)
            if (!passive[c] && w[c] > bestW) { bestW = w[c]; best = static_cast<int>(c); }
        if (best < 0) break;
        passive[static_cast<size_t>(best)] = true;
        for (int inner = 0; inner < 100; ++inner) {
            // Least squares over passive set via normal equations.
            std::vector<size_t> idx;
            for (size_t c = 0; c < cols; ++c) if (passive[c]) idx.push_back(c);
            const size_t n = idx.size();
            std::vector<std::vector<double>> ata(n, std::vector<double>(n, 0.0));
            std::vector<double> atb(n, 0.0);
            for (size_t i = 0; i < n; ++i) {
                for (size_t j = 0; j < n; ++j)
                    for (size_t r = 0; r < rows; ++r) ata[i][j] += a[r][idx[i]] * a[r][idx[j]];
                for (size_t r = 0; r < rows; ++r) atb[i] += a[r][idx[i]] * b[r];
                ata[i][i] += 1e-12; // ridge for degenerate emitter sets
            }
            std::vector<double> sol;
            if (!solveLinear(ata, atb, sol)) break;
            std::vector<double> s(cols, 0.0);
            bool allPositive = true;
            for (size_t i = 0; i < n; ++i) {
                s[idx[i]] = sol[i];
                if (sol[i] <= 0) allPositive = false;
            }
            if (allPositive) { x = s; break; }
            double alpha = 1.0;
            for (size_t i = 0; i < n; ++i)
                if (sol[i] <= 0 && x[idx[i]] - sol[i] > 0)
                    alpha = std::min(alpha, x[idx[i]] / (x[idx[i]] - sol[i]));
            for (size_t c = 0; c < cols; ++c) x[c] += alpha * (s[c] - x[c]);
            for (size_t i = 0; i < n; ++i)
                if (x[idx[i]] <= 1e-12) { x[idx[i]] = 0; passive[idx[i]] = false; }
        }
    }
    for (double& v : x) v = std::max(0.0, v);
    return x;
}

// ------------------------------------------------------------- emitter sets
EmitterSet EmitterSet::rgb() {
    EmitterSet s;
    s.emitters = {ledEmitter("Red", {0.700, 0.300}, 0.30, 12),
                  ledEmitter("Green", {0.210, 0.710}, 0.55, 12),
                  ledEmitter("Blue", {0.135, 0.045}, 0.15, 12)};
    return s;
}
EmitterSet EmitterSet::rgbw(double whiteKelvin) {
    EmitterSet s = rgb();
    const Xy w = planckianXy(whiteKelvin);
    s.emitters.push_back(ledEmitter("White", w, 0.85, 14));
    return s;
}
EmitterSet EmitterSet::rgbaw(double whiteKelvin) {
    EmitterSet s = rgbw(whiteKelvin);
    s.emitters.insert(s.emitters.begin() + 3, ledEmitter("Amber", {0.575, 0.424}, 0.45, 12));
    return s;
}
EmitterSet EmitterSet::rgbwac(double whiteKelvin) {
    EmitterSet s = rgbaw(whiteKelvin);
    s.emitters.push_back(ledEmitter("Cyan", {0.160, 0.340}, 0.40, 12));
    return s;
}
Xyz EmitterSet::combined(const std::vector<double>& drives) const {
    Xyz out{};
    const size_t n = std::min(drives.size(), emitters.size());
    for (size_t i = 0; i < n; ++i) out = out + emitters[i].xyzPerUnit * drives[i];
    return out;
}
double EmitterSet::totalPowerWatts(const std::vector<double>& drives) const {
    double p = 0;
    const size_t n = std::min(drives.size(), emitters.size());
    for (size_t i = 0; i < n; ++i) p += drives[i] * emitters[i].powerWatts;
    return p;
}
int EmitterSet::indexOf(const std::string& name) const {
    for (size_t i = 0; i < emitters.size(); ++i)
        if (emitters[i].name == name) return static_cast<int>(i);
    return -1;
}

MixResult solveMix(const EmitterSet& set, const Xyz& target, const MixOptions& opts) {
    MixResult res;
    const size_t n = set.emitters.size();
    res.drives.assign(n, 0.0);
    if (n == 0 || !target.isFinite()) return res;

    std::vector<std::vector<double>> a(3, std::vector<double>(n));
    for (size_t i = 0; i < n; ++i) {
        a[0][i] = set.emitters[i].xyzPerUnit.x;
        a[1][i] = set.emitters[i].xyzPerUnit.y;
        a[2][i] = set.emitters[i].xyzPerUnit.z;
    }
    std::vector<double> b = {target.x, target.y, target.z};

    const int whiteIdx = set.indexOf("White");
    if (whiteIdx >= 0 && opts.whiteStrategy != WhiteStrategy::SolverOptimal) {
        // Augmented penalty rows steer the solver without breaking NNLS form.
        const double w = std::max(0.0, opts.penaltyWeight);
        if (opts.whiteStrategy == WhiteStrategy::MaximizeWhite ||
            opts.whiteStrategy == WhiteStrategy::MinimizeWhite) {
            for (size_t i = 0; i < n; ++i) {
                const bool isWhite = static_cast<int>(i) == whiteIdx;
                const bool penalize = (opts.whiteStrategy == WhiteStrategy::MaximizeWhite)
                                          ? !isWhite : isWhite;
                if (!penalize) continue;
                std::vector<double> row(n, 0.0);
                row[i] = w;
                a.push_back(row);
                b.push_back(0.0);
            }
        } else { // BalancedWhite: penalize deviation of white drive from goal
            // Estimate white drive that alone matches target luminance share.
            const double wy = set.emitters[static_cast<size_t>(whiteIdx)].xyzPerUnit.y;
            const double goal = wy > 0 ? clamp01(opts.whiteFraction) * target.y / wy : 0.0;
            std::vector<double> row(n, 0.0);
            row[static_cast<size_t>(whiteIdx)] = w * 2.0;
            a.push_back(row);
            b.push_back(w * 2.0 * goal);
        }
    }

    res.drives = nnls(a, b);

    if (opts.clampToMaxDrive) {
        double scale = 1.0;
        for (size_t i = 0; i < n; ++i) {
            const double cap = std::max(0.0, set.emitters[i].maxDrive);
            if (res.drives[i] > cap && res.drives[i] > 0)
                scale = std::min(scale, cap / res.drives[i]);
        }
        if (scale < 1.0) {
            for (double& d : res.drives) d *= scale;
            res.rescaled = true;
        }
    }
    res.achieved = set.combined(res.drives);
    res.deltaE = deltaE2000(xyzToLab(res.achieved), xyzToLab(target));
    res.exact = res.deltaE < 0.5 && !res.rescaled;
    res.powerWatts = set.totalPowerWatts(res.drives);
    return res;
}

MixResult solveMixSrgb(const EmitterSet& set, const Srgb& target, double intensity,
                       const MixOptions& opts) {
    // Scale so full sRGB white maps near the fixture's achievable white:
    // normalize target XYZ by the set's all-on luminance headroom factor 1.
    return solveMix(set, srgbToXyz(target) * std::max(0.0, intensity), opts);
}

// ------------------------------------------------------------- CMY
LinearRgb cmyToLinearRgb(const Cmy& cmy, const LinearRgb& source, double leakage) {
    const double leak = clamp01(leakage);
    auto flag = [&](double inserted) {
        return leak + (1.0 - leak) * (1.0 - clamp01(inserted));
    };
    return {source.r * flag(cmy.c), source.g * flag(cmy.m), source.b * flag(cmy.y)};
}
Cmy linearRgbToCmy(const LinearRgb& target, const LinearRgb& source, double leakage) {
    const double leak = clamp01(leakage);
    auto inv = [&](double t, double s) {
        if (s <= 0) return 0.0;
        const double trans = clampd(t / s, leak, 1.0);
        return clamp01(1.0 - (trans - leak) / (1.0 - leak));
    };
    return {inv(target.r, source.r), inv(target.g, source.g), inv(target.b, source.b)};
}
Xyz cmyToXyz(const Cmy& cmy, double intensity, double sourceKelvin) {
    const LinearRgb src = kelvinToLinearRgb(sourceKelvin);
    return linearRgbToXyz(cmyToLinearRgb(cmy, src)) * std::max(0.0, intensity);
}

// ------------------------------------------------------------- gamut
namespace {
double cross2(Xy a, Xy b, Xy p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}
Xy closestOnSegment(Xy p, Xy a, Xy b) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    const double t = len2 == 0 ? 0.0
                                : clamp01(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2);
    return {a.x + dx * t, a.y + dy * t};
}
double dist2(Xy a, Xy b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y); }
} // namespace

bool xyInTriangle(Xy p, Xy a, Xy b, Xy c, double eps) {
    const double d1 = cross2(a, b, p), d2 = cross2(b, c, p), d3 = cross2(c, a, p);
    const bool neg = d1 < -eps || d2 < -eps || d3 < -eps;
    const bool pos = d1 > eps || d2 > eps || d3 > eps;
    return !(neg && pos);
}
double triangleAreaXy(Xy a, Xy b, Xy c) { return std::abs(cross2(a, b, c)) / 2.0; }
Xy closestPointInTriangle(Xy p, Xy a, Xy b, Xy c) {
    if (xyInTriangle(p, a, b, c)) return p;
    Xy best = closestOnSegment(p, a, b);
    const Xy q2 = closestOnSegment(p, b, c), q3 = closestOnSegment(p, c, a);
    if (dist2(p, q2) < dist2(p, best)) best = q2;
    if (dist2(p, q3) < dist2(p, best)) best = q3;
    return best;
}
double gamutCoverageVsSrgb(Xy r, Xy g, Xy b) {
    const RgbSpace s = srgbSpace();
    // Sutherland–Hodgman clip of candidate triangle against sRGB triangle.
    std::vector<Xy> poly = {r, g, b};
    const Xy tri[3] = {s.red, s.green, s.blue};
    const double orient = cross2(tri[0], tri[1], tri[2]) >= 0 ? 1.0 : -1.0;
    for (int e = 0; e < 3; ++e) {
        const Xy a = tri[e], bb = tri[(e + 1) % 3];
        std::vector<Xy> out;
        auto inside = [&](Xy p) { return orient * cross2(a, bb, p) >= -1e-12; };
        for (size_t i = 0; i < poly.size(); ++i) {
            const Xy cur = poly[i], prev = poly[(i + poly.size() - 1) % poly.size()];
            const bool curIn = inside(cur), prevIn = inside(prev);
            auto intersect = [&]() {
                const double dPrev = cross2(a, bb, prev), dCur = cross2(a, bb, cur);
                const double t = dPrev / (dPrev - dCur);
                return Xy{prev.x + (cur.x - prev.x) * t, prev.y + (cur.y - prev.y) * t};
            };
            if (curIn) {
                if (!prevIn) out.push_back(intersect());
                out.push_back(cur);
            } else if (prevIn) {
                out.push_back(intersect());
            }
        }
        poly = out;
        if (poly.empty()) break;
    }
    double area = 0;
    for (size_t i = 0; i < poly.size(); ++i) {
        const Xy p = poly[i], q = poly[(i + 1) % poly.size()];
        area += p.x * q.y - q.x * p.y;
    }
    area = std::abs(area) / 2.0;
    const double srgbArea = triangleAreaXy(s.red, s.green, s.blue);
    return srgbArea > 0 ? 100.0 * area / srgbArea : 0.0;
}
double gamutCoverageVsSrgb(const EmitterSet& set) {
    const int r = set.indexOf("Red"), g = set.indexOf("Green"), b = set.indexOf("Blue");
    if (r < 0 || g < 0 || b < 0) return 0.0;
    return gamutCoverageVsSrgb(set.emitters[static_cast<size_t>(r)].chromaticity(),
                               set.emitters[static_cast<size_t>(g)].chromaticity(),
                               set.emitters[static_cast<size_t>(b)].chromaticity());
}

LinearRgb gamutMap(const LinearRgb& lin, GamutMapStrategy strategy, const RgbSpace& space) {
    if (lin.inGamut()) return lin.clamped();
    switch (strategy) {
        case GamutMapStrategy::Clip:
            return lin.clamped();
        case GamutMapStrategy::CompressToWhite: {
            // Work in XYZ: move chromaticity toward space white, keep Y.
            const Xyz xyz = linearRgbToXyz(lin, space);
            const auto xy = xyzToXy(xyz);
            if (!xy) return lin.clamped();
            const Xy in = closestPointInTriangle(*xy, space.red, space.green, space.blue);
            // Closest point may still yield a channel >1 at this Y: then also
            // scale luminance down just enough.
            LinearRgb mapped = xyzToLinearRgb(XyY{in.x, in.y, xyz.y}.toXyz(), space);
            const double mx = mapped.maxChannel();
            if (mx > 1.0) mapped = mapped * (1.0 / mx);
            return mapped.clamped();
        }
        case GamutMapStrategy::PreserveHue: {
            const Xyz xyz = linearRgbToXyz(lin, space);
            Lch lch = labToLch(xyzToLab(xyz));
            lch.l = clampd(lch.l, 0.0, 100.0);
            auto inGamutAt = [&](double chroma) {
                const Xyz t = labToXyz(lchToLab({lch.l, chroma, lch.hDeg}));
                return xyzToLinearRgb(t, space).inGamut(1e-6);
            };
            if (inGamutAt(lch.c)) return xyzToLinearRgb(xyz, space).clamped();
            double lo = 0.0, hi = lch.c;
            for (int i = 0; i < 40; ++i) {
                const double mid = (lo + hi) / 2.0;
                if (inGamutAt(mid)) lo = mid; else hi = mid;
            }
            const Xyz mapped = labToXyz(lchToLab({lch.l, lo, lch.hDeg}));
            return xyzToLinearRgb(mapped, space).clamped();
        }
    }
    return lin.clamped();
}
Srgb gamutMapXyzToSrgb(const Xyz& xyz, GamutMapStrategy strategy) {
    return Srgb::fromLinear(gamutMap(xyzToLinearRgb(xyz, srgbSpace()), strategy, srgbSpace()));
}

// ------------------------------------------------------------- dimming / DMX
double dimmerCurve(double level01, double exponent) {
    return std::pow(clamp01(level01), std::max(0.01, exponent));
}
double inverseDimmerCurve(double level01, double exponent) {
    return std::pow(clamp01(level01), 1.0 / std::max(0.01, exponent));
}
std::uint8_t driveToDmx8(double drive01) {
    return static_cast<std::uint8_t>(std::lround(clamp01(drive01) * 255.0));
}
std::uint16_t driveToDmx16(double drive01) {
    return static_cast<std::uint16_t>(std::lround(clamp01(drive01) * 65535.0));
}
double dmx8ToDrive(std::uint8_t v) { return v / 255.0; }
double dmx16ToDrive(std::uint16_t v) { return v / 65535.0; }
Dmx16Pair driveToDmx16Pair(double drive01) {
    const std::uint16_t v = driveToDmx16(drive01);
    return {static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v & 0xFF)};
}

} // namespace lumen::color
