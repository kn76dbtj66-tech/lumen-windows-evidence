#include "lumen/curves/curves.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>

namespace lumen::curves {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
bool finite(double v) { return std::isfinite(v); }

// Cubic bezier with endpoints (0,0),(1,1): solve x(u)=t for u (Newton with
// bisection fallback, x monotonic because x1,x2 in [0,1]), return y(u).
double bezierSample(double x1, double y1, double x2, double y2, double t) {
    if (t <= 0.0) return 0.0;
    if (t >= 1.0) return 1.0;
    auto bx = [&](double u) {
        double v = 1.0 - u;
        return 3 * v * v * u * x1 + 3 * v * u * u * x2 + u * u * u;
    };
    auto by = [&](double u) {
        double v = 1.0 - u;
        return 3 * v * v * u * y1 + 3 * v * u * u * y2 + u * u * u;
    };
    auto dbx = [&](double u) {
        double v = 1.0 - u;
        return 3 * v * v * x1 + 6 * v * u * (x2 - x1) + 3 * u * u * (1.0 - x2);
    };
    double lo = 0.0, hi = 1.0, u = t;
    for (int i = 0; i < 64; ++i) {
        double err = bx(u) - t;
        if (std::abs(err) < 1e-12) break;
        if (err > 0) hi = u; else lo = u;
        double d = dbx(u);
        double next = (d > 1e-9) ? u - err / d : 0.5 * (lo + hi);
        if (next <= lo || next >= hi) next = 0.5 * (lo + hi);
        u = next;
    }
    return by(u);
}

// Fritsch-Carlson monotone cubic Hermite through points.
double monotoneCubic(const std::vector<CurvePoint>& p, double t) {
    const std::size_t n = p.size();
    if (t <= p.front().x) return p.front().y;
    if (t >= p.back().x) return p.back().y;
    std::size_t i = 0;
    while (i + 2 < n && t > p[i + 1].x) ++i;
    auto secant = [&](std::size_t j) {
        return (p[j + 1].y - p[j].y) / (p[j + 1].x - p[j].x);
    };
    double m0 = secant(i), m1 = secant(i);
    if (i > 0) m0 = 0.5 * (secant(i - 1) + secant(i));
    if (i + 2 < n) m1 = 0.5 * (secant(i) + secant(i + 1));
    double d = secant(i);
    if (d == 0.0) { m0 = 0.0; m1 = 0.0; }
    else {  // limit tangents to preserve monotonicity
        double a = m0 / d, b = m1 / d;
        double s = a * a + b * b;
        if (s > 9.0) { double tau = 3.0 / std::sqrt(s); m0 = tau * a * d; m1 = tau * b * d; }
        if ((m0 < 0) != (d < 0)) m0 = 0.0;
        if ((m1 < 0) != (d < 0)) m1 = 0.0;
    }
    double h = p[i + 1].x - p[i].x, s = (t - p[i].x) / h;
    double s2 = s * s, s3 = s2 * s;
    return (2 * s3 - 3 * s2 + 1) * p[i].y + (s3 - 2 * s2 + s) * h * m0 +
           (-2 * s3 + 3 * s2) * p[i + 1].y + (s3 - s2) * h * m1;
}

std::string fmt(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

Curve Curve::reverse(Curve inner) {
    Curve c; c.kind = CurveKind::Reverse;
    c.a = std::make_shared<const Curve>(std::move(inner)); return c;
}
Curve Curve::mirror(Curve easeInCurve) {
    Curve c; c.kind = CurveKind::Mirror;
    c.a = std::make_shared<const Curve>(std::move(easeInCurve)); return c;
}
Curve Curve::chain(Curve first, Curve second, double splitAt,
                   std::optional<double> valueAtSplit) {
    Curve c; c.kind = CurveKind::Chain; c.split = splitAt;
    c.splitValue = valueAtSplit.value_or(splitAt);
    c.a = std::make_shared<const Curve>(std::move(first));
    c.b = std::make_shared<const Curve>(std::move(second)); return c;
}
Curve Curve::blend(Curve first, Curve second, double w) {
    Curve c; c.kind = CurveKind::Blend; c.param = w;
    c.a = std::make_shared<const Curve>(std::move(first));
    c.b = std::make_shared<const Curve>(std::move(second)); return c;
}
Curve Curve::invert(Curve inner) {
    Curve c; c.kind = CurveKind::Invert;
    c.a = std::make_shared<const Curve>(std::move(inner)); return c;
}
Curve Curve::remap(Curve inner, double lo, double hi) {
    Curve c; c.kind = CurveKind::Remap; c.remapLo = lo; c.remapHi = hi;
    c.a = std::make_shared<const Curve>(std::move(inner)); return c;
}

double Curve::sample(double t01) const {
    const double t = clamp01(t01);
    switch (kind) {
        case CurveKind::Linear: return t;
        case CurveKind::Power: return std::pow(t, param);
        case CurveKind::EaseInQuad: return t * t;
        case CurveKind::EaseInCubic: return t * t * t;
        case CurveKind::EaseInQuart: { double t2 = t * t; return t2 * t2; }
        case CurveKind::EaseOutQuad: { double u = 1 - t; return 1 - u * u; }
        case CurveKind::EaseOutCubic: { double u = 1 - t; return 1 - u * u * u; }
        case CurveKind::EaseOutQuart: { double u = 1 - t, u2 = u * u; return 1 - u2 * u2; }
        case CurveKind::EaseInOutQuad:
            return t < 0.5 ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t);
        case CurveKind::EaseInOutCubic:
            return t < 0.5 ? 4 * t * t * t : 1 - 4 * (1 - t) * (1 - t) * (1 - t);
        case CurveKind::EaseInOutQuart: {
            if (t < 0.5) { double t2 = t * t; return 8 * t2 * t2; }
            double u = 1 - t, u2 = u * u; return 1 - 8 * u2 * u2;
        }
        case CurveKind::SineIn: return 1.0 - std::cos(t * kPi / 2);
        case CurveKind::SineOut: return std::sin(t * kPi / 2);
        case CurveKind::SineInOut: return 0.5 * (1.0 - std::cos(kPi * t));
        case CurveKind::Exponential:
            return (std::exp(param * t) - 1.0) / (std::exp(param) - 1.0);
        case CurveKind::Logarithmic:
            return std::log1p(param * t) / std::log1p(param);
        case CurveKind::SquareRoot: return std::sqrt(t);
        case CurveKind::SnapStart: return t > 0.0 ? 1.0 : 0.0;
        case CurveKind::SnapEnd: return t >= 1.0 ? 1.0 : 0.0;
        case CurveKind::Step: {
            double n = std::max(1.0, std::floor(param));
            if (t >= 1.0) return 1.0;
            return std::floor(t * n) / n;  // jump at end of each step
        }
        case CurveKind::Bezier: return bezierSample(x1, y1, x2, y2, t);
        case CurveKind::PointsLinear: {
            if (points.empty()) return t;
            if (t <= points.front().x) return points.front().y;
            if (t >= points.back().x) return points.back().y;
            for (std::size_t i = 1; i < points.size(); ++i)
                if (t <= points[i].x) {
                    double f = (t - points[i - 1].x) / (points[i].x - points[i - 1].x);
                    return points[i - 1].y + f * (points[i].y - points[i - 1].y);
                }
            return points.back().y;
        }
        case CurveKind::PointsSmooth:
            return points.size() >= 2 ? monotoneCubic(points, t) : t;
        case CurveKind::Lut: {
            if (lut.empty()) return t;
            if (lut.size() == 1) return lut[0];
            double pos = t * static_cast<double>(lut.size() - 1);
            std::size_t i = static_cast<std::size_t>(std::floor(pos));
            if (i + 1 >= lut.size()) return lut.back();
            double f = pos - static_cast<double>(i);
            return lut[i] + f * (lut[i + 1] - lut[i]);
        }
        case CurveKind::Reverse: return a ? 1.0 - a->sample(1.0 - t) : t;
        case CurveKind::Mirror:
            if (!a) return t;
            return t < 0.5 ? 0.5 * a->sample(2 * t) : 1.0 - 0.5 * a->sample(2 - 2 * t);
        case CurveKind::Chain:
            if (!a || !b) return t;
            if (t < split) return splitValue * a->sample(split > 0 ? t / split : 1.0);
            return splitValue + (1.0 - splitValue) *
                   b->sample(split < 1 ? (t - split) / (1.0 - split) : 1.0);
        case CurveKind::Blend:
            if (!a || !b) return t;
            return (1.0 - param) * a->sample(t) + param * b->sample(t);
        case CurveKind::Invert: return a ? 1.0 - a->sample(t) : 1.0 - t;
        case CurveKind::Remap: {
            if (!a) return t;
            double u = (remapHi > remapLo) ? clamp01((t - remapLo) / (remapHi - remapLo))
                                           : (t < remapLo ? 0.0 : 1.0);
            return a->sample(u);
        }
    }
    return t;
}

double Curve::sampleClamped(double t01) const { return clamp01(sample(t01)); }

double Curve::derivative(double t01) const {
    const double t = clamp01(t01);
    switch (kind) {
        case CurveKind::Linear: return 1.0;
        case CurveKind::Power: return t == 0.0 && param < 1.0
            ? std::numeric_limits<double>::infinity()
            : param * std::pow(t, param - 1.0);
        case CurveKind::EaseInQuad: return 2 * t;
        case CurveKind::EaseInCubic: return 3 * t * t;
        case CurveKind::EaseOutQuad: return 2 * (1 - t);
        case CurveKind::EaseOutCubic: return 3 * (1 - t) * (1 - t);
        case CurveKind::SineInOut: return 0.5 * kPi * std::sin(kPi * t);
        case CurveKind::SnapStart: case CurveKind::SnapEnd: case CurveKind::Step:
            return 0.0;  // away from the jump; jumps have no finite slope
        default: break;
    }
    const double h = 1e-6;
    double lo = std::max(0.0, t - h), hi = std::min(1.0, t + h);
    if (hi == lo) return 0.0;
    return (sample(hi) - sample(lo)) / (hi - lo);
}

bool Curve::isMonotonic() const {
    // Exact knowledge first (sampled check would miss nothing here, but
    // snap/step are monotonic and sampling confirms it too).
    double prev = sample(0.0);
    for (int i = 1; i <= 512; ++i) {
        double v = sample(i / 512.0);
        if (v < prev - 1e-12) return false;
        prev = v;
    }
    return true;
}

std::optional<double> Curve::inverse(double y) const {
    if (!isMonotonic()) return std::nullopt;
    double y0 = sample(0.0), y1 = sample(1.0);
    if (y < y0 || y > y1) return std::nullopt;
    if (y == y0) return 0.0;
    if (y == y1) return 1.0;
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 80; ++i) {
        double mid = 0.5 * (lo + hi);
        if (sample(mid) < y) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}

bool Curve::valid(std::string* why) const {
    auto bad = [&](const char* m) { if (why) *why = m; return false; };
    switch (kind) {
        case CurveKind::Power:
            if (!finite(param) || param <= 0) return bad("power exponent must be > 0");
            break;
        case CurveKind::Exponential:
            if (!finite(param) || param == 0.0 || std::abs(param) > 50)
                return bad("exponential k must be finite, != 0, |k| <= 50");
            break;
        case CurveKind::Logarithmic:
            if (!finite(param) || param <= 0) return bad("logarithmic k must be > 0");
            break;
        case CurveKind::Step:
            if (!finite(param) || param < 1 || param > 1024)
                return bad("step count must be 1..1024");
            break;
        case CurveKind::Bezier:
            if (!finite(x1) || !finite(y1) || !finite(x2) || !finite(y2))
                return bad("bezier control points must be finite");
            if (x1 < 0 || x1 > 1 || x2 < 0 || x2 > 1)
                return bad("bezier x1/x2 must be in [0,1]");
            break;
        case CurveKind::PointsLinear: case CurveKind::PointsSmooth: {
            if (points.size() < 2) return bad("points curve needs >= 2 points");
            for (std::size_t i = 0; i < points.size(); ++i) {
                if (!finite(points[i].x) || !finite(points[i].y))
                    return bad("points must be finite");
                if (points[i].x < 0 || points[i].x > 1)
                    return bad("point x must be in [0,1]");
                if (i && points[i].x <= points[i - 1].x)
                    return bad("point x must be strictly increasing");
            }
            if (points.front().x != 0.0 || points.back().x != 1.0)
                return bad("points must start at x=0 and end at x=1");
            break;
        }
        case CurveKind::Lut:
            if (lut.size() < 2) return bad("lut needs >= 2 entries");
            for (double v : lut) if (!finite(v)) return bad("lut entries must be finite");
            break;
        case CurveKind::Reverse: case CurveKind::Mirror: case CurveKind::Invert:
            if (!a) return bad("composition missing operand a");
            if (!a->valid(why)) return false;
            break;
        case CurveKind::Chain:
            if (!a || !b) return bad("chain needs both operands");
            if (!(split > 0.0 && split < 1.0)) return bad("chain split must be in (0,1)");
            if (!finite(splitValue)) return bad("chain splitValue must be finite");
            if (!a->valid(why) || !b->valid(why)) return false;
            break;
        case CurveKind::Blend:
            if (!a || !b) return bad("blend needs both operands");
            if (!(param >= 0.0 && param <= 1.0)) return bad("blend weight must be in [0,1]");
            if (!a->valid(why) || !b->valid(why)) return false;
            break;
        case CurveKind::Remap:
            if (!a) return bad("remap missing operand a");
            if (!finite(remapLo) || !finite(remapHi) || remapHi <= remapLo)
                return bad("remap needs lo < hi");
            if (!a->valid(why)) return false;
            break;
        default: break;
    }
    return true;
}

bool Curve::operator==(const Curve& o) const {
    if (kind != o.kind || param != o.param || x1 != o.x1 || y1 != o.y1 ||
        x2 != o.x2 || y2 != o.y2 || split != o.split ||
        splitValue != o.splitValue || remapLo != o.remapLo || remapHi != o.remapHi ||
        lut != o.lut || points.size() != o.points.size())
        return false;
    for (std::size_t i = 0; i < points.size(); ++i)
        if (points[i].x != o.points[i].x || points[i].y != o.points[i].y) return false;
    auto eqSub = [](const std::shared_ptr<const Curve>& p,
                    const std::shared_ptr<const Curve>& q) {
        if (!p || !q) return !p && !q;
        return *p == *q;
    };
    return eqSub(a, o.a) && eqSub(b, o.b);
}

std::vector<double> Curve::sampleTable(int n) const {
    if (n < 1) return {};
    std::vector<double> out;
    out.reserve(static_cast<std::size_t>(n) + 1);
    for (int i = 0; i <= n; ++i) out.push_back(sample(static_cast<double>(i) / n));
    return out;
}

std::string Curve::sparkline(int width) const {
    static const char* kBlocks[] = {" ", "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
    width = std::clamp(width, 8, 120);
    std::string out;
    for (int i = 0; i < width; ++i) {
        double v = sampleClamped(width == 1 ? 0.0 : static_cast<double>(i) / (width - 1));
        out += kBlocks[static_cast<int>(std::round(v * 8.0))];
    }
    return out;
}

const char* curveKindName(CurveKind k) {
    switch (k) {
        case CurveKind::Linear: return "linear";
        case CurveKind::Power: return "power";
        case CurveKind::EaseInQuad: return "ease-in-quad";
        case CurveKind::EaseInCubic: return "ease-in-cubic";
        case CurveKind::EaseInQuart: return "ease-in-quart";
        case CurveKind::EaseOutQuad: return "ease-out-quad";
        case CurveKind::EaseOutCubic: return "ease-out-cubic";
        case CurveKind::EaseOutQuart: return "ease-out-quart";
        case CurveKind::EaseInOutQuad: return "ease-in-out-quad";
        case CurveKind::EaseInOutCubic: return "ease-in-out-cubic";
        case CurveKind::EaseInOutQuart: return "ease-in-out-quart";
        case CurveKind::SineIn: return "sine-in";
        case CurveKind::SineOut: return "sine-out";
        case CurveKind::SineInOut: return "sine-in-out";
        case CurveKind::Exponential: return "exponential";
        case CurveKind::Logarithmic: return "logarithmic";
        case CurveKind::SquareRoot: return "square-root";
        case CurveKind::SnapStart: return "snap-start";
        case CurveKind::SnapEnd: return "snap-end";
        case CurveKind::Step: return "step";
        case CurveKind::Bezier: return "bezier";
        case CurveKind::PointsLinear: return "points-linear";
        case CurveKind::PointsSmooth: return "points-smooth";
        case CurveKind::Lut: return "lut";
        case CurveKind::Reverse: return "reverse";
        case CurveKind::Mirror: return "mirror";
        case CurveKind::Chain: return "chain";
        case CurveKind::Blend: return "blend";
        case CurveKind::Invert: return "invert";
        case CurveKind::Remap: return "remap";
    }
    return "linear";
}
std::optional<CurveKind> curveKindFromName(const std::string& name) {
    for (int i = 0; i <= static_cast<int>(CurveKind::Remap); ++i) {
        auto k = static_cast<CurveKind>(i);
        if (name == curveKindName(k)) return k;
    }
    return std::nullopt;
}

std::string Curve::describe() const {
    std::ostringstream os;
    os << curveKindName(kind);
    switch (kind) {
        case CurveKind::Power: os << " p=" << fmt(param); break;
        case CurveKind::Exponential: case CurveKind::Logarithmic:
            os << " k=" << fmt(param); break;
        case CurveKind::Step: os << " n=" << static_cast<int>(param); break;
        case CurveKind::Bezier:
            os << " (" << fmt(x1) << "," << fmt(y1) << ") (" << fmt(x2) << "," << fmt(y2) << ")";
            break;
        case CurveKind::PointsLinear: case CurveKind::PointsSmooth:
            os << " " << points.size() << " points"; break;
        case CurveKind::Lut: os << " " << lut.size() << " entries"; break;
        case CurveKind::Chain:
            os << " split=" << fmt(split) << " [" << (a ? a->describe() : std::string("?"))
               << " -> " << (b ? b->describe() : std::string("?")) << "]"; break;
        case CurveKind::Blend:
            os << " w=" << fmt(param) << " [" << (a ? a->describe() : std::string("?"))
               << " / " << (b ? b->describe() : std::string("?")) << "]"; break;
        case CurveKind::Reverse: case CurveKind::Mirror: case CurveKind::Invert:
            os << " [" << (a ? a->describe() : std::string("?")) << "]"; break;
        case CurveKind::Remap:
            os << " [" << fmt(remapLo) << ".." << fmt(remapHi) << "] of "
               << (a ? a->describe() : std::string("?")); break;
        default: break;
    }
    os << " mid=" << fmt(sample(0.5)) << (isMonotonic() ? " monotonic" : " non-monotonic");
    return os.str();
}

std::vector<double> bakeLut(const Curve& c, int n) {
    n = std::clamp(n, 2, 65536);
    std::vector<double> out(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) out[static_cast<std::size_t>(i)] =
        c.sample(static_cast<double>(i) / (n - 1));
    return out;
}
std::uint8_t applyCurve8(const Curve& c, std::uint8_t v) {
    double out = c.sampleClamped(v / 255.0) * 255.0;
    return static_cast<std::uint8_t>(std::clamp(std::round(out), 0.0, 255.0));
}
std::uint16_t applyCurve16(const Curve& c, std::uint16_t v) {
    double out = c.sampleClamped(v / 65535.0) * 65535.0;
    return static_cast<std::uint16_t>(std::clamp(std::round(out), 0.0, 65535.0));
}

// ---------------------------------------------------------- serialization
namespace {
std::string serializeBody(const Curve& c) {
    std::ostringstream os;
    os << curveKindName(c.kind);
    switch (c.kind) {
        case CurveKind::Power: case CurveKind::Exponential:
        case CurveKind::Logarithmic: case CurveKind::Step: case CurveKind::Blend:
            os << " param=" << fmt(c.param); break;
        default: break;
    }
    if (c.kind == CurveKind::Bezier)
        os << " x1=" << fmt(c.x1) << " y1=" << fmt(c.y1)
           << " x2=" << fmt(c.x2) << " y2=" << fmt(c.y2);
    if (c.kind == CurveKind::Chain)
        os << " split=" << fmt(c.split) << " splitValue=" << fmt(c.splitValue);
    if (c.kind == CurveKind::Remap)
        os << " lo=" << fmt(c.remapLo) << " hi=" << fmt(c.remapHi);
    if (!c.points.empty()) {
        os << " pts=";
        for (std::size_t i = 0; i < c.points.size(); ++i) {
            if (i) os << ",";
            os << fmt(c.points[i].x) << ":" << fmt(c.points[i].y);
        }
    }
    if (!c.lut.empty()) {
        os << " lut=";
        for (std::size_t i = 0; i < c.lut.size(); ++i) {
            if (i) os << ",";
            os << fmt(c.lut[i]);
        }
    }
    if (c.a) os << " a=(" << serializeBody(*c.a) << ")";
    if (c.b) os << " b=(" << serializeBody(*c.b) << ")";
    return os.str();
}

// Tokenize respecting parentheses: a=(...) is one token.
std::vector<std::string> tokens(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    int depth = 0;
    for (char ch : s) {
        if (ch == '(') ++depth;
        if (ch == ')') --depth;
        if (std::isspace(static_cast<unsigned char>(ch)) && depth == 0) {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        } else cur += ch;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
bool parseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && std::isfinite(out);
}
Status parseBody(const std::string& s, Curve& out) {
    auto toks = tokens(s);
    if (toks.empty()) return Status::fail("empty curve");
    auto kind = curveKindFromName(toks[0]);
    if (!kind) return Status::fail("unknown curve kind '" + toks[0] + "'");
    Curve c;
    c.kind = *kind;
    for (std::size_t i = 1; i < toks.size(); ++i) {
        const std::string& tok = toks[i];
        auto eq = tok.find('=');
        if (eq == std::string::npos) return Status::fail("bad token '" + tok + "'");
        std::string key = tok.substr(0, eq), val = tok.substr(eq + 1);
        double d = 0;
        auto num = [&](double& dst) {
            if (!parseDouble(val, d)) return false;
            dst = d; return true;
        };
        if (key == "param") { if (!num(c.param)) return Status::fail("bad param"); }
        else if (key == "x1") { if (!num(c.x1)) return Status::fail("bad x1"); }
        else if (key == "y1") { if (!num(c.y1)) return Status::fail("bad y1"); }
        else if (key == "x2") { if (!num(c.x2)) return Status::fail("bad x2"); }
        else if (key == "y2") { if (!num(c.y2)) return Status::fail("bad y2"); }
        else if (key == "split") { if (!num(c.split)) return Status::fail("bad split"); }
        else if (key == "splitValue") { if (!num(c.splitValue)) return Status::fail("bad splitValue"); }
        else if (key == "lo") { if (!num(c.remapLo)) return Status::fail("bad lo"); }
        else if (key == "hi") { if (!num(c.remapHi)) return Status::fail("bad hi"); }
        else if (key == "pts") {
            std::stringstream ss(val);
            std::string item;
            while (std::getline(ss, item, ',')) {
                auto colon = item.find(':');
                double px = 0, py = 0;
                if (colon == std::string::npos ||
                    !parseDouble(item.substr(0, colon), px) ||
                    !parseDouble(item.substr(colon + 1), py))
                    return Status::fail("bad pts entry '" + item + "'");
                c.points.push_back({px, py});
            }
        } else if (key == "lut") {
            std::stringstream ss(val);
            std::string item;
            while (std::getline(ss, item, ',')) {
                double v = 0;
                if (!parseDouble(item, v)) return Status::fail("bad lut entry '" + item + "'");
                c.lut.push_back(v);
            }
        } else if (key == "a" || key == "b") {
            if (val.size() < 2 || val.front() != '(' || val.back() != ')')
                return Status::fail("operand " + key + " must be parenthesized");
            Curve sub;
            if (auto st = parseBody(val.substr(1, val.size() - 2), sub); !st) return st;
            (key == "a" ? c.a : c.b) = std::make_shared<const Curve>(std::move(sub));
        } else return Status::fail("unknown key '" + key + "'");
    }
    std::string why;
    if (!c.valid(&why)) return Status::fail("invalid curve: " + why);
    out = std::move(c);
    return Status::success();
}
}  // namespace

std::string serializeCurve(const Curve& c) { return "curve1 " + serializeBody(c); }
Status deserializeCurve(const std::string& text, Curve& out) {
    const std::string prefix = "curve1 ";
    if (text.rfind(prefix, 0) != 0) return Status::fail("missing 'curve1 ' header");
    return parseBody(text.substr(prefix.size()), out);
}

// ------------------------------------------------------------------ library
CurveLibrary::CurveLibrary() {
    auto addBuiltin = [&](std::string name, Curve curve, std::string desc,
                          std::vector<std::string> tags) {
        LibraryEntry e;
        e.name = name; e.curve = std::move(curve); e.description = std::move(desc);
        e.tags = std::move(tags); e.builtin = true;
        entries_[name] = std::move(e);
    };
    addBuiltin("Linear", Curve::linear(), "Constant rate", {"default", "fade"});
    addBuiltin("Ease In", Curve::easeIn(), "Slow start, fast finish", {"ease", "fade"});
    addBuiltin("Ease Out", Curve::easeOut(), "Fast start, gentle landing", {"ease", "fade"});
    addBuiltin("Ease In-Out", Curve::easeInOut(), "Gentle both ends", {"ease", "fade", "theatre"});
    addBuiltin("Sine", Curve::sineInOut(), "Sinusoidal in-out, very gentle ends", {"sine", "theatre"});
    addBuiltin("Theatre S", Curve::bezier(0.65, 0.0, 0.35, 1.0),
               "Long gentle S for theatrical crossfades", {"bezier", "theatre", "fade"});
    addBuiltin("Snap", Curve::snapStart(), "Jump immediately (discrete attributes)", {"snap", "discrete"});
    addBuiltin("Snap End", Curve::snapEnd(), "Hold, jump at the end", {"snap", "discrete"});
    addBuiltin("Exponential", Curve::exponential(4.0), "Very slow start", {"exp", "fade"});
    addBuiltin("Logarithmic", Curve::logarithmic(9.0), "Very fast start", {"log", "fade"});
    addBuiltin("Square Law", Curve::power(2.0), "Dimmer square law", {"dimmer", "power"});
    addBuiltin("Square Root", Curve::simple(CurveKind::SquareRoot), "Inverse square law", {"dimmer", "power"});
    addBuiltin("Steps 4", Curve::step(4), "Four discrete steps", {"step", "discrete"});
    addBuiltin("Steps 8", Curve::step(8), "Eight discrete steps", {"step", "discrete"});
    addBuiltin("Hold Then Fade", Curve::remap(Curve::easeInOut(), 0.35, 1.0),
               "Hold 35% of the fade, then ease in-out", {"hold", "theatre"});
    addBuiltin("Fade Then Hold", Curve::remap(Curve::easeInOut(), 0.0, 0.65),
               "Ease in-out, arrive early and hold", {"hold", "theatre"});
    addBuiltin("Anticipation", Curve::bezier(0.5, -0.4, 0.5, 1.0),
               "Dips below start before rising (overshoot-capable)", {"bezier", "effect"});
    addBuiltin("Overshoot", Curve::bezier(0.5, 0.0, 0.5, 1.4),
               "Passes the target then settles", {"bezier", "effect"});
}

const LibraryEntry* CurveLibrary::find(const std::string& name) const {
    auto it = entries_.find(name);
    return it == entries_.end() ? nullptr : &it->second;
}
std::vector<const LibraryEntry*> CurveLibrary::search(const std::string& query) const {
    std::string q = lower(query);
    std::vector<const LibraryEntry*> out;
    for (const auto& [name, e] : entries_) {
        bool hit = q.empty() || lower(name).find(q) != std::string::npos ||
                   lower(e.description).find(q) != std::string::npos;
        if (!hit)
            for (const auto& tag : e.tags)
                if (lower(tag).find(q) != std::string::npos) { hit = true; break; }
        if (hit) out.push_back(&e);
    }
    return out;
}
std::vector<std::string> CurveLibrary::names() const {
    std::vector<std::string> out;
    for (const auto& [name, e] : entries_) { (void)e; out.push_back(name); }
    return out;
}
Status CurveLibrary::add(LibraryEntry entry, bool force) {
    if (entry.name.empty()) return Status::fail("curve name is empty");
    if (entry.name.find_first_of("\t\n") != std::string::npos)
        return Status::fail("curve name must not contain tab/newline");
    std::string why;
    if (!entry.curve.valid(&why)) return Status::fail("invalid curve: " + why);
    auto it = entries_.find(entry.name);
    if (it != entries_.end() && it->second.builtin && !force)
        return Status::fail("'" + entry.name + "' is a builtin curve (force to overwrite)");
    entries_[entry.name] = std::move(entry);
    return Status::success();
}
Status CurveLibrary::remove(const std::string& name, bool force) {
    auto it = entries_.find(name);
    if (it == entries_.end()) return Status::fail("no curve named '" + name + "'");
    if (it->second.builtin && !force)
        return Status::fail("'" + name + "' is a builtin curve (force to remove)");
    entries_.erase(it);
    return Status::success();
}
Status CurveLibrary::rename(const std::string& from, const std::string& to) {
    auto it = entries_.find(from);
    if (it == entries_.end()) return Status::fail("no curve named '" + from + "'");
    if (it->second.builtin) return Status::fail("builtin curves cannot be renamed");
    if (entries_.count(to)) return Status::fail("'" + to + "' already exists");
    LibraryEntry e = it->second;
    e.name = to;
    entries_.erase(it);
    entries_[to] = std::move(e);
    return Status::success();
}
Status CurveLibrary::duplicate(const std::string& from, const std::string& to) {
    auto it = entries_.find(from);
    if (it == entries_.end()) return Status::fail("no curve named '" + from + "'");
    if (entries_.count(to)) return Status::fail("'" + to + "' already exists");
    LibraryEntry e = it->second;
    e.name = to;
    e.builtin = false;
    entries_[to] = std::move(e);
    return Status::success();
}
std::string CurveLibrary::serialize() const {
    std::ostringstream os;
    os << "lumen-curves1\n";
    for (const auto& [name, e] : entries_) {
        os << "entry\t" << name << "\t" << (e.builtin ? 1 : 0) << "\t" << e.description << "\t";
        for (std::size_t i = 0; i < e.tags.size(); ++i) {
            if (i) os << ",";
            os << e.tags[i];
        }
        os << "\t" << serializeCurve(e.curve) << "\n";
    }
    return os.str();
}
Status CurveLibrary::deserialize(const std::string& text) {
    std::istringstream is(text);
    std::string line;
    if (!std::getline(is, line) || line != "lumen-curves1")
        return Status::fail("missing 'lumen-curves1' header");
    std::map<std::string, LibraryEntry> loaded;
    int lineNo = 1;
    while (std::getline(is, line)) {
        ++lineNo;
        if (line.empty()) continue;
        std::vector<std::string> fields;
        std::stringstream ss(line);
        std::string field;
        while (std::getline(ss, field, '\t')) fields.push_back(field);
        if (fields.size() != 6 || fields[0] != "entry")
            return Status::fail("malformed entry at line " + std::to_string(lineNo));
        LibraryEntry e;
        e.name = fields[1];
        e.builtin = fields[2] == "1";
        e.description = fields[3];
        if (!fields[4].empty()) {
            std::stringstream ts(fields[4]);
            std::string tag;
            while (std::getline(ts, tag, ',')) e.tags.push_back(tag);
        }
        if (auto st = deserializeCurve(fields[5], e.curve); !st)
            return Status::fail("line " + std::to_string(lineNo) + ": " + st.error);
        if (e.name.empty() || loaded.count(e.name))
            return Status::fail("empty/duplicate name at line " + std::to_string(lineNo));
        loaded[e.name] = std::move(e);
    }
    entries_ = std::move(loaded);
    return Status::success();
}

}  // namespace lumen::curves
