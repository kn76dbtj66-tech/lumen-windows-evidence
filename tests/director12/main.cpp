// LUMEN director12 tests: spill, crowd, sfx, glare, composed
// pipeline. Demo/virtual only — intents are data, no effect is
// fired or controlled.
// Build: g++ -std=c++20 -Iinclude src/director2/*.cpp src/director3/*.cpp
//        src/director4/*.cpp src/director5/*.cpp src/director6/*.cpp
//        src/director7/*.cpp src/director8/*.cpp src/director9/*.cpp
//        src/director10/*.cpp src/director11/*.cpp src/director12/*.cpp
//        tests/director12/main.cpp -o /tmp/director12_tests
#include "lumen/director12/director12.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::director12;
namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d4 = lumen::director4;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
namespace d11 = lumen::director11;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
static bool has(const std::vector<std::string>& v, const std::string& c) {
    return d2::containsCode(v, c);
}
static d2::Intent look(double intensity, double strobe = 0) {
    d2::Intent in;
    in.paletteHues = {0.6};
    in.intensity = intensity; in.saturation = 0.9; in.contrast = 0.85;
    in.movement = strobe > 0 ? d2::Movement::StrobeBurst
                             : d2::Movement::BeatPulse;
    in.movementSpeed = 0.8; in.movementAmplitude = 0.75;
    in.strobeHz = strobe; in.confidence = 0.9; in.beamSpread = 0.9;
    in.transition = d2::Transition::Fade; in.transitionSec = 0.5;
    in.zoneWeights[d2::kZoneFront] = 0.9;
    in.zoneWeights[d2::kZoneOverhead] = 0.8;
    in.zoneWeights[d2::kZoneBack] = 0.7;
    in.zoneWeights[d2::kZoneAudience] = 0.6;
    in.zoneWeights[d2::kZoneHouse] = 0.1;
    return in;
}
static void checkTightenOnly(const d2::Intent& base,
                             const d2::Intent& out) {
    CHECK(out.intensity <= base.intensity + 1e-9);
    CHECK(out.strobeHz <= base.strobeHz + 1e-9);
    CHECK(out.movementSpeed <= base.movementSpeed + 1e-9);
    CHECK(out.movementAmplitude <= base.movementAmplitude + 1e-9);
    CHECK(out.saturation <= base.saturation + 1e-9);
    CHECK(out.contrast <= base.contrast + 1e-9);
    CHECK(out.beamSpread <= base.beamSpread + 1e-9);
    CHECK(out.transitionSec <= base.transitionSec + 1e-9);
    for (const auto& [id, w] : out.zoneWeights) {
        auto it = base.zoneWeights.find(id);
        if (it != base.zoneWeights.end()) CHECK(w <= it->second + 1e-9);
    }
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
static const double kNaN = std::numeric_limits<double>::quiet_NaN();

static void testSpill() {
    SpillConfig cfg; CHECK(cfg.valid());
    cfg.farM = cfg.nearM; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.1; CHECK(!cfg.valid());
    cfg = {}; cfg.zoneCapNear = 2; CHECK(!cfg.valid());
    cfg = {};
    CHECK(parseReceptorKind("hospital") == ReceptorKind::Hospital);
    CHECK(!parseReceptorKind("castle"));
    for (ReceptorKind r : {ReceptorKind::Unknown, ReceptorKind::Residence,
                           ReceptorKind::Hospital,
                           ReceptorKind::NatureReserve, ReceptorKind::Road})
        CHECK(parseReceptorKind(toString(r)) == r);

    SpillGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "spill:receptor_unknown"));
    // Kind alone is not a measurement.
    SpillInput kindOnly; kindOnly.kind = ReceptorKind::Hospital;
    CHECK(!spillVerdict(kindOnly, cfg).known);
    // NaN / negative channels are unreported, not zero distance.
    SpillInput nanIn; nanIn.receptorDistanceM = kNaN;
    nanIn.upwardFraction = 2.0;  // out of [0,1]: unreported too
    CHECK(!spillVerdict(nanIn, cfg).known);

    // Far receptor: untouched, within budget.
    SpillInput far; far.receptorDistanceM = 1000; far.upwardFraction = 0.2;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, far);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.beamSpread, 0.9));
    CHECK(has(ok.codes, "spill:within_spill_budget"));

    // Proximity ramp is monotonic; hard caps at/below nearM.
    SpillInput mid; mid.receptorDistanceM = 175;  // halfway far->near
    SpillInput nearIn; nearIn.receptorDistanceM = 40;
    auto vMid = spillVerdict(mid, cfg), vNear = spillVerdict(nearIn, cfg);
    CHECK(vMid.near && !vMid.veryNear && near(vMid.proximity, 0.5));
    CHECK(vNear.veryNear && near(vNear.proximity, 1));
    CHECK(vMid.factor > vNear.factor && near(vNear.factor, cfg.factorNear));
    CHECK(near(vNear.zoneCap, cfg.zoneCapNear));
    CHECK(near(vNear.beamCap, cfg.beamCapNear));
    CHECK(near(vNear.strobeCapHz, cfg.strobeCapNearHz));
    // Sensitive kind reads the same distance as closer.
    SpillInput hosp = mid; hosp.kind = ReceptorKind::Hospital;
    CHECK(spillVerdict(hosp, cfg).proximity > vMid.proximity);

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, nearIn);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorNear));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapNearHz));
    CHECK(near(gated.intent.beamSpread, cfg.beamCapNear));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.zoneCapNear));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneBack, 0), cfg.zoneCapNear));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneFront, 0), 0.9));  // inward
    CHECK(has(gated.codes, "spill:beam_narrowed_receptor"));
    CHECK(has(gated.codes, "spill:very_near_labelled"));
    // Speech floor; house never dimmed but strobe cap binds;
    // blackout held; emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, nearIn);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "spill:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, nearIn);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapNearHz));
    CHECK(has(house.codes, "spill:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Drop, nearIn);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(near(bo.intent.strobeHz, cfg.strobeCapNearHz));
    CHECK(has(bo.codes, "spill:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, nearIn);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.veryNear);

    // Sky glow alone (no distance) caps overhead/beam, never dims.
    SpillInput glow; glow.upwardFraction = 0.9;
    auto gl = g.gate(look(0.9), d3::Situation19::Chorus, glow);
    checkTightenOnly(look(0.9), gl.intent);
    CHECK(near(gl.intent.intensity, 0.9));
    CHECK(near(gl.intent.zoneWeight(d2::kZoneOverhead, 0),
               cfg.skyGlowOverheadCap));
    CHECK(near(gl.intent.beamSpread, cfg.skyGlowBeamCap));
    CHECK(has(gl.codes, "spill:beam_narrowed_sky_glow"));

    // Ledger: dt clamp, invalid dt, emergency not counted, peaks.
    SpillGuard ledger;
    ledger.observe(d3::Situation19::Chorus, 10, nearIn);
    ledger.observe(d3::Situation19::Chorus, 5, glow);
    auto st = ledger.observe(d3::Situation19::Emergency, 30, nearIn);
    CHECK(near(st.observedSec, 15) && near(st.veryNearSec, 10));
    CHECK(near(st.skyGlowSec, 5) && near(st.minDistanceM, 40));
    CHECK(has(st.codes, "spill:emergency_not_counted"));
    auto bad = ledger.observe(d3::Situation19::Chorus, kNaN, nearIn);
    CHECK(near(bad.observedSec, 15));
    CHECK(has(bad.codes, "spill:invalid_dt_ignored"));
    auto clamped = ledger.observe(d3::Situation19::Chorus, 9999, far);
    CHECK(near(clamped.observedSec, 15 + cfg.maxDtSec));
    CHECK(has(clamped.codes, "spill:dt_clamped"));
    auto parsed = SpillGuard::parse(ledger.serialize());
    CHECK(parsed && near(parsed->state().minDistanceM, 40));
    CHECK(!SpillGuard::parse("junk"));
    CHECK(!SpillGuard::parse(ledger.serialize() + " extra"));
    CHECK(!SpillGuard::parse("lumen-spill12 1 10 20 0 0 40"));  // near>obs
    CHECK(!SpillGuard::parse("lumen-spill12 1 10 5 9 0 40"));   // vnear>near
    ledger.reset();
    CHECK(near(ledger.state().observedSec, 0));
    CHECK(near(ledger.state().minDistanceM, -1));
    CHECK(ledger.summary().find("spill") == 0);
}

static void testCrowd() {
    CrowdConfig cfg; CHECK(cfg.valid());
    cfg.denseOccupancy = cfg.busyOccupancy; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.1; CHECK(!cfg.valid());
    cfg = {};

    CrowdGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9));
    CHECK(has(unk.codes, "crowd:occupancy_unknown"));
    CrowdInput nanIn; nanIn.occupancyFraction = kNaN;
    CHECK(!crowdVerdict(nanIn, cfg).known);

    CrowdInput calm; calm.occupancyFraction = 0.5; calm.densityPerM2 = 1;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "crowd:within_crowd_budget"));

    // Pressure ramp monotonic in both channels; seated relaxes
    // density only.
    CrowdInput busy; busy.occupancyFraction = 0.915;  // halfway
    CrowdInput dense; dense.occupancyFraction = 1.0;
    auto vBusy = crowdVerdict(busy, cfg), vDense = crowdVerdict(dense, cfg);
    CHECK(vBusy.busy && !vBusy.dense && near(vBusy.pressure, 0.5, 1e-6));
    CHECK(vDense.dense && near(vDense.factor, cfg.factorDense));
    CrowdInput den; den.densityPerM2 = 4.0;
    CHECK(crowdVerdict(den, cfg).dense);
    den.seated = true;
    CHECK(!crowdVerdict(den, cfg).busy);
    den.occupancyFraction = 1.0;  // occupancy still binds when seated
    CHECK(crowdVerdict(den, cfg).dense);
    CrowdInput over; over.occupancyFraction = 1.2;
    CHECK(crowdVerdict(over, cfg).overCapacity);

    auto gated = g.gate(look(1, 5), d3::Situation19::Drop, dense);
    checkTightenOnly(look(1, 5), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorDense));
    CHECK(near(gated.intent.strobeHz, 0));
    CHECK(gated.intent.movement != d2::Movement::StrobeBurst);
    CHECK(near(gated.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.audienceCapDense));
    CHECK(near(gated.intent.movementSpeed, cfg.movementCapDense));
    CHECK(gated.unmetWayfinding);  // house 0.1 < floor, labelled
    CHECK(has(gated.codes, "crowd:wayfinding_shortfall_labelled"));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneHouse, 0), 0.1));  // no raise
    // House at/above the floor: no shortfall.
    d2::Intent lit = look(1, 5); lit.zoneWeights[d2::kZoneHouse] = 0.6;
    CHECK(!g.gate(lit, d3::Situation19::Drop, dense).unmetWayfinding);

    auto speech = g.gate(look(1), d3::Situation19::Speech, dense);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    auto house = g.gate(look(0.9, 5), d3::Situation19::WalkIn, dense);
    CHECK(near(house.intent.intensity, 0.9) && near(house.intent.strobeHz, 0));
    CHECK(house.unmetWayfinding);
    auto bo = g.gate(look(0, 5), d3::Situation19::Drop, dense);
    CHECK(near(bo.intent.intensity, 0) && near(bo.intent.strobeHz, 0));
    CHECK(has(bo.codes, "crowd:blackout_held"));
    auto em = g.gate(look(1, 5), d3::Situation19::Emergency, dense);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 5));
    CHECK(em.verdict.dense && !em.unmetWayfinding);
    auto overG = g.gate(look(1), d3::Situation19::Chorus, over);
    CHECK(has(overG.codes, "crowd:over_capacity_labelled"));

    CrowdGuard ledger;
    ledger.observe(d3::Situation19::Chorus, 10, dense);
    ledger.observe(d3::Situation19::Chorus, 5, busy);
    auto st = ledger.observe(d3::Situation19::Emergency, 30, dense);
    CHECK(near(st.observedSec, 15) && near(st.denseSec, 10));
    CHECK(near(st.busySec, 15) && near(st.peakOccupancy, 1.0));
    auto bad = ledger.observe(d3::Situation19::Chorus, -3, dense);
    CHECK(near(bad.observedSec, 15));
    auto clamped = ledger.observe(d3::Situation19::Chorus, 9999, calm);
    CHECK(near(clamped.observedSec, 15 + cfg.maxDtSec));
    auto parsed = CrowdGuard::parse(ledger.serialize());
    CHECK(parsed && near(parsed->state().denseSec, 10));
    CHECK(!CrowdGuard::parse("junk"));
    CHECK(!CrowdGuard::parse("lumen-crowd12 1 10 5 9 1 1"));  // dense>busy
    ledger.reset();
    CHECK(near(ledger.state().peakOccupancy, 0));
    CHECK(ledger.summary().find("crowd") == 0);
}

static void testSfx() {
    SfxConfig cfg; CHECK(cfg.valid());
    cfg.leadWindowSec = -1; CHECK(!cfg.valid());
    cfg = {}; cfg.hotFactor = 0; CHECK(!cfg.valid());
    cfg = {};
    CHECK(isHotSfx(SfxKind::Pyro) && isHotSfx(SfxKind::Flame));
    CHECK(!isHotSfx(SfxKind::Cryo) && !isHotSfx(SfxKind::None));
    for (SfxKind k : {SfxKind::Unknown, SfxKind::None, SfxKind::Pyro,
                      SfxKind::Flame, SfxKind::Cryo, SfxKind::Confetti})
        CHECK(parseSfxKind(toString(k)) == k);
    CHECK(!parseSfxKind("laser"));

    SfxGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(has(unk.codes, "sfx:effect_unknown"));
    SfxInput none; none.kind = SfxKind::None; none.active = true;
    auto noFx = g.gate(look(0.9, 4), d3::Situation19::Drop, none);
    CHECK(noFx.verdict.known && !noFx.verdict.engaged);
    CHECK(has(noFx.codes, "sfx:no_effect_reported"));
    // Kind with no active flag and no cue time tightens nothing.
    SfxInput idle; idle.kind = SfxKind::Pyro;
    auto idleG = g.gate(look(0.9, 4), d3::Situation19::Drop, idle);
    CHECK(near(idleG.intent.intensity, 0.9));
    CHECK(has(idleG.codes, "sfx:window_not_engaged"));
    // Cue beyond the lead window: not engaged. Inside: imminent.
    SfxInput far; far.kind = SfxKind::Pyro; far.secondsToCue = 30;
    CHECK(!sfxVerdict(far, cfg).engaged);
    SfxInput soon; soon.kind = SfxKind::Pyro; soon.secondsToCue = 1.5;
    auto vSoon = sfxVerdict(soon, cfg);
    CHECK(vSoon.engaged && vSoon.imminent && vSoon.hot);
    SfxInput nanCue; nanCue.kind = SfxKind::Pyro; nanCue.secondsToCue = kNaN;
    CHECK(!sfxVerdict(nanCue, cfg).engaged);

    SfxInput pyro; pyro.kind = SfxKind::Pyro; pyro.active = true;
    auto hot = g.gate(look(1, 6), d3::Situation19::Drop, pyro);
    checkTightenOnly(look(1, 6), hot.intent);
    CHECK(near(hot.intent.intensity, cfg.hotFactor));
    CHECK(near(hot.intent.strobeHz, 0));
    CHECK(hot.intent.movement != d2::Movement::StrobeBurst);
    CHECK(near(hot.intent.movementSpeed, cfg.hotMovementCap));
    CHECK(near(hot.intent.saturation, cfg.hotSaturationCap));
    auto imm = g.gate(look(1, 6), d3::Situation19::Drop, soon);
    CHECK(near(imm.intent.intensity, cfg.hotFactor));
    CHECK(has(imm.codes, "sfx:cue_imminent"));

    SfxInput cryo; cryo.kind = SfxKind::Cryo; cryo.active = true;
    auto cold = g.gate(look(1, 6), d3::Situation19::Chorus, cryo);
    checkTightenOnly(look(1, 6), cold.intent);
    CHECK(near(cold.intent.intensity, 1));      // cryo never dims
    CHECK(near(cold.intent.strobeHz, 6));       // nor removes strobe
    CHECK(near(cold.intent.contrast, cfg.cryoContrastCap));
    CHECK(near(cold.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.cryoAudienceCap));

    SfxInput conf; conf.kind = SfxKind::Confetti; conf.active = true;
    auto party = g.gate(look(1, 6), d3::Situation19::Chorus, conf);
    checkTightenOnly(look(1, 6), party.intent);
    CHECK(near(party.intent.strobeHz, cfg.confettiStrobeCapHz));
    CHECK(near(party.intent.movementSpeed, cfg.confettiMovementSpeedCap));
    CHECK(near(party.intent.movementAmplitude, 0.75));  // speed only

    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, pyro);
    CHECK(near(house.intent.intensity, 0.9) && near(house.intent.strobeHz, 0));
    auto bo = g.gate(look(0, 6), d3::Situation19::Drop, pyro);
    CHECK(near(bo.intent.intensity, 0) && near(bo.intent.strobeHz, 0));
    CHECK(has(bo.codes, "sfx:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, pyro);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.engaged);

    // Ledger: buckets + rising-edge window count.
    SfxGuard ledger;
    ledger.observe(d3::Situation19::Chorus, 4, pyro);
    ledger.observe(d3::Situation19::Chorus, 4, pyro);   // same window
    ledger.observe(d3::Situation19::Chorus, 2, none);
    ledger.observe(d3::Situation19::Chorus, 3, cryo);   // second window
    auto st = ledger.observe(d3::Situation19::Emergency, 30, pyro);
    CHECK(near(st.observedSec, 13) && near(st.hotSec, 8));
    CHECK(near(st.cryoSec, 3) && st.windowsEntered == 2);
    auto bad = ledger.observe(d3::Situation19::Chorus, kNaN, pyro);
    CHECK(near(bad.observedSec, 13));
    auto clamped = ledger.observe(d3::Situation19::Chorus, 9999, none);
    CHECK(near(clamped.observedSec, 13 + cfg.maxDtSec));
    auto parsed = SfxGuard::parse(ledger.serialize());
    CHECK(parsed && parsed->state().windowsEntered == 2);
    CHECK(!SfxGuard::parse("junk"));
    CHECK(!SfxGuard::parse("lumen-sfx12 1 5 4 4 0 1 0"));  // buckets>obs
    CHECK(!SfxGuard::parse("lumen-sfx12 1 5 1 0 0 1 7"));  // bad flag
    ledger.reset();
    CHECK(ledger.state().windowsEntered == 0);
    CHECK(ledger.summary().find("sfx") == 0);
}

static void testGlare() {
    GlareConfig cfg; CHECK(cfg.valid());
    cfg.softAngleDeg = cfg.hardAngleDeg; CHECK(!cfg.valid());
    cfg = {}; cfg.followspotFrontFactor = 0; CHECK(!cfg.valid());
    cfg = {};

    GlareGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Solo, {});
    CHECK(near(unk.intent.intensity, 0.9));
    CHECK(has(unk.codes, "glare:geometry_unknown"));
    GlareInput bad; bad.known = true; bad.frontAngleDeg = 120;
    CHECK(!glareVerdict(bad, cfg).known);
    bad.frontAngleDeg = kNaN;
    CHECK(!glareVerdict(bad, cfg).known);
    // Followspot alone, no angle: tightens nothing.
    GlareInput spotOnly; spotOnly.followspotOn = true;
    CHECK(!glareVerdict(spotOnly, cfg).known);

    GlareInput steep; steep.known = true; steep.frontAngleDeg = 45;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, steep);
    CHECK(near(ok.intent.zoneWeight(d2::kZoneFront, 0), 0.9));
    CHECK(has(ok.codes, "glare:within_glare_budget"));

    GlareInput mid; mid.known = true; mid.frontAngleDeg = 17.5;
    GlareInput shallow; shallow.known = true; shallow.frontAngleDeg = 5;
    auto vMid = glareVerdict(mid, cfg), vSh = glareVerdict(shallow, cfg);
    CHECK(vMid.glare && !vMid.severeGlare && near(vMid.severity, 0.5));
    CHECK(vSh.severeGlare && near(vSh.frontCap, cfg.frontCapHard));
    CHECK(vMid.frontCap > vSh.frontCap);
    GlareInput spot = shallow; spot.followspotOn = true;
    CHECK(near(glareVerdict(spot, cfg).frontCap,
               cfg.frontCapHard * cfg.followspotFrontFactor));

    auto gated = g.gate(look(1, 6), d3::Situation19::Chorus, shallow);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, 1));     // master never dimmed
    CHECK(near(gated.intent.strobeHz, 6));      // Chorus strobe stays
    CHECK(near(gated.intent.zoneWeight(d2::kZoneFront, 0),
               cfg.frontCapHard));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneOverhead, 0),
               cfg.overheadCapHard));
    CHECK(near(gated.intent.movementAmplitude, cfg.amplitudeCapHard));
    CHECK(has(gated.codes, "glare:severe_labelled"));
    // Severe angle + Speech/Solo removes strobe.
    for (auto kind : {d3::Situation19::Speech, d3::Situation19::Solo}) {
        auto sp = g.gate(look(1, 6), kind, shallow);
        CHECK(near(sp.intent.strobeHz, 0));
        CHECK(has(sp.codes, "glare:strobe_removed_eye_line"));
    }
    auto house = g.gate(look(0.9), d3::Situation19::Intermission, shallow);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.zoneWeight(d2::kZoneFront, 0), 0.9));
    auto bo = g.gate(look(0), d3::Situation19::Chorus, shallow);
    CHECK(near(bo.intent.zoneWeight(d2::kZoneFront, 0), 0.9));
    CHECK(has(bo.codes, "glare:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, shallow);
    CHECK(near(em.intent.zoneWeight(d2::kZoneFront, 0), 0.9));
    CHECK(em.verdict.severeGlare);

    GlareGuard ledger;
    ledger.observe(d3::Situation19::Chorus, 10, shallow);
    ledger.observe(d3::Situation19::Chorus, 5, mid);
    auto st = ledger.observe(d3::Situation19::Emergency, 30, shallow);
    CHECK(near(st.observedSec, 15) && near(st.glareSec, 15));
    CHECK(near(st.severeSec, 10) && near(st.minAngleDeg, 5));
    auto badDt = ledger.observe(d3::Situation19::Chorus, -1, shallow);
    CHECK(near(badDt.observedSec, 15));
    auto clamped = ledger.observe(d3::Situation19::Chorus, 9999, steep);
    CHECK(near(clamped.observedSec, 15 + cfg.maxDtSec));
    auto parsed = GlareGuard::parse(ledger.serialize());
    CHECK(parsed && near(parsed->state().minAngleDeg, 5));
    CHECK(!GlareGuard::parse("junk"));
    CHECK(!GlareGuard::parse("lumen-glare12 1 10 5 9 5"));  // severe>glare
    ledger.reset();
    CHECK(near(ledger.state().minAngleDeg, -1));
    CHECK(ledger.summary().find("glare") == 0);
}

static void testPipeline() {
    Director12Config cfg; CHECK(cfg.valid());
    cfg.spill.farM = 1; CHECK(!cfg.valid());
    cfg = {};
    cfg.director11.director10.director9.director8.director7.director6
        .director5.director4.initialLevel = d4::AutonomyLevel::Auto;
    d3::Signals3 sig;
    d2::TasteProfile taste;
    d2::OperatorState op;

    Input12 in;
    in.input11.input10.input9.input8.input7.holdSec = 2;
    in.input11.input10.minuteOfDay = 21 * 60;
    Director12 dir(cfg);
    auto pv = dir.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                          taste, op, 10000, 0.5, 0.5, {}, in);
    checkTightenOnly(pv.base.finalIntent, pv.finalIntent);
    CHECK(pv.explanation.find("director12") == 0);
    CHECK(has(pv.codes, "spill:receptor_unknown"));
    CHECK(has(pv.codes, "crowd:occupancy_unknown"));
    CHECK(has(pv.codes, "sfx:effect_unknown"));
    CHECK(has(pv.codes, "glare:geometry_unknown"));
    CHECK(near(pv.finalIntent.intensity, pv.base.finalIntent.intensity));
    CHECK(near(pv.finalIntent.beamSpread, pv.base.finalIntent.beamSpread));

    // Every director12 stage engaged at once derates vs calm.
    Input12 hard = in;
    hard.spill.receptorDistanceM = 40;
    hard.spill.upwardFraction = 0.9;
    hard.crowd.occupancyFraction = 1.0;
    hard.sfx.kind = SfxKind::Pyro; hard.sfx.active = true;
    hard.glare.known = true; hard.glare.frontAngleDeg = 5;
    hard.glare.followspotOn = true;
    Director12 dirCalm(cfg), dirHard(cfg);
    auto pCalm = dirCalm.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {}, in);
    auto pHard = dirHard.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {},
                                 hard);
    checkTightenOnly(pHard.base.finalIntent, pHard.finalIntent);
    CHECK(near(pHard.finalIntent.strobeHz, 0));
    CHECK(pHard.spill.veryNearSec > 0 && pHard.crowd.denseSec > 0);
    CHECK(pHard.sfx.windowsEntered == 1 && pHard.glare.severeSec > 0);
    if (pCalm.finalIntent.intensity > 0)
        CHECK(pHard.finalIntent.intensity < pCalm.finalIntent.intensity);
    dirHard.reset();
    CHECK(near(dirHard.spill().state().observedSec, 0));
    CHECK(dirHard.sfx().state().windowsEntered == 0);

    // Emergency beats every stage; blackout held.
    Director12 dirEm(cfg);
    auto emSit = perf(d2::Section::Chorus, 0.9, 20000);
    emSit.emergency = true;
    auto pEm = dirEm.preview(emSit, sig, taste, op, 20000, 0.5, 0.5,
                             {}, hard);
    CHECK(pEm.finalIntent.zoneWeight(d2::kZoneHouse, 0) >= 0.99);
    CHECK(pEm.grantedVirtual());
    d2::OperatorState blackOp; blackOp.blackout = true;
    Director12 dirBo(cfg);
    auto pBo = dirBo.preview(perf(d2::Section::Drop, 0.95, 30000), sig,
                             taste, blackOp, 30000, 0.5, 0.5, {}, hard);
    CHECK(near(pBo.finalIntent.intensity, 0));

    // Disabled stages honoured and labelled; final == director11.
    Director12Config off = cfg;
    off.enableSpill = off.enableCrowd = off.enableSfx =
        off.enableGlare = false;
    Director12 dirOff(off);
    auto pOff = dirOff.preview(perf(d2::Section::Chorus, 0.85, 10000),
                               sig, taste, op, 10000, 0.5, 0.5, {},
                               hard);
    for (const char* code : {"spill:disabled", "crowd:disabled",
                             "sfx:disabled", "glare:disabled"})
        CHECK(has(pOff.codes, code));
    CHECK(near(pOff.finalIntent.intensity,
               pOff.base.finalIntent.intensity));
    CHECK(near(pOff.spill.observedSec, 0));

    // Forwarding smoke: teach + plan + venue + rig health + phase.
    Director12 dirT(cfg);
    CHECK(dirT.teach(d3::Situation19::Chorus,
                     d7::TeachVerdict::TooBright, 1000));
    d8::PlanCue cue; cue.id = "v1"; cue.atMs = 0;
    cue.expected = d3::Situation19::Verse;
    std::vector<std::string> errs;
    CHECK(dirT.setPlan({cue}, &errs));
    dirT.clearPlan();
    dirT.setVenue(d9::VenueKind9::Theatre);
    CHECK(dirT.director11().director10().director9().venue() ==
          d9::VenueKind9::Theatre);
    CHECK(dirT.setZoneHealth({{"front", 0.8, 10, 2}}));
    dirT.clearZoneHealth();
    CHECK(dirT.setChangeoverPhase(d11::ChangeoverPhase::Soundcheck));
    CHECK(dirT.director11().changeover().phase() ==
          d11::ChangeoverPhase::Soundcheck);

    // Full seeded scenario: receptor closes in, crowd fills, pyro
    // windows land, front angle shallows; trace audit clean.
    Director12 dirShow(cfg);
    d7::ScenarioConfig sc; sc.seed = 12; sc.ticks = 96;
    sc.includeEmergency = true;
    std::vector<d7::TraceEntry> trace;
    int tick = 0;
    for (auto& t : d7::generateScenario(sc)) {
        Input12 h;
        h.input11.input10.input9.input8.input7.holdSec = 1;
        h.input11.input10.minuteOfDay = 21 * 60 + tick;
        h.spill.receptorDistanceM = 400.0 - tick * 4.0;
        h.crowd.occupancyFraction = 0.6 + tick * 0.005;
        if (tick % 24 == 12) {
            h.sfx.kind = SfxKind::Pyro; h.sfx.active = true;
        } else if (tick % 24 == 11) {
            h.sfx.kind = SfxKind::Pyro; h.sfx.secondsToCue = 1.0;
        } else {
            h.sfx.kind = SfxKind::None;
        }
        h.glare.known = true;
        h.glare.frontAngleDeg = 40.0 - tick * 0.4;
        auto p = dirShow.preview(t.situation, t.signals, taste, op,
                                 t.nowMs, 0.5, 0.5, {}, h);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        trace.push_back({p.base.base.base.base.base.base.base.base.base.kind,
                         p.base.finalIntent, p.finalIntent, t.nowMs,
                         p.grantedVirtual()});
        ++tick;
    }
    auto rep = d7::auditTrace(trace);
    if (!rep.ok()) std::cerr << rep.summary() << "\n";
    CHECK(rep.ok());
    CHECK(dirShow.spill().state().nearSec > 0);
    CHECK(dirShow.crowd().state().busySec > 0);
    CHECK(dirShow.sfx().state().windowsEntered >= 3);
    CHECK(dirShow.glare().state().glareSec > 0);

    // Determinism + perf smoke.
    Director12 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, hard);
    auto rB = dB.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, hard);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes);
    Director12 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 500; ++i) {
        Input12 h = hard;
        h.input11.input10.input9.input8.input7.holdSec = 0.1;
        dirPerf.preview(perf(d2::Section::Chorus, 0.8, i * 100), sig,
                        taste, op, i * 100, 0.5, 0.5, {}, h);
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director12 perf: 500 previews in " << ms << " ms\n";
    CHECK(ms < 30000);  // generous: parallel agent builds on this VM

    std::string report = coverageReport12();
    for (const char* needle : {"spill:", "crowd:", "sfx:", "glare:",
                               "pipeline:"})
        CHECK(report.find(needle) != std::string::npos);
}

int main() {
    testSpill();
    testCrowd();
    testSfx();
    testGlare();
    testPipeline();
    std::cout << "director12: " << (g_checks - g_failures) << "/"
              << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
