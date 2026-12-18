// LUMEN director10 tests: thermal, curfew, haze, rig health,
// composed pipeline. Demo/virtual only — intents are data.
// Build: g++ -std=c++20 -Iinclude src/director2/*.cpp src/director3/*.cpp
//        src/director4/*.cpp src/director5/*.cpp src/director6/*.cpp
//        src/director7/*.cpp src/director8/*.cpp src/director9/*.cpp
//        src/director10/*.cpp tests/director10/main.cpp
//        -o /tmp/director10_tests
#include "lumen/director10/director10.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::director10;
namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d4 = lumen::director4;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;
namespace d9 = lumen::director9;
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

static void testThermal() {
    ThermalConfig cfg; CHECK(cfg.valid());
    cfg.hardHeat = cfg.softHeat; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.1; CHECK(!cfg.valid());
    cfg = {}; cfg.ambientC = 99; CHECK(!cfg.valid());
    cfg = {};

    CHECK(heatDrive(look(1)) > heatDrive(look(0.5)));
    CHECK(heatDrive(look(0.5)) > heatDrive(look(0)));
    CHECK(near(heatDrive(look(0)), 0));
    d2::Intent nanLook = look(std::numeric_limits<double>::quiet_NaN());
    CHECK(std::isfinite(heatDrive(nanLook)));

    // Cold rig: untouched. Sustained full looks heat-soak + derate.
    ThermalGuard g;
    auto cold = g.gate(look(0.9), d3::Situation19::Chorus);
    CHECK(near(cold.intent.intensity, 0.9));
    CHECK(has(cold.codes, "thermal:within_heat_budget"));
    for (int i = 0; i < 200; ++i)
        g.observe(look(1), d3::Situation19::Drop, 10);
    CHECK(g.state().heat >= cfg.hardHeat);
    CHECK(g.state().peakHeat >= g.state().heat);
    CHECK(g.state().hotSec > 0);
    auto hot = g.gate(look(1, 0.6, 3), d3::Situation19::Drop);
    checkTightenOnly(look(1, 0.6, 3), hot.intent);
    CHECK(near(hot.appliedFactor, cfg.minFactor));
    CHECK(near(hot.intent.intensity, cfg.minFactor));
    CHECK(near(hot.intent.strobeHz, cfg.hardStrobeCapHz));
    CHECK(has(hot.codes, "thermal:hard_heat_derated"));
    CHECK(has(hot.codes, "thermal:strobe_capped_hot"));
    CHECK(g.state().derateCount >= 1);
    // Speech keeps its higher floor even heat-soaked.
    auto speech = g.gate(look(1), d3::Situation19::Speech);
    CHECK(speech.appliedFactor >= cfg.speechFactorFloor - 1e-9);
    CHECK(has(speech.codes, "thermal:speech_floor_applied"));
    // House never dimmed (strobe cap binds); emergency exact;
    // blackout held — and a blackout genuinely cools the model.
    auto house = g.gate(look(0.9, 0.6, 3), d3::Situation19::Intermission);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.hardStrobeCapHz));
    auto em = g.gate(look(1), d3::Situation19::Emergency);
    CHECK(near(em.intent.intensity, 1));
    double heatBefore = g.state().heat;
    auto emObs = g.observe(look(1), d3::Situation19::Emergency, 10);
    CHECK(near(emObs.heat, heatBefore));
    CHECK(has(emObs.codes, "thermal:emergency_not_integrated"));
    for (int i = 0; i < 200; ++i)
        g.observe(look(0), d3::Situation19::Verse, 10);
    CHECK(g.state().heat < 0.05);
    auto cooled = g.gate(look(0.9), d3::Situation19::Chorus);
    CHECK(near(cooled.intent.intensity, 0.9));

    // dt clamp + invalid dt; hot room lowers the soft threshold.
    ThermalGuard g2;
    auto clamped = g2.observe(look(1), d3::Situation19::Drop, 3600);
    CHECK(has(clamped.codes, "thermal:dt_clamped"));
    CHECK(near(clamped.observedSec, cfg.maxDtSec));
    auto bad = g2.observe(look(1), d3::Situation19::Drop, -5);
    CHECK(has(bad.codes, "thermal:invalid_dt_ignored"));
    CHECK(near(bad.observedSec, cfg.maxDtSec));
    ThermalConfig hotRoom; hotRoom.ambientC = 40;
    CHECK(effectiveSoftHeat(hotRoom) < effectiveSoftHeat(cfg));
    CHECK(effectiveSoftHeat(hotRoom) >= 0.30);
    g2.setAmbientC(std::numeric_limits<double>::quiet_NaN());
    CHECK(near(g2.config().ambientC, 20));
    g2.setAmbientC(35);
    CHECK(near(g2.config().ambientC, 35));

    // Serialize/parse round-trip + garbage rejected.
    auto parsed = ThermalGuard::parse(g.serialize());
    CHECK(parsed && near(parsed->state().heat, g.state().heat));
    CHECK(!ThermalGuard::parse("junk"));
    CHECK(!ThermalGuard::parse(g.serialize() + " extra"));
    CHECK(!ThermalGuard::parse("lumen-thermal10 1 99 99 0 0 0"));
    g.reset();
    CHECK(near(g.state().heat, 0) && g.state().derateCount == 0);
    CHECK(g.summary().find("thermal") == 0);
}

static void testCurfew() {
    CurfewConfig cfg; CHECK(cfg.valid());  // 23:00, ramp 30, after 360
    cfg.curfewMinute = 1440; CHECK(!cfg.valid());
    cfg = {}; cfg.rampMinutes = 1000; cfg.afterWindowMinutes = 500;
    CHECK(!cfg.valid());
    cfg = {}; cfg.strobeCapRampStartHz = -1; CHECK(!cfg.valid());
    cfg = {};

    for (CurfewPhase p : {CurfewPhase::UnknownTime, CurfewPhase::BeforeRamp,
                          CurfewPhase::Ramping, CurfewPhase::AfterCurfew})
        CHECK(parseCurfewPhase(toString(p)) == p);
    CHECK(!parseCurfewPhase("late"));
    CHECK(parseClockMinute("23:30") == 1410);
    CHECK(parseClockMinute("00:00") == 0);
    CHECK(!parseClockMinute("24:00"));
    CHECK(!parseClockMinute("9:30"));
    CHECK(!parseClockMinute("23:60"));
    CHECK(formatClockMinute(1410) == "23:30");
    CHECK(formatClockMinute(-30) == "23:30");

    // Phases around a 23:00 curfew.
    CHECK(curfewVerdict(-1, cfg).phase == CurfewPhase::UnknownTime);
    CHECK(curfewVerdict(1440, cfg).phase == CurfewPhase::UnknownTime);
    CHECK(curfewVerdict(20 * 60, cfg).phase == CurfewPhase::BeforeRamp);
    CHECK(curfewVerdict(22 * 60 + 45, cfg).phase == CurfewPhase::Ramping);
    CHECK(curfewVerdict(23 * 60, cfg).phase == CurfewPhase::AfterCurfew);
    CHECK(curfewVerdict(2 * 60, cfg).phase == CurfewPhase::AfterCurfew);
    CHECK(curfewVerdict(6 * 60, cfg).phase == CurfewPhase::BeforeRamp);
    // Ramp interpolates monotonically toward the floor.
    double f1 = curfewVerdict(22 * 60 + 35, cfg).factor;
    double f2 = curfewVerdict(22 * 60 + 50, cfg).factor;
    CHECK(f1 > f2 && f2 > cfg.floorFactor);
    CHECK(near(curfewVerdict(23 * 60, cfg).factor, cfg.floorFactor));
    CHECK(curfewVerdict(22 * 60 + 45, cfg).minutesToCurfew == 15);
    // Midnight-wrap curfew: 00:30 ramps from 23:30 the prior evening.
    CurfewConfig wrap; wrap.curfewMinute = 30; wrap.rampMinutes = 60;
    CHECK(curfewVerdict(23 * 60 + 45, wrap).phase == CurfewPhase::Ramping);
    CHECK(curfewVerdict(23 * 60 + 15, wrap).phase == CurfewPhase::BeforeRamp);
    CHECK(curfewVerdict(45, wrap).phase == CurfewPhase::AfterCurfew);
    CHECK(curfewVerdict(12 * 60, wrap).phase == CurfewPhase::BeforeRamp);

    // Unknown time tightens nothing and says so.
    auto unk = applyCurfew(look(0.9, 0.6, 2), d3::Situation19::Drop, -1, cfg);
    CHECK(near(unk.intent.intensity, 0.9));
    CHECK(has(unk.codes, "curfew:time_unknown"));
    // Before ramp: untouched. After: floor + caps + strobe removed.
    auto before = applyCurfew(look(0.9), d3::Situation19::Chorus,
                              20 * 60, cfg);
    CHECK(near(before.intent.intensity, 0.9));
    auto after = applyCurfew(look(1, 0.6, 3), d3::Situation19::Drop,
                             23 * 60 + 30, cfg);
    checkTightenOnly(look(1, 0.6, 3), after.intent);
    CHECK(near(after.intent.intensity, cfg.floorFactor));
    CHECK(near(after.intent.strobeHz, 0));
    CHECK(after.intent.movement != d2::Movement::StrobeBurst);
    CHECK(near(after.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.audienceCapAfter));
    CHECK(near(after.intent.movementSpeed, cfg.movementCapAfter));
    CHECK(has(after.codes, "curfew:after_curfew_derated"));
    CHECK(has(after.codes, "curfew:strobe_removed"));
    // Speech floor after curfew; house never dimmed; emergency exact.
    auto speech = applyCurfew(look(1), d3::Situation19::Speech,
                              23 * 60 + 30, cfg);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    auto house = applyCurfew(look(0.9, 0.6, 2),
                             d3::Situation19::PostShow, 23 * 60 + 30, cfg);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, 0));
    auto em = applyCurfew(look(1, 0.6, 2), d3::Situation19::Emergency,
                          23 * 60 + 30, cfg);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 2));
    auto bo = applyCurfew(look(0), d3::Situation19::Chorus,
                          23 * 60 + 30, cfg);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "curfew:blackout_held"));
}

static void testHaze() {
    HazeConfig cfg; CHECK(cfg.valid());
    cfg.thinBelow = 0.9; CHECK(!cfg.valid());
    cfg = {}; cfg.decayTauSec = 0; CHECK(!cfg.valid());
    cfg = {};

    // Default air: within budget, untouched.
    HazeGuard g;
    auto ok = g.gate(look(0.9), d3::Situation19::Chorus);
    CHECK(near(ok.intent.intensity, 0.9));
    CHECK(has(ok.codes, "haze:within_atmosphere_budget"));

    // Decay to thin air: narrow beams capped + unmet demand,
    // wide beams labelled OK; intensity never raised either way.
    for (int i = 0; i < 40; ++i)
        g.observe(look(0.8), d3::Situation19::Chorus, 30);
    CHECK(g.state().density < cfg.thinBelow);
    CHECK(g.state().thinSec > 0);
    d2::Intent narrow = look(0.9); narrow.beamSpread = 0.1;
    narrow.contrast = 0.9; narrow.movementAmplitude = 0.9;
    auto thin = g.gate(narrow, d3::Situation19::Drop);
    checkTightenOnly(narrow, thin.intent);
    CHECK(thin.unmetAtmosphere);
    CHECK(near(thin.intent.intensity, 0.9));  // no compensation raise
    CHECK(near(thin.intent.movementAmplitude, cfg.thinMovementCap));
    CHECK(near(thin.intent.contrast, cfg.thinContrastCap));
    CHECK(has(thin.codes, "haze:unmet_atmosphere_demand"));
    d2::Intent wide = narrow; wide.beamSpread = 0.9;
    auto wideG = g.gate(wide, d3::Situation19::Drop);
    CHECK(!wideG.unmetAtmosphere);
    CHECK(near(wideG.intent.movementAmplitude, 0.9));

    // Bursts refill (clamped at 1); thick air caps + kills strobe.
    auto burst = g.observe(look(0.8), d3::Situation19::Chorus, 0, 5.0);
    CHECK(near(burst.density, 1.0));
    CHECK(burst.burstCount == 1);
    CHECK(has(burst.codes, "haze:burst_reported"));
    d2::Intent sat = look(0.9, 0.6, 2); sat.saturation = 0.95;
    sat.contrast = 0.9;
    auto thick = g.gate(sat, d3::Situation19::Drop);
    checkTightenOnly(sat, thick.intent);
    CHECK(near(thick.intent.strobeHz, 0));
    CHECK(near(thick.intent.contrast, cfg.thickContrastCap));
    CHECK(near(thick.intent.saturation, cfg.thickSaturationCap));
    CHECK(near(thick.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.thickAudienceCap));
    CHECK(has(thick.codes, "haze:strobe_removed_thick"));
    // House never dimmed in thick air; emergency exact.
    auto house = g.gate(look(0.9, 0.6, 2), d3::Situation19::Intermission);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, 0));
    auto em = g.gate(look(1, 0.6, 2), d3::Situation19::Emergency);
    CHECK(near(em.intent.strobeHz, 2));
    // Emergency time decays air but is not counted thin/thick.
    double obsBefore = g.state().observedSec;
    double densBefore = g.state().density;
    g.observe(look(1), d3::Situation19::Emergency, 30);
    CHECK(g.state().density < densBefore);
    CHECK(near(g.state().observedSec, obsBefore));

    // Invalid dt/refill labelled; dt clamped.
    HazeGuard g2;
    auto bad = g2.observe(look(0.5), d3::Situation19::Verse, -1,
                          std::numeric_limits<double>::quiet_NaN());
    CHECK(has(bad.codes, "haze:invalid_dt_ignored"));
    CHECK(has(bad.codes, "haze:invalid_refill_ignored"));
    auto clamped = g2.observe(look(0.5), d3::Situation19::Verse, 3600);
    CHECK(has(clamped.codes, "haze:dt_clamped"));
    CHECK(near(clamped.observedSec, cfg.maxDtSec));

    auto parsed = HazeGuard::parse(g.serialize());
    CHECK(parsed && near(parsed->state().density, g.state().density));
    CHECK(!HazeGuard::parse("junk"));
    CHECK(!HazeGuard::parse(g.serialize() + " extra"));
    CHECK(!HazeGuard::parse("lumen-haze10 1 2 2 0 0 0 0"));
    g.reset();
    CHECK(near(g.state().density, cfg.initialDensity));
    CHECK(g.summary().find("haze") == 0);
}

static void testRigHealth() {
    RigHealthConfig cfg; CHECK(cfg.valid());
    cfg.criticalBelow = 0.95; CHECK(!cfg.valid());
    cfg = {};
    ZoneHealth zh; zh.zoneId = "front"; CHECK(zh.valid());
    zh.zoneId = "Front Zone!"; CHECK(!zh.valid());
    zh.zoneId = "front"; zh.healthyFraction = 1.5; CHECK(!zh.valid());
    zh.healthyFraction = 0.5; zh.fixtures = 4; zh.failed = 9;
    CHECK(!zh.valid());

    // Unknown health: labelled, tightens nothing.
    RigHealth rh;
    auto unk = rh.gate(look(0.9, 0.6, 2), d3::Situation19::Drop);
    CHECK(near(unk.intent.intensity, 0.9));
    CHECK(!unk.report.known);
    CHECK(has(unk.codes, "righealth:health_unknown"));

    // Rejected loads keep the old table.
    std::vector<std::string> errs;
    CHECK(rh.setZones({{"front", 0.5, 10, 5}, {"back", 1.0, 10, 0}}, &errs));
    CHECK(!rh.setZones({{"front", 0.5, 0, 0}, {"front", 1.0, 0, 0}}, &errs));
    CHECK(!errs.empty());
    CHECK(rh.zones().size() == 2);
    CHECK(near(rh.overallHealthy(), 0.75));  // fixture-weighted

    // Degraded: zone capped to healthy share, master/movement
    // derated, lost light labelled, survivors never raised.
    d2::Intent in = look(1); in.zoneWeights["back"] = 0.8;
    auto g = rh.gate(in, d3::Situation19::Chorus);
    checkTightenOnly(in, g.intent);
    CHECK(near(g.intent.zoneWeight(d2::kZoneFront, 0), 0.4));  // 0.8*0.5
    CHECK(near(g.intent.zoneWeight("back", 0), 0.8));          // not raised
    CHECK(near(g.intent.intensity, 0.75));
    CHECK(g.report.lostWeight > 0);
    CHECK(g.report.degradedZones == 1);
    CHECK(has(g.codes, "righealth:zone_capped_to_healthy_share"));
    CHECK(has(g.codes, "righealth:no_compensation_raise"));

    // Healthy rig: untouched. Critical rig: strobe/audience gone.
    RigHealth healthy;
    CHECK(healthy.setZones({{"front", 1.0, 10, 0}}));
    auto hg = healthy.gate(look(0.9, 0.6, 2), d3::Situation19::Drop);
    CHECK(near(hg.intent.intensity, 0.9));
    CHECK(has(hg.codes, "righealth:rig_healthy"));
    RigHealth critical;
    CHECK(critical.setZones({{"front", 0.2, 10, 8},
                             {"audience", 0.2, 10, 8}}));
    auto cg = critical.gate(look(1, 0.6, 3), d3::Situation19::Drop);
    checkTightenOnly(look(1, 0.6, 3), cg.intent);
    CHECK(cg.report.critical);
    CHECK(near(cg.intent.strobeHz, 0));
    CHECK(near(cg.intent.intensity, cfg.minFactor));  // floor binds
    CHECK(cg.intent.zoneWeight(d2::kZoneAudience, 0) <=
          cfg.criticalAudienceCap + 1e-9);
    CHECK(has(cg.codes, "righealth:strobe_removed_critical"));

    // House zone degraded: house weight never dimmed, labelled.
    RigHealth houseRh;
    CHECK(houseRh.setZones({{"house", 0.3, 10, 7}}));
    auto houseG = houseRh.gate(look(0.9), d3::Situation19::Intermission);
    CHECK(near(houseG.intent.zoneWeight(d2::kZoneHouse, 0), 0.1));
    CHECK(near(houseG.intent.intensity, 0.9));
    CHECK(has(houseG.codes, "righealth:house_shortfall_labelled"));
    // Emergency exact even on a critical rig; blackout held.
    auto em = critical.gate(look(1, 0.6, 3), d3::Situation19::Emergency);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 3));
    CHECK(em.report.critical);  // report still honest
    auto bo = critical.gate(look(0), d3::Situation19::Chorus);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "righealth:blackout_held"));

    // Serialize/parse round-trip + garbage rejected.
    auto parsed = RigHealth::parse(rh.serialize());
    CHECK(parsed && parsed->zones().size() == 2);
    CHECK(near(parsed->overallHealthy(), 0.75));
    CHECK(!RigHealth::parse("junk"));
    CHECK(!RigHealth::parse(rh.serialize() + " extra"));
    CHECK(!RigHealth::parse("lumen-righealth10 1 1 bad!zone 0.5 0 0"));
    RigHealth empty;
    auto pe = RigHealth::parse(empty.serialize());
    CHECK(pe && !pe->known());
    CHECK(rh.summary().find("righealth") == 0);
}

static void testPipeline() {
    Director10Config cfg; CHECK(cfg.valid());
    cfg.curfew.curfewMinute = -1; CHECK(!cfg.valid());
    cfg = {};
    cfg.director9.director8.director7.director6.director5.director4
        .initialLevel = d4::AutonomyLevel::Auto;
    d3::Signals3 sig;
    d2::TasteProfile taste;
    d2::OperatorState op;

    Director10 dir(cfg);
    Input10 in; in.input9.input8.input7.holdSec = 2;
    in.minuteOfDay = 21 * 60;
    auto pv = dir.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                          taste, op, 10000, 0.5, 0.5, {}, in);
    checkTightenOnly(pv.base.finalIntent, pv.finalIntent);
    CHECK(pv.explanation.find("director10") == 0);
    CHECK(pv.curfew.phase == CurfewPhase::BeforeRamp);
    CHECK(pv.thermal.observedSec > 0 || !pv.grantedVirtual());

    // After curfew this tick derates this tick vs the same look
    // before the ramp (fresh directors, identical inputs).
    Director10 dirEarly(cfg), dirLate(cfg);
    Input10 early = in; early.minuteOfDay = 21 * 60;
    Input10 late = in; late.minuteOfDay = 23 * 60 + 30;
    auto pEarly = dirEarly.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                   sig, taste, op, 10000, 0.5, 0.5, {},
                                   early);
    auto pLate = dirLate.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {},
                                 late);
    checkTightenOnly(pLate.base.finalIntent, pLate.finalIntent);
    CHECK(pLate.curfew.phase == CurfewPhase::AfterCurfew);
    CHECK(has(pLate.codes, "curfew:after_curfew_derated") ||
          pLate.base.finalIntent.intensity <= 0);
    if (pEarly.finalIntent.intensity > 0)
        CHECK(pLate.finalIntent.intensity < pEarly.finalIntent.intensity);

    // Rig health set through the pipeline; rejected table survives;
    // health table survives reset (rig fact), thermal does not.
    Director10 dirRh(cfg);
    CHECK(dirRh.setZoneHealth({{"front", 0.2, 10, 8}}));
    std::vector<std::string> errs;
    CHECK(!dirRh.setZoneHealth({{"front", 2.0, 0, 0}}, &errs));
    auto pRh = dirRh.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                             taste, op, 10000, 0.5, 0.5, {}, in);
    checkTightenOnly(pRh.base.finalIntent, pRh.finalIntent);
    CHECK(pRh.rigHealth.known && pRh.rigHealth.critical);
    dirRh.reset();
    CHECK(dirRh.rigHealth().known());
    CHECK(near(dirRh.thermal().state().heat, 0));
    dirRh.clearZoneHealth();
    CHECK(!dirRh.rigHealth().known());

    // Sustained full previews heat-soak and eventually derate.
    Director10 dirHot(cfg);
    bool sawThermalDerate = false;
    for (int i = 0; i < 300; ++i) {
        Input10 h; h.input9.input8.input7.holdSec = 10;
        h.minuteOfDay = 21 * 60;
        auto p = dirHot.preview(perf(d2::Section::Drop, 0.95, i * 10000),
                                sig, taste, op, i * 10000, 0.5, 0.5, {},
                                h);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        if (has(p.codes, "thermal:soft_heat_derated") ||
            has(p.codes, "thermal:hard_heat_derated"))
            sawThermalDerate = true;
    }
    CHECK(dirHot.thermal().state().heat > 0);
    CHECK(sawThermalDerate || dirHot.thermal().state().heat <=
                                  effectiveSoftHeat(cfg.thermal));

    // Emergency beats curfew+rig health; blackout held.
    Director10 dirEm(cfg);
    CHECK(dirEm.setZoneHealth({{"front", 0.1, 10, 9}}));
    auto emSit = perf(d2::Section::Chorus, 0.9, 20000);
    emSit.emergency = true;
    auto pEm = dirEm.preview(emSit, sig, taste, op, 20000, 0.5, 0.5, {},
                             late);
    CHECK(pEm.finalIntent.zoneWeight(d2::kZoneHouse, 0) >= 0.99);
    CHECK(pEm.grantedVirtual());
    d2::OperatorState blackOp; blackOp.blackout = true;
    Director10 dirBo(cfg);
    auto pBo = dirBo.preview(perf(d2::Section::Drop, 0.95, 30000), sig,
                             taste, blackOp, 30000);
    CHECK(near(pBo.finalIntent.intensity, 0));

    // Disabled stages honoured and labelled; final == director9.
    Director10Config off = cfg;
    off.enableThermal = off.enableCurfew = off.enableHaze =
        off.enableRigHealth = false;
    Director10 dirOff(off);
    auto pOff = dirOff.preview(perf(d2::Section::Chorus, 0.85, 10000),
                               sig, taste, op, 10000, 0.5, 0.5, {}, late);
    for (const char* code : {"thermal:disabled", "curfew:disabled",
                             "haze:disabled", "righealth:disabled"})
        CHECK(has(pOff.codes, code));
    CHECK(near(pOff.finalIntent.intensity, pOff.base.finalIntent.intensity));

    // Teach + plan + venue forwarding smoke.
    Director10 dirT(cfg);
    CHECK(dirT.teach(d3::Situation19::Chorus,
                     d7::TeachVerdict::TooBright, 1000));
    d8::PlanCue cue; cue.id = "v1"; cue.atMs = 0;
    cue.expected = d3::Situation19::Verse;
    CHECK(dirT.setPlan({cue}, &errs));
    dirT.clearPlan();
    dirT.setVenue(d9::VenueKind9::Theatre);
    CHECK(dirT.director9().venue() == d9::VenueKind9::Theatre);

    // Full seeded scenario through the pipeline: trace audit clean,
    // clock sweeping across curfew, haze bursts landing.
    Director10 dirShow(cfg);
    CHECK(dirShow.setZoneHealth({{"front", 0.8, 10, 2},
                                 {"back", 1.0, 10, 0}}));
    d7::ScenarioConfig sc; sc.seed = 11; sc.ticks = 96;
    sc.includeEmergency = true;
    std::vector<d7::TraceEntry> trace;
    int tick = 0;
    for (auto& t : d7::generateScenario(sc)) {
        Input10 h; h.input9.input8.input7.holdSec = 1;
        h.minuteOfDay = 22 * 60 + tick;  // crosses 23:00 curfew
        h.hazeRefill = (tick % 24 == 0) ? 0.3 : 0.0;
        auto p = dirShow.preview(t.situation, t.signals, taste, op,
                                 t.nowMs, 0.5, 0.5, {}, h);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        trace.push_back({p.base.base.base.base.base.base.base.kind,
                         p.base.finalIntent, p.finalIntent, t.nowMs,
                         p.grantedVirtual()});
        ++tick;
    }
    auto rep = d7::auditTrace(trace);
    if (!rep.ok()) std::cerr << rep.summary() << "\n";
    CHECK(rep.ok());

    // Determinism + perf smoke.
    Director10 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, in);
    auto rB = dB.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, in);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes);
    Director10 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 500; ++i) {
        Input10 h; h.input9.input8.input7.holdSec = 0.1;
        h.minuteOfDay = 22 * 60;
        dirPerf.preview(perf(d2::Section::Chorus, 0.8, i * 100), sig,
                        taste, op, i * 100, 0.5, 0.5, {}, h);
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director10 perf: 500 previews in " << ms << " ms\n";
    CHECK(ms < 30000);  // generous: parallel agent builds on this VM

    std::string report = coverageReport10();
    for (const char* needle : {"thermal:", "curfew:", "haze:",
                               "righealth:", "pipeline:"})
        CHECK(report.find(needle) != std::string::npos);
}

int main() {
    testThermal();
    testCurfew();
    testHaze();
    testRigHealth();
    testPipeline();
    std::cout << "director10: " << (g_checks - g_failures) << "/"
              << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
