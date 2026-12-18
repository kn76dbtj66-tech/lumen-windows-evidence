// converse23: restrictive vs appositive relative clauses,
// single head. Two-noun attachment is converse19, cleft
// converse10, jussive "che si accenda" converse21.
#include "lumen/converse23/converse23.hpp"

#include <cctype>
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

const char* const kFixtures[] = {
    "wash","spot","luce","luci","faretto","faretti","led","dimmer",
    "strobo","strobe","beam","par","fresnel","sagomatore","sagomatori",
    "testa","teste","laser","proiettore","schermo","fondale","sipario",
    "cue","scena","gruppo","master","canale","fixture","fixtures",
    "lights","lamp","lamps","head","heads","haze","followspot",
    "blinder","blinders",
};
// Stated property inside the relative: settles which one.
const char* const kProperty[] = {
    "lampeggia","lampeggiano","acceso","accesa","accesi","spento",
    "spenta","rotto","rotta","rosso","rossa","blu","verde","bianco",
    "bianca","caldo","freddo","alto","basso","flashing","broken",
    "red","blue","green","white","warm","cold","on","off",
};
// Pointing at unstated shared reference: gates.
const char* const kVague[] = {
    "vedi","dicevo","dicevi","sai","conosci","see","mentioned","know",
};
const char* const kCopula[] = {"e","e'","sono","is","are","was","were"};

int severity(RelKind k) {
    switch (k) {
        case RelKind::VagueRelative: return 4;
        case RelKind::RelativeStatement: return 3;
        case RelKind::AppositiveRelative: return 2;
        case RelKind::RestrictiveRelative: return 1;
        case RelKind::None: return 0;
    }
    return 0;
}

// Comma immediately before the relative pronoun in the raw
// text: appositive punctuation. splitWords drops the comma
// into the previous token, so scan the folded text for
// ", che" / ", that" / ", which" at a word boundary.
bool commaBeforePronoun(const std::string& folded,
                        const std::string& pronoun) {
    std::string needle = ", " + pronoun;
    std::size_t pos = 0;
    while ((pos = folded.find(needle, pos)) != std::string::npos) {
        std::size_t end = pos + needle.size();
        if (end >= folded.size() ||
            !std::isalnum(static_cast<unsigned char>(folded[end])))
            return true;
        ++pos;
    }
    return false;
}

}  // namespace

RelReport analyzeRelative(const std::string& text) {
    RelReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    bool imperative = hasImperativeVerb(folded);
    std::string trimmed = trim(folded);
    bool trailingComma = !trimmed.empty() && trimmed.back() == ',';

    auto add = [&](RelKind kind, const std::string& form,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        RelFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    for (std::size_t i = 1; i + 1 < words.size(); ++i) {
        const std::string& pron = words[i];
        if (pron != "che" && pron != "that" && pron != "which")
            continue;
        const std::string& head = words[i - 1];
        if (!inList(head, kFixtures)) continue;
        // Cleft "e' il wash che devi accendere" is
        // converse10; two-noun "luce della scena che" is
        // converse19. Both are left to those layers.
        if (i >= 3 && inList(words[i - 3], kCopula) &&
            (words[i - 2] == "il" || words[i - 2] == "la" ||
             words[i - 2] == "the"))
            continue;
        if (i >= 3 && inList(words[i - 3], kFixtures) &&
            (words[i - 2] == "di" || words[i - 2] == "del" ||
             words[i - 2] == "della" || words[i - 2] == "of"))
            continue;
        // Property / vague verb within the next few words.
        bool property = false, vague = false;
        for (std::size_t j = i + 1; j < words.size() && j <= i + 4; ++j) {
            if (inList(words[j], kProperty)) property = true;
            if (inList(words[j], kVague)) vague = true;
        }
        if (!property && !vague) continue;  // not a stated relative
        bool appositive = commaBeforePronoun(folded, pron);
        std::string form = head + " " + pron;
        if (vague && !property) {
            add(RelKind::VagueRelative, form,
                {"the one in shared reference", "which one is unstated"},
                false, true);
        } else if (!imperative && !trailingComma) {
            // Full statement about the relative head, or a
            // bare noun phrase: instructs nobody.
            add(RelKind::RelativeStatement, form,
                {"description of the head"}, false, false);
        } else if (appositive) {
            add(RelKind::AppositiveRelative, form,
                {"side remark about the whole head"}, true, false);
        } else {
            add(RelKind::RestrictiveRelative, form,
                {"narrows which head"}, true, false);
        }
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == RelKind::RelativeStatement) r.withhold = true;
    }
    // Fragment: relative head, trailing comma, no main clause.
    if (trailingComma && !imperative && !r.ambiguous) r.delay = true;
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "relative: which head does the shared reference pick?"
        : r.delay ? "relative fragment awaiting its main clause"
        : r.withhold ? "relative statement, no instruction stated"
                     : "relative settled by commas or stated property";
    return r;
}

}  // namespace lumen::converse23
