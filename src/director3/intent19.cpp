#include "lumen/director3/intent19.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace lumen::director3 {
namespace {
using M = d2::Movement; using S = d2::Spatial; using T = d2::Transition;
// kind, base, cap, sat, contrast, movement, amp, speed, spatial,
// transition, transSec, strobeReq, strobeCap, spread, hue, house, face,
// audienceCap, dwellMs, instant, rationale
const std::array<Profile19, kSituationCount> kProfiles = {{
    {Situation19::PreShow, .35,.50,.35,.20,M::Static,0,0,S::FullStage,T::Fade,3.0,0,0,.90,.08,.70,.30,.50,0,true,"preshow:house_warm_welcome"},
    {Situation19::WalkIn, .45,.60,.50,.30,M::SlowSweep,.15,.10,S::FullStage,T::Fade,2.5,0,0,.85,.75,.60,.35,.50,0,true,"walkin:gentle_colour_drift"},
    {Situation19::Intro, .50,.70,.80,.55,M::SlowSweep,.30,.20,S::CenterFocus,T::Fade,2.0,0,0,.50,.72,.05,.50,.25,800,false,"intro:anticipation_focus"},
    {Situation19::Verse, .65,.80,.80,.50,M::SlowSweep,.40,.30,S::Symmetric,T::Fade,1.2,0,0,.60,.58,.03,.60,.30,1000,false,"verse:story_faces_readable"},
    {Situation19::Build, .75,.90,.85,.65,M::BeatPulse,.65,.60,S::Alternating,T::BeatSync,.6,2.0,2.0,.40,.83,0,.50,.35,600,false,"build:rising_tension"},
    {Situation19::Chorus, .90,.95,.90,.70,M::BeatPulse,.75,.65,S::FullStage,T::BeatSync,.4,0,1.5,.55,.02,.02,.65,.40,700,false,"chorus:full_stage_release"},
    {Situation19::Drop, .95,.95,.95,.85,M::FastChase,.95,.90,S::Alternating,T::Snap,.1,6.0,3.0,.30,.92,0,.45,.40,400,false,"drop:maximum_impact_capped"},
    {Situation19::Breakdown, .45,.65,.70,.60,M::SlowSweep,.25,.15,S::CenterFocus,T::Fade,2.0,0,0,.45,.55,.05,.55,.20,1200,false,"breakdown:intimate_reset"},
    {Situation19::Bridge, .60,.75,.75,.50,M::SlowSweep,.40,.30,S::Symmetric,T::Fade,1.6,0,0,.65,.45,.05,.60,.25,1000,false,"bridge:harmonic_detour"},
    {Situation19::Solo, .70,.85,.80,.75,M::SlowSweep,.35,.25,S::CenterFocus,T::Fade,1.0,0,0,.35,.13,.02,.90,.15,900,false,"solo:spotlight_soloist"},
    {Situation19::Outro, .55,.70,.60,.40,M::SlowSweep,.20,.12,S::FullStage,T::Fade,3.0,0,0,.80,.10,.25,.50,.40,1200,false,"outro:landing_house_rises"},
    {Situation19::Encore, .95,.95,.90,.75,M::BeatPulse,.80,.70,S::AudienceWash,T::BeatSync,.5,3.0,3.0,.60,.16,.20,.70,.60,600,false,"encore:celebration_audience_included"},
    {Situation19::Speech, .60,.70,.25,.25,M::Static,0,0,S::CenterFocus,T::Fade,1.5,0,0,.90,.09,.35,1.0,.30,0,true,"speech:faces_first_no_effects"},
    {Situation19::Applause, .65,.80,.55,.35,M::SlowSweep,.20,.15,S::AudienceWash,T::Fade,1.2,0,0,.85,.11,.55,.70,.60,500,false,"applause:house_and_stage_share"},
    {Situation19::Intermission, .45,.60,.50,.30,M::SlowSweep,.15,.10,S::FullStage,T::Fade,2.5,0,0,.85,.70,.65,.35,.50,0,true,"intermission:house_up_stage_resting"},
    {Situation19::PostShow, .40,.55,.40,.20,M::SlowSweep,.05,.05,S::FullStage,T::Fade,3.0,0,0,.90,.07,.80,.30,.50,0,true,"postshow:egress_friendly_warm"},
    {Situation19::Silence, .30,.45,.40,.30,M::SlowSweep,.10,.05,S::CenterFocus,T::Fade,3.0,0,0,.80,.66,.20,.40,.25,1500,false,"silence:hold_conservative_never_hunt"},
    {Situation19::Emergency, 1.0,1.0,0,0,M::Static,0,0,S::FullStage,T::Fade,.2,0,0,1.0,.09,1.0,1.0,1.0,0,true,"emergency:house_full_effects_off"},
    {Situation19::Unknown, .50,.60,.60,.45,M::SlowSweep,.30,.25,S::FullStage,T::Fade,1.5,0,0,.65,.62,.15,.50,.25,1200,false,"unknown:conservative_musical_look"},
}};
} // namespace

const std::array<Profile19, kSituationCount>& allProfiles() { return kProfiles; }
const Profile19& profileFor(Situation19 k) {
    return kProfiles[static_cast<std::size_t>(k)];
}

std::vector<std::string> validateProfiles() {
    std::vector<std::string> problems;
    std::set<std::string> codes;
    for (std::size_t i = 0; i < kProfiles.size(); ++i) {
        const Profile19& p = kProfiles[i];
        const std::string id = toString(p.kind);
        if (static_cast<std::size_t>(p.kind) != i)
            problems.push_back(id + ":profile_out_of_enum_order");
        if (!codes.insert(p.rationale).second)
            problems.push_back(id + ":duplicate_rationale_code");
        auto range = [&](double v, const char* f) {
            if (!d2::finite01(v)) problems.push_back(id + ":" + f + "_out_of_range");
        };
        range(p.baseIntensity, "base"); range(p.intensityCap, "cap");
        range(p.saturation, "saturation"); range(p.contrast, "contrast");
        range(p.movementAmplitude, "amplitude"); range(p.movementSpeed, "speed");
        range(p.beamSpread, "spread"); range(p.houseLevel, "house");
        range(p.faceLevel, "face"); range(p.audienceCap, "audience_cap");
        if (p.baseHue < 0 || p.baseHue >= 1 || !std::isfinite(p.baseHue))
            problems.push_back(id + ":hue_out_of_range");
        if (p.baseIntensity > p.intensityCap + 1e-9)
            problems.push_back(id + ":base_above_cap");
        if (p.strobeCapHz > 3.0) problems.push_back(id + ":strobe_cap_above_3hz");
        if (p.strobeRequestHz > 0 && p.strobeCapHz == 0)
            problems.push_back(id + ":requests_forbidden_strobe");
        if (p.strobeCapHz > 0 && !strobeEverAllowed19(p.kind))
            problems.push_back(id + ":strobe_allowed_in_calm_situation");
        if (isCalm19(p.kind) && (p.strobeRequestHz > 0 || p.movementSpeed > 0.3))
            problems.push_back(id + ":calm_situation_too_aggressive");
        if (p.transitionSec < 0.05 || p.transitionSec > 12)
            problems.push_back(id + ":transition_out_of_range");
        if (p.dwellMs < 0) problems.push_back(id + ":negative_dwell");
        if ((isHouse19(p.kind) || p.kind == Situation19::Emergency ||
             p.kind == Situation19::Speech) && !p.instantSwitch)
            problems.push_back(id + ":must_switch_instantly");
        if (p.kind == Situation19::Emergency &&
            (p.saturation != 0 || p.houseLevel != 1.0 || p.strobeCapHz != 0))
            problems.push_back("emergency:must_be_house_full_desaturated");
        if (p.kind == Situation19::Speech && p.faceLevel < 0.9)
            problems.push_back("speech:faces_must_lead");
        if (p.kind == Situation19::Solo && p.faceLevel < 0.8)
            problems.push_back("solo:soloist_must_be_lit");
    }
    return problems;
}

d2::Intent decideIntent19(const d2::Situation& s, Situation19 kind,
                          const Signals3& sig, const d2::TasteProfile& taste) {
    const Profile19& p = profileFor(kind);
    const d2::Conditioning cond = d2::conditioningFor(s, toDirector2(kind));
    d2::Intent in;
    in.situation = toDirector2(kind);
    in.rationale = {"director3:" + std::string(toString(kind)), p.rationale};
    for (const auto& r : cond.rationale)
        if (r.rfind("venue:", 0) == 0 || r.rfind("ambient:", 0) == 0 ||
            r.rfind("crowd:", 0) == 0 || r.rfind("haze:", 0) == 0 ||
            r.rfind("performer:", 0) == 0)
            in.rationale.push_back(r);

    // Energy nudges within the situation's character; house/people/
    // fail-safe looks ignore musical energy (a loud walk-in track must
    // not turn the house into a chorus).
    const bool musical = categoryOf(kind) == SituationCategory::Performance;
    const double energyNudge = musical ? 0.85 + 0.3 * d2::clamp01(s.energy) : 1.0;
    const double crowdNudge =
        (s.crowdEnergy >= 0.8 && isHighEnergy19(kind)) ? 1.05 : 1.0;
    in.intensity = d2::clamp01(std::min(p.intensityCap,
        p.baseIntensity * energyNudge * crowdNudge *
            d2::clampd(taste.intensityScale, 0.2, 1.5)));
    if (kind == Situation19::Applause && sig.applauseLevel >= 0)
        in.intensity = d2::clamp01(std::min(p.intensityCap,
            in.intensity * (0.8 + 0.35 * d2::clamp01(sig.applauseLevel))));
    in.saturation = d2::clamp01(p.saturation * cond.saturationScale *
                                d2::clampd(taste.saturationScale, 0, 1.5));
    in.contrast = d2::clamp01(p.contrast * cond.contrastScale);
    in.movement = p.movement;
    const double moveScale = cond.movementScale *
                             d2::clampd(taste.movementEnergy, 0, 2);
    in.movementAmplitude = d2::clamp01(p.movementAmplitude * moveScale);
    in.movementSpeed = d2::clamp01(p.movementSpeed * moveScale);
    if (in.movementAmplitude < 0.03) in.movement = M::Static;
    in.spatial = p.spatial;
    in.transition = p.transition;
    in.transitionSec = d2::clampd(p.transitionSec * cond.transitionScale, 0.05, 12.0);
    in.strobeHz = taste.strobeAllowed
                      ? std::min(p.strobeRequestHz, p.strobeCapHz) * cond.strobeScale
                      : 0.0;
    if (!taste.strobeAllowed && p.strobeRequestHz > 0)
        in.rationale.push_back("taste:no_strobe");
    if (in.strobeHz > 0 && kind == Situation19::Drop && s.energy > 0.85)
        in.movement = M::StrobeBurst;
    in.beamSpread = d2::clamp01(p.beamSpread + (s.hazeAvailable ? -0.08 : 0.12));

    const double hueShift = (d2::clamp01(s.tension) - 0.5) * 0.1;
    if (!taste.paletteOverride.empty()) {
        in.paletteHues = taste.paletteOverride;
        in.rationale.push_back("taste:palette_override");
    } else if (p.saturation == 0) {
        in.paletteHues = {p.baseHue};  // emergency: warm white, no pair
    } else {
        double h = p.baseHue + hueShift; h -= std::floor(h);
        in.paletteHues = {h, std::fmod(h + 0.5, 1.0)};
    }

    auto zw = [&](const char* id, double w) { in.zoneWeights[id] = d2::clamp01(w); };
    switch (p.spatial) {
        case S::FullStage:
            zw(d2::kZoneFront,.8); zw(d2::kZoneCenter,1); zw(d2::kZoneLeft,.9);
            zw(d2::kZoneRight,.9); zw(d2::kZoneBack,.85); zw(d2::kZoneOverhead,.8);
            zw(d2::kZoneFloor,.6); zw(d2::kZoneAudience,.25); break;
        case S::CenterFocus:
            zw(d2::kZoneFront,.7); zw(d2::kZoneCenter,1); zw(d2::kZoneLeft,.35);
            zw(d2::kZoneRight,.35); zw(d2::kZoneBack,.4); zw(d2::kZoneOverhead,.5);
            zw(d2::kZoneFloor,.3); zw(d2::kZoneAudience,.1); break;
        case S::Symmetric:
            zw(d2::kZoneFront,.75); zw(d2::kZoneCenter,.85); zw(d2::kZoneLeft,1);
            zw(d2::kZoneRight,1); zw(d2::kZoneBack,.8); zw(d2::kZoneOverhead,.7);
            zw(d2::kZoneFloor,.5); zw(d2::kZoneAudience,.2); break;
        case S::Alternating:
            zw(d2::kZoneFront,.8); zw(d2::kZoneCenter,.9); zw(d2::kZoneLeft,1);
            zw(d2::kZoneRight,1); zw(d2::kZoneBack,.9); zw(d2::kZoneOverhead,.85);
            zw(d2::kZoneFloor,.7); zw(d2::kZoneAudience,.3); break;
        case S::Zones:
            zw(d2::kZoneFront,.7); zw(d2::kZoneCenter,.9); zw(d2::kZoneLeft,.8);
            zw(d2::kZoneRight,.8); zw(d2::kZoneBack,.8); zw(d2::kZoneOverhead,.7);
            zw(d2::kZoneFloor,.6); zw(d2::kZoneAudience,.2); break;
        case S::AudienceWash:
            zw(d2::kZoneFront,.85); zw(d2::kZoneCenter,1); zw(d2::kZoneLeft,.9);
            zw(d2::kZoneRight,.9); zw(d2::kZoneBack,.8); zw(d2::kZoneOverhead,.75);
            zw(d2::kZoneFloor,.6); zw(d2::kZoneAudience,.85); break;
    }
    zw(d2::kZoneHouse, p.houseLevel);
    in.zoneWeights[d2::kZoneAudience] =
        std::min(in.zoneWeights[d2::kZoneAudience], p.audienceCap);
    if (s.performerOnStage && p.faceLevel > 0)
        in.zoneWeights[d2::kZoneFront] =
            std::max(in.zoneWeights[d2::kZoneFront], p.faceLevel);
    if (kind == Situation19::Emergency) {
        for (auto& [id, w] : in.zoneWeights) w = 1.0;
        in.intensity = 1.0; in.saturation = 0; in.strobeHz = 0;
        in.movement = M::Static; in.movementAmplitude = in.movementSpeed = 0;
    }
    in.confidence = d2::clamp01(0.25 + 0.75 * confidence19(s, sig, kind));
    if (kind == Situation19::Emergency || isHouse19(kind)) in.confidence = 1.0;
    in.provenance =
        "director3 rule-based 19-situation conditioning (not a trained model)";
    in.normalize();
    return in;
}

TransitionPlan planTransition(Situation19 from, Situation19 to) {
    TransitionPlan plan; plan.from = from; plan.to = to;
    const Profile19& dst = profileFor(to);
    plan.durationSec = dst.transitionSec;
    plan.style = dst.transition;
    if (from == to) {
        plan.durationSec = 0; plan.rationale = {"transition:hold_same_situation"};
        return plan;
    }
    if (to == Situation19::Emergency) {
        plan.instant = true; plan.houseRise = true; plan.durationSec = 0.2;
        plan.style = T::Fade;
        plan.rationale = {"transition:emergency_house_full_now"};
        return plan;
    }
    if (from == Situation19::Emergency) {
        plan.durationSec = 2.0; plan.style = T::Fade;
        plan.rationale = {"transition:emergency_cleared_ease_back"};
        return plan;
    }
    if (isHouse19(to) || to == Situation19::Speech || to == Situation19::Applause) {
        plan.houseRise = true;
        plan.durationSec = std::max(plan.durationSec, 1.5);
        plan.style = T::Fade;
        plan.rationale.push_back("transition:house_rises_gently");
    }
    const bool punctuate =
        (from == Situation19::Build && to == Situation19::Drop) ||
        (from == Situation19::Breakdown && to == Situation19::Chorus) ||
        (from == Situation19::Silence && isHighEnergy19(to));
    if (punctuate) {
        plan.style = T::BeatSync; plan.durationSec = std::min(plan.durationSec, 0.4);
        plan.rationale.push_back("transition:beat_punctuation");
    }
    if ((from == Situation19::Drop &&
         (to == Situation19::Breakdown || to == Situation19::Silence ||
          to == Situation19::Speech)) ||
        (isHighEnergy19(from) && to == Situation19::Intro)) {
        plan.dipToBlack = true;
        plan.rationale.push_back("transition:dip_to_black_reset");
    }
    if (plan.rationale.empty())
        plan.rationale.push_back("transition:profile_crossfade");
    return plan;
}

std::vector<SequenceIssue> validateSequence(const std::vector<Situation19>& seq) {
    std::vector<SequenceIssue> issues;
    bool performanceSeen = false, outroOrBreakSeen = false;
    for (std::size_t i = 0; i < seq.size(); ++i) {
        const Situation19 k = seq[i];
        if (categoryOf(k) == SituationCategory::Performance &&
            k != Situation19::Encore)
            performanceSeen = true;
        if (k == Situation19::Outro || k == Situation19::Applause ||
            k == Situation19::Intermission || k == Situation19::Speech)
            outroOrBreakSeen = true;
        if (i == 0) continue;
        const Situation19 prev = seq[i - 1];
        auto add = [&](const char* code, bool error) {
            issues.push_back({i, code, error});
        };
        if (prev == Situation19::PostShow &&
            categoryOf(k) == SituationCategory::Performance)
            add("performance_after_postshow", true);
        if (k == Situation19::WalkIn && performanceSeen &&
            prev != Situation19::Intermission)
            add("walkin_after_performance_started", false);
        if (k == Situation19::Encore && !outroOrBreakSeen)
            add("encore_before_outro", false);
        if (k == Situation19::Intermission &&
            (prev == Situation19::Drop || prev == Situation19::Chorus))
            add("intermission_straight_from_high_energy", false);
        if (k == Situation19::Emergency && prev == Situation19::Emergency)
            add("repeated_emergency", false);
        if (prev == Situation19::Emergency && isHighEnergy19(k))
            add("high_energy_straight_after_emergency", false);
        if (k == Situation19::Drop && prev == Situation19::Speech)
            add("drop_straight_from_speech", false);
        if (k == Situation19::PreShow && i > 0)
            add("preshow_not_at_start", true);
    }
    return issues;
}

static d2::Intent canonicalIntent(Situation19 k) {
    d2::Situation s;
    s.venue = d2::VenueKind::Concert; s.sectionConfidence = 0.9;
    s.energy = 0.7; s.tension = 0.5; s.silence = false; s.bpm = 120;
    s.hazeAvailable = true;
    Signals3 sig; sig.applauseLevel = 0.8; sig.soloActive = true;
    sig.soloConfidence = 0.9;
    return decideIntent19(s, k, sig);
}
double profileDistance(Situation19 a, Situation19 b) {
    if (a == b) return 0;
    return d2::intentDistance(canonicalIntent(a), canonicalIntent(b));
}
std::pair<Situation19, Situation19> closestProfilePair() {
    auto best = std::make_pair(Situation19::PreShow, Situation19::WalkIn);
    double bestD = 2;
    for (Situation19 a : allSituations())
        for (Situation19 b : allSituations())
            if (a < b && profileDistance(a, b) < bestD) {
                bestD = profileDistance(a, b); best = {a, b};
            }
    return best;
}

std::string explainIntent19(Situation19 kind, const d2::Intent& in) {
    char buf[640];
    std::snprintf(buf, sizeof buf,
        "%s (%s) look: intensity %.2f (cap %.2f), %s movement, %s spatial, "
        "strobe %.1fHz (cap %.1f), house %.2f, face %.2f, confidence %.2f. "
        "Rationale: %s. Provenance: %s.",
        toString(kind),
        categoryOf(kind) == SituationCategory::House ? "house" :
        categoryOf(kind) == SituationCategory::Performance ? "performance" :
        categoryOf(kind) == SituationCategory::People ? "people" : "fail-safe",
        in.intensity, profileFor(kind).intensityCap, d2::toString(in.movement),
        d2::toString(in.spatial), in.strobeHz, profileFor(kind).strobeCapHz,
        in.zoneWeight(d2::kZoneHouse, 0), in.zoneWeight(d2::kZoneFront, 0),
        in.confidence, d2::join(in.rationale, ", ").c_str(),
        in.provenance.c_str());
    return buf;
}

} // namespace lumen::director3
