// converse14: ellipsis / fragments (dropped verb or object).
#include "lumen/converse14/converse14.hpp"

#include <algorithm>

namespace lumen::converse14 {
namespace {

const char* kVerbs[] = {
    "accendi","spegni","alza","abbassa","metti","porta","cambia","muovi",
    "gira","apri","chiudi","lascia","tieni","mostra","salva","cancella",
    "ferma","avvia","aumenta","diminuisci","imposta","seleziona",
    "turn","dim","raise","lower","move","set","change","open","close",
    "start","stop","select","save",
};

bool hasVerb(const std::vector<std::string>& words) {
    for (const std::string& w : words)
        for (const char* v : kVerbs) {
            std::string verb = v;
            // enclitic forms (accendilo) still count as a verb
            if (w == verb ||
                (w.size() > verb.size() && w.rfind(verb, 0) == 0 &&
                 w.size() - verb.size() <= 3))
                return true;
        }
    return false;
}

bool startsWith(const std::string& s, const std::string& p) {
    return s.rfind(p, 0) == 0;
}

}  // namespace

EllipsisReport analyzeEllipsis(const std::string& text,
                               const std::string& priorVerb,
                               const std::string& priorObject) {
    EllipsisReport r;
    std::string f = trim(foldText(text));
    // strip trailing sentence punctuation for shape checks
    while (!f.empty() && (f.back() == '?' || f.back() == '!' ||
                          f.back() == '.'))
        f.pop_back();
    f = trim(f);
    auto words = splitWords(f);
    if (words.empty()) { r.confidence = 1.0; return r; }

    bool verb = hasVerb(words);

    // Gapping: two clauses, second has no verb of its own
    // ("il wash al 50, lo spot al 80" / "accendi il wash, lo spot no").
    std::size_t comma = f.find(',');
    if (comma != std::string::npos) {
        std::string second = trim(f.substr(comma + 1));
        auto secondWords = splitWords(second);
        if (!secondWords.empty() && !hasVerb(secondWords) &&
            secondWords.size() >= 2 &&
            !startsWith(second, "poi") && !startsWith(second, "e poi")) {
            r.kind = EllKind::Gapping;
            r.fragment = second;
            r.reason = "second clause drops the verb (gapping)";
        }
    }
    if (r.kind == EllKind::None && !verb) {
        // Fragment openers: "e il blu", "anche quello", "pure lo spot"
        if (startsWith(f, "e ") || startsWith(f, "anche ") ||
            startsWith(f, "pure ") || startsWith(f, "and ") ||
            startsWith(f, "also ")) {
            r.kind = EllKind::Fragment;
            r.fragment = f;
            r.reason = "coordinated fragment with dropped verb";
        } else if (words.size() <= 4) {
            // Bare answer / noun phrase: "il blu", "al 50%", "quello"
            r.kind = EllKind::AnswerFragment;
            r.fragment = f;
            r.reason = "bare phrase, verb dropped";
        }
    }
    if (r.kind == EllKind::None) { r.confidence = 1.0; return r; }

    std::string pv = trim(foldText(priorVerb));
    std::string po = trim(foldText(priorObject));
    if (pv.empty() && po.empty()) {
        r.needsContext = true;
        r.needsClarification = true;
        r.confidence = 0.35;
        r.reason += "; no prior verb/object supplied to recover from";
        return r;
    }
    r.recoveredVerb = pv;
    r.recoveredObject = po;
    if (!pv.empty()) {
        r.recovered = pv + " " + r.fragment;
        r.confidence = r.kind == EllKind::Gapping ? 0.7 : 0.8;
    } else {
        // Only an object is known: we know WHAT, not what to do.
        r.ambiguous = true;
        r.needsClarification = true;
        r.confidence = 0.45;
        r.reason += "; object known but action is not";
    }
    return r;
}

}  // namespace lumen::converse14
