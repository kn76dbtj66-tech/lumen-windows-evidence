// LUMEN audio17 — interpolation & local regression: natural cubic spline,
// monotone PCHIP (Fritsch-Carlson), Akima, barycentric Lagrange, Gaussian
// RBF interpolation, Savitzky-Golay smoothing/derivatives. For preview
// envelopes/curves only; no capture, no output.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio17 {

// Natural cubic spline (second derivative zero at both ends).
class CubicSpline17 {
public:
    bool build(std::span<const double> x, std::span<const double> y);
    bool valid() const { return valid_; }
    double eval(double xq) const;        // clamped extrapolation
    double derivative(double xq) const;
    std::size_t knots() const { return x_.size(); }

private:
    std::vector<double> x_, y_, m_;  // m = second derivatives
    bool valid_ = false;
};

// Monotone piecewise cubic Hermite (PCHIP): preserves monotonicity of data.
class Pchip17 {
public:
    bool build(std::span<const double> x, std::span<const double> y);
    bool valid() const { return valid_; }
    double eval(double xq) const;
    double derivative(double xq) const;

private:
    std::vector<double> x_, y_, d_;  // d = knot slopes
    bool valid_ = false;
};

// Akima local cubic interpolation (robust to outliers vs spline ringing).
class Akima17 {
public:
    bool build(std::span<const double> x, std::span<const double> y);
    bool valid() const { return valid_; }
    double eval(double xq) const;

private:
    std::vector<double> x_, y_, d_;
    bool valid_ = false;
};

// Barycentric Lagrange interpolation through all points (small n).
// Returns NaN on invalid input (duplicate x, size mismatch, empty).
double lagrange17(std::span<const double> x, std::span<const double> y,
                  double xq);

// Gaussian RBF interpolant sum w_i exp(-(eps (x-x_i))^2).
class RbfInterp17 {
public:
    bool build(std::span<const double> x, std::span<const double> y,
               double epsilon = 1.0);
    bool valid() const { return valid_; }
    double eval(double xq) const;
    const std::vector<double>& weights() const { return w_; }

private:
    std::vector<double> x_, w_;
    double eps_ = 1.0;
    bool valid_ = false;
};

struct SavGolResult17 {
    bool valid = false;
    std::vector<double> values;  // smoothed (deriv 0) or derivative estimate
    int window = 0;
    int polyOrder = 0;
    int derivOrder = 0;
};

// Savitzky-Golay local polynomial regression; window odd >= poly+2 (adjusted
// up), edges fit the nearest full window and evaluate at the edge point.
SavGolResult17 savitzkyGolay17(std::span<const double> y, int window = 7,
                               int polyOrder = 3, int derivOrder = 0,
                               double dt = 1.0);
std::string savGolJson17(const SavGolResult17& r);
std::string savGolExplain17(const SavGolResult17& r);

// Resample a curve through a spline onto n uniform points in [x0,x1].
std::vector<double> splineResample17(std::span<const double> x,
                                     std::span<const double> y, int n);

}  // namespace lumen::audio17
