// converse22: instrumental vs comitative "con / with", plus
// the aggregate. A stated fixture after "con" settling a
// metonym is converse21; what "con" itself means -- means,
// accompaniment or manner -- is read here.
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

const char* const kPersonRoles[] = {
    "cantante","attore","attrice","ballerino","ballerina","ballerini",
    "musicista","musicisti","ospite","sposo","sposa","presentatore",
    "presentatrice","speaker","dj","singer","actor","dancer","guest",
    "coro","band","solista","chitarrista","batterista","regista","tecnico",
};
const char* const kPersonPronouns[] = {
    "me","te","lui","lei","noi","voi","loro","him","her","us","them",
};
const char* const kControls[] = {
    "master","fader","console","dimmer","pulsante","interruttore",
    "telecomando","app","mouse","tastiera","canale","channel","desk",
    "button","switch","keyboard","controller",
};
const char* const kFixtures[] = {
    "wash","spot","luce","luci","faretto","faretti","led","strobo",
    "strobe","beam","par","fresnel","sagomatore","sagomatori","testa",
    "teste","moving","laser","proiettore","schermo","fondale","sipario",
    "cue","scena","gruppo","fixture","fixtures","lights","light","lamp",
    "lamps","head","heads","haze","followspot","blinder","blinders",
};
const char* const kManner[] = {
    "calma","cura","attenzione","grazia","delicatezza","precisione",
    "care","calm",
};
const char* const kStateWords[] = {
    "acceso","accesa","accesi","accese","spento","spenta","spenti",
    "spente","alto","alta","basso","bassa","on","off",
};
const char* const kArticles[] = {"il","lo","la","i","gli","le","l'",
                                 "un","uno","una","the","a","an"};

int severity(ComKind k) {
    switch (k) {
        case ComKind::ComitativePerson: return 5;
        case ComKind::InstrumentFixture: return 4;
        case ComKind::ConAbsolute: return 3;
        case ComKind::InstrumentControl: return 2;
        case ComKind::MannerCon: return 1;
        case ComKind::None: return 0;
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

ComReport analyzeComitative(const std::string& text) {
    ComReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    std::vector<std::string> orig = splitWords(text);
    if (words.empty()) return r;
    bool imperative = hasImperativeVerb(folded);
    bool together = containsPhrase(folded, "insieme") ||
                    containsPhrase(folded, "together") ||
                    containsPhrase(folded, "anche") ||
                    containsPhrase(folded, "also");
    bool means = containsPhrase(folded, "usando") ||
                 containsPhrase(folded, "tramite") ||
                 containsPhrase(folded, "using") ||
                 containsPhrase(folded, "via il") ||
                 containsPhrase(folded, "via lo") ||
                 containsPhrase(folded, "via la") ||
                 containsPhrase(folded, "via the");

    auto add = [&](ComKind kind, const std::string& form, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        ComFinding f;
        f.form = form;
        f.kind = kind;
        if (kind == ComKind::ComitativePerson)
            f.readings = {"the person helps / acts together",
                          "the person is who gets lit"};
        else if (kind == ComKind::InstrumentFixture)
            f.readings = {"both fixtures together",
                          "by means of the con-fixture"};
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(f);
    };

    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i] != "con" && words[i] != "with") continue;
        std::size_t j = i + 1;
        if (j < words.size() && inList(words[j], kArticles)) ++j;
        if (j >= words.size()) continue;
        const std::string& noun = words[j];
        std::string form = words[i] + " " + noun;
        bool fixtureBefore = false;
        for (std::size_t k = 0; k < i; ++k)
            if (inList(words[k], kFixtures)) fixtureBefore = true;
        bool imperativeBefore = false;
        for (std::size_t k = 0; k < i; ++k)
            if (hasImperativeVerb(words[k])) imperativeBefore = true;

        if (inList(noun, kManner)) {
            add(ComKind::MannerCon, form, true, false);
        } else if (inList(noun, kControls)) {
            add(ComKind::InstrumentControl, form, true, false);
        } else if (inList(noun, kFixtures) && j + 1 < words.size() &&
                   inList(words[j + 1], kStateWords)) {
            // Con-absolute frame: clear with a main clause,
            // delaying without one.
            add(ComKind::ConAbsolute, form + " " + words[j + 1],
                imperative, false);
        } else if (inList(noun, kFixtures)) {
            if (!fixtureBefore) {
                // No fixture object: the con-phrase states the
                // means ("accendi il palco con i wash").
                add(ComKind::InstrumentFixture, form, true, false);
            } else {
                bool settled = together || means;
                add(ComKind::InstrumentFixture, form, settled, !settled);
            }
        } else if (inList(noun, kPersonRoles) ||
                   inList(noun, kPersonPronouns) ||
                   (orig.size() == words.size() && j > 0 &&
                    isNameToken(orig[j]))) {
            // Preverbal con + person is a comitative adjunct;
            // postverbal, the person may be who gets lit.
            bool preverbal = !imperativeBefore;
            add(ComKind::ComitativePerson, form, preverbal, !preverbal);
        }
        // Other con-phrases (con il buio, con la musica) are
        // circumstance for earlier layers, not claimed.
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == ComKind::ConAbsolute && !f.resolved) r.delay = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "con-phrase: accompaniment, target, both, or means?"
        : r.delay ? "con-absolute awaiting its main clause"
                  : "con-phrase settled by position or stated reading";
    return r;
}

// -------------------------------------------------------------- aggregate
Converse22Report assessConverse22(const std::string& text) {
    Converse22Report r;
    r.conditional = analyzeConditional(text);
    r.dative = analyzeDative(text);
    r.exclamative = analyzeExclamative(text);
    r.comitative = analyzeComitative(text);
    r.needsClarification = r.conditional.needsClarification ||
                           r.dative.needsClarification ||
                           r.exclamative.needsClarification ||
                           r.comitative.needsClarification;
    r.delay = r.comitative.delay;
    r.withhold = r.conditional.withhold || r.dative.withhold ||
                 r.exclamative.withhold || r.comitative.withhold;
    if (!r.conditional.reason.empty())
        r.reasons.push_back(r.conditional.reason);
    if (!r.dative.reason.empty()) r.reasons.push_back(r.dative.reason);
    if (!r.exclamative.reason.empty())
        r.reasons.push_back(r.exclamative.reason);
    if (!r.comitative.reason.empty())
        r.reasons.push_back(r.comitative.reason);
    return r;
}

}  // namespace lumen::converse22
