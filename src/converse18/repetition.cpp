// converse18: intra-utterance repetition + aggregate
// ("vai vai" gates, "piano piano" is lexicalised, "il il" is
// disfluency, sole "no no" is withheld).
#include "lumen/converse18/converse18.hpp"

#include <cctype>
#include <vector>

namespace lumen::converse18 {
namespace {

struct Tok {
    std::string word;      // folded, punctuation stripped
    bool fragment = false; // raw token ended in '-' ("ac-")
};

std::vector<Tok> tokenize(const std::string& text) {
    std::vector<Tok> out;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() &&
               std::isspace(static_cast<unsigned char>(text[i]))) ++i;
        if (i >= text.size()) break;
        std::size_t j = i;
        while (j < text.size() &&
               !std::isspace(static_cast<unsigned char>(text[j]))) ++j;
        std::string raw = text.substr(i, j - i);
        i = j;
        Tok t;
        t.fragment = !raw.empty() && raw.back() == '-';
        std::string clean;
        for (char c : raw)
            if (std::isalnum(static_cast<unsigned char>(c)) ||
                static_cast<unsigned char>(c) >= 0x80 || c == '-' ||
                c == '\'')
                clean += c;
        while (!clean.empty() && clean.back() == '-') clean.pop_back();
        while (!clean.empty() && clean.front() == '-') clean.erase(0, 1);
        t.word = foldText(clean);
        if (!t.word.empty()) out.push_back(t);
    }
    return out;
}

template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    for (const char* x : list) if (w == x) return true;
    return false;
}

int severity(RepetitionKind k) {
    switch (k) {
        case RepetitionKind::Command: return 5;
        case RepetitionKind::Phrase: return 5;
        case RepetitionKind::Item: return 4;
        case RepetitionKind::Intensifier: return 4;
        case RepetitionKind::Refusal: return 3;
        case RepetitionKind::UrgentStop: return 3;
        case RepetitionKind::Lexicalised: return 1;
        case RepetitionKind::Disfluency: return 1;
        case RepetitionKind::Stutter: return 1;
        case RepetitionKind::None: return 0;
    }
    return 0;
}

bool countStated(const std::string& folded,
                 const std::vector<Tok>& toks) {
    static const char* kCues[] = {"una volta sola", "solo una volta",
                                  "just once", "twice", "thrice",
                                  "due volte", "tre volte",
                                  "quattro volte", "cinque volte",
                                  "two times", "three times"};
    for (const char* c : kCues)
        if (containsPhrase(folded, c)) return true;
    for (std::size_t i = 0; i < toks.size(); ++i) {
        const std::string& w = toks[i].word;
        if (w.size() == 2 && w[0] == 'x' &&
            std::isdigit(static_cast<unsigned char>(w[1])))
            return true;
        if ((w == "volte" || w == "times") && i > 0 &&
            parseWordNumber(toks[i - 1].word))
            return true;
    }
    return false;
}

}  // namespace

RepetitionReport analyzeRepetition(const std::string& text) {
    RepetitionReport r;
    const std::vector<Tok> toks = tokenize(text);
    if (toks.empty()) return r;
    const std::string folded = foldText(text);
    const bool counted = countStated(folded, toks);
    const auto anchor = numericAnchor(folded);
    std::vector<bool> consumed(toks.size(), false);

    auto push = [&](RepetitionFinding f) {
        if (f.ambiguous) r.ambiguous = true;
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        r.findings.push_back(f);
    };

    // Stutter fragments: "ac- accendi", "ac-ac-accendi". A fragment
    // is never a count and never an instruction of its own.
    for (std::size_t i = 0; i < toks.size(); ++i) {
        const std::string& w = toks[i].word;
        bool stutter = false;
        if (toks[i].fragment && i + 1 < toks.size() &&
            toks[i + 1].word.rfind(w, 0) == 0 && toks[i + 1].word != w)
            stutter = true;
        const std::size_t dash = w.find('-');
        if (dash != std::string::npos && dash > 0) {
            const std::string first = w.substr(0, dash);
            const std::string last = w.substr(w.rfind('-') + 1);
            if (last.size() > first.size() &&
                last.rfind(first, 0) == 0)
                stutter = true;
        }
        if (stutter) {
            RepetitionFinding f;
            f.form = w;
            f.kind = RepetitionKind::Stutter;
            f.count = 1;
            f.meaning = "fragment, not a count";
            f.resolved = true;
            push(f);
            consumed[i] = true;
        }
    }

    // Lexicalised reduplication phrases (non-adjacent forms).
    static const struct { const char* a; const char* b; const char* c;
                          const char* meaning; } kPhrases[] = {
        {"step", "by", "step", "gradually"},
        {"bit", "by", "bit", "gradually"},
        {"day", "by", "day", "gradually"},
        {"little", "by", "little", "gradually"},
        {"man", "mano", "", "gradually"},
    };
    for (std::size_t i = 0; i < toks.size(); ++i) {
        if (consumed[i]) continue;
        for (const auto& p : kPhrases) {
            const std::size_t len = p.c[0] ? 3 : 2;
            if (i + len > toks.size()) continue;
            if (toks[i].word == p.a && toks[i + 1].word == p.b &&
                (len == 2 || toks[i + 2].word == p.c)) {
                RepetitionFinding f;
                f.form = std::string(p.a) + " " + p.b +
                         (len == 3 ? std::string(" ") + p.c : "");
                f.kind = RepetitionKind::Lexicalised;
                f.count = static_cast<int>(len);
                f.meaning = p.meaning;
                f.resolved = true;
                push(f);
                for (std::size_t k = i; k < i + len; ++k) consumed[k] = true;
            }
        }
    }

    // Repeated two-token phrase: "a 50 a 50" -- restated or twice?
    for (std::size_t i = 0; i + 3 < toks.size(); ++i) {
        if (consumed[i] || consumed[i + 1] || consumed[i + 2] ||
            consumed[i + 3])
            continue;
        if (toks[i].word == toks[i + 2].word &&
            toks[i + 1].word == toks[i + 3].word &&
            toks[i].word != toks[i + 1].word) {
            RepetitionFinding f;
            f.form = toks[i].word + " " + toks[i + 1].word;
            f.kind = RepetitionKind::Phrase;
            f.count = 2;
            f.meaning = "restated or repeated";
            f.resolved = counted;
            f.ambiguous = !counted;
            push(f);
            for (std::size_t k = i; k < i + 4; ++k) consumed[k] = true;
            i += 3;
        }
    }

    static const char* kLexicalised[] = {"piano", "poco", "quasi", "ora",
                                         "via", "cosi", "passo", "pari"};
    static const char* kFunction[] = {"il", "lo", "la", "le", "gli", "un",
                                      "una", "uno", "di", "a", "da", "in",
                                      "con", "su", "per", "e", "o", "che",
                                      "the", "to", "of", "and", "or", "is",
                                      "it"};
    static const char* kIntensifier[] = {"molto", "tanto", "troppo",
                                         "very", "really", "forte"};
    static const char* kCommand[] = {
        "vai", "accendi", "spegni", "alza", "abbassa", "apri", "chiudi",
        "go", "up", "down", "on", "off", "premi", "gira", "muovi",
        "torna", "vieni", "aspetta", "guarda", "prova", "ripeti",
        "cambia", "metti", "togli", "turn", "raise", "lower", "open",
        "close", "push", "wait", "look"};

    // Adjacent equal-token runs.
    for (std::size_t i = 0; i < toks.size();) {
        if (consumed[i]) { ++i; continue; }
        std::size_t j = i + 1;
        while (j < toks.size() && !consumed[j] &&
               toks[j].word == toks[i].word)
            ++j;
        const int run = static_cast<int>(j - i);
        if (run >= 2) {
            const std::string& w = toks[i].word;
            const bool sole = run == static_cast<int>(toks.size());
            RepetitionFinding f;
            f.form = w;
            f.count = run;
            if (inList(w, kLexicalised)) {
                f.kind = RepetitionKind::Lexicalised;
                f.meaning = "fixed reduplication";
                f.resolved = true;
            } else if (w == "no" || w == "basta") {
                f.kind = RepetitionKind::Refusal;
                f.meaning = "emphatic refusal";
                f.resolved = true;
                if (sole) r.withhold = true;
            } else if (w == "stop" || w == "alt") {
                f.kind = RepetitionKind::UrgentStop;
                f.meaning = "emphasis on a stop, not a count";
                f.resolved = true;
                r.urgent = true;
            } else if (inList(w, kFunction)) {
                f.kind = RepetitionKind::Disfluency;
                f.meaning = "function-word repeat";
                f.resolved = true;
            } else if (inList(w, kIntensifier)) {
                f.kind = RepetitionKind::Intensifier;
                f.meaning = "intensified, no value stated";
                f.resolved = anchor.has_value();
                f.ambiguous = !f.resolved;
            } else if (inList(w, kCommand)) {
                f.kind = RepetitionKind::Command;
                f.meaning = "emphasis or count";
                f.resolved = counted;
                f.ambiguous = !counted;
            } else {
                f.kind = RepetitionKind::Item;
                f.meaning = "one stressed or several items";
                f.resolved = counted;
                f.ambiguous = !counted;
            }
            push(f);
        }
        i = j;
    }

    r.needsClarification = r.ambiguous;
    r.confidence = r.findings.empty() ? 0.0 : 0.9;
    if (r.needsClarification)
        r.reason = "repetition: emphasis or count/value unstated";
    else if (r.withhold)
        r.reason = "sole repeated refusal carries no instruction";
    else if (r.urgent)
        r.reason = "repeated stop is emphasis, reported urgent";
    else if (!r.findings.empty())
        r.reason = "repetition resolved or lexicalised/disfluent";
    return r;
}

// -------------------------------------------------------------- aggregate
Converse18Report assessConverse18(const std::string& text) {
    Converse18Report r;
    r.morphology = analyzeMorphology(text);
    r.annotations = analyzeAnnotations(text);
    r.interjections = analyzeInterjections(text);
    r.repetition = analyzeRepetition(text);
    r.needsClarification = r.morphology.needsClarification ||
                           r.annotations.needsClarification ||
                           r.interjections.needsClarification ||
                           r.repetition.needsClarification;
    r.delay = r.interjections.delay;
    r.withhold = r.annotations.withhold || r.interjections.withhold ||
                 r.repetition.withhold;
    if (!r.morphology.reason.empty() && r.morphology.needsClarification)
        r.reasons.push_back(r.morphology.reason);
    if (!r.annotations.reason.empty() &&
        (r.annotations.needsClarification || r.annotations.withhold))
        r.reasons.push_back(r.annotations.reason);
    if (!r.interjections.reason.empty() &&
        (r.interjections.needsClarification || r.interjections.delay ||
         r.interjections.withhold))
        r.reasons.push_back(r.interjections.reason);
    if (!r.repetition.reason.empty() &&
        (r.repetition.needsClarification || r.repetition.withhold ||
         r.repetition.urgent))
        r.reasons.push_back(r.repetition.reason);
    return r;
}

}  // namespace lumen::converse18
