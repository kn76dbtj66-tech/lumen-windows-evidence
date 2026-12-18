// LUMEN director17 tests: surtitle, pit, wristband, followspot,
// composed pipeline. Demo/virtual only -- intents are data, no text
// is displayed, no musician lit, no wristband driven, no followspot
// aimed, and no camera is required or read.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/director2/*.cpp ... src/director16/*.cpp
//        src/director17/*.cpp tests/director17/main.cpp
//        -o /tmp/director17_tests
#include "lumen/director17/director17.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::director17;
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
    in.zoneWeights[d2::kZoneCenter] = 0.85;
    in.zoneWeights[d2::kZoneOverhead] = 0.8;
    in.zoneWeights[d2::kZoneBack] = 0.7;
    in.zoneWeights[d2::kZoneAudience] = 0.6;
    in.zoneWeights[d2::kZoneFloor] = 0.65;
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


static void testSurtitle() {
    SurtitleConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.overheadCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    SurtitleConfig bad; bad.soft = -1;
    CHECK(SurtitleGuard(bad).config().valid());  // falls back to defaults

    SurtitleGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "surtitle:surtitle_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    SurtitleInput modOnly; modOnly.readingShare = 1;
    CHECK(!surtitleVerdict(modOnly, cfg).known);
    SurtitleInput nanIn; nanIn.surtitleProminence = kNaN;
    CHECK(!surtitleVerdict(nanIn, cfg).known);
    SurtitleInput over; over.surtitleProminence = 2;
    CHECK(!surtitleVerdict(over, cfg).known);
    SurtitleInput neg; neg.surtitleProminence = -5;
    CHECK(!surtitleVerdict(neg, cfg).known);

    SurtitleInput calm; calm.surtitleProminence = 0.05;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "surtitle:within_surtitle_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    SurtitleInput mid; mid.surtitleProminence = 0.35;
    SurtitleInput hard; hard.surtitleProminence = 0.6;
    auto vMid = surtitleVerdict(mid, cfg), vHard = surtitleVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    SurtitleInput tq; tq.surtitleProminence = 0.475;
    CHECK(near(surtitleVerdict(tq, cfg).severity, 0.75));
    CHECK(near(surtitleVerdict(tq, cfg).strobeCapHz,
               cfg.strobeCapHardHz + 0.5 * (8.0 - cfg.strobeCapHardHz)));
    // Modifier adds severity only with a non-zero primary, scaled.
    SurtitleInput boosted; boosted.surtitleProminence = 0.05; boosted.readingShare = 1;
    auto vB = surtitleVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    SurtitleInput halfBoost = boosted; halfBoost.readingShare = 0.5;
    CHECK(near(surtitleVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    SurtitleInput zeroPrim; zeroPrim.surtitleProminence = 0; zeroPrim.readingShare = 1;
    CHECK(near(surtitleVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!surtitleVerdict(zeroPrim, cfg).modifierApplied);
    SurtitleInput badMod; badMod.surtitleProminence = 0.05; badMod.readingShare = 7;
    CHECK(near(surtitleVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneOverhead, 0), cfg.overheadCapHard));
    CHECK(has(gated.codes, "surtitle:severe_labelled"));
    CHECK(has(gated.codes, "surtitle:strobe_capped_surtitle_text"));
    CHECK(has(gated.codes, "surtitle:intensity_derated_surtitle_text"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "surtitle:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "surtitle:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "surtitle:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "surtitle:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    SurtitleGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.surtitleSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakSurtitleProminence, 0.6));
    CHECK(has(st.codes, "surtitle:severe_surtitle_text"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "surtitle:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "surtitle:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "surtitle:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = SurtitleGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakSurtitleProminence, 0.6));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!SurtitleGuard::parse("lumen-surtitle17 2 1 1 1 1").has_value());
    CHECK(!SurtitleGuard::parse("lumen-surtitle17 1 1 2 0 0").has_value());
    CHECK(!SurtitleGuard::parse("lumen-surtitle17 1 1 1 1 2").has_value());
    CHECK(!SurtitleGuard::parse("junk").has_value());
    CHECK(!SurtitleGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakSurtitleProminence, -1));
}

static void testPit() {
    PitConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.frontCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    PitConfig bad; bad.soft = -1;
    CHECK(PitGuard(bad).config().valid());  // falls back to defaults

    PitGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "pit:pit_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    PitInput modOnly; modOnly.scoreShare = 1;
    CHECK(!pitVerdict(modOnly, cfg).known);
    PitInput nanIn; nanIn.pitShare = kNaN;
    CHECK(!pitVerdict(nanIn, cfg).known);
    PitInput over; over.pitShare = 2;
    CHECK(!pitVerdict(over, cfg).known);
    PitInput neg; neg.pitShare = -5;
    CHECK(!pitVerdict(neg, cfg).known);

    PitInput calm; calm.pitShare = 0.1;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "pit:within_pit_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    PitInput mid; mid.pitShare = 0.44999999999999996;
    PitInput hard; hard.pitShare = 0.7;
    auto vMid = pitVerdict(mid, cfg), vHard = pitVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    PitInput tq; tq.pitShare = 0.575;
    CHECK(near(pitVerdict(tq, cfg).severity, 0.75));
    CHECK(near(pitVerdict(tq, cfg).strobeCapHz,
               cfg.strobeCapHardHz + 0.5 * (8.0 - cfg.strobeCapHardHz)));
    // Modifier adds severity only with a non-zero primary, scaled.
    PitInput boosted; boosted.pitShare = 0.1; boosted.scoreShare = 1;
    auto vB = pitVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    PitInput halfBoost = boosted; halfBoost.scoreShare = 0.5;
    CHECK(near(pitVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    PitInput zeroPrim; zeroPrim.pitShare = 0; zeroPrim.scoreShare = 1;
    CHECK(near(pitVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!pitVerdict(zeroPrim, cfg).modifierApplied);
    PitInput badMod; badMod.pitShare = 0.1; badMod.scoreShare = 7;
    CHECK(near(pitVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneFront, 0), cfg.frontCapHard));
    CHECK(has(gated.codes, "pit:severe_labelled"));
    CHECK(has(gated.codes, "pit:strobe_capped_pit_occupancy"));
    CHECK(has(gated.codes, "pit:intensity_derated_pit_occupancy"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "pit:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "pit:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "pit:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "pit:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    PitGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.pitSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakPitShare, 0.7));
    CHECK(has(st.codes, "pit:severe_pit_occupancy"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "pit:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "pit:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "pit:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = PitGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakPitShare, 0.7));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!PitGuard::parse("lumen-pit17 2 1 1 1 1").has_value());
    CHECK(!PitGuard::parse("lumen-pit17 1 1 2 0 0").has_value());
    CHECK(!PitGuard::parse("lumen-pit17 1 1 1 1 2").has_value());
    CHECK(!PitGuard::parse("junk").has_value());
    CHECK(!PitGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakPitShare, -1));
}

static void testWristband() {
    WristbandConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.audienceCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    WristbandConfig bad; bad.soft = -1;
    CHECK(WristbandGuard(bad).config().valid());  // falls back to defaults

    WristbandGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "wristband:wristband_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    WristbandInput modOnly; modOnly.syncShare = 1;
    CHECK(!wristbandVerdict(modOnly, cfg).known);
    WristbandInput nanIn; nanIn.wristbandShare = kNaN;
    CHECK(!wristbandVerdict(nanIn, cfg).known);
    WristbandInput over; over.wristbandShare = 2;
    CHECK(!wristbandVerdict(over, cfg).known);
    WristbandInput neg; neg.wristbandShare = -5;
    CHECK(!wristbandVerdict(neg, cfg).known);

    WristbandInput calm; calm.wristbandShare = 0.125;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "wristband:within_wristband_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    WristbandInput mid; mid.wristbandShare = 0.525;
    WristbandInput hard; hard.wristbandShare = 0.8;
    auto vMid = wristbandVerdict(mid, cfg), vHard = wristbandVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    WristbandInput tq; tq.wristbandShare = 0.6625000000000001;
    CHECK(near(wristbandVerdict(tq, cfg).severity, 0.75));
    CHECK(near(wristbandVerdict(tq, cfg).strobeCapHz,
               cfg.strobeCapHardHz + 0.5 * (8.0 - cfg.strobeCapHardHz)));
    // Modifier adds severity only with a non-zero primary, scaled.
    WristbandInput boosted; boosted.wristbandShare = 0.125; boosted.syncShare = 1;
    auto vB = wristbandVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    WristbandInput halfBoost = boosted; halfBoost.syncShare = 0.5;
    CHECK(near(wristbandVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    WristbandInput zeroPrim; zeroPrim.wristbandShare = 0; zeroPrim.syncShare = 1;
    CHECK(near(wristbandVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!wristbandVerdict(zeroPrim, cfg).modifierApplied);
    WristbandInput badMod; badMod.wristbandShare = 0.125; badMod.syncShare = 7;
    CHECK(near(wristbandVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneAudience, 0), cfg.audienceCapHard));
    CHECK(has(gated.codes, "wristband:severe_labelled"));
    CHECK(has(gated.codes, "wristband:strobe_capped_wristband_glow"));
    CHECK(has(gated.codes, "wristband:intensity_derated_wristband_glow"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "wristband:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "wristband:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "wristband:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "wristband:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    WristbandGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.wristbandSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakWristbandShare, 0.8));
    CHECK(has(st.codes, "wristband:severe_wristband_glow"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "wristband:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "wristband:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "wristband:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = WristbandGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakWristbandShare, 0.8));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!WristbandGuard::parse("lumen-wristband17 2 1 1 1 1").has_value());
    CHECK(!WristbandGuard::parse("lumen-wristband17 1 1 2 0 0").has_value());
    CHECK(!WristbandGuard::parse("lumen-wristband17 1 1 1 1 2").has_value());
    CHECK(!WristbandGuard::parse("junk").has_value());
    CHECK(!WristbandGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakWristbandShare, -1));
}

static void testFollowspot() {
    FollowspotConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.frontCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    FollowspotConfig bad; bad.soft = -1;
    CHECK(FollowspotGuard(bad).config().valid());  // falls back to defaults

    FollowspotGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "followspot:followspot_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    FollowspotInput modOnly; modOnly.soloShare = 1;
    CHECK(!followspotVerdict(modOnly, cfg).known);
    FollowspotInput nanIn; nanIn.followspotShare = kNaN;
    CHECK(!followspotVerdict(nanIn, cfg).known);
    FollowspotInput over; over.followspotShare = 2;
    CHECK(!followspotVerdict(over, cfg).known);
    FollowspotInput neg; neg.followspotShare = -5;
    CHECK(!followspotVerdict(neg, cfg).known);

    FollowspotInput calm; calm.followspotShare = 0.1;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "followspot:within_followspot_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    FollowspotInput mid; mid.followspotShare = 0.475;
    FollowspotInput hard; hard.followspotShare = 0.75;
    auto vMid = followspotVerdict(mid, cfg), vHard = followspotVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    FollowspotInput tq; tq.followspotShare = 0.6125;
    CHECK(near(followspotVerdict(tq, cfg).severity, 0.75));
    CHECK(near(followspotVerdict(tq, cfg).strobeCapHz,
               cfg.strobeCapHardHz + 0.5 * (8.0 - cfg.strobeCapHardHz)));
    // Modifier adds severity only with a non-zero primary, scaled.
    FollowspotInput boosted; boosted.followspotShare = 0.1; boosted.soloShare = 1;
    auto vB = followspotVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    FollowspotInput halfBoost = boosted; halfBoost.soloShare = 0.5;
    CHECK(near(followspotVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    FollowspotInput zeroPrim; zeroPrim.followspotShare = 0; zeroPrim.soloShare = 1;
    CHECK(near(followspotVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!followspotVerdict(zeroPrim, cfg).modifierApplied);
    FollowspotInput badMod; badMod.followspotShare = 0.1; badMod.soloShare = 7;
    CHECK(near(followspotVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneFront, 0), cfg.frontCapHard));
    CHECK(has(gated.codes, "followspot:severe_labelled"));
    CHECK(has(gated.codes, "followspot:strobe_capped_followspot_carry"));
    CHECK(has(gated.codes, "followspot:intensity_derated_followspot_carry"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "followspot:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "followspot:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "followspot:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "followspot:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    FollowspotGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.followspotSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakFollowspotShare, 0.75));
    CHECK(has(st.codes, "followspot:severe_followspot_carry"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "followspot:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "followspot:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "followspot:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = FollowspotGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakFollowspotShare, 0.75));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!FollowspotGuard::parse("lumen-followspot17 2 1 1 1 1").has_value());
    CHECK(!FollowspotGuard::parse("lumen-followspot17 1 1 2 0 0").has_value());
    CHECK(!FollowspotGuard::parse("lumen-followspot17 1 1 1 1 2").has_value());
    CHECK(!FollowspotGuard::parse("junk").has_value());
    CHECK(!FollowspotGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakFollowspotShare, -1));
}

static void testTightenSweep() {
    // Every guard, swept over its input range and every kind that
    // matters, only ever tightens.
    SurtitleGuard sg; PitGuard pg;
    WristbandGuard wg; FollowspotGuard fg;
    for (double x = 0; x <= 1.0001; x += 0.1) {
        for (auto kind : {d3::Situation19::Chorus, d3::Situation19::Speech,
                          d3::Situation19::Intermission,
                          d3::Situation19::Drop}) {
            SurtitleInput si; si.surtitleProminence = x; si.readingShare = x;
            checkTightenOnly(look(1, 6), sg.gate(look(1, 6), kind, si).intent);
            PitInput pi; pi.pitShare = x; pi.scoreShare = x;
            checkTightenOnly(look(1, 6), pg.gate(look(1, 6), kind, pi).intent);
            WristbandInput wi; wi.wristbandShare = x; wi.syncShare = x;
            checkTightenOnly(look(1, 6), wg.gate(look(1, 6), kind, wi).intent);
            FollowspotInput fi; fi.followspotShare = x; fi.soloShare = x;
            checkTightenOnly(look(1, 6), fg.gate(look(1, 6), kind, fi).intent);
        }
    }
}

static void testPipeline() {
    Director17Config cfg; CHECK(cfg.valid());
    cfg.surtitle.hard = 0.05; CHECK(!cfg.valid());
    cfg = {};
    cfg.director16.director15.director14.director13.director12.director11
        .director10.director9.director8.director7.director6.director5
        .director4.initialLevel = d4::AutonomyLevel::Auto;
    d3::Signals3 sig;
    d2::TasteProfile taste;
    d2::OperatorState op;

    Input17 in;
    in.input16.input15.input14.input13.input12.input11.input10.input9
        .input8.input7.holdSec = 2;
    in.input16.input15.input14.input13.input12.input11.input10
        .minuteOfDay = 21 * 60;
    Director17 dir(cfg);
    auto pv = dir.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                          taste, op, 10000, 0.5, 0.5, {}, in);
    checkTightenOnly(pv.base.finalIntent, pv.finalIntent);
    CHECK(pv.explanation.find("director17") == 0);
    CHECK(pv.explanation.find("camera optional") != std::string::npos);
    CHECK(has(pv.codes, "surtitle:surtitle_unknown"));
    CHECK(has(pv.codes, "pit:pit_unknown"));
    CHECK(has(pv.codes, "wristband:wristband_unknown"));
    CHECK(has(pv.codes, "followspot:followspot_unknown"));
    CHECK(near(pv.finalIntent.intensity, pv.base.finalIntent.intensity));
    CHECK(near(pv.finalIntent.beamSpread, pv.base.finalIntent.beamSpread));

    // Every director17 stage engaged at once derates vs calm.
    Input17 hard = in;
    hard.surtitle.surtitleProminence = 0.9; hard.surtitle.readingShare = 0.8;
    hard.pit.pitShare = 0.9; hard.pit.scoreShare = 0.8;
    hard.wristband.wristbandShare = 0.95; hard.wristband.syncShare = 0.8;
    hard.followspot.followspotShare = 0.9; hard.followspot.soloShare = 0.8;
    Director17 dirCalm(cfg), dirHard(cfg);
    auto pCalm = dirCalm.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {}, in);
    auto pHard = dirHard.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {},
                                 hard);
    checkTightenOnly(pHard.base.finalIntent, pHard.finalIntent);
    CHECK(pHard.surtitle.severeSec > 0 && pHard.pit.severeSec > 0);
    CHECK(pHard.wristband.severeSec > 0 && pHard.followspot.severeSec > 0);
    if (pCalm.finalIntent.intensity > 0)
        CHECK(pHard.finalIntent.intensity < pCalm.finalIntent.intensity);
    dirHard.reset();
    CHECK(near(dirHard.surtitle().state().observedSec, 0));
    CHECK(near(dirHard.followspot().state().peakFollowspotShare, -1));

    // Emergency beats every stage; blackout held.
    Director17 dirEm(cfg);
    auto emSit = perf(d2::Section::Chorus, 0.9, 20000);
    emSit.emergency = true;
    auto pEm = dirEm.preview(emSit, sig, taste, op, 20000, 0.5, 0.5,
                             {}, hard);
    CHECK(pEm.finalIntent.zoneWeight(d2::kZoneHouse, 0) >= 0.99);
    CHECK(pEm.grantedVirtual());
    d2::OperatorState blackOp; blackOp.blackout = true;
    Director17 dirBo(cfg);
    auto pBo = dirBo.preview(perf(d2::Section::Drop, 0.95, 30000), sig,
                             taste, blackOp, 30000, 0.5, 0.5, {}, hard);
    CHECK(near(pBo.finalIntent.intensity, 0));

    // Disabled stages honoured and labelled; final == director16.
    Director17Config off = cfg;
    off.enableSurtitle = off.enablePit = off.enableWristband =
        off.enableFollowspot = false;
    Director17 dirOff(off);
    auto pOff = dirOff.preview(perf(d2::Section::Chorus, 0.85, 10000),
                               sig, taste, op, 10000, 0.5, 0.5, {},
                               hard);
    for (const char* code : {"surtitle:disabled", "pit:disabled",
                             "wristband:disabled", "followspot:disabled"})
        CHECK(has(pOff.codes, code));
    CHECK(near(pOff.finalIntent.intensity, pOff.base.finalIntent.intensity));
    CHECK(near(pOff.surtitle.observedSec, 0));

    // Forwarding smoke: teach + plan + venue + rig health + phase.
    Director17 dirT(cfg);
    CHECK(dirT.teach(d3::Situation19::Chorus,
                     d7::TeachVerdict::TooBright, 1000));
    d8::PlanCue cue; cue.id = "v1"; cue.atMs = 0;
    cue.expected = d3::Situation19::Verse;
    std::vector<std::string> errs;
    CHECK(dirT.setPlan({cue}, &errs));
    dirT.clearPlan();
    dirT.setVenue(d9::VenueKind9::Theatre);
    CHECK(dirT.director16().director15().director14().director13()
              .director12().director11().director10().director9().venue() ==
          d9::VenueKind9::Theatre);
    CHECK(dirT.setZoneHealth({{"front", 0.8, 10, 2}}));
    dirT.clearZoneHealth();
    CHECK(dirT.setChangeoverPhase(d11::ChangeoverPhase::Soundcheck));
    CHECK(dirT.director16().director15().director14().director13()
              .director12().director11().changeover().phase() ==
          d11::ChangeoverPhase::Soundcheck);

    // Full seeded scenario: text comes up, pit fills, wristbands
    // light, followspot takes the moment; audit clean.
    Director17 dirShow(cfg);
    d7::ScenarioConfig sc; sc.seed = 17; sc.ticks = 96;
    sc.includeEmergency = true;
    std::vector<d7::TraceEntry> trace;
    int tick = 0;
    for (auto& t : d7::generateScenario(sc)) {
        Input17 h;
        h.input16.input15.input14.input13.input12.input11.input10.input9
            .input8.input7.holdSec = 1;
        h.input16.input15.input14.input13.input12.input11.input10
            .minuteOfDay = 21 * 60 + tick;
        h.surtitle.surtitleProminence = tick * 0.01;
        h.pit.pitShare = tick * 0.009;
        h.wristband.wristbandShare = tick * 0.01;
        h.followspot.followspotShare = tick * 0.008;
        auto p = dirShow.preview(t.situation, t.signals, taste, op,
                                 t.nowMs, 0.5, 0.5, {}, h);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        trace.push_back(
            {p.base.base.base.base.base.base.base.base.base.base.base.base.base.base.kind,
             p.base.finalIntent, p.finalIntent, t.nowMs,
             p.grantedVirtual()});
        ++tick;
    }
    auto rep = d7::auditTrace(trace);
    if (!rep.ok()) std::cerr << rep.summary() << "\n";
    CHECK(rep.ok());
    CHECK(dirShow.surtitle().state().surtitleSec > 0);
    CHECK(dirShow.pit().state().pitSec > 0);
    CHECK(dirShow.wristband().state().wristbandSec > 0);
    CHECK(dirShow.followspot().state().followspotSec > 0);

    // Determinism + perf smoke.
    Director17 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, hard);
    auto rB = dB.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, hard);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes);
    Director17 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 500; ++i) {
        Input17 h = hard;
        h.input16.input15.input14.input13.input12.input11.input10.input9
            .input8.input7.holdSec = 0.1;
        dirPerf.preview(perf(d2::Section::Chorus, 0.8, i * 100), sig,
                        taste, op, i * 100, 0.5, 0.5, {}, h);
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director17 perf: 500 previews in " << ms << " ms\n";
    CHECK(ms < 30000);  // generous: parallel agent builds on this VM

    std::string report = coverageReport17();
    for (const char* needle : {"surtitle:", "pit:", "wristband:",
                               "followspot:", "pipeline:",
                               "camera optional"})
        CHECK(report.find(needle) != std::string::npos);
}

int main() {
    testSurtitle();
    testPit();
    testWristband();
    testFollowspot();
    testTightenSweep();
    testPipeline();
    std::cout << "director17: " << (g_checks - g_failures) << "/"
              << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
