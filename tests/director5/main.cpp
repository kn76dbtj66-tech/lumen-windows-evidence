// LUMEN director5 tests: candidate search, spatial choreography,
// transition-path safety, rehearsal simulation, composed pipeline.
// Demo/virtual only — intents are data, nothing is output.
// Build: g++ -std=c++20 -Iinclude src/director2/*.cpp src/director3/*.cpp
//        src/director4/*.cpp src/director5/*.cpp tests/director5/main.cpp
//        -o /tmp/director5_tests
#include "lumen/director5/director5.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::director5;
namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d4 = lumen::director4;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
static bool has(const std::vector<std::string>& v, const std::string& c) {
    return d2::containsCode(v, c);
}
static d2::Intent look(double intensity, double hue = 0.6, double strobe = 0) {
    d2::Intent in;
    in.paletteHues = {hue};
    in.intensity = intensity; in.saturation = 0.8; in.contrast = 0.6;
    in.movement = strobe > 0 ? d2::Movement::StrobeBurst
                             : d2::Movement::BeatPulse;
    in.movementSpeed = 0.6; in.movementAmplitude = 0.5;
    in.strobeHz = strobe; in.confidence = 0.9; in.beamSpread = 0.5;
    in.zoneWeights[d2::kZoneFront] = 0.8;
    in.zoneWeights[d2::kZoneCenter] = 0.7;
    in.zoneWeights[d2::kZoneLeft] = 0.9;
    in.zoneWeights[d2::kZoneRight] = 0.3;
    in.zoneWeights[d2::kZoneAudience] = 0.4;
    in.zoneWeights[d2::kZoneHouse] = 0.1;
    return in;
}
static void checkTightenOnly(const d2::Intent& base, const d2::Intent& out) {
    CHECK(out.intensity <= base.intensity + 1e-9);
    CHECK(out.strobeHz <= base.strobeHz + 1e-9);
    CHECK(out.movementSpeed <= base.movementSpeed + 1e-9);
    CHECK(out.movementAmplitude <= base.movementAmplitude + 1e-9);
    CHECK(out.zoneWeight(d2::kZoneAudience, 0) <=
          base.zoneWeight(d2::kZoneAudience, 0) + 1e-9);
    CHECK(out.zoneWeight(d2::kZoneHouse, 0) <=
          base.zoneWeight(d2::kZoneHouse, 0) + 1e-9);
    CHECK(out.valid());
}
static d2::Situation perf(d2::Section sec, double energy = 0.85,
                          std::int64_t atMs = 10000) {
    d2::Situation s;
    s.section = sec; s.sectionConfidence = 0.95; s.energy = energy;
    s.silence = false; s.bpm = 120; s.beatPhase = 0.5; s.barPhase = 0.5;
    s.hazeAvailable = true; s.atMs = atMs;
    s.venue = d2::VenueKind::Concert;
    return s;
}

static void testCandidates() {
    CandidateConfig cfg; CHECK(cfg.valid());
    cfg.maxCandidates = 0; CHECK(!cfg.valid());
    cfg = {}; cfg.rotateHue = std::numeric_limits<double>::quiet_NaN();
    CHECK(!cfg.valid());
    ScoreWeights w; CHECK(w.valid());
    w = {0, 0, 0, 0, 0}; CHECK(!w.valid());
    w = {}; w.calm = -1; CHECK(!w.valid());
    ScoreContext ctx; CHECK(ctx.valid());
    ctx.energy = 2; CHECK(!ctx.valid());
    for (auto v : {VariantKind::AsGranted, VariantKind::Calmer,
                   VariantKind::NoStrobe, VariantKind::PaletteRotate,
                   VariantKind::Desaturated, VariantKind::AudienceSafe,
                   VariantKind::Focused, VariantKind::WideWash}) {
        auto p = parseVariantKind(toString(v));
        CHECK(p && *p == v);
    }
    CHECK(!parseVariantKind("brighter").has_value());

    auto base = look(0.9, 0.6, 2.0);
    std::vector<std::string> dropped;
    auto cands = generateCandidates(base, d3::Situation19::Drop, {}, &dropped);
    CHECK(cands.size() >= 5);
    CHECK(cands.front().kind == VariantKind::AsGranted);
    CHECK(has(dropped, "candidate:rotate_while_strobing"));
    for (auto& c : cands) {
        checkTightenOnly(base, c.intent);
        CHECK(c.intent.provenance.find("not a trained model") !=
              std::string::npos);
    }
    // NoStrobe really removes strobe; Calmer is calmer; AudienceSafe cuts.
    for (auto& c : cands) {
        if (c.kind == VariantKind::NoStrobe) CHECK(near(c.intent.strobeHz, 0));
        if (c.kind == VariantKind::Calmer)
            CHECK(c.intent.intensity < base.intensity &&
                  c.intent.movementSpeed < base.movementSpeed);
        if (c.kind == VariantKind::AudienceSafe)
            CHECK(c.intent.zoneWeight(d2::kZoneAudience, 0) < 0.2 &&
                  near(c.intent.strobeHz, 0));
    }
    // Palette rotation: no strobe, hue moves, never saturated red.
    auto rot = generateCandidates(look(0.8, 0.82), d3::Situation19::Chorus);
    bool sawRotate = false;
    for (auto& c : rot)
        if (c.kind == VariantKind::PaletteRotate) {
            sawRotate = true;
            double h = c.intent.paletteHues.front();
            CHECK(d2::hueDistance(h, 0.82) > 0.05);
            CHECK(!(h < 0.04 || h > 0.96));
        }
    CHECK(sawRotate);
    // Emergency / blackout: single unchanged candidate.
    auto em = generateCandidates(base, d3::Situation19::Emergency);
    CHECK(em.size() == 1 && near(em[0].intent.intensity, base.intensity));
    auto blackLook = look(0);
    for (auto& [z, w] : blackLook.zoneWeights) w = 0;
    auto bo = generateCandidates(blackLook, d3::Situation19::Chorus);
    CHECK(bo.size() == 1);
    // Calm kinds: no rotate/focus/wash.
    std::vector<std::string> d2drop;
    auto calm = generateCandidates(look(0.5), d3::Situation19::Speech, {},
                                   &d2drop);
    for (auto& c : calm)
        CHECK(c.kind != VariantKind::PaletteRotate &&
              c.kind != VariantKind::Focused &&
              c.kind != VariantKind::WideWash);
    // maxCandidates truncation keeps AsGranted first.
    CandidateConfig small; small.maxCandidates = 2;
    auto two = generateCandidates(base, d3::Situation19::Drop, small);
    CHECK(two.size() == 2 && two[0].kind == VariantKind::AsGranted);

    // Scoring: fatigue pressure favours calmer/no-strobe over as-granted
    // when calm weight dominates; scores in [0,1]; Pareto sane.
    ScoreContext tired; tired.energy = 0.4; tired.fatigue = 1;
    tired.exposureHeadroom = 0; tired.novelty = 0.2;
    ScoreWeights calmW; calmW.calm = 3; calmW.lowCost = 3;
    calmW.energyMatch = 0; calmW.novelty = 0; calmW.taste = 0;
    scoreCandidates(cands, tired, {}, calmW);
    for (auto& c : cands) CHECK(c.score >= 0 && c.score <= 1);
    int best = selectBest(cands);
    CHECK(best >= 0);
    CHECK(cands[best].kind != VariantKind::AsGranted);
    CHECK(cands[best].pareto);
    bool anyPareto = false;
    for (auto& c : cands) anyPareto |= c.pareto;
    CHECK(anyPareto);
    CHECK(explainCandidates(cands).find("score=") != std::string::npos);
    CHECK(selectBest({}) == -1);
    // Taste strobe-off penalises strobing candidates.
    auto c2 = generateCandidates(base, d3::Situation19::Drop);
    d2::TasteProfile noStrobe; noStrobe.strobeAllowed = false;
    ScoreContext neutral; neutral.energy = 0.9;
    scoreCandidates(c2, neutral, noStrobe, {});
    for (auto& c : c2)
        if (c.kind == VariantKind::AsGranted) CHECK(c.tasteTerm <= 0.5);
    // Determinism.
    auto c3 = generateCandidates(base, d3::Situation19::Drop);
    scoreCandidates(c3, neutral, noStrobe, {});
    CHECK(c2.size() == c3.size());
    for (std::size_t i = 0; i < c2.size(); ++i)
        CHECK(near(c2[i].score, c3[i].score));
}

static void testSpatial() {
    SpatialConfig cfg; CHECK(cfg.valid());
    cfg.focusWidth = 0; CHECK(!cfg.valid());
    SpatialInput in; CHECK(in.valid());
    in.phase = 1.0; CHECK(!in.valid());
    in = {}; in.performerX = 2; CHECK(!in.valid());
    for (auto p : {ChoreoPattern::None, ChoreoPattern::PerformerFocus,
                   ChoreoPattern::Symmetric, ChoreoPattern::Alternating,
                   ChoreoPattern::ChaseLR, ChoreoPattern::CenterOut,
                   ChoreoPattern::EdgesIn}) {
        auto q = parseChoreoPattern(toString(p));
        CHECK(q && *q == p);
    }
    CHECK(suggestedPattern(d3::Situation19::Drop, false) ==
          ChoreoPattern::Alternating);
    CHECK(suggestedPattern(d3::Situation19::Solo, true) ==
          ChoreoPattern::PerformerFocus);
    CHECK(suggestedPattern(d3::Situation19::PreShow, true) ==
          ChoreoPattern::None);

    auto base = look(0.85);
    // Symmetric averages L/R.
    SpatialInput sym; sym.pattern = ChoreoPattern::Symmetric;
    auto gs = applySpatial(base, d3::Situation19::Chorus, sym);
    checkTightenOnly(base, gs.intent);
    CHECK(near(gs.intent.zoneWeight(d2::kZoneLeft, 0),
               gs.intent.zoneWeight(d2::kZoneRight, 0)));
    CHECK(near(gs.balance, 0, 1e-9));
    CHECK(has(gs.codes, "spatial:symmetrised"));
    // Performer focus follows X; untracked holds.
    SpatialInput foc; foc.pattern = ChoreoPattern::PerformerFocus;
    foc.performerTracked = true; foc.performerX = -1;
    auto gf = applySpatial(base, d3::Situation19::Solo, foc);
    checkTightenOnly(base, gf.intent);
    CHECK(gf.intent.zoneWeight(d2::kZoneLeft, 0) >
          gf.intent.zoneWeight(d2::kZoneRight, 0));
    CHECK(gf.balance < 0);
    foc.performerX = 1;
    auto gf2 = applySpatial(base, d3::Situation19::Solo, foc);
    CHECK(gf2.balance > 0);
    foc.performerTracked = false;
    auto gf3 = applySpatial(base, d3::Situation19::Solo, foc);
    CHECK(has(gf3.codes, "spatial:focus_untracked_held"));
    // Alternating flips with phase; chase peak moves.
    SpatialInput alt; alt.pattern = ChoreoPattern::Alternating; alt.phase = 0.1;
    auto ga = applySpatial(base, d3::Situation19::Drop, alt);
    CHECK(ga.intent.zoneWeight(d2::kZoneLeft, 0) >
          ga.intent.zoneWeight(d2::kZoneRight, 0));
    alt.phase = 0.6;
    auto ga2 = applySpatial(base, d3::Situation19::Drop, alt);
    CHECK(ga2.intent.zoneWeight(d2::kZoneRight, 0) >
          ga2.intent.zoneWeight(d2::kZoneLeft, 0));
    SpatialInput chase; chase.pattern = ChoreoPattern::ChaseLR; chase.phase = 0;
    auto gc = applySpatial(base, d3::Situation19::Chorus, chase);
    CHECK(gc.intent.zoneWeight(d2::kZoneLeft, 0) >=
          gc.intent.zoneWeight(d2::kZoneRight, 0));
    chase.phase = 0.99;
    auto gc2 = applySpatial(base, d3::Situation19::Chorus, chase);
    CHECK(gc2.intent.zoneWeight(d2::kZoneRight, 0) >
          gc2.intent.zoneWeight(d2::kZoneLeft, 0));
    // CenterOut / EdgesIn.
    SpatialInput co; co.pattern = ChoreoPattern::CenterOut;
    auto gco = applySpatial(base, d3::Situation19::Intro, co);
    CHECK(gco.intent.zoneWeight(d2::kZoneCenter, 0) >=
          gco.intent.zoneWeight(d2::kZoneLeft, 0));
    SpatialInput ei; ei.pattern = ChoreoPattern::EdgesIn;
    auto gei = applySpatial(base, d3::Situation19::Chorus, ei);
    CHECK(gei.intent.zoneWeight(d2::kZoneLeft, 0) >
          gei.intent.zoneWeight(d2::kZoneCenter, 0));
    // Spill cap tightens audience; emergency/house passthrough; invalid held.
    SpatialConfig spill; spill.audienceSpillCap = 0.1;
    auto gsp = applySpatial(base, d3::Situation19::Chorus, sym, spill);
    CHECK(gsp.spill <= 0.1 + 1e-9);
    auto gem = applySpatial(base, d3::Situation19::Emergency, sym);
    CHECK(has(gem.codes, "spatial:passthrough"));
    CHECK(near(gem.intent.zoneWeight(d2::kZoneLeft, 0), 0.9));
    SpatialInput bad; bad.phase = std::numeric_limits<double>::quiet_NaN();
    auto gbad = applySpatial(base, d3::Situation19::Chorus, bad);
    CHECK(has(gbad.codes, "spatial:invalid_input_held"));
    // No stage zone exceeds brightest granted stage zone.
    for (auto* g : {&gs, &gf, &ga, &gc, &gco, &gei})
        for (auto& [z, w] : g->intent.zoneWeights)
            if (z != d2::kZoneAudience && z != d2::kZoneHouse)
                CHECK(w <= 0.9 + 1e-9);
}

static void testTransition() {
    Transition5Config cfg; CHECK(cfg.valid());
    cfg.steps = 1; CHECK(!cfg.valid());
    cfg = {}; cfg.dipDistance = 0.1; CHECK(!cfg.valid());

    auto a = look(0.9, 0.6, 2.0);
    auto b = look(0.3, 0.1, 0.0);
    auto plan = planTransition(a, b, d3::Situation19::Verse, 2.0);
    CHECK(plan.frames.size() == 16);
    CHECK(near(plan.frames.front().intensity, a.intensity));
    CHECK(near(plan.frames.back().intensity, b.intensity));
    CHECK(pathOvershoot(plan) <= 1e-9);
    for (auto& f : plan.frames) CHECK(f.valid());
    // Strobe leaves by first third.
    CHECK(plan.frames[plan.frames.size() / 2].strobeHz <= b.strobeHz + 1e-9);
    // Snap refused for a big jump; allowed for a small one / house.
    auto snap = planTransition(a, b, d3::Situation19::Chorus, 0.01);
    CHECK(snap.snapRefused && snap.fadeSec > 0.5);
    auto small = planTransition(look(0.5), look(0.52, 0.61),
                                d3::Situation19::Chorus, 0.05);
    CHECK(!small.snapRefused);
    // Emergency: immediate single frame.
    auto em = planTransition(a, look(1.0), d3::Situation19::Emergency, 5.0);
    CHECK(em.frames.size() == 1 && near(em.fadeSec, 0));
    CHECK(has(em.codes, "transition5:emergency_immediate"));
    // Big jump between bright looks dips; midpoint darker than endpoints.
    auto dip = planTransition(look(0.95, 0.0), look(0.95, 0.5),
                              d3::Situation19::Drop, 0);
    if (dip.dip) {
        auto mid = dip.frames[dip.frames.size() / 2];
        CHECK(mid.intensity < 0.5);
        CHECK(pathOvershoot(dip) <= 1e-9);
    } else {
        // Distance metric may rate hue-only change below dip threshold;
        // then force it via a low threshold config.
        Transition5Config low; low.snapMaxDistance = 0.01;
        low.dipDistance = 0.01;
        auto dip2 = planTransition(look(0.95, 0.0), look(0.95, 0.5),
                                   d3::Situation19::Drop, 0, low);
        CHECK(dip2.dip);
        CHECK(dip2.frames[dip2.frames.size() / 2].intensity < 0.5);
        CHECK(pathOvershoot(dip2) <= 1e-9);
    }
    // Blackout target fades fast; fade clamped to max.
    auto darkTo = look(0); darkTo.zoneWeights[d2::kZoneHouse] = 0;
    auto bo = planTransition(a, darkTo, d3::Situation19::Chorus, 8.0);
    CHECK(bo.fadeSec <= 0.5 + 1e-9);
    auto clamped = planTransition(a, b, d3::Situation19::Verse, 100.0);
    CHECK(clamped.fadeSec <= 12.0 + 1e-9);
    // NaN requested sizes from distance, still valid.
    auto nan = planTransition(a, b, d3::Situation19::Verse,
                              std::numeric_limits<double>::quiet_NaN());
    CHECK(nan.fadeSec > 0 && pathOvershoot(nan) <= 1e-9);
}

static std::vector<RehearsalCue> script() {
    std::vector<RehearsalCue> cues;
    auto add = [&](const char* t, d2::Section sec, double e, double hold) {
        RehearsalCue c; c.title = t; c.situation = perf(sec, e, 0);
        c.holdSec = hold; c.songProgress = 0.5; c.showProgress = 0.5;
        cues.push_back(c);
    };
    add("intro", d2::Section::Intro, 0.4, 8);
    add("verse", d2::Section::Verse, 0.55, 16);
    add("build", d2::Section::Build, 0.75, 8);
    add("chorus", d2::Section::Chorus, 0.9, 16);
    add("drop", d2::Section::Drop, 0.95, 8);
    add("breakdown", d2::Section::Breakdown, 0.35, 12);
    add("chorus2", d2::Section::Chorus, 0.9, 16);
    add("outro", d2::Section::Outro, 0.3, 8);
    return cues;
}

static void testRehearsal() {
    RehearsalCue bad; bad.holdSec = -1; CHECK(!bad.valid());
    Director5Config cfg;
    cfg.director4.initialLevel = d4::AutonomyLevel::Auto;
    auto rep = runRehearsal(script(), cfg);
    CHECK(rep.cues == 8);
    CHECK(rep.issues.empty());
    CHECK(rep.grantedVirtual > 0);
    CHECK(rep.meanIntensity > 0 && rep.peakIntensity >= rep.meanIntensity);
    CHECK(rep.meanScore > 0 && rep.meanScore <= 1);
    CHECK(!rep.variantCounts.empty() && !rep.kindCounts.empty());
    CHECK(rep.summary().find("cues=8") != std::string::npos);
    // Deterministic replay.
    auto rep2 = runRehearsal(script(), cfg);
    CHECK(rep.summary() == rep2.summary());
    // Invalid cue reported + skipped, valid ones still run.
    auto cues = script();
    RehearsalCue broken; broken.holdSec = 0; cues.push_back(broken);
    auto rep3 = runRehearsal(cues, cfg);
    CHECK(rep3.cues == 8 && rep3.issues.size() == 1);
    // What-if: calm weights -> mean intensity not higher than default.
    Director5Config calmCfg = cfg;
    calmCfg.weights.calm = 5; calmCfg.weights.lowCost = 5;
    calmCfg.weights.energyMatch = 0;
    auto repCalm = runRehearsal(script(), calmCfg);
    CHECK(repCalm.meanIntensity <= rep.meanIntensity + 1e-9);
    std::string diff = diffReports(rep, repCalm);
    CHECK(diff.find("mean_intensity:") != std::string::npos);
    CHECK(diff.find("strobe_sec:") != std::string::npos);
    // Advisory grants nothing (proposals only).
    Director5Config adv;  // Advisory default in director4
    auto repAdv = runRehearsal(script(), adv);
    CHECK(repAdv.grantedVirtual == 0 && repAdv.proposed > 0);
    CHECK(near(repAdv.strobeSec, 0));
}

static void testPipeline() {
    Director5Config cfg;
    CHECK(cfg.valid());
    cfg.weights = {0, 0, 0, 0, 0}; CHECK(!cfg.valid());
    cfg = {};
    cfg.director4.initialLevel = d4::AutonomyLevel::Auto;
    Director5 dir(cfg);
    d3::Signals3 sig; d2::TasteProfile taste; d2::OperatorState op;
    auto pv = dir.preview(perf(d2::Section::Chorus), sig, taste, op, 10000,
                          0.5, 0.5);
    CHECK(!pv.candidates.empty());
    CHECK(pv.chosen >= 0);
    checkTightenOnly(pv.base.finalIntent, pv.finalIntent);
    CHECK(pathOvershoot(pv.transition) <= 1e-9);
    CHECK(pv.explanation.find("director5 chose") != std::string::npos);
    CHECK(has(pv.codes, std::string("candidate:chosen_") +
                            toString(pv.chosenKind)));
    // Second tick: transition planned from last granted look.
    auto pv2 = dir.preview(perf(d2::Section::Verse, 0.5, 14000), sig, taste,
                           op, 14000, 0.6, 0.5);
    CHECK(pv2.transition.frames.size() >= 2);
    CHECK(near(pv2.transition.frames.front().intensity,
               pv.finalIntent.intensity, 1e-9) || !pv.grantedVirtual());
    checkTightenOnly(pv2.base.finalIntent, pv2.finalIntent);
    // Emergency passes through: house full, immediate transition.
    auto emSit = perf(d2::Section::Chorus, 0.9, 20000);
    emSit.emergency = true;
    d2::OperatorState blackOp; blackOp.blackout = true;
    auto pem = dir.preview(emSit, sig, taste, blackOp, 20000);
    CHECK(pem.base.base.kind == d3::Situation19::Emergency);
    CHECK(pem.candidates.size() == 1);
    CHECK(pem.finalIntent.zoneWeight(d2::kZoneHouse, 0) >= 0.99);
    CHECK(pem.transition.frames.size() == 1);
    CHECK(pem.grantedVirtual());
    // Blackout held: final intensity 0.
    Director5 dirBo(cfg);
    auto pbo = dirBo.preview(perf(d2::Section::Drop, 0.95, 30000), sig, taste,
                             blackOp, 30000);
    CHECK(near(pbo.finalIntent.intensity, 0));
    // Performer-tracked solo focuses spatially.
    Director5 dirSolo(cfg);
    d3::Signals3 soloSig; soloSig.soloActive = true;
    soloSig.soloConfidence = 0.95;
    SpatialInput foc; foc.performerTracked = true; foc.performerX = -0.8;
    auto psolo = dirSolo.preview(perf(d2::Section::Chorus, 0.8, 40000),
                                 soloSig, taste, op, 40000, 0.5, 0.5, foc);
    checkTightenOnly(psolo.base.finalIntent, psolo.finalIntent);
    // All 19 situations: tighten-only invariant holds whatever classifies.
    Director5 dirAll(cfg);
    std::int64_t now = 100000;
    for (d3::Situation19 k : d3::allSituations()) {
        auto s = perf(d2::Section::Chorus, 0.8, now);
        if (k == d3::Situation19::Emergency) s.emergency = true;
        if (k == d3::Situation19::PreShow) s.phase = d2::ShowPhase::PreShow;
        if (k == d3::Situation19::Speech) s.speech = true;
        auto p = dirAll.preview(s, sig, taste, op, now, 0.5, 0.5);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        CHECK(pathOvershoot(p.transition) <= 1e-9);
        now += 2000;
    }
    std::string report = coverageReport5();
    for (const char* needle : {"candidates:", "spatial:", "transition5:",
                               "rehearsal:", "pipeline:"})
        CHECK(report.find(needle) != std::string::npos);
    dir.reset();
    CHECK(dir.director4().session().journal().empty());
    // Determinism + perf smoke.
    Director5 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste, op,
                         5000, 0.4, 0.4);
    auto rB = dB.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste, op,
                         5000, 0.4, 0.4);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes && rA.chosenKind == rB.chosenKind);
    Director5 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 2000; ++i)
        dirPerf.preview(perf(d2::Section::Chorus, 0.8, i * 100), sig, taste,
                        op, i * 100, 0.5, 0.5);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director5 perf: 2000 previews in " << ms << " ms\n";
    CHECK(ms < 15000);  // generous: parallel agent builds on this VM
}

int main() {
    testCandidates();
    testSpatial();
    testTransition();
    testRehearsal();
    testPipeline();
    std::cout << "director5: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
