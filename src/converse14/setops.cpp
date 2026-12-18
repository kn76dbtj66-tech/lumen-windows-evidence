// converse14: set operations over a labelled universe + aggregate.
#include "lumen/converse14/converse14.hpp"

#include <algorithm>
#include <set>

namespace lumen::converse14 {
namespace {

bool anyPhrase(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (containsPhrase(f, p)) return true;
    return false;
}

// Category/colour vocabulary that can name a subset of the universe.
const char* kTerms[] = {
    "wash","spot","beam","par","strobo","strobe","laser","blinder",
    "luce","luci","fixture","gruppo",
    "rosso","rossi","blu","verde","verdi","giallo","gialli","viola",
    "bianco","bianchi","rosa","ciano","magenta","arancione",
    "red","green","yellow","white","pink","cyan","orange",
};

std::vector<std::string> termsIn(const std::string& folded) {
    std::vector<std::string> out;
    for (const char* t : kTerms)
        if (containsPhrase(folded, t) &&
            std::find(out.begin(), out.end(), t) == out.end())
            out.push_back(t);
    return out;
}

bool labelMatches(const std::string& foldedLabel, const std::string& term) {
    return containsPhrase(foldedLabel, term);
}

}  // namespace

SetReport analyzeSetOp(const std::string& text,
                       const std::vector<std::string>& universe) {
    SetReport r;
    std::string f = foldText(text);

    std::string includePart = f, excludePart;
    bool complementCue = false;

    auto splitAt = [&](const std::string& marker) -> bool {
        std::size_t pos = f.find(marker);
        if (pos == std::string::npos) return false;
        includePart = f.substr(0, pos);
        excludePart = f.substr(pos + marker.size());
        return true;
    };

    if (anyPhrase(f, {"tutti tranne","tutte tranne","tutto tranne",
                      "all except","everything except","eccetto",
                      "tranne","except"})) {
        r.kind = SetOpKind::Complement;
        complementCue = true;
        if (!splitAt("tranne") && !splitAt("eccetto") &&
            !splitAt("except")) {
            excludePart = f;
        }
        // "tutti tranne il wash": included side is the whole universe
        includePart.clear();
    } else if (anyPhrase(f, {"ma non","but not","senza"})) {
        r.kind = SetOpKind::Difference;
        if (!splitAt("ma non") && !splitAt("but not"))
            splitAt("senza");
    } else if ((containsPhrase(f, "ne") &&
                (f.find(" ne ", 2) != std::string::npos ||
                 f.find(" ne' ", 2) != std::string::npos)) ||
               anyPhrase(f, {"neither","nor"})) {
        // "ne' wash ne' spot": complement of the union of both
        r.kind = SetOpKind::Complement;
        complementCue = true;
        includePart.clear();
        excludePart = f;
    } else if (anyPhrase(f, {"sia","both"}) &&
               (std::count(f.begin(), f.end(), ' ') >= 2)) {
        // "sia wash sia blu" / "both wash and blue": intersection,
        // but only when at least two terms are actually named.
        auto terms = termsIn(f);
        if (terms.size() >= 2) {
            r.kind = SetOpKind::Intersection;
            r.includedTerms = terms;
        }
    }
    if (r.kind == SetOpKind::None &&
        (containsPhrase(f, "o") || anyPhrase(f, {"oppure","either"}))) {
        auto terms = termsIn(f);
        // "o wash o spot" / "wash oppure spot": exclusive choice
        std::size_t firstO = f.find("o ");
        if (terms.size() >= 2 &&
            (anyPhrase(f, {"oppure","either"}) ||
             (firstO != std::string::npos &&
              f.find(" o ", firstO + 2) != std::string::npos))) {
            r.kind = SetOpKind::ExclusiveOr;
            r.includedTerms = terms;
            r.ambiguous = true;  // which side? caller must choose
            r.needsClarification = true;
            r.reason = "exclusive choice, side not chosen";
        }
    }
    if (r.kind == SetOpKind::None) {
        // Plain union needs an explicit "e/and" between two terms;
        // a single term is just a selection (converse13), not a set op.
        auto terms = termsIn(f);
        if (terms.size() >= 2 &&
            anyPhrase(f, {"e","and","insieme","together"})) {
            r.kind = SetOpKind::Union;
            r.includedTerms = terms;
        }
    }
    if (r.kind == SetOpKind::None) { r.confidence = 1.0; return r; }

    if (r.includedTerms.empty() && !includePart.empty())
        r.includedTerms = termsIn(includePart);
    if (!excludePart.empty()) r.excludedTerms = termsIn(excludePart);

    if (universe.empty()) {
        if (complementCue) {
            r.needsUniverse = true;
            r.needsClarification = true;
            r.reason = "complement needs the universe to subtract from";
            r.confidence = 0.45;
        } else {
            r.confidence = 0.8;
        }
        return r;
    }

    std::set<int> result;
    for (std::size_t i = 0; i < universe.size(); ++i) {
        std::string label = foldText(universe[i]);
        bool in = false;
        if (r.kind == SetOpKind::Complement) {
            in = true;
        } else if (r.kind == SetOpKind::Intersection) {
            in = !r.includedTerms.empty();
            for (const std::string& t : r.includedTerms)
                if (!labelMatches(label, t)) in = false;
        } else {
            for (const std::string& t : r.includedTerms)
                if (labelMatches(label, t)) in = true;
        }
        if (in) {
            for (const std::string& t : r.excludedTerms)
                if (labelMatches(label, t)) in = false;
        }
        if (in) result.insert(static_cast<int>(i) + 1);
    }
    r.resultIndices.assign(result.begin(), result.end());
    r.emptyResult = result.empty();
    if (r.emptyResult) {
        r.needsClarification = true;
        r.reason = "set operation selects nothing";
        r.confidence = 0.5;
    } else if (r.kind == SetOpKind::ExclusiveOr) {
        r.confidence = 0.55;  // indices = both sides, choice pending
    } else {
        r.confidence = 0.92;
    }
    return r;
}

Converse14Report assessConverse14(
    const std::string& text,
    const std::vector<Antecedent>& antecedents,
    const std::vector<std::string>& universe,
    std::optional<double> base) {
    Converse14Report r;
    r.anaphora = analyzeAnaphora(text, antecedents);
    r.ellipsis = analyzeEllipsis(text);
    r.color = analyzeColor(text);
    r.fraction = analyzeFraction(text, base);
    r.schedule = analyzeSchedule(text);
    r.setOp = analyzeSetOp(text, universe);
    auto add = [&](bool flag, const std::string& why) {
        if (flag) {
            r.needsClarification = true;
            if (!why.empty()) r.reasons.push_back(why);
        }
    };
    add(r.anaphora.needsClarification, r.anaphora.reason);
    // Ellipsis without context only gates when nothing else in the
    // utterance supplies a verb: a full command already has one, and
    // analyzeEllipsis returns None there, so this is safe as-is.
    add(r.ellipsis.needsClarification, r.ellipsis.reason);
    add(r.color.needsClarification, r.color.reason);
    add(r.fraction.needsClarification, r.fraction.reason);
    add(r.schedule.needsClarification, r.schedule.reason);
    add(r.setOp.needsClarification, r.setOp.reason);
    return r;
}

}  // namespace lumen::converse14
