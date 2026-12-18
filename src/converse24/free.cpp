// converse24: free / headless relatives and universal
// concessives, plus aggregate. Headed relatives are
// converse23, free-choice quantification converse11,
// habitual/concessive conditionals converse11.
#include "lumen/converse24/converse24.hpp"

#include <utility>

namespace lumen::converse24 {
namespace {

bool inList(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    return inList(w, list, N);
}

// Stated property inside a headless relative.
const char* const kProperty[] = {
    "lampeggia", "lampeggiano", "acceso", "accesa", "accesi", "spento",
    "spenta", "rotto", "rotta", "rosso", "rossa", "blu", "verde",
    "bianco", "bianca", "flashing", "broken", "red", "blue", "green",
    "white", "on", "off",
};
const char* const kCopula[] = {
    "e", "e'", "era", "erano", "sono", "is", "are", "was", "were",
};
const char* const kHeadless[] = {
    "quello", "quella", "quelli", "quelle", "cio",
};

int severity(FreeKind k) {
    switch (k) {
        case FreeKind::OpenDelegation: return 5;
        case FreeKind::AuthorityTrigger: return 4;
        case FreeKind::HeadlessRelative: return 3;
        case FreeKind::FreeStatement: return 2;
        case FreeKind::UniversalConcessive: return 1;
        case FreeKind::None: return 0;
    }
    return 0;
}

}  // namespace

FreeReport analyzeFree(const std::string& text) {
    FreeReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    bool imperative = hasImperativeVerb(folded);
    bool fixture = hasFixtureWord(folded);
    bool copula = false;
    for (const std::string& w : words)
        if (inList(w, kCopula)) copula = true;
    bool hasComma = folded.find(',') != std::string::npos;

    auto add = [&](FreeKind kind, const std::string& form,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        FreeFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };
    // Sole clause vs full statement, shared by the universal
    // forms: no imperative and no copula/main clause means
    // the main clause is still awaited (delay); a copula or
    // a comma-separated main clause makes it a statement.
    auto soleOrStatement = [&](FreeKind kind, const std::string& form) {
        if (!imperative && !copula && !hasComma) {
            add(kind, form, {"awaiting main clause"}, false, false);
            r.delay = true;
            return true;
        }
        if (!imperative) {
            add(FreeKind::FreeStatement, form,
                {"description, no instruction"}, false, false);
            r.withhold = true;
            return true;
        }
        return false;
    };

    // Open delegation first: it contains a headless form but
    // states no instruction at all.
    static const char* const kDelegation[] = {
        "quello che vuoi", "quello che volete", "cio che vuoi",
        "whatever you want", "what you want",
    };
    for (const char* p : kDelegation) {
        if (containsPhrase(folded, p)) {
            add(FreeKind::OpenDelegation, p,
                {"choice delegated", "no instruction stated"},
                false, true);
            break;
        }
    }

    // Universal concessive: qualunque cosa succeda/accada,
    // whatever happens. Other "qualunque cosa" clauses let
    // an unstated event or person trigger the instruction.
    bool universal = containsPhrase(folded, "qualunque cosa succeda") ||
                     containsPhrase(folded, "qualunque cosa accada") ||
                     containsPhrase(folded, "whatever happens");
    if (universal) {
        std::string form = containsPhrase(folded, "whatever happens")
                               ? "whatever happens"
                               : "qualunque cosa succeda";
        if (!soleOrStatement(FreeKind::UniversalConcessive, form))
            add(FreeKind::UniversalConcessive, form,
                {"unconditional"}, true, false);
    } else if (containsPhrase(folded, "qualunque cosa")) {
        // "qualunque wash" (free choice, converse11) has no
        // "cosa" and is never claimed here.
        if (!soleOrStatement(FreeKind::AuthorityTrigger,
                             "qualunque cosa"))
            add(FreeKind::AuthorityTrigger, "qualunque cosa",
                {"unstated trigger"}, false, true);
    }

    // Authority / place triggers: chiunque, whoever,
    // dovunque, ovunque, wherever.
    static const char* const kAuthority[] = {
        "chiunque", "whoever", "dovunque", "ovunque", "wherever",
    };
    for (const char* p : kAuthority) {
        if (!containsPhrase(folded, p)) continue;
        if (!soleOrStatement(FreeKind::AuthorityTrigger, p))
            add(FreeKind::AuthorityTrigger, p,
                {"who or where is unstated"}, false, true);
        break;
    }

    // Headless relative: quello/quella/cio + che + property,
    // EN "what is flashing". Skipped when delegation already
    // claimed the same words.
    if (r.findings.empty() || !imperative || fixture) {
        for (std::size_t i = 0; i + 2 < words.size(); ++i) {
            bool itForm = inList(words[i], kHeadless) &&
                          words[i + 1] == "che";
            bool enForm = words[i] == "what" &&
                          (words[i + 1] == "is" || words[i + 1] == "was");
            if (!itForm && !enForm) continue;
            bool property = false;
            for (std::size_t j = i + 2;
                 j < words.size() && j <= i + 4; ++j)
                if (inList(words[j], kProperty)) property = true;
            if (!property) continue;
            std::string form = words[i] + " " + words[i + 1];
            if (!imperative && !copula && !hasComma) {
                add(FreeKind::HeadlessRelative, form,
                    {"awaiting main clause"}, false, false);
                r.delay = true;
            } else if (!imperative) {
                add(FreeKind::FreeStatement, form,
                    {"description of the unnamed head"}, false, false);
                r.withhold = true;
            } else if (fixture) {
                // Fixture named elsewhere settles the head.
                add(FreeKind::HeadlessRelative, form,
                    {"fixture head stated"}, true, false);
            } else {
                add(FreeKind::HeadlessRelative, form,
                    {"property only", "fixture head unstated"},
                    false, true);
            }
            break;
        }
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "free relative: which fixture, who triggers, or what exactly?"
        : r.delay ? "free clause awaiting its main clause"
        : r.withhold ? "free statement, no instruction stated"
                     : "free form settled by fixture or unconditional";
    return r;
}

// -------------------------------------------------------------- aggregate
Converse24Report assessConverse24(const std::string& text) {
    Converse24Report r;
    r.temporal = analyzeTemporal(text);
    r.resultative = analyzeResultative(text);
    r.correlative = analyzeCorrelative(text);
    r.freeRelative = analyzeFree(text);
    r.needsClarification = r.temporal.needsClarification ||
                           r.resultative.needsClarification ||
                           r.correlative.needsClarification ||
                           r.freeRelative.needsClarification;
    r.delay = r.temporal.delay || r.resultative.delay ||
              r.correlative.delay || r.freeRelative.delay;
    r.withhold = r.temporal.withhold || r.resultative.withhold ||
                 r.correlative.withhold || r.freeRelative.withhold;
    auto collect = [&](bool fired, const std::string& reason) {
        if (fired && !reason.empty()) r.reasons.push_back(reason);
    };
    collect(r.temporal.needsClarification || r.temporal.delay ||
                r.temporal.withhold, r.temporal.reason);
    collect(r.resultative.needsClarification ||
                r.resultative.withhold, r.resultative.reason);
    collect(r.correlative.needsClarification || r.correlative.delay ||
                r.correlative.withhold, r.correlative.reason);
    collect(r.freeRelative.needsClarification ||
                r.freeRelative.delay || r.freeRelative.withhold,
            r.freeRelative.reason);
    return r;
}

}  // namespace lumen::converse24
