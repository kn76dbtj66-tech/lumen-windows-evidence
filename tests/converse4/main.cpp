// Tests for LUMEN converse4 (session memory / teach / what-if / summary).
// No model, no network, no file I/O. Run from repo root:
//   g++ -std=c++20 -O2 -I include tests/converse4/main.cpp src/converse4/*.cpp
//       -o /tmp/converse4_tests && /tmp/converse4_tests
// (CMake integration outside this slice: add src/converse4/*.cpp to
//  lumen_core and `converse4` to the test-suite list.)
#include "lumen/converse4/converse4.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse4;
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
bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) < eps; }
}  // namespace

int main() {
    // ---- utils / redaction
    check(foldText("Perché È così") == "perche e cosi", "fold accents");
    check(contains(redactPii("scrivi a mario.rossi@example.com ok"), "[email]"),
          "redact email");
    check(!contains(redactPii("tel +39 333 1234567 fine"), "333"),
          "redact phone");
    check(contains(redactPii("universo 2 canale 512"), "512"),
          "short numbers kept");
    check(contains(redactPii("carta 1234 5678 9012 3456"), "[number]"),
          "redact long digit run");
    auto esc = unescapeField(escapeField("a\tb\nc,d\\e"));
    check(esc && *esc == "a\tb\nc,d\\e", "escape round-trip");
    check(!unescapeField("bad\\x"), "bad escape rejected");

    // ---- session
    Session s;
    auto id1 = s.addTurn(Role::User, "Ciao, matrimonio sabato", 100);
    TurnRecord t;
    t.role = Role::Assistant; t.text = "Perfetto\tcon tab\ne newline";
    t.timestamp = 101; t.intent = "setup"; t.confidence = 1.7;
    t.tags = {"proposal", "a,b"};
    auto id2 = s.addTurn(t);
    check(id2 == id1 + 1, "monotonic ids");
    check(s.last(Role::Assistant)->confidence == 1.0, "confidence clamped");
    check(s.byTag("a,b").size() == 1, "byTag");
    check(s.search("MATRIMONIO").size() == 1, "search folded");
    check(s.search("").empty(), "empty search");
    std::string ser = s.serialize();
    std::string err;
    auto s2 = Session::deserialize(ser, &err);
    check(s2 && s2->size() == 2, "session round-trip size");
    check(s2 && s2->turns()[1].text == "Perfetto\tcon tab\ne newline",
          "session round-trip text");
    check(s2 && s2->turns()[1].tags.size() == 2 &&
              s2->turns()[1].tags[1] == "a,b",
          "session round-trip tags with comma");
    check(s2 && s2->addTurn(Role::User, "ancora") == id2 + 1,
          "ids continue after load");
    std::string tampered = ser;
    tampered[tampered.find("Ciao")] = 'X';
    check(!Session::deserialize(tampered, &err) &&
              err == "checksum mismatch",
          "tamper detected");
    check(!Session::deserialize("hello\n", &err), "bad header rejected");
    Session big;
    big.addTurn(Role::User, std::string(9000, 'x'));
    check(big.turns()[0].text.size() == Session::kMaxTextChars,
          "text truncated");
    Session pii;
    pii.addTurn(Role::User, "chiamami 3331234567 o a@b.co");
    check(!contains(pii.exportRedacted(), "3331234567") &&
              contains(pii.exportRedacted(), "user:"),
          "redacted export");

    // ---- entity memory / coreference
    EntityMemory mem;
    check(mem.registerEntity({"wash", "Wash", EntityKind::FixtureGroup,
                              {"teste mobili", "moving heads"}}),
          "register wash");
    check(mem.registerEntity({"beam", "Beam", EntityKind::FixtureGroup, {}}),
          "register beam");
    check(mem.registerEntity({"blu", "blu", EntityKind::Colour, {"blue"}}),
          "register colour");
    check(!mem.registerEntity({"", "x", EntityKind::Other, {}}),
          "empty id refused");
    auto matched = mem.observe("metti le teste mobili in blu", 1);
    check(matched.size() == 2, "alias + colour observed");
    mem.observe("le Wash più calde", 2);
    mem.observe("ancora Wash", 3);
    check(mem.salience("wash", 3) > mem.salience("beam", 3),
          "salience by mentions");
    check(mem.salience("wash", 100) < mem.salience("wash", 3),
          "salience decays with age");
    auto r1 = mem.resolve("metti quelli più lenti", 4, EntityKind::FixtureGroup);
    check(r1.status == ResolutionStatus::Resolved && r1.entityId == "wash" &&
              r1.referenceDetected,
          "IT pronoun resolves to salient group");
    auto r2 = mem.resolve("make them warmer", 4, EntityKind::FixtureGroup);
    check(r2.status == ResolutionStatus::Resolved && r2.entityId == "wash",
          "EN pronoun resolves");
    auto r3 = mem.resolve("accendi i Beam", 4);
    check(r3.status == ResolutionStatus::Resolved && r3.entityId == "beam",
          "explicit naming wins");
    auto r4 = mem.resolve("che ore sono", 4);
    check(r4.status == ResolutionStatus::None && !r4.referenceDetected,
          "no reference -> none");
    EntityMemory amb;
    amb.registerEntity({"a", "Alpha", EntityKind::FixtureGroup, {}});
    amb.registerEntity({"b", "Beta", EntityKind::FixtureGroup, {}});
    amb.observe("Alpha e Beta insieme", 1);
    auto r5 = amb.resolve("quelli in rosso", 2, EntityKind::FixtureGroup);
    check(r5.status == ResolutionStatus::Ambiguous &&
              r5.candidates.size() == 2,
          "equal salience -> ambiguous, no guessing");
    EntityMemory empty;
    auto r6 = empty.resolve("quelli", 1);
    check(r6.status == ResolutionStatus::None && r6.referenceDetected,
          "reference without memory -> none");
    check(mem.prune(1000, 10) == 2, "prune stale mentioned, keep vocabulary");
    check(mem.size() == 1, "never-mentioned entity kept after prune");

    // ---- teach preferences
    PreferenceLearner pref;
    check(pref.record({"palette", "warm", FeedbackKind::Accept, "", 1, 1000}),
          "record accept");
    pref.record({"palette", "warm", FeedbackKind::Accept, "", 1, 1000});
    pref.record({"palette", "cold", FeedbackKind::Reject, "", 1, 1000});
    pref.record({"palette", "amber", FeedbackKind::Edit, "cold", 1, 1000});
    check(near(pref.score("palette", "warm"), 2.0), "accept score");
    check(pref.score("palette", "cold") < -1.0, "reject+edit-away score");
    auto best = pref.bestValue("palette");
    check(best && best->first == "warm" && best->second > 0 &&
              best->second <= 0.97,
          "best value + confidence");
    check(contains(pref.explain("palette"), "warm"), "explain lists values");
    check(!pref.record({"strobe_rate", "fast", FeedbackKind::Accept, "", 5, 0}),
          "safety attribute refused");
    check(isSafetyAttribute("master_intensity") &&
              isSafetyAttribute("laser_power") &&
              !isSafetyAttribute("palette"),
          "safety attribute set");
    check(pref.score("strobe_rate", "fast") == 0.0, "safety score always 0");
    double decayed = pref.score("palette", "warm",
                                1000 + (std::int64_t)PreferenceLearner::kHalfLifeSec);
    check(near(decayed, 1.0, 0.01), "half-life decay");
    check(!pref.bestValue("unknown_attr"), "no evidence -> no best");
    PreferenceLearner neg;
    neg.record({"speed", "fast", FeedbackKind::Reject, "", 1, 0});
    check(!neg.bestValue("speed"), "only rejections -> no best");
    std::string pser = pref.serialize();
    auto pref2 = PreferenceLearner::deserialize(pser, &err);
    check(pref2 && pref2->eventCount() == pref.eventCount() &&
              near(pref2->score("palette", "warm"), 2.0),
          "prefs round-trip");
    std::string ptamper = pser;
    ptamper[ptamper.find("warm")] = 'X';
    check(!PreferenceLearner::deserialize(ptamper, &err),
          "prefs tamper detected");
    pref.reset("palette");
    check(pref.eventCount() == 0, "reset attribute");

    // ---- what-if branching
    BranchManager bm({{"palette", "warm"}, {"speed", "slow"}});
    check(bm.exists("main") && bm.branches().size() == 1, "main branch");
    check(bm.createBranch("party"), "create branch");
    check(!bm.createBranch("party"), "duplicate branch refused");
    check(!bm.createBranch("x", "nope"), "branch from unknown refused");
    bm.set("party", "palette", "neon");
    bm.set("party", "strobe", "off");
    check(bm.get("main", "palette") == std::optional<std::string>("warm"),
          "branch isolation");
    check(bm.canUndo("party") && bm.undo("party") &&
              !bm.get("party", "strobe"),
          "undo");
    check(bm.redo("party") && bm.get("party", "strobe").has_value(), "redo");
    bm.set("party", "palette", "neon");  // no-op
    auto d = diffStates(*bm.state("main"), *bm.state("party"));
    check(d.changes.size() == 2 && contains(d.render(), "palette: warm -> neon"),
          "diff + render");
    auto m1 = bm.merge("party", "main");
    check(m1.ok && bm.get("main", "palette") ==
                       std::optional<std::string>("neon"),
          "clean merge applies");
    check(bm.undo("main") && bm.get("main", "palette") ==
                                 std::optional<std::string>("warm"),
          "merge is undoable");
    // conflict: both sides change same key differently from ancestor
    BranchManager bm2({{"palette", "warm"}});
    bm2.createBranch("alt");
    bm2.set("alt", "palette", "cold");
    bm2.set("main", "palette", "amber");
    auto m2 = bm2.merge("alt", "main");
    check(!m2.ok && m2.conflicts.size() == 1 &&
              bm2.get("main", "palette") ==
                  std::optional<std::string>("amber"),
          "conflict reported, nothing applied");
    // convergent change is not a conflict
    BranchManager bm3({{"palette", "warm"}});
    bm3.createBranch("alt");
    bm3.set("alt", "palette", "cold");
    bm3.set("main", "palette", "cold");
    check(bm3.merge("alt", "main").ok, "convergent merge ok");
    check(!bm3.deleteBranch("main") && bm3.deleteBranch("alt"),
          "delete rules");
    check(!bm3.set("ghost", "k", "v") && !bm3.set("main", "", "v"),
          "set validation");
    check(diffStates({}, {}).empty(), "empty diff");

    // ---- summary
    std::vector<TurnRecord> turns;
    auto add = [&](Role r, const char* txt) {
        TurnRecord tr; tr.role = r; tr.text = txt; turns.push_back(tr);
    };
    add(Role::User, "Matrimonio sabato, palette calda per la cena");
    add(Role::Assistant, "Assumo palette calda come default per la cena");
    add(Role::User, "Deciso: palette calda confermata, palette per la cena");
    add(Role::User, "Quanti wash servono per la sala?");
    add(Role::Assistant, "Non lo so, nessuna evidenza nel manuale");
    add(Role::User, "Ricordati di verificare che il curfew sia alle 24");
    add(Role::User, "E il parcheggio per gli ospiti?");
    auto sum = summarize(turns);
    check(sum.userTurns == 5 && sum.assistantTurns == 2, "summary counts");
    check(sum.decisions.size() == 1, "decision extracted");
    check(sum.assumptions.size() == 1, "assumption extracted");
    check(sum.actionItems.size() == 1, "action item extracted");
    check(sum.openQuestions.size() == 2,
          "abstained + unanswered questions open");
    check(!sum.topics.empty() && sum.topics[0] == "palette",
          "topic ranking");
    check(contains(renderSummary(sum, "it"), "Decisioni") &&
              contains(renderSummary(sum, "en"), "Decisions"),
          "summary render IT/EN");

    // ---- health + repair
    std::vector<TurnRecord> loop;
    for (int i = 0; i < 3; ++i) {
        TurnRecord u; u.role = Role::User; u.text = "accendi le wash";
        TurnRecord a; a.role = Role::Assistant; a.text = "ok";
        loop.push_back(u); loop.push_back(a);
    }
    auto h1 = analyzeHealth(loop);
    check(h1.loopDetected && h1.repeatedTurns == 2 && h1.escalateSuggested,
          "loop detection");
    std::vector<TurnRecord> frust;
    auto fu = [&](const char* txt) {
        TurnRecord u; u.role = Role::User; u.text = txt; frust.push_back(u);
    };
    fu("non funziona ancora, hai capito male");
    fu("di nuovo sbagliato, inutile");
    fu("perché è tutto nero?");
    auto h2 = analyzeHealth(frust);
    check(h2.frustrationScore >= 0.6 && h2.escalateSuggested,
          "frustration escalation");
    check(h2.unansweredQuestions.size() == 1, "unanswered question tracked");
    auto h3 = analyzeHealth(turns);
    check(h3.topicDrift >= 0.0 && h3.topicDrift <= 1.0, "drift in range");
    check(analyzeHealth({}).frustrationScore == 0.0, "empty health safe");

    auto rep1 = detectRepair("no, intendevo i beam, non le wash");
    check(rep1.isCorrection && contains(rep1.correctedText, "beam") &&
              contains(rep1.suggestedReply, "Scusa"),
          "IT repair");
    auto rep2 = detectRepair("No, I meant the dinner phase");
    check(rep2.isCorrection && contains(rep2.suggestedReply, "Sorry"),
          "EN repair");
    check(!detectRepair("metti i beam in blu").isCorrection,
          "normal turn is not a repair");

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
