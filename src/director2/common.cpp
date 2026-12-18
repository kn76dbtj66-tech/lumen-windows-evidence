#include "lumen/director2/common.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director2 {

double clampd(double v, double lo, double hi) {
    if (!std::isfinite(v)) return lo;
    return std::clamp(v, lo, hi);
}
double clamp01(double v) { return clampd(v, 0.0, 1.0); }
bool finite01(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }
double lerp(double a, double b, double t) {
    t = clamp01(t);
    if (!std::isfinite(a)) a = 0;
    if (!std::isfinite(b)) b = a;
    return a + (b - a) * t;
}
static double wrapHue(double h) {
    if (!std::isfinite(h)) return 0;
    h = std::fmod(h, 1.0);
    return h < 0 ? h + 1.0 : h;
}
double hueDistance(double a, double b) {
    double d = std::abs(wrapHue(a) - wrapHue(b));
    return std::min(d, 1.0 - d);
}
double hueLerp(double a, double b, double t) {
    a = wrapHue(a); b = wrapHue(b); t = clamp01(t);
    double d = b - a;
    if (d > 0.5) d -= 1.0;
    if (d < -0.5) d += 1.0;
    return wrapHue(a + d * t);
}
std::string join(const std::vector<std::string>& parts, const std::string& sep) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out += sep;
        out += parts[i];
    }
    return out;
}
bool containsCode(const std::vector<std::string>& codes, const std::string& code) {
    return std::find(codes.begin(), codes.end(), code) != codes.end();
}
Rgb hsvToRgb(double h, double s, double v) {
    if (!std::isfinite(h) || !std::isfinite(s) || !std::isfinite(v)) return {};
    h = wrapHue(h) * 6.0; s = clamp01(s); v = clamp01(v);
    const double c = v * s, x = c * (1.0 - std::abs(std::fmod(h, 2.0) - 1.0));
    const double m = v - c;
    Rgb o;
    if (h < 1) o = {c, x, 0}; else if (h < 2) o = {x, c, 0};
    else if (h < 3) o = {0, c, x}; else if (h < 4) o = {0, x, c};
    else if (h < 5) o = {x, 0, c}; else o = {c, 0, x};
    return {o.r + m, o.g + m, o.b + m};
}
double redRatio(const Rgb& c) {
    const double sum = c.r + c.g + c.b;
    if (!std::isfinite(sum) || sum <= 1e-9) return 0;
    return clamp01(c.r / sum);
}

} // namespace lumen::director2
