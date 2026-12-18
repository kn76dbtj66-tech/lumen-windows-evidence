// converse12: scalar-change semantics. "Alza del 10%" (relative
// to current? ten points?) vs "alza al 50%" (absolute) vs
// "raddoppia" vs "un po'": both readings of an ambiguous delta
// are computed; saturation at the rails is reported, not hidden.
#include "lumen/converse12/converse12.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::converse12 {
namespace {

bool anyOf(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (containsPhrase(f, p)) return true;
    return false;
}

std::string cleanTok(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '%' && t.back() != '\'')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())) &&
           t.front() != '-' && t.front() != '+')
        t.erase(t.begin());
    return t;
}

// First stated percent / bare number in the utterance, with the
// preposition that introduced it ("del", "di", "al", "a", "to",
// "by") -- that preposition is what separates relative from
// absolute readings in both languages.
struct Amount {
    std::optional<double> value;
    std::string prep;
    bool percent = false;
};
Amount findAmount(const std::string& f) {
    Amount a;
    auto words = splitWords(f);
    std::vector<std::string> toks;
    for (auto& w : words) toks.push_back(cleanTok(w));
    for (std::size_t i = 0; i < toks.size(); ++i) {
        auto num = parseDecimal(toks[i]);
        if (!num) {
            if (auto wn = parseWordNumber(toks[i]))
                if (toks[i] != "un" && toks[i] != "una" &&
                    toks[i] != "uno" && toks[i] != "a" && toks[i] != "an")
                    num = static_cast<double>(*wn);
        }
        if (!num) continue;
        a.value = num;
        a.percent = (!toks[i].empty() && toks[i].back() == '%') ||
                    (i + 1 < toks.size() &&
                     (toks[i + 1] == "percento" || toks[i + 1] == "percent" ||
                      toks[i + 1] == "%")) ||
                    (i + 2 < toks.size() && toks[i + 1] == "per" &&
                     toks[i + 2] == "cento");
        if (i > 0) a.prep = toks[i - 1];
        // "di 10 punti percentuali": prep is two tokens back from
        // the unit but still directly before the number.
        return a;
    }
    return a;
}

double rail(double v, bool& saturates) {
    if (v > 100.0) { saturates = true; return 100.0; }
    if (v < 0.0) { saturates = true; return 0.0; }
    return v;
}

}  // namespace

DeltaReport analyzeDelta(const std::string& text,
                         std::optional<double> currentPercent) {
    DeltaReport r;
    std::string f = foldText(text);

    bool up = anyOf(f, {"alza", "alzare", "aumenta", "aumentare", "raise",
                        "increase", "brighter", "piu' luminoso",
                        "piu luminoso", "su di", "turn up", "boost"});
    bool down = anyOf(f, {"abbassa", "abbassare", "diminuisci", "diminuire",
                          "lower", "decrease", "dim", "darker",
                          "meno luminoso", "giu' di", "giu di",
                          "turn down", "riduci", "reduce"});
    if (up && !down) r.direction = 1;
    else if (down && !up) r.direction = -1;

    // Multiplicative first: it needs no amount.
    struct Mult { const char* phrase; double factor; };
    static const Mult kMults[] = {
        {"raddoppia", 2.0}, {"raddoppiare", 2.0}, {"double", 2.0},
        {"triplica", 3.0}, {"triple", 3.0},
        {"dimezza", 0.5}, {"dimezzare", 0.5}, {"halve", 0.5},
    };
    for (const auto& mlt : kMults) {
        if (containsPhrase(f, mlt.phrase)) {
            r.kind = DeltaKind::Multiplicative;
            r.factor = mlt.factor;
            r.direction = mlt.factor > 1.0 ? 1 : -1;
            r.needsCurrentValue = !currentPercent.has_value();
            if (currentPercent)
                r.resulting = rail(*currentPercent * mlt.factor,
                                   r.saturates);
            return r;
        }
    }
    // Rails.
    if (anyOf(f, {"a zero", "to zero", "blackout", "spegni tutto",
                  "turn off", "a 0%", "allo 0"})) {
        r.kind = DeltaKind::ToZero;
        r.targetPercent = 0.0;
        r.direction = -1;
        r.resulting = 0.0;
        return r;
    }
    if (anyOf(f, {"al massimo", "a pieno", "full", "to full", "al 100",
                  "a 100%", "maximum", "tutto su"})) {
        r.kind = DeltaKind::ToFull;
        r.targetPercent = 100.0;
        r.direction = 1;
        r.resulting = 100.0;
        return r;
    }

    // "a meta'" is an absolute 50% target, not "halve current".
    if (anyOf(f, {"a meta'", "a meta", "to half", "at half"})) {
        r.kind = DeltaKind::AbsoluteTarget;
        r.targetPercent = 50.0;
        r.resulting = 50.0;
        return r;
    }
    Amount a = findAmount(f);
    bool points = anyOf(f, {"punti percentuali", "percentage points",
                            "punti", "points"});
    if (a.value) {
        bool absolutePrep = a.prep == "al" || a.prep == "alla" ||
                            a.prep == "a" || a.prep == "to" ||
                            a.prep == "at" || a.prep == "su" ||
                            a.prep == "sul";
        bool relativePrep = a.prep == "del" || a.prep == "della" ||
                            a.prep == "di" || a.prep == "by" ||
                            a.prep == "of";
        if (points && (relativePrep || r.direction != 0)) {
            r.kind = DeltaKind::AdditivePoints;
            r.amountPercent = *a.value;
            r.ambiguousBasis = false;
            r.needsCurrentValue = !currentPercent.has_value();
            if (currentPercent && r.direction != 0)
                r.resulting = rail(*currentPercent +
                                       r.direction * *a.value,
                                   r.saturates);
            return r;
        }
        if (absolutePrep && a.percent) {
            r.kind = DeltaKind::AbsoluteTarget;
            r.targetPercent = *a.value;
            if (r.direction == 0)
                r.direction = currentPercent
                                  ? (*a.value > *currentPercent ? 1
                                     : *a.value < *currentPercent ? -1 : 0)
                                  : 0;
            bool sat = false;
            r.resulting = rail(*a.value, sat);
            r.saturates = sat;
            return r;
        }
        if (relativePrep || r.direction != 0) {
            // "del 10%" / "di 10" / "by 10%": relative, and the
            // basis (of-current vs points) is ambiguous unless
            // the caller accepts the flagged default reading.
            r.kind = DeltaKind::Relative;
            r.amountPercent = *a.value;
            r.ambiguousBasis = true;
            r.needsCurrentValue = !currentPercent.has_value();
            if (currentPercent && r.direction != 0) {
                double cur = *currentPercent;
                r.resultingIfRelative = rail(
                    cur + r.direction * cur * *a.value / 100.0,
                    r.saturates);
                r.resultingIfPoints =
                    rail(cur + r.direction * *a.value, r.saturates);
            }
            return r;
        }
        // A bare stated percent with no verb/prep: a target.
        if (a.percent) {
            r.kind = DeltaKind::AbsoluteTarget;
            r.targetPercent = *a.value;
            bool sat = false;
            r.resulting = rail(*a.value, sat);
            r.saturates = sat;
            return r;
        }
        return r;
    }

    // Vague change: direction known, amount not.
    if ((up || down) &&
        anyOf(f, {"un po'", "un po", "a bit", "leggermente", "slightly",
                  "poco", "tantissimo", "molto", "a lot", "appena"})) {
        r.kind = DeltaKind::Vague;
        r.vague = true;
        r.ambiguousBasis = true;
        r.needsCurrentValue = true;
        return r;
    }
    if (up || down) {
        // Directional verb with no amount at all is also vague:
        // "alza il wash" -- by how much, to what?
        r.kind = DeltaKind::Vague;
        r.vague = true;
        r.needsCurrentValue = true;
        return r;
    }
    return r;
}

}  // namespace lumen::converse12
