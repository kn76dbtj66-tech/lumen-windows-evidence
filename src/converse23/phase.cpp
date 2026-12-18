// converse23: imminence and phase periphrases. Ongoing
// progressive and "going to" future are converse12 aspect;
// change-of-state presupposition triggers are converse10.
#include "lumen/converse23/converse23.hpp"

#include <utility>

namespace lumen::converse23 {
namespace {

bool inList(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    return inList(w, list, N);
}

// Activity verbs that state what phase is meant on their own.
const char* const kActivity[] = {
    "lampeggiare","lampeggiando","flashing","strobing","fading",
    "spegnersi","accendersi","iniziare","cominciare","partire",
};
const char* const kPhaseInfinitives[] = {
    "accendere","spegnere","alzare","abbassare","tenere","mettere",
    "fare","impostare","regolare","aumentare","diminuire","aprire",
    "chiudere","attivare","cambiare","illuminare","lampeggiare",
    "muovere","girare",
};
const char* const kEnIng[] = {
    "flashing","strobing","fading","moving","turning","dimming",
};

int severity(PhaseKind k) {
    switch (k) {
        case PhaseKind::PhaseDirective: return 3;
        case PhaseKind::Imminent: return 2;
        case PhaseKind::PhaseReport: return 1;
        case PhaseKind::None: return 0;
    }
    return 0;
}

}  // namespace

PhaseReport analyzePhase(const std::string& text) {
    PhaseReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    bool imperative = hasImperativeVerb(folded);
    bool fixture = hasFixtureWord(folded);
    bool value = numericAnchor(folded).has_value();

    auto add = [&](PhaseKind kind, const std::string& form,
                   bool resolved, bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        PhaseFinding f;
        f.form = form;
        f.kind = kind;
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    // ---- imminence: sta/stanno per + infinitive, about to
    bool imminent = false;
    std::string imminentForm;
    for (std::size_t i = 0; i + 2 < words.size(); ++i) {
        if ((words[i] == "sta" || words[i] == "stanno" ||
             words[i] == "sto") &&
            words[i + 1] == "per" &&
            (inList(words[i + 2], kPhaseInfinitives) ||
             inList(words[i + 2], kActivity))) {
            imminent = true;
            imminentForm = words[i] + " per " + words[i + 2];
        }
        if (words[i] == "about" && words[i + 1] == "to") {
            imminent = true;
            imminentForm = "about to " + words[i + 2];
        }
    }
    if (imminent) {
        // Riding on a real imperative it is a settled frame;
        // alone it announces an event to hold for.
        add(PhaseKind::Imminent, imminentForm, imperative, false);
    }

    // ---- phase reports: ha cominciato/iniziato a, ha smesso
    // di, has started/stopped + -ing. Description, withheld
    // unless a real imperative rides along.
    static const char* const kReportHeads[] = {
        "ha cominciato a","ha iniziato a","ha smesso di",
        "hanno cominciato a","hanno smesso di","has started",
        "has stopped","have started","have stopped",
    };
    for (const char* head : kReportHeads) {
        if (containsPhrase(folded, head)) {
            add(PhaseKind::PhaseReport, head, imperative, false);
            break;
        }
    }

    // ---- phase directives: smetti di / continua a /
    // comincia a + infinitive, stop/start/keep + -ing or
    // keep + fixture + state. Clear when fixture, activity
    // or value is stated; vague otherwise.
    static const char* const kDirectiveHeads[] = {
        "smetti di","continua a","comincia a","comincia ad",
        "inizi a","smettete di","continuate a",
    };
    for (const char* head : kDirectiveHeads) {
        if (!containsPhrase(folded, head)) continue;
        bool activity = false;
        for (const auto& w : words)
            if (inList(w, kActivity)) activity = true;
        bool settled = fixture || activity || value;
        add(PhaseKind::PhaseDirective, head, settled, !settled);
        break;
    }
    if (containsPhrase(folded, "continua cosi") ||
        containsPhrase(folded, "keep going") ||
        containsPhrase(folded, "vai avanti cosi")) {
        add(PhaseKind::PhaseDirective, "continua cosi", false, true);
    }
    for (std::size_t i = 0; i + 1 < words.size(); ++i) {
        if ((words[i] == "stop" || words[i] == "start" ||
             words[i] == "keep") &&
            inList(words[i + 1], kEnIng)) {
            add(PhaseKind::PhaseDirective,
                words[i] + " " + words[i + 1], true, false);
        }
        if (words[i] == "keep" && fixture &&
            (containsPhrase(folded, "keep the") ||
             containsPhrase(folded, "keep it"))) {
            add(PhaseKind::PhaseDirective, "keep", true, false);
        }
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == PhaseKind::Imminent && !f.resolved)
            r.delay = true;
        if (f.kind == PhaseKind::PhaseReport && !f.resolved)
            r.withhold = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "phase directive: continue or start what, to where?"
        : r.delay ? "imminent event announced: hold for it"
        : r.withhold ? "phase report, no instruction stated"
                     : "phase settled by stated fixture or activity";
    return r;
}

}  // namespace lumen::converse23
