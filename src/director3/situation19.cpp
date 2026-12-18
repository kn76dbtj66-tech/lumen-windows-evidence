#include "lumen/director3/situation19.hpp"
#include "lumen/director3/intent19.hpp"
#include <cmath>

namespace lumen::director3 {

const std::array<Situation19, kSituationCount>& allSituations() {
    static const std::array<Situation19, kSituationCount> kAll = {
        Situation19::PreShow, Situation19::WalkIn, Situation19::Intro,
        Situation19::Verse, Situation19::Build, Situation19::Chorus,
        Situation19::Drop, Situation19::Breakdown, Situation19::Bridge,
        Situation19::Solo, Situation19::Outro, Situation19::Encore,
        Situation19::Speech, Situation19::Applause, Situation19::Intermission,
        Situation19::PostShow, Situation19::Silence, Situation19::Emergency,
        Situation19::Unknown};
    return kAll;
}

const char* toString(Situation19 k) {
    switch (k) {
        case Situation19::PreShow: return "pre_show";
        case Situation19::WalkIn: return "walk_in";
        case Situation19::Intro: return "intro";
        case Situation19::Verse: return "verse";
        case Situation19::Build: return "build";
        case Situation19::Chorus: return "chorus";
        case Situation19::Drop: return "drop";
        case Situation19::Breakdown: return "breakdown";
        case Situation19::Bridge: return "bridge";
        case Situation19::Solo: return "solo";
        case Situation19::Outro: return "outro";
        case Situation19::Encore: return "encore";
        case Situation19::Speech: return "speech";
        case Situation19::Applause: return "applause";
        case Situation19::Intermission: return "intermission";
        case Situation19::PostShow: return "post_show";
        case Situation19::Silence: return "silence";
        case Situation19::Emergency: return "emergency";
        case Situation19::Unknown: return "unknown";
    }
    return "unknown";
}

std::optional<Situation19> parseSituation19(const std::string& id) {
    for (Situation19 k : allSituations())
        if (id == toString(k)) return k;
    return std::nullopt;
}

SituationCategory categoryOf(Situation19 k) {
    switch (k) {
        case Situation19::PreShow: case Situation19::WalkIn:
        case Situation19::Intermission: case Situation19::PostShow:
            return SituationCategory::House;
        case Situation19::Speech: case Situation19::Applause:
            return SituationCategory::People;
        case Situation19::Silence: case Situation19::Emergency:
        case Situation19::Unknown:
            return SituationCategory::FailSafe;
        default: return SituationCategory::Performance;
    }
}
bool isHouse19(Situation19 k) { return categoryOf(k) == SituationCategory::House; }
bool isHighEnergy19(Situation19 k) {
    return k == Situation19::Chorus || k == Situation19::Drop ||
           k == Situation19::Encore;
}
bool isCalm19(Situation19 k) {
    return isHouse19(k) || k == Situation19::Speech ||
           k == Situation19::Applause || k == Situation19::Silence ||
           k == Situation19::Unknown;
}
bool strobeEverAllowed19(Situation19 k) {
    return k == Situation19::Build || k == Situation19::Chorus ||
           k == Situation19::Drop || k == Situation19::Encore;
}

d2::SituationKind toDirector2(Situation19 k) {
    using K = d2::SituationKind;
    switch (k) {
        case Situation19::Solo: return K::Chorus;     // featured, high energy
        case Situation19::Applause: return K::Outro;  // house coming up
        case Situation19::PreShow: return K::PreShow;
        case Situation19::WalkIn: return K::WalkIn;
        case Situation19::Intro: return K::Intro;
        case Situation19::Verse: return K::Verse;
        case Situation19::Build: return K::Build;
        case Situation19::Chorus: return K::Chorus;
        case Situation19::Drop: return K::Drop;
        case Situation19::Breakdown: return K::Breakdown;
        case Situation19::Bridge: return K::Bridge;
        case Situation19::Outro: return K::Outro;
        case Situation19::Encore: return K::Encore;
        case Situation19::Speech: return K::Speech;
        case Situation19::Intermission: return K::Intermission;
        case Situation19::PostShow: return K::PostShow;
        case Situation19::Silence: return K::Silence;
        case Situation19::Emergency: return K::Emergency;
        case Situation19::Unknown: return K::Unknown;
    }
    return K::Unknown;
}
Situation19 fromDirector2(d2::SituationKind k) {
    using K = d2::SituationKind;
    switch (k) {
        case K::PreShow: return Situation19::PreShow;
        case K::WalkIn: return Situation19::WalkIn;
        case K::Intermission: return Situation19::Intermission;
        case K::PostShow: return Situation19::PostShow;
        case K::Intro: return Situation19::Intro;
        case K::Verse: return Situation19::Verse;
        case K::Build: return Situation19::Build;
        case K::Chorus: return Situation19::Chorus;
        case K::Drop: return Situation19::Drop;
        case K::Breakdown: return Situation19::Breakdown;
        case K::Bridge: return Situation19::Bridge;
        case K::Outro: return Situation19::Outro;
        case K::Encore: return Situation19::Encore;
        case K::Speech: return Situation19::Speech;
        case K::Silence: return Situation19::Silence;
        case K::Emergency: return Situation19::Emergency;
        case K::Unknown: return Situation19::Unknown;
    }
    return Situation19::Unknown;
}

bool Signals3::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!(applauseLevel == -1.0 || d2::finite01(applauseLevel)))
        return bad("applauseLevel must be -1 (unknown) or [0,1]");
    if (!d2::finite01(soloConfidence)) return bad("soloConfidence out of [0,1]");
    if (!d2::finite01(speechConfidence)) return bad("speechConfidence out of [0,1]");
    return true;
}

static bool speechDetected(const d2::Situation& s, const Signals3& sig) {
    return s.speech || sig.speechConfidence >= 0.7;
}
static bool applauseDetected(const d2::Situation& s, const Signals3& sig) {
    if (!std::isfinite(sig.applauseLevel) || sig.applauseLevel < 0.55) return false;
    // Applause is a between-songs moment: never let a crowd-noise spike
    // override a chorus/drop the band is still playing.
    return s.silence || s.section == d2::Section::Outro ||
           s.section == d2::Section::Unknown || d2::clamp01(s.energy) < 0.35;
}
static bool soloDetected(const d2::Situation& s, const Signals3& sig) {
    return sig.soloActive && d2::clamp01(sig.soloConfidence) >= 0.6 &&
           !s.silence && s.section != d2::Section::Drop;  // drop wins
}

Situation19 classify19(const d2::Situation& s, const Signals3& sig) {
    if (s.emergency) return Situation19::Emergency;  // operator-declared only
    switch (s.phase) {
        case d2::ShowPhase::PreShow: return Situation19::PreShow;
        case d2::ShowPhase::WalkIn: return Situation19::WalkIn;
        case d2::ShowPhase::Intermission: return Situation19::Intermission;
        case d2::ShowPhase::PostShow: return Situation19::PostShow;
        case d2::ShowPhase::Performance: case d2::ShowPhase::Encore: break;
    }
    if (speechDetected(s, sig)) return Situation19::Speech;
    if (applauseDetected(s, sig)) return Situation19::Applause;
    if (s.silence) return Situation19::Silence;
    if (soloDetected(s, sig)) return Situation19::Solo;
    if (s.phase == d2::ShowPhase::Encore && s.sectionConfidence >= 0.35)
        return Situation19::Encore;
    if (s.sectionConfidence < 0.35 || s.section == d2::Section::Unknown)
        return Situation19::Unknown;
    switch (s.section) {
        case d2::Section::Intro: return Situation19::Intro;
        case d2::Section::Verse: return Situation19::Verse;
        case d2::Section::Build: return Situation19::Build;
        case d2::Section::Chorus: return Situation19::Chorus;
        case d2::Section::Drop: return Situation19::Drop;
        case d2::Section::Breakdown: return Situation19::Breakdown;
        case d2::Section::Bridge: return Situation19::Bridge;
        case d2::Section::Outro: return Situation19::Outro;
        case d2::Section::Unknown: return Situation19::Unknown;
    }
    return Situation19::Unknown;
}

double confidence19(const d2::Situation& s, const Signals3& sig, Situation19 k) {
    switch (k) {
        case Situation19::Emergency: case Situation19::PreShow:
        case Situation19::WalkIn: case Situation19::Intermission:
        case Situation19::PostShow:
            return 1.0;  // phase / operator facts, not detector guesses
        case Situation19::Speech:
            return s.speech ? 1.0 : d2::clamp01(sig.speechConfidence);
        case Situation19::Applause:
            return d2::clamp01(sig.applauseLevel);
        case Situation19::Solo:
            return d2::clamp01(sig.soloConfidence);
        case Situation19::Silence:
            return s.silence ? 0.95 : 0.3;
        default:
            return d2::clamp01(s.sectionConfidence);
    }
}

Situation19 SituationTracker19::update(const d2::Situation& s, const Signals3& sig) {
    const Situation19 want = classify19(s, sig);
    // Clamp non-monotonic clocks: a rewound timestamp must not extend
    // or shorten a dwell retroactively.
    const std::int64_t now = lastMs_ >= 0 && s.atMs < lastMs_ ? lastMs_ : s.atMs;
    lastMs_ = now;
    if (!started_) {
        started_ = true; current_ = pending_ = want;
        sinceMs_ = pendingSinceMs_ = now;
        return current_;
    }
    if (want == current_) { pending_ = want; pendingSinceMs_ = now; return current_; }
    const Profile19& p = profileFor(want);
    if (p.instantSwitch || confidence19(s, sig, want) >= cfg_.instantConfidence) {
        current_ = pending_ = want; sinceMs_ = pendingSinceMs_ = now; ++switches_;
        return current_;
    }
    if (want != pending_) { pending_ = want; pendingSinceMs_ = now; return current_; }
    if (now - pendingSinceMs_ >= p.dwellMs) {
        current_ = want; sinceMs_ = now; ++switches_;
    }
    return current_;
}
void SituationTracker19::reset() { *this = SituationTracker19(cfg_); }

} // namespace lumen::director3
