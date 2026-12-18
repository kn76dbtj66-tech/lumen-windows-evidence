// converse25: secondary-predicate small clauses.
// Resultative clauses converse24, agency converse19,
// colour naming converse14, degree converse13.
#include "lumen/converse25/converse25.hpp"

#include <utility>

namespace lumen::converse25 {

namespace {

template <std::size_t N>
bool inListS(const std::string& w, const char* const (&list)[N]) {
    for (const char* x : list) if (w == x) return true;
    return false;
}

// Concrete maintained/resulting states and colours.
const char* const kConcrete[] = {
    "acceso","accesa","accesi","spento","spenta","spenti","on","off",
    "rosso","rossa","blu","verde","giallo","gialla","bianco","bianca",
    "nero","nera","viola","arancione","rosa","red","blue","green",
    "yellow","white","black","purple","orange","pink","aperto",
    "chiuso","open","closed","fermo","still",
};
// Evaluative predicates stating no state/colour/level.
const char* const kVague[] = {
    "bello","bella","belli","bene","buono","buona","carino","carina",
    "nice","good","pretty","beautiful","bright","luminoso","luminosa",
    "forte","soft","dolce","alto","alta","basso","bassa","high","low",
    "giusto","giusta","right","perfetto","perfect","ok","okay",
};
// Bare infinitives after "make it": causative, not claimed.
const char* const kBareInf[] = {
    "flash","flicker","move","sing","play","shine","work","happen",
    "lampeggiare","muovere","cantare","suonare",
};

int severity(SmallKind k) {
    switch (k) {
        case SmallKind::ConflictPredicate: return 6;
        case SmallKind::VaguePredicate: return 5;
        case SmallKind::SmallStatement: return 4;
        case SmallKind::MissingPredicate: return 3;
        case SmallKind::MakeResult: return 2;
        case SmallKind::KeepState: return 1;
        case SmallKind::None: return 0;
    }
    return 0;
}

}  // namespace

SmallReport analyzeSmallClause(const std::string& text) {
    SmallReport r;
    std::string folded = foldText(text);
    std::string trimmed = trim(folded);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    if (!trimmed.empty() && trimmed.back() == '?') return r;
    // Resultative clause ("make it so bright that...") is
    // converse24, not a bare secondary predicate.
    if (containsPhrase(folded, "so bright that") ||
        containsPhrase(folded, "cosi tanto che") ||
        containsPhrase(folded, "tanto da"))
        return r;

    // Matrix forms. Keep/leave maintain a state; make/render/
    // turn+colour produce one. First-person forms report.
    bool keepMatrix =
        containsPhrase(folded, "tienilo") ||
        containsPhrase(folded, "tienila") ||
        containsPhrase(folded, "lascialo") ||
        containsPhrase(folded, "lasciala") ||
        containsPhrase(folded, "tieni il") ||
        containsPhrase(folded, "tieni la") ||
        containsPhrase(folded, "lascia il") ||
        containsPhrase(folded, "lascia la") ||
        containsPhrase(folded, "keep it") ||
        containsPhrase(folded, "keep the") ||
        containsPhrase(folded, "leave it") ||
        containsPhrase(folded, "leave the") ||
        containsPhrase(folded, "hold it");
    bool makeMatrix =
        containsPhrase(folded, "rendilo") ||
        containsPhrase(folded, "rendila") ||
        containsPhrase(folded, "rendi il") ||
        containsPhrase(folded, "rendi la") ||
        containsPhrase(folded, "fallo diventare") ||
        containsPhrase(folded, "falla diventare") ||
        containsPhrase(folded, "fai diventare") ||
        containsPhrase(folded, "make it") ||
        containsPhrase(folded, "make the");
    // "turn it red/blue": result colour, but "turn it on/off"
    // is a plain phrasal imperative and is not claimed.
    bool turnColour = false;
    for (std::size_t i = 0; i + 2 < words.size(); ++i)
        if (words[i] == "turn" && words[i + 1] == "it" &&
            inListS(words[i + 2], kConcrete) &&
            words[i + 2] != "on" && words[i + 2] != "off")
            turnColour = true;
    if (turnColour) makeMatrix = true;
    bool statementMatrix =
        containsPhrase(folded, "tengo il") ||
        containsPhrase(folded, "tengo la") ||
        containsPhrase(folded, "lascio il") ||
        containsPhrase(folded, "lascio la") ||
        containsPhrase(folded, "rendo il") ||
        containsPhrase(folded, "rendo la") ||
        containsPhrase(folded, "i keep it") ||
        containsPhrase(folded, "i leave it") ||
        containsPhrase(folded, "we keep it");
    if (!keepMatrix && !makeMatrix && !statementMatrix) return r;

    // Causative "make it flash": bare infinitive, not claimed.
    for (std::size_t i = 0; i + 2 < words.size(); ++i)
        if (words[i] == "make" && words[i + 1] == "it" &&
            inListS(words[i + 2], kBareInf))
            return r;

    std::vector<std::string> concrete, vague;
    for (const std::string& w : words) {
        if (inListS(w, kConcrete)) concrete.push_back(w);
        else if (inListS(w, kVague)) vague.push_back(w);
    }
    bool hasOn = false, hasOff = false;
    for (const std::string& w : words) {
        if (w == "acceso" || w == "accesa" || w == "on") hasOn = true;
        if (w == "spento" || w == "spenta" || w == "off") hasOff = true;
    }
    bool onOff = hasOn && hasOff;
    bool anchor = numericAnchor(folded).has_value();
    bool trailingComma = !trimmed.empty() && trimmed.back() == ',';

    auto add = [&](SmallKind kind, const std::string& form,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        SmallFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    std::string form = !concrete.empty() ? concrete[0]
                       : !vague.empty() ? vague[0] : "";
    if (onOff && (keepMatrix || makeMatrix)) {
        add(SmallKind::ConflictPredicate, "acceso/spento",
            {"state on", "state off"}, false, true);
    } else if (statementMatrix) {
        // First-person report wins over the embedded keep/leave
        // form ("I keep it on" contains "keep it").
        add(SmallKind::SmallStatement, form,
            {"maintained state reported", "no instruction"},
            false, false);
        r.withhold = true;
    } else if (!concrete.empty()) {
        add(makeMatrix ? SmallKind::MakeResult : SmallKind::KeepState,
            form, {"stated state or colour"}, true, false);
    } else if (!vague.empty()) {
        if (anchor) {
            add(makeMatrix ? SmallKind::MakeResult
                           : SmallKind::KeepState,
                form, {"level settled by numeric anchor"}, true, false);
        } else {
            add(SmallKind::VaguePredicate, form,
                {"evaluative predicate", "no state stated"},
                false, true);
        }
    } else if (makeMatrix && trailingComma) {
        // "rendilo, / make it,": predicate still missing.
        add(SmallKind::MissingPredicate, "rendilo/make it",
            {"result predicate still missing"}, false, false);
        r.delay = true;
    } else if (makeMatrix) {
        // "rendilo subito / make it now": no predicate at all.
        add(SmallKind::VaguePredicate, "rendilo/make it",
            {"no result predicate stated"}, false, true);
    } else {
        // Keep/leave with no predicate ("tienilo") is a plain
        // imperative for earlier layers, not claimed here.
        return r;
    }

    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "small clause: which state, or on vs off?"
        : r.delay ? "small clause: result predicate awaited"
        : r.withhold ? "small-clause statement, no instruction stated"
                     : "small clause settled by stated state";
    return r;
}

}  // namespace lumen::converse25
