// converse24 tests: event-triggered temporal clauses,
// resultative clauses, correlative comparatives, free /
// headless relatives and universal concessives.
#include "lumen/converse24/converse24.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse24;

static int checks = 0, failures = 0;
static void check(bool ok, const char* name) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL: %s\n", name); }
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-6; }

int main() {
    // ---- utils
    check(foldText("Perché È così") == "perche e cosi", "fold accents");
    check(foldText("finché più") == "finche piu", "fold finche piu");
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
    check(hasImperativeVerb("tieni il wash acceso"), "imperative lexicon");
    check(!hasImperativeVerb("il wash e acceso"), "statement no imperative");
    check(hasFixtureWord("con lo spot"), "fixture lexicon");
    check(fnv1a64("a") != fnv1a64("b"), "fnv distinct");

    // ---- event-triggered temporal clauses
    {
        auto r = analyzeTemporal("quando inizia il brano, accendi il wash");
        check(r.kind == TempKind::EventTrigger, "quando kind");
        check(r.delay && !r.needsClarification, "event trigger delays");
    }
    check(analyzeTemporal("accendi il wash quando inizia il brano").delay,
          "trailing quando delays");
    check(analyzeTemporal("non appena parte la musica, accendi il wash")
              .delay,
          "non appena delays");
    check(analyzeTemporal("when the song starts, turn on the wash").delay,
          "when delays");
    check(analyzeTemporal("as soon as she sings, turn on the wash").delay,
          "as soon as delays");
    check(analyzeTemporal("after the song ends, turn on the wash").delay,
          "after event delays");
    check(analyzeTemporal("accendi il wash prima che inizi il brano")
              .delay,
          "prima che delays");
    {
        auto r = analyzeTemporal(
            "quando inizia il brano, accendi subito il wash");
        check(r.needsClarification && !r.delay, "subito vs trigger gates");
    }
    check(analyzeTemporal("when the song starts, turn on the wash now")
              .needsClarification,
          "now vs trigger gates");
    {
        auto r = analyzeTemporal("mentre canta, tieni il wash acceso");
        check(r.kind == TempKind::BoundedWhile, "mentre kind");
        check(!r.delay && !r.needsClarification, "mentre hold clear");
    }
    check(!analyzeTemporal("tieni il wash acceso finche canta").delay,
          "finche hold clear");
    check(!analyzeTemporal("while she sings, keep the wash on").delay,
          "while hold clear");
    check(!analyzeTemporal("keep the wash on until she stops").delay,
          "until hold clear");
    {
        auto r = analyzeTemporal("quando capita, accendi il wash");
        check(r.kind == TempKind::VagueTrigger, "quando capita kind");
        check(r.needsClarification, "vague trigger gates");
    }
    check(analyzeTemporal("tieni il wash acceso finche vuoi")
              .needsClarification,
          "finche vuoi gates");
    check(analyzeTemporal("when something happens, turn on the wash")
              .needsClarification,
          "when something happens gates");
    {
        auto r = analyzeTemporal("quando inizia il brano");
        check(r.delay && !r.withhold, "sole quando clause delays");
    }
    check(analyzeTemporal("mentre canta").delay, "sole mentre delays");
    {
        auto r = analyzeTemporal("quando cantava, il wash era acceso");
        check(r.kind == TempKind::TemporalStatement, "temporal stmt kind");
        check(r.withhold && !r.delay, "temporal statement withheld");
    }
    check(analyzeTemporal("when she sang, the wash was on").withhold,
          "EN temporal statement withheld");
    // Not claimed: clock/duration (11/13), politeness (10),
    // wh-question (10), plain imperative.
    check(analyzeTemporal("after 2 seconds, turn on the wash").kind ==
              TempKind::None,
          "after seconds not claimed");
    check(analyzeTemporal("accendi il wash quando vuoi").kind ==
              TempKind::None,
          "quando vuoi politeness not claimed");
    check(analyzeTemporal("quando accendi il wash?").kind ==
              TempKind::None,
          "quando question not claimed");
    check(analyzeTemporal("accendi il wash").kind == TempKind::None,
          "plain imperative no temporal");

    // ---- resultative clauses
    {
        auto r = analyzeResultative(
            "alza il wash cosi tanto che si veda il cantante");
        check(r.kind == ResKind::ResultTarget, "cosi tanto che kind");
        check(r.needsClarification, "result target no level gates");
    }
    check(analyzeResultative("alza il wash tanto da illuminare il palco")
              .needsClarification,
          "tanto da gates");
    check(analyzeResultative("make it so bright that it dazzles")
              .needsClarification,
          "so bright that gates");
    check(analyzeResultative("make such a light that it dazzles")
              .needsClarification,
          "such that gates");
    {
        auto r = analyzeResultative(
            "alza il wash a 80, cosi tanto che si veda il cantante");
        check(!r.needsClarification && !r.withhold,
              "result target with anchor clear");
    }
    check(!analyzeResultative("raise the wash to 80, so bright that "
                              "it dazzles")
               .needsClarification,
          "EN result with anchor clear");
    {
        auto r = analyzeResultative("il wash e cosi luminoso che abbaglia");
        check(r.kind == ResKind::ResultStatement, "result stmt kind");
        check(r.withhold, "result statement withheld");
    }
    check(analyzeResultative("the wash is so bright that it dazzles")
              .withhold,
          "EN result statement withheld");
    {
        auto r = analyzeResultative(
            "abbassalo, e troppo luminoso per guardare");
        check(r.kind == ResKind::ExcessResult, "excess kind");
        check(!r.needsClarification && !r.withhold,
              "excess reason with imperative clear");
    }
    check(analyzeResultative("e troppo luminoso per guardare").withhold,
          "excess alone withheld");
    check(analyzeResultative("it is too bright to look at").withhold,
          "EN excess alone withheld");
    // Not claimed: bare discourse markers (8), bare degree (13).
    check(analyzeResultative("cosi che accendi il wash").kind ==
              ResKind::None,
          "bare cosi che not claimed");
    check(analyzeResultative("so that you can see, turn on the wash")
              .kind == ResKind::None,
          "bare so that not claimed");
    check(analyzeResultative("alza il wash tanto").kind == ResKind::None,
          "bare tanto not claimed");

    // ---- correlative comparatives
    {
        auto r = analyzeCorrelative(
            "piu alzi il wash, piu illumina il cantante");
        check(r.kind == CorrKind::CorrelativeDirective, "correlative kind");
        check(r.needsClarification, "correlative no mapping gates");
    }
    check(analyzeCorrelative("quanto piu sale la musica, tanto piu "
                             "alzi il wash")
              .needsClarification,
          "quanto piu tanto piu gates");
    check(analyzeCorrelative("the more you raise the wash, the "
                             "brighter it gets")
              .needsClarification,
          "the more the brighter gates");
    {
        auto r = analyzeCorrelative(
            "da 20 a 80, piu sale la musica piu alzi il wash");
        check(!r.needsClarification && !r.withhold,
              "correlative with range clear");
    }
    check(!analyzeCorrelative("from 20 to 80, the more the music "
                              "rises, the more you raise the wash")
               .needsClarification,
          "EN correlative with range clear");
    {
        auto r = analyzeCorrelative("piu il wash e alto, piu abbaglia");
        check(r.kind == CorrKind::CorrelativeStatement, "corr stmt kind");
        check(r.withhold, "correlative statement withheld");
    }
    check(analyzeCorrelative("the brighter the wash is, the more it "
                             "dazzles")
              .withhold,
          "EN correlative statement withheld");
    {
        auto r = analyzeCorrelative("piu alzi il wash,");
        check(r.kind == CorrKind::CorrelativeFragment, "corr fragment");
        check(r.delay && !r.needsClarification, "corr fragment delays");
    }
    check(analyzeCorrelative("the more you raise the wash,").delay,
          "EN corr fragment delays");
    {
        auto r = analyzeCorrelative("piu alzi, piu abbassi il wash");
        check(r.kind == CorrKind::CorrelativeConflict, "corr conflict");
        check(r.needsClarification, "corr conflict gates");
    }
    // Not claimed: single comparative (11), approximation (13).
    check(analyzeCorrelative("il wash e piu luminoso dello spot").kind ==
              CorrKind::None,
          "single comparative not claimed");
    check(analyzeCorrelative("alza il wash piu o meno a 50").kind ==
              CorrKind::None,
          "piu o meno not claimed");

    // ---- free relatives / universal concessives
    {
        auto r = analyzeFree("spegni quello che lampeggia");
        check(r.kind == FreeKind::HeadlessRelative, "headless kind");
        check(r.needsClarification, "headless no fixture gates");
    }
    check(analyzeFree("turn off what is flashing").needsClarification,
          "EN headless gates");
    {
        auto r = analyzeFree("spegni il wash, quello che lampeggia");
        check(!r.needsClarification && !r.withhold,
              "headless with fixture clear");
    }
    {
        auto r = analyzeFree("quello che lampeggia e rosso");
        check(r.kind == FreeKind::FreeStatement, "free stmt kind");
        check(r.withhold, "free statement withheld");
    }
    check(analyzeFree("quello che lampeggia").delay,
          "sole headless delays");
    {
        auto r = analyzeFree("fai quello che vuoi");
        check(r.kind == FreeKind::OpenDelegation, "delegation kind");
        check(r.needsClarification, "delegation gates");
    }
    check(analyzeFree("do whatever you want").needsClarification,
          "EN delegation gates");
    {
        auto r = analyzeFree(
            "qualunque cosa succeda, tieni il wash acceso");
        check(r.kind == FreeKind::UniversalConcessive, "universal kind");
        check(!r.needsClarification && !r.delay && !r.withhold,
              "universal unconditional clear");
    }
    check(!analyzeFree("whatever happens, keep the wash on")
               .needsClarification,
          "EN universal clear");
    check(analyzeFree("qualunque cosa succeda").delay,
          "sole universal delays");
    {
        auto r = analyzeFree("chiunque lo chieda, accendi il wash");
        check(r.kind == FreeKind::AuthorityTrigger, "authority kind");
        check(r.needsClarification, "chiunque gates");
    }
    check(analyzeFree("whoever asks, turn on the wash")
              .needsClarification,
          "whoever gates");
    check(analyzeFree("dovunque sia il cantante, segui con lo spot")
              .needsClarification,
          "dovunque gates");
    check(analyzeFree("qualunque cosa chieda, accendi il wash")
              .needsClarification,
          "qualunque cosa chieda gates");
    check(analyzeFree("chiunque arrivi e benvenuto").withhold,
          "chiunque statement withheld");
    // Not claimed: free-choice quantification (11), headed
    // relative (23), plain imperative.
    check(analyzeFree("accendi qualunque wash").kind == FreeKind::None,
          "qualunque wash not claimed");
    check(analyzeFree("spegni il wash che lampeggia").kind ==
              FreeKind::None,
          "headed relative not claimed");
    check(analyzeFree("accendi il wash").kind == FreeKind::None,
          "plain imperative no free form");

    // ---- aggregate
    {
        auto r = assessConverse24("quando inizia il brano, accendi il wash");
        check(r.delay && !r.needsClarification && !r.withhold,
              "aggregate trigger delays");
        check(!r.reasons.empty(), "aggregate reasons collected");
    }
    check(assessConverse24("spegni quello che lampeggia")
              .needsClarification,
          "aggregate headless gates");
    check(assessConverse24("il wash e cosi luminoso che abbaglia")
              .withhold,
          "aggregate result statement withheld");
    check(assessConverse24("piu alzi il wash,").delay,
          "aggregate correlative fragment delays");
    {
        auto r = assessConverse24("accendi il wash");
        check(!r.needsClarification && !r.delay && !r.withhold &&
                  r.reasons.empty(),
              "aggregate plain imperative clear");
    }
    {
        auto r = assessConverse24(
            "qualunque cosa succeda, tieni il wash acceso");
        check(!r.needsClarification && !r.delay && !r.withhold,
              "aggregate universal clear");
    }

    std::printf("converse24: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
