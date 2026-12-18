// converse25: perception complements.
// Embedded questions converse10, quotation converse11,
// evidentiality converse10, participle fragments converse21.
#include "lumen/converse25/converse25.hpp"

#include <utility>

namespace lumen::converse25 {

namespace {

template <std::size_t N>
bool inListP(const std::string& w, const char* const (&list)[N]) {
    for (const char* x : list) if (w == x) return true;
    return false;
}

// Reporting perception verbs (not imperative "guarda/ascolta").
const char* const kPercVerbs[] = {
    "vedo","vede","vediamo","vedono","visto","sento","sente",
    "sentiamo","sentono","sentito","guardo","guarda" /*3sg report*/,
    "ascolto","ascolta","see","sees","saw","seen","hear","hears",
    "heard","watch","watches","watched","listen","listens","listened",
};
// Complement cues: infinitive / -ing event or stated state.
const char* const kComplement[] = {
    "lampeggiare","cantare","suonare","accendersi","spegnersi",
    "muoversi","girare","salire","scendere","flashing","flash",
    "singing","sing","playing","play","moving","move","flickering",
    "flicker","rising","falling","acceso","accesa","spento","spenta",
    "rosso","rossa","blu","verde","red","blue","green",
};
const char* const kVagueSubject[] = {
    "qualcosa","qualcuno","something","someone","somebody",
};

std::vector<std::string> segmentsOf(const std::string& folded) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        std::size_t c = folded.find(',', start);
        if (c == std::string::npos) {
            out.push_back(folded.substr(start));
            break;
        }
        out.push_back(folded.substr(start, c - start));
        start = c + 1;
    }
    return out;
}

int severity(PercKind k) {
    switch (k) {
        case PercKind::VaguePercept: return 4;
        case PercKind::PerceptionStatement: return 3;
        case PercKind::PerceptionFragment: return 2;
        case PercKind::PerceptionReason: return 1;
        case PercKind::None: return 0;
    }
    return 0;
}

}  // namespace

PercReport analyzePerception(const std::string& text) {
    PercReport r;
    std::string folded = foldText(text);
    std::string trimmed = trim(folded);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    if (!trimmed.empty() && trimmed.back() == '?') return r;
    // Embedded question ("guarda se...", "dimmi se...") is
    // converse10; reported speech ("sento dire...") converse11.
    if (containsPhrase(folded, "guarda se") ||
        containsPhrase(folded, "vedi se") ||
        containsPhrase(folded, "sento dire") ||
        containsPhrase(folded, "hear say") ||
        containsPhrase(folded, "heard say"))
        return r;

    std::string percForm;
    for (const std::string& w : words)
        if (inListP(w, kPercVerbs)) { percForm = w; break; }
    if (percForm.empty()) return r;
    // Bare imperative look/listen with no report subject is a
    // plain directive, not a perception report.
    if ((percForm == "guarda" || percForm == "ascolta" ||
         percForm == "watch" || percForm == "listen") &&
        !words.empty() && words[0] == percForm)
        return r;

    bool cheComplement = containsPhrase(folded, "che") ||
                         containsPhrase(folded, "that");
    bool eventComplement = false;
    for (const std::string& w : words)
        if (inListP(w, kComplement)) eventComplement = true;
    bool vagueSubject = false;
    for (const std::string& w : words)
        if (inListP(w, kVagueSubject)) vagueSubject = true;
    bool trailingComma = !trimmed.empty() && trimmed.back() == ',';

    auto add = [&](PercKind kind, std::vector<std::string> readings,
                   bool resolved, bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == percForm) return;
        PercFinding f;
        f.form = percForm;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    // Sole "vedo che, / I see that,": complement missing.
    if (cheComplement && !eventComplement && trailingComma &&
        !hasFixtureWord(folded)) {
        add(PercKind::PerceptionFragment,
            {"perceived event still missing"}, false, false);
        r.delay = true;
    } else if (!cheComplement && !eventComplement) {
        // "vedo il wash": no complement, not claimed here.
        return r;
    } else {
        // A real imperative in its own comma segment (one
        // without the perception verb) makes the perception
        // clause the stated reason. An imperative form inside
        // the complement ("vedo che accendi...") stays a
        // report and never becomes an order here.
        bool ownImperative = false;
        for (const std::string& seg : segmentsOf(folded)) {
            bool segPerc = false;
            for (const std::string& w : splitWords(seg))
                if (inListP(w, kPercVerbs)) segPerc = true;
            if (!segPerc && hasImperativeVerb(seg))
                ownImperative = true;
        }
        if (vagueSubject && ownImperative) {
            add(PercKind::VaguePercept,
                {"perceived subject unnamed", "which fixture?"},
                false, true);
        } else if (ownImperative) {
            add(PercKind::PerceptionReason,
                {"perceived event stated as reason"}, true, false);
        } else {
            add(PercKind::PerceptionStatement,
                {"perceived event reported", "no instruction"},
                false, false);
            r.withhold = true;
        }
    }

    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "perception complement: what exactly is perceived?"
        : r.delay ? "perception complement: perceived event awaited"
        : r.withhold ? "perception report, no instruction stated"
                     : "perception reason settled beside imperative";
    return r;
}

}  // namespace lumen::converse25
