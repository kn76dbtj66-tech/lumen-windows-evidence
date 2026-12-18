// LUMEN color13 — stage makeup & skin colour under coloured light.
// Planning approximations; virtual colours only.
#include "lumen/color13/makeup.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color13 {
namespace {
double labChroma(const Srgb& c) {
    const Lab lab = color::srgbToLab(c);
    return std::hypot(lab.a, lab.b);
}
} // namespace

const char* undertoneName(Undertone u) {
    switch (u) {
        case Undertone::Cool: return "cool";
        case Undertone::Neutral: return "neutral";
        case Undertone::Warm: return "warm";
        case Undertone::Olive: return "olive";
    }
    return "unknown";
}

std::vector<SkinTone> skinTones() {
    return {
        {"very-fair", {0.96, 0.80, 0.68}, Undertone::Cool},
        {"light", {0.93, 0.72, 0.56}, Undertone::Warm},
        {"medium-olive", {0.76, 0.58, 0.40}, Undertone::Olive},
        {"tan", {0.68, 0.45, 0.31}, Undertone::Warm},
        {"deep", {0.48, 0.31, 0.21}, Undertone::Neutral},
        {"rich-deep", {0.32, 0.20, 0.14}, Undertone::Cool},
    };
}

std::optional<SkinTone> skinToneByName(const std::string& name) {
    for (const auto& t : skinTones())
        if (t.name == name) return t;
    return std::nullopt;
}

SkinMatch nearestSkinTone(const Srgb& color) {
    SkinMatch best;
    best.deltaE = std::numeric_limits<double>::infinity();
    for (const auto& t : skinTones()) {
        const double de = color::deltaE2000Srgb(color, t.color);
        if (de < best.deltaE) best = {t, de};
    }
    return best;
}

std::vector<FoundationShade> foundationShades() {
    return {
        {"porcelain-cool", {0.95, 0.79, 0.67}, Undertone::Cool},
        {"ivory-warm", {0.94, 0.74, 0.58}, Undertone::Warm},
        {"sand-neutral", {0.88, 0.66, 0.50}, Undertone::Neutral},
        {"honey-olive", {0.77, 0.59, 0.41}, Undertone::Olive},
        {"amber-warm", {0.69, 0.46, 0.32}, Undertone::Warm},
        {"bronze-neutral", {0.56, 0.38, 0.26}, Undertone::Neutral},
        {"espresso-neutral", {0.47, 0.30, 0.20}, Undertone::Neutral},
        {"ebony-cool", {0.31, 0.19, 0.13}, Undertone::Cool},
    };
}

std::vector<FoundationShade> rankFoundations(const Srgb& skin) {
    auto shades = foundationShades();
    std::sort(shades.begin(), shades.end(), [&](const FoundationShade& a,
                                                 const FoundationShade& b) {
        return color::deltaE2000Srgb(skin, a.color) <
               color::deltaE2000Srgb(skin, b.color);
    });
    return shades;
}

FoundationMatch bestFoundation(const Srgb& skin) {
    const auto ranked = rankFoundations(skin);
    FoundationMatch m;
    m.shade = ranked.front();
    m.deltaE = color::deltaE2000Srgb(skin, ranked.front().color);
    m.marginOverRunnerUp =
        color::deltaE2000Srgb(skin, ranked[1].color) - m.deltaE;
    return m;
}

bool isFoundationMatch(double deltaE) { return deltaE <= 2.0; }

Srgb skinUnderLight(const Srgb& skin, const LinearRgb& light) {
    return Srgb::fromLinear(skin.toLinear() * light);
}

double skinCastDeltaE(const Srgb& skin, const LinearRgb& light) {
    return color::deltaE2000Srgb(skin, skinUnderLight(skin, light));
}

LinearRgb rescueLightForSkin(const Srgb& skin, const LinearRgb& light,
                             double maxGain) {
    const LinearRgb s = skin.toLinear();
    auto gain = [&](double skinCh, double lightCh) {
        if (skinCh <= 1e-6) return 1.0;
        if (lightCh <= 1e-9) return maxGain;
        return color::clampd(1.0 / lightCh, 0.0, maxGain);
    };
    return {gain(s.r, light.r), gain(s.g, light.g), gain(s.b, light.b)};
}

const char* skinConcernName(SkinConcern c) {
    switch (c) {
        case SkinConcern::Redness: return "redness";
        case SkinConcern::Sallowness: return "sallowness";
        case SkinConcern::DarkCircles: return "dark-circles";
        case SkinConcern::Bruise: return "bruise";
        case SkinConcern::Dullness: return "dullness";
    }
    return "unknown";
}

Corrector correctorFor(SkinConcern concern) {
    switch (concern) {
        case SkinConcern::Redness:
            return {concern, {0.45, 0.75, 0.45},
                    "green is opposite red on the wheel and neutralises it"};
        case SkinConcern::Sallowness:
            return {concern, {0.65, 0.55, 0.90},
                    "lavender cancels yellow/sallow tones"};
        case SkinConcern::DarkCircles:
            return {concern, {0.98, 0.65, 0.45},
                    "peach/orange cancels blue-purple under-eye shadow"};
        case SkinConcern::Bruise:
            return {concern, {0.95, 0.85, 0.35},
                    "yellow cancels purple bruising"};
        case SkinConcern::Dullness:
            return {concern, {0.95, 0.60, 0.70},
                    "pink restores a healthy flush to grey/dull skin"};
    }
    return {concern, {1, 1, 1}, ""};
}

Srgb applyCorrector(const Srgb& skin, const Corrector& corrector, double alpha) {
    const double a = color::clamp01(alpha);
    return Srgb::fromLinear(skin.toLinear() * (1.0 - a) +
                            corrector.color.toLinear() * a);
}

double neutralisationChromaDrop(const Srgb& skin, const Corrector& corrector,
                                double alpha) {
    return labChroma(skin) - labChroma(applyCorrector(skin, corrector, alpha));
}

double featureDeltaE(const Srgb& skin, const Srgb& feature) {
    return color::deltaE2000Srgb(skin, feature);
}

double featureLuminanceRatio(const Srgb& skin, const Srgb& feature) {
    return color::contrastRatio(skin, feature);
}

Srgb featureAtDistance(const Srgb& feature, const Srgb& surround,
                       double featureSizeM, double distanceM) {
    if (distanceM <= 0.0 || featureSizeM <= 0.0) return feature;
    const double ratio = distanceM / (50.0 * featureSizeM);
    const double keep = 1.0 / (1.0 + ratio * ratio);
    return Srgb::fromLinear(feature.toLinear() * keep +
                            surround.toLinear() * (1.0 - keep));
}

double halfContrastDistanceM(const Srgb& feature, const Srgb& surround,
                             double featureSizeM) {
    const double full = featureDeltaE(surround, feature);
    if (full <= 0.0 || featureSizeM <= 0.0) return 0.0;
    double lo = 0.0, hi = 50.0 * featureSizeM;
    while (featureDeltaE(surround,
                         featureAtDistance(feature, surround, featureSizeM, hi)) >
               0.5 * full &&
           hi < 1e7)
        hi *= 2.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (featureDeltaE(surround,
                          featureAtDistance(feature, surround, featureSizeM, mid)) >
            0.5 * full)
            lo = mid;
        else
            hi = mid;
    }
    return 0.5 * (lo + hi);
}

std::string explainMakeup(const Srgb& skin, const LinearRgb& light) {
    const FoundationMatch m = bestFoundation(skin);
    const LinearRgb rescue = rescueLightForSkin(skin, light);
    std::ostringstream os;
    os << "skin " << skin.toHex() << " (nearest preset "
       << nearestSkinTone(skin).tone.name << "): best foundation "
       << m.shade.name << " delta-E " << m.deltaE
       << (isFoundationMatch(m.deltaE) ? " (match)" : " (no close match)")
       << ", margin over runner-up " << m.marginOverRunnerUp
       << "; stage light casts skin by delta-E " << skinCastDeltaE(skin, light)
       << ", rescue gains RGB(" << rescue.r << "," << rescue.g << "," << rescue.b
       << "). Planning approximations; virtual colours only.";
    return os.str();
}

} // namespace lumen::color13
