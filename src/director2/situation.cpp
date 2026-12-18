#include "lumen/director2/situation.hpp"
#include <cmath>

namespace lumen::director2 {

const char* toString(Section s) {
    switch (s) {
        case Section::Intro: return "intro"; case Section::Verse: return "verse";
        case Section::Build: return "build"; case Section::Chorus: return "chorus";
        case Section::Drop: return "drop"; case Section::Breakdown: return "breakdown";
        case Section::Bridge: return "bridge"; case Section::Outro: return "outro";
        case Section::Unknown: return "unknown";
    } return "unknown";
}
const char* toString(ShowPhase p) {
    switch (p) {
        case ShowPhase::PreShow: return "pre_show"; case ShowPhase::WalkIn: return "walk_in";
        case ShowPhase::Performance: return "performance";
        case ShowPhase::Intermission: return "intermission";
        case ShowPhase::Encore: return "encore"; case ShowPhase::PostShow: return "post_show";
    } return "performance";
}
const char* toString(VenueKind v) {
    switch (v) {
        case VenueKind::Club: return "club"; case VenueKind::Concert: return "concert";
        case VenueKind::Theatre: return "theatre"; case VenueKind::Corporate: return "corporate";
        case VenueKind::Worship: return "worship";
        case VenueKind::OutdoorFestival: return "outdoor_festival";
        case VenueKind::Unknown: return "unknown";
    } return "unknown";
}
const char* toString(SituationKind k) {
    switch (k) {
        case SituationKind::PreShow: return "pre_show";
        case SituationKind::WalkIn: return "walk_in";
        case SituationKind::Intermission: return "intermission";
        case SituationKind::PostShow: return "post_show";
        case SituationKind::Intro: return "intro";
        case SituationKind::Verse: return "verse";
        case SituationKind::Build: return "build";
        case SituationKind::Chorus: return "chorus";
        case SituationKind::Drop: return "drop";
        case SituationKind::Breakdown: return "breakdown";
        case SituationKind::Bridge: return "bridge";
        case SituationKind::Outro: return "outro";
        case SituationKind::Encore: return "encore";
        case SituationKind::Speech: return "speech";
        case SituationKind::Silence: return "silence";
        case SituationKind::Emergency: return "emergency";
        case SituationKind::Unknown: return "unknown";
    } return "unknown";
}
bool isHouseSituation(SituationKind k) {
    return k == SituationKind::PreShow || k == SituationKind::WalkIn ||
           k == SituationKind::Intermission || k == SituationKind::PostShow;
}
bool isHighEnergy(SituationKind k) {
    return k == SituationKind::Chorus || k == SituationKind::Drop ||
           k == SituationKind::Encore;
}

bool Situation::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!finite01(sectionConfidence)) return bad("sectionConfidence out of [0,1]");
    if (!finite01(energy)) return bad("energy out of [0,1]");
    if (!finite01(tension)) return bad("tension out of [0,1]");
    if (!finite01(beatPhase) || !finite01(barPhase)) return bad("phase out of [0,1]");
    if (!finite01(ambientLight)) return bad("ambientLight out of [0,1]");
    if (!(crowdEnergy == -1.0 || finite01(crowdEnergy))) return bad("crowdEnergy must be -1 or [0,1]");
    if (!std::isfinite(bpm) || !(bpm == 0.0 || (bpm >= 30.0 && bpm <= 300.0)))
        return bad("bpm must be 0 (unknown) or [30,300]");
    return true;
}

SituationKind classify(const Situation& s) {
    if (s.emergency) return SituationKind::Emergency;
    switch (s.phase) {
        case ShowPhase::PreShow: return SituationKind::PreShow;
        case ShowPhase::WalkIn: return SituationKind::WalkIn;
        case ShowPhase::Intermission: return SituationKind::Intermission;
        case ShowPhase::PostShow: return SituationKind::PostShow;
        case ShowPhase::Performance: case ShowPhase::Encore: break;
    }
    if (s.speech) return SituationKind::Speech;
    if (s.silence) return SituationKind::Silence;
    if (s.phase == ShowPhase::Encore && s.sectionConfidence >= 0.35)
        return SituationKind::Encore;
    if (s.sectionConfidence < 0.35 || s.section == Section::Unknown)
        return SituationKind::Unknown;
    switch (s.section) {
        case Section::Intro: return SituationKind::Intro;
        case Section::Verse: return SituationKind::Verse;
        case Section::Build: return SituationKind::Build;
        case Section::Chorus: return SituationKind::Chorus;
        case Section::Drop: return SituationKind::Drop;
        case Section::Breakdown: return SituationKind::Breakdown;
        case Section::Bridge: return SituationKind::Bridge;
        case Section::Outro: return SituationKind::Outro;
        case Section::Unknown: return SituationKind::Unknown;
    }
    return SituationKind::Unknown;
}

static bool instantKind(SituationKind k) {
    return k == SituationKind::Emergency || isHouseSituation(k);
}
SituationKind SituationTracker::update(const Situation& s) {
    const SituationKind want = classify(s);
    if (!started_) {
        started_ = true; current_ = want; pending_ = want;
        sinceMs_ = s.atMs; pendingSinceMs_ = s.atMs;
        return current_;
    }
    if (want == current_) { pending_ = want; pendingSinceMs_ = s.atMs; return current_; }
    if (instantKind(want) || s.sectionConfidence >= cfg_.instantConfidence) {
        current_ = want; pending_ = want; sinceMs_ = s.atMs;
        pendingSinceMs_ = s.atMs; ++switches_;
        return current_;
    }
    if (want != pending_) { pending_ = want; pendingSinceMs_ = s.atMs; return current_; }
    if (s.atMs - pendingSinceMs_ >= cfg_.dwellMs) {
        current_ = want; sinceMs_ = s.atMs; ++switches_;
    }
    return current_;
}
void SituationTracker::reset() { *this = SituationTracker(cfg_); }

Conditioning conditioningFor(const Situation& s, SituationKind kind) {
    Conditioning c;
    c.rationale.push_back(std::string("situation:") + toString(kind));
    // Venue character.
    switch (s.venue) {
        case VenueKind::Theatre:
            c.movementScale *= 0.45; c.strobeScale = 0; c.transitionScale *= 2.0;
            c.saturationScale *= 0.8; c.faceLevel = 0.85;
            c.rationale.push_back("venue:theatre_calm_no_strobe"); break;
        case VenueKind::Corporate:
            c.movementScale *= 0.3; c.strobeScale = 0; c.saturationScale *= 0.55;
            c.faceLevel = 0.9; c.houseLevel = 0.35;
            c.rationale.push_back("venue:corporate_faces_first"); break;
        case VenueKind::Worship:
            c.movementScale *= 0.5; c.strobeScale *= 0.25; c.transitionScale *= 1.6;
            c.faceLevel = 0.8; c.rationale.push_back("venue:worship_gentle"); break;
        case VenueKind::Club:
            c.movementScale *= 1.25; c.saturationScale *= 1.15; c.contrastScale *= 1.2;
            c.rationale.push_back("venue:club_high_contrast"); break;
        case VenueKind::OutdoorFestival:
            c.intensityScale *= 1.1; c.saturationScale *= 1.1;
            c.rationale.push_back("venue:outdoor_punch"); break;
        case VenueKind::Concert: case VenueKind::Unknown: break;
    }
    // Daylight / house spill washes colour out: push intensity, drop
    // saturation expectations, never fight it with strobe.
    if (s.ambientLight > 0.5) {
        c.intensityScale *= 1.15; c.saturationScale *= 0.7; c.strobeScale *= 0.5;
        c.rationale.push_back("ambient:bright");
    }
    if (!s.hazeAvailable) {
        c.contrastScale *= 0.85;  // beams won't read; favour wash contrast
        c.rationale.push_back("haze:none_favour_wash");
    }
    if (!s.performerOnStage && !isHouseSituation(kind)) {
        c.faceLevel = 0; c.rationale.push_back("performer:absent");
    }
    if (s.crowdEnergy >= 0.8 && isHighEnergy(kind)) {
        c.intensityScale *= 1.08; c.movementScale *= 1.1;
        c.rationale.push_back("crowd:hot");
    } else if (s.crowdEnergy >= 0 && s.crowdEnergy < 0.25 && isHighEnergy(kind)) {
        c.movementScale *= 0.8; c.rationale.push_back("crowd:cold_ease_off");
    }
    // Situation character.
    switch (kind) {
        case SituationKind::PreShow: case SituationKind::PostShow:
            c.intensityScale *= 0.35; c.movementScale = 0; c.strobeScale = 0;
            c.houseLevel = 0.8; c.transitionScale *= 2.0; break;
        case SituationKind::WalkIn: case SituationKind::Intermission:
            c.intensityScale *= 0.5; c.movementScale *= 0.25; c.strobeScale = 0;
            c.houseLevel = 0.65; c.transitionScale *= 1.8; break;
        case SituationKind::Speech:
            c.intensityScale *= 0.55; c.movementScale *= 0.1; c.strobeScale = 0;
            c.saturationScale *= 0.6; c.faceLevel = 0.95; c.transitionScale *= 1.5; break;
        case SituationKind::Silence:
            c.intensityScale *= 0.4; c.movementScale *= 0.15; c.strobeScale = 0;
            c.transitionScale *= 2.5; break;
        case SituationKind::Unknown:
            c.intensityScale *= 0.6; c.movementScale *= 0.5; c.strobeScale = 0; break;
        case SituationKind::Intro:
            c.intensityScale *= 0.55; c.movementScale *= 0.5; c.strobeScale = 0;
            c.transitionScale *= 1.8; break;
        case SituationKind::Verse:
            c.intensityScale *= 0.75; c.movementScale *= 0.65; c.strobeScale = 0; break;
        case SituationKind::Build:
            c.intensityScale *= 0.85; c.movementScale *= 1.1; c.strobeScale *= 0.4; break;
        case SituationKind::Chorus:
            c.intensityScale *= 1.05; c.movementScale *= 1.15; break;
        case SituationKind::Drop:
            c.intensityScale *= 1.15; c.movementScale *= 1.35; c.contrastScale *= 1.2; break;
        case SituationKind::Breakdown:
            c.intensityScale *= 0.5; c.movementScale *= 0.4; c.strobeScale = 0;
            c.transitionScale *= 1.6; break;
        case SituationKind::Bridge:
            c.intensityScale *= 0.7; c.movementScale *= 0.7; c.strobeScale = 0; break;
        case SituationKind::Outro:
            c.intensityScale *= 0.6; c.movementScale *= 0.4; c.strobeScale = 0;
            c.transitionScale *= 2.2; c.houseLevel = 0.3; break;
        case SituationKind::Encore:
            c.intensityScale *= 1.12; c.movementScale *= 1.2; c.houseLevel = 0.25; break;
        case SituationKind::Emergency:
            c.intensityScale = 1; c.movementScale = 0; c.strobeScale = 0;
            c.houseLevel = 1; c.faceLevel = 1; c.saturationScale = 0; break;
    }
    return c;
}

} // namespace lumen::director2
