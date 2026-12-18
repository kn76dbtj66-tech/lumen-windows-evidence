#pragma once
// LUMEN media21 — GGX microfacet BRDF MOCK: analytic Cook-Torrance
// specular (GGX/Trowbridge-Reitz distribution, Smith masking-shadowing,
// Schlick and exact dielectric Fresnel), importance sampling of the
// half-vector with its PDF, numeric hemispherical reflectance (furnace
// check), a virtual sphere preview and a suggest-only roughness for a
// target highlight width. Beyond media16's Blinn-Phong relight term.
// Analytic maths only: no renderer, GPU, material capture or display/
// projector/LED/DMX output claim is made.
#include "lumen/ledvideo/frame.hpp"
#include <string>

namespace lumen::media21 {

inline constexpr bool kMicrofacetMockOnly = true;
std::string microfacetMockDisclaimer();

struct GgxVec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const GgxVec3&) const = default;
};
double ggxDot(GgxVec3 a, GgxVec3 b);
double ggxLength(GgxVec3 a);
GgxVec3 ggxNormalize(GgxVec3 a); // zero vector stays zero

// Roughness is perceptual: alpha = roughness^2, clamped to [0.001, 1]
// inside the distribution terms so mirror/diffuse extremes stay finite.
double ggxAlpha(double roughness);

// GGX normal distribution D(h) for cosTheta = n.h in [0,1].
double ggxDistribution(double cosTheta, double roughness);
// Smith G1 for one direction, cosTheta = n.v (or n.l) in [0,1].
double ggxSmithG1(double cosTheta, double roughness);
// Height-correlated Smith G for view+light.
double ggxSmithG(double cosView, double cosLight, double roughness);
// Schlick Fresnel with scalar F0 in [0,1], cosTheta = v.h.
double fresnelSchlick(double cosTheta, double f0);
// Exact unpolarised dielectric Fresnel, eta = n2/n1 > 0, cosI in [0,1].
// Returns 1 under total internal reflection (eta < 1, grazing).
double fresnelDielectric(double cosI, double eta);

// Scalar Cook-Torrance specular BRDF f(n,l,v) (per steradian).
// Zero when l or v is below the horizon or any input is degenerate.
double ggxBrdf(GgxVec3 n, GgxVec3 l, GgxVec3 v, double roughness, double f0);

// Importance-sample a half-vector in tangent space (n = +z) from
// u1,u2 in [0,1). Deterministic pure function of the inputs.
GgxVec3 ggxSampleHalfVector(double u1, double u2, double roughness);
// PDF (per steradian, over half-vector directions) of that sampling.
double ggxHalfVectorPdf(double cosTheta, double roughness);

// Directional-hemispherical reflectance of the specular lobe alone:
// integral over incident directions of f * (n.l) d-omega, estimated by
// deterministic stratified GGX importance sampling (accurate even for
// near-mirror lobes). Energy conservation keeps the
// single-scattering result <= ~1 (furnace test), rising with F0.
double ggxHemisphericalReflectance(double roughness, double f0,
                                   double cosView = 1.0, int strata = 64);

// Virtual preview: shaded sphere (Lambert base + GGX specular) on a
// transparent-black background. Never sent to any output.
ledvideo::Frame ggxRenderSphere(int size, GgxVec3 lightDir, double roughness,
                                double f0,
                                ledvideo::Pixel base = {99, 102, 241, 255});

struct RoughnessSuggestion {
    double roughness = 0.3;
    double achievedHalfAngleDeg = 0;
    double confidence = 0;     // 0..1
    std::string rationale;
};

// Suggest-only: roughness whose GGX lobe falls to half its peak at
// `halfAngleDeg` from the mirror direction (bisection on D). Pure
// advice; no material in any show is modified.
RoughnessSuggestion ggxSuggestRoughness(double halfAngleDeg);

} // namespace lumen::media21
