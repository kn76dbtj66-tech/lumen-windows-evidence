#include "lumen/color3/quality.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

namespace lumen::color3 {
namespace {
double sane(double v, double fb = 0) { return std::isfinite(v) ? v : fb; }
double halton(int index, int base) {
    double f = 1, r = 0;
    int i = index;
    while (i > 0) { f /= base; r += f * (i % base); i /= base; }
    return r;
}
} // namespace

std::vector<std::string> syntheticReflectanceNames() {
    return {"neutral-light", "neutral-mid", "neutral-dark", "red", "orange",
            "yellow", "yellow-green", "green", "cyan-green", "cyan", "sky",
            "blue", "violet", "magenta", "skin-light", "skin-deep"};
}
std::vector<Spd> syntheticReflectances() {
    std::vector<Spd> out;
    auto flat = [](double v) { Spd s; s.v.fill(v); return s; };
    auto bump = [](double center, double fwhm, double base, double amp) {
        Spd s = spdGaussian(center, fwhm, amp);
        for (double& x : s.v) x = color::clampd(base + x, 0.02, 0.95);
        return s;
    };
    auto edge = [](double cutNm, double lo, double hi, double softness) {
        Spd s;
        for (std::size_t i = 0; i < s.v.size(); ++i) {
            const double t = 1.0 / (1.0 + std::exp(-(spdWavelength(i) - cutNm) / softness));
            s.v[i] = lo + (hi - lo) * t;
        }
        return s;
    };
    out.push_back(flat(0.85));
    out.push_back(flat(0.45));
    out.push_back(flat(0.12));
    out.push_back(edge(600, 0.05, 0.75, 18));          // red
    out.push_back(edge(560, 0.05, 0.70, 22));          // orange
    out.push_back(edge(500, 0.06, 0.80, 16));          // yellow
    out.push_back(bump(545, 110, 0.10, 0.55));         // yellow-green
    out.push_back(bump(525, 90, 0.06, 0.50));          // green
    out.push_back(bump(500, 85, 0.06, 0.48));          // cyan-green
    out.push_back(bump(485, 95, 0.08, 0.52));          // cyan
    out.push_back(bump(470, 110, 0.10, 0.50));         // sky
    out.push_back(bump(450, 80, 0.05, 0.55));          // blue
    out.push_back(bump(420, 70, 0.06, 0.45) + bump(660, 90, 0.0, 0.25)); // violet
    out.push_back(bump(430, 80, 0.05, 0.40) + bump(650, 100, 0.0, 0.45)); // magenta
    out.push_back(edge(560, 0.18, 0.62, 55));          // skin-light (smooth rise)
    out.push_back(edge(580, 0.05, 0.34, 60));          // skin-deep
    for (auto& s : out)
        for (double& x : s.v) x = color::clampd(x, 0.0, 0.98);
    return out;
}

Xyz reflectanceXyz(const Spd& illuminant, const Spd& reflectance) {
    // Raw XYZ of illuminant*reflectance, white-normalized componentwise to
    // D65 (a simple von-Kries adaptation): perfect diffuser reads as D65.
    auto raw = [](const Spd& s) {
        double X = 0, Y = 0, Z = 0;
        for (std::size_t i = 0; i < kSpdSamples; ++i) {
            const double v = std::max(0.0, sane(s.v[i]));
            const Cmf c = cie1931Cmf(spdWavelength(i));
            X += v * c.x; Y += v * c.y; Z += v * c.z;
        }
        return Xyz{X, Y, Z};
    };
    Spd product;
    for (std::size_t i = 0; i < kSpdSamples; ++i)
        product.v[i] = std::max(0.0, sane(illuminant.v[i]))
                     * color::clamp01(sane(reflectance.v[i]));
    const Xyz p = raw(product);
    const Xyz w = raw(illuminant);
    const Xyz d65 = color::whiteXyz(color::WhitePoint::D65);
    if (w.x <= 0 || w.y <= 0 || w.z <= 0) return {};
    return {p.x / w.x * d65.x, p.y / w.y * d65.y, p.z / w.z * d65.z};
}

QualityReport analyzeLightQuality(const Spd& spd) {
    QualityReport r;
    const auto xy = spd.toXy();
    if (!xy || spd.isBlack()) { r.grade = "F"; return r; }
    const auto cct = color::cctDuvFromXy(*xy);
    r.kelvin = cct.kelvin;
    r.duv = cct.duv;
    r.luminousEfficacy = spd.luminousEfficacyLmPerW();
    const auto dom = dominantWavelength(*xy);
    r.dominantNm = dom.isComplementary ? 0 : dom.wavelengthNm;
    r.purity = dom.excitationPurity;
    const double refKelvin = color::clampd(cct.kelvin, 1800.0, 12000.0);
    const Spd reference = spdBlackbody(refKelvin);
    const auto samples = syntheticReflectances();
    const auto names = syntheticReflectanceNames();
    double sumDe = 0, chromaRatioSum = 0;
    int chromaCount = 0;
    std::array<double, 6> sextantSum{};
    std::array<int, 6> sextantCount{};
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const color::Lab test = color::xyzToLab(reflectanceXyz(spd, samples[i]));
        const color::Lab ref = color::xyzToLab(reflectanceXyz(reference, samples[i]));
        const double de = color::deltaE2000(test, ref);
        sumDe += de;
        if (de > r.maxDeltaE) { r.maxDeltaE = de; r.worstSample = names[i]; }
        const double cRef = std::hypot(ref.a, ref.b);
        const double cTest = std::hypot(test.a, test.b);
        if (cRef > 5.0) {
            chromaRatioSum += cTest / cRef;
            ++chromaCount;
            const double hue = color::normalizeHueDeg(
                std::atan2(ref.b, ref.a) * 180.0 / 3.141592653589793);
            const int sextant = static_cast<int>(hue / 60.0) % 6;
            sextantSum[sextant] += (cTest - cRef) / cRef;
            ++sextantCount[sextant];
        }
    }
    r.meanDeltaE = samples.empty() ? 0 : sumDe / static_cast<double>(samples.size());
    r.fidelity = color::clampd(100.0 - 4.6 * r.meanDeltaE, 0.0, 100.0);
    r.gamutIndex = chromaCount ? 100.0 * chromaRatioSum / chromaCount : 100.0;
    for (int i = 0; i < 6; ++i)
        r.hueChromaShift[i] = sextantCount[i]
            ? sextantSum[i] / sextantCount[i] : 0.0;
    const double ad = std::abs(r.duv);
    if (r.fidelity >= 92 && ad <= 0.003) r.grade = "A";
    else if (r.fidelity >= 85 && ad <= 0.005) r.grade = "B";
    else if (r.fidelity >= 75 && ad <= 0.008) r.grade = "C";
    else if (r.fidelity >= 60) r.grade = "D";
    else r.grade = "F";
    return r;
}
QualityReport analyzePhosphorLed(double kelvin) {
    return analyzeLightQuality(spdPhosphorLed(kelvin));
}
QualityReport analyzeRgbLedWhite(double kelvin) {
    // Solve RGB die drives (NNLS on SPD XYZ basis) to the target white.
    const Spd basis[3] = {spdGaussian(625, 22), spdGaussian(530, 32),
                          spdGaussian(465, 20)};
    std::vector<std::vector<double>> a(3, std::vector<double>(3));
    for (int col = 0; col < 3; ++col) {
        const Xyz xyz = basis[col].toXyz(1.0);
        // Undo Y-normalization: use raw integrals via efficacy-free path —
        // toXyz(1) gives chromaticity direction; NNLS only needs directions
        // plus relative scale, and equal-Y bases are a fair die model.
        a[0][col] = xyz.x; a[1][col] = xyz.y; a[2][col] = xyz.z;
    }
    const Xyz target = spdBlackbody(color::clampd(kelvin, 1800.0, 12000.0)).toXyz(1.0);
    const auto drives = color::nnls(a, {target.x, target.y, target.z});
    auto d = [&](std::size_t i) { return i < drives.size() ? drives[i] : 0.0; };
    // Basis vectors above are Y-normalized directions; a peak-amplitude-1
    // Gaussian die has raw Y integral proportional to efficacy*power, so
    // divide each drive by that to get the actual SPD amplitude.
    Spd mix;
    const double centers[3] = {625, 530, 465};
    const double widths[3] = {22, 32, 20};
    for (int i = 0; i < 3; ++i) {
        const double yRaw = basis[i].luminousEfficacyLmPerW()
                          * basis[i].totalPower() / 683.0;
        mix = mix + spdGaussian(centers[i], widths[i],
                                yRaw > 0 ? d(static_cast<std::size_t>(i)) / yRaw : 0.0);
    }
    return analyzeLightQuality(mix);
}

double sdcmFromXy(Xy xy, Xy target) {
    const auto a = color::xyToUv1960(xy);
    const auto b = color::xyToUv1960(target);
    if (!a || !b) return 0;
    return std::hypot(a->u - b->u, a->v - b->v) / 0.0011;
}
double sdcmFromKelvin(Xy xy, double kelvin) {
    return sdcmFromXy(xy, color::planckianXy(kelvin));
}
bool inWhiteBin(Xy xy, double nominalKelvin, double duvTolerance) {
    if (!xy.isFinite() || nominalKelvin <= 0) return false;
    const auto cct = color::cctDuvFromXy(xy);
    return std::abs(cct.duv) <= std::abs(duvTolerance)
        && std::abs(cct.kelvin - nominalKelvin) <= 0.10 * nominalKelvin;
}

Xy chromaticityAtDimLevel(Xy fullXy, Xy shiftAtZero, double level01, double exponent) {
    const double level = color::clamp01(sane(level01));
    const double f = std::pow(1.0 - level, std::max(0.05, sane(exponent, 1.0)));
    return {fullXy.x + shiftAtZero.x * f, fullXy.y + shiftAtZero.y * f};
}
double filamentKelvinAtDimLevel(double fullKelvin, double level01) {
    const double full = color::clampd(sane(fullKelvin, 3200.0), 1800.0, 4000.0);
    const double level = color::clamp01(sane(level01));
    // Empirical-ish: kelvin roughly follows level^0.42 (dimmer-law behaviour).
    return std::max(1200.0, full * std::pow(std::max(level, 0.001), 0.42));
}
Srgb filamentColorAtDimLevel(double fullKelvin, double level01) {
    const double level = color::clamp01(sane(level01));
    const Srgb c = color::kelvinToSrgb(filamentKelvinAtDimLevel(fullKelvin, level));
    const double bright = std::pow(level, 1.6); // luminous flux falls faster
    return {c.r * bright, c.g * bright, c.b * bright};
}

namespace {
double voxelVolume(const std::vector<color::Lab>& points) {
    // Voxel occupancy in Lab: L step 5, a/b step 10 (coarse enough that
    // occupancy saturates at our sample counts; relative comparison only).
    std::set<std::tuple<int, int, int>> cells;
    for (const auto& p : points) {
        if (!std::isfinite(p.l + p.a + p.b)) continue;
        cells.emplace(static_cast<int>(std::floor(p.l / 5.0)),
                      static_cast<int>(std::floor(p.a / 10.0)),
                      static_cast<int>(std::floor(p.b / 10.0)));
    }
    return static_cast<double>(cells.size()) * 5.0 * 10.0 * 10.0;
}
} // namespace
double labGamutVolume(const color::RgbSpace& space, int samples) {
    const int n = std::clamp(samples * 10, 50000, 600000);
    std::vector<color::Lab> points;
    points.reserve(static_cast<std::size_t>(n));
    for (int i = 1; i <= n; ++i) {
        const color::LinearRgb lin{halton(i, 2), halton(i, 3), halton(i, 5)};
        points.push_back(color::xyzToLab(color::linearRgbToXyz(lin, space)));
    }
    return voxelVolume(points);
}
double emitterLabGamutVolume(const EmitterSet& set, int samples) {
    const std::size_t m = set.emitters.size();
    if (m == 0) return 0;
    const int n = std::clamp(samples * 10, 50000, 600000);
    const int primes[] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53};
    std::vector<color::Lab> points;
    points.reserve(static_cast<std::size_t>(n));
    for (int i = 1; i <= n; ++i) {
        std::vector<double> drives(m);
        double mx = 0;
        for (std::size_t k = 0; k < m; ++k) {
            // Sparse sampling: half the emitters off, exploring hull faces
            // (dense interior sampling badly underestimates many-emitter sets).
            const bool on = halton(i, primes[k % 8]) < 0.55;
            drives[k] = on ? halton(i, primes[8 + k % 8]) * set.emitters[k].maxDrive
                           : 0.0;
            mx = std::max(mx, drives[k]);
        }
        if (mx <= 0) continue;
        const double scale = halton(i, 23); // intensity dimension
        for (double& d : drives) d = d / mx * scale
            * set.emitters[0].maxDrive; // normalize peak drive, then dim
        // Clamp each to its own cap after normalization.
        for (std::size_t k = 0; k < m; ++k)
            drives[k] = std::min(drives[k], set.emitters[k].maxDrive);
        points.push_back(color::xyzToLab(set.combined(drives)));
    }
    return voxelVolume(points);
}

WhiteReport whiteReport(const EmitterSet& set, const std::vector<double>& drives,
                        double targetKelvin) {
    WhiteReport r;
    const Xyz xyz = set.combined(drives);
    const auto xy = color::xyzToXy(xyz);
    if (!xy) return r;
    r.achieved = *xy;
    const auto cct = color::cctDuvFromXy(*xy);
    r.kelvin = cct.kelvin;
    r.duv = cct.duv;
    r.sdcm = sdcmFromKelvin(*xy, targetKelvin);
    const Xyz target = color::kelvinToXyz(targetKelvin, std::max(xyz.y, 1e-9));
    r.deltaE = color::deltaE2000(color::xyzToLab(xyz), color::xyzToLab(target));
    r.inBin = inWhiteBin(*xy, targetKelvin);
    return r;
}
std::vector<QualityReport> rankByFidelity(std::vector<Spd> spds) {
    std::vector<QualityReport> out;
    out.reserve(spds.size());
    for (const auto& s : spds) out.push_back(analyzeLightQuality(s));
    std::sort(out.begin(), out.end(),
              [](const QualityReport& a, const QualityReport& b) {
                  return a.fidelity > b.fidelity;
              });
    return out;
}

} // namespace lumen::color3
