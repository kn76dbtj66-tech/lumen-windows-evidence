#include "lumen/audio/director.h"
#include <algorithm>
#include <cmath>

namespace lumen::audio {
namespace { double clamp01(double v) { return std::clamp(v, 0.0, 1.0); } }

const char* toString(DirectorMode m) {
    switch (m) { case DirectorMode::Live: return "live";
                 case DirectorMode::Track: return "track"; default: return "hybrid"; }
}
const char* toString(Movement m) {
    switch (m) { case Movement::Static: return "static"; case Movement::SlowSweep: return "slow-sweep";
                 case Movement::BeatPulse: return "beat-pulse"; case Movement::FastChase: return "fast-chase";
                 default: return "strobe-burst"; }
}
const char* toString(Spatial s) {
    switch (s) { case Spatial::FullStage: return "full-stage"; case Spatial::CenterFocus: return "center-focus";
                 case Spatial::Symmetric: return "symmetric"; case Spatial::Alternating: return "alternating";
                 default: return "zones"; }
}

// ---------------- TeachAI profiles ----------------
ProfileStore::ProfileStore() {
    PreferenceProfile p; p.version = 1; p.name = "default";
    p.status = ProfileStatus::Approved; p.note = "seed profile";
    profiles_.push_back(p);
}
std::uint64_t ProfileStore::createDraft(const std::string& name, const std::string& note) {
    PreferenceProfile p = active();              // draft starts from active taste
    std::uint64_t v = 1;
    for (auto& q : profiles_) v = std::max(v, q.version + 1);
    p.version = v; p.name = name; p.note = note; p.status = ProfileStatus::Draft;
    profiles_.push_back(p);
    return v;
}
PreferenceProfile* ProfileStore::draft(std::uint64_t version) {
    for (auto& p : profiles_)
        if (p.version == version && p.status == ProfileStatus::Draft) return &p;
    return nullptr;
}
bool ProfileStore::approve(std::uint64_t version) {
    PreferenceProfile* d = draft(version);
    if (!d) return false;
    for (auto& p : profiles_)
        if (p.status == ProfileStatus::Approved) p.status = ProfileStatus::Superseded;
    d->status = ProfileStatus::Approved;
    activeVersion_ = version;
    return true;
}
bool ProfileStore::rollback(std::uint64_t version) {
    PreferenceProfile* target = nullptr;
    for (auto& p : profiles_) if (p.version == version) target = &p;
    if (!target || target->status == ProfileStatus::Draft) return false;
    for (auto& p : profiles_)
        if (p.status == ProfileStatus::Approved) p.status = ProfileStatus::Superseded;
    target->status = ProfileStatus::Approved;
    activeVersion_ = version;
    return true;
}
const PreferenceProfile& ProfileStore::active() const {
    for (auto& p : profiles_) if (p.version == activeVersion_) return p;
    return profiles_.front();
}

// ---------------- Director (rule-based baseline) ----------------
LightingIntent NeuralDirector::decide(const DirectorInput& in,
                                      const PreferenceProfile& profile) const {
    LightingIntent out;
    const double energy = clamp01(in.rms * 2.5);
    switch (in.section) {
        case Section::Intro:
            out.palette = {{0.05,0.15,0.55},{0.0,0.45,0.55}};
            out.movement = Movement::SlowSweep; out.spatial = Spatial::CenterFocus;
            out.intensity = 0.25 + 0.3 * energy; out.transition = Transition::Fade; break;
        case Section::Build:
            out.palette = {{0.75,0.15,0.65},{1.0,0.45,0.1}};
            out.movement = Movement::BeatPulse; out.spatial = Spatial::Symmetric;
            out.intensity = 0.45 + 0.4 * energy; out.transition = Transition::BeatSync; break;
        case Section::Drop:
            out.palette = {{1.0,0.1,0.15},{0.0,0.85,1.0},{1.0,1.0,1.0}};
            out.movement = Movement::FastChase; out.spatial = Spatial::Alternating;
            out.intensity = 0.75 + 0.25 * energy; out.transition = Transition::Snap;
            if (in.bassRatio > 0.35 && energy > 0.6 && profile.strobeAllowed)
                out.strobeHz = 8.0;  // requested; SafetyGuards will cap it
            break;
        case Section::Breakdown:
            out.palette = {{0.25,0.1,0.6},{0.1,0.3,0.7}};
            out.movement = Movement::SlowSweep; out.spatial = Spatial::CenterFocus;
            out.intensity = 0.2 + 0.3 * energy; out.transition = Transition::Fade; break;
        case Section::Outro:
            out.palette = {{0.5,0.25,0.1},{0.15,0.15,0.4}};
            out.movement = Movement::Static; out.spatial = Spatial::FullStage;
            out.intensity = 0.15 + 0.25 * energy; out.transition = Transition::Fade; break;
        default:
            out.palette = {{0.4,0.4,0.8}};
            out.movement = Movement::SlowSweep; out.spatial = Spatial::FullStage;
            out.intensity = 0.3 + 0.3 * energy; out.transition = Transition::Fade; break;
    }
    if (in.silence) { out.intensity = std::min(out.intensity, 0.08); out.strobeHz = 0; }
    if (profile.movementEnergy < 0.6 && out.movement == Movement::FastChase)
        out.movement = Movement::BeatPulse;
    if (!profile.paletteOverride.empty()) out.palette = profile.paletteOverride;
    out.intensity = clamp01(out.intensity * profile.intensityScale);
    if (!profile.strobeAllowed) out.strobeHz = 0;

    // Mode semantics + confidence + honest provenance.
    std::string base = "rule-based director baseline (not a trained model); section=" +
                       std::string(toString(in.section));
    switch (in.mode) {
        case DirectorMode::Live:
            out.confidence = clamp01(0.35 + 0.65 * in.sectionConfidence);
            out.provenance = base + "; mode=live (audio-reactive)"; break;
        case DirectorMode::Track:
            if (in.trackKnown) {
                out.confidence = clamp01(in.trackConfidence);
                out.provenance = base + "; mode=track (recognised track, position-aware)";
            } else {
                out.confidence = clamp01(0.25 + 0.4 * in.sectionConfidence);
                out.provenance = base + "; mode=track but track unknown -> live fallback, reduced confidence";
            }
            break;
        case DirectorMode::Hybrid:
            out.confidence = in.trackKnown
                ? clamp01(0.5 * in.trackConfidence + 0.5 * (0.35 + 0.65 * in.sectionConfidence))
                : clamp01(0.35 + 0.65 * in.sectionConfidence);
            out.provenance = base + "; mode=hybrid (track timeline blended with live audio)";
            break;
    }
    return out;
}

// ---------------- Stage Adapter ----------------
std::vector<FixtureCommand> StageAdapter::translate(
        const LightingIntent& intent, const std::vector<FixtureCapability>& fixtures,
        double beatPhase) const {
    std::vector<FixtureCommand> cmds;
    const double phase = beatPhase * 2 * 3.141592653589793;
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        const auto& fx = fixtures[i];
        FixtureCommand c; c.fixtureId = fx.id;
        // Spatial distribution -> per-fixture intensity weight.
        double w = 1.0;
        switch (intent.spatial) {
            case Spatial::CenterFocus: w = (fx.zone == "center") ? 1.0 : 0.35; break;
            case Spatial::Alternating: w = (i % 2 == 0) ? 1.0 : 0.45; break;
            case Spatial::Zones: w = (fx.zone == "back") ? 0.7 : 1.0; break;
            default: break;
        }
        c.intensity = clamp01(intent.intensity * w);
        if (c.intensity > fx.maxIntensity) {
            c.intensity = fx.maxIntensity;
            c.fallbacks.push_back("intensity capped to fixture maxIntensity");
        }
        // Colour: cycle palette by index; symmetric partners share a colour.
        std::size_t colourIdx = intent.palette.empty() ? 0 : i % intent.palette.size();
        if (fx.symmetricPair >= 0 && std::size_t(fx.symmetricPair) < i && !intent.palette.empty())
            colourIdx = std::size_t(fx.symmetricPair) % intent.palette.size();
        Rgb col = intent.palette.empty() ? Rgb{1,1,1} : intent.palette[colourIdx];
        if (fx.hasColor) c.color = col;
        else { c.color = {1,1,1}; c.fallbacks.push_back("no colour mixing -> white, intensity only"); }
        // Movement -> pan/tilt, mirrored for symmetric partners.
        bool mirrored = fx.symmetricPair >= 0 && std::size_t(fx.symmetricPair) < i;
        std::size_t src = mirrored ? std::size_t(fx.symmetricPair) : i;  // partner mirrors source
        double pan = 0, tilt = 0;
        switch (intent.movement) {
            case Movement::SlowSweep: pan = 0.6 * std::sin(phase * 0.25 + src); tilt = 0.2 * std::cos(phase * 0.25); break;
            case Movement::BeatPulse: tilt = 0.35 * std::sin(phase); break;
            case Movement::FastChase: pan = 0.9 * std::sin(phase + src * 1.7); tilt = 0.5 * std::cos(phase * 2 + src); break;
            default: break;
        }
        if (fx.hasPanTilt) { c.pan = mirrored ? -pan : pan; c.tilt = tilt; }
        else if (intent.movement != Movement::Static)
            c.fallbacks.push_back("no pan/tilt -> movement rendered as intensity/colour only");
        // Strobe only where hardware supports it.
        if (intent.strobeHz > 0) {
            if (fx.hasStrobe) c.strobeHz = intent.strobeHz;
            else c.fallbacks.push_back("no strobe channel -> intensity pulse fallback (no strobe emitted)");
        }
        cmds.push_back(std::move(c));
    }
    return cmds;
}

// ---------------- Safety ----------------
GuardedIntent SafetyGuards::apply(const LightingIntent& intent, const SafetyState& state) const {
    GuardedIntent g;
    g.intent = state.manualOverride ? state.manualIntent : intent;
    if (state.manualOverride) g.violations.push_back("manual override active (safety caps still applied)");
    if (state.blackout) {
        g.intent.intensity = 0; g.intent.strobeHz = 0;
        g.violations.push_back("blackout: intensity and strobe forced to 0");
        return g;
    }
    if (g.intent.strobeHz > cfg_.maxStrobeHz) {
        g.intent.strobeHz = cfg_.maxStrobeHz;
        g.violations.push_back("strobe capped to maxStrobeHz (photosafety)");
    }
    if (g.intent.intensity > cfg_.maxIntensity) {
        g.intent.intensity = cfg_.maxIntensity;
        g.violations.push_back("intensity capped to maxIntensity");
    }
    if (g.intent.confidence < cfg_.minConfidence) {
        g.intent.intensity = std::min(g.intent.intensity, cfg_.lowConfidenceIntensityCap);
        if (g.intent.strobeHz > 0) g.intent.strobeHz = 0;
        g.violations.push_back("low confidence: intensity capped, strobe disabled");
    }
    g.intent.intensity = clamp01(g.intent.intensity);
    return g;
}

} // namespace lumen::audio
