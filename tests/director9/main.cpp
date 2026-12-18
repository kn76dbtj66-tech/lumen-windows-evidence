// LUMEN director9 tests: continuity, venue, energy, recovery,
// composed pipeline. Demo/virtual only — intents are data.
// Build: g++ -std=c++20 -Iinclude src/director2/*.cpp src/director3/*.cpp
//        src/director4/*.cpp src/director5/*.cpp src/director6/*.cpp
//        src/director7/*.cpp src/director8/*.cpp src/director9/*.cpp
//        tests/director9/main.cpp -o /tmp/director9_tests
#include "lumen/director9/director9.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::director9;
namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d4 = lumen::director4;
namespace d7 = lumen::director7;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
static bool has(const std::vector<std::string>& v, const std::string& c) {
    return d2::containsCode(v, c);
}
static d2::Intent look(double intensity, double hue = 0.6,
                       double strobe = 0) {
    d2::Intent in;
    in.paletteHues = {hue};
    in.intensity = intensity; in.saturation = 0.8; in.contrast = 0.6;
    in.movement = strobe > 0 ? d2::Movement::StrobeBurst
                             : d2::Movement::BeatPulse;
    in.movementSpeed = 0.6; in.movementAmplitude = 0.5;
    in.strobeHz = strobe; in.confidence = 0.9; in.beamSpread = 0.5;
    in.transition = d2::Transition::Fade; in.transitionSec = 0.5;
    in.zoneWeights[d2::kZoneFront] = 0.8;
    in.zoneWeights[d2::kZoneAudience] = 0.4;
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

static void testContinuity() {
    ContinuityConfig cfg; CHECK(cfg.valid());
    cfg.maxIntensityRise = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hueJumpThreshold = 0.6; CHECK(!cfg.valid());
    cfg = {};

    ContinuityGuard g;
    auto first = g.gate(look(0.9), d3::Situation19::Chorus);
    CHECK(near(first.intent.intensity, 0.9));
    CHECK(has(first.codes, "continuity:first_look"));

    // Rise capped toward previous granted look; fade floor applied.
    g.observe(look(0.3), d3::Situation19::Verse);
    d2::Intent jump = look(0.95);
    jump.transition = d2::Transition::Snap; jump.transitionSec = 0.05;
    jump.zoneWeights[d2::kZoneAudience] = 0.9;
    auto capped = g.gate(jump, d3::Situation19::Drop);
    checkTightenOnly(jump, capped.intent);
    CHECK(near(capped.intent.intensity, 0.65));  // 0.3 + 0.35
    CHECK(near(capped.intent.zoneWeight(d2::kZoneAudience, 0), 0.7));
    CHECK(capped.report.capped && capped.report.hasPrevious);
    CHECK(capped.intent.transition == d2::Transition::Fade);
    CHECK(near(capped.intent.transitionSec, 1.0));
    CHECK(has(capped.codes, "continuity:intensity_rise_capped"));
    CHECK(g.cappedCount() >= 1);

    // Downward jump labelled, never raised back.
    ContinuityGuard g2;
    g2.observe(look(0.9), d3::Situation19::Chorus);
    auto drop = g2.gate(look(0.2), d3::Situation19::Verse);
    CHECK(near(drop.intent.intensity, 0.2));
    CHECK(drop.report.unavoidableDrop);
    CHECK(has(drop.codes, "continuity:unavoidable_drop_labelled"));

    // Hue jump at high saturation desaturates; hues never moved.
    ContinuityGuard g3;
    g3.observe(look(0.8, 0.0), d3::Situation19::Chorus);
    d2::Intent hueJump = look(0.8, 0.5); hueJump.saturation = 0.9;
    auto hg = g3.gate(hueJump, d3::Situation19::Chorus);
    CHECK(hg.report.hueDistance > 0.49);
    CHECK(hg.intent.saturation < 0.9);
    CHECK(hg.intent.paletteHues == hueJump.paletteHues);
    CHECK(has(hg.codes, "continuity:hue_jump_desaturated"));
    // Same jump at low saturation is left alone.
    ContinuityGuard g4;
    g4.observe(look(0.8, 0.0), d3::Situation19::Chorus);
    d2::Intent calmHue = look(0.8, 0.5); calmHue.saturation = 0.4;
    auto cg = g4.gate(calmHue, d3::Situation19::Chorus);
    CHECK(near(cg.intent.saturation, 0.4));

    // Emergency/house/blackout pass and are not the reference.
    ContinuityGuard g5;
    g5.observe(look(0.3), d3::Situation19::Verse);
    auto em = g5.gate(look(1.0), d3::Situation19::Emergency);
    CHECK(near(em.intent.intensity, 1.0));
    g5.observe(look(1.0), d3::Situation19::Emergency);
    g5.observe(look(0.9), d3::Situation19::Intermission);
    g5.observe(look(0.0), d3::Situation19::Chorus);
    auto after = g5.gate(look(0.95), d3::Situation19::Drop);
    CHECK(near(after.intent.intensity, 0.65));  // still vs 0.3 verse
    auto house = g5.gate(look(0.9), d3::Situation19::WalkIn);
    CHECK(near(house.intent.intensity, 0.9));

    // Serialize/parse round-trip + garbage rejected.
    auto parsed = ContinuityGuard::parse(g5.serialize());
    CHECK(parsed && parsed->hasPrevious());
    CHECK(parsed->observedCount() == g5.observedCount());
    auto pg = parsed->gate(look(0.95), d3::Situation19::Drop);
    CHECK(near(pg.intent.intensity, 0.65));
    CHECK(!ContinuityGuard::parse("junk"));
    CHECK(!ContinuityGuard::parse(g5.serialize() + "extra"));
    ContinuityGuard empty;
    auto pe = ContinuityGuard::parse(empty.serialize());
    CHECK(pe && !pe->hasPrevious());
    g5.reset();
    CHECK(!g5.hasPrevious() && g5.observedCount() == 0);
}

static void testVenue() {
    VenueConfig cfg; CHECK(cfg.valid());
    cfg.custom.intensityCap = 0; CHECK(!cfg.valid());
    cfg = {}; cfg.custom.strobeCapHz = -2; CHECK(!cfg.valid());
    cfg = {};
    for (VenueKind9 v : {VenueKind9::Generic, VenueKind9::Theatre,
                         VenueKind9::Club, VenueKind9::Arena,
                         VenueKind9::OutdoorDay, VenueKind9::OutdoorNight,
                         VenueKind9::Broadcast, VenueKind9::Intimate}) {
        CHECK(parseVenueKind9(toString(v)) == v);
        CHECK(venueProfile(v).valid());
    }
    CHECK(!parseVenueKind9("stadium"));
    CHECK(!parseVenueKind9(""));

    // Broadcast: strobe removed, saturation/contrast/movement capped.
    VenueConfig bc; bc.venue = VenueKind9::Broadcast;
    d2::Intent hot = look(0.95, 0.6, 2); hot.saturation = 0.95;
    hot.contrast = 0.9;
    auto gb = applyVenue(hot, d3::Situation19::Drop, bc);
    checkTightenOnly(hot, gb.intent);
    CHECK(near(gb.intent.strobeHz, 0));
    CHECK(gb.intent.movement != d2::Movement::StrobeBurst);
    CHECK(near(gb.intent.saturation, 0.70));
    CHECK(near(gb.intent.contrast, 0.65));
    CHECK(has(gb.codes, "venue:strobe_removed"));

    // Intimate caps hard; generic is a no-op labelled within profile.
    VenueConfig intimate; intimate.venue = VenueKind9::Intimate;
    auto gi = applyVenue(look(0.9), d3::Situation19::Chorus, intimate);
    CHECK(near(gi.intent.intensity, 0.55));
    CHECK(near(gi.intent.zoneWeight(d2::kZoneAudience, 0), 0.15));
    auto gg = applyVenue(look(0.5), d3::Situation19::Verse, {});
    CHECK(near(gg.intent.intensity, 0.5));
    CHECK(has(gg.codes, "venue:within_profile"));

    // Outdoor day: shortfall recorded, never raised.
    VenueConfig day; day.venue = VenueKind9::OutdoorDay;
    auto gd = applyVenue(look(0.4), d3::Situation19::Chorus, day);
    CHECK(near(gd.intent.intensity, 0.4));
    CHECK(gd.unmetDaylight);
    CHECK(has(gd.codes, "venue:unmet_daylight_demand"));
    auto gd2 = applyVenue(look(0.9), d3::Situation19::Chorus, day);
    CHECK(!gd2.unmetDaylight);

    // Custom caps combine by minimum with the profile.
    VenueConfig custom; custom.venue = VenueKind9::Theatre;
    custom.customEnabled = true; custom.custom.intensityCap = 0.5;
    custom.custom.audienceCap = 0.9;  // looser than theatre: no effect
    auto caps = effectiveCaps(custom);
    CHECK(near(caps.intensityCap, 0.5));
    CHECK(near(caps.audienceCap, 0.20));

    // Emergency exact; house never dimmed, strobe still removed.
    auto ge = applyVenue(look(1, 0.1, 0), d3::Situation19::Emergency, bc);
    CHECK(near(ge.intent.intensity, 1));
    auto gh = applyVenue(look(0.9, 0.1, 1.5),
                         d3::Situation19::Intermission, bc);
    CHECK(near(gh.intent.intensity, 0.9));
    CHECK(near(gh.intent.strobeHz, 0));
    auto gbo = applyVenue(look(0), d3::Situation19::Chorus, intimate);
    CHECK(near(gbo.intent.intensity, 0));
    CHECK(has(gbo.codes, "venue:blackout_held"));
}

static void testEnergy() {
    EnergyConfig cfg; CHECK(cfg.valid());
    cfg.rigCapacityKw = 0; CHECK(!cfg.valid());
    cfg = {}; cfg.idleKw = 99; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.1; CHECK(!cfg.valid());
    cfg = {};

    CHECK(estimateKw(look(0)) > 0);  // idle draw
    CHECK(estimateKw(look(1)) > estimateKw(look(0.5)));
    CHECK(estimateKw(look(0.5)) > estimateKw(look(0)));
    d2::Intent nanLook = look(std::numeric_limits<double>::quiet_NaN());
    CHECK(std::isfinite(estimateKw(nanLook)));

    // Over capacity derates toward capacity; speech floor respected.
    EnergyConfig small; small.rigCapacityKw = 4; small.idleKw = 0.2;
    EnergyLedger led(small);
    auto g = led.gate(look(1), d3::Situation19::Drop);
    checkTightenOnly(look(1), g.intent);
    CHECK(g.estimatedKw > 4);
    CHECK(g.appliedFactor < 1 && g.intent.intensity < 1);
    CHECK(has(g.codes, "energy:over_capacity_derated"));
    EnergyConfig tiny; tiny.rigCapacityKw = 1; tiny.idleKw = 0.1;
    EnergyLedger ledTiny(tiny);
    auto gs = ledTiny.gate(look(1), d3::Situation19::Speech);
    CHECK(gs.appliedFactor >= 0.7 - 1e-9);
    CHECK(has(gs.codes, "energy:derate_floor_applied"));

    // Within capacity: untouched. Soft band: partial derate.
    EnergyLedger roomy;
    auto gr = roomy.gate(look(0.3), d3::Situation19::Verse);
    CHECK(near(gr.intent.intensity, 0.3));
    CHECK(has(gr.codes, "energy:within_capacity"));
    EnergyConfig soft; soft.rigCapacityKw = 10; soft.softRatio = 0.5;
    EnergyLedger ledSoft(soft);
    // Find a look in the soft band by construction from the estimate.
    double inten = 0.5;
    while (estimateKw(look(inten), soft) < 5.5 && inten < 1) inten += 0.05;
    auto gsoft = ledSoft.gate(look(inten), d3::Situation19::Chorus);
    if (gsoft.estimatedKw < 10) {
        CHECK(has(gsoft.codes, "energy:soft_derate_ramp"));
        CHECK(gsoft.appliedFactor < 1 && gsoft.appliedFactor > 0.8);
    }

    // Integration: kWh, peak, dt clamp, over-capacity time.
    EnergyLedger meter(small);
    auto st = meter.observe(look(1), d3::Situation19::Drop, 3600);
    CHECK(has(st.codes, "energy:dt_clamped"));  // maxDtSec = 10
    CHECK(near(st.observedSec, 10));
    CHECK(st.totalKwh > 0 && st.peakKw > 4);
    CHECK(near(st.overCapacitySec, 10));
    auto st2 = meter.observe(look(0.2), d3::Situation19::Verse, -5);
    CHECK(has(st2.codes, "energy:negative_dt_ignored"));
    CHECK(meter.summary().find("not metered") != std::string::npos);

    // Emergency exact; house labelled, not dimmed.
    auto ge = led.gate(look(1), d3::Situation19::Emergency);
    CHECK(near(ge.intent.intensity, 1));
    auto gh = led.gate(look(1), d3::Situation19::Intermission);
    CHECK(near(gh.intent.intensity, 1));
    CHECK(has(gh.codes, "energy:house_over_capacity_labelled"));

    auto parsed = EnergyLedger::parse(meter.serialize(), small);
    CHECK(parsed && near(parsed->state().totalKwh, meter.state().totalKwh));
    CHECK(!EnergyLedger::parse("lumen-energy9 1 -1 0 0 0 0 0"));
    CHECK(!EnergyLedger::parse(meter.serialize() + "x"));
    meter.reset();
    CHECK(near(meter.state().totalKwh, 0));
}

static void testRecovery() {
    RecoveryConfig cfg; CHECK(cfg.valid());
    cfg.calmFactor = 0; CHECK(!cfg.valid());
    cfg = {}; cfg.timedHoldMs = 0; CHECK(!cfg.valid());
    cfg = {};
    for (Disturbance d : {Disturbance::None, Disturbance::CrowdSurge,
                          Disturbance::Medical, Disturbance::TechnicalFault,
                          Disturbance::Weather, Disturbance::Security})
        CHECK(parseDisturbance(toString(d)) == d);
    CHECK(!parseDisturbance("fire"));
    CHECK(isSevere(Disturbance::Medical) && isSevere(Disturbance::Security));
    CHECK(!isSevere(Disturbance::Weather));

    RecoveryGuard r;
    CHECK(!r.state(0).active);
    auto idle = r.gate(look(0.9, 0.6, 2), d3::Situation19::Drop, 0);
    CHECK(near(idle.intent.intensity, 0.9));
    CHECK(has(r.report(Disturbance::None, 0),
              "recovery:report_none_ignored"));

    // Timed hold: calm factor, strobe out, audience capped, fade floor.
    CHECK(has(r.report(Disturbance::TechnicalFault, 1000),
              "recovery:timed_hold_started"));
    d2::Intent hot = look(0.9, 0.6, 2);
    hot.zoneWeights[d2::kZoneAudience] = 0.8;
    hot.transition = d2::Transition::Snap; hot.transitionSec = 0.05;
    auto held = r.gate(hot, d3::Situation19::Drop, 2000);
    checkTightenOnly(hot, held.intent);
    CHECK(near(held.intent.intensity, 0.9 * 0.45));
    CHECK(near(held.intent.strobeHz, 0));
    CHECK(near(held.intent.zoneWeight(d2::kZoneAudience, 0), 0.10));
    CHECK(held.intent.transition == d2::Transition::Fade);
    CHECK(near(held.intent.transitionSec, 2.0));
    CHECK(has(held.codes, "recovery:calm_hold"));

    // Extension re-arms; ramp returns the factor gradually; expiry.
    CHECK(has(r.report(Disturbance::TechnicalFault, 60000),
              "recovery:hold_extended"));
    const std::int64_t rampAt = 60000 + 120000 + 15000;  // half ramp
    auto ramping = r.gate(look(0.9), d3::Situation19::Chorus, rampAt);
    CHECK(ramping.state.ramping);
    CHECK(ramping.intent.intensity > 0.9 * 0.45 &&
          ramping.intent.intensity < 0.9);
    auto expired = r.gate(look(0.9), d3::Situation19::Chorus,
                          60000 + 120000 + 30000);
    CHECK(near(expired.intent.intensity, 0.9));
    CHECK(has(expired.codes, "recovery:timed_hold_expired"));

    // Severe latch: no expiry, no downgrade, confirmed clear only,
    // survives resetNonSevere.
    RecoveryGuard sev;
    sev.report(Disturbance::Weather, 0);
    CHECK(has(sev.report(Disturbance::Medical, 1000),
              "recovery:escalated_to_severe"));
    CHECK(has(sev.report(Disturbance::Weather, 2000),
              "recovery:severe_latch_not_downgraded"));
    CHECK(sev.state(100000000).active);
    std::vector<std::string> codes;
    CHECK(!sev.clear(3000, false, &codes));
    CHECK(has(codes, "recovery:severe_clear_refused_unconfirmed"));
    sev.resetNonSevere();
    CHECK(sev.state(4000).active);
    CHECK(sev.clear(5000, true, &codes));
    CHECK(!sev.state(6000).active);
    CHECK(!sev.clear(7000, true));  // nothing active

    // House never dimmed (strobe removed); emergency exact.
    RecoveryGuard r2;
    r2.report(Disturbance::CrowdSurge, 0);
    auto gh = r2.gate(look(0.9, 0.6, 1.5), d3::Situation19::Intermission,
                      1000);
    CHECK(near(gh.intent.intensity, 0.9));
    CHECK(near(gh.intent.strobeHz, 0));
    auto ge = r2.gate(look(1), d3::Situation19::Emergency, 1000);
    CHECK(near(ge.intent.intensity, 1));
    auto gbo = r2.gate(look(0), d3::Situation19::Chorus, 1000);
    CHECK(near(gbo.intent.intensity, 0));

    auto parsed = RecoveryGuard::parse(r2.serialize());
    CHECK(parsed && parsed->state(1000).active);
    CHECK(parsed->state(1000).disturbance == Disturbance::CrowdSurge);
    CHECK(!RecoveryGuard::parse("lumen-recovery9 1 bogus 0 0 0"));
    CHECK(!RecoveryGuard::parse("lumen-recovery9 1 none 5 0 0"));
}

static void testPipeline() {
    Director9Config cfg; CHECK(cfg.valid());
    cfg.energy.rigCapacityKw = -1; CHECK(!cfg.valid());
    cfg = {};
    cfg.director8.director7.director6.director5.director4.initialLevel =
        d4::AutonomyLevel::Auto;
    cfg.venue.venue = VenueKind9::Broadcast;
    d3::Signals3 sig;
    d2::TasteProfile taste;
    d2::OperatorState op;

    Director9 dir(cfg);
    Input9 in; in.input8.input7.holdSec = 2;
    auto pv = dir.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                          taste, op, 10000, 0.5, 0.5, {}, in);
    checkTightenOnly(pv.base.finalIntent, pv.finalIntent);
    CHECK(pv.explanation.find("director9") == 0);
    CHECK(near(pv.finalIntent.strobeHz, 0));  // broadcast profile
    CHECK(pv.energy.observedSec > 0 || !pv.grantedVirtual());

    // Venue override for one tick; configured venue untouched.
    Director9 dirV(cfg);
    Input9 ov; ov.input8.input7.holdSec = 1;
    ov.venue = VenueKind9::Intimate; ov.venueOverride = true;
    auto pOv = dirV.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                            taste, op, 10000, 0.5, 0.5, {}, ov);
    CHECK(pOv.finalIntent.intensity <= 0.55 + 1e-9);
    CHECK(dirV.venue() == VenueKind9::Broadcast);
    dirV.setVenue(VenueKind9::Theatre);
    CHECK(dirV.venue() == VenueKind9::Theatre);

    // Disturbance reported this tick calms this tick; severe latch
    // survives reset and needs a confirmed clear.
    Director9 dirR(cfg);
    Input9 calm; calm.input8.input7.holdSec = 1;
    auto pBefore = dirR.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                sig, taste, op, 10000, 0.5, 0.5, {}, calm);
    Input9 incident = calm; incident.disturbance = Disturbance::Medical;
    auto pIncident = dirR.preview(perf(d2::Section::Chorus, 0.85, 11000),
                                  sig, taste, op, 11000, 0.5, 0.5, {},
                                  incident);
    checkTightenOnly(pIncident.base.finalIntent, pIncident.finalIntent);
    CHECK(pIncident.recovery.active && pIncident.recovery.severe);
    CHECK(has(pIncident.codes, "recovery:severe_latched"));
    if (pBefore.finalIntent.intensity > 0)
        CHECK(pIncident.finalIntent.intensity <
              pBefore.finalIntent.intensity);
    dirR.reset();
    auto pAfterReset = dirR.preview(perf(d2::Section::Chorus, 0.85, 12000),
                                    sig, taste, op, 12000, 0.5, 0.5, {},
                                    calm);
    CHECK(pAfterReset.recovery.active);  // severe latch survived reset
    CHECK(!dirR.clearRecovery(13000, false));
    CHECK(dirR.clearRecovery(13000, true));

    // Emergency beats venue+recovery; blackout held.
    Director9 dirEm(cfg);
    dirEm.preview(perf(d2::Section::Chorus, 0.9, 10000), sig, taste, op,
                  10000, 0.5, 0.5, {}, incident);
    auto emSit = perf(d2::Section::Chorus, 0.9, 20000);
    emSit.emergency = true;
    auto pEm = dirEm.preview(emSit, sig, taste, op, 20000, 0.5, 0.5, {},
                             calm);
    CHECK(pEm.finalIntent.zoneWeight(d2::kZoneHouse, 0) >= 0.99);
    CHECK(pEm.grantedVirtual());
    d2::OperatorState blackOp; blackOp.blackout = true;
    Director9 dirBo(cfg);
    auto pBo = dirBo.preview(perf(d2::Section::Drop, 0.95, 30000), sig,
                             taste, blackOp, 30000);
    CHECK(near(pBo.finalIntent.intensity, 0));

    // Disabled stages honoured and labelled; final == director8.
    Director9Config off = cfg;
    off.enableContinuity = off.enableVenue = off.enableEnergy =
        off.enableRecovery = false;
    Director9 dirOff(off);
    auto pOff = dirOff.preview(perf(d2::Section::Chorus, 0.85, 10000),
                               sig, taste, op, 10000, 0.5, 0.5, {}, ov);
    for (const char* code : {"continuity:disabled", "venue:disabled",
                             "energy:disabled", "recovery:disabled"})
        CHECK(has(pOff.codes, code));
    CHECK(near(pOff.finalIntent.intensity, pOff.base.finalIntent.intensity));

    // Teach + plan forwarding smoke.
    Director9 dirT(cfg);
    CHECK(dirT.teach(d3::Situation19::Chorus,
                     d7::TeachVerdict::TooBright, 1000));
    std::vector<std::string> errors;
    d8::PlanCue cue; cue.id = "v1"; cue.atMs = 0;
    cue.expected = d3::Situation19::Verse;
    CHECK(dirT.setPlan({cue}, &errors));
    dirT.clearPlan();

    // Full seeded scenario through the pipeline: trace audit clean.
    Director9 dirShow(cfg);
    d7::ScenarioConfig sc; sc.seed = 11; sc.ticks = 96;
    sc.includeEmergency = true;
    std::vector<d7::TraceEntry> trace;
    for (auto& t : d7::generateScenario(sc)) {
        Input9 h; h.input8.input7.holdSec = 1;
        auto p = dirShow.preview(t.situation, t.signals, taste, op,
                                 t.nowMs, 0.5, 0.5, {}, h);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        trace.push_back({p.base.base.base.base.base.base.kind,
                         p.base.finalIntent, p.finalIntent, t.nowMs,
                         p.grantedVirtual()});
    }
    auto rep = d7::auditTrace(trace);
    if (!rep.ok()) std::cerr << rep.summary() << "\n";
    CHECK(rep.ok());

    // Determinism + perf smoke.
    Director9 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, in);
    auto rB = dB.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, in);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes);
    Director9 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 500; ++i) {
        Input9 h; h.input8.input7.holdSec = 0.1;
        dirPerf.preview(perf(d2::Section::Chorus, 0.8, i * 100), sig,
                        taste, op, i * 100, 0.5, 0.5, {}, h);
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director9 perf: 500 previews in " << ms << " ms\n";
    CHECK(ms < 30000);  // generous: parallel agent builds on this VM

    std::string report = coverageReport9();
    for (const char* needle : {"continuity:", "venue:", "energy:",
                               "recovery:", "pipeline:"})
        CHECK(report.find(needle) != std::string::npos);
}

int main() {
    testContinuity();
    testVenue();
    testEnergy();
    testRecovery();
    testPipeline();
    std::cout << "director9: " << (g_checks - g_failures) << "/"
              << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
