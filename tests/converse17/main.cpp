// converse17 tests: idioms, homophones/accent loss,
// IT/EN false friends, acronyms/abbreviations.
#include "lumen/converse17/converse17.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace lumen::converse17;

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
    check(containsPhrase("a manetta", "manetta"), "phrase match");
    check(!containsPhrase("manettato", "manetta"), "phrase boundary");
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

    // ---- idioms
    {
        auto r = analyzeIdioms("metti il wash a manetta");
        check(r.kind == IdiomKind::Intensity && r.needsClarification,
              "a manetta no level gates");
        check(r.findings.size() == 1 && !r.findings[0].anchor,
              "a manetta no anchor");
    }
    {
        auto r = analyzeIdioms("metti il wash a manetta, al 100%");
        check(!r.needsClarification && r.findings[0].anchor &&
                  near(*r.findings[0].anchor, 100),
              "a manetta with anchor clear");
    }
    {
        auto r = analyzeIdioms("alza a palla");
        check(r.needsClarification, "a palla gates");
        auto r2 = analyzeIdioms("full blast please");
        check(r2.needsClarification, "full blast gates");
        auto r3 = analyzeIdioms("a tutto gas a ottanta");
        check(!r3.needsClarification && r3.findings[0].anchor &&
                  near(*r3.findings[0].anchor, 80),
              "word-number anchor settles intensity");
    }
    {
        auto r = analyzeIdioms("regolalo a occhio");
        check(r.kind == IdiomKind::Approximation && r.needsClarification,
              "a occhio no value gates");
        auto r2 = analyzeIdioms("a occhio, circa 50");
        check(!r2.needsClarification, "a occhio with value clear");
    }
    {
        auto r = analyzeIdioms("fallo in quattro e quattr'otto");
        check(r.kind == IdiomKind::Urgency && r.urgencyImplied &&
                  !r.needsClarification && !r.withhold,
              "urgency idiom reported, no deadline invented");
        check(r.findings.size() == 1, "long idiom matched once");
        auto r2 = analyzeIdioms("cambialo al volo");
        check(r2.urgencyImplied && !r2.needsClarification, "al volo urgency");
    }
    {
        auto r = analyzeIdioms("in bocca al lupo per stasera");
        check(r.kind == IdiomKind::Ritual && r.withhold &&
                  !r.needsClarification,
              "ritual greeting withheld");
        auto r2 = analyzeIdioms("break a leg tonight");
        check(r2.withhold && r2.kind == IdiomKind::Ritual,
              "break a leg withheld");
    }
    {
        auto r = analyzeIdioms("acqua in bocca, non dirlo a nessuno");
        check(r.kind == IdiomKind::Secrecy && r.withhold,
              "secrecy idiom withheld");
    }
    {
        auto r = analyzeIdioms("dammi una mano con il wash");
        check(r.kind == IdiomKind::Figurative && !r.needsClarification &&
                  !r.withhold,
              "dare una mano is help, clear");
    }
    {
        auto r = analyzeIdioms("mettilo dietro le quinte");
        check(r.kind == IdiomKind::LiteralOrFigurative &&
                  r.needsClarification,
              "dietro le quinte bare gates");
        auto r2 = analyzeIdioms("mettilo dietro le quinte del palco");
        check(!r2.needsClarification, "literal cue settles quinte");
        auto r3 = analyzeIdioms("dietro le quinte della trattativa");
        check(!r3.needsClarification, "figurative cue settles quinte");
        auto r4 = analyzeIdioms(
            "dietro le quinte del palco e della trattativa");
        check(r4.needsClarification, "conflicting cues gate");
    }
    {
        auto r = analyzeIdioms("sotto i riflettori");
        check(r.needsClarification, "riflettori bare gates");
        auto r2 = analyzeIdioms("sotto i riflettori dei media");
        check(!r2.needsClarification, "media cue settles riflettori");
    }
    {
        auto r = analyzeIdioms("accendi il wash a 50");
        check(r.kind == IdiomKind::None && r.findings.empty() &&
                  !r.needsClarification,
              "plain utterance no idiom");
        auto r2 = analyzeIdioms("");
        check(r2.kind == IdiomKind::None && !r2.needsClarification,
              "empty no idiom");
        auto r3 = analyzeIdioms("la manetta della bici");
        check(r3.findings.empty(), "bare manetta is not the idiom");
    }

    // ---- homophones: Italian accent loss
    {
        auto r = analyzeHomophones("accendi il wash e lo spot");
        check(!r.needsClarification && r.kind == HomophoneKind::Resolved,
              "wash e spot conjunction resolved");
    }
    {
        auto r = analyzeHomophones("il wash e acceso");
        bool is = false;
        for (auto& f : r.findings)
            if (f.token == "e" && f.resolved &&
                f.resolved->find("is") == 0)
                is = true;
        check(is && !r.needsClarification, "e before participle is e'");
    }
    {
        auto r = analyzeHomophones("e il wash");
        check(r.needsClarification, "initial e unresolved gates");
        auto r2 = analyzeHomophones("e poi accendi il wash");
        check(!r2.needsClarification, "e poi is conjunction");
        auto r3 = analyzeHomophones("accendi il wash e");
        check(r3.needsClarification, "trailing e gates");
    }
    {
        auto r = analyzeHomophones("mettilo a 50");
        check(!r.needsClarification, "a before value is to");
        auto r2 = analyzeHomophones("Marco a detto di spegnere");
        bool has = false;
        for (auto& f : r2.findings)
            if (f.token == "a" && f.resolved &&
                f.resolved->find("has") == 0)
                has = true;
        check(has && !r2.needsClarification, "a before participle is ha");
    }
    {
        auto r = analyzeHomophones("50 o 80");
        check(!r.needsClarification, "o between values is or");
        auto r2 = analyzeHomophones("o detto di no");
        bool have = false;
        for (auto& f : r2.findings)
            if (f.token == "o" && f.resolved &&
                f.resolved->find("I have") == 0)
                have = true;
        check(have, "o before participle is ho");
        auto r3 = analyzeHomophones("ai wash dai il segnale");
        check(!r3.needsClarification, "ai before noun is to-the");
        auto r4 = analyzeHomophones("ai detto tutto");
        bool youHave = false;
        for (auto& f : r4.findings)
            if (f.token == "ai" && f.resolved &&
                f.resolved->find("you have") == 0)
                youHave = true;
        check(youHave, "ai before participle is hai");
    }
    {
        auto r = analyzeHomophones("accendi la luce");
        check(!r.needsClarification, "la before noun is article");
        auto r2 = analyzeHomophones("metti il wash la");
        bool there = false;
        for (auto& f : r2.findings)
            if (f.token == "la" && f.resolved &&
                f.resolved->find("there") == 0)
                there = true;
        check(there, "final la after noun context reported");
        auto r3 = analyzeHomophones("si puo fare");
        check(!r3.needsClarification, "si before verb reflexive");
        auto r4 = analyzeHomophones("dimmi si");
        check(!r4.needsClarification, "final si is yes");
    }
    {
        auto r = analyzeHomophones("vengo da teatro");
        check(!r.needsClarification, "da before place is from");
        auto r2 = analyzeHomophones("Marco da il via");
        bool gives = false;
        for (auto& f : r2.findings)
            if (f.token == "da" && f.resolved &&
                f.resolved->find("gives") == 0)
                gives = true;
        check(gives, "da il via is da'");
        auto r3 = analyzeHomophones("ne accendi ne spegni");
        check(!r3.needsClarification, "ne...ne pair is neither");
        auto r4 = analyzeHomophones("se vuoi accendilo");
        check(!r4.needsClarification, "se before verb is if");
        auto r5 = analyzeHomophones("li accendi tu");
        check(!r5.needsClarification, "li before verb is them");
        auto r6 = analyzeHomophones("il wash di Marco");
        check(!r6.needsClarification, "di before name is of");
    }
    // ---- homophones: English, writing vs speech
    {
        auto r = analyzeHomophones("go to cue twelve", false);
        check(r.findings.empty() || !r.needsClarification,
              "written EN spelling is evidence");
        auto r2 = analyzeHomophones("go to cue 12", true);
        check(!r2.needsClarification, "ASR cue before number resolved");
        auto r3 = analyzeHomophones("check the cue", true);
        check(r3.needsClarification, "ASR bare cue/queue gates");
        auto r4 = analyzeHomophones("wait in queue up", true);
        check(!r4.needsClarification, "queue up resolved");
    }
    {
        auto r = analyzeHomophones("i have seen it", true);
        check(!r.needsClarification, "have seen resolved");
        auto r2 = analyzeHomophones("scene 12 please", true);
        check(!r2.needsClarification, "scene number resolved");
        auto r3 = analyzeHomophones("the scene", true);
        check(r3.needsClarification, "bare scene/seen gates");
    }
    {
        auto r = analyzeHomophones("bass note lower", true);
        check(!r.needsClarification, "bass note resolved");
        auto r2 = analyzeHomophones("base stand here", true);
        check(!r2.needsClarification, "base stand resolved");
        auto r3 = analyzeHomophones("the bass", true);
        check(r3.needsClarification, "bare bass/base gates");
    }
    {
        auto r = analyzeHomophones("for the wash", true);
        check(!r.needsClarification, "for before article resolved");
        auto r2 = analyzeHomophones("four wash units", true);
        check(!r2.needsClarification, "four before noun resolved");
        auto r3 = analyzeHomophones("right now", true);
        check(!r3.needsClarification, "right now resolved");
        auto r4 = analyzeHomophones("write down it please", true);
        check(!r4.needsClarification, "write down resolved");
        auto r5 = analyzeHomophones("wait for me", true);
        check(!r5.needsClarification, "wait for resolved");
        auto r6 = analyzeHomophones("chord change here", true);
        check(!r6.needsClarification, "chord change resolved");
        auto r7 = analyzeHomophones("power cord please", true);
        // "cord" before "please": no collocate stated, so it gates.
        check(r7.needsClarification, "cord without collocate gates");
        auto r8 = analyzeHomophones("cord cable here", true);
        check(!r8.needsClarification, "cord cable resolved");
    }
    {
        auto r = analyzeHomophones("");
        check(r.kind == HomophoneKind::None && !r.needsClarification,
              "empty homophones");
    }

    // ---- false friends
    {
        auto r = analyzeFalseFriends("accendi la luce in camera da letto");
        check(!r.needsClarification && r.findings.size() == 1 &&
                  r.findings[0].resolved &&
                  *r.findings[0].resolved == "italian",
              "camera da letto is room");
        auto r2 = analyzeFalseFriends("turn on the video camera");
        check(!r2.needsClarification && r2.findings[0].resolved &&
                  *r2.findings[0].resolved == "english",
              "video camera is device");
        auto r3 = analyzeFalseFriends("camera");
        check(r3.needsClarification, "bare camera no evidence gates");
        auto r4 = analyzeFalseFriends("accendi la camera please");
        check(r4.mixedLanguage && r4.needsClarification,
              "mixed utterance camera gates");
        auto r5 = analyzeFalseFriends("accendi la camera please",
                                      LanguageHint::Italian);
        check(!r5.needsClarification, "caller hint settles camera");
    }
    {
        auto r = analyzeFalseFriends("in estate fa caldo");
        check(!r.needsClarification, "in estate is summer");
        auto r2 = analyzeFalseFriends("real estate agent");
        check(!r2.needsClarification, "real estate is property");
        auto r3 = analyzeFalseFriends("estate");
        check(r3.needsClarification, "bare estate gates");
    }
    {
        auto r = analyzeFalseFriends("eventualmente lo cambiamo se serve");
        check(!r.needsClarification &&
                  *r.findings[0].resolved == "italian",
              "eventualmente is possibly");
        auto r2 = analyzeFalseFriends("eventually we will change it");
        check(!r2.needsClarification &&
                  *r2.findings[0].resolved == "english",
              "eventually in English utterance clear");
        auto r3 = analyzeFalseFriends("eventually lo cambiamo");
        check(r3.needsClarification,
              "English form in Italian utterance gates");
        auto r4 = analyzeFalseFriends("attualmente il wash e acceso");
        check(!r4.needsClarification, "attualmente is currently");
        auto r5 = analyzeFalseFriends("actually the wash is on");
        check(!r5.needsClarification, "actually in English clear");
    }
    {
        auto r = analyzeFalseFriends("il sensore e sensibile alla luce");
        check(!r.needsClarification, "sensibile alla luce is sensitive");
        auto r2 = analyzeFalseFriends("a sensible decision");
        check(!r2.needsClarification, "sensible decision reasonable");
        auto r3 = analyzeFalseFriends("i parenti e gli zii arrivano");
        check(!r3.needsClarification, "parenti are relatives");
        auto r4 = analyzeFalseFriends("my parents and mother arrive");
        check(!r4.needsClarification, "parents are genitori");
        auto r5 = analyzeFalseFriends("un argomento interessante");
        check(!r5.needsClarification, "argomento is topic");
        auto r6 = analyzeFalseFriends("il tessuto e morbido al tatto");
        check(!r6.needsClarification, "morbido is soft");
        auto r7 = analyzeFalseFriends("in fabbrica ci sono gli operai");
        check(!r7.needsClarification, "fabbrica is factory");
        auto r8 = analyzeFalseFriends("cotton fabric material");
        check(!r8.needsClarification, "fabric is tessuto");
    }
    {
        auto r = analyzeFalseFriends("accendi il wash");
        check(r.kind == FalseFriendKind::None && !r.needsClarification,
              "no false friend stated");
        auto r2 = analyzeFalseFriends("");
        check(r2.kind == FalseFriendKind::None, "empty false friends");
    }

    // ---- acronyms
    {
        auto r = analyzeAcronyms("collega il DMX e i LED");
        check(!r.needsClarification && r.findings.size() == 2,
              "DMX and LED unique clear");
        auto r2 = analyzeAcronyms("postazione FOH con MIDI e OSC");
        check(!r2.needsClarification, "FOH MIDI OSC clear");
        auto r3 = analyzeAcronyms("D.M.X. collegato");
        check(!r3.needsClarification && r3.findings.size() == 1 &&
                  r3.findings[0].normalized == "dmx",
              "dotted DMX normalised");
        auto r4 = analyzeAcronyms("fixture IP65 e DMX512");
        check(!r4.needsClarification, "IP65 DMX512 known");
    }
    {
        auto r = analyzeAcronyms("accendi il PA");
        check(r.needsClarification && r.kind == AcronymKind::Ambiguous,
              "bare PA gates");
        auto r2 = analyzeAcronyms("impianto PA audio con casse");
        check(!r2.needsClarification &&
                  r2.findings[0].resolved &&
                  r2.findings[0].resolved->find("public address") == 0,
              "PA audio cue settles");
        auto r3 = analyzeAcronyms("il PA e l'assistente con agenda");
        check(!r3.needsClarification, "PA assistant cue settles");
    }
    {
        auto r = analyzeAcronyms("controlla AC");
        check(r.needsClarification, "bare AC gates");
        auto r2 = analyzeAcronyms("AC aria condizionata in sala");
        check(!r2.needsClarification, "AC air conditioning cue");
        auto r3 = analyzeAcronyms("alimentazione AC 230");
        check(!r3.needsClarification, "AC current cue");
        auto r4 = analyzeAcronyms("AC aria e corrente insieme");
        check(r4.needsClarification, "AC conflicting cues gate");
    }
    {
        auto r = analyzeAcronyms("microfono RF wireless");
        check(!r.needsClarification, "RF wireless cue");
        auto r2 = analyzeAcronyms("controlla RF");
        check(r2.needsClarification, "bare RF gates");
        auto r3 = analyzeAcronyms("indirizzo IP di rete");
        check(!r3.needsClarification, "IP address cue");
        auto r4 = analyzeAcronyms("protezione IP polvere e acqua");
        check(!r4.needsClarification, "IP rating cue");
    }
    {
        auto r = analyzeAcronyms("fade di 5 sec");
        check(!r.needsClarification, "sec with number is seconds");
        auto r2 = analyzeAcronyms("vino sec in bottiglia");
        check(!r2.needsClarification, "sec wine is dry");
        auto r3 = analyzeAcronyms("pausa 2 min");
        check(!r3.needsClarification, "min with number is minutes");
        auto r4 = analyzeAcronyms("valore min del livello");
        check(!r4.needsClarification, "min value is minimum");
        auto r5 = analyzeAcronyms("vol 50");
        check(!r5.needsClarification, "vol with number is level");
        auto r6 = analyzeAcronyms("ch 12 del dimmer");
        check(!r6.needsClarification, "ch with number is channel");
        auto r7 = analyzeAcronyms("controlla il vol");
        check(r7.needsClarification, "bare vol gates");
    }
    {
        auto r = analyzeAcronyms("collega il XYZ");
        check(r.kind == AcronymKind::Unknown && r.needsClarification &&
                  r.findings[0].unknown && r.findings[0].expansions.empty(),
              "unknown acronym gates, no invented expansion");
        auto r2 = analyzeAcronyms("collega il XYZ", {{"xyz", "house box"}});
        check(!r2.needsClarification &&
                  r2.findings[0].cue == "caller registry",
              "caller registry settles unknown acronym");
        auto r3 = analyzeAcronyms("accendi il wash a 50");
        check(r3.kind == AcronymKind::None && r3.findings.empty(),
              "lowercase words are not acronyms");
        auto r4 = analyzeAcronyms("DMX DMX DMX");
        check(r4.findings.size() == 1, "repeated acronym reported once");
        auto r5 = analyzeAcronyms("");
        check(r5.kind == AcronymKind::None, "empty acronyms");
    }

    // ---- aggregate
    {
        auto r = assessConverse17("accendi il wash e lo spot a 50");
        check(!r.needsClarification && !r.withhold && r.reasons.empty(),
              "aggregate clean utterance");
        auto r2 = assessConverse17("mettilo a manetta sul PA");
        check(r2.needsClarification && r2.reasons.size() >= 2,
              "aggregate idiom+acronym gate with reasons");
        auto r3 = assessConverse17("in bocca al lupo");
        check(r3.withhold && !r3.needsClarification,
              "aggregate ritual withheld not clarified");
        Converse17Options opt;
        opt.fromSpeech = true;
        auto r4 = assessConverse17("check the cue", opt);
        check(r4.needsClarification, "aggregate ASR option gates cue");
        auto r5 = assessConverse17("check the cue");
        check(!r5.needsClarification, "aggregate written cue clear");
        Converse17Options opt2;
        opt2.extraAcronyms = {{"xyz", "house box"}};
        auto r6 = assessConverse17("collega il XYZ", opt2);
        check(!r6.needsClarification, "aggregate registry option");
    }

    std::printf("converse17: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
