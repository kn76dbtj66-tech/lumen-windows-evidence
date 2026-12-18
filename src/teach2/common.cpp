#include "lumen/teach2/common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::teach2 {

double clampd(double x, double lo, double hi) {
    if (!std::isfinite(x)) return lo;
    return std::min(hi, std::max(lo, x));
}
double clamp01(double x) { return clampd(x, 0.0, 1.0); }

double logit(double p) {
    p = clampd(p, 1e-9, 1.0 - 1e-9);
    return std::log(p / (1.0 - p));
}

double binaryEntropyBits(double p) {
    p = clampd(p, 1e-12, 1.0 - 1e-12);
    return -(p * std::log2(p) + (1.0 - p) * std::log2(1.0 - p));
}

std::string jsonEscape(const std::string& s) {
    std::string out = "\"";
    for (char ch : s) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(ch) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", ch);
                    out += buf;
                } else {
                    out += ch;
                }
        }
    }
    return out + "\"";
}

std::string num(double x) {
    if (!std::isfinite(x)) return "0";
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.10g", x);
    return buf;
}

double sceneDistance(const SceneFeatures& a, const SceneFeatures& b) {
    double s = 0.0;
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const double d = a.v[static_cast<std::size_t>(i)] -
                         b.v[static_cast<std::size_t>(i)];
        s += d * d;
    }
    return std::sqrt(s);
}

double cosine(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.size() != b.size() || a.empty()) return 0.0;
    double dot = 0.0, na = 0.0, nb = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        dot += a[i] * b[i];
        na += a[i] * a[i];
        nb += b[i] * b[i];
    }
    if (na <= 0.0 || nb <= 0.0) return 0.0;
    return clampd(dot / std::sqrt(na * nb), -1.0, 1.0);
}

std::array<double, kParamDim> flatten(const AdapterWeights& w) {
    std::array<double, kParamDim> p{};
    std::size_t k = 0;
    p[k++] = w.bias;
    for (double x : w.scene) p[k++] = x;
    for (double x : w.context) p[k++] = x;
    for (double x : w.energyInteraction) p[k++] = x;
    p[k++] = w.temperature;
    return p;
}

std::optional<AdapterWeights> unflatten(
    const std::array<double, kParamDim>& p) {
    for (double x : p)
        if (!std::isfinite(x)) return std::nullopt;
    AdapterWeights w;
    std::size_t k = 0;
    w.bias = p[k++];
    for (auto& x : w.scene) x = p[k++];
    for (auto& x : w.context) x = p[k++];
    for (auto& x : w.energyInteraction) x = p[k++];
    w.temperature = clampd(p[k++], 0.05, 20.0);
    return w;
}

std::string paramsToString(const AdapterWeights& w) {
    std::string out;
    for (double x : flatten(w)) {
        if (!out.empty()) out += ' ';
        out += num(x);
    }
    return out;
}

std::optional<AdapterWeights> paramsFromString(const std::string& s) {
    std::istringstream in(s);
    std::array<double, kParamDim> p{};
    for (auto& x : p)
        if (!(in >> x)) return std::nullopt;
    std::string extra;
    if (in >> extra) return std::nullopt;  // trailing junk = corrupt
    return unflatten(p);
}

std::array<double, teach::kSceneDim> effectiveCoefficients(
    const AdapterWeights& w, const ShowContext& c) {
    std::array<double, teach::kSceneDim> g{};
    const double e = c.energy() - 0.5;
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const auto j = static_cast<std::size_t>(i);
        g[j] = w.scene[j] + w.energyInteraction[j] * e;
    }
    return g;
}

std::string sceneKey(const SceneFeatures& s) {
    std::string out;
    for (int i = 0; i < teach::kSceneDim; ++i) {
        const long q = std::lround(
            clamp01(s.v[static_cast<std::size_t>(i)]) / 0.05);
        if (!out.empty()) out += ',';
        out += std::to_string(q);
    }
    return out;
}

}  // namespace lumen::teach2
