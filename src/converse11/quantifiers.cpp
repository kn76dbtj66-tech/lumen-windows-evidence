// converse11: quantification, coverage, bounds, distributive vs
// collective readings and quantifier-scope ambiguity.
#include "lumen/converse11/converse11.hpp"

#include <algorithm>
#include <cctype>

namespace lumen::converse11 {
namespace {

struct QDef {
    const char* phrase;
    QuantKind kind;
    double coverage;  // <0 = unknown
    bool vague;
    bool distributive;
};
// Longest / most specific first; matched spans are consumed so
// "quasi tutti" does not also fire bare "tutti".
const QDef kDefs[] = {
    {"quasi tutti", QuantKind::Proportional, 0.9, false, false},
    {"quasi tutte", QuantKind::Proportional, 0.9, false, false},
    {"almost all", QuantKind::Proportional, 0.9, false, false},
    {"la maggior parte", QuantKind::Proportional, 0.75, true, false},
    {"la meta", QuantKind::Proportional, 0.5, false, false},
    {"most of", QuantKind::Proportional, 0.75, true, false},
    {"most", QuantKind::Proportional, 0.75, true, false},
    {"half of", QuantKind::Proportional, 0.5, false, false},
    {"half", QuantKind::Proportional, 0.5, false, false},
    {"ciascuno", QuantKind::Universal, 1.0, false, true},
    {"ciascuna", QuantKind::Universal, 1.0, false, true},
    {"ognuno", QuantKind::Universal, 1.0, false, true},
    {"ognuna", QuantKind::Universal, 1.0, false, true},
    {"ogni", QuantKind::Universal, 1.0, false, true},
    {"each", QuantKind::Universal, 1.0, false, true},
    {"every", QuantKind::Universal, 1.0, false, true},
    {"tutti", QuantKind::Universal, 1.0, false, false},
    {"tutte", QuantKind::Universal, 1.0, false, false},
    {"tutto", QuantKind::Universal, 1.0, false, false},
    {"all of", QuantKind::Universal, 1.0, false, false},
    {"all", QuantKind::Universal, 1.0, false, false},
    {"entrambi", QuantKind::Universal, 1.0, false, false},
    {"entrambe", QuantKind::Universal, 1.0, false, false},
    {"both", QuantKind::Universal, 1.0, false, false},
    {"nessuno", QuantKind::Negative, 0.0, false, false},
    {"nessuna", QuantKind::Negative, 0.0, false, false},
    {"nessun", QuantKind::Negative, 0.0, false, false},
    {"none", QuantKind::Negative, 0.0, false, false},
    {"nobody", QuantKind::Negative, 0.0, false, false},
    {"no one", QuantKind::Negative, 0.0, false, false},
    {"not any", QuantKind::Negative, 0.0, false, false},
    {"qualsiasi", QuantKind::FreeChoice, -1, true, false},
    {"qualunque", QuantKind::FreeChoice, -1, true, false},
    {"any", QuantKind::FreeChoice, -1, true, false},
    {"alcuni", QuantKind::Existential, 0.3, true, false},
    {"alcune", QuantKind::Existential, 0.3, true, false},
    {"qualche", QuantKind::Existential, 0.25, true, false},
    {"diversi", QuantKind::Existential, 0.4, true, false},
    {"diverse", QuantKind::Existential, 0.4, true, false},
    {"parecchi", QuantKind::Proportional, 0.6, true, false},
    {"molti", QuantKind::Proportional, 0.7, true, false},
    {"molte", QuantKind::Proportional, 0.7, true, false},
    {"pochi", QuantKind::Proportional, 0.15, true, false},
    {"poche", QuantKind::Proportional, 0.15, true, false},
    {"some", QuantKind::Existential, 0.3, true, false},
    {"several", QuantKind::Existential, 0.4, true, false},
    {"many", QuantKind::Proportional, 0.7, true, false},
    {"few", QuantKind::Proportional, 0.15, true, false},
    {"a few", QuantKind::Proportional, 0.15, true, false},
};

bool boundary(char c) {
    return !std::isalnum(static_cast<unsigned char>(c)) && c != '\'';
}
std::size_t findPhraseFrom(const std::string& hay, const std::string& needle,
                           std::size_t from) {
    if (needle.empty()) return std::string::npos;
    for (std::size_t pos = hay.find(needle, from); pos != std::string::npos;
         pos = hay.find(needle, pos + 1)) {
        bool left = pos == 0 || boundary(hay[pos - 1]);
        std::size_t end = pos + needle.size();
        bool right = end == hay.size() || boundary(hay[end]);
        if (left && right) return pos;
    }
    return std::string::npos;
}

}  // namespace

QuantReport analyzeQuantifiers(const std::string& text, double stakes) {
    QuantReport r;
    std::string f = foldText(trim(text));
    if (f.empty()) return r;
    std::vector<bool> consumed(f.size(), false);
    auto freeSpan = [&](std::size_t p, std::size_t n) {
        for (std::size_t i = p; i < p + n && i < f.size(); ++i)
            if (consumed[i]) return false;
        return true;
    };
    auto consume = [&](std::size_t p, std::size_t n) {
        for (std::size_t i = p; i < p + n && i < f.size(); ++i) consumed[i] = true;
    };

    bool collectiveCue = containsPhrase(f, "insieme") ||
                         containsPhrase(f, "together") ||
                         containsPhrase(f, "in gruppo") ||
                         containsPhrase(f, "as a group");

    for (const auto& d : kDefs) {
        std::string phrase = d.phrase;
        std::size_t from = 0;
        while (true) {
            std::size_t p = findPhraseFrom(f, phrase, from);
            if (p == std::string::npos) break;
            from = p + phrase.size();
            if (!freeSpan(p, phrase.size())) continue;
            consume(p, phrase.size());
            QuantExpr e;
            e.kind = d.kind;
            e.text = phrase;
            if (d.coverage >= 0) e.coverage = d.coverage;
            e.vague = d.vague;
            e.distributive = d.distributive;
            e.collective = collectiveCue &&
                           (d.kind == QuantKind::Universal ||
                            d.kind == QuantKind::Proportional);
            if (phrase == "entrambi" || phrase == "entrambe" ||
                phrase == "both") {
                e.lowerBound = 2;
                e.upperBound = 2;
            }
            r.items.push_back(e);
        }
    }

    // Cardinal bounds: almeno / al massimo / piu' di / meno di /
    // at least / at most / more than / fewer than + number.
    struct BoundDef { const char* phrase; bool lower; bool strict; };
    const BoundDef kBounds[] = {
        {"almeno", true, false}, {"at least", true, false},
        {"al massimo", false, false}, {"at most", false, false},
        {"piu di", true, true}, {"more than", true, true},
        {"meno di", false, true}, {"fewer than", false, true},
        {"less than", false, true}, {"oltre", true, true},
    };
    auto words = splitWords(f);
    for (const auto& b : kBounds) {
        std::size_t p = findPhraseFrom(f, b.phrase, 0);
        if (p == std::string::npos) continue;
        std::string tail = trim(f.substr(p + std::string(b.phrase).size()));
        auto tailWords = splitWords(tail);
        if (tailWords.empty()) continue;
        auto n = parseWordNumber(tailWords[0]);
        if (!n) continue;
        QuantExpr e;
        e.kind = QuantKind::Cardinal;
        e.text = std::string(b.phrase) + " " + tailWords[0];
        if (b.lower) e.lowerBound = b.strict ? *n + 1 : *n;
        else e.upperBound = b.strict ? *n - 1 : *n;
        r.items.push_back(e);
    }

    // Bare cardinal directly before a noun-ish token ("tre wash"):
    // only word/digit numbers >= 2, not already a bound's number and
    // not a clock/percent context. "un/una/a" excluded (article).
    for (std::size_t i = 0; i + 1 < words.size(); ++i) {
        if (words[i] == "un" || words[i] == "una" || words[i] == "a" ||
            words[i] == "an")
            continue;
        auto n = parseWordNumber(words[i]);
        if (!n || *n < 2) continue;
        // Skip when this number is the object of a bound phrase.
        bool boundObject = false;
        for (const auto& e : r.items)
            if (e.kind == QuantKind::Cardinal &&
                e.text.find(words[i]) != std::string::npos)
                boundObject = true;
        if (boundObject) continue;
        std::string next = words[i + 1];
        while (!next.empty() &&
               std::ispunct(static_cast<unsigned char>(next.back())))
            next.pop_back();
        if (next.empty() || parseWordNumber(next)) continue;
        if (next == "%" || next == "percento" || next == "percent") continue;
        // Time units belong to the temporal layer, not cardinality.
        if (next == "minuti" || next == "minuto" || next == "ore" ||
            next == "ora" || next == "secondi" || next == "giorni" ||
            next == "minutes" || next == "hours" || next == "seconds" ||
            next == "days") continue;
        QuantExpr e;
        e.kind = QuantKind::Cardinal;
        e.text = words[i] + " " + next;
        e.lowerBound = *n;
        e.upperBound = *n;
        r.items.push_back(e);
        break;  // first bare cardinal only; avoids date/time noise
    }

    bool hasUniversal = false, hasExistential = false, hasNegative = false;
    for (const auto& e : r.items) {
        if (e.coverage)
            r.widestCoverage = r.widestCoverage
                ? std::max(*r.widestCoverage, *e.coverage) : e.coverage;
        hasUniversal |= e.kind == QuantKind::Universal;
        hasExistential |= e.kind == QuantKind::Existential ||
                          e.kind == QuantKind::FreeChoice;
        hasNegative |= e.kind == QuantKind::Negative;
        if (e.kind == QuantKind::Universal && !e.distributive &&
            !e.collective)
            r.distributiveAmbiguous = true;
    }
    bool negated = containsPhrase(f, "non") || containsPhrase(f, "not") ||
                   f.find("n't") != std::string::npos;
    // "tutti non ..." / "ogni ... un ..." / "non tutti ..." scope.
    r.scopeAmbiguous = (hasUniversal && negated) ||
                       (hasUniversal && hasExistential);
    r.requiresConfirmation =
        (hasUniversal || hasNegative) && clamp01(stakes) > 0.5;
    return r;
}

}  // namespace lumen::converse11
