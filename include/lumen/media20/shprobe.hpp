#pragma once
// LUMEN media20 — real spherical-harmonics lighting probe MOCK.
// Orthonormal real SH basis (no Condon-Shortley phase, documented so the
// l=1 vector mapping is sign-clean), Fibonacci-sphere projection of an
// analytic environment function, Ramamoorthi-Hanrahan irradiance,
// dominant-direction estimate, exact z-rotation of coefficients and a
// suggest-only band-order choice. In-memory math only: no captured
// probe, camera, GPU, display/projector/LED/DMX output, and a suggested
// order is never auto-applied to a show.
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media20 {

inline constexpr bool kShProbeMockOnly = true;
std::string shProbeMockDisclaimer();

inline constexpr int kShMaxOrder = 4;  // bands l = 0..4, 25 coefficients

struct ShVec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const ShVec3&) const = default;
};
double shLength(ShVec3 v);
std::optional<ShVec3> shNormalize(ShVec3 v);  // nullopt: zero/non-finite

// Coefficients are stored band-major: index(l,m) = l*l + l + m,
// m in [-l, l]. A valid vector has size (order+1)^2 for order 0..4.
int shCoefficientCount(int order);            // 0 when order invalid
int shIndex(int l, int m);                    // -1 when invalid
std::optional<int> shOrderOf(const std::vector<double>& coeffs);

// Orthonormal real SH basis value Y_l^m(dir). dir need not be unit
// (it is normalized); zero/non-finite dir or invalid (l,m) yields 0.
double shBasis(int l, int m, ShVec3 dir);

// Evaluate sum c_lm Y_lm(dir); invalid coefficient size yields 0.
double shEvaluate(const std::vector<double>& coeffs, ShVec3 dir);

// Project an analytic radiance function L(dir) onto bands 0..order by
// equal-area Fibonacci quadrature: c = (4pi/N) sum L(d_i) Y(d_i).
// samples is clamped to [64, 262144]. Nullopt on invalid order.
std::optional<std::vector<double>> shProject(
    const std::function<double(ShVec3)>& radiance, int order,
    std::size_t samples = 8192);

// Coefficients of an idealised directional source: c_lm = I * Y_lm(dir)
// (the SH expansion of I * delta(dir)). Nullopt on bad dir/order.
std::optional<std::vector<double>> shDirectionalLight(ShVec3 dir,
                                                      double intensity,
                                                      int order);

// Diffuse irradiance E(n) = sum_l A_l sum_m c_lm Y_lm(n) with the
// Ramamoorthi-Hanrahan clamped-cosine factors A = {pi, 2pi/3, pi/4,
// 0, -pi/24}. For constant radiance L this returns pi*L exactly.
double shIrradiance(const std::vector<double>& coeffs, ShVec3 normal);

// Dominant direction from the l=1 band (proportional to
// (c_1^1, c_1^-1, c_1^0) under this sign convention). Nullopt when the
// band is absent or (near-)zero, i.e. no dominant direction exists.
std::optional<ShVec3> shDominantDirection(const std::vector<double>& coeffs);

// Exact rotation about +z: the returned coefficients g satisfy
// g(d) = f(Rz(-angle) d) for every direction d.
std::vector<double> shRotateZ(const std::vector<double>& coeffs, double angle);

struct ShErrorStats {
    double rmse = 0;
    double maxAbs = 0;
    double meanRadiance = 0;
};
// Reconstruction error of coeffs against the analytic function over a
// Fibonacci sphere (independent offset from the projection lattice).
ShErrorStats shReconstructionError(
    const std::vector<double>& coeffs,
    const std::function<double(ShVec3)>& radiance,
    std::size_t samples = 8192);

struct ShOrderSuggestion {
    int suggestedOrder = 0;
    std::vector<double> rmseByOrder;  // index = order 0..kShMaxOrder
    bool meetsTolerance = false;
    bool suggestOnly = true;
    std::string disclaimer;
};
// Suggest-only: smallest order whose reconstruction RMSE is within
// tolerance (or kShMaxOrder with meetsTolerance=false). Never applied.
ShOrderSuggestion suggestShOrder(
    const std::function<double(ShVec3)>& radiance, double rmseTolerance,
    std::size_t samples = 8192);

}  // namespace lumen::media20
