// converse22 tests: conditional mood, dative, exclamative,
// instrumental vs comitative con/with.
#include "lumen/converse22/converse22.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse22;

static int checks = 0, failures = 0;
static void check(bool ok, const char* name) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL: %s\n", name); }
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

int main() {
    // ---- utils
    check(foldText("Perché È così") == "perche e cosi", "fold accents");
    check(trim("  x \n") == "x", "trim");
    check(unescapeField(escapeField("a\tb,c\\d")) ==
              std::optional<std::string>("a\tb,c\\d"), "escape roundtrip");
    check(!unescapeField("bad\\x"), "unescape rejects bad");
    check(clamp01(-1) == 0 && clamp01(2) == 1, "clamp01");
    check(containsPhrase("accendi il wash", "wash"), "phrase match");
    check(!containsPhrase("washington", "wash"), "phrase boundary");
    {
        std::string s = withChecksum("body\t1\n");
        check(stripChecksum(s) == std::optional<std::string>("body\t1\n"),
              "checksum roundtrip");
        s[0] = 'X';
        check(!stripChecksum(s), "checksum tamper rejected");
    }
    check(parseWordNumber("ottanta") == std::optional<long long>(80),
          "word ottanta");
    check(splitWords("a 50, b").size() == 3, "splitWords list comma");
    check(splitTabs("a\tb").size() == 2, "splitTabs");
    check(numericAnchor("su di 2,5") &&
              near(*numericAnchor("su di 2,5"), 2.5), "decimal anchor");
    check(!numericAnchor("un wash"), "article is not an anchor");
    check(hasImperativeVerb("accendi il wash"), "imperative lexicon");
    check(!hasImperativeVerb("il wash e acceso"), "statement no imperative");
    check(hasFixtureWord("con lo spot"), "fixture lexicon");
    check(fnv1a64("a") != fnv1a64("b"), "fnv distinct");

    // ---- conditional mood
    {
        auto r = analyzeConditional("accenderesti il wash?");
        check(r.kind == CondKind::PoliteQuestion, "accenderesti kind");
        check(r.needsClarification && r.ambiguous, "accenderesti gates");
        check(!r.withhold, "accenderesti not withheld");
    }
    check(analyzeConditional("spegneresti tutto?").needsClarification,
          "spegneresti gates");
    check(analyzeConditional("potresti accendere il wash?")
              .needsClarification, "potresti gates");
    check(!analyzeConditional("accenderesti il wash per favore?")
               .needsClarification, "per favore settles polite");
    check(analyzeConditional("accenderesti il wash per favore?").kind ==
              CondKind::PoliteQuestion, "settled polite still reported");
    check(analyzeConditional("accenderesti il wash se puoi?").kind ==
              CondKind::PoliteQuestion, "se puoi softener, still polite");
    check(analyzeConditional("se potessi accenderesti il wash").withhold,
          "stated condition hypothetical withheld");
    check(analyzeConditional("se potessi accenderesti il wash").kind ==
              CondKind::Hypothetical, "stated condition kind");
    check(analyzeConditional("accenderei il wash").withhold,
          "accenderei withheld");
    check(analyzeConditional("accenderebbe il wash").kind ==
              CondKind::Hypothetical, "third person hypothetical");
    check(analyzeConditional("farei buio").withhold, "farei withheld");
    check(analyzeConditional("avrei acceso il wash").kind ==
              CondKind::ConditionalPerfect, "avrei acceso kind");
    check(analyzeConditional("avrei acceso il wash").withhold,
          "conditional perfect withheld");
    check(analyzeConditional("potrei accendere il wash").kind ==
              CondKind::AbilityConditional, "potrei ability kind");
    check(analyzeConditional("potrei accendere il wash").withhold,
          "ability withheld");
    check(!analyzeConditional("vorrei il wash acceso").needsClarification,
          "vorrei fixture+state clear");
    check(analyzeConditional("vorrei il wash acceso").kind ==
              CondKind::DesireConditional, "vorrei kind");
    check(!analyzeConditional("vorrei accendere il wash")
               .needsClarification, "vorrei infinitive+fixture clear");
    check(!analyzeConditional("vorrei il wash a 50").needsClarification,
          "vorrei fixture+value clear");
    check(analyzeConditional("vorrei più luce").needsClarification,
          "vorrei vague gates");
    check(analyzeConditional("would you turn on the wash?")
              .needsClarification, "would you gates");
    check(!analyzeConditional("would you turn on the wash please?")
               .needsClarification, "please settles would you");
    check(analyzeConditional("could you dim the wash?")
              .needsClarification, "could you gates");
    check(analyzeConditional("I would turn on the wash").withhold,
          "I would withheld");
    check(analyzeConditional("I would have turned on the wash").kind ==
              CondKind::ConditionalPerfect, "would have kind");
    check(!analyzeConditional("I would like the wash on")
               .needsClarification, "would like settled clear");
    check(analyzeConditional("I would like more light")
              .needsClarification, "would like vague gates");
    check(analyzeConditional("I could turn on the wash").kind ==
              CondKind::AbilityConditional, "I could ability");
    check(analyzeConditional("ha detto che accenderebbe il wash")
              .kind == CondKind::None, "reported conditional not claimed");
    check(analyzeConditional("accendi il wash").kind == CondKind::None,
          "plain imperative not claimed");
    check(analyzeConditional("il faro è acceso").kind == CondKind::None,
          "faro noun not conditional");

    // ---- dative
    {
        auto r = analyzeDative("accendimi il wash");
        check(r.kind == DatKind::EncliticDative, "accendimi kind");
        check(r.needsClarification && r.ambiguous, "accendimi gates");
        check(!r.findings.empty() && r.findings[0].readings.size() == 3,
              "accendimi three readings");
    }
    check(analyzeDative("spegnimelo").needsClarification,
          "spegnimelo gates");
    check(analyzeDative("fammi luce").needsClarification, "fammi gates");
    check(analyzeDative("accendigli il wash").needsClarification,
          "accendigli gates");
    check(analyzeDative("alzami il master").needsClarification,
          "alzami gates");
    check(!analyzeDative("accendimi il wash per me").needsClarification,
          "per me settles enclitic");
    check(analyzeDative("mi accendi il wash?").kind ==
              DatKind::EthicalDative, "mi accendi kind");
    check(analyzeDative("mi accendi il wash?").needsClarification,
          "mi accendi gates");
    check(!analyzeDative("mi accendi il wash per favore?")
               .needsClarification, "per favore settles ethical");
    check(analyzeDative("mi si è spento il wash").kind ==
              DatKind::AdversativeReport, "mi si e spento kind");
    check(analyzeDative("mi si è spento il wash").withhold,
          "adversative withheld");
    check(analyzeDative("mi è caduto il faretto").withhold,
          "mi e caduto withheld");
    check(analyzeDative("the wash died on me").withhold,
          "died on me withheld");
    check(analyzeDative("accendi il wash per Marco").kind ==
              DatKind::ExplicitBenefactive, "per Marco kind");
    check(!analyzeDative("accendi il wash per Marco")
               .needsClarification, "per Marco clear");
    check(!analyzeDative("accendi il wash per il cantante")
               .needsClarification, "per il cantante clear");
    check(analyzeDative("dammi luce").kind == DatKind::None,
          "dammi recipient not claimed");
    check(analyzeDative("accendilo").kind == DatKind::None,
          "accusative clitic not claimed here");
    check(analyzeDative("accendi il wash per le 20").kind == DatKind::None,
          "per le 20 deadline not benefactive");

    // ---- exclamative
    {
        auto r = analyzeExclamative("che luce!");
        check(r.kind == ExclKind::NominalExclamative, "che luce kind");
        check(r.withhold, "che luce withheld");
        check(!r.needsClarification, "exclamative never gates");
    }
    check(analyzeExclamative("che bel wash!").withhold,
          "che bel wash withheld");
    check(analyzeExclamative("che bello!").kind ==
              ExclKind::DegreeExclamative, "che bello degree");
    check(analyzeExclamative("quanto è luminoso!").withhold,
          "quanto luminoso withheld");
    check(analyzeExclamative("come brilla!").kind ==
              ExclKind::DegreeExclamative, "come brilla degree");
    check(analyzeExclamative("what a cue!").kind ==
              ExclKind::WhatExclamative, "what a cue kind");
    check(analyzeExclamative("what a bright wash!").withhold,
          "what a bright wash withheld");
    check(analyzeExclamative("how bright!").kind ==
              ExclKind::HowExclamative, "how bright kind");
    check(analyzeExclamative("che luce?").kind == ExclKind::None,
          "no bang no exclamative");
    check(analyzeExclamative("che accenda la luce!").kind ==
              ExclKind::None, "jussive not claimed");
    check(analyzeExclamative("wow!").kind == ExclKind::None,
          "bare interjection not claimed");
    {
        auto r = analyzeExclamative("che luce, accendi anche lo spot!");
        check(r.kind == ExclKind::NominalExclamative,
              "exclamation plus imperative reported");
        check(!r.withhold, "imperative not withheld by exclamation");
    }

    // ---- con / with
    {
        auto r = analyzeComitative("accendi il wash con Marco");
        check(r.kind == ComKind::ComitativePerson, "con Marco kind");
        check(r.needsClarification && r.ambiguous, "con Marco gates");
        check(!r.findings.empty() && r.findings[0].readings.size() == 2,
              "con Marco two readings");
    }
    check(analyzeComitative("accendi il wash con il cantante")
              .needsClarification, "con il cantante gates");
    check(!analyzeComitative("con Marco, accendi il wash")
               .needsClarification, "preverbal con Marco clear");
    check(analyzeComitative("accendi il wash con lo spot").kind ==
              ComKind::InstrumentFixture, "con lo spot kind");
    check(analyzeComitative("accendi il wash con lo spot")
              .needsClarification, "con lo spot gates");
    check(!analyzeComitative("accendi il wash insieme con lo spot")
               .needsClarification, "insieme settles both-on");
    check(!analyzeComitative("accendi il wash con lo spot usando il master")
               .needsClarification, "usando settles means");
    check(!analyzeComitative("accendi il palco con i wash")
               .needsClarification, "con i wash states means");
    check(!analyzeComitative("accendi con il wash").needsClarification,
          "accendi con il wash clear");
    check(analyzeComitative("spegni tutto con il master").kind ==
              ComKind::InstrumentControl, "con il master kind");
    check(!analyzeComitative("spegni tutto con il master")
               .needsClarification, "con il master clear");
    check(analyzeComitative("turn it off with the fader").kind ==
              ComKind::InstrumentControl, "with the fader kind");
    check(analyzeComitative("accendi il wash con calma").kind ==
              ComKind::MannerCon, "con calma kind");
    check(!analyzeComitative("accendi il wash con calma")
               .needsClarification, "con calma clear");
    {
        auto r = analyzeComitative("con il wash acceso");
        check(r.kind == ComKind::ConAbsolute, "con-absolute kind");
        check(r.delay, "con-absolute delays");
        check(!r.needsClarification, "con-absolute does not gate");
    }
    check(!analyzeComitative("con il wash acceso, spegni lo spot").delay,
          "con-absolute with main clause clear");
    check(analyzeComitative("accendi il wash").kind == ComKind::None,
          "no con not claimed");
    check(analyzeComitative("accendi il wash con la musica").kind ==
              ComKind::None, "circumstance con not claimed");

    // ---- aggregate
    {
        auto r = assessConverse22("accenderesti il wash?");
        check(r.needsClarification && !r.delay && !r.withhold,
              "aggregate clarify");
        check(!r.reasons.empty(), "aggregate reasons");
    }
    check(assessConverse22("con il wash acceso").delay, "aggregate delay");
    check(assessConverse22("che luce!").withhold, "aggregate withhold");
    check(assessConverse22("accenderei il wash").withhold,
          "aggregate hypothetical withhold");
    {
        auto r = assessConverse22("accendi il wash");
        check(!r.needsClarification && !r.delay && !r.withhold,
              "aggregate plain imperative clear");
    }
    check(assessConverse22("").reasons.empty(), "aggregate empty");

    std::printf("converse22: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
