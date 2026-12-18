// converse23: reciprocal "a vicenda / each other" plus the
// aggregate. Alternating selection patterns are converse13/15,
// anticausative "si" is converse19; the mutual pronoun and
// its missing-partner failure are new here.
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

const char* const kPluralFixtures[] = {
    "wash","spot","luci","faretti","led","beam","par","sagomatori",
    "teste","fixtures","lights","lamps","heads","blinders","gruppi",
    "washes","spots",
};
const char* const kSingularFixtures[] = {
    "wash","spot","luce","faretto","led","beam","par","sagomatore",
    "testa","fixture","lamp","head","blinder","gruppo","master",
};
// Plural determiners/pronouns that state a plural head even
// when the fixture noun itself is number-neutral (wash/spot).
const char* const kPluralMarkers[] = {
    "i","gli","le","dei","delle","tutti","tutte","entrambi","entrambe",
    "due","tre","quattro","both","all","two","three","four",
};
const char* const kSingularMarkers[] = {
    "il","lo","la","un","una","uno","the","a","an","one",
};

int severity(RecKind k) {
    switch (k) {
        case RecKind::MissingPartner: return 4;
        case RecKind::SubjectlessReciprocal: return 3;
        case RecKind::ReciprocalDirective: return 2;
        case RecKind::ReciprocalReport: return 1;
        case RecKind::None: return 0;
    }
    return 0;
}

}  // namespace

RecReport analyzeReciprocal(const std::string& text) {
    RecReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    bool reciprocal = containsPhrase(folded, "a vicenda") ||
                      containsPhrase(folded, "each other") ||
                      containsPhrase(folded, "one another");
    if (!reciprocal) return r;
    std::string form = containsPhrase(folded, "a vicenda")
        ? "a vicenda"
        : containsPhrase(folded, "each other") ? "each other"
                                                : "one another";
    bool imperative = hasImperativeVerb(folded) ||
                      containsPhrase(folded, "fai ") ||
                      containsPhrase(folded, "make ") ||
                      containsPhrase(folded, "alternali") ||
                      containsPhrase(folded, "falli");

    // Head number: a fixture noun with a plural marker just
    // before it (or a plural-only noun) states the partners;
    // a singular marker states one head, which cannot
    // reciprocate; no fixture at all leaves who unstated.
    bool pluralHead = false, singularHead = false, anyFixture = false;
    for (std::size_t i = 0; i < words.size(); ++i) {
        bool pluralNoun = inList(words[i], kPluralFixtures);
        bool singularNoun = inList(words[i], kSingularFixtures);
        if (!pluralNoun && !singularNoun) continue;
        anyFixture = true;
        std::string prev = i > 0 ? words[i - 1] : "";
        std::string prev2 = i > 1 ? words[i - 2] : "";
        if (inList(prev, kPluralMarkers) ||
            inList(prev2, kPluralMarkers) ||
            (pluralNoun && !singularNoun))
            pluralHead = true;
        else if (inList(prev, kSingularMarkers) || singularNoun)
            singularHead = true;
    }
    // An explicit plural pronoun subject also states partners.
    if (containsPhrase(folded, "loro") ||
        containsPhrase(folded, "they"))
        pluralHead = true;

    auto add = [&](RecKind kind,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        RecFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    if (!anyFixture && !pluralHead) {
        add(RecKind::SubjectlessReciprocal,
            {"mutual pattern", "partners unstated"}, false, true);
    } else if (singularHead && !pluralHead) {
        add(RecKind::MissingPartner,
            {"mutual pattern", "partner missing"}, false, true);
    } else if (imperative) {
        add(RecKind::ReciprocalDirective, {"mutual pattern"}, true,
            false);
    } else {
        add(RecKind::ReciprocalReport, {"mutual pattern"}, false,
            false);
    }

    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == RecKind::ReciprocalReport) r.withhold = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "reciprocal: who are the partners in the mutual pattern?"
        : r.withhold ? "mutual pattern described, no instruction stated"
                     : "reciprocal settled by plural head and directive";
    return r;
}

// -------------------------------------------------------------- aggregate
Converse23Report assessConverse23(const std::string& text) {
    Converse23Report r;
    r.per = analyzePer(text);
    r.relative = analyzeRelative(text);
    r.phase = analyzePhase(text);
    r.reciprocal = analyzeReciprocal(text);
    r.needsClarification = r.per.needsClarification ||
                           r.relative.needsClarification ||
                           r.phase.needsClarification ||
                           r.reciprocal.needsClarification;
    r.delay = r.per.delay || r.relative.delay || r.phase.delay ||
              r.reciprocal.delay;
    r.withhold = r.per.withhold || r.relative.withhold ||
                 r.phase.withhold || r.reciprocal.withhold;
    if (!r.per.reason.empty()) r.reasons.push_back(r.per.reason);
    if (!r.relative.reason.empty())
        r.reasons.push_back(r.relative.reason);
    if (!r.phase.reason.empty()) r.reasons.push_back(r.phase.reason);
    if (!r.reciprocal.reason.empty())
        r.reasons.push_back(r.reciprocal.reason);
    return r;
}

}  // namespace lumen::converse23
