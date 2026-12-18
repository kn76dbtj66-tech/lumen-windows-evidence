// converse24: correlative comparatives. A single
// comparative/equative is converse11, "piu' o meno"
// approximation converse13, degree thresholds converse13.
#include "lumen/converse24/converse24.hpp"

#include <cctype>
#include <utility>

namespace lumen::converse24 {
namespace {

bool inList(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    return inList(w, list, N);
}

// Second-person directive forms that head a correlative
// instruction ("piu' alzi..., piu' illumina...").
const char* const kDirective2nd[] = {
    "alzi", "abbassi", "aumenti", "diminuisci", "accendi", "spegni",
    "raise", "lower", "increase", "decrease", "turn", "dim",
};
const char* const kUp[] = {"alzi", "alza", "raise", "increase", "aumenti"};
const char* const kDown[] = {
    "abbassi", "abbassa", "lower", "decrease", "diminuisci",
};
// EN correlative heads: the more/less/brighter/...
const char* const kEnComp[] = {
    "more", "less", "brighter", "dimmer", "louder", "quieter",
    "higher", "lower", "stronger", "weaker", "faster", "slower",
};
const char* const kCopula[] = {
    "e", "e'", "era", "erano", "sono", "is", "are", "was", "were",
};

int severity(CorrKind k) {
    switch (k) {
        case CorrKind::CorrelativeConflict: return 4;
        case CorrKind::CorrelativeDirective: return 3;
        case CorrKind::CorrelativeStatement: return 2;
        case CorrKind::CorrelativeFragment: return 1;
        case CorrKind::None: return 0;
    }
    return 0;
}

// Count stated numeric anchors (articles excluded, as in
// numericAnchor): two anchors state a correlative range.
int countAnchors(const std::vector<std::string>& words) {
    int n = 0;
    for (std::string w : words) {
        while (!w.empty() && (w.back() == '%' || w.back() == '.'))
            w.pop_back();
        if (w.empty() || w == "un" || w == "una" || w == "uno" ||
            w == "one")
            continue;
        if (parseWordNumber(w)) { ++n; continue; }
        bool digits = false, sep = false, ok = true;
        for (char c : w) {
            if (std::isdigit(static_cast<unsigned char>(c))) digits = true;
            else if ((c == '.' || c == ',') && !sep) sep = true;
            else { ok = false; break; }
        }
        if (ok && digits && sep) ++n;
    }
    return n;
}

}  // namespace

CorrReport analyzeCorrelative(const std::string& text) {
    CorrReport r;
    std::string folded = foldText(text);
    std::string trimmed = trim(folded);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    // "piu' o meno" is approximation (converse13), never a
    // correlative half.
    bool approx = containsPhrase(folded, "piu o meno") ||
                  containsPhrase(folded, "more or less");

    int piuMeno = 0;      // IT correlative heads piu'/meno
    int enHeads = 0;      // EN "the + comparative" heads
    bool directive = hasImperativeVerb(folded);
    bool copula = false, up = false, down = false;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        if ((w == "piu" || w == "meno") && !approx) ++piuMeno;
        if (w == "the" && i + 1 < words.size() &&
            inList(words[i + 1], kEnComp))
            ++enHeads;
        if (inList(w, kDirective2nd)) directive = true;
        if (inList(w, kCopula)) copula = true;
        if (inList(w, kUp)) up = true;
        if (inList(w, kDown)) down = true;
    }
    bool itPair = piuMeno >= 2;
    bool enPair = enHeads >= 2;
    bool singleHalf = (piuMeno == 1 && words[0] == "piu") ||
                      (enHeads == 1 && words[0] == "the");
    bool trailingOpen = !trimmed.empty() &&
        (trimmed.back() == ',' ||
         (trimmed.size() >= 3 &&
          trimmed.compare(trimmed.size() - 3, 3, "...") == 0));
    if (!itPair && !enPair && !(singleHalf && trailingOpen))
        return r;

    std::string form = itPair ? "piu ... piu"
                       : enPair ? "the more ... the more"
                                : words[0] + " ...";
    auto add = [&](CorrKind kind, std::vector<std::string> readings,
                   bool resolved, bool ambiguous) {
        CorrFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    if (!itPair && !enPair) {
        add(CorrKind::CorrelativeFragment,
            {"awaiting second half"}, false, false);
        r.delay = true;
    } else if (up && down && directive) {
        // "piu' alzi, piu' abbassi": same fixture driven both
        // ways by one proportion; no anchor settles that.
        add(CorrKind::CorrelativeConflict,
            {"proportion drives fixture up and down"}, false, true);
    } else if (directive) {
        if (countAnchors(words) >= 2)
            add(CorrKind::CorrelativeDirective,
                {"proportion with stated range"}, true, false);
        else
            add(CorrKind::CorrelativeDirective,
                {"proportion stated", "mapping and endpoints unstated"},
                false, true);
    } else {
        (void)copula;
        add(CorrKind::CorrelativeStatement,
            {"description of a proportion"}, false, false);
        r.withhold = true;
    }

    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "correlative: proportion stated, mapping or direction?"
        : r.delay ? "correlative fragment awaiting its second half"
        : r.withhold ? "correlative statement, no instruction stated"
                     : "correlative settled by stated range";
    return r;
}

}  // namespace lumen::converse24
