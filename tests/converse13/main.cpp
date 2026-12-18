// converse13 tests: selection, sequence, approximation, focus,
// degree, fade/timing.
#include "lumen/converse13/converse13.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::converse13;

static int checks = 0, failures = 0;
static void check(bool ok, const char* name) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL: %s\n", name); }
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }
static bool idxEq(const SelectionReport& r, std::vector<int> want) {
    return r.indices == want;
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
    check(parseDecimal("2,5") && near(*parseDecimal("2,5"), 2.5),
          "decimal comma");
    check(!parseDecimal("21:30"), "clock not decimal");

    // ---- selection: ordinals
    {
        auto r = analyzeSelection("Accendi il terzo wash", 8);
        check(r.kind == SelKind::Ordinal && idxEq(r, {3}), "terzo wash");
        check(!r.outOfRange && !r.needsClarification, "terzo in range");
    }
    check(idxEq(analyzeSelection("la prima luce", 8), {1}), "prima luce");
    check(idxEq(analyzeSelection("the second fixture", 8), {2}),
          "second fixture EN");
    check(idxEq(analyzeSelection("accendi l'ultimo wash", 8), {8}),
          "ultimo needs universe resolved");
    check(idxEq(analyzeSelection("il penultimo wash", 8), {7}),
          "penultimo");
    {
        auto r = analyzeSelection("l'ultimo wash");
        check(r.needsUniverse && r.indices.empty(), "ultimo no universe");
    }
    {
        auto r = analyzeSelection("il decimo wash", 8);
        check(r.outOfRange && r.indices.empty() &&
                  r.needsClarification,
              "decimo of 8 out of range, not clipped");
    }
    check(analyzeSelection("Prima accendi il wash, poi lo spot", 8).kind ==
              SelKind::None,
          "prima sequence not ordinal");
    check(analyzeSelection("Secondo me va bene così", 8).kind ==
              SelKind::None,
          "secondo me not ordinal");
    check(analyzeSelection("Aspetta un secondo", 8).kind == SelKind::None,
          "un secondo is time");
    check(analyzeSelection("Accendi i wash", 8).kind == SelKind::None,
          "no selection");

    // ---- selection: ranges
    {
        auto r = analyzeSelection("Accendi dal 3 al 7", 8);
        check(r.kind == SelKind::Range && idxEq(r, {3,4,5,6,7}),
              "dal 3 al 7 inclusive");
        check(r.inclusive && !r.reversed, "range flags");
    }
    check(idxEq(analyzeSelection("wash 3-7 al 50%", 8), {3,4,5,6,7}),
          "hyphen range");
    check(idxEq(analyzeSelection("from 2 to 4", 8), {2,3,4}),
          "from-to EN");
    {
        auto r = analyzeSelection("dal 7 al 3", 8);
        check(r.reversed && idxEq(r, {7,6,5,4,3}),
              "reversed range keeps descending order");
    }
    {
        auto r = analyzeSelection("dal 6 al 12", 8);
        check(r.outOfRange && r.needsClarification &&
                  idxEq(r, {6,7,8}),
              "range beyond universe flagged");
    }

    // ---- selection: first/last-N, parity, step
    check(idxEq(analyzeSelection("i primi tre wash", 8), {1,2,3}),
          "primi tre");
    check(idxEq(analyzeSelection("the first three fixtures", 8), {1,2,3}),
          "first three EN");
    check(idxEq(analyzeSelection("gli ultimi due wash", 8), {7,8}),
          "ultimi due");
    {
        auto r = analyzeSelection("gli ultimi due wash");
        check(r.kind == SelKind::LastN && r.needsUniverse,
              "last-N needs universe");
    }
    check(analyzeSelection("i primi dieci wash", 8).outOfRange,
          "primi dieci of 8 out of range");
    check(idxEq(analyzeSelection("accendi i wash pari", 8), {2,4,6,8}),
          "pari");
    check(idxEq(analyzeSelection("accendi i wash dispari", 8), {1,3,5,7}),
          "dispari not also pari");
    check(idxEq(analyzeSelection("the odd ones", 7), {1,3,5,7}),
          "odd ones EN");
    check(analyzeSelection("that's odd", 8).kind == SelKind::None,
          "odd as strange selects nothing");
    check(analyzeSelection("i pari", 0).needsUniverse,
          "parity needs universe");
    {
        auto r = analyzeSelection("uno sì uno no", 8);
        check(r.kind == SelKind::Alternating && idxEq(r, {1,3,5,7}),
              "uno si uno no");
        check(r.ambiguousStart && r.needsClarification,
              "alternating start ambiguous");
    }
    {
        auto r = analyzeSelection(
            "uno sì uno no partendo dal secondo", 8);
        check(idxEq(r, {2,4,6,8}) && !r.ambiguousStart,
              "alternating stated start");
    }
    {
        auto r = analyzeSelection("ogni tre wash", 10);
        check(r.kind == SelKind::Step && r.step == 3 &&
                  idxEq(r, {1,4,7,10}),
              "ogni tre");
    }
    check(idxEq(analyzeSelection("every third fixture", 9), {1,4,7}),
          "every third EN");

    // ---- sequence
    {
        auto r = analyzeSequence(
            "Prima accendi il wash, poi alza lo spot, infine apri il sipario");
        check(r.ordered && r.kind == SeqKind::Ordered, "prima poi infine");
        check(r.steps.size() == 3, "three steps");
        check(r.steps.size() == 3 &&
                  r.steps[0].text.find("accendi") != std::string::npos &&
                  r.steps[2].text.find("sipario") != std::string::npos,
              "step texts marker-stripped");
        check(!r.conflicting && !r.needsClarification, "ordered clean");
    }
    {
        auto r = analyzeSequence("First the wash, then the spot");
        check(r.ordered && r.steps.size() == 2, "first then EN");
    }
    {
        auto r = analyzeSequence("Accendi wash e spot contemporaneamente");
        check(r.simultaneous && r.kind == SeqKind::Simultaneous,
              "contemporaneamente");
    }
    {
        auto r = analyzeSequence("Accendili uno alla volta");
        check(r.oneAtATime && r.kind == SeqKind::OneAtATime,
              "uno alla volta");
    }
    {
        auto r = analyzeSequence(
            "Accendili contemporaneamente, uno alla volta");
        check(r.conflicting && r.needsClarification,
              "simultaneous + one-at-a-time conflicts");
    }
    {
        auto r = analyzeSequence("Spegnili in ordine inverso");
        check(r.reverseOrder && r.kind == SeqKind::Reverse,
              "ordine inverso");
    }
    {
        auto r = analyzeSequence(
            "Prima il wash, poi aspetta 2 secondi e alza lo spot");
        check(r.waitSeconds && near(*r.waitSeconds, 2.0), "wait 2s");
    }
    {
        auto r = analyzeSequence("Pausa di un minuto tra le cue");
        check(r.waitSeconds && near(*r.waitSeconds, 60.0),
              "pausa un minuto");
    }
    check(analyzeSequence("Prima accendi il wash").incomplete,
          "prima alone incomplete");
    check(analyzeSequence("Accendi il wash e lo spot").kind ==
              SeqKind::None,
          "bare list is coordination not sequence");
    check(analyzeSequence("La prima luce è rossa").kind == SeqKind::None,
          "la prima luce not sequence");
    check(!analyzeSequence("Accendi dopo 2 secondi").ordered,
          "dopo + duration is delay not sequence");

    // ---- approximation
    {
        auto r = analyzeApproximation("Metti circa 50");
        check(r.kind == ApproxKind::About && r.value && near(*r.value, 50),
              "circa 50");
        check(r.lo && r.hi && near(*r.lo, 45) && near(*r.hi, 55),
              "circa interval +-10%");
        check(!r.exact && near(r.toleranceFraction, 0.10),
              "circa not exact");
    }
    {
        auto r = analyzeApproximation("Metti 50 circa");
        check(r.kind == ApproxKind::About && r.lo && near(*r.lo, 45),
              "50 circa postposed");
    }
    {
        auto r = analyzeApproximation("About fifty percent");
        check(r.kind == ApproxKind::About && r.value &&
                  near(*r.value, 50),
              "about fifty EN word number");
    }
    {
        auto r = analyzeApproximation("Siamo quasi a 100");
        check(r.kind == ApproxKind::Almost && r.hi && near(*r.hi, 100) &&
                  r.strictHi && r.lo && near(*r.lo, 90),
              "quasi 100 below, strict");
    }
    {
        auto r = analyzeApproximation("Almeno 60");
        check(r.kind == ApproxKind::AtLeast && r.lo && near(*r.lo, 60) &&
                  !r.hi && !r.strictLo,
              "almeno lower bound");
    }
    {
        auto r = analyzeApproximation("Al massimo 80");
        check(r.kind == ApproxKind::AtMost && r.hi && near(*r.hi, 80) &&
                  !r.lo,
              "al massimo upper bound");
    }
    {
        auto r = analyzeApproximation("Più di 50");
        check(r.kind == ApproxKind::MoreThan && r.strictLo,
              "piu di strict");
    }
    {
        auto r = analyzeApproximation("Poco più di 50");
        check(r.kind == ApproxKind::SlightlyMore && r.lo &&
                  near(*r.lo, 50) && r.strictLo && r.hi &&
                  near(*r.hi, 55),
              "poco piu di bounded slight");
    }
    {
        auto r = analyzeApproximation("Esattamente 50");
        check(r.kind == ApproxKind::Exact && r.exact && r.lo && r.hi &&
                  near(*r.lo, 50) && near(*r.hi, 50),
              "esattamente pins interval");
    }
    {
        auto r = analyzeApproximation("Almeno 60 e al massimo 50");
        check(r.emptyInterval && r.needsClarification,
              "empty interval flagged");
    }
    {
        auto r = analyzeApproximation("Almeno 40 e al massimo 60");
        check(!r.emptyInterval && r.lo && r.hi && near(*r.lo, 40) &&
                  near(*r.hi, 60),
              "bounded both sides");
    }
    {
        auto r = analyzeApproximation("Una cinquantina di wash");
        check(r.kind == ApproxKind::Collective && r.value &&
                  near(*r.value, 50) && r.vague && r.lo &&
                  near(*r.lo, 40) && r.hi && near(*r.hi, 60),
              "cinquantina collective wide");
    }
    {
        auto r = analyzeApproximation("Mettilo circa lì");
        check(r.vague && r.needsClarification && !r.value,
              "circa no number vague");
    }
    check(analyzeApproximation("Metti a 50").kind == ApproxKind::None,
          "bare number no approximation marker");

    // ---- focus
    {
        auto r = analyzeFocus("Accendi solo il wash");
        check(r.kind == FocusKind::Exclusive && r.exclusive,
              "solo exclusive");
        check(r.focused.find("wash") != std::string::npos,
              "solo focused wash");
        check(!r.scopeAmbiguous, "solo + noun unambiguous");
    }
    {
        auto r = analyzeFocus("Voglio solo accendere il wash", 0.9);
        check(r.scopeAmbiguous && r.needsClarification,
              "solo + verb scope ambiguous at stakes");
        check(!analyzeFocus("Voglio solo accendere il wash", 0.1)
                   .needsClarification,
              "scope ambiguity low stakes no gate");
    }
    {
        auto r = analyzeFocus("Accendi anche lo spot");
        check(r.kind == FocusKind::Additive && r.additive &&
                  !r.exclusive,
              "anche additive");
    }
    {
        auto r = analyzeFocus("Non solo il wash, ma anche lo spot");
        check(!r.exclusive && r.additive, "non solo ma anche additive");
        check(r.focused.find("spot") != std::string::npos,
              "non solo focus is the anche part");
    }
    {
        auto r = analyzeFocus("Accendi perfino il fondale");
        check(r.kind == FocusKind::ScalarEven && r.scalar && r.additive,
              "perfino scalar");
    }
    {
        auto r = analyzeFocus("Non si vede neppure il wash");
        check(r.kind == FocusKind::NegativeAdditive && r.negated,
              "neppure negative additive");
    }
    check(analyzeFocus("Lavora da solo").kind == FocusKind::None,
          "da solo alone not focus");
    check(analyzeFocus("Un solo wash è acceso").kind == FocusKind::None,
          "un solo single not focus");
    check(analyzeFocus("Only the wash, please").exclusive,
          "only EN exclusive");
    check(analyzeFocus("Turn on the spot too").additive, "too EN additive");
    {
        auto r = analyzeFocus("Accendi solo anche il wash");
        check(r.conflicting && r.needsClarification,
              "solo + anche conflicts");
    }

    // ---- degree
    {
        auto r = analyzeDegree("È appena visibile");
        check(r.kind == DegreeKind::Barely && r.barely && r.intensity &&
                  near(*r.intensity, 0.10),
              "appena barely");
        check(r.attribute == "visibile", "degree attribute");
    }
    check(analyzeDegree("Poco luminoso").kind == DegreeKind::Slight,
          "poco slight");
    {
        auto r = analyzeDegree("Molto luminoso");
        check(r.kind == DegreeKind::Much && r.intensity &&
                  near(*r.intensity, 0.85) && !r.needsReference,
              "molto much no reference needed");
    }
    {
        auto r = analyzeDegree("Troppo luminoso");
        check(r.kind == DegreeKind::Excessive && r.excessive &&
                  r.needsReference,
              "troppo excessive needs reference");
    }
    {
        auto r = analyzeDegree("Abbastanza luminoso");
        check(r.kind == DegreeKind::Enough && r.sufficient &&
                  r.needsReference,
              "abbastanza sufficient needs reference");
    }
    {
        auto r = analyzeDegree("Non abbastanza luminoso");
        check(r.kind == DegreeKind::Insufficient && r.insufficient &&
                  !r.sufficient,
              "non abbastanza insufficient");
    }
    {
        auto r = analyzeDegree("Troppo poco luminoso");
        check(r.insufficient && !r.excessive,
              "troppo poco insufficient not excessive");
    }
    {
        auto r = analyzeDegree("Non molto luminoso");
        check(r.negated && r.intensity && *r.intensity < 0.5,
              "non molto lowered");
    }
    check(analyzeDegree("Molti wash sono accesi").kind == DegreeKind::None,
          "molti wash quantity not degree");
    check(analyzeDegree("Very bright").kind == DegreeKind::Much,
          "very EN");
    check(analyzeDegree("Too bright").excessive, "too EN excessive");
    check(analyzeDegree("Appena visibile, anzi troppo luminoso")
              .conflicting,
          "appena + troppo conflicts");
    check(analyzeDegree("Il wash è rosso").kind == DegreeKind::None,
          "no degree marker");

    // ---- timing
    {
        auto r = analyzeTiming("Fade in in 3 secondi");
        check(r.kind == FadeKind::FadeIn && r.durationSec &&
                  near(*r.durationSec, 3.0),
              "fade in duration");
        check(!r.delaySec && !r.holdSec, "duration is not delay/hold");
    }
    {
        auto r = analyzeTiming("Dissolvenza in uscita di 2 minuti");
        check(r.kind == FadeKind::FadeOut && r.durationSec &&
                  near(*r.durationSec, 120.0),
              "fade out minutes");
    }
    {
        auto r = analyzeTiming("Accendi dopo 2 secondi");
        check(r.delaySec && near(*r.delaySec, 2.0) && !r.durationSec,
              "dopo delay");
    }
    {
        auto r = analyzeTiming("Mantieni per 5 secondi");
        check(r.holdSec && near(*r.holdSec, 5.0) && !r.durationSec,
              "per hold");
    }
    {
        auto r = analyzeTiming(
            "Dissolvenza incrociata in 4 secondi dopo 1 secondo");
        check(r.kind == FadeKind::Crossfade && r.durationSec &&
                  near(*r.durationSec, 4.0) && r.delaySec &&
                  near(*r.delaySec, 1.0),
              "crossfade duration + delay distinct");
    }
    {
        auto r = analyzeTiming("Scendi a nero e risali in 2 secondi");
        check(r.kind == FadeKind::DipToBlack, "dip to black");
    }
    {
        auto r = analyzeTiming("Accendilo di colpo");
        check(r.kind == FadeKind::Snap && r.snap && r.durationSec &&
                  near(*r.durationSec, 0.0),
              "snap zero duration");
    }
    check(analyzeTiming("Snap in 3 secondi").conflicting,
          "snap + duration conflicts");
    {
        auto r = analyzeTiming("Fade in 500ms");
        check(r.durationSec && near(*r.durationSec, 0.5),
              "attached ms");
    }
    {
        auto r = analyzeTiming("Dissolvenza di tre secondi");
        check(r.durationSec && near(*r.durationSec, 3.0) &&
                  r.kind == FadeKind::None,
              "generic fade duration, no invented direction");
    }
    {
        auto r = analyzeTiming("Strobo a 10 Hz");
        check(r.kind == FadeKind::Strobe && r.rateHz &&
                  near(*r.rateHz, 10.0) && r.periodSec &&
                  near(*r.periodSec, 0.1),
              "strobe hz period");
        check(r.flashRisk && r.needsClarification,
              "strobe >3Hz flash risk");
    }
    {
        auto r = analyzeTiming("Lampeggia 2 volte al secondo");
        check(r.rateHz && near(*r.rateHz, 2.0) && !r.flashRisk,
              "2 flashes/s no risk flag");
    }
    {
        auto r = analyzeTiming("Chase a 120 bpm");
        check(r.bpm && near(*r.bpm, 120.0) && r.periodSec &&
                  near(*r.periodSec, 0.5),
              "bpm period");
    }
    {
        auto r = analyzeTiming("Alzalo lentamente", 0.9);
        check(r.vagueDuration && r.suggestedDurationSec &&
                  near(*r.suggestedDurationSec, 5.0) &&
                  r.needsClarification,
              "lentamente vague at stakes");
        check(!analyzeTiming("Alzalo lentamente", 0.1)
                   .needsClarification,
              "lentamente low stakes no gate");
    }
    {
        auto r = analyzeTiming("Alzalo lentamente in 6 secondi");
        check(!r.vagueDuration && r.durationSec &&
                  near(*r.durationSec, 6.0),
              "stated duration beats manner");
    }
    check(analyzeTiming("Fade in e fade out insieme").conflicting,
          "in+out no crossfade conflicts");
    check(!analyzeTiming("Fade in, poi fade out").conflicting,
          "in then out sequenced ok");
    check(analyzeTiming("Accendi il wash").kind == FadeKind::None,
          "no timing marker");

    std::printf("converse13: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
