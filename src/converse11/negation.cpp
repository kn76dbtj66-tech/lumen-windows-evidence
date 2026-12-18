// converse11: negation & polarity. Italian negative concord does
// NOT cancel ("non vedo niente" is negative); true double
// negation, litotes and the exceptive "non solo" are distinct.
#include "lumen/converse11/converse11.hpp"

#include <algorithm>
#include <cctype>

namespace lumen::converse11 {
namespace {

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

struct MarkerDef {
    const char* phrase;
    bool concordItem;  // IT n-word: agrees with "non", never cancels it
    double strength;
};
// Longest first; spans consumed ("per niente" before "niente").
const MarkerDef kMarkers[] = {
    {"per niente", true, 1.0}, {"per nulla", true, 1.0},
    {"affatto", true, 0.95}, {"mica", true, 0.85},
    {"neanche", true, 0.8}, {"nemmeno", true, 0.8},
    {"neppure", true, 0.8}, {"niente", true, 0.9},
    {"nulla", true, 0.9}, {"nessuno", true, 0.9},
    {"nessuna", true, 0.9}, {"nessun", true, 0.9},
    {"mai", true, 0.9}, {"non", false, 0.9},
    {"not", false, 0.9}, {"never", false, 0.95},
    {"nothing", false, 0.9}, {"nobody", false, 0.9},
    {"none", false, 0.9}, {"neither", false, 0.85},
    {"nor", false, 0.8}, {"no", false, 0.85},
    {"hardly", false, 0.4}, {"barely", false, 0.4},
    {"scarcely", false, 0.4},
};

}  // namespace

NegationReport analyzeNegation(const std::string& text) {
    NegationReport r;
    std::string f = foldText(trim(text));
    if (f.empty()) return r;

    // Exceptive: "non solo X, ma anche Y" / "not only ... but also"
    // affirms X; it is not a negation of the main clause.
    if ((containsPhrase(f, "non solo") || containsPhrase(f, "not only")) &&
        (containsPhrase(f, "ma anche") || containsPhrase(f, "but also"))) {
        r.kind = NegKind::Exceptive;
        r.negated = false;
        r.markerCount = 1;
        r.markers.push_back(containsPhrase(f, "non solo") ? "non solo"
                                                          : "not only");
        r.strength = 0.0;
        return r;
    }

    std::vector<bool> consumed(f.size(), false);
    std::size_t firstPos = std::string::npos;
    int plainCount = 0;     // non / not / never / n-words EN
    int concordCount = 0;   // IT n-words
    bool hasNon = false;
    double maxStrength = 0.0;
    for (const auto& d : kMarkers) {
        std::string phrase = d.phrase;
        std::size_t from = 0;
        while (true) {
            std::size_t p = findPhraseFrom(f, phrase, from);
            if (p == std::string::npos) break;
            from = p + phrase.size();
            bool freeSpan = true;
            for (std::size_t i = p; i < p + phrase.size(); ++i)
                if (consumed[i]) freeSpan = false;
            if (!freeSpan) continue;
            for (std::size_t i = p; i < p + phrase.size(); ++i)
                consumed[i] = true;
            r.markers.push_back(phrase);
            if (firstPos == std::string::npos || p < firstPos) firstPos = p;
            maxStrength = std::max(maxStrength, d.strength);
            if (d.concordItem) ++concordCount;
            else ++plainCount;
            if (phrase == "non") hasNon = true;
        }
    }
    // Contracted n't ("don't", "isn't", "can't").
    std::size_t nt = f.find("n't");
    if (nt != std::string::npos) {
        r.markers.push_back("n't");
        ++plainCount;
        maxStrength = std::max(maxStrength, 0.9);
        std::size_t wordStart = nt;
        while (wordStart > 0 &&
               std::isalnum(static_cast<unsigned char>(f[wordStart - 1])))
            --wordStart;
        if (firstPos == std::string::npos || wordStart < firstPos)
            firstPos = wordStart;
    }

    bool privative = containsPhrase(f, "senza") ||
                     containsPhrase(f, "without");
    r.markerCount = static_cast<int>(r.markers.size()) + (privative ? 1 : 0);
    if (r.markers.empty() && !privative) return r;
    if (privative) r.markers.push_back(containsPhrase(f, "senza")
                                           ? "senza" : "without");

    if (firstPos != std::string::npos) {
        std::string scope = trim(f.substr(firstPos));
        while (!scope.empty() &&
               (scope.back() == '.' || scope.back() == '!' ||
                scope.back() == '?'))
            scope.pop_back();
        r.scopeText = trim(scope);
    }

    // Litotes: negating a negative evaluation weakens, not flips
    // hard: "non male", "non e' male", "mica male", "not bad".
    bool litotes = containsPhrase(f, "non male") ||
                   containsPhrase(f, "non e male") ||
                   containsPhrase(f, "mica male") ||
                   containsPhrase(f, "not bad") ||
                   containsPhrase(f, "non brutto") ||
                   containsPhrase(f, "not uncommon");

    if (litotes) {
        r.kind = NegKind::Litotes;
        r.negated = false;
        r.strength = 0.35;
    } else if (plainCount >= 2 && !hasNon) {
        // EN "not never / don't know nothing": non-standard double
        // negation; reading is emphatic-negative in speech but
        // formally ambiguous -- flag via scopeAmbiguous below.
        r.kind = NegKind::DoubleNegation;
        r.negated = true;
        r.strength = maxStrength;
        r.scopeAmbiguous = true;
    } else if (hasNon && plainCount >= 2) {
        // IT "non e' vero che non ..." two plain "non": cancels.
        r.kind = NegKind::DoubleNegation;
        r.negated = false;
        r.strength = 0.5;
    } else if (hasNon && concordCount >= 1) {
        r.kind = NegKind::NegativeConcord;
        r.negated = true;
        r.strength = maxStrength;
    } else if (r.markers.size() == 1 && privative &&
               plainCount == 0 && concordCount == 0) {
        r.kind = NegKind::Privative;
        r.negated = true;
        r.strength = 0.8;
        std::size_t p = findPhraseFrom(f, r.markers[0], 0);
        if (p != std::string::npos) r.scopeText = trim(f.substr(p));
    } else {
        r.kind = NegKind::Plain;
        r.negated = true;
        r.strength = maxStrength;
    }
    if (privative && r.kind == NegKind::Plain && plainCount == 0 &&
        concordCount == 0) {
        r.kind = NegKind::Privative;
        r.strength = 0.8;
    }

    // Scope ambiguity: negation interacting with a universal, a
    // modal, or a causal clause ("non lo faccio perche' ..." can
    // deny the act or only the reason).
    if (r.negated) {
        bool universal = containsPhrase(f, "tutti") ||
                         containsPhrase(f, "tutte") ||
                         containsPhrase(f, "ogni") ||
                         containsPhrase(f, "all") ||
                         containsPhrase(f, "every");
        bool modal = containsPhrase(f, "devi") || containsPhrase(f, "deve") ||
                     containsPhrase(f, "must") ||
                     containsPhrase(f, "puoi") || containsPhrase(f, "can");
        bool causal = containsPhrase(f, "perche") ||
                      containsPhrase(f, "because");
        if (universal || modal || causal) r.scopeAmbiguous = true;
    }
    r.strength = clamp01(r.strength);
    return r;
}

}  // namespace lumen::converse11
