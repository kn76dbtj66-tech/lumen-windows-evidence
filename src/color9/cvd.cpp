// LUMEN color9 — CVD depth: daltonize / audit / repair / Ishihara.
#include "lumen/color9/cvd.hpp"

#include "lumen/color2/palette_gen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::color9 {
namespace {

double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
double clamp(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }
constexpr double kPi = 3.141592653589793;

struct Lcg {
    std::uint64_t s;
    double next() { // [0,1)
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(s >> 11) / 9007199254740992.0;
    }
};

} // namespace

Srgb daltonize(const Srgb& c, CvdType type, double severity) {
    const double sev = clamp(sane(severity, 1.0), 0.0, 1.0);
    if (sev == 0.0) return c.clamped();
    if (type == CvdType::Achromatopsia)
        return color2::simulateCvd(c, type, sev); // no surviving hue axis
    // Rotate the confused opponent axis into the surviving one in OKLab:
    // red-green deficiency maps a* (green-red) onto b* (blue-yellow), so
    // reds move blue-ward and greens yellow-ward; tritan does the reverse.
    // (Classic error-redistribution daltonization assumes a Brettel-style
    // simulation; against color2's matrix simulation it collapses pairs,
    // which the tests caught — axis rotation provably separates them.)
    auto lab = color2::srgbToOkLab(c.clamped());
    const double a = lab.a, b = lab.b;
    double na = a, nb = b;
    if (type == CvdType::Tritanopia) {
        nb = 0.35 * b;
        na = a - 0.9 * b;
    } else {
        na = 0.35 * a;
        nb = b - 0.9 * a;
    }
    lab.a = a + sev * (na - a);
    lab.b = b + sev * (nb - b);
    return color2::okLabToSrgb(lab);
}

std::vector<Srgb> daltonizePalette(const std::vector<Srgb>& palette, CvdType type,
                                   double severity) {
    std::vector<Srgb> out;
    out.reserve(palette.size());
    for (const auto& c : palette) out.push_back(daltonize(c, type, severity));
    return out;
}

double daltonizeShift(const Srgb& c, CvdType type, double severity) {
    return color::deltaE2000Srgb(c, daltonize(c, type, severity));
}

CvdAudit auditPaletteCvd(const std::vector<Srgb>& palette, CvdType type,
                         double severity, double minDeltaE) {
    CvdAudit a;
    a.type = type;
    a.severity = clamp(sane(severity, 1.0), 0.0, 1.0);
    a.minDeltaE = std::max(0.0, sane(minDeltaE, 8.0));
    std::vector<Srgb> sim;
    sim.reserve(palette.size());
    for (const auto& c : palette) sim.push_back(color2::simulateCvd(c, type, a.severity));
    double retentionSum = 0.0;
    std::size_t passes = 0;
    a.worstDeltaSimulated = palette.size() < 2 ? 0.0 : 1e9;
    for (std::size_t i = 0; i < palette.size(); ++i)
        for (std::size_t j = i + 1; j < palette.size(); ++j) {
            CvdPair p;
            p.i = i; p.j = j;
            p.deltaOriginal = color::deltaE2000Srgb(palette[i], palette[j]);
            p.deltaSimulated = color::deltaE2000Srgb(sim[i], sim[j]);
            p.retention = p.deltaOriginal > 1e-9
                              ? clamp(p.deltaSimulated / p.deltaOriginal, 0.0, 1.0)
                              : 1.0;
            retentionSum += p.retention;
            if (p.deltaSimulated >= a.minDeltaE) ++passes;
            a.worstDeltaSimulated = std::min(a.worstDeltaSimulated, p.deltaSimulated);
            a.pairs.push_back(p);
        }
    if (!a.pairs.empty()) {
        a.meanRetention = retentionSum / static_cast<double>(a.pairs.size());
        a.passFraction = static_cast<double>(passes) /
                         static_cast<double>(a.pairs.size());
    } else {
        a.worstDeltaSimulated = 0.0;
    }
    std::sort(a.pairs.begin(), a.pairs.end(),
              [](const CvdPair& x, const CvdPair& y) {
                  return x.retention < y.retention;
              });
    char buf[320];
    std::snprintf(buf, sizeof(buf),
                  "%s (severity %.2f): %zu pairs, worst simulated dE %.1f, "
                  "mean retention %.2f, %.0f%% of pairs keep dE >= %.1f.",
                  color2::cvdTypeName(type), a.severity, a.pairs.size(),
                  a.worstDeltaSimulated, a.meanRetention, a.passFraction * 100.0,
                  a.minDeltaE);
    a.explain = buf;
    return a;
}

std::vector<CvdAudit> auditPaletteAllCvd(const std::vector<Srgb>& palette,
                                         double severity, double minDeltaE) {
    return {auditPaletteCvd(palette, CvdType::Protanopia, severity, minDeltaE),
            auditPaletteCvd(palette, CvdType::Deuteranopia, severity, minDeltaE),
            auditPaletteCvd(palette, CvdType::Tritanopia, severity, minDeltaE),
            auditPaletteCvd(palette, CvdType::Achromatopsia, severity, minDeltaE)};
}

std::vector<double> severitySweep(const std::vector<Srgb>& palette, CvdType type,
                                  std::size_t steps) {
    std::vector<double> out;
    if (steps < 2) steps = 2;
    for (std::size_t k = 0; k < steps; ++k) {
        const double sev = static_cast<double>(k) / static_cast<double>(steps - 1);
        out.push_back(auditPaletteCvd(palette, type, sev).worstDeltaSimulated);
    }
    return out;
}

CvdRepair repairPaletteForCvd(const std::vector<Srgb>& palette, CvdType type,
                              double severity, double minDeltaE,
                              int maxIterations) {
    CvdRepair r;
    r.colors = palette;
    r.before = auditPaletteCvd(palette, type, severity, minDeltaE);
    std::vector<bool> touched(palette.size(), false);
    for (int iter = 0; iter < std::max(0, maxIterations); ++iter) {
        const CvdAudit a = auditPaletteCvd(r.colors, type, severity, minDeltaE);
        const CvdPair* worst = nullptr;
        for (const auto& p : a.pairs)
            if (p.deltaSimulated < minDeltaE &&
                (!worst || p.deltaSimulated < worst->deltaSimulated))
                worst = &p;
        if (!worst) break;
        // Move the later colour's OKLab lightness away from the earlier one.
        const std::size_t idx = worst->j;
        auto labA = color2::srgbToOkLab(r.colors[worst->i]);
        auto labB = color2::srgbToOkLab(r.colors[idx]);
        const double dir = labB.l >= labA.l ? 1.0 : -1.0;
        double newL = labB.l + dir * 0.04;
        if (newL > 0.97 || newL < 0.03) newL = labB.l - dir * 0.04; // bounce
        labB.l = clamp(newL, 0.02, 0.98);
        r.colors[idx] = color2::okLabToSrgb(labB);
        touched[idx] = true;
    }
    r.after = auditPaletteCvd(r.colors, type, severity, minDeltaE);
    for (bool t : touched) if (t) ++r.adjustedCount;
    return r;
}

Xy copunctalPoint(CvdType type) {
    switch (type) {
        case CvdType::Protanopia: return {0.747, 0.253};
        case CvdType::Deuteranopia: return {1.400, -0.400};
        case CvdType::Tritanopia: return {0.174, 0.000};
        case CvdType::Achromatopsia: return color::whiteXy(color::WhitePoint::D65);
    }
    return color::whiteXy(color::WhitePoint::D65);
}

double confusionLineAngleDeg(Xy xy, CvdType type) {
    const Xy c = copunctalPoint(type);
    double deg = std::atan2(xy.y - c.y, xy.x - c.x) * 180.0 / kPi;
    if (deg < 0.0) deg += 180.0; // line direction is unsigned
    if (deg >= 180.0) deg -= 180.0;
    return deg;
}

bool onSameConfusionLine(Xy a, Xy b, CvdType type, double toleranceDeg) {
    if (type == CvdType::Achromatopsia) return true; // all hues collapse
    double d = std::abs(confusionLineAngleDeg(a, type) -
                        confusionLineAngleDeg(b, type));
    d = std::min(d, 180.0 - d);
    return d <= std::max(0.0, sane(toleranceDeg, 2.0));
}

std::vector<std::string> digitMaskRows(int digit) {
    static const char* kDigits[10][5] = {
        {"###", "#.#", "#.#", "#.#", "###"}, {"..#", "..#", "..#", "..#", "..#"},
        {"###", "..#", "###", "#..", "###"}, {"###", "..#", ".##", "..#", "###"},
        {"#.#", "#.#", "###", "..#", "..#"}, {"###", "#..", "###", "..#", "###"},
        {"###", "#..", "###", "#.#", "###"}, {"###", "..#", ".#.", ".#.", ".#."},
        {"###", "#.#", "###", "#.#", "###"}, {"###", "#.#", "###", "..#", "###"}};
    const int d = ((digit % 10) + 10) % 10;
    return {kDigits[d][0], kDigits[d][1], kDigits[d][2], kDigits[d][3],
            kDigits[d][4]};
}

IshiharaPlate makeIshiharaPlate(int digit, const Srgb& foreground,
                                const Srgb& background, std::uint64_t seed,
                                std::size_t dotCount) {
    IshiharaPlate plate;
    plate.digit = ((digit % 10) + 10) % 10;
    plate.foregroundBase = foreground.clamped();
    plate.backgroundBase = background.clamped();
    const auto mask = digitMaskRows(plate.digit);
    Lcg rng{seed == 0 ? 1 : seed};
    const auto fgLab = color2::srgbToOkLab(plate.foregroundBase);
    const auto bgLab = color2::srgbToOkLab(plate.backgroundBase);
    std::size_t placed = 0;
    for (std::size_t guard = 0; placed < dotCount && guard < dotCount * 40; ++guard) {
        const double x = rng.next() * 2.0 - 1.0;
        const double y = rng.next() * 2.0 - 1.0;
        if (x * x + y * y > 0.92) continue;
        // Digit occupies the central box x in [-0.45,0.45], y in [-0.7,0.7].
        bool fg = false;
        if (x >= -0.45 && x < 0.45 && y >= -0.7 && y < 0.7) {
            const int col = static_cast<int>((x + 0.45) / 0.9 * 3.0);
            const int row = static_cast<int>((0.7 - y) / 1.4 * 5.0);
            fg = mask[static_cast<std::size_t>(clamp(row, 0, 4))]
                     [static_cast<std::size_t>(clamp(col, 0, 2))] == '#';
        }
        PlateDot dot;
        dot.x = x; dot.y = y;
        dot.radius = 0.018 + rng.next() * 0.030;
        dot.foreground = fg;
        // Lightness jitter (shared distribution) defeats luminance reading.
        auto lab = fg ? fgLab : bgLab;
        lab.l = clamp(lab.l + (rng.next() - 0.5) * 0.22, 0.05, 0.95);
        dot.color = color2::okLabToSrgb(lab);
        plate.dots.push_back(dot);
        ++placed;
    }
    return plate;
}

double plateVanishingScore(const IshiharaPlate& plate, CvdType type,
                           double severity) {
    // Separation retained between the two base colours under simulation,
    // inverted: 1 = bases coincide for that viewer (digit vanishes),
    // 0 = full original separation retained. (Per-dot lightness jitter is
    // shared by both families, so base separation is the right signal.)
    const double original =
        color::deltaE2000Srgb(plate.foregroundBase, plate.backgroundBase);
    if (original <= 1e-9) return 1.0;
    const double simulated = color::deltaE2000Srgb(
        color2::simulateCvd(plate.foregroundBase, type, severity),
        color2::simulateCvd(plate.backgroundBase, type, severity));
    return clamp(1.0 - simulated / original, 0.0, 1.0);
}

std::string explainCvd(CvdType type, double severity) {
    char buf[320];
    const Xy c = copunctalPoint(type);
    std::snprintf(buf, sizeof(buf),
                  "%s at severity %.2f: confusion lines converge at xy "
                  "(%.3f, %.3f); daltonization rotates the confused hue axis onto the surviving one; "
                  "preview aid, not diagnosis.",
                  color2::cvdTypeName(type), clamp(sane(severity, 1.0), 0.0, 1.0),
                  c.x, c.y);
    return buf;
}

} // namespace lumen::color9
