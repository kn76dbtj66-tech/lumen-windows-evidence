// LUMEN color6 — 1D/3D LUT implementation.
#include "lumen/color6/lut3d.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::color6 {
namespace {
using color::clamp01;
using color::clampd;
bool finiteTriple(const RgbTriple& t) {
    return std::isfinite(t[0]) && std::isfinite(t[1]) && std::isfinite(t[2]);
}
RgbTriple lerp3(const RgbTriple& a, const RgbTriple& b, double t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
            a[2] + (b[2] - a[2]) * t};
}
RgbTriple addScaled(const RgbTriple& a, const RgbTriple& b, double s) {
    return {a[0] + b[0] * s, a[1] + b[1] * s, a[2] + b[2] * s};
}
} // namespace

// ------------------------------------------------------------------- 1D
bool Lut1D::isValid() const {
    if (entries.size() < 2) return false;
    for (const auto& e : entries) if (!finiteTriple(e)) return false;
    return true;
}
RgbTriple Lut1D::apply(const RgbTriple& in) const {
    if (entries.size() < 2) return in;
    RgbTriple out;
    const double n = static_cast<double>(entries.size() - 1);
    for (int ch = 0; ch < 3; ++ch) {
        const double x = clamp01(std::isfinite(in[ch]) ? in[ch] : 0.0) * n;
        const std::size_t i = std::min<std::size_t>(
            static_cast<std::size_t>(x), entries.size() - 2);
        const double t = x - static_cast<double>(i);
        out[ch] = entries[i][ch] + (entries[i + 1][ch] - entries[i][ch]) * t;
    }
    return out;
}
Lut1D Lut1D::identity(std::size_t size) {
    return fromFunction(size, [](double x) { return RgbTriple{x, x, x}; });
}
Lut1D Lut1D::gamma(double exponent, std::size_t size) {
    const double e = std::isfinite(exponent) && exponent > 0 ? exponent : 1.0;
    return fromFunction(size, [e](double x) {
        const double y = std::pow(x, e);
        return RgbTriple{y, y, y};
    });
}
Lut1D Lut1D::fromFunction(std::size_t size,
                          const std::function<RgbTriple(double)>& f) {
    Lut1D lut;
    size = std::clamp<std::size_t>(size, 2, 65536);
    lut.entries.resize(size);
    for (std::size_t i = 0; i < size; ++i)
        lut.entries[i] = f(static_cast<double>(i) / (size - 1));
    return lut;
}

// ------------------------------------------------------------------- 3D
const char* lutInterpName(LutInterp i) {
    return i == LutInterp::Trilinear ? "trilinear" : "tetrahedral";
}
std::optional<LutInterp> lutInterpFromName(const std::string& name) {
    std::string n;
    for (char ch : name) n += static_cast<char>(std::tolower((unsigned char)ch));
    if (n == "trilinear" || n == "tri") return LutInterp::Trilinear;
    if (n == "tetrahedral" || n == "tetra") return LutInterp::Tetrahedral;
    return std::nullopt;
}

bool Lut3D::isValid() const {
    if (size < 2 || size > 65) return false;
    if (nodes.size() != static_cast<std::size_t>(size) * size * size)
        return false;
    for (int ch = 0; ch < 3; ++ch)
        if (!std::isfinite(domainMin[ch]) || !std::isfinite(domainMax[ch]) ||
            domainMax[ch] <= domainMin[ch]) return false;
    for (const auto& nd : nodes) if (!finiteTriple(nd)) return false;
    return true;
}
std::size_t Lut3D::index(int r, int g, int b) const {
    return (static_cast<std::size_t>(b) * size + g) * size + r;
}
RgbTriple Lut3D::nodeAt(int r, int g, int b) const {
    r = std::clamp(r, 0, size - 1); g = std::clamp(g, 0, size - 1);
    b = std::clamp(b, 0, size - 1);
    return nodes[index(r, g, b)];
}

RgbTriple Lut3D::apply(const RgbTriple& in, LutInterp interp) const {
    // Cheap structural check only: full node validation is isValid()'s job
    // (apply is called per pixel / inside LUT inversion).
    if (size < 2 || size > 65 ||
        nodes.size() != static_cast<std::size_t>(size) * size * size)
        return in;
    for (int ch = 0; ch < 3; ++ch)
        if (!(domainMax[ch] > domainMin[ch])) return in;
    double u[3];
    int i0[3];
    double f[3];
    for (int ch = 0; ch < 3; ++ch) {
        const double x = std::isfinite(in[ch]) ? in[ch] : domainMin[ch];
        u[ch] = clamp01((x - domainMin[ch]) / (domainMax[ch] - domainMin[ch]));
        const double scaled = u[ch] * (size - 1);
        i0[ch] = std::min(static_cast<int>(scaled), size - 2);
        f[ch] = scaled - i0[ch];
    }
    const int r = i0[0], g = i0[1], b = i0[2];
    const double fr = f[0], fg = f[1], fb = f[2];
    if (interp == LutInterp::Trilinear) {
        RgbTriple c00 = lerp3(nodeAt(r, g, b), nodeAt(r + 1, g, b), fr);
        RgbTriple c10 = lerp3(nodeAt(r, g + 1, b), nodeAt(r + 1, g + 1, b), fr);
        RgbTriple c01 = lerp3(nodeAt(r, g, b + 1), nodeAt(r + 1, g, b + 1), fr);
        RgbTriple c11 = lerp3(nodeAt(r, g + 1, b + 1),
                              nodeAt(r + 1, g + 1, b + 1), fr);
        return lerp3(lerp3(c00, c10, fg), lerp3(c01, c11, fg), fb);
    }
    // Tetrahedral: 6 cases by ordering of fractions (standard decomposition).
    const RgbTriple c000 = nodeAt(r, g, b);
    const RgbTriple c111 = nodeAt(r + 1, g + 1, b + 1);
    RgbTriple out;
    if (fr >= fg && fg >= fb) {
        const RgbTriple c100 = nodeAt(r + 1, g, b), c110 = nodeAt(r + 1, g + 1, b);
        out = addScaled(addScaled(addScaled(c000, [&] {
            RgbTriple d; for (int i = 0; i < 3; ++i) d[i] = c100[i] - c000[i];
            return d; }(), fr), [&] {
            RgbTriple d; for (int i = 0; i < 3; ++i) d[i] = c110[i] - c100[i];
            return d; }(), fg), [&] {
            RgbTriple d; for (int i = 0; i < 3; ++i) d[i] = c111[i] - c110[i];
            return d; }(), fb);
    } else if (fr >= fb && fb >= fg) {
        const RgbTriple c100 = nodeAt(r + 1, g, b), c101 = nodeAt(r + 1, g, b + 1);
        out = c000;
        for (int i = 0; i < 3; ++i)
            out[i] += fr * (c100[i] - c000[i]) + fb * (c101[i] - c100[i]) +
                      fg * (c111[i] - c101[i]);
    } else if (fb >= fr && fr >= fg) {
        const RgbTriple c001 = nodeAt(r, g, b + 1), c101 = nodeAt(r + 1, g, b + 1);
        out = c000;
        for (int i = 0; i < 3; ++i)
            out[i] += fb * (c001[i] - c000[i]) + fr * (c101[i] - c001[i]) +
                      fg * (c111[i] - c101[i]);
    } else if (fg >= fr && fr >= fb) {
        const RgbTriple c010 = nodeAt(r, g + 1, b), c110 = nodeAt(r + 1, g + 1, b);
        out = c000;
        for (int i = 0; i < 3; ++i)
            out[i] += fg * (c010[i] - c000[i]) + fr * (c110[i] - c010[i]) +
                      fb * (c111[i] - c110[i]);
    } else if (fg >= fb && fb >= fr) {
        const RgbTriple c010 = nodeAt(r, g + 1, b), c011 = nodeAt(r, g + 1, b + 1);
        out = c000;
        for (int i = 0; i < 3; ++i)
            out[i] += fg * (c010[i] - c000[i]) + fb * (c011[i] - c010[i]) +
                      fr * (c111[i] - c011[i]);
    } else { // fb >= fg >= fr
        const RgbTriple c001 = nodeAt(r, g, b + 1), c011 = nodeAt(r, g + 1, b + 1);
        out = c000;
        for (int i = 0; i < 3; ++i)
            out[i] += fb * (c001[i] - c000[i]) + fg * (c011[i] - c001[i]) +
                      fr * (c111[i] - c011[i]);
    }
    return out;
}

Srgb Lut3D::applySrgb(const Srgb& c, LutInterp interp) const {
    const RgbTriple o = apply({c.r, c.g, c.b}, interp);
    return Srgb{o[0], o[1], o[2]}.clamped();
}
std::vector<RgbTriple> Lut3D::applyBatch(const std::vector<RgbTriple>& in,
                                         LutInterp interp) const {
    std::vector<RgbTriple> out;
    out.reserve(in.size());
    for (const auto& t : in) out.push_back(apply(t, interp));
    return out;
}

Lut3D Lut3D::identity(int size) {
    return fromFunction(size, [](const RgbTriple& in) { return in; });
}
Lut3D Lut3D::fromFunction(int size,
                          const std::function<RgbTriple(const RgbTriple&)>& f) {
    Lut3D lut;
    lut.size = std::clamp(size, 2, 65);
    lut.nodes.resize(static_cast<std::size_t>(lut.size) * lut.size * lut.size);
    for (int b = 0; b < lut.size; ++b)
        for (int g = 0; g < lut.size; ++g)
            for (int r = 0; r < lut.size; ++r) {
                const RgbTriple in{double(r) / (lut.size - 1),
                                   double(g) / (lut.size - 1),
                                   double(b) / (lut.size - 1)};
                lut.nodes[lut.index(r, g, b)] = f(in);
            }
    return lut;
}
Lut3D Lut3D::fromLut1D(const Lut1D& shaper, int size) {
    return fromFunction(size, [&](const RgbTriple& in) {
        return shaper.apply(in);
    });
}

bool CubeLut::isValid() const {
    return lut.isValid() && (!shaper || shaper->isValid());
}
RgbTriple CubeLut::apply(const RgbTriple& in, LutInterp interp) const {
    return lut.apply(shaper ? shaper->apply(in) : in, interp);
}

Lut3D composeLuts(const Lut3D& outer, const Lut3D& inner, int size) {
    if (!outer.isValid() || !inner.isValid()) return Lut3D{};
    const int n = size > 0 ? size : std::max(outer.size, inner.size);
    Lut3D out = Lut3D::fromFunction(n, [&](const RgbTriple& in) {
        return outer.apply(inner.apply(in));
    });
    out.domainMin = inner.domainMin;
    out.domainMax = inner.domainMax;
    return out;
}
Lut3D blendLuts(const Lut3D& a, const Lut3D& b, double t01) {
    if (!a.isValid() || !b.isValid() || a.size != b.size) return Lut3D{};
    Lut3D out = a;
    const double t = clamp01(t01);
    for (std::size_t i = 0; i < out.nodes.size(); ++i)
        out.nodes[i] = lerp3(a.nodes[i], b.nodes[i], t);
    return out;
}
Lut3D resampleLut(const Lut3D& lut, int newSize) {
    if (!lut.isValid()) return Lut3D{};
    Lut3D out = Lut3D::fromFunction(newSize, [&](const RgbTriple& in) {
        RgbTriple dom;
        for (int ch = 0; ch < 3; ++ch)
            dom[ch] = lut.domainMin[ch] +
                      in[ch] * (lut.domainMax[ch] - lut.domainMin[ch]);
        return lut.apply(dom);
    });
    out.domainMin = lut.domainMin;
    out.domainMax = lut.domainMax;
    return out;
}
Lut3D adjustLut(const Lut3D& lut, double scale, double offset, double pivot) {
    if (!lut.isValid()) return Lut3D{};
    Lut3D out = lut;
    for (auto& nd : out.nodes)
        for (int ch = 0; ch < 3; ++ch)
            nd[ch] = pivot + (nd[ch] - pivot) * scale + offset;
    return out;
}

namespace {
// Solve lut(x) = target by damped Gauss-Newton with numeric Jacobian.
RgbTriple invertPoint(const Lut3D& lut, const RgbTriple& target,
                      RgbTriple x) {
    for (int i = 0; i < 3; ++i)
        x[i] = clampd(x[i], lut.domainMin[i], lut.domainMax[i]);
    for (int iter = 0; iter < 40; ++iter) {
        const RgbTriple y = lut.apply(x);
        double err[3] = {target[0] - y[0], target[1] - y[1], target[2] - y[2]};
        const double errNorm = std::sqrt(err[0] * err[0] + err[1] * err[1] +
                                         err[2] * err[2]);
        if (errNorm < 1e-9) break;
        double jac[3][3];
        const double h = 1e-4;
        for (int col = 0; col < 3; ++col) {
            // apply() clamps to the domain, so difference inward at edges.
            const double dir = x[col] + h <= lut.domainMax[col] ? 1.0 : -1.0;
            RgbTriple xp = x; xp[col] += dir * h;
            const RgbTriple yp = lut.apply(xp);
            for (int row = 0; row < 3; ++row)
                jac[row][col] = (yp[row] - y[row]) / (dir * h);
        }
        // Normal equations (J^T J + lambda I) dx = J^T err.
        double a[3][4] = {};
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                double s = (i == j) ? 1e-9 : 0.0;
                for (int k = 0; k < 3; ++k) s += jac[k][i] * jac[k][j];
                a[i][j] = s;
            }
            double s = 0;
            for (int k = 0; k < 3; ++k) s += jac[k][i] * err[k];
            a[i][3] = s;
        }
        for (int col = 0; col < 3; ++col) {
            int piv = col;
            for (int r2 = col + 1; r2 < 3; ++r2)
                if (std::abs(a[r2][col]) > std::abs(a[piv][col])) piv = r2;
            if (std::abs(a[piv][col]) < 1e-15) return x;
            if (piv != col)
                for (int k = 0; k < 4; ++k) std::swap(a[piv][k], a[col][k]);
            for (int r2 = 0; r2 < 3; ++r2) {
                if (r2 == col) continue;
                const double f = a[r2][col] / a[col][col];
                for (int k = col; k < 4; ++k) a[r2][k] -= f * a[col][k];
            }
        }
        double step = 0;
        for (int i = 0; i < 3; ++i) {
            const double dx = clampd(a[i][3] / a[i][i], -0.25, 0.25);
            x[i] = clampd(x[i] + dx, lut.domainMin[i], lut.domainMax[i]);
            step = std::max(step, std::abs(dx));
        }
        if (step < 1e-10) break;
    }
    return x;
}
} // namespace

Lut3D invertLut(const Lut3D& lut, int size) {
    if (!lut.isValid()) return Lut3D{};
    const int n = size > 0 ? std::clamp(size, 2, 65) : lut.size;
    Lut3D out;
    out.size = n;
    out.nodes.resize(static_cast<std::size_t>(n) * n * n);
    RgbTriple warm{0, 0, 0};
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) {
                const RgbTriple target{double(r) / (n - 1), double(g) / (n - 1),
                                       double(b) / (n - 1)};
                if (r == 0) warm = target;
                warm = invertPoint(lut, target, warm);
                out.nodes[out.index(r, g, b)] = warm;
            }
    return out;
}

LutStats analyzeLut(const Lut3D& lut) {
    LutStats s;
    if (!lut.isValid()) return s;
    s.valid = true;
    s.outMin = {1e30, 1e30, 1e30};
    s.outMax = {-1e30, -1e30, -1e30};
    double devSum = 0;
    std::size_t clipped = 0, monoOk = 0, monoTotal = 0;
    for (int b = 0; b < lut.size; ++b)
        for (int g = 0; g < lut.size; ++g)
            for (int r = 0; r < lut.size; ++r) {
                const RgbTriple nd = lut.nodeAt(r, g, b);
                const RgbTriple id{double(r) / (lut.size - 1),
                                   double(g) / (lut.size - 1),
                                   double(b) / (lut.size - 1)};
                double dev = 0;
                bool clip = false;
                for (int ch = 0; ch < 3; ++ch) {
                    dev = std::max(dev, std::abs(nd[ch] - id[ch]));
                    s.outMin[ch] = std::min(s.outMin[ch], nd[ch]);
                    s.outMax[ch] = std::max(s.outMax[ch], nd[ch]);
                    if (nd[ch] < 0 || nd[ch] > 1) clip = true;
                }
                s.identityMaxDev = std::max(s.identityMaxDev, dev);
                devSum += dev;
                if (clip) ++clipped;
                const int nb[3][3] = {{r + 1, g, b}, {r, g + 1, b}, {r, g, b + 1}};
                for (int axis = 0; axis < 3; ++axis) {
                    if (nb[axis][axis] >= lut.size) continue;
                    const RgbTriple other =
                        lut.nodeAt(nb[axis][0], nb[axis][1], nb[axis][2]);
                    double step = 0;
                    for (int ch = 0; ch < 3; ++ch)
                        step = std::max(step, std::abs(other[ch] - nd[ch]));
                    s.maxNeighborStep = std::max(s.maxNeighborStep, step);
                    ++monoTotal;
                    if (other[axis] >= nd[axis] - 1e-12) ++monoOk;
                }
            }
    s.identityMeanDev = devSum / static_cast<double>(lut.nodes.size());
    s.clippedFraction =
        static_cast<double>(clipped) / static_cast<double>(lut.nodes.size());
    s.monotonicFraction = monoTotal ? double(monoOk) / double(monoTotal) : 1.0;
    return s;
}

double inverseResidual(const Lut3D& original, const Lut3D& inverse,
                       int probesPerAxis) {
    if (!original.isValid() || !inverse.isValid()) return 1e30;
    const int n = std::clamp(probesPerAxis, 2, 33);
    double worst = 0;
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) {
                const RgbTriple x{double(r) / (n - 1), double(g) / (n - 1),
                                  double(b) / (n - 1)};
                const RgbTriple back = inverse.apply(original.apply(x));
                for (int ch = 0; ch < 3; ++ch)
                    worst = std::max(worst, std::abs(back[ch] - x[ch]));
            }
    return worst;
}

// ---------------------------------------------------------------- .cube
CubeParseResult parseCube(const std::string& text) {
    CubeParseResult res;
    CubeLut cube;
    int lut1dSize = 0, lut3dSize = 0;
    std::vector<RgbTriple> data1d, data3d;
    RgbTriple dmin{0, 0, 0}, dmax{1, 1, 1};
    std::istringstream stream(text);
    std::string line;
    int lineNo = 0;
    auto fail = [&](const std::string& msg) {
        res.error = msg;
        res.errorLine = lineNo;
        return res;
    };
    while (std::getline(stream, line)) {
        ++lineNo;
        std::istringstream ls(line);
        std::string first;
        if (!(ls >> first)) continue;
        if (first[0] == '#') continue;
        std::string upper = first;
        for (char& ch : upper) ch = static_cast<char>(std::toupper((unsigned char)ch));
        if (upper == "TITLE") {
            const std::size_t q1 = line.find('"'), q2 = line.rfind('"');
            cube.title = (q1 != std::string::npos && q2 > q1)
                             ? line.substr(q1 + 1, q2 - q1 - 1) : "";
        } else if (upper == "LUT_1D_SIZE") {
            if (!(ls >> lut1dSize) || lut1dSize < 2 || lut1dSize > 65536)
                return fail("bad LUT_1D_SIZE");
        } else if (upper == "LUT_3D_SIZE") {
            if (!(ls >> lut3dSize) || lut3dSize < 2 || lut3dSize > 65)
                return fail("bad LUT_3D_SIZE");
        } else if (upper == "DOMAIN_MIN") {
            if (!(ls >> dmin[0] >> dmin[1] >> dmin[2]))
                return fail("bad DOMAIN_MIN");
        } else if (upper == "DOMAIN_MAX") {
            if (!(ls >> dmax[0] >> dmax[1] >> dmax[2]))
                return fail("bad DOMAIN_MAX");
        } else if (upper == "LUT_1D_INPUT_RANGE" || upper == "LUT_3D_INPUT_RANGE") {
            continue; // tolerated, domain keywords carry the same info here
        } else {
            // Data line: three numbers.
            try {
                std::size_t pos = 0;
                RgbTriple t;
                t[0] = std::stod(first, &pos);
                if (pos != first.size()) return fail("unrecognised line: " + first);
                if (!(ls >> t[1] >> t[2])) return fail("expected 3 values");
                if (!finiteTriple(t)) return fail("non-finite LUT value");
                if (lut1dSize > 0 &&
                    data1d.size() < static_cast<std::size_t>(lut1dSize))
                    data1d.push_back(t);
                else
                    data3d.push_back(t);
            } catch (...) {
                return fail("unrecognised line: " + first);
            }
        }
    }
    if (lut3dSize == 0) { res.error = "missing LUT_3D_SIZE"; return res; }
    const std::size_t expect3d =
        static_cast<std::size_t>(lut3dSize) * lut3dSize * lut3dSize;
    if (data3d.size() != expect3d) {
        res.error = "expected " + std::to_string(expect3d) + " 3D entries, got " +
                    std::to_string(data3d.size());
        return res;
    }
    if (lut1dSize > 0 && data1d.size() != static_cast<std::size_t>(lut1dSize)) {
        res.error = "incomplete 1D shaper";
        return res;
    }
    cube.lut.size = lut3dSize;
    cube.lut.nodes = std::move(data3d);
    cube.lut.domainMin = dmin;
    cube.lut.domainMax = dmax;
    if (lut1dSize > 0) {
        Lut1D shaper;
        shaper.entries = std::move(data1d);
        cube.shaper = std::move(shaper);
    }
    if (!cube.isValid()) { res.error = "invalid LUT (domain or values)"; return res; }
    res.lut = std::move(cube);
    return res;
}

std::string formatCube(const CubeLut& cube, int precision) {
    if (!cube.isValid()) return "";
    precision = std::clamp(precision, 1, 10);
    char fmt[32];
    std::snprintf(fmt, sizeof(fmt), "%%.%df %%.%df %%.%df\n", precision,
                  precision, precision);
    std::string out = "# LUMEN color6 .cube export\n";
    if (!cube.title.empty()) out += "TITLE \"" + cube.title + "\"\n";
    char buf[160];
    if (cube.shaper) {
        std::snprintf(buf, sizeof(buf), "LUT_1D_SIZE %zu\n",
                      cube.shaper->entries.size());
        out += buf;
    }
    std::snprintf(buf, sizeof(buf), "LUT_3D_SIZE %d\n", cube.lut.size);
    out += buf;
    std::snprintf(buf, sizeof(buf), "DOMAIN_MIN %.6f %.6f %.6f\n",
                  cube.lut.domainMin[0], cube.lut.domainMin[1],
                  cube.lut.domainMin[2]);
    out += buf;
    std::snprintf(buf, sizeof(buf), "DOMAIN_MAX %.6f %.6f %.6f\n",
                  cube.lut.domainMax[0], cube.lut.domainMax[1],
                  cube.lut.domainMax[2]);
    out += buf;
    auto emit = [&](const RgbTriple& t) {
        std::snprintf(buf, sizeof(buf), fmt, t[0], t[1], t[2]);
        out += buf;
    };
    if (cube.shaper) for (const auto& e : cube.shaper->entries) emit(e);
    for (const auto& nd : cube.lut.nodes) emit(nd);
    return out;
}

// ----------------------------------------------------------------- Hald
int haldLutSize(int level) {
    if (level < 2 || level > 16) return 0;
    return level * level;
}
std::vector<RgbTriple> haldIdentityPixels(int level) {
    const int size = haldLutSize(level);
    if (size == 0) return {};
    const Lut3D id = Lut3D::identity(size);
    return haldPixelsFromLut(id, level);
}
std::vector<RgbTriple> haldPixelsFromLut(const Lut3D& lut, int level) {
    const int size = haldLutSize(level);
    if (size == 0 || !lut.isValid() || lut.size != size) return {};
    // Hald layout: pixel index = node index (red fastest, then green, then
    // blue), image is level^3 wide; row-major flattening is exactly that.
    return lut.nodes;
}
std::optional<Lut3D> lutFromHaldPixels(const std::vector<RgbTriple>& pixels,
                                       int level) {
    const int size = haldLutSize(level);
    if (size == 0) return std::nullopt;
    if (pixels.size() != static_cast<std::size_t>(size) * size * size)
        return std::nullopt;
    Lut3D lut;
    lut.size = size;
    lut.nodes = pixels;
    if (!lut.isValid()) return std::nullopt;
    return lut;
}

} // namespace lumen::color6
