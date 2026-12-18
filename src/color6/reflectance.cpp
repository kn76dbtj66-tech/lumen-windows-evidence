// LUMEN color6 — reflectance / Kubelka-Munk / Beer-Lambert / reconstruction.
#include "lumen/color6/reflectance.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>

namespace lumen::color6 {
namespace {
using color::clamp01;
using color::clampd;
constexpr std::size_t kN = color3::kSpdSamples;

double sane(double v, double fallback = 0.0) {
    return std::isfinite(v) ? v : fallback;
}
// XYZ with perfect diffuser / bare illuminant normalised to Y = 1.
Xyz rawXyz(const Spd& spd, const Spd& illuminant) {
    double sx = 0, sy = 0, sz = 0, denom = 0;
    for (std::size_t i = 0; i < kN; ++i) {
        const auto cmf = color3::cie1931Cmf(color3::spdWavelength(i));
        const double s = std::max(0.0, sane(illuminant.v[i]));
        denom += s * cmf.y;
        const double p = std::max(0.0, sane(spd.v[i]));
        sx += p * cmf.x; sy += p * cmf.y; sz += p * cmf.z;
    }
    if (denom <= 0) return {0, 0, 0};
    return {sx / denom, sy / denom, sz / denom};
}
Spd productSpd(const Spd& a, const Spd& b) {
    Spd out;
    for (std::size_t i = 0; i < kN; ++i) out.v[i] = sane(a.v[i]) * sane(b.v[i]);
    return out;
}
double sigmoidEdge(double nm, double edgeNm, double widthNm) {
    return 1.0 / (1.0 + std::exp(-(nm - edgeNm) / std::max(widthNm, 1.0)));
}
double gauss(double nm, double center, double fwhm) {
    const double sigma = std::max(fwhm, 1.0) / 2.354820045;
    const double d = (nm - center) / sigma;
    return std::exp(-0.5 * d * d);
}
color::Lab labWithWhite(const Xyz& xyz, const Xyz& white) {
    auto f = [](double t) {
        constexpr double d = 6.0 / 29.0;
        return t > d * d * d ? std::cbrt(t) : t / (3 * d * d) + 4.0 / 29.0;
    };
    const double fx = f(white.x > 0 ? xyz.x / white.x : 0);
    const double fy = f(white.y > 0 ? xyz.y / white.y : 0);
    const double fz = f(white.z > 0 ? xyz.z / white.z : 0);
    return {116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)};
}
} // namespace

Reflectance reflectanceFlat(double r) {
    Reflectance out;
    out.v.fill(clamp01(sane(r)));
    return out;
}
Reflectance reflectanceGaussian(double centerNm, double fwhmNm, double peak,
                                double floorR) {
    Reflectance out;
    for (std::size_t i = 0; i < kN; ++i) {
        const double nm = color3::spdWavelength(i);
        out.v[i] = clamp01(floorR + (peak - floorR) * gauss(nm, centerNm, fwhmNm));
    }
    return out;
}

std::vector<std::string> pigmentNames() {
    return {"titanium white", "carbon black", "ultramarine", "phthalo green",
            "cadmium yellow", "cadmium red", "quinacridone magenta",
            "phthalo cyan", "yellow ochre", "dioxazine violet"};
}
std::optional<Reflectance> pigmentReflectance(const std::string& name) {
    std::string n;
    for (char ch : name) n += static_cast<char>(std::tolower((unsigned char)ch));
    Reflectance out;
    auto shape = [&](const std::function<double(double)>& f) {
        for (std::size_t i = 0; i < kN; ++i)
            out.v[i] = clamp01(f(color3::spdWavelength(i)));
        return out;
    };
    // Original parametric curves evoking each pigment family (not measured).
    if (n == "titanium white") return reflectanceFlat(0.95);
    if (n == "carbon black") return reflectanceFlat(0.04);
    if (n == "ultramarine")
        return shape([](double nm) {
            return 0.03 + 0.55 * gauss(nm, 455, 90) + 0.10 * sigmoidEdge(nm, 680, 30);
        });
    if (n == "phthalo green")
        return shape([](double nm) {
            return 0.02 + 0.50 * gauss(nm, 515, 80) + 0.06 * gauss(nm, 450, 60);
        });
    if (n == "cadmium yellow")
        return shape([](double nm) { return 0.03 + 0.85 * sigmoidEdge(nm, 505, 12); });
    if (n == "cadmium red")
        return shape([](double nm) { return 0.03 + 0.80 * sigmoidEdge(nm, 605, 14); });
    if (n == "quinacridone magenta")
        return shape([](double nm) {
            return 0.04 + 0.45 * gauss(nm, 440, 70) + 0.65 * sigmoidEdge(nm, 620, 25);
        });
    if (n == "phthalo cyan")
        return shape([](double nm) {
            return 0.03 + 0.55 * gauss(nm, 485, 90) + 0.10 * gauss(nm, 420, 50);
        });
    if (n == "yellow ochre")
        return shape([](double nm) { return 0.05 + 0.55 * sigmoidEdge(nm, 540, 35); });
    if (n == "dioxazine violet")
        return shape([](double nm) {
            return 0.02 + 0.35 * gauss(nm, 430, 60) + 0.25 * sigmoidEdge(nm, 660, 30);
        });
    return std::nullopt;
}

bool isValidReflectance(const Reflectance& r, double eps) {
    for (double v : r.v)
        if (!std::isfinite(v) || v < -eps || v > 1 + eps) return false;
    return true;
}
Reflectance clampReflectance(const Reflectance& r) {
    Reflectance out;
    for (std::size_t i = 0; i < kN; ++i) out.v[i] = clamp01(sane(r.v[i]));
    return out;
}

Xyz reflectanceToXyz(const Reflectance& r, const Spd& illuminant) {
    return rawXyz(productSpd(clampReflectance(r), illuminant), illuminant);
}
Srgb reflectancePreview(const Reflectance& r, const Spd& illuminant) {
    Xyz xyz = reflectanceToXyz(r, illuminant);
    if (const auto xy = illuminant.toXy())
        xyz = color::adaptBradfordXy(xyz, *xy,
                                     color::whiteXy(color::WhitePoint::D65));
    return color::xyzToSrgb(xyz);
}

// ------------------------------------------------------------- Kubelka-Munk
Spd kmKsFromReflectance(const Reflectance& r) {
    Spd ks;
    for (std::size_t i = 0; i < kN; ++i) {
        const double v = clampd(sane(r.v[i]), 1e-4, 1.0);
        ks.v[i] = (1 - v) * (1 - v) / (2 * v);
    }
    return ks;
}
Reflectance kmReflectanceFromKs(const Spd& ks) {
    Reflectance out;
    for (std::size_t i = 0; i < kN; ++i) {
        const double k = std::max(0.0, sane(ks.v[i]));
        out.v[i] = clamp01(1 + k - std::sqrt(k * k + 2 * k));
    }
    return out;
}
KmMixResult kmMix(const std::vector<PaintMix>& paints) {
    KmMixResult res;
    Spd ks{};
    double total = 0;
    for (const auto& p : paints) {
        const double c = std::max(0.0, sane(p.concentration));
        if (c <= 0) continue;
        const Spd pks = kmKsFromReflectance(p.reflectance);
        for (std::size_t i = 0; i < kN; ++i) ks.v[i] += c * pks.v[i];
        total += c;
    }
    if (total <= 0) {
        res.reflectance = reflectanceFlat(0.5);
        return res;
    }
    for (double& v : ks.v) v /= total;
    res.reflectance = kmReflectanceFromKs(ks);
    res.valid = true;
    return res;
}
std::vector<Reflectance> kmTintSeries(const Reflectance& paint, int steps) {
    std::vector<Reflectance> out;
    steps = std::clamp(steps, 1, 64);
    const Reflectance white = reflectanceFlat(0.95);
    for (int i = 0; i <= steps; ++i) {
        const double t = double(i) / steps;
        out.push_back(kmMix({{paint, 1 - t}, {white, t}}).reflectance);
    }
    return out;
}
std::vector<Reflectance> kmShadeSeries(const Reflectance& paint, int steps) {
    std::vector<Reflectance> out;
    steps = std::clamp(steps, 1, 64);
    const Reflectance black = reflectanceFlat(0.04);
    for (int i = 0; i <= steps; ++i) {
        const double t = double(i) / steps;
        out.push_back(kmMix({{paint, 1 - t}, {black, t}}).reflectance);
    }
    return out;
}

KmPigment kmPigmentFromReflectance(const Reflectance& r, double scattering) {
    KmPigment p;
    const double s = std::max(1e-6, sane(scattering, 1.0));
    const Spd ks = kmKsFromReflectance(r);
    for (std::size_t i = 0; i < kN; ++i) {
        p.s.v[i] = s;
        p.k.v[i] = ks.v[i] * s;
    }
    return p;
}
Reflectance kmReflectance(const KmPigment& p) {
    Spd ks;
    for (std::size_t i = 0; i < kN; ++i)
        ks.v[i] = std::max(0.0, sane(p.k.v[i])) /
                  std::max(1e-12, sane(p.s.v[i], 1e-12));
    return kmReflectanceFromKs(ks);
}
KmMixResult kmMixTwoConstant(const std::vector<KmPigment>& pigments,
                             const std::vector<double>& concentrations) {
    KmMixResult res;
    if (pigments.empty() || pigments.size() != concentrations.size()) {
        res.reflectance = reflectanceFlat(0.5);
        return res;
    }
    KmPigment mix;
    double total = 0;
    for (std::size_t j = 0; j < pigments.size(); ++j) {
        const double c = std::max(0.0, sane(concentrations[j]));
        total += c;
        for (std::size_t i = 0; i < kN; ++i) {
            mix.k.v[i] += c * std::max(0.0, sane(pigments[j].k.v[i]));
            mix.s.v[i] += c * std::max(0.0, sane(pigments[j].s.v[i]));
        }
    }
    if (total <= 0) {
        res.reflectance = reflectanceFlat(0.5);
        return res;
    }
    res.reflectance = kmReflectance(mix);
    res.valid = true;
    return res;
}
Reflectance kmFiniteLayer(const KmPigment& p, double thickness,
                          const Reflectance& substrate) {
    Reflectance out;
    const double x = std::max(0.0, sane(thickness));
    for (std::size_t i = 0; i < kN; ++i) {
        const double s = std::max(1e-12, sane(p.s.v[i], 1e-12));
        const double ks = std::max(0.0, sane(p.k.v[i])) / s;
        const double a = 1 + ks;
        const double b = std::sqrt(std::max(0.0, a * a - 1));
        const double rg = clamp01(sane(substrate.v[i]));
        if (x <= 0) { out.v[i] = rg; continue; }
        const double bx = b * s * x;
        double coth;
        if (bx > 20) coth = 1.0;
        else if (bx < 1e-6) coth = 1.0 / std::max(bx, 1e-12);
        else coth = 1.0 / std::tanh(bx);
        const double num = 1 - rg * (a - b * coth);
        const double den = a - rg + b * coth;
        out.v[i] = clamp01(den != 0 ? num / den : rg);
    }
    return out;
}

// ------------------------------------------------------------ Beer-Lambert
Transmittance stackTransmittance(const std::vector<Transmittance>& layers) {
    Transmittance out;
    out.v.fill(1.0);
    for (const auto& layer : layers)
        for (std::size_t i = 0; i < kN; ++i)
            out.v[i] *= clamp01(sane(layer.v[i]));
    return out;
}
Spd opticalDensity(const Transmittance& t) {
    Spd od;
    for (std::size_t i = 0; i < kN; ++i)
        od.v[i] = -std::log10(clampd(sane(t.v[i]), 1e-9, 1.0));
    return od;
}
Transmittance transmittanceFromDensity(const Spd& od) {
    Transmittance t;
    for (std::size_t i = 0; i < kN; ++i)
        t.v[i] = clamp01(std::pow(10.0, -std::max(0.0, sane(od.v[i]))));
    return t;
}
Transmittance scalePathLength(const Transmittance& t, double factor) {
    Transmittance out;
    const double f = std::max(0.0, sane(factor));
    for (std::size_t i = 0; i < kN; ++i)
        out.v[i] = clamp01(std::pow(clamp01(sane(t.v[i])), f));
    return out;
}
double meanTransmittance(const Transmittance& t) {
    double s = 0;
    for (double v : t.v) s += clamp01(sane(v));
    return s / kN;
}
double luminousTransmittance(const Transmittance& t, const Spd& illuminant) {
    return rawXyz(productSpd(clampReflectance(t), illuminant), illuminant).y;
}
Xyz gelledIlluminantXyz(const Spd& illuminant,
                        const std::vector<Transmittance>& gels) {
    const Transmittance stack = stackTransmittance(gels);
    return rawXyz(productSpd(illuminant, stack), illuminant);
}

// ------------------------------------------------------ reconstruction
ReconstructionResult reconstructReflectance(const Xyz& target,
                                            const Spd& illuminant,
                                            double smoothness) {
    ReconstructionResult res;
    if (!target.isFinite() || illuminant.isBlack()) {
        res.reflectance = reflectanceFlat(0.5);
        return res;
    }
    // Basis: constant + Gaussians across the visible range.
    constexpr int kBasis = 13;
    double basis[kN][kBasis];
    for (std::size_t i = 0; i < kN; ++i) {
        const double nm = color3::spdWavelength(i);
        basis[i][0] = 1.0;
        for (int j = 1; j < kBasis; ++j)
            basis[i][j] = gauss(nm, 400.0 + (j - 1) * 32.5, 90.0);
    }
    // A: XYZ of each basis function under the illuminant.
    double aMat[3][kBasis] = {};
    for (int j = 0; j < kBasis; ++j) {
        Reflectance r;
        for (std::size_t i = 0; i < kN; ++i) r.v[i] = basis[i][j];
        const Xyz xyz = reflectanceToXyz(r, illuminant);
        aMat[0][j] = xyz.x; aMat[1][j] = xyz.y; aMat[2][j] = xyz.z;
    }
    // Smoothness Gram matrix G = B^T L^T L B (second differences).
    double gram[kBasis][kBasis] = {};
    for (std::size_t i = 1; i + 1 < kN; ++i) {
        double d[kBasis];
        for (int j = 0; j < kBasis; ++j)
            d[j] = basis[i - 1][j] - 2 * basis[i][j] + basis[i + 1][j];
        for (int p = 0; p < kBasis; ++p)
            for (int q = 0; q < kBasis; ++q) gram[p][q] += d[p] * d[q];
    }
    const double lambda = 1e-4 * std::max(0.0, sane(smoothness, 1.0));
    const double wgt[3] = {1.0, 1.0, 0.6};
    const double tgt[3] = {target.x, target.y, target.z};
    // Hessian H = A^T W A + lambda G + ridge; gradient = H c - A^T W tgt.
    double hess[kBasis][kBasis] = {};
    double rhs[kBasis] = {};
    for (int p = 0; p < kBasis; ++p) {
        for (int q = 0; q < kBasis; ++q) {
            double s = lambda * gram[p][q] + (p == q ? 1e-9 : 0.0);
            for (int r2 = 0; r2 < 3; ++r2) s += wgt[r2] * aMat[r2][p] * aMat[r2][q];
            hess[p][q] = s;
        }
        double s = 0;
        for (int r2 = 0; r2 < 3; ++r2) s += wgt[r2] * aMat[r2][p] * tgt[r2];
        rhs[p] = s;
    }
    double lip = 0; // Frobenius bound on the Lipschitz constant
    for (int p = 0; p < kBasis; ++p)
        for (int q = 0; q < kBasis; ++q) lip += hess[p][q] * hess[p][q];
    lip = std::sqrt(lip);
    const double step = lip > 0 ? 1.0 / lip : 0.0;
    double coeff[kBasis] = {};
    coeff[0] = clampd(target.y, 0.0, 1.0);
    constexpr int kIter = 4000;
    for (int iter = 0; iter < kIter; ++iter) {
        double grad[kBasis];
        double maxGrad = 0;
        for (int p = 0; p < kBasis; ++p) {
            double s = -rhs[p];
            for (int q = 0; q < kBasis; ++q) s += hess[p][q] * coeff[q];
            grad[p] = s;
            maxGrad = std::max(maxGrad, std::abs(s));
        }
        for (int p = 0; p < kBasis; ++p)
            coeff[p] = std::max(0.0, coeff[p] - step * grad[p]);
        res.iterations = iter + 1;
        if (maxGrad * step < 1e-12) break;
    }
    Reflectance r;
    for (std::size_t i = 0; i < kN; ++i) {
        double s = 0;
        for (int j = 0; j < kBasis; ++j) s += coeff[j] * basis[i][j];
        r.v[i] = clamp01(s);
    }
    res.reflectance = r;
    res.achievedXyz = reflectanceToXyz(r, illuminant);
    const Xyz white = reflectanceToXyz(reflectanceFlat(1.0), illuminant);
    res.deltaE2000 = color::deltaE2000(labWithWhite(res.achievedXyz, white),
                                       labWithWhite(target, white));
    res.valid = true;
    return res;
}

double metamerismIndex(const Reflectance& a, const Reflectance& b,
                       const Spd& illuminantA, const Spd& illuminantB) {
    // Colour difference under B for a pair (assumed matched under A);
    // illuminantA is accepted for call-site clarity/future weighting.
    (void)illuminantA;
    const Xyz white = reflectanceToXyz(reflectanceFlat(1.0), illuminantB);
    return color::deltaE2000(
        labWithWhite(reflectanceToXyz(a, illuminantB), white),
        labWithWhite(reflectanceToXyz(b, illuminantB), white));
}

} // namespace lumen::color6
