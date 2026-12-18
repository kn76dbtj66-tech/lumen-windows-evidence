// converse14: fractions, percent (absolute vs relative), ratios.
#include "lumen/converse14/converse14.hpp"

#include <cmath>

namespace lumen::converse14 {
namespace {

bool anyPhrase(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (containsPhrase(f, p)) return true;
    return false;
}

void finishRelative(FractionReport& r, std::optional<double> base) {
    r.isRelative = true;
    if (base) r.computed = *base * r.factor;
    else {
        r.needsBase = true;
        r.needsClarification = true;
        r.reason = "relative change with no base value supplied";
    }
}

}  // namespace

FractionReport analyzeFraction(const std::string& text,
                               std::optional<double> base) {
    FractionReport r;
    std::string f = foldText(text);
    auto words = splitWords(f);

    // Percentage points first: neither absolute % nor relative %.
    // ("aumenta di 20 punti percentuali")
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (containsPhrase(f, "punti percentuali") ||
            containsPhrase(f, "punto percentuale") ||
            containsPhrase(f, "percentage points")) {
            if (auto n = parseDecimal(words[i])) {
                r.kind = FracKind::PercentagePoints;
                r.percent = *n;
                r.factor = 1.0;
                if (base) r.computed = *base + *n;
                else {
                    r.needsBase = true;
                    r.needsClarification = true;
                    r.reason = "percentage points need a base to add to";
                }
                r.confidence = 0.92;
                return r;
            }
        }
    }

    // Ratio "2:1" (but not a clock: require ratio cue or small ints
    // with "rapporto/ratio", or a bare token in a ratio context).
    for (const std::string& w : words) {
        std::size_t colon = w.find(':');
        if (colon == std::string::npos) continue;
        auto a = parseDecimal(w.substr(0, colon));
        auto b = parseDecimal(w.substr(colon + 1));
        if (!a || !b) continue;
        if (!anyPhrase(f, {"rapporto","ratio","proporzione"}) &&
            (*a > 24 || *b > 59))
            continue;  // looks like a clock time, not a ratio
        if (anyPhrase(f, {"alle","ore","at"})) continue;
        r.kind = FracKind::Ratio;
        if (*b == 0) {
            r.invalid = true;
            r.needsClarification = true;
            r.confidence = 0.3;
            r.reason = "ratio with zero denominator";
            return r;
        }
        r.factor = *a / *b;
        r.isRelative = true;
        if (base) r.computed = *base * r.factor;
        r.confidence = 0.9;
        return r;
    }

    // Explicit fraction "3/4"
    for (const std::string& w : words) {
        std::size_t slash = w.find('/');
        if (slash == std::string::npos) continue;
        auto a = parseDecimal(w.substr(0, slash));
        auto b = parseDecimal(w.substr(slash + 1));
        if (!a || !b) continue;
        r.kind = FracKind::Fraction;
        if (*b == 0) {
            r.invalid = true;
            r.needsClarification = true;
            r.confidence = 0.3;
            r.reason = "fraction with zero denominator";
            return r;
        }
        r.factor = *a / *b;
        r.exceedsFull = r.factor > 1.0;
        finishRelative(r, base);
        r.confidence = 0.95;
        return r;
    }

    // Word fractions
    struct WF { const char* phrase; double factor; };
    static const WF kWordFracs[] = {
        {"tre quarti",0.75},{"due terzi",2.0/3},{"un terzo",1.0/3},
        {"un quarto",0.25},{"un quinto",0.2},{"un decimo",0.1},
        {"meta'",0.5},{"a meta",0.5},{"la meta",0.5},{"half",0.5},
        {"three quarters",0.75},{"two thirds",2.0/3},
        {"one third",1.0/3},{"a quarter",0.25},
    };
    for (const WF& wf : kWordFracs) {
        if (containsPhrase(f, wf.phrase)) {
            r.kind = FracKind::Fraction;
            r.factor = wf.factor;
            finishRelative(r, base);
            r.confidence = 0.92;
            return r;
        }
    }
    // "uno su tre" / "one in three"
    for (std::size_t i = 0; i + 2 < words.size(); ++i) {
        if (words[i + 1] == "su" || words[i + 1] == "in") {
            auto a = parseWordNumber(words[i]);
            auto b = parseWordNumber(words[i + 2]);
            if (a && b && *b != 0 && *a <= *b) {
                r.kind = FracKind::Fraction;
                r.factor = static_cast<double>(*a) / *b;
                finishRelative(r, base);
                r.confidence = 0.88;
                return r;
            }
        }
    }

    // Multipliers
    struct Mul { const char* phrase; double factor; };
    static const Mul kMuls[] = {
        {"raddoppia",2.0},{"raddoppiare",2.0},{"double",2.0},
        {"dimezza",0.5},{"dimezzare",0.5},{"halve",0.5},
        {"triplica",3.0},{"triple",3.0},
        {"quadruplica",4.0},{"quadruple",4.0},
    };
    for (const Mul& m : kMuls) {
        if (containsPhrase(f, m.phrase)) {
            r.kind = FracKind::Multiplier;
            r.factor = m.factor;
            finishRelative(r, base);
            r.confidence = 0.92;
            return r;
        }
    }

    // Percent: "50%", "50 percento", "50 per cento", "50 percent"
    std::optional<double> pct;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        if (!w.empty() && w.back() == '%') {
            pct = parseDecimal(w.substr(0, w.size() - 1));
            if (pct) break;
        }
        if ((w == "percento" || w == "percent") && i > 0) {
            pct = parseDecimal(words[i - 1]);
            if (pct) break;
        }
        if (w == "cento" && i >= 2 && words[i - 1] == "per") {
            pct = parseDecimal(words[i - 2]);
            if (pct) break;
        }
    }
    if (pct) {
        r.percent = *pct;
        bool relativeCue = anyPhrase(f, {"aumenta","aumentare","riduci",
            "ridurre","diminuisci","incrementa","increase","reduce",
            "decrease","del","di un","di una"});
        bool absoluteCue = anyPhrase(f, {"porta al","porta a","metti al",
            "metti a","imposta al","imposta a","al","set to","at"});
        // "del 20%" alone is the classic trap: of WHAT?
        if (relativeCue && anyPhrase(f, {"aumenta","riduci","diminuisci",
                "incrementa","increase","reduce","decrease"})) {
            r.kind = FracKind::PercentRelative;
            bool down = anyPhrase(f, {"riduci","diminuisci","reduce",
                                      "decrease"});
            r.factor = down ? 1.0 - *pct / 100.0 : 1.0 + *pct / 100.0;
            finishRelative(r, base);
            r.confidence = 0.9;
        } else if (absoluteCue) {
            r.kind = FracKind::PercentAbsolute;
            r.factor = *pct / 100.0;
            r.computed = *pct;  // on a 0..100 scale
            r.exceedsFull = *pct > 100.0;
            if (r.exceedsFull) {
                r.needsClarification = true;
                r.reason = "absolute percent above 100, not clamped";
            }
            r.confidence = 0.92;
        } else {
            r.kind = FracKind::PercentRelative;
            r.factor = *pct / 100.0;
            r.ambiguous = true;
            r.needsClarification = true;
            r.reason = "percent with no absolute/relative cue";
            r.confidence = 0.45;
        }
        return r;
    }

    r.confidence = 1.0;
    return r;
}

}  // namespace lumen::converse14
