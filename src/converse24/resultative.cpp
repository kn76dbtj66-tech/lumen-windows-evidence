// converse24: resultative clauses. Single comparative /
// excess / sufficiency claims are converse11, degree
// thresholds converse13, "cosi' che / so that" as a bare
// discourse marker converse8, purpose converse23.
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

// Gradable adjective/adverb that can head a resultative.
const char* const kGradable[] = {
    "luminoso", "luminosa", "forte", "alto", "alta", "basso", "bassa",
    "caldo", "calda", "freddo", "fredda", "chiaro", "chiara", "scuro",
    "scura", "tanto", "molto", "poco", "bright", "strong", "loud",
    "high", "low", "hot", "cold", "clear", "dark", "much", "many",
    "far", "fast", "slow",
};

int severity(ResKind k) {
    switch (k) {
        case ResKind::ResultTarget: return 3;
        case ResKind::ExcessResult: return 2;
        case ResKind::ResultStatement: return 1;
        case ResKind::None: return 0;
    }
    return 0;
}

}  // namespace

ResReport analyzeResultative(const std::string& text) {
    ResReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    bool imperative = hasImperativeVerb(folded);
    bool anchor = numericAnchor(folded).has_value();

    auto add = [&](ResKind kind, const std::string& form,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        ResFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    // A resultative target gates only while no level is
    // stated; a numeric anchor settles the level and the
    // outcome clause is then a stated reason, clear.
    auto addTarget = [&](const std::string& form) {
        if (!imperative) {
            add(ResKind::ResultStatement, form,
                {"description of an outcome"}, false, false);
        } else if (anchor) {
            add(ResKind::ResultTarget, form,
                {"outcome with stated level"}, true, false);
        } else {
            add(ResKind::ResultTarget, form,
                {"outcome stated", "level unstated"}, false, true);
        }
    };

    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        auto at = [&](std::size_t j) -> std::string {
            return j < words.size() ? words[j] : "";
        };
        // IT: cosi' + gradable + che (within 3 words).
        // Bare "cosi' che" is a discourse marker (converse8).
        if (w == "cosi" && inList(at(i + 1), kGradable)) {
            for (std::size_t j = i + 2; j < words.size() && j <= i + 3; ++j)
                if (words[j] == "che") {
                    addTarget("cosi " + at(i + 1) + " che");
                    break;
                }
            continue;
        }
        // IT: tanto/tale/talmente ... che/da. "tanto" alone
        // as a degree word is converse13; the che/da clause
        // is what makes it resultative.
        if (w == "tanto" || w == "tale" || w == "talmente") {
            // Skip the correlative "tanto piu'": converse24
            // correlative layer owns that pairing.
            if (at(i + 1) == "piu" || at(i + 1) == "meno") continue;
            for (std::size_t j = i + 1; j < words.size() && j <= i + 4; ++j) {
                if (words[j] == "che" || words[j] == "da") {
                    // "tanto da" needs an infinitive-ish next
                    // word; a bare trailing "da" is not claimed.
                    if (words[j] == "da" && at(j + 1).empty()) break;
                    addTarget(w + " " + words[j]);
                    break;
                }
                if (!inList(words[j], kGradable) &&
                    words[j] != "luce" && words[j] != "wash")
                    break;
            }
            continue;
        }
        // EN: so + gradable + that. Bare "so that" is a
        // discourse marker (converse8), not claimed.
        if (w == "so" && inList(at(i + 1), kGradable)) {
            for (std::size_t j = i + 2; j < words.size() && j <= i + 3; ++j)
                if (words[j] == "that") {
                    addTarget("so " + at(i + 1) + " that");
                    break;
                }
            continue;
        }
        // EN: such a/an ... that (within 4 words).
        if (w == "such" && (at(i + 1) == "a" || at(i + 1) == "an")) {
            for (std::size_t j = i + 2; j < words.size() && j <= i + 5; ++j)
                if (words[j] == "that") {
                    addTarget("such that");
                    break;
                }
            continue;
        }
        // Excess: troppo + gradable + per, too + gradable + to.
        // Riding on an imperative it is the stated reason and
        // is clear; alone it is a withheld statement. The bare
        // threshold claim itself is converse11/13.
        if ((w == "troppo" && inList(at(i + 1), kGradable) &&
             at(i + 2) == "per") ||
            (w == "too" && inList(at(i + 1), kGradable) &&
             at(i + 2) == "to")) {
            std::string form = w + " " + at(i + 1) + " " + at(i + 2);
            if (imperative)
                add(ResKind::ExcessResult, form,
                    {"stated reason for the instruction"}, true, false);
            else
                add(ResKind::ExcessResult, form,
                    {"excess description"}, false, false);
            continue;
        }
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == ResKind::ResultStatement) r.withhold = true;
        if (f.kind == ResKind::ExcessResult && !f.resolved)
            r.withhold = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "resultative: outcome stated, at what level?"
        : r.withhold ? "resultative statement, no instruction stated"
                     : "resultative settled by stated level or reason";
    return r;
}

}  // namespace lumen::converse24
