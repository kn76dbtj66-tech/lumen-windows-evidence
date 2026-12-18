#include "lumen/media20/shprobe.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media20 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite3(ShVec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
// Associated Legendre P_l^m(x) WITHOUT the Condon-Shortley (-1)^m phase,
// via the standard three-term recurrences. m >= 0.
double legendreP(int l, int m, double x) {
    double pmm = 1.0;
    if (m > 0) {
        const double somx2 = std::sqrt(std::max(0.0, (1.0 - x) * (1.0 + x)));
        double fact = 1.0;
        for (int i = 1; i <= m; ++i) {
            pmm *= fact * somx2;  // (2i-1)!! * (1-x^2)^(m/2), positive
            fact += 2.0;
        }
    }
    if (l == m) return pmm;
    double pmmp1 = x * (2.0 * m + 1.0) * pmm;
    if (l == m + 1) return pmmp1;
    double pll = 0.0;
    for (int ll = m + 2; ll <= l; ++ll) {
        pll = (x * (2.0 * ll - 1.0) * pmmp1 - (ll + m - 1.0) * pmm) /
              (ll - m);
        pmm = pmmp1;
        pmmp1 = pll;
    }
    return pll;
}
double factorialRatio(int l, int m) {  // (l-m)! / (l+m)!
    double r = 1.0;
    for (int i = l - m + 1; i <= l + m; ++i) r /= static_cast<double>(i);
    return r;
}
// Equal-area Fibonacci directions; `offset` decorrelates lattices.
std::vector<ShVec3> fibonacciSphere(std::size_t n, double offset) {
    std::vector<ShVec3> dirs;
    dirs.reserve(n);
    const double golden = kPi * (3.0 - std::sqrt(5.0));
    for (std::size_t i = 0; i < n; ++i) {
        const double y = 1.0 - 2.0 * (static_cast<double>(i) + 0.5) /
                                   static_cast<double>(n);
        const double r = std::sqrt(std::max(0.0, 1.0 - y * y));
        const double phi = golden * static_cast<double>(i) + offset;
        dirs.push_back({r * std::cos(phi), y, r * std::sin(phi)});
    }
    return dirs;
}
std::size_t clampSamples(std::size_t s) {
    return std::clamp<std::size_t>(s, 64, 262144);
}
}  // namespace

std::string shProbeMockDisclaimer() {
    return "spherical-harmonics probe mock only: analytic in-memory "
           "projection, no captured probe or physical output; suggested "
           "band order is never auto-applied";
}
double shLength(ShVec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
std::optional<ShVec3> shNormalize(ShVec3 v) {
    if (!finite3(v)) return std::nullopt;
    const double len = shLength(v);
    if (!(len > 0.0) || !std::isfinite(len)) return std::nullopt;
    return ShVec3{v.x / len, v.y / len, v.z / len};
}
int shCoefficientCount(int order) {
    if (order < 0 || order > kShMaxOrder) return 0;
    return (order + 1) * (order + 1);
}
int shIndex(int l, int m) {
    if (l < 0 || l > kShMaxOrder || m < -l || m > l) return -1;
    return l * l + l + m;
}
std::optional<int> shOrderOf(const std::vector<double>& coeffs) {
    for (int order = 0; order <= kShMaxOrder; ++order)
        if (coeffs.size() ==
            static_cast<std::size_t>(shCoefficientCount(order)))
            return order;
    return std::nullopt;
}
double shBasis(int l, int m, ShVec3 dir) {
    if (shIndex(l, m) < 0) return 0.0;
    const auto d = shNormalize(dir);
    if (!d) return 0.0;
    const int am = std::abs(m);
    const double k = std::sqrt((2.0 * l + 1.0) / (4.0 * kPi) *
                               factorialRatio(l, am));
    const double p = legendreP(l, am, std::clamp(d->z, -1.0, 1.0));
    if (m == 0) return k * p;
    const double phi = std::atan2(d->y, d->x);
    const double trig = (m > 0) ? std::cos(am * phi) : std::sin(am * phi);
    return std::sqrt(2.0) * k * p * trig;
}
double shEvaluate(const std::vector<double>& coeffs, ShVec3 dir) {
    const auto order = shOrderOf(coeffs);
    if (!order) return 0.0;
    double sum = 0.0;
    for (int l = 0; l <= *order; ++l)
        for (int m = -l; m <= l; ++m)
            sum += coeffs[static_cast<std::size_t>(shIndex(l, m))] *
                   shBasis(l, m, dir);
    return sum;
}
std::optional<std::vector<double>> shProject(
    const std::function<double(ShVec3)>& radiance, int order,
    std::size_t samples) {
    if (shCoefficientCount(order) == 0 || !radiance) return std::nullopt;
    const std::size_t n = clampSamples(samples);
    std::vector<double> coeffs(
        static_cast<std::size_t>(shCoefficientCount(order)), 0.0);
    const double weight = 4.0 * kPi / static_cast<double>(n);
    for (const ShVec3 d : fibonacciSphere(n, 0.0)) {
        const double L = radiance(d);
        if (!std::isfinite(L)) continue;
        for (int l = 0; l <= order; ++l)
            for (int m = -l; m <= l; ++m)
                coeffs[static_cast<std::size_t>(shIndex(l, m))] +=
                    weight * L * shBasis(l, m, d);
    }
    return coeffs;
}
std::optional<std::vector<double>> shDirectionalLight(ShVec3 dir,
                                                      double intensity,
                                                      int order) {
    if (shCoefficientCount(order) == 0 || !shNormalize(dir) ||
        !std::isfinite(intensity))
        return std::nullopt;
    std::vector<double> coeffs(
        static_cast<std::size_t>(shCoefficientCount(order)), 0.0);
    for (int l = 0; l <= order; ++l)
        for (int m = -l; m <= l; ++m)
            coeffs[static_cast<std::size_t>(shIndex(l, m))] =
                intensity * shBasis(l, m, dir);
    return coeffs;
}
double shIrradiance(const std::vector<double>& coeffs, ShVec3 normal) {
    const auto order = shOrderOf(coeffs);
    if (!order || !shNormalize(normal)) return 0.0;
    static constexpr double kA[kShMaxOrder + 1] = {
        kPi, 2.0 * kPi / 3.0, kPi / 4.0, 0.0, -kPi / 24.0};
    double sum = 0.0;
    for (int l = 0; l <= *order; ++l)
        for (int m = -l; m <= l; ++m)
            sum += kA[l] *
                   coeffs[static_cast<std::size_t>(shIndex(l, m))] *
                   shBasis(l, m, normal);
    return sum;
}
std::optional<ShVec3> shDominantDirection(
    const std::vector<double>& coeffs) {
    const auto order = shOrderOf(coeffs);
    if (!order || *order < 1) return std::nullopt;
    const ShVec3 v{coeffs[static_cast<std::size_t>(shIndex(1, 1))],
                   coeffs[static_cast<std::size_t>(shIndex(1, -1))],
                   coeffs[static_cast<std::size_t>(shIndex(1, 0))]};
    // Near-zero is relative to total coefficient energy, so quadrature
    // noise on a constant environment yields no spurious direction.
    double energy = 0;
    for (double c : coeffs) energy += c * c;
    if (shLength(v) <= 1e-3 * std::sqrt(energy)) return std::nullopt;
    return shNormalize(v);
}
std::vector<double> shRotateZ(const std::vector<double>& coeffs,
                              double angle) {
    const auto order = shOrderOf(coeffs);
    if (!order || !std::isfinite(angle)) return coeffs;
    std::vector<double> out = coeffs;
    for (int l = 1; l <= *order; ++l)
        for (int m = 1; m <= l; ++m) {
            const double a = coeffs[static_cast<std::size_t>(shIndex(l, m))];
            const double b = coeffs[static_cast<std::size_t>(shIndex(l, -m))];
            const double c = std::cos(m * angle), s = std::sin(m * angle);
            out[static_cast<std::size_t>(shIndex(l, m))] = a * c - b * s;
            out[static_cast<std::size_t>(shIndex(l, -m))] = a * s + b * c;
        }
    return out;
}
ShErrorStats shReconstructionError(
    const std::vector<double>& coeffs,
    const std::function<double(ShVec3)>& radiance, std::size_t samples) {
    ShErrorStats stats;
    if (!shOrderOf(coeffs) || !radiance) return stats;
    const std::size_t n = clampSamples(samples);
    double sq = 0.0, mean = 0.0;
    for (const ShVec3 d : fibonacciSphere(n, 1.2345)) {
        const double L = radiance(d);
        if (!std::isfinite(L)) continue;
        const double err = shEvaluate(coeffs, d) - L;
        sq += err * err;
        mean += L;
        stats.maxAbs = std::max(stats.maxAbs, std::abs(err));
    }
    stats.rmse = std::sqrt(sq / static_cast<double>(n));
    stats.meanRadiance = mean / static_cast<double>(n);
    return stats;
}
ShOrderSuggestion suggestShOrder(
    const std::function<double(ShVec3)>& radiance, double rmseTolerance,
    std::size_t samples) {
    ShOrderSuggestion s;
    s.disclaimer = shProbeMockDisclaimer();
    s.suggestedOrder = kShMaxOrder;
    for (int order = 0; order <= kShMaxOrder; ++order) {
        const auto coeffs = shProject(radiance, order, samples);
        const double rmse =
            coeffs ? shReconstructionError(*coeffs, radiance, samples).rmse
                   : 1e30;
        s.rmseByOrder.push_back(rmse);
        if (!s.meetsTolerance && rmse <= rmseTolerance) {
            s.suggestedOrder = order;
            s.meetsTolerance = true;
        }
    }
    return s;
}

}  // namespace lumen::media20
