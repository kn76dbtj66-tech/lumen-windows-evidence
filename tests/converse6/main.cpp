// Tests for LUMEN converse6 (grounded / multi-operator / accessible
// dialogue). No model, no network, no file I/O. Run from repo root:
//   g++ -std=c++20 -O2 -Wall -Wextra -I include tests/converse6/main.cpp
//       src/converse6/*.cpp -o /tmp/converse6_tests && /tmp/converse6_tests
// (CMake integration outside this slice: add src/converse6/*.cpp to
//  lumen_core and `converse6` to the test-suite list.)
#include "lumen/converse6/converse6.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse6;
namespace {
int checks = 0, failures = 0;
void check(bool ok, const std::string& what) {
    ++checks;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++failures;
}
bool contains(const std::string& s, const std::string& n) {
    return s.find(n) != std::string::npos;
}
bool near(double a, double b, double eps = 1e-6) {
    return std::fabs(a - b) < eps;
}
Proposition prop(const std::string& id, const std::string& key,
                 const std::string& value, const std::string& src = "op") {
    Proposition p;
    p.id = id; p.key = key; p.value = value; p.source = src;
    return p;
}
}  // namespace

int main() {
    // ---- utils
    check(foldText("Perché È così") == "perche e cosi", "fold accents");
    auto esc = unescapeField(escapeField("a\tb\nc,d\\e"));
    check(esc && *esc == "a\tb\nc,d\\e", "escape round-trip");
    check(!unescapeField("bad\\x"), "bad escape rejected");
    check(clamp01(2.0) == 1.0 && clamp01(-1.0) == 0.0, "clamp01");

    // ---- common ground
    {
        CommonGround cg;
        check(cg.propose(prop("p1", "venue", "teatro")) ==
                  ProposeResult::Added, "cg propose");
        check(cg.propose(prop("p1", "venue", "club")) ==
                  ProposeResult::DuplicateId, "cg duplicate id");
        check(cg.propose(prop("", "venue", "club")) ==
                  ProposeResult::Invalid, "cg empty id invalid");
        check(cg.propose(prop("p2", "venue", "Teatro", "guest")) ==
                  ProposeResult::Reinforced, "cg same value reinforces");
        check(cg.all().size() == 1, "cg reinforce adds nothing");
        check(!cg.agreed("venue", 0), "cg proposed is not agreed");
        check(cg.accept("p1", "op"), "cg accept");
        check(cg.agreed("venue", 0) &&
                  cg.agreed("venue", 0)->value == "teatro", "cg agreed");
        check(!cg.accept("p1", "op"), "cg double accept rejected");
        // Conflict: new value contests both, agreed disappears.
        check(cg.propose(prop("p3", "venue", "club", "guest")) ==
                  ProposeResult::ConflictContested, "cg conflict");
        check(cg.contestedKeys().size() == 1 &&
                  cg.contestedKeys()[0] == "venue", "cg contested key");
        check(!cg.agreed("venue", 0), "cg contested not agreed");
        check(cg.resolve("venue", "p3", "op"), "cg resolve");
        check(cg.agreed("venue", 0)->value == "club", "cg winner agreed");
        check(cg.contestedKeys().empty(), "cg contest cleared");
        check(!cg.resolve("venue", "nope", "op"), "cg resolve unknown");
        // Retract only by source.
        cg.propose(prop("p4", "palette", "warm", "designer"));
        check(!cg.retract("p4", "op"), "cg retract by other denied");
        check(cg.retract("p4", "designer"), "cg retract by source");
        // Rejecting one side of a contest frees the other.
        cg.propose(prop("p5", "curfew", "23:00"));
        cg.propose(prop("p6", "curfew", "01:00", "guest"));
        check(cg.reject("p6", "op"), "cg reject contestant");
        check(cg.pending().size() == 1 &&
                  cg.pending()[0].id == "p5", "cg survivor back to proposed");
        // Expiry.
        auto timed = prop("p7", "haze", "yes");
        timed.expiresAt = 100;
        cg.propose(timed);
        cg.accept("p7", "op");
        check(cg.agreed("haze", 50).has_value(), "cg not yet expired");
        check(!cg.agreed("haze", 100), "cg expired not agreed");
        check(cg.expire(100) == 1, "cg expire count");
        check(!cg.audit().empty(), "cg audit written");
        // Persistence + tamper.
        std::string data = cg.serialize();
        auto back = CommonGround::deserialize(data);
        check(back && back->all().size() == cg.all().size(),
              "cg serialize round-trip");
        check(back && back->agreed("venue", 0)->value == "club",
              "cg round-trip keeps state");
        std::string tampered = data;
        tampered[tampered.find("club")] = 'X';
        std::string err;
        check(!CommonGround::deserialize(tampered, &err) && !err.empty(),
              "cg tamper detected");
        check(!CommonGround::deserialize("garbage"), "cg garbage rejected");
    }

    // ---- incremental speech
    {
        HypothesisStabilizer hs(0.35, 700);
        auto u1 = hs.feed({"accendi le", 0.9, 0, false});
        check(u1.event == StreamEvent::None && u1.stableText.empty(),
              "asr first partial nothing stable");
        auto u2 = hs.feed({"accendi le luci", 0.9, 200, false});
        check(u2.event == StreamEvent::Extended &&
                  u2.stableText == "accendi le" &&
                  u2.volatileText == "luci", "asr stable prefix grows");
        auto u3 = hs.feed({"accendi le luci blu", 0.9, 400, false});
        check(u3.stableText == "accendi le luci", "asr stable extends");
        auto low = hs.feed({"accendi le luci verdi", 0.1, 500, false});
        check(low.event == StreamEvent::RejectedLowConfidence,
              "asr low confidence rejected");
        check(!hs.endpointReady(1000), "asr endpoint not yet");
        check(hs.endpointReady(1200), "asr endpoint after silence");
        auto rev = hs.feed({"spegni le luci blu", 0.9, 1300, false});
        check(rev.event == StreamEvent::Revised &&
                  rev.revisionCount == 1, "asr revision explicit");
        check(rev.stableText.empty() || rev.stableText == "spegni",
              "asr stable shrinks on revision");
        auto ooo = hs.feed({"spegni tutto", 0.9, 1200, false});
        check(ooo.event == StreamEvent::RejectedOutOfOrder,
              "asr out-of-order rejected");
        auto fin = hs.feed({"spegni le luci blu", 0.2, 1500, true});
        check(fin.event == StreamEvent::Final &&
                  fin.stableText == "spegni le luci blu" &&
                  fin.volatileText.empty(), "asr final commits (low conf ok)");
        check(hs.finished(), "asr finished");
        check(hs.feed({"altro", 0.9, 1600, false}).event ==
                  StreamEvent::RejectedOutOfOrder,
              "asr after final rejected");
        hs.reset();
        check(!hs.finished() && hs.revisionCount() == 0, "asr reset");
    }

    // ---- lexicon repair
    {
        check(levenshtein("kitten", "sitting") == 3, "levenshtein");
        check(levenshtein("", "abc") == 3, "levenshtein empty");
        check(phoneticKey("phone") == phoneticKey("fone"), "phonetic ph=f");
        check(phoneticKey("che") == "ke", "phonetic che=ke");
        check(phoneticKey("giallo") == phoneticKey("gialo"),
              "phonetic doubles collapse");
        std::vector<LexEntry> lex = {
            {"Wash Front", {"front wash", "lavaggi frontali"}, "group"},
            {"Beam Back", {"beam"}, "group"},
            {"Spot Solo", {}, "group"},
            {"Spot Duo", {}, "group"},
        };
        auto exact = correctTerm("wash front", lex);
        check(exact.exact && exact.best == "Wash Front", "lex exact");
        auto alias = correctTerm("lavaggi frontali", lex);
        check(alias.best == "Wash Front" && alias.exact, "lex alias exact");
        auto typo = correctTerm("wash frnt", lex);
        check(typo.best == "Wash Front" && !typo.exact &&
                  typo.bestScore > 0.7, "lex typo corrected");
        auto amb = correctTerm("spot", lex);
        check(amb.ambiguous, "lex ambiguous margin flagged");
        auto gib = correctTerm("zxqwkj", lex);
        check(gib.best.empty() && gib.candidates.empty(),
              "lex gibberish no match");
        check(correctTerm("beam", lex, 1).candidates.size() == 1,
              "lex candidate cap");
        check(correctTerm("wash", {}).best.empty(), "lex empty lexicon");

        auto spelled = parseSpelled("emme a erre ci o");
        check(spelled && *spelled == "MARCO", "spell italian names");
        check(parseSpelled("alfa bravo charlie").value() == "ABC",
              "spell NATO");
        check(parseSpelled("doppia vu").value() == "W", "spell doppia vu");
        check(parseSpelled("ics ipsilon zeta").value() == "XYZ",
              "spell ics/ipsilon");
        check(parseSpelled("x y z").value() == "XYZ", "spell bare letters");
        check(!parseSpelled("emme banana"), "spell unknown rejected");
        check(!parseSpelled(""), "spell empty rejected");

        check(parseDigitSequence("tre uno due").value() == "312",
              "digits italian");
        check(parseDigitSequence("three one two").value() == "312",
              "digits english");
        check(parseDigitSequence("doppio tre").value() == "33",
              "digits doppio");
        check(parseDigitSequence("5 1 2").value() == "512",
              "digits literal");
        check(!parseDigitSequence("tre banana"), "digits unknown rejected");
        check(!parseDigitSequence("doppio"), "digits dangling doppio");
        check(readbackDigits("312", true) == "tre uno due",
              "readback italian");
        check(readbackDigits("312", false) == "three one two",
              "readback english");
        check(readbackDigits("3a2", true).empty(), "readback invalid");
        // Round-trip readback -> parse.
        check(parseDigitSequence(readbackDigits("407", true)).value() ==
                  "407", "readback round-trip");
    }

    // ---- multi-operator
    {
        MultiParty mp;
        check(mp.addParticipant({"op", "Operatore", PartyRole::Operator}),
              "mp add operator");
        check(!mp.addParticipant({"op", "Dup", PartyRole::Guest}),
              "mp duplicate rejected");
        check(!mp.addParticipant({"", "No", PartyRole::Guest}),
              "mp empty id rejected");
        mp.addParticipant({"des", "Designer", PartyRole::Designer});
        mp.addParticipant({"guest", "Ospite", PartyRole::Guest});
        mp.addParticipant({"perf", "Cantante", PartyRole::Performer});
        mp.addParticipant({"safe", "Sicurezza", PartyRole::SafetyOfficer});
        auto sub = [&](const char* who, const char* key, const char* val,
                       bool stop = false) {
            FloorProposal p;
            p.participantId = who; p.actionKey = key; p.value = val;
            p.isSafetyStop = stop;
            return mp.submit(p);
        };
        check(sub("ghost", "palette", "warm") ==
                  Arbitration::DenyAbsent, "mp unknown denied");
        check(sub("guest", "palette", "warm") ==
                  Arbitration::NeedsConfirmation, "mp guest needs confirm");
        check(mp.pendingGuest("palette").has_value(), "mp guest pending");
        check(mp.confirmPending("palette", "perf") == Arbitration::Queue,
              "mp performer cannot confirm");
        check(mp.confirmPending("palette", "guest") == Arbitration::Queue,
              "mp guest cannot self-confirm");
        check(mp.confirmPending("palette", "op") == Arbitration::Allow,
              "mp operator confirms guest");
        check(mp.active("palette")->value == "warm", "mp confirmed active");
        check(sub("perf", "palette", "cold") == Arbitration::Allow,
              "mp performer outranks confirmed guest proposal");
        check(sub("op", "mode", "auto") == Arbitration::Allow,
              "mp operator sets mode");
        check(sub("perf", "mode", "manual") == Arbitration::Queue,
              "mp performer queues behind operator");
        check(sub("des", "mode", "semi") == Arbitration::Allow,
              "mp designer outranks operator");
        check(sub("op", "mode", "semi") == Arbitration::Allow,
              "mp same value reinforces");
        mp.addParticipant({"des2", "Designer2", PartyRole::Designer});
        check(sub("des2", "mode", "auto") == Arbitration::ConflictAsk,
              "mp equal rank conflict asks");
        check(mp.active("mode")->value == "semi",
              "mp conflict keeps original");
        mp.setPresent("des2", false);
        check(sub("des2", "mode", "auto") == Arbitration::DenyAbsent,
              "mp absent denied");
        // Safety stop: anyone present, latches, clears actives.
        check(sub("guest", "", "stop", true) ==
                  Arbitration::SafetyOverride, "mp guest safety stop");
        check(mp.safetyLatched() && !mp.active("mode"),
              "mp latch clears actives");
        check(sub("op", "mode", "auto") ==
                  Arbitration::DenySafetyLatch, "mp latch blocks proposals");
        check(!mp.clearSafety("des"), "mp designer cannot clear safety");
        check(mp.clearSafety("safe"), "mp safety officer clears");
        check(!mp.safetyLatched(), "mp latch cleared");
        check(sub("op", "mode", "auto") == Arbitration::Allow,
              "mp proposals resume");
        check(mp.audit().size() >= 10, "mp audit trail");
        check(contains(mp.audit().back(), "op"), "mp audit attribution");
    }

    // ---- accessibility
    {
        AccessProfile p;
        p.maxChunkWords = 1000;
        check(normalizedProfile(p).maxChunkWords == 200, "a11y clamp chunk");
        p.captionCharsPerSec = 0;
        check(normalizedProfile(p).captionCharsPerSec == 5.0,
              "a11y clamp cps");
        auto chunks = chunkText(
            "Prima frase breve. Seconda frase anche breve. Terza.", 6);
        check(chunks.size() == 2, "a11y chunk packs sentences");
        auto hard = chunkText("uno due tre quattro cinque sei sette", 3);
        check(hard.size() == 3 && hard[2] == "sette", "a11y hard split");
        check(chunkText("", 10).empty(), "a11y chunk empty");
        check(chunkText("Solo una.", 10).size() == 1, "a11y chunk single");

        AccessProfile cap;
        cap.captionMaxChars = 20;
        cap.captionMinMs = 1000;
        cap.captionCharsPerSec = 10.0;
        auto cues = captionCues(
            "questo e un testo abbastanza lungo da spezzare in cue", cap);
        check(cues.size() >= 2, "a11y captions split");
        bool timingOk = true, linesOk = true;
        for (std::size_t i = 0; i < cues.size(); ++i) {
            if (cues[i].endMs - cues[i].startMs < 1000) timingOk = false;
            if (i && cues[i].startMs != cues[i - 1].endMs) timingOk = false;
            int lines = 1;
            for (char c : cues[i].text) if (c == '\n') ++lines;
            if (lines > 2) linesOk = false;
        }
        check(timingOk, "a11y caption timing sequential + min dwell");
        check(linesOk, "a11y caption max two lines");
        check(captionCues("", cap).empty(), "a11y captions empty");

        std::string simple = simplifyText(
            "Please note that you should utilize this (see manual) "
            "in order to proceed subsequently.");
        check(!contains(simple, "utilize") && contains(simple, "use"),
              "a11y simplify jargon");
        check(!contains(simple, "manual"), "a11y simplify drops parens");
        check(contains(simplifyText("Utilizzare 512 canali."),
                       "Usare 512"), "a11y simplify IT + keeps numbers");
        auto easy = readingStats("Il palco e pronto. Le luci sono calde.");
        auto hardStats = readingStats(
            "La configurazione dell'illuminazione scenografica richiede "
            "una pianificazione particolarmente accurata e coordinata.");
        check(easy.easeScore > hardStats.easeScore, "a11y ease ordering");
        check(readingStats("").words == 0, "a11y stats empty");

        check(announcementPriority("Stop, emergenza sul palco") ==
                  AnnouncePriority::Safety, "a11y priority safety");
        check(announcementPriority("Errore di connessione") ==
                  AnnouncePriority::Assertive, "a11y priority assertive");
        check(announcementPriority("Palette calda pronta") ==
                  AnnouncePriority::Polite, "a11y priority polite");
        check(announcementPriority("non fermarti mai") ==
                  AnnouncePriority::Polite, "a11y priority word boundary");

        AccessProfile full;
        full.captions = true;
        full.simplified = true;
        full.maxChunkWords = 8;
        auto adapted = adaptReply(
            "Utilizzare la palette calda. Poi effettuare il blackout "
            "finale del brano.", full);
        check(!adapted.chunks.empty() && !adapted.captions.empty(),
              "a11y adapt produces chunks+captions");
        check(adapted.announcement == adapted.chunks[0],
              "a11y announcement is first chunk");
        check(!contains(adapted.chunks[0], "Utilizzare"),
              "a11y adapt simplifies");

        auto groups = scanGroups({"a", "b", "c", "d", "e"}, 2);
        check(groups.size() == 3 && groups[2].size() == 1,
              "a11y scan groups");
        check(scanGroups({}, 3).empty(), "a11y scan empty");
        check(scanGroups({"a", "b"}, 0).size() == 2,
              "a11y scan groupSize clamped");
    }

    // ---- negotiation
    {
        std::vector<Criterion> cs = {{"energy", 2.0, true},
                                     {"cost", 1.0, false},
                                     {"ignored", 0.0, true}};
        NegOption a{"a", "Spettacolare", {{"energy", 0.9}, {"cost", 0.8}}, false, ""};
        NegOption b{"b", "Sobrio", {{"energy", 0.5}, {"cost", 0.2}}, false, ""};
        NegOption c{"c", "Vietato", {{"energy", 1.0}, {"cost", 0.0}},
                    true, "curfew"};
        NegOption d{"d", "Parziale", {{"energy", 0.6}}, false, ""};  // missing cost
        auto scored = evaluateOptions({a, b, c, d}, cs);
        auto findS = [&](const char* id) {
            for (const auto& s : scored) if (s.id == id) return s;
            return ScoredOption{};
        };
        check(findS("c").vetoed && findS("c").rank == 0,
              "neg vetoed unranked");
        // a: (2*.9 + 1*.2)/3 = .666; b: (2*.5 + .8)/3 = .6
        check(near(findS("a").total, 2.0 / 3.0, 1e-9), "neg weighted total");
        check(findS("a").rank == 1 && findS("b").rank == 2, "neg ranking");
        check(findS("d").missingCriteria.size() == 1 &&
                  findS("d").missingCriteria[0] == "cost",
              "neg missing flagged");
        auto frontier = paretoFrontier({a, b, c}, cs);
        check(frontier.size() == 2, "neg pareto keeps a and b");
        NegOption e{"e", "Dominato", {{"energy", 0.4}, {"cost", 0.9}}, false, ""};
        check(paretoFrontier({a, b, e}, cs).size() == 2,
              "neg dominated excluded");
        check(evaluateOptions({}, cs).empty(), "neg empty options");

        std::vector<Stakeholder> people = {
            {"designer", {{"energy", 3.0}, {"cost", 0.0}}},
            {"producer", {{"energy", 0.0}, {"cost", 3.0}}},
        };
        NegOption mid{"m", "Compromesso",
                      {{"energy", 0.7}, {"cost", 0.3}}, false, ""};
        auto comp = compromiseOption({a, b, mid, c}, cs, people);
        check(comp.optionId == "m", "neg maximin compromise wins");
        check(comp.perStakeholder.size() == 2, "neg per-stakeholder");
        check(compromiseOption({c}, cs, people).optionId.empty(),
              "neg all vetoed -> none");
        std::string why = explainChoice(a, b, cs, true);
        check(contains(why, "Spettacolare") && contains(why, "energy") &&
                  contains(why, "cost"), "neg explain IT both sides");
        check(contains(explainChoice(a, a, cs, false), "nearly tied"),
              "neg explain tie");
    }

    // ---- temporal
    {
        auto rel = parseTimeReference("tra 10 minuti", 1200);
        check(rel.kind == TimeRefKind::Relative &&
                  rel.secondsFromNow == 600, "time tra 10 minuti");
        check(parseTimeReference("in 2 hours", 0).secondsFromNow == 7200,
              "time in 2 hours");
        check(parseTimeReference("fra cinque minuti", 0).secondsFromNow ==
                  300, "time number word");
        check(parseTimeReference("fra mezz'ora", 0).secondsFromNow == 1800,
              "time mezz'ora");
        auto clock = parseTimeReference("alle 21:30", 20 * 60);
        check(clock.kind == TimeRefKind::Clock &&
                  clock.clockMinutes == 21 * 60 + 30 &&
                  clock.secondsFromNow == 5400, "time clock");
        auto rolled = parseTimeReference("alle 01:00", 23 * 60);
        check(rolled.secondsFromNow == 7200, "time clock rolls tomorrow");
        check(parseTimeReference("at 9pm", 12 * 60).clockMinutes == 21 * 60,
              "time 9pm");
        check(parseTimeReference("at 12am", 0).clockMinutes == 0,
              "time 12am");
        auto ev = parseTimeReference("al prossimo ritornello", 0);
        check(ev.kind == TimeRefKind::NextEvent &&
                  ev.eventName == "chorus" && ev.secondsFromNow == -1,
              "time next chorus");
        check(parseTimeReference("a fine brano", 0).eventName == "song-end",
              "time song end");
        check(parseTimeReference("subito", 0).kind ==
                  TimeRefKind::Immediate, "time subito");
        check(parseTimeReference("quando vuoi tu", 0).kind ==
                  TimeRefKind::Unknown, "time unknown");
        check(parseTimeReference("alle 25:99", 0).kind !=
                  TimeRefKind::Clock, "time invalid clock rejected");

        check(formatCountdown(45) == "45 s", "countdown seconds");
        check(formatCountdown(300) == "5 min", "countdown minutes");
        check(formatCountdown(3900) == "1 h 05 min", "countdown h+min");
        check(formatCountdown(7200) == "2 h", "countdown hours");
        check(formatCountdown(-5) == "0 s", "countdown negative clamped");

        ReminderQueue rq;
        check(rq.schedule({"r2", "curfew", 200}), "rem schedule");
        check(rq.schedule({"r1", "doors", 100}), "rem schedule 2");
        check(!rq.schedule({"r1", "dup", 50}), "rem duplicate rejected");
        check(rq.next() && rq.next()->id == "r1", "rem next earliest");
        check(rq.snooze("r1", 200), "rem snooze");
        check(rq.next()->id == "r2", "rem snooze reorders");
        auto due = rq.due(250);
        check(due.size() == 1 && due[0].id == "r2", "rem due pops");
        check(rq.size() == 1, "rem due keeps future");
        check(rq.cancel("r1") && !rq.cancel("r1"), "rem cancel");
        check(rq.due(99999).empty(), "rem empty due");
    }

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
