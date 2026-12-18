// converse25: control / implicative verbs + aggregate.
// Phase directives converse23, dry-run frame converse19,
// memory "remember that" converse9, deontic converse10.
#include "lumen/converse25/converse25.hpp"

#include <initializer_list>
#include <utility>

namespace lumen::converse25 {

namespace {

bool anyPhrase(const std::string& folded,
               std::initializer_list<const char*> phrases,
               std::string* hit = nullptr) {
    for (const char* p : phrases)
        if (containsPhrase(folded, p)) {
            if (hit) *hit = p;
            return true;
        }
    return false;
}

int severity(CtrlKind k) {
    switch (k) {
        case CtrlKind::AttemptDirective: return 6;
        case CtrlKind::EnsureDirective: return 5;
        case CtrlKind::AchievementStatement: return 4;
        case CtrlKind::ForgetStatement: return 3;
        case CtrlKind::ReminderDirective: return 2;
        case CtrlKind::ControlFragment: return 1;
        case CtrlKind::None: return 0;
    }
    return 0;
}

}  // namespace

CtrlReport analyzeControl(const std::string& text) {
    CtrlReport r;
    std::string folded = foldText(text);
    std::string trimmed = trim(folded);
    if (splitWords(folded).empty()) return r;
    if (!trimmed.empty() && trimmed.back() == '?') return r;
    // Not claimed: dry-run frame (converse19), memory clause
    // (converse9), phase directives (converse23).
    if (containsPhrase(folded, "prova a secco") ||
        containsPhrase(folded, "ricordati che") ||
        containsPhrase(folded, "remember that") ||
        containsPhrase(folded, "smetti di") ||
        containsPhrase(folded, "continua a") ||
        containsPhrase(folded, "comincia a") ||
        containsPhrase(folded, "forget it"))
        return r;

    bool trailingComma = !trimmed.empty() && trimmed.back() == ',';
    std::string form;

    auto add = [&](CtrlKind kind, const std::string& f,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        for (const auto& x : r.findings)
            if (x.kind == kind && x.form == f) return;
        CtrlFinding x;
        x.form = f;
        x.kind = kind;
        x.readings = std::move(readings);
        x.resolved = resolved;
        x.ambiguous = ambiguous;
        r.findings.push_back(std::move(x));
    };

    // Sole control fragment awaiting its infinitive.
    if (trailingComma &&
        anyPhrase(folded,
                  {"prova a","prova ad","cerca di","try to",
                   "ricordati di","remember to","assicurati di"},
                  &form) &&
        !hasFixtureWord(folded)) {
        add(CtrlKind::ControlFragment, form,
            {"controlled action still missing"}, false, false);
        r.delay = true;
    } else if (anyPhrase(folded,
                         {"sono riuscito a","sono riuscito ad",
                          "sono riuscita a","riesco a","riesco ad",
                          "i managed to","managed to","i succeeded"},
                         &form)) {
        add(CtrlKind::AchievementStatement, form,
            {"achievement reported", "no instruction"}, false, false);
        r.withhold = true;
    } else if (anyPhrase(folded,
                         {"ha dimenticato di","hanno dimenticato di",
                          "ho dimenticato di","dimenticato di",
                          "forgot to","has forgotten to"},
                         &form)) {
        add(CtrlKind::ForgetStatement, form,
            {"action reported not done", "no instruction"},
            false, false);
        r.withhold = true;
    } else if (anyPhrase(folded,
                         {"ricordati di","ricorda di",
                          "non dimenticare di","non dimenticarti di",
                          "remember to","do not forget to",
                          "don't forget to"},
                         &form)) {
        // A reminder is an obligation for later, not now.
        add(CtrlKind::ReminderDirective, form,
            {"obligation for later", "not a now-instruction"},
            true, false);
        r.delay = true;
    } else if (anyPhrase(folded,
                         {"assicurati di","assicurati che",
                          "make sure","evita di","evita che",
                          "avoid","fai in modo di","fai in modo che"},
                         &form)) {
        bool vagueEnd = anyPhrase(
            folded,
            {"vada bene","va bene","sia a posto","it is fine",
             "it's fine","is fine","sia giusto","sia ok",
             "tutto a posto","everything is fine"});
        if (vagueEnd) {
            add(CtrlKind::EnsureDirective, form,
                {"end state vague", "fine how, exactly?"},
                false, true);
        } else {
            add(CtrlKind::EnsureDirective, form,
                {"required end state stated"}, true, false);
        }
    } else if (anyPhrase(folded,
                         {"prova a","prova ad","cerca di","tenta di",
                          "try to","attempt to","try and"},
                         &form)) {
        bool accepted = anyPhrase(
            folded,
            {"se non va","pazienza","just try","only a try",
             "senza impegno","se riesci","if you can"});
        if (accepted) {
            add(CtrlKind::AttemptDirective, form,
                {"attempt itself accepted as enough"}, true, false);
        } else {
            add(CtrlKind::AttemptDirective, form,
                {"trying stated", "doing not stated"}, false, true);
        }
    } else {
        return r;
    }

    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "control verb: attempt or doing, or which end state?"
        : r.delay ? "control verb: reminder or action awaited"
        : r.withhold ? "control report, no instruction stated"
                     : "control directive settled by stated end state";
    return r;
}

// -------------------------------------------------------------- aggregate
Converse25Report assessConverse25(const std::string& text) {
    Converse25Report r;
    r.dislocation = analyzeDislocation(text);
    r.smallClause = analyzeSmallClause(text);
    r.perception = analyzePerception(text);
    r.control = analyzeControl(text);
    r.needsClarification = r.dislocation.needsClarification ||
                           r.smallClause.needsClarification ||
                           r.perception.needsClarification ||
                           r.control.needsClarification;
    r.delay = r.dislocation.delay || r.smallClause.delay ||
              r.perception.delay || r.control.delay;
    r.withhold = r.dislocation.withhold || r.smallClause.withhold ||
                 r.perception.withhold || r.control.withhold;
    auto collect = [&](bool fired, const std::string& reason) {
        if (fired && !reason.empty()) r.reasons.push_back(reason);
    };
    collect(r.dislocation.needsClarification || r.dislocation.delay ||
                r.dislocation.withhold, r.dislocation.reason);
    collect(r.smallClause.needsClarification || r.smallClause.delay ||
                r.smallClause.withhold, r.smallClause.reason);
    collect(r.perception.needsClarification || r.perception.delay ||
                r.perception.withhold, r.perception.reason);
    collect(r.control.needsClarification || r.control.delay ||
                r.control.withhold, r.control.reason);
    return r;
}

}  // namespace lumen::converse25
