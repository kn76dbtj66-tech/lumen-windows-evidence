// converse12: quantities, units & dimensions. Percent vs DMX vs
// degrees vs metres: SI conversion, range checks, mismatch and
// bare-number ambiguity. Nothing is silently clamped or assumed.
#include "lumen/converse12/converse12.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::converse12 {
namespace {

std::string cleanTok(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '%' && t.back() != '\'')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())) &&
           t.front() != '-' && t.front() != '+')
        t.erase(t.begin());
    return t;
}

struct UnitRule {
    const char* unit;
    Dimension dim;
    double toSi;       // multiply stated value by this for SI
    const char* siUnit;
};

// Longest unit names first so "millisecondi" wins over "secondi"
// and "centimetri" over "metri" when scanning the token after a
// number (exact-token match, so order is mostly belt-and-braces).
const UnitRule kUnits[] = {
    {"percento", Dimension::Percent, 0.01, "ratio"},
    {"percent", Dimension::Percent, 0.01, "ratio"},
    {"%", Dimension::Percent, 0.01, "ratio"},
    {"dmx", Dimension::DmxValue, 1.0, "dmx"},
    {"gradi", Dimension::Angle, 3.141592653589793 / 180.0, "rad"},
    {"grado", Dimension::Angle, 3.141592653589793 / 180.0, "rad"},
    {"degrees", Dimension::Angle, 3.141592653589793 / 180.0, "rad"},
    {"degree", Dimension::Angle, 3.141592653589793 / 180.0, "rad"},
    {"deg", Dimension::Angle, 3.141592653589793 / 180.0, "rad"},
    {"millimetri", Dimension::Length, 0.001, "m"},
    {"millimetro", Dimension::Length, 0.001, "m"},
    {"mm", Dimension::Length, 0.001, "m"},
    {"centimetri", Dimension::Length, 0.01, "m"},
    {"centimetro", Dimension::Length, 0.01, "m"},
    {"cm", Dimension::Length, 0.01, "m"},
    {"chilometri", Dimension::Length, 1000.0, "m"},
    {"km", Dimension::Length, 1000.0, "m"},
    {"metri", Dimension::Length, 1.0, "m"},
    {"metro", Dimension::Length, 1.0, "m"},
    {"meters", Dimension::Length, 1.0, "m"},
    {"metres", Dimension::Length, 1.0, "m"},
    {"m", Dimension::Length, 1.0, "m"},
    {"piedi", Dimension::Length, 0.3048, "m"},
    {"feet", Dimension::Length, 0.3048, "m"},
    {"ft", Dimension::Length, 0.3048, "m"},
    {"pollici", Dimension::Length, 0.0254, "m"},
    {"inches", Dimension::Length, 0.0254, "m"},
    {"inch", Dimension::Length, 0.0254, "m"},
    {"millisecondi", Dimension::Time, 0.001, "s"},
    {"ms", Dimension::Time, 0.001, "s"},
    {"secondi", Dimension::Time, 1.0, "s"},
    {"secondo", Dimension::Time, 1.0, "s"},
    {"seconds", Dimension::Time, 1.0, "s"},
    {"sec", Dimension::Time, 1.0, "s"},
    {"minuti", Dimension::Time, 60.0, "s"},
    {"minuto", Dimension::Time, 60.0, "s"},
    {"minutes", Dimension::Time, 60.0, "s"},
    {"min", Dimension::Time, 60.0, "s"},
    {"ore", Dimension::Time, 3600.0, "s"},
    {"ora", Dimension::Time, 3600.0, "s"},
    {"hours", Dimension::Time, 3600.0, "s"},
    {"kelvin", Dimension::ColorTemp, 1.0, "K"},
    {"k", Dimension::ColorTemp, 1.0, "K"},
    {"lux", Dimension::Illuminance, 1.0, "lx"},
    {"lx", Dimension::Illuminance, 1.0, "lx"},
    {"kilowatt", Dimension::Power, 1000.0, "W"},
    {"kw", Dimension::Power, 1000.0, "W"},
    {"watt", Dimension::Power, 1.0, "W"},
    {"w", Dimension::Power, 1.0, "W"},
    {"ampere", Dimension::Current, 1.0, "A"},
    {"amp", Dimension::Current, 1.0, "A"},
    {"amps", Dimension::Current, 1.0, "A"},
    {"volt", Dimension::Voltage, 1.0, "V"},
    {"volts", Dimension::Voltage, 1.0, "V"},
    {"v", Dimension::Voltage, 1.0, "V"},
    {"hertz", Dimension::Frequency, 1.0, "Hz"},
    {"hz", Dimension::Frequency, 1.0, "Hz"},
};

const UnitRule* findUnit(const std::string& tok) {
    for (const auto& u : kUnits)
        if (tok == u.unit) return &u;
    return nullptr;
}

bool outOfRangeFor(Dimension d, double v) {
    switch (d) {
        case Dimension::Percent: return v < 0.0 || v > 100.0;
        case Dimension::DmxValue: return v < 0.0 || v > 255.0;
        case Dimension::Angle: return v < -720.0 || v > 720.0;
        case Dimension::Length: return v < 0.0;
        case Dimension::Time: return v < 0.0;
        case Dimension::ColorTemp: return v < 1000.0 || v > 20000.0;
        case Dimension::Illuminance: return v < 0.0;
        case Dimension::Power: return v < 0.0;
        case Dimension::Current: return v < 0.0;
        case Dimension::Voltage: return v < 0.0;
        case Dimension::Frequency: return v <= 0.0;
        case Dimension::Unknown: return false;
    }
    return false;
}

// Nouns whose following number is an identifier, not a quantity:
// "wash 3", "cue 12", "canale 5", "gruppo 2".
bool isIdNoun(const std::string& w) {
    static const char* kIds[] = {
        "wash", "spot", "beam", "cue", "canale", "channel", "gruppo",
        "group", "fixture", "proiettore", "macchina", "scena", "scene",
        "preset", "pagina", "page", "universo", "universe", "fader",
        "executor", "playback", "numero", "number", "id",
    };
    for (const char* s : kIds) if (w == s) return true;
    return false;
}

}  // namespace

double percentToDmx(double percent) {
    double p = std::max(0.0, std::min(100.0, percent));
    return std::round(p * 255.0 / 100.0);
}
double dmxToPercent(double dmx) {
    double d = std::max(0.0, std::min(255.0, dmx));
    return d * 100.0 / 255.0;
}

std::optional<double> convertQuantity(const Quantity& q, Dimension target) {
    if (q.dim == target) return q.value;
    if (q.dim == Dimension::Percent && target == Dimension::DmxValue)
        return percentToDmx(q.value);
    if (q.dim == Dimension::DmxValue && target == Dimension::Percent)
        return dmxToPercent(q.value);
    return std::nullopt;
}

UnitReport analyzeQuantities(const std::string& text,
                             std::optional<Dimension> expected) {
    UnitReport r;
    std::string f = foldText(text);
    auto words = splitWords(f);
    std::vector<std::string> toks;
    for (auto& w : words) toks.push_back(cleanTok(w));

    auto finish = [&](Quantity& q) {
        q.outOfRange = outOfRangeFor(q.dim, q.value);
        if (expected && q.dim != Dimension::Unknown &&
            q.dim != *expected) {
            bool conv = (q.dim == Dimension::Percent &&
                         *expected == Dimension::DmxValue) ||
                        (q.dim == Dimension::DmxValue &&
                         *expected == Dimension::Percent);
            q.convertible = conv;
            q.mismatch = !conv;
        }
        if (q.outOfRange) r.anyOutOfRange = true;
        if (q.mismatch) r.anyMismatch = true;
        if (q.ambiguousUnit || q.mismatch) r.needsUnitClarification = true;
        r.items.push_back(q);
    };

    for (std::size_t i = 0; i < toks.size(); ++i) {
        const std::string& t = toks[i];
        if (t.empty()) continue;
        // Fraction words: meta' / un quarto / tre quarti / doppio.
        if (t == "meta'" || t == "meta" || t == "half") {
            Quantity q; q.value = 50; q.unit = "%";
            q.dim = Dimension::Percent; q.siValue = 0.5;
            q.siUnit = "ratio"; q.text = t; finish(q); continue;
        }
        if (t == "doppio" || t == "double") {
            Quantity q; q.value = 200; q.unit = "%";
            q.dim = Dimension::Percent; q.siValue = 2.0;
            q.siUnit = "ratio"; q.text = t;
            // A multiplier, not a level: not out of range as stated.
            finish(q);
            r.items.back().outOfRange = false;
            r.anyOutOfRange = false;
            for (auto& it : r.items) if (it.outOfRange) r.anyOutOfRange = true;
            continue;
        }
        if ((t == "quarto" || t == "quarter") && i > 0 &&
            (toks[i - 1] == "un" || toks[i - 1] == "una" ||
             toks[i - 1] == "a")) {
            Quantity q; q.value = 25; q.unit = "%";
            q.dim = Dimension::Percent; q.siValue = 0.25;
            q.siUnit = "ratio"; q.text = "un quarto"; finish(q); continue;
        }
        if (t == "quarti" && i > 0 && toks[i - 1] == "tre") {
            Quantity q; q.value = 75; q.unit = "%";
            q.dim = Dimension::Percent; q.siValue = 0.75;
            q.siUnit = "ratio"; q.text = "tre quarti"; finish(q); continue;
        }

        // Number: digits/decimal, or a word number directly
        // followed by a unit ("due metri", "cinquanta percento").
        std::optional<double> num = parseDecimal(t);
        bool wordNum = false;
        if (!num) {
            if (auto wn = parseWordNumber(t)) {
                // Articles un/una/a/an are not quantities alone.
                if (t != "un" && t != "una" && t != "uno" && t != "a" &&
                    t != "an") {
                    num = static_cast<double>(*wn);
                    wordNum = true;
                }
            }
        }
        if (!num) continue;
        // Identifier numbers are not quantities.
        if (i > 0 && isIdNoun(toks[i - 1])) continue;
        if (t.find(':') != std::string::npos) continue;

        Quantity q;
        q.value = *num;
        q.text = t;
        // Attached percent: "50%".
        if (!t.empty() && t.back() == '%') {
            q.unit = "%"; q.dim = Dimension::Percent;
            q.siValue = *num * 0.01; q.siUnit = "ratio";
            finish(q); continue;
        }
        // "per cento" two-token percent.
        if (i + 2 < toks.size() && toks[i + 1] == "per" &&
            toks[i + 2] == "cento") {
            q.unit = "per cento"; q.dim = Dimension::Percent;
            q.siValue = *num * 0.01; q.siUnit = "ratio";
            q.text = t + " per cento";
            finish(q); i += 2; continue;
        }
        // Following unit token.
        if (i + 1 < toks.size()) {
            if (const UnitRule* u = findUnit(toks[i + 1])) {
                // Single-letter units need a digit number, so
                // "tre m" the letter is not read as metres.
                if (!(toks[i + 1].size() == 1 && wordNum)) {
                    q.unit = toks[i + 1]; q.dim = u->dim;
                    q.siValue = *num * u->toSi; q.siUnit = u->siUnit;
                    q.text = t + " " + toks[i + 1];
                    finish(q); ++i; continue;
                }
            }
        }
        // Preceding unit: "dmx 200", "valore dmx 200".
        if (i > 0 && toks[i - 1] == "dmx") {
            q.unit = "dmx"; q.dim = Dimension::DmxValue;
            q.siValue = *num; q.siUnit = "dmx";
            q.text = "dmx " + t;
            finish(q); continue;
        }
        if (wordNum) continue;  // bare word number: a count, skip
        // Bare digit number: percent or DMX? Ambiguous by design.
        q.dim = Dimension::Unknown;
        q.ambiguousUnit = true;
        q.siValue = *num;
        finish(q);
    }
    return r;
}

}  // namespace lumen::converse12
