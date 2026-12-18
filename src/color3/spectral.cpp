#include "lumen/color3/spectral.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::color3 {
namespace {
double gaussLobe(double lam, double mu, double sigmaL, double sigmaR) {
    const double s = lam < mu ? sigmaL : sigmaR;
    const double t = (lam - mu) / s;
    return std::exp(-0.5 * t * t);
}
double sane(double v, double fallback = 0.0) { return std::isfinite(v) ? v : fallback; }
} // namespace

Cmf cie1931Cmf(double lam) {
    if (!std::isfinite(lam) || lam < 360.0 || lam > 830.0) return {};
    Cmf c;
    c.x = 1.056 * gaussLobe(lam, 599.8, 37.9, 31.0)
        + 0.362 * gaussLobe(lam, 442.0, 16.0, 26.7)
        - 0.065 * gaussLobe(lam, 501.1, 20.4, 26.2);
    c.y = 0.821 * gaussLobe(lam, 568.8, 46.9, 40.5)
        + 0.286 * gaussLobe(lam, 530.9, 16.3, 31.1);
    c.z = 1.217 * gaussLobe(lam, 437.0, 11.8, 36.0)
        + 0.681 * gaussLobe(lam, 459.0, 26.0, 13.8);
    c.x = std::max(0.0, c.x); c.y = std::max(0.0, c.y); c.z = std::max(0.0, c.z);
    return c;
}

std::optional<Xy> spectrumLocusXy(double lam) {
    if (!std::isfinite(lam) || lam < kSpdMinNm || lam > kSpdMaxNm) return std::nullopt;
    // The analytic CMF fit is only trustworthy ~400-640 nm (it folds back in
    // the far red and drifts in deep violet); outside that the real locus
    // barely moves, so clamp to the violet / deep-red corners. Dominant
    // wavelengths therefore saturate at ~640 nm for deep reds.
    const Cmf c = cie1931Cmf(color::clampd(lam, 400.0, 640.0));
    const double s = c.x + c.y + c.z;
    if (s <= 0) return std::nullopt;
    return Xy{c.x / s, c.y / s};
}

bool Spd::isFinite() const {
    for (double x : v) if (!std::isfinite(x)) return false;
    return true;
}
bool Spd::isBlack(double eps) const { return peak() <= eps; }
double Spd::totalPower() const {
    double s = 0; for (double x : v) s += std::max(0.0, sane(x));
    return s * kSpdStepNm;
}
double Spd::peak() const {
    double p = 0; for (double x : v) p = std::max(p, sane(x));
    return p;
}
double Spd::peakWavelengthNm() const {
    if (isBlack()) return 0;
    std::size_t best = 0;
    for (std::size_t i = 1; i < v.size(); ++i) if (v[i] > v[best]) best = i;
    return spdWavelength(best);
}
double Spd::centroidNm() const {
    double num = 0, den = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const double w = std::max(0.0, sane(v[i]));
        num += w * spdWavelength(i); den += w;
    }
    return den > 0 ? num / den : 0.0;
}
double Spd::fwhmNm() const {
    const double p = peak();
    if (p <= 0) return 0;
    const double half = p * 0.5;
    std::size_t best = 0;
    for (std::size_t i = 1; i < v.size(); ++i) if (v[i] > v[best]) best = i;
    auto cross = [&](std::size_t from, int dir) {
        std::size_t i = from;
        while (true) {
            const long nxt = static_cast<long>(i) + dir;
            if (nxt < 0 || nxt >= static_cast<long>(v.size())) return spdWavelength(i);
            if (v[static_cast<std::size_t>(nxt)] < half) {
                const double a = v[i], b = v[static_cast<std::size_t>(nxt)];
                const double t = (a - half) / std::max(1e-15, a - b);
                return spdWavelength(i) + dir * t * kSpdStepNm;
            }
            i = static_cast<std::size_t>(nxt);
        }
    };
    return std::max(0.0, cross(best, +1) - cross(best, -1));
}
double Spd::valueAt(double lam) const {
    if (!std::isfinite(lam) || lam < kSpdMinNm || lam > kSpdMaxNm) return 0;
    const double pos = (lam - kSpdMinNm) / kSpdStepNm;
    const auto i = static_cast<std::size_t>(std::floor(pos));
    if (i >= kSpdSamples - 1) return sane(v.back());
    const double t = pos - static_cast<double>(i);
    return sane(v[i]) * (1 - t) + sane(v[i + 1]) * t;
}
Spd Spd::operator+(const Spd& o) const {
    Spd r; for (std::size_t i = 0; i < v.size(); ++i) r.v[i] = sane(v[i]) + sane(o.v[i]);
    return r;
}
Spd Spd::operator*(double s) const {
    Spd r; const double k = sane(s);
    for (std::size_t i = 0; i < v.size(); ++i) r.v[i] = sane(v[i]) * k;
    return r;
}
Spd Spd::normalizedToPeak() const {
    const double p = peak();
    return p > 0 ? (*this) * (1.0 / p) : *this;
}
Spd Spd::normalizedToPower() const {
    const double p = totalPower();
    return p > 0 ? (*this) * (1.0 / p) : *this;
}
Xyz Spd::toXyz(double luminanceY) const {
    double X = 0, Y = 0, Z = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const double s = std::max(0.0, sane(v[i]));
        if (s == 0) continue;
        const Cmf c = cie1931Cmf(spdWavelength(i));
        X += s * c.x; Y += s * c.y; Z += s * c.z;
    }
    if (Y <= 0) return {};
    const double k = sane(luminanceY, 1.0) / Y;
    return {X * k, Y * k, Z * k};
}
std::optional<Xy> Spd::toXy() const { return color::xyzToXy(toXyz(1.0)); }
Srgb Spd::toSrgbPreview() const { return color::xyzToSrgb(toXyz(0.85)); }
double Spd::luminousEfficacyLmPerW() const {
    double num = 0, den = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const double s = std::max(0.0, sane(v[i]));
        num += s * cie1931Cmf(spdWavelength(i)).y;
        den += s;
    }
    return den > 0 ? 683.0 * num / den : 0.0;
}
double Spd::powerFraction(double lo, double hi) const {
    if (lo > hi) std::swap(lo, hi);
    double in = 0, tot = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const double s = std::max(0.0, sane(v[i]));
        tot += s;
        const double lam = spdWavelength(i);
        if (lam >= lo && lam <= hi) in += s;
    }
    return tot > 0 ? in / tot : 0.0;
}

Spd spdBlackbody(double kelvin) {
    const double T = color::clampd(sane(kelvin, 3200.0), 500.0, 40000.0);
    Spd s;
    // Planck's law in relative units: B ~ lam^-5 / (exp(hc/(lam k T)) - 1),
    // lam in nm, hc/k = 1.438776877e7 nm*K.
    for (std::size_t i = 0; i < s.v.size(); ++i) {
        const double lam = spdWavelength(i);
        const double e = std::exp(1.438776877e7 / (lam * T)) - 1.0;
        s.v[i] = std::pow(lam, -5.0) / std::max(e, 1e-30);
    }
    return s.normalizedToPeak();
}
Spd spdEqualEnergy() { Spd s; s.v.fill(1.0); return s; }
Spd spdGaussian(double centerNm, double fwhmNm, double amplitude) {
    Spd s;
    const double sigma = std::max(0.5, sane(fwhmNm, 25.0)) / 2.354820045;
    const double c = sane(centerNm, 550.0), a = sane(amplitude, 1.0);
    for (std::size_t i = 0; i < s.v.size(); ++i) {
        const double t = (spdWavelength(i) - c) / sigma;
        s.v[i] = a * std::exp(-0.5 * t * t);
    }
    return s;
}
Spd spdPhosphorLed(double kelvin) {
    // Parametric model: 450 nm pump whose share falls as kelvin drops, a
    // yellow-green phosphor hump, and a red shoulder that grows when warm.
    const double k = color::clampd(sane(kelvin, 4000.0), 1800.0, 10000.0);
    const double warm = color::clamp01((6500.0 - k) / 4700.0); // 1 at 1800K
    Spd s = spdGaussian(450, 18, 0.55 + 0.75 * (1 - warm))
          + spdGaussian(555 + 25 * warm, 95 + 35 * warm, 1.0)
          + spdGaussian(625, 70, 0.25 + 0.65 * warm);
    // Scale pump so the chromaticity lands near the requested kelvin: a few
    // secant steps on pump amplitude against planckian xy distance.
    // Planckian xy table from our own blackbody SPD, computed once.
    static const std::vector<std::pair<double, Xy>> kPlanckian = [] {
        std::vector<std::pair<double, Xy>> table;
        for (double kk = 1800; kk <= 10000; kk += 100)
            table.emplace_back(kk, spdBlackbody(kk).toXy().value_or(Xy{}));
        return table;
    }();
    for (int iter = 0; iter < 24; ++iter) {
        const auto xy = s.toXy();
        if (!xy) break;
        const double target = color::clampd(k, 1000.0, 25000.0);
        double bestK = target, bestD = 1e9;
        for (const auto& [kk, p] : kPlanckian) {
            const double d = std::hypot(p.x - xy->x, p.y - xy->y);
            if (d < bestD) { bestD = d; bestK = kk; }
        }
        if (std::abs(bestK - target) < 60) break;
        const double pumpScale = bestK < target ? 1.12 : 0.90; // more blue = cooler
        for (std::size_t i = 0; i < s.v.size(); ++i)
            if (spdWavelength(i) < 490) s.v[i] *= pumpScale;
    }
    return s.normalizedToPeak();
}
Spd spdRgbLed(double r, double g, double b, double rNm, double gNm, double bNm) {
    return spdGaussian(rNm, 22, color::clamp01(sane(r)))
         + spdGaussian(gNm, 32, color::clamp01(sane(g)))
         + spdGaussian(bNm, 20, color::clamp01(sane(b)));
}
Spd spdFromEmitters(const std::vector<GaussianEmitter>& emitters) {
    Spd s;
    for (const auto& e : emitters)
        s = s + spdGaussian(e.centerNm, e.fwhmNm, color::clamp01(sane(e.drive)));
    return s;
}
Spd spdFromSamples(std::vector<std::pair<double, double>> samples) {
    std::vector<std::pair<double, double>> clean;
    for (auto& p : samples)
        if (std::isfinite(p.first) && std::isfinite(p.second))
            clean.emplace_back(p.first, std::max(0.0, p.second));
    std::sort(clean.begin(), clean.end());
    Spd s;
    if (clean.empty()) return s;
    for (std::size_t i = 0; i < s.v.size(); ++i) {
        const double lam = spdWavelength(i);
        if (lam < clean.front().first || lam > clean.back().first) { s.v[i] = 0; continue; }
        auto it = std::upper_bound(clean.begin(), clean.end(), lam,
            [](double value, const std::pair<double, double>& p) { return value < p.first; });
        if (it == clean.begin()) { s.v[i] = it->second; continue; }
        if (it == clean.end()) { s.v[i] = clean.back().second; continue; }
        const auto& hi = *it; const auto& lo = *(it - 1);
        const double t = hi.first > lo.first ? (lam - lo.first) / (hi.first - lo.first) : 0;
        s.v[i] = lo.second * (1 - t) + hi.second * t;
    }
    return s;
}
std::optional<Spd> spdFromText(const std::string& text) {
    std::vector<std::pair<double, double>> samples;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        for (char& ch : line) if (ch == ',' || ch == ';' || ch == '\t') ch = ' ';
        std::istringstream ls(line);
        double nm = 0, val = 0;
        if (ls >> nm >> val) samples.emplace_back(nm, val);
    }
    if (samples.size() < 2) return std::nullopt;
    return spdFromSamples(samples);
}
std::string spdToText(const Spd& spd) {
    std::ostringstream out;
    out << "# LUMEN SPD 380-780nm step 5nm\n";
    for (std::size_t i = 0; i < spd.v.size(); ++i)
        out << static_cast<int>(spdWavelength(i)) << ',' << spd.v[i] << '\n';
    return out.str();
}

DominantWavelength dominantWavelength(Xy xy, Xy white) {
    DominantWavelength out;
    if (!xy.isFinite() || !white.isFinite()) return out;
    const double dx = xy.x - white.x, dy = xy.y - white.y;
    const double dist = std::hypot(dx, dy);
    if (dist < 1e-9) { out.valid = true; out.excitationPurity = 0; return out; }
    // Walk the spectrum locus (380..780) plus the purple line closing it,
    // find where the ray white->xy (or its reverse) crosses the boundary.
    std::vector<Xy> locus;
    std::vector<double> lams;
    for (double lam = kSpdMinNm; lam <= kSpdMaxNm; lam += 2.0) {
        if (auto p = spectrumLocusXy(lam)) { locus.push_back(*p); lams.push_back(lam); }
    }
    if (locus.size() < 2) return out;
    auto rayHit = [&](double sign, double& tOut, double& lamOut, bool& onPurple) {
        const double rx = sign * dx, ry = sign * dy;
        bool found = false; double bestT = 1e18;
        const std::size_t n = locus.size();
        for (std::size_t i = 0; i < n; ++i) { // segment i -> i+1, last wraps (purple line)
            const Xy a = locus[i];
            const Xy b = locus[(i + 1) % n];
            const double ex = b.x - a.x, ey = b.y - a.y;
            const double denom = rx * ey - ry * ex;
            if (std::abs(denom) < 1e-15) continue;
            const double ax = a.x - white.x, ay = a.y - white.y;
            const double t = (ax * ey - ay * ex) / denom;
            const double u = (ax * ry - ay * rx) / denom;
            if (t > 0 && u >= -1e-9 && u <= 1 + 1e-9 && t < bestT) {
                bestT = t; found = true;
                onPurple = (i == n - 1);
                const double lamB = lams[(i + 1) % n];
                lamOut = onPurple ? 0.0 : lams[i] * (1 - u) + lamB * u;
            }
        }
        tOut = bestT;
        return found;
    };
    double tF = 0, lamF = 0; bool purpleF = false;
    if (!rayHit(+1, tF, lamF, purpleF)) return out;
    out.valid = true;
    out.excitationPurity = color::clamp01(1.0 / tF); // xy is at t=1
    if (!purpleF) {
        out.wavelengthNm = lamF;
        out.isComplementary = false;
    } else {
        double tB = 0, lamB = 0; bool purpleB = false;
        if (rayHit(-1, tB, lamB, purpleB) && !purpleB) {
            out.wavelengthNm = lamB;
            out.isComplementary = true;
        }
    }
    return out;
}

double spdCosineSimilarity(const Spd& a, const Spd& b) {
    double dot = 0, na = 0, nb = 0;
    for (std::size_t i = 0; i < kSpdSamples; ++i) {
        const double x = std::max(0.0, sane(a.v[i])), y = std::max(0.0, sane(b.v[i]));
        dot += x * y; na += x * x; nb += y * y;
    }
    if (na <= 0 || nb <= 0) return 0;
    return color::clamp01(dot / std::sqrt(na * nb));
}
double spdRmsDifference(const Spd& a, const Spd& b) {
    const Spd na = a.normalizedToPeak(), nb = b.normalizedToPeak();
    double s = 0;
    for (std::size_t i = 0; i < kSpdSamples; ++i) {
        const double d = na.v[i] - nb.v[i];
        s += d * d;
    }
    return std::sqrt(s / static_cast<double>(kSpdSamples));
}
MetamerReport metamerReport(const Spd& a, const Spd& b) {
    MetamerReport r;
    r.colorDeltaE = color::deltaE2000(color::xyzToLab(a.toXyz(0.8)),
                                      color::xyzToLab(b.toXyz(0.8)));
    r.spectralRms = spdRmsDifference(a, b);
    r.cosineSimilarity = spdCosineSimilarity(a, b);
    r.areMetamers = r.colorDeltaE < 2.0 && r.spectralRms > 0.08;
    return r;
}

} // namespace lumen::color3
