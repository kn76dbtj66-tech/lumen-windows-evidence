// LUMEN director4 tests: show arc, phrase timing, cumulative exposure,
// degradation ladder, autonomy/teach/undo, composed pipeline.
// Demo/virtual only — intents are data, nothing is output.
// Build: g++ -std=c++20 -Iinclude src/director2/*.cpp src/director3/*.cpp
//        src/director4/*.cpp tests/director4/main.cpp -o /tmp/director4_tests
#include "lumen/director4/director4.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::director4;
namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
static bool has(const std::vector<std::string>& v, const std::string& code) {
    return d2::containsCode(v, code);
}
static d2::Intent look(double intensity, double hue = 0.6, double strobe = 0,
                       d2::Movement mv = d2::Movement::BeatPulse) {
    d2::Intent in;
    in.paletteHues = {hue};
    in.intensity = intensity;
    in.saturation = 0.8;
    in.movement = mv;
    in.movementSpeed = 0.6;
    in.movementAmplitude = 0.5;
    in.strobeHz = strobe;
    in.confidence = 0.9;
    in.zoneWeights[d2::kZoneAudience] = 0.4;
    in.zoneWeights[d2::kZoneHouse] = 0.1;
    in.zoneWeights[d2::kZoneFront] = 0.8;
    return in;
}
static d2::Situation perf(d2::Section sec, double conf = 0.9,
                          double energy = 0.8, std::int64_t atMs = 10000) {
    d2::Situation s;
    s.section = sec; s.sectionConfidence = conf; s.energy = energy;
    s.silence = false; s.bpm = 120; s.beatPhase = 0.5; s.barPhase = 0.5;
    s.hazeAvailable = true; s.atMs = atMs;
    s.venue = d2::VenueKind::Concert;
    return s;
}

static void testArc() {
    ArcConfig cfg;
    CHECK(cfg.valid());
    cfg.peakReserve = 0.9; CHECK(!cfg.valid());
    cfg = ArcConfig{}; cfg.noveltyWindow = 0; CHECK(!cfg.valid());
    cfg = ArcConfig{}; cfg.fatigueTauSec = std::numeric_limits<double>::quiet_NaN();
    CHECK(!cfg.valid());
    for (SongRole r : {SongRole::Opener, SongRole::Standard, SongRole::Ballad,
                       SongRole::Anthem, SongRole::Closer, SongRole::EncoreSong,
                       SongRole::Interlude}) {
        auto p = parseSongRole(toString(r));
        CHECK(p.has_value() && *p == r);
    }
    CHECK(!parseSongRole("headliner").has_value());

    ShowArc arc;
    CHECK(arc.historySize() == 0);
    CHECK(near(arc.novelty(look(0.8), d3::Situation19::Chorus), 1.0));
    CHECK(near(arc.fatigue(1000), 0.0));
    // House/speech/emergency never arc-dimmed.
    for (auto k : {d3::Situation19::PreShow, d3::Situation19::Speech,
                   d3::Situation19::Applause, d3::Situation19::Emergency,
                   d3::Situation19::Intermission})
        CHECK(near(arc.ceilingFactor(k, 0, 0.0, 0.0), 1.0));
    // Peak reserve early in show, gone later; Drop may spend it.
    double early = arc.ceilingFactor(d3::Situation19::Chorus, 0, -1, 0.0);
    double late = arc.ceilingFactor(d3::Situation19::Chorus, 0, -1, 0.9);
    CHECK(early < late && near(late, 1.0));
    CHECK(arc.ceilingFactor(d3::Situation19::Drop, 0, -1, 0.0) > early);
    // Unknown progress: no reserve invented.
    CHECK(near(arc.ceilingFactor(d3::Situation19::Chorus, 0), 1.0));
    // Phases.
    CHECK(arc.phase(d3::Situation19::PreShow) == ArcPhase::House);
    CHECK(arc.phase(d3::Situation19::Drop) == ArcPhase::Peak);
    CHECK(arc.phase(d3::Situation19::Verse, -1, 0.05) == ArcPhase::Opening);
    CHECK(arc.phase(d3::Situation19::Verse, -1, 0.97) == ArcPhase::Closing);
    CHECK(arc.phase(d3::Situation19::Encore, -1, 0.97) == ArcPhase::Peak);

    // Fatigue builds with repeated peaks and decays with time.
    for (int i = 0; i < 8; ++i)
        arc.noteLook(d3::Situation19::Chorus, look(0.95, 0.6), 1000 + i * 1000);
    CHECK(arc.historySize() == 8);
    CHECK(arc.peakCount() == 8);
    double tired = arc.fatigue(9000);
    CHECK(tired > 0.5);
    CHECK(arc.fatigue(9000 + 600000) < tired * 0.2);  // rested after 10 min
    CHECK(arc.ceilingFactor(d3::Situation19::Chorus, 9000) < 1.0);
    // Repetition: same look again is not novel; different hue/kind is.
    double repeat = arc.novelty(look(0.95, 0.6), d3::Situation19::Chorus);
    double fresh = arc.novelty(look(0.6, 0.1, 0, d2::Movement::SlowSweep),
                               d3::Situation19::Bridge);
    CHECK(repeat < 0.35);
    CHECK(fresh > repeat + 0.3);
    // applyArc only tightens + rotates repeated palette (no strobe).
    auto g = arc.applyArc(look(0.95, 0.6), d3::Situation19::Chorus, 9000);
    CHECK(g.intent.intensity < 0.95);
    CHECK(g.intent.movementSpeed <= 0.6);
    CHECK(has(g.codes, "arc:repetition_penalty"));
    CHECK(has(g.codes, "arc:palette_rotated"));
    CHECK(d2::hueDistance(g.intent.paletteHues[0], 0.6) > 0.2);
    CHECK(d2::hueDistance(g.intent.paletteHues[0], 0.0) >= 0.06);  // not red
    // No rotation while strobing.
    auto gs = arc.applyArc(look(0.95, 0.6, 2.0), d3::Situation19::Drop, 9000);
    CHECK(near(gs.intent.paletteHues[0], 0.6));
    CHECK(gs.intent.strobeHz <= 2.0);
    // Emergency + blackout untouched.
    d2::Intent em = look(1.0); em.zoneWeights[d2::kZoneHouse] = 1.0;
    auto ge = arc.applyArc(em, d3::Situation19::Emergency, 9000);
    CHECK(near(ge.intent.intensity, 1.0) && ge.codes.empty());
    d2::Intent black = look(0); black.zoneWeights.clear();
    black.zoneWeights[d2::kZoneHouse] = 0;
    auto gb = arc.applyArc(black, d3::Situation19::Chorus, 9000);
    CHECK(near(gb.intent.intensity, 0.0) && gb.codes.empty());
    // Emergency not recorded; rewind clamped.
    arc.noteLook(d3::Situation19::Emergency, em, 20000);
    CHECK(arc.historySize() == 8);
    arc.noteLook(d3::Situation19::Verse, look(0.4), 500);  // rewind
    CHECK(arc.historySize() == 9);
    arc.reset();
    CHECK(arc.historySize() == 0 && near(arc.fatigue(0), 0.0));
    // Ballad/interlude roles reserve more.
    ShowArc arc2;
    arc2.noteSongStart(SongRole::Ballad, 0);
    CHECK(arc2.songRole() == SongRole::Ballad);
    CHECK(arc2.ceilingFactor(d3::Situation19::Chorus, 0) < 1.0);
}

static void testSetlist() {
    std::vector<SongSlot> good = {
        {"Open", SongRole::Opener, 240, 0.8},
        {"Two", SongRole::Standard, 220, 0.6},
        {"Slow", SongRole::Ballad, 260, 0.3},
        {"Big", SongRole::Anthem, 250, 0.9},
        {"Break", SongRole::Interlude, 120, 0.1},
        {"Close", SongRole::Closer, 240, 0.85},
        {"Encore", SongRole::EncoreSong, 260, 0.95}};
    auto plan = planSetlist(good);
    CHECK(plan.ok());
    CHECK(plan.peakBudget.size() == good.size());
    double sum = 0; for (double b : plan.peakBudget) sum += b;
    CHECK(near(sum, 1.0, 1e-9));
    CHECK(plan.peakSongs == 2);
    CHECK(plan.peakBudget[6] > plan.peakBudget[2]);  // encore > ballad
    CHECK(near(plan.totalSec, 1590));
    CHECK(planSetlist({}).ok() == false);
    auto bad = planSetlist({{"E", SongRole::EncoreSong, 200, 0.9},
                            {"X", SongRole::Standard, 200, 0.5}});
    CHECK(!bad.ok());
    CHECK(has(bad.issues, "error:encore_not_last:0"));
    auto anthems = planSetlist({{"A", SongRole::Anthem, 200, 0.9},
                                {"B", SongRole::Anthem, 200, 0.9},
                                {"C", SongRole::Anthem, 200, 0.9}});
    CHECK(has(anthems.issues, "warning:three_anthems_in_a_row:2"));
    std::vector<SongSlot> longShow;
    for (int i = 0; i < 24; ++i)
        longShow.push_back({"S" + std::to_string(i), SongRole::Standard, 300, 0.6});
    auto lp = planSetlist(longShow);
    CHECK(has(lp.issues, "warning:long_show_no_break"));
    CHECK(has(lp.issues, "warning:no_peak_song"));
    auto dup = planSetlist({{"Same", SongRole::Opener, 200, 0.8},
                            {"Same", SongRole::Closer, 200, 0.8}});
    CHECK(has(dup.issues, "warning:duplicate_title:Same"));
    SongSlot invalid{"", SongRole::Standard, -5, 2.0};
    CHECK(!invalid.valid());
}

static void testPhrase() {
    MusicalClock clock;
    clock.bpm = 120; clock.beatPhase = 0.5; clock.barPhase = 0.5;
    clock.beatsPerBar = 4; clock.barsPerPhrase = 4; clock.barInPhrase = 1;
    CHECK(clock.valid() && clock.hasTempo());
    CHECK(near(clock.secPerBeat(), 0.5));
    CHECK(near(clock.secPerBar(), 2.0));
    CHECK(near(clock.secPerPhrase(), 8.0));
    CHECK(near(clock.secToNextBeat(), 0.25));
    CHECK(near(clock.secToNextBar(), 1.0));
    CHECK(near(clock.secToNextPhrase(), 5.0));  // 1s + 2 bars
    CHECK(near(clock.secToNextDoublePhrase(), 13.0));
    MusicalClock onGrid = clock;
    onGrid.beatPhase = 0; onGrid.barPhase = 0; onGrid.barInPhrase = 0;
    CHECK(near(onGrid.secToNextBeat(), 0));
    CHECK(near(onGrid.secToNextPhrase(), 0));
    MusicalClock noTempo;  // bpm 0
    CHECK(noTempo.valid() && !noTempo.hasTempo());
    CHECK(noTempo.secToNextBar() < 0);
    MusicalClock badClock = clock; badClock.bpm = 1000;
    CHECK(!badClock.valid());
    for (Quantize q : {Quantize::Immediate, Quantize::NextBeat, Quantize::NextBar,
                       Quantize::NextPhrase, Quantize::NextDoublePhrase}) {
        auto p = parseQuantize(toString(q));
        CHECK(p.has_value() && *p == q);
    }
    CHECK(!parseQuantize("next_chorus").has_value());

    auto t = planQuantized(clock, Quantize::NextBar, d3::Situation19::Chorus, 10000);
    CHECK(t.effective == Quantize::NextBar);
    CHECK(t.fireAtMs == 11000);
    CHECK(has(t.codes, "phrase:quantized_next_bar"));
    // Safety kinds fire now regardless of quantisation.
    for (auto k : {d3::Situation19::Emergency, d3::Situation19::PreShow,
                   d3::Situation19::Speech, d3::Situation19::Intermission}) {
        auto s = planQuantized(clock, Quantize::NextPhrase, k, 10000);
        CHECK(s.fireAtMs == 10000 && s.effective == Quantize::Immediate);
    }
    // No tempo: immediate + code, never a guessed wait.
    auto nt = planQuantized(noTempo, Quantize::NextBar, d3::Situation19::Chorus, 5000);
    CHECK(nt.fireAtMs == 5000 && has(nt.codes, "phrase:no_tempo_fallback"));
    // Max wait downgrades double-phrase (13s) under an 8s cap.
    auto mw = planQuantized(clock, Quantize::NextDoublePhrase,
                            d3::Situation19::Chorus, 0);
    CHECK(mw.waitSec <= 8.0 && mw.effective == Quantize::NextPhrase);
    CHECK(has(mw.codes, "phrase:max_wait_downgrade"));
    PhraseConfig pcfg; CHECK(pcfg.valid());
    pcfg.maxWaitSec = -1; CHECK(!pcfg.valid());
    auto cd = countdownTo(clock, 10000, 12000);
    CHECK(near(cd.sec, 2.0) && near(cd.beats, 4.0) && near(cd.bars, 1.0));
    CHECK(countdownTo(noTempo, 0, 2000).beats < 0);

    // Anticipation: Drop in 10s at 120bpm -> lands on phrase boundary.
    Prediction pred{d3::Situation19::Drop, 10.0, 0.9};
    CHECK(pred.valid());
    auto ap = planAnticipation(clock, pred, 1.0, 0);
    CHECK(ap.preArm);
    CHECK(ap.quantize == Quantize::NextPhrase);
    CHECK(ap.transitionAtMs >= 9000);       // fade into boundary >= ETA- fade
    CHECK(ap.preArmAtMs < ap.transitionAtMs);
    Prediction low{d3::Situation19::Drop, 10.0, 0.2};
    CHECK(!planAnticipation(clock, low, 1.0, 0).preArm);
    Prediction em{d3::Situation19::Emergency, 5.0, 0.99};
    auto ape = planAnticipation(clock, em, 1.0, 0);
    CHECK(!ape.preArm && has(ape.codes, "phrase:emergency_never_predicted"));
    Prediction noEta{d3::Situation19::Chorus, -1, 0.9};
    CHECK(!planAnticipation(clock, noEta, 1.0, 0).preArm);
    Prediction soon{d3::Situation19::Verse, 0.2, 0.9};
    auto aps = planAnticipation(clock, soon, 2.0, 1000);
    CHECK(aps.preArm && aps.transitionAtMs == 1000);  // late: start now
    CHECK(has(aps.codes, "phrase:anticipation_late"));

    // Tempo tracker: outliers rejected, repeated jump accepted.
    TempoTracker tt;
    CHECK(!tt.hasTempo() && tt.stale(0));
    CHECK(tt.update(120, 0));
    CHECK(tt.update(121, 500));
    CHECK(!tt.update(60, 1000));       // half-time error rejected
    CHECK(tt.bpm() > 110);
    CHECK(!tt.update(61, 1500));
    CHECK(tt.update(60, 2000));        // third consistent: real change
    CHECK(near(tt.bpm(), 60, 1.0));
    CHECK(tt.accepted() >= 3 && tt.rejected() == 2);
    CHECK(!tt.update(std::numeric_limits<double>::quiet_NaN(), 2500));
    CHECK(tt.stability() >= 0 && tt.stability() <= 1);
    CHECK(tt.stale(20000));
    tt.reset();
    CHECK(!tt.hasTempo() && tt.accepted() == 0);
}

static void testExposure() {
    ExposureConfig cfg;
    CHECK(cfg.valid());
    cfg.strobeBudgetSec = 0; CHECK(!cfg.valid());
    ExposureLedger led;
    CHECK(near(led.headroom(0), 1.0));
    led.noteGranted(look(0.9, 0.6, 2.0), d3::Situation19::Drop, 10, 10000);
    auto tot = led.windowTotals(10000);
    CHECK(near(tot.strobeSec, 10));
    CHECK(near(tot.highIntensitySec, 10));
    CHECK(tot.dose > 10);
    CHECK(near(tot.audienceWeightedSec, 10 * 0.9 * 0.4));
    CHECK(led.headroom(10000) < 1.0);
    // Emergency / invalid durations contribute nothing.
    led.noteGranted(look(1.0), d3::Situation19::Emergency, 60, 20000);
    led.noteGranted(look(0.9), d3::Situation19::Chorus, -5, 20000);
    led.noteGranted(look(0.9), d3::Situation19::Chorus,
                    std::numeric_limits<double>::quiet_NaN(), 20000);
    CHECK(near(led.showTotals().heldSec, 10));
    // Rolling window expires.
    CHECK(near(led.windowTotals(10000 + 700000).heldSec, 0));
    CHECK(near(led.headroom(10000 + 700000), 1.0));

    // Exhaust strobe budget (20s) -> strobe cut, movement downgraded.
    ExposureLedger led2;
    led2.noteGranted(look(0.9, 0.6, 3.0), d3::Situation19::Drop, 25, 1000);
    auto g = led2.applyExposure(look(0.9, 0.6, 3.0, d2::Movement::StrobeBurst),
                                d3::Situation19::Drop, 1000);
    CHECK(near(g.intent.strobeHz, 0));
    CHECK(g.intent.movement == d2::Movement::BeatPulse);
    CHECK(has(g.codes, "exposure:strobe_budget_exhausted"));
    CHECK(led2.restRecommended(1000));
    CHECK(led2.suggestedRestSec(1000) > 0);
    // Near budget scales strobe down but not to zero.
    ExposureLedger led3;
    led3.noteGranted(look(0.5, 0.6, 2.0), d3::Situation19::Chorus, 17, 1000);
    auto gn = led3.applyExposure(look(0.5, 0.6, 2.0), d3::Situation19::Chorus, 1000);
    CHECK(gn.intent.strobeHz > 0 && gn.intent.strobeHz < 2.0);
    CHECK(has(gn.codes, "exposure:strobe_budget_near"));
    // High-intensity budget exhausted caps intensity at 0.7.
    ExposureLedger led4;
    led4.noteGranted(look(0.95), d3::Situation19::Chorus, 400, 1000);
    auto gh = led4.applyExposure(look(0.95), d3::Situation19::Chorus, 1000);
    CHECK(gh.intent.intensity <= 0.7 + 1e-9);
    // Emergency passes through; blackout held; never raises anything.
    auto ge = led2.applyExposure(look(1.0, 0.6, 0), d3::Situation19::Emergency, 1000);
    CHECK(near(ge.intent.intensity, 1.0) && ge.codes.empty());
    d2::Intent black = look(0); black.zoneWeights[d2::kZoneAudience] = 0;
    black.zoneWeights[d2::kZoneHouse] = 0; black.zoneWeights[d2::kZoneFront] = 0;
    auto gb = led2.applyExposure(black, d3::Situation19::Chorus, 1000);
    CHECK(near(gb.intent.intensity, 0) && gb.codes.empty());
    led2.reset();
    CHECK(near(led2.headroom(1000), 1.0));
}

static void testDegradation() {
    CHECK(degradationFor(0, 0.9) == Degradation::Full);
    CHECK(degradationFor(2000, 0.9) == Degradation::Degraded);
    CHECK(degradationFor(5000, 0.9) == Degradation::Conservative);
    CHECK(degradationFor(20000, 0.9) == Degradation::HouseHold);
    CHECK(degradationFor(0, 0.2) == Degradation::Conservative);
    CHECK(degradationFor(0, 0.05) == Degradation::HouseHold);
    CHECK(degradationFor(0, 0.9, true) == Degradation::Emergency);
    CHECK(degradationFor(0, 0.9, false, true) == Degradation::Degraded);
    CHECK(degradationCeilingFactor(Degradation::Full) == 1.0);
    CHECK(degradationCeilingFactor(Degradation::HouseHold) <
          degradationCeilingFactor(Degradation::Conservative));
    auto g = applyDegradation(look(0.9, 0.6, 2.0, d2::Movement::FastChase),
                              Degradation::HouseHold);
    CHECK(g.intent.intensity < 0.35);
    CHECK(near(g.intent.strobeHz, 0));
    CHECK(g.intent.movement == d2::Movement::SlowSweep);
    CHECK(g.intent.zoneWeights[d2::kZoneHouse] >= 0.4);
    CHECK(g.intent.zoneWeights[d2::kZoneAudience] <= 0.2);
    // Blackout: no house floor resurrection.
    auto gb = applyDegradation(look(0.9), Degradation::HouseHold, true);
    CHECK(gb.codes.empty() && near(gb.intent.intensity, 0.9));
    auto gf = applyDegradation(look(0.9), Degradation::Full);
    CHECK(gf.codes.empty() && near(gf.intent.intensity, 0.9));
    // Recovery ramp.
    RecoveryRamp ramp(4.0);
    CHECK(near(ramp.factor(0), 1.0));
    ramp.noteLoss(0);
    CHECK(near(ramp.factor(1000), 0.35));
    ramp.noteSignal(2000);
    CHECK(ramp.recovering(3000));
    CHECK(ramp.factor(3000) > 0.35 && ramp.factor(3000) < 1.0);
    CHECK(near(ramp.factor(6000), 1.0));
    CHECK(!ramp.recovering(6000));
    ramp.reset();
    CHECK(near(ramp.factor(0), 1.0));
}

static void testAutonomy() {
    AutonomyConfig cfg;
    CHECK(cfg.valid());
    cfg.autoMinConfidence = 2; CHECK(!cfg.valid());
    for (AutonomyLevel l : {AutonomyLevel::Off, AutonomyLevel::Advisory,
                            AutonomyLevel::Assisted, AutonomyLevel::Auto}) {
        auto p = parseAutonomyLevel(toString(l));
        CHECK(p.has_value() && *p == l);
    }
    CHECK(!parseAutonomyLevel("yolo").has_value());

    DirectorSession s;
    CHECK(s.level() == AutonomyLevel::Advisory);  // safe default
    auto d1 = s.propose(look(0.8), d3::Situation19::Chorus, 0.9, 1000);
    CHECK(d1.outcome == DecisionOutcome::Proposed && !d1.granted());
    CHECK(!s.currentLook().has_value());
    CHECK(has(s.whyNot(look(0.8), d3::Situation19::Chorus, 0.9),
              "autonomy:advisory_only"));
    // Emergency grants even Off + takeover + blackout.
    s.setLevel(AutonomyLevel::Off);
    auto dOff = s.propose(look(0.8), d3::Situation19::Chorus, 0.9, 2000);
    CHECK(dOff.outcome == DecisionOutcome::BlockedOff);
    s.takeover();
    auto dEm = s.propose(look(1.0), d3::Situation19::Emergency, 1.0, 3000, true);
    CHECK(dEm.outcome == DecisionOutcome::EmergencyGranted && dEm.granted());
    CHECK(s.currentLook().has_value());
    CHECK(!s.veto(dEm.id, 3100));  // emergency cannot be vetoed
    s.handback();
    // Blackout holds non-emergency.
    s.setLevel(AutonomyLevel::Auto);
    auto dBl = s.propose(look(0.8), d3::Situation19::Chorus, 0.9, 4000, true);
    CHECK(dBl.outcome == DecisionOutcome::HeldBlackout);
    // Auto: confidence gate.
    auto dLow = s.propose(look(0.8), d3::Situation19::Chorus, 0.3, 5000);
    CHECK(dLow.outcome == DecisionOutcome::NeedsConfirm);
    CHECK(s.confirm(dLow.id, 5500));
    CHECK(s.decision(dLow.id)->outcome == DecisionOutcome::GrantedVirtual);
    CHECK(!s.confirm(dLow.id, 5600));  // already granted
    auto dAuto = s.propose(look(0.85, 0.62), d3::Situation19::Chorus, 0.9, 6000);
    CHECK(dAuto.granted());
    // Veto of granted reverts to previous look; redo restores.
    auto before = s.currentLook();
    CHECK(before.has_value() && near(before->intensity, 0.85));
    CHECK(s.veto(dAuto.id, 6500));
    CHECK(s.currentLook().has_value() &&
          near(s.currentLook()->intensity, 0.8));
    CHECK(s.canRedo());
    auto redone = s.redo();
    CHECK(redone.has_value() && near(redone->intensity, 0.85));
    // Undo stack.
    CHECK(s.canUndo());
    auto undone = s.undo();
    CHECK(undone.has_value());
    // Expired confirm/veto refused.
    auto dExp = s.propose(look(0.7), d3::Situation19::Verse, 0.2, 10000);
    CHECK(dExp.outcome == DecisionOutcome::NeedsConfirm);
    CHECK(!s.confirm(dExp.id, 10000 + 60000));
    CHECK(!s.veto(99999, 10000));
    // Assisted: first look + strobe + big change need confirm, small grants.
    DirectorSession a;
    a.setLevel(AutonomyLevel::Assisted);
    auto a1 = a.propose(look(0.7), d3::Situation19::Verse, 0.9, 0);
    CHECK(a1.outcome == DecisionOutcome::NeedsConfirm);
    CHECK(a.confirm(a1.id, 100));
    auto a2 = a.propose(look(0.72, 0.61), d3::Situation19::Verse, 0.9, 1000);
    CHECK(a2.granted());
    auto a3 = a.propose(look(0.72, 0.61, 2.0), d3::Situation19::Chorus, 0.9, 2000);
    CHECK(a3.outcome == DecisionOutcome::NeedsConfirm);
    CHECK(has(a3.codes, "autonomy:assisted_strobe_confirm"));
    auto a4 = a.propose(look(0.2, 0.05, 0, d2::Movement::Static),
                        d3::Situation19::Breakdown, 0.9, 3000);
    CHECK(a4.outcome == DecisionOutcome::NeedsConfirm);
    // Takeover drops Auto to advisory.
    DirectorSession t;
    t.setLevel(AutonomyLevel::Auto);
    t.takeover();
    CHECK(t.effectiveLevel() == AutonomyLevel::Advisory);
    CHECK(t.propose(look(0.8), d3::Situation19::Chorus, 0.95, 0).outcome ==
          DecisionOutcome::Proposed);
    t.handback();
    CHECK(t.propose(look(0.8), d3::Situation19::Chorus, 0.95, 1000).granted());
    // Journal + explain.
    CHECK(t.journal().size() == 2);
    CHECK(t.explainDecision(1).find("proposed") != std::string::npos);
    CHECK(t.explainDecision(4242).find("unknown") != std::string::npos);

    // Teach: bounded adaptation, strobe permission only removed.
    DirectorSession teach;
    d2::TasteProfile base;
    for (int i = 0; i < 200; ++i)
        teach.teach(-1, d3::Situation19::Drop, look(0.95, 0.6, 3.0));
    auto adapt = teach.adaptation();
    CHECK(adapt.intensityScale >= 0.5 && adapt.intensityScale < 1.0);
    CHECK(adapt.strobeAffinity <= -0.6);
    auto adapted = teach.adaptedTaste(base);
    CHECK(!adapted.strobeAllowed);
    CHECK(adapted.intensityScale >= 0.2 && adapted.intensityScale <= 1.5);
    DirectorSession teach2;
    for (int i = 0; i < 200; ++i)
        teach2.teach(+1, d3::Situation19::Chorus, look(0.95));
    CHECK(teach2.adaptation().intensityScale <= 1.25);
    CHECK(teach2.adaptedTaste(base).strobeAllowed);  // never forced on/off wrongly
    teach2.teach(0, d3::Situation19::Chorus, look(0.9));
    CHECK(teach2.adaptation().feedbackCount == 200);
    // Calibration: no evidence = raw; vetoes pull confidence down.
    DirectorSession cal;
    CHECK(near(cal.acceptanceRate(), 0.5));
    CHECK(near(cal.calibratedConfidence(0.9), 0.9));
    cal.setLevel(AutonomyLevel::Auto);
    for (int i = 0; i < 10; ++i) {
        auto d = cal.propose(look(0.8), d3::Situation19::Chorus, 0.2, i * 1000);
        cal.veto(d.id, i * 1000 + 100);
    }
    CHECK(cal.acceptanceRate() < 0.3);
    CHECK(cal.calibratedConfidence(0.9) < 0.9);
    cal.reset();
    CHECK(cal.journal().empty() && near(cal.acceptanceRate(), 0.5));
}

static void testPipeline() {
    Director4Config cfg;
    CHECK(cfg.valid());
    cfg.quantize = Quantize::NextBar;
    cfg.initialLevel = AutonomyLevel::Auto;
    Director4 dir(cfg);
    d2::TasteProfile taste;
    d2::OperatorState op;
    d3::Signals3 sig;
    // Chorus preview: granted virtual, tighten-only vs director3.
    auto p = dir.preview(perf(d2::Section::Chorus, 0.9, 0.85, 10000), sig,
                         taste, op, 10000, 0.5, 0.5);
    CHECK(p.base.kind == d3::Situation19::Chorus);
    CHECK(p.grantedVirtual());
    CHECK(p.finalIntent.intensity <= p.base.guarded.intent.intensity + 1e-9);
    CHECK(p.finalIntent.strobeHz <= p.base.guarded.intent.strobeHz + 1e-9);
    CHECK(p.finalIntent.movementSpeed <=
          p.base.guarded.intent.movementSpeed + 1e-9);
    CHECK(p.timing.effective == Quantize::NextBar);
    CHECK(p.timing.fireAtMs > 10000);  // barPhase 0.5 @120bpm -> +1s
    CHECK(p.explanation.find("Virtual") != std::string::npos);
    CHECK(dir.session().journal().size() == 1);
    CHECK(dir.arc().historySize() == 1);
    // Early-show reserve dims the same chorus.
    Director4 dirEarly(cfg);
    auto pe = dirEarly.preview(perf(d2::Section::Chorus, 0.9, 0.85, 10000),
                               sig, taste, op, 10000, 0.5, 0.0);
    CHECK(pe.arcFactor < 1.0);
    CHECK(pe.finalIntent.intensity <= p.finalIntent.intensity + 1e-9);
    // Advisory default: proposed, arc history not polluted.
    Director4 dirAdv;
    auto pa = dirAdv.preview(perf(d2::Section::Chorus), sig, taste, op, 10000);
    CHECK(pa.decision.outcome == DecisionOutcome::Proposed);
    CHECK(dirAdv.arc().historySize() == 0);
    // Blackout held through the whole pipeline.
    d2::OperatorState blackOp; blackOp.blackout = true;
    auto pb = dir.preview(perf(d2::Section::Drop, 0.95, 0.95, 20000), sig,
                          taste, blackOp, 20000);
    CHECK(near(pb.finalIntent.intensity, 0.0));
    CHECK(near(pb.finalIntent.strobeHz, 0.0));
    CHECK(pb.decision.outcome == DecisionOutcome::HeldBlackout);
    // Emergency: house full, immediate, granted even in Advisory+blackout.
    d2::Situation em = perf(d2::Section::Chorus, 0.9, 0.9, 30000);
    em.emergency = true;
    auto pem = dirAdv.preview(em, sig, taste, blackOp, 30000);
    CHECK(pem.base.kind == d3::Situation19::Emergency);
    CHECK(pem.decision.outcome == DecisionOutcome::EmergencyGranted);
    CHECK(pem.timing.fireAtMs == 30000);
    CHECK(pem.finalIntent.zoneWeights[d2::kZoneHouse] >= 0.99);
    // Stale input degrades; fresh input recovers via ramp.
    Director4 dirStale(cfg);
    auto ps = dirStale.preview(perf(d2::Section::Chorus, 0.9, 0.85, 0), sig,
                               taste, op, 20000);
    CHECK(ps.degradation == Degradation::HouseHold);
    CHECK(near(ps.finalIntent.strobeHz, 0.0));
    CHECK(ps.finalIntent.zoneWeights[d2::kZoneHouse] >= 0.4);
    auto pr = dirStale.preview(perf(d2::Section::Chorus, 0.9, 0.85, 21000),
                               sig, taste, op, 21000);
    CHECK(pr.degradation == Degradation::Full);
    CHECK(has(pr.codes, "degradation:recovery_ramp"));
    CHECK(pr.finalIntent.intensity <= pr.base.guarded.intent.intensity + 1e-9);
    // Exposure integration across ticks: held drop eats strobe budget.
    Director4 dirExp(cfg);
    dirExp.preview(perf(d2::Section::Drop, 0.95, 0.95, 0), sig, taste, op, 0);
    auto px = dirExp.preview(perf(d2::Section::Drop, 0.95, 0.95, 30000), sig,
                             taste, op, 30000);
    CHECK(px.exposureHeadroom < 1.0);
    // Anticipation through the composed object.
    Prediction pred{d3::Situation19::Drop, 8.0, 0.9};
    CHECK(dir.anticipate(pred, 1.0, 40000).preArm);
    // All 19 situations through the pipeline: tighten-only invariant.
    Director4 dirAll(cfg);
    std::int64_t now = 100000;
    for (d3::Situation19 k : d3::allSituations()) {
        d2::Situation s = perf(d2::Section::Chorus, 0.9, 0.8, now);
        // Drive classification via phase/flags where needed; the
        // invariant must hold whatever kind the classifier picks.
        if (k == d3::Situation19::Emergency) s.emergency = true;
        if (k == d3::Situation19::PreShow) s.phase = d2::ShowPhase::PreShow;
        if (k == d3::Situation19::Speech) s.speech = true;
        auto pv = dirAll.preview(s, sig, taste, op, now, 0.5, 0.5);
        CHECK(pv.finalIntent.intensity <=
              pv.base.guarded.intent.intensity + 1e-9);
        CHECK(pv.finalIntent.strobeHz <=
              pv.base.guarded.intent.strobeHz + 1e-9);
        CHECK(pv.finalIntent.valid());
        now += 2000;
    }
    // Coverage report mentions every stage + all 19 situations.
    std::string report = coverageReport4();
    for (const char* needle : {"arc:", "phrase:", "exposure:", "autonomy:",
                               "degradation:", "emergency", "applause", "solo"})
        CHECK(report.find(needle) != std::string::npos);
    dir.reset();
    CHECK(dir.session().journal().empty());
    CHECK(dir.session().level() == AutonomyLevel::Auto);  // level kept
    // Determinism: same inputs, same final intent.
    Director4 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.9, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4);
    auto rB = dB.preview(perf(d2::Section::Build, 0.9, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes);
    // Perf smoke: 2000 previews well under a frame budget each.
    Director4 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 2000; ++i)
        dirPerf.preview(perf(d2::Section::Chorus, 0.9, 0.8, i * 100), sig,
                        taste, op, i * 100, 0.5, 0.5);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director4 perf: 2000 previews in " << ms << " ms\n";
    // Generous bound: this VM runs many parallel agent builds, so the
    // gate only catches pathological (super-linear) regressions.
    CHECK(ms < 15000);
}

int main() {
    testArc();
    testSetlist();
    testPhrase();
    testExposure();
    testDegradation();
    testAutonomy();
    testPipeline();
    std::cout << "director4: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
