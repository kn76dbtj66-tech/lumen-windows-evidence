// converse18 tests: evaluative morphology, annotations /
// placeholders / locators, interjections / hesitation, repetition.
#include "lumen/converse18/converse18.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse18;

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
    check(containsPhrase("un pochino", "pochino"), "phrase match");
    check(!containsPhrase("pochinissimo", "pochino"), "phrase boundary");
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
    check(numericAnchor("alza di 2,5") &&
              near(*numericAnchor("alza di 2,5"), 2.5),
          "decimal comma anchor");
    check(!numericAnchor("una luce"), "article is no anchor");
    check(numericAnchor("a ottanta") &&
              near(*numericAnchor("a ottanta"), 80),
          "word-number anchor");

    // ---- evaluative morphology
    {
        auto r = analyzeMorphology("alza un pochino");
        check(r.kind == MorphKind::SmallAmount && r.needsClarification,
              "un pochino no value gates");
        check(r.findings.size() == 1, "un pochino matched once");
        auto r2 = analyzeMorphology("alza un pochino, di 5");
        check(!r2.needsClarification && r2.findings[0].anchor &&
                  near(*r2.findings[0].anchor, 5),
              "un pochino with anchor clear");
    }
    check(analyzeMorphology("aspetta un attimino").needsClarification,
          "attimino gates");
    check(analyzeMorphology("un tantino di rosso").needsClarification,
          "tantino gates");
    check(analyzeMorphology("a tad brighter").needsClarification,
          "a tad gates");
    check(analyzeMorphology("a smidge more").needsClarification,
          "a smidge gates");
    check(!analyzeMorphology("a tad brighter, by 10").needsClarification,
          "a tad with anchor clear");
    {
        auto r = analyzeMorphology("mettilo fortissimo");
        check(r.kind == MorphKind::Intensified && r.needsClarification,
              "fortissimo no level gates");
        check(!analyzeMorphology("fortissimo, a 100").needsClarification,
              "fortissimo with anchor clear");
        check(analyzeMorphology("velocissimo").needsClarification,
              "velocissimo gates");
        check(analyzeMorphology("la luciona").needsClarification,
              "augmentative luciona gates");
    }
    {
        auto r = analyzeMorphology("togli quella luciaccia");
        check(r.kind == MorphKind::Pejorative && r.needsClarification,
              "pejorative does not identify");
        check(!analyzeMorphology("togli la luciaccia 3")
                   .needsClarification,
              "pejorative with id clear");
    }
    {
        auto r = analyzeMorphology("accendi il faretto");
        check(r.kind == MorphKind::Lexicalised &&
                  !r.needsClarification,
              "faretto is a fixture term");
        check(analyzeMorphology("le lucine").kind ==
                  MorphKind::Lexicalised,
              "lucine lexicalised");
        auto r2 = analyzeMorphology("grazie tesorino");
        check(r2.kind == MorphKind::Affectionate &&
                  !r2.needsClarification,
              "affectionate diminutive clear");
    }
    check(analyzeMorphology("la macchina in mattina").findings.empty(),
          "-ina accidentals are not diminutives");
    check(analyzeMorphology("un rosso bellissimo").findings.empty(),
          "non-scalar -issimo not claimed");
    check(analyzeMorphology("pochino e tantino").findings.size() == 2,
          "two small amounts both reported");
    check(analyzeMorphology("metti il wash a 50").findings.empty(),
          "plain instruction no morphology");

    // ---- annotations / placeholders / locators
    {
        auto r = analyzeAnnotations("[ride]");
        check(r.kind == AnnotationKind::NonSpeech && r.withhold &&
                  r.findings[0].soleContent,
              "sole [ride] withheld");
        auto r2 = analyzeAnnotations("[ride] metti il wash a 50");
        check(!r2.withhold && !r2.needsClarification &&
                  !r2.findings[0].soleContent,
              "mixed [ride] reported, instruction stands");
    }
    check(analyzeAnnotations("*applausi*").withhold,
          "sole *applausi* withheld");
    check(analyzeAnnotations("(ciao)").withhold,
          "sole parenthetical withheld");
    {
        auto r = analyzeAnnotations("(a parte: no) metti a 50");
        check(r.kind == AnnotationKind::Aside && !r.withhold,
              "mixed aside reported");
    }
    check(analyzeAnnotations("**metti** a 50").findings.empty(),
          "markdown bold is emphasis, not annotation");
    check(analyzeAnnotations("[1] metti a 50").findings.empty(),
          "numeric reference bracket ignored");
    {
        auto r = analyzeAnnotations("ciao {{nome}}");
        check(r.kind == AnnotationKind::Placeholder &&
                  r.needsClarification,
              "{{nome}} placeholder gates");
        check(analyzeAnnotations("metti a <valore>").needsClarification,
              "<valore> placeholder gates");
        check(analyzeAnnotations("a < b").findings.empty(),
              "comparison is not a placeholder");
        check(analyzeAnnotations("livello XXX").needsClarification,
              "XXX placeholder gates");
        check(analyzeAnnotations("livello TBD").needsClarification,
              "TBD placeholder gates");
        check(analyzeAnnotations("livello ___").needsClarification,
              "blank placeholder gates");
        check(analyzeAnnotations("[inserire nome]").needsClarification,
              "bracket placeholder gates");
        check(analyzeAnnotations("lorem ipsum dolor").needsClarification,
              "lorem ipsum gates");
        check(analyzeAnnotations("${livello}").needsClarification,
              "${} placeholder gates");
    }
    check(analyzeAnnotations("[ride").kind == AnnotationKind::Malformed,
          "unclosed bracket malformed");
    check(analyzeAnnotations("[ride").needsClarification,
          "malformed gates");
    check(analyzeAnnotations("{{nome}").needsClarification,
          "unclosed placeholder gates");
    {
        auto r = analyzeAnnotations("apri https://example.com/show");
        check(r.kind == AnnotationKind::Locator && r.withhold,
              "URL withheld");
        check(r.findings[0].text == "[redacted-url]",
              "URL redacted, never echoed");
        auto r2 = analyzeAnnotations("scrivi a marco@example.com");
        check(r2.withhold && r2.findings[0].text == "[redacted-email]",
              "e-mail withheld and redacted");
        auto r3 = analyzeAnnotations("chiama +393331234567");
        check(r3.withhold && r3.findings[0].text == "[redacted-phone]",
              "phone withheld and redacted");
        check(analyzeAnnotations("chiama 333-123-4567").withhold,
              "grouped phone withheld");
        auto r4 = analyzeAnnotations("apri /home/antonio/show.json");
        check(r4.withhold && r4.findings[0].text == "[redacted-path]",
              "path withheld and redacted");
        check(analyzeAnnotations("apri ./show.json").withhold,
              "relative path withheld");
    }
    {
        auto r = analyzeAnnotations("@marco");
        check(r.kind == AnnotationKind::Tag && r.needsClarification,
              "lone mention gates");
        check(!analyzeAnnotations("@marco metti a 50")
                   .needsClarification,
              "mixed mention reported clear");
        check(analyzeAnnotations("#live").needsClarification,
              "lone hashtag gates");
    }
    check(analyzeAnnotations("metti il wash a 50").findings.empty(),
          "plain instruction no annotation");
    check(analyzeAnnotations("").findings.empty(), "empty no annotation");

    // ---- interjections / hesitation
    {
        auto r = analyzeInterjections("ehm");
        check(r.kind == InterjectionKind::Hesitation && r.delay &&
                  !r.needsClarification,
              "sole ehm delays");
        check(analyzeInterjections("metti a 50 ehm").delay,
              "trailing ehm delays");
        auto r2 = analyzeInterjections("ehm metti il wash a 50");
        check(!r2.delay && !r2.needsClarification &&
                  r2.findings.size() == 1,
              "initial ehm reported, no delay");
        check(analyzeInterjections("uh").delay, "sole uh delays");
    }
    check(analyzeInterjections("boh").needsClarification, "boh gates");
    check(analyzeInterjections("boh, metti a 50").needsClarification,
          "mixed boh still gates");
    check(analyzeInterjections("mah").needsClarification, "mah gates");
    check(analyzeInterjections("eh?").needsClarification,
          "eh? repeat request gates");
    check(analyzeInterjections("come?").needsClarification,
          "come? repeat request gates");
    check(!analyzeInterjections("eh, metti a 50").needsClarification,
          "mixed eh is affect, clear");
    check(analyzeInterjections("dai").needsClarification,
          "sole dai gates");
    check(!analyzeInterjections("dai, metti a 50").needsClarification,
          "mixed dai clear");
    check(analyzeInterjections("come on").needsClarification,
          "sole come on gates");
    check(analyzeInterjections("ops").needsClarification,
          "sole ops gates");
    check(!analyzeInterjections("ops, metti a 50").needsClarification,
          "mixed ops clear");
    {
        auto r = analyzeInterjections("uffa");
        check(r.kind == InterjectionKind::Affect && r.withhold,
              "sole uffa withheld");
        check(!analyzeInterjections("wow, metti a 50").withhold,
              "mixed wow clear");
        auto r2 = analyzeInterjections("appunto");
        check(r2.kind == InterjectionKind::Agreement && r2.withhold,
              "sole appunto withheld");
        check(analyzeInterjections("eh gia").withhold,
              "sole eh gia withheld");
    }
    {
        auto r = analyzeInterjections("insomma");
        check(r.kind == InterjectionKind::Filler && r.delay,
              "sole insomma delays");
        check(!analyzeInterjections("insomma, metti a 50").delay,
              "mixed insomma clear");
        check(!analyzeInterjections("cioe metti a 50")
                   .needsClarification,
              "mixed cioe clear");
        check(!analyzeInterjections("well turn it up").delay,
              "initial well filler clear");
        check(!analyzeInterjections("allora metti a 50").delay,
              "initial allora clear");
    }
    check(analyzeInterjections("metti il wash a 50").findings.empty(),
          "plain instruction no interjection");
    check(analyzeInterjections("").findings.empty(),
          "empty no interjection");

    // ---- repetition
    {
        auto r = analyzeRepetition("vai vai");
        check(r.kind == RepetitionKind::Command &&
                  r.needsClarification && r.findings[0].count == 2,
              "vai vai emphasis-or-count gates");
        check(!analyzeRepetition("vai vai, due volte")
                   .needsClarification,
              "stated count resolves command repeat");
        check(!analyzeRepetition("vai vai, una volta sola")
                   .needsClarification,
              "once-only resolves command repeat");
        auto r2 = analyzeRepetition("go go go");
        check(r2.needsClarification && r2.findings[0].count == 3,
              "triple command gates with count 3");
        check(!analyzeRepetition("go go, twice").needsClarification,
              "twice resolves");
    }
    {
        auto r = analyzeRepetition("accendi wash wash");
        check(r.kind == RepetitionKind::Item && r.needsClarification,
              "wash wash one-or-two gates");
        check(!analyzeRepetition("wash wash, 2 volte")
                   .needsClarification,
              "numeric count resolves item repeat");
    }
    {
        auto r = analyzeRepetition("molto molto luminoso");
        check(r.kind == RepetitionKind::Intensifier &&
                  r.needsClarification,
              "molto molto no value gates");
        check(!analyzeRepetition("molto molto, a 80")
                   .needsClarification,
              "intensifier with anchor clear");
        check(analyzeRepetition("very very bright").needsClarification,
              "very very gates");
    }
    check(analyzeRepetition("piano piano").kind ==
                  RepetitionKind::Lexicalised &&
              !analyzeRepetition("piano piano").needsClarification,
          "piano piano lexicalised clear");
    check(!analyzeRepetition("poco poco").needsClarification,
          "poco poco clear");
    check(!analyzeRepetition("step by step").needsClarification,
          "step by step clear");
    check(!analyzeRepetition("man mano").needsClarification,
          "man mano clear");
    {
        auto r = analyzeRepetition("il il wash a 50");
        check(r.kind == RepetitionKind::Disfluency &&
                  !r.needsClarification,
              "function-word repeat is disfluency");
        auto r2 = analyzeRepetition("ac- accendi il wash");
        check(r2.kind == RepetitionKind::Stutter &&
                  !r2.needsClarification,
              "stutter fragment clear");
        check(analyzeRepetition("ac-ac-accendi").kind ==
                  RepetitionKind::Stutter,
              "hyphenated stutter clear");
        check(analyzeRepetition("wash-light").findings.empty(),
              "compound is not a stutter");
    }
    {
        auto r = analyzeRepetition("no no");
        check(r.kind == RepetitionKind::Refusal && r.withhold,
              "sole no no withheld");
        auto r2 = analyzeRepetition("no no, non quello");
        check(!r2.withhold && !r2.needsClarification,
              "mixed no no reported clear");
        auto r3 = analyzeRepetition("stop stop");
        check(r3.kind == RepetitionKind::UrgentStop && r3.urgent &&
                  !r3.needsClarification,
              "stop stop urgent emphasis, not a count");
    }
    {
        auto r = analyzeRepetition("a 50 a 50");
        check(r.kind == RepetitionKind::Phrase && r.needsClarification,
              "repeated phrase gates");
        check(!analyzeRepetition("a 50 a 50, due volte")
                   .needsClarification,
              "count resolves phrase repeat");
    }
    check(analyzeRepetition("metti il wash a 50").findings.empty(),
          "plain instruction no repetition");
    check(analyzeRepetition("").findings.empty(), "empty no repetition");

    // ---- aggregate
    {
        auto r = assessConverse18("metti il wash a 50");
        check(!r.needsClarification && !r.delay && !r.withhold &&
                  r.reasons.empty(),
              "aggregate clear instruction");
        check(assessConverse18("boh").needsClarification,
              "aggregate boh clarifies");
        check(assessConverse18("ehm").delay, "aggregate ehm delays");
        check(assessConverse18("[ride]").withhold,
              "aggregate [ride] withholds");
        check(assessConverse18("vai vai").needsClarification,
              "aggregate vai vai clarifies");
        check(assessConverse18("alza un pochino").needsClarification,
              "aggregate pochino clarifies");
        auto r2 = assessConverse18("boh");
        check(!r2.reasons.empty(), "aggregate reasons when gated");
        auto r3 = assessConverse18("ehm metti il wash a 50");
        check(!r3.delay && !r3.needsClarification && r3.reasons.empty(),
              "aggregate initial hesitation does not block");
        check(assessConverse18("stop stop").repetition.urgent,
              "aggregate stop stop urgent");
    }

    std::printf("converse18: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
