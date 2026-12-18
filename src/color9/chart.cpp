// LUMEN color9 — camera colour-chart calibration (see chart.hpp).
#include "lumen/color9/chart.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::color9 {
namespace {

double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
double clamp(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }
constexpr double kPi = 3.141592653589793;

Srgb rgb8(int r, int g, int b) {
    return Srgb::from8bit(static_cast<std::uint8_t>(r),
                          static_cast<std::uint8_t>(g),
                          static_cast<std::uint8_t>(b));
}

// Solve A x = b for 3x3 A via Cramer's rule; false when singular.
bool solve3(const double a[3][3], const double b[3], double x[3]) {
    const double det =
        a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) -
        a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
        a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    if (std::abs(det) < 1e-18) return false;
    for (int col = 0; col < 3; ++col) {
        double m[3][3];
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) m[i][j] = j == col ? b[i] : a[i][j];
        const double d =
            m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
            m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
            m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
        x[col] = d / det;
    }
    return true;
}

} // namespace

const std::vector<ChartPatch>& colorChecker24() {
    static const std::vector<ChartPatch> kChart = {
        {"dark skin", rgb8(115, 82, 68)},   {"light skin", rgb8(194, 150, 130)},
        {"blue sky", rgb8(98, 122, 157)},   {"foliage", rgb8(87, 108, 67)},
        {"blue flower", rgb8(133, 128, 177)}, {"bluish green", rgb8(103, 189, 170)},
        {"orange", rgb8(214, 126, 44)},     {"purplish blue", rgb8(80, 91, 166)},
        {"moderate red", rgb8(193, 90, 99)}, {"purple", rgb8(94, 60, 108)},
        {"yellow green", rgb8(157, 188, 64)}, {"orange yellow", rgb8(224, 163, 46)},
        {"blue", rgb8(56, 61, 150)},        {"green", rgb8(70, 148, 73)},
        {"red", rgb8(175, 54, 60)},         {"yellow", rgb8(231, 199, 31)},
        {"magenta", rgb8(187, 86, 149)},    {"cyan", rgb8(8, 133, 161)},
        {"white", rgb8(243, 243, 242)},     {"neutral 8", rgb8(200, 200, 200)},
        {"neutral 6.5", rgb8(160, 160, 160)}, {"neutral 5", rgb8(122, 121, 121)},
        {"neutral 3.5", rgb8(85, 85, 85)},  {"black", rgb8(52, 52, 52)}};
    return kChart;
}

std::optional<Srgb> chartPatchReference(const std::string& name) {
    for (const auto& p : colorChecker24())
        if (p.name == name) return p.reference;
    return std::nullopt;
}

std::vector<std::size_t> neutralPatchIndices() { return {18, 19, 20, 21, 22, 23}; }

ChartPoint chartPatchCenter(std::size_t index) {
    const std::size_t i = std::min<std::size_t>(index, 23);
    return {(static_cast<double>(i % 6) + 0.5) / 6.0,
            (static_cast<double>(i / 6) + 0.5) / 4.0};
}

std::vector<Srgb> renderChartImage(int width, int height,
                                   const std::vector<Srgb>* measured) {
    const int w = std::max(0, width), h = std::max(0, height);
    std::vector<Srgb> img(static_cast<std::size_t>(w) * h, Srgb{0.08, 0.08, 0.08});
    const auto& chart = colorChecker24();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double u = (x + 0.5) / w, v = (y + 0.5) / h;
            const int col = std::min(5, static_cast<int>(u * 6));
            const int row = std::min(3, static_cast<int>(v * 4));
            const double fu = u * 6 - col, fv = v * 4 - row;
            if (fu < 0.08 || fu > 0.92 || fv < 0.08 || fv > 0.92) continue;
            const std::size_t idx = static_cast<std::size_t>(row * 6 + col);
            img[static_cast<std::size_t>(y) * w + x] =
                measured && idx < measured->size() ? (*measured)[idx]
                                                   : chart[idx].reference;
        }
    return img;
}

const char* whiteBalanceMethodName(WhiteBalanceMethod m) {
    switch (m) {
        case WhiteBalanceMethod::GrayWorld: return "gray-world";
        case WhiteBalanceMethod::WhitePatch: return "white-patch";
        case WhiteBalanceMethod::ShadesOfGray: return "shades-of-gray";
    }
    return "gray-world";
}

std::optional<WhiteBalanceMethod> whiteBalanceMethodFromName(const std::string& s) {
    if (s == "gray-world" || s == "grey-world") return WhiteBalanceMethod::GrayWorld;
    if (s == "white-patch") return WhiteBalanceMethod::WhitePatch;
    if (s == "shades-of-gray" || s == "shades-of-grey")
        return WhiteBalanceMethod::ShadesOfGray;
    return std::nullopt;
}

WhiteBalanceGains estimateWhiteBalance(const std::vector<LinearRgb>& pixels,
                                       WhiteBalanceMethod method,
                                       double minkowskiP) {
    WhiteBalanceGains out;
    if (pixels.empty()) return out;
    double acc[3] = {0, 0, 0};
    if (method == WhiteBalanceMethod::WhitePatch) {
        for (const auto& p : pixels) {
            acc[0] = std::max(acc[0], sane(p.r));
            acc[1] = std::max(acc[1], sane(p.g));
            acc[2] = std::max(acc[2], sane(p.b));
        }
    } else {
        const double p = method == WhiteBalanceMethod::GrayWorld
                             ? 1.0
                             : clamp(sane(minkowskiP, 6.0), 0.5, 32.0);
        for (const auto& px : pixels) {
            acc[0] += std::pow(std::max(0.0, sane(px.r)), p);
            acc[1] += std::pow(std::max(0.0, sane(px.g)), p);
            acc[2] += std::pow(std::max(0.0, sane(px.b)), p);
        }
        for (double& a : acc)
            a = std::pow(a / static_cast<double>(pixels.size()), 1.0 / p);
    }
    if (acc[0] <= 1e-12 || acc[1] <= 1e-12 || acc[2] <= 1e-12) return out;
    out.r = acc[1] / acc[0];
    out.g = 1.0;
    out.b = acc[1] / acc[2];
    out.valid = true;
    return out;
}

WhiteBalanceGains gainsFromNeutral(const LinearRgb& measuredNeutral) {
    return estimateWhiteBalance({measuredNeutral}, WhiteBalanceMethod::GrayWorld);
}

LinearRgb applyWhiteBalance(const LinearRgb& lin, const WhiteBalanceGains& gains) {
    if (!gains.valid) return lin;
    return {lin.r * gains.r, lin.g * gains.g, lin.b * gains.b};
}

Srgb applyWhiteBalance(const Srgb& c, const WhiteBalanceGains& gains) {
    return Srgb::fromLinear(applyWhiteBalance(c.toLinear(), gains).clamped());
}

double gainWarmthRatio(const WhiteBalanceGains& gains) {
    if (!gains.valid || gains.b <= 1e-12) return 1.0;
    return gains.r / gains.b;
}

std::optional<Matrix3> fitColorCorrectionMatrix(
    const std::vector<LinearRgb>& measured,
    const std::vector<LinearRgb>& reference, double ridge,
    bool preserveNeutralRows) {
    const std::size_t n = std::min(measured.size(), reference.size());
    if (n < 3) return std::nullopt;
    // Normal equations: (A^T A + ridge I) X = A^T B, solved per output row.
    double ata[3][3] = {};
    double atb[3][3] = {}; // [input][output]
    for (std::size_t k = 0; k < n; ++k) {
        const double a[3] = {sane(measured[k].r), sane(measured[k].g),
                             sane(measured[k].b)};
        const double b[3] = {sane(reference[k].r), sane(reference[k].g),
                             sane(reference[k].b)};
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) ata[i][j] += a[i] * a[j];
            for (int j = 0; j < 3; ++j) atb[i][j] += a[i] * b[j];
        }
    }
    const double lam = std::max(0.0, sane(ridge, 1e-6));
    for (int i = 0; i < 3; ++i) ata[i][i] += lam;
    Matrix3 ccm;
    for (int out = 0; out < 3; ++out) {
        const double rhs[3] = {atb[0][out], atb[1][out], atb[2][out]};
        double x[3];
        if (!solve3(ata, rhs, x)) return std::nullopt;
        for (int i = 0; i < 3; ++i) ccm.m[out][i] = x[i];
    }
    if (preserveNeutralRows) {
        for (int out = 0; out < 3; ++out) {
            const double sum = ccm.m[out][0] + ccm.m[out][1] + ccm.m[out][2];
            const double fix = (1.0 - sum) / 3.0;
            for (int i = 0; i < 3; ++i) ccm.m[out][i] += fix;
        }
    }
    return ccm;
}

LinearRgb applyCcm(const LinearRgb& lin, const Matrix3& ccm) { return ccm.mul(lin); }
Srgb applyCcm(const Srgb& c, const Matrix3& ccm) {
    return Srgb::fromLinear(ccm.mul(c.toLinear()).clamped());
}

double ccmDeviationFromIdentity(const Matrix3& ccm) {
    double dev = 0.0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            dev = std::max(dev, std::abs(ccm.m[i][j] - (i == j ? 1.0 : 0.0)));
    return dev;
}

double labChroma(const Lab& lab) { return std::hypot(sane(lab.a), sane(lab.b)); }
double labHueDeg(const Lab& lab) {
    double d = std::atan2(sane(lab.b), sane(lab.a)) * 180.0 / kPi;
    return d < 0.0 ? d + 360.0 : d;
}

ChartReport evaluateChart(const std::vector<Srgb>& measured) {
    ChartReport rep;
    const auto& chart = colorChecker24();
    const std::size_t n = std::min(measured.size(), chart.size());
    if (n == 0) {
        rep.grade = "poor";
        rep.explain = "No measured patches supplied.";
        return rep;
    }
    double sum = 0.0, sumSq = 0.0, chromaSum = 0.0;
    double neutralSum = 0.0;
    std::size_t neutralCount = 0;
    for (std::size_t i = 0; i < n; ++i) {
        PatchError pe;
        pe.name = chart[i].name;
        pe.measured = measured[i].clamped();
        pe.reference = chart[i].reference;
        pe.deltaE = color::deltaE2000Srgb(pe.measured, pe.reference);
        const Lab lm = color::srgbToLab(pe.measured);
        const Lab lr = color::srgbToLab(pe.reference);
        const double cr = labChroma(lr);
        pe.chromaRatio = cr > 1e-6 ? labChroma(lm) / cr : 1.0;
        double hueDiff = labHueDeg(lm) - labHueDeg(lr);
        if (hueDiff > 180.0) hueDiff -= 360.0;
        if (hueDiff < -180.0) hueDiff += 360.0;
        pe.hueErrorDeg = cr > 1.0 ? hueDiff : 0.0;
        sum += pe.deltaE;
        sumSq += pe.deltaE * pe.deltaE;
        chromaSum += pe.chromaRatio;
        if (i >= 18) { neutralSum += pe.deltaE; ++neutralCount; }
        rep.patches.push_back(pe);
    }
    rep.meanDeltaE = sum / static_cast<double>(n);
    rep.rmsDeltaE = std::sqrt(sumSq / static_cast<double>(n));
    rep.meanChromaRatio = chromaSum / static_cast<double>(n);
    rep.neutralMeanDeltaE =
        neutralCount ? neutralSum / static_cast<double>(neutralCount) : 0.0;
    std::sort(rep.patches.begin(), rep.patches.end(),
              [](const PatchError& a, const PatchError& b) {
                  return a.deltaE > b.deltaE;
              });
    rep.maxDeltaE = rep.patches.front().deltaE;
    rep.worstPatch = rep.patches.front().name;
    rep.grade = rep.meanDeltaE < 2.0 ? "excellent"
                : rep.meanDeltaE < 4.0 ? "good"
                : rep.meanDeltaE < 7.0 ? "fair"
                                       : "poor";
    rep.explain = explainChart(rep);
    return rep;
}

double exposureOffsetStops(const Srgb& measuredGrey, const Srgb& referenceGrey) {
    const double m = color::relativeLuminance(measuredGrey.clamped());
    const double r = color::relativeLuminance(referenceGrey.clamped());
    if (m <= 1e-12 || r <= 1e-12) return 0.0;
    return std::log2(m / r);
}

double skinItaDeg(const Lab& lab) {
    return std::atan2(sane(lab.l) - 50.0, sane(lab.b)) * 180.0 / kPi;
}

const char* skinItaCategory(double itaDeg) {
    const double v = sane(itaDeg);
    if (v > 55.0) return "very light";
    if (v > 41.0) return "light";
    if (v > 28.0) return "intermediate";
    if (v > 10.0) return "tan";
    if (v > -30.0) return "brown";
    return "dark";
}

std::string explainChart(const ChartReport& rep) {
    char buf[384];
    std::snprintf(buf, sizeof(buf),
                  "Chart grade %s: mean dE2000 %.2f, max %.2f (%s), neutral "
                  "mean %.2f, mean chroma ratio %.2f (%s).",
                  rep.grade.c_str(), rep.meanDeltaE, rep.maxDeltaE,
                  rep.worstPatch.c_str(), rep.neutralMeanDeltaE,
                  rep.meanChromaRatio,
                  rep.meanChromaRatio > 1.05 ? "oversaturated"
                  : rep.meanChromaRatio < 0.95 ? "washed out"
                                                : "balanced saturation");
    return buf;
}

} // namespace lumen::color9
