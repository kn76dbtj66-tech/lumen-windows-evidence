// converse19 tests: agency/voice, attachment/scope, expressive
// orthography, non-actual frames.
#include "lumen/converse19/converse19.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse19;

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
    check(containsPhrase("si accende", "si"), "phrase match");
    check(!containsPhrase("simula", "si"), "phrase boundary");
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

    // ---- agency: passive
    {
        auto r = analyzeAgency("la luce è stata abbassata");
        check(r.kind == AgencyKind::AgentlessPassive && r.withhold &&
                  !r.needsClarification,
              "agentless passive sole withheld");
        auto r2 = analyzeAgency("la luce è stata abbassata da Marco");
        check(r2.kind == AgencyKind::PassiveWithAgent &&
                  r2.findings[0].agent == "marco" &&
                  r2.findings[0].resolved,
              "passive with named agent");
        auto r3 = analyzeAgency("è stata abbassata dal tecnico");
        check(r3.kind == AgencyKind::PassiveWithAgent,
              "passive dal tecnico agent");
        auto r4 = analyzeAgency("è stata abbassata, riportala a 50");
        check(!r4.withhold && !r4.needsClarification,
              "passive mixed with instruction reported only");
        auto r5 = analyzeAgency("the wash was dimmed");
        check(r5.kind == AgencyKind::AgentlessPassive && r5.withhold,
              "EN agentless passive");
        auto r6 = analyzeAgency("the wash was dimmed by Marco");
        check(r6.kind == AgencyKind::PassiveWithAgent, "EN passive agent");
        check(analyzeAgency("è stata abbassata da ieri").kind ==
                  AgencyKind::AgentlessPassive,
              "da ieri is time, not agent");
    }
    // ---- agency: si constructions
    {
        auto r = analyzeAgency("si accende il wash alle 20");
        check(r.kind == AgencyKind::ImpersonalSi &&
                  r.needsClarification,
              "bare si accende gates");
        auto r2 = analyzeAgency("la luce si è spenta");
        check(r2.kind == AgencyKind::Anticausative && r2.withhold &&
                  !r2.needsClarification,
              "anticausative sole withheld");
        auto r3 = analyzeAgency("la luce si è spenta da sola");
        check(r3.findings[0].resolved &&
                  r3.findings[0].agent == "self",
              "anticausative da sola resolved");
        auto r4 = analyzeAgency("la luce si accende alle 20");
        check(r4.kind == AgencyKind::Anticausative && r4.withhold,
              "middle si with noun subject withheld sole");
        auto r5 = analyzeAgency("si prega di spegnere i telefoni");
        check(r5.kind == AgencyKind::FormalRequest &&
                  !r5.needsClarification && !r5.withhold,
              "si prega formal request clear");
        auto r6 = analyzeAgency("si dice che il wash è rotto");
        check(!r6.needsClarification && r6.withhold,
              "si dice report withheld sole");
    }
    // ---- agency: causative / permissive / leave-as-is
    {
        auto r = analyzeAgency("fai accendere la luce");
        check(r.kind == AgencyKind::CausativeNoAgent &&
                  r.needsClarification,
              "fare without actor gates");
        auto r2 = analyzeAgency("fai accendere a Marco la luce");
        check(r2.kind == AgencyKind::CausativeWithAgent &&
                  r2.findings[0].agent == "marco" &&
                  !r2.needsClarification,
              "fare with actor clear");
        auto r3 = analyzeAgency("fai accendere la luce al tecnico");
        check(!r3.needsClarification, "fare al tecnico actor");
        auto r4 = analyzeAgency("have Marco turn on the wash");
        check(r4.kind == AgencyKind::CausativeWithAgent,
              "EN have Marco turn");
        auto r5 = analyzeAgency("have it dimmed");
        check(r5.kind == AgencyKind::CausativeNoAgent &&
                  r5.needsClarification,
              "EN have it dimmed gates");
        auto r6 = analyzeAgency("lascia acceso il wash");
        check(r6.kind == AgencyKind::LeaveAsIs &&
                  !r6.needsClarification,
              "lascia acceso leave-as-is clear");
        auto r7 = analyzeAgency("lascia il wash acceso");
        check(r7.kind == AgencyKind::LeaveAsIs, "lascia il wash acceso");
        auto r8 = analyzeAgency("lascia accendere la luce");
        check(r8.kind == AgencyKind::Permissive &&
                  r8.needsClarification,
              "lascia accendere la luce gates");
        auto r9 = analyzeAgency("lascia accendere Marco");
        check(r9.kind == AgencyKind::Permissive &&
                  !r9.needsClarification,
              "lascia accendere Marco clear");
        auto r10 = analyzeAgency("lascia che Marco accenda la luce");
        check(!r10.needsClarification, "lascia che clear");
        auto r11 = analyzeAgency("leave it on");
        check(r11.kind == AgencyKind::LeaveAsIs, "EN leave it on");
    }
    // ---- agency: hortative / existential / partitive
    {
        auto r = analyzeAgency("accendiamo il wash");
        check(r.kind == AgencyKind::Hortative && r.needsClarification,
              "bare hortative gates");
        auto r2 = analyzeAgency("accendiamo noi il wash");
        check(r2.kind == AgencyKind::HortativeOurs && r2.withhold &&
                  !r2.needsClarification,
              "accendiamo noi withheld");
        auto r3 = analyzeAgency("accendiamo insieme il wash");
        check(!r3.needsClarification && !r3.withhold,
              "accendiamo insieme joint clear");
        auto r4 = analyzeAgency("let's turn on the wash");
        check(r4.kind == AgencyKind::Hortative &&
                  r4.needsClarification,
              "let's gates");
        auto r5 = analyzeAgency("andiamo ad accendere il wash");
        check(r5.needsClarification, "andiamo ad accendere gates");
        auto r6 = analyzeAgency("c'è una luce accesa");
        check(r6.kind == AgencyKind::Existential && r6.withhold,
              "existential sole withheld");
        auto r7 = analyzeAgency("c'è una luce accesa, spegnila");
        check(!r7.withhold, "existential mixed reported");
        auto r8 = analyzeAgency("there are two washes on stage");
        check(r8.kind == AgencyKind::Existential && r8.withhold,
              "EN existential");
        auto r9 = analyzeAgency("ne accendi due");
        check(r9.kind == AgencyKind::PartitiveNe &&
                  r9.needsClarification,
              "partitive ne set unstated gates");
        auto r10 = analyzeAgency("ne accendi due di wash");
        check(!r10.needsClarification, "partitive di wash resolved");
        check(analyzeAgency("metti il wash a 50").findings.empty(),
              "plain instruction no agency");
        check(analyzeAgency("").findings.empty(), "empty no agency");
    }

    // ---- attachment: PP
    {
        auto r = analyzeAttachment("accendi la luce con il telefono");
        check(r.kind == AttachKind::PpInstrument &&
                  r.needsClarification &&
                  r.findings[0].readings.size() == 2,
              "PP instrument attachment gates");
        auto r2 = analyzeAttachment("accendi la luce, con il telefono");
        check(!r2.needsClarification, "comma settles PP attachment");
        auto r3 = analyzeAttachment("con il telefono accendi la luce");
        check(!r3.needsClarification &&
                  r3.kind == AttachKind::PpInstrument,
              "fronted tool phrase clear");
        auto r4 = analyzeAttachment("accendi la luce usando il telefono");
        check(!r4.needsClarification, "usando instrument clear");
        auto r5 = analyzeAttachment("metti una luce per Marco");
        check(r5.kind == AttachKind::PpBeneficiary &&
                  r5.needsClarification,
              "per Marco beneficiary gates");
        auto r6 = analyzeAttachment("metti una luce per lo spettacolo");
        check(!r6.needsClarification, "per lo spettacolo purpose clear");
        auto r7 = analyzeAttachment("accendi la luce da Marco");
        check(r7.kind == AttachKind::PpSource && r7.needsClarification,
              "da Marco source gates");
        check(analyzeAttachment("accendi la luce con Marco")
                  .findings.empty(),
              "con Marco accompaniment not claimed");
    }
    // ---- attachment: relative clause
    {
        auto r = analyzeAttachment("la luce della scena che è rotta");
        check(r.kind == AttachKind::RelativeClause &&
                  r.needsClarification,
              "relative same gender gates");
        auto r2 = analyzeAttachment("la luce del wash che è rotta");
        check(!r2.needsClarification,
              "gender agreement rotta resolves to luce");
        auto r3 = analyzeAttachment("la luce del wash che è rotto");
        check(!r3.needsClarification,
              "gender agreement rotto resolves to wash");
        auto r4 = analyzeAttachment("la luce del wash che lampeggia");
        check(r4.needsClarification,
              "invariant verb relative gates");
        auto r5 = analyzeAttachment("la luce della scena, che è rotta");
        check(!r5.needsClarification, "comma relative resolves");
    }
    // ---- attachment: modifier scope / comparative
    {
        auto r = analyzeAttachment("metti luci rosse e blu");
        check(r.kind == AttachKind::ModifierScope &&
                  r.needsClarification,
              "luci rosse e blu scope gates");
        auto r2 = analyzeAttachment("metti luci rosse e blu, ciascuna");
        check(!r2.needsClarification, "ciascuna distributes");
        auto r3 = analyzeAttachment("metti luci rosse e blu, metà e metà");
        check(!r3.needsClarification, "meta splits groups");
        auto r4 = analyzeAttachment("accendi le vecchie luci e wash");
        check(r4.kind == AttachKind::ModifierScope &&
                  r4.needsClarification,
              "vecchie over both nouns gates");
        auto r5 = analyzeAttachment("metti il wash più forte di Marco");
        check(r5.kind == AttachKind::ComparativeEllipsis &&
                  r5.needsClarification,
              "piu forte di Marco gates");
        auto r6 = analyzeAttachment("metti il wash più forte di Marco, a 80");
        check(!r6.needsClarification, "anchor settles comparative");
        check(analyzeAttachment("metti il wash a 50").findings.empty(),
              "plain instruction no attachment");
        check(analyzeAttachment("").findings.empty(), "empty attachment");
    }

    // ---- orthography: lengthening
    {
        auto r = analyzeOrthography("siii");
        check(r.kind == OrthoKind::Lengthening && r.withhold &&
                  r.findings[0].base == "si",
              "sole siii agreement withheld");
        auto r2 = analyzeOrthography("noooo");
        check(r2.withhold && r2.findings[0].base == "no",
              "sole noooo refusal withheld");
        auto r3 = analyzeOrthography("daiii");
        check(r3.needsClarification && !r3.withhold,
              "sole daiii gates like dai");
        auto r4 = analyzeOrthography("ehmmm");
        check(r4.delay && !r4.needsClarification,
              "lengthened hesitation delays");
        auto r5 = analyzeOrthography("accendiii la luce");
        check(r5.urgent && !r5.needsClarification,
              "lengthened command urgent clear");
        auto r6 = analyzeOrthography("grazieee, accendi la luce");
        check(!r6.needsClarification && !r6.withhold,
              "mixed lengthening reported");
        check(analyzeOrthography("bella luce").findings.empty(),
              "natural double letter not lengthening");
    }
    // ---- orthography: punctuation / caps / laughter / asterisk
    {
        auto r = analyzeOrthography("accendi la luce!!!");
        check(r.urgent && !r.needsClarification, "!!! urgent clear");
        auto r2 = analyzeOrthography("accendi la luce???");
        check(r2.needsClarification, "??? doubt gates imperative");
        auto r3 = analyzeOrthography("accendi la luce?!");
        check(r3.kind == OrthoKind::MixedPunct &&
                  r3.needsClarification,
              "?! doubt gates imperative");
        auto r4 = analyzeOrthography("davvero?!");
        check(!r4.needsClarification, "?! without command reported");
        auto r5 = analyzeOrthography("!!!");
        check(r5.withhold && !r5.urgent, "sole !!! withheld");
        auto r6 = analyzeOrthography("???");
        check(r6.needsClarification, "sole ??? gates");
        auto r7 = analyzeOrthography("ACCENDI LA LUCE");
        check(r7.kind == OrthoKind::CapsShout && r7.urgent &&
                  !r7.needsClarification,
              "caps shout urgent clear");
        check(analyzeOrthography("metti il DMX a 50").findings.empty(),
              "lone acronym not shouting");
        auto r8 = analyzeOrthography("ahahah");
        check(r8.kind == OrthoKind::TypedLaughter && r8.withhold,
              "sole typed laughter withheld");
        auto r9 = analyzeOrthography("ahahah accendi la luce");
        check(!r9.withhold && !r9.needsClarification,
              "mixed laughter reported");
        check(analyzeOrthography("lol").withhold, "sole lol withheld");
        auto r10 = analyzeOrthography("*wash");
        check(r10.kind == OrthoKind::AsteriskCorrection &&
                  r10.needsClarification,
              "lone asterisk correction gates");
        auto r11 = analyzeOrthography("accendi la luce *wash");
        check(r11.needsClarification, "trailing asterisk correction");
        auto r12 = analyzeOrthography("metti *wash* a 50");
        check(r12.kind == OrthoKind::AsteriskEmphasis &&
                  !r12.needsClarification,
              "paired asterisk emphasis clear");
        check(analyzeOrthography("*applausi*").findings.empty(),
              "non-speech asterisk stays converse18");
        check(analyzeOrthography("metti il wash a 50").findings.empty(),
              "plain instruction no orthography");
        check(analyzeOrthography("").findings.empty(), "empty ortho");
    }

    // ---- frame
    {
        auto r = analyzeFrame("facciamo finta di accendere la luce");
        check(r.kind == FrameKind::Pretend && r.withhold &&
                  !r.needsClarification,
              "pretend withheld");
        auto r2 = analyzeFrame("non fare finta, accendi davvero la luce");
        check(!r2.withhold && !r2.needsClarification,
              "negated pretend clear");
        auto r3 = analyzeFrame("in simulazione accendi il wash");
        check(r3.kind == FrameKind::Simulation && r3.withhold,
              "simulation withheld");
        auto r4 = analyzeFrame("simula l'accensione del wash");
        check(r4.withhold, "simula withheld");
        auto r5 = analyzeFrame("prova a secco: accendi il wash");
        check(r5.withhold && !r5.needsClarification,
              "dry run withheld");
        auto r6 = analyzeFrame("in prova accendi il wash");
        check(r6.kind == FrameKind::Rehearsal &&
                  r6.needsClarification && !r6.withhold,
              "rehearsal gates, may be real");
        auto r7 = analyzeFrame("in prova a secco accendi il wash");
        check(r7.withhold && !r7.needsClarification,
              "rehearsal dry run withheld");
        auto r8 = analyzeFrame("prova reale: accendi il wash");
        check(r8.kind == FrameKind::LiveTest && !r8.withhold &&
                  !r8.needsClarification,
              "live test clear");
        auto r9 = analyzeFrame("[accende la luce]");
        check(r9.kind == FrameKind::StageDirection && r9.withhold,
              "stage direction withheld");
        check(analyzeFrame("[ride]").findings.empty(),
              "non-speech bracket stays converse18");
        check(analyzeFrame("(a parte: accendi)").findings.empty(),
              "aside stays converse18");
        auto r10 = analyzeFrame("MARCO: accendi la luce");
        check(r10.kind == FrameKind::ScriptCue && r10.withhold,
              "script label withheld");
        auto r11 = analyzeFrame("CLAUDIO: accendi la luce");
        check(!r11.withhold && !r11.needsClarification,
              "assistant label clear");
        check(analyzeFrame("alle 20:30 accendi la luce").findings.empty(),
              "clock time not a script label");
        auto r12 = analyzeFrame("ho sognato che accendevi la luce");
        check(r12.kind == FrameKind::DreamReport && r12.withhold,
              "dream withheld");
        auto r13 = analyzeFrame("nel film accende la luce");
        check(r13.kind == FrameKind::FictionReport && r13.withhold,
              "fiction withheld");
        auto r14 = analyzeFrame("per esempio: accendi il wash a 50");
        check(r14.kind == FrameKind::ExampleInstruction && r14.withhold,
              "example imperative withheld");
        check(analyzeFrame("wash, spot, per esempio").findings.empty(),
              "example list stays converse16");
        auto r15 = analyzeFrame("sei un tecnico, accendi la luce");
        check(r15.kind == FrameKind::Roleplay &&
                  r15.needsClarification,
              "roleplay gates");
        check(analyzeFrame("metti il wash a 50").findings.empty(),
              "plain instruction no frame");
        check(analyzeFrame("").findings.empty(), "empty frame");
    }

    // ---- aggregate
    {
        auto r = assessConverse19("metti il wash a 50");
        check(!r.needsClarification && !r.delay && !r.withhold &&
                  !r.urgent && r.reasons.empty(),
              "aggregate clear instruction");
        check(assessConverse19("fai accendere la luce")
                  .needsClarification,
              "aggregate causative clarifies");
        check(assessConverse19("ehmmm").delay, "aggregate delay");
        check(assessConverse19("[accende la luce]").withhold,
              "aggregate stage direction withholds");
        check(assessConverse19("ahahah").withhold,
              "aggregate laughter withholds");
        check(assessConverse19("ACCENDI LA LUCE").urgent,
              "aggregate shout urgent");
        check(assessConverse19("in prova accendi il wash")
                  .needsClarification,
              "aggregate rehearsal clarifies");
        check(assessConverse19("accendi la luce con il telefono")
                  .needsClarification,
              "aggregate attachment clarifies");
        auto r2 = assessConverse19("si accende il wash");
        check(!r2.reasons.empty(), "aggregate reasons when gated");
    }

    std::printf("converse19: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
