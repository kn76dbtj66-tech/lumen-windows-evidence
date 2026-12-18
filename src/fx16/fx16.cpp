// LUMEN fx16 implementation — perception, optics & photometric truth.
// Pure computation, demo-safe. See fx16.hpp for the model contract.
#include "lumen/fx16/fx16.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace lumen::fx16 {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

bool finite(double v) noexcept { return std::isfinite(v); }
double clamp(double v, double lo, double hi) noexcept {
    return std::min(hi, std::max(lo, v));
}
double clamp01(double v) noexcept { return finite(v) ? clamp(v, 0, 1) : 0; }
double deg2rad(double d) noexcept { return d * kPi / 180.0; }
double rad2deg(double r) noexcept { return r * 180.0 / kPi; }
void err(std::vector<Issue>& v, const char* m) { v.push_back({true, m}); }
bool hasErr(const std::vector<Issue>& v) {
    return std::any_of(v.begin(), v.end(),
                       [](const Issue& i) { return i.error; });
}
double dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}
double len(Vec3 a) noexcept { return std::sqrt(dot(a, a)); }
Vec3 unit(Vec3 a) noexcept {
    double l = len(a);
    return l > 0 ? a * (1.0 / l) : Vec3{};
}
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower((unsigned char)c));
    return out;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
std::string fmt(const char* pattern, double a) {
    char buf[128];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}

// Solve A x = b (small, dense, flat row-major) by Gaussian elimination
// with partial pivoting. Returns false when (near-)singular.
bool solveLinearFlat(std::vector<double> a, std::vector<double> b,
                     std::vector<double>& x) {
    const int n = int(b.size());
    x.assign(n, 0);
    auto at = [&](int r, int c) -> double& { return a[std::size_t(r) * n + c]; };
    for (int col = 0; col < n; ++col) {
        int piv = col;
        for (int r = col + 1; r < n; ++r)
            if (std::abs(at(r, col)) > std::abs(at(piv, col))) piv = r;
        if (std::abs(at(piv, col)) < 1e-300) return false;
        if (piv != col) {
            for (int c = col; c < n; ++c) std::swap(at(piv, c), at(col, c));
            std::swap(b[piv], b[col]);
        }
        for (int r = col + 1; r < n; ++r) {
            double f = at(r, col) / at(col, col);
            for (int c = col; c < n; ++c) at(r, c) -= f * at(col, c);
            b[r] -= f * b[col];
        }
    }
    for (int r = n - 1; r >= 0; --r) {
        double sum = b[r];
        for (int c = r + 1; c < n; ++c) sum -= at(r, c) * x[c];
        x[r] = sum / at(r, r);
    }
    return true;
}

// Normal equations AtA (flat n x n, tiny ridge for collinear columns)
// and Atb for a row-major A (m x n).
void normalEquations(const std::vector<std::vector<double>>& A,
                     const std::vector<double>& b,
                     std::vector<double>& ata, std::vector<double>& atb) {
    const int m = int(A.size());
    const int n = m ? int(A[0].size()) : 0;
    ata.assign(std::size_t(n) * n, 0);
    atb.assign(n, 0);
    for (int i = 0; i < m; ++i) {
        const double* row = A[i].data();
        for (int a = 0; a < n; ++a) {
            if (row[a] == 0) continue;
            atb[a] += row[a] * b[i];
            double* ataRow = &ata[std::size_t(a) * n];
            for (int c = a; c < n; ++c) ataRow[c] += row[a] * row[c];
        }
    }
    double trace = 0;
    for (int a = 0; a < n; ++a) {
        trace += ata[std::size_t(a) * n + a];
        for (int c = a + 1; c < n; ++c)
            ata[std::size_t(c) * n + a] = ata[std::size_t(a) * n + c];
    }
    double ridge = 1e-12 * (n ? trace / n : 0) + 1e-30;
    for (int a = 0; a < n; ++a) ata[std::size_t(a) * n + a] += ridge;
}

// Lawson-Hanson NNLS on normal equations: min x'AtA x - 2 Atb'x, x >= 0.
// Gradient and passive solves are O(n^2)/O(k^3), independent of the
// original row count m — what makes the wash solve fast.
std::vector<double> nnlsNormal(const std::vector<double>& ata,
                               const std::vector<double>& atb) {
    const int n = int(atb.size());
    std::vector<double> x(n, 0.0);
    if (!n) return x;
    std::vector<bool> passive(n, false);
    std::vector<int> idx;
    idx.reserve(n);
    for (int outer = 0; outer < 4 * n + 4; ++outer) {
        int best = -1;
        double bestW = 1e-12;
        for (int j = 0; j < n; ++j) {
            if (passive[j]) continue;
            double w = atb[j];
            const double* row = &ata[std::size_t(j) * n];
            for (int c = 0; c < n; ++c) w -= row[c] * x[c];
            if (w > bestW) { bestW = w; best = j; }
        }
        if (best < 0) break;
        passive[best] = true;
        for (int inner = 0; inner < 4 * n + 4; ++inner) {
            idx.clear();
            for (int j = 0; j < n; ++j) if (passive[j]) idx.push_back(j);
            const int k = int(idx.size());
            std::vector<double> sub(std::size_t(k) * k), rhs(k), sol;
            for (int a = 0; a < k; ++a) {
                rhs[a] = atb[idx[a]];
                for (int c = 0; c < k; ++c)
                    sub[std::size_t(a) * k + c] =
                        ata[std::size_t(idx[a]) * n + idx[c]];
            }
            if (!solveLinearFlat(sub, rhs, sol)) break;
            std::vector<double> s(n, 0.0);
            for (int a = 0; a < k; ++a) s[idx[a]] = sol[a];
            double minS = 0;
            for (int j : idx) minS = std::min(minS, s[j]);
            if (minS > 0) { x = s; break; }
            double alpha = 1.0;
            for (int j : idx)
                if (s[j] <= 0 && x[j] > s[j])
                    alpha = std::min(alpha, x[j] / (x[j] - s[j]));
            for (int j = 0; j < n; ++j) x[j] += alpha * (s[j] - x[j]);
            for (int j : idx)
                if (x[j] <= 1e-14) { x[j] = 0; passive[j] = false; }
        }
    }
    for (double& v : x) v = std::max(0.0, v);
    return x;
}

// Bounded NNLS: 0 <= x <= upper, by clamp-and-resolve on the worst
// violator, reusing one set of normal equations across rounds (fixing
// a variable just shifts Atb). Exact for the small systems here.
std::vector<double> boundedNnls(const std::vector<std::vector<double>>& A,
                                const std::vector<double>& b,
                                const std::vector<double>& upper) {
    const int n = int(upper.size());
    std::vector<double> x(n, 0.0);
    if (!n) return x;
    std::vector<double> ata, atb;
    normalEquations(A, b, ata, atb);
    std::vector<bool> fixed(n, false);
    for (int round = 0; round <= n; ++round) {
        std::vector<int> freeIdx;
        for (int j = 0; j < n; ++j) if (!fixed[j]) freeIdx.push_back(j);
        const int k = int(freeIdx.size());
        std::vector<double> subAta(std::size_t(k) * k), subAtb(k);
        for (int a = 0; a < k; ++a) {
            int ja = freeIdx[a];
            double rhs = atb[ja];
            for (int j = 0; j < n; ++j)
                if (fixed[j]) rhs -= ata[std::size_t(ja) * n + j] * x[j];
            subAtb[a] = rhs;
            for (int c = 0; c < k; ++c)
                subAta[std::size_t(a) * k + c] =
                    ata[std::size_t(ja) * n + freeIdx[c]];
        }
        std::vector<double> sol = nnlsNormal(subAta, subAtb);
        int worst = -1;
        double worstOver = 0;
        for (int a = 0; a < k; ++a) {
            x[freeIdx[a]] = sol[a];
            double over = sol[a] - upper[freeIdx[a]];
            if (over > worstOver) { worstOver = over; worst = freeIdx[a]; }
        }
        if (worst < 0) break;
        x[worst] = upper[worst];
        fixed[worst] = true;
    }
    for (int j = 0; j < n; ++j) x[j] = clamp(x[j], 0, upper[j]);
    return x;
}

} // namespace

// ------------------------------------------------------------------ colour
double srgbToLinear(double c) noexcept {
    if (!finite(c)) return 0;
    double s = c < 0 ? -1 : 1, a = std::abs(c);
    return s * (a <= 0.04045 ? a / 12.92
                             : std::pow((a + 0.055) / 1.055, 2.4));
}
double linearToSrgb(double c) noexcept {
    if (!finite(c)) return 0;
    double s = c < 0 ? -1 : 1, a = std::abs(c);
    return s * (a <= 0.0031308 ? a * 12.92
                               : 1.055 * std::pow(a, 1.0 / 2.4) - 0.055);
}
LinearRgb16 toLinear(Srgb16 c) noexcept {
    return {srgbToLinear(c.r), srgbToLinear(c.g), srgbToLinear(c.b)};
}
Srgb16 toSrgb(LinearRgb16 c) noexcept {
    return {linearToSrgb(c.r), linearToSrgb(c.g), linearToSrgb(c.b)};
}
Xyz16 linearToXyz(LinearRgb16 c) noexcept {
    return {0.4124564 * c.r + 0.3575761 * c.g + 0.1804375 * c.b,
            0.2126729 * c.r + 0.7151522 * c.g + 0.0721750 * c.b,
            0.0193339 * c.r + 0.1191920 * c.g + 0.9503041 * c.b};
}
LinearRgb16 xyzToLinear(Xyz16 c) noexcept {
    return {3.2404542 * c.x - 1.5371385 * c.y - 0.4985314 * c.z,
            -0.9692660 * c.x + 1.8760108 * c.y + 0.0415560 * c.z,
            0.0556434 * c.x - 0.2040259 * c.y + 1.0572252 * c.z};
}
Xyz16 srgbToXyz(Srgb16 c) noexcept { return linearToXyz(toLinear(c)); }
Srgb16 xyzToSrgb(Xyz16 c) noexcept { return toSrgb(xyzToLinear(c)); }

namespace {
double labF(double t) noexcept {
    constexpr double d = 6.0 / 29.0;
    return t > d * d * d ? std::cbrt(t) : t / (3 * d * d) + 4.0 / 29.0;
}
double labFInv(double f) noexcept {
    constexpr double d = 6.0 / 29.0;
    return f > d ? f * f * f : 3 * d * d * (f - 4.0 / 29.0);
}
} // namespace

Lab16 xyzToLab(Xyz16 c, Xyz16 white) noexcept {
    double fx = labF(white.x > 0 ? c.x / white.x : 0);
    double fy = labF(white.y > 0 ? c.y / white.y : 0);
    double fz = labF(white.z > 0 ? c.z / white.z : 0);
    return {116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)};
}
Xyz16 labToXyz(Lab16 c, Xyz16 white) noexcept {
    double fy = (c.l + 16) / 116;
    return {white.x * labFInv(fy + c.a / 500), white.y * labFInv(fy),
            white.z * labFInv(fy - c.b / 200)};
}
Lab16 srgbToLab(Srgb16 c) noexcept { return xyzToLab(srgbToXyz(c)); }
Lch16 labToLch(Lab16 c) noexcept {
    double h = rad2deg(std::atan2(c.b, c.a));
    if (h < 0) h += 360;
    return {c.l, std::hypot(c.a, c.b), h};
}
Lab16 lchToLab(Lch16 c) noexcept {
    return {c.l, c.c * std::cos(deg2rad(c.hDeg)),
            c.c * std::sin(deg2rad(c.hDeg))};
}
double deltaE76(Lab16 a, Lab16 b) noexcept {
    return std::sqrt((a.l - b.l) * (a.l - b.l) + (a.a - b.a) * (a.a - b.a) +
                     (a.b - b.b) * (a.b - b.b));
}
double deltaE2000(Lab16 p, Lab16 q) noexcept {
    double c1 = std::hypot(p.a, p.b), c2 = std::hypot(q.a, q.b);
    double cBar = (c1 + c2) / 2;
    double cBar7 = std::pow(cBar, 7);
    double g = 0.5 * (1 - std::sqrt(cBar7 / (cBar7 + std::pow(25.0, 7))));
    double a1 = p.a * (1 + g), a2 = q.a * (1 + g);
    double cp1 = std::hypot(a1, p.b), cp2 = std::hypot(a2, q.b);
    auto hue = [](double a, double b) {
        if (a == 0 && b == 0) return 0.0;
        double h = rad2deg(std::atan2(b, a));
        return h < 0 ? h + 360 : h;
    };
    double h1 = hue(a1, p.b), h2 = hue(a2, q.b);
    double dL = q.l - p.l, dC = cp2 - cp1;
    double dh = 0;
    if (cp1 * cp2 != 0) {
        dh = h2 - h1;
        if (dh > 180) dh -= 360;
        if (dh < -180) dh += 360;
    }
    double dH = 2 * std::sqrt(cp1 * cp2) * std::sin(deg2rad(dh) / 2);
    double lBar = (p.l + q.l) / 2, cpBar = (cp1 + cp2) / 2;
    double hBar;
    if (cp1 * cp2 == 0) hBar = h1 + h2;
    else if (std::abs(h1 - h2) <= 180) hBar = (h1 + h2) / 2;
    else hBar = (h1 + h2 + (h1 + h2 < 360 ? 360 : -360)) / 2;
    double t = 1 - 0.17 * std::cos(deg2rad(hBar - 30)) +
               0.24 * std::cos(deg2rad(2 * hBar)) +
               0.32 * std::cos(deg2rad(3 * hBar + 6)) -
               0.20 * std::cos(deg2rad(4 * hBar - 63));
    double dTheta = 30 * std::exp(-std::pow((hBar - 275) / 25, 2));
    double cpBar7 = std::pow(cpBar, 7);
    double rc = 2 * std::sqrt(cpBar7 / (cpBar7 + std::pow(25.0, 7)));
    double sl = 1 + 0.015 * (lBar - 50) * (lBar - 50) /
                        std::sqrt(20 + (lBar - 50) * (lBar - 50));
    double sc = 1 + 0.045 * cpBar;
    double sh = 1 + 0.015 * cpBar * t;
    double rt = -std::sin(deg2rad(2 * dTheta)) * rc;
    double termL = dL / sl, termC = dC / sc, termH = dH / sh;
    return std::sqrt(std::max(0.0, termL * termL + termC * termC +
                                       termH * termH + rt * termC * termH));
}
bool inSrgbGamut(Xyz16 c, double eps) noexcept {
    LinearRgb16 l = xyzToLinear(c);
    return l.r >= -eps && l.r <= 1 + eps && l.g >= -eps && l.g <= 1 + eps &&
           l.b >= -eps && l.b <= 1 + eps;
}
Srgb16 gamutMapSrgb(Xyz16 c) noexcept {
    if (inSrgbGamut(c)) {
        Srgb16 s = xyzToSrgb(c);
        return {clamp01(s.r), clamp01(s.g), clamp01(s.b)};
    }
    Lab16 lab = xyzToLab(c);
    double lo = 0, hi = 1;  // chroma scale; lo always in gamut (grey)
    for (int i = 0; i < 48; ++i) {
        double mid = (lo + hi) / 2;
        Xyz16 t = labToXyz({lab.l, lab.a * mid, lab.b * mid});
        if (inSrgbGamut(t, 1e-12)) lo = mid; else hi = mid;
    }
    Srgb16 s = xyzToSrgb(labToXyz({lab.l, lab.a * lo, lab.b * lo}));
    return {clamp01(s.r), clamp01(s.g), clamp01(s.b)};
}
Srgb16 kelvinToSrgb(double kelvin) noexcept {
    double t = clamp(finite(kelvin) ? kelvin : 6500, 1000, 40000) / 100;
    double r = t <= 66 ? 255 : 329.698727446 * std::pow(t - 60, -0.1332047592);
    double g = t <= 66 ? 99.4708025861 * std::log(t) - 161.1195681661
                       : 288.1221695283 * std::pow(t - 60, -0.0755148492);
    double b = t >= 66 ? 255
                       : (t <= 19 ? 0
                                  : 138.5177312231 * std::log(t - 10) -
                                        305.0447927307);
    return {clamp01(r / 255), clamp01(g / 255), clamp01(b / 255)};
}
std::pair<double, double> chromaticityXy(Xyz16 c) noexcept {
    double s = c.x + c.y + c.z;
    if (!(s > 0)) return {kNaN, kNaN};
    return {c.x / s, c.y / s};
}
double cctFromXyz(Xyz16 c) noexcept {
    auto [x, y] = chromaticityXy(c);
    if (!finite(x) || std::abs(0.1858 - y) < 1e-9) return kNaN;
    double n = (x - 0.3320) / (0.1858 - y);
    return 449 * n * n * n + 3525 * n * n + 6823.3 * n + 5520.33;
}
Xyz16 adaptBradford(Xyz16 c, Xyz16 srcWhite, Xyz16 dstWhite) noexcept {
    // Bradford cone matrix and its inverse.
    static constexpr double M[3][3] = {{0.8951, 0.2664, -0.1614},
                                       {-0.7502, 1.7135, 0.0367},
                                       {0.0389, -0.0685, 1.0296}};
    static constexpr double Mi[3][3] = {{0.9869929, -0.1470543, 0.1599627},
                                        {0.4323053, 0.5183603, 0.0492912},
                                        {-0.0085287, 0.0400428, 0.9684867}};
    auto apply = [](const double m[3][3], Xyz16 v) {
        return Xyz16{m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                     m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                     m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    };
    Xyz16 cone = apply(M, c), src = apply(M, srcWhite), dst = apply(M, dstWhite);
    if (src.x == 0 || src.y == 0 || src.z == 0) return c;
    cone.x *= dst.x / src.x;
    cone.y *= dst.y / src.y;
    cone.z *= dst.z / src.z;
    return apply(Mi, cone);
}

std::string_view cvdKindName(CvdKind16 k) noexcept {
    switch (k) {
        case CvdKind16::Protanopia: return "protanopia";
        case CvdKind16::Deuteranopia: return "deuteranopia";
        case CvdKind16::Tritanopia: return "tritanopia";
        case CvdKind16::None: return "none";
    }
    return "none";
}
bool cvdKindFromName(std::string_view name, CvdKind16& out) noexcept {
    std::string n = lower(name);
    if (n == "protanopia" || n == "protan") out = CvdKind16::Protanopia;
    else if (n == "deuteranopia" || n == "deutan") out = CvdKind16::Deuteranopia;
    else if (n == "tritanopia" || n == "tritan") out = CvdKind16::Tritanopia;
    else if (n == "none") out = CvdKind16::None;
    else return false;
    return true;
}
Srgb16 simulateCvd(Srgb16 c, CvdKind16 kind, double severity) noexcept {
    static constexpr double P[3][3] = {{0.567, 0.433, 0}, {0.558, 0.442, 0},
                                       {0, 0.242, 0.758}};
    static constexpr double D[3][3] = {{0.625, 0.375, 0}, {0.7, 0.3, 0},
                                       {0, 0.3, 0.7}};
    static constexpr double T[3][3] = {{0.95, 0.05, 0}, {0, 0.433, 0.567},
                                       {0, 0.475, 0.525}};
    const double (*m)[3] = kind == CvdKind16::Protanopia ? P
                           : kind == CvdKind16::Deuteranopia ? D
                           : kind == CvdKind16::Tritanopia ? T : nullptr;
    if (!m) return c;
    double s = clamp01(severity);
    double in[3] = {c.r, c.g, c.b}, out[3];
    for (int i = 0; i < 3; ++i) {
        double sim = m[i][0] * in[0] + m[i][1] * in[1] + m[i][2] * in[2];
        out[i] = clamp01(in[i] + s * (sim - in[i]));
    }
    return {out[0], out[1], out[2]};
}
PaletteAudit16 auditPalette(const Palette13& palette, double threshold) {
    PaletteAudit16 r;
    int n = int(palette.size());
    if (n < 2 || n > kMaxPaletteStops16) return r;
    r.ok = true;
    r.minDeltaE = r.minDeltaECvd = std::numeric_limits<double>::max();
    const CvdKind16 kinds[3] = {CvdKind16::Protanopia,
                                CvdKind16::Deuteranopia,
                                CvdKind16::Tritanopia};
    // Lab per stop for normal vision + each CVD kind, computed once
    // (pairwise loop then only pays for deltaE2000 itself).
    std::vector<std::array<Lab16, 4>> labs(n);
    for (int i = 0; i < n; ++i) {
        Srgb16 c{clamp01(palette[i].r), clamp01(palette[i].g),
                 clamp01(palette[i].b)};
        labs[i][0] = srgbToLab(c);
        for (int k = 0; k < 3; ++k)
            labs[i][k + 1] = srgbToLab(simulateCvd(c, kinds[k]));
    }
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            r.minDeltaE = std::min(
                r.minDeltaE, deltaE2000(labs[i][0], labs[j][0]));
            bool confusable = false;
            for (int k = 0; k < 3; ++k) {
                double d = deltaE2000(labs[i][k + 1], labs[j][k + 1]);
                if (d < r.minDeltaECvd) {
                    r.minDeltaECvd = d;
                    r.worstA = i; r.worstB = j; r.worstKind = kinds[k];
                }
                if (d < threshold) confusable = true;
            }
            if (confusable) ++r.confusablePairs;
        }
    return r;
}

// ------------------------------------------------------------ emitter mix
std::vector<Issue> validateEmitters(std::span<const Emitter16> emitters) {
    std::vector<Issue> v;
    if (emitters.empty()) err(v, "emitter set is empty");
    if (int(emitters.size()) > kMaxEmitters16) err(v, "too many emitters");
    for (const auto& e : emitters) {
        if (!finite(e.xyzPerUnit.x) || !finite(e.xyzPerUnit.y) ||
            !finite(e.xyzPerUnit.z))
            err(v, "emitter XYZ must be finite");
        if (!(e.maxDrive > 0)) err(v, "emitter maxDrive must be > 0");
        if (e.watts < 0 || !finite(e.watts)) err(v, "emitter watts invalid");
    }
    return v;
}
Xyz16 xyYToXyz(double x, double y, double Y) noexcept {
    if (!(y > 0) || !finite(x) || !finite(Y)) return {};
    return {x / y * Y, Y, (1 - x - y) / y * Y};
}
std::vector<Emitter16> emitterPreset(std::string_view name) {
    std::string n = lower(name);
    std::vector<Emitter16> rgb = {
        {"red", xyYToXyz(0.64, 0.33, 0.2126), 1, 12},
        {"green", xyYToXyz(0.30, 0.60, 0.7152), 1, 14},
        {"blue", xyYToXyz(0.15, 0.06, 0.0722), 1, 10}};
    if (n == "rgb") return rgb;
    if (n == "rgbw") {
        rgb.push_back({"white", xyYToXyz(0.3127, 0.3290, 1.0), 1, 16});
        return rgb;
    }
    if (n == "rgbwauv") {
        rgb.push_back({"white", xyYToXyz(0.3127, 0.3290, 1.0), 1, 16});
        rgb.push_back({"amber", xyYToXyz(0.575, 0.424, 0.35), 1, 11});
        rgb.push_back({"uv", xyYToXyz(0.175, 0.005, 0.02), 1, 9});
        return rgb;
    }
    return {};
}
MixResult16 mixEmitters(std::span<const Emitter16> emitters, Xyz16 target,
                        double powerPenalty) {
    MixResult16 r;
    if (hasErr(validateEmitters(emitters)) || !finite(target.x) ||
        !finite(target.y) || !finite(target.z))
        return r;
    const int n = int(emitters.size());
    std::vector<std::vector<double>> A(3, std::vector<double>(n));
    for (int j = 0; j < n; ++j) {
        A[0][j] = emitters[j].xyzPerUnit.x;
        A[1][j] = emitters[j].xyzPerUnit.y;
        A[2][j] = emitters[j].xyzPerUnit.z;
    }
    std::vector<double> b = {target.x, target.y, target.z};
    double pen = finite(powerPenalty) ? std::max(0.0, powerPenalty) : 0;
    if (pen > 0)
        for (int j = 0; j < n; ++j) {
            std::vector<double> row(n, 0);
            row[j] = std::sqrt(pen) * emitters[j].watts / 100.0;
            A.push_back(row);
            b.push_back(0);
        }
    std::vector<double> upper(n);
    for (int j = 0; j < n; ++j) upper[j] = emitters[j].maxDrive;
    r.drives = boundedNnls(A, b, upper);
    r.ok = true;
    for (int j = 0; j < n; ++j) {
        r.achieved.x += r.drives[j] * emitters[j].xyzPerUnit.x;
        r.achieved.y += r.drives[j] * emitters[j].xyzPerUnit.y;
        r.achieved.z += r.drives[j] * emitters[j].xyzPerUnit.z;
        r.powerW += r.drives[j] * emitters[j].watts;
    }
    r.residualDeltaE =
        deltaE2000(xyzToLab(r.achieved), xyzToLab(target));
    r.inGamut = r.residualDeltaE < 1.0;
    return r;
}

// ------------------------------------------------------------- photometry
std::string_view beamProfileName(BeamProfile16 p) noexcept {
    switch (p) {
        case BeamProfile16::TopHat: return "tophat";
        case BeamProfile16::Gaussian: return "gaussian";
        case BeamProfile16::CosinePower: return "cosine";
    }
    return "gaussian";
}
bool beamProfileFromName(std::string_view name, BeamProfile16& out) noexcept {
    std::string n = lower(name);
    if (n == "tophat" || n == "top-hat") out = BeamProfile16::TopHat;
    else if (n == "gaussian") out = BeamProfile16::Gaussian;
    else if (n == "cosine") out = BeamProfile16::CosinePower;
    else return false;
    return true;
}
double beamIntensityCd(double peakCd, double angleDeg, double beamAngleDeg,
                       BeamProfile16 profile) noexcept {
    if (!(peakCd > 0) || !(beamAngleDeg > 0) || !finite(angleDeg)) return 0;
    double a = std::abs(angleDeg), half = beamAngleDeg / 2;
    switch (profile) {
        case BeamProfile16::TopHat:
            return a <= half ? peakCd : 0.0;
        case BeamProfile16::Gaussian: {
            double k = std::log(2.0) /
                       (1 - std::cos(deg2rad(std::min(half, 179.0))));
            return peakCd *
                   std::exp(-k * (1 - std::cos(deg2rad(std::min(a, 180.0)))));
        }
        case BeamProfile16::CosinePower: {
            if (a >= 90) return 0;
            double cHalf = std::cos(deg2rad(std::min(half, 89.999)));
            double n = std::log(0.5) / std::log(cHalf);
            return peakCd * std::pow(std::cos(deg2rad(a)), n);
        }
    }
    return 0;
}
double coneSolidAngleSr(double beamAngleDeg) noexcept {
    if (!(beamAngleDeg > 0)) return 0;
    return 2 * kPi * (1 - std::cos(deg2rad(beamAngleDeg / 2)));
}
double beamFluxLm(double peakCd, double beamAngleDeg,
                  BeamProfile16 profile) noexcept {
    if (!(peakCd > 0) || !(beamAngleDeg > 0)) return 0;
    if (profile == BeamProfile16::TopHat)
        return peakCd * coneSolidAngleSr(beamAngleDeg);
    const int n = 720;  // Simpson over theta 0..pi
    double h = kPi / n, sum = 0;
    for (int i = 0; i <= n; ++i) {
        double theta = i * h;
        double f = beamIntensityCd(peakCd, rad2deg(theta), beamAngleDeg,
                                   profile) *
                   2 * kPi * std::sin(theta);
        sum += f * (i == 0 || i == n ? 1 : (i % 2 ? 4 : 2));
    }
    return sum * h / 3;
}
double illuminanceLux(double intensityCd, double distanceM,
                      double incidenceCos) noexcept {
    if (!(distanceM > 0) || !(intensityCd > 0) || !(incidenceCos > 0))
        return 0;
    return intensityCd * std::min(1.0, incidenceCos) /
           (distanceM * distanceM);
}
std::vector<Issue> validateSource(const Source16& s) {
    std::vector<Issue> v;
    if (!(s.peakCd > 0) || !finite(s.peakCd)) err(v, "source peakCd must be > 0");
    if (!(s.beamAngleDeg > 0) || s.beamAngleDeg > 360)
        err(v, "source beamAngleDeg must be in (0,360]");
    if (s.dimmer < 0 || s.dimmer > 1 || !finite(s.dimmer))
        err(v, "source dimmer must be in [0,1]");
    if (len(s.target - s.pos) <= 0) err(v, "source target must differ from pos");
    return v;
}
namespace {
// Prepared source: axis normalised once, profile constants and an
// angular cut-off (below 1e-4 of peak) precomputed, so grid/wash inner
// loops skip acos/exp for off-beam points entirely.
struct PreparedSource16 {
    Vec3 pos, axis;
    double peak = 0, cosCutoff = -1, sigmaDeg = 1, cosPowN = 1;
    BeamProfile16 profile = BeamProfile16::Gaussian;
    bool valid = false;
};
PreparedSource16 prepareSource(const Source16& s, double dimmerOverride) {
    PreparedSource16 p;
    p.pos = s.pos;
    p.axis = unit(s.target - s.pos);
    double dim = dimmerOverride >= 0 ? dimmerOverride : clamp01(s.dimmer);
    p.peak = s.peakCd * dim;
    p.profile = s.profile;
    p.valid = len(p.axis) > 0 && p.peak > 0 && s.beamAngleDeg > 0;
    double half = s.beamAngleDeg / 2;
    switch (s.profile) {
        case BeamProfile16::TopHat:
            p.cosCutoff = std::cos(deg2rad(std::min(half, 180.0)));
            break;
        case BeamProfile16::Gaussian:
            p.sigmaDeg = std::log(2.0) /
                         (1 - std::cos(deg2rad(std::min(half, 179.0))));
            // exp(-k(1-cos a)) < 1e-4 beyond cos a < 1 - ln(1e4)/k.
            p.cosCutoff = 1 - std::log(1e4) / p.sigmaDeg;
            break;
        case BeamProfile16::CosinePower: {
            double cHalf = std::cos(deg2rad(std::min(half, 89.999)));
            p.cosPowN = std::log(0.5) / std::log(cHalf);
            p.cosCutoff = std::exp(std::log(1e-4) / p.cosPowN);
            break;
        }
    }
    return p;
}
double luxPrepared(const PreparedSource16& p, Vec3 point, Vec3 normalUnit,
                   double extinctionPerM) noexcept {
    if (!p.valid) return 0;
    Vec3 to = point - p.pos;
    double d2 = dot(to, to);
    if (!(d2 > 0)) return 0;
    double d = std::sqrt(d2);
    Vec3 dir = to * (1.0 / d);
    double cosAng = dot(p.axis, dir);
    if (cosAng < p.cosCutoff) return 0;
    double incidence = dot(normalUnit, dir * -1.0);
    if (!(incidence > 0)) return 0;
    double cd;
    switch (p.profile) {
        case BeamProfile16::TopHat:
            cd = p.peak;
            break;
        case BeamProfile16::CosinePower:
            cd = p.peak * std::pow(std::max(0.0, cosAng), p.cosPowN);
            break;
        case BeamProfile16::Gaussian:
            cd = p.peak * std::exp(-p.sigmaDeg * (1 - cosAng));
            break;
        default:
            cd = 0;
    }
    double lux = cd * std::min(1.0, incidence) / d2;
    if (extinctionPerM > 0) lux *= std::exp(-extinctionPerM * d);
    return lux;
}
} // namespace

double illuminanceAt(std::span<const Source16> sources, Vec3 point,
                     Vec3 normal, double extinctionPerM) noexcept {
    Vec3 n = unit(normal);
    double total = 0;
    for (const Source16& s : sources)
        total += luxPrepared(prepareSource(s, -1), point, n, extinctionPerM);
    return total;
}
GridResult16 illuminanceGrid(std::span<const Source16> sources,
                             const Grid16& grid, double thresholdLux,
                             double extinctionPerM) {
    GridResult16 r;
    if (sources.empty() || int(sources.size()) > kMaxSources16)
        err(r.issues, "grid needs 1..512 sources");
    if (grid.nx < 1 || grid.ny < 1 || grid.nx > kMaxGridSide16 ||
        grid.ny > kMaxGridSide16)
        err(r.issues, "grid sides must be in [1,512]");
    if (len(grid.normal) == 0) err(r.issues, "grid normal must be non-zero");
    if (thresholdLux < 0 || !finite(thresholdLux))
        err(r.issues, "thresholdLux must be >= 0");
    for (const Source16& s : sources) {
        auto v = validateSource(s);
        r.issues.insert(r.issues.end(), v.begin(), v.end());
    }
    if (hasErr(r.issues)) return r;
    std::vector<PreparedSource16> prep;
    prep.reserve(sources.size());
    for (const Source16& s : sources) prep.push_back(prepareSource(s, -1));
    Vec3 normalUnit = unit(grid.normal);
    r.lux.resize(std::size_t(grid.nx) * grid.ny);
    r.minLux = std::numeric_limits<double>::max();
    long above = 0;
    for (int y = 0; y < grid.ny; ++y)
        for (int x = 0; x < grid.nx; ++x) {
            Vec3 p = grid.origin + grid.stepU * x + grid.stepV * y;
            double lux = 0;
            for (const auto& ps : prep)
                lux += luxPrepared(ps, p, normalUnit, extinctionPerM);
            r.lux[std::size_t(y) * grid.nx + x] = lux;
            r.minLux = std::min(r.minLux, lux);
            r.maxLux = std::max(r.maxLux, lux);
            r.avgLux += lux;
            if (lux >= thresholdLux) ++above;
        }
    r.avgLux /= double(r.lux.size());
    r.uniformityU0 = r.avgLux > 0 ? r.minLux / r.avgLux : 0;
    r.uniformityU1 = r.maxLux > 0 ? r.minLux / r.maxLux : 0;
    r.coverage01 = double(above) / double(r.lux.size());
    r.ok = true;
    return r;
}
WashSolve16 solveWashDimmers(std::span<const Source16> sources,
                             std::span<const Vec3> points, Vec3 normal,
                             double targetLux,
                             std::span<const double> perPointTargets) {
    WashSolve16 r;
    if (sources.empty() || int(sources.size()) > kMaxSources16)
        err(r.issues, "wash needs 1..512 sources");
    if (points.empty() || points.size() > 8192)
        err(r.issues, "wash needs 1..8192 sample points");
    if (!perPointTargets.empty() && perPointTargets.size() != points.size())
        err(r.issues, "per-point targets must match point count");
    if (targetLux < 0 || !finite(targetLux))
        err(r.issues, "targetLux must be >= 0");
    if (len(normal) == 0) err(r.issues, "wash normal must be non-zero");
    for (const Source16& s : sources) {
        Source16 probe = s;
        probe.dimmer = 1;
        auto v = validateSource(probe);
        r.issues.insert(r.issues.end(), v.begin(), v.end());
    }
    if (hasErr(r.issues)) return r;
    const int ns = int(sources.size()), np = int(points.size());
    std::vector<PreparedSource16> prep;
    prep.reserve(sources.size());
    for (const Source16& s : sources) prep.push_back(prepareSource(s, 1));
    Vec3 normalUnit = unit(normal);
    std::vector<std::vector<double>> A(np, std::vector<double>(ns, 0));
    std::vector<double> b(np);
    for (int i = 0; i < np; ++i) {
        b[i] = perPointTargets.empty() ? targetLux : perPointTargets[i];
        for (int j = 0; j < ns; ++j)
            A[i][j] = luxPrepared(prep[j], points[i], normalUnit, 0);
    }
    // Scale rows so NNLS tolerances are lux-independent.
    double scale = std::max(1.0, targetLux);
    for (auto& row : A) for (double& v : row) v /= scale;
    for (double& v : b) v /= scale;
    r.dimmers = boundedNnls(A, b, std::vector<double>(ns, 1.0));
    r.achievedLux.assign(np, 0);
    double sq = 0, mn = std::numeric_limits<double>::max(), sum = 0;
    for (int i = 0; i < np; ++i) {
        double lux = 0;
        for (int j = 0; j < ns; ++j) lux += A[i][j] * scale * r.dimmers[j];
        r.achievedLux[i] = lux;
        double want = perPointTargets.empty() ? targetLux : perPointTargets[i];
        sq += (lux - want) * (lux - want);
        mn = std::min(mn, lux);
        sum += lux;
    }
    r.rmsErrorLux = std::sqrt(sq / np);
    double avg = sum / np;
    r.uniformityU0 = avg > 0 ? mn / avg : 0;
    r.ok = true;
    return r;
}

std::vector<Issue> validateBeamSweep(const BeamSweepConfig16& cfg) {
    std::vector<Issue> v;
    if (!(cfg.peakCd > 0)) err(v, "beam sweep peakCd must be > 0");
    if (!(cfg.beamAngleDeg > 0) || cfg.beamAngleDeg > 360)
        err(v, "beam sweep angle must be in (0,360]");
    if (!(cfg.refLux > 0)) err(v, "beam sweep refLux must be > 0");
    if (!(cfg.fps > 0) || cfg.fps > 240) err(v, "fps must be in (0,240]");
    if (cfg.sweepHz < 0 || cfg.sweepAmpM < 0)
        err(v, "sweep amplitude/rate must be >= 0");
    return v;
}
BakeResult16 renderBeamSweepBake(const Layout13& layout, int frames,
                                 const BeamSweepConfig16& cfg) {
    BakeResult16 r;
    r.issues = validateBeamSweep(cfg);
    if (layout.empty()) err(r.issues, "layout is empty");
    if (frames < 1 || frames > kMaxFrames16)
        err(r.issues, "frames must be in [1,36000]");
    if (hasErr(r.issues)) return r;
    const int nf = int(layout.size());
    std::vector<double> cells(std::size_t(frames) * nf * 6, 0);
    for (int f = 0; f < frames; ++f) {
        double t = f / cfg.fps;
        Vec3 target = cfg.floorCentre;
        target.x += cfg.sweepAmpM * std::sin(2 * kPi * cfg.sweepHz * t);
        Source16 beam;
        beam.pos = cfg.beamPos;
        beam.target = target;
        beam.peakCd = cfg.peakCd;
        beam.beamAngleDeg = cfg.beamAngleDeg;
        beam.profile = cfg.profile;
        PreparedSource16 prepBeam = prepareSource(beam, -1);
        for (int i = 0; i < nf; ++i) {
            // Surface normal facing the beam source: pure distance/angle
            // falloff, no incidence penalty.
            Vec3 n = unit(cfg.beamPos - layout[i].pos);
            double lux = luxPrepared(prepBeam, layout[i].pos, n, 0);
            double dim = clamp01(lux / cfg.refLux);
            auto col = fx13::samplePalette(cfg.palette, dim);
            auto aim = fx13::aimAt(layout[i], target);
            double* c = &cells[(std::size_t(f) * nf + i) * 6];
            c[0] = dim; c[1] = aim.pan; c[2] = aim.tilt;
            c[3] = col[0] * dim; c[4] = col[1] * dim; c[5] = col[2] * dim;
        }
    }
    r.baked = fx9::makeBake(nf, {attr::Dimmer, attr::Pan, attr::Tilt,
                                 attr::Red, attr::Green, attr::Blue},
                            cfg.fps, std::move(cells));
    r.ok = true;
    return r;
}

// ------------------------------------------------------------------ optics
double throwImageSizeM(double throwM, double zoomAngleDeg) noexcept {
    if (!(throwM > 0) || !(zoomAngleDeg > 0) || zoomAngleDeg >= 180) return 0;
    return 2 * throwM * std::tan(deg2rad(zoomAngleDeg / 2));
}
double requiredZoomDeg(double imageSizeM, double throwM) noexcept {
    if (!(imageSizeM > 0) || !(throwM > 0)) return 0;
    return rad2deg(2 * std::atan(imageSizeM / (2 * throwM)));
}
double focusBlurM(double apertureM, double focusDistM,
                  double objectDistM) noexcept {
    if (!(apertureM > 0) || !(focusDistM > 0) || !(objectDistM > 0)) return 0;
    return apertureM * std::abs(objectDistM - focusDistM) / focusDistM;
}
Dof16 depthOfField(double apertureM, double focusDistM,
                   double acceptableBlurM) noexcept {
    if (!(apertureM > 0) || !(focusDistM > 0) || !(acceptableBlurM >= 0))
        return {};
    double ratio = acceptableBlurM / apertureM;
    Dof16 d;
    d.nearM = std::max(0.0, focusDistM * (1 - ratio));
    d.farM = ratio >= 1 ? std::numeric_limits<double>::infinity()
                        : focusDistM * (1 + ratio);
    return d;
}
double irisDiameter01(double area01) noexcept {
    return std::sqrt(clamp01(area01));
}
double irisCdScale(double area01) noexcept { return clamp01(area01); }
Frost16 frostOptics(double beamAngleDeg, double frost01) noexcept {
    Frost16 f;
    double beam = std::max(0.0, finite(beamAngleDeg) ? beamAngleDeg : 0);
    f.sigmaDeg = 12.0 * clamp01(frost01);  // full frost ~12 deg sigma
    double spread = 2.354820045 * f.sigmaDeg;  // sigma -> FWHM
    f.effectiveBeamDeg = std::sqrt(beam * beam + spread * spread);
    f.peakScale = f.effectiveBeamDeg > 0
                      ? (beam / f.effectiveBeamDeg) *
                            (beam / f.effectiveBeamDeg)
                      : 1.0;
    return f;
}
BarnDoorResult16 barnDoorClip(const BarnDoor16& doors) {
    std::vector<std::pair<double, double>> poly;
    const int n = 96;
    for (int i = 0; i < n; ++i) {
        double a = 2 * kPi * i / n;
        poly.emplace_back(std::cos(a), std::sin(a));
    }
    // Half-planes: axis 0 = x (left/right), 1 = y (bottom/top).
    struct Plane { int axis; double limit; bool keepBelow; };
    const Plane planes[4] = {{1, clamp(doors.top, -1, 1), true},
                             {1, clamp(doors.bottom, -1, 1), false},
                             {0, clamp(doors.right, -1, 1), true},
                             {0, clamp(doors.left, -1, 1), false}};
    for (const Plane& pl : planes) {
        std::vector<std::pair<double, double>> out;
        auto coord = [&](const std::pair<double, double>& p) {
            return pl.axis == 0 ? p.first : p.second;
        };
        auto inside = [&](const std::pair<double, double>& p) {
            return pl.keepBelow ? coord(p) <= pl.limit
                                : coord(p) >= pl.limit;
        };
        for (std::size_t i = 0; i < poly.size(); ++i) {
            auto cur = poly[i];
            auto prev = poly[(i + poly.size() - 1) % poly.size()];
            bool curIn = inside(cur), prevIn = inside(prev);
            if (curIn != prevIn) {
                double dc = coord(cur), dp = coord(prev);
                double t = (pl.limit - dp) / (dc - dp);
                out.emplace_back(prev.first + t * (cur.first - prev.first),
                                 prev.second + t * (cur.second - prev.second));
            }
            if (curIn) out.push_back(cur);
        }
        poly = std::move(out);
        if (poly.empty()) break;
    }
    BarnDoorResult16 r;
    r.polygon = poly;
    double area2 = 0, cx = 0, cy = 0;
    for (std::size_t i = 0; i < poly.size(); ++i) {
        auto p = poly[i];
        auto q = poly[(i + 1) % poly.size()];
        double cr = p.first * q.second - q.first * p.second;
        area2 += cr;
        cx += (p.first + q.first) * cr;
        cy += (p.second + q.second) * cr;
    }
    double area = std::abs(area2) / 2;
    r.areaRatio01 = clamp01(area / kPi);
    if (std::abs(area2) > 1e-15) {
        r.centroidX = cx / (3 * area2);
        r.centroidY = cy / (3 * area2);
    }
    return r;
}
std::vector<Vec3> prismDirections(Vec3 axis, int facets, double deviationDeg,
                                  double rotationDeg) {
    Vec3 a = unit(axis);
    if (len(a) == 0) return {};
    int n = int(clamp(facets, 1, 16));
    Vec3 helper = std::abs(a.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    Vec3 u = unit(cross(helper, a));
    Vec3 v = cross(a, u);
    double dev = deg2rad(clamp(finite(deviationDeg) ? deviationDeg : 0, 0, 90));
    std::vector<Vec3> out;
    for (int i = 0; i < n; ++i) {
        double az = deg2rad(rotationDeg) + 2 * kPi * i / n;
        Vec3 dir = a * std::cos(dev) +
                   (u * std::cos(az) + v * std::sin(az)) * std::sin(dev);
        out.push_back(unit(dir));
    }
    return out;
}

// -------------------------------------------------------------- atmosphere
double transmittance(double extinctionPerM, double distanceM) noexcept {
    if (!(extinctionPerM > 0) || !(distanceM > 0)) return 1.0;
    return std::exp(-extinctionPerM * distanceM);
}
double extinctionFromVisibility(double visibilityM) noexcept {
    return visibilityM > 0 ? 3.912 / visibilityM : 0;
}
double visibilityFromExtinction(double extinctionPerM) noexcept {
    return extinctionPerM > 0 ? 3.912 / extinctionPerM
                              : std::numeric_limits<double>::infinity();
}
double henyeyGreenstein(double g, double cosTheta) noexcept {
    double gg = clamp(finite(g) ? g : 0, -0.999, 0.999);
    double c = clamp(finite(cosTheta) ? cosTheta : 0, -1, 1);
    double denom = 1 + gg * gg - 2 * gg * c;
    return (1 - gg * gg) / (4 * kPi * std::pow(denom, 1.5));
}
std::vector<Issue> validateVolumeBeam(const VolumeBeam16& v) {
    std::vector<Issue> out;
    if (len(v.direction) == 0) err(out, "beam direction must be non-zero");
    if (!(v.lengthM > 0)) err(out, "beam lengthM must be > 0");
    if (!(v.peakCd > 0)) err(out, "beam peakCd must be > 0");
    if (v.extinctionPerM < 0 || !finite(v.extinctionPerM))
        err(out, "extinctionPerM must be >= 0");
    if (v.albedo < 0 || v.albedo > 1) err(out, "albedo must be in [0,1]");
    if (v.asymmetryG <= -1 || v.asymmetryG >= 1)
        err(out, "asymmetryG must be in (-1,1)");
    if (v.samples < 2 || v.samples > 65536)
        err(out, "samples must be in [2,65536]");
    return out;
}
double volumetricBeamBrightness(const VolumeBeam16& v) {
    if (hasErr(validateVolumeBeam(v)) || v.extinctionPerM == 0) return 0;
    Vec3 dir = unit(v.direction);
    int n = v.samples % 2 ? v.samples + 1 : v.samples;
    double s0 = 0.05;  // start just past the lens (1/r^2 singularity)
    if (v.lengthM <= s0) return 0;
    double h = (v.lengthM - s0) / n;
    double kScat = v.extinctionPerM * v.albedo;
    auto integrand = [&](double s) {
        Vec3 p = v.apex + dir * s;
        Vec3 toViewer = v.viewer - p;
        double dv = len(toViewer);
        if (!(dv > 0)) return 0.0;
        double cosTheta = dot(dir, toViewer * (1.0 / dv));
        double phase = henyeyGreenstein(v.asymmetryG, cosTheta);
        return v.peakCd / (s * s) *
               std::exp(-v.extinctionPerM * (s + dv)) * kScat * phase;
    };
    double sum = 0;
    for (int i = 0; i <= n; ++i) {
        double s = s0 + i * h;
        sum += integrand(s) * (i == 0 || i == n ? 1 : (i % 2 ? 4 : 2));
    }
    return sum * h / 3;
}
std::vector<Issue> validateHazeConfig(const HazeConfig16& cfg) {
    std::vector<Issue> v;
    if (!(cfg.peakCd > 0)) err(v, "haze peakCd must be > 0");
    if (!(cfg.beamLengthM > 0)) err(v, "haze beamLengthM must be > 0");
    if (cfg.extinctionMin < 0 || cfg.extinctionMax < cfg.extinctionMin)
        err(v, "haze extinction range invalid");
    if (!(cfg.fps > 0) || cfg.fps > 240) err(v, "fps must be in (0,240]");
    if (cfg.cycleHz < 0) err(v, "cycleHz must be >= 0");
    return v;
}
BakeResult16 renderHazeBake(const Layout13& layout, int frames,
                            const HazeConfig16& cfg) {
    BakeResult16 r;
    r.issues = validateHazeConfig(cfg);
    if (layout.empty()) err(r.issues, "layout is empty");
    if (frames < 1 || frames > kMaxFrames16)
        err(r.issues, "frames must be in [1,36000]");
    if (hasErr(r.issues)) return r;
    const int nf = int(layout.size());
    std::vector<double> raw(std::size_t(frames) * nf, 0);
    double peak = 0;
    for (int f = 0; f < frames; ++f) {
        double t = f / cfg.fps;
        double ph = 0.5 - 0.5 * std::cos(2 * kPi * cfg.cycleHz * t);
        double ext = cfg.extinctionMin +
                     (cfg.extinctionMax - cfg.extinctionMin) * ph;
        for (int i = 0; i < nf; ++i) {
            VolumeBeam16 vb;
            vb.apex = layout[i].pos;
            vb.direction = cfg.target - layout[i].pos;
            vb.lengthM = cfg.beamLengthM;
            vb.viewer = cfg.viewer;
            vb.peakCd = cfg.peakCd;
            vb.extinctionPerM = ext;
            vb.samples = 128;
            double b = volumetricBeamBrightness(vb);
            raw[std::size_t(f) * nf + i] = b;
            peak = std::max(peak, b);
        }
    }
    double scale = cfg.normalizePeak && peak > 0 ? 1.0 / peak : 1.0;
    std::vector<double> cells(std::size_t(frames) * nf * 6, 0);
    for (int f = 0; f < frames; ++f)
        for (int i = 0; i < nf; ++i) {
            double dim = clamp01(raw[std::size_t(f) * nf + i] * scale);
            auto col = fx13::samplePalette(cfg.palette, dim);
            auto aim = fx13::aimAt(layout[i], cfg.target);
            double* c = &cells[(std::size_t(f) * nf + i) * 6];
            c[0] = dim; c[1] = aim.pan; c[2] = aim.tilt;
            c[3] = col[0] * dim; c[4] = col[1] * dim; c[5] = col[2] * dim;
        }
    r.baked = fx9::makeBake(nf, {attr::Dimmer, attr::Pan, attr::Tilt,
                                 attr::Red, attr::Green, attr::Blue},
                            cfg.fps, std::move(cells));
    r.ok = true;
    return r;
}

// -------------------------------------------------------------- perception
void Adaptation16::update(double dtSec, double luminanceCdM2) noexcept {
    if (!(dtSec > 0) || !finite(luminanceCdM2)) return;
    double k = 1 - std::exp(-dtSec / tau_);
    level_ += (std::max(0.0, luminanceCdM2) - level_) * k;
}
double Adaptation16::perceived(double luminanceCdM2) const noexcept {
    if (!(luminanceCdM2 > 0) || !(level_ > 0)) return 0;
    return std::pow(luminanceCdM2 / level_, 0.33);
}
double weberContrast(double luminance, double background) noexcept {
    return background > 0 ? (luminance - background) / background : 0;
}
double michelsonContrast(double lMax, double lMin) noexcept {
    double s = lMax + lMin;
    return s > 0 ? (lMax - lMin) / s : 0;
}
double stevensBrightness(double luminanceCdM2, double exponent) noexcept {
    return luminanceCdM2 > 0 ? std::pow(luminanceCdM2, exponent) : 0;
}
double criticalFlickerHz(double luminanceCdM2, double a, double b) noexcept {
    double l = clamp(finite(luminanceCdM2) ? luminanceCdM2 : 1, 0.01, 10000);
    return std::max(0.0, a * std::log10(l) + b);
}
double flickerVisibility01(double freqHz, double luminanceCdM2) noexcept {
    if (!(freqHz > 0)) return 1;
    double cff = criticalFlickerHz(luminanceCdM2);
    if (!(cff > 0)) return 0;
    double ratio = freqHz / cff;
    return 1.0 / std::sqrt(1 + ratio * ratio);
}
double visualAngleDeg(double sizeM, double distanceM) noexcept {
    if (!(sizeM > 0) || !(distanceM > 0)) return 0;
    return rad2deg(2 * std::atan(sizeM / (2 * distanceM)));
}
double glareRatingUgr(std::span<const GlareSource16> sources,
                      double backgroundCdM2) noexcept {
    if (!(backgroundCdM2 > 0) || sources.empty()) return 0;
    double sum = 0;
    for (const auto& s : sources) {
        if (!(s.luminanceCdM2 > 0) || !(s.solidAngleSr > 0) ||
            !(s.positionIndex > 0))
            continue;
        sum += s.luminanceCdM2 * s.luminanceCdM2 * s.solidAngleSr /
               (s.positionIndex * s.positionIndex);
    }
    if (!(sum > 0)) return 0;
    return 8 * std::log10(0.25 / backgroundCdM2 * sum);
}
std::vector<double> perceptualDimmerLevels(int n) {
    if (n <= 1) return {1.0};
    std::vector<double> out;
    out.reserve(n);
    for (int i = 0; i < n; ++i) {
        double lStar = 100.0 * i / (n - 1);
        double y = lStar > 8 ? std::pow((lStar + 16) / 116, 3)
                             : lStar / 903.3;
        out.push_back(clamp01(y));
    }
    out.front() = 0;
    out.back() = 1;
    return out;
}
fx9::BakedShow9 applyPersistence(const fx9::BakedShow9& baked,
                                 double attackTauSec, double decayTauSec) {
    fx9::BakedShow9 out = baked;
    if (baked.frameCount < 1 || baked.cells() == 0 || !(baked.fps > 0))
        return out;
    double dt = 1.0 / baked.fps;
    double ka = attackTauSec > 0 ? 1 - std::exp(-dt / attackTauSec) : 1;
    double kd = decayTauSec > 0 ? 1 - std::exp(-dt / decayTauSec) : 1;
    const std::size_t cells = baked.cells();
    std::vector<double> state(cells, kNaN);
    for (int f = 0; f < baked.frameCount; ++f)
        for (std::size_t c = 0; c < cells; ++c) {
            std::size_t idx = std::size_t(f) * cells + c;
            double v = baked.frames[idx];
            if (std::isnan(v)) { out.frames[idx] = kNaN; continue; }
            if (std::isnan(state[c])) state[c] = v;
            else state[c] += (v - state[c]) * (v > state[c] ? ka : kd);
            out.frames[idx] = state[c];
        }
    out.hash = fx9::hashFrames(out.frames);
    return out;
}

// ------------------------------------------------------------------ camera
double exposureValue100(double lux) noexcept {
    return lux > 0 ? std::log2(lux / 2.5) : kNaN;
}
double shutterSecForExposure(double ev100, double fNumber,
                             double iso) noexcept {
    if (!(fNumber > 0) || !(iso > 0) || !finite(ev100)) return 0;
    // EV100 = log2(N^2 / t) - log2(ISO/100)
    double evAtIso = ev100 + std::log2(iso / 100);
    return fNumber * fNumber / std::pow(2.0, evAtIso);
}
double apertureForExposure(double ev100, double shutterSec,
                           double iso) noexcept {
    if (!(shutterSec > 0) || !(iso > 0) || !finite(ev100)) return 0;
    double evAtIso = ev100 + std::log2(iso / 100);
    return std::sqrt(shutterSec * std::pow(2.0, evAtIso));
}
double flickerPercent(double minOut, double maxOut) noexcept {
    double s = maxOut + minOut;
    if (!(s > 0) || maxOut < minOut) return 0;
    return 100 * (maxOut - minOut) / s;
}
std::string_view flickerRiskName(FlickerRisk16 r) noexcept {
    switch (r) {
        case FlickerRisk16::NoEffect: return "no-effect";
        case FlickerRisk16::LowRisk: return "low-risk";
        case FlickerRisk16::Visible: return "visible";
    }
    return "visible";
}
FlickerRisk16 flickerRisk(double freqHz, double percentFlicker) noexcept {
    if (freqHz >= 3000) return FlickerRisk16::NoEffect;
    if (!(freqHz > 0)) return FlickerRisk16::Visible;
    if (percentFlicker <= 0.0333 * freqHz) return FlickerRisk16::NoEffect;
    if (percentFlicker <= 0.08 * freqHz) return FlickerRisk16::LowRisk;
    return FlickerRisk16::Visible;
}
double aliasFrequencyHz(double sourceHz, double fps) noexcept {
    if (!(sourceHz >= 0) || !(fps > 0)) return 0;
    return std::abs(sourceHz - std::round(sourceHz / fps) * fps);
}
double rollingShutterBands(double pwmHz, double readoutSec) noexcept {
    return pwmHz > 0 && readoutSec > 0 ? pwmHz * readoutSec : 0;
}
double bandingSeverity01(double pwmHz, double exposureSec,
                         double flickerDepth01) noexcept {
    if (!(pwmHz > 0) || !(exposureSec > 0)) return clamp01(flickerDepth01);
    double x = kPi * pwmHz * exposureSec;
    double sinc = std::abs(std::sin(x) / x);
    return clamp01(flickerDepth01) * sinc;
}
double pwmAverage01(double duty01) noexcept { return clamp01(duty01); }
double pwmFlickerPercent(double duty01) noexcept {
    double d = clamp01(duty01);
    return d <= 0 || d >= 1 ? 0 : 100;
}

// ------------------------------------------------------------ energy/heat
double fixtureWatts(const FixturePower16& p, double dimmer01) noexcept {
    double d = std::isnan(dimmer01) ? 0 : clamp01(dimmer01);
    double shaped = p.exponent > 0 ? std::pow(d, p.exponent) : d;
    return p.idleW + (p.maxW - p.idleW) * shaped;
}
EnergyReport16 bakeEnergy(const fx9::BakedShow9& baked,
                          std::span<const FixturePower16> power,
                          double pricePerKwh, double co2KgPerKwh) {
    EnergyReport16 r;
    int dimCol = baked.attrColumn(attr::Dimmer);
    if (dimCol < 0) err(r.issues, "bake has no dimmer attribute");
    if (power.empty()) err(r.issues, "power curve list is empty");
    if (!power.empty() && int(power.size()) != 1 &&
        int(power.size()) != baked.fixtureCount)
        err(r.issues, "power curves must be 1 (broadcast) or per-fixture");
    if (!(baked.fps > 0) || baked.frameCount < 1)
        err(r.issues, "bake has no frames");
    if (hasErr(r.issues)) return r;
    const int na = int(baked.attributes.size());
    double wattFrames = 0;
    for (int f = 0; f < baked.frameCount; ++f) {
        double frameW = 0;
        for (int i = 0; i < baked.fixtureCount; ++i) {
            double d = baked.frames[(std::size_t(f) * baked.fixtureCount + i) *
                                        na +
                                    dimCol];
            if (std::isnan(d)) ++r.nanCells;
            const FixturePower16& p =
                power.size() == 1 ? power[0] : power[i];
            frameW += fixtureWatts(p, d);
        }
        wattFrames += frameW;
        r.peakW = std::max(r.peakW, frameW);
    }
    r.durationSec = baked.frameCount / baked.fps;
    r.avgW = wattFrames / baked.frameCount;
    r.energyKwh = r.avgW * r.durationSec / 3600000.0;
    r.cost = r.energyKwh * pricePerKwh;
    r.co2Kg = r.energyKwh * co2KgPerKwh;
    r.ok = true;
    return r;
}
double thermalDerate01(double tempC, double startC, double fullC,
                       double floor01) noexcept {
    if (!finite(tempC)) return 1;
    if (tempC <= startC) return 1;
    if (tempC >= fullC) return clamp01(floor01);
    double t = (tempC - startC) / (fullC - startC);
    return 1 + t * (clamp01(floor01) - 1);
}
double junctionTempStep(double tempC, double ambientC, double powerW,
                        double rthCW, double tauSec, double dtSec) noexcept {
    double steady = ambientC + std::max(0.0, powerW) * std::max(0.0, rthCW);
    if (!(tauSec > 0) || !(dtSec > 0)) return steady;
    return steady + (tempC - steady) * std::exp(-dtSec / tauSec);
}
fx9::BakedShow9 applyDimmerScale(const fx9::BakedShow9& baked,
                                 double scale01) {
    fx9::BakedShow9 out = baked;
    int dimCol = baked.attrColumn(attr::Dimmer);
    if (dimCol < 0) return out;
    const int na = int(baked.attributes.size());
    double s = clamp01(scale01);
    for (int f = 0; f < baked.frameCount; ++f)
        for (int i = 0; i < baked.fixtureCount; ++i) {
            std::size_t idx =
                (std::size_t(f) * baked.fixtureCount + i) * na + dimCol;
            if (!std::isnan(out.frames[idx])) out.frames[idx] *= s;
        }
    out.hash = fx9::hashFrames(out.frames);
    return out;
}

// ------------------------------------------------------- presets/text/AI
std::vector<OpticsScene16> opticsPresets() {
    return {
        {"Theatre Wash", 3200, 500, 36, 0.005, 20000, 25,
         BeamProfile16::CosinePower},
        {"Arena Throw", 5600, 800, 12, 0.01, 20000, 25,
         BeamProfile16::Gaussian},
        {"Club Beam Haze", 6500, 150, 8, 0.08, 4000, 30,
         BeamProfile16::Gaussian},
        {"Broadcast Camera", 5600, 1000, 30, 0.003, 50000, 25,
         BeamProfile16::CosinePower},
        {"Museum Accurate", 4000, 200, 24, 0.0, 50000, 25,
         BeamProfile16::TopHat},
        {"Stadium Flood", 5700, 1500, 45, 0.002, 20000, 50,
         BeamProfile16::CosinePower},
    };
}
bool opticsPresetByName(std::string_view name, OpticsScene16& out) {
    for (const auto& p : opticsPresets())
        if (lower(p.name) == lower(name)) { out = p; return true; }
    return false;
}
std::vector<Issue> validateOpticsScene(const OpticsScene16& s) {
    std::vector<Issue> v;
    if (s.name.empty()) err(v, "scene name is empty");
    if (s.kelvin < 1000 || s.kelvin > 40000)
        err(v, "kelvin must be in [1000,40000]");
    if (!(s.targetLux >= 0)) err(v, "targetLux must be >= 0");
    if (!(s.beamAngleDeg > 0) || s.beamAngleDeg > 360)
        err(v, "beamAngleDeg must be in (0,360]");
    if (s.extinctionPerM < 0) err(v, "extinctionPerM must be >= 0");
    if (!(s.pwmHz > 0)) err(v, "pwmHz must be > 0");
    if (!(s.cameraFps > 0)) err(v, "cameraFps must be > 0");
    return v;
}

namespace {
bool parseDouble(std::string_view s, double& out) {
    std::string t(s);
    char* end = nullptr;
    out = std::strtod(t.c_str(), &end);
    return end != t.c_str() && *end == '\0' && std::isfinite(out);
}
std::vector<std::string_view> splitLines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t nl = text.find('\n', start);
        if (nl == std::string_view::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    return lines;
}
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
} // namespace

std::string opticsSceneToText(const OpticsScene16& s) {
    return "lumen-fx16-scene 1\nname " + s.name +
           "\nkelvin " + num(s.kelvin) +
           "\ntargetLux " + num(s.targetLux) +
           "\nbeamAngleDeg " + num(s.beamAngleDeg) +
           "\nextinctionPerM " + num(s.extinctionPerM) +
           "\npwmHz " + num(s.pwmHz) +
           "\ncameraFps " + num(s.cameraFps) +
           "\nprofile " + std::string(beamProfileName(s.profile)) + "\n";
}
bool opticsSceneFromText(std::string_view text, OpticsScene16& out,
                         std::vector<Issue>* issues) {
    OpticsScene16 tmp;
    bool header = false, haveName = false;
    auto fail = [&](const char* m) {
        if (issues) err(*issues, m);
        return false;
    };
    for (std::string_view line : splitLines(text)) {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        std::size_t sp = line.find(' ');
        std::string_view key = line.substr(0, sp);
        std::string_view val =
            sp == std::string_view::npos ? "" : line.substr(sp + 1);
        if (!header) {
            if (line != "lumen-fx16-scene 1") return fail("bad scene header");
            header = true;
            continue;
        }
        double d;
        if (key == "name") { tmp.name = std::string(val); haveName = true; }
        else if (key == "kelvin" && parseDouble(val, d)) tmp.kelvin = d;
        else if (key == "targetLux" && parseDouble(val, d)) tmp.targetLux = d;
        else if (key == "beamAngleDeg" && parseDouble(val, d))
            tmp.beamAngleDeg = d;
        else if (key == "extinctionPerM" && parseDouble(val, d))
            tmp.extinctionPerM = d;
        else if (key == "pwmHz" && parseDouble(val, d)) tmp.pwmHz = d;
        else if (key == "cameraFps" && parseDouble(val, d)) tmp.cameraFps = d;
        else if (key == "profile" && beamProfileFromName(val, tmp.profile)) {}
        else return fail("unknown or malformed scene line");
    }
    if (!header || !haveName) return fail("incomplete scene text");
    auto v = validateOpticsScene(tmp);
    if (hasErr(v)) {
        if (issues) issues->insert(issues->end(), v.begin(), v.end());
        return false;
    }
    out = tmp;
    return true;
}
std::string emittersToText(std::span<const Emitter16> emitters) {
    std::string out = "lumen-fx16-emitters 1\n";
    for (const auto& e : emitters)
        out += "emitter " + e.name + " " + num(e.xyzPerUnit.x) + " " +
               num(e.xyzPerUnit.y) + " " + num(e.xyzPerUnit.z) + " " +
               num(e.maxDrive) + " " + num(e.watts) + "\n";
    return out;
}
bool emittersFromText(std::string_view text, std::vector<Emitter16>& out,
                      std::vector<Issue>* issues) {
    std::vector<Emitter16> tmp;
    bool header = false;
    auto fail = [&](const char* m) {
        if (issues) err(*issues, m);
        return false;
    };
    for (std::string_view line : splitLines(text)) {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        if (!header) {
            if (line != "lumen-fx16-emitters 1")
                return fail("bad emitters header");
            header = true;
            continue;
        }
        // emitter <name> <x> <y> <z> <maxDrive> <watts>
        std::vector<std::string_view> tok;
        std::size_t start = 0;
        while (start < line.size()) {
            std::size_t sp = line.find(' ', start);
            if (sp == std::string_view::npos) {
                tok.push_back(line.substr(start));
                break;
            }
            if (sp > start) tok.push_back(line.substr(start, sp - start));
            start = sp + 1;
        }
        if (tok.size() != 7 || tok[0] != "emitter")
            return fail("malformed emitter line");
        Emitter16 e;
        e.name = std::string(tok[1]);
        double vals[5];
        for (int i = 0; i < 5; ++i)
            if (!parseDouble(tok[2 + i], vals[i]))
                return fail("malformed emitter number");
        e.xyzPerUnit = {vals[0], vals[1], vals[2]};
        e.maxDrive = vals[3];
        e.watts = vals[4];
        tmp.push_back(e);
    }
    if (!header) return fail("incomplete emitters text");
    auto v = validateEmitters(tmp);
    if (hasErr(v)) {
        if (issues) issues->insert(issues->end(), v.begin(), v.end());
        return false;
    }
    out = std::move(tmp);
    return true;
}

std::string_view opticsKindName(OpticsKind16 k) noexcept {
    switch (k) {
        case OpticsKind16::Wash: return "wash";
        case OpticsKind16::HazeBeam: return "haze-beam";
        case OpticsKind16::Broadcast: return "broadcast";
        case OpticsKind16::ColourAccurate: return "colour-accurate";
        case OpticsKind16::LongThrow: return "long-throw";
        case OpticsKind16::Perceptual: return "perceptual";
    }
    return "wash";
}
OpticsSuggestion16 suggestOptics(std::string_view intent, double energy,
                                 const fx2::TeachLog* teach) {
    OpticsSuggestion16 s;
    double e = clamp01(finite(energy) ? energy : 0.5);
    auto has = [&](std::string_view w) { return containsCi(intent, w); };
    if (has("haze") || has("beam") || has("laser") || has("club") ||
        has("volumetric")) {
        s.kind = OpticsKind16::HazeBeam;
        s.presetName = "Club Beam Haze";
        s.confidence = 0.85;
        s.rationale = "volumetric beams need haze extinction in the sweet "
                      "spot: enough scattering to see the beam, not so "
                      "much it chokes itself";
    } else if (has("camera") || has("broadcast") || has("tv") ||
               has("stream") || has("flicker") || has("banding")) {
        s.kind = OpticsKind16::Broadcast;
        s.presetName = "Broadcast Camera";
        s.confidence = 0.86;
        s.rationale = "high PWM frequency and even wash keep rolling-"
                      "shutter banding and alias flicker off camera";
    } else if (has("museum") || has("accurate") || has("gallery") ||
               has("skin") || has("colour") || has("color")) {
        s.kind = OpticsKind16::ColourAccurate;
        s.presetName = "Museum Accurate";
        s.confidence = 0.82;
        s.rationale = "emitter mixing against a Lab target with deltaE "
                      "residual keeps colours honest, not just bright";
    } else if (has("arena") || has("stadium") || has("throw") ||
               has("outdoor") || has("distance")) {
        s.kind = OpticsKind16::LongThrow;
        s.presetName = e > 0.7 ? "Stadium Flood" : "Arena Throw";
        s.confidence = 0.8;
        s.rationale = "inverse-square losses dominate at distance: "
                      "narrow beam, high candela, check lux at target";
    } else if (has("dim") || has("fade") || has("smooth") ||
               has("perceptual") || has("eye")) {
        s.kind = OpticsKind16::Perceptual;
        s.presetName = "Theatre Wash";
        s.confidence = 0.78;
        s.rationale = "L*-uniform dimmer levels and adaptation-aware "
                      "brightness make low-end fades look smooth";
    } else {
        s.kind = OpticsKind16::Wash;
        s.presetName = e > 0.65 ? "Arena Throw" : "Theatre Wash";
        s.confidence = 0.6;
        s.rationale = "even wash first: solve dimmers for target lux and "
                      "uniformity U0 before adding looks";
    }
    if (teach) s.confidence = clamp01(s.confidence + teach->bias());
    return s;
}
std::string explainColour(Xyz16 c) {
    Lab16 lab = xyzToLab(c);
    Lch16 lch = labToLch(lab);
    double cct = cctFromXyz(c);
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "XYZ %.3f/%.3f/%.3f, Lab L*%.1f a*%.1f b*%.1f, "
                  "chroma %.1f hue %.0f deg, CCT %s, %s sRGB gamut",
                  c.x, c.y, c.z, lab.l, lab.a, lab.b, lch.c, lch.hDeg,
                  finite(cct) ? fmt("%.0f K", cct).c_str() : "n/a",
                  inSrgbGamut(c) ? "inside" : "outside");
    return buf;
}
std::string explainGrid(const GridResult16& g) {
    if (!g.ok) return "illuminance grid invalid";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "lux min %.0f avg %.0f max %.0f, uniformity U0 %.2f "
                  "U1 %.2f, coverage %.0f%%",
                  g.minLux, g.avgLux, g.maxLux, g.uniformityU0,
                  g.uniformityU1, g.coverage01 * 100);
    return buf;
}
std::string explainWash(const WashSolve16& w, double targetLux) {
    if (!w.ok) return "wash solve invalid";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "wash target %.0f lux: RMS error %.1f lux, uniformity "
                  "U0 %.2f over %zu sources",
                  targetLux, w.rmsErrorLux, w.uniformityU0, w.dimmers.size());
    return buf;
}
std::string explainScene(const OpticsScene16& s) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "%s: %.0f K, target %.0f lux, %.0f deg %s beam, haze "
                  "extinction %.3f/m (visibility %.0f m), PWM %.0f Hz at "
                  "%.0f fps camera (alias %.1f Hz)",
                  s.name.c_str(), s.kelvin, s.targetLux, s.beamAngleDeg,
                  std::string(beamProfileName(s.profile)).c_str(),
                  s.extinctionPerM,
                  std::min(visibilityFromExtinction(s.extinctionPerM),
                           100000.0),
                  s.pwmHz, s.cameraFps, aliasFrequencyHz(s.pwmHz, s.cameraFps));
    return buf;
}
std::string explainEnergy(const EnergyReport16& e) {
    if (!e.ok) return "energy report invalid";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "%.2f kWh over %.0f s, avg %.0f W peak %.0f W, cost "
                  "%.2f, CO2 %.2f kg",
                  e.energyKwh, e.durationSec, e.avgW, e.peakW, e.cost,
                  e.co2Kg);
    return buf;
}

} // namespace lumen::fx16
