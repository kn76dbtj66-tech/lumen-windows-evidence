// converse22: benefactive / ethical / adversative dative.
// Enclitic lo/la/li/le anaphora is converse14; the dative
// clitics mi/ti/ci/vi -- beneficiary, possessor or emphasis
// -- are not claimed there.
#include "lumen/converse22/converse22.hpp"

#include <cctype>

namespace lumen::converse22 {
namespace {

bool inList(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    return inList(w, list, N);
}

// Imperative stems that take a dative clitic. Recipient
// imperatives (da-/di-/mostra-: "dammi luce") state their
// recipient and are deliberately absent.
const char* const kStems[] = {
    "accendi","spegni","alza","abbassa","metti","imposta","regola",
    "aumenta","diminuisci","apri","chiudi","attiva","disattiva","cambia",
    "porta","lascia","illumina","oscura","fa","fai",
};
// Dative clitic, optionally stacked with an accusative one
// (accendi-mi, spegni-me-lo, accendi-glie-lo).
const char* const kDatTails[] = {
    "melo","mela","meli","mele","mene","telo","tela","teli","tele",
    "celo","cela","celi","cele","velo","vela","veli","vele",
    "glielo","gliela","glieli","gliele","gliene",
    "mi","ti","ci","vi","gli","mmi",
};
const char* const kDatPronouns[] = {"mi","ti","ci","vi","gli","mmi","le"};
const char* const kSecondPerson[] = {
    "accendi","spegni","alza","abbassa","metti","fai","porta","imposta",
    "regola","apri","chiudi","attiva","cambia","illumina","lascia",
};
const char* const kMishapParticiples[] = {
    "spento","spenta","caduto","caduta","rotto","rotta","fulminato",
    "fulminata","bruciato","bruciata","staccato","staccata",
};
const char* const kPersonRoles[] = {
    "cantante","attore","attrice","ballerino","ballerina","musicista",
    "ospite","sposo","sposa","presentatore","presentatrice","speaker",
    "dj","singer","actor","dancer","guest","solista","chitarrista",
    "batterista","regista","tecnico",
};
const char* const kBeneficiaryPronouns[] = {
    "me","te","lui","lei","noi","voi","loro","him","her","us","them",
};
const char* const kArticles[] = {"il","lo","la","i","gli","le","l'",
                                 "the","a","an"};

int severity(DatKind k) {
    switch (k) {
        case DatKind::EncliticDative: return 4;
        case DatKind::EthicalDative: return 3;
        case DatKind::AdversativeReport: return 2;
        case DatKind::ExplicitBenefactive: return 1;
        case DatKind::None: return 0;
    }
    return 0;
}

bool isNameToken(const std::string& tok) {
    if (tok.size() < 2) return false;
    if (!std::isupper(static_cast<unsigned char>(tok[0]))) return false;
    for (std::size_t i = 1; i < tok.size(); ++i)
        if (std::isupper(static_cast<unsigned char>(tok[i]))) return false;
    return true;
}

}  // namespace

DatReport analyzeDative(const std::string& text) {
    DatReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    std::vector<std::string> orig = splitWords(text);
    if (words.empty()) return r;
    bool please = containsPhrase(folded, "per favore") ||
                  containsPhrase(folded, "please");
    bool question = text.find('?') != std::string::npos;

    // Explicit benefactive first: it can settle a clitic.
    bool explicitBenefactive = false;
    std::string explicitForm;
    for (std::size_t i = 0; i + 1 < words.size(); ++i) {
        if (words[i] != "per" && words[i] != "for") continue;
        std::size_t j = i + 1;
        if (j < words.size() && inList(words[j], kArticles)) ++j;
        if (j >= words.size()) continue;
        if (words[j] == "favore") continue;
        bool person = inList(words[j], kBeneficiaryPronouns) ||
                      inList(words[j], kPersonRoles) ||
                      (orig.size() == words.size() && j > 0 &&
                       isNameToken(orig[j]));
        // "per le 20" is a deadline, "per il wash" a purpose:
        // only a stated person is a beneficiary.
        if (person && (hasImperativeVerb(folded) || hasFixtureWord(folded))) {
            explicitBenefactive = true;
            explicitForm = words[i] + " " + words[j];
        }
    }

    auto add = [&](DatKind kind, const std::string& form, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        DatFinding f;
        f.form = form;
        f.kind = kind;
        if (kind == DatKind::EncliticDative ||
            kind == DatKind::EthicalDative)
            f.readings = {"for the dative person (beneficiary)",
                          "the dative person's own fixture (possessor)",
                          "emphasis only (ethical dative)"};
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(f);
    };

    if (explicitBenefactive)
        add(DatKind::ExplicitBenefactive, explicitForm, true, false);

    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        // ---- enclitic dative on an imperative stem
        for (const char* stem : kStems) {
            std::string s = stem;
            if (w.size() <= s.size() || w.compare(0, s.size(), s) != 0)
                continue;
            std::string tail = w.substr(s.size());
            // "fai" + tail and "fa" + tail both spell fammi;
            // the bare stem itself is not a finding.
            if (inList(tail, kDatTails))
                add(DatKind::EncliticDative, w, explicitBenefactive,
                    !explicitBenefactive);
        }
        // ---- proclitic ethical dative: "mi accendi il wash?"
        if (question && inList(w, kDatPronouns) &&
            i + 1 < words.size() && inList(words[i + 1], kSecondPerson)) {
            bool settled = please || explicitBenefactive;
            add(DatKind::EthicalDative, w + " " + words[i + 1], settled,
                !settled);
        }
        // ---- adversative dative mishap report
        if (inList(w, kDatPronouns)) {
            // mi si e' spento / mi e' caduto
            std::size_t j = i + 1;
            if (j < words.size() && words[j] == "si") ++j;
            if (j + 1 < words.size() &&
                (words[j] == "e" || words[j] == "era") &&
                inList(words[j + 1], kMishapParticiples))
                add(DatKind::AdversativeReport, w + " " + words[j + 1],
                    false, false);
        }
    }
    // EN adversative: "the wash died / went out on me".
    if ((containsPhrase(folded, "on me") ||
         containsPhrase(folded, "on us")) &&
        (containsPhrase(folded, "died") ||
         containsPhrase(folded, "went out") ||
         containsPhrase(folded, "failed") ||
         containsPhrase(folded, "broke")))
        add(DatKind::AdversativeReport, "on me/us", false, false);

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == DatKind::AdversativeReport) r.withhold = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "dative clitic: beneficiary, possessor, or emphasis?"
        : r.withhold ? "adversative dative mishap report, no instruction"
                     : "beneficiary stated explicitly";
    return r;
}

}  // namespace lumen::converse22
