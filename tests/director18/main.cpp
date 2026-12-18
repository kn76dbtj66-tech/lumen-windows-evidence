// LUMEN director18 tests: scrim, practical, mirrorball,
// footlight, composed pipeline. Demo/virtual only -- intents are
// data, no scrim revealed through, no practical switched, no
// mirrorball spun and no footlight raised, and no camera is
// required or read.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/director2/*.cpp ... src/director17/*.cpp
//        src/director18/*.cpp tests/director18/main.cpp
//        -o /tmp/director18_tests
#include "lumen/director18/director18.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::director18;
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


static void testScrim() {
    ScrimConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.frontCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    ScrimConfig bad; bad.soft = -1;
    CHECK(ScrimGuard(bad).config().valid());  // falls back to defaults

    ScrimGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "scrim:scrim_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    ScrimInput modOnly; modOnly.revealShare = 1;
    CHECK(!scrimVerdict(modOnly, cfg).known);
    ScrimInput nanIn; nanIn.scrimReliance = kNaN;
    CHECK(!scrimVerdict(nanIn, cfg).known);
    ScrimInput over; over.scrimReliance = 2;
    CHECK(!scrimVerdict(over, cfg).known);
    ScrimInput neg; neg.scrimReliance = -5;
    CHECK(!scrimVerdict(neg, cfg).known);

    ScrimInput calm; calm.scrimReliance = 0.075;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "scrim:within_scrim_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    ScrimInput mid; mid.scrimReliance = 0.4;
    ScrimInput hard; hard.scrimReliance = 0.65;
    auto vMid = scrimVerdict(mid, cfg), vHard = scrimVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    ScrimInput tq; tq.scrimReliance = 0.525;
    CHECK(near(scrimVerdict(tq, cfg).severity, 0.75));
    CHECK(near(scrimVerdict(tq, cfg).strobeCapHz,
               cfg.strobeCapHardHz + 0.5 * (8.0 - cfg.strobeCapHardHz)));
    // Modifier adds severity only with a non-zero primary, scaled.
    ScrimInput boosted; boosted.scrimReliance = 0.075; boosted.revealShare = 1;
    auto vB = scrimVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    ScrimInput halfBoost = boosted; halfBoost.revealShare = 0.5;
    CHECK(near(scrimVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    ScrimInput zeroPrim; zeroPrim.scrimReliance = 0; zeroPrim.revealShare = 1;
    CHECK(near(scrimVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!scrimVerdict(zeroPrim, cfg).modifierApplied);
    ScrimInput badMod; badMod.scrimReliance = 0.075; badMod.revealShare = 7;
    CHECK(near(scrimVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneFront, 0), cfg.frontCapHard));
    CHECK(has(gated.codes, "scrim:severe_labelled"));
    CHECK(has(gated.codes, "scrim:strobe_capped_scrim_reveal"));
    CHECK(has(gated.codes, "scrim:intensity_derated_scrim_reveal"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "scrim:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "scrim:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "scrim:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "scrim:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    ScrimGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.scrimSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakScrimReliance, 0.65));
    CHECK(has(st.codes, "scrim:severe_scrim_reveal"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "scrim:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "scrim:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "scrim:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = ScrimGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakScrimReliance, 0.65));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!ScrimGuard::parse("lumen-scrim18 2 1 1 1 1").has_value());
    CHECK(!ScrimGuard::parse("lumen-scrim18 1 1 2 0 0").has_value());
    CHECK(!ScrimGuard::parse("lumen-scrim18 1 1 1 1 2").has_value());
    CHECK(!ScrimGuard::parse("junk").has_value());
    CHECK(!ScrimGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakScrimReliance, -1));
}

static void testPractical() {
    PracticalConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.centerCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    PracticalConfig bad; bad.soft = -1;
    CHECK(PracticalGuard(bad).config().valid());  // falls back to defaults

    PracticalGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "practical:practical_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    PracticalInput modOnly; modOnly.flickerShare = 1;
    CHECK(!practicalVerdict(modOnly, cfg).known);
    PracticalInput nanIn; nanIn.practicalShare = kNaN;
    CHECK(!practicalVerdict(nanIn, cfg).known);
    PracticalInput over; over.practicalShare = 2;
    CHECK(!practicalVerdict(over, cfg).known);
    PracticalInput neg; neg.practicalShare = -5;
    CHECK(!practicalVerdict(neg, cfg).known);

    PracticalInput calm; calm.practicalShare = 0.1;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "practical:within_practical_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    PracticalInput mid; mid.practicalShare = 0.44999999999999996;
    PracticalInput hard; hard.practicalShare = 0.7;
    auto vMid = practicalVerdict(mid, cfg), vHard = practicalVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    PracticalInput tq; tq.practicalShare = 0.575;
    CHECK(near(practicalVerdict(tq, cfg).severity, 0.75));
    CHECK(near(practicalVerdict(tq, cfg).strobeCapHz,
               cfg.strobeCapHardHz + 0.5 * (8.0 - cfg.strobeCapHardHz)));
    // Modifier adds severity only with a non-zero primary, scaled.
    PracticalInput boosted; boosted.practicalShare = 0.1; boosted.flickerShare = 1;
    auto vB = practicalVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    PracticalInput halfBoost = boosted; halfBoost.flickerShare = 0.5;
    CHECK(near(practicalVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    PracticalInput zeroPrim; zeroPrim.practicalShare = 0; zeroPrim.flickerShare = 1;
    CHECK(near(practicalVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!practicalVerdict(zeroPrim, cfg).modifierApplied);
    PracticalInput badMod; badMod.practicalShare = 0.1; badMod.flickerShare = 7;
    CHECK(near(practicalVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneCenter, 0), cfg.centerCapHard));
    CHECK(has(gated.codes, "practical:severe_labelled"));
    CHECK(has(gated.codes, "practical:strobe_capped_practical_glow"));
    CHECK(has(gated.codes, "practical:intensity_derated_practical_glow"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "practical:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "practical:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "practical:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "practical:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    PracticalGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.practicalSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakPracticalShare, 0.7));
    CHECK(has(st.codes, "practical:severe_practical_glow"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "practical:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "practical:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "practical:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = PracticalGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakPracticalShare, 0.7));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!PracticalGuard::parse("lumen-practical18 2 1 1 1 1").has_value());
    CHECK(!PracticalGuard::parse("lumen-practical18 1 1 2 0 0").has_value());
    CHECK(!PracticalGuard::parse("lumen-practical18 1 1 1 1 2").has_value());
    CHECK(!PracticalGuard::parse("junk").has_value());
    CHECK(!PracticalGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakPracticalShare, -1));
}

static void testMirrorball() {
    MirrorballConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.overheadCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    MirrorballConfig bad; bad.soft = -1;
    CHECK(MirrorballGuard(bad).config().valid());  // falls back to defaults

    MirrorballGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "mirrorball:mirrorball_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    MirrorballInput modOnly; modOnly.rotationShare = 1;
    CHECK(!mirrorballVerdict(modOnly, cfg).known);
    MirrorballInput nanIn; nanIn.mirrorballShare = kNaN;
    CHECK(!mirrorballVerdict(nanIn, cfg).known);
    MirrorballInput over; over.mirrorballShare = 2;
    CHECK(!mirrorballVerdict(over, cfg).known);
    MirrorballInput neg; neg.mirrorballShare = -5;
    CHECK(!mirrorballVerdict(neg, cfg).known);

    MirrorballInput calm; calm.mirrorballShare = 0.05;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "mirrorball:within_mirrorball_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    MirrorballInput mid; mid.mirrorballShare = 0.35;
    MirrorballInput hard; hard.mirrorballShare = 0.6;
    auto vMid = mirrorballVerdict(mid, cfg), vHard = mirrorballVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    MirrorballInput tq; tq.mirrorballShare = 0.475;
    CHECK(near(mirrorballVerdict(tq, cfg).severity, 0.75));
    CHECK(near(mirrorballVerdict(tq, cfg).strobeCapHz,
               cfg.strobeCapHardHz + 0.5 * (8.0 - cfg.strobeCapHardHz)));
    // Modifier adds severity only with a non-zero primary, scaled.
    MirrorballInput boosted; boosted.mirrorballShare = 0.05; boosted.rotationShare = 1;
    auto vB = mirrorballVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    MirrorballInput halfBoost = boosted; halfBoost.rotationShare = 0.5;
    CHECK(near(mirrorballVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    MirrorballInput zeroPrim; zeroPrim.mirrorballShare = 0; zeroPrim.rotationShare = 1;
    CHECK(near(mirrorballVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!mirrorballVerdict(zeroPrim, cfg).modifierApplied);
    MirrorballInput badMod; badMod.mirrorballShare = 0.05; badMod.rotationShare = 7;
    CHECK(near(mirrorballVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneOverhead, 0), cfg.overheadCapHard));
    CHECK(has(gated.codes, "mirrorball:severe_labelled"));
    CHECK(has(gated.codes, "mirrorball:strobe_capped_mirrorball_scatter"));
    CHECK(has(gated.codes, "mirrorball:intensity_derated_mirrorball_scatter"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "mirrorball:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "mirrorball:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "mirrorball:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "mirrorball:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    MirrorballGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.mirrorballSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakMirrorballShare, 0.6));
    CHECK(has(st.codes, "mirrorball:severe_mirrorball_scatter"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "mirrorball:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "mirrorball:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "mirrorball:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = MirrorballGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakMirrorballShare, 0.6));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!MirrorballGuard::parse("lumen-mirrorball18 2 1 1 1 1").has_value());
    CHECK(!MirrorballGuard::parse("lumen-mirrorball18 1 1 2 0 0").has_value());
    CHECK(!MirrorballGuard::parse("lumen-mirrorball18 1 1 1 1 2").has_value());
    CHECK(!MirrorballGuard::parse("junk").has_value());
    CHECK(!MirrorballGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakMirrorballShare, -1));
}

static void testFootlight() {
    FootlightConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.frontCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    FootlightConfig bad; bad.soft = -1;
    CHECK(FootlightGuard(bad).config().valid());  // falls back to defaults

    FootlightGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "footlight:footlight_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    FootlightInput modOnly; modOnly.apronShare = 1;
    CHECK(!footlightVerdict(modOnly, cfg).known);
    FootlightInput nanIn; nanIn.footlightShare = kNaN;
    CHECK(!footlightVerdict(nanIn, cfg).known);
    FootlightInput over; over.footlightShare = 2;
    CHECK(!footlightVerdict(over, cfg).known);
    FootlightInput neg; neg.footlightShare = -5;
    CHECK(!footlightVerdict(neg, cfg).known);

    FootlightInput calm; calm.footlightShare = 0.1;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "footlight:within_footlight_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    FootlightInput mid; mid.footlightShare = 0.475;
    FootlightInput hard; hard.footlightShare = 0.75;
    auto vMid = footlightVerdict(mid, cfg), vHard = footlightVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    FootlightInput tq; tq.footlightShare = 0.6125;
    CHECK(near(footlightVerdict(tq, cfg).severity, 0.75));
    CHECK(near(footlightVerdict(tq, cfg).strobeCapHz,
               cfg.strobeCapHardHz + 0.5 * (8.0 - cfg.strobeCapHardHz)));
    // Modifier adds severity only with a non-zero primary, scaled.
    FootlightInput boosted; boosted.footlightShare = 0.1; boosted.apronShare = 1;
    auto vB = footlightVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    FootlightInput halfBoost = boosted; halfBoost.apronShare = 0.5;
    CHECK(near(footlightVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    FootlightInput zeroPrim; zeroPrim.footlightShare = 0; zeroPrim.apronShare = 1;
    CHECK(near(footlightVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!footlightVerdict(zeroPrim, cfg).modifierApplied);
    FootlightInput badMod; badMod.footlightShare = 0.1; badMod.apronShare = 7;
    CHECK(near(footlightVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneFront, 0), cfg.frontCapHard));
    CHECK(has(gated.codes, "footlight:severe_labelled"));
    CHECK(has(gated.codes, "footlight:strobe_capped_footlight_row"));
    CHECK(has(gated.codes, "footlight:intensity_derated_footlight_row"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "footlight:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "footlight:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "footlight:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "footlight:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    FootlightGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.footlightSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakFootlightShare, 0.75));
    CHECK(has(st.codes, "footlight:severe_footlight_row"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "footlight:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "footlight:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "footlight:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = FootlightGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakFootlightShare, 0.75));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!FootlightGuard::parse("lumen-footlight18 2 1 1 1 1").has_value());
    CHECK(!FootlightGuard::parse("lumen-footlight18 1 1 2 0 0").has_value());
    CHECK(!FootlightGuard::parse("lumen-footlight18 1 1 1 1 2").has_value());
    CHECK(!FootlightGuard::parse("junk").has_value());
    CHECK(!FootlightGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakFootlightShare, -1));
}

static void testTightenSweep() {
    // Every guard, swept over its input range and every kind that
    // matters, only ever tightens.
    ScrimGuard sg; PracticalGuard pg;
    MirrorballGuard mg; FootlightGuard fg;
    for (double x = 0; x <= 1.0001; x += 0.1) {
        for (auto kind : {d3::Situation19::Chorus, d3::Situation19::Speech,
                          d3::Situation19::Intermission,
                          d3::Situation19::Drop}) {
            ScrimInput si; si.scrimReliance = x; si.revealShare = x;
            checkTightenOnly(look(1, 6), sg.gate(look(1, 6), kind, si).intent);
            PracticalInput pi; pi.practicalShare = x; pi.flickerShare = x;
            checkTightenOnly(look(1, 6), pg.gate(look(1, 6), kind, pi).intent);
            MirrorballInput mi; mi.mirrorballShare = x; mi.rotationShare = x;
            checkTightenOnly(look(1, 6), mg.gate(look(1, 6), kind, mi).intent);
            FootlightInput fi; fi.footlightShare = x; fi.apronShare = x;
            checkTightenOnly(look(1, 6), fg.gate(look(1, 6), kind, fi).intent);
        }
    }
}

static void testPipeline() {
    Director18Config cfg; CHECK(cfg.valid());
    cfg.scrim.hard = 0.05; CHECK(!cfg.valid());
    cfg = {};
    cfg.director17.director16.director15.director14.director13.director12.director11
        .director10.director9.director8.director7.director6.director5
        .director4.initialLevel = d4::AutonomyLevel::Auto;
    d3::Signals3 sig;
    d2::TasteProfile taste;
    d2::OperatorState op;

    Input18 in;
    in.input17.input16.input15.input14.input13.input12.input11.input10.input9
        .input8.input7.holdSec = 2;
    in.input17.input16.input15.input14.input13.input12.input11.input10
        .minuteOfDay = 21 * 60;
    Director18 dir(cfg);
    auto pv = dir.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                          taste, op, 10000, 0.5, 0.5, {}, in);
    checkTightenOnly(pv.base.finalIntent, pv.finalIntent);
    CHECK(pv.explanation.find("director18") == 0);
    CHECK(pv.explanation.find("camera optional") != std::string::npos);
    CHECK(has(pv.codes, "scrim:scrim_unknown"));
    CHECK(has(pv.codes, "practical:practical_unknown"));
    CHECK(has(pv.codes, "mirrorball:mirrorball_unknown"));
    CHECK(has(pv.codes, "footlight:footlight_unknown"));
    CHECK(near(pv.finalIntent.intensity, pv.base.finalIntent.intensity));
    CHECK(near(pv.finalIntent.beamSpread, pv.base.finalIntent.beamSpread));

    // Every director18 stage engaged at once derates vs calm.
    Input18 hard = in;
    hard.scrim.scrimReliance = 0.9; hard.scrim.revealShare = 0.8;
    hard.practical.practicalShare = 0.9; hard.practical.flickerShare = 0.8;
    hard.mirrorball.mirrorballShare = 0.95; hard.mirrorball.rotationShare = 0.8;
    hard.footlight.footlightShare = 0.9; hard.footlight.apronShare = 0.8;
    Director18 dirCalm(cfg), dirHard(cfg);
    auto pCalm = dirCalm.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {}, in);
    auto pHard = dirHard.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {},
                                 hard);
    checkTightenOnly(pHard.base.finalIntent, pHard.finalIntent);
    CHECK(pHard.scrim.severeSec > 0 && pHard.practical.severeSec > 0);
    CHECK(pHard.mirrorball.severeSec > 0 && pHard.footlight.severeSec > 0);
    if (pCalm.finalIntent.intensity > 0)
        CHECK(pHard.finalIntent.intensity < pCalm.finalIntent.intensity);
    dirHard.reset();
    CHECK(near(dirHard.scrim().state().observedSec, 0));
    CHECK(near(dirHard.footlight().state().peakFootlightShare, -1));

    // Emergency beats every stage; blackout held.
    Director18 dirEm(cfg);
    auto emSit = perf(d2::Section::Chorus, 0.9, 20000);
    emSit.emergency = true;
    auto pEm = dirEm.preview(emSit, sig, taste, op, 20000, 0.5, 0.5,
                             {}, hard);
    CHECK(pEm.finalIntent.zoneWeight(d2::kZoneHouse, 0) >= 0.99);
    CHECK(pEm.grantedVirtual());
    d2::OperatorState blackOp; blackOp.blackout = true;
    Director18 dirBo(cfg);
    auto pBo = dirBo.preview(perf(d2::Section::Drop, 0.95, 30000), sig,
                             taste, blackOp, 30000, 0.5, 0.5, {}, hard);
    CHECK(near(pBo.finalIntent.intensity, 0));

    // Disabled stages honoured and labelled; final == director17.
    Director18Config off = cfg;
    off.enableScrim = off.enablePractical = off.enableMirrorball =
        off.enableFootlight = false;
    Director18 dirOff(off);
    auto pOff = dirOff.preview(perf(d2::Section::Chorus, 0.85, 10000),
                               sig, taste, op, 10000, 0.5, 0.5, {},
                               hard);
    for (const char* code : {"scrim:disabled", "practical:disabled",
                             "mirrorball:disabled", "footlight:disabled"})
        CHECK(has(pOff.codes, code));
    CHECK(near(pOff.finalIntent.intensity, pOff.base.finalIntent.intensity));
    CHECK(near(pOff.scrim.observedSec, 0));

    // Forwarding smoke: teach + plan + venue + rig health + phase.
    Director18 dirT(cfg);
    CHECK(dirT.teach(d3::Situation19::Chorus,
                     d7::TeachVerdict::TooBright, 1000));
    d8::PlanCue cue; cue.id = "v1"; cue.atMs = 0;
    cue.expected = d3::Situation19::Verse;
    std::vector<std::string> errs;
    CHECK(dirT.setPlan({cue}, &errs));
    dirT.clearPlan();
    dirT.setVenue(d9::VenueKind9::Theatre);
    CHECK(dirT.director17().director16().director15().director14().director13()
              .director12().director11().director10().director9().venue() ==
          d9::VenueKind9::Theatre);
    CHECK(dirT.setZoneHealth({{"front", 0.8, 10, 2}}));
    dirT.clearZoneHealth();
    CHECK(dirT.setChangeoverPhase(d11::ChangeoverPhase::Soundcheck));
    CHECK(dirT.director17().director16().director15().director14().director13()
              .director12().director11().changeover().phase() ==
          d11::ChangeoverPhase::Soundcheck);

    // Full seeded scenario: scrim reveal builds, practicals take
    // over, mirrorball scatter rises, footlights carry; audit clean.
    Director18 dirShow(cfg);
    d7::ScenarioConfig sc; sc.seed = 18; sc.ticks = 96;
    sc.includeEmergency = true;
    std::vector<d7::TraceEntry> trace;
    int tick = 0;
    for (auto& t : d7::generateScenario(sc)) {
        Input18 h;
        h.input17.input16.input15.input14.input13.input12.input11.input10.input9
            .input8.input7.holdSec = 1;
        h.input17.input16.input15.input14.input13.input12.input11.input10
            .minuteOfDay = 21 * 60 + tick;
        h.scrim.scrimReliance = tick * 0.01;
        h.practical.practicalShare = tick * 0.009;
        h.mirrorball.mirrorballShare = tick * 0.01;
        h.footlight.footlightShare = tick * 0.008;
        auto p = dirShow.preview(t.situation, t.signals, taste, op,
                                 t.nowMs, 0.5, 0.5, {}, h);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        trace.push_back(
            {p.base.base.base.base.base.base.base.base.base.base.base.base.base.base.base.kind,
             p.base.finalIntent, p.finalIntent, t.nowMs,
             p.grantedVirtual()});
        ++tick;
    }
    auto rep = d7::auditTrace(trace);
    if (!rep.ok()) std::cerr << rep.summary() << "\n";
    CHECK(rep.ok());
    CHECK(dirShow.scrim().state().scrimSec > 0);
    CHECK(dirShow.practical().state().practicalSec > 0);
    CHECK(dirShow.mirrorball().state().mirrorballSec > 0);
    CHECK(dirShow.footlight().state().footlightSec > 0);

    // Determinism + perf smoke.
    Director18 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, hard);
    auto rB = dB.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, hard);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes);
    Director18 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 500; ++i) {
        Input18 h = hard;
        h.input17.input16.input15.input14.input13.input12.input11.input10.input9
            .input8.input7.holdSec = 0.1;
        dirPerf.preview(perf(d2::Section::Chorus, 0.8, i * 100), sig,
                        taste, op, i * 100, 0.5, 0.5, {}, h);
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director18 perf: 500 previews in " << ms << " ms\n";
    CHECK(ms < 30000);  // generous: parallel agent builds on this VM

    std::string report = coverageReport18();
    for (const char* needle : {"scrim:", "practical:", "mirrorball:",
                               "footlight:", "pipeline:",
                               "camera optional"})
        CHECK(report.find(needle) != std::string::npos);
}

int main() {
    testScrim();
    testPractical();
    testMirrorball();
    testFootlight();
    testTightenSweep();
    testPipeline();
    std::cout << "director18: " << (g_checks - g_failures) << "/"
              << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
