// converse13: focus particles (solo / anche / perfino /
// neppure). Exclusivity decides whether every other fixture is
// implicitly excluded; scope decides what "only" even applies to.
#include "lumen/converse13/converse13.hpp"

#include <cctype>
#include <set>

namespace lumen::converse13 {
namespace {

std::string stripPunct(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '\'')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())))
        t.erase(t.begin());
    return t;
}
bool isVerbish(const std::string& t) {
    static const std::set<std::string> k = {
        "accendere","accendi","spegnere","spegni","alzare","alza",
        "abbassare","abbassa","mettere","metti","fare","fai",
        "turn","raise","lower","dim","set","put","switch","fade",
        "bring","take","make","do","go","spostare","sposta",
        "cambiare","cambia","muovere","muovi","aprire","chiudere"};
    if (k.count(t)) return true;
    // Italian infinitives after solo/only scope over the action.
    return t.size() > 4 &&
           (t.rfind("are") == t.size() - 3 ||
            t.rfind("ere") == t.size() - 3 ||
            t.rfind("ire") == t.size() - 3);
}
bool isArticle(const std::string& t) {
    static const std::set<std::string> k = {
        "il","lo","la","i","gli","le","l'","the","un","una","uno","a","an"};
    return k.count(t) != 0;
}
// Constituent after token i: up to 3 content words, stopping at
// a preposition/conjunction that starts a new constituent.
std::string constituentAfter(const std::vector<std::string>& w,
                             std::size_t i) {
    static const std::set<std::string> kStop = {
        "a","al","alla","di","da","in","su","per","con","e","o","ma",
        "che","to","at","on","for","with","and","or","but","please",
        "perche'","perche","quando","se"};
    std::string out;
    int taken = 0;
    for (std::size_t j = i + 1; j < w.size() && taken < 3; ++j) {
        std::string t = stripPunct(w[j]);
        if (t.empty()) continue;
        if (taken > 0 && kStop.count(t)) break;
        if (!out.empty()) out += " ";
        out += t;
        if (!isArticle(t)) ++taken;
    }
    return out;
}

}  // namespace

FocusReport analyzeFocus(const std::string& text, double stakes) {
    FocusReport r;
    std::string f = foldText(text);
    auto raw = splitWords(f);
    std::vector<std::string> w;
    for (auto& t : raw) w.push_back(stripPunct(t));
    auto& m = r.markers;

    // "non solo... ma anche" is additive, never exclusive.
    bool notOnly = containsPhrase(f, "non solo") ||
                   containsPhrase(f, "not only");

    std::size_t focusPos = w.size();
    for (std::size_t i = 0; i < w.size(); ++i) {
        const std::string& t = w[i];
        std::string prev = i > 0 ? w[i - 1] : "";
        if ((t == "solo" || t == "soltanto" || t == "solamente" ||
             t == "only" || t == "merely" || t == "just") && !notOnly) {
            // "da solo" = alone; "un solo wash" = a single wash;
            // "just" as recent-past ("just finished") is aspect.
            if (prev == "da" || prev == "un" || prev == "una" ||
                prev == "uno" || prev == "a" || prev == "an" ||
                prev == "one")
                continue;
            if (t == "just" &&
                !(i + 1 < w.size() && isArticle(w[i + 1])))
                continue;
            r.exclusive = true;
            m.push_back(t);
            if (focusPos == w.size()) focusPos = i;
            // Particle directly before a verb scopes over the
            // whole action: "voglio solo accendere il wash".
            if (i + 1 < w.size() && isVerbish(w[i + 1]))
                r.scopeAmbiguous = true;
        } else if (t == "anche" || t == "also" || t == "too" ||
                   t == "pure") {
            // "pure" as adjective (pure white) is not additive.
            if (t == "pure" && i + 1 < w.size() &&
                (w[i + 1] == "white" || w[i + 1] == "bianco" ||
                 w[i + 1] == "bianca"))
                continue;
            r.additive = true;
            m.push_back(t);
            if (focusPos == w.size()) focusPos = i;
        } else if (t == "perfino" || t == "addirittura" ||
                   t == "persino" || t == "even") {
            if (prev == "not" || prev == "non") continue;  // below
            r.scalar = true;
            r.additive = true;
            m.push_back(t);
            if (focusPos == w.size()) focusPos = i;
        } else if (t == "neppure" || t == "nemmeno" ||
                   t == "neanche" ||
                   (t == "even" && (prev == "not" || prev == "non"))) {
            r.negated = true;
            r.scalar = true;
            m.push_back(t);
            if (focusPos == w.size()) focusPos = i;
        }
    }
    if (notOnly) {
        r.exclusive = false;
        r.additive = true;
        m.push_back("non solo... ma anche");
        // Focused constituent follows "ma anche" when present.
        for (std::size_t i = 0; i + 1 < w.size(); ++i)
            if (w[i] == "ma" && w[i + 1] == "anche") focusPos = i + 1;
    }

    if (focusPos < w.size()) r.focused = constituentAfter(w, focusPos);

    r.conflicting = r.exclusive && r.additive && !notOnly;
    r.needsClarification =
        r.conflicting || (r.scopeAmbiguous && clamp01(stakes) >= 0.5);

    if (r.negated) r.kind = FocusKind::NegativeAdditive;
    else if (r.exclusive) r.kind = FocusKind::Exclusive;
    else if (r.scalar) r.kind = FocusKind::ScalarEven;
    else if (r.additive) r.kind = FocusKind::Additive;
    return r;
}

}  // namespace lumen::converse13
