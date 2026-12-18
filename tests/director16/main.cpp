// LUMEN director16 tests: phoneglow, signer, aerial, revolve,
// composed pipeline. Demo/virtual only -- intents are data, no phone
// is counted, no interpreter lit, nobody flown, no revolve turned,
// and no camera is required or read.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/director2/*.cpp ... src/director15/*.cpp
//        src/director16/*.cpp tests/director16/main.cpp
//        -o /tmp/director16_tests
#include "lumen/director16/director16.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::director16;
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


static void testPhoneglow() {
    PhoneglowConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.audienceCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    PhoneglowConfig bad; bad.soft = -1;
    CHECK(PhoneglowGuard(bad).config().valid());  // falls back to defaults

    PhoneglowGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "phoneglow:phoneglow_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    PhoneglowInput modOnly; modOnly.raisedShare = 1;
    CHECK(!phoneglowVerdict(modOnly, cfg).known);
    PhoneglowInput nanIn; nanIn.phoneGlowShare = kNaN;
    CHECK(!phoneglowVerdict(nanIn, cfg).known);
    PhoneglowInput over; over.phoneGlowShare = 2;
    CHECK(!phoneglowVerdict(over, cfg).known);
    PhoneglowInput neg; neg.phoneGlowShare = -5;
    CHECK(!phoneglowVerdict(neg, cfg).known);

    PhoneglowInput calm; calm.phoneGlowShare = 0.1;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "phoneglow:within_phoneglow_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    PhoneglowInput mid; mid.phoneGlowShare = 0.45;
    PhoneglowInput hard; hard.phoneGlowShare = 0.7;
    auto vMid = phoneglowVerdict(mid, cfg), vHard = phoneglowVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    PhoneglowInput tq; tq.phoneGlowShare = 0.575;
    CHECK(near(phoneglowVerdict(tq, cfg).severity, 0.75));
    CHECK(near(phoneglowVerdict(tq, cfg).strobeCapHz, 4.75));
    // Modifier adds severity only with a non-zero primary, scaled.
    PhoneglowInput boosted; boosted.phoneGlowShare = 0.1; boosted.raisedShare = 1;
    auto vB = phoneglowVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    PhoneglowInput halfBoost = boosted; halfBoost.raisedShare = 0.5;
    CHECK(near(phoneglowVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    PhoneglowInput zeroPrim; zeroPrim.phoneGlowShare = 0; zeroPrim.raisedShare = 1;
    CHECK(near(phoneglowVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!phoneglowVerdict(zeroPrim, cfg).modifierApplied);
    PhoneglowInput badMod; badMod.phoneGlowShare = 0.1; badMod.raisedShare = 7;
    CHECK(near(phoneglowVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneAudience, 0), cfg.audienceCapHard));
    CHECK(has(gated.codes, "phoneglow:severe_labelled"));
    CHECK(has(gated.codes, "phoneglow:strobe_capped_phone_glow"));
    CHECK(has(gated.codes, "phoneglow:intensity_derated_phone_glow"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "phoneglow:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "phoneglow:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "phoneglow:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "phoneglow:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    PhoneglowGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.glowSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakPhoneGlowShare, 0.7));
    CHECK(has(st.codes, "phoneglow:severe_phone_glow"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "phoneglow:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "phoneglow:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "phoneglow:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = PhoneglowGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakPhoneGlowShare, 0.7));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!PhoneglowGuard::parse("lumen-phoneglow16 2 1 1 1 1").has_value());
    CHECK(!PhoneglowGuard::parse("lumen-phoneglow16 1 1 2 0 0").has_value());
    CHECK(!PhoneglowGuard::parse("lumen-phoneglow16 1 1 1 1 2").has_value());
    CHECK(!PhoneglowGuard::parse("junk").has_value());
    CHECK(!PhoneglowGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakPhoneGlowShare, -1));
}

static void testSigner() {
    SignerConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.backCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    SignerConfig bad; bad.soft = -1;
    CHECK(SignerGuard(bad).config().valid());  // falls back to defaults

    SignerGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "signer:signer_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    SignerInput modOnly; modOnly.relianceShare = 1;
    CHECK(!signerVerdict(modOnly, cfg).known);
    SignerInput nanIn; nanIn.signerProminence = kNaN;
    CHECK(!signerVerdict(nanIn, cfg).known);
    SignerInput over; over.signerProminence = 2;
    CHECK(!signerVerdict(over, cfg).known);
    SignerInput neg; neg.signerProminence = -5;
    CHECK(!signerVerdict(neg, cfg).known);

    SignerInput calm; calm.signerProminence = 0.075;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "signer:within_signer_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    SignerInput mid; mid.signerProminence = 0.4;
    SignerInput hard; hard.signerProminence = 0.65;
    auto vMid = signerVerdict(mid, cfg), vHard = signerVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    SignerInput tq; tq.signerProminence = 0.525;
    CHECK(near(signerVerdict(tq, cfg).severity, 0.75));
    CHECK(near(signerVerdict(tq, cfg).strobeCapHz, 4.5));
    // Modifier adds severity only with a non-zero primary, scaled.
    SignerInput boosted; boosted.signerProminence = 0.075; boosted.relianceShare = 1;
    auto vB = signerVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    SignerInput halfBoost = boosted; halfBoost.relianceShare = 0.5;
    CHECK(near(signerVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    SignerInput zeroPrim; zeroPrim.signerProminence = 0; zeroPrim.relianceShare = 1;
    CHECK(near(signerVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!signerVerdict(zeroPrim, cfg).modifierApplied);
    SignerInput badMod; badMod.signerProminence = 0.075; badMod.relianceShare = 7;
    CHECK(near(signerVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneBack, 0), cfg.backCapHard));
    CHECK(has(gated.codes, "signer:severe_labelled"));
    CHECK(has(gated.codes, "signer:strobe_capped_signer_prominence"));
    CHECK(has(gated.codes, "signer:intensity_derated_signer_prominence"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "signer:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "signer:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "signer:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "signer:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    SignerGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.signerSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakSignerProminence, 0.65));
    CHECK(has(st.codes, "signer:severe_signer_prominence"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "signer:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "signer:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "signer:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = SignerGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakSignerProminence, 0.65));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!SignerGuard::parse("lumen-signer16 2 1 1 1 1").has_value());
    CHECK(!SignerGuard::parse("lumen-signer16 1 1 2 0 0").has_value());
    CHECK(!SignerGuard::parse("lumen-signer16 1 1 1 1 2").has_value());
    CHECK(!SignerGuard::parse("junk").has_value());
    CHECK(!SignerGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakSignerProminence, -1));
}

static void testAerial() {
    AerialConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.overheadCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 1.01; CHECK(!cfg.valid());
    cfg = {};
    AerialConfig bad; bad.soft = -1;
    CHECK(AerialGuard(bad).config().valid());  // falls back to defaults

    AerialGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "aerial:aerial_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    AerialInput modOnly; modOnly.heightShare = 1;
    CHECK(!aerialVerdict(modOnly, cfg).known);
    AerialInput nanIn; nanIn.aerialShare = kNaN;
    CHECK(!aerialVerdict(nanIn, cfg).known);
    AerialInput over; over.aerialShare = 2;
    CHECK(!aerialVerdict(over, cfg).known);
    AerialInput neg; neg.aerialShare = -5;
    CHECK(!aerialVerdict(neg, cfg).known);

    AerialInput calm; calm.aerialShare = 0.05;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "aerial:within_aerial_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    AerialInput mid; mid.aerialShare = 0.35;
    AerialInput hard; hard.aerialShare = 0.6;
    auto vMid = aerialVerdict(mid, cfg), vHard = aerialVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    AerialInput tq; tq.aerialShare = 0.475;
    CHECK(near(aerialVerdict(tq, cfg).severity, 0.75));
    CHECK(near(aerialVerdict(tq, cfg).strobeCapHz, 4.5));
    // Modifier adds severity only with a non-zero primary, scaled.
    AerialInput boosted; boosted.aerialShare = 0.05; boosted.heightShare = 1;
    auto vB = aerialVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    AerialInput halfBoost = boosted; halfBoost.heightShare = 0.5;
    CHECK(near(aerialVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    AerialInput zeroPrim; zeroPrim.aerialShare = 0; zeroPrim.heightShare = 1;
    CHECK(near(aerialVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!aerialVerdict(zeroPrim, cfg).modifierApplied);
    AerialInput badMod; badMod.aerialShare = 0.05; badMod.heightShare = 7;
    CHECK(near(aerialVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.zoneWeight(d2::kZoneOverhead, 0), cfg.overheadCapHard));
    CHECK(has(gated.codes, "aerial:severe_labelled"));
    CHECK(has(gated.codes, "aerial:strobe_capped_aerial_act"));
    CHECK(has(gated.codes, "aerial:intensity_derated_aerial_act"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "aerial:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "aerial:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "aerial:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "aerial:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    AerialGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.aerialSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakAerialShare, 0.6));
    CHECK(has(st.codes, "aerial:severe_aerial_act"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "aerial:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "aerial:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "aerial:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = AerialGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakAerialShare, 0.6));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!AerialGuard::parse("lumen-aerial16 2 1 1 1 1").has_value());
    CHECK(!AerialGuard::parse("lumen-aerial16 1 1 2 0 0").has_value());
    CHECK(!AerialGuard::parse("lumen-aerial16 1 1 1 1 2").has_value());
    CHECK(!AerialGuard::parse("junk").has_value());
    CHECK(!AerialGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakAerialShare, -1));
}

static void testRevolve() {
    RevolveConfig cfg; CHECK(cfg.valid());
    cfg.hard = cfg.soft; CHECK(!cfg.valid());
    cfg = {}; cfg.speechFactorFloor = 0.5; CHECK(!cfg.valid());
    cfg = {}; cfg.movementCapHard = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.modifierBoost = 2; CHECK(!cfg.valid());
    cfg = {}; cfg.hard = 6.5; CHECK(!cfg.valid());
    cfg = {};
    RevolveConfig bad; bad.soft = -1;
    CHECK(RevolveGuard(bad).config().valid());  // falls back to defaults

    RevolveGuard g;
    auto unk = g.gate(look(0.9, 4), d3::Situation19::Drop, {});
    CHECK(near(unk.intent.intensity, 0.9) && near(unk.intent.strobeHz, 4));
    CHECK(!unk.verdict.known);
    CHECK(has(unk.codes, "revolve:revolve_unknown"));
    // Modifier alone / NaN / out-of-range primary: not a measurement.
    RevolveInput modOnly; modOnly.riderShare = 1;
    CHECK(!revolveVerdict(modOnly, cfg).known);
    RevolveInput nanIn; nanIn.revolveRpm = kNaN;
    CHECK(!revolveVerdict(nanIn, cfg).known);
    RevolveInput over; over.revolveRpm = 7;
    CHECK(!revolveVerdict(over, cfg).known);
    RevolveInput neg; neg.revolveRpm = -5;
    CHECK(!revolveVerdict(neg, cfg).known);

    RevolveInput calm; calm.revolveRpm = 0.25;
    auto ok = g.gate(look(0.9, 4), d3::Situation19::Chorus, calm);
    CHECK(near(ok.intent.intensity, 0.9) && near(ok.intent.strobeHz, 4));
    CHECK(has(ok.codes, "revolve:within_revolve_budget"));
    CHECK(near(ok.verdict.strobeCapHz, -1));

    // Ramp midpoint, three-quarter strobe fade-in, hard end.
    RevolveInput mid; mid.revolveRpm = 1.75;
    RevolveInput hard; hard.revolveRpm = 3.0;
    auto vMid = revolveVerdict(mid, cfg), vHard = revolveVerdict(hard, cfg);
    CHECK(vMid.active && !vMid.severe && near(vMid.severity, 0.5));
    CHECK(near(vMid.strobeCapHz, -1));  // cap only past halfway
    CHECK(vHard.severe && near(vHard.severity, 1));
    CHECK(near(vHard.strobeCapHz, cfg.strobeCapHardHz));
    RevolveInput tq; tq.revolveRpm = 2.375;
    CHECK(near(revolveVerdict(tq, cfg).severity, 0.75));
    CHECK(near(revolveVerdict(tq, cfg).strobeCapHz, 4.75));
    // Modifier adds severity only with a non-zero primary, scaled.
    RevolveInput boosted; boosted.revolveRpm = 0.25; boosted.riderShare = 1;
    auto vB = revolveVerdict(boosted, cfg);
    CHECK(vB.modifierApplied && vB.active);
    CHECK(near(vB.severity, cfg.modifierBoost));
    RevolveInput halfBoost = boosted; halfBoost.riderShare = 0.5;
    CHECK(near(revolveVerdict(halfBoost, cfg).severity,
               cfg.modifierBoost * 0.5));
    RevolveInput zeroPrim; zeroPrim.revolveRpm = 0; zeroPrim.riderShare = 1;
    CHECK(near(revolveVerdict(zeroPrim, cfg).severity, 0));
    CHECK(!revolveVerdict(zeroPrim, cfg).modifierApplied);
    RevolveInput badMod; badMod.revolveRpm = 0.25; badMod.riderShare = 7;
    CHECK(near(revolveVerdict(badMod, cfg).severity, 0));

    auto gated = g.gate(look(1, 6), d3::Situation19::Drop, hard);
    checkTightenOnly(look(1, 6), gated.intent);
    CHECK(near(gated.intent.intensity, cfg.factorHard));
    CHECK(near(gated.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(near(gated.intent.movementSpeed, cfg.movementCapHard));
    CHECK(has(gated.codes, "revolve:severe_labelled"));
    CHECK(has(gated.codes, "revolve:strobe_capped_turning_revolve"));
    CHECK(has(gated.codes, "revolve:intensity_derated_turning_revolve"));
    // Speech floor, house never dimmed (strobe binds), blackout held,
    // emergency exact with honest verdict.
    auto speech = g.gate(look(1), d3::Situation19::Speech, hard);
    CHECK(near(speech.intent.intensity, cfg.speechFactorFloor));
    CHECK(has(speech.codes, "revolve:speech_floor_applied"));
    auto house = g.gate(look(0.9, 6), d3::Situation19::Intermission, hard);
    CHECK(near(house.intent.intensity, 0.9));
    CHECK(near(house.intent.strobeHz, cfg.strobeCapHardHz));
    CHECK(has(house.codes, "revolve:house_never_dimmed"));
    auto bo = g.gate(look(0, 6), d3::Situation19::Chorus, hard);
    CHECK(near(bo.intent.intensity, 0));
    CHECK(has(bo.codes, "revolve:blackout_held"));
    auto em = g.gate(look(1, 6), d3::Situation19::Emergency, hard);
    CHECK(near(em.intent.intensity, 1) && near(em.intent.strobeHz, 6));
    CHECK(em.verdict.severe);
    CHECK(has(em.codes, "revolve:emergency_passthrough"));

    // Ledger: active/severe/peak, dt clamp, invalid + emergency.
    RevolveGuard led;
    auto st = led.observe(d3::Situation19::Chorus, 10, hard);
    CHECK(near(st.observedSec, 10) && near(st.revolveSec, 10));
    CHECK(near(st.severeSec, 10) && near(st.peakRevolveRpm, 3.0));
    CHECK(has(st.codes, "revolve:severe_revolve"));
    st = led.observe(d3::Situation19::Chorus, 1000, calm);
    CHECK(near(st.observedSec, 70));  // clamped to maxDtSec
    CHECK(has(st.codes, "revolve:dt_clamped"));
    st = led.observe(d3::Situation19::Chorus, -1, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "revolve:invalid_dt_ignored"));
    st = led.observe(d3::Situation19::Emergency, 10, hard);
    CHECK(near(st.observedSec, 70));
    CHECK(has(st.codes, "revolve:emergency_not_counted"));
    CHECK(led.summary().find("caller-reported") != std::string::npos);
    CHECK(led.summary().find("camera optional") != std::string::npos);
    // Serialize round-trip + parse rejects.
    auto parsed = RevolveGuard::parse(led.serialize());
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(near(parsed->state().observedSec, 70));
        CHECK(near(parsed->state().peakRevolveRpm, 3.0));
        CHECK(parsed->serialize() == led.serialize());
    }
    CHECK(!RevolveGuard::parse("lumen-revolve16 2 1 1 1 1").has_value());
    CHECK(!RevolveGuard::parse("lumen-revolve16 1 1 2 0 0").has_value());
    CHECK(!RevolveGuard::parse("lumen-revolve16 1 1 1 1 7").has_value());
    CHECK(!RevolveGuard::parse("junk").has_value());
    CHECK(!RevolveGuard::parse(led.serialize() + " extra").has_value());
    led.reset();
    CHECK(near(led.state().observedSec, 0));
    CHECK(near(led.state().peakRevolveRpm, -1));
}

static void testTightenSweep() {
    // Every guard, swept over its input range and every kind that
    // matters, only ever tightens.
    PhoneglowGuard pg; SignerGuard sg;
    AerialGuard ag; RevolveGuard rg;
    for (double x = 0; x <= 1.0001; x += 0.1) {
        for (auto kind : {d3::Situation19::Chorus, d3::Situation19::Speech,
                          d3::Situation19::Intermission,
                          d3::Situation19::Drop}) {
            PhoneglowInput pi; pi.phoneGlowShare = x; pi.raisedShare = x;
            checkTightenOnly(look(1, 6), pg.gate(look(1, 6), kind, pi).intent);
            SignerInput si; si.signerProminence = x; si.relianceShare = x;
            checkTightenOnly(look(1, 6), sg.gate(look(1, 6), kind, si).intent);
            AerialInput ai; ai.aerialShare = x; ai.heightShare = x;
            checkTightenOnly(look(1, 6), ag.gate(look(1, 6), kind, ai).intent);
            RevolveInput ri; ri.revolveRpm = x * 6; ri.riderShare = x;
            checkTightenOnly(look(1, 6), rg.gate(look(1, 6), kind, ri).intent);
        }
    }
}

static void testPipeline() {
    Director16Config cfg; CHECK(cfg.valid());
    cfg.phoneglow.hard = 0.1; CHECK(!cfg.valid());
    cfg = {};
    cfg.director15.director14.director13.director12.director11.director10
        .director9.director8.director7.director6.director5.director4
        .initialLevel = d4::AutonomyLevel::Auto;
    d3::Signals3 sig;
    d2::TasteProfile taste;
    d2::OperatorState op;

    Input16 in;
    in.input15.input14.input13.input12.input11.input10.input9.input8
        .input7.holdSec = 2;
    in.input15.input14.input13.input12.input11.input10.minuteOfDay =
        21 * 60;
    Director16 dir(cfg);
    auto pv = dir.preview(perf(d2::Section::Chorus, 0.85, 10000), sig,
                          taste, op, 10000, 0.5, 0.5, {}, in);
    checkTightenOnly(pv.base.finalIntent, pv.finalIntent);
    CHECK(pv.explanation.find("director16") == 0);
    CHECK(pv.explanation.find("camera optional") != std::string::npos);
    CHECK(has(pv.codes, "phoneglow:phoneglow_unknown"));
    CHECK(has(pv.codes, "signer:signer_unknown"));
    CHECK(has(pv.codes, "aerial:aerial_unknown"));
    CHECK(has(pv.codes, "revolve:revolve_unknown"));
    CHECK(near(pv.finalIntent.intensity, pv.base.finalIntent.intensity));
    CHECK(near(pv.finalIntent.beamSpread, pv.base.finalIntent.beamSpread));

    // Every director16 stage engaged at once derates vs calm.
    Input16 hard = in;
    hard.phoneglow.phoneGlowShare = 0.9; hard.phoneglow.raisedShare = 0.8;
    hard.signer.signerProminence = 0.9; hard.signer.relianceShare = 0.8;
    hard.aerial.aerialShare = 0.85; hard.aerial.heightShare = 0.8;
    hard.revolve.revolveRpm = 4.5; hard.revolve.riderShare = 0.8;
    Director16 dirCalm(cfg), dirHard(cfg);
    auto pCalm = dirCalm.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {}, in);
    auto pHard = dirHard.preview(perf(d2::Section::Chorus, 0.85, 10000),
                                 sig, taste, op, 10000, 0.5, 0.5, {},
                                 hard);
    checkTightenOnly(pHard.base.finalIntent, pHard.finalIntent);
    CHECK(pHard.phoneglow.severeSec > 0 && pHard.signer.severeSec > 0);
    CHECK(pHard.aerial.severeSec > 0 && pHard.revolve.severeSec > 0);
    if (pCalm.finalIntent.intensity > 0)
        CHECK(pHard.finalIntent.intensity < pCalm.finalIntent.intensity);
    dirHard.reset();
    CHECK(near(dirHard.phoneglow().state().observedSec, 0));
    CHECK(near(dirHard.revolve().state().peakRevolveRpm, -1));

    // Emergency beats every stage; blackout held.
    Director16 dirEm(cfg);
    auto emSit = perf(d2::Section::Chorus, 0.9, 20000);
    emSit.emergency = true;
    auto pEm = dirEm.preview(emSit, sig, taste, op, 20000, 0.5, 0.5,
                             {}, hard);
    CHECK(pEm.finalIntent.zoneWeight(d2::kZoneHouse, 0) >= 0.99);
    CHECK(pEm.grantedVirtual());
    d2::OperatorState blackOp; blackOp.blackout = true;
    Director16 dirBo(cfg);
    auto pBo = dirBo.preview(perf(d2::Section::Drop, 0.95, 30000), sig,
                             taste, blackOp, 30000, 0.5, 0.5, {}, hard);
    CHECK(near(pBo.finalIntent.intensity, 0));

    // Disabled stages honoured and labelled; final == director15.
    Director16Config off = cfg;
    off.enablePhoneglow = off.enableSigner = off.enableAerial =
        off.enableRevolve = false;
    Director16 dirOff(off);
    auto pOff = dirOff.preview(perf(d2::Section::Chorus, 0.85, 10000),
                               sig, taste, op, 10000, 0.5, 0.5, {},
                               hard);
    for (const char* code : {"phoneglow:disabled", "signer:disabled",
                             "aerial:disabled", "revolve:disabled"})
        CHECK(has(pOff.codes, code));
    CHECK(near(pOff.finalIntent.intensity, pOff.base.finalIntent.intensity));
    CHECK(near(pOff.phoneglow.observedSec, 0));

    // Forwarding smoke: teach + plan + venue + rig health + phase.
    Director16 dirT(cfg);
    CHECK(dirT.teach(d3::Situation19::Chorus,
                     d7::TeachVerdict::TooBright, 1000));
    d8::PlanCue cue; cue.id = "v1"; cue.atMs = 0;
    cue.expected = d3::Situation19::Verse;
    std::vector<std::string> errs;
    CHECK(dirT.setPlan({cue}, &errs));
    dirT.clearPlan();
    dirT.setVenue(d9::VenueKind9::Theatre);
    CHECK(dirT.director15().director14().director13().director12()
              .director11().director10().director9().venue() ==
          d9::VenueKind9::Theatre);
    CHECK(dirT.setZoneHealth({{"front", 0.8, 10, 2}}));
    dirT.clearZoneHealth();
    CHECK(dirT.setChangeoverPhase(d11::ChangeoverPhase::Soundcheck));
    CHECK(dirT.director15().director14().director13().director12()
              .director11().changeover().phase() ==
          d11::ChangeoverPhase::Soundcheck);

    // Full seeded scenario: phones come up, interpreter takes focus,
    // cast goes airborne, revolve spins up; audit clean.
    Director16 dirShow(cfg);
    d7::ScenarioConfig sc; sc.seed = 16; sc.ticks = 96;
    sc.includeEmergency = true;
    std::vector<d7::TraceEntry> trace;
    int tick = 0;
    for (auto& t : d7::generateScenario(sc)) {
        Input16 h;
        h.input15.input14.input13.input12.input11.input10.input9.input8
            .input7.holdSec = 1;
        h.input15.input14.input13.input12.input11.input10.minuteOfDay =
            21 * 60 + tick;
        h.phoneglow.phoneGlowShare = tick * 0.01;
        h.signer.signerProminence = tick * 0.009;
        h.aerial.aerialShare = tick * 0.008;
        h.revolve.revolveRpm = tick * 0.04;
        auto p = dirShow.preview(t.situation, t.signals, taste, op,
                                 t.nowMs, 0.5, 0.5, {}, h);
        checkTightenOnly(p.base.finalIntent, p.finalIntent);
        trace.push_back(
            {p.base.base.base.base.base.base.base.base.base.base.base.base.base
                 .kind,
             p.base.finalIntent, p.finalIntent, t.nowMs,
             p.grantedVirtual()});
        ++tick;
    }
    auto rep = d7::auditTrace(trace);
    if (!rep.ok()) std::cerr << rep.summary() << "\n";
    CHECK(rep.ok());
    CHECK(dirShow.phoneglow().state().glowSec > 0);
    CHECK(dirShow.signer().state().signerSec > 0);
    CHECK(dirShow.aerial().state().aerialSec > 0);
    CHECK(dirShow.revolve().state().revolveSec > 0);

    // Determinism + perf smoke.
    Director16 dA(cfg), dB(cfg);
    auto rA = dA.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, hard);
    auto rB = dB.preview(perf(d2::Section::Build, 0.7, 5000), sig, taste,
                         op, 5000, 0.4, 0.4, {}, hard);
    CHECK(near(rA.finalIntent.intensity, rB.finalIntent.intensity));
    CHECK(rA.codes == rB.codes);
    Director16 dirPerf(cfg);
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 500; ++i) {
        Input16 h = hard;
        h.input15.input14.input13.input12.input11.input10.input9.input8
            .input7.holdSec = 0.1;
        dirPerf.preview(perf(d2::Section::Chorus, 0.8, i * 100), sig,
                        taste, op, i * 100, 0.5, 0.5, {}, h);
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "director16 perf: 500 previews in " << ms << " ms\n";
    CHECK(ms < 30000);  // generous: parallel agent builds on this VM

    std::string report = coverageReport16();
    for (const char* needle : {"phoneglow:", "signer:", "aerial:",
                               "revolve:", "pipeline:",
                               "camera optional"})
        CHECK(report.find(needle) != std::string::npos);
}

int main() {
    testPhoneglow();
    testSigner();
    testAerial();
    testRevolve();
    testTightenSweep();
    testPipeline();
    std::cout << "director16: " << (g_checks - g_failures) << "/"
              << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
