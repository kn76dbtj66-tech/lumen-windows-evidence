// Tests for LUMEN Teach AI (src/teach/): style profiles, preference
// learning, versioned lifecycle, A/B harness, dataset ingestion,
// annotation model, explainability log, and Python-artifact parity.
// Run from repo root:
//   g++ -std=c++20 -O2 -I include tests/teach/main.cpp src/teach/*.cpp
//       src/core/json.cpp -o /tmp/teach_tests && /tmp/teach_tests
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"
#include "lumen/teach/dataset.hpp"
#include "lumen/teach/registry.hpp"
#include "lumen/teach/teach.hpp"

using namespace lumen::teach;
namespace {
int failures = 0, checks = 0;
void check(bool ok, const char* what) {
    ++checks;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}
bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) <= eps; }

SceneFeatures scene(std::initializer_list<double> v) {
    SceneFeatures s;
    std::size_t i = 0;
    for (double x : v) s.v[i++] = x;
    return s;
}
ShowContext ctx(double energy = 0.8, const char* section = "chorus") {
    ShowContext c;
    c.v = {energy, 0.6, 0.7, 1.0, 0.0, 0.6};
    c.section = section;
    c.genre = "synthetic";
    return c;
}
// Synthetic feedback from a virtual operator whose taste differs from the
// festival prior (loves symmetry/haze, strobe only at high energy).
std::vector<PreferenceExample> syntheticFeedback(int sessions, int perSession,
                                                 std::uint64_t seed = 7) {
    AdapterWeights truth;
    truth.bias = -0.2;
    truth.scene = {-0.7, 1.5, 1.1, 1.2, 0.9, 1.3, 0.4, 0.2, 1.1, 1.0, 0.9, 1.1};
    truth.context = {0.4, 0.2, 0.1, 0.5, -0.6, 0.2};
    truth.energyInteraction = {0, 0.5, 0.8, 0.4, 0.6, 0.9, 0.2, 1.2, 0.3, 0, 0.3, 0};
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> uni(0, 1);
    const char* sections[] = {"intro", "verse", "build", "chorus",
                              "drop",  "breakdown", "bridge", "outro"};
    std::vector<PreferenceExample> out;
    for (int s = 0; s < sessions; ++s) {
        for (int i = 0; i < perSession; ++i) {
            PreferenceExample ex;
            ex.id = "syn-" + std::to_string(s) + "-" + std::to_string(i);
            ex.profileId = "festival-pulse";
            ex.operatorPseudonym = "virtual-op";
            ex.sessionId = "session-" + std::to_string(s);
            ex.provenanceId = "synthetic-teach-v1";
            ex.timestamp = s * 1000 + i;
            double energy = uni(rng);
            ex.context = ctx(energy, sections[rng() % 8]);
            ex.context.v[1] = uni(rng);
            ex.context.v[2] = uni(rng);
            ex.context.v[5] = uni(rng);
            for (double& x : ex.sceneA.v) x = uni(rng);
            SceneFeatures b;
            for (double& x : b.v) x = uni(rng);
            double kind = uni(rng);
            if (kind < 0.6) {
                ex.source = FeedbackSource::PairwiseChoice;
                ex.sceneB = b;
                double p = sigmoid((truth.score(ex.sceneA, ex.context) -
                                    truth.score(b, ex.context)) / 0.45);
                ex.chosen = uni(rng) < p ? 0 : 1;
            } else if (kind < 0.85) {
                double p = sigmoid((truth.score(ex.sceneA, ex.context) - 0.35) / 0.5);
                bool approved = uni(rng) < p;
                ex.source = approved ? FeedbackSource::ApprovedScene
                                     : FeedbackSource::RejectedScene;
                ex.labelA = approved ? 1 : 0;
            } else {
                ex.source = FeedbackSource::Rating;
                ex.rating = sigmoid(truth.score(ex.sceneA, ex.context));
            }
            out.push_back(ex);
        }
    }
    return out;
}
}  // namespace

int main(int argc, char** argv) {
    const std::string artifactPath =
        argc > 1 ? argv[1] : "ai/teach/models/preference_adapter_v1.json";
    const std::string fixturesPath =
        argc > 2 ? argv[2] : "ai/teach/models/fixtures.json";

    // ---------------------------------------------------------- profiles
    ProfileStore store;
    store.loadBuiltins();
    check(store.size() == 5, "5 builtin style presets");
    const StyleProfile* festival = store.get("festival-pulse");
    check(festival && festival->constraints.maxStrobe == 0.8, "festival preset cap");
    check(store.search("THEATRE").size() == 1, "profile search case-insensitive");
    check(store.byTag("edm").size() == 1, "profile search by tag");
    std::string err;
    check(!store.add(*festival, &err), "duplicate profile id rejected");
    auto cloned = store.clone("festival-pulse", "my-festival", "My Festival", 100);
    check(cloned && cloned->parentId == "festival-pulse" && cloned->version == 1,
          "clone records parent, resets version");
    check(store.add(*cloned), "cloned profile added");
    StyleProfile edited = *cloned;
    edited.weights[sceneFeatureIndex("symmetry")] = 1.4;
    check(store.update(edited, 200), "profile update");
    check(store.get("my-festival")->version == 2 &&
              store.get("my-festival")->updatedAt == 200,
          "update bumps version + timestamp");
    auto merged = ProfileStore::merge(*store.get("warm-theatre"), *festival, 0.5,
                                      "blend", "Blend", 300);
    check(merged && merged->constraints.maxStrobe == 0.15,
          "merge keeps stricter strobe cap");
    auto diff = ProfileStore::diff(*festival, *store.get("my-festival"));
    check(diff.weightDistance > 0 && !diff.changedWeights.empty(),
          "profile diff reports changed weights");
    std::string storeJson = store.toJson();
    ProfileStore restored;
    check(restored.fromJson(storeJson, &err) && restored.size() == store.size(),
          "profile store JSON round-trip");
    check(!restored.fromJson("{broken", &err), "profile store rejects bad JSON");
    SceneFeatures stroby = scene({0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.95, 0.5, 0.5, 0.5, 0.5});
    check(!festival->violations(stroby).empty(), "strobe cap violation detected");
    check(SceneFeatures::fromJson(stroby.toJson()).has_value(), "scene JSON round-trip");
    check(!SceneFeatures::fromJson("{\"warmth\":2}").has_value(),
          "invalid scene JSON rejected");
    check(ShowContext::fromJson(ctx().toJson()).has_value(), "context JSON round-trip");

    // ---------------------------------------------------------- feedback
    FeedbackCollector collector;
    SceneFeatures a = scene({0.2, 0.9, 0.9, 0.8, 0.8, 0.9, 0.7, 0.3, 0.9, 0.6, 0.8, 0.7});
    SceneFeatures b = scene({0.8, 0.3, 0.4, 0.3, 0.2, 0.2, 0.5, 0.0, 0.3, 0.3, 0.3, 0.8});
    check(collector.addApproved("e1", "festival-pulse", ctx(), a, "s1", "prov", 1),
          "approved scene recorded");
    check(collector.addRejected("e2", "festival-pulse", ctx(), b, "s1", "prov", 2),
          "rejected scene recorded");
    check(collector.addPairwise("e3", "festival-pulse", ctx(), a, b, 0, "s2", "prov", 3),
          "pairwise choice recorded");
    check(collector.addRating("e4", "festival-pulse", ctx(), a, 0.9, "s2", "prov", 4),
          "rating recorded");
    check(collector.addEditDelta("e5", "festival-pulse", ctx(), b, a, "s3", "prov", 5),
          "edit delta recorded (edited version preferred)");
    check(collector.examples().back().chosen == 1, "edit delta prefers after-state");
    check(!collector.addEditDelta("e6", "festival-pulse", ctx(), a, a, "s3", "prov", 6, &err),
          "empty edit delta rejected");
    check(!collector.addApproved("e1", "festival-pulse", ctx(), a, "s1", "prov", 7),
          "duplicate example id rejected");
    auto stats = collector.stats();
    check(stats.total == 5 && stats.pairwise == 2 && stats.sessions == 3,
          "feedback stats");
    std::string hash1 = collector.snapshotHash();
    check(collector.undoLast() && collector.examples().size() == 4, "undo last feedback");
    check(collector.snapshotHash() != hash1, "snapshot hash tracks content");
    std::string lines = collector.toJsonLines();
    FeedbackCollector collector2;
    check(collector2.fromJsonLines(lines, &err) &&
              collector2.snapshotHash() == collector.snapshotHash(),
          "feedback JSONL round-trip preserves hash");
    check(collector2.eraseSession("s1") == 2, "erase session (privacy)");
    PreferenceExample bad;
    bad.id = "x";
    check(!collector.add(bad, &err), "label-less example rejected");

    // ------------------------------------------------- adapter + explain
    AdapterWeights prior = AdapterWeights::fromProfile(*festival);
    check(prior.score(a, ctx()) > prior.score(b, ctx()),
          "prior ranks festival look above theatre look at chorus");
    check(prior.preferenceProbability(a, b, ctx()) > 0.5, "preference probability");
    Explanation explanation = explainScore(prior, a, ctx(), festival);
    double contribSum = 0;
    for (auto& c : explanation.contributions) contribSum += c.value;
    check(near(contribSum, explanation.score - prior.bias, 1e-9),
          "explanation contributions sum to score-bias (exact attribution)");
    check(explanation.summary.find("P(approve)") != std::string::npos,
          "explanation summary human-readable");
    Explanation choice = explainChoice(prior, a, stroby, ctx(), festival);
    check(!choice.constraintWarnings.empty(),
          "choice explanation flags strobe-cap violation");
    auto ranked = rankCandidates(prior, {stroby, b}, ctx(), *festival);
    check(ranked.size() == 2 && ranked[0].index == 1 && !ranked[1].eligible,
          "constraint-aware ranking demotes over-cap look");

    // ---------------------------------------------------------- training
    auto examples = syntheticFeedback(40, 40);
    auto t0 = std::chrono::steady_clock::now();
    TrainResult trained = trainAdapter(examples, *festival);
    auto trainMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::steady_clock::now() - t0).count();
    std::printf("train_ms=%lld heldout_acc=%.3f prior_acc=%.3f auc=%.3f ece=%.3f\n",
                static_cast<long long>(trainMs),
                trained.validationMetrics.pairwiseAccuracy,
                trained.priorValidationMetrics.pairwiseAccuracy,
                trained.validationMetrics.auc, trained.validationMetrics.ece);
    check(trained.ok, "adapter training succeeds on synthetic feedback");
    check(trained.trainSessions + trained.validationSessions == 40,
          "group split covers all sessions");
    check(trained.validationMetrics.pairwiseAccuracy > 0.65,
          "held-out pairwise accuracy > 0.65");
    check(trained.validationMetrics.pairwiseAccuracy >=
              trained.priorValidationMetrics.pairwiseAccuracy - 0.02,
          "adapter matches/beats profile prior held-out");
    check(trained.validationMetrics.auc > 0.7, "held-out AUC > 0.7");
    check(trained.weights.temperature > 0 && trained.weights.temperature <= 4.0,
          "temperature calibrated in range");
    TrainResult again = trainAdapter(examples, *festival);
    check(again.weights.checksum() == trained.weights.checksum(),
          "training deterministic (same seed, same weights)");
    TrainResult tooFew = trainAdapter({examples[0]}, *festival);
    check(!tooFew.ok && !tooFew.error.empty(), "too-few examples refused");
    auto oneSession = syntheticFeedback(1, 60);
    TrainResult leaky = trainAdapter(oneSession, *festival);
    check(leaky.ok && !leaky.warnings.empty(),
          "single-session training warns about leakage");

    // ----------------------------------------------------------- metrics
    auto [lo, hi] = wilsonInterval(80, 100);
    check(lo < 0.8 && hi > 0.8 && lo > 0.6, "Wilson interval sane");
    CandidateSet set;
    set.context = ctx();
    set.candidates = {b, a, stroby};
    set.relevance = {0, 3, 1};
    RankingMetrics ranking = evaluateRanking(prior, {set});
    check(ranking.sets == 1 && ranking.ndcgAt3 > 0 && ranking.mrr > 0,
          "ranking metrics computed");
    EvalMetrics perfect = evaluate(trained.weights, examples, 0.8);
    check(perfect.n == examples.size() && perfect.accuracyBySection.size() >= 4,
          "per-section accuracy slices present");

    // ------------------------------------------------- registry lifecycle
    ExplainLog log;
    ModelRegistry registry(&log);
    auto v1 = registry.createDraft("festival-pulse", prior, "op-a", 1000, "first");
    check(v1 && v1->id == "festival-pulse/v1" && v1->state == VersionState::Draft,
          "draft v1 created");
    check(!registry.activate(v1->id, "op-a", 1001, &err),
          "cannot activate a draft");
    check(registry.markTraining(v1->id, 1002), "draft -> training");
    EvalMetrics weak;
    weak.n = 10; weak.nPairwise = 10; weak.pairwiseAccuracy = 0.4;
    check(registry.completeTraining(v1->id, trained.weights, weak,
                                    trained.priorValidationMetrics,
                                    trained.datasetHash, "cfg", 1003),
          "training -> evaluated with metrics");
    check(!registry.updateDraftWeights(v1->id, prior, 1004, &err),
          "evaluated weights immutable");
    GateResult gate = registry.checkGate(v1->id);
    check(!gate.passed && gate.failures.size() >= 2, "gate fails weak metrics");
    check(!registry.approve(v1->id, "lead", 1005, {}, "", &err),
          "approval blocked by gate without override reason");
    check(registry.approve(v1->id, "lead", 1006, {}, "pilot show, supervised"),
          "approval override with written reason");
    check(registry.get(v1->id)->approvalOverride, "override flagged on version");
    check(registry.activate(v1->id, "lead", 1007), "approved -> active");

    auto v2 = registry.createDraft("festival-pulse", prior, "op-a", 2000, "second");
    check(v2 && v2->version == 2, "draft v2 numbered");
    registry.markTraining(v2->id, 2001);
    EvalMetrics strong = trained.validationMetrics;
    strong.safetyViolationRate = 0.0;  // gate-clean copy for lifecycle test
    registry.completeTraining(v2->id, trained.weights, strong,
                              trained.priorValidationMetrics,
                              trained.datasetHash, "cfg", 2002);
    check(registry.checkGate(v2->id).passed, "gate passes strong metrics");
    check(registry.approve(v2->id, "lead", 2003), "approve v2");
    check(registry.activate(v2->id, "lead", 2004), "activate v2");
    check(registry.get(v1->id)->state == VersionState::Approved,
          "superseded v1 kept approved for rollback");
    check(registry.active("festival-pulse")->id == v2->id, "v2 is active");
    auto rolled = registry.rollback("festival-pulse", "lead", 2005);
    check(rolled && *rolled == v1->id &&
              registry.active("festival-pulse")->id == v1->id,
          "rollback re-activates previous version");
    check(registry.activationHistory("festival-pulse").size() == 3,
          "activation history recorded");
    check(!registry.reject(v1->id, "lead", 2006, "no", &err),
          "active version cannot be rejected");
    check(registry.retire(v2->id, "lead", 2007), "retire approved version");
    check(!registry.rollback("festival-pulse", "lead", 2008, v2->id, &err),
          "cannot roll back to retired version");
    check(registry.verifyChecksums(&err), "registry checksums verify");
    std::string registryJson = registry.toJson();
    ModelRegistry registry2;
    check(registry2.fromJson(registryJson, &err) &&
              registry2.active("festival-pulse")->id == v1->id,
          "registry JSON round-trip keeps active version");
    std::string tampered = registryJson;
    auto pos = tampered.find("\"bias\":");
    if (pos != std::string::npos) tampered[pos + 7] = '9';
    ModelRegistry registry3;
    check(pos == std::string::npos || !registry3.fromJson(tampered, &err),
          "tampered weights rejected on import (checksum)");

    // ------------------------------------------------------ explain log
    check(log.verifyChain(&err), "explain log hash chain verifies");
    check(log.query("approve", "").size() == 2, "explain log query by action");
    check(log.query("", v1->id).size() >= 3, "explain log query by subject");
    std::string logLines = log.toJsonLines();
    ExplainLog log2;
    check(log2.fromJsonLines(logLines, &err) && log2.entries().size() == log.entries().size(),
          "explain log JSONL round-trip");
    std::string badLog = logLines;
    auto rp = badLog.find("pilot show");
    if (rp != std::string::npos) badLog[rp] = 'X';
    ExplainLog log3;
    check(rp == std::string::npos || !log3.fromJsonLines(badLog, &err),
          "tampered explain log rejected");

    // --------------------------------------------------------------- A/B
    ABExperiment experiment("exp-1", "festival-pulse", v1->id, v2->id, 0.5, 30);
    check(experiment.assign("session-x") == experiment.assign("session-x"),
          "A/B assignment sticky per session");
    ABExperiment allB("exp-2", "festival-pulse", v1->id, v2->id, 1.0, 5);
    check(allB.assign("anything") == "B", "traffic split extremes honoured");
    for (int i = 0; i < 40; ++i) {
        ABTrial trial;
        trial.sessionId = "ab-" + std::to_string(i);
        trial.chosenArm = i < 32 ? 1 : 0;  // B wins 80%
        trial.latencyMs = 120;
        trial.timestamp = 3000 + i;
        experiment.recordTrial(trial);
    }
    ABResults results = experiment.results();
    std::printf("ab win_rate_b=%.2f ci=[%.2f,%.2f] p=%.4f rec=%s\n",
                results.winRateB, results.winRateBLo, results.winRateBHi,
                results.pValue, results.recommendation.c_str());
    check(results.choices == 40 && near(results.winRateB, 0.8),
          "A/B win rate computed");
    check(results.recommendation == "promote_b", "A/B recommends promoting B");
    check(results.pValue < 0.01, "A/B sign-test p-value significant");
    ABExperiment small("exp-3", "festival-pulse", v1->id, v2->id, 0.5, 30);
    ABTrial t; t.sessionId = "s"; t.chosenArm = 1;
    small.recordTrial(t);
    check(small.results().recommendation == "insufficient_data",
          "A/B refuses decision on tiny sample");
    ABTrial unsafe; unsafe.sessionId = "s2"; unsafe.chosenArm = 1;
    unsafe.safetyViolation = true;
    small.recordTrial(unsafe);
    check(small.results().recommendation == "stop_safety",
          "A/B stops on safety violation");
    auto replay = ABExperiment::offlineReplay(prior, trained.weights, examples);
    check(replay.pairs > 500 && replay.accuracyB >= replay.accuracyA - 0.02,
          "offline A/B replay on held-out pairs");

    // ------------------------------------------------------------ dataset
    auto item = [](const char* id, const char* license) {
        DatasetItem d;
        d.id = id; d.uri = std::string("data/") + id + ".jsonl";
        d.checksum = fnv1aHex(id);
        d.source = SourceType::InternalSynthetic;
        d.license = license;
        d.consentRecorded = true;
        d.creator = "lumen-synthetic";
        d.createdDate = "2026-12-16";
        d.transformations = {"synthetic.py generate()"};
        d.groupId = "group-" + std::string(id);
        d.modality = "feedback";
        d.strobeContent = true; d.strobeLabeled = true;
        return d;
    };
    DatasetStore dataset;
    DatasetItem good = item("synth-1", "internal-synthetic");
    DatasetItem unknownLic = item("mystery", "SomeCustomLicense-1.0");
    DatasetItem nd = item("nd-item", "CC-BY-ND-4.0");
    DatasetItem noConsent = item("op-data", "proprietary-consented");
    noConsent.source = SourceType::ConsentedOperator;
    noConsent.operatorData = true;
    noConsent.consentRecorded = false;
    DatasetItem pii = item("pii-item", "CC0-1.0");
    pii.containsPii = true;
    DatasetItem unlabeled = item("strobe-item", "CC0-1.0");
    unlabeled.strobeLabeled = false;
    DatasetItem nc = item("nc-item", "CC-BY-NC-4.0");
    auto report = dataset.ingest({good, unknownLic, nd, noConsent, pii, unlabeled, nc});
    check(report.accepted == 2 && report.quarantined == 5,
          "ingestion accepts lawful, quarantines the rest");
    check(report.quarantineReasons.count("mystery") &&
              report.quarantineReasons.count("op-data"),
          "quarantine reasons recorded per item");
    check(!DatasetStore::validate(nc, true).accepted,
          "non-commercial license blocked for commercial model");
    check(DatasetStore::validate(nc, false).accepted,
          "non-commercial license allowed non-commercially");
    auto dupReport = dataset.ingest({good});
    check(dupReport.quarantined == 1, "duplicate ingestion quarantined");
    check(DatasetStore::splitForGroup("group-synth-1") ==
              DatasetStore::splitForGroup("group-synth-1"),
          "group split deterministic");
    std::string snapBefore = dataset.snapshotHash();
    dataset.registerModelUsage("festival-pulse/v1");
    auto affected = dataset.revoke("synth-1", "generator bug found");
    check(affected.size() == 1 && affected[0] == "festival-pulse/v1",
          "revocation flags models trained on the item");
    check(dataset.snapshotHash() != snapBefore, "snapshot hash changes on revoke");
    check(dataset.datasetCardJson().find("snapshot_hash") != std::string::npos,
          "dataset card JSON produced");
    DatasetStore dataset2;
    check(dataset2.fromJson(dataset.toJson(), &err) &&
              dataset2.snapshotHash() == dataset.snapshotHash(),
          "dataset store JSON round-trip");
    check(lookupLicense("CC-BY-4.0").attributionRequired &&
              !lookupLicense("nope").known,
          "license lookup table");

    // --------------------------------------------------------- annotation
    AnnotationQueue queue;
    auto task = [&](const char* id, int priority) {
        AnnotationTask t;
        t.id = id; t.type = AnnotationTaskType::PairwiseChoice;
        t.profileId = "festival-pulse";
        t.context = ctx(); t.sceneA = a; t.sceneB = b;
        t.priority = priority; t.provenanceId = "synthetic-teach-v1";
        return t;
    };
    check(queue.addTask(task("t-low", 1), &err), "annotation task added");
    check(queue.addTask(task("t-high", 10), &err), "second task added");
    check(!queue.addTask(task("t-high", 1), &err), "duplicate task rejected");
    auto assigned = queue.assignNext("ann-1");
    check(assigned && assigned->id == "t-high", "highest priority assigned first");
    Annotation ann1; ann1.annotator = "ann-1"; ann1.choice = 0;
    ann1.secondsSpent = 4; ann1.gold = true; ann1.goldChoice = 0;
    check(queue.submit("t-high", ann1, &err), "annotation submitted");
    check(queue.get("t-high")->state == AnnotationState::Done &&
              queue.get("t-high")->consensusChoice == 0,
          "single annotation resolves consensus");
    Annotation ann2; ann2.annotator = "ann-2"; ann2.choice = 1;
    queue.submit("t-low", ann1, &err);
    queue.submit("t-low", ann2, &err);
    check(queue.get("t-low")->state == AnnotationState::Disputed,
          "split vote marks task disputed");
    Annotation lead; lead.annotator = "lead"; lead.choice = 0;
    check(queue.resolveDispute("t-low", lead, &err) &&
              queue.get("t-low")->consensusChoice == 0,
          "lead resolves dispute");
    auto agreement = queue.agreement("ann-1", "lead");
    check(agreement.shared == 1 && near(agreement.percentAgreement, 1.0),
          "inter-rater agreement computed");
    auto annStats = queue.annotatorStats("ann-1");
    check(annStats.submitted == 2 && near(annStats.goldAccuracy, 1.0),
          "annotator gold accuracy tracked");
    auto exported = queue.exportExamples();
    check(exported.size() == 2 && exported[0].source == FeedbackSource::Annotation,
          "consensus tasks export as preference examples");
    check(queue.progress().fractionDone == 1.0, "annotation progress complete");
    check(queue.undoLastAnnotation("lead"), "undo annotation");
    check(queue.get("t-low")->state != AnnotationState::Done ||
              queue.get("t-low")->annotations.size() == 2,
          "undo removes deciding annotation");
    check(AnnotationQueue::shortcutMap().count("1") == 1,
          "annotation keyboard shortcut map exposed");
    AnnotationTask ratingTask;
    ratingTask.id = "t-rate"; ratingTask.type = AnnotationTaskType::Rating;
    ratingTask.profileId = "festival-pulse"; ratingTask.context = ctx();
    ratingTask.sceneA = a; ratingTask.provenanceId = "synthetic-teach-v1";
    queue.addTask(ratingTask);
    Annotation rating; rating.annotator = "ann-1"; rating.rating = 0.8;
    check(queue.submit("t-rate", rating, &err), "rating annotation submitted");
    bool ratingExported = false;
    for (auto& ex : queue.exportExamples())
        if (ex.rating > 0.7) ratingExported = true;
    check(ratingExported, "rating task exports averaged rating example");

    // ------------------------------------------- Python artifact parity
    std::ifstream artifactIn(artifactPath), fixturesIn(fixturesPath);
    std::stringstream artifactSs, fixturesSs;
    artifactSs << artifactIn.rdbuf();
    fixturesSs << fixturesIn.rdbuf();
    check(!artifactSs.str().empty(), "python adapter artifact readable");
    auto artifactWeights = AdapterWeights::fromJson(artifactSs.str(), &err);
    check(artifactWeights.has_value(), "artifact weights load in C++");
    auto fixtures = lumen::core::json::parse(fixturesSs.str());
    const auto* fixtureArr = fixtures.ok ? fixtures.value.find("fixtures") : nullptr;
    check(fixtureArr && fixtureArr->isArray() && fixtureArr->asArray().size() >= 4,
          "parity fixtures present");
    if (artifactWeights && fixtureArr) {
        double maxErr = 0;
        for (const auto& f : fixtureArr->asArray()) {
            auto sceneF = SceneFeatures::fromJson(f.find("scene")->dump());
            ShowContext contextF;
            const auto* c = f.find("context");
            for (int i = 0; i < kContextDim; ++i)
                contextF.v[static_cast<std::size_t>(i)] =
                    c->find(contextFeatureNames()[i])->asNumber();
            double s = artifactWeights->score(*sceneF, contextF);
            double p = artifactWeights->probability(*sceneF, contextF);
            maxErr = std::max(maxErr, std::abs(s - f.find("expected_score")->asNumber()));
            maxErr = std::max(maxErr,
                              std::abs(p - f.find("expected_probability")->asNumber()));
        }
        std::printf("parity max_err=%.2e\n", maxErr);
        check(maxErr < 1e-6, "C++ scoring matches Python training artifact");
    }

    if (failures) std::printf("FAILURES: %d / %d\n", failures, checks);
    else std::printf("ALL PASS (%d checks)\n", checks);
    return failures ? 1 : 0;
}
