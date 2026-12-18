// LUMEN teach2 tests: tiny self-contained harness (style of tests/teach).
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/core/json.cpp
//        src/teach/teach.cpp src/teach2/*.cpp tests/teach2/main.cpp
//        -o /tmp/teach2_tests && /tmp/teach2_tests
#include "lumen/teach2/teach2.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <random>

using namespace lumen::teach2;
namespace teach = lumen::teach;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond  \
                      << "\n";                                                 \
        }                                                                      \
    } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}

// Scene with all features at `base`, then named overrides.
static SceneFeatures scene(double base,
                           std::initializer_list<std::pair<const char*, double>>
                               over = {}) {
    SceneFeatures s;
    s.v.fill(base);
    for (auto& [name, value] : over) s.set(name, value);
    return s;
}
static ShowContext ctx(const std::string& section = "chorus",
                       double energy = 0.8) {
    ShowContext c;
    c.v.fill(0.5);
    c.v[0] = energy;
    c.section = section;
    return c;
}
static PreferenceExample pointwise(const std::string& id, SceneFeatures s,
                                   int label, const std::string& op = "op1",
                                   const std::string& section = "chorus") {
    PreferenceExample ex;
    ex.id = id;
    ex.profileId = "p1";
    ex.operatorPseudonym = op;
    ex.sessionId = "s1";
    ex.source = label ? teach::FeedbackSource::ApprovedScene
                      : teach::FeedbackSource::RejectedScene;
    ex.context = ctx(section);
    ex.sceneA = s;
    ex.labelA = label;
    ex.provenanceId = "test";
    return ex;
}
static PreferenceExample pairwise(const std::string& id, SceneFeatures a,
                                  SceneFeatures b, int chosen,
                                  const std::string& op = "op1") {
    PreferenceExample ex = pointwise(id, a, 1, op);
    ex.source = teach::FeedbackSource::PairwiseChoice;
    ex.sceneB = b;
    ex.chosen = chosen;
    ex.labelA = -1;
    return ex;
}

static void testCommon() {
    CHECK(clamp01(std::numeric_limits<double>::quiet_NaN()) == 0);
    CHECK(near(binaryEntropyBits(0.5), 1.0));
    CHECK(binaryEntropyBits(0.99) < 0.1);
    CHECK(near(logit(0.5), 0.0));
    CHECK(jsonEscape("a\"b\n") == "\"a\\\"b\\n\"");
    CHECK(near(sceneDistance(scene(0.5), scene(0.5)), 0.0));
    CHECK(sceneDistance(scene(0.0), scene(1.0)) > 3.4);
    AdapterWeights w;
    w.bias = 0.3;
    w.scene[0] = 1.5;
    w.temperature = 1.7;
    auto round = paramsFromString(paramsToString(w));
    CHECK(round && near(round->bias, 0.3) && near(round->scene[0], 1.5) &&
          near(round->temperature, 1.7));
    CHECK(!paramsFromString("1 2 3"));
    CHECK(!paramsFromString(paramsToString(w) + " extra"));
    CHECK(sceneKey(scene(0.5)) == sceneKey(scene(0.51)));
    CHECK(sceneKey(scene(0.5)) != sceneKey(scene(0.9)));
}

static void testOnlineLearns() {
    // Ground truth taste: likes warmth+saturation, hates strobe.
    OnlineLearner learner(AdapterWeights{});
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    double earlyLoss = 0.0, lateLoss = 0.0;
    for (int i = 0; i < 400; ++i) {
        SceneFeatures s;
        for (auto& v : s.v) v = u(rng);
        const double truth = 2.0 * (s.get("warmth") - 0.5) +
                             1.5 * (s.get("saturation") - 0.5) -
                             2.0 * (s.get("strobe") - 0.5);
        const int label = truth > 0 ? 1 : 0;
        auto rep = learner.update(
            pointwise("ex" + std::to_string(i), s, label));
        CHECK(rep.applied);
        if (i < 50) earlyLoss += rep.lossBefore;
        if (i >= 350) lateLoss += rep.lossBefore;
    }
    CHECK(lateLoss < earlyLoss);
    const auto stats = learner.stats();
    CHECK(stats.updates == 400);
    CHECK(stats.rollingAccuracy > 0.8);
    const auto& w = learner.weights();
    CHECK(w.scene[static_cast<std::size_t>(teach::sceneFeatureIndex("warmth"))] > 0.3);
    CHECK(w.scene[static_cast<std::size_t>(teach::sceneFeatureIndex("strobe"))] < -0.3);
    const auto good = scene(0.5, {{"warmth", 0.95}, {"saturation", 0.9},
                                  {"strobe", 0.05}});
    const auto bad = scene(0.5, {{"warmth", 0.05}, {"saturation", 0.1},
                                 {"strobe", 0.95}});
    CHECK(learner.probability(good, ctx()) > 0.75);
    CHECK(learner.probability(bad, ctx()) < 0.25);
    CHECK(stats.toJson().find("\"updates\":400") != std::string::npos);
}

static void testOnlineMechanics() {
    OnlineConfig cfg;
    cfg.initialLr = 0.5;
    OnlineLearner learner(AdapterWeights{}, cfg);
    // Pairwise + rating + edit-delta-shaped examples all apply.
    CHECK(learner.update(pairwise("a", scene(0.9), scene(0.1), 0)).applied);
    auto rating = pointwise("b", scene(0.9), 1);
    rating.labelA = -1;
    rating.rating = 0.9;
    rating.source = teach::FeedbackSource::Rating;
    CHECK(learner.update(rating).applied);
    // Invalid example rejected, no state change.
    PreferenceExample invalid;
    auto before = learner.snapshot();
    auto rep = learner.update(invalid);
    CHECK(!rep.applied && !rep.error.empty());
    CHECK(learner.stats().updates == before.updates);
    // Frozen rejects.
    learner.setFrozen(true);
    CHECK(!learner.update(pointwise("c", scene(0.9), 1)).applied);
    learner.setFrozen(false);
    // Snapshot JSON round-trip + restore (undo).
    auto snap = learner.snapshot();
    auto restored = OnlineLearner::Snapshot::fromJson(snap.toJson());
    CHECK(restored && restored->updates == snap.updates);
    CHECK(!OnlineLearner::Snapshot::fromJson("{}"));
    for (int i = 0; i < 20; ++i)
        learner.update(pointwise("d" + std::to_string(i), scene(0.1), 0));
    CHECK(learner.stats().updates == snap.updates + 20);
    CHECK(learner.restore(*restored));
    CHECK(learner.stats().updates == snap.updates);
    CHECK(near(learner.weights().bias, snap.weights.bias));
    // LR decays but respects the floor.
    OnlineLearner decay(AdapterWeights{});
    const double lr0 = decay.learningRate();
    for (int i = 0; i < 500; ++i)
        decay.update(pointwise("e" + std::to_string(i), scene(0.9), 1));
    CHECK(decay.learningRate() < lr0);
    CHECK(decay.learningRate() >= 0.01 - 1e-12);
    // Norm projection holds under adversarial repeated feedback.
    CHECK(decay.weights().norm() <= 8.0 + 1e-9);
    // Reset returns to prior.
    decay.resetToPrior();
    CHECK(decay.stats().updates == 0);
    CHECK(near(decay.weights().norm(), 0.0));
    // Config validation.
    OnlineConfig bad;
    bad.initialLr = -1;
    CHECK(!bad.valid());
}

static void testOnlineDrift() {
    OnlineLearner learner(AdapterWeights{});
    // Regime 1: warmth is loved. Deterministic, separable.
    for (int i = 0; i < 120; ++i) {
        const bool warm = i % 2 == 0;
        learner.update(pointwise(
            "r1-" + std::to_string(i),
            scene(0.5, {{"warmth", warm ? 0.95 : 0.05}}), warm ? 1 : 0));
    }
    CHECK(learner.stats().rollingAccuracy > 0.9);
    CHECK(!learner.driftDetected());
    // Regime 2: taste flips. Drift alarm must fire.
    bool alarmed = false;
    for (int i = 0; i < 120; ++i) {
        const bool warm = i % 2 == 0;
        auto rep = learner.update(pointwise(
            "r2-" + std::to_string(i),
            scene(0.5, {{"warmth", warm ? 0.95 : 0.05}}), warm ? 0 : 1));
        alarmed = alarmed || rep.driftAlarm;
    }
    CHECK(alarmed);
    CHECK(learner.stats().driftAlarms >= 1);
    learner.clearDrift();
    CHECK(!learner.driftDetected());
}

static void testContextual() {
    ContextualConfig cfg;
    cfg.shrinkageK = 10.0;
    ContextualAdapters adapters(AdapterWeights{}, cfg);
    CHECK(ContextualAdapters::normalizeSection("Chorus Drop!") ==
          "chorus_drop");
    CHECK(ContextualAdapters::normalizeSection("!!!").empty());
    // Chorus loves strobe, verse hates it; everything else neutral.
    for (int i = 0; i < 80; ++i) {
        const bool hi = i % 2 == 0;
        auto s = scene(0.5, {{"strobe", hi ? 0.9 : 0.1}});
        CHECK(adapters.update(pointwise("c" + std::to_string(i), s,
                                        hi ? 1 : 0, "op1", "chorus"))
                  .sectionTrained);
        CHECK(adapters.update(pointwise("v" + std::to_string(i), s,
                                        hi ? 0 : 1, "op1", "verse"))
                  .sectionTrained);
    }
    const auto strobeLook = scene(0.5, {{"strobe", 0.9}});
    const double pChorus = adapters.probability(strobeLook, ctx("chorus"));
    const double pVerse = adapters.probability(strobeLook, ctx("verse"));
    const double pUnknown = adapters.probability(strobeLook, ctx("bridge"));
    CHECK(pChorus > pVerse + 0.15);
    CHECK(pUnknown > pVerse && pUnknown < pChorus);  // global = compromise
    CHECK(adapters.alphaFor("chorus") > 0.8);        // 80/(80+10)
    CHECK(adapters.alphaFor("bridge") == 0.0);
    CHECK(adapters.sections().size() == 2);
    CHECK(adapters.sectionUpdates("chorus") == 80);
    // Shrinkage: a brand-new section barely moves from global.
    adapters.update(pointwise("n1", strobeLook, 1, "op1", "intro"));
    CHECK(adapters.alphaFor("intro") < 0.1);
    // Persistence round-trip preserves behaviour; corrupt input is atomic.
    const double pChorusSaved = adapters.probability(strobeLook, ctx("chorus"));
    const std::string saved = adapters.serialize();
    ContextualAdapters loaded(AdapterWeights{}, cfg);
    std::string err;
    CHECK(loaded.deserialize(saved, &err));
    CHECK(near(loaded.probability(strobeLook, ctx("chorus")), pChorusSaved, 1e-6));
    CHECK(loaded.sectionUpdates("verse") == 80);
    CHECK(!loaded.deserialize("garbage", &err));
    CHECK(loaded.sectionUpdates("verse") == 80);  // unchanged
    CHECK(loaded.summaryJson().find("chorus") != std::string::npos);
    // Prune + reset.
    CHECK(loaded.pruneSections(10) == 1);  // intro (1 update)
    CHECK(loaded.resetSection("verse"));
    CHECK(loaded.alphaFor("verse") == 0.0);
    // Invalid example rejected.
    CHECK(!adapters.update(PreferenceExample{}).applied);
}

static void testQuality() {
    std::vector<PreferenceExample> examples;
    examples.push_back(pointwise("a1", scene(0.8), 1, "alice"));
    examples.push_back(pointwise("a2", scene(0.81), 1, "alice"));  // duplicate
    examples.push_back(pointwise("b1", scene(0.8), 0, "bob"));  // contradiction
    examples.push_back(pointwise("c1", scene(0.2), 0, "alice"));
    examples.push_back(PreferenceExample{});  // invalid
    auto rep = auditFeedback(examples);
    CHECK(rep.total == 5 && rep.invalid == 1);
    CHECK(!rep.duplicatePairs.empty());
    CHECK(!rep.contradictions.empty());
    CHECK(rep.cleanFraction < 1.0);
    CHECK(rep.operators.count("alice") && rep.operators.count("bob"));
    CHECK(rep.toJson().find("contradictions") != std::string::npos);

    // Transitivity cycle A>B>C>A.
    std::vector<PreferenceExample> cycle = {
        pairwise("p1", scene(0.9), scene(0.5), 0),
        pairwise("p2", scene(0.5), scene(0.1), 0),
        pairwise("p3", scene(0.1), scene(0.9), 0),
    };
    CHECK(auditFeedback(cycle).transitivityCycles == 1);
    std::vector<PreferenceExample> transitive = {
        pairwise("p1", scene(0.9), scene(0.5), 0),
        pairwise("p2", scene(0.5), scene(0.1), 0),
        pairwise("p3", scene(0.9), scene(0.1), 0),
    };
    CHECK(auditFeedback(transitive).transitivityCycles == 0);

    // Spam: same identical label many times floors trust.
    std::vector<PreferenceExample> spam;
    for (int i = 0; i < 10; ++i)
        spam.push_back(pointwise("s" + std::to_string(i), scene(0.7), 1, "mallory"));
    auto spamRep = auditFeedback(spam);
    CHECK(spamRep.operators.at("mallory").spamSuspected);
    CHECK(spamRep.operators.at("mallory").trustWeight <= 0.1 + 1e-9);

    // Reliability: operator who always disagrees with consensus.
    std::vector<PreferenceExample> crowd;
    for (int i = 0; i < 8; ++i) {
        auto s = scene(0.1 + 0.1 * i);
        const int label = i % 2 == 0 ? 1 : 0;
        crowd.push_back(pointwise("g" + std::to_string(i), s, label, "good1"));
        crowd.push_back(pointwise("h" + std::to_string(i), s, label, "good2"));
        crowd.push_back(
            pointwise("x" + std::to_string(i), s, 1 - label, "contrarian"));
    }
    auto crowdRep = auditFeedback(crowd);
    CHECK(crowdRep.operators.at("contrarian").reliability < 0.2);
    CHECK(crowdRep.operators.at("good1").reliability > 0.8);
    CHECK(crowdRep.operators.at("contrarian").trustWeight <
          crowdRep.operators.at("good1").trustWeight);

    // Kappa: perfect agreement = 1, known mixed case, operator version.
    CHECK(near(cohensKappa({1, 1, 0, 0}, {1, 1, 0, 0}), 1.0));
    CHECK(cohensKappa({1, 1, 0, 0}, {0, 0, 1, 1}) < -0.9);
    CHECK(cohensKappa({}, {}) == 0.0);
    auto [kappa, shared] = operatorKappa(crowd, "good1", "good2");
    CHECK(shared == 8 && near(kappa, 1.0));
    auto [kappa2, shared2] = operatorKappa(crowd, "good1", "contrarian");
    CHECK(shared2 == 8 && kappa2 < 0);

    // Recency.
    CHECK(near(recencyWeight(1000, 1000, 100.0), 1.0));
    CHECK(near(recencyWeight(900, 1000, 100.0), 0.5));
    CHECK(near(recencyWeight(0, 1000, 0.0), 1.0));

    // Sanitize: duplicates + invalid dropped with reasons, weights scaled.
    SanitizeOptions opt;
    auto clean = sanitizeFeedback(examples, rep, opt);
    CHECK(clean.examples.size() < examples.size());
    CHECK(!clean.droppedIds.empty());
    for (const auto& ex : clean.examples) CHECK(ex.valid());
    SanitizeOptions strict;
    strict.dropContradictions = true;
    auto stricter = sanitizeFeedback(examples, rep, strict);
    CHECK(stricter.examples.size() <= clean.examples.size());
}

static void testActive() {
    AdapterWeights w;
    w.scene[static_cast<std::size_t>(teach::sceneFeatureIndex("warmth"))] = 3.0;
    StyleProfile profile;
    profile.id = "p";
    profile.name = "P";
    profile.constraints.maxStrobe = 0.3;
    std::vector<Candidate> candidates = {
        {"certain-good", scene(0.5, {{"warmth", 0.99}, {"strobe", 0.1}}), ctx()},
        {"uncertain", scene(0.45, {{"warmth", 0.5}, {"strobe", 0.1}}), ctx()},
        {"violating", scene(0.5, {{"warmth", 0.5}, {"strobe", 0.9}}), ctx()},
        {"already-known", scene(0.5, {{"warmth", 0.52}, {"strobe", 0.1}}), ctx()},
        {"diverse", scene(0.05, {{"warmth", 0.5}}), ctx()},
    };
    std::vector<SceneFeatures> labeled = {
        scene(0.5, {{"warmth", 0.52}, {"strobe", 0.1}})};
    QueryConfig cfg;
    cfg.budget = 2;
    auto picks = selectQueries(w, &profile, candidates, labeled, cfg);
    CHECK(picks.size() == 2);
    for (const auto& pick : picks) {
        CHECK(pick.id != "violating");      // eligibility is hard
        CHECK(pick.id != "already-known");  // too close to a label
        CHECK(!pick.reason.empty());
    }
    CHECK(picks.front().uncertainty > 0.9);  // undecided look first
    CHECK(expectedInformationGain(w, scene(0.5), ctx()) > 0.99);
    CHECK(expectedInformationGain(w, scene(0.5, {{"warmth", 0.99}}), ctx()) <
          0.75);
    // Budget 0 / empty pool.
    QueryConfig zero;
    zero.budget = 0;
    CHECK(selectQueries(w, &profile, candidates, labeled, zero).empty());
    CHECK(selectQueries(w, nullptr, {}, {}, cfg).empty());

    // Abstention policy.
    auto violating = decide(w, &profile,
                            scene(0.9, {{"warmth", 0.99}, {"strobe", 0.9}}),
                            ctx(), labeled);
    CHECK(violating.decision == Decision::Abstain);
    auto unsure = decide(w, &profile,
                         scene(0.5, {{"warmth", 0.5}, {"strobe", 0.1}}),
                         ctx(), labeled);
    CHECK(unsure.decision == Decision::AskOperator);
    auto confident = decide(w, &profile,
                            scene(0.5, {{"warmth", 0.95}, {"strobe", 0.1}}),
                            ctx(), labeled);
    CHECK(confident.decision == Decision::Suggest);
    auto rejected = decide(w, &profile,
                           scene(0.5, {{"warmth", 0.05}, {"strobe", 0.1}}),
                           ctx(), labeled);
    CHECK(rejected.decision == Decision::Abstain);
    auto novel = decide(w, &profile, scene(0.0, {{"warmth", 0.95}}), ctx(),
                        labeled);
    CHECK(novel.decision == Decision::AskOperator);  // far from labels
    auto noLabels = decide(w, &profile,
                           scene(0.5, {{"warmth", 0.95}, {"strobe", 0.1}}),
                           ctx(), {});
    CHECK(noLabels.decision == Decision::AskOperator);
    CHECK(confident.toJson().find("suggest") != std::string::npos);
}

static StyleProfile makeProfile(const std::string& id, double warmthW,
                                double strobeW, double targetBase = 0.5) {
    StyleProfile p;
    p.id = id;
    p.name = id;
    p.weights.fill(0.0);
    p.targets.fill(targetBase);
    p.weights[static_cast<std::size_t>(teach::sceneFeatureIndex("warmth"))] =
        warmthW;
    p.weights[static_cast<std::size_t>(teach::sceneFeatureIndex("strobe"))] =
        strobeW;
    p.confidence = 0.8;
    return p;
}

static void testProfiles2() {
    // Inference recovers taste direction and caps strobe by approvals.
    std::vector<PreferenceExample> examples;
    for (int i = 0; i < 30; ++i) {
        examples.push_back(pointwise(
            "like" + std::to_string(i),
            scene(0.5, {{"warmth", 0.9}, {"strobe", 0.2}}), 1));
        examples.push_back(pointwise(
            "dislike" + std::to_string(i),
            scene(0.5, {{"warmth", 0.1}, {"strobe", 0.9}}), 0));
    }
    auto inferred = inferProfile("inf", "Inferred", examples, 100);
    CHECK(inferred.has_value());
    CHECK(inferred->weights[static_cast<std::size_t>(
              teach::sceneFeatureIndex("warmth"))] > 0.5);
    CHECK(inferred->weights[static_cast<std::size_t>(
              teach::sceneFeatureIndex("strobe"))] < -0.5);
    CHECK(inferred->constraints.maxStrobe <= 0.25 + 1e-9);  // 0.2 approved
    CHECK(inferred->confidence > 0.5);
    CHECK(inferred->valid());
    CHECK(!inferProfile("x", "X", {}, 0).has_value());

    // Similarity / nearest / recommend.
    auto warm = makeProfile("warm", 1.5, -1.0, 0.8);
    auto warm2 = makeProfile("warm2", 1.4, -0.9, 0.78);
    auto cold = makeProfile("cold", -1.5, 1.0, 0.2);
    CHECK(profileSimilarity(warm, warm) > 0.99);
    CHECK(profileSimilarity(warm, warm2) > profileSimilarity(warm, cold));
    auto nearest = nearestProfiles(warm, {warm, warm2, cold}, 1);
    CHECK(nearest.size() == 1 && nearest.front().id == "warm2");
    auto rec = recommendProfile(scene(0.8, {{"warmth", 0.9}, {"strobe", 0.1}}),
                                ctx(), {warm, cold});
    CHECK(rec.id == "warm");
    StyleProfile strictProfile = warm;
    strictProfile.constraints.maxStrobe = 0.05;
    auto rec2 = recommendProfile(scene(0.8, {{"strobe", 0.5}}), ctx(),
                                 {strictProfile});
    CHECK(rec2.id.empty());  // violating profile excluded

    // Clustering separates the two taste families.
    std::vector<StyleProfile> library = {
        makeProfile("w1", 1.5, -1.0, 0.8), makeProfile("w2", 1.4, -0.9, 0.79),
        makeProfile("c1", -1.5, 1.0, 0.2), makeProfile("c2", -1.4, 0.9, 0.21)};
    auto clusters = clusterProfiles(library, 2);
    CHECK(clusters.clusters.size() == 2);
    std::size_t total = 0;
    for (const auto& c : clusters.clusters) total += c.size();
    CHECK(total == 4);
    auto clusterOf = [&](const std::string& id) {
        for (std::size_t i = 0; i < clusters.clusters.size(); ++i)
            for (const auto& member : clusters.clusters[i])
                if (member == id) return static_cast<int>(i);
        return -1;
    };
    CHECK(clusterOf("w1") == clusterOf("w2"));
    CHECK(clusterOf("c1") == clusterOf("c2"));
    CHECK(clusterOf("w1") != clusterOf("c1"));
    CHECK(clusterProfiles({}, 2).clusters.empty());

    // Consensus: conflict on strobe is named and damped; caps strictest.
    auto a = makeProfile("a", 1.0, 1.2);
    auto b = makeProfile("b", 1.0, -1.2);
    a.constraints.maxStrobe = 0.6;
    b.constraints.maxStrobe = 0.3;
    auto consensus = consensusMerge({a, b}, {1.0, 1.0}, "cons", "Consensus", 5);
    CHECK(consensus.has_value());
    bool strobeConflict = false;
    for (const auto& f : consensus->conflicts)
        if (f == "strobe") strobeConflict = true;
    CHECK(strobeConflict);
    CHECK(near(consensus->profile.constraints.maxStrobe, 0.3));
    CHECK(consensus->agreement < 1.0);
    CHECK(consensus->profile.weights[static_cast<std::size_t>(
              teach::sceneFeatureIndex("warmth"))] > 0.9);
    CHECK(!consensusMerge({a}, {1.0, 2.0}, "x", "X", 0).has_value());

    // Interpolation: endpoints match, caps never loosen mid-path.
    auto path = interpolationPath(a, b, 4, 5);
    CHECK(path.size() == 5);
    CHECK(near(path.front().weights[static_cast<std::size_t>(
                   teach::sceneFeatureIndex("strobe"))],
               1.2));
    CHECK(near(path.back().weights[static_cast<std::size_t>(
                   teach::sceneFeatureIndex("strobe"))],
               -1.2));
    for (const auto& step : path)
        CHECK(step.constraints.maxStrobe <= 0.3 + 1e-9);
    CHECK(interpolationPath(a, b, 0, 5).empty());

    // Onboarding cold start.
    std::vector<OnboardingAnswer> answers;
    for (int i = 0; i < 10; ++i)
        answers.push_back({scene(0.5, {{"warmth", 0.9}}),
                           scene(0.5, {{"warmth", 0.1}}), 0});
    auto cold0 = profileFromOnboarding("new", "New operator", answers, 1);
    CHECK(cold0.has_value());
    CHECK(cold0->weights[static_cast<std::size_t>(
              teach::sceneFeatureIndex("warmth"))] > 0.5);
    CHECK(!profileFromOnboarding("x", "X", {}, 0).has_value());

    // Drift verdicts.
    CHECK(profileDrift(warm, warm).verdict == "stable");
    CHECK(profileDrift(warm, cold).verdict == "major shift");
}

static void testExplain2() {
    AdapterWeights w;
    w.scene[static_cast<std::size_t>(teach::sceneFeatureIndex("warmth"))] = 2.0;
    w.scene[static_cast<std::size_t>(teach::sceneFeatureIndex("strobe"))] = 3.0;
    const auto look = scene(0.5, {{"warmth", 0.3}, {"strobe", 0.1}});
    // Counterfactual reaches the target with a small edit.
    auto cf = counterfactual(w, look, ctx(), 0.8);
    CHECK(cf.feasible);
    CHECK(cf.achievedProb >= 0.8 - 1e-9);
    CHECK(!cf.changes.empty());
    CHECK(cf.distance > 0.0 && cf.distance < 1.0);
    // Minimality: no single-feature edit of the same size does better.
    // (Least-norm solution spreads across warmth+strobe.)
    CHECK(cf.changes.size() >= 2);
    // With a strobe cap, the counterfactual must not propose past it.
    StyleProfile profile;
    profile.id = "p";
    profile.name = "P";
    profile.constraints.maxStrobe = 0.15;
    auto capped = counterfactual(w, look, ctx(), 0.8, &profile);
    CHECK(capped.scene.get("strobe") <= 0.15 + 1e-9);
    // Infeasible target: best effort + honest flag.
    AdapterWeights weak;
    weak.scene[static_cast<std::size_t>(teach::sceneFeatureIndex("warmth"))] =
        0.1;
    auto impossible = counterfactual(weak, scene(0.5), ctx(), 0.99);
    CHECK(!impossible.feasible);
    CHECK(impossible.achievedProb < 0.99);
    CHECK(impossible.explanation.find("unreachable") != std::string::npos);
    // Downward counterfactual (make it less approved).
    auto down = counterfactual(w, scene(0.9), ctx(), 0.2);
    CHECK(down.feasible && down.achievedProb <= 0.2 + 1e-9);

    // Sensitivity ranking + direction.
    auto sens = sensitivity(w, ctx());
    CHECK(sens.size() == static_cast<std::size_t>(teach::kSceneDim));
    CHECK(sens.front().feature == "strobe");
    CHECK(sens.front().direction.find("raises") != std::string::npos);
    // Energy interaction changes effective sensitivity.
    AdapterWeights interact = w;
    interact.energyInteraction[static_cast<std::size_t>(
        teach::sceneFeatureIndex("warmth"))] = 4.0;
    auto hiEnergy = sensitivity(interact, ctx("chorus", 1.0));
    CHECK(hiEnergy.front().feature == "warmth");

    // What-if curve is monotonic for a positive coefficient.
    auto curve = whatIf(w, look, ctx(), "warmth", {0.0, 0.5, 1.0});
    CHECK(curve.size() == 3);
    CHECK(curve[0].probability < curve[1].probability &&
          curve[1].probability < curve[2].probability);
    CHECK(whatIf(w, look, ctx(), "nope", {0.5}).empty());

    // Adapter delta.
    AdapterWeights after = w;
    after.scene[static_cast<std::size_t>(teach::sceneFeatureIndex("warmth"))] =
        0.5;
    auto delta = adapterDelta(w, after);
    CHECK(delta.distance > 1.4);
    CHECK(!delta.topChanges.empty() &&
          delta.topChanges.front().feature == "warmth");
    CHECK(delta.summary.find("major") != std::string::npos);
    CHECK(adapterDelta(w, w).distance == 0.0);
}

int main() {
    testCommon();
    testOnlineLearns();
    testOnlineMechanics();
    testOnlineDrift();
    testContextual();
    testQuality();
    testActive();
    testProfiles2();
    testExplain2();
    std::cout << "teach2: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
