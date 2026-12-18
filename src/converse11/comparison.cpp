// converse11: comparison & degree. An elliptical comparative has
// no standard of comparison; it is flagged for a reference, never
// silently resolved against an invented baseline.
#include "lumen/converse11/converse11.hpp"

#include <algorithm>
#include <cctype>

namespace lumen::converse11 {
namespace {

std::string stripPunct(std::string w) {
    while (!w.empty() && std::ispunct(static_cast<unsigned char>(w.back())))
        w.pop_back();
    while (!w.empty() && std::ispunct(static_cast<unsigned char>(w.front())))
        w.erase(w.begin());
    return w;
}

bool isArticle(const std::string& w) {
    return w == "il" || w == "lo" || w == "la" || w == "i" || w == "gli" ||
           w == "le" || w == "the" || w == "un" || w == "una" ||
           w == "uno" || w == "a" || w == "an";
}

// Irregular comparatives/superlatives that must not take piu'/more.
bool irregular(const std::string& w) {
    return w == "migliore" || w == "peggiore" || w == "maggiore" ||
           w == "minore" || w == "better" || w == "worse" ||
           w == "best" || w == "worst";
}

std::string joinFrom(const std::vector<std::string>& w, std::size_t i) {
    std::string out;
    for (; i < w.size(); ++i) {
        if (!out.empty()) out += ' ';
        out += w[i];
    }
    while (!out.empty() && std::ispunct(static_cast<unsigned char>(out.back())))
        out.pop_back();
    return trim(out);
}

}  // namespace

ComparisonReport analyzeComparisons(const std::string& text) {
    ComparisonReport r;
    std::string f = foldText(trim(text));
    if (f.empty()) return r;
    auto raw = splitWords(f);
    std::vector<std::string> w;
    for (auto& x : raw) w.push_back(stripPunct(x));
    auto at = [&](std::size_t i) -> std::string {
        return i < w.size() ? w[i] : std::string();
    };

    for (std::size_t i = 0; i < w.size(); ++i) {
        const std::string& tok = w[i];

        // --- IT piu'/meno + attribute [+ di/che + standard]
        // --- EN more/less + attribute [+ than + standard]
        if (tok == "piu" || tok == "meno" || tok == "more" ||
            tok == "less" || tok == "fewer") {
            CompExpr e;
            e.direction = (tok == "piu" || tok == "more") ? 1 : -1;
            // Superlative: article immediately before piu'/most.
            bool superlative = i > 0 && isArticle(w[i - 1]) &&
                               (tok == "piu" || tok == "meno");
            e.kind = superlative ? CompKind::Superlative
                                 : CompKind::Comparative;
            // Progressive / intensifiers look backwards.
            if (i > 0 && (w[i - 1] == "sempre" || w[i - 1] == "molto" ||
                          w[i - 1] == "much" || w[i - 1] == "far"))
                e.intensifier = 1.5;
            if (i > 0 && (w[i - 1] == "poco" || w[i - 1] == "leggermente" ||
                          w[i - 1] == "slightly" || w[i - 1] == "bit"))
                e.intensifier = 0.5;
            if (i > 0 && w[i - 1] == "sempre") e.progressive = true;
            if (containsPhrase(f, "more and more") ||
                containsPhrase(f, "sempre piu"))
                e.progressive = true;
            std::size_t j = i + 1;
            if (j < w.size() && !isArticle(w[j]) && w[j] != "di" &&
                w[j] != "che" && w[j] != "than") {
                e.attribute = w[j];
                ++j;
            }
            if (irregular(e.attribute)) e.malformed = true;
            if (j < w.size() &&
                (w[j] == "di" || w[j] == "che" || w[j] == "than" ||
                 w[j] == "del" || w[j] == "della" || w[j] == "dei"))
                e.standard = joinFrom(w, j + 1);
            // "piu' di 50" is a quantity bound, not a comparison of
            // an attribute: attribute is numeric -> drop.
            if (!e.attribute.empty() && parseWordNumber(e.attribute) &&
                e.standard.empty())
                continue;
            // "piu' di tre" (bound) and "more and more" (progressive
            // scaffolding) are not attribute comparisons.
            if (e.attribute.empty() && !e.standard.empty()) {
                auto sw = splitWords(e.standard);
                if (!sw.empty() && parseWordNumber(sw[0])) continue;
            }
            if (e.attribute == "and" || e.attribute == "e") continue;
            r.items.push_back(e);
            continue;
        }

        // --- EN -er than / -est (brighter than, the brightest)
        if (tok.size() > 3 && tok.compare(tok.size() - 2, 2, "er") == 0 &&
            at(i + 1) == "than") {
            CompExpr e;
            e.kind = CompKind::Comparative;
            e.direction = 1;
            e.attribute = tok;
            e.standard = joinFrom(w, i + 2);
            r.items.push_back(e);
            continue;
        }
        if (tok.size() > 4 && tok.compare(tok.size() - 3, 3, "est") == 0 &&
            i > 0 && w[i - 1] == "the") {
            CompExpr e;
            e.kind = CompKind::Superlative;
            e.direction = 1;
            e.attribute = tok;
            r.items.push_back(e);
            continue;
        }
        if ((tok == "best" || tok == "worst" || tok == "migliore" ||
             tok == "peggiore") &&
            i > 0 && isArticle(w[i - 1])) {
            CompExpr e;
            e.kind = CompKind::Superlative;
            e.direction = (tok == "best" || tok == "migliore") ? 1 : -1;
            e.attribute = tok;
            r.items.push_back(e);
            continue;
        }
        if (tok == "most" && i > 0 && w[i - 1] == "the") {
            CompExpr e;
            e.kind = CompKind::Superlative;
            e.direction = 1;
            e.attribute = at(i + 1);
            r.items.push_back(e);
            continue;
        }

        // --- Equative: tanto/cosi' X quanto/come, as X as
        if ((tok == "tanto" || tok == "cosi" || tok == "as") &&
            i + 2 < w.size()) {
            std::string closer = w[i + 2];
            bool ok = (tok == "tanto" && closer == "quanto") ||
                      (tok == "cosi" && closer == "come") ||
                      (tok == "as" && closer == "as");
            if (ok) {
                CompExpr e;
                e.kind = CompKind::Equative;
                e.direction = 0;
                e.attribute = w[i + 1];
                e.standard = joinFrom(w, i + 3);
                r.items.push_back(e);
                i += 2;
                continue;
            }
        }

        // --- Excess / sufficiency: troppo, abbastanza, too, enough
        if (tok == "troppo" || tok == "too") {
            CompExpr e;
            e.kind = CompKind::Excess;
            e.attribute = at(i + 1);
            if (isArticle(e.attribute)) e.attribute = at(i + 2);
            r.items.push_back(e);
            continue;
        }
        if (tok == "abbastanza" || tok == "enough") {
            CompExpr e;
            e.kind = CompKind::Sufficiency;
            // IT: abbastanza luminoso; EN: bright enough (look back).
            e.attribute = tok == "abbastanza" ? at(i + 1)
                                              : (i > 0 ? w[i - 1] : "");
            r.items.push_back(e);
            continue;
        }
    }

    for (auto& e : r.items) {
        if (e.kind == CompKind::Comparative && e.standard.empty()) {
            r.elliptical = true;
            r.needsReference = true;
        }
    }
    return r;
}

}  // namespace lumen::converse11
