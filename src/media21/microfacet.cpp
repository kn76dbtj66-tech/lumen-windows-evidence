// LUMEN media21 — GGX microfacet BRDF MOCK implementation. See header.
#include "lumen/media21/microfacet.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media21 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite(double v) { return std::isfinite(v); }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
} // namespace

std::string microfacetMockDisclaimer() {
    return "mock only: analytic GGX microfacet maths; no renderer, GPU, "
           "material capture or physical output";
}

double ggxDot(GgxVec3 a, GgxVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double ggxLength(GgxVec3 a) { return std::sqrt(ggxDot(a, a)); }
GgxVec3 ggxNormalize(GgxVec3 a) {
    const double len = ggxLength(a);
    if (!finite(len) || len <= 0) return {};
    return {a.x / len, a.y / len, a.z / len};
}

double ggxAlpha(double roughness) {
    if (!finite(roughness)) return 0.001;
    const double r = std::clamp(roughness, 0.0, 1.0);
    return std::clamp(r * r, 0.001, 1.0);
}

double ggxDistribution(double cosTheta, double roughness) {
    if (!finite(cosTheta) || cosTheta <= 0) return 0;
    const double c = clamp01(cosTheta);
    const double a = ggxAlpha(roughness);
    const double a2 = a * a;
    const double denom = c * c * (a2 - 1.0) + 1.0;
    return a2 / (kPi * denom * denom);
}

double ggxSmithG1(double cosTheta, double roughness) {
    if (!finite(cosTheta) || cosTheta <= 0) return 0;
    const double c = clamp01(cosTheta);
    const double a = ggxAlpha(roughness);
    const double tan2 = (1.0 - c * c) / (c * c);
    return 2.0 / (1.0 + std::sqrt(1.0 + a * a * tan2));
}

double ggxSmithG(double cosView, double cosLight, double roughness) {
    if (!finite(cosView) || !finite(cosLight) || cosView <= 0 || cosLight <= 0) {
        return 0;
    }
    const double a = ggxAlpha(roughness);
    auto lambda = [&](double cosTheta) {
        const double c = clamp01(cosTheta);
        const double tan2 = (1.0 - c * c) / (c * c);
        return 0.5 * (-1.0 + std::sqrt(1.0 + a * a * tan2));
    };
    // Height-correlated Smith: G = 1 / (1 + Lambda(v) + Lambda(l)).
    return 1.0 / (1.0 + lambda(cosView) + lambda(cosLight));
}

double fresnelSchlick(double cosTheta, double f0) {
    if (!finite(cosTheta) || !finite(f0)) return 0;
    const double c = clamp01(cosTheta);
    const double f = clamp01(f0);
    const double m = 1.0 - c;
    const double m5 = m * m * m * m * m;
    return f + (1.0 - f) * m5;
}

double fresnelDielectric(double cosI, double eta) {
    if (!finite(cosI) || !finite(eta) || eta <= 0) return 0;
    const double c = clamp01(cosI);
    const double sin2I = 1.0 - c * c;
    const double sin2T = sin2I / (eta * eta);
    if (sin2T >= 1.0) return 1.0; // total internal reflection
    const double cosT = std::sqrt(1.0 - sin2T);
    const double rs = (c - eta * cosT) / (c + eta * cosT);
    const double rp = (eta * c - cosT) / (eta * c + cosT);
    return 0.5 * (rs * rs + rp * rp);
}

double ggxBrdf(GgxVec3 n, GgxVec3 l, GgxVec3 v, double roughness, double f0) {
    const GgxVec3 nn = ggxNormalize(n);
    const GgxVec3 ll = ggxNormalize(l);
    const GgxVec3 vv = ggxNormalize(v);
    if (ggxLength(nn) == 0 || ggxLength(ll) == 0 || ggxLength(vv) == 0 ||
        !finite(roughness) || !finite(f0)) {
        return 0;
    }
    const double ndl = ggxDot(nn, ll);
    const double ndv = ggxDot(nn, vv);
    if (ndl <= 0 || ndv <= 0) return 0;
    const GgxVec3 h = ggxNormalize({ll.x + vv.x, ll.y + vv.y, ll.z + vv.z});
    if (ggxLength(h) == 0) return 0;
    const double ndh = clamp01(ggxDot(nn, h));
    const double vdh = clamp01(ggxDot(vv, h));
    const double d = ggxDistribution(ndh, roughness);
    const double g = ggxSmithG(ndv, ndl, roughness);
    const double f = fresnelSchlick(vdh, f0);
    return d * g * f / (4.0 * ndl * ndv);
}

GgxVec3 ggxSampleHalfVector(double u1, double u2, double roughness) {
    if (!finite(u1) || !finite(u2) || !finite(roughness)) return {0, 0, 1};
    const double a = ggxAlpha(roughness);
    const double u = std::clamp(u1, 0.0, 1.0 - 1e-12);
    const double phi = 2.0 * kPi * std::clamp(u2, 0.0, 1.0);
    // Inversion of the GGX CDF: cos^2 = (1-u) / (1 + (a^2-1) u).
    const double cos2 = (1.0 - u) / (1.0 + (a * a - 1.0) * u);
    const double cosTheta = std::sqrt(std::clamp(cos2, 0.0, 1.0));
    const double sinTheta = std::sqrt(std::max(0.0, 1.0 - cos2));
    return {sinTheta * std::cos(phi), sinTheta * std::sin(phi), cosTheta};
}

double ggxHalfVectorPdf(double cosTheta, double roughness) {
    if (!finite(cosTheta) || cosTheta <= 0) return 0;
    return ggxDistribution(cosTheta, roughness) * clamp01(cosTheta);
}

double ggxHemisphericalReflectance(double roughness, double f0, double cosView,
                                   int strata) {
    if (!finite(roughness) || !finite(f0) || !finite(cosView) || cosView <= 0 ||
        strata < 4) {
        return 0;
    }
    const int n = std::min(strata, 512);
    const double cv = clamp01(cosView);
    const double sv = std::sqrt(std::max(0.0, 1.0 - cv * cv));
    const GgxVec3 view{sv, 0, cv};
    double sum = 0;
    // Stratified importance sampling of half-vectors in tangent space.
    // Reflecting v about h gives l; with pdf_l = D*(n.h)/(4 v.h) the
    // estimator f*(n.l)/pdf_l simplifies to F*G*(v.h)/((n.v)(n.h)).
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            const GgxVec3 h = ggxSampleHalfVector((i + 0.5) / n, (j + 0.5) / n,
                                                  roughness);
            const double vdh = ggxDot(view, h);
            if (vdh <= 0 || h.z <= 0) continue;
            const GgxVec3 light{2.0 * vdh * h.x - view.x,
                                2.0 * vdh * h.y - view.y,
                                2.0 * vdh * h.z - view.z};
            if (light.z <= 0) continue; // below horizon: no contribution
            const double f = fresnelSchlick(vdh, f0);
            const double g = ggxSmithG(cv, light.z, roughness);
            sum += f * g * vdh / (cv * h.z);
        }
    }
    return sum / (double(n) * double(n));
}

ledvideo::Frame ggxRenderSphere(int size, GgxVec3 lightDir, double roughness,
                                double f0, ledvideo::Pixel base) {
    if (size <= 0 || size > 1024) return {};
    const GgxVec3 light = ggxNormalize(lightDir);
    ledvideo::Frame frame(size, size, {0, 0, 0, 0});
    auto channel = [](double v) { return std::uint8_t(std::clamp(v, 0.0, 255.0)); };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double u = 2.0 * (x + 0.5) / size - 1.0;
            const double v = 1.0 - 2.0 * (y + 0.5) / size;
            const double r2 = u * u + v * v;
            if (r2 > 1.0) continue;
            const GgxVec3 normal{u, v, std::sqrt(1.0 - r2)};
            const GgxVec3 view{0, 0, 1};
            const double ndl = std::max(0.0, ggxDot(normal, light));
            const double spec = ggxBrdf(normal, light, view, roughness, f0) * ndl;
            const double diffuse = ndl / kPi;
            // Radiance scale chosen so a rough dielectric reads mid-grey
            // and the highlight saturates gracefully (preview only).
            const double kd = 1.0 - clamp01(f0);
            frame.set(x, y,
                      {channel(base.r * kd * diffuse * kPi * 0.85 + 255 * spec),
                       channel(base.g * kd * diffuse * kPi * 0.85 + 255 * spec),
                       channel(base.b * kd * diffuse * kPi * 0.85 + 255 * spec),
                       255});
        }
    }
    return frame;
}

RoughnessSuggestion ggxSuggestRoughness(double halfAngleDeg) {
    RoughnessSuggestion out;
    if (!finite(halfAngleDeg) || halfAngleDeg <= 0 || halfAngleDeg >= 90) {
        out.rationale = "half-angle outside (0,90) degrees; no suggestion";
        return out;
    }
    const double cosHalf = std::cos(halfAngleDeg * kPi / 180.0);
    auto ratio = [&](double roughness) {
        const double peak = ggxDistribution(1.0, roughness);
        return peak > 0 ? ggxDistribution(cosHalf, roughness) / peak : 0.0;
    };
    // ratio grows monotonically with roughness: bisect for ratio = 0.5.
    double lo = 0.01, hi = 1.0;
    if (ratio(hi) < 0.5) {
        out.roughness = 1.0;
        out.confidence = 0.4;
        out.rationale = "even roughness 1 keeps the lobe above half at that "
                        "angle; clamped (suggest-only)";
    } else {
        for (int i = 0; i < 60; ++i) {
            const double mid = 0.5 * (lo + hi);
            if (ratio(mid) < 0.5) lo = mid;
            else hi = mid;
        }
        out.roughness = 0.5 * (lo + hi);
        out.confidence = 0.95;
        out.rationale = "roughness bisected so D falls to half peak at the "
                        "target angle (suggest-only)";
    }
    // Report the achieved half-angle for the chosen roughness.
    double aLo = 0.0, aHi = 90.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (aLo + aHi);
        const double r = ggxDistribution(std::cos(mid * kPi / 180.0), out.roughness) /
                         ggxDistribution(1.0, out.roughness);
        if (r > 0.5) aLo = mid;
        else aHi = mid;
    }
    out.achievedHalfAngleDeg = 0.5 * (aLo + aHi);
    return out;
}

} // namespace lumen::media21
