// LUMEN director11 tests: weather, capture, supply, changeover,
// composed pipeline. Demo/virtual only — intents are data.
// Build: g++ -std=c++20 -Iinclude src/director2/*.cpp src/director3/*.cpp
//        src/director4/*.cpp src/director5/*.cpp src/director6/*.cpp
//        src/director7/*.cpp src/director8/*.cpp src/director9/*.cpp
//        src/director10/*.cpp src/director11/*.cpp
//        tests/director11/main.cpp -o /tmp/director11_tests
#include "lumen/director11/director11.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::director11;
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

static void testWeather() {
    WeatherConfig cfg; CHECK(cfg.valid());
    cfg.windHardMs = cfg.windSoftMs; CHECK(!cfg.valid());
    cfg = {}; cfg.lightningSpeechFloor = 0.1; CHECK(!cfg.valid());
    cfg = {}; cfg.rainHardMmH = 1; CHECK(!cfg.valid());
    cfg = {};

    // Unknown conditions: labelled, tightens nothing.
    WeatherGuard g;
    auto unk = g.gate(look(0.9, 0.6, 2), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "weather:conditions_unknown"));
    // Calm known conditions: untouched, within budget.
    WeatherInput calm; calm.windMs = 3; calm.rainMmH = 0;
    calm.lightningKm = 40;
    auto ok = g.gate(look(0.9), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9));
    CHECK(has(ok.codes, "weather:within_weather_budget"));

    // Wind ramps the movement cap down monotonically to its floor.
    WeatherInput breeze; breeze.windMs = 11;  // halfway soft->hard
    WeatherInput storm; storm.windMs = 20;
    double capBreeze = weatherVerdict(breeze, cfg).movementCap;
    double capStorm = weatherVerdict(storm, cfg).movementCap;
    CHECK(capBreeze < 1.0 && capBreeze > capStorm);
    CHECK(near(capStorm, cfg.windMovementCapHard));
    d2::Intent fast = look(0.9); fast.movementSpeed = 0.9;
    fast.movementAmplitude = 0.9;
    auto windy = g.gate(fast, d3::Situation19::Drop, storm);
    checkTightenOnly(fast, windy.intent);
    CHECK(near(windy.intent.movementSpeed, cfg.windMovementCapHard));
    CHECK(near(windy.intent.intensity, 0.9));  // wind never dims
    CHECK(has(windy.codes, "weather:movement_capped_wind"));
    CHECK(has(windy.codes, "weather:storm_wind_labelled"));

    // Rain caps contrast/saturation; heavy rain caps audience.
    WeatherInput rain; rain.rainMmH = 5;
    d2::Intent sat = look(0.9); sat.saturation = 0.95; sat.contrast = 0.9;
    auto wet = g.gate(sat, d3::Situation19::Chorus, rain);
    checkTightenOnly(sat, wet.intent);
    CHECK(near(wet.intent.contrast, cfg.rainContrastCap));
    CHECK(near(wet.intent.saturation, cfg.rainSaturationCap));
    CHECK(near(wet.intent.zoneWeight(d2::kZoneAudience, 0), 0.4));
    WeatherInput heavy; heavy.rainMmH = 20;
    auto soaked = g.gate(sat, d3::Situation19::Chorus, heavy);
    CHECK(near(soaked.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.rainAudienceCap));
    CHECK(has(soaked.codes, "weather:audience_capped_heavy_rain"));

    // Lightning near: strobe removed, derate, audience/movement
    // caps; speech floor; house never dimmed; emergency exact.
    WeatherInput bolt; bolt.lightningKm = 5;
    auto struck = g.gate(look(1, 0.6, 3), d3::Situation19::Drop, bolt);
    checkTightenOnly(look(1, 0.6, 3), struck.intent);
    CHECK(near(struck.intent.intensity, cfg.lightningFactor));
    CHECK(near(struck.intent.strobeHz, 0));
    CHECK(struck.intent.movement != d2::Movement::StrobeBurst);
    CHECK(near(struck.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.lightningAudienceCap));
    CHECK(has(struck.codes, "weather:lightning_derated"));
    auto speech = g.gate(look(1), d3::Situation19::Speech, bolt);
    CHECK(near(speech.intent.intensity, cfg.lightningSpeechFloor));
    CHECK(has(speech.codes, "weather:speech_floor_applied"));
    auto house = g.gate(look(0.9, 0.6, 2),
                        d3::Situation19::Intermission, bolt);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, 0));
    auto em = g.gate(look(1, 0.6, 2), d3::Situation19::Emergency, bolt);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 2));
    CHECK(em.verdict.lightningNear);  // report still honest
    auto bo = g.gate(look(0, 0.6, 2), d3::Situation19::Chorus, bolt);
    CHECK(near(bo.intent.intensity, 0) && near(bo.intent.strobeHz, 0));
    CHECK(has(bo.codes, "weather:blackout_held"));

    // Ledger: bands counted, dt clamped/invalid, emergency skipped.
    WeatherGuard ledger;
    WeatherInput all; all.windMs = 16; all.rainMmH = 12;
    all.lightningKm = 8;
    auto obs = ledger.observe(d3::Situation19::Drop, 30, all);
    CHECK(near(obs.windySec, 30) && near(obs.rainSec, 30));
    CHECK(near(obs.lightningSec, 30) && near(obs.peakWindMs, 16));
    auto clamped = ledger.observe(d3::Situation19::Drop, 3600, all);
    CHECK(has(clamped.codes, "weather:dt_clamped"));
    CHECK(near(clamped.observedSec, 30 + cfg.maxDtSec));
    auto bad = ledger.observe(d3::Situation19::Drop, -1, all);
    CHECK(has(bad.codes, "weather:invalid_dt_ignored"));
    double before = ledger.state().observedSec;
    ledger.observe(d3::Situation19::Emergency, 30, all);
    CHECK(near(ledger.state().observedSec, before));

    auto parsed = WeatherGuard::parse(ledger.serialize());
    CHECK(parsed && near(parsed->state().windySec,
                         ledger.state().windySec));
    CHECK(!WeatherGuard::parse("junk"));
    CHECK(!WeatherGuard::parse(ledger.serialize() + " extra"));
    CHECK(!WeatherGuard::parse("lumen-weather11 1 10 99 0 0 0"));
    ledger.reset();
    CHECK(near(ledger.state().observedSec, 0));
    CHECK(ledger.summary().find("weather") == 0);
}

static void testCapture() {
    CaptureConfig cfg; CHECK(cfg.valid());
    cfg.strobeFractionOfFps = 0; CHECK(!cfg.valid());
    cfg = {}; cfg.aliasToleranceHz = 99; CHECK(!cfg.valid());
    cfg = {};

    CHECK(isStandardFps(25) && isStandardFps(23.976) &&
          isStandardFps(59.94));
    CHECK(!isStandardFps(17) &&
          !isStandardFps(std::numeric_limits<double>::quiet_NaN()));

    // Unknown chain: labelled, untouched. Invalid fps likewise.
    auto unk = applyCapture(look(0.9, 0.6, 8), d3::Situation19::Drop,
                            {}, cfg);
    CHECK(near(unk.intent.strobeHz, 8));
    CHECK(has(unk.codes, "capture:chain_unknown"));
    CaptureInput bad; bad.known = true; bad.fps = 3;
    auto badG = applyCapture(look(0.9, 0.6, 8), d3::Situation19::Drop,
                             bad, cfg);
    CHECK(near(badG.intent.strobeHz, 8));
    CHECK(has(badG.codes, "capture:invalid_input_labelled"));

    // 25 fps / 50 Hz: cap = 6.25; a strobe on the 25/4 alias band
    // snaps down out of it; above-cap strobe is capped.
    CaptureInput cam; cam.known = true; cam.fps = 25; cam.mainsHz = 50;
    cam.hdr = true;
    auto verdict = captureVerdict(cam, cfg);
    CHECK(verdict.known && verdict.standardFps &&
          !verdict.mainsMismatch);
    CHECK(near(verdict.strobeCapHz, 6.25));
    CHECK(near(aliasSafeStrobeHz(6.25, cam, cfg),
               6.25 - cfg.aliasToleranceHz));
    CHECK(near(aliasSafeStrobeHz(2.0, cam, cfg), 2.0));
    CHECK(aliasSafeStrobeHz(20, cam, cfg) <= verdict.strobeCapHz);
    CHECK(near(aliasSafeStrobeHz(0, cam, cfg), 0));
    auto snapped = applyCapture(look(0.9, 0.6, 6.25),
                                d3::Situation19::Drop, cam, cfg);
    checkTightenOnly(look(0.9, 0.6, 6.25), snapped.intent);
    CHECK(snapped.intent.strobeHz < 6.25);
    CHECK(has(snapped.codes, "capture:strobe_alias_snapped"));

    // Mains mismatch halves the cap and is labelled.
    CaptureInput clash = cam; clash.mainsHz = 60;
    auto clashV = captureVerdict(clash, cfg);
    CHECK(clashV.mainsMismatch);
    CHECK(near(clashV.strobeCapHz, 6.25 * cfg.mismatchFactor));
    auto clashG = applyCapture(look(0.9, 0.6, 6),
                               d3::Situation19::Drop, clash, cfg);
    CHECK(clashG.intent.strobeHz <= clashV.strobeCapHz + 1e-9);
    CHECK(has(clashG.codes, "capture:mains_mismatch_labelled"));

    // SDR ceilings, LED-wall contrast, skin tone, rolling shutter.
    CaptureInput sdr = cam; sdr.hdr = false; sdr.ledWall = true;
    sdr.rollingShutter = true;
    d2::Intent sat = look(0.9); sat.saturation = 0.95; sat.contrast = 0.9;
    sat.movementSpeed = 0.9;
    auto sdrG = applyCapture(sat, d3::Situation19::Chorus, sdr, cfg);
    checkTightenOnly(sat, sdrG.intent);
    CHECK(near(sdrG.intent.saturation, cfg.sdrSaturationCap));
    CHECK(near(sdrG.intent.contrast, cfg.ledWallContrastCap));
    CHECK(near(sdrG.intent.movementSpeed,
               cfg.rollingMovementSpeedCap));
    auto solo = applyCapture(sat, d3::Situation19::Solo, sdr, cfg);
    CHECK(near(solo.intent.saturation, cfg.skinSaturationCap));
    CHECK(has(solo.codes, "capture:saturation_capped_skin_tone"));
    // HDR chain: no SDR ceilings.
    auto hdrG = applyCapture(sat, d3::Situation19::Chorus, cam, cfg);
    CHECK(near(hdrG.intent.saturation, 0.95));

    // House never dimmed (strobe cap binds); emergency exact;
    // blackout held.
    auto house = applyCapture(look(0.9, 0.6, 20),
                              d3::Situation19::PostShow, cam, cfg);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(house.intent.strobeHz <= verdict.strobeCapHz + 1e-9);
    auto em = applyCapture(look(1, 0.6, 20),
                           d3::Situation19::Emergency, cam, cfg);
    CHECK(near(em.intent.strobeHz, 20));
    auto bo = applyCapture(look(0), d3::Situation19::Chorus, cam, cfg);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "capture:blackout_held"));
}

static void testSupply() {
    SupplyConfig cfg; CHECK(cfg.valid());
    cfg.brownoutHardPct = cfg.brownoutSoftPct; CHECK(!cfg.valid());
    cfg = {}; cfg.criticalReserveBelow = 0.5; CHECK(!cfg.valid());
    cfg = {};
    for (SupplySource s : {SupplySource::Unknown, SupplySource::Mains,
                           SupplySource::Generator, SupplySource::Ups,
                           SupplySource::Battery})
        CHECK(parseSupplySource(toString(s)) == s);
    CHECK(!parseSupplySource("solar"));

    SupplyGuard g;
    auto unk = g.gate(look(0.9, 0.6, 2), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9));
    CHECK(has(unk.codes, "supply:source_unknown"));
    SupplyInput mains; mains.source = SupplySource::Mains;
    mains.voltageDeviationPct = 2;
    auto ok = g.gate(look(0.9), d3::Situation19::Chorus, mains);
    CHECK(near(ok.intent.intensity, 0.9));
    CHECK(has(ok.codes, "supply:within_supply_budget"));

    // Brownout ramp is monotonic; deep brownout floors + no strobe.
    SupplyInput sag = mains; sag.voltageDeviationPct = 10;
    SupplyInput deep = mains; deep.voltageDeviationPct = 20;
    double fSag = supplyVerdict(sag, cfg).factor;
    CHECK(fSag < 1.0 && fSag > cfg.minFactor);
    CHECK(near(supplyVerdict(deep, cfg).factor, cfg.minFactor));
    auto deepG = g.gate(look(1, 0.6, 3), d3::Situation19::Drop, deep);
    checkTightenOnly(look(1, 0.6, 3), deepG.intent);
    CHECK(near(deepG.intent.intensity, cfg.minFactor));
    CHECK(near(deepG.intent.strobeHz, 0));
    CHECK(has(deepG.codes, "supply:deep_brownout_derated"));
    CHECK(has(deepG.codes, "supply:unmet_supply_demand"));
    auto speech = g.gate(look(1), d3::Situation19::Speech, deep);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));

    // Generator headroom; reserve slope; critical floor + caps.
    SupplyInput gen; gen.source = SupplySource::Generator;
    gen.reserveFraction = 0.8;
    auto genG = g.gate(look(1), d3::Situation19::Chorus, gen);
    CHECK(near(genG.intent.intensity, cfg.generatorCap));
    CHECK(has(genG.codes, "supply:generator_headroom_cap"));
    SupplyInput low = gen; low.reserveFraction = 0.175;  // mid-ramp
    double fLow = supplyVerdict(low, cfg).factor;
    CHECK(fLow < cfg.generatorCap && fLow > cfg.minFactor);
    SupplyInput crit; crit.source = SupplySource::Battery;
    crit.reserveFraction = 0.05;
    auto critG = g.gate(look(1, 0.6, 3), d3::Situation19::Drop, crit);
    checkTightenOnly(look(1, 0.6, 3), critG.intent);
    CHECK(near(critG.intent.intensity, cfg.minFactor));
    CHECK(near(critG.intent.strobeHz, 0));
    CHECK(near(critG.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.criticalAudienceCap));
    CHECK(has(critG.codes, "supply:critical_reserve_derated"));

    // House never dimmed; emergency exact; blackout held.
    auto house = g.gate(look(0.9, 0.6, 2),
                        d3::Situation19::Intermission, deep);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, 0));
    auto em = g.gate(look(1, 0.6, 2), d3::Situation19::Emergency, deep);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 2));
    CHECK(em.verdict.deepBrownout);
    auto bo = g.gate(look(0), d3::Situation19::Chorus, deep);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "supply:blackout_held"));

    // Ledger + serialize/parse.
    SupplyGuard ledger;
    auto obs = ledger.observe(look(0.5), d3::Situation19::Chorus, 20,
                              deep);
    CHECK(near(obs.brownoutSec, 20) && near(obs.loadSec, 10));
    CHECK(near(obs.peakDeviationPct, 20));
    auto clamped = ledger.observe(look(1), d3::Situation19::Chorus,
                                  3600, crit);
    CHECK(has(clamped.codes, "supply:dt_clamped"));
    CHECK(near(clamped.lowReserveSec, cfg.maxDtSec));
    auto bad = ledger.observe(look(1), d3::Situation19::Chorus, -2,
                              crit);
    CHECK(has(bad.codes, "supply:invalid_dt_ignored"));
    auto parsed = SupplyGuard::parse(ledger.serialize());
    CHECK(parsed && near(parsed->state().loadSec,
                         ledger.state().loadSec));
    CHECK(!SupplyGuard::parse("junk"));
    CHECK(!SupplyGuard::parse(ledger.serialize() + " extra"));
    CHECK(!SupplyGuard::parse("lumen-supply11 1 10 99 0 0 0"));
    ledger.reset();
    CHECK(near(ledger.state().observedSec, 0));
    CHECK(ledger.summary().find("supply") == 0);
}

static void testChangeover() {
    ChangeoverConfig cfg; CHECK(cfg.valid());
    cfg.speechCapFloor = 0.1; CHECK(!cfg.valid());
    cfg = {}; cfg.overrunFactor = 0; CHECK(!cfg.valid());
    cfg = {};
    for (ChangeoverPhase p :
         {ChangeoverPhase::Unknown, ChangeoverPhase::Show,
          ChangeoverPhase::Changeover, ChangeoverPhase::Soundcheck,
          ChangeoverPhase::LineCheck})
        CHECK(parseChangeoverPhase(toString(p)) == p);
    CHECK(!parseChangeoverPhase("rigging"));

    ChangeoverGuard g;
    auto unk = g.gate(look(0.9, 0.6, 2), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9));
    CHECK(has(unk.codes, "changeover:phase_unknown"));
    // Unknown never erases a known crew state.
    CHECK(g.setPhase(ChangeoverPhase::Changeover));
    CHECK(!g.setPhase(ChangeoverPhase::Unknown));
    CHECK(g.phase() == ChangeoverPhase::Changeover);
    CHECK(!g.setPhase(ChangeoverPhase::Changeover));  // no transition
    CHECK(g.state().transitions == 1);

    // Changeover: work-light caps, strobe removed, shortfall
    // labelled and house weight never raised.
    d2::Intent in = look(1, 0.6, 3); in.saturation = 0.9;
    in.movementSpeed = 0.9; in.movementAmplitude = 0.9;
    auto crew = g.gate(in, d3::Situation19::Chorus, {});
    checkTightenOnly(in, crew.intent);
    CHECK(near(crew.intent.intensity, cfg.changeoverIntensityCap));
    CHECK(near(crew.intent.strobeHz, 0));
    CHECK(near(crew.intent.movementSpeed, cfg.changeoverMovementCap));
    CHECK(near(crew.intent.saturation, cfg.changeoverSaturationCap));
    CHECK(near(crew.intent.zoneWeight(d2::kZoneAudience, 0),
               cfg.changeoverAudienceCap));
    CHECK(crew.unmetWorkLight);  // house 0.1 < floor 0.5
    CHECK(near(crew.intent.zoneWeight(d2::kZoneHouse, 0), 0.1));
    CHECK(has(crew.codes, "changeover:unmet_work_light_demand"));
    // Speech announcements keep the higher cap.
    auto speech = g.gate(look(1), d3::Situation19::Speech, {});
    CHECK(near(speech.intent.intensity, cfg.speechCapFloor));
    // Overrun tightens further.
    ChangeoverInput over; over.remainingKnown = true;
    over.minutesRemaining = -5;
    auto overG = g.gate(look(1), d3::Situation19::Chorus, over);
    CHECK(overG.overrun);
    CHECK(near(overG.intent.intensity,
               cfg.changeoverIntensityCap * cfg.overrunFactor));
    CHECK(has(overG.codes, "changeover:overrun_tightened"));

    // Soundcheck / line check / show via per-tick phase input.
    ChangeoverGuard g2;
    ChangeoverInput sc; sc.phase = ChangeoverPhase::Soundcheck;
    auto scG = g2.gate(look(1, 0.6, 2), d3::Situation19::Chorus, sc);
    CHECK(near(scG.intent.intensity, cfg.soundcheckIntensityCap));
    CHECK(near(scG.intent.strobeHz, 0));
    ChangeoverInput lc; lc.phase = ChangeoverPhase::LineCheck;
    auto lcG = g2.gate(look(1, 0.6, 3), d3::Situation19::Chorus, lc);
    CHECK(near(lcG.intent.intensity, cfg.lineCheckIntensityCap));
    CHECK(near(lcG.intent.strobeHz, cfg.lineCheckStrobeCapHz));
    ChangeoverInput show; show.phase = ChangeoverPhase::Show;
    auto showG = g2.gate(look(1, 0.6, 3), d3::Situation19::Drop, show);
    CHECK(near(showG.intent.intensity, 1));
    CHECK(has(showG.codes, "changeover:show_phase"));

    // House never dimmed; emergency exact; blackout held with the
    // work-light shortfall still labelled.
    auto house = g.gate(look(0.9, 0.6, 2),
                        d3::Situation19::Intermission, {});
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, 0));
    auto em = g.gate(look(1, 0.6, 2), d3::Situation19::Emergency, {});
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 2));
    auto bo = g.gate(look(0), d3::Situation19::Chorus, {});
    CHECK(near(bo.intent.intensity, 0));
    CHECK(bo.unmetWorkLight);
    CHECK(has(bo.codes, "changeover:blackout_held"));

    // Ledger + serialize/parse.
    ChangeoverGuard ledger;
    ledger.setPhase(ChangeoverPhase::Changeover);
    auto obs = ledger.observe(d3::Situation19::Chorus, 120, over);
    CHECK(near(obs.changeoverSec, 120) && near(obs.overrunSec, 120));
    auto clamped = ledger.observe(d3::Situation19::Chorus, 99999, {});
    CHECK(has(clamped.codes, "changeover:dt_clamped"));
    auto parsed = ChangeoverGuard::parse(ledger.serialize());
    CHECK(parsed && parsed->phase() == ChangeoverPhase::Changeover);
    CHECK(near(parsed->state().overrunSec, 120));
    CHECK(!ChangeoverGuard::parse("junk"));
    CHECK(!ChangeoverGuard::parse(ledger.serialize() + " extra"));
    CHECK(!ChangeoverGuard::parse(
        "lumen-changeover11 1 bogus 0 0 0 0 0 0"));
    ledger.reset();
    CHECK(ledger.phase() == ChangeoverPhase::Unknown);
    CHECK(ledger.summary().find("changeover") == 0);
}

static void testPipeline() {
    Director11Config cfg; CHECK(cfg.valid());
    cfg.weather.windHardMs = 1; CHECK(!cfg.valid());
    cfg = {};
    cfg.director10.director9.director8.director7.director6.director5
        .director4.initialLevel = d4::AutonomyLevel::Auto;
    d3::Signals3 sig;
    d2::TasteProfile taste;
    d2::OperatorState op;

    // All-unknown extras: labelled passthrough of director10.
    Director11 dir(cfg);
    Input11 in;
    in.input10.input9.input8.input7.holdSec = 2;
    in.input10.minuteOfDay = 21 * 60;
    auto pv = dir.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                          taste, op, 10000, 0.5, 0.5, {}, in);
    checkTightenOnly(pv.base.finalIntent, pv.finalIntent);
    CHECK(pv.explanation.find("director11") == 0);
    CHECK(has(pv.codes, "weather:conditions_unknown"));
    CHECK(has(pv.codes, "capture:chain_unknown"));
    CHECK(has(pv.codes, "supply:source_unknown"));
    CHECK(has(pv.codes, "changeover:phase_unknown"));
    CHECK(near(pv.finalIntent.intensity, pv.base.finalIntent.intensity));

    // Lightning + changeover this tick derates vs the calm tick
    // (fresh directors, identical inputs).
    Input11 storm = in;
    storm.weather.lightningKm = 4;
    storm.changeover.phase = ChangeoverPhase::Changeover;
    storm.supply.source = SupplySource::Battery;
    storm.supply.reserveFraction = 0.05;
    storm.capture.known = true; storm.capture.fps = 25;
    storm.capture.mainsHz = 50;
    Director11 dirCalm(cfg), dirStorm(cfg);
    auto pCalm = dirCalm.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {},
                                 in);
    auto pStorm = dirStorm.preview(
        perf(d2::Section::Chorus, 0.85, 10000), sig, taste, op, 10000,
        0.5, 0.5, {}, storm);
    checkTightenOnly(pStorm.base.finalIntent, pStorm.finalIntent);
    CHECK(pStorm.changeover.phase == ChangeoverPhase::Changeover);
    CHECK(pStorm.capture.known);
    if (pCalm.finalIntent.intensity > 0)
        CHECK(pStorm.finalIntent.intensity <
              pCalm.finalIntent.intensity);
    // Stored crew phase survives an unreported tick; reset clears it.
    auto pNext = dirStorm.preview(perf(d2::Section::Chorus, 0.85, 12000),
                                  sig, taste, op, 12000, 0.5, 0.5, {},
                                  in);
    CHECK(pNext.changeover.phase == ChangeoverPhase::Changeover);
    dirStorm.reset();
    CHECK(dirStorm.changeover().phase() == ChangeoverPhase::Unknown);
    CHECK(near(dirStorm.weather().state().observedSec, 0));

    // Emergency beats weather/supply/changeover; blackout held.
    Director11 dirEm(cfg);
    auto emSit = perf(d2::Section::Chorus, 0.9, 20000);
    emSit.emergency = true;
    auto pEm = dirEm.preview(emSit, sig, taste, op, 20000, 0.5, 0.5,
                             {}, storm);
    CHECK(pEm.finalIntent.zoneWeight(d2::kZoneHouse, 0) >= 0.99);
    CHECK(pEm.grantedVirtual());
    d2::OperatorState blackOp; blackOp.blackout = true;
    Director11 dirBo(cfg);
    auto pBo = dirBo.preview(perf(d2::Section::Drop, 0.95, 30000), sig,
                             taste, blackOp, 30000, 0.5, 0.5, {}, storm);
    CHECK(near(pBo.finalIntent.intensity, 0));

    // Disabled stages honoured and labelled; final == director10.
    Director11Config off = cfg;
    off.enableWeather = off.enableCapture = off.enableSupply =
        off.enableChangeover = false;
    Director11 dirOff(off);
    auto pOff = dirOff.preview(perf(d2::Section::Chorus, 0.85, 10000),
                               sig, taste, op, 10000, 0.5, 0.5, {},
                               storm);
    for (const char* code : {"weather:disabled", "capture:disabled",
                             "supply:disabled", "changeover:disabled"})
        CHECK(has(pOff.codes, code));
    CHECK(near(pOff.finalIntent.intensity,
               pOff.base.finalIntent.intensity));

    // Forwarding smoke: teach + plan + venue + rig health + phase.
    Director11 dirT(cfg);
    CHECK(dirT.teach(d3::Situation19::Chorus,
                     d7::TeachVerdict::TooBright, 1000));
    d8::PlanCue cue; cue.id = "v1"; cue.atMs = 0;
    cue.expected = d3::Situation19::Verse;
    std::vector<std::string> errs;
    CHECK(dirT.setPlan({cue}, &errs));
    dirT.clearPlan();
    dirT.setVenue(d9::VenueKind9::Theatre);
    CHECK(dirT.director10().director9().venue() ==
          d9::VenueKind9::Theatre);
    CHECK(dirT.setZoneHealth({{"front", 0.8, 10, 2}}));
    dirT.clearZoneHealth();
    CHECK(dirT.setChangeoverPhase(ChangeoverPhase::Soundcheck));
    CHECK(dirT.changeover().phase() == ChangeoverPhase::Soundcheck);

    // Full seeded scenario: weather/supply worsening, changeover
    // at the end; trace audit clean.
    Director11 dirShow(cfg);
    d7::ScenarioConfig sc; sc.seed = 11; sc.ticks = 96;
    sc.includeEmergency = true;
    std::vector<d7::TraceEntry> trace;
    int tick = 0;
    for (auto& t : d7::generateScenario(sc)) {
        Input11 h;
        h.input10.input9.input8.input7.holdSec = 1;
        h.input10.minuteOfDay = 21 * 60 + tick;
        h.weather.windMs = 4.0 + tick * 0.15;      // rising wind
        h.weather.rainMmH = tick > 60 ? 6.0 : 0.0;
        h.capture.known = true; h.capture.fps = 25;
        h.capture.mainsHz = 50;
        h.supply.source = SupplySource::Generator;
        h.supply.reserveFraction = 1.0 - tick * 0.008;  // draining
        h.changeover.phase = tick >= 88
                                 ? ChangeoverPhase::Changeover
                                 : ChangeoverPhase::Show;
        auto p = dirShow.preview(t.situation, t.signals, taste, op,
                                 t.nowMs, 0.5, 0.5, {}, h);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        trace.push_back({p.base.base.base.base.base.base.base.base.kind,
                         p.base.finalIntent, p.finalIntent, t.nowMs,
                         p.grantedVirtual()});
        ++tick;
    }
    auto rep = d7::auditTrace(trace);
    if (!rep.ok()) std::cerr << rep.summary() << "\n";
    CHECK(rep.ok());
    CHECK(dirShow.weather().state().windySec > 0);
    CHECK(dirShow.changeover().state().changeoverSec > 0);

    // Determinism + perf smoke.
    Director11 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, storm);
    auto rB = dB.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, storm);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes);
    Director11 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 500; ++i) {
        Input11 h = storm;
        h.input10.input9.input8.input7.holdSec = 0.1;
        dirPerf.preview(perf(d2::Section::Chorus, 0.8, i * 100), sig,
                        taste, op, i * 100, 0.5, 0.5, {}, h);
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director11 perf: 500 previews in " << ms << " ms\n";
    CHECK(ms < 30000);  // generous: parallel agent builds on this VM

    std::string report = coverageReport11();
    for (const char* needle : {"weather:", "capture:", "supply:",
                               "changeover:", "pipeline:"})
        CHECK(report.find(needle) != std::string::npos);
}

int main() {
    testWeather();
    testCapture();
    testSupply();
    testChangeover();
    testPipeline();
    std::cout << "director11: " << (g_checks - g_failures) << "/"
              << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
