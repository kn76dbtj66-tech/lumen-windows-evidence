// LUMEN director3 tests: 19 situations, intents, per-situation safety.
// Demo/virtual only — intents are data, nothing is output.
// Build: g++ -std=c++20 -Iinclude src/director2/*.cpp src/director3/*.cpp
//        tests/director3/main.cpp -o /tmp/director3_tests
#include "lumen/director3/director3.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::director3;
namespace d2 = lumen::director2;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
static bool has(const std::vector<std::string>& v, const std::string& code) {
    return d2::containsCode(v, code);
}
static d2::Situation perf(d2::Section sec, double conf = 0.9,
                          double energy = 0.8) {
    d2::Situation s;
    s.section = sec; s.sectionConfidence = conf; s.energy = energy;
    s.silence = false; s.bpm = 124; s.hazeAvailable = true; s.atMs = 10000;
    s.venue = d2::VenueKind::Concert;
    return s;
}

static void testTaxonomy() {
    CHECK(kSituationCount == 19);
    CHECK(allSituations().size() == 19);
    std::set<std::string> ids;
    for (Situation19 k : allSituations()) {
        CHECK(ids.insert(toString(k)).second);            // unique ids
        auto parsed = parseSituation19(toString(k));
        CHECK(parsed.has_value() && *parsed == k);        // round-trip
    }
    CHECK(!parseSituation19("soundcheck").has_value());
    CHECK(!parseSituation19("").has_value());
    // Categories partition the 19: house 4, performance 10, people 2,
    // fail-safe 3.
    int house = 0, perfN = 0, people = 0, fail = 0;
    for (Situation19 k : allSituations())
        switch (categoryOf(k)) {
            case SituationCategory::House: ++house; break;
            case SituationCategory::Performance: ++perfN; break;
            case SituationCategory::People: ++people; break;
            case SituationCategory::FailSafe: ++fail; break;
        }
    CHECK(house == 4 && perfN == 10 && people == 2 && fail == 3);
    CHECK(isHighEnergy19(Situation19::Drop));
    CHECK(isCalm19(Situation19::Speech) && isCalm19(Situation19::Applause));
    CHECK(!isCalm19(Situation19::Chorus));
    int strobeKinds = 0;
    for (Situation19 k : allSituations())
        if (strobeEverAllowed19(k)) ++strobeKinds;
    CHECK(strobeKinds == 4);  // Build/Chorus/Drop/Encore only
    // director2 bridge: 17 round-trip exactly, Solo/Applause fold.
    for (Situation19 k : allSituations())
        if (k != Situation19::Solo && k != Situation19::Applause)
            CHECK(fromDirector2(toDirector2(k)) == k);
    CHECK(toDirector2(Situation19::Solo) == d2::SituationKind::Chorus);
    CHECK(toDirector2(Situation19::Applause) == d2::SituationKind::Outro);
}

static void testClassify() {
    CHECK(classify19(perf(d2::Section::Chorus)) == Situation19::Chorus);
    // Emergency beats everything, incl. house phase + speech + applause.
    d2::Situation s = perf(d2::Section::Drop);
    s.emergency = true; s.phase = d2::ShowPhase::WalkIn; s.speech = true;
    Signals3 sig; sig.applauseLevel = 1;
    CHECK(classify19(s, sig) == Situation19::Emergency);
    // House phases beat musical sections.
    s.emergency = false; s.speech = false;
    CHECK(classify19(s, sig) == Situation19::WalkIn);
    s.phase = d2::ShowPhase::Intermission;
    CHECK(classify19(s) == Situation19::Intermission);
    s.phase = d2::ShowPhase::PostShow;
    CHECK(classify19(s) == Situation19::PostShow);
    s.phase = d2::ShowPhase::PreShow;
    CHECK(classify19(s) == Situation19::PreShow);
    // Speech: flag or high detector confidence; beats applause/solo.
    s = perf(d2::Section::Verse); s.speech = true;
    sig = Signals3{}; sig.applauseLevel = 0.9; sig.soloActive = true;
    sig.soloConfidence = 0.95; s.silence = true;
    CHECK(classify19(s, sig) == Situation19::Speech);
    s.speech = false; sig.speechConfidence = 0.7;
    CHECK(classify19(s, sig) == Situation19::Speech);
    sig.speechConfidence = 0.69;
    CHECK(classify19(s, sig) == Situation19::Applause);  // silence + applause
    // Applause never overrides a playing chorus/drop.
    s = perf(d2::Section::Chorus, 0.9, 0.9); sig = Signals3{};
    sig.applauseLevel = 0.95;
    CHECK(classify19(s, sig) == Situation19::Chorus);
    // Applause after outro / in low energy.
    s = perf(d2::Section::Outro, 0.9, 0.6);
    CHECK(classify19(s, sig) == Situation19::Applause);
    s = perf(d2::Section::Verse, 0.9, 0.2);
    CHECK(classify19(s, sig) == Situation19::Applause);
    sig.applauseLevel = 0.54;  // below threshold
    CHECK(classify19(s, sig) == Situation19::Verse);
    sig.applauseLevel = -1;    // unknown: never guessed
    s.silence = true;
    CHECK(classify19(s, sig) == Situation19::Silence);
    // Solo: overlays verse/bridge, loses to Drop and to silence.
    s = perf(d2::Section::Bridge); sig = Signals3{};
    sig.soloActive = true; sig.soloConfidence = 0.6;
    CHECK(classify19(s, sig) == Situation19::Solo);
    sig.soloConfidence = 0.59;
    CHECK(classify19(s, sig) == Situation19::Bridge);
    sig.soloConfidence = 0.95; s.section = d2::Section::Drop;
    CHECK(classify19(s, sig) == Situation19::Drop);
    s.section = d2::Section::Verse; s.silence = true;
    CHECK(classify19(s, sig) == Situation19::Silence);
    // Solo confidence can rescue a low-confidence section.
    s.silence = false; s.sectionConfidence = 0.2;
    CHECK(classify19(s, sig) == Situation19::Solo);
    // Encore phase, low confidence, sections.
    s = perf(d2::Section::Chorus); s.phase = d2::ShowPhase::Encore;
    CHECK(classify19(s) == Situation19::Encore);
    s.phase = d2::ShowPhase::Performance; s.sectionConfidence = 0.2;
    CHECK(classify19(s) == Situation19::Unknown);
    for (auto [sec, want] : std::initializer_list<
             std::pair<d2::Section, Situation19>>{
             {d2::Section::Intro, Situation19::Intro},
             {d2::Section::Build, Situation19::Build},
             {d2::Section::Breakdown, Situation19::Breakdown},
             {d2::Section::Outro, Situation19::Outro}})
        CHECK(classify19(perf(sec)) == want);
    // Signals validation.
    std::string err;
    CHECK(Signals3{}.valid(&err));
    Signals3 bad; bad.applauseLevel = 2; CHECK(!bad.valid(&err));
    bad = Signals3{}; bad.soloConfidence =
        std::numeric_limits<double>::quiet_NaN();
    CHECK(!bad.valid());
    // Confidence reporting.
    CHECK(confidence19(perf(d2::Section::Verse), {}, Situation19::PreShow) == 1);
    Signals3 solo; solo.soloConfidence = 0.8;
    CHECK(near(confidence19(perf(d2::Section::Verse), solo, Situation19::Solo), 0.8));
}

static void testTracker() {
    SituationTracker19 tr;
    auto at = [](d2::Section sec, double conf, std::int64_t ms) {
        d2::Situation s = perf(sec, conf); s.atMs = ms; return s;
    };
    CHECK(tr.update(at(d2::Section::Verse, 0.6, 0)) == Situation19::Verse);
    // Chorus dwell is 700ms at mid confidence.
    CHECK(tr.update(at(d2::Section::Chorus, 0.6, 100)) == Situation19::Verse);
    CHECK(tr.pending() == Situation19::Chorus);
    CHECK(tr.update(at(d2::Section::Chorus, 0.6, 799)) == Situation19::Verse);
    CHECK(tr.update(at(d2::Section::Chorus, 0.6, 800)) == Situation19::Chorus);
    CHECK(tr.switches() == 1);
    // High confidence and speech/emergency/house switch instantly.
    CHECK(tr.update(at(d2::Section::Drop, 0.95, 900)) == Situation19::Drop);
    d2::Situation speech = at(d2::Section::Drop, 0.4, 950); speech.speech = true;
    CHECK(tr.update(speech) == Situation19::Speech);
    d2::Situation em = at(d2::Section::Drop, 0.1, 1000); em.emergency = true;
    CHECK(tr.update(em) == Situation19::Emergency);
    // Non-monotonic clock cannot rewind a dwell.
    SituationTracker19 tr2;
    CHECK(tr2.update(at(d2::Section::Verse, 0.6, 5000)) == Situation19::Verse);
    CHECK(tr2.update(at(d2::Section::Chorus, 0.6, 5100)) == Situation19::Verse);
    CHECK(tr2.update(at(d2::Section::Chorus, 0.6, 100)) == Situation19::Verse);
    CHECK(tr2.update(at(d2::Section::Chorus, 0.6, 5800)) == Situation19::Chorus);
    tr.reset(); CHECK(tr.switches() == 0);
}

static void testProfilesAndIntents() {
    CHECK(validateProfiles().empty());
    CHECK(allProfiles().size() == 19);
    // Every situation produces a valid, in-cap, honestly-labelled intent.
    for (Situation19 k : allSituations()) {
        d2::Situation s = perf(d2::Section::Chorus);
        Signals3 sig; sig.applauseLevel = 0.8; sig.soloActive = true;
        sig.soloConfidence = 0.9;
        d2::Intent in = decideIntent19(s, k, sig);
        std::string err;
        CHECK(in.valid(&err));
        CHECK(in.intensity <= profileFor(k).intensityCap + 1e-9);
        CHECK(in.strobeHz <= profileFor(k).strobeCapHz + 1e-9);
        CHECK(in.zoneWeight(d2::kZoneAudience, 0) <=
              profileFor(k).audienceCap + 1e-9 || k == Situation19::Emergency);
        CHECK(has(in.rationale, "director3:" + std::string(toString(k))));
        CHECK(in.provenance.find("not a trained model") != std::string::npos);
        CHECK(in.situation == toDirector2(k));
        if (isCalm19(k)) CHECK(in.strobeHz == 0);
    }
    // Character spot-checks.
    d2::Intent solo = decideIntent19(perf(d2::Section::Verse), Situation19::Solo);
    CHECK(solo.spatial == d2::Spatial::CenterFocus);
    CHECK(solo.zoneWeight(d2::kZoneFront, 0) >= 0.9);
    CHECK(solo.beamSpread < 0.5);
    d2::Intent speech = decideIntent19(perf(d2::Section::Verse), Situation19::Speech);
    CHECK(speech.movement == d2::Movement::Static && speech.strobeHz == 0);
    CHECK(speech.saturation < 0.4);
    d2::Intent drop = decideIntent19(perf(d2::Section::Drop, 0.95, 0.95),
                                     Situation19::Drop);
    CHECK(drop.strobeHz > 0 && drop.strobeHz <= 3.0);
    CHECK(drop.intensity > speech.intensity);
    d2::Intent em = decideIntent19(perf(d2::Section::Drop), Situation19::Emergency);
    CHECK(em.intensity == 1 && em.saturation == 0 && em.strobeHz == 0);
    CHECK(em.zoneWeight(d2::kZoneHouse, 0) == 1);
    // Determinism + taste cannot break caps / strobe ban.
    d2::TasteProfile taste; taste.intensityScale = 1.5;
    taste.movementEnergy = 2; taste.strobeAllowed = false;
    d2::Intent a = decideIntent19(perf(d2::Section::Drop), Situation19::Drop, {}, taste);
    d2::Intent b = decideIntent19(perf(d2::Section::Drop), Situation19::Drop, {}, taste);
    CHECK(a.intensity == b.intensity && a.strobeHz == 0);
    CHECK(a.intensity <= profileFor(Situation19::Drop).intensityCap + 1e-9);
    CHECK(has(a.rationale, "taste:no_strobe"));
    // Theatre conditioning calms a chorus vs club.
    d2::Situation club = perf(d2::Section::Chorus);
    club.venue = d2::VenueKind::Club;
    d2::Situation theatre = club; theatre.venue = d2::VenueKind::Theatre;
    CHECK(decideIntent19(theatre, Situation19::Chorus).movementSpeed <
          decideIntent19(club, Situation19::Chorus).movementSpeed);
    CHECK(decideIntent19(theatre, Situation19::Encore).strobeHz == 0);
    // No two situations collapse to the identical look.
    auto [x, y] = closestProfilePair();
    CHECK(profileDistance(x, y) > 0.01);
    CHECK(profileDistance(Situation19::Drop, Situation19::Speech) > 0.3);
    CHECK(profileDistance(Situation19::Chorus, Situation19::Chorus) == 0);
    CHECK(explainIntent19(Situation19::Solo, solo).find("solo") !=
          std::string::npos);
}

static void testSafety19() {
    CHECK(Safety19Config{}.valid());
    Safety19Config badCfg; badCfg.globalStrobeCapHz = 10;
    CHECK(!badCfg.valid());
    // A wild manual intent is tamed per situation.
    d2::Intent wild;
    wild.paletteHues = {0.0}; wild.saturation = 1; wild.intensity = 1;
    wild.strobeHz = 20; wild.movement = d2::Movement::StrobeBurst;
    wild.movementSpeed = 1; wild.confidence = 0.9; wild.transitionSec = 0;
    wild.zoneWeights[d2::kZoneAudience] = 1;
    wild.zoneWeights[d2::kZoneHouse] = 1;
    wild.zoneWeights[d2::kZoneFront] = 1;
    Guarded19 g = guardIntent19(wild, Situation19::Speech);
    CHECK(g.clamped());
    CHECK(g.intent.intensity <= profileFor(Situation19::Speech).intensityCap);
    CHECK(g.intent.strobeHz == 0);
    CHECK(g.intent.movement != d2::Movement::StrobeBurst);
    CHECK(g.intent.movementSpeed <= 0.3);
    CHECK(g.intent.zoneWeight(d2::kZoneAudience, 0) <= 0.3);
    CHECK(has(g.violations, "safety19:strobe_cap:speech"));
    CHECK(has(g.violations, "safety19:min_transition"));
    // Drop allows strobe but capped at 3Hz; red palette denied.
    g = guardIntent19(wild, Situation19::Drop);
    CHECK(g.intent.strobeHz == 0);  // saturated red
    CHECK(has(g.violations, "safety19:red_strobe_denied"));
    wild.paletteHues = {0.6};
    g = guardIntent19(wild, Situation19::Drop);
    CHECK(near(g.intent.strobeHz, 3.0));
    // Photosensitive mode kills strobe + lowers ceiling everywhere.
    Safety19Config photo; photo.photosensitiveMode = true;
    g = guardIntent19(wild, Situation19::Encore, photo);
    CHECK(g.intent.strobeHz == 0 && g.intent.intensity <= 0.7);
    CHECK(has(g.violations, "safety19:photosensitive_no_strobe"));
    // No audience present -> audience zone capped harder.
    Safety19Config noAud; noAud.audiencePresent = false;
    g = guardIntent19(wild, Situation19::Encore, noAud);
    CHECK(g.intent.zoneWeight(d2::kZoneAudience, 0) <= 0.15);
    // Blackout is held, never resurrected; emergency beats blackout.
    g = guardIntent19(wild, Situation19::Chorus, {}, true);
    CHECK(g.intent.intensity == 0 && g.intent.strobeHz == 0);
    CHECK(g.intent.zoneWeight(d2::kZoneHouse, 1) == 0);
    g = guardIntent19(wild, Situation19::Emergency, {}, true);
    CHECK(g.intent.intensity == 1);
    CHECK(g.intent.zoneWeight(d2::kZoneHouse, 0) == 1);
    CHECK(has(g.violations, "safety19:emergency_house_full"));
    // NaN intent is repaired, not propagated.
    d2::Intent nan = wild;
    nan.intensity = std::numeric_limits<double>::quiet_NaN();
    nan.paletteHues = {std::numeric_limits<double>::quiet_NaN()};
    g = guardIntent19(nan, Situation19::Verse);
    CHECK(g.intent.valid());
    CHECK(std::isfinite(g.intent.intensity));
    // Low confidence never strobes, even in a Drop.
    d2::Intent unsure = wild; unsure.confidence = 0.2;
    g = guardIntent19(unsure, Situation19::Drop);
    CHECK(g.intent.strobeHz == 0);
    // Effective caps agree with the profile table for all 19.
    for (Situation19 k : allSituations()) {
        EffectiveCaps caps = effectiveCaps(k);
        CHECK(caps.strobeCapHz <= 3.0);
        if (!strobeEverAllowed19(k)) CHECK(caps.strobeCapHz == 0);
        CHECK(caps.intensityCap <= 1.0);
    }
    CHECK(explainGuarded19(Guarded19{}).find("unchanged") != std::string::npos);
}

static void testTransitionsAndSequence() {
    TransitionPlan p = planTransition(Situation19::Chorus, Situation19::Chorus);
    CHECK(p.durationSec == 0);
    p = planTransition(Situation19::Drop, Situation19::Emergency);
    CHECK(p.instant && p.houseRise && p.durationSec <= 0.2);
    p = planTransition(Situation19::Emergency, Situation19::Verse);
    CHECK(!p.instant && p.durationSec >= 1.5);
    p = planTransition(Situation19::Build, Situation19::Drop);
    CHECK(p.style == d2::Transition::BeatSync && p.durationSec <= 0.4);
    p = planTransition(Situation19::Drop, Situation19::Breakdown);
    CHECK(p.dipToBlack);
    p = planTransition(Situation19::Outro, Situation19::Applause);
    CHECK(p.houseRise && p.style == d2::Transition::Fade);
    p = planTransition(Situation19::Verse, Situation19::Intermission);
    CHECK(p.houseRise);
    // A plausible full show validates clean.
    std::vector<Situation19> show = {
        Situation19::PreShow, Situation19::WalkIn, Situation19::Intro,
        Situation19::Verse, Situation19::Build, Situation19::Chorus,
        Situation19::Solo, Situation19::Bridge, Situation19::Breakdown,
        Situation19::Build, Situation19::Drop, Situation19::Outro,
        Situation19::Applause, Situation19::Speech, Situation19::Intermission,
        Situation19::WalkIn, Situation19::Intro, Situation19::Verse,
        Situation19::Chorus, Situation19::Outro, Situation19::Applause,
        Situation19::Encore, Situation19::Outro, Situation19::Applause,
        Situation19::PostShow};
    CHECK(validateSequence(show).empty());
    auto issues = validateSequence({Situation19::PostShow, Situation19::Chorus});
    CHECK(issues.size() == 1 && issues[0].error);
    issues = validateSequence({Situation19::Intro, Situation19::Encore});
    CHECK(!issues.empty() && issues[0].code == "encore_before_outro");
    issues = validateSequence({Situation19::Drop, Situation19::Intermission});
    CHECK(!issues.empty());
    issues = validateSequence({Situation19::Emergency, Situation19::Emergency});
    CHECK(!issues.empty() && issues[0].code == "repeated_emergency");
    CHECK(validateSequence({}).empty());
    CHECK(validateSequence({Situation19::Emergency}).empty());
}

static void testPreviewPipeline() {
    d2::SafetyEnvelope envelope;
    d2::OperatorState op;
    Preview19 pv = preview19(perf(d2::Section::Drop, 0.95, 0.95), {},
                             {}, op, envelope, {}, 10000);
    CHECK(pv.kind == Situation19::Drop);
    CHECK(pv.guarded.intent.valid());
    CHECK(pv.guarded.intent.strobeHz <= 3.0);
    CHECK(pv.explanation.find("drop") != std::string::npos);
    // Solo through the full pipeline keeps the face lit, strobe off.
    Signals3 sig; sig.soloActive = true; sig.soloConfidence = 0.9;
    pv = preview19(perf(d2::Section::Verse), sig, {}, op, envelope, {}, 11000);
    CHECK(pv.kind == Situation19::Solo);
    CHECK(pv.guarded.intent.strobeHz == 0);
    // Blackout through the pipeline stays black (safety19 last).
    op.blackout = true;
    pv = preview19(perf(d2::Section::Chorus), {}, {}, op, envelope, {}, 12000);
    CHECK(pv.guarded.intent.intensity == 0);
    // Emergency beats blackout through the pipeline.
    d2::Situation em = perf(d2::Section::Chorus); em.emergency = true;
    pv = preview19(em, {}, {}, op, envelope, {}, 13000);
    CHECK(pv.kind == Situation19::Emergency);
    CHECK(pv.guarded.intent.intensity == 1);
    CHECK(pv.transition.instant);
    // Tracker-driven preview reports the held situation during dwell.
    SituationTracker19 tr; op.blackout = false;
    d2::Situation v = perf(d2::Section::Verse, 0.6); v.atMs = 0;
    pv = preview19(v, {}, {}, op, envelope, {}, 0, &tr);
    CHECK(pv.kind == Situation19::Verse);
    d2::Situation c = perf(d2::Section::Chorus, 0.6); c.atMs = 100;
    pv = preview19(c, {}, {}, op, envelope, {}, 100, &tr);
    CHECK(pv.kind == Situation19::Verse);  // dwell not yet elapsed
    // Coverage report lists all 19.
    std::string report = coverageReport19();
    for (Situation19 k : allSituations())
        CHECK(report.find(toString(k)) != std::string::npos);
}

int main() {
    testTaxonomy();
    testClassify();
    testTracker();
    testProfilesAndIntents();
    testSafety19();
    testTransitionsAndSequence();
    testPreviewPipeline();
    std::cout << "director3: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}
