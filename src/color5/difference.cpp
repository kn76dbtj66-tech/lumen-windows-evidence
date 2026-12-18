// LUMEN color5 — colour-difference implementation. Demo mode only.
#include "lumen/color5/difference.hpp"

#include "lumen/color2/palette_gen.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace lumen::color5 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char ch) { return std::tolower(ch); });
    return s;
}
constexpr double kPi = 3.14159265358979323846;
double deg2rad(double d) { return d * kPi / 180.0; }

} // namespace

const char* deltaEMetricName(DeltaEMetric m) {
    switch (m) {
        case DeltaEMetric::Cie76: return "CIE76";
        case DeltaEMetric::Cie94GraphicArts: return "CIE94 (graphic arts)";
        case DeltaEMetric::Cie94Textiles: return "CIE94 (textiles)";
        case DeltaEMetric::Cmc21: return "CMC(2:1)";
        case DeltaEMetric::Cmc11: return "CMC(1:1)";
        case DeltaEMetric::Ciede2000: return "CIEDE2000";
        case DeltaEMetric::Ciede2000Textiles: return "CIEDE2000 (kL=2)";
        case DeltaEMetric::OkLab: return "OKLab";
    }
    return "unknown";
}

std::optional<DeltaEMetric> deltaEMetricFromName(const std::string& name) {
    const std::string n = lower(name);
    if (n.find("cmc") != std::string::npos)
        return n.find("1:1") != std::string::npos ? DeltaEMetric::Cmc11
                                                  : DeltaEMetric::Cmc21;
    if (n.find("oklab") != std::string::npos) return DeltaEMetric::OkLab;
    if (n.find("2000") != std::string::npos)
        return (n.find("textile") != std::string::npos ||
                n.find("kl=2") != std::string::npos)
                   ? DeltaEMetric::Ciede2000Textiles
                   : DeltaEMetric::Ciede2000;
    if (n.find("94") != std::string::npos)
        return n.find("textile") != std::string::npos
                   ? DeltaEMetric::Cie94Textiles
                   : DeltaEMetric::Cie94GraphicArts;
    if (n.find("76") != std::string::npos) return DeltaEMetric::Cie76;
    return std::nullopt;
}

double deltaECmc(const Lab& ref, const Lab& sample, double l, double c) {
    const double c1 = std::hypot(ref.a, ref.b);
    const double c2 = std::hypot(sample.a, sample.b);
    const double dL = ref.l - sample.l;
    const double dC = c1 - c2;
    const double da = ref.a - sample.a;
    const double db = ref.b - sample.b;
    const double dH2 = std::max(0.0, da * da + db * db - dC * dC);
    const double sl = ref.l < 16.0 ? 0.511
                                   : (0.040975 * ref.l) / (1.0 + 0.01765 * ref.l);
    const double sc = (0.0638 * c1) / (1.0 + 0.0131 * c1) + 0.638;
    const double c14 = std::pow(c1, 4.0);
    const double f = std::sqrt(c14 / (c14 + 1900.0));
    double h1 = std::atan2(ref.b, ref.a) * 180.0 / kPi;
    if (h1 < 0) h1 += 360.0;
    const double t = (h1 >= 164.0 && h1 <= 345.0)
                         ? 0.56 + std::abs(0.2 * std::cos(deg2rad(h1 + 168.0)))
                         : 0.36 + std::abs(0.4 * std::cos(deg2rad(h1 + 35.0)));
    const double sh = sc * (f * t + 1.0 - f);
    const double ll = std::max(1e-9, l), cc = std::max(1e-9, c);
    const double termL = dL / (ll * sl);
    const double termC = dC / (cc * sc);
    const double termH2 = dH2 / (sh * sh);
    return std::sqrt(termL * termL + termC * termC + termH2);
}

double deltaE2000Weighted(const Lab& a, const Lab& b, double kL, double kC,
                          double kH) {
    const double c1 = std::hypot(a.a, a.b);
    const double c2 = std::hypot(b.a, b.b);
    const double cBar = (c1 + c2) / 2.0;
    const double cBar7 = std::pow(cBar, 7.0);
    const double g = 0.5 * (1.0 - std::sqrt(cBar7 / (cBar7 + std::pow(25.0, 7.0))));
    const double a1p = a.a * (1.0 + g);
    const double a2p = b.a * (1.0 + g);
    const double c1p = std::hypot(a1p, a.b);
    const double c2p = std::hypot(a2p, b.b);
    auto hue = [](double ap, double bb) {
        if (ap == 0 && bb == 0) return 0.0;
        double h = std::atan2(bb, ap) * 180.0 / kPi;
        return h < 0 ? h + 360.0 : h;
    };
    const double h1p = hue(a1p, a.b);
    const double h2p = hue(a2p, b.b);
    const double dLp = b.l - a.l;
    const double dCp = c2p - c1p;
    double dhp = 0;
    if (c1p * c2p != 0) {
        dhp = h2p - h1p;
        if (dhp > 180.0) dhp -= 360.0;
        if (dhp < -180.0) dhp += 360.0;
    }
    const double dHp = 2.0 * std::sqrt(c1p * c2p) * std::sin(deg2rad(dhp) / 2.0);
    const double lBar = (a.l + b.l) / 2.0;
    const double cBarP = (c1p + c2p) / 2.0;
    double hBarP;
    if (c1p * c2p == 0) {
        hBarP = h1p + h2p;
    } else if (std::abs(h1p - h2p) <= 180.0) {
        hBarP = (h1p + h2p) / 2.0;
    } else if (h1p + h2p < 360.0) {
        hBarP = (h1p + h2p + 360.0) / 2.0;
    } else {
        hBarP = (h1p + h2p - 360.0) / 2.0;
    }
    const double t = 1.0 - 0.17 * std::cos(deg2rad(hBarP - 30.0)) +
                     0.24 * std::cos(deg2rad(2.0 * hBarP)) +
                     0.32 * std::cos(deg2rad(3.0 * hBarP + 6.0)) -
                     0.20 * std::cos(deg2rad(4.0 * hBarP - 63.0));
    const double dTheta = 30.0 * std::exp(-std::pow((hBarP - 275.0) / 25.0, 2.0));
    const double cBarP7 = std::pow(cBarP, 7.0);
    const double rc = 2.0 * std::sqrt(cBarP7 / (cBarP7 + std::pow(25.0, 7.0)));
    const double sl = 1.0 + (0.015 * std::pow(lBar - 50.0, 2.0)) /
                                std::sqrt(20.0 + std::pow(lBar - 50.0, 2.0));
    const double sc = 1.0 + 0.045 * cBarP;
    const double sh = 1.0 + 0.015 * cBarP * t;
    const double rt = -std::sin(deg2rad(2.0 * dTheta)) * rc;
    const double termL = dLp / (std::max(1e-9, kL) * sl);
    const double termC = dCp / (std::max(1e-9, kC) * sc);
    const double termH = dHp / (std::max(1e-9, kH) * sh);
    const double total = termL * termL + termC * termC + termH * termH +
                         rt * termC * termH;
    return std::sqrt(std::max(0.0, total));
}

double deltaEWeightedLch(const Lab& a, const Lab& b, double wL, double wC,
                         double wH) {
    const double c1 = std::hypot(a.a, a.b);
    const double c2 = std::hypot(b.a, b.b);
    const double dL = a.l - b.l;
    const double dC = c1 - c2;
    const double da = a.a - b.a, db = a.b - b.b;
    const double dH2 = std::max(0.0, da * da + db * db - dC * dC);
    const double tL = dL * wL, tC = dC * wC;
    return std::sqrt(tL * tL + tC * tC + dH2 * wH * wH);
}

double deltaE(const Lab& a, const Lab& b, DeltaEMetric metric) {
    switch (metric) {
        case DeltaEMetric::Cie76: return color::deltaE76(a, b);
        case DeltaEMetric::Cie94GraphicArts: return color::deltaE94(a, b, true);
        case DeltaEMetric::Cie94Textiles: return color::deltaE94(a, b, false);
        case DeltaEMetric::Cmc21: return deltaECmc(a, b, 2.0, 1.0);
        case DeltaEMetric::Cmc11: return deltaECmc(a, b, 1.0, 1.0);
        case DeltaEMetric::Ciede2000: return deltaE2000Weighted(a, b);
        case DeltaEMetric::Ciede2000Textiles: return deltaE2000Weighted(a, b, 2.0);
        case DeltaEMetric::OkLab: {
            const auto la = color2::linearSrgbToOkLab(
                color::xyzToLinearRgb(color::labToXyz(a)));
            const auto lb = color2::linearSrgbToOkLab(
                color::xyzToLinearRgb(color::labToXyz(b)));
            return color2::deltaEOk(la, lb);
        }
    }
    return 0;
}

double deltaE(const Srgb& a, const Srgb& b, DeltaEMetric metric) {
    if (metric == DeltaEMetric::OkLab)
        return color2::deltaEOk(color2::srgbToOkLab(a), color2::srgbToOkLab(b));
    return deltaE(color::srgbToLab(a), color::srgbToLab(b), metric);
}

const char* toleranceVerdictName(ToleranceVerdict v) {
    switch (v) {
        case ToleranceVerdict::Pass: return "pass";
        case ToleranceVerdict::Warn: return "warn";
        case ToleranceVerdict::Fail: return "fail";
    }
    return "unknown";
}

ToleranceVerdict toleranceVerdict(double v, const Tolerance& tol) {
    if (v <= tol.pass) return ToleranceVerdict::Pass;
    if (v <= tol.warn) return ToleranceVerdict::Warn;
    return ToleranceVerdict::Fail;
}

char deltaEGrade(double v) {
    if (v <= 0.5) return 'A';
    if (v <= 1.0) return 'B';
    if (v <= 2.0) return 'C';
    if (v <= 3.5) return 'D';
    if (v <= 6.0) return 'E';
    return 'F';
}

double jndCount(double v) { return std::max(0.0, v) / 2.3; }

const char* perceptibilityName(Perceptibility p) {
    switch (p) {
        case Perceptibility::Imperceptible: return "imperceptible";
        case Perceptibility::Close: return "close";
        case Perceptibility::Noticeable: return "noticeable";
        case Perceptibility::Obvious: return "obvious";
        case Perceptibility::Different: return "different";
    }
    return "unknown";
}

Perceptibility perceptibility(double v) {
    if (v < 1.0) return Perceptibility::Imperceptible;
    if (v < 2.0) return Perceptibility::Close;
    if (v < 3.5) return Perceptibility::Noticeable;
    if (v < 6.0) return Perceptibility::Obvious;
    return Perceptibility::Different;
}

DeltaEStats deltaEStats(std::vector<double> values, double tolerance) {
    DeltaEStats s;
    s.count = values.size();
    if (values.empty()) return s;
    std::sort(values.begin(), values.end());
    s.min = values.front();
    s.max = values.back();
    double sum = 0;
    std::size_t within = 0;
    for (double v : values) {
        sum += v;
        if (v <= tolerance) ++within;
    }
    s.mean = sum / static_cast<double>(values.size());
    const std::size_t n = values.size();
    s.median = n % 2 ? values[n / 2] : (values[n / 2 - 1] + values[n / 2]) / 2.0;
    const std::size_t idx = static_cast<std::size_t>(
        std::min<double>(n - 1, std::ceil(0.95 * n) - 1));
    s.p95 = values[idx];
    s.fractionWithin = static_cast<double>(within) / static_cast<double>(n);
    return s;
}

DeltaEStats comparePalettes(const std::vector<Srgb>& a,
                            const std::vector<Srgb>& b, DeltaEMetric metric,
                            double tolerance) {
    const std::size_t n = std::min(a.size(), b.size());
    std::vector<double> vals;
    vals.reserve(n);
    for (std::size_t i = 0; i < n; ++i) vals.push_back(deltaE(a[i], b[i], metric));
    return deltaEStats(vals, tolerance);
}

std::optional<NearestResult> nearestByMetric(const Srgb& target,
                                             const std::vector<Srgb>& candidates,
                                             DeltaEMetric metric) {
    if (candidates.empty()) return std::nullopt;
    NearestResult best{0, deltaE(target, candidates[0], metric)};
    for (std::size_t i = 1; i < candidates.size(); ++i) {
        const double d = deltaE(target, candidates[i], metric);
        if (d < best.deltaE) best = {i, d};
    }
    return best;
}

std::vector<std::vector<double>> pairwiseDeltaE(const std::vector<Srgb>& colors,
                                                DeltaEMetric metric) {
    std::vector<std::vector<double>> m(colors.size(),
                                       std::vector<double>(colors.size(), 0.0));
    for (std::size_t i = 0; i < colors.size(); ++i)
        for (std::size_t j = 0; j < colors.size(); ++j)
            if (i != j) m[i][j] = deltaE(colors[i], colors[j], metric);
    return m;
}

double minPairwiseDeltaE(const std::vector<Srgb>& colors, DeltaEMetric metric) {
    if (colors.size() < 2) return std::numeric_limits<double>::infinity();
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < colors.size(); ++i)
        for (std::size_t j = i + 1; j < colors.size(); ++j)
            best = std::min(best, deltaE(colors[i], colors[j], metric));
    return best;
}

std::size_t countDistinguishable(const std::vector<Srgb>& colors, double threshold,
                                 DeltaEMetric metric) {
    std::vector<Srgb> kept;
    for (const Srgb& c : colors) {
        bool ok = true;
        for (const Srgb& k : kept)
            if (deltaE(k, c, metric) < threshold) { ok = false; break; }
        if (ok) kept.push_back(c);
    }
    return kept.size();
}

} // namespace lumen::color5
