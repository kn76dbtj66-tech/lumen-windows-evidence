// LUMEN color science — original gel library (approximations authored for
// LUMEN; no manufacturer data). Transmittances are linear-RGB estimates.
#include "lumen/color/gel.hpp"
#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::color {
namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
Gel gel(const char* id, const char* name, GelCategory cat, LinearRgb t,
        const char* note, double diffusion = 0.0, double mired = 0.0) {
    return Gel{id, name, cat, t, diffusion, mired, note};
}
} // namespace

const char* gelCategoryName(GelCategory c) {
    switch (c) {
        case GelCategory::Warm: return "Warm";
        case GelCategory::Cool: return "Cool";
        case GelCategory::Primary: return "Primary";
        case GelCategory::Pastel: return "Pastel";
        case GelCategory::Correction: return "Correction";
        case GelCategory::Diffusion: return "Diffusion";
        case GelCategory::NeutralDensity: return "Neutral Density";
        case GelCategory::Effect: return "Effect";
    }
    return "Effect";
}

const std::vector<Gel>& gelLibrary() {
    static const std::vector<Gel> kLibrary = {
        // Warm
        gel("pale-amber", "Pale Amber", GelCategory::Warm, {0.92, 0.78, 0.55}, "gentle warm wash"),
        gel("deep-amber", "Deep Amber", GelCategory::Warm, {0.88, 0.52, 0.10}, "sunset / tungsten glow"),
        gel("flame-orange", "Flame Orange", GelCategory::Warm, {0.90, 0.38, 0.05}, "fire and ember looks"),
        gel("golden-yellow", "Golden Yellow", GelCategory::Warm, {0.95, 0.82, 0.18}, "bright warm accent"),
        gel("candlelight", "Candlelight", GelCategory::Warm, {0.85, 0.60, 0.28}, "intimate warm scenes"),
        gel("sunset-rose", "Sunset Rose", GelCategory::Warm, {0.90, 0.45, 0.42}, "dusk pink-orange"),
        // Cool
        gel("pale-sky", "Pale Sky", GelCategory::Cool, {0.70, 0.82, 0.95}, "airy daylight feel"),
        gel("steel-blue", "Steel Blue", GelCategory::Cool, {0.35, 0.55, 0.90}, "night / moonlight base"),
        gel("midnight-blue", "Midnight Blue", GelCategory::Cool, {0.10, 0.22, 0.75}, "deep night wash"),
        gel("ice-cyan", "Ice Cyan", GelCategory::Cool, {0.35, 0.85, 0.90}, "cold electronic accent"),
        gel("sea-green", "Sea Green", GelCategory::Cool, {0.30, 0.80, 0.62}, "underwater / forest shade"),
        gel("lavender-mist", "Lavender Mist", GelCategory::Cool, {0.62, 0.55, 0.92}, "soft violet haze"),
        // Primary / saturated
        gel("primary-red", "Primary Red", GelCategory::Primary, {0.85, 0.06, 0.05}, "saturated red, low transmission"),
        gel("primary-green", "Primary Green", GelCategory::Primary, {0.08, 0.72, 0.18}, "saturated green"),
        gel("primary-blue", "Primary Blue", GelCategory::Primary, {0.06, 0.12, 0.85}, "saturated blue"),
        gel("magenta-pop", "Magenta Pop", GelCategory::Primary, {0.85, 0.10, 0.70}, "club magenta"),
        gel("cyan-pop", "Cyan Pop", GelCategory::Primary, {0.05, 0.75, 0.85}, "club cyan"),
        gel("violet-deep", "Deep Violet", GelCategory::Primary, {0.35, 0.08, 0.80}, "UV-adjacent violet"),
        // Pastel
        gel("pastel-pink", "Pastel Pink", GelCategory::Pastel, {0.96, 0.72, 0.78}, "skin-friendly pink"),
        gel("pastel-peach", "Pastel Peach", GelCategory::Pastel, {0.97, 0.80, 0.62}, "warm pastel wash"),
        gel("pastel-mint", "Pastel Mint", GelCategory::Pastel, {0.70, 0.94, 0.80}, "fresh pastel green"),
        gel("pastel-lilac", "Pastel Lilac", GelCategory::Pastel, {0.82, 0.74, 0.96}, "soft lilac wash"),
        gel("pastel-lemon", "Pastel Lemon", GelCategory::Pastel, {0.97, 0.94, 0.70}, "pale sunny wash"),
        gel("bastard-amber", "Soft Amber Tint", GelCategory::Pastel, {0.95, 0.85, 0.68}, "classic skin-tone tint"),
        // Correction (mired shifts; transmittance is the visible tint)
        gel("cto-full", "CTO Full", GelCategory::Correction, {0.88, 0.66, 0.38}, "daylight to tungsten", 0, 159),
        gel("cto-half", "CTO Half", GelCategory::Correction, {0.93, 0.80, 0.60}, "half warm correction", 0, 81),
        gel("cto-quarter", "CTO Quarter", GelCategory::Correction, {0.96, 0.89, 0.76}, "quarter warm correction", 0, 42),
        gel("cto-eighth", "CTO Eighth", GelCategory::Correction, {0.98, 0.94, 0.87}, "eighth warm correction", 0, 20),
        gel("ctb-full", "CTB Full", GelCategory::Correction, {0.55, 0.72, 0.95}, "tungsten to daylight", 0, -137),
        gel("ctb-half", "CTB Half", GelCategory::Correction, {0.74, 0.85, 0.97}, "half cool correction", 0, -78),
        gel("ctb-quarter", "CTB Quarter", GelCategory::Correction, {0.86, 0.92, 0.98}, "quarter cool correction", 0, -41),
        gel("plus-green", "Plus Green", GelCategory::Correction, {0.78, 0.95, 0.72}, "match fluorescent green spike"),
        gel("minus-green", "Minus Green", GelCategory::Correction, {0.95, 0.78, 0.92}, "remove green spike"),
        // Diffusion
        gel("frost-light", "Light Frost", GelCategory::Diffusion, {0.94, 0.94, 0.94}, "softens beam edge", 0.35),
        gel("frost-medium", "Medium Frost", GelCategory::Diffusion, {0.88, 0.88, 0.88}, "wider, softer beam", 0.65),
        gel("frost-heavy", "Heavy Frost", GelCategory::Diffusion, {0.78, 0.78, 0.78}, "near-wash diffusion", 0.9),
        gel("silk-horizontal", "Silk Horizontal", GelCategory::Diffusion, {0.90, 0.90, 0.90}, "stretches beam horizontally", 0.55),
        // Neutral density
        gel("nd-03", "ND 0.3", GelCategory::NeutralDensity, {0.50, 0.50, 0.50}, "halves output (1 stop)"),
        gel("nd-06", "ND 0.6", GelCategory::NeutralDensity, {0.25, 0.25, 0.25}, "quarter output (2 stops)"),
        gel("nd-09", "ND 0.9", GelCategory::NeutralDensity, {0.125, 0.125, 0.125}, "eighth output (3 stops)"),
        // Effect
        gel("uv-pass", "UV Pass", GelCategory::Effect, {0.25, 0.05, 0.45}, "blacklight-style violet pass"),
        gel("fire-red", "Fire Red", GelCategory::Effect, {0.92, 0.16, 0.06}, "alarm / fire effect"),
        gel("toxic-green", "Toxic Green", GelCategory::Effect, {0.35, 0.95, 0.15}, "acid green effect"),
        gel("electric-purple", "Electric Purple", GelCategory::Effect, {0.55, 0.15, 0.95}, "neon purple effect"),
        gel("chocolate", "Chocolate", GelCategory::Effect, {0.55, 0.32, 0.16}, "earthy brown tone"),
        gel("straw", "Straw", GelCategory::Effect, {0.96, 0.88, 0.45}, "pale straw yellow"),
    };
    return kLibrary;
}

double Gel::transmissionY() const {
    return 0.2126 * transmittance.r + 0.7152 * transmittance.g + 0.0722 * transmittance.b;
}
Srgb Gel::previewSrgb(double sourceKelvin) const {
    return Srgb::fromLinear(applyGel(kelvinToLinearRgb(sourceKelvin), *this));
}
Xy Gel::chromaticity(double sourceKelvin) const {
    const Xyz xyz = linearRgbToXyz(applyGel(kelvinToLinearRgb(sourceKelvin), *this));
    return xyzToXy(xyz).value_or(Xy{});
}

std::optional<Gel> findGel(const std::string& idOrName) {
    const std::string q = lower(idOrName);
    for (const Gel& g : gelLibrary())
        if (lower(g.id) == q || lower(g.name) == q) return g;
    return std::nullopt;
}
std::vector<Gel> gelsInCategory(GelCategory c) {
    std::vector<Gel> out;
    for (const Gel& g : gelLibrary()) if (g.category == c) out.push_back(g);
    return out;
}
std::vector<Gel> searchGels(const std::string& query) {
    const std::string q = lower(query);
    std::vector<Gel> out;
    if (q.empty()) return out;
    for (const Gel& g : gelLibrary()) {
        if (lower(g.id).find(q) != std::string::npos ||
            lower(g.name).find(q) != std::string::npos ||
            lower(g.note).find(q) != std::string::npos ||
            lower(gelCategoryName(g.category)).find(q) != std::string::npos)
            out.push_back(g);
    }
    return out;
}

LinearRgb applyGel(const LinearRgb& source, const Gel& gel) {
    return source * gel.transmittance;
}
LinearRgb applyGels(const LinearRgb& source, const std::vector<Gel>& gels) {
    LinearRgb out = source;
    for (const Gel& g : gels) out = applyGel(out, g);
    return out;
}
Gel stackGels(const std::vector<Gel>& gels) {
    Gel out;
    out.id = "stack";
    out.name = "Gel Stack";
    out.category = GelCategory::Effect;
    out.transmittance = {1, 1, 1};
    double clear = 1.0;
    for (const Gel& g : gels) {
        out.transmittance = out.transmittance * g.transmittance;
        clear *= (1.0 - clamp01(g.diffusion));
        out.miredShift += g.miredShift;
        if (!out.note.empty()) out.note += " + ";
        out.note += g.name;
    }
    out.diffusion = 1.0 - clear;
    return out;
}
double kelvinThroughGel(double sourceKelvin, const Gel& gel) {
    return shiftKelvinByMired(sourceKelvin, gel.miredShift);
}

std::vector<GelMatch> nearestGels(const Srgb& target, size_t count, double sourceKelvin) {
    std::vector<GelMatch> matches;
    for (const Gel& g : gelLibrary())
        matches.push_back({g, deltaE2000Srgb(g.previewSrgb(sourceKelvin), target)});
    std::sort(matches.begin(), matches.end(),
              [](const GelMatch& a, const GelMatch& b) { return a.deltaE < b.deltaE; });
    if (matches.size() > count) matches.resize(count);
    return matches;
}
std::optional<GelMatch> nearestGel(const Srgb& target, double sourceKelvin,
                                   std::optional<GelCategory> onlyCategory) {
    std::optional<GelMatch> best;
    for (const Gel& g : gelLibrary()) {
        if (onlyCategory && g.category != *onlyCategory) continue;
        const double d = deltaE2000Srgb(g.previewSrgb(sourceKelvin), target);
        if (!best || d < best->deltaE) best = GelMatch{g, d};
    }
    return best;
}

} // namespace lumen::color
