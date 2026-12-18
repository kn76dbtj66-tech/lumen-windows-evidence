// LUMEN audio17 — interpolation & local regression implementation.
#include "lumen/audio17/interp17.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::audio17 {
namespace {
bool strictlyIncreasing(std::span<const double> x, std::span<const double> y,
                        std::size_t minN) {
    if (x.size() != y.size() || x.size() < minN) return false;
    for (std::size_t i = 1; i < x.size(); ++i)
        if (!(x[i] > x[i - 1])) return false;
    return true;
}
std::size_t interval(const std::vector<double>& x, double xq) {
    if (xq <= x.front()) return 0;
    if (xq >= x.back()) return x.size() - 2;
    auto it = std::upper_bound(x.begin(), x.end(), xq);
    return std::size_t(it - x.begin()) - 1;
}
double hermiteEval(const std::vector<double>& x, const std::vector<double>& y,
                   const std::vector<double>& d, double xq) {
    std::size_t i = interval(x, xq);
    double h = x[i + 1] - x[i];
    double t = std::clamp((xq - x[i]) / h, 0.0, 1.0);
    double t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * y[i] + (t3 - 2 * t2 + t) * h * d[i] +
           (-2 * t3 + 3 * t2) * y[i + 1] + (t3 - t2) * h * d[i + 1];
}
double hermiteDeriv(const std::vector<double>& x, const std::vector<double>& y,
                    const std::vector<double>& d, double xq) {
    std::size_t i = interval(x, xq);
    double h = x[i + 1] - x[i];
    double t = std::clamp((xq - x[i]) / h, 0.0, 1.0);
    double t2 = t * t;
    return ((6 * t2 - 6 * t) * y[i] + (3 * t2 - 4 * t + 1) * h * d[i] +
            (-6 * t2 + 6 * t) * y[i + 1] + (3 * t2 - 2 * t) * h * d[i + 1]) /
           h;
}
bool solveLinear(std::vector<std::vector<double>> a, std::vector<double> b,
                 std::vector<double>& z) {
    const int n = int(b.size());
    for (int col = 0; col < n; ++col) {
        int piv = col;
        for (int row = col + 1; row < n; ++row)
            if (std::abs(a[std::size_t(row)][std::size_t(col)]) >
                std::abs(a[std::size_t(piv)][std::size_t(col)]))
                piv = row;
        if (std::abs(a[std::size_t(piv)][std::size_t(col)]) < 1e-14)
            return false;
        std::swap(a[std::size_t(piv)], a[std::size_t(col)]);
        std::swap(b[std::size_t(piv)], b[std::size_t(col)]);
        for (int row = col + 1; row < n; ++row) {
            double f = a[std::size_t(row)][std::size_t(col)] /
                       a[std::size_t(col)][std::size_t(col)];
            for (int k = col; k < n; ++k)
                a[std::size_t(row)][std::size_t(k)] -=
                    f * a[std::size_t(col)][std::size_t(k)];
            b[std::size_t(row)] -= f * b[std::size_t(col)];
        }
    }
    z.assign(std::size_t(n), 0.0);
    for (int row = n - 1; row >= 0; --row) {
        double s = b[std::size_t(row)];
        for (int k = row + 1; k < n; ++k)
            s -= a[std::size_t(row)][std::size_t(k)] * z[std::size_t(k)];
        z[std::size_t(row)] = s / a[std::size_t(row)][std::size_t(row)];
    }
    return true;
}
}  // namespace

bool CubicSpline17::build(std::span<const double> x, std::span<const double> y) {
    valid_ = false;
    if (!strictlyIncreasing(x, y, 2)) return false;
    x_.assign(x.begin(), x.end());
    y_.assign(y.begin(), y.end());
    const std::size_t n = x_.size();
    m_.assign(n, 0.0);
    if (n == 2) { valid_ = true; return true; }
    // Tridiagonal system for interior second derivatives (natural ends).
    const std::size_t m = n - 2;
    std::vector<double> a(m), b(m), c(m), rhs(m);
    for (std::size_t i = 0; i < m; ++i) {
        std::size_t k = i + 1;
        double h0 = x_[k] - x_[k - 1], h1 = x_[k + 1] - x_[k];
        a[i] = h0;
        b[i] = 2.0 * (h0 + h1);
        c[i] = h1;
        rhs[i] = 6.0 * ((y_[k + 1] - y_[k]) / h1 - (y_[k] - y_[k - 1]) / h0);
    }
    // Thomas algorithm.
    for (std::size_t i = 1; i < m; ++i) {
        double f = a[i] / b[i - 1];
        b[i] -= f * c[i - 1];
        rhs[i] -= f * rhs[i - 1];
    }
    m_[n - 2] = rhs[m - 1] / b[m - 1];
    for (std::size_t i = m - 1; i-- > 0;)
        m_[i + 1] = (rhs[i] - c[i] * m_[i + 2]) / b[i];
    valid_ = true;
    return true;
}

double CubicSpline17::eval(double xq) const {
    if (!valid_) return std::numeric_limits<double>::quiet_NaN();
    std::size_t i = interval(x_, xq);
    double h = x_[i + 1] - x_[i];
    double A = std::clamp((x_[i + 1] - xq) / h, 0.0, 1.0);
    double B = 1.0 - A;
    return A * y_[i] + B * y_[i + 1] +
           ((A * A * A - A) * m_[i] + (B * B * B - B) * m_[i + 1]) * h * h / 6.0;
}

double CubicSpline17::derivative(double xq) const {
    if (!valid_) return std::numeric_limits<double>::quiet_NaN();
    std::size_t i = interval(x_, xq);
    double h = x_[i + 1] - x_[i];
    double A = std::clamp((x_[i + 1] - xq) / h, 0.0, 1.0);
    double B = 1.0 - A;
    return (y_[i + 1] - y_[i]) / h -
           (3 * A * A - 1) * h * m_[i] / 6.0 +
           (3 * B * B - 1) * h * m_[i + 1] / 6.0;
}

bool Pchip17::build(std::span<const double> x, std::span<const double> y) {
    valid_ = false;
    if (!strictlyIncreasing(x, y, 2)) return false;
    x_.assign(x.begin(), x.end());
    y_.assign(y.begin(), y.end());
    const std::size_t n = x_.size();
    d_.assign(n, 0.0);
    std::vector<double> h(n - 1), delta(n - 1);
    for (std::size_t i = 0; i + 1 < n; ++i) {
        h[i] = x_[i + 1] - x_[i];
        delta[i] = (y_[i + 1] - y_[i]) / h[i];
    }
    if (n == 2) {
        d_[0] = d_[1] = delta[0];
        valid_ = true;
        return true;
    }
    for (std::size_t i = 1; i + 1 < n; ++i) {
        if (delta[i - 1] * delta[i] <= 0.0) {
            d_[i] = 0.0;
        } else {
            double w1 = 2 * h[i] + h[i - 1];
            double w2 = h[i] + 2 * h[i - 1];
            d_[i] = (w1 + w2) / (w1 / delta[i - 1] + w2 / delta[i]);
        }
    }
    auto endpoint = [](double h0, double h1, double d0, double d1) {
        double d = ((2 * h0 + h1) * d0 - h0 * d1) / (h0 + h1);
        if (d * d0 <= 0.0) d = 0.0;
        else if (d0 * d1 < 0.0 && std::abs(d) > 3 * std::abs(d0)) d = 3 * d0;
        return d;
    };
    d_[0] = endpoint(h[0], h[1], delta[0], delta[1]);
    d_[n - 1] = endpoint(h[n - 2], h[n - 3], delta[n - 2], delta[n - 3]);
    valid_ = true;
    return true;
}

double Pchip17::eval(double xq) const {
    if (!valid_) return std::numeric_limits<double>::quiet_NaN();
    return hermiteEval(x_, y_, d_, xq);
}
double Pchip17::derivative(double xq) const {
    if (!valid_) return std::numeric_limits<double>::quiet_NaN();
    return hermiteDeriv(x_, y_, d_, xq);
}

bool Akima17::build(std::span<const double> x, std::span<const double> y) {
    valid_ = false;
    if (!strictlyIncreasing(x, y, 3)) return false;
    x_.assign(x.begin(), x.end());
    y_.assign(y.begin(), y.end());
    const std::size_t n = x_.size();
    // Extended slopes with two extrapolated segments on each side.
    std::vector<double> m(n + 3);
    for (std::size_t i = 0; i + 1 < n; ++i)
        m[i + 2] = (y_[i + 1] - y_[i]) / (x_[i + 1] - x_[i]);
    m[1] = 2 * m[2] - m[3];
    m[0] = 2 * m[1] - m[2];
    m[n + 1] = 2 * m[n] - m[n - 1];
    m[n + 2] = 2 * m[n + 1] - m[n];
    d_.assign(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        double w1 = std::abs(m[i + 3] - m[i + 2]);
        double w2 = std::abs(m[i + 1] - m[i]);
        d_[i] = (w1 + w2) > 0 ? (w1 * m[i + 1] + w2 * m[i + 2]) / (w1 + w2)
                              : 0.5 * (m[i + 1] + m[i + 2]);
    }
    valid_ = true;
    return true;
}

double Akima17::eval(double xq) const {
    if (!valid_) return std::numeric_limits<double>::quiet_NaN();
    return hermiteEval(x_, y_, d_, xq);
}

double lagrange17(std::span<const double> x, std::span<const double> y,
                  double xq) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    if (x.empty() || x.size() != y.size()) return nan;
    const std::size_t n = x.size();
    std::vector<double> w(n, 1.0);
    for (std::size_t i = 0; i < n; ++i) {
        if (xq == x[i]) return y[i];
        for (std::size_t j = 0; j < n; ++j) {
            if (j == i) continue;
            if (x[i] == x[j]) return nan;
            w[i] /= (x[i] - x[j]);
        }
    }
    double num = 0.0, den = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        double term = w[i] / (xq - x[i]);
        num += term * y[i];
        den += term;
    }
    return den != 0.0 ? num / den : nan;
}

bool RbfInterp17::build(std::span<const double> x, std::span<const double> y,
                        double epsilon) {
    valid_ = false;
    if (x.empty() || x.size() != y.size() || epsilon <= 0.0) return false;
    x_.assign(x.begin(), x.end());
    eps_ = epsilon;
    const std::size_t n = x_.size();
    std::vector<std::vector<double>> a(n, std::vector<double>(n));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            double d = eps_ * (x_[i] - x_[j]);
            a[i][j] = std::exp(-d * d) + (i == j ? 1e-12 : 0.0);
        }
    std::vector<double> rhs(y.begin(), y.end());
    if (!solveLinear(a, rhs, w_)) return false;
    valid_ = true;
    return true;
}

double RbfInterp17::eval(double xq) const {
    if (!valid_) return std::numeric_limits<double>::quiet_NaN();
    double s = 0.0;
    for (std::size_t i = 0; i < x_.size(); ++i) {
        double d = eps_ * (xq - x_[i]);
        s += w_[i] * std::exp(-d * d);
    }
    return s;
}

SavGolResult17 savitzkyGolay17(std::span<const double> y, int window,
                               int polyOrder, int derivOrder, double dt) {
    SavGolResult17 r;
    const int n = int(y.size());
    if (n < 3 || polyOrder < 0 || derivOrder < 0 || derivOrder > polyOrder ||
        dt == 0.0)
        return r;
    int w = std::max(window, polyOrder + 2);
    if (w % 2 == 0) ++w;
    if (w > n) w = (n % 2 == 1) ? n : n - 1;
    if (w < polyOrder + 1) return r;
    const int half = w / 2;
    const int k = polyOrder + 1;
    r.values.resize(std::size_t(n));
    for (int i = 0; i < n; ++i) {
        int start = std::clamp(i - half, 0, n - w);
        // Local polynomial fit in coordinate u = index - i.
        std::vector<std::vector<double>> ata(std::size_t(k),
                                             std::vector<double>(std::size_t(k), 0.0));
        std::vector<double> aty(std::size_t(k), 0.0);
        for (int j = start; j < start + w; ++j) {
            double u = double(j - i);
            std::vector<double> powers(std::size_t(k), 1.0);
            for (int p = 1; p < k; ++p)
                powers[std::size_t(p)] = powers[std::size_t(p - 1)] * u;
            for (int a = 0; a < k; ++a) {
                aty[std::size_t(a)] += powers[std::size_t(a)] * y[std::size_t(j)];
                for (int b = 0; b < k; ++b)
                    ata[std::size_t(a)][std::size_t(b)] +=
                        powers[std::size_t(a)] * powers[std::size_t(b)];
            }
        }
        std::vector<double> coeff;
        if (!solveLinear(ata, aty, coeff)) return SavGolResult17{};
        double fact = 1.0;
        for (int d = 2; d <= derivOrder; ++d) fact *= d;
        r.values[std::size_t(i)] =
            coeff[std::size_t(derivOrder)] * fact /
            std::pow(dt, derivOrder);
    }
    r.window = w;
    r.polyOrder = polyOrder;
    r.derivOrder = derivOrder;
    r.valid = true;
    return r;
}

std::string savGolJson17(const SavGolResult17& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"samples\":%zu,\"window\":%d,\"polyOrder\":%d,"
                  "\"derivOrder\":%d}",
                  r.valid ? "true" : "false", r.values.size(), r.window,
                  r.polyOrder, r.derivOrder);
    return buf;
}
std::string savGolExplain17(const SavGolResult17& r) {
    if (!r.valid) return "Savitzky-Golay: invalid input.";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "Savitzky-Golay window %d, poly %d, derivative %d over %zu "
                  "samples.",
                  r.window, r.polyOrder, r.derivOrder, r.values.size());
    return buf;
}

std::vector<double> splineResample17(std::span<const double> x,
                                     std::span<const double> y, int n) {
    CubicSpline17 spline;
    if (n < 2 || !spline.build(x, y)) return {};
    std::vector<double> out((std::size_t(n)));
    for (int i = 0; i < n; ++i) {
        double xq = x.front() + (x.back() - x.front()) * i / double(n - 1);
        out[std::size_t(i)] = spline.eval(xq);
    }
    return out;
}

}  // namespace lumen::audio17
