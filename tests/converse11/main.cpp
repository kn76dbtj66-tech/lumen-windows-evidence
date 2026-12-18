// converse11 tests: conditionals, quantifiers, relative time,
// negation, comparison, quotation.
#include "lumen/converse11/converse11.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse11;

static int checks = 0, failures = 0;
static void check(bool ok, const char* name) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL: %s\n", name); }
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }
static const QuantExpr* findQuant(const QuantReport& r, QuantKind k) {
    for (auto& e : r.items) if (e.kind == k) return &e;
    return nullptr;
}
static const TemporalExpr* findTemp(const TemporalReport& r, TemporalKind k) {
    for (auto& e : r.items) if (e.kind == k) return &e;
    return nullptr;
}

int main() {
    // ---- utils
    check(foldText("Perché È così") == "perche e cosi", "fold accents");
    check(trim("  x \n") == "x", "trim");
    check(unescapeField(escapeField("a\tb,c\\d")) ==
              std::optional<std::string>("a\tb,c\\d"), "escape roundtrip");
    check(!unescapeField("bad\\x"), "unescape rejects bad");
    check(clamp01(-1) == 0 && clamp01(2) == 1, "clamp01");
    check(containsPhrase("alcuni wash", "alcuni"), "phrase match");
    check(!containsPhrase("qualcuni", "alcuni"), "phrase boundary");
    {
        std::string s = withChecksum("body\t1\n");
        check(stripChecksum(s) == std::optional<std::string>("body\t1\n"),
              "checksum roundtrip");
        s[0] = 'X';
        check(!stripChecksum(s), "checksum tamper rejected");
    }
    check(parseWordNumber("tre") == std::optional<long long>(3), "word tre");
    check(parseWordNumber("twelve") == std::optional<long long>(12),
          "word twelve");
    check(parseWordNumber("42") == std::optional<long long>(42), "digits");
    check(!parseWordNumber("wash"), "non-number rejected");

    // ---- conditionals
    {
        auto r = analyzeConditional("Se piove, chiudiamo il tetto");
        check(r.kind == CondKind::Open, "se open");
        check(r.antecedent == "piove", "antecedent first");
        check(r.consequent == "chiudiamo il tetto", "consequent after comma");
        check(r.hypotheticalOnly, "open hypothetical");
        check(!r.needsClarification, "complete conditional");
    }
    {
        auto r = analyzeConditional("Chiudiamo il tetto se piove");
        check(r.kind == CondKind::Open, "se trailing open");
        check(r.antecedent == "piove", "trailing antecedent");
        check(r.consequent == "chiudiamo il tetto", "leading consequent");
    }
    {
        auto r = analyzeConditional("Se non piove, allora apriamo");
        check(r.antecedentNegated, "antecedent negated");
        check(r.consequent == "apriamo", "allora stripped");
    }
    {
        auto r = analyzeConditional(
            "Se avessi saputo, avrei alzato il wash");
        check(r.kind == CondKind::Counterfactual, "counterfactual IT");
        check(r.hypotheticalOnly, "counterfactual hypothetical");
    }
    {
        auto r = analyzeConditional("If it were brighter, we would see it");
        check(r.kind == CondKind::Counterfactual, "counterfactual EN were");
    }
    {
        auto r = analyzeConditional("Anche se piove, lo show continua");
        check(r.kind == CondKind::Concessive, "anche se concessive");
        check(r.antecedent == "piove", "concessive antecedent");
    }
    {
        auto r = analyzeConditional("Fa come se fosse buio");
        check(r.kind == CondKind::Simile, "come se simile");
        check(r.hypotheticalOnly, "simile hypothetical");
    }
    {
        auto r = analyzeConditional("Buio perché la cue è finita");
        check(r.kind == CondKind::Causal, "perche causal");
        check(!r.hypotheticalOnly, "causal asserted");
        check(r.antecedent == "la cue e finita", "cause clause");
    }
    check(analyzeConditional("Perché il wash è blu?").kind == CondKind::None,
          "why question not causal");
    check(analyzeConditional("Chiedi se è pronto").kind == CondKind::None,
          "embedded se not conditional");
    check(analyzeConditional("Non so se viene").kind == CondKind::None,
          "non so se embedded");
    {
        auto r = analyzeConditional("Ogni volta che parte la cue, buio");
        check(r.kind == CondKind::Habitual, "ogni volta habitual");
    }
    {
        auto r = analyzeConditional("Se piove.");
        check(r.needsClarification, "fragment needs clarification");
        check(r.consequent.empty(), "fragment no consequent");
    }
    {
        auto r = analyzeConditional("Apriamo a meno che piova");
        check(r.kind == CondKind::Open, "a meno che open");
        check(r.antecedentNegated, "unless flips antecedent polarity");
    }
    {
        auto r = analyzeConditional("Se A, se B, allora C");
        check(r.nestingLevel >= 2, "nesting counted");
    }
    check(analyzeConditional("Alza il wash").kind == CondKind::None,
          "plain imperative no conditional");
    check(analyzeConditional("").kind == CondKind::None, "empty conditional");

    // ---- quantifiers
    {
        auto r = analyzeQuantifiers("Tutti i wash sono pronti");
        auto* e = findQuant(r, QuantKind::Universal);
        check(e && e->coverage && near(*e->coverage, 1.0), "tutti coverage 1");
        check(r.distributiveAmbiguous, "tutti distributive ambiguous");
        check(!r.requiresConfirmation, "low stakes no confirmation");
    }
    check(analyzeQuantifiers("Spegni tutti gli spot", 0.9)
              .requiresConfirmation,
          "universal high stakes confirmation");
    {
        auto r = analyzeQuantifiers("Ciascuno controlli il suo wash");
        auto* e = findQuant(r, QuantKind::Universal);
        check(e && e->distributive, "ciascuno distributive");
        check(!r.distributiveAmbiguous, "ciascuno not ambiguous");
    }
    {
        auto r = analyzeQuantifiers("Tutti insieme alziamo i wash");
        auto* e = findQuant(r, QuantKind::Universal);
        check(e && e->collective, "tutti insieme collective");
        check(!r.distributiveAmbiguous, "collective not ambiguous");
    }
    {
        auto r = analyzeQuantifiers("Alcuni wash sono blu");
        auto* e = findQuant(r, QuantKind::Existential);
        check(e && e->vague, "alcuni vague existential");
        check(e && e->coverage && *e->coverage < 0.5, "alcuni coverage");
    }
    {
        auto r = analyzeQuantifiers("Nessuno spot è acceso");
        auto* e = findQuant(r, QuantKind::Negative);
        check(e && e->coverage && near(*e->coverage, 0.0), "nessuno zero");
    }
    {
        auto r = analyzeQuantifiers("Quasi tutti i wash sono pronti");
        check(r.items.size() == 1, "quasi tutti consumed once");
        check(r.widestCoverage && near(*r.widestCoverage, 0.9),
              "quasi tutti 0.9");
    }
    {
        auto r = analyzeQuantifiers("La maggior parte dei wash è pronta");
        check(r.widestCoverage && near(*r.widestCoverage, 0.75),
              "maggior parte 0.75");
    }
    {
        auto r = analyzeQuantifiers("Tutti non sono pronti");
        check(r.scopeAmbiguous, "tutti non scope ambiguous");
    }
    {
        auto r = analyzeQuantifiers("Ogni operatore ha un wash");
        check(r.scopeAmbiguous || findQuant(r, QuantKind::Universal),
              "ogni universal present");
    }
    {
        auto r = analyzeQuantifiers("Almeno tre wash accesi");
        auto* e = findQuant(r, QuantKind::Cardinal);
        check(e && e->lowerBound && *e->lowerBound == 3, "almeno tre bound");
    }
    {
        auto r = analyzeQuantifiers("Più di tre wash");
        auto* e = findQuant(r, QuantKind::Cardinal);
        check(e && e->lowerBound && *e->lowerBound == 4, "piu di tre strict");
    }
    {
        auto r = analyzeQuantifiers("Al massimo cinque spot");
        auto* e = findQuant(r, QuantKind::Cardinal);
        check(e && e->upperBound && *e->upperBound == 5, "al massimo cinque");
    }
    {
        auto r = analyzeQuantifiers("Tre wash blu");
        auto* e = findQuant(r, QuantKind::Cardinal);
        check(e && e->lowerBound && *e->lowerBound == 3 &&
                  e->upperBound && *e->upperBound == 3,
              "bare cardinal tre wash");
    }
    check(findQuant(analyzeQuantifiers("Tra 5 minuti"), QuantKind::Cardinal) ==
              nullptr,
          "time unit not cardinal");
    {
        auto r = analyzeQuantifiers("Entrambi gli spot sono pronti");
        auto* e = findQuant(r, QuantKind::Universal);
        check(e && e->lowerBound && *e->lowerBound == 2, "entrambi = 2");
    }
    check(analyzeQuantifiers("Il wash è blu").items.empty(),
          "no quantifier plain");
    check(analyzeQuantifiers("").items.empty(), "empty quantifiers");

    // ---- temporal (anchor: 2026-12-17 12:00:00 UTC)
    const long long anchor = 1797518400LL;  // arbitrary fixed epoch
    {
        auto r = analyzeTemporal("Tra 5 minuti buio", anchor);
        auto* e = findTemp(r, TemporalKind::Point);
        check(e && e->offsetSeconds && *e->offsetSeconds == 300,
              "tra 5 minuti +300");
        check(r.resolvedEpoch && *r.resolvedEpoch == anchor + 300,
              "resolved epoch");
        check(r.hasFuture && !r.hasPast, "future direction");
    }
    {
        auto r = analyzeTemporal("In ten minutes", anchor);
        auto* e = findTemp(r, TemporalKind::Point);
        check(e && e->offsetSeconds && *e->offsetSeconds == 600,
              "in ten minutes EN");
    }
    {
        auto r = analyzeTemporal("Due ore fa era acceso", anchor);
        auto* e = findTemp(r, TemporalKind::Point);
        check(e && e->offsetSeconds && *e->offsetSeconds == -7200,
              "due ore fa past");
        check(r.hasPast, "hasPast");
    }
    {
        auto r = analyzeTemporal("Domani rifacciamo la cue", anchor);
        auto* e = findTemp(r, TemporalKind::Point);
        check(e && e->offsetSeconds && *e->offsetSeconds == 86400, "domani");
    }
    {
        auto r = analyzeTemporal("Dopodomani", anchor);
        auto* e = findTemp(r, TemporalKind::Point);
        check(e && e->offsetSeconds && *e->offsetSeconds == 172800,
              "dopodomani not domani");
    }
    {
        auto r = analyzeTemporal("Per tre minuti resta blu", anchor);
        auto* e = findTemp(r, TemporalKind::Duration);
        check(e && e->durationSeconds && *e->durationSeconds == 180,
              "per tre minuti duration");
        check(!r.resolvedEpoch, "duration does not resolve epoch");
    }
    {
        auto r = analyzeTemporal("Entro 10 minuti deve essere pronto",
                                 anchor);
        auto* e = findTemp(r, TemporalKind::Deadline);
        check(e && e->offsetSeconds && *e->offsetSeconds == 600,
              "entro deadline");
    }
    {
        auto r = analyzeTemporal("Ogni 30 secondi lampeggia", anchor);
        auto* e = findTemp(r, TemporalKind::Recurring);
        check(e && e->durationSeconds && *e->durationSeconds == 30,
              "ogni recurring");
    }
    {
        auto r = analyzeTemporal("Presto buio", anchor);
        check(r.ambiguous, "presto vague ambiguous");
        check(!r.resolvedEpoch, "vague not resolved");
    }
    {
        // Anchor at a known UTC time of day: use epoch of a day
        // boundary + 12h so 21:30 is 9.5h ahead.
        long long noon = anchor - (anchor % 86400) + 43200;
        auto r = analyzeTemporal("Alle 21:30 buio", noon);
        auto* e = findTemp(r, TemporalKind::Point);
        check(e && e->offsetSeconds &&
                  *e->offsetSeconds == (21 * 3600 + 1800) - 43200,
              "alle 21:30 same day");
        auto r2 = analyzeTemporal("Alle 9:00 buio", noon);
        auto* e2 = findTemp(r2, TemporalKind::Point);
        check(e2 && e2->offsetSeconds &&
                  *e2->offsetSeconds == 86400 - (43200 - 32400),
              "alle 9 next day");
        auto r3 = analyzeTemporal("At 9pm blackout", noon);
        auto* e3 = findTemp(r3, TemporalKind::Point);
        check(e3 && e3->offsetSeconds && *e3->offsetSeconds == 32400,
              "at 9pm");
    }
    {
        auto r = analyzeTemporal("Adesso buio", anchor);
        auto* e = findTemp(r, TemporalKind::Point);
        check(e && e->offsetSeconds && *e->offsetSeconds == 0, "adesso zero");
    }
    {
        auto r = analyzeTemporal("Prima della cue controlla la patch",
                                 anchor);
        check(findTemp(r, TemporalKind::Sequence) != nullptr,
              "prima sequence");
        check(r.ambiguous, "sequence vague");
    }
    check(analyzeTemporal("Il wash è blu", anchor).items.empty(),
          "no temporal plain");
    check(analyzeTemporal("", anchor).items.empty(), "empty temporal");

    // ---- negation
    {
        auto r = analyzeNegation("Il wash non è blu");
        check(r.kind == NegKind::Plain && r.negated, "plain non");
        check(r.scopeText.find("non") == 0, "scope starts at non");
    }
    {
        auto r = analyzeNegation("Non vedo niente");
        check(r.kind == NegKind::NegativeConcord, "concord niente");
        check(r.negated, "concord stays negative");
    }
    {
        auto r = analyzeNegation("Non è mai pronto");
        check(r.kind == NegKind::NegativeConcord && r.negated,
              "concord mai");
    }
    {
        auto r = analyzeNegation("Nessuno è pronto");
        check(r.negated, "nessuno alone negative");
    }
    {
        auto r = analyzeNegation("Non è vero che non è pronto");
        check(r.kind == NegKind::DoubleNegation, "double non");
        check(!r.negated, "double non cancels");
    }
    {
        auto r = analyzeNegation("Non male questo wash");
        check(r.kind == NegKind::Litotes, "litotes non male");
        check(!r.negated, "litotes weakly positive");
        check(r.strength < 0.5, "litotes weak strength");
    }
    {
        auto r = analyzeNegation("Non solo blu, ma anche verde");
        check(r.kind == NegKind::Exceptive, "non solo exceptive");
        check(!r.negated, "exceptive not negated");
    }
    {
        auto r = analyzeNegation("Senza luce non si vede");
        check(r.negated, "senza + non negative");
        check(r.markerCount >= 2, "privative counted");
    }
    {
        auto r = analyzeNegation("Palco senza wash");
        check(r.kind == NegKind::Privative && r.negated, "privative senza");
    }
    {
        auto r = analyzeNegation("Non è affatto pronto");
        check(r.strength > 0.9, "affatto strong");
    }
    {
        auto r = analyzeNegation("It is hardly bright");
        check(r.negated && r.strength < 0.5, "hardly weak negation");
    }
    {
        auto r = analyzeNegation("Don't turn it off");
        check(r.negated, "n't negation");
    }
    {
        auto r = analyzeNegation("Tutti non sono pronti");
        check(r.scopeAmbiguous, "negation x universal ambiguous");
    }
    {
        auto r = analyzeNegation("Non lo faccio perché è tardi");
        check(r.scopeAmbiguous, "negation x perche ambiguous");
    }
    check(analyzeNegation("Il wash è blu").kind == NegKind::None,
          "no negation plain");
    check(!analyzeNegation("").negated, "empty negation");

    // ---- comparison
    {
        auto r = analyzeComparisons("Più luminoso di prima");
        check(r.items.size() == 1, "comparative one item");
        check(r.items[0].kind == CompKind::Comparative &&
                  r.items[0].direction == 1, "piu direction +1");
        check(r.items[0].attribute == "luminoso", "attribute luminoso");
        check(r.items[0].standard == "prima", "standard prima");
        check(!r.elliptical, "with standard not elliptical");
    }
    {
        auto r = analyzeComparisons("Meno luminoso dello spot");
        check(!r.items.empty() && r.items[0].direction == -1,
              "meno direction -1");
    }
    {
        auto r = analyzeComparisons("Rendilo più luminoso");
        check(r.elliptical && r.needsReference,
              "elliptical needs reference");
    }
    {
        auto r = analyzeComparisons("Il più luminoso dei wash");
        check(!r.items.empty() &&
                  r.items[0].kind == CompKind::Superlative,
              "il piu superlative");
    }
    {
        auto r = analyzeComparisons("Tanto luminoso quanto lo spot");
        check(!r.items.empty() && r.items[0].kind == CompKind::Equative,
              "tanto quanto equative");
        check(r.items[0].standard == "lo spot", "equative standard");
    }
    {
        auto r = analyzeComparisons("As bright as the spot");
        check(!r.items.empty() && r.items[0].kind == CompKind::Equative,
              "as as equative EN");
    }
    {
        auto r = analyzeComparisons("Brighter than before");
        check(!r.items.empty() &&
                  r.items[0].kind == CompKind::Comparative &&
                  r.items[0].standard == "before",
              "-er than comparative");
    }
    {
        auto r = analyzeComparisons("The brightest wash");
        check(!r.items.empty() &&
                  r.items[0].kind == CompKind::Superlative,
              "-est superlative");
    }
    {
        auto r = analyzeComparisons("Troppo luminoso");
        check(!r.items.empty() && r.items[0].kind == CompKind::Excess,
              "troppo excess");
    }
    {
        auto r = analyzeComparisons("Abbastanza luminoso");
        check(!r.items.empty() &&
                  r.items[0].kind == CompKind::Sufficiency,
              "abbastanza sufficiency");
    }
    {
        auto r = analyzeComparisons("Molto più luminoso di prima");
        check(!r.items.empty() && r.items[0].intensifier > 1.0,
              "molto piu intensifier");
    }
    {
        auto r = analyzeComparisons("Sempre più luminoso");
        check(!r.items.empty() && r.items[0].progressive,
              "sempre piu progressive");
    }
    {
        auto r = analyzeComparisons("Più migliore di prima");
        check(!r.items.empty() && r.items[0].malformed,
              "piu migliore malformed");
    }
    check(analyzeComparisons("Più di tre wash").items.empty(),
          "piu di tre is bound not comparison");
    check(analyzeComparisons("Il wash è blu").items.empty(),
          "no comparison plain");

    // ---- quotation
    {
        auto r = analyzeQuotation("Marco ha detto: \"Alza il wash\"");
        check(r.spans.size() == 1, "direct quote span");
        check(r.spans[0].kind == QuoteKind::DirectQuote, "direct kind");
        check(r.spans[0].text == "Alza il wash", "quoted text");
        check(r.containsQuotedCommand, "quoted imperative flagged");
        check(!r.executeQuoted, "quoted never executable");
        check(r.speaker && *r.speaker == "Marco", "speaker Marco");
        check(r.unquotedText.find("Alza") == std::string::npos,
              "unquoted excludes quote");
    }
    {
        auto r = analyzeQuotation("Ha detto «spegni lo spot»");
        check(r.spans.size() == 1 && r.containsQuotedCommand,
              "guillemet quoted command");
    }
    {
        auto r = analyzeQuotation("Marco ha detto che il wash è blu");
        check(r.spans.size() == 1 &&
                  r.spans[0].kind == QuoteKind::ReportedSpeech,
              "reported speech che");
        check(r.spans[0].text.find("blu") != std::string::npos,
              "reported clause text");
        check(r.speaker && *r.speaker == "Marco", "reported speaker");
        check(!r.containsQuotedCommand, "reported statement no command");
    }
    {
        auto r = analyzeQuotation("La parola \"wash\" è inglese");
        check(r.spans.size() == 1 &&
                  r.spans[0].kind == QuoteKind::Mention,
              "mention parola");
    }
    {
        auto r = analyzeQuotation("Il cosiddetto \"tecnico\" è arrivato");
        check(r.spans.size() == 1 &&
                  r.spans[0].kind == QuoteKind::Mention,
              "cosiddetto mention");
    }
    {
        auto r = analyzeQuotation("Un \"esperto\" ha toccato la patch");
        check(r.spans.size() == 1 &&
                  r.spans[0].kind == QuoteKind::ScareQuote,
              "scare quote single word");
        check(r.ambiguousMention, "scare quote ambiguous");
    }
    {
        auto r = analyzeQuotation("\"Alza il wash");
        check(r.unbalanced, "unbalanced quote");
        check(r.spans.empty(), "unbalanced no span");
    }
    {
        auto r = analyzeQuotation("Dice \"ha detto 'buio' ieri\"");
        check(r.spans.size() == 1, "straight outer quote only");
    }
    {
        auto r = analyzeQuotation("Alza il wash");
        check(r.spans.empty() && !r.containsQuotedCommand,
              "plain command not quoted");
        check(r.unquotedText == "Alza il wash", "unquoted passthrough");
    }
    {
        auto r = analyzeQuotation("Secondo Marco il wash è pronto");
        check(r.speaker && *r.speaker == "Marco", "secondo speaker");
    }
    check(analyzeQuotation("").spans.empty(), "empty quotation");

    std::printf("converse11: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
