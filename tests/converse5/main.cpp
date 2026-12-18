// Tests for LUMEN converse5 (dialogue governance / multi-step execution).
// No model, no network, no file I/O. Run from repo root:
//   g++ -std=c++20 -O2 -Wall -Wextra -I include tests/converse5/main.cpp
//       src/converse5/*.cpp -o /tmp/converse5_tests && /tmp/converse5_tests
// (CMake integration outside this slice: add src/converse5/*.cpp to
//  lumen_core and `converse5` to the test-suite list.)
#include "lumen/converse5/converse5.hpp"

#include <cmath>
#include <cstdio>
#include <string>

using namespace lumen::converse5;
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
ActionProposal prop(RiskTier r, bool live = false, bool many = false,
                    bool irrev = false, double conf = 1.0) {
    ActionProposal p;
    p.id = "a1";
    p.description = "test";
    p.risk = r;
    p.liveShow = live;
    p.affectsMany = many;
    p.irreversible = irrev;
    p.confidence = conf;
    return p;
}
}  // namespace

int main() {
    // ---- utils
    check(foldText("Perché È così") == "perche e cosi", "fold accents");
    check(containsPhrase("va bene ok grazie", "ok"), "phrase match");
    check(!containsPhrase("okay then", "ok"), "phrase boundary");
    auto esc = unescapeField(escapeField("a\tb\nc,d\\e"));
    check(esc && *esc == "a\tb\nc,d\\e", "escape round-trip");
    check(!unescapeField("bad\\x"), "bad escape rejected");

    // ---- confirmation policy
    check(evaluateProposal(prop(RiskTier::Info)).decision ==
              ConfirmDecision::Allow,
          "info allowed");
    check(evaluateProposal(prop(RiskTier::SafetyCritical, false, false,
                                false, 1.0))
                  .decision == ConfirmDecision::Block,
          "safety-critical blocked (demo)");
    check(evaluateProposal(prop(RiskTier::Reversible)).decision ==
              ConfirmDecision::Allow,
          "reversible offline allowed");
    check(evaluateProposal(prop(RiskTier::Reversible, true)).decision ==
              ConfirmDecision::ConfirmOnce,
          "reversible live confirms once");
    check(evaluateProposal(prop(RiskTier::Consequential)).decision ==
              ConfirmDecision::ConfirmOnce,
          "consequential confirms once");
    check(evaluateProposal(prop(RiskTier::Consequential, true)).decision ==
              ConfirmDecision::ConfirmExplicit,
          "consequential live explicit");
    check(evaluateProposal(prop(RiskTier::Consequential, false, false,
                                true))
                  .decision == ConfirmDecision::ConfirmExplicit,
          "irreversible explicit");
    check(evaluateProposal(prop(RiskTier::Reversible, false, false, false,
                                0.3))
                  .decision == ConfirmDecision::ConfirmExplicit,
          "low confidence explicit");
    check(evaluateProposal(prop(RiskTier::Reversible, false, false, false,
                                0.7))
                  .decision == ConfirmDecision::ConfirmOnce,
          "uncertain escalates one level");
    check(contains(evaluateProposal(prop(RiskTier::Consequential, true))
                       .reason,
                   "live"),
          "verdict reason explains");

    // ---- confirmation parsing
    check(parseConfirmation("sì", false) == ConfirmationReply::Confirmed,
          "soft yes confirms once-level");
    check(parseConfirmation("ok", true) == ConfirmationReply::Ambiguous,
          "bare ok never satisfies explicit");
    check(parseConfirmation("sì, confermo", true) ==
              ConfirmationReply::Confirmed,
          "explicit IT confirms");
    check(parseConfirmation("yes, I confirm", true) ==
              ConfirmationReply::Confirmed,
          "explicit EN confirms");
    check(parseConfirmation("no, non confermo", true) ==
              ConfirmationReply::Denied,
          "deny wins over confirm word");
    check(parseConfirmation("annulla tutto", false) ==
              ConfirmationReply::Denied,
          "annulla denies");
    check(parseConfirmation("", false) == ConfirmationReply::None,
          "empty is none");
    check(parseConfirmation("boh vediamo", false) ==
              ConfirmationReply::Ambiguous,
          "unrelated is ambiguous");
    check(parseConfirmation("no problem, vai", false) ==
              ConfirmationReply::Denied,
          "leading no denies (conservative)");

    // ---- confirmation gate
    ConfirmationGate gate;
    check(gate.resolve("si", 0) == GateOutcome::NoPending,
          "resolve without pending");
    auto v = gate.request(prop(RiskTier::Consequential, true), 100, 60);
    check(v.requiresTypedPhrase() && gate.hasPending(),
          "gate stores explicit pending");
    check(gate.resolve("ok", 110) == GateOutcome::AmbiguousKept &&
              gate.hasPending(),
          "ambiguous keeps pending");
    check(gate.resolve("confermo", 120) == GateOutcome::Approved &&
              !gate.hasPending(),
          "explicit approves and clears");
    gate.request(prop(RiskTier::Consequential), 200, 30);
    check(gate.resolve("si", 231) == GateOutcome::Expired &&
              !gate.hasPending(),
          "pending expires");
    gate.request(prop(RiskTier::Consequential), 300, 600);
    check(gate.resolve("no", 310) == GateOutcome::Denied, "gate deny");
    gate.request(prop(RiskTier::Consequential), 400, 600);
    gate.resolve("boh", 401);
    gate.resolve("boh", 402);
    check(gate.resolve("boh", 403) == GateOutcome::Denied &&
              !gate.hasPending(),
          "ambiguity budget spent -> denied");
    auto vb = gate.request(prop(RiskTier::SafetyCritical), 500);
    check(vb.decision == ConfirmDecision::Block && !gate.hasPending(),
          "blocked proposal never pending");
    auto va = gate.request(prop(RiskTier::Info), 500);
    check(va.decision == ConfirmDecision::Allow && !gate.hasPending(),
          "allowed proposal never pending");

    // ---- consent ledger
    ConsentLedger consent;
    check(!consent.allowed(ConsentScope::Memory, 0),
          "consent default denied");
    consent.grant(ConsentScope::Memory, 100);
    check(consent.allowed(ConsentScope::Memory, 999999),
          "grant without expiry persists");
    check(!consent.allowed(ConsentScope::Teach, 100),
          "scopes independent");
    consent.grant(ConsentScope::Proactive, 100, 60);
    check(consent.allowed(ConsentScope::Proactive, 160),
          "grant valid at expiry edge");
    check(!consent.allowed(ConsentScope::Proactive, 161),
          "grant expires");
    consent.revoke(ConsentScope::Memory, 200);
    check(!consent.allowed(ConsentScope::Memory, 201),
          "revoke immediate");
    check(consent.audit().size() == 3, "audit trail recorded");
    std::string err;
    auto consent2 = ConsentLedger::deserialize(consent.serialize(), &err);
    check(consent2 && consent2->audit().size() == 3 &&
              consent2->allowed(ConsentScope::Proactive, 120) &&
              !consent2->allowed(ConsentScope::Memory, 300),
          "consent round-trip");
    std::string tampered = consent.serialize();
    tampered[tampered.find("grant")] = 'X';
    check(!ConsentLedger::deserialize(tampered, &err) &&
              err == "checksum mismatch",
          "consent tamper detected");
    check(!ConsentLedger::deserialize("hello\n", &err),
          "consent bad input rejected");
    check(consentScopeFromName("voice-input") ==
                  ConsentScope::VoiceInput &&
              !consentScopeFromName("nope"),
          "scope name mapping");

    // ---- task plan
    TaskPlan plan;
    check(plan.addStep({"patch", "Patch fixtures", {}, true, 0}),
          "add step");
    check(!plan.addStep({"patch", "dup", {}, true, 0}),
          "duplicate id rejected");
    check(!plan.addStep({"", "empty", {}, true, 0}), "empty id rejected");
    plan.addStep({"groups", "Make groups", {"patch"}, true, 1});
    plan.addStep({"cues", "Program cues, with\tcomma", {"groups"}, false, 0});
    plan.addStep({"check", "Rig check", {"patch"}, true, 0});
    check(plan.valid(), "plan valid");
    auto ready = plan.readySteps();
    check(ready.size() == 1 && ready[0] == "patch", "only root ready");
    check(!plan.start("groups"), "cannot start before deps done");
    check(plan.start("patch") && plan.complete("patch"), "run root");
    ready = plan.readySteps();
    check(ready.size() == 2, "dependents become ready");
    check(plan.start("groups") && plan.fail("groups"),
          "fail with retry budget");
    check(plan.step("groups")->state == StepState::Ready &&
              plan.step("groups")->attempts == 1,
          "retry returns to ready");
    check(plan.start("groups") && plan.fail("groups"),
          "fail again, budget spent");
    check(plan.step("groups")->state == StepState::Failed &&
              plan.step("cues")->state == StepState::Blocked,
          "failure blocks dependents");
    check(plan.hasFailure() && !plan.isComplete(), "failure flags");
    check(plan.resetFailed() == 2, "reset failed+blocked");
    check(plan.start("groups") && plan.complete("groups"),
          "re-run after reset");
    check(plan.skip("check"), "skip pending step");
    check(!plan.skip("patch"), "cannot skip done step");
    check(plan.start("cues") && plan.complete("cues"), "finish plan");
    check(plan.isComplete() && near(plan.progress(), 1.0), "plan complete");
    auto rollback = plan.rollbackOrder();
    check(rollback.size() == 2 && rollback[0] == "groups" &&
              rollback[1] == "patch",
          "rollback reverse topo, irreversible excluded");
    auto plan2 = TaskPlan::deserialize(plan.serialize(), &err);
    check(plan2 && plan2->isComplete() &&
              plan2->step("cues")->title == "Program cues, with\tcomma" &&
              plan2->step("cues")->deps.size() == 1,
          "plan round-trip with escapes");
    std::string planTamper = plan.serialize();
    planTamper[planTamper.find("Patch")] = 'X';
    check(!TaskPlan::deserialize(planTamper, &err), "plan tamper detected");

    TaskPlan bad;
    bad.addStep({"a", "A", {"b"}, true, 0});
    bad.addStep({"b", "B", {"a"}, true, 0});
    bad.addStep({"c", "C", {"ghost"}, true, 0});
    bad.addStep({"d", "D", {"d"}, true, 0});
    auto problems = bad.validate();
    check(problems.size() >= 3, "cycle+unknown+self reported");
    check(near(TaskPlan().progress(), 1.0) && !TaskPlan().isComplete(),
          "empty plan progress/complete semantics");

    // ---- claim verification
    std::vector<EvidenceItem> evidence = {
        {1, "La fixture ha 24 canali DMX e pesa 8,5 kg."},
        {2, "Il rig conta 1.024 canali totali su 2 universi."},
    };
    check(verifyClaim("La fixture ha 24 canali [1].", evidence).supported,
          "grounded number supported");
    auto invented = verifyClaim("La fixture ha 32 canali [1].", evidence);
    check(!invented.supported &&
              invented.unsupportedNumbers.size() == 1 &&
              invented.unsupportedNumbers[0] == "32",
          "invented number flagged");
    check(verifyClaim("Pesa 8.5 kg [1].", evidence).supported,
          "decimal comma/dot normalised");
    check(verifyClaim("Sono 1024 canali [2].", evidence).supported,
          "thousands separator normalised");
    check(!verifyClaim("Ha 24 canali.", evidence).supported,
          "numeric claim without citation unsupported");
    auto badCite = verifyClaim("Ha 24 canali [9].", evidence);
    check(!badCite.supported && badCite.badCitations.size() == 1,
          "bad citation flagged");
    check(!verifyClaim("Il rig e pronto per lo show.", evidence).supported,
          "uncited factual claim flagged");
    check(verifyClaim("Vuoi che prepari le cue?", evidence).supported,
          "question needs no citation");
    check(verifyClaim("Perfetto.", evidence).supported,
          "acknowledgement needs no citation");
    auto nums = extractNumbers("DMX512 su universo 2, canale 100 [3]");
    check(nums.size() == 2 && nums[0] == "2" && nums[1] == "100",
          "names and citations are not numbers");
    auto verdicts = verifyAnswer(
        "La fixture ha 24 canali [1]. Pesa 12 kg [1]. Vuoi procedere?",
        evidence);
    check(verdicts.size() == 3 && near(supportedRatio(verdicts), 2.0 / 3.0),
          "answer split + supported ratio");
    check(near(supportedRatio({}), 1.0), "empty ratio is 1");

    // ---- turn queue + priority
    check(classifyPriority("stop, ferma tutto!") == TurnPriority::Safety,
          "safety classified");
    check(classifyPriority("no intendevo i beam") ==
              TurnPriority::Correction,
          "correction classified");
    check(classifyPriority("metti le wash in blu") ==
              TurnPriority::Command,
          "command classified");
    check(classifyPriority("bella serata ieri") == TurnPriority::Chat,
          "chat classified");
    TurnQueue queue(3);
    check(queue.push({0, "", TurnPriority::Chat, 0, ""}) ==
              PushResult::RejectedEmpty,
          "empty turn rejected");
    queue.push({0, "ciao come va", TurnPriority::Chat, 100, ""});
    queue.push({0, "metti in blu", TurnPriority::Command, 101, "colour"});
    check(queue.push({0, "metti in rosso", TurnPriority::Command, 102,
                      "colour"}) == PushResult::Coalesced &&
              queue.size() == 2,
          "same intent coalesces");
    check(queue.push({0, "ciao come va", TurnPriority::Chat, 103, ""}) ==
              PushResult::DroppedDuplicate,
          "duplicate dropped");
    queue.push({0, "stop", TurnPriority::Safety, 104, ""});
    check(queue.push({0, "altro", TurnPriority::Chat, 105, ""}) ==
              PushResult::RejectedFull,
          "full queue rejects chat");
    auto first = queue.popNext(106);
    check(first && first->text == "stop", "safety pops first");
    auto second = queue.popNext(106);
    check(second && second->text == "metti in rosso",
          "coalesced text is latest");
    TurnQueue staleQ;
    staleQ.push({0, "vecchio comando", TurnPriority::Command, 0, ""});
    staleQ.push({0, "stop", TurnPriority::Safety, 0, ""});
    auto popped = staleQ.popNext(1000, 60);
    check(popped && popped->priority == TurnPriority::Safety,
          "safety never stale");
    check(!staleQ.popNext(1000, 60) && staleQ.droppedStale() == 1,
          "stale command dropped");
    TurnQueue evictQ(1);
    evictQ.push({0, "chiacchiera", TurnPriority::Chat, 0, ""});
    check(evictQ.push({0, "stop", TurnPriority::Safety, 1, ""}) ==
                  PushResult::Queued &&
              evictQ.count(TurnPriority::Safety) == 1 &&
              evictQ.size() == 1,
          "safety evicts lowest priority when full");

    // ---- barge-in
    check(bargeIn("stop", true, 100) == BargeInDecision::InterruptNow,
          "safety interrupts immediately");
    check(bargeIn("aspetta, non quello", true, 100) ==
              BargeInDecision::InterruptNow,
          "correction interrupts");
    check(bargeIn("metti in blu", true, 9000) ==
              BargeInDecision::InterruptNow,
          "command interrupts long speech");
    check(bargeIn("metti in blu", true, 500) ==
              BargeInDecision::LetFinish,
          "short speech finishes");
    check(bargeIn("bella serata", true, 5000) ==
              BargeInDecision::QueueAfter,
          "chat queues after speech");
    check(bargeIn("stop", false, 0) == BargeInDecision::QueueAfter,
          "not speaking: no barge-in");

    // ---- proactive budget
    ProactiveBudget budget(2, 600, 300, 0.6);
    Suggestion sug{"palette", 0.9};
    check(budget.consider(sug, 0, false, false) ==
              ProactiveDecision::SuppressNoConsent,
          "proactive needs consent");
    check(budget.consider(sug, 0, true, true) ==
              ProactiveDecision::SuppressLiveShow,
          "proactive suppressed live");
    check(budget.consider({"palette", 0.4}, 0, true, false) ==
              ProactiveDecision::SuppressLowScore,
          "low score suppressed");
    check(budget.consider(sug, 0, true, false) == ProactiveDecision::Show,
          "good suggestion shows");
    budget.recordShown("palette", 0);
    check(budget.consider(sug, 100, true, false) ==
              ProactiveDecision::SuppressCooldown,
          "topic cooldown");
    check(budget.consider({"movement", 0.9}, 100, true, false) ==
              ProactiveDecision::Show,
          "other topic unaffected by cooldown");
    budget.recordShown("movement", 100);
    check(budget.consider({"gobo", 0.9}, 200, true, false) ==
              ProactiveDecision::SuppressBudget,
          "window budget enforced");
    check(budget.consider({"gobo", 0.9}, 1000, true, false) ==
              ProactiveDecision::Show,
          "window slides");
    budget.recordDismissed("gobo", 1000);
    check(budget.consider({"gobo", 0.65}, 2000, true, false) ==
              ProactiveDecision::SuppressLowScore,
          "dismissal raises threshold");
    budget.recordDismissed("gobo", 2000);
    check(budget.consider({"gobo", 0.99}, 3000, true, false) ==
              ProactiveDecision::SuppressDismissed,
          "two dismissals suppress topic");
    budget.resetTopic("gobo");
    check(budget.consider({"gobo", 0.99}, 3000, true, false) ==
              ProactiveDecision::Show,
          "reset re-enables topic");

    // ---- style
    check(detectLanguage("metti le wash in blu per la cena") ==
              Lang5::It,
          "detect IT");
    check(detectLanguage("please turn the wash to blue for dinner") ==
              Lang5::En,
          "detect EN");
    check(detectLanguage("xyzzy plover") == Lang5::Unknown,
          "detect unknown");
    check(detectLanguage("the wash e la cena for the dinner") ==
              Lang5::Mixed,
          "detect mixed");
    auto informal = analyzeStyle(
        {"ciao fra, metti le wash in blu", "dai vai con la cena",
         "ok perfetto grazie"});
    check(informal.lang == Lang5::It && informal.formality < 0.5,
          "informal IT profile");
    check(contains(styleInstruction(informal, 0.2), "italiano") &&
              contains(styleInstruction(informal, 0.2), "informale"),
          "IT style instruction");
    auto formal = analyzeStyle(
        {"buongiorno, potrebbe gentilmente preparare la scena per la "
         "cerimonia di questa sera con le luci calde",
         "per favore, mi scusi, vorrei anche una proposta per la cena"});
    check(formal.formality > informal.formality &&
              formal.verbosity > informal.verbosity,
          "formal verbose profile");
    check(replyBudgetWords(formal, 1.0) > replyBudgetWords(informal, 0.0),
          "budget adapts to verbosity/complexity");
    check(replyBudgetWords(informal, 0.0) >= 15 &&
              replyBudgetWords(formal, 5.0) <= 220,
          "budget clamped");
    auto enProfile = analyzeStyle({"please make the dinner scene warmer"});
    check(enProfile.lang == Lang5::En &&
              contains(styleInstruction(enProfile, 0.5), "English"),
          "EN style instruction");
    check(analyzeStyle({}).turnsAnalyzed == 0, "empty style safe");

    // ---- evaluation
    std::vector<EvalTurn> turns;
    for (int i = 0; i < 10; ++i) {
        EvalTurn u; u.isUser = true; u.isQuestion = true; u.answered = i < 9;
        EvalTurn a; a.isUser = false; a.latencyMs = 100.0 * (i + 1);
        a.clarification = i == 0;
        turns.push_back(u);
        turns.push_back(a);
    }
    EvalTurn conf; conf.isUser = false;
    conf.confirmationRequired = true; conf.confirmationObtained = true;
    turns.push_back(conf);
    auto report = evaluateDialogue(turns);
    check(near(report.answeredRate, 0.9), "answered rate");
    check(near(report.confirmationCompliance, 1.0), "compliance full");
    check(report.latencyP50Ms > 400 && report.latencyP50Ms < 700 &&
              report.latencyP95Ms > report.latencyP50Ms,
          "latency percentiles");
    check(report.score > 80 && report.flags.empty(), "healthy score");
    std::vector<EvalTurn> badTurns;
    for (int i = 0; i < 5; ++i) {
        EvalTurn u; u.isUser = true; u.isQuestion = true;
        u.answered = false; u.repair = i < 3;
        EvalTurn a; a.isUser = false; a.clarification = true;
        a.latencyMs = 5000;
        a.confirmationRequired = true; a.confirmationObtained = false;
        badTurns.push_back(u);
        badTurns.push_back(a);
    }
    auto badReport = evaluateDialogue(badTurns);
    check(badReport.score < report.score && badReport.flags.size() >= 4,
          "bad dialogue flagged");
    auto regressions = regressionsVs(badReport, report);
    check(regressions.size() >= 4, "regressions detected");
    check(regressionsVs(report, report).empty(), "no self-regression");
    auto emptyReport = evaluateDialogue({});
    check(near(emptyReport.answeredRate, 1.0) &&
              emptyReport.latencyP50Ms == -1.0,
          "empty evaluation safe");

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
