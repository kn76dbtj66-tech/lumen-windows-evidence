// converse14: colour language (names, modifiers, white temperature).
#include "lumen/converse14/converse14.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::converse14 {
namespace {

struct Named { const char* it; const char* en; double hue, sat, light; };
const Named kColors[] = {
    {"rosso","red",0,1.0,0.5},{"arancione","orange",30,1.0,0.55},
    {"giallo","yellow",60,1.0,0.55},{"verde","green",120,0.9,0.45},
    {"turchese","turquoise",174,0.8,0.5},{"ciano","cyan",180,1.0,0.5},
    {"azzurro","sky",200,0.85,0.6},{"blu","blue",240,1.0,0.5},
    {"viola","violet",270,0.9,0.55},{"magenta","magenta",300,1.0,0.55},
    {"rosa","pink",330,0.55,0.75},{"marrone","brown",25,0.6,0.3},
    {"oro","gold",45,0.9,0.55},{"argento","silver",0,0.05,0.75},
    {"ambra","amber",40,1.0,0.55},
};

bool anyPhrase(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (containsPhrase(f, p)) return true;
    return false;
}

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

// HSL from RGB 0..255; hue nullopt when achromatic.
void rgbToHsl(double r, double g, double b, ColorReport& out) {
    r /= 255; g /= 255; b /= 255;
    double mx = std::max({r, g, b}), mn = std::min({r, g, b});
    out.lightness = (mx + mn) / 2;
    double d = mx - mn;
    if (d < 1e-9) { out.saturation = 0; out.hueDeg = std::nullopt; return; }
    out.saturation = d / (1 - std::fabs(2 * out.lightness - 1));
    double h;
    if (mx == r) h = 60 * std::fmod((g - b) / d, 6.0);
    else if (mx == g) h = 60 * ((b - r) / d + 2);
    else h = 60 * ((r - g) / d + 4);
    if (h < 0) h += 360;
    out.hueDeg = h;
}

}  // namespace

ColorReport analyzeColor(const std::string& text) {
    ColorReport r;
    std::string f = foldText(text);
    auto words = splitWords(f);

    r.pastel = anyPhrase(f, {"pastello","pastel"});
    r.neon = anyPhrase(f, {"neon","fluorescente","fluorescent"});
    r.dark = anyPhrase(f, {"scuro","scura","dark","profondo","profonda"});
    r.light = anyPhrase(f, {"chiaro","chiara","light","tenue"});
    r.warm = anyPhrase(f, {"caldo","calda","warm"});
    r.cool = anyPhrase(f, {"freddo","fredda","cool","cold"});
    r.blendStated = anyPhrase(f, {"sfumatura","sfumature","gradiente",
        "gradient","mix","mescola","mescolati","blend","transizione"});
    if ((r.dark && r.light) || (r.warm && r.cool) ||
        (r.pastel && r.neon)) {
        r.conflict = true;
        r.needsClarification = true;
        r.reason = "conflicting colour modifiers";
    }

    // Hex literal #rrggbb
    for (const std::string& w : words) {
        if (w.size() == 7 && w[0] == '#') {
            int v[6]; bool ok = true;
            for (int i = 0; i < 6; ++i) { v[i] = hexVal(w[1 + i]); if (v[i] < 0) ok = false; }
            if (ok) {
                r.kind = ColorKind::Literal;
                rgbToHsl(v[0] * 16 + v[1], v[2] * 16 + v[3],
                         v[4] * 16 + v[5], r);
                r.names.push_back("hex");
                r.confidence = 0.98;
                return r;
            }
        }
    }
    // RGB literal: "rgb 255 0 0"
    for (std::size_t i = 0; i + 3 < words.size(); ++i) {
        if (words[i] == "rgb") {
            auto a = parseWordNumber(words[i + 1]);
            auto b = parseWordNumber(words[i + 2]);
            auto c = parseWordNumber(words[i + 3]);
            if (a && b && c && *a <= 255 && *b <= 255 && *c <= 255) {
                r.kind = ColorKind::Literal;
                rgbToHsl(static_cast<double>(*a), static_cast<double>(*b),
                         static_cast<double>(*c), r);
                r.names.push_back("rgb");
                r.confidence = 0.98;
                return r;
            }
            r.ambiguous = true;
            r.needsClarification = true;
            r.reason = "rgb literal out of range or incomplete";
            r.kind = ColorKind::Literal;
            r.confidence = 0.3;
            return r;
        }
    }

    // White / black / grey (achromatic; white carries temperature)
    bool white = anyPhrase(f, {"bianco","bianca","white"});
    bool black = anyPhrase(f, {"nero","nera","black"});
    bool grey = anyPhrase(f, {"grigio","grigia","grey","gray"});
    if (white) {
        r.kind = ColorKind::White;
        r.names.push_back("white");
        r.saturation = 0; r.lightness = 1.0;
        if (r.warm) r.kelvin = 2700;
        else if (r.cool) r.kelvin = 6500;
        else if (anyPhrase(f, {"neutro","neutra","neutral"})) r.kelvin = 4000;
        else {
            // Bare "bianco" spans 2700-6500K on real rigs: do not pick.
            r.ambiguous = true;
            r.needsClarification = true;
            r.reason = "white without stated temperature";
        }
        r.confidence = r.kelvin ? 0.92 : 0.55;
        return r;
    }
    if (black || grey) {
        r.kind = ColorKind::Named;
        r.names.push_back(black ? "black" : "grey");
        r.saturation = 0;
        r.lightness = black ? 0.0 : 0.5;
        r.confidence = 0.95;
        return r;
    }

    const Named* first = nullptr;
    for (const Named& c : kColors) {
        if (containsPhrase(f, c.it) || containsPhrase(f, c.en)) {
            if (std::find(r.names.begin(), r.names.end(), c.en) ==
                r.names.end()) {
                r.names.push_back(c.en);
                if (!first) first = &c;
            }
        }
    }
    if (!first) {
        if (anyPhrase(f, {"colore caldo","colori caldi","warm colour",
                          "warm color","colore freddo","cool colour",
                          "cool color"})) {
            r.kind = ColorKind::GenericWarmCool;
            r.ambiguous = true;
            r.needsClarification = true;
            r.confidence = 0.4;
            r.reason = "generic warm/cool colour names no hue";
            return r;
        }
        r.confidence = r.conflict ? 0.3 : 1.0;
        return r;
    }

    r.kind = ColorKind::Named;
    r.hueDeg = first->hue;
    r.saturation = first->sat;
    r.lightness = first->light;
    if (r.pastel) {
        r.saturation *= 0.45;
        r.lightness = std::min(1.0, r.lightness + 0.25);
    }
    if (r.neon) { r.saturation = 1.0; r.lightness = 0.55; }
    if (r.dark) r.lightness *= 0.5;
    if (r.light) r.lightness = std::min(1.0, r.lightness + 0.25);
    if (anyPhrase(f, {"intenso","intensa","vivace","vivid","saturo"}))
        r.saturation = 1.0;
    if (anyPhrase(f, {"desaturato","desaturata","spento","spenta","muted"}))
        r.saturation *= 0.4;
    r.saturation = clamp01(r.saturation);
    r.lightness = clamp01(r.lightness);

    r.multiple = r.names.size() > 1;
    if (r.multiple && !r.blendStated) {
        r.ambiguous = true;
        r.needsClarification = true;
        r.reason = "several colours named, no blend/gradient stated";
        r.confidence = 0.5;
    } else {
        r.confidence = r.conflict ? 0.45 : 0.92;
        if (r.multiple) r.reason = "multi-colour blend/gradient";
    }
    return r;
}

}  // namespace lumen::converse14
