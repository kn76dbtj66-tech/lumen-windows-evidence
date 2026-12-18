// converse23 tests: per/for, relative clauses, imminence
// and phase periphrases, reciprocal a vicenda / each other.
#include "lumen/converse23/converse23.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse23;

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
    check(hasImperativeVerb("prepara il wash"), "imperative lexicon");
    check(!hasImperativeVerb("il wash e acceso"), "statement no imperative");
    check(hasFixtureWord("con lo spot"), "fixture lexicon");
    check(fnv1a64("a") != fnv1a64("b"), "fnv distinct");

    // ---- per / for
    {
        auto r = analyzePer("accendi il wash per illuminare il cantante");
        check(r.kind == PerKind::PurposeClause, "per illuminare kind");
        check(!r.needsClarification && !r.delay, "purpose with main clear");
    }
    {
        auto r = analyzePer("per illuminare il cantante");
        check(r.kind == PerKind::PurposeClause, "sole purpose kind");
        check(r.delay, "sole purpose frame delays");
        check(!r.needsClarification, "sole purpose does not gate");
    }
    check(!analyzePer("per illuminare il cantante, accendi il wash").delay,
          "fronted purpose with main clear");
    check(analyzePer("prepara il wash per le otto").kind ==
              PerKind::DeadlinePer, "per le otto kind");
    check(analyzePer("prepara il wash per le otto").delay,
          "per le otto delays");
    check(analyzePer("accendi il wash per le 20").delay, "per le 20 delays");
    check(analyzePer("prepara il wash per domani").delay,
          "per domani delays");
    check(analyzePer("prepare the wash for tomorrow").delay,
          "for tomorrow delays");
    check(analyzePer("subito, prepara il wash per domani")
              .needsClarification, "subito vs deadline gates");
    check(analyzePer("now prepare the wash for tomorrow")
              .needsClarification, "now vs deadline gates");
    check(analyzePer("un wash per lato").kind == PerKind::DistributivePer,
          "per lato kind");
    check(!analyzePer("un wash per lato").needsClarification &&
              !analyzePer("un wash per lato").delay, "per lato clear");
    check(!analyzePer("due wash per ogni lato").needsClarification,
          "per ogni lato clear");
    check(!analyzePer("one wash for each side").needsClarification,
          "for each side clear");
    check(analyzePer("accendi il wash per la sera").kind ==
              PerKind::TimeOfDayPer, "per la sera kind");
    check(analyzePer("accendi il wash per la sera").needsClarification,
          "per la sera gates");
    check(!analyzePer("tieni il wash acceso per tutta la sera")
               .needsClarification, "per tutta la sera settled");
    check(!analyzePer("accendi il wash prima di sera, per la sera")
               .needsClarification, "prima di settles per la sera");
    check(analyzePer("turn on the wash for the evening")
              .needsClarification, "for the evening gates");
    check(!analyzePer("keep the wash on for all evening")
               .needsClarification, "for all evening settled");
    check(analyzePer("accendi il wash per Marco").kind == PerKind::None,
          "benefactive per not claimed");
    check(analyzePer("accendi il wash per favore").kind == PerKind::None,
          "per favore not claimed");
    check(analyzePer("per esempio accendi il wash").kind == PerKind::None,
          "per esempio not claimed");
    check(analyzePer("accendi il wash per due ore").kind == PerKind::None,
          "duration per not claimed");
    check(analyzePer("un wash per fixture").kind == PerKind::None,
          "per fixture not claimed");
    check(analyzePer("accendi il wash").kind == PerKind::None,
          "no per not claimed");

    // ---- relative clauses
    {
        auto r = analyzeRelative("spegni il wash che lampeggia");
        check(r.kind == RelKind::RestrictiveRelative, "restrictive kind");
        check(!r.needsClarification && !r.withhold && !r.delay,
              "restrictive clear");
    }
    check(analyzeRelative("spegni il wash, che lampeggia, e accendi lo spot")
                  .kind == RelKind::AppositiveRelative, "appositive kind");
    check(!analyzeRelative("spegni il wash, che lampeggia, e accendi lo spot")
               .needsClarification, "appositive clear");
    check(analyzeRelative("spegni il wash che vedi").kind ==
              RelKind::VagueRelative, "che vedi kind");
    check(analyzeRelative("spegni il wash che vedi").needsClarification,
          "che vedi gates");
    check(analyzeRelative("spegni il wash che dicevo").needsClarification,
          "che dicevo gates");
    check(analyzeRelative("turn off the wash that you see")
              .needsClarification, "that you see gates");
    check(analyzeRelative("il wash che lampeggia e' rosso").kind ==
              RelKind::RelativeStatement, "relative statement kind");
    check(analyzeRelative("il wash che lampeggia e' rosso").withhold,
          "relative statement withheld");
    check(analyzeRelative("the wash that is flashing is red").withhold,
          "EN relative statement withheld");
    check(analyzeRelative("turn off the wash that is flashing").kind ==
              RelKind::RestrictiveRelative, "EN restrictive kind");
    check(analyzeRelative("turn off the wash, which is flashing, and raise "
                          "the spot").kind == RelKind::AppositiveRelative,
          "EN appositive kind");
    {
        auto r = analyzeRelative("il wash, che lampeggia,");
        check(r.delay, "appositive fragment delays");
        check(!r.withhold, "fragment not withheld");
    }
    check(analyzeRelative("il wash che lampeggia,").delay,
          "restrictive fragment delays");
    check(analyzeRelative("e' il wash che lampeggia, spegnilo").kind ==
              RelKind::None, "cleft not claimed");
    check(analyzeRelative("la luce della scena che e' rotta").kind ==
              RelKind::None, "two-noun relative not claimed");
    check(analyzeRelative("che accenda la luce").kind == RelKind::None,
          "jussive not claimed");
    check(analyzeRelative("accendi il wash").kind == RelKind::None,
          "no relative not claimed");

    // ---- imminence / phase
    {
        auto r = analyzePhase("il wash sta per spegnersi");
        check(r.kind == PhaseKind::Imminent, "sta per kind");
        check(r.delay, "sta per delays");
        check(!r.withhold && !r.needsClarification, "sta per only delays");
    }
    check(analyzePhase("the wash is about to go out").delay,
          "about to delays");
    check(!analyzePhase("sta per iniziare, accendi il wash").delay,
          "imminent with imperative clear");
    check(analyzePhase("sta per iniziare, accendi il wash").kind ==
              PhaseKind::Imminent, "imminent frame still reported");
    check(analyzePhase("il wash ha smesso di lampeggiare").kind ==
              PhaseKind::PhaseReport, "ha smesso kind");
    check(analyzePhase("il wash ha smesso di lampeggiare").withhold,
          "ha smesso withheld");
    check(analyzePhase("il wash ha cominciato a lampeggiare").withhold,
          "ha cominciato withheld");
    check(analyzePhase("the wash has started flashing").withhold,
          "has started withheld");
    check(analyzePhase("the wash has stopped flashing").withhold,
          "has stopped withheld");
    check(analyzePhase("smetti di lampeggiare").kind ==
              PhaseKind::PhaseDirective, "smetti kind");
    check(!analyzePhase("smetti di lampeggiare").needsClarification,
          "smetti activity clear");
    check(!analyzePhase("continua a tenere acceso il wash")
               .needsClarification, "continua fixture clear");
    check(!analyzePhase("comincia ad abbassare il wash a 50")
               .needsClarification, "comincia fixture+value clear");
    check(analyzePhase("comincia ad abbassare").needsClarification,
          "comincia vague gates");
    check(analyzePhase("continua cosi").needsClarification,
          "continua cosi gates");
    check(analyzePhase("keep going").needsClarification,
          "keep going gates");
    check(!analyzePhase("keep the wash on").needsClarification,
          "keep the wash on clear");
    check(!analyzePhase("stop flashing").needsClarification,
          "stop flashing clear");
    check(analyzePhase("il wash sta lampeggiando").kind == PhaseKind::None,
          "progressive not claimed");
    check(analyzePhase("going to turn on the wash").kind == PhaseKind::None,
          "going to not claimed");
    check(analyzePhase("accendi il wash").kind == PhaseKind::None,
          "no phase not claimed");

    // ---- reciprocal
    {
        auto r = analyzeReciprocal("i wash si rincorrono a vicenda");
        check(r.kind == RecKind::ReciprocalReport, "a vicenda report kind");
        check(r.withhold, "a vicenda report withheld");
        check(!r.findings.empty() && r.findings[0].readings.size() == 1,
              "report one reading");
    }
    check(analyzeReciprocal("le luci si alternano a vicenda").withhold,
          "le luci report withheld");
    check(analyzeReciprocal("the washes are chasing each other").withhold,
          "each other report withheld");
    check(analyzeReciprocal("fai alternare i wash a vicenda").kind ==
              RecKind::ReciprocalDirective, "fai alternare kind");
    check(!analyzeReciprocal("fai alternare i wash a vicenda")
               .needsClarification, "fai alternare clear");
    check(!analyzeReciprocal("make the washes chase each other")
               .needsClarification, "make each other clear");
    check(analyzeReciprocal("accendi il wash a vicenda").kind ==
              RecKind::MissingPartner, "singular a vicenda kind");
    check(analyzeReciprocal("accendi il wash a vicenda")
              .needsClarification, "singular a vicenda gates");
    check(analyzeReciprocal("make the wash chase each other")
              .needsClarification, "singular each other gates");
    check(analyzeReciprocal("si alternano a vicenda").kind ==
              RecKind::SubjectlessReciprocal, "subjectless kind");
    check(analyzeReciprocal("si alternano a vicenda").needsClarification,
          "subjectless gates");
    check(analyzeReciprocal("alternali a vicenda").needsClarification,
          "alternali no head gates");
    check(analyzeReciprocal("accendi i wash a vicenda").kind ==
              RecKind::ReciprocalDirective, "plural directive kind");
    check(analyzeReciprocal("accendi il wash").kind == RecKind::None,
          "no reciprocal not claimed");
    check(analyzeReciprocal("il wash si accende da solo").kind ==
              RecKind::None, "anticausative not claimed");

    // ---- aggregate
    {
        auto r = assessConverse23("accendi il wash per la sera");
        check(r.needsClarification && !r.delay && !r.withhold,
              "aggregate clarify");
        check(!r.reasons.empty(), "aggregate reasons");
    }
    check(assessConverse23("per illuminare il cantante").delay,
          "aggregate purpose delay");
    check(assessConverse23("prepara il wash per domani").delay,
          "aggregate deadline delay");
    check(assessConverse23("il wash sta per spegnersi").delay,
          "aggregate imminent delay");
    check(assessConverse23("il wash, che lampeggia,").delay,
          "aggregate fragment delay");
    check(assessConverse23("i wash si rincorrono a vicenda").withhold,
          "aggregate reciprocal withhold");
    check(assessConverse23("il wash ha smesso di lampeggiare").withhold,
          "aggregate phase report withhold");
    check(assessConverse23("spegni il wash che vedi").needsClarification,
          "aggregate vague relative clarify");
    {
        auto r = assessConverse23("spegni il wash che lampeggia");
        check(!r.needsClarification && !r.delay && !r.withhold,
              "aggregate restrictive clear");
    }
    {
        auto r = assessConverse23("accendi il wash");
        check(!r.needsClarification && !r.delay && !r.withhold,
              "aggregate plain imperative clear");
        check(r.reasons.empty(), "aggregate plain no reasons");
    }
    check(assessConverse23("").reasons.empty(), "aggregate empty");

    std::printf("converse23: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
